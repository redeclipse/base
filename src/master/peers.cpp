#include "engine.h"
#include "master.h"

namespace master
{
    // Peer events: fixed points in the master note what a peer did there, such as asking the relay for a server that isn't listed, and
    // Master shield keeps the last SHIELD_EVENTKEEP for its administrators. They say what happened, never how bad it is
    VAR(0, shieldevents, 0, 1, 1); // whether Peer events are noted at all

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

    struct peerstate
    {
        vector<peerevent> ring;
        int next, lastid;

        peerstate() : next(0), lastid(0) {}
    };
    static peerstate peers;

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
}
