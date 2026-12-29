// the game's side of the Web API: who a request is, its routes and the Event feed

VAR(0, httpsessiontime, 60000, 1800000, VAR_MAX); // how long a session token lasts unused
VAR(0, httpsessionreport, 1000, 300000, VAR_MAX); // how often a server says in its log that it is refusing sessions past httpsessionmax
VAR(0, httpsessionmax, 1, 4096, VAR_MAX); // sessions held at once, past which only moderators and above get one, in place of the least recently used ordinary one
VAR(0, httpfeedchat, 0, 1, 1); // public chat goes to the Event feed
VAR(0, httprelay, 0, 2, 2); // what the master may relay: 0 nothing, 1 public routes and the Event feed, 2 everything
namespace webapi { extern void sendwebapi(); }
VARF(0, httpbridge, 0, 1, 1, webapi::sendwebapi()); // outside chat such as Discord may be bridged with this server's, see src/doc/web-api.md
VAR(0, httpmaplock, PRIV_PLAYER, PRIV_MODERATOR, PRIV_MAX); // who may change the map over the Web API, which skips the vote
VAR(0, httpsaylock, PRIV_PLAYER, PRIV_PLAYER, PRIV_MAX); // who may chat over the Web API, on top of messagelock
VAR(0, httpbridgelock, PRIV_DEVELOPER, PRIV_DEVELOPER, PRIV_MAX); // who may chat over the Web API as someone outside the game, with from and via
VAR(0, httpauthfails, 1, 10, VAR_MAX); // failed tokens, challenges or passwords an address may try in a minute
VAR(0, httpmatches, 0, 10, 100); // results of the last matches kept for GET /api/v1/matches, 0 keeps none
VAR(0, httpmatchstatus, 1, 3, 8); // players the status's last match carries to the Server list, the winner at least
VAR(0, serverqueuereserve, 0, 600, 3600); // seconds at most a slot is kept for each player the Matchmaking queue sends here, 0 keeps none
VAR(0, httpauthban, 0, 3, VAR_MAX); // minutes an address may be locked out for wrong passwords in an hour before it's banned for bantimeout, 0 never

namespace webapi
{
    struct apitoken
    {
        char *name, *token;
        int privilege;

        apitoken() : name(NULL), token(NULL), privilege(PRIV_NONE) {}
        ~apitoken() { DELETEA(name); DELETEA(token); }
    };
    vector<apitoken> tokens;

    struct session
    {
        string token, digest, name, signin; // digest: the token's SHA-256 in hex, by which sessiontable finds it; signin: the master's remembered sign-in that vouched for it, if one did
        int privilege, lastused;
        bool onmaster; // made for the master's own live list, not vouched to this server, when the master shares its process
    };
    vector<session *> sessions;
    hashtable<const char *, session *> sessiontable; // keyed by digest, so a request's token is found without comparing it to every one


    // viewers of the Event feed, here or through the master's relay, where their id is the master's
    struct subscriber
    {
        int id, privilege;
        uint ip;
        bool relayed, secure; // secure: encrypted all the way, so it may sign in
        string handle, addr, token; // the token it was let in with, checked again as tokens change
        char events[FEEDFILTERLEN]; // the events it asked for, see http::feedfilter
    };
    vector<subscriber> subscribers;

    static subscriber *findsub(int id, bool relayed)
    {
        loopv(subscribers) if(subscribers[i].id == id && subscribers[i].relayed == relayed) return &subscribers[i];
        return NULL;
    }

    // a relayed viewer is told through the master, which delivers only to the viewers named
    static void tellrelayed(const vector<int> &ids, const char *data, int len)
    {
        vector<char> msg;
        jsonwriter w(msg);
        w.beginobject();
        w.utf8("relay", "tell");
        w.beginarray("ids");
        loopv(ids) w.num(NULL, ids[i]);
        w.endarray();
        w.utf8("data", data, len);
        w.endobject();
        masterlinksend(msg.getbuf(), msg.length());
    }

    static void tell(subscriber &sub, const char *data, int len = -1)
    {
        if(len < 0) len = strlen(data);
        if(!sub.relayed) { http::wssend(sub.id, data, len); return; }
        vector<int> ids;
        ids.add(sub.id);
        tellrelayed(ids, data, len);
    }

    bool relayfeed = false; // the master has viewers of our Event feed
    char relayevents[FEEDFILTERLEN] = ""; // and all the events they asked for between them

    // failed tokens and challenges by address, so guessing tokens gets nowhere
    #define AUTHRELAYSEEN 8 // unknown tokens through the master's relay kept by address, so sending one again doesn't count
    #define AUTHRELAYHASH 16 // bytes of each token's SHA-256 kept, so no one can make different tokens look the same
    struct authfail
    {
        uint ip;
        int count, start, strikes, struck, seen, next; // seen: how many of relayed are filled, next: the one written next
        int guesses, banstrikes; // wrong passwords alone, as only they can lead to a ban
        uchar relayed[AUTHRELAYSEEN][AUTHRELAYHASH];
    };
    vector<authfail> authfails;

    static bool authblocked(uint ip)
    {
        loopv(authfails) if(authfails[i].ip == ip)
        {
            authfail &f = authfails[i];
            if(totalmillis - f.start >= 60000)
            {
                if(!f.strikes || totalmillis - f.struck >= 3600000) authfails.remove(i);
                else f.count = f.guesses = 0;
                return false;
            }
            return f.count >= httpauthfails;
        }
        return false;
    }

    // a temporary ban like any other, so it shuts the address out of the game too and moderators can lift it
    static void authban(uint ip)
    {
        if(!ip || checkipinfo(control, ipinfo::BAN, ip) || checkipinfo(control, ipinfo::EXCEPT, ip) || checkipinfo(control, ipinfo::TRUST, ip)) return;
        ipinfo &c = control.add();
        c.ip = ip;
        c.mask = 0xFFFFFFFFU;
        c.type = ipinfo::BAN;
        c.flag = ipinfo::INTERNAL;
        c.time = totalmillis ? totalmillis : 1;
        c.reason = newstring("too many failed sign-in attempts");
        setcontrolsource(c, ipinfo::SRC_AUTO, NULL, NULL);
        string addr = "";
        ENetAddress a;
        a.host = ip;
        enet_address_get_host_ip(&a, addr, sizeof(addr));
        conoutf(colourcyan, "Web API: banned %s: %s", addr, c.reason);
        updatecontrols = true;
        controlchanged(c, true, NULL);
        // closing it here means no close event comes back, so it goes from the list now
        loopvrev(subscribers) if(subscribers[i].ip == ip)
        {
            if(subscribers[i].relayed)
            {
                defformatstring(msg, "{\"relay\":\"deny\",\"id\":%d}", subscribers[i].id);
                masterlinksend(msg, strlen(msg));
            }
            else http::wsclose(subscribers[i].id, 1008);
            subscribers.remove(i);
        }
    }

    // any page a player visits can make their browser send tokens, so an unknown one only blocks the address for a minute,
    // and only wrong passwords, which come from a game client of the address's own, count towards a ban
    static void authfailed(uint ip, bool guess = false)
    {
        authfail *f = NULL;
        loopv(authfails) if(authfails[i].ip == ip) { f = &authfails[i]; break; }
        if(!f)
        {
            if(authfails.length() >= 4096) authfails.remove(0);
            f = &authfails.add();
            f->ip = ip;
            f->count = f->strikes = f->seen = f->next = f->guesses = f->banstrikes = 0;
            f->start = f->struck = totalmillis;
        }
        if(totalmillis - f->start >= 60000) { f->start = totalmillis; f->count = f->guesses = 0; }
        if(f->strikes && totalmillis - f->struck >= 3600000) f->strikes = f->banstrikes = 0;
        if(++f->count == httpauthfails)
        {
            f->strikes++;
            f->struck = totalmillis;
        }
        if(!guess || ++f->guesses != httpauthfails) return;
        f->banstrikes++;
        if(httpauthban && f->banstrikes >= httpauthban) authban(ip);
    }

    // through the master's relay a token is most often the server's own, passed on for it to check, and sent again with each
    // request, so only one the address hasn't sent lately counts, and guessing the master's tokens there still gets nowhere
    static void relayauthfailed(uint ip, const char *token)
    {
        uchar digest[32];
        http::sha256((const uchar *)token, strlen(token), digest);
        loopv(authfails) if(authfails[i].ip == ip)
        {
            authfail &f = authfails[i];
            loopj(f.seen) if(!memcmp(f.relayed[j], digest, AUTHRELAYHASH)) return;
            break;
        }
        authfailed(ip);
        loopv(authfails) if(authfails[i].ip == ip)
        {
            authfail &f = authfails[i];
            memcpy(f.relayed[f.next], digest, AUTHRELAYHASH);
            f.next = (f.next + 1)%AUTHRELAYSEEN;
            if(f.seen < AUTHRELAYSEEN) f.seen++;
            break;
        }
    }

    // compare without stopping early, so timing gives nothing away
    static bool sametoken(const char *a, const char *b)
    {
        int alen = strlen(a), blen = strlen(b);
        uchar diff = alen != blen;
        loopi(alen) diff |= uchar(a[i]) ^ uchar(b[i % max(blen, 1)]);
        return !diff;
    }

    static int parsepriv(const char *s)
    {
        loopi(PRIV_MAX) if(!strcasecmp(s, PRIV_STR[i])) return i;
        int n = PRIV_NONE;
        for(const char *c = s; *c; c++) switch(*c)
        {
            case 'c': case 'C': n = max(n, int(PRIV_FOUNDER)); break;
            case 'd': case 'D': n = max(n, int(PRIV_DEVELOPER)); break;
            case 'a': case 'A': n = max(n, int(PRIV_ADMINISTRATOR)); break;
            case 'o': case 'O': case 'm': case 'M': n = max(n, int(PRIV_MODERATOR)); break;
            case 's': case 'S': n = max(n, int(PRIV_SUPPORTER)); break;
            case 'u': case 'U': case 'p': case 'P': n = max(n, int(PRIV_PLAYER)); break;
            default: break;
        }
        return n;
    }

    // what a localops entry gives, as in game: an operator's own standing stops at administrator
    static int localpriv(const char *s)
    {
        int n = PRIV_NONE;
        for(const char *c = s; *c; c++) switch(*c)
        {
            case 'a': case 'A': n = max(n, int(PRIV_ADMINISTRATOR)); break;
            case 'o': case 'O': case 'm': case 'M': n = max(n, int(PRIV_MODERATOR)); break;
            case 's': case 'S': n = max(n, int(PRIV_SUPPORTER)); break;
            default: break;
        }
        return n;
    }

    // a request's privilege with PRIV_LOCAL when it is this server's own, as a player's is
    static int reqpriv(httprequest &req) { return req.privilege | (req.privlocal ? int(PRIV_LOCAL) : 0); }

    static void privname(char *buf, int priv)
    {
        copystring(buf, PRIV_STR[clamp(priv&PRIV_TYPE, 0, PRIV_MAX-1)], MAXSTRLEN);
        for(char *s = buf; *s; s++) *s = tolower(*s);
    }

    static void newtoken(string &token)
    {
        uchar bytes[24];
        http::randombytes(bytes, sizeof(bytes));
        token[0] = '\0';
        loopi(int(sizeof(bytes))) { defformatstring(h, "%02x", bytes[i]); concatstring(token, h); }
    }

    static void recheck();

    static void addtoken(char *name, char *token, char *priv)
    {
        if(!*name || strlen(token) < 16) { conoutf(colourred, "API tokens need a name and at least 16 characters"); return; }
        int p = parsepriv(priv);
        if(p <= PRIV_NONE) { conoutf(colourred, "Unknown privilege for API token %s: %s", name, priv); return; }
        // the server's own standing, so local and at most administrator, as a local operator's is in game
        if(p > PRIV_ADMINISTRATOR)
        {
            conoutf(colouryellow, "API token %s is this server's own, so it is a local administrator rather than %s", name, priv);
            p = PRIV_ADMINISTRATOR;
        }
        if(p > PRIV_PLAYER) p |= PRIV_LOCAL;
        loopv(tokens) if(!strcmp(tokens[i].name, name)) tokens.remove(i--);
        apitoken &t = tokens.add();
        t.name = newstring(name);
        t.token = newstring(token);
        t.privilege = p;
        recheck();
    }
    COMMANDN(0, addhttptoken, addtoken, "sss");
    ICOMMAND(0, clearhttptokens, "", (), { tokens.shrink(0); recheck(); });

    // a token's digest, which an attacker learns nothing from comparing against, unlike the token
    static void tokendigest(char *dst, const char *token)
    {
        static const char hex[] = "0123456789abcdef";
        uchar digest[32];
        http::sha256((const uchar *)token, strlen(token), digest);
        loopi(32) { dst[i*2] = hex[digest[i]>>4]; dst[i*2+1] = hex[digest[i]&15]; }
        dst[64] = '\0';
    }

    static void endsession(session *s)
    {
        sessiontable.remove((const char *)s->digest);
        delete s;
    }

    // at most once a second unless forced, as each lookup checks its own Session's age
    static void cleansessions(bool force = false)
    {
        static int lastclean = 0;
        if(!force && lastclean && totalmillis - lastclean < 1000) return;
        lastclean = max(totalmillis, 1);
        int kept = 0;
        loopv(sessions)
        {
            if(totalmillis - sessions[i]->lastused > httpsessiontime) { endsession(sessions[i]); continue; }
            sessions[kept++] = sessions[i];
        }
        sessions.setsize(kept);
    }

    enum { SESSION_MADE = 0, SESSION_GIVEN, SESSION_FULL, SESSION_FULLREPORT }; // GIVEN: the one it already held, given back

    // a sign-in keeps one Session here, which it gets back when it asks again, so asking can't pile them up
    static int makesession(const char *signin, const char *name, int privilege, bool onmaster, char *token)
    {
        static int fullreported = 0;
        cleansessions(true);
        bool changed = false;
        int found = -1;
        loopv(sessions) if(sessions[i]->onmaster == onmaster && !strcmp(sessions[i]->signin, signin)) { found = i; break; }
        if(found < 0 && sessions.length() >= httpsessionmax)
        {
            // a flood of new accounts can't shut out the moderators who would deal with it
            int oldest = -1;
            if((privilege&PRIV_TYPE) >= PRIV_MODERATOR) loopv(sessions)
                if((sessions[i]->privilege&PRIV_TYPE) < PRIV_MODERATOR && (oldest < 0 || sessions[i]->lastused < sessions[oldest]->lastused)) oldest = i;
            bool report = !fullreported || totalmillis - fullreported >= httpsessionreport;
            if(report) fullreported = max(totalmillis, 1);
            if(oldest < 0) return report ? SESSION_FULLREPORT : SESSION_FULL;
            endsession(sessions.removeunordered(oldest));
            changed = true;
        }
        session *s = found >= 0 ? sessions[found] : NULL;
        if(!s)
        {
            s = sessions.add(new session);
            newtoken(s->token);
            tokendigest(s->digest, s->token);
            sessiontable[(const char *)s->digest] = s;
            copystring(s->signin, signin);
            s->onmaster = onmaster;
        }
        else if(s->privilege != privilege) changed = true;
        copystring(s->name, name);
        s->privilege = privilege;
        s->lastused = totalmillis;
        copystring(token, s->token, MAXSTRLEN);
        if(changed) recheck();
        return found >= 0 ? SESSION_GIVEN : SESSION_MADE;
    }

    static bool lookup(const char *token, int &privilege, char *handle, bool use = true)
    {
        if(!token || !*token) return false;
        loopv(tokens) if(sametoken(token, tokens[i].token))
        {
            privilege = tokens[i].privilege;
            copystring(handle, tokens[i].name, MAXSTRLEN);
            return true;
        }
        cleansessions();
        string digest;
        tokendigest(digest, token);
        session **found = sessiontable.access((const char *)digest);
        if(!found || totalmillis - (*found)->lastused > httpsessiontime || !sametoken(token, (*found)->token)) return false;
        session *s = *found;
        if(use) s->lastused = totalmillis;
        privilege = s->privilege;
        copystring(handle, s->name, MAXSTRLEN);
        return true;
    }

    // enemies and the environment's hazards are actors of the map, not anyone a viewer would follow
    static bool viewable(clientinfo *ci) { return ci && ci->actortype < A_ENEMY; }

    void writeclient(jsonwriter &w, const char *name, clientinfo *ci, int privilege = HTTP_PUBLIC)
    {
        w.beginobject(name);
        if(!ci) { w.num("cn", -1); w.endobject(); return; }
        string priv;
        privname(priv, ci->privilege);
        w.num("cn", ci->clientnum);
        w.str("name", ci->name);
        w.str("team", T_STR[clamp(ci->team, 0, T_MAX-1)]);
        w.boolean("bot", ci->actortype > A_PLAYER);
        if(ci->handle[0]) w.str("handle", ci->handle);
        w.str("privilege", priv);
        if(ci->privilege&PRIV_LOCAL) w.boolean("local", true);
        w.num("colour", ci->colours[0]); // the one chosen, which the privilege icon is drawn in, as the status's players have it
        w.endobject();
    }

    static string publishing = ""; // the event begin() last started, which publish() sends

    // events go to viewers from minpriv up to, but not including, belowpriv, who asked for them
    void publish(vector<char> &json, int minpriv = HTTP_PUBLIC, int belowpriv = INT_MAX)
    {
        if(relayfeed && minpriv <= HTTP_PUBLIC && httprelay >= 1 && http::feedwants(relayevents, publishing))
        {
            static const char head[] = "{\"relay\":\"event\",\"event\":";
            vector<char> msg;
            msg.put(head, sizeof(head)-1);
            msg.put(json.getbuf(), json.length());
            msg.add('}');
            masterlinksend(msg.getbuf(), msg.length());
        }
        if(subscribers.empty()) return;
        static vector<int> ids, relayed;
        ids.setsize(0);
        relayed.setsize(0);
        loopv(subscribers) if((subscribers[i].privilege&PRIV_TYPE) >= minpriv && (subscribers[i].privilege&PRIV_TYPE) < belowpriv && http::feedwants(subscribers[i].events, publishing))
        {
            // relayed viewers had public events from the master's fan-out above
            if(!subscribers[i].relayed) ids.add(subscribers[i].id);
            else if(minpriv > HTTP_PUBLIC && httprelay >= 2) relayed.add(subscribers[i].id);
        }
        if(ids.length()) http::wsbroadcast(ids, json.getbuf(), json.length());
        if(relayed.length()) tellrelayed(relayed, json.getbuf(), json.length());
    }

    // the Server list's status for this server, what the query reply has, sent over the link when it changes
    static vector<char> laststatus;
    static int laststatuscheck = 0, laststatusends = 0, laststateends = 0;
    static bool sendstatus = false;

    // player slots kept for the accounts the Matchmaking queue sent here, until each starts playing or its time runs out
    struct reservation
    {
        string handle;
        int expires; // totalmillis
    };
    vector<reservation> reservations;

    static reservation *findreservation(const char *handle)
    {
        if(!handle || !*handle) return NULL;
        loopv(reservations) if(!strcmp(reservations[i].handle, handle)) return &reservations[i];
        return NULL;
    }

    static bool playinghere(const char *handle)
    {
        loopv(clients) if(clients[i]->actortype == A_PLAYER && clients[i]->state != CS_SPECTATOR && !strcmp(clients[i]->handle, handle)) return true;
        return false;
    }

    // the slots kept for anyone but ci, as one kept for them is theirs to take; one whose account is playing here is in a
    // slot of its own by then, and those whose time ran out go, both changing the status the master hears
    int reserved(clientinfo *ci)
    {
        int n = 0;
        loopvrev(reservations)
        {
            reservation &r = reservations[i];
            if(totalmillis - r.expires >= 0 || playinghere(r.handle))
            {
                reservations.remove(i);
                continue;
            }
            if(!ci || !ci->handle[0] || strcmp(ci->handle, r.handle)) n++;
        }
        return n;
    }

    // the master popped these here: {"queue": "reserve", "handles": [...], "seconds": n}
    static void reserve(jsonvalue *v)
    {
        jsonvalue *handles = v->get("handles");
        int secs = clamp(v->getint("seconds"), 0, serverqueuereserve);
        if(!handles || handles->type != JSON_ARRAY || !secs) return;
        loopv(handles->items)
        {
            jsonvalue *h = handles->items[i];
            if(h->type != JSON_STRING || !h->str || !*h->str) continue;
            if(playinghere(h->str)) continue;
            reservation *r = findreservation(h->str);
            if(!r)
            {
                if(reservations.length() >= MAXCLIENTS) break;
                r = &reservations.add();
                copystring(r->handle, h->str);
            }
            r->expires = totalmillis + secs*1000;
        }
        sendstatus = true;
    }

    // the map's title and author, from the variables at the head of its file, read once for each map
    #define MAPINFO_SKIP 1024 // the most header past the universal one a map can have
    struct mapinfocache
    {
        int crc;
        string title, author;
    } mapinfo = { 0, "", "" };

    static bool mapinfoskip(stream *f, int len)
    {
        char buf[256];
        while(len > 0)
        {
            int n = min(len, int(sizeof(buf)));
            if(f->read(buf, n) != size_t(n)) return false;
            len -= n;
        }
        return true;
    }

    static void readmapinfo(stream *f)
    {
        char head[4];
        if(f->read(head, 4) != 4 || memcmp(head, "MAPZ", 4)) return;
        int version = f->getlil<int>(), headersize = f->getlil<int>();
        // version 43 has a header of its own size, later ones say how big theirs is
        int skip = version == 43 ? 36 : headersize - 12;
        if(version < 43 || skip < 0 || skip > MAPINFO_SKIP || !mapinfoskip(f, skip)) return;
        int numvars = f->getlil<int>();
        loopi(numvars)
        {
            if(f->end()) return; // the count is the file's word, so the file ending is what stops it
            int len = f->getlil<int>();
            if(!len) continue;
            string name;
            if(len < 0 || len >= MAXSTRLEN || f->read(name, len+1) != size_t(len+1)) return;
            name[len] = '\0';
            int type = f->getlil<int>();
            if(type == ID_VAR) f->getlil<int>();
            else if(type == ID_FVAR) f->getlil<float>();
            else if(type == ID_SVAR)
            {
                int vlen = f->getlil<int>();
                char *dst = !strcmp(name, "maptitle") ? mapinfo.title : (!strcmp(name, "mapauthor") ? mapinfo.author : NULL);
                if(vlen < 0 || vlen > (1<<20)) return;
                if(dst && vlen < MAXSTRLEN)
                {
                    string val;
                    if(f->read(val, vlen+1) != size_t(vlen+1)) return;
                    val[vlen] = '\0';
                    filterstring(dst, val, false, true, true, true, false, MAXSTRLEN-1);
                    if(mapinfo.title[0] && mapinfo.author[0]) return;
                }
                else if(!mapinfoskip(f, vlen+1)) return;
            }
            else return;
        }
    }

    static mapinfocache &getmapinfo()
    {
        stream *raw = smapcrc ? mapdata[SENDMAP_MPZ] : NULL;
        if(!raw) { mapinfo.crc = 0; mapinfo.title[0] = mapinfo.author[0] = '\0'; return mapinfo; }
        if(mapinfo.crc == smapcrc) return mapinfo;
        mapinfo.crc = smapcrc;
        mapinfo.title[0] = mapinfo.author[0] = '\0';
        // the same stream is sent to players who need the map, so it's left where it was
        stream::offset pos = raw->tell();
        raw->seek(0, SEEK_SET);
        stream *f = opengzfile(NULL, "rb", raw);
        if(f) { readmapinfo(f); delete f; }
        raw->seek(pos, SEEK_SET);
        return mapinfo;
    }

    // the map's preview, when the server has the map's files; players who loaded it from elsewhere have one of their own
    static bool hasmapshot() { return smapcrc && mapdata[SENDMAP_MPZ] && mapdata[SENDMAP_PNG]; }

    static void writemapinfo(jsonwriter &w)
    {
        mapinfocache &m = getmapinfo();
        if(m.title[0]) w.str("maptitle", m.title);
        if(m.author[0]) w.str("mapauthor", m.author);
        if(hasmapshot()) w.num("mapcrc", double(uint(smapcrc)));
    }

    struct matchresult;
    static vector<matchresult *> matches;
    static void writematch(jsonwriter &w, const char *name, matchresult &m, int maxplayers);

    // what the operator wrote about the server: its web address, only when it's one a browser can safely open, and its message of the day as plain text
    static void writeabout(jsonwriter &w)
    {
        const char *url = G(serverurl);
        bool safe = (!strncmp(url, "http://", 7) && url[7]) || (!strncmp(url, "https://", 8) && url[8]);
        for(const char *c = url; safe && *c; c++) if(uchar(*c) <= ' ' || uchar(*c) >= 0x7F || *c == '"' || *c == '<' || *c == '>' || *c == '\\') safe = false;
        if(safe) w.str("url", url);
        if(*G(servermotd))
        {
            string motd;
            filterstring(motd, G(servermotd), true, true, true, false);
            if(motd[0]) w.str("motd", motd);
        }
    }

    enum
    {
        STATUS_INC_MAP    = 1 << 0,
        STATUS_INC_VARS   = 1 << 1,
        STATUS_INC_CONFIG = 1 << 2,
        STATUS_INC_IPS    = 1 << 3,
        STATUS_INC_PUBLIC = STATUS_INC_MAP | STATUS_INC_VARS | STATUS_INC_CONFIG,
        STATUS_INC_ALL    = STATUS_INC_PUBLIC | STATUS_INC_IPS
    };

    static int parseinclude(const char *s, int priv)
    {
        if(!s || !*s) return 0;
        int mask = 0;
        while(*s)
        {
            while(*s == ',' || *s == ' ' || *s == '\t') s++;
            if(!*s) break;
            const char *start = s;
            while(*s && *s != ',' && *s != ' ' && *s != '\t') s++;
            int len = int(s - start);
            if(len == 3 && !strncmp(start, "map", 3)) mask |= STATUS_INC_MAP;
            else if(len == 4 && !strncmp(start, "vars", 4)) mask |= STATUS_INC_VARS;
            else if(len == 6 && !strncmp(start, "config", 6)) mask |= STATUS_INC_CONFIG;
            else if(len == 3 && !strncmp(start, "ips", 3)) { if(priv >= G(iphostlock)) mask |= STATUS_INC_IPS; }
            else if(len == 3 && !strncmp(start, "all", 3)) mask |= STATUS_INC_PUBLIC | (priv >= G(iphostlock) ? STATUS_INC_IPS : 0);
        }
        return mask;
    }

    static bool modvarsort(ident *a, ident *b) { return strcmp(a->name, b->name) < 0; }

    static void writemods(jsonwriter &w)
    {
        static vector<ident *> mods;
        mods.setsize(0);
        enumerate(idents, ident, id,
        {
            if(!(id.flags&IDF_SERVER) || !(id.flags&IDF_GAMEMOD) || (id.flags&IDF_READONLY)) continue;
            bool changed = false;
            switch(id.type)
            {
                case ID_VAR: changed = *id.storage.i != id.bin.i; break;
                case ID_FVAR: changed = *id.storage.f != id.bin.f; break;
                case ID_SVAR: changed = strcmp(*id.storage.s, id.bin.s) != 0; break;
                default: break;
            }
            if(changed) mods.add(&id);
        });
        mods.sort(modvarsort);
        w.beginobject("mods");
        int cap = min(mods.length(), 256);
        loopi(cap)
        {
            ident &id = *mods[i];
            const char *name = !strncmp(id.name, "sv_", 3) ? id.name + 3 : id.name;
            switch(id.type)
            {
                case ID_VAR: w.num(name, *id.storage.i); break;
                case ID_FVAR: w.num(name, double(*id.storage.f)); break;
                case ID_SVAR: w.str(name, *id.storage.s ? *id.storage.s : ""); break;
                default: break;
            }
        }
        w.endobject();
    }

    static void writeconfig(jsonwriter &w, int uptime)
    {
        w.beginobject("config");
        if(uptime >= 0) w.num("uptime", uptime);
        w.boolean("password", serverpass[0] != '\0');
        w.num("open", G(serveropen));
        w.num("connectlock", G(connectlock));
        w.num("editlock", G(editlock));
        w.num("varslock", G(varslock));
        w.endobject();
    }

    static void writemapextra(jsonwriter &w)
    {
        if(smapcrc) w.num("mapfilecrc", double(uint(smapcrc)));
        if(mapdata[SENDMAP_MPZ])
        {
            stream::offset sz = mapdata[SENDMAP_MPZ]->size();
            if(sz >= 0) w.num("mapsize", double(sz));
        }
    }

    static void writestatus(jsonwriter &w, int ends, int stateends, int inc = STATUS_INC_ALL, int uptime = -1)
    {
        static vector<clientinfo *> named;
        named.setsize(0);
        loopv(clients) if(clients[i]->clientnum >= 0 && clients[i]->name[0] && clients[i]->actortype == A_PLAYER) named.add(clients[i]);
        named.sort(querysort);
        w.beginobject();
        w.num("gameversion", VERSION_GAME);
        w.str("map", smapname);
        writemapinfo(w);
        if(inc & STATUS_INC_MAP) writemapextra(w);
        w.num("modeid", gamemode);
        w.num("mutators", mutators);
        w.num("ends", double(ends));
        w.num("maxplayers", maxslots());
        w.num("playerslots", G(serverclients));
        w.num("reserved", reserved(NULL));
        w.num("connections", freeconnections());
        w.num("mastermode", serverpass[0] || G(connectlock) ? MASTERMODE_PASSWORD : (m_local(gamemode) ? MASTERMODE_PRIVATE : mastermode));
        w.num("gamevars", numgamevars);
        w.num("gamemods", numgamemods);
        w.num("mapvariant", smapvariant);
        w.num("aiskill", G(aiskill));
        w.num("aibots", G(aibots));
        w.num("timelimit", m_play(gamemode) ? m_timelimit(gamemode, mutators) : 0);
        if(inc & STATUS_INC_VARS) writemods(w);
        if(inc & STATUS_INC_CONFIG) writeconfig(w, uptime);
        w.beginarray("build");
        w.num(NULL, versionmajor);
        w.num(NULL, versionminor);
        w.num(NULL, versionpatch);
        w.num(NULL, versionplatform);
        w.num(NULL, versionarch);
        w.endarray();
        w.num("state", gamestate);
        w.num("stateends", double(stateends));
        w.num("spectators", numspectators());
        w.num("bots", numclients(-1, false, A_BOT));
        writeabout(w);
        if(matches.length()) writematch(w, "lastmatch", *matches.last(), httpmatchstatus);
        w.beginarray("players");
        // plain, with what the client decorates them by as fields of their own; the chosen colour, as the one shown falls back to the weapon's and would change with it
        loopv(named)
        {
            clientinfo *ci = named[i];
            string priv;
            privname(priv, ci->privilege);
            w.beginobject();
            w.num("cn", ci->clientnum);
            w.str("name", ci->name);
            if(ci->handle[0]) w.str("handle", ci->handle);
            w.str("team", T_STR[clamp(ci->team, 0, T_MAX-1)]);
            w.str("privilege", priv);
            if(ci->privilege&PRIV_LOCAL) w.boolean("local", true);
            if(ci->state == CS_SPECTATOR) w.boolean("spectator", true);
            w.num("colour", ci->colours[0]);
            if(inc & STATUS_INC_IPS)
            {
                const char *ip = gethostip(ci->clientnum);
                if(ip && *ip) w.str("ip", ip);
            }
            w.endobject();
        }
        w.endarray();
        w.endobject();
    }

    // end times are unix seconds and drift by a second now and then, which isn't worth telling every viewer about
    void checkstatus()
    {
        if(!masterlinked() || (!sendstatus && totalmillis - laststatuscheck < 1000)) return;
        laststatuscheck = totalmillis;
        int now = int(time(NULL)), ends = timeremaining >= 0 ? now + timeremaining/1000 : -1, stateends = now + timeleft()/1000;
        vector<char> body;
        jsonwriter b(body);
        // master link is treated as Founder, so it gets all status groups; uptime is left out of the diff check so it doesn't push every second
        writestatus(b, 0, 0, STATUS_INC_ALL, -1);
        // the time left stands still outside play, and a state without a timer ends now, so those move with the clock without being a change
        bool playing = gamestate == G_S_PLAYING || gamestate == G_S_OVERTIME,
             endsheld = !playing || abs(ends - laststatusends) <= 2,
             stateheld = abs(stateends - laststateends) <= 2 || (stateends <= now && laststateends <= now);
        if(!sendstatus && endsheld && stateheld && body.length() == laststatus.length() && !memcmp(body.getbuf(), laststatus.getbuf(), body.length())) return;
        sendstatus = false;
        laststatusends = ends;
        laststateends = stateends;
        laststatus = body;
        vector<char> full, msg;
        jsonwriter f(full), w(msg);
        writestatus(f, ends, stateends, STATUS_INC_ALL, int(totalmillis / 1000));
        w.beginobject();
        w.raw("status", full.getbuf(), full.length());
        w.num("time", double(now)); // our clock, which the master moves the status's times off onto its own
        w.endobject();
        masterlinksend(msg.getbuf(), msg.length());
    }

    // only over the link, older masters answer anything unknown with an error
    void sendwebapi()
    {
        if(!masterlinked()) return;
        const char *fp = http::fingerprint();
        requestmasterf("webapi %d %d %s %d 1\n", http::serverport(), httprelay, *fp ? fp : "-", httpbridge); // 1: Sessions the master vouches for are taken
    }

    void registered()
    {
        if(!masterlinked()) return;
        relayfeed = false; // the master asks again if it has viewers
        relayevents[0] = '\0';
        loopvrev(subscribers) if(subscribers[i].relayed) subscribers.remove(i);
        sendwebapi();
        sendstatus = true;
    }

    bool wanted()
    {
        return subscribers.length() || relayfeed;
    }

    // for events worth working out only when someone asked for them
    static bool wanted(const char *event)
    {
        if(relayfeed && httprelay >= 1 && http::feedwants(relayevents, event)) return true;
        loopv(subscribers) if(http::feedwants(subscribers[i].events, event)) return true;
        return false;
    }

    static void begin(jsonwriter &w, const char *event)
    {
        copystring(publishing, event);
        w.beginobject();
        w.str("event", event);
        w.num("time", double(time(NULL)));
    }

    void join(clientinfo *ci)
    {
        if(!wanted() || !viewable(ci)) return;
        vector<char> buf;
        jsonwriter w(buf);
        begin(w, "join");
        writeclient(w, "client", ci);
        w.num("players", numclients(-1, false, A_PLAYER)); // everyone on now, spectators too
        w.endobject();
        publish(buf);
    }

    void leave(clientinfo *ci, int reason)
    {
        if(!wanted() || !viewable(ci)) return;
        vector<char> buf;
        jsonwriter w(buf);
        begin(w, "leave");
        writeclient(w, "client", ci);
        if(reason > DISC_NONE && reason < DISC_NUM) w.str("reason", disc_reasons[reason]);
        w.num("players", numclients(ci->clientnum, false, A_PLAYER)); // everyone still on, spectators too
        w.endobject();
        publish(buf);
    }

    void team(clientinfo *ci)
    {
        if(!wanted() || !viewable(ci)) return;
        vector<char> buf;
        jsonwriter w(buf);
        begin(w, "team");
        writeclient(w, "client", ci);
        w.endobject();
        publish(buf);
    }

    // a game line another event already carries, kept off the feed while it is sent to the players
    bool quietlog = false;

    // a player signed in to an account, which takes the place of the game's line saying so, keeping that line as its text
    bool identify(clientinfo *ci, const char *text)
    {
        if(!wanted() || !viewable(ci) || !ci->connected) return false;
        vector<char> buf;
        jsonwriter w(buf);
        begin(w, "identify");
        writeclient(w, "client", ci);
        string filtered;
        filterstring(filtered, text, true, true, true, false);
        w.str("text", filtered);
        w.endobject();
        publish(buf);
        return true;
    }

    void frag(clientinfo *victim, clientinfo *killer, int weap, int flags)
    {
        // a hazard's victims are already announced by the game's own lines
        if(!wanted() || !viewable(victim) || (killer && !viewable(killer))) return;
        vector<char> buf;
        jsonwriter w(buf);
        begin(w, victim == killer ? "suicide" : "frag");
        writeclient(w, "victim", victim);
        if(killer && killer != victim) writeclient(w, "killer", killer);
        if(isweap(weap))
        {
            w.str("weapon", W_STR[weap]);
            w.str("weaponname", W(weap, longname)); // as this server names it, which a game mod may change
        }
        w.num("flags", flags);
        w.endobject();
        publish(buf);
    }

    void chat(clientinfo *ci, const char *text, int flags)
    {
        if(!wanted() || !httpfeedchat || flags&(SAY_TEAM|SAY_WHISPER)) return;
        vector<char> buf;
        jsonwriter w(buf);
        begin(w, flags&SAY_ACTION ? "action" : "chat");
        writeclient(w, "client", ci);
        string filtered;
        filterstring(filtered, text, true, true, true, false);
        w.str("text", filtered);
        w.endobject();
        publish(buf);
    }

    // chat sent over the Web API, from a web user or someone outside the game they bridge rather than a client
    void webchat(const char *handle, const char *from, const char *via, int privilege, const char *text, bool action, const char *account = "")
    {
        if(!wanted() || !httpfeedchat) return;
        vector<char> buf;
        jsonwriter w(buf);
        begin(w, action ? "action" : "chat");
        string priv;
        privname(priv, privilege);
        w.beginobject("client");
        w.num("cn", -1);
        w.str("name", from);
        if(*handle) w.str("handle", handle);
        w.str("privilege", priv);
        if(privilege&PRIV_LOCAL) w.boolean("local", true);
        w.boolean("web", true);
        w.str("via", via);
        if(*account) w.str("account", account);
        w.endobject();
        w.str("text", text);
        w.endobject();
        publish(buf);
    }

    void mapchange()
    {
        if(!wanted()) return;
        vector<char> buf;
        jsonwriter w(buf);
        begin(w, "map");
        w.str("map", smapname);
        string mode;
        filterstring(mode, gamename(gamemode, mutators), true, true, true, false);
        w.str("mode", mode);
        w.num("modeid", gamemode);
        w.num("mutators", mutators);
        w.num("mapvariant", smapvariant);
        w.num("aiskill", G(aiskill));
        w.num("aibots", G(aibots));
        w.num("timelimit", m_play(gamemode) ? m_timelimit(gamemode, mutators) : 0);
        w.endobject();
        publish(buf);
    }

    static int maskbits(uint netmask)
    {
        uint mask = ENET_NET_TO_HOST_32(netmask);
        int bits = 0;
        while(bits < 32 && (mask & (0x80000000U >> bits))) bits++;
        return bits;
    }

    // seen by those who may see that type of entry, with the address for those who may also see addresses
    void controlchanged(const ipinfo &c, bool added, const char *by)
    {
        if(!wanted() || c.type < 0 || c.type >= ipinfo::SYNCTYPES) return;
        int minpriv = max(controllock(c.type), int(HTTP_PUBLIC)+1), iplevel = max(minpriv, G(iphostlock));
        loopk(2)
        {
            vector<char> buf;
            jsonwriter w(buf);
            begin(w, "control");
            w.str("action", added ? "add" : "remove");
            w.str("type", controlname(c.type));
            w.num("id", c.id);
            if(c.name[0]) w.str("name", c.name);
            if(c.reason && *c.reason) w.str("reason", c.reason);
            if(by && *by) w.str("by", by);
            if(k)
            {
                string ip;
                ENetAddress a;
                a.host = c.ip;
                if(enet_address_get_host_ip(&a, ip, sizeof(ip)) >= 0) w.str("ip", ip);
                int bits = maskbits(c.mask);
                if(bits < 32) w.num("mask", bits);
            }
            w.endobject();
            if(k) publish(buf, iplevel);
            else publish(buf, minpriv, iplevel);
        }
    }

    // broadcast game log lines, those every player sees anyway
    void gamelogged(gamelog &log)
    {
        if(!wanted() || quietlog) return;
        int tid = log.findlistinfo("args");
        if(!log.lists.inrange(tid)) return;
        vector<gamelog::info> &args = log.lists[tid].infos;
        int target = gamelog::findinfo(args, "target");
        if(args.inrange(target) && args[target].getint() >= 0) return;
        vector<char> buf;
        jsonwriter w(buf);
        int type = gamelog::findinfo(args, "type");
        begin(w, args.inrange(type) ? args[type].getstr() : "log");
        loopv(args)
        {
            gamelog::info &n = args[i];
            if(!strcmp(n.name, "type") || !strcmp(n.name, "target") || !strcmp(n.name, "flags") || !strcmp(n.name, "relay") || !strcmp(n.name, "health") ||
               !strcmp(n.name, "colour") || !strcmp(n.name, "concol") || !strcmp(n.name, "sound")) continue;
            if(!strcmp(n.name, "console"))
            {
                string text;
                filterstring(text, n.getstr(), true, true, true, false);
                w.str("text", text);
                continue;
            }
            switch(n.type)
            {
                case VAL_INT: w.num(n.name, n.i); break;
                case VAL_FLOAT: w.num(n.name, double(n.f)); break;
                case VAL_STR: case VAL_CSTR: w.str(n.name, n.s); break;
                default: break;
            }
        }
        loopv(log.tags)
        {
            gamelog::taginfo &t = log.tags[i];
            w.beginarray(t.name);
            loopvj(t.groups)
            {
                vector<gamelog::info> &infos = t.groups[j].infos;
                w.beginobject();
                loopvk(infos)
                {
                    gamelog::info &n = infos[k];
                    if(strcmp(n.name, "clientnum") && strcmp(n.name, "name") && strcmp(n.name, "team") && strcmp(n.name, "actortype") && strcmp(n.name, "privilege")) continue;
                    if(!strcmp(n.name, "team") && n.type == VAL_INT) { w.str("team", T_STR[clamp(n.i, 0, T_MAX-1)]); continue; }
                    if(!strcmp(n.name, "clientnum") && n.type == VAL_INT) { w.num("cn", n.i); continue; }
                    switch(n.type)
                    {
                        case VAL_INT: w.num(n.name, n.i); break;
                        case VAL_FLOAT: w.num(n.name, double(n.f)); break;
                        case VAL_STR: case VAL_CSTR: w.str(n.name, n.s); break;
                        default: break;
                    }
                }
                w.endobject();
            }
            w.endarray();
        }
        w.endobject();
        publish(buf);
    }

    // scores change in many places in every mode, so compare them once a second
    struct scoreseen
    {
        int cn, points, frags, deaths;
    };
    static vector<scoreseen> lastscores;
    static int lastteamscores[T_MAX], lastscorecheck = 0;

    static int lastrecheck = 0;

    void checkscores()
    {
        if(totalmillis - lastrecheck >= 10000) { lastrecheck = totalmillis; recheck(); }
        if(!wanted() || totalmillis - lastscorecheck < 1000) return;
        lastscorecheck = totalmillis;
        vector<char> buf;
        jsonwriter w(buf);
        bool changed = false;
        begin(w, "score");
        if(m_team(gamemode, mutators))
        {
            w.beginarray("teams");
            loopv(scores)
            {
                score &ts = scores[i];
                if(ts.team < T_FIRST || ts.team > T_LAST) continue;
                if(lastteamscores[ts.team] != ts.total) { lastteamscores[ts.team] = ts.total; changed = true; }
                w.beginobject();
                w.str("team", T_STR[ts.team]);
                w.num("score", ts.total);
                w.endobject();
            }
            w.endarray();
        }
        w.beginarray("players");
        int count = 0;
        loopv(clients)
        {
            clientinfo *ci = clients[i];
            if(!viewable(ci)) continue;
            scoreseen *seen = NULL;
            loopvj(lastscores) if(lastscores[j].cn == ci->clientnum) { seen = &lastscores[j]; break; }
            if(seen && seen->points == ci->points && seen->frags == ci->frags && seen->deaths == ci->deaths) continue;
            if(!seen) { seen = &lastscores.add(); seen->cn = ci->clientnum; }
            seen->points = ci->points;
            seen->frags = ci->frags;
            seen->deaths = ci->deaths;
            w.beginobject();
            w.num("cn", ci->clientnum);
            w.num("points", ci->points);
            w.num("frags", ci->frags);
            w.num("deaths", ci->deaths);
            w.endobject();
            count++;
        }
        w.endarray();
        w.endobject();
        loopvrev(lastscores)
        {
            bool found = false;
            loopvj(clients) if(clients[j]->clientnum == lastscores[i].cn) { found = true; break; }
            if(!found) lastscores.remove(i);
        }
        if(changed || count) publish(buf);
    }

    // pings shift a little with every pong and matter little, so they go every httppingcheck to the viewers who asked
    VAR(0, httppingcheck, 1000, 30000, VAR_MAX); // how often players' pings are sent to viewers of the Event feed who asked for them
    struct pingseen
    {
        int cn, ping;
    };
    static vector<pingseen> lastpings;
    static int lastpingcheck = 0;

    // every player when all, else those whose ping changed since the last, which are then remembered
    static int writepings(vector<char> &buf, bool all)
    {
        jsonwriter w(buf);
        begin(w, "ping");
        w.beginarray("players");
        int count = 0;
        loopv(clients)
        {
            clientinfo *ci = clients[i];
            if(!viewable(ci)) continue;
            if(!all)
            {
                pingseen *seen = NULL;
                loopvj(lastpings) if(lastpings[j].cn == ci->clientnum) { seen = &lastpings[j]; break; }
                if(seen && seen->ping == ci->ping) continue;
                if(!seen) { seen = &lastpings.add(); seen->cn = ci->clientnum; }
                seen->ping = ci->ping;
            }
            w.beginobject();
            w.num("cn", ci->clientnum);
            w.num("ping", ci->ping);
            w.endobject();
            count++;
        }
        w.endarray();
        w.endobject();
        return count;
    }

    void checkpings()
    {
        if(totalmillis - lastpingcheck < httppingcheck) return;
        lastpingcheck = totalmillis;
        if(!wanted("ping")) { lastpings.shrink(0); return; }
        vector<char> buf;
        int count = writepings(buf, false);
        loopvrev(lastpings)
        {
            bool found = false;
            loopvj(clients) if(clients[j]->clientnum == lastpings[i].cn) { found = true; break; }
            if(!found) lastpings.remove(i);
        }
        if(count) publish(buf);
    }

    // the results of the last few matches, kept until the server stops
    struct matchplayer
    {
        string name, handle;
        int cn, team, points, frags, deaths, cptime, privilege, colour;
        bool bot;
    };
    struct matchteam
    {
        int team, score;
    };
    struct matchresult
    {
        int ended, duration, modeid, mutators;
        bool timed, draw;
        string map, maptitle;
        vector<matchteam> teams;
        vector<matchplayer> players;
    };

    // best first, as the scoreboard has them; a timed speedrun's best is the shortest time, and no time at all is last
    static bool timedbetter(int a, int b) { return a > 0 && (b <= 0 || a < b); }

    static bool matchplayersort(const matchplayer &a, const matchplayer &b)
    {
        if(m_sr_timed(gamemode, mutators))
        {
            if(timedbetter(a.cptime, b.cptime)) return true;
            if(timedbetter(b.cptime, a.cptime)) return false;
        }
        if(a.points != b.points) return a.points > b.points;
        if(!m_speedrun(gamemode) && a.frags != b.frags) return a.frags > b.frags;
        return strcmp(a.name, b.name) < 0;
    }

    static bool matchteamsort(const matchteam &a, const matchteam &b)
    {
        if(m_sr_timed(gamemode, mutators))
        {
            if(timedbetter(a.score, b.score)) return true;
            if(timedbetter(b.score, a.score)) return false;
        }
        else if(a.score != b.score) return a.score > b.score;
        return a.team < b.team;
    }

    static void writematch(jsonwriter &w, const char *name, matchresult &m, int maxplayers)
    {
        w.beginobject(name);
        w.num("ended", double(m.ended));
        w.num("duration", m.duration);
        w.str("map", m.map);
        if(m.maptitle[0]) w.str("maptitle", m.maptitle);
        w.num("modeid", m.modeid);
        w.num("mutators", m.mutators);
        if(m.timed) w.boolean("timed", true);
        if(m.draw) w.boolean("draw", true);
        if(m.teams.length())
        {
            w.beginarray("teams");
            loopv(m.teams)
            {
                w.beginobject();
                w.str("team", T_STR[clamp(m.teams[i].team, 0, T_MAX-1)]);
                w.num("score", m.teams[i].score);
                w.endobject();
            }
            w.endarray();
        }
        w.beginarray("players");
        loopv(m.players)
        {
            if(i >= maxplayers) break;
            matchplayer &p = m.players[i];
            w.beginobject();
            w.str("name", p.name);
            if(p.handle[0]) w.str("handle", p.handle);
            if(m.teams.length()) w.str("team", T_STR[clamp(p.team, 0, T_MAX-1)]);
            w.num("points", m.timed ? p.cptime : p.points);
            w.num("frags", p.frags);
            w.num("deaths", p.deaths);
            if(p.bot) w.boolean("bot", true);
            string priv;
            privname(priv, p.privilege);
            w.str("privilege", priv);
            if(p.privilege&PRIV_LOCAL) w.boolean("local", true);
            w.num("colour", p.colour);
            w.endobject();
        }
        w.endarray();
        w.endobject();
    }

    // when play stops with a winner, which a demo, editing, or a match nobody played in has none of
    void matchended()
    {
        if(!httpmatches || m_demo(gamemode) || m_edit(gamemode)) return;
        bool played = false;
        loopv(clients) if(clients[i]->actortype == A_PLAYER && clients[i]->state != CS_SPECTATOR) { played = true; break; }
        if(!played) return;
        matchresult *m = new matchresult;
        m->ended = int(time(NULL));
        m->duration = gamemillis/1000;
        m->modeid = gamemode;
        m->mutators = mutators;
        m->timed = m_sr_timed(gamemode, mutators);
        copystring(m->map, smapname);
        copystring(m->maptitle, getmapinfo().title);
        if(m_team(gamemode, mutators))
        {
            loopi(numteams(gamemode, mutators))
            {
                matchteam &t = m->teams.add();
                t.team = i+T_FIRST;
                t.score = teamscore(t.team).total;
            }
            m->teams.sort(matchteamsort);
        }
        loopv(clients)
        {
            clientinfo *ci = clients[i];
            if(ci->actortype >= A_ENEMY || ci->state == CS_SPECTATOR || !ci->name[0]) continue;
            matchplayer &p = m->players.add();
            copystring(p.name, ci->name);
            copystring(p.handle, ci->handle);
            p.cn = ci->clientnum;
            p.team = ci->team;
            p.points = ci->points;
            p.frags = ci->frags;
            p.deaths = ci->deaths;
            p.cptime = ci->cptime;
            p.bot = ci->actortype > A_PLAYER;
            p.privilege = ci->privilege;
            p.colour = ci->colours[0];
        }
        m->players.sort(matchplayersort);
        if(m->teams.length() >= 2) m->draw = m->teams[0].score == m->teams[1].score;
        else if(!m->teams.length() && m->players.length() >= 2)
        {
            matchplayer &a = m->players[0], &b = m->players[1];
            m->draw = m->timed ? a.cptime == b.cptime : a.points == b.points;
        }
        else m->draw = false;
        matches.add(m);
        while(matches.length() > httpmatches) delete matches.remove(0);
        sendstatus = true;
        if(!wanted()) return;
        vector<char> buf;
        jsonwriter w(buf);
        begin(w, "result");
        writematch(w, "match", *m, m->players.length());
        w.endobject();
        publish(buf);
    }

    void routematches(httprequest &req, httpresponse &res)
    {
        vector<char> buf;
        jsonwriter w(buf);
        w.beginarray();
        loopvrev(matches) writematch(w, NULL, *matches[i], matches[i]->players.length());
        w.endarray();
        res.json(buf.getbuf(), buf.length());
    }

    // a flag or ball: who carries it, or whether it lies dropped or waits at home
    void writeaffinity(jsonwriter &w, int owner, bool dropped)
    {
        clientinfo *ci = owner >= 0 ? (clientinfo *)getinfo(owner) : NULL;
        w.str("state", ci ? "taken" : (dropped ? "dropped" : "home"));
        if(ci) writeclient(w, "carrier", ci);
    }

    static void writeobjectives(jsonwriter &w)
    {
        if(smode && gs_playing(gamestate)) smode->objectives(w);
    }

    // they change as players move, so like scores they're compared once a second
    static vector<char> lastobjectives;
    static int lastobjectivecheck = 0;

    void checkobjectives()
    {
        if(!wanted() || totalmillis - lastobjectivecheck < 1000) return;
        lastobjectivecheck = totalmillis;
        if(!smode) { lastobjectives.setsize(0); return; } // a mode without any, and the next one's are all news
        vector<char> body;
        jsonwriter b(body);
        b.beginobject();
        writeobjectives(b);
        b.endobject();
        if(body.length() == lastobjectives.length() && !memcmp(body.getbuf(), lastobjectives.getbuf(), body.length())) return;
        lastobjectives = body;
        vector<char> buf;
        jsonwriter w(buf);
        begin(w, "objectives");
        writeobjectives(w);
        w.endobject();
        publish(buf);
    }

    void routeobjectives(httprequest &req, httpresponse &res)
    {
        vector<char> buf;
        jsonwriter w(buf);
        w.beginobject();
        writeobjectives(w);
        w.endobject();
        res.json(buf.getbuf(), buf.length());
    }

    static void autherror(subscriber &sub, const char *err)
    {
        vector<char> buf;
        jsonwriter w(buf);
        w.beginobject();
        w.str("event", "auth");
        w.str("error", err);
        w.endobject();
        tell(sub, buf.getbuf(), buf.length());
    }

    static void authorised(subscriber &sub, int priv, const char *handle, const char *token = NULL)
    {
        sub.privilege = priv;
        copystring(sub.handle, handle);
        copystring(sub.token, token ? token : "");
        string name;
        privname(name, priv);
        vector<char> buf;
        jsonwriter w(buf);
        w.beginobject();
        w.str("event", "auth");
        w.str("privilege", name);
        if(priv&PRIV_LOCAL) w.boolean("local", true);
        if(handle && *handle) w.str("name", handle);
        w.endobject();
        tell(sub, buf.getbuf(), buf.length());
    }

    // a socket keeps what its token gave it only while the token stands
    static void recheck()
    {
        cleansessions(true);
        loopv(subscribers)
        {
            subscriber &sub = subscribers[i];
            if(!sub.token[0]) continue;
            int priv = HTTP_PUBLIC;
            string handle;
            if(!lookup(sub.token, priv, handle, false)) { authorised(sub, HTTP_PUBLIC, ""); continue; }
            if(priv != sub.privilege) authorised(sub, priv, handle, sub.token);
        }
        if(master::masterserver) master::recheckviewers(); // and the master's live list holds sockets of its own
    }

    static void signin(subscriber &sub, const char *token)
    {
        int priv = HTTP_PUBLIC;
        string handle;
        if(authblocked(sub.ip)) autherror(sub, "too many failed attempts, try again in a minute");
        else if(lookup(token, priv, handle)) authorised(sub, priv, handle, token);
        else { authfailed(sub.ip); autherror(sub, "unknown token"); }
    }

    // browsers can't send headers on a WebSocket, so a viewer raises what it sees with {"token": "..."}, a Session the master vouched for
    void routesay(httprequest &req, httpresponse &res);

    // chat from the feed, under POST /say's rules for the standing the feed signed in with, answered with a said event
    static void feedsay(subscriber &sub, jsonvalue *v)
    {
        httprequest req;
        req.ip = sub.ip;
        req.privilege = max(sub.privilege&PRIV_TYPE, int(HTTP_PUBLIC));
        req.privlocal = (sub.privilege&PRIV_LOCAL) != 0;
        req.handle = newstring(sub.handle);
        copystring(req.addr, sub.addr);
        vector<char> body;
        jsonwriter bw(body);
        bw.beginobject();
        bw.utf8("text", v->getstr("say", ""));
        bw.boolean("action", v->getbool("action"));
        bw.endobject();
        req.body.put(body.getbuf(), body.length());
        httpresponse res;
        routesay(req, res);
        vector<char> buf;
        jsonwriter w(buf);
        w.beginobject();
        w.str("event", "said");
        jsonvalue *r = res.body.length() ? json::parse(res.body.getbuf(), res.body.length()) : NULL;
        if(res.status != 200)
        {
            w.num("status", res.status);
            w.utf8("error", r ? r->getstr("error", "") : "");
        }
        else
        {
            w.boolean("ok", true);
            if(r && r->get("cut")) w.num("cut", r->getint("cut"));
        }
        DELETEP(r);
        if(v->get("id")) w.value("id", v->get("id")); // so a sender can match the answer to its message
        w.endobject();
        tell(sub, buf.getbuf(), buf.length());
    }

    static void viewermessage(subscriber &sub, const char *data, int len)
    {
        jsonvalue *say = len && data[0] == '{' ? json::parse(data, len) : NULL;
        if(say && say->type == JSON_OBJECT && say->get("say")) { feedsay(sub, say); delete say; return; }
        DELETEP(say);
        if(sub.relayed && httprelay < 2) { autherror(sub, "this server doesn't allow signing in through the relay"); return; }
        // what a signed in viewer is sent, addresses among it, mustn't cross in the clear
        if(!sub.secure) { autherror(sub, "signing in on the Event feed needs wss://, localhost or a trusted proxy"); return; }
        jsonvalue *v = json::parse(data, len);
        if(!v) return;
        const char *token = v->getstr("token");
        if(token) signin(sub, token);
        // an answer to a challenge could have been passed on from somewhere else, so only the master's word counts
        else if(v->get("name") || v->get("answer")) autherror(sub, "sign in with a session from the master's POST /api/v1/signin/session");
        delete v;
    }

    static void addsub(int id, bool relayed, bool secure, uint ip, const char *addr, const char *events, int privilege = HTTP_PUBLIC, const char *handle = "", const char *token = "")
    {
        subscriber &s = subscribers.add();
        http::feedfilter(s.events, events);
        s.id = id;
        s.relayed = relayed;
        s.secure = secure;
        s.privilege = privilege;
        s.ip = ip;
        copystring(s.handle, handle);
        copystring(s.addr, addr);
        copystring(s.token, privilege > HTTP_PUBLIC ? token : "");
        lastscores.shrink(0);
        memset(lastteamscores, -1, sizeof(lastteamscores));
        // its first ping lists everyone, sent to it alone so the others keep to every httppingcheck
        if(http::feedwants(s.events, "ping"))
        {
            vector<char> buf;
            if(writepings(buf, true)) tell(s, buf.getbuf(), buf.length());
        }
    }

    static void dropsub(int id, bool relayed)
    {
        loopv(subscribers) if(subscribers[i].id == id && subscribers[i].relayed == relayed) { subscribers.remove(i); break; }
    }

    void feedevent(httpwsevent &e, void *ctx)
    {
        switch(e.type)
        {
            case WSEV_OPEN:
                if(e.req) addsub(e.id, false, http::securereq(*e.req), e.req->ip, e.req->addr, e.req->var("events"), reqpriv(*e.req), e.req->handle ? e.req->handle : "", e.req->token ? e.req->token : "");
                else addsub(e.id, false, false, 0, "", NULL);
                break;
            case WSEV_CLOSE: dropsub(e.id, false); break;
            case WSEV_MESSAGE:
            {
                subscriber *sub = findsub(e.id, false);
                if(sub) viewermessage(*sub, e.data, e.len);
                break;
            }
        }
    }

    // a Session for an account the master vouches for from one of its remembered sign-ins, its token going back over the encrypted link
    void vouch(uint id, const char *signin, const char *name, const char *flags)
    {
        if(!masterlinksecure()) { requestmasterf("failvouch %u \"this server's link to the master isn't encrypted\"\n", id); return; }
        if(!signin || !*signin || strpbrk(signin, " \t\"") || !name || !*name || strpbrk(name, " \t\"")) { requestmasterf("failvouch %u \"bad request\"\n", id); return; }
        int n = parsepriv(flags);
        loopvj(localops) if(!strcmp(localops[j].name, name))
        {
            int o = localpriv(localops[j].flags);
            if(o > (n&PRIV_TYPE)) n = o|PRIV_LOCAL;
        }
        if(n <= PRIV_NONE) { requestmasterf("failvouch %u \"identity verification failed\"\n", id); return; }
        string token;
        string priv;
        privname(priv, n);
        int made = makesession(signin, name, n, false, token);
        if(made == SESSION_FULL || made == SESSION_FULLREPORT)
        {
            if(made == SESSION_FULLREPORT) conoutf(colourorange, "Web API sessions are full (httpsessionmax %d), refused one for %s (%s)", httpsessionmax, name, priv);
            requestmasterf("failvouch %u \"this server has too many sessions, try again later\"\n", id);
            return;
        }
        requestmasterf("vouched %u %s %s %d %d\n", id, token, priv, n&PRIV_LOCAL ? 1 : 0, httpsessiontime/1000);
        // only a new one, as asking again only gives it back
        if(made == SESSION_MADE) conoutf(colourwhite, "Web API session for %s (%s) from the master's remembered sign-in", name, priv);
    }

    // the sign-in ended, or the link did, so the master can no longer say whether it stands
    void unvouch(const char *signin)
    {
        bool ended = false;
        int kept = 0;
        loopv(sessions)
        {
            if(sessions[i]->signin[0] && (!signin || !strcmp(sessions[i]->signin, signin))) { endsession(sessions[i]); ended = true; continue; }
            sessions[kept++] = sessions[i];
        }
        sessions.setsize(kept);
        if(ended) recheck();
    }

    static jsonvalue *bodyjson(httprequest &req)
    {
        if(!req.body.length()) return NULL;
        return json::parse(req.body.getbuf(), req.body.length());
    }

    static const char *field(httprequest &req, jsonvalue *v, const char *name)
    {
        const char *s = v ? v->getstr(name) : NULL;
        return s ? s : req.var(name);
    }

    // the root is kept for web pages, for now it only says where the Web API is
    void routeroot(httprequest &req, httpresponse &res)
    {
        vector<char> buf;
        jsonwriter w(buf);
        w.beginobject();
        w.str("name", versionname);
        w.str("api", HTTP_API);
        w.endobject();
        res.json(buf.getbuf(), buf.length());
    }

    // what this server is and the routes the caller may use, read from the route table so the master's and script routes are there too
    void routeindex(httprequest &req, httpresponse &res)
    {
        vector<char> buf;
        jsonwriter w(buf);
        w.beginobject();
        w.str("name", versionname);
        w.utf8("version", getverstr());
        w.str("type", master::masterserver ? "master" : "server");
        w.beginarray("routes");
        // one entry a path, as the relay takes every method on its paths; a socket's method is WS
        const vector<httproute> &list = http::routelist();
        int priv = max(req.privilege, int(HTTP_PUBLIC));
        loopv(list)
        {
            const httproute &r = list[i];
            if(r.minpriv > priv) continue;
            bool seen = false;
            loopj(i) if(list[j].minpriv <= priv && !strcmp(list[j].pattern, r.pattern)) { seen = true; break; }
            if(seen) continue;
            w.beginobject();
            w.str("path", r.pattern);
            w.beginobject("methods"); // each method and the privilege it needs
            for(int j = i; j < list.length(); j++) if(list[j].minpriv <= priv && !strcmp(list[j].pattern, r.pattern))
            {
                string name;
                privname(name, list[j].minpriv);
                w.str(list[j].ws ? "WS" : http::methodnames[clamp(list[j].method, 0, HTTP_MAXMETHODS-1)], name);
            }
            w.endobject();
            w.endobject();
        }
        w.endarray();
        w.endobject();
        res.json(buf.getbuf(), buf.length());
    }

    void routestatus(httprequest &req, httpresponse &res)
    {
        int inc = parseinclude(req.var("include", ""), req.privilege);
        vector<char> buf;
        jsonwriter w(buf);
        w.beginobject();
        string desc, mode;
        filterstring(desc, getserverdesc(), true, true, true, false);
        filterstring(mode, gamename(gamemode, mutators), true, true, true, false);
        w.str("description", desc);
        w.utf8("version", getverstr());
        writeabout(w);
        w.str("map", smapname);
        writemapinfo(w);
        if(inc & STATUS_INC_MAP) writemapextra(w);
        w.str("mode", mode);
        w.num("modeid", gamemode);
        w.num("mutators", mutators);
        w.num("mapvariant", smapvariant);
        w.num("aiskill", G(aiskill));
        w.num("aibots", G(aibots));
        w.num("timelimit", m_play(gamemode) ? m_timelimit(gamemode, mutators) : 0);
        w.num("players", numclients(-1, true, A_PLAYER));
        w.num("spectators", numspectators());
        w.num("bots", numclients(-1, false, A_BOT));
        w.num("maxplayers", maxslots());
        w.num("playerslots", G(serverclients));
        w.num("reserved", reserved(NULL));
        w.num("connections", freeconnections());
        w.str("mastermode", mastermodename(mastermode));
        w.str("state", G_S_STR[clamp(gamestate, 0, G_S_MAX-1)]);
        w.num("timeleft", timeremaining >= 0 ? timeremaining/1000 : -1);
        w.num("relay", httprelay);
        w.num("bridge", httpbridge);
        if(inc & STATUS_INC_VARS) writemods(w);
        if(inc & STATUS_INC_CONFIG) writeconfig(w, int(totalmillis / 1000));
        if(inc & STATUS_INC_IPS)
        {
            w.beginarray("playerips");
            loopv(clients)
            {
                clientinfo *ci = clients[i];
                if(!viewable(ci) || ci->actortype != A_PLAYER) continue;
                const char *ip = gethostip(ci->clientnum);
                if(!ip || !*ip) continue;
                w.beginobject();
                w.num("cn", ci->clientnum);
                w.str("name", ci->name);
                if(ci->handle[0]) w.str("handle", ci->handle);
                w.str("ip", ip);
                w.endobject();
            }
            w.endarray();
        }
        if(req.privilege > HTTP_PUBLIC)
        {
            string priv;
            privname(priv, req.privilege);
            w.str("you", priv);
            if(req.privlocal) w.boolean("local", true);
        }
        w.endobject();
        res.json(buf.getbuf(), buf.length());
    }

    void routeplayers(httprequest &req, httpresponse &res)
    {
        bool showip = req.privilege >= G(iphostlock);
        vector<char> buf;
        jsonwriter w(buf);
        w.beginarray();
        loopv(clients)
        {
            clientinfo *ci = clients[i];
            if(!viewable(ci)) continue;
            string priv;
            privname(priv, ci->privilege);
            w.beginobject();
            w.num("cn", ci->clientnum);
            w.str("name", ci->name);
            w.str("team", T_STR[clamp(ci->team, 0, T_MAX-1)]);
            w.str("state", CS_STR[clamp(int(ci->state), 0, CS_MAX-1)]);
            w.boolean("bot", ci->actortype > A_PLAYER);
            w.str("privilege", priv);
            if(ci->privilege&PRIV_LOCAL) w.boolean("local", true);
            w.num("colour", ci->colours[0]);
            if(ci->handle[0]) w.str("handle", ci->handle);
            w.num("points", ci->points);
            w.num("frags", ci->frags);
            w.num("deaths", ci->deaths);
            w.num("ping", ci->ping);
            if(showip && ci->actortype == A_PLAYER) w.str("ip", gethostip(ci->clientnum));
            w.endobject();
        }
        w.endarray();
        res.json(buf.getbuf(), buf.length());
    }

    // the PNG as it is; asked for by the map's crc it never changes, so caches along the way may keep it
    void routemapshot(httprequest &req, httpresponse &res)
    {
        if(!hasmapshot()) { res.error(404, "this server has no preview of its map"); return; }
        const char *crc = req.var("crc");
        defformatstring(want, "%u", uint(smapcrc));
        if(crc && strcmp(crc, want)) { res.error(404, "the map has changed"); return; }
        defformatstring(etag, "\"%08x\"", uint(smapcrc));
        res.headers.set("ETag", etag);
        res.headers.set("Cache-Control", crc ? "public, max-age=86400, immutable" : "no-cache");
        const char *match = req.headers.get("If-None-Match");
        if(match && !strcmp(match, etag)) { res.status = 304; return; }
        stream *f = mapdata[SENDMAP_PNG];
        stream::offset pos = f->tell(), size = f->size();
        if(size <= 0 || size > HTTP_INMEMORY*4) { res.error(404, "this server has no preview of its map"); return; }
        res.settype("image/png");
        res.body.setsize(0);
        res.body.reserve(int(size));
        f->seek(0, SEEK_SET);
        res.body.advance(int(f->read(res.body.getbuf(), size_t(size))));
        f->seek(pos, SEEK_SET);
        if(res.body.length() != int(size)) { res.body.setsize(0); res.error(500, "couldn't read the map's preview"); }
    }

    void routeteams(httprequest &req, httpresponse &res)
    {
        vector<char> buf;
        jsonwriter w(buf);
        w.beginarray();
        if(m_team(gamemode, mutators)) loopv(scores)
        {
            score &ts = scores[i];
            if(ts.team < T_FIRST || ts.team > T_LAST) continue;
            w.beginobject();
            w.str("team", T_STR[ts.team]);
            w.num("score", ts.total);
            w.endobject();
        }
        w.endarray();
        res.json(buf.getbuf(), buf.length());
    }

    void routecontrols(httprequest &req, httpresponse &res)
    {
        bool showip = req.privilege >= G(iphostlock);
        vector<char> buf;
        jsonwriter w(buf);
        w.beginarray();
        loopv(control)
        {
            ipinfo &c = control[i];
            if(c.type < 0 || c.type >= ipinfo::SYNCTYPES || req.privilege < controllock(c.type)) continue;
            static const char * const flags[] = { "temporary", "internal", "local", "global" };
            static const char * const sources[] = { "server", "player", "automatic", "master" };
            bool global = c.global(); // shown as any server is sent it: the reasons and who added it stay on the master
            w.beginobject();
            w.num("id", c.id);
            w.str("type", controlname(c.type));
            w.str("scope", global ? "global" : flags[clamp(c.flag, 0, 3)]);
            w.str("source", sources[global ? int(ipinfo::SRC_MASTER) : clamp(c.source, 0, ipinfo::SRC_MAX-1)]);
            if(!global)
            {
                if(c.name[0]) w.str("name", c.name);
                if(c.handle[0]) w.str("handle", c.handle);
                if(c.addname[0]) w.str("by", c.addname);
                if(c.reason && *c.reason) w.str("reason", c.reason);
            }
            if(showip)
            {
                string ip;
                ENetAddress a;
                a.host = c.ip;
                if(enet_address_get_host_ip(&a, ip, sizeof(ip)) >= 0) w.str("ip", ip);
                int bits = maskbits(c.mask);
                if(bits < 32) w.num("mask", bits);
            }
            w.endobject();
        }
        w.endarray();
        res.json(buf.getbuf(), buf.length());
    }

    static void actorname(httprequest &req, char *name)
    {
        string priv;
        privname(priv, req.privilege);
        nformatstring(name, MAXSTRLEN, "%s (%s%s, web)", req.handle && *req.handle ? req.handle : "someone", req.privlocal ? "local " : "", priv);
    }

    // mirrors N_ADDCONTROL, with a web user in place of a player
    void routeaddcontrol(httprequest &req, httpresponse &res)
    {
        jsonvalue *v = bodyjson(req);
        const char *type = field(req, v, "type"), *cnstr = field(req, v, "cn"), *reason = field(req, v, "reason");
        int value = -2;
        if(type)
        {
            if(!strcasecmp(type, "kick")) value = -1;
            else loopi(ipinfo::SYNCTYPES) if(!strcasecmp(type, controlname(i))) value = i;
        }
        clientinfo *cp = cnstr ? (clientinfo *)getinfo(atoi(cnstr)) : NULL;
        string text = "";
        if(reason) filterstring(text, reason, true, true, true, true); // before the body goes, as the reason points into it
        DELETEP(v);
        if(value < -1) { res.error(400, "type must be kick, allow, ban, mute, limit or except"); return; }
        if(!cp || cp->ownernum >= 0) { res.error(404, "no such player"); return; }
        int lock = value < 0 ? G(kicklock) : controllock(value);
        if(req.privilege < lock || (value != ipinfo::EXCEPT && req.privilege < (cp->local ? int(PRIV_ADMINISTRATOR) : (cp->privilege&PRIV_TYPE)))) { res.error(403, "insufficient privilege"); return; }
        uint ip = getclientip(cp->clientnum);
        if(!ip) { res.error(409, "that player has no address"); return; }
        if(checkipinfo(control, ipinfo::EXCEPT, ip))
        {
            if(req.privilege < G(protectlock)) { res.error(403, "that player is protected"); return; }
            if(value >= ipinfo::BAN && globalexcept(control, ip)) { res.error(403, "that player is protected by the master server"); return; }
            if(value >= ipinfo::BAN) loopvrev(control) if(control[i].type == ipinfo::EXCEPT && (ip & control[i].mask) == control[i].ip) control.remove(i);
        }
        string name;
        actorname(req, name);
        if(value >= 0)
        {
            ipinfo &c = control.add();
            c.ip = ip;
            c.mask = 0xFFFFFFFFU;
            c.type = value;
            c.time = totalmillis ? totalmillis : 1;
            c.reason = newstring(text);
            setcontrolsource(c, ipinfo::SRC_PLAYER, NULL, cp);
            copystring(c.addname, req.handle && *req.handle ? req.handle : "web");
            copystring(c.addhandle, req.handle ? req.handle : "");
            c.addip = req.ip;
            c.addpriv = req.privilege;
            if(text[0]) srvoutf(3, colouryellow, "%s added \fs\fc%s\fS on %s: %s", name, controlname(value), colourname(cp), text);
            else srvoutf(3, colouryellow, "%s added \fs\fc%s\fS on %s", name, controlname(value), colourname(cp));
            if(value == ipinfo::BAN) updatecontrols = true;
            else if(value == ipinfo::LIMIT) cp->swapteam = 0;
            controlchanged(c, true, name);
        }
        else
        {
            if(text[0]) srvoutf(3, colouryellow, "%s \fs\fckicked\fS %s: %s", name, colourname(cp), text);
            else srvoutf(3, colouryellow, "%s \fs\fckicked\fS %s", name, colourname(cp));
            cp->kicked = updatecontrols = true;
        }
        res.status = 201;
        res.json("{\"ok\":true}");
    }

    void routedelcontrol(httprequest &req, httpresponse &res)
    {
        int id = atoi(req.param("id", "0"));
        loopv(control) if(control[i].id == id)
        {
            ipinfo &c = control[i];
            if(c.type < 0 || c.type >= ipinfo::SYNCTYPES) break;
            if(c.global()) { res.error(403, "that comes from the master server and can't be removed here"); return; }
            if(req.privilege < controllock(c.type)) { res.error(403, "insufficient privilege"); return; }
            string name;
            actorname(req, name);
            if(c.name[0]) srvoutf(3, colouryellow, "%s removed \fs\fc%s\fS on %s", name, controlname(c.type), c.name);
            else srvoutf(3, colouryellow, "%s removed a \fs\fc%s\fS", name, controlname(c.type));
            if(c.type == ipinfo::EXCEPT) updatecontrols = true;
            controlchanged(c, false, name);
            control.remove(i);
            res.json("{\"ok\":true}");
            return;
        }
        res.error(404, "no such control entry");
    }

    void routemap(httprequest &req, httpresponse &res)
    {
        if(req.privilege < httpmaplock) { res.error(403, "insufficient privilege"); return; }
        jsonvalue *v = bodyjson(req);
        const char *map = field(req, v, "map"), *mode = field(req, v, "mode"), *muts = field(req, v, "mutators"), *variantstr = field(req, v, "mapvariant");
        string mapname = "";
        if(map) filterstring(mapname, map, false, true, false, true);
        int m = mode ? atoi(mode) : gamemode, mu = muts ? atoi(muts) : mutators, variant = !variantstr ? int(MPV_ANY) : (variantstr[0] >= '0' && variantstr[0] < '0'+MPV_MAX && !variantstr[1] ? variantstr[0]-'0' : -1), mset[MSET_MAX], numset = 0;
        if(variant != votevariant(variant)) { DELETEP(v); res.error(400, "mapvariant is 0 to 2"); return; }
        static const char * const msetfields[MSET_MAX] = { "aiskill", "aibots", "timelimit" };
        loopi(MSET_MAX)
        {
            mset[i] = -1;
            jsonvalue *b = v ? v->get(msetfields[i]) : NULL;
            const char *s = b && (b->type == JSON_TRUE || b->type == JSON_FALSE) ? (b->type == JSON_TRUE ? "1" : "0") : field(req, v, msetfields[i]);
            if(!s || !*s) continue;
            mset[i] = msetparse(i, s);
            if(mset[i] < 0)
            {
                DELETEP(v);
                res.error(400, i == MSET_TIME ? "timelimit is in minutes, or 0 for none" : (i == MSET_BOTS ? "aibots is 0 or 1" : "no such AI skill"));
                return;
            }
            numset++;
        }
        DELETEP(v);
        loopi(MSET_MAX) if(mset[i] >= 0 && req.privilege < msetlock(i, mset[i])) { res.error(403, i == MSET_TIME ? "that time limit is locked" : (i == MSET_BOTS ? "bots are locked" : "that AI skill is locked")); return; }
        if((!map || !*map) && numset)
        { // the match goes on with them
            loopi(MSET_MAX) if(mset[i] >= 0)
            {
                const char *unfit = gs_intermission(gamestate) ? NULL : msetunfit(i, mset[i]);
                if(unfit) { res.error(400, unfit); return; }
            }
            string name;
            actorname(req, name);
            loopi(MSET_MAX) if(mset[i] >= 0) forcemset(i, mset[i], name);
            res.json("{\"ok\":true}");
            return;
        }
        if(!mapname[0] || strpbrk(mapname, "./\\")) { res.error(400, "send a map name"); return; }
        // as a vote is: forced mutators added and the combination made valid, and modes for the local player refused
        mu = (mu & G_M_ALL) | G(mutslockforce);
        modecheck(m, mu);
        if(!m_game(m)) { res.error(400, "no such mode"); return; }
        if(m_local(m)) { res.error(403, "that mode is only for a local game"); return; }
        // the locks a vote is held to still apply when the vote is skipped, as they do for a veto
        if(req.privilege < votelocked(mapname, m, false)) { res.error(403, G(votelocktype) == 2 ? "that map was played recently" : "insufficient privilege to vote"); return; }
        if(req.privilege < modelocked(m, mu)) { res.error(403, "that game mode is locked"); return; }
        if(req.privilege < mapslocked(mapname, m, mu, false)) { res.error(403, "that map isn't in the rotation"); return; }
        if(aicooplocked(MSET_BOTS, mset[MSET_BOTS], m, mu)) { res.error(400, "bots can't be turned off in a co-op match"); return; }
        string name;
        actorname(req, name);
        loopi(MSET_MAX) if(i != MSET_TIME && mset[i] >= 0) forcemset(i, mset[i], name);
        srvoutf(3, colouryellow, "%s changed the map to \fs\fc%s\fS%s", name, mapname, votevariantname(variant));
        changemap(mapname, m, mu, -3, -1, variant, m_play(m) ? mset[MSET_TIME] : -1);
        res.json("{\"ok\":true}");
    }

    // web chat by address, under the same flood rule as in-game chat
    struct chatflood
    {
        uint ip;
        int start, count, warnings, warned;
    };
    vector<chatflood> chatfloods;

    // true when this message is one too many, warning and then muting the address as in-game chat does
    static bool chatflooded(httprequest &req)
    {
        if(!G(floodlock)) return false;
        loopvrev(chatfloods)
        {
            chatflood &c = chatfloods[i];
            if(totalmillis - c.start > G(floodtime) && (!c.warnings || totalmillis - c.warned >= G(floodwarnreset))) chatfloods.remove(i);
        }
        chatflood *f = NULL;
        loopv(chatfloods) if(chatfloods[i].ip == req.ip) { f = &chatfloods[i]; break; }
        if(!f)
        {
            f = &chatfloods.add();
            f->ip = req.ip;
            f->start = totalmillis;
            f->count = f->warnings = f->warned = 0;
        }
        else if(totalmillis - f->start > G(floodtime))
        {
            f->start = totalmillis;
            f->count = 0;
        }
        if(f->count < G(floodlines)) { f->count++; return false; }
        if(req.privilege < G(floodlock) && (!f->warned || totalmillis - f->warned >= G(floodwarntime)))
        {
            f->warnings++;
            f->warned = totalmillis ? totalmillis : 1;
            if(G(floodmute) && f->warnings >= G(floodmute) && req.ip && !req.local && req.privilege < G(mutelock) && !checkipinfo(control, ipinfo::EXCEPT, req.ip))
            {
                ipinfo &c = control.add();
                c.ip = req.ip;
                c.mask = 0xFFFFFFFFU;
                c.type = ipinfo::MUTE;
                c.flag = ipinfo::INTERNAL;
                c.time = totalmillis ? totalmillis : 1;
                c.reason = newstring("exceeded the number of allowed flood warnings");
                setcontrolsource(c, ipinfo::SRC_AUTO, NULL, NULL);
                string name;
                actorname(req, name);
                srvoutf(3, colourcyan, "mute added on %s: %s", name, c.reason);
                controlchanged(c, true, NULL);
            }
        }
        return true;
    }

    // mirrors N_TEXT's checks, with a web user in place of a player
    void routesay(httprequest &req, httpresponse &res)
    {
        if(req.privilege < httpsaylock || req.privilege < G(messagelock)) { res.error(403, "insufficient privilege"); return; }
        if(checkcontrol(control, ipinfo::MUTE, req.ip) && req.privilege < G(mutelock)) { res.error(403, "you are muted"); return; }
        jsonvalue *v = bodyjson(req);
        const char *text = field(req, v, "text"), *from = field(req, v, "from"), *via = field(req, v, "via"), *act = v ? NULL : req.var("action"),
                   *privstr = field(req, v, "privilege"), *acct = field(req, v, "account");
        bool action = v ? v->getbool("action") : act && (!strcmp(act, "1") || !strcasecmp(act, "true"));
        bigstring msg = "";
        if(text) filterstring(msg, text, true, true, true, true); // line breaks become spaces, so no one can start a line of their own
        bool cut = cutmessage(msg, G(messagelength));
        string fromname = "", vianame = "web", account = "";
        if(from) filterstring(fromname, from, true, true, true, true, true, MAXNAMELEN);
        if(acct) filterstring(account, acct, true, true, false, true, true, 100); // the bridged sender's own account, as the bridge found it linked
        bool hasfrom = from && *from, hasacct = acct && *acct, bridged = hasfrom || (via && *via), viaok = true; // from, via and acct go with v
        if(via && *via)
        {
            copystring(vianame, via, 33);
            for(const char *c = via; *c; c++) if(!islower(*c) && !isdigit(*c) && *c != '-' && *c != '_') { viaok = false; break; }
            if(strlen(via) > 32) viaok = false;
        }
        // the standing a bridged sender has where they are, such as a Discord moderator, shown by their name; only an icon
        int senderpriv = PRIV_NONE;
        bool hasprivilege = privstr && *privstr, privok = !hasprivilege;
        if(hasprivilege) loopi(PRIV_MAX) if(!strcasecmp(privstr, PRIV_STR[i])) { senderpriv = i; privok = true; break; }
        DELETEP(v);
        if(bridged)
        {
            if(!httpbridge) { res.error(403, "this server doesn't take bridged chat"); return; }
            if(req.privilege < httpbridgelock) { res.error(403, "insufficient privilege to bridge chat"); return; }
            if(!viaok) { res.error(400, "via must be up to 32 lowercase letters, digits, - or _"); return; }
            if(hasfrom && !fromname[0]) { res.error(400, "from has no name left once filtered"); return; }
            if(!privok) { res.error(400, "privilege must be none, player, supporter, moderator, administrator, developer or founder"); return; }
            if(hasacct && !account[0]) { res.error(400, "account has no handle left once filtered"); return; }
        }
        else if(hasprivilege) { res.error(400, "privilege is only for someone bridged from elsewhere, with from or via"); return; }
        else if(hasacct) { res.error(400, "account is only for someone bridged from elsewhere, with from or via"); return; }
        if(!msg[0]) { res.error(400, "send some text"); return; }
        if(!bridged && chatflooded(req)) // whoever bridges keeps their own senders in check, as they all share its address
        {
            res.error(429, "too many messages, slow down");
            res.headers.set("Retry-After", "1");
            return;
        }
        if(*(G(censorwords))) filterword(msg, G(censorwords));
        const char *handle = req.handle && *req.handle ? req.handle : "";
        if(!fromname[0]) copystring(fromname, *handle ? handle : "someone");
        string name;
        actorname(req, name);
        int shown = bridged ? senderpriv : reqpriv(req); // a bridged sender never wears the bridge account's own
        // a linked sender's own account goes in place of the bridge's, which older clients only ever use for a name that's missing
        sendf(-1, 1, "ri3ssss", N_BRIDGETEXT, (action ? SAY_ACTION : 0)|(account[0] ? SAY_ACCOUNT : 0), shown, vianame, fromname, account[0] ? account : handle, msg); // recorded, so demos show it as it was
        if(action) relayf(3, colourmagenta, "* %s [%s] %s (%s)", fromname, vianame, msg, name);
        else relayf(3, colourwhite, "<%s [%s]> %s (%s)", fromname, vianame, msg, name);
        webchat(handle, fromname, vianame, shown, msg, action, account);
        if(!cut) { res.json("{\"ok\":true}"); return; }
        defformatstring(answer, "{\"ok\":true,\"cut\":%d}", G(messagelength)-1); // how many characters were kept, so the sender can be told
        res.json(answer);
    }

    // requests and Event feed viewers the master relays over its link
    struct relayctx
    {
        int id;
    };

    static void relayreply(void *relay, httpresponse &res)
    {
        relayctx *r = (relayctx *)relay;
        if(!r) return;
        vector<char> buf;
        jsonwriter w(buf);
        w.beginobject();
        w.utf8("relay", "response");
        w.num("id", r->id);
        w.num("status", res.status);
        w.beginobject("headers");
        // Vary only tells the master not to keep an answer for others, it isn't passed on
        static const char * const keep[] = { "Content-Type", "ETag", "Cache-Control", "Allow", "WWW-Authenticate", "Retry-After", "Vary", NULL };
        for(int i = 0; keep[i]; i++) { const char *v = res.headers.get(keep[i]); if(v) w.utf8(keep[i], v); }
        w.endobject();
        // text goes in the JSON, anything else after it as it is in a binary frame
        const char *type = res.headers.get("Content-Type");
        bool binary = res.body.length() && type && strncmp(type, "text/", 5) && strncmp(type, "application/json", 16);
        if(!binary) w.utf8("body", res.body.getbuf(), res.body.length());
        w.endobject();
        if(binary)
        {
            buf.add('\0');
            buf.put(res.body.getbuf(), res.body.length());
        }
        masterlinksend(buf.getbuf(), buf.length(), binary);
        delete r;
    }

    static bool relaybanned(uint ip)
    {
        return ip && checkcontrol(control, ipinfo::BAN, ip, true);
    }

    static void linkjson(const char *data, int len)
    {
        jsonvalue *v = json::parse(data, len);
        if(!v) return;
        if(!strcmp(v->getstr("queue", ""), "reserve"))
        {
            reserve(v);
            delete v;
            return;
        }
        const char *type = v->getstr("relay", "");
        ENetAddress a;
        a.host = 0;
        const char *ipstr = v->getstr("ip");
        if(ipstr && enet_address_set_host_ip(&a, ipstr) < 0) a.host = 0;
        // the address as we read it, not the master's text, as it goes back out in the challenge
        string addr = "relay";
        if(a.host && enet_address_get_host_ip(&a, addr, sizeof(addr)) < 0) copystring(addr, "relay");
        if(!strcmp(type, "request"))
        {
            relayctx *r = new relayctx;
            r->id = v->getint("id", -1);
            httprequest req;
            req.reply = HTTP_REPLY_RELAY;
            req.relay = r;
            req.method = http::findmethod(v->getstr("method", "GET"));
            req.ip = a.host;
            req.secure = masterlinksecure(); // https to the master, then wss:// on the link; the master holds back tokens sent to it in the clear
            copystring(req.addr, addr);
            const char *path = v->getstr("path", "/"), *query = v->getstr("query");
            req.path = newstring(path);
            if(query && *query) { req.query = newstring(query); http::vardecode(query, req.vars); }
            jsonvalue *headers = v->get("headers");
            if(headers) loopv(headers->items) if(headers->items[i]->key && headers->items[i]->str) req.headers.add(headers->items[i]->key, headers->items[i]->str);
            const char *auth = req.headers.get("Authorization");
            if(auth && !strncasecmp(auth, "Bearer ", 7)) req.token = newstring(auth + 7);
            const char *origin = req.headers.get("Origin");
            if(origin) req.origin = newstring(origin);
            jsonvalue *body = v->get("body");
            if(body && body->str) req.body.put(body->str, strlen(body->str));
            const char *ctype = req.headers.get("Content-Type");
            if(ctype && !strncasecmp(ctype, "application/x-www-form-urlencoded", 33) && req.body.length()) { req.body.add('\0'); http::vardecode(req.body.getbuf(), req.vars); req.body.pop(); }
            if(httprelay < 1 || req.method == HTTP_NONE || path[0] != '/')
            {
                httpresponse res;
                res.error(httprelay < 1 ? 403 : 400, httprelay < 1 ? "this server doesn't allow relaying" : NULL);
                http::respond(req, res);
            }
            else http::dispatch(req);
        }
        else if(!strcmp(type, "feed"))
        {
            relayfeed = v->getbool("on");
            copystring(relayevents, relayfeed ? v->getstr("events", "") : "", FEEDFILTERLEN);
        }
        else if(!strcmp(type, "viewer"))
        {
            int id = v->getint("id", -1);
            if(relaybanned(a.host) || httprelay < 1)
            {
                defformatstring(msg, "{\"relay\":\"deny\",\"id\":%d}", id);
                masterlinksend(msg, strlen(msg));
            }
            else if(!findsub(id, true))
            {
                addsub(id, true, masterlinksecure(), a.host, addr, v->getstr("events")); // the master only lets an encrypted viewer sign in
                const char *token = v->getstr("token");
                subscriber *sub = findsub(id, true);
                if(sub && sub->secure && token && *token && httprelay >= 2) signin(*sub, token);
            }
        }
        else if(!strcmp(type, "viewermsg"))
        {
            subscriber *sub = findsub(v->getint("id", -1), true);
            jsonvalue *msg = v->get("data");
            if(sub && msg && msg->str) viewermessage(*sub, msg->str, strlen(msg->str));
        }
        else if(!strcmp(type, "viewergone")) dropsub(v->getint("id", -1), true);
        delete v;
    }

    static bool routesadded = false;
    void addroutes()
    {
        if(routesadded) return;
        routesadded = true;
        http::relayreply = relayreply;
        serverlinkjson = linkjson;
        http::addroute(HTTP_GET, "/", HTTP_PUBLIC, routeroot);
        http::addroute(HTTP_GET, HTTP_API, HTTP_PUBLIC, routeindex);
        http::addroute(HTTP_GET, HTTP_API "/status", HTTP_PUBLIC, routestatus);
        http::addroute(HTTP_GET, HTTP_API "/players", HTTP_PUBLIC, routeplayers);
        http::addroute(HTTP_GET, HTTP_API "/teams", HTTP_PUBLIC, routeteams);
        http::addroute(HTTP_GET, HTTP_API "/mapshot", HTTP_PUBLIC, routemapshot);
        http::addroute(HTTP_GET, HTTP_API "/matches", HTTP_PUBLIC, routematches);
        http::addroute(HTTP_GET, HTTP_API "/objectives", HTTP_PUBLIC, routeobjectives);
        http::addsocket(HTTP_API "/events", HTTP_PUBLIC, feedevent, NULL, 4096); // viewers only send sign-ins and chat
        // these need an account, so https, localhost or a trusted proxy, and the in-game lock decides who may do what they do
        http::addroute(HTTP_GET, HTTP_API "/controls", PRIV_PLAYER, routecontrols);
        http::addroute(HTTP_POST, HTTP_API "/controls", PRIV_PLAYER, routeaddcontrol);
        http::addroute(HTTP_DELETE, HTTP_API "/controls/:id", PRIV_PLAYER, routedelcontrol);
        http::addroute(HTTP_POST, HTTP_API "/map", PRIV_PLAYER, routemap);
        http::addroute(HTTP_POST, HTTP_API "/say", PRIV_PLAYER, routesay);
    }
}

void httpaccess(httprequest &req)
{
    webapi::addroutes();
    if(req.reply == HTTP_REPLY_RELAY && httprelay < 2) return; // tokens only cross the master if the operator allows it
    const char *token = req.token;
    if(!token && req.upgrade) token = req.var("token"); // browsers can't send headers on a WebSocket
    if(!token || !http::securereq(req)) return; // a request in the clear stays public, so public routes don't send it addresses
    bool relayed = req.path && !strncmp(req.path, HTTP_RELAY "/", strlen(HTTP_RELAY "/"));
    if(webapi::authblocked(req.ip)) { req.throttled = true; return; }
    int privilege = HTTP_PUBLIC;
    string handle = "";
    if(webapi::lookup(token, privilege, handle))
    {
        req.privilege = max(privilege&PRIV_TYPE, int(HTTP_PUBLIC));
        req.privlocal = (privilege&PRIV_LOCAL) != 0;
        DELETEA(req.handle);
        req.handle = newstring(handle);
        if(!req.token) req.token = newstring(token);
    }
    else if(relayed) webapi::relayauthfailed(req.ip, token);
    else
    {
        req.badtoken = true;
        webapi::authfailed(req.ip);
    }
}

// a Session here for one of the master's own remembered sign-ins, when this server is the master, so a page can queue over its live list
// gives LOCALSESSION_MADE, _REFUSED for an account with no standing, or _FULL past httpsessionmax (_FULLREPORT when that should be reported)
int localsession(const char *signin, const char *name, const char *flags, char *token, char *priv, int &expires)
{
    int n = webapi::parsepriv(flags);
    if(n <= PRIV_NONE) return LOCALSESSION_REFUSED;
    switch(webapi::makesession(signin, name, n, true, token))
    {
        case webapi::SESSION_FULL: return LOCALSESSION_FULL;
        case webapi::SESSION_FULLREPORT: return LOCALSESSION_FULLREPORT;
        default: break;
    }
    webapi::privname(priv, n);
    expires = httpsessiontime/1000;
    return LOCALSESSION_MADE;
}

// the remembered sign-in ended, so the Sessions it made here end with it
void localunvouch(const char *signin) { webapi::unvouch(signin); }

// what a token stands for here now, for the master's own sockets to keep up with; a socket open on it counts as using it, so the
// Session lapses only once ended, as the website asks for one as it opens the live list and keeps the socket for as long as it's shown
bool localtoken(const char *token, int &privilege, char *handle)
{
    int priv = HTTP_PUBLIC;
    if(!token || !*token || !webapi::lookup(token, priv, handle, true)) return false;
    privilege = max(priv&PRIV_TYPE, int(HTTP_PUBLIC));
    return true;
}
