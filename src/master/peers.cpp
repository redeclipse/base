#include "engine.h"
#include "master.h"

namespace master
{
    // Peer events: fixed points in the master note what a peer did there, such as asking the relay for a server that isn't listed, and
    // Master shield keeps the last SHIELD_EVENTKEEP for its administrators. They say what happened, never how bad it is
    VAR(0, shieldevents, 0, 1, 1); // whether Peer events are noted at all
    VAR(0, shieldeventrate, 1, 20, 1000); // Peer events from one address in a second that run modulators, past which they only fill its flood bucket
    VAR(0, shieldlocalhold, 0, 1, 1); // hold what modulators say about loopback, which test harnesses lift as they run there
    SVAR(0, mastershieldrecord, "mastershield.dat"); // each address's offences, kept across restarts so a ban grows each time it comes back

    #define PEER_BUCKETS 16 // named buckets an address keeps
    #define PEER_DISTINCT 16 // values a bucket remembers so each counts once
    #define SHIELD_EVENTSTEPS 20000 // how many instructions a modulator may run on one Peer event

    #define PEERKIND(name, word) word,
    const char * const peerkinds[PEER_MAX] = { PEERKINDS(PEERKIND) };
    #undef PEERKIND
    const char * const peertargets[PEERTARGET_MAX] = { "", "public", "special", "name", "self" };

    // printable ASCII cut to len, anything else as ?
    static void peercopy(char *dst, const char *s, int len)
    {
        int n = 0;
        for(; s && *s && n < len; s++) dst[n++] = uchar(*s) >= 0x20 && uchar(*s) < 0x7F ? *s : '?';
        dst[n] = '\0';
    }

    peerevent &peerevent::setwhat(const char *s) { peercopy(what, s, 64); return *this; }
    peerevent &peerevent::setpath(const char *s) { peercopy(path, s, 120); return *this; }
    peerevent &peerevent::setname(const char *s) { peercopy(name, s, 64); return *this; }
    peerevent &peerevent::setdetail(const char *fmt, ...)
    {
        defvformatstring(s, fmt, fmt);
        peercopy(detail, s, 120);
        return *this;
    }

    // IANA's special-purpose IPv4 blocks and multicast, none of which can be a reachable listed server
    static const struct { uint base; int bits; } peerspecial[] = {
        { 0x00000000, 8 }, { 0x0A000000, 8 }, { 0x64400000, 10 }, { 0x7F000000, 8 }, { 0xA9FE0000, 16 }, { 0xAC100000, 12 }, { 0xC0000000, 24 },
        { 0xC0000200, 24 }, { 0xC0A80000, 16 }, { 0xC6120000, 15 }, { 0xC6336400, 24 }, { 0xCB007100, 24 }, { 0xE0000000, 4 }, { 0xF0000000, 4 }
    };

    // what an address a peer named is: not four numbers, the peer's own, one of the special blocks, or any other
    int peertarget(const char *addr, uint from)
    {
        uchar b[4];
        const char *s = addr;
        loopi(4)
        {
            int n = strspn(s, "0123456789");
            if(!n || n > 3 || atoi(s) > 255 || (i < 3 ? s[n] != '.' : s[n] != '\0')) return PEERTARGET_NAME;
            b[i] = uchar(atoi(s));
            s += n + 1;
        }
        union { uchar b[4]; uint i; } net;
        memcpy(net.b, b, 4);
        if(net.i == from) return PEERTARGET_SELF;
        uint host = (uint(b[0])<<24) | (uint(b[1])<<16) | (uint(b[2])<<8) | uint(b[3]);
        if(host == 0xC0000009 || host == 0xC000000A) return PEERTARGET_PUBLIC; // anycast in 192.0.0.0/24, reachable anywhere
        loopi(sizeof(peerspecial)/sizeof(peerspecial[0])) if((host >> (32 - peerspecial[i].bits)) == (peerspecial[i].base >> (32 - peerspecial[i].bits))) return PEERTARGET_SPECIAL;
        return PEERTARGET_PUBLIC;
    }

    // CrowdSec's leaky bucket: weight goes in, and it leaks out at one each leak seconds; past its capacity it overflows and empties
    struct peerbucket
    {
        uint name;
        char label[48]; // the modulator's name and its own, for administrators
        float level, leak;
        int last, numdistinct, nextdistinct;
        uint distinct[PEER_DISTINCT];
    };

    struct peerrecord
    {
        vector<peerbucket> buckets;
        float flood; // events past shieldeventrate in a second, leaking one a second
        int lastseen, second, secondcount, floodlast;

        peerrecord() : flood(0), lastseen(0), second(0), secondcount(0), floodlast(0) {}
    };

    // the buckets of each address, kept for at most SHIELD_PEERS, forgetting the one seen longest ago
    struct peertable
    {
        hashtable<uint, peerrecord> records;

        peerrecord &get(uint ip, int now)
        {
            peerrecord *r = records.access(ip);
            if(!r)
            {
                if(records.numelems >= SHIELD_PEERS)
                {
                    uint oldest = 0;
                    int seen = INT_MAX;
                    enumeratekt(records, uint, k, peerrecord, v, if(v.lastseen < seen) { seen = v.lastseen; oldest = k; });
                    records.remove(oldest);
                }
                r = &records[ip];
            }
            r->lastseen = now;
            return *r;
        }
    };

    // what an address did that Master shield acted on: automatic bans, blocks and reaps from any modulator, as fail2ban counts
    // across every jail, forgotten shieldrecall days after the last
    struct peeroffence
    {
        int count, last;
    };

    struct peerstate
    {
        vector<peerevent> ring;
        int next, lastid;
        peertable live;
        hashtable<uint, peeroffence> offences;
        bool offencesdirty;
        peerevent *cur; // the event modulators are running on, its address's buckets and the modulator running
        peerrecord *currecord;
        shieldmodulator *curmod;

        peerstate() : next(0), lastid(0), offencesdirty(false), cur(NULL), currecord(NULL), curmod(NULL) {}
    };
    static peerstate peers;

    uint shieldpeerip() { return peers.cur ? peers.cur->ip : 0; }

    // an address's offences still counting, and when the last was
    static int offencesof(uint ip, int now, int *last = NULL)
    {
        peeroffence *o = peers.offences.access(ip);
        if(last) *last = o ? o->last : 0;
        if(!o || now - o->last >= shieldrecall * 86400) return 0;
        return o->count;
    }

    void shieldoffence(uint ip)
    {
        int now = int(time(NULL)), count = offencesof(ip, now);
        if(!peers.offences.access(ip) && peers.offences.numelems >= SHIELD_RECORDS)
        {
            uint oldest = 0;
            int last = INT_MAX;
            enumeratekt(peers.offences, uint, k, peeroffence, v, if(v.last < last) { last = v.last; oldest = k; });
            peers.offences.remove(oldest);
        }
        peeroffence &o = peers.offences[ip];
        o.count = count + 1;
        o.last = now;
        peers.offencesdirty = true;
    }

    // how long an action on an address lasts: its own or shieldbantime, grown by shieldbangrow for each offence still counting unless fixed,
    // with up to shieldbanjitter percent more at random, and never past shieldbanmax
    int shieldescalate(uint ip, int duration, bool fixed, int &offences)
    {
        offences = offencesof(ip, int(time(NULL)));
        double secs = duration ? duration : shieldbantime * 86400.0, most = shieldbanmax * 86400.0;
        if(!fixed) loopi(offences) { secs *= shieldbangrow; if(secs >= most) break; }
        secs = min(secs, most);
        if(shieldbanjitter > 0) secs += secs * shieldbanjitter / 100.0 * (rnd(10001) / 10000.0);
        return int(min(secs, most));
    }

    // ", offence 3 in 30 days" for one that offended twice before
    const char *shieldoffencesaid(int offences)
    {
        static string s;
        if(offences <= 0) s[0] = '\0';
        else formatstring(s, ", offence %d in %d days", offences + 1, shieldrecall);
        return s;
    }

    static void leakbucket(peerbucket &b, int now)
    {
        if(b.leak > 0 && now > b.last) b.level = max(b.level - (now - b.last)/b.leak, 0.0f);
        b.last = now;
        if(b.level <= 0) b.numdistinct = b.nextdistinct = 0;
    }

    // each modulator's buckets are its own, as a scenario's are in CrowdSec, so two can use the same name
    static peerbucket *findbucket(peerrecord &r, const char *name, int now, bool make)
    {
        defformatstring(label, "%s: %s", peers.curmod ? peers.curmod->name : "", name);
        uint h = hthash(label);
        loopv(r.buckets) if(r.buckets[i].name == h) { leakbucket(r.buckets[i], now); return &r.buckets[i]; }
        if(!make) return NULL;
        peerbucket *b = NULL;
        if(r.buckets.length() < PEER_BUCKETS) b = &r.buckets.add();
        else loopv(r.buckets) if(!b || r.buckets[i].last < b->last) b = &r.buckets[i];
        b->name = h;
        copystring(b->label, label, sizeof(b->label));
        b->level = b->leak = 0;
        b->last = now;
        b->numdistinct = b->nextdistinct = 0;
        return b;
    }

    static void leakflood(peerrecord &r, int now)
    {
        if(now > r.floodlast) r.flood = max(r.flood - (now - r.floodlast), 0.0f);
        r.floodlast = now;
    }

    // shieldbucket <name> <capacity> <leak seconds> [weight] [distinct]: 1 when this overflows it
    ICOMMAND(IDF_SAFE, shieldbucket, "sffss", (const char *name, float *capacity, float *leak, const char *weight, const char *distinct),
    {
        if(!peers.cur || !name || !*name) { intret(0); return; }
        peerbucket *b = findbucket(*peers.currecord, name, peers.cur->time, true);
        b->leak = max(*leak, 0.0f);
        if(distinct && *distinct)
        {
            uint h = hthash(distinct);
            loopi(b->numdistinct) if(b->distinct[i] == h) { intret(0); return; }
            b->distinct[b->nextdistinct] = h;
            b->nextdistinct = (b->nextdistinct + 1)%PEER_DISTINCT;
            if(b->numdistinct < PEER_DISTINCT) b->numdistinct++;
        }
        b->level += weight && *weight ? max(float(atof(weight)), 0.0f) : 1.0f;
        if(b->level <= *capacity) { intret(0); return; }
        b->level = 0;
        b->numdistinct = b->nextdistinct = 0;
        intret(1);
    });

    // shieldbucketlevel <name>: how full it is now, flood being the events past shieldeventrate
    ICOMMAND(IDF_SAFE, shieldbucketlevel, "s", (const char *name),
    {
        if(!peers.cur || !name) { floatret(0); return; }
        if(!strcmp(name, "flood")) { leakflood(*peers.currecord, peers.cur->time); floatret(peers.currecord->flood); return; }
        peerbucket *b = findbucket(*peers.currecord, name, peers.cur->time, false);
        floatret(b ? b->level : 0.0f);
    });

    static const char *peerip(uint ip);

    // shieldevent <field>: the Peer event a modulator is running on
    ICOMMAND(IDF_SAFE, shieldevent, "s", (const char *field),
    {
        peerevent *e = peers.cur;
        if(!e || !field) { result(""); return; }
        if(!strcmp(field, "kind")) result(peerkinds[clamp(e->kind, 0, PEER_MAX-1)]);
        else if(!strcmp(field, "ip")) result(peerip(e->ip));
        else if(!strcmp(field, "port")) intret(e->port);
        else if(!strcmp(field, "time")) intret(e->time);
        else if(!strcmp(field, "status")) intret(e->status);
        else if(!strcmp(field, "what")) result(e->what);
        else if(!strcmp(field, "path")) result(e->path);
        else if(!strcmp(field, "name")) result(e->name);
        else if(!strcmp(field, "detail")) result(e->detail);
        else if(!strcmp(field, "target")) result(peertargets[clamp(e->target, 0, PEERTARGET_MAX-1)]);
        else if(!strcmp(field, "listed")) intret(e->listed ? 1 : 0);
        else result("");
    });

    static bool serveraccountat(uint ip)
    {
        loopv(masterclients) if(masterclients[i]->address.host == ip && masterclients[i]->priority() > 0) return true;
        const char *host = peerip(ip);
        bool found = false;
        enumerate(serverauthusers, authuser, u,
        {
            if(found || !u.addrs) continue;
            vector<knownaddr> addrs;
            readknownaddrs(u.addrs, addrs);
            loopv(addrs) if(!strcmp(addrs[i].host, host)) { found = true; break; }
        });
        return found;
    }

    // shieldpeer <field>: what the master knows of the event's address
    ICOMMAND(IDF_SAFE, shieldpeer, "s", (const char *field),
    {
        peerevent *e = peers.cur;
        if(!e || !field) { result(""); return; }
        if(!strcmp(field, "servers") || !strcmp(field, "listed"))
        {
            bool listed = !strcmp(field, "listed");
            int n = 0;
            loopv(masterclients) if(masterclients[i]->address.host == e->ip && (listed ? masterclients[i]->listserver : masterclients[i]->isserver)) n++;
            intret(n);
        }
        else if(!strcmp(field, "account")) intret(serveraccountat(e->ip) ? 1 : 0);
        else if(!strcmp(field, "signin")) intret(signedinfrom(peerip(e->ip), PRIV_MODERATOR) ? 1 : 0);
        else if(!strcmp(field, "offences")) intret(offencesof(e->ip, int(time(NULL))));
        else if(!strcmp(field, "lastaction")) { int last = 0; offencesof(e->ip, int(time(NULL)), &last); intret(last); }
        else if(!strcmp(field, "net24offences")) intret(0);
        else result("");
    });

    // why the master won't act on what a modulator said about an address, if it won't
    static const char *peerheld(uint ip, int action, shieldmodulator &m)
    {
        union { uchar b[4]; uint i; } a;
        a.i = ip;
        if(checkipinfo(control, ipinfo::EXCEPT, ip) || checkipinfo(control, ipinfo::TRUST, ip)) return "its address is excepted or trusted";
        if(serveraccountat(ip)) return "it has a server account";
        if(signedinfrom(peerip(ip), PRIV_MODERATOR)) return "a moderator or above signs in from it";
        if(shieldlocalhold && a.b[0] == 127) return "it is loopback";
        if(action == SHIELD_BLOCK) loopv(masterclients) if(masterclients[i]->address.host == ip && masterclients[i]->listserver) return "it has a listed server";
        int now = int(time(NULL));
        prunebans(shield.bans, now);
        prunebans(shield.blocks, now);
        prunebans(m.bans, now);
        if(action == SHIELD_BLOCK ? shieldblocklimit && shield.blocks.length() >= shieldblocklimit : shieldbanlimit && shield.bans.length() >= shieldbanlimit) return action == SHIELD_BLOCK ? "the hourly block limit was reached" : "the hourly ban limit was reached";
        if(shieldmodulatorlimit && m.bans.length() >= shieldmodulatorlimit) return "the modulator's hourly limit was reached";
        if(shielddryrun) return "dry run";
        return NULL;
    }

    // runs a modulator's compiled body on the current event; SHIELD_SPENT when it ran out of steps
    static int peerrun(const uint *code, char *text, int &duration, bool *fixed)
    {
        char *ret = NULL;
        bool spent;
        {
            sandboxscope budget(SHIELD_EVENTSTEPS);
            WITHMAP(ret = executestr(code));
            spent = budget.spent();
        }
        if(spent) { DELETEA(ret); text[0] = '\0'; duration = 0; return SHIELD_SPENT; }
        int action = shieldresult(ret, text, duration, fixed);
        DELETEA(ret);
        return action;
    }

    static int peertype(int action) { return action == SHIELD_BLOCK ? ipinfo::BLOCK : (action == SHIELD_REAP ? ipinfo::REAP : ipinfo::BAN); }

    static void peeract(shieldmodulator &m, peerevent &e, int action, const char *text, int duration, bool fixed)
    {
        const char *ip = peerip(e.ip), *kind = peerkinds[clamp(e.kind, 0, PEER_MAX-1)];
        if(action == SHIELD_FLAG)
        {
            foldnoticef("shield", NOTICE_WARNING, tempformatstring("peer %s flag %s", m.name, ip), "Master shield modulator '%s' flagged %s on %s: %s", m.name, ip, kind, text);
            return;
        }
        if(action == SHIELD_BAD)
        {
            foldnoticef("shield", NOTICE_WARNING, tempformatstring("peer %s bad", m.name), "Master shield modulator '%s' gave %s on %s a result that isn't ban, block, reap or flag: %s", m.name, ip, kind, text);
            return;
        }
        if(action != SHIELD_BAN && action != SHIELD_BLOCK && action != SHIELD_REAP) return;
        int type = peertype(action);
        if(checkipinfo(control, type, e.ip) || (type == ipinfo::BLOCK && checkipinfo(control, ipinfo::BAN, e.ip))) return; // done already
        int offences = 0;
        duration = shieldescalate(e.ip, duration, fixed, offences);
        const char *held = peerheld(e.ip, action, m), *reason = *text ? text : (type == ipinfo::BLOCK ? "Blocked by the master server" : (type == ipinfo::REAP ? "Reaped by the master server" : "Banned by the master server"));
        if(held)
        {
            foldnoticef("shield", NOTICE_WARNING, tempformatstring("peer %s %s %s", m.name, shieldactionname(action), ip), "Master shield modulator '%s' would %s %s for %s%s on %s, but didn't because %s: %s",
                m.name, shieldactionname(action), ip, durationname(duration), shieldoffencesaid(offences), kind, held, reason);
            return;
        }
        int now = int(time(NULL));
        addipinfo(control, type, ip, reason);
        ipinfo &c = control.last();
        c.source = ipinfo::SRC_AUTO;
        c.expires = now + duration;
        (type == ipinfo::BLOCK ? shield.blocks : shield.bans).add(now);
        m.bans.add(now);
        shieldoffence(e.ip);
        noticef("shield", NOTICE_WARNING, "Master shield modulator '%s' %s %s for %s%s on %s: %s", m.name, type == ipinfo::BLOCK ? "blocked" : (type == ipinfo::REAP ? "reaped" : "banned"),
            ip, durationname(duration), shieldoffencesaid(offences), kind, reason);
    }

    static bool peercompile(shieldmodulator &m)
    {
        if(!m.code && m.body && *m.body) WITHMAP(m.code = compilecode(m.body));
        return m.code != NULL;
    }

    // the rate guard, then each modulator subscribed to the event's kind
    static void peermodulators(peerevent &e, peertable &table, vector<shieldmodulator *> &mods, void (*act)(shieldmodulator &, peerevent &, int, const char *, int, bool, void *), void *ctx)
    {
        peerrecord &r = table.get(e.ip, e.time);
        if(r.second != e.time) { r.second = e.time; r.secondcount = 0; }
        if(++r.secondcount > shieldeventrate)
        {
            leakflood(r, e.time);
            r.flood += 1;
            return;
        }
        peers.cur = &e;
        peers.currecord = &r;
        loopv(mods)
        {
            shieldmodulator &m = *mods[i];
            if(!(m.events&(1<<e.kind)) || !peercompile(m)) continue;
            string text;
            int duration;
            bool fixed;
            peers.curmod = &m;
            int action = peerrun(m.code, text, duration, &fixed);
            peers.curmod = NULL;
            act(m, e, action, text, duration, fixed, ctx);
            if(action == SHIELD_SPENT) break;
        }
        peers.cur = NULL;
        peers.currecord = NULL;
    }

    static void liveact(shieldmodulator &m, peerevent &e, int action, const char *text, int duration, bool fixed, void *ctx)
    {
        if(action == SHIELD_SPENT)
        {
            m.enabled = false;
            dirtymasterfile(MFILE_SHIELD);
            noticef("shield", NOTICE_ERROR, "Master shield modulator '%s' ran more than %d steps on a Peer event and was turned off", m.name, SHIELD_EVENTSTEPS);
            return;
        }
        peeract(m, e, action, text, duration, fixed);
    }

    void notepeer(peerevent &e)
    {
        if(!masterserver || !shieldevents) return;
        e.id = ++peers.lastid;
        e.time = int(time(NULL));
        loopv(masterclients) if(masterclients[i]->listserver && masterclients[i]->address.host == e.ip) { e.listed = true; break; }
        if(peers.ring.length() < SHIELD_EVENTKEEP) peers.ring.add(e);
        else
        {
            peers.ring[peers.next] = e;
            peers.next = (peers.next + 1)%SHIELD_EVENTKEEP;
        }
        if(peers.cur) return; // noted while a modulator ran, which runs none in turn
        static vector<shieldmodulator *> mods;
        mods.setsize(0);
        loopv(shield.modulators) if(shield.modulators[i]->enabled && shield.modulators[i]->events&(1<<e.kind)) mods.add(shield.modulators[i]);
        if(mods.length()) peermodulators(e, peers.live, mods, liveact, NULL);
    }

    struct peerreplay
    {
        jsonwriter *w;
        char *spent;
    };

    static void replayact(shieldmodulator &m, peerevent &e, int action, const char *text, int duration, bool fixed, void *ctx)
    {
        peerreplay &r = *(peerreplay *)ctx;
        if(action == SHIELD_SPENT) { nformatstring(r.spent, MAXSTRLEN, "its body ran more than %d steps on Peer event %d", SHIELD_EVENTSTEPS, e.id); return; }
        if(action == SHIELD_NONE) return;
        jsonwriter &w = *r.w;
        w.beginobject();
        w.num("id", e.id);
        w.str("kind", peerkinds[clamp(e.kind, 0, PEER_MAX-1)]);
        w.str("ip", peerip(e.ip));
        w.num("time", e.time);
        w.str("action", shieldactionname(action));
        w.str("text", text);
        if(action == SHIELD_BAN || action == SHIELD_BLOCK || action == SHIELD_REAP)
        {
            int offences = 0;
            w.num("duration", shieldescalate(e.ip, duration, fixed, offences));
            if(offences) w.num("offences", offences);
            const char *held = peerheld(e.ip, action, m);
            if(held) w.str("held", held);
        }
        w.endobject();
    }

    // runs a body over the kept Peer events of the kinds in mask, oldest first, with buckets of its own, writing what it would have done;
    // false with why in spent when it ran out of steps
    bool replaypeerevents(const char *body, int mask, jsonwriter &w, int &tested, char *spent)
    {
        shieldmodulator m;
        m.body = newstring(body);
        m.events = mask;
        spent[0] = '\0';
        tested = 0;
        if(!peercompile(m)) return true;
        peertable *table = new peertable;
        vector<shieldmodulator *> mods;
        mods.add(&m);
        peerreplay r = { &w, spent };
        int n = peers.ring.length(), start = n < SHIELD_EVENTKEEP ? 0 : peers.next;
        loopi(n)
        {
            peerevent e = peers.ring[(start + i)%n];
            if(!(mask&(1<<e.kind))) continue;
            tested++;
            peermodulators(e, *table, mods, replayact, &r);
            if(spent[0]) break;
        }
        delete table;
        return !spent[0];
    }

    // a request the master refused, from HTTP dispatch
    static void httppeer(httprequest &req, int status)
    {
        int kind = !status ? PEER_TOKENFAIL : (status == 404 ? PEER_HTTPMISSING : (status == 405 ? PEER_HTTPMETHOD : PEER_HTTPDENIED));
        peerevent e(kind, req.ip);
        e.status = status;
        e.setwhat(http::methodnames[clamp(req.method, 0, HTTP_MAXMETHODS-1)]).setpath(req.path);
        if(kind == PEER_HTTPMISSING && req.token) e.setdetail("token");
        notepeer(e);
    }

    void setuppeers()
    {
        http::peerhook = httppeer;
    }

    static const char *peerip(uint ip)
    {
        static string buf;
        union { uchar b[4]; uint i; } a;
        a.i = ip;
        formatstring(buf, "%d.%d.%d.%d", a.b[0], a.b[1], a.b[2], a.b[3]);
        return buf;
    }

    // the newest first, after since and of the kind and address asked for, if any
    void writepeerevents(vector<char> &buf, int since, int kind, uint ip, int limit)
    {
        jsonwriter w(buf);
        w.beginobject();
        w.beginarray("events");
        int n = peers.ring.length(), count = 0;
        loopi(n)
        {
            if(count >= limit) break;
            peerevent &e = peers.ring[((n < SHIELD_EVENTKEEP ? n : peers.next) - 1 - i + n)%n];
            if(e.id <= since) break;
            if((kind >= 0 && e.kind != kind) || (ip && e.ip != ip)) continue;
            w.beginobject();
            w.num("id", e.id);
            w.str("kind", peerkinds[clamp(e.kind, 0, PEER_MAX-1)]);
            w.str("ip", peerip(e.ip));
            if(e.port) w.num("port", e.port);
            w.num("time", e.time);
            if(e.status) w.num("status", e.status);
            if(e.what[0]) w.str("what", e.what);
            if(e.path[0]) w.str("path", e.path);
            if(e.name[0]) w.str("name", e.name);
            if(e.detail[0]) w.str("detail", e.detail);
            if(e.target) w.str("target", peertargets[clamp(e.target, 0, PEERTARGET_MAX-1)]);
            w.boolean("listed", e.listed);
            w.endobject();
            count++;
        }
        w.endarray();
        w.num("last", peers.lastid);
        w.endobject();
    }

    #define PEERRECORD_VERSION 1
    static masterfileguard recordguard;

    static int readpeerrecord(const char *name, int)
    {
        peers.offences.clear();
        stream *f = opengzfile(name, "rb");
        if(!f) return masterfilemissing(name);
        char magic[4];
        bool ok = f->read(magic, 4) == 4 && !memcmp(magic, "REMS", 4);
        int version = ok ? f->getlil<int>() : 0;
        if(ok && version != PEERRECORD_VERSION) return masterfileolder(f, name);
        int count = ok ? f->getlil<int>() : 0, now = int(time(NULL));
        if(count < 0 || count > SHIELD_RECORDS) ok = false;
        for(int i = 0; ok && i < count; i++)
        {
            uint ip = f->getlil<uint>();
            int n = f->getlil<int>(), last = int(f->getlil<int64_t>());
            if(n <= 0 || now - last >= shieldrecall * 86400) continue; // forgotten while the master was away
            peeroffence &o = peers.offences[ip];
            o.count = n;
            o.last = last;
        }
        delete f;
        if(!ok) { peers.offences.clear(); return 1; }
        if(peers.offences.numelems) conoutf(colourwhite, "Loaded the offences of %d addresses from %s", peers.offences.numelems, name);
        return 0;
    }

    void loadpeerrecord()
    {
        peers.offences.clear();
        if(!*mastershieldrecord) return;
        if(loadguarded(mastershieldrecord, readpeerrecord, 0, recordguard, "the master restarts")) peers.offencesdirty = true;
    }

    // written beside the old one then moved over it, as the history is, leaving out offences shieldrecall days old
    void savepeerrecord()
    {
        peers.offencesdirty = false;
        if(!*mastershieldrecord || saveblocked(recordguard, mastershieldrecord)) return;
        defformatstring(newname, "%s.new", mastershieldrecord);
        stream *f = openmasterfile(newname, true);
        if(!f) { foldnoticef("master", NOTICE_ERROR, tempformatstring("file %s save", newname), "Failed to save Master shield's offences to %s", newname); return; }
        int now = int(time(NULL)), count = 0;
        enumerate(peers.offences, peeroffence, o, if(now - o.last < shieldrecall * 86400) count++);
        f->write("REMS", 4);
        f->putlil<int>(PEERRECORD_VERSION);
        f->putlil<int>(count);
        enumeratekt(peers.offences, uint, ip, peeroffence, o,
        {
            if(now - o.last >= shieldrecall * 86400) continue;
            f->putlil<uint>(ip);
            f->putlil<int>(o.count);
            f->putlil<int64_t>(int64_t(o.last));
        });
        delete f;
        commitmasterfile(mastershieldrecord, recordguard, false);
    }

    // once a second: the offences are saved when they changed
    void checkpeers()
    {
        if(peers.offencesdirty) savepeerrecord();
    }

    struct peersort
    {
        uint ip;
        int offences, last;
    };

    // each address with buckets or offences, the most offences or the latest first, with its live entries
    void writepeers(vector<char> &buf, bool byoffences, int limit)
    {
        int now = int(time(NULL));
        vector<peersort> list;
        enumeratekt(peers.live.records, uint, ip, peerrecord, r, { peersort &p = list.add(); p.ip = ip; p.offences = 0; p.last = r.lastseen; });
        enumeratekt(peers.offences, uint, ip, peeroffence, o,
        {
            if(now - o.last >= shieldrecall * 86400) continue;
            peersort *p = NULL;
            loopv(list) if(list[i].ip == ip) { p = &list[i]; break; }
            if(!p) { p = &list.add(); p->ip = ip; p->last = 0; }
            p->offences = o.count;
            p->last = max(p->last, o.last);
        });
        list.sort([byoffences](const peersort &a, const peersort &b) { return byoffences && a.offences != b.offences ? a.offences > b.offences : a.last > b.last; });
        jsonwriter w(buf);
        w.beginobject();
        w.beginarray("peers");
        loopv(list)
        {
            if(i >= limit) break;
            peersort &p = list[i];
            w.beginobject();
            w.str("ip", peerip(p.ip));
            int last = 0;
            w.num("offences", offencesof(p.ip, now, &last));
            if(last) w.num("lastaction", last);
            peerrecord *r = peers.live.records.access(p.ip);
            if(r)
            {
                w.num("lastseen", r->lastseen);
                leakflood(*r, now);
                if(r->flood > 0) w.num("flood", double(r->flood));
                w.beginarray("buckets");
                loopvj(r->buckets)
                {
                    peerbucket &b = r->buckets[j];
                    leakbucket(b, now);
                    if(b.level <= 0) continue;
                    w.beginobject();
                    w.str("name", b.label);
                    w.num("level", double(b.level));
                    w.endobject();
                }
                w.endarray();
            }
            w.beginarray("entries");
            loopvj(control)
            {
                ipinfo &c = control[j];
                if(c.flag != ipinfo::LOCAL || c.mask != 0xFFFFFFFF || c.ip != p.ip) continue;
                w.beginobject();
                w.num("id", c.id);
                w.str("type", ipinfotypes[clamp(c.type, 0, int(ipinfo::MAXTYPES)-1)]);
                if(c.expires > 0) w.num("left", max(c.expires - now, 0));
                w.endobject();
            }
            w.endarray();
            w.endobject();
        }
        w.endarray();
        w.endobject();
    }

    // forgets an address's buckets and offences, but not its entries, which go through the controls
    bool forgetpeer(uint ip)
    {
        bool found = peers.live.records.remove(ip);
        if(peers.offences.remove(ip)) { found = true; peers.offencesdirty = true; }
        return found;
    }
}
