#include "engine.h"
#include "master.h"

extern char *serverip;

namespace master
{
    // Peer events: fixed points in the master note what a peer did there, such as asking the relay for a server that isn't listed, and
    // Master shield keeps the last mastershieldeventkeep for its administrators. They say what happened, never how bad it is
    VAR(0, shieldevents, 0, 1, 1); // whether Peer events are noted at all
    VAR(0, shieldeventrate, 1, 20, 1000); // Peer events from one address in a second that run modulators, past which they only fill its flood bucket
    VAR(0, mastershieldeventkeep, 1, 2048, 65536); // Peer events kept for administrators to look back over
    VAR(0, shieldlocalhold, 0, 1, 1); // hold what modulators say about loopback, which test harnesses lift as they run there
    VAR(0, shieldrangeauto, 0, 0, 1); // 1 for a modulator's /24 actions to be carried out, 0 for those to be only suggested; /16 ones always are
    VAR(0, shieldrangelimit, 0, 1, VAR_MAX); // range actions in any day by all modulators together, 0 for no limit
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

    // an address as a table key: an address is in network order, so its own low bits are its first number, which a fleet shares,
    // and the engine hashes an int as itself, which would put a whole fleet in a few chains
    struct peerkey
    {
        uint ip;
        peerkey(uint ip = 0) : ip(ip) {}
    };
    static inline uint hthash(const peerkey &k) { uint h = k.ip * 0x9E3779B1u; return h ^ (h >> 15); }
    static inline bool htcmp(const peerkey &x, const peerkey &y) { return x.ip == y.ip; }

    // the buckets of each address, kept for at most SHIELD_PEERS, forgetting the one seen longest ago
    struct peertable
    {
        hashtable<peerkey, peerrecord> records;

        peertable() : records(1<<14) {}

        peerrecord &get(uint ip, int now)
        {
            peerrecord *r = records.access(peerkey(ip));
            if(!r)
            {
                if(records.numelems >= SHIELD_PEERS)
                {
                    uint oldest = 0;
                    int seen = INT_MAX;
                    enumeratekt(records, peerkey, k, peerrecord, v, if(v.lastseen < seen) { seen = v.lastseen; oldest = k.ip; });
                    records.remove(peerkey(oldest));
                }
                r = &records[peerkey(ip)];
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
        hashtable<peerkey, peeroffence> offences[3]; // of each address, /24 and /16, keyed by the address or the range's own
        vector<int> ranges; // when any range action was taken, within the last day
        bool offencesdirty;
        peerevent *cur; // the event modulators are running on, its address's buckets and the modulator running
        peerrecord *currecord;
        shieldmodulator *curmod;

        peerstate() : next(0), lastid(0), offencesdirty(false), cur(NULL), currecord(NULL), curmod(NULL) {}
    };
    static peerstate peers;

    uint shieldpeerip() { return peers.cur ? peers.cur->ip : 0; }

    // the mask of an address's /24 or /16, in network order as the addresses are
    static uint netmask(int bits)
    {
        union { uchar b[4]; uint i; } m;
        loopi(4) m.b[i] = i < bits/8 ? 0xFF : 0;
        return m.i;
    }
    static int nettable(int bits) { return bits >= 32 ? 0 : (bits >= 24 ? 1 : 2); }

    // an address's or range's offences still counting, and when the last was
    static int offencesof(uint ip, int now, int *last = NULL, int bits = 32)
    {
        peeroffence *o = peers.offences[nettable(bits)].access(peerkey(ip & netmask(bits)));
        if(last) *last = o ? o->last : 0;
        if(!o || now - o->last >= shieldrecall * 86400) return 0;
        return o->count;
    }

    void shieldoffence(uint ip, int bits)
    {
        hashtable<peerkey, peeroffence> &table = peers.offences[nettable(bits)];
        peerkey key(ip & netmask(bits));
        int now = int(time(NULL)), count = offencesof(ip, now, NULL, bits);
        if(!table.access(key) && table.numelems >= SHIELD_RECORDS)
        {
            uint oldest = 0;
            int last = INT_MAX;
            enumeratekt(table, peerkey, k, peeroffence, v, if(v.last < last) { last = v.last; oldest = k.ip; });
            table.remove(peerkey(oldest));
        }
        peeroffence &o = table[key];
        o.count = count + 1;
        o.last = now;
        peers.offencesdirty = true;
    }

    // how many addresses in an address's /24 or /16 have offences still counting
    static int netoffenders(uint ip, int now, int bits)
    {
        uint mask = netmask(bits), net = ip & mask;
        int n = 0;
        enumeratekt(peers.offences[0], peerkey, k, peeroffence, o, if((k.ip & mask) == net && now - o.last < shieldrecall * 86400) n++);
        return n;
    }

    // how long an action on an address lasts: its own or shieldbantime, grown by shieldbangrow for each offence still counting unless fixed,
    // with up to shieldbanjitter percent more at random, and never past shieldbanmax; a range's grows with the range's own offences
    int shieldescalate(uint ip, int duration, bool fixed, int &offences, int bits)
    {
        offences = offencesof(ip, int(time(NULL)), NULL, bits);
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
        uint h = ::hthash(label);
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
            uint h = ::hthash(distinct);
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
        else if(!strcmp(field, "net24offences")) intret(netoffenders(e->ip, int(time(NULL)), 24));
        else if(!strcmp(field, "net16offences")) intret(netoffenders(e->ip, int(time(NULL)), 16));
        else result("");
    });

    // whether an address is the one the master or its game server is set to, which a modulator must never shut out
    bool shieldownaddress(uint ip)
    {
        const char *own[2] = { masterip, serverip };
        loopi(2) if(*own[i])
        {
            ENetAddress a;
            if(enet_address_set_host_ip(&a, own[i]) >= 0 && a.host == ip) return true;
        }
        return false;
    }

    // why the master won't act on what a modulator said about an address, if it won't
    static const char *peerheld(uint ip, int action, shieldmodulator &m)
    {
        union { uchar b[4]; uint i; } a;
        a.i = ip;
        if(checkipinfo(control, ipinfo::EXCEPT, ip) || checkipinfo(control, ipinfo::TRUST, ip)) return "its address is excepted or trusted";
        if(serveraccountat(ip)) return "it has a server account";
        if(signedinfrom(peerip(ip), PRIV_MODERATOR)) return "a moderator or above signs in from it";
        if(shieldlocalhold && a.b[0] == 127) return "it is loopback";
        if(shieldownaddress(ip)) return "it is the master's own address";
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

    // what a modulator said to do with an event's address
    struct peersaid
    {
        int action, duration, bits;
        bool fixed;
        string text;
    };

    // runs a modulator's compiled body on the current event; SHIELD_SPENT when it ran out of steps
    static void peerrun(const uint *code, peersaid &said)
    {
        char *ret = NULL;
        bool spent;
        {
            sandboxscope budget(SHIELD_EVENTSTEPS);
            WITHMAP(ret = executestr(code));
            spent = budget.spent();
        }
        said.action = spent ? SHIELD_SPENT : shieldresult(ret, said.text, said.duration, &said.fixed, &said.bits);
        if(spent) { said.text[0] = '\0'; said.duration = 0; said.fixed = false; said.bits = 32; }
        DELETEA(ret);
    }

    // a range as the controls write it, 1.2.3 for a /24, or as people read it, 1.2.3.*
    static const char *netname(uint ip, int bits, bool star)
    {
        static string s;
        union { uchar b[4]; uint i; } a;
        a.i = ip;
        s[0] = '\0';
        loopi(bits/8) concformatstring(s, "%s%d", i ? "." : "", a.b[i]);
        if(star) loopi(4 - bits/8) concatstring(s, ".*");
        return s;
    }

    // why a range action can't be taken, if it can't: it would cover someone it mustn't
    static const char *rangeheld(uint net, uint mask, int action)
    {
        loopv(control)
        {
            ipinfo &c = control[i];
            if((c.type == ipinfo::EXCEPT || c.type == ipinfo::TRUST) && ((c.ip & mask) == net || (net & c.mask) == c.ip)) return "it would cover an excepted or trusted address";
        }
        loopv(masterclients)
        {
            masterclient &c = *masterclients[i];
            if((c.address.host & mask) != net) continue;
            if(c.priority() > 0) return "it would cover a server account";
            if(action == SHIELD_BLOCK && c.listserver) return "it would cover a listed server";
        }
        bool account = false;
        enumerate(serverauthusers, authuser, u,
        {
            if(account || !u.addrs) continue;
            vector<knownaddr> addrs;
            readknownaddrs(u.addrs, addrs);
            loopv(addrs)
            {
                ENetAddress a;
                if(enet_address_set_host_ip(&a, addrs[i].host) >= 0 && (a.host & mask) == net) { account = true; break; }
            }
        });
        if(account) return "it would cover a server account's known address";
        if(signedinwithin(net, mask, PRIV_MODERATOR)) return "it would cover where a moderator or above signs in from";
        union { uchar b[4]; uint i; } n;
        n.i = net;
        if(n.b[0] == 127 && shieldlocalhold) return "it would cover loopback";
        const char *own[2] = { masterip, serverip };
        loopi(2) if(*own[i])
        {
            ENetAddress a;
            if(enet_address_set_host_ip(&a, own[i]) >= 0 && (a.host & mask) == net) return "it would cover the master's own address";
        }
        return NULL;
    }

    static int peertype(int action) { return action == SHIELD_BLOCK ? ipinfo::BLOCK : (action == SHIELD_REAP ? ipinfo::REAP : ipinfo::BAN); }

    // why the master won't take a range action now, if it won't: what holds any action, then that only a /24 with shieldrangeauto is automatic,
    // and the daily range limit; suggest is set when it is only to be suggested
    static const char *rangeheldnow(shieldmodulator &m, uint ip, int action, int bits, bool &suggest)
    {
        uint mask = netmask(bits);
        suggest = false;
        const char *held = rangeheld(ip & mask, mask, action);
        if(held) return held;
        if(bits < 24 || !shieldrangeauto) { suggest = true; return NULL; }
        int now = int(time(NULL));
        while(peers.ranges.length() && now - peers.ranges[0] >= 86400) peers.ranges.remove(0);
        if(shieldrangelimit && peers.ranges.length() >= shieldrangelimit) return "the daily range limit was reached";
        prunebans(shield.bans, now);
        prunebans(shield.blocks, now);
        prunebans(m.bans, now);
        if(action == SHIELD_BLOCK ? shieldblocklimit && shield.blocks.length() >= shieldblocklimit : shieldbanlimit && shield.bans.length() >= shieldbanlimit) return action == SHIELD_BLOCK ? "the hourly block limit was reached" : "the hourly ban limit was reached";
        if(shieldmodulatorlimit && m.bans.length() >= shieldmodulatorlimit) return "the modulator's hourly limit was reached";
        if(shielddryrun) return "dry run";
        return NULL;
    }

    // a ban, block or reap of an address's /24 or /16, from a modulator on a Peer event or a listed server, where says which
    void shieldrange(shieldmodulator &m, uint ip, int action, int bits, int duration, bool fixed, const char *text, const char *where)
    {
        int type = peertype(action);
        uint mask = netmask(bits), net = ip & mask;
        loopv(control) if(control[i].type == type && control[i].ip == net && control[i].mask == mask) return; // done already
        int offences = 0;
        duration = shieldescalate(ip, duration, fixed, offences, bits);
        const char *reason = *text ? text : (type == ipinfo::BLOCK ? "Blocked by the master server" : (type == ipinfo::REAP ? "Reaped by the master server" : "Banned by the master server"));
        bool suggest = false;
        const char *held = rangeheldnow(m, ip, action, bits, suggest);
        string range, from;
        copystring(range, netname(net, bits, true));
        copystring(from, peerip(ip));
        if(suggest)
        {
            foldnoticef("shield", NOTICE_WARNING, tempformatstring("range %s %s suggested", m.name, shieldactionname(action)), "Master shield modulator '%s' suggests a %s of %s for %s%s, from %s on %s: %s",
                m.name, shieldactionname(action), range, durationname(duration), shieldoffencesaid(offences), from, where, reason);
            return;
        }
        if(held)
        {
            foldnoticef("shield", NOTICE_WARNING, tempformatstring("range %s %s held %s", m.name, shieldactionname(action), held), "Master shield modulator '%s' would %s %s for %s%s, from %s on %s, but didn't because %s: %s",
                m.name, shieldactionname(action), range, durationname(duration), shieldoffencesaid(offences), from, where, held, reason);
            return;
        }
        int now = int(time(NULL));
        addipinfo(control, type, netname(net, bits, false), reason);
        ipinfo &c = control.last();
        c.source = ipinfo::SRC_AUTO;
        c.expires = now + duration;
        (type == ipinfo::BLOCK ? shield.blocks : shield.bans).add(now);
        m.bans.add(now);
        peers.ranges.add(now);
        shieldoffence(ip, bits);
        noticef("shield", NOTICE_WARNING, "Master shield modulator '%s' %s %s for %s%s, from %s on %s: %s", m.name, type == ipinfo::BLOCK ? "blocked" : (type == ipinfo::REAP ? "reaped" : "banned"),
            range, durationname(duration), shieldoffencesaid(offences), from, where, reason);
    }

    static const char *watchheld(shieldmodulator &m)
    {
        int now = int(time(NULL));
        prunebans(shield.blocks, now);
        prunebans(m.bans, now);
        if(shieldblocklimit && shield.blocks.length() >= shieldblocklimit) return "the hourly block limit was reached";
        if(shieldmodulatorlimit && m.bans.length() >= shieldmodulatorlimit) return "the modulator's hourly limit was reached";
        if(shielddryrun) return "dry run";
        return NULL;
    }

    void shieldwatch(shieldmodulator &m, uint ip, int duration, const char *text, const char *from)
    {
        if(checkipinfo(control, ipinfo::WATCH, ip)) return;
        string addr, where;
        copystring(where, from);
        copystring(addr, peerip(ip));
        duration = min(duration ? duration : shieldbantime * 86400, shieldbanmax * 86400);
        const char *reason = *text ? text : "Watched by the master server", *held = watchheld(m);
        if(held)
        {
            foldnoticef("shield", NOTICE_WARNING, tempformatstring("peer %s watch held %s", m.name, held), "Master shield modulator '%s' would watch %s for %s on %s, but didn't because %s: %s", m.name, addr, durationname(duration), where, held, reason);
            return;
        }
        int now = int(time(NULL));
        addipinfo(control, ipinfo::WATCH, addr, reason);
        ipinfo &c = control.last();
        c.source = ipinfo::SRC_AUTO;
        c.expires = now + duration;
        shield.blocks.add(now);
        m.bans.add(now);
        noticef("shield", NOTICE_WARNING, "Master shield modulator '%s' watched %s for %s on %s: %s", m.name, addr, durationname(duration), where, reason);
    }

    static void peeract(shieldmodulator &m, peerevent &e, peersaid &said)
    {
        int action = said.action, duration = said.duration;
        bool fixed = said.fixed;
        const char *text = said.text, *ip = peerip(e.ip), *kind = peerkinds[clamp(e.kind, 0, PEER_MAX-1)];
        if(action == SHIELD_FLAG)
        {
            foldnoticef("shield", NOTICE_WARNING, tempformatstring("peer %s flag", m.name), "Master shield modulator '%s' flagged %s on %s: %s", m.name, ip, kind, text);
            return;
        }
        if(action == SHIELD_BAD)
        {
            foldnoticef("shield", NOTICE_WARNING, tempformatstring("peer %s bad", m.name), "Master shield modulator '%s' gave %s on %s a result that isn't ban, block, reap or flag: %s", m.name, ip, kind, text);
            return;
        }
        if(action == SHIELD_WATCH) { shieldwatch(m, e.ip, duration, text, kind); return; }
        if(action != SHIELD_BAN && action != SHIELD_BLOCK && action != SHIELD_REAP) return;
        if(said.bits < 32) { shieldrange(m, e.ip, action, said.bits, duration, fixed, text, kind); return; }
        int type = peertype(action);
        if(checkipinfo(control, type, e.ip) || (type == ipinfo::BLOCK && checkipinfo(control, ipinfo::BAN, e.ip))) return; // done already
        int offences = 0;
        duration = shieldescalate(e.ip, duration, fixed, offences);
        const char *held = peerheld(e.ip, action, m), *reason = *text ? text : (type == ipinfo::BLOCK ? "Blocked by the master server" : (type == ipinfo::REAP ? "Reaped by the master server" : "Banned by the master server"));
        if(held)
        {
            foldnoticef("shield", NOTICE_WARNING, tempformatstring("peer %s %s held %s", m.name, shieldactionname(action), held), "Master shield modulator '%s' would %s %s for %s%s on %s, but didn't because %s: %s",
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

    // false when an address is past shieldeventrate events in this second, which then only fill its flood bucket
    static bool peerrate(peerrecord &r, int now)
    {
        if(r.second != now) { r.second = now; r.secondcount = 0; }
        if(++r.secondcount <= shieldeventrate) return true;
        leakflood(r, now);
        r.flood += 1;
        return false;
    }

    // each modulator subscribed to the event's kind, with its address's buckets
    static void peermodulators(peerevent &e, peerrecord &r, vector<shieldmodulator *> &mods, void (*act)(shieldmodulator &, peerevent &, peersaid &, void *), void *ctx)
    {
        peers.cur = &e;
        peers.currecord = &r;
        loopv(mods)
        {
            shieldmodulator &m = *mods[i];
            if(!(m.events&(1<<e.kind)) || !peercompile(m)) continue;
            peersaid said;
            peers.curmod = &m;
            peerrun(m.code, said);
            peers.curmod = NULL;
            act(m, e, said, ctx);
            if(said.action == SHIELD_SPENT) break;
        }
        peers.cur = NULL;
        peers.currecord = NULL;
    }

    static void liveact(shieldmodulator &m, peerevent &e, peersaid &said, void *ctx)
    {
        if(said.action == SHIELD_SPENT)
        {
            m.enabled = false;
            dirtymasterfile(MFILE_SHIELD);
            noticef("shield", NOTICE_ERROR, "Master shield modulator '%s' ran more than %d steps on a Peer event and was turned off", m.name, SHIELD_EVENTSTEPS);
            return;
        }
        peeract(m, e, said);
    }

    // puts the ring back in order, oldest first, when mastershieldeventkeep has changed since it filled up, dropping the oldest that no longer fit
    static void peertrim()
    {
        int n = peers.ring.length(), keep = mastershieldeventkeep;
        if(n <= keep && (n == keep || !peers.next)) return;
        vector<peerevent> kept;
        for(int i = max(n - keep, 0); i < n; i++) kept.add(peers.ring[(peers.next + i)%n]);
        peers.ring.setsize(0);
        loopv(kept) peers.ring.add(kept[i]);
        peers.next = 0;
    }

    // keeps an event and runs the modulators on it; false when it wasn't kept, as one address can't push every other's out of the ring
    bool notepeer(peerevent &e)
    {
        if(!masterserver || !shieldevents) return false;
        e.time = int(time(NULL));
        peerrecord *r = NULL;
        if(!peers.cur) // one noted while a modulator runs leaves the buckets alone, which runs none in turn
        {
            r = &peers.live.get(e.ip, e.time);
            if(!peerrate(*r, e.time)) return false;
        }
        e.id = ++peers.lastid;
        loopv(masterclients) if(masterclients[i]->listserver && masterclients[i]->address.host == e.ip) { e.listed = true; break; }
        peertrim();
        if(peers.ring.length() < mastershieldeventkeep) peers.ring.add(e);
        else
        {
            peers.ring[peers.next] = e;
            peers.next = (peers.next + 1)%mastershieldeventkeep;
        }
        if(!r) return true;
        static vector<shieldmodulator *> mods;
        mods.setsize(0);
        loopv(shield.modulators) if(shield.modulators[i]->enabled && shield.modulators[i]->events&(1<<e.kind)) mods.add(shield.modulators[i]);
        if(mods.length()) peermodulators(e, *r, mods, liveact, NULL);
        return true;
    }

    struct peerreplay
    {
        jsonwriter *w;
        char *spent;
    };

    static void replayact(shieldmodulator &m, peerevent &e, peersaid &said, void *ctx)
    {
        int action = said.action;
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
        w.str("text", said.text);
        if(action == SHIELD_WATCH)
        {
            w.num("duration", min(said.duration ? said.duration : shieldbantime * 86400, shieldbanmax * 86400));
            const char *held = watchheld(m);
            if(held) w.str("held", held);
        }
        if(action == SHIELD_BAN || action == SHIELD_BLOCK || action == SHIELD_REAP)
        {
            int offences = 0;
            w.num("duration", shieldescalate(e.ip, said.duration, said.fixed, offences, said.bits));
            if(offences) w.num("offences", offences);
            const char *held = NULL;
            if(said.bits < 32)
            {
                bool suggest = false;
                w.str("range", netname(e.ip & netmask(said.bits), said.bits, false));
                held = rangeheldnow(m, e.ip, action, said.bits, suggest);
                if(suggest) held = "it would only be suggested";
            }
            else held = peerheld(e.ip, action, m);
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
        int n = peers.ring.length(), start = peers.next; // 0 until the ring is full
        loopi(n)
        {
            peerevent e = peers.ring[(start + i)%n];
            if(!(mask&(1<<e.kind))) continue;
            tested++;
            peerrecord &rec = table->get(e.ip, e.time);
            if(peerrate(rec, e.time)) peermodulators(e, rec, mods, replayact, &r);
            if(spent[0]) break;
        }
        delete table;
        return !spent[0];
    }

    // a request the master refused, from HTTP dispatch
    // decoys: paths only a peer looking for something to exploit would ask for, such as /.env, kept by administrators in mastershieldfile.
    // A decoy is a path with no route, so it answers exactly as any missing path does whatever the method, and can't take a route's place;
    // asking for one notes a decoy Peer event in place of httpmissing
    struct peerdecoy
    {
        char *path;
        string detail;
    };
    static vector<peerdecoy> decoys;

    static peerdecoy *finddecoy(const char *path)
    {
        if(path) loopv(decoys) if(!strcmp(decoys[i].path, path)) return &decoys[i];
        return NULL;
    }

    // adds a decoy, or gives its detail anew; NULL when it was, otherwise why not
    const char *adddecoy(const char *path, const char *detail)
    {
        int len = strlen(path);
        if(path[0] != '/' || len > SHIELD_DECOYLEN || path[strcspn(path, ":*?# \t\r\n")]) return "a decoy is a path starting with /, up to 120 characters, without : * ? # or spaces";
        loopi(len) if(uchar(path[i]) < 0x21 || uchar(path[i]) >= 0x7F) return "a decoy is a path starting with /, up to 120 characters, without : * ? # or spaces";
        if(!strncmp(path, "/api", 4) || !strncmp(path, HTTP_RELAY, strlen(HTTP_RELAY))) return "/api and " HTTP_RELAY " are kept for the Web API and the relay";
        const vector<httproute> &routes = http::routelist();
        loopv(routes) if(!strcmp(routes[i].pattern, path)) return "that path is a route, so it never goes unanswered";
        peerdecoy *d = finddecoy(path);
        if(!d)
        {
            if(decoys.length() >= SHIELD_DECOYS) return "there are as many decoys as there can be";
            d = &decoys.add();
            d->path = newstring(path);
        }
        filterstring(d->detail, detail, true, true, true, true, false, SHIELD_NAMELEN);
        return NULL;
    }

    bool removedecoy(const char *path)
    {
        loopv(decoys) if(!strcmp(decoys[i].path, path))
        {
            DELETEA(decoys[i].path);
            decoys.remove(i);
            return true;
        }
        return false;
    }

    void cleardecoys()
    {
        loopv(decoys) DELETEA(decoys[i].path);
        decoys.setsize(0);
    }

    void writedecoys(stream *f)
    {
        loopv(decoys) f->printf("shielddecoy %s %s\n", escapestring(decoys[i].path), escapestring(decoys[i].detail));
    }

    void writedecoysjson(jsonwriter &w)
    {
        w.beginarray("decoys");
        loopv(decoys)
        {
            w.beginobject();
            w.str("path", decoys[i].path);
            w.str("detail", decoys[i].detail);
            w.endobject();
        }
        w.endarray();
    }

    static bool watching(uint ip)
    {
        static int seen = -1;
        static bool any = false;
        if(getcontrolchanges() != seen)
        {
            seen = getcontrolchanges();
            any = false;
            loopv(control) if(control[i].type == ipinfo::WATCH) { any = true; break; }
        }
        return any && checkipinfo(control, ipinfo::WATCH, ip);
    }

    static void httppeer(httprequest &req, int status)
    {
        if(status < 0)
        {
            if(!watching(req.ip)) return;
            peerevent e(PEER_REQUEST, req.ip);
            e.setwhat(http::methodnames[clamp(req.method, 0, HTTP_MAXMETHODS-1)]).setpath(req.path).setname(req.headers.get("User-Agent", ""));
            e.setdetail("%s%s%s%s", req.query ? req.query : "", req.origin ? " origin " : "", req.origin ? req.origin : "", req.token ? " token" : "");
            if(notepeer(e)) conoutf(colourwhite, "Peer %s: %s %s %s", req.addr, e.what, e.path, e.detail);
            return;
        }
        peerdecoy *d = status == 404 ? finddecoy(req.path) : NULL;
        if(d)
        {
            peerevent e(PEER_DECOY, req.ip);
            notepeer(e.setwhat(http::methodnames[clamp(req.method, 0, HTTP_MAXMETHODS-1)]).setpath(req.path).setname(req.headers.get("User-Agent", "")).setdetail("%s", d->detail));
            return;
        }
        int kind = !status ? PEER_TOKENFAIL : (status == 404 ? PEER_HTTPMISSING : (status == 405 ? PEER_HTTPMETHOD : PEER_HTTPDENIED));
        peerevent e(kind, req.ip);
        e.status = status;
        e.setwhat(http::methodnames[clamp(req.method, 0, HTTP_MAXMETHODS-1)]).setpath(req.path);
        if(kind == PEER_HTTPMISSING && req.token) e.setdetail("token");
        notepeer(e);
    }

    void notepeerline(masterclient &c, const char *line)
    {
        if(!watching(c.address.host)) return;
        const char *rest = line + strcspn(line, " \t");
        string word;
        copystring(word, line, min(int(rest - line) + 1, MAXSTRLEN));
        peerevent e(PEER_LINE, c.address.host, c.isserver ? c.port : 0);
        if(notepeer(e.setwhat(word).setpath(rest + strspn(rest, " \t")).setdetail("%s", c.link >= 0 ? "link" : ""))) conoutf(colourwhite, "Peer %s: %s %s", c.name, e.what, e.path);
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
            peerevent &e = peers.ring[(peers.next - 1 - i + n)%n];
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

    #define PEERRECORD_VERSION 2
    static masterfileguard recordguard;

    static int readpeerrecord(const char *name, int)
    {
        loopi(3) peers.offences[i].clear();
        stream *f = opengzfile(name, "rb");
        if(!f) return masterfilemissing(name);
        char magic[4];
        bool ok = f->read(magic, 4) == 4 && !memcmp(magic, "REMS", 4);
        int version = ok ? f->getlil<int>() : 0;
        if(ok && version != PEERRECORD_VERSION) return masterfileolder(f, name);
        int count = ok ? f->getlil<int>() : 0, now = int(time(NULL));
        if(count < 0 || count > SHIELD_RECORDS*3) ok = false;
        for(int i = 0; ok && i < count; i++)
        {
            uint ip = f->getlil<uint>();
            int bits = f->getlil<int>(), n = f->getlil<int>(), last = int(f->getlil<int64_t>());
            if(bits != 32 && bits != 24 && bits != 16) { ok = false; break; }
            if(n <= 0 || now - last >= shieldrecall * 86400) continue; // forgotten while the master was away
            peeroffence &o = peers.offences[nettable(bits)][peerkey(ip & netmask(bits))];
            o.count = n;
            o.last = last;
        }
        delete f;
        if(!ok) { loopi(3) peers.offences[i].clear(); return 1; }
        if(peers.offences[0].numelems || peers.offences[1].numelems || peers.offences[2].numelems)
            conoutf(colourwhite, "Loaded the offences of %d addresses and %d ranges from %s", peers.offences[0].numelems, peers.offences[1].numelems + peers.offences[2].numelems, name);
        return 0;
    }

    void loadpeerrecord()
    {
        loopi(3) peers.offences[i].clear();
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
        static const int tablebits[3] = { 32, 24, 16 };
        int now = int(time(NULL)), count = 0;
        loopk(3) enumerate(peers.offences[k], peeroffence, o, if(now - o.last < shieldrecall * 86400) count++);
        f->write("REMS", 4);
        f->putlil<int>(PEERRECORD_VERSION);
        f->putlil<int>(count);
        loopk(3) enumeratekt(peers.offences[k], peerkey, key, peeroffence, o,
        {
            if(now - o.last >= shieldrecall * 86400) continue;
            f->putlil<uint>(key.ip);
            f->putlil<int>(tablebits[k]);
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
        hashtable<peerkey, int> index(1<<14); // where each address is in the list
        // an address is listed for its offences, a bucket that isn't empty or its flood, not for having been seen at all
        enumeratekt(peers.live.records, peerkey, key, peerrecord, r,
        {
            leakflood(r, now);
            bool full = r.flood > 0;
            loopvj(r.buckets) { leakbucket(r.buckets[j], now); if(r.buckets[j].level > 0) { full = true; break; } }
            if(!full) continue;
            index[key] = list.length();
            peersort &p = list.add();
            p.ip = key.ip;
            p.offences = 0;
            p.last = r.lastseen;
        });
        enumeratekt(peers.offences[0], peerkey, key, peeroffence, o,
        {
            if(now - o.last >= shieldrecall * 86400) continue;
            int *at = index.access(key);
            peersort *p = at ? &list[*at] : NULL;
            if(!p) { p = &list.add(); p->ip = key.ip; p->last = 0; }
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
            peerrecord *r = peers.live.records.access(peerkey(p.ip));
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
        w.beginarray("ranges");
        loopk(2)
        {
            int bits = k ? 16 : 24;
            enumeratekt(peers.offences[k+1], peerkey, net, peeroffence, o,
            {
                if(now - o.last >= shieldrecall * 86400) continue;
                w.beginobject();
                w.str("address", netname(net.ip, bits, false));
                w.num("bits", bits);
                w.num("offences", o.count);
                w.num("lastaction", o.last);
                w.endobject();
            });
        }
        w.endarray();
        w.endobject();
    }

    // forgets an address's buckets and offences, or a range's offences, but not their entries, which go through the controls
    bool forgetpeer(uint ip, uint mask)
    {
        int bits = mask == 0xFFFFFFFF ? 32 : (mask == netmask(24) ? 24 : (mask == netmask(16) ? 16 : 0));
        if(!bits) return false;
        bool found = bits == 32 && peers.live.records.remove(peerkey(ip));
        if(peers.offences[nettable(bits)].remove(peerkey(ip & mask))) { found = true; peers.offencesdirty = true; }
        return found;
    }
}
