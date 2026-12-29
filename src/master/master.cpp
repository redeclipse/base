#ifdef WIN32
#define FD_SETSIZE 4096
#endif

#include "engine.h"
#include <enet/time.h>
#include "master.h"

#define POLL_DRIFT 2 // seconds the end of a match can move between polls without being a change
#define POLL_PLAYING 5 // the playing and overtime game states, numbered the same in every version
#define POLL_OVERTIME 6
#define POLL_STATEMILLIS 266 // the game version whose time left in a state is in milliseconds, where earlier ones send seconds
#define POLL_LEFTSECONDS 278 // the game version that sent the time remaining in seconds again, after 266 sent it in milliseconds
#define PONG_MAXPERFRAME 256 // ping socket datagrams handled per frame, the rest wait for the next one

namespace master
{
    VAR(0, masterserver, 0, 0, 1);
    VAR(0, masterserverlegacy, 0, 1, 1);
    VAR(0, masterport, 1, MASTER_PORT, VAR_MAX);
    VAR(0, masterminver, 0, 0, CUR_VERSION);

    VAR(0, mastermainver, 0, 0, CUR_VERSION);
    VAR(0, mastergamever, 0, 0, VAR_MAX);

    SVAR(0, masterip, "");
    SVAR(0, masterscriptclient, "");
    SVAR(0, masterscriptserver, "");

    VAR(0, masterduplimit, 0, 3, VAR_MAX);
    VAR(0, masterpingdelay, 1000, 3000, VAR_MAX);
    VAR(0, masterpingtries, 1, 5, VAR_MAX);
    VAR(0, masterpollinterval, 0, 30, VAR_MAX); // seconds between queries to listed servers that report no status, 0 = never
    VAR(0, masterpollmisses, 1, 3, 100); // polls in a row a server can leave unanswered before its polled status is dropped
    VAR(0, masterclienttime, 1000, 60*1000, VAR_MAX); // how long a connection to the master that isn't a server's can stay idle
    VAR(0, masterservertime, 60000, 35*60*1000, VAR_MAX); // how long a server stays listed without registering again; servers register every masterinterval, 5 minutes by default
    VAR(0, masterauthtime, 1000, 30*1000, VAR_MAX); // how long an authentication challenge lasts

    vector<masterclient *> masterclients;
    mastersecretstate mastersecrets;
    ICOMMAND(0, mastersmtppass, "sN", (char *s, int *n), if(*n > 0) copystring(mastersecrets.smtppass, s)); // for Gmail an App Password, kept in a file that isn't shared
    ICOMMAND(0, masterturnstilesecret, "sN", (char *s, int *n), if(*n > 0) copystring(mastersecrets.turnstile, s)); // Cloudflare Turnstile's secret key, without it accounts can't be registered or reset
    ICOMMAND(0, masterdiscordsecret, "sN", (char *s, int *n), if(*n > 0) copystring(mastersecrets.discord, s)); // the Discord application's client secret

    static ENetSocket mastersocket = ENET_SOCKET_NULL, pingsocket = ENET_SOCKET_NULL;
    static time_t starttime;

    static void masterout(masterclient &c, const char *msg, int len = 0)
    {
        if(c.outputfull) return;
        if(!len) len = strlen(msg);
        if(c.output.length() - c.outputpos + len > OUTPUT_LIMIT)
        {
            c.outputfull = true;
            return;
        }
        c.output.put(msg, len);
    }

    void masteroutf(masterclient &c, const char *fmt, ...)
    {
        bigstring msg;
        va_list args;
        va_start(args, fmt);
        vformatstring(msg, fmt, args);
        va_end(args);
        masterout(c, msg);
    }

    const char *noticedate(time_t t)
    {
        static string s;
        if(!strftime(s, sizeof(s), "%Y-%m-%d", gmtime(&t))) copystring(s, "?");
        return s;
    }

    // a length of time as one number and a unit, s, m, h, d or w, such as 2h: its seconds up to CONTROL_MAXDURATION, or -1 when it isn't one
    int parseduration(const char *s)
    {
        int n = strspn(s, "0123456789");
        if(!n || n > 9 || !s[n] || s[n+1]) return -1;
        long long num = atoi(s);
        switch(s[n])
        {
            case 's': break;
            case 'm': num *= 60; break;
            case 'h': num *= 3600; break;
            case 'd': num *= 86400; break;
            case 'w': num *= 604800; break;
            default: return -1;
        }
        return int(min(num, (long long)CONTROL_MAXDURATION));
    }

    // seconds as the two largest units they fill, such as 2h, 90d or 1h 3m
    const char *durationname(int secs)
    {
        static string s;
        static const int units[] = { 86400, 3600, 60, 1 };
        static const char names[] = "dhms";
        s[0] = '\0';
        secs = max(secs, 0);
        int parts = 0;
        loopi(4) if(parts < 2 && (secs >= units[i] || (i == 3 && !parts)))
        {
            concformatstring(s, "%s%d%c", parts ? " " : "", secs/units[i], names[i]);
            secs %= units[i];
            parts++;
            if(!secs) break;
        }
        return s;
    }

    // the Steam and Discord accounts an Admin notice names an account by, so it can be found there
    const char *accountlinks(authuser &u)
    {
        static string s;
        s[0] = '\0';
        if(u.steamid && *u.steamid) concformatstring(s, ", Steam %s", u.steamid);
        if(u.discord && *u.discord) concformatstring(s, ", Discord %s", u.discord);
        return s;
    }

    // what an Admin notice says of a server beyond its address
    const char *serverdetails(masterclient &c)
    {
        static bigstring s;
        string desc, branch;
        filterstring(desc, c.desc);
        filterstring(branch, c.branch[0] ? c.branch : "?");
        formatstring(s, "'%s', version %d, branch %s", desc, c.version, branch);
        if(c.authhandle[0]) concformatstring(s, ", server account '%s'", c.authhandle);
        if(c.numplayers >= 0) concformatstring(s, ", %d player(s)", c.numplayers);
        return s;
    }

    bool setuppingsocket(ENetAddress *address)
    {
        if(pingsocket != ENET_SOCKET_NULL) return true;
        pingsocket = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
        if(pingsocket == ENET_SOCKET_NULL) return false;
        if(address && enet_socket_bind(pingsocket, address) < 0) return false;
        enet_socket_set_option(pingsocket, ENET_SOCKOPT_NONBLOCK, 1);
        return true;
    }

    static void linkevent(httpwsevent &e, void *ctx);

    void setup()
    {
        if(!masterserver) return;

        conoutf(colourwhite, "Loading master (%s:%d)..", *masterip ? masterip : "*", masterport);
        ENetAddress address = { ENET_HOST_ANY, enet_uint16(masterport) };
        
        if(masterserverlegacy)
        {
            if(*masterip && enet_address_set_host(&address, masterip) < 0) fatal("Failed to resolve master address: %s", masterip);
            if((mastersocket = enet_socket_create(ENET_SOCKET_TYPE_STREAM)) == ENET_SOCKET_NULL) fatal("Failed to create master server socket");
            if(enet_socket_set_option(mastersocket, ENET_SOCKOPT_REUSEADDR, 1) < 0) fatal("Failed to set master server socket option");
            if(enet_socket_bind(mastersocket, &address) < 0) fatal("Failed to bind master server socket");
            if(enet_socket_listen(mastersocket, -1) < 0) fatal("Failed to listen on master server socket");
            if(enet_socket_set_option(mastersocket, ENET_SOCKOPT_NONBLOCK, 1) < 0) fatal("Failed to make master server socket non-blocking");
        }

        if(!setuppingsocket(&address)) fatal("Failed to create ping socket");
        
        http::addroute(HTTP_GET, HTTP_API "/servers", HTTP_PUBLIC, routeservers);
        http::addroute(HTTP_GET, HTTP_API "/servers/:address/:port/history", HTTP_PUBLIC, routehistory);
        http::addroute(HTTP_GET, HTTP_API "/history", HTTP_PUBLIC, routeglobalhistory);
        http::addroute(HTTP_GET, "/join/:address/:port", HTTP_PUBLIC, routejoin);
        http::addroute(HTTP_GET, HTTP_API "/queue", HTTP_PUBLIC, routequeue);
        http::addsocket(HTTP_API "/live", HTTP_PUBLIC, viewerevent, NULL, 4096);
        http::addsocket(HTTP_API "/servers/live", HTTP_PUBLIC, viewerevent, NULL, 4096); // its old path, which released games use
        http::addsocket(HTTP_API "/link", HTTP_PUBLIC, linkevent);
        setuppeers();
        
        // the feed first, as routes match in the order they were added
        http::addsocket(HTTP_RELAY "/:address/:port" HTTP_API "/events", HTTP_PUBLIC, relayviewerevent, NULL, 4096);
        for(int m = HTTP_GET; m < HTTP_MAXMETHODS; m++) if(m != HTTP_HEAD && m != HTTP_OPTIONS)
        {
            http::addroute(m, HTTP_RELAY "/:address/:port", HTTP_PUBLIC, relayroute);
            http::addroute(m, HTTP_RELAY "/:address/:port/*", HTTP_PUBLIC, relayroute);
        }

        loadhistory();
        loadqueue();
        loadpeerrecord();
        setupsignin();
        starttime = clocktime;
        
        conoutf(colourwhite, "Master server started on %s:[%d]", *masterip ? masterip : "localhost", masterport);
    }

    hashnameset<authuser> authusers;

    // a public key as genkey prints it, a sign then hex digits
    // the form of a key, for files; one the curve won't take is still loaded, without a key to sign in with (see loadpubkey)
    bool validpubkey(const char *key)
    {
        if(*key == '+' || *key == '-') key++;
        int len = 0;
        for(; *key; key++, len++) if(!isxdigit(uchar(*key))) return false;
        return len > 0 && len <= 256;
    }

    // NULL for a key that isn't a point on the curve, which then answers no challenge, and the account can't sign in until it gets a new one
    static void *loadpubkey(const char *name, const char *key, bool server)
    {
        void *pub = parsepubkey(key);
        if(!pub) noticef("master", NOTICE_ERROR, "The key of %s '%s' isn't one the master can check, so it can't sign in until its key is reset", server ? "server account" : "account", name);
        return pub;
    }


    // a display name as names in game are, which never holds what could pass for a handle beside it
    static void displayfilter(char *dst, const char *src)
    {
        filterstring(dst, src ? src : "", true, true, true, true, true, MAXNAMELEN);
    }

    // the same from UTF-8, as JSON brings
    void displayfromutf8(char *dst, const char *src)
    {
        string decoded;
        size_t len = decodeutf8((uchar *)decoded, sizeof(decoded)-1, (const uchar *)src, strlen(src));
        decoded[len] = '\0';
        displayfilter(dst, decoded);
    }

    void descfromutf8(char *dst, const char *src, size_t maxlen)
    {
        string decoded;
        size_t len = decodeutf8((uchar *)decoded, sizeof(decoded)-1, (const uchar *)(src ? src : ""), src ? strlen(src) : 0);
        decoded[len] = '\0';
        filterstring(dst, decoded, true, true, true, true, false, maxlen);
    }

    // the one letter an account keeps, its highest Privilege's from any it was given in either case, o read as m, and u if none
    char userflag(const char *flags)
    {
        static const char ranks[] = "usmadc";
        int best = 0;
        for(const char *c = flags ? flags : ""; *c; c++)
        {
            char l = tolower(uchar(*c));
            if(l == 'o') l = 'm';
            const char *r = l ? strchr(ranks, l) : NULL;
            if(r && int(r - ranks) + 1 > best) best = int(r - ranks) + 1;
        }
        return best ? ranks[best - 1] : 'u';
    }

    // a server account's one level: m Official and u Featured, anything else b Basic
    char serverflag(const char *flags)
    {
        if(flags && strpbrk(flags, "mM")) return 'm';
        if(flags && strpbrk(flags, "uU")) return 'u';
        return 'b';
    }

    // a SteamID64, the only thing a link stores; older files hold placeholders such as 0 for none
    bool validsteamid(const char *id) { return id && strlen(id) == 17 && strspn(id, "0123456789") == 17; }

    bool newauth(const char *name, const char *flags, const char *pubkey, const char *email, const char *steamid, const char *discord, const char *display)
    {
        if(!name || !*name || !flags || !*flags || !pubkey || !validpubkey(pubkey)) return false;
        string authname;
        filterstring(authname, name, true, true, true, true, false, 100);
        for(char *p = authname; *p; p++) *p = tolower(uchar(*p));
        if(!authname[0]) return false;
        name = authname;
        if(authusers.access(name))
        {
            conoutf(colourred, "Auth handle '%s' already exists, skipping (%s)", name, email);
            return false;
        }
        char flagbuf[2] = { userflag(flags), '\0' };
        char *key = newstring(name);
        authuser &u = authusers[key];
        u.name = key;
        u.flags = newstring(flagbuf);
        u.pubkey = loadpubkey(u.name, pubkey, false);
        u.key = newstring(pubkey);
        string cleanmail = "";
        if(email && *email) { copystring(cleanmail, email); for(char *p = cleanmail; *p; p++) *p = tolower(uchar(*p)); }
        u.email = newstring(cleanmail);
        if(steamid && *steamid && !validsteamid(steamid))
        {
            conoutf(colouryellow, "Account '%s' had an invalid Steam ID '%s', treating it as unlinked", u.name, steamid);
            steamid = NULL;
        }
        u.steamid = newstring(steamid ? steamid : "");
        u.discord = newstring(discord ? discord : "");
        string shown;
        displayfilter(shown, display);
        u.display = newstring(shown);
        return true;
    }

    hashnameset<authuser> serverauthusers;

    bool newserverauth(const char *name, const char *flags, const char *pubkey, const char *desc, const char *owner, const char *addrs)
    {
        if(!name || !*name || !pubkey || !validpubkey(pubkey)) return false;
        string authname, ownername = "";
        filterstring(authname, name, true, true, true, true, false, 100);
        for(char *p = authname; *p; p++) *p = tolower(uchar(*p));
        if(!authname[0]) return false;
        name = authname;
        if(owner && *owner) { copystring(ownername, owner); for(char *p = ownername; *p; p++) *p = tolower(uchar(*p)); }
        if(serverauthusers.access(name))
        {
            conoutf(colourred, "Server auth handle '%s' already exists, skipping (%s)", name, ownername[0] ? ownername : (desc ? desc : ""));
            return false;
        }
        char *key = newstring(name);
        authuser &u = serverauthusers[key];
        u.name = key;
        char flagbuf[2] = { serverflag(flags), '\0' };
        u.flags = newstring(flagbuf);
        u.pubkey = loadpubkey(u.name, pubkey, true);
        u.key = newstring(pubkey);
        u.desc = newstring(desc ? desc : "");
        u.owner = newstring(ownername);
        u.addrs = addrs ? newstring(addrs) : NULL;
        return true;
    }

    void freeauth(authuser &u)
    {
        delete[] u.name;
        delete[] u.flags;
        delete[] u.email;
        delete[] u.desc;
        delete[] u.owner;
        delete[] u.steamid;
        delete[] u.key;
        delete[] u.discord;
        delete[] u.display;
        delete[] u.addrs;
        freepubkey(u.pubkey);
    }

    void clearauth()
    {
        enumerate(authusers, authuser, u, freeauth(u));
        authusers.clear();
        enumerate(serverauthusers, authuser, u, freeauth(u));
        serverauthusers.clear();
    }
    COMMAND(0, clearauth, "");


    // the account a request was made for, unless a rehash has since removed it or changed its key
    static authuser *findauth(hashnameset<authuser> &users, authreq &a)
    {
        authuser *u = users.access(a.name);
        return u && u->key && !strcmp(u->key, a.key) ? u : NULL;
    }

    void purgeauths(masterclient &c)
    {
        bool purged = reaped(c);
        int expired = 0;
        loopv(c.authreqs)
        {
            if(purged || int(ENET_TIME_DIFFERENCE(totalmillis, c.authreqs[i].reqtime)) >= masterauthtime)
            {
                if(!purged) masteroutf(c, "failauth %u\n", c.authreqs[i].id);
                if(c.authreqs[i].answer) freechallenge(c.authreqs[i].answer);
                expired = i + 1;
            }
            else break;
        }
        if(expired > 0) c.authreqs.remove(0, expired);

        if(c.serverauthreq.reqtime && (purged || int(ENET_TIME_DIFFERENCE(totalmillis, c.serverauthreq.reqtime)) >= masterauthtime))
        {
            if(!purged) masteroutf(c, "failserverauth\n");
            if(c.serverauthreq.answer) freechallenge(c.serverauthreq.answer);
            c.serverauthreq.reset();
        }
    }

    // challenges cost the master two curve multiplications each, so they are counted by address over a minute; a listed game server
    // asks for each of its players and gets far more room, for each listed server at its address up to masterduplimit, the most it may
    // connect without a trust, as counting each port alone let one host answer pings on many and take the whole budget; one signed in
    // with a server account has no limit
    VAR(0, masterauthrate, 0, 10, VAR_MAX); // challenges an address may get in a minute through quick or unlisted peers, 0 = unlimited
    VAR(0, masterauthserverrate, 0, 120, VAR_MAX); // the same for each listed game server without a server account, up to masterduplimit at one address, 0 = unlimited
    VAR(0, masterauthtotal, 0, 2400, VAR_MAX); // challenges all of those may get in a minute between them, 0 = unlimited
    VAR(0, masterauthfails, 0, 5, VAR_MAX); // wrong answers a quick or unlisted peer's address may give in a minute before it is blocked, 0 = never
    VAR(0, masterauthblock, 1, 3600, VAR_MAX); // seconds such an address gets no challenges once blocked

    VAR(0, masterauthlimit, 0, MAXCLIENTS, VAR_MAX); // maximum pending auth requests per peer, 0 = unlimited
    // servers too old to bind a player's answer to their own address and port may still pass on the old way: 0 = never, 1 = only from addresses on a trust or signed in with a server account, 2 = always
    VAR(0, masterauthlegacy, 0, 1, 2);
    // whether a player whose old way sign-in was taken only for the server's account gets no more than a player's rank, as anyone who joins such a server
    // could give it an answer they got from someone playing on their own: 0 = never, 1 = unless the account's level is featured or official
    VAR(0, masterauthlegacylimit, 0, 1, 1);
    // the same as masterauthlegacy for a server's own sign-in, which no other server gets to see and pass on as its own: 0 = never, 1 = only from addresses on a trust, 2 = always
    VAR(0, masterauthserverlegacy, 0, 2, 2);

    #define LEGACY_NONE 0 // not an old way answer
    #define LEGACY_REFUSE 1 // an old way answer this server may not give
    #define LEGACY_LIMIT 2 // one it may give, for no more than a player's rank
    #define LEGACY_ALLOW 3

    static int checklegacyauth(masterclient &c, const char *val, void *answer, int allow, bool player)
    {
        if(c.gamever > AUTH_LEGACYVER || !checkchallenge(val, answer)) return LEGACY_NONE;
        if(allow >= 2 || (allow == 1 && checkipinfo(control, ipinfo::TRUST, c.address.host))) return LEGACY_ALLOW;
        if(!player || !allow || !c.authhandle[0]) return LEGACY_REFUSE;
        return masterauthlegacylimit && !strpbrk(c.flags, "mu") ? LEGACY_LIMIT : LEGACY_ALLOW;
    }

    struct authrate
    {
        enet_uint32 host;
        int port; // 0 for quick and unlisted peers, -1 for listed servers without a server account, each sharing their address's count
        int start, count, fails, blockstart;
        bool blocking, noted; // noted: a refusal was logged in this window
    };

    struct authratestate
    {
        vector<authrate> addrs;
        int start, count;
        bool noted;

        authratestate() : start(0), count(0), noted(false) {}
    };
    static authratestate authrates;

    static void authratewindow(authrate &r)
    {
        if(totalmillis - r.start < AUTHRATE_TIME) return;
        r.start = totalmillis;
        r.count = r.fails = 0;
        r.noted = false;
    }

    static authrate &findauthrate(masterclient &c)
    {
        int port = c.priority() == 0 ? -1 : 0;
        loopv(authrates.addrs) if(authrates.addrs[i].host == c.address.host && authrates.addrs[i].port == port)
        {
            authrate &r = authrates.addrs[i];
            authratewindow(r);
            if(r.blocking && totalmillis - r.blockstart >= masterauthblock*1000) r.blocking = false;
            return r;
        }
        if(authrates.addrs.length() >= AUTHRATE_MAX) authrates.addrs.remove(0);
        authrate &r = authrates.addrs.add();
        r.host = c.address.host;
        r.port = port;
        r.start = totalmillis;
        r.count = r.fails = r.blockstart = 0;
        r.blocking = r.noted = false;
        return r;
    }

    // whether a peer may have another challenge, counting it when it may; a refusal is logged once a window
    static bool authallowed(masterclient &c, const char *ip)
    {
        int priority = c.priority();
        if(priority > 0) return true;
        authrate &r = findauthrate(c);
        int rate = masterauthrate;
        if(priority == 0)
        {
            int servers = 0;
            loopv(masterclients) if(masterclients[i]->address.host == c.address.host && masterclients[i]->priority() == 0) servers++;
            // as many as it may connect, which is any number with a trust
            int most = masterduplimit && !checkipinfo(control, ipinfo::TRUST, c.address.host) ? masterduplimit : max(servers, 1);
            rate = masterauthserverrate * clamp(servers, 1, most);
        }
        const char *why = NULL;
        if(r.blocking) why = "BLOCKED";
        else if(rate && r.count >= rate) why = "RATE";
        else
        {
            if(totalmillis - authrates.start >= AUTHRATE_TIME)
            {
                authrates.start = totalmillis;
                authrates.count = 0;
                authrates.noted = false;
            }
            if(masterauthtotal && authrates.count >= masterauthtotal)
            {
                if(!authrates.noted)
                {
                    authrates.noted = true;
                    foldnoticef("signin", NOTICE_WARNING, "total", "Refusing challenges for the rest of the minute, as %d were given (TOTAL)", authrates.count);
                }
                return false;
            }
            r.count++;
            authrates.count++;
            return true;
        }
        if(!r.noted)
        {
            r.noted = true;
            string peer;
            if(priority == 0) formatstring(peer, "servers at %s", ip);
            else formatstring(peer, "peer %s", ip);
            foldnoticef("signin", NOTICE_WARNING, tempformatstring("refused %s", peer), "Refusing challenges to %s for now (%s)", peer, why);
        }
        return false;
    }

    // a wrong answer: a quick or unlisted peer's address is blocked after too many, while a listed server's would be one of its
    // players, who could otherwise shut sign-in on it for everyone
    static void authbadkey(masterclient &c, const char *ip)
    {
        if(c.priority() >= 0 || !masterauthfails) return;
        authrate &r = findauthrate(c);
        if(++r.fails < masterauthfails || r.blocking) return;
        r.blocking = r.noted = true;
        r.blockstart = totalmillis;
        foldnoticef("signin", NOTICE_WARNING, tempformatstring("blocked %s", ip), "Blocking challenges to peer %s for %d seconds after %d wrong answers (BADKEY)", ip, masterauthblock, r.fails);
    }

    // a sign-in that failed through a server, which may be its players' as much as its own
    static void signinpeer(masterclient &c, const char *why, const char *name, bool server)
    {
        peerevent e(PEER_SIGNINFAIL, c.address.host, c.port);
        notepeer(e.setwhat(why).setname(name).setdetail("%s", server ? "server" : ""));
    }

    void reqauth(masterclient &c, uint id, char *name, char *hostname)
    {
        purgeauths(c);
        if(reaped(c)) return;

        string ip, host, shown;
        if(enet_address_get_host_ip(&c.address, ip, sizeof(ip)) < 0) copystring(ip, "-");
        filterstring(host, hostname && *hostname ? hostname : "-"); // both as the server sent them
        filterstring(shown, name);

        if(!authallowed(c, ip))
        {
            masteroutf(c, "failauth %u\n", id);
            noteauthfail(c);
            signinpeer(c, "RATE", shown, false);
            return;
        }

        if(masterauthlimit && c.authreqs.length() >= masterauthlimit)
        {
            masteroutf(c, "failauth %u\n", id);
            noteauthfail(c);
            foldnoticef("signin", NOTICE_WARNING, tempformatstring("limit %s", ip), "Failed '%s' (%u) from %s on server %s:%d (LIMIT)", shown, id, host, ip, c.port);
            signinpeer(c, "LIMIT", shown, false);
            return;
        }

        authuser *u = authusers.access(name);
        if(!u || !u->pubkey)
        {
            masteroutf(c, "failauth %u\n", id);
            noteauthfail(c);
            foldnoticef("signin", NOTICE_WARNING, tempformatstring("notfound %s", ip), "Failed '%s' (%u) from %s on server %s:%d (NOTFOUND)", shown, id, host, ip, c.port);
            signinpeer(c, "NOTFOUND", shown, false);
            return;
        }

        conoutf(colourwhite, "Attempting '%s' (%u) from %s on server %s\n", name, id, host, ip);

        authreq &a = c.authreqs.add();
        copystring(a.name, u->name);
        copystring(a.key, u->key);
        a.reqtime = totalmillis;
        a.id = id;
        copystring(a.hostname, host);
        uchar seed[32]; // from the system, as a guessable challenge could be answered without the key
        http::randombytes(seed, sizeof(seed));
        static vector<char> buf;
        buf.setsize(0);
        a.answer = genchallenge(u->pubkey, seed, sizeof(seed), buf);

        masteroutf(c, "chalauth %u %s\n", id, buf.getbuf());
    }

    void reqserverauth(masterclient &c, char *name)
    {
        purgeauths(c);
        if(c.serverauthreq.reqtime || reaped(c)) return;

        string ip;
        if(enet_address_get_host_ip(&c.address, ip, sizeof(ip)) < 0) copystring(ip, "-");

        if(!authallowed(c, ip))
        {
            masteroutf(c, "failserverauth\n");
            noteauthfail(c);
            signinpeer(c, "RATE", name, true);
            return;
        }

        authuser *u = serverauthusers.access(name);
        if(!u || !u->pubkey)
        {
            masteroutf(c, "failserverauth\n");
            noteauthfail(c);
            string shown;
            filterstring(shown, name);
            foldnoticef("signin", NOTICE_WARNING, tempformatstring("server notfound %s", ip), "Failed server '%s' from %s:%d (NOTFOUND)", shown, ip, c.port);
            signinpeer(c, "NOTFOUND", shown, true);
            return;
        }

        conoutf(colourwhite, "Attempting server '%s'\n", name);

        copystring(c.serverauthreq.name, u->name);
        copystring(c.serverauthreq.key, u->key);
        c.serverauthreq.reqtime = totalmillis;
        uchar seed[32]; // from the system, as a guessable challenge could be answered without the key
        http::randombytes(seed, sizeof(seed));
        static vector<char> buf;
        buf.setsize(0);
        c.serverauthreq.answer = genchallenge(u->pubkey, seed, sizeof(seed), buf);

        masteroutf(c, "chalserverauth %s\n", buf.getbuf());
    }

    void confauth(masterclient &c, uint id, const char *val)
    {
        purgeauths(c);
        if(reaped(c)) return;

        string ip;
        if(enet_address_get_host_ip(&c.address, ip, sizeof(ip)) < 0) copystring(ip, "-");
        loopv(c.authreqs) if(c.authreqs[i].id == id)
        {
            authuser *u = findauth(authusers, c.authreqs[i]);
            int legacy = LEGACY_NONE;
            if(!u)
            {
                masteroutf(c, "failauth %u\n", id);
                foldnoticef("signin", NOTICE_WARNING, tempformatstring("changed %s %s %s", c.authreqs[i].name, c.authreqs[i].hostname, ip), "Failed '%s' (%u) from %s on server %s:%d (CHANGED)", c.authreqs[i].name, id, c.authreqs[i].hostname, ip, c.port);
                signinpeer(c, "CHANGED", c.authreqs[i].name, false);
            }
            else if(checkgamechallenge(val, c.authreqs[i].answer, u->name, ip, c.port) || (legacy = checklegacyauth(c, val, c.authreqs[i].answer, masterauthlegacy, true)) >= LEGACY_LIMIT)
            {
                const char *flags = legacy == LEGACY_LIMIT && *u->flags ? "u" : u->flags;
                masteroutf(c, "succauth %u \"%s\" \"%s\"\n", id, u->name, flags);
                bool known = false;
                loopvj(c.verified) if(!strcmp(c.verified[j], u->name)) { known = true; break; }
                if(!known) { if(c.verified.length() >= MASTER_VERIFIED) delete[] c.verified.remove(0); c.verified.add(newstring(u->name)); }
                conoutf(colourwhite, "Succeeded '%s' [%s%s] (%u) from %s on server %s\n", u->name, flags, flags != u->flags ? ", limited" : "", id, c.authreqs[i].hostname, ip);
            }
            else if(legacy == LEGACY_REFUSE)
            {
                masteroutf(c, "failauth %u\n", id);
                foldnoticef("signin", NOTICE_WARNING, tempformatstring("legacy %s %s %s", u->name, c.authreqs[i].hostname, ip), "Failed '%s' (%u) from %s on server %s:%d (LEGACY)", u->name, id, c.authreqs[i].hostname, ip, c.port);
                signinpeer(c, "LEGACY", u->name, false);
            }
            else
            {
                masteroutf(c, "failauth %u\n", id);
                noteauthfail(c);
                authbadkey(c, ip);
                foldnoticef("signin", NOTICE_WARNING, tempformatstring("badkey %s %s %s", u->name, c.authreqs[i].hostname, ip), "Failed '%s' (%u) from %s on server %s:%d (BADKEY)", u->name, id, c.authreqs[i].hostname, ip, c.port);
                signinpeer(c, "BADKEY", u->name, false);
            }
            if(c.authreqs[i].answer) freechallenge(c.authreqs[i].answer);
            c.authreqs.remove(i--);
            return;
        }
        masteroutf(c, "failauth %u\n", id);
    }

    void purgemasterclient(int n)
    {
        masterclient &c = *masterclients[n];
        bool waslisted = c.listserver;
        enet_uint32 host = c.address.host;
        string handle;
        copystring(handle, c.authhandle);
        if(c.link >= 0) { relayclosed(c); signinlinkclosed(c); http::wsclose(c.link); }
        else enet_socket_destroy(c.socket);
        if(verbose || c.isserver) conoutf(colourwhite, "Master peer %s disconnected", c.name);
        delete masterclients[n];
        masterclients.remove(n);
        if(waslisted) marksiblingschanged(host, handle);
    }

    // known addresses: where each server account has signed in from, so the administrators hear when one signs in from anywhere else
    VAR(0, masterserveraddrs, 1, 8, 64); // known addresses kept for each server account, the oldest going first
    #define KNOWN_RESAVE (24*60*60) // seconds before a known address seen again is saved with its new time

    void readknownaddrs(const char *s, vector<knownaddr> &out)
    {
        out.setsize(0);
        if(!s) return;
        vector<char *> words;
        explodelist(s, words);
        loopv(words)
        {
            char *colon = strrchr(words[i], ':');
            if(!colon || colon == words[i]) continue;
            *colon = '\0';
            knownaddr &k = out.add();
            copystring(k.host, words[i]);
            k.seen = time_t(max(atoll(colon + 1), 0LL));
        }
        words.deletearrays();
    }

    static char *writeknownaddrs(vector<knownaddr> &addrs)
    {
        vector<char> buf;
        loopv(addrs)
        {
            defformatstring(word, "%s%s:%lld", i ? " " : "", addrs[i].host, (long long)addrs[i].seen);
            buf.put(word, strlen(word));
        }
        buf.add('\0');
        return newstring(buf.getbuf());
    }

    // where an Admin notice says a server account last signed in from, if anywhere
    const char *knownlast(authuser &u)
    {
        static string s;
        s[0] = '\0';
        vector<knownaddr> addrs;
        readknownaddrs(u.addrs, addrs);
        if(addrs.length()) formatstring(s, ", last signed in from %s on %s", addrs[0].host, addrs[0].seen > 0 ? noticedate(addrs[0].seen) : "?");
        return s;
    }

    // a server account that signed in: a host it hasn't used before is an Admin notice, unless its addresses aren't kept yet, as for
    // one saved before they were kept, which keeps the first quietly
    static void serverauthseen(authuser &u, masterclient &c)
    {
        time_t now = time(NULL);
        vector<knownaddr> addrs;
        readknownaddrs(u.addrs, addrs);
        int found = -1;
        loopv(addrs) if(!strcmp(addrs[i].host, c.name)) { found = i; break; }
        if(found >= 0)
        {
            bool resave = now - addrs[found].seen >= KNOWN_RESAVE;
            knownaddr k = addrs.remove(found);
            k.seen = now;
            addrs.insert(0, k);
            DELETEA(u.addrs);
            u.addrs = writeknownaddrs(addrs);
            if(resave) dirtymasterfile(MFILE_SERV);
            return;
        }
        if(u.addrs)
        {
            if(addrs.empty()) noticef("serveraccount", NOTICE_WARNING, "Server account '%s' signed in for the first time, from %s:%d (%s)", u.name, c.name, c.port, serverdetails(c));
            else
            {
                bigstring known = "";
                loopv(addrs) concformatstring(known, "%s%s (%s)", i ? ", " : "", addrs[i].host, addrs[i].seen > 0 ? noticedate(addrs[i].seen) : "?");
                noticef("serveraccount", NOTICE_WARNING, "Server account '%s' signed in from a new address, %s:%d (%s), where before it signed in from %s", u.name, c.name, c.port, serverdetails(c), known);
            }
        }
        knownaddr k;
        copystring(k.host, c.name);
        k.seen = now;
        addrs.insert(0, k);
        while(addrs.length() > masterserveraddrs) addrs.pop();
        DELETEA(u.addrs);
        u.addrs = writeknownaddrs(addrs);
        dirtymasterfile(MFILE_SERV);
    }

    void confserverauth(masterclient &c, const char *val)
    {
        if(!c.serverauthreq.reqtime || !c.serverauthreq.name[0] || !c.serverauthreq.answer)
        {
            masteroutf(c, "failserverauth\n");
            return;
        }

        string ip;
        if(enet_address_get_host_ip(&c.address, ip, sizeof(ip)) < 0) copystring(ip, "-");

        authuser *u = findauth(serverauthusers, c.serverauthreq);
        int legacy = LEGACY_NONE;
        if(!u)
        {
            masteroutf(c, "failserverauth\n");
            foldnoticef("signin", NOTICE_WARNING, tempformatstring("server changed %s %s", c.serverauthreq.name, ip), "Failed server '%s' from %s:%d (CHANGED)", c.serverauthreq.name, ip, c.port);
            signinpeer(c, "CHANGED", c.serverauthreq.name, true);
        }
        else if(checkserverchallenge(val, c.serverauthreq.answer, u->name) || (legacy = checklegacyauth(c, val, c.serverauthreq.answer, masterauthserverlegacy, false)) == LEGACY_ALLOW)
        {
            masteroutf(c, "succserverauth \"%s\" \"%s\"\n", u->name, u->flags);
            conoutf(colourwhite, "Succeeded server '%s' [%s]\n", u->name, u->flags);
            copystring(c.authhandle, u->name);
            copystring(c.flags, u->flags);
            copystring(c.authkey, u->key);
            serverauthseen(*u, c);
            c.changed = true;
            if(c.listserver) marksiblingschanged(c.address.host, c.authhandle);
        }
        else if(legacy == LEGACY_REFUSE)
        {
            masteroutf(c, "failserverauth\n");
            foldnoticef("signin", NOTICE_WARNING, tempformatstring("server legacy %s %s", u->name, ip), "Failed server '%s' from %s:%d (LEGACY)", u->name, ip, c.port);
            signinpeer(c, "LEGACY", u->name, true);
        }
        else
        {
            masteroutf(c, "failserverauth\n");
            noteauthfail(c);
            authbadkey(c, ip);
            foldnoticef("signin", NOTICE_WARNING, tempformatstring("server badkey %s %s", u->name, ip), "Failed server '%s' from %s:%d (BADKEY)", u->name, ip, c.port);
            signinpeer(c, "BADKEY", u->name, true);
        }

        if(c.serverauthreq.answer) freechallenge(c.serverauthreq.answer);

        c.serverauthreq.reset();
    }

    // servers signed in with a server account, or every one when name is NULL, as after a rehash: one whose account was removed or
    // given a new key loses its standing and is told it isn't signed in, and one whose account's level changed is given the new level
    void checkserverauth(const char *name)
    {
        loopv(masterclients)
        {
            masterclient &c = *masterclients[i];
            if(!c.authhandle[0] || (name && strcmp(c.authhandle, name))) continue;
            authuser *u = serverauthusers.access(c.authhandle);
            bool keep = u && u->key && !strcmp(u->key, c.authkey);
            if(keep && u->flags && !strcmp(u->flags, c.flags)) continue;
            string handle;
            copystring(handle, c.authhandle);
            if(keep)
            {
                copystring(c.flags, u->flags ? u->flags : "");
                masteroutf(c, "succserverauth \"%s\" \"%s\"\n", u->name, c.flags);
                conoutf(colourwhite, "Server '%s' [%s] has its account's new level", handle, c.flags);
            }
            else
            {
                c.authhandle[0] = c.flags[0] = c.authkey[0] = '\0';
                masteroutf(c, "failserverauth\n");
                conoutf(colourwhite, "Server '%s' is no longer signed in, as its account was removed or given a new key", handle);
            }
            c.changed = true;
            if(c.listserver) marksiblingschanged(c.address.host, handle);
        }
    }

    // asks a server what it is playing, as the server browser does; the time it echoes is a random token, so only its own answer counts
    static void sendquery(masterclient &c)
    {
        ucharbuf p(c.pollreq, sizeof(c.pollreq));
        uint token = 0; // from the system, so it shows nothing of a generator anything else uses
        http::randombytes((uchar *)&token, sizeof(token));
        putint(p, int(token&0x3FFFFFFF)|1);
        c.pollreqlen = p.length();
        ENetBuffer buf;
        buf.data = c.pollreq;
        buf.dataLength = c.pollreqlen;
        ENetAddress addr = { c.address.host, enet_uint16(c.port+1) };
        enet_socket_send(pingsocket, &addr, &buf, 1);
    }

    // getstring stops quietly at the end of a packet, so a string counts only when its terminator was there
    static bool pollstring(char *text, ucharbuf &p)
    {
        if(!p.remaining()) return false;
        getstring(text, p, MAXSTRLEN);
        return p.len > 0 && !p.buf[p.len-1];
    }

    // every version sends a name as its colour, Privilege icon and team colour before the name itself, as the server browser shows it
    struct pollplayer
    {
        string name, handle, privilege;
        int colour, teamcolour;
        bool local;
    };

    static void pollname(pollplayer &pp, const char *text)
    {
        pp.colour = pp.teamcolour = -1;
        pp.privilege[0] = '\0';
        pp.local = false;
        const char *s = text;
        if(s[0] == '\f' && s[1] == 's') s += 2;
        int colours = 0;
        while(s[0] == '\f' && (s[1] == '[' || s[1] == '('))
        {
            const char *end = strchr(s+2, s[1] == '[' ? ']' : ')');
            if(!end) break;
            if(s[1] == '[')
            {
                char *num = NULL;
                int c = int(strtol(s+2, &num, 10));
                if(num == end && c >= 0 && c <= 0xFFFFFF)
                {
                    if(!colours) pp.colour = c;
                    else if(colours == 1) pp.teamcolour = c;
                }
                colours++;
            }
            else if(!strncmp(s+2, "$priv", 5) && end-s-7 > 3 && !strncmp(end-3, "tex", 3))
            {
                const char *word = s+7;
                if(!strncmp(word, "local", 5) && end-3 > word+5) { word += 5; pp.local = true; }
                int len = min(int(end-3-word), MAXSTRLEN-1);
                loopi(len) pp.privilege[i] = isalpha(word[i]) ? word[i] : '\0';
                pp.privilege[len] = '\0';
            }
            s = end+1;
        }
        filterstring(pp.name, s, true, true, true, true);
    }

    // what a listed server says it's playing: its map goes in the log when it first says one and whenever it changes,
    // and Master shield looks at it again when any of it changes
    void noteserverstate(masterclient &c, const char *map, int mode, int muts, const vector<const char *> &names)
    {
        if(!c.isserver) return;
        if(strcmp(c.lastmap, map))
        {
            if(c.lastmap[0] && *map)
            {
                int now = int(time(NULL));
                while(c.mapchanges.length() && now - c.mapchanges[0] >= 3600) c.mapchanges.remove(0);
                c.mapchanges.add(now);
            }
            copystring(c.lastmap, map);
            conoutf(colourwhite, "Master peer %s on map '%s' (%d)", c.name, c.lastmap, c.port);
            c.changed = true;
        }
        if(mode != c.lastmode || muts != c.lastmuts) { c.lastmode = mode; c.lastmuts = muts; c.changed = true; }
        bool same = names.length() == c.lastnames.length();
        if(same) loopv(names) if(strcmp(names[i], c.lastnames[i])) { same = false; break; }
        if(!same)
        {
            c.lastnames.deletearrays();
            loopv(names) c.lastnames.add(newstring(names[i]));
            c.changed = true;
        }
    }

    // the query reply has kept one layout since v1.6, so this needs no game knowledge beyond the unit of a state's time left; numbers are passed on as the server's version means them
    static bool parsepoll(masterclient &c, uchar *data, int len)
    {
        if(!c.pollreqlen || len <= c.pollreqlen || memcmp(data, c.pollreq, c.pollreqlen)) return false;
        ucharbuf p(data, len);
        p.len = c.pollreqlen;
        int numplayers = getint(p), numattr = getint(p);
        if(p.overread() || numplayers < 0 || numplayers > MAXCLIENTS || numattr < 14) return false;
        int attr[17] = { 0 };
        attr[15] = attr[16] = -1; // the AI settings, which older servers don't send
        loopi(numattr) // the count is the sender's word, so it stops where the packet does
        {
            int a = getint(p);
            if(p.overread()) break;
            if(i < 17) attr[i] = a;
        }
        if(p.overread()) return false;
        string map, text;
        if(!pollstring(text, p)) return false;
        filterstring(map, text, false);
        if(!pollstring(text, p)) return false; // the description, which the list has from registration
        if(attr[0] >= 227 && !pollstring(text, p)) return false; // the branch, likewise
        static vector<pollplayer> players;
        players.setsize(0);
        loopi(numplayers)
        {
            if(!pollstring(text, p)) return false;
            pollplayer &pp = players.add();
            pollname(pp, text);
            pp.handle[0] = '\0';
        }
        if(attr[0] >= 225) loopi(numplayers)
        {
            if(!pollstring(text, p)) return false;
            filterstring(players[i].handle, text, true, true, true, true);
            string shown;
            displayfilter(shown, players[i].name);
            fillname(c, players[i].handle, shown);
        }

        // seconds left, though newer servers send 0 for a match without a limit, as older ones send -1
        bool playing = attr[13] == POLL_PLAYING || attr[13] == POLL_OVERTIME;
        // except from 266 into 278, which sent milliseconds; while playing the state's time left is the same number then, as it's
        // the time remaining in milliseconds in every version since, so that tells builds of 278 apart; otherwise the version does
        int now = int(time(NULL)), left = attr[3];
        if(attr[0] >= POLL_STATEMILLIS && left > 0 && (playing ? left == attr[14] : attr[0] < POLL_LEFTSECONDS)) left /= 1000;
        int ends = left < 0 || (!left && attr[13] == POLL_PLAYING) ? -1 : now + left;
        // the time left only counts down while playing, so otherwise the end moves with every poll and is kept until the state changes
        if(c.polled && attr[13] == c.polledstate && (!playing || (ends >= 0 && c.polledends >= 0 && abs(ends - c.polledends) <= POLL_DRIFT))) ends = c.polledends;
        c.polledends = ends;
        // a state without a timer ends now, so that moves with the clock without being a change
        int stateends = now + max(attr[0] >= POLL_STATEMILLIS ? attr[14]/1000 : attr[14], 0);
        if(c.polled && attr[13] == c.polledstate && (abs(stateends - c.polledstateends) <= POLL_DRIFT || (stateends <= now && c.polledstateends <= now))) stateends = c.polledstateends;
        c.polledstateends = stateends;
        c.polledstate = attr[13];

        vector<char> buf;
        jsonwriter w(buf);
        w.beginobject();
        w.boolean("polled", true);
        w.num("gameversion", attr[0]);
        if(!c.gamever && attr[0] > 0) c.gamever = attr[0];
        w.str("map", map);
        w.num("modeid", attr[1]);
        w.num("mutators", attr[2]);
        w.num("ends", double(ends));
        w.num("maxplayers", attr[4]);
        w.num("mastermode", attr[5]);
        w.num("gamevars", attr[6]);
        w.num("gamemods", attr[7]);
        if(attr[15] >= 0) w.num("aiskill", attr[15]);
        if(attr[16] >= 0) w.num("aibots", attr[16]);
        w.beginarray("build");
        loopi(5) w.num(NULL, attr[8+i]);
        w.endarray();
        w.num("state", attr[13]);
        w.num("stateends", double(stateends));
        w.beginarray("players");
        loopv(players)
        {
            pollplayer &pp = players[i];
            w.beginobject();
            w.str("name", pp.name);
            if(pp.handle[0]) w.str("handle", pp.handle);
            if(pp.privilege[0]) w.str("privilege", pp.privilege);
            if(pp.local) w.boolean("local", true);
            if(pp.colour >= 0) w.num("colour", pp.colour);
            if(pp.teamcolour >= 0) w.num("teamcolour", pp.teamcolour);
            w.endobject();
        }
        w.endarray();
        w.endobject();
        if(buf.length() >= STATUS_LIMIT) return false;
        buf.add('\0');
        DELETEA(c.polled);
        c.polled = newstring(buf.getbuf());
        c.numplayers = players.length();
        jsonvalue *pst = json::parse(c.polled);
        if(pst)
        {
            vector<char> hashbuf;
            jsonwriter hw(hashbuf);
            writestatusfiltered(hw, pst, STATUS_INC_ALL, true);
            uint sh = listhash(hashbuf);
            if(sh != c.lastshieldhash) { c.lastshieldhash = sh; c.changed = true; }
            delete pst;
        }
        vector<const char *> names;
        loopv(players) names.add(players[i].name);
        noteserverstate(c, map, attr[1], attr[2], names);
        return true;
    }

    static int controlversion = 0, controlchanges = 0; // controlchanges: any change to the master's entries, which saves the file

    int getcontrolversion() { return controlversion; }
    int getcontrolchanges() { return controlchanges; }

    // an entry of this type was added or removed: one linked servers hold sends them the list again, and any is saved
    int controlchanged(int type)
    {
        if(type >= 0 && type < ipinfo::SYNCTYPES) return nextcontrolversion();
        ++controlchanges;
        return controlversion;
    }

    int nextcontrolversion()
    {
        ++controlchanges;
        ++controlversion;
        if(controlversion < 0)
        {
            controlversion = 0;
            loopv(masterclients) masterclients[i]->lastcontrol = -1;
            loopv(control) if(control[i].type < ipinfo::SYNCTYPES && control[i].flag == ipinfo::LOCAL) control[i].version = controlversion;
        }
        return controlversion;
    }

    // sends the whole list in place of the server's last copy, so entries removed here go there too
    static void sendcontrols(masterclient &c)
    {
        masteroutf(c, "clearcontrols\n");
        // without the reasons, which are the moderators' own notes and stay on the master
        loopv(control) if(control[i].type < ipinfo::SYNCTYPES && control[i].flag == ipinfo::LOCAL)
            masteroutf(c, "%s %u %u\n", ipinfotypes[control[i].type], control[i].ip, control[i].mask);
        c.lastcontrol = controlversion;
        c.lastcontrolsent = totalmillis ? totalmillis : 1;
    }

    // only a listed server, as anyone can register one; a server clears its copy each time it registers, so it gets the list again then,
    // though repeating the line can't make it come faster; the master's own game server has the lists already
    static bool controlsdue(masterclient &c)
    {
        if(!c.listserver || c.own) return false;
        return c.lastcontrol < controlversion || !c.lastcontrolsent || ENET_TIME_DIFFERENCE(totalmillis, c.lastcontrolsent) >= uint(CONTROL_RESEND);
    }

    void checkmasterpongs()
    {
        ENetBuffer buf;
        ENetAddress addr;
        static uchar pong[MAXTRANS];
        loopk(PONG_MAXPERFRAME)
        {
            buf.data = pong;
            buf.dataLength = sizeof(pong);
            int len = enet_socket_receive(pingsocket, &addr, &buf, 1);
            if(len <= 0) break;
            if(!addr.port) continue;
            loopv(masterclients)
            {
                masterclient &c = *masterclients[i];
                if(c.address.host == addr.host && c.port+1 == addr.port)
                {
                    if(!c.shouldping && !c.shouldpoll()) continue; // not waiting on a reply, a later entry for the same address may be
                    // listed only on a reply to the query, which starts with its random token, not on any datagram from that port
                    if(c.shouldping && c.pollreqlen && len >= c.pollreqlen && !memcmp(pong, c.pollreq, c.pollreqlen))
                    {
                        c.lastpong = totalmillis ? totalmillis : 1;
                        c.listserver = true;
                        c.shouldping = false;
                        c.lastpoll = c.lastpong; // its answer counts as the first poll
                        c.changed = true;
                        marksiblingschanged(c.address.host, c.authhandle);
                        masteroutf(c, "echo \"ping reply confirmed (on port %d), server is now listed\"\n", addr.port);
                        if(controlsdue(c)) sendcontrols(c);
                        conoutf(colourwhite, "Master peer %s responded to ping request on port %d successfully", c.name, addr.port);
                        // an address that has never listed a server before, by the history every listed one gets
                        if(masterhistorydays && !knownhost(c.name))
                            foldnoticef("listing", NOTICE_INFO, tempformatstring("new %s", c.name), "A server was listed from an address not seen before, %s:%d (%s)%s%s", c.name, c.port, serverdetails(c), c.lastmap[0] ? tempformatstring(" on map '%s'", c.lastmap) : "", reaped(c) ? ", and it is reaped" : "");
                    }
                    if(c.shouldpoll() && parsepoll(c, pong, len))
                    {
                        c.pollwaiting = false;
                        c.pollmisses = 0;
                    }
                    break;
                }
            }
        }
    }

    template<size_t N> static inline void statfilterstring(uchar (&dst)[N], const char *src, size_t len = 0)
    {
        char tmp[N];
        filterstring(tmp, src, true, true, true, false, false, len ? len : N-1);
        encodeutf8(dst, N-1, (uchar*)tmp, N-1);
    }

    // an HTTP request or header line, which no master command looks like
    static bool ishttpline(char **w, int numargs)
    {
        if(numargs <= 0) return false;
        static const char * const methods[] = { "GET", "POST", "HEAD", "PUT", "DELETE", "OPTIONS", "PATCH", "CONNECT", "TRACE" };
        loopi(sizeof(methods)/sizeof(methods[0])) if(!strcmp(w[0], methods[i])) return true;
        size_t len = strlen(w[0]);
        if(len > 1 && w[0][len-1] == ':') return true;
        const char *v = w[numargs-1];
        return numargs >= 2 && !strncmp(v, "HTTP/", 5) && isdigit((uchar)v[5]);
    }

    bool checkmasterclientinput(masterclient &c)
    {
        if(c.inputpos < 0) return false;
        const int MAXWORDS = 24;
        char *w[MAXWORDS];
        const char *p = c.input;
        for(char *end;; p = end)
        {
            end = (char *)memchr(p, '\n', &c.input[c.inputpos] - p);
            if(!end) break;
            for(char *nul = (char *)memchr(p, '\0', end - p); nul; nul = (char *)memchr(nul + 1, '\0', end - (nul + 1))) *nul = ' ';
            *end++ = '\0';
            notepeerline(c, p);
            if(c.ishttp || c.shouldpurge) continue; // eat up the rest of the bytes, we've done our bit, a list ends the connection

            //conoutf(colourwhite, "{%s} %s", c.name, p);
            int numargs = MAXWORDS;
            loopi(MAXWORDS)
            {
                w[i] = (char *)"";
                if(i >= numargs) continue;
                char *s = parsetext(p);
                if(s) w[i] = s;
                else numargs = i;
            }

            if(!strcmp(w[0], "GET") && w[1] && *w[1] == '/') // cheap server-to-http hack
            {
                peerevent e(PEER_TCPHTTP, c.address.host);
                notepeer(e.setwhat(w[0]).setpath(w[1]));
                loopi(numargs)
                {
                    if(i)
                    {
                        if(i == 1)
                        {
                            char *q = newstring(&w[i][1]);
                            delete[] w[i];
                            w[i] = q;
                        }
                        w[i-1] = w[i];
                    }
                    else delete[] w[i];
                }
                w[numargs-1] = (char *)"";
                numargs--;
                c.ishttp = c.shouldpurge = true;
            }
            else if(ishttpline(w, numargs))
            {
                // a web page can POST to this port from a visitor's address, so the body never runs as commands
                c.ishttp = c.shouldpurge = true;
                peerevent e(PEER_TCPHTTP, c.address.host);
                notepeer(e.setwhat(w[0]).setpath(numargs > 1 ? w[1] : ""));
                loopi(numargs) DELETEA(w[i]);
                continue;
            }
            bool found = false, server = !strcmp(w[0], "server");
            if((server || !strcmp(w[0], "quick")) && !c.ishttp)
            {
                c.lastactivity = totalmillis ? totalmillis : 1;
                int newport = w[1] && *w[1] ? clamp(atoi(w[1]), 1, LISTPORT_MAX) : SERVER_PORT;
                // another connection from the address on that port is an older one of the same server, as when it restarted before its
                // old connection timed out, so it is unlisted now and dropped on the next pass rather than being listed twice
                if(server) loopvj(masterclients)
                {
                    masterclient &o = *masterclients[j];
                    if(&o == &c || o.replaced || !o.isserver || o.address.host != c.address.host || o.port != newport) continue;
                    if(o.listserver) { o.listserver = false; marksiblingschanged(o.address.host, o.authhandle); }
                    o.shouldping = false;
                    o.replaced = true;
                    conoutf(colourwhite, "Master peer %s replaced its older connection on port %d", c.name, newport);
                }
                if(!server && c.isserver)
                {
                    // a listed server would move onto the default port without a ping there
                    masteroutf(c, "error \"already registered as a server, quick sessions are for unlisted peers\"\n");
                }
                else if(!server)
                {
                    c.port = newport;
                    c.gamever = w[2] && *w[2] ? max(atoi(w[2]), 0) : 0;
                    c.isquick = true;
                    masteroutf(c, "echo \"session initiated, awaiting auth requests\"\n");
                    conoutf(colourwhite, "Master peer %s quickly checking auth request", c.name);
                }
                else
                {
                    bool pending = c.shouldping && c.port == newport;
                    if(c.port != newport)
                    {
                        // a new port has to answer a ping before it is listed
                        bool waslisted = c.listserver;
                        c.listserver = c.shouldping = false;
                        if(waslisted) marksiblingschanged(c.address.host, c.authhandle);
                        c.port = newport;
                    }
                    bool own = ownserveraddress(c.address.host, c.port);
                    if(own && !c.own) conoutf(colourwhite, "Master peer %s is this master's own game server (%d), which isn't sent the control lists", c.name, c.port);
                    c.own = own;
                    ENetAddress address = { ENET_HOST_ANY, enet_uint16(c.port) };
                    c.version = w[3] && *w[3] ? atoi(w[3]) : (w[2] && *w[2] ? 150 : 0);
                    c.gamever = w[5] && *w[5] ? max(atoi(w[5]), 0) : 0;
                    // control characters would reach clients as script through the list, colours stay in the description
                    c.desc[0] = '\0';
                    if(w[4] && *w[4])
                    {
                        copystring(c.desc, w[4], MAXSDESCLEN+1);
                        filterstring(c.desc, c.desc, true, false, true, true, false);
                    }
                    if(!c.desc[0]) formatstring(c.desc, "%s:[%d]", c.name, c.port);
                    c.branch[0] = '\0';
                    if(w[6] && *w[6])
                    {
                        copystring(c.branch, w[6], MAXBRANCHLEN+1);
                        filterstring(c.branch, c.branch, true, true, false);
                    }
                    if(!c.branch[0]) copystring(c.branch, "?");
                    // only an address, as a name would be looked up, waiting on whoever answers for it
                    if(w[2] && *w[2] && strcmp(w[2], "*") && (enet_address_set_host_ip(&address, w[2]) < 0 || address.host != c.address.host))
                    {
                        bool waslisted = c.listserver;
                        c.listserver = c.shouldping = false;
                        if(waslisted) marksiblingschanged(c.address.host, c.authhandle);
                        string said;
                        filterstring(said, w[2], true, true, true, true, false, 64);
                        masteroutf(c, "echo %s\n", escapestring(tempformatstring("server IP '%s' does not match origin '%s', server will not be listed", said, c.name)));
                        peerevent e(PEER_CLAIMMISMATCH, c.address.host, c.port);
                        e.target = peertarget(w[2], c.address.host);
                        notepeer(e.setname(w[2]));
                        foldnoticef("listing", NOTICE_WARNING, tempformatstring("mismatch %s", c.name), "Server %s:%d (%s) wasn't listed, as it said its address is '%s'", c.name, c.port, serverdetails(c), said);
                    }
                    else if(masterminver && c.version < masterminver)
                    {
                        bool waslisted = c.listserver;
                        c.listserver = c.shouldping = false;
                        if(waslisted) marksiblingschanged(c.address.host, c.authhandle);
                        masteroutf(c, "echo \"server version '%d' is no longer supported (need: %d), please update at %s\"\n", c.version, masterminver, versionurl);
                        peerevent e(PEER_OLDVERSION, c.address.host, c.port);
                        notepeer(e.setdetail("version %d", c.version));
                        foldnoticef("listing", NOTICE_WARNING, tempformatstring("version %s", c.name), "Server %s:%d (%s) wasn't listed, as version %d is older than the %d it needs", c.name, c.port, serverdetails(c), c.version, masterminver);
                    }
                    else
                    {
                        // servers repeat this every masterinterval, and an older ping would never be retried, which stopped polling for good,
                        // but a round still under way keeps its count so repeating the line can't hold off the unlisting
                        if(!pending) c.numpings = c.lastping = 0;
                        c.shouldping = true;
                        if(controlsdue(c)) sendcontrols(c);
                        if(c.isserver)
                        {
                            masteroutf(c, "echo \"server updated (port %d), sending ping request (on port %d)\"\n", c.port, c.port+1);
                            conoutf(colourwhite, "Master peer %s updated server info (%d)", c.name, c.port);
                        }
                        else
                        {
                            if(*masterscriptserver) masteroutf(c, "%s\n", masterscriptserver);
                            masteroutf(c, "echo \"server registered (port %d), sending ping request (on port %d)\"\n", c.port, c.port+1);
                            conoutf(colourwhite, "Master peer %s registered as a server (%d)", c.name, c.port);
                            c.connected = int(time(NULL));
                            notereconnect(c.address.host);
                            peerevent e(PEER_REGISTER, c.address.host, c.port);
                            notepeer(e.setdetail("version %d %s", c.version, c.branch));
                        }
                        c.isserver = true;
                        c.changed = true;
                    }
                }
                found = true;
            }
            if(!strcmp(w[0], "version") || !strcmp(w[0], "update"))
            {
                masteroutf(c, "setversion %d %d\n", mastermainver ? mastermainver : server::getver(0), mastergamever ? mastergamever : server::getver(1));
                if(*masterscriptclient && !strcmp(w[0], "update")) masteroutf(c, "%s\n", masterscriptclient);
                if(verbose) conoutf(colourwhite, "Master peer %s was sent the version", c.name);
                c.shouldpurge = found = true;
            }
            if(!strcmp(w[0], "list") || !strcmp(w[0], "update"))
            {
                int servs = 0;
                masteroutf(c, "clearservers\n");
                loopvj(masterclients)
                {
                    masterclient &s = *masterclients[j];
                    if(!s.listserver || !showserver(s, c.address.host, PRIV_NONE)) continue;
                    masteroutf(c, "addserver %s %d %d %s %s %s %s\n", s.name, s.port, s.priority(), escapestring(s.desc), escapestring(s.authhandle), escapestring(s.flags), escapestring(s.branch));
                    servs++;
                }
                conoutf(colourwhite, "Master peer %s was sent %d server(s)", c.name, servs);
                c.shouldpurge = found = true;
            }
            if(!strcmp(w[0], "webapi") && c.link >= 0)
            {
                // only sent over the link, as older masters answer anything unknown with an error
                c.webport = clamp(atoi(w[1]), 0, 65535);
                c.relay = clamp(atoi(w[2]), 0, 2);
                copystring(c.fingerprint, w[3]);
                for(char *f = c.fingerprint; *f; f++) if(!isxdigit(*f)) { *f = '\0'; break; }
                c.bridge = w[4] && *w[4] ? clamp(atoi(w[4]), 0, 1) : -1; // older servers don't send it, and can't be bridged
                c.vouch = w[5] && atoi(w[5]) > 0; // nor this, and can't be given Sessions from remembered sign-ins
                relayresubscribe(c);
                found = true;
            }
            if(c.isserver || c.isquick)
            {
                if(!strcmp(w[0], "reqauth")) { reqauth(c, uint(strtoul(w[1], NULL, 10)), w[2], w[3]); found = true; }
                if(!strcmp(w[0], "vouched") && c.link >= 0) { signinvouched(c, uint(strtoul(w[1], NULL, 10)), w[2], w[3], atoi(w[4]) != 0, atoi(w[5]), NULL); found = true; }
                if(!strcmp(w[0], "failvouch") && c.link >= 0) { signinvouched(c, uint(strtoul(w[1], NULL, 10)), NULL, NULL, false, 0, *w[2] ? w[2] : "this server refused the session"); found = true; }
                if(!strcmp(w[0], "reqserverauth")) { reqserverauth(c, w[1]); found = true; }
                if(!strcmp(w[0], "confauth")) { confauth(c, uint(strtoul(w[1], NULL, 10)), w[2]); found = true; }
                if(!strcmp(w[0], "confserverauth")) { confserverauth(c, w[1]); found = true; }
                // stats were removed from the master, older servers still send these, so they are ignored without a reply
                if(!strcmp(w[0], "reqauthstats") || !strcmp(w[0], "stats")) found = true;
            }
            if(w[0] && *w[0] && !found)
            {
                string cmd;
                filterstring(cmd, w[0], true, true, true, true, false, 64);
                masteroutf(c, "error %s\n", escapestring(tempformatstring("unknown command %s", cmd)));
                if(!c.ishttp) // HTTP on this port was noted as such
                {
                    peerevent e(PEER_TCPUNKNOWN, c.address.host, c.isserver ? c.port : 0);
                    notepeer(e.setwhat(cmd).setdetail("%s", c.isserver ? "server" : (c.link >= 0 ? "link" : "")));
                }
                // from peers that aren't listing a server, such as scans, they share one, so many addresses can't flood the notices;
                // a server's go by its address, as it picks its own port and could make a key for each
                foldnoticef("listing", NOTICE_WARNING, c.isserver ? tempformatstring("unknown %s", c.name) : "unknown peer", "Master peer %s%s sent an unknown command: %s", c.name, c.isserver ? tempformatstring(":%d (%s)", c.port, serverdetails(c)) : "", cmd);
                // junk before server or quick ends it, so commands can't be smuggled in after it
                if(!c.isserver && !c.isquick && c.link < 0) c.shouldpurge = true;
            }
            loopi(numargs) DELETEA(w[i]);
        }
        c.inputpos = &c.input[c.inputpos] - p;
        memmove(c.input, p, c.inputpos);
        return !c.outputfull && c.inputpos < (int)sizeof(c.input)-1;
    }

    // game servers on the Web API link, carrying the same lines as the socket
    masterclient *findlink(int id)
    {
        loopv(masterclients) if(masterclients[i]->link == id) return masterclients[i];
        return NULL;
    }

    bool reaped(masterclient &c)
    {
        return checkipinfo(control, ipinfo::REAP, c.address.host) != NULL;
    }

    bool showserver(masterclient &c, uint host, int priv)
    {
        return !reaped(c) || c.address.host == host || priv >= mastershieldlock;
    }

    // banned everywhere or blocked from the master, either of which shuts it out here
    bool barred(uint host)
    {
        loopv(control) if((control[i].type == ipinfo::BAN || control[i].type == ipinfo::BLOCK) && (host & control[i].mask) == control[i].ip) return true;
        return false;
    }

    static bool allowpeer(uint host)
    {
        if(checkipinfo(control, ipinfo::EXCEPT, host) || checkipinfo(control, ipinfo::TRUST, host)) return true;
        if(barred(host)) return false;
        if(masterduplimit)
        {
            int dups = 0;
            loopv(masterclients) if(masterclients[i]->priority() <= 0 && masterclients[i]->address.host == host) dups++;
            if(dups >= masterduplimit) return false;
        }
        return true;
    }

    static void linkevent(httpwsevent &e, void *ctx)
    {
        switch(e.type)
        {
            case WSEV_OPEN:
            {
                // game servers send no Origin, so one that does is a web page using its visitor's address
                if(masterclients.length() >= MASTER_LIMIT || !e.req || e.req->origin || !allowpeer(e.req->ip))
                {
                    // one already banned says nothing new
                    if(e.req && !barred(e.req->ip))
                    {
                        peerevent p(PEER_LINKREFUSED, e.req->ip);
                        notepeer(p.setdetail("%s", masterclients.length() >= MASTER_LIMIT ? "full" : (e.req->origin ? "origin" : "duplicates")));
                    }
                    http::wsclose(e.id, 1008);
                    break;
                }
                masterclient *c = new masterclient;
                c->link = e.id;
                c->linksecure = e.req->secure || e.req->local;
                c->socket = ENET_SOCKET_NULL;
                c->address.host = e.req->ip;
                c->address.port = 0;
                c->lastactivity = totalmillis ? totalmillis : 1;
                copystring(c->name, e.req->addr);
                masterclients.add(c);
                if(verbose) conoutf(colourwhite, "Master peer %s connected over the Web API link", c->name);
                break;
            }
            case WSEV_MESSAGE:
            {
                masterclient *c = findlink(e.id);
                if(!c) break;
                c->lastactivity = totalmillis ? totalmillis : 1;
                // JSON is only worth parsing from a listed server, so until then it is kept as small as a status, which is all it may send
                bool dropped = false;
                if(e.opcode == WS_BINARY)
                {
                    const char *end = e.len && e.data[0] == '{' ? (const char *)memchr(e.data, '\0', e.len) : NULL;
                    if(end) dropped = (!c->listserver && end - e.data >= STATUS_LIMIT) || !relayjson(*c, e.data, int(end - e.data), end + 1, e.len - int(end - e.data) - 1);
                }
                else if(e.len && e.data[0] == '{') dropped = (!c->listserver && e.len >= STATUS_LIMIT) || !relayjson(*c, e.data, e.len);
                else
                {
                    if(c->inputpos + e.len >= int(sizeof(c->input)) - 1) { loopv(masterclients) if(masterclients[i] == c) { purgemasterclient(i); break; } break; }
                    memcpy(&c->input[c->inputpos], e.data, e.len);
                    c->inputpos += e.len;
                    c->input[c->inputpos] = '\0';
                    if(!checkmasterclientinput(*c)) loopv(masterclients) if(masterclients[i] == c) { purgemasterclient(i); break; }
                    break;
                }
                if(dropped) loopv(masterclients) if(masterclients[i] == c) { purgemasterclient(i); break; }
                break;
            }
            case WSEV_CLOSE:
            {
                // the link is already gone from http's sockets, so the wsclose in the purge finds nothing to close
                loopv(masterclients) if(masterclients[i]->link == e.id) { purgemasterclient(i); break; }
                break;
            }
        }
    }

    void check()
    {
        savemasterfiles();
        if(masterserver) { checkmail(); checktickets(); }
        if(mastersocket == ENET_SOCKET_NULL || pingsocket == ENET_SOCKET_NULL) return;

        ENetSocketSet readset, writeset;
        ENetSocket maxsock = max(mastersocket, pingsocket);

        ENET_SOCKETSET_EMPTY(readset);
        ENET_SOCKETSET_EMPTY(writeset);
        ENET_SOCKETSET_ADD(readset, mastersocket);
        ENET_SOCKETSET_ADD(readset, pingsocket);

        checkmasterlinks();
        loopv(masterclients)
        {
            masterclient &c = *masterclients[i];
            if(c.authreqs.length()) purgeauths(c);

            if(c.shouldping && (!c.lastping || ((!c.lastpong || ENET_TIME_GREATER(c.lastping, c.lastpong)) && ENET_TIME_DIFFERENCE(totalmillis, c.lastping) > uint(masterpingdelay))))
            {
                if(c.numpings < masterpingtries)
                {
                    c.numpings++;
                    c.lastping = totalmillis ? totalmillis : 1;
                    sendquery(c);
                }
                else
                {
                    bool waslisted = c.listserver;
                    c.listserver = c.shouldping = false;
                    if(waslisted) marksiblingschanged(c.address.host, c.authhandle);
                    masteroutf(c, "error \"ping attempts failed (tried %d times on port %d), server will not be listed\"\n", c.numpings, c.port+1);
                    conoutf(colourorange, "Server %s:%d (%s) wasn't listed, as it didn't answer %d pings on port %d", c.name, c.port, serverdetails(c), c.numpings, c.port+1);
                    peerevent e(PEER_PINGFAILED, c.address.host, c.port);
                    notepeer(e.setname(c.desc).setdetail("version %d %s", c.version, c.branch));
                    // a server that can't be reached holds no place here, as anyone can register one; it connects again at its next registration
                    if(c.link >= 0) { purgemasterclient(i--); continue; }
                    c.shouldpurge = true;
                }
            }

            if(masterpollinterval && c.listserver && !c.shouldping && c.shouldpoll() && ENET_TIME_DIFFERENCE(totalmillis, c.lastpoll) >= uint(masterpollinterval)*1000)
            {
                if(c.pollwaiting)
                {
                    c.pollmisses++;
                    c.changed = true;
                    if(c.pollmisses >= masterpollmisses)
                    {
                        DELETEA(c.polled);
                        c.numplayers = -1;
                    }
                }
                c.pollwaiting = true;
                c.lastpoll = totalmillis ? totalmillis : 1;
                sendquery(c);
            }

            if(c.listserver && !c.own && c.lastcontrol < controlversion) sendcontrols(c);
            if(c.outputfull || c.replaced) { purgemasterclient(i--); continue; }
            if(c.link >= 0) continue;

            if(c.outputpos < c.output.length()) ENET_SOCKETSET_ADD(writeset, c.socket);
            else ENET_SOCKETSET_ADD(readset, c.socket);

            maxsock = max(maxsock, c.socket);
        }

        if(enet_socketset_select(maxsock, &readset, &writeset, 0) <= 0) return;

        if(ENET_SOCKETSET_CHECK(readset, pingsocket)) checkmasterpongs();

        if(ENET_SOCKETSET_CHECK(readset, mastersocket)) for(;;)
        {
            ENetAddress address;
            ENetSocket masterclientsocket = enet_socket_accept(mastersocket, &address);

            if(masterclients.length() >= MASTER_LIMIT || (masterclientsocket != ENET_SOCKET_NULL && !SOCKETSETVALID(masterclientsocket)))
            {
                enet_socket_destroy(masterclientsocket);
                break;
            }

            if(!checkipinfo(control, ipinfo::EXCEPT, address.host) && !checkipinfo(control, ipinfo::TRUST, address.host))
            {
                if(barred(address.host))
                {
                    enet_socket_destroy(masterclientsocket);
                    break;
                }

                if(masterduplimit && !checkipinfo(control, ipinfo::TRUST, address.host))
                {
                    int dups = 0;
                    loopv(masterclients)
                        if(masterclients[i]->priority() <= 0 && masterclients[i]->address.host == address.host)
                            dups++;

                    if(dups >= masterduplimit)
                    {
                        enet_socket_destroy(masterclientsocket);
                        break;
                    }
                }
            }

            if(masterclientsocket != ENET_SOCKET_NULL)
            {
                masterclient *c = new masterclient;
                c->address = address;
                c->socket = masterclientsocket;
                c->lastactivity = totalmillis ? totalmillis : 1;
                masterclients.add(c);
                if(enet_address_get_host_ip(&c->address, c->name, sizeof(c->name)) < 0) copystring(c->name, "unknown");
                if(verbose) conoutf(colourwhite, "Master peer %s connected", c->name);
            }

            break;
        }

        // peers are checked against the bans and blocks as they connect, so those already here only again once the entries change,
        // or a minute on, for one a server account no longer spares
        static int barchecked = -1, barcheckmillis = 0;
        bool recheck = getcontrolchanges() != barchecked || totalmillis - barcheckmillis >= 60000;
        if(recheck) { barchecked = getcontrolchanges(); barcheckmillis = totalmillis; }
        loopv(masterclients)
        {
            masterclient &c = *masterclients[i];
            if(c.link >= 0) continue;
            if(c.outputpos < c.output.length() && ENET_SOCKETSET_CHECK(writeset, c.socket))
            {
                ENetBuffer buf;
                buf.data = (void *)&c.output[c.outputpos];
                buf.dataLength = c.output.length()-c.outputpos;

                int res = enet_socket_send(c.socket, NULL, &buf, 1);
                if(res >= 0)
                {
                    c.outputpos += res;
                    if(c.outputpos >= c.output.length())
                    {
                        c.output.setsize(0);
                        c.outputpos = 0;
                        if(c.shouldpurge) { purgemasterclient(i--); continue; }
                    }
                }
                else { purgemasterclient(i--); continue; }
            }

            if(ENET_SOCKETSET_CHECK(readset, c.socket))
            {
                ENetBuffer buf;
                buf.data = &c.input[c.inputpos];
                buf.dataLength = sizeof(c.input)-1 - c.inputpos;

                int res = enet_socket_receive(c.socket, NULL, &buf, 1);
                if(res > 0)
                {
                    c.inputpos += res;
                    c.input[c.inputpos] = '\0';
                    if(!checkmasterclientinput(c)) { purgemasterclient(i--); continue; }
                }
                else { purgemasterclient(i--); continue; }
            }

            if(int(ENET_TIME_DIFFERENCE(totalmillis, c.lastactivity)) >= (c.isserver ? masterservertime : masterclienttime))
            {
                purgemasterclient(i--);
                continue;
            }

            if(recheck && barred(c.address.host) && c.priority() <= 0 && !checkipinfo(control, ipinfo::EXCEPT, c.address.host) && !checkipinfo(control, ipinfo::TRUST, c.address.host))
            {
                purgemasterclient(i--);
                continue;
            }
        }
    }

    // remembered sign-ins: an account's long-lived sign-in on the master, which vouches for Sessions on linked game servers so they never see it

    void cleanup()
    {
        if(masterserver) { savehistory(); savequeue(); savepeerrecord(); if(signindirty) savesignins(); savemasterfiles(true); cleanupmail(); cleanupaccounts(); cleanuplinks(); }
        loopvrev(masterclients) purgemasterclient(i);
        if(mastersocket != ENET_SOCKET_NULL) enet_socket_destroy(mastersocket);
    }

    void reload()
    {
        savemasterfiles(true); // anything changed since the last frame, before the files are read again
        setmasterfilesloading(true);
        clearauth();
        signincheck = true; // the accounts are loaded again before the next check, which drops sign-ins whose account changed
    }
}
