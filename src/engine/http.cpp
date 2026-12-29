// Web API, the main thread's side: routes, replies, outgoing requests and WebSockets

#include "engine.h"

#ifndef WIN32
#include <sys/resource.h>
#endif

namespace http
{
    const char *methodnames[HTTP_MAXMETHODS] = { "", "GET", "HEAD", "POST", "PUT", "PATCH", "DELETE", "OPTIONS" };

    int findmethod(const char *name, int len)
    {
        if(len < 0) len = strlen(name);
        for(int i = 1; i < HTTP_MAXMETHODS; i++) if(int(strlen(methodnames[i])) == len && !strncmp(methodnames[i], name, len)) return i;
        return HTTP_NONE;
    }

    const char *statusname(int code)
    {
        switch(code)
        {
            case 100: return "Continue";
            case 101: return "Switching Protocols";
            case 200: return "OK";
            case 201: return "Created";
            case 202: return "Accepted";
            case 204: return "No Content";
            case 301: return "Moved Permanently";
            case 302: return "Found";
            case 303: return "See Other";
            case 304: return "Not Modified";
            case 307: return "Temporary Redirect";
            case 308: return "Permanent Redirect";
            case 400: return "Bad Request";
            case 401: return "Unauthorized";
            case 403: return "Forbidden";
            case 404: return "Not Found";
            case 405: return "Method Not Allowed";
            case 408: return "Request Timeout";
            case 409: return "Conflict";
            case 413: return "Content Too Large";
            case 415: return "Unsupported Media Type";
            case 426: return "Upgrade Required";
            case 429: return "Too Many Requests";
            case 431: return "Request Header Fields Too Large";
            case 500: return "Internal Server Error";
            case 501: return "Not Implemented";
            case 502: return "Bad Gateway";
            case 503: return "Service Unavailable";
            case 504: return "Gateway Timeout";
            default: return code < 300 ? "OK" : (code < 400 ? "Redirect" : (code < 500 ? "Client Error" : "Server Error"));
        }
    }

    static int hexdigit(char c)
    {
        if(c >= '0' && c <= '9') return c - '0';
        if(c >= 'a' && c <= 'f') return c - 'a' + 10;
        if(c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    char *urldecode(char *dst, const char *str, size_t len)
    {
        size_t n = 0;
        for(const char *p = str; *p && n+1 < len; p++)
        {
            if(*p == '%' && hexdigit(p[1]) >= 0 && hexdigit(p[2]) >= 0)
            {
                dst[n++] = char((hexdigit(p[1])<<4)|hexdigit(p[2]));
                p += 2;
            }
            else dst[n++] = *p == '+' ? ' ' : *p;
        }
        dst[n] = '\0';
        return dst;
    }

    static char *urldecodenew(const char *str, int len)
    {
        char *src = newstring(str, len), *dst = newstring(len);
        urldecode(dst, src, len+1);
        delete[] src;
        return dst;
    }

    void urlencode(vector<char> &buf, const char *str)
    {
        static const char hex[] = "0123456789ABCDEF";
        for(const uchar *p = (const uchar *)str; *p; p++)
        {
            if(isalnum(*p) || *p == '-' || *p == '_' || *p == '.' || *p == '~') buf.add(*p);
            else { buf.add('%'); buf.add(hex[*p>>4]); buf.add(hex[*p&15]); }
        }
    }

    int vardecode(const char *str, httpheaders &vars)
    {
        int count = 0;
        for(const char *p = str; *p;)
        {
            int len = strcspn(p, "&");
            const char *eq = (const char *)memchr(p, '=', len);
            if(len > 0)
            {
                char *name = urldecodenew(p, eq ? eq - p : len), *value = eq ? urldecodenew(eq + 1, len - (eq + 1 - p)) : newstring("");
                httppair &v = vars.list.add();
                v.name = name;
                v.value = value;
                count++;
            }
            p += len;
            if(*p) p++;
        }
        return count;
    }
}

bool httpheaders::hastoken(const char *name, const char *token)
{
    int tlen = strlen(token);
    loopv(list) if(!strcasecmp(list[i].name, name))
    {
        for(const char *p = list[i].value; *p;)
        {
            p += strspn(p, " \t,");
            int len = strcspn(p, ",;");
            const char *end = p + len;
            while(end > p && (end[-1] == ' ' || end[-1] == '\t')) end--;
            if(end - p == tlen && !strncasecmp(p, token, tlen)) return true;
            p += len;
            if(*p == ';') p += strcspn(p, ",");
        }
    }
    return false;
}

bool httpurl::parse(const char *url)
{
    const char *p = url;
    if(!strncasecmp(p, "https://", 8)) { tls = true; ws = false; p += 8; }
    else if(!strncasecmp(p, "http://", 7)) { tls = false; ws = false; p += 7; }
    else if(!strncasecmp(p, "wss://", 6)) { tls = true; ws = true; p += 6; }
    else if(!strncasecmp(p, "ws://", 5)) { tls = false; ws = true; p += 5; }
    else return false;
    int hostlen = strcspn(p, ":/?#");
    if(hostlen <= 0 || hostlen >= MAXSTRLEN) return false;
    copystring(host, p, hostlen+1);
    p += hostlen;
    port = tls ? HTTPS_PORT : HTTP_PORT;
    if(*p == ':')
    {
        p++;
        char *end = NULL;
        long n = strtol(p, &end, 10);
        if(end == p || n <= 0 || n > 65535) return false;
        port = int(n);
        p = end;
    }
    int pathlen = strcspn(p, "#");
    DELETEA(path);
    if(*p != '/' && *p != '?' && pathlen) return false;
    if(*p == '?') { path = newstring(pathlen + 1); path[0] = '/'; copystring(path + 1, p, pathlen + 1); }
    else path = newstring(pathlen ? p : "/", pathlen ? pathlen : 1);
    for(char *s = path; *s; s++) if(*s <= ' ' || *s == 0x7F) return false;
    for(char *s = host; *s; s++) if(*s <= ' ' || *s == '@') return false;
    return true;
}

const char *httpresponse::nonce()
{
    if(!pagenonce[0])
    {
        uchar bytes[16];
        http::randombytes(bytes, sizeof(bytes));
        vector<char> b;
        http::base64(b, bytes, sizeof(bytes));
        copystring(pagenonce, b.getbuf(), min(b.length() + 1, int(sizeof(pagenonce))));
    }
    return pagenonce;
}

void httpresponse::error(int code, const char *msg)
{
    status = code;
    vector<char> b;
    const char *text = msg ? msg : http::statusname(code);
    b.put("{\"error\":\"", 10);
    for(const char *s = text; *s; s++)
    {
        if(*s == '"' || *s == '\\') { b.add('\\'); b.add(*s); }
        else if(uchar(*s) < 0x20) { defformatstring(esc, "\\u%04x", *s); b.put(esc, strlen(esc)); }
        else b.add(*s);
    }
    b.put("\"}", 2);
    json(b.getbuf(), b.length());
}

namespace http
{
    void check();
    void sync();
#ifdef STANDALONE
    VARF(0, httpserver, 0, 1, 1, check());
#else
    VARF(0, httpserver, 0, 0, 1, check());
#endif
    VARF(0, httpserverport, 1, HTTP_LISTEN, 65535, check());
    VARF(0, httpserverportrange, 0, 16, 1000, check());
    SVARF(0, httpserverip, "", check());
    VARF(0, httpverbose, 0, 1, 2, sync()); // 2 also logs failed handshakes and refused connections

    void loadcert();
    static bool certpending = false;
    SVARF(0, httpcertfile, "", certpending = true); // loaded in runframe so a script setting both files loads them together
    SVARF(0, httpkeyfile, "", certpending = true);
    SVARF(0, httpcafile, "", { if(httpnet::tlsready()) httpnet::cafile(httpcafile); });

    VARF(0, httpmaxconns, 1, 256, 65535, sync());
    VARF(0, httpmaxperaddr, 1, 16, 65535, sync());
    VARF(0, httpmaxheaders, 8, 64, 1024, sync());
    VARF(0, httpmaxline, 256, 8192, 1<<20, sync());
    VARF(0, httpmaxbody, 0, 1<<20, 1<<30, sync());
    VARF(0, httpmaxmessage, 125, 16<<20, 1<<30, sync());
    VARF(0, httpidletime, 1000, 15000, VAR_MAX, sync());
    VARF(0, httppingtime, 1000, 30000, VAR_MAX, sync());
    VARF(0, httphandshakethreads, 0, 2, 16, sync());
    VARF(0, httphandshakerate, 1, 30, VAR_MAX, sync()); // TLS handshakes per address every ten seconds
    VARF(0, httprefusedreport, 0, 3600, 604800, sync()); // seconds between log lines counting connections refused for a ban or block, 0 never
    VAR(0, httpdefertime, 1000, 30000, VAR_MAX); // what a deferred answer may take unless its route asks for longer
    VAR(0, httpstreamping, 1000, 15000, VAR_MAX); // how long a streamed text/event-stream answer goes quiet before a comment keeps it open
    VAR(0, httpcertcheck, 1000, 60000, VAR_MAX); // how often the HTTPS certificate's files are checked for a renewed one
    VAR(0, httpallowinsecure, 0, 0, 1); // allow routes above Player over plain HTTP from anywhere
    SVAR(0, httpalloworigin, ""); // origins browsers may use the Web API from, empty allows any

    // what each visitor behind a reverse proxy holds open, WebSockets and requests waiting on an answer, held to httpmaxperaddr
    // as the network thread can only count the proxy's own connections, which every visitor shares
    static hashtable<uint, int> proxyheld;

    static void proxyhold(uint ip)
    {
        int *n = proxyheld.access(ip);
        if(n) (*n)++;
        else proxyheld[ip] = 1;
    }

    static void proxyrelease(uint ip)
    {
        int *n = proxyheld.access(ip);
        if(n && --*n <= 0) proxyheld.remove(ip);
    }

    struct deferral
    {
        int id, conn, reply, method;
        bool keepalive, gzip, credentialed;
        char *origin;
        void *relay;
        uint time, maxtime, heldip; // heldip: the visitor behind a proxy it counts against, 0 for none

        deferral() : id(-1), conn(-1), reply(HTTP_REPLY_NET), method(HTTP_GET), keepalive(false), gzip(false), credentialed(false), origin(NULL), relay(NULL), time(0), maxtime(0), heldip(0) {}
        ~deferral() { DELETEA(origin); if(heldip) proxyrelease(heldip); }
    };

    // an answer whose body is still being sent, by the connection it goes out on
    struct replystream
    {
        int id;
        bool chunked, keepalive, sse;
        httpstreamcb onclose;
        void *ctx;
        uint lastsend, heldip;
    };

    struct socketconn
    {
        int id;
        httpwscb fun;
        void *ctx;
        bool client, open, stream;
        uint heldip;
    };

    static vector<httproute> &routes()
    {
        static vector<httproute> list;
        return list;
    }

    static vector<deferral *> deferrals;
    static vector<replystream> replystreams;
    static vector<httpfetch *> fetches;
    static vector<socketconn> sockets;

    static void dropsocket(int i)
    {
        if(sockets[i].heldip) proxyrelease(sockets[i].heldip);
        sockets.remove(i);
    }
    static int lastid = 0, lastdeferral = 0, boundport = 0, lastcertcheck = 0;
    static time_t certtime = 0, keytime = 0;
    static bool started = false;
    static string certfingerprint = "";

    static int nextid()
    {
        lastid = lastid >= 0x3FFFFFFF ? 1 : lastid + 1;
        return lastid;
    }

    static void getconfig(httpnet::config &c)
    {
        c.maxconns = httpmaxconns;
        if(master::masterserver) c.maxconns = max(c.maxconns, 8192); // browser viewers of the master's live server list
        c.maxperaddr = httpmaxperaddr;
        c.maxheaders = httpmaxheaders;
        c.maxline = httpmaxline;
        c.maxbody = httpmaxbody;
        c.maxmessage = httpmaxmessage;
        c.idletime = httpidletime;
        c.pingtime = httppingtime;
        c.handshakethreads = httphandshakethreads;
        c.handshakerate = httphandshakerate;
        c.refusedreport = httprefusedreport;
        c.verbose = httpverbose;
    }

    void sync()
    {
        if(!started) return;
        httpnet::config c;
        getconfig(c);
        httpnet::setconfig(c);
    }

    bool addroute(int method, const char *pattern, int minpriv, httproutefun fun)
    {
        vector<httproute> &list = routes();
        loopv(list) if(list[i].method == method && !strcmp(list[i].pattern, pattern)) return false;
        httproute &r = list.add();
        r.method = method;
        r.minpriv = minpriv;
        r.pattern = pattern;
        r.fun = fun;
        r.ws = NULL;
        r.ctx = NULL;
        r.maxmessage = 0;
        r.script = false;
        return true;
    }

    bool addsocket(const char *pattern, int minpriv, httpwscb fun, void *ctx, int maxmessage)
    {
        vector<httproute> &list = routes();
        loopv(list) if(list[i].method == HTTP_GET && !strcmp(list[i].pattern, pattern)) return false;
        httproute &r = list.add();
        r.method = HTTP_GET;
        r.minpriv = minpriv;
        r.pattern = pattern;
        r.fun = NULL;
        r.ws = fun;
        r.ctx = ctx;
        r.maxmessage = maxmessage;
        r.script = false;
        return true;
    }

    const vector<httproute> &routelist() { return routes(); }

    bool removeroute(int method, const char *pattern)
    {
        vector<httproute> &list = routes();
        loopv(list) if(list[i].method == method && !strcmp(list[i].pattern, pattern)) { list.remove(i); return true; }
        return false;
    }

    // ":name" matches one segment, a final "*" matches the rest
    static bool matchroute(const char *pattern, const char *path, httpheaders &params)
    {
        const char *p = pattern, *s = path;
        while(*p)
        {
            if(*p == '*' && !p[1]) { params.add("*", s); return true; }
            if(*p == ':')
            {
                const char *name = ++p;
                int namelen = strcspn(p, "/"), seglen = strcspn(s, "/");
                if(!seglen) return false;
                params.add(name, s, namelen, seglen);
                p += namelen;
                s += seglen;
                continue;
            }
            if(*p != *s) return false;
            p++;
            s++;
        }
        return !*s;
    }

    // one comma separated element of a forwarding header, spaces around it trimmed; false when it isn't an IPv4 address alone
    static bool parseip(const char *s, int len, uint &ip)
    {
        while(len > 0 && (*s == ' ' || *s == '\t')) { s++; len--; }
        while(len > 0 && (s[len-1] == ' ' || s[len-1] == '\t')) len--;
        if(len <= 0 || len > 15) return false;
        string host;
        copystring(host, s, len + 1);
        ENetAddress a;
        if(enet_address_set_host_ip(&a, host) < 0) return false;
        ip = a.host;
        return true;
    }

    // every X-Forwarded-For line in order, read from the right, as a proxy adds its own after what the visitor sent, in a line of its own or not
    // addresses that are proxies too are passed over; when every one is, the first is the visitor
    static bool forwardedfor(httpheaders &headers, uint &ip)
    {
        static vector<const char *> elems;
        static vector<int> lens;
        elems.setsize(0);
        lens.setsize(0);
        loopv(headers.list) if(!strcasecmp(headers.list[i].name, "X-Forwarded-For"))
        {
            for(const char *p = headers.list[i].value;; p++)
            {
                int len = strcspn(p, ",");
                elems.add(p);
                lens.add(len);
                p += len;
                if(!*p) break;
            }
        }
        if(elems.empty()) return false;
        loopvrev(elems)
        {
            uint addr = 0;
            if(!parseip(elems[i], lens[i], addr)) return false; // what is left of it can't be told from the visitor's own words
            ip = addr;
            if(!trustedproxy(addr)) return true;
        }
        return true;
    }

    // the last X-Forwarded-Proto line's last value, the one the nearest proxy set
    static bool forwardedhttps(httpheaders &headers)
    {
        const char *proto = NULL;
        loopv(headers.list) if(!strcasecmp(headers.list[i].name, "X-Forwarded-Proto")) proto = headers.list[i].value;
        if(!proto) return false;
        const char *last = strrchr(proto, ',');
        if(last) proto = last + 1;
        proto += strspn(proto, " \t");
        int len = strcspn(proto, " \t");
        return len == 5 && !strncasecmp(proto, "https", 5) && !proto[len + strspn(proto + len, " \t")];
    }

    // a reverse proxy the server's config names with addproxy, whose X-Forwarded-For and X-Forwarded-Proto are believed
    bool trustedproxy(uint ip)
    {
        return checkipinfo(control, ipinfo::PROXY, ip) != NULL;
    }

    bool alloworigin(const char *origin)
    {
        if(!origin || !*httpalloworigin) return true;
        int olen = strlen(origin);
        for(const char *p = httpalloworigin; *p;)
        {
            p += strspn(p, ", \t");
            int len = strcspn(p, ", \t");
            if(len == 1 && *p == '*') return true;
            if(len == olen && !strncasecmp(p, origin, len)) return true;
            p += len;
        }
        return false;
    }

    bool securereq(const httprequest &req) { return req.secure || req.local || httpallowinsecure; }

    // left out of "default", so they come only to those who name them
    static const char *feedoptin[] = { "ping" };

    static bool feedoptional(const char *event, int len)
    {
        loopi(sizeof(feedoptin)/sizeof(feedoptin[0])) if(int(strlen(feedoptin[i])) == len && !strncmp(feedoptin[i], event, len)) return true;
        return false;
    }

    static bool feedwanted(const char *filter, const char *name, int len)
    {
        for(const char *t = filter; *t; )
        {
            int tlen = strcspn(t, ",");
            if(tlen == len && !strncmp(t, name, len)) return true;
            t += tlen;
            if(*t) t++;
        }
        return false;
    }

    // names are lowercase letters, digits and underscores, anything else is dropped, and each is kept once in the order given; none at all is "default"
    void feedfilter(char *out, const char *in)
    {
        int n = 0;
        out[0] = '\0';
        while(in && *in)
        {
            in += strspn(in, ", ");
            int len = strcspn(in, ", ");
            const char *name = in;
            in += len;
            if(!len || int(strspn(name, "abcdefghijklmnopqrstuvwxyz0123456789_")) < len || feedwanted(out, name, len) || n + len + 2 > FEEDFILTERLEN) continue;
            if(n) out[n++] = ',';
            memcpy(&out[n], name, len);
            n += len;
            out[n] = '\0';
        }
        if(!n) copystring(out, "default", FEEDFILTERLEN);
    }

    bool feedwants(const char *filter, const char *event)
    {
        if(!event) return false;
        int len = strlen(event);
        if(!filter || !*filter || feedwanted(filter, "default", 7)) { if(!feedoptional(event, len)) return true; }
        return filter && feedwanted(filter, event, len);
    }

    static bool isloopback(uint ip)
    {
        return (ENET_NET_TO_HOST_32(ip)>>24) == 127;
    }

    static bool compressible(httpresponse &res)
    {
        const char *type = res.headers.get("Content-Type", "");
        return !strncmp(type, "text/", 5) || strstr(type, "json") || strstr(type, "javascript") || strstr(type, "xml");
    }

    static bool gzipbody(vector<char> &body)
    {
        z_stream zs;
        memset(&zs, 0, sizeof(zs));
        if(deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 15+16, 8, Z_DEFAULT_STRATEGY) != Z_OK) return false;
        vector<char> out;
        out.reserve(deflateBound(&zs, body.length()) + 32);
        zs.next_in = (Bytef *)body.getbuf();
        zs.avail_in = body.length();
        zs.next_out = (Bytef *)out.getbuf();
        zs.avail_out = out.capacity();
        int ret = deflate(&zs, Z_FINISH);
        int len = out.capacity() - zs.avail_out;
        deflateEnd(&zs);
        if(ret != Z_STREAM_END || len >= body.length()) return false;
        out.advance(len);
        body.setsize(0);
        body.put(out.getbuf(), out.length());
        return true;
    }

    // paths whose answers carry cookies, such as the master's sign-in, for an exact list of origins of their own
    struct credentialrule
    {
        const char *prefix;
        bool (*allowed)(const char *origin);
    };
    static vector<credentialrule> credentialrules;

    void addcredentials(const char *prefix, bool (*allowed)(const char *origin))
    {
        loopv(credentialrules) if(!strcmp(credentialrules[i].prefix, prefix)) { credentialrules[i].allowed = allowed; return; }
        credentialrule &r = credentialrules.add();
        r.prefix = prefix;
        r.allowed = allowed;
    }

    static bool ownauth(const char *path)
    {
        if(!path) return false;
        loopv(credentialrules)
        {
            int len = strlen(credentialrules[i].prefix);
            if(!strncmp(path, credentialrules[i].prefix, len) && (!path[len] || path[len] == '/')) return true;
        }
        return false;
    }

    static bool credentialed(const char *path, const char *origin)
    {
        if(!path || !origin || !*origin) return false;
        loopv(credentialrules)
        {
            int len = strlen(credentialrules[i].prefix);
            if(!strncmp(path, credentialrules[i].prefix, len) && (!path[len] || path[len] == '/') && credentialrules[i].allowed(origin)) return true;
        }
        return false;
    }

    static void corsheaders(httpresponse &res, const char *origin, bool cred = false)
    {
        if(cred)
        {
            // browsers refuse a credentialed answer to any origin but their own
            res.headers.set("Access-Control-Allow-Origin", origin);
            res.headers.set("Access-Control-Allow-Credentials", "true");
            res.headers.set("Vary", "Origin");
            return;
        }
        if(!origin || !alloworigin(origin)) return;
        res.headers.set("Access-Control-Allow-Origin", *httpalloworigin ? origin : "*");
        if(*httpalloworigin) res.headers.set("Vary", "Origin");
    }

    // the master's relay sets this to carry replies back over a game server's link
    void (*relayreply)(void *relay, httpresponse &res) = NULL;
    void (*peerhook)(httprequest &req, int status) = NULL;

    static void refused(httprequest &req, httpresponse &res)
    {
        if(peerhook && req.reply == HTTP_REPLY_NET) peerhook(req, res.status);
        respond(req, res);
    }

    // a page runs only the scripts it wrote itself, so a missed escape in a page template can't run anything; anything else runs nothing,
    // and an httproute that set its own policy keeps it
    static void securityheaders(httpresponse &res)
    {
        if(res.status == 101) return;
        res.headers.set("X-Content-Type-Options", "nosniff");
        if(res.headers.find("Content-Security-Policy")) return;
        const char *type = res.headers.get("Content-Type", "");
        if(!strncasecmp(type, "text/html", 9))
        {
            defformatstring(policy, "default-src 'none'; script-src %s%s%s; style-src 'unsafe-inline'; img-src 'self' data: https:; base-uri 'none'; form-action 'self'; frame-ancestors 'none'",
                res.pagenonce[0] ? "'nonce-" : "'none'", res.pagenonce, res.pagenonce[0] ? "'" : "");
            res.headers.set("Content-Security-Policy", policy);
        }
        else res.headers.set("Content-Security-Policy", "default-src 'none'; frame-ancestors 'none'");
    }

    // the ban, block, except and trust entries the network thread refuses new connections by, sent when they change
    static void syncbars()
    {
        static vector<httpnet::barrule> rules, sent;
        static int lastcheck = 0, lastchanges = 0, lastlength = 0;
        static bool synced = false;
        // at once when an entry is added or removed, which unblocking needs, and once a second for anything else
        if(synced && master::getcontrolchanges() == lastchanges && control.length() == lastlength && totalmillis - lastcheck < 1000) return;
        lastcheck = totalmillis;
        lastchanges = master::getcontrolchanges();
        lastlength = control.length();
        rules.setsize(0);
        loopv(control)
        {
            const ipinfo &c = control[i];
            bool global = c.global();
            int kind = -1;
            if(c.type == ipinfo::BAN || c.type == ipinfo::BLOCK) kind = global ? httpnet::BAR_REFUSEGLOBAL : httpnet::BAR_REFUSE;
            else if(c.type == ipinfo::EXCEPT || c.type == ipinfo::TRUST) kind = global ? httpnet::BAR_LIFTGLOBAL : httpnet::BAR_LIFT;
            else if(c.type == ipinfo::PROXY) kind = httpnet::BAR_PROXY;
            if(kind < 0) continue;
            httpnet::barrule &r = rules.add();
            r.ip = c.ip;
            r.mask = c.mask;
            r.kind = kind;
        }
        if(synced && rules.length() == sent.length() && !memcmp(rules.getbuf(), sent.getbuf(), rules.length()*sizeof(httpnet::barrule))) return;
        synced = true;
        sent = rules;
        httpnet::setbarred(rules);
    }

    enum { FRAME_LENGTH = 0, FRAME_CHUNKED, FRAME_CLOSE }; // FRAME_CHUNKED and FRAME_CLOSE send the head alone, its body to follow

    static void sendreply(int conn, int method, bool keepalive, bool gzip, const char *origin, httpresponse &res, int flags = httpnet::SEND_DONE, int maxmessage = 0, bool cred = false, int framing = FRAME_LENGTH)
    {
        syncbars(); // before any answer, so one to a request that changed them can't be followed by a connection they should refuse
        corsheaders(res, origin, cred);
        securityheaders(res);
        bool open = framing != FRAME_LENGTH && method != HTTP_HEAD; // a body to follow, so the request isn't done yet
        if(framing != FRAME_LENGTH) gzip = false;
        if(open) flags &= ~httpnet::SEND_DONE;
        if(framing == FRAME_CLOSE) keepalive = false;
        if(gzip && res.body.length() > 1024 && !res.headers.find("Content-Encoding") && compressible(res) && gzipbody(res.body))
        {
            res.headers.set("Content-Encoding", "gzip");
            res.headers.set("Vary", res.headers.find("Vary") ? "Origin, Accept-Encoding" : "Accept-Encoding");
        }
        if(res.close) keepalive = false;
        vector<char> buf;
        defformatstring(line, "HTTP/1.1 %d %s\r\n", res.status, statusname(res.status));
        buf.put(line, strlen(line));
        if(!res.headers.find("Server")) { defformatstring(server, "Server: %s\r\n", getverstr()); buf.put(server, strlen(server)); }
        loopv(res.headers.list)
        {
            httppair &h = res.headers.list[i];
            if(!strcasecmp(h.name, "Content-Length") || !strcasecmp(h.name, "Connection") || !strcasecmp(h.name, "Transfer-Encoding")) continue;
            if(strpbrk(h.name, "\r\n:") || strpbrk(h.value, "\r\n")) continue;
            buf.put(h.name, strlen(h.name));
            buf.put(": ", 2);
            buf.put(h.value, strlen(h.value));
            buf.put("\r\n", 2);
        }
        if(res.status != 101)
        {
            if(framing == FRAME_CHUNKED) buf.put("Transfer-Encoding: chunked\r\n", 28);
            else if(framing == FRAME_LENGTH && res.status >= 200 && res.status != 204 && res.status != 304)
            {
                defformatstring(len, "Content-Length: %d\r\n", res.body.length());
                buf.put(len, strlen(len));
            }
            const char *c = keepalive ? "Connection: keep-alive\r\n" : "Connection: close\r\n";
            buf.put(c, strlen(c));
        }
        else buf.put("Connection: Upgrade\r\n", 21); // RFC 6455 requires it, browsers fail the handshake without it
        buf.put("\r\n", 2);
        if(framing == FRAME_LENGTH && method != HTTP_HEAD && res.status >= 200 && res.status != 204 && res.status != 304) buf.put(res.body.getbuf(), res.body.length());
        if(!keepalive && !open) flags |= httpnet::SEND_CLOSE; // a stream closes once it ends
        httpnet::send(conn, buf.getbuf(), buf.length(), flags, maxmessage);
    }

    // a path as the log shows it: decoded, it can hold line breaks and colour codes that would forge lines in the log
    static const char *loggedpath(const char *path)
    {
        static string shown;
        if(!path) return "";
        size_t n = 0;
        for(const uchar *s = (const uchar *)path; *s && n < sizeof(shown)-1; s++) shown[n++] = *s < 0x20 || *s == 0x7F ? '?' : *s;
        shown[n] = '\0';
        return shown;
    }

    void respond(httprequest &req, httpresponse &res)
    {
        if(httpverbose) conoutf(colourwhite, "HTTP %s %s %s -> %d", req.addr, methodnames[req.method], loggedpath(req.path), res.status);
        switch(req.reply)
        {
            case HTTP_REPLY_RELAY: corsheaders(res, req.origin); if(relayreply) relayreply(req.relay, res); break;
            case HTTP_REPLY_SCRIPT: break;
            default: sendreply(req.id, req.method, req.keepalive, req.gzip, req.origin, res, httpnet::SEND_DONE, 0, req.credentialed); break;
        }
    }

    int deferred(httprequest &req, int maxtime)
    {
        deferral *d = new deferral;
        d->id = lastdeferral = lastdeferral >= 0x3FFFFFFF ? 1 : lastdeferral + 1;
        d->conn = req.id;
        d->reply = req.reply;
        d->method = req.method;
        d->keepalive = req.keepalive;
        d->gzip = req.gzip;
        d->credentialed = req.credentialed;
        d->origin = req.origin ? newstring(req.origin) : NULL;
        d->relay = req.relay;
        d->time = totalmillis;
        d->maxtime = max(maxtime, 0);
        if(req.proxied) { d->heldip = req.ip; proxyhold(req.ip); }
        deferrals.add(d);
        return d->id;
    }

    static replystream *findreply(int id)
    {
        loopv(replystreams) if(replystreams[i].id == id) return &replystreams[i];
        return NULL;
    }

    int replystart(httprequest &req, httpresponse &res, httpstreamcb onclose, void *ctx)
    {
        res.deferred = true; // answered here, not by dispatch
        if(req.reply != HTTP_REPLY_NET)
        {
            httpresponse err;
            err.error(501, "a streamed answer can't go through the relay");
            respond(req, err);
            return -1;
        }
        if(res.status < 200 || res.status == 204 || res.status == 304)
        {
            res.body.setsize(0);
            respond(req, res);
            return -1;
        }
        if(req.method == HTTP_HEAD) // the head a GET would get, and nothing after it
        {
            if(httpverbose) conoutf(colourwhite, "HTTP %s %s %s -> %d", req.addr, methodnames[req.method], loggedpath(req.path), res.status);
            sendreply(req.id, req.method, req.keepalive && !res.close, false, req.origin, res, httpnet::SEND_DONE, 0, req.credentialed, req.version >= 11 ? FRAME_CHUNKED : FRAME_CLOSE);
            return -1;
        }
        if(httpverbose) conoutf(colourwhite, "HTTP %s %s %s -> %d streamed", req.addr, methodnames[req.method], loggedpath(req.path), res.status);
        replystream &r = replystreams.add();
        r.id = req.id;
        r.chunked = req.version >= 11;
        r.keepalive = req.keepalive && !res.close && r.chunked;
        const char *type = res.headers.get("Content-Type");
        r.sse = type && !strncasecmp(type, "text/event-stream", 17);
        r.onclose = onclose;
        r.ctx = ctx;
        r.lastsend = totalmillis;
        r.heldip = req.proxied ? req.ip : 0;
        if(r.heldip) proxyhold(r.heldip);
        vector<char> body;
        body.put(res.body.getbuf(), res.body.length()); // whatever the head is sent with goes as the first chunk
        res.body.setsize(0);
        sendreply(req.id, req.method, r.keepalive, false, req.origin, res, 0, 0, req.credentialed, r.chunked ? FRAME_CHUNKED : FRAME_CLOSE);
        if(body.length()) replysend(req.id, body.getbuf(), body.length());
        return req.id;
    }

    bool replysend(int id, const char *data, int len)
    {
        replystream *r = findreply(id);
        if(!r) return false;
        if(len < 0) len = data ? strlen(data) : 0;
        if(!len) return true; // an empty chunk would end it
        r->lastsend = totalmillis;
        if(!r->chunked) { httpnet::send(id, data, len, 0); return true; }
        vector<char> buf;
        defformatstring(size, "%x\r\n", len);
        buf.put(size, strlen(size));
        buf.put(data, len);
        buf.put("\r\n", 2);
        httpnet::send(id, buf.getbuf(), buf.length(), 0);
        return true;
    }

    bool replysse(int id, const char *event, const char *data, int len)
    {
        if(!findreply(id)) return false;
        if(len < 0) len = data ? strlen(data) : 0;
        vector<char> buf;
        if(event && *event && !strpbrk(event, "\r\n"))
        {
            buf.put("event: ", 7);
            buf.put(event, strlen(event));
            buf.add('\n');
        }
        // each line of the data a data: line of its own, as a line break inside one would end it
        const char *p = data ? data : "", *end = p + len;
        for(;;)
        {
            const char *eol = p;
            while(eol < end && *eol != '\n' && *eol != '\r') eol++;
            buf.put("data: ", 6);
            buf.put(p, eol - p);
            buf.add('\n');
            if(eol >= end) break;
            if(*eol == '\r' && eol + 1 < end && eol[1] == '\n') eol++;
            p = eol + 1;
        }
        buf.add('\n');
        return replysend(id, buf.getbuf(), buf.length());
    }

    static void dropreply(int i)
    {
        if(replystreams[i].heldip) proxyrelease(replystreams[i].heldip);
        replystreams.remove(i);
    }

    bool replyend(int id)
    {
        loopv(replystreams) if(replystreams[i].id == id)
        {
            replystream r = replystreams[i];
            dropreply(i);
            int flags = httpnet::SEND_DONE | (r.keepalive ? 0 : httpnet::SEND_CLOSE);
            if(r.chunked) httpnet::send(id, "0\r\n\r\n", 5, flags);
            else httpnet::send(id, "", 0, flags);
            return true;
        }
        return false;
    }

    bool reply(int id, httpresponse &res)
    {
        loopv(deferrals) if(deferrals[i]->id == id)
        {
            deferral *d = deferrals.remove(i);
            switch(d->reply)
            {
                case HTTP_REPLY_RELAY: corsheaders(res, d->origin); if(relayreply) relayreply(d->relay, res); break;
                case HTTP_REPLY_SCRIPT: break;
                default: sendreply(d->conn, d->method, d->keepalive, d->gzip, d->origin, res, httpnet::SEND_DONE, 0, d->credentialed); break;
            }
            delete d;
            return true;
        }
        return false;
    }

    static void opensocket(httprequest &req, httproute &r)
    {
        const char *key = req.headers.get("Sec-WebSocket-Key");
        string accept;
        defformatstring(s, "%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11", key);
        uchar digest[20];
        sha1((const uchar *)s, strlen(s), digest);
        vector<char> b;
        base64(b, digest, 20);
        b.add('\0');
        copystring(accept, b.getbuf());
        httpresponse res(101);
        res.headers.set("Upgrade", "websocket");
        res.headers.set("Connection", "Upgrade");
        res.headers.set("Sec-WebSocket-Accept", accept);
        sendreply(req.id, req.method, true, false, NULL, res, httpnet::SEND_UPGRADE, r.maxmessage);
        socketconn &sc = sockets.add();
        sc.id = req.id;
        sc.fun = r.ws;
        sc.ctx = r.ctx;
        sc.client = false;
        sc.stream = false;
        sc.open = true;
        sc.heldip = req.proxied ? req.ip : 0;
        if(sc.heldip) proxyhold(sc.heldip);
        httpwsevent e;
        e.type = WSEV_OPEN;
        e.id = req.id;
        e.opcode = e.code = 0;
        e.data = NULL;
        e.len = 0;
        e.req = &req;
        r.ws(e, r.ctx);
    }

    // the method and path for an error to name, the client's path kept to printable ASCII and cut short
    static const char *requestname(httprequest &req)
    {
        static string name;
        formatstring(name, "%s ", methodnames[clamp(req.method, 0, HTTP_MAXMETHODS-1)]);
        int len = strlen(name);
        for(const char *s = req.path ? req.path : ""; *s && len < 120; s++) name[len++] = uchar(*s) >= 0x20 && uchar(*s) < 0x7F ? *s : '?';
        name[len] = '\0';
        return name;
    }

    // what a path with no route answers
    static void notroute(httprequest &req, httpresponse &res)
    {
        defformatstring(msg, "%s isn't a route", requestname(req));
        res.error(404, msg);
    }

    void dispatch(httprequest &req)
    {
        httpresponse res;
        if(req.reply != HTTP_REPLY_SCRIPT && (checkcontrol(control, ipinfo::BAN, req.ip, true) || checkcontrol(control, ipinfo::BLOCK, req.ip, true)))
        {
            // a connection of its own is closed without an answer, as new ones are refused before TLS; the relay's still gets 403
            if(req.reply == HTTP_REPLY_NET)
            {
                if(httpverbose) conoutf(colourwhite, "HTTP %s %s %s -> closed", req.addr, methodnames[req.method], loggedpath(req.path));
                httpnet::close(req.id);
                return;
            }
            res.error(403, "banned");
            res.close = true;
            respond(req, res);
            return;
        }
        if(peerhook && req.reply == HTTP_REPLY_NET) peerhook(req, -1);
        req.credentialed = req.reply == HTTP_REPLY_NET && credentialed(req.path, req.origin);
        if(req.method == HTTP_OPTIONS)
        {
            res.status = 204;
            if(req.origin && (req.credentialed || alloworigin(req.origin)))
            {
                res.headers.set("Access-Control-Allow-Methods", "GET, HEAD, POST, PUT, PATCH, DELETE, OPTIONS");
                res.headers.set("Access-Control-Allow-Headers", "Authorization, Content-Type");
                res.headers.set("Access-Control-Max-Age", "86400");
            }
            respond(req, res);
            return;
        }
        req.privilege = HTTP_PUBLIC;
        if(req.reply != HTTP_REPLY_NET || !ownauth(req.path)) server::httpaccess(req); // the master's sign-in reads its own tokens, which aren't the server's
        if(req.badtoken && peerhook && req.reply == HTTP_REPLY_NET) peerhook(req, 0);
        vector<httproute> &list = routes();
        httproute *found = NULL;
        bool pathmatched = false;
        string allow = "";
        loopv(list)
        {
            httproute &r = list[i];
            httpheaders params;
            if(!matchroute(r.pattern, req.path, params)) continue;
            pathmatched = true;
            if(r.method != req.method && !(req.method == HTTP_HEAD && r.method == HTTP_GET))
            {
                if(!strstr(allow, methodnames[r.method])) { if(*allow) concatstring(allow, ", "); concatstring(allow, methodnames[r.method]); }
                continue;
            }
            found = &r;
            req.route = r.pattern;
            req.params.clear();
            loopvj(params.list) req.params.add(params.list[j].name, params.list[j].value);
            break;
        }
        if(!found)
        {
            if(pathmatched)
            {
                defformatstring(msg, "%s isn't a route, that path takes only %s", requestname(req), allow);
                res.error(405, msg);
                res.headers.set("Allow", allow);
            }
            else notroute(req, res);
            refused(req, res);
            return;
        }
        // before privilege, as a token in the clear isn't looked at
        if(found->minpriv > HTTP_PUBLIC && !securereq(req))
        {
            res.error(403, "this route needs https, localhost or a trusted proxy");
            refused(req, res);
            return;
        }
        if(req.privilege < found->minpriv && req.throttled)
        {
            res.error(429, "too many failed attempts, try again in a minute");
            res.headers.set("Retry-After", "60");
            refused(req, res);
            return;
        }
        if(req.privilege < found->minpriv && req.badtoken)
        {
            // a session that ran out or ended with a restart, so the client knows to sign in again
            res.error(401, "unknown or expired token");
            res.headers.set("WWW-Authenticate", "Bearer error=\"invalid_token\"");
            refused(req, res);
            return;
        }
        if(req.privilege < found->minpriv)
        {
            res.error(req.token ? 403 : 401, req.token ? "insufficient privilege" : "authentication required");
            if(!req.token) res.headers.set("WWW-Authenticate", "Bearer");
            refused(req, res);
            return;
        }
        if(found->ws)
        {
            if(req.reply != HTTP_REPLY_NET || !req.upgrade) { defformatstring(msg, "%s needs a WebSocket upgrade", requestname(req)); res.error(426, msg); res.headers.set("Upgrade", "websocket"); respond(req, res); return; }
            if(!alloworigin(req.origin)) { res.error(403, "origin not allowed"); respond(req, res); return; }
            opensocket(req, *found);
            return;
        }
        found->fun(req, res);
        if(!res.deferred) respond(req, res);
    }

    static void handlerequest(httpnet::event &e)
    {
        httpmessage *m = e.msg;
        httprequest req;
        req.id = e.id;
        req.method = m->method;
        req.version = m->version;
        req.ip = req.peer = e.ip;
        req.secure = e.secure;
        loopv(m->headers.list) req.headers.add(m->headers.list[i].name, m->headers.list[i].value);
        bool forwarded = false;
        if(trustedproxy(req.peer))
        {
            req.proxied = true;
            uint ip = 0;
            if(forwardedfor(req.headers, ip)) { req.ip = ip; forwarded = true; }
            if(forwardedhttps(req.headers)) req.secure = true;
        }
        // through a proxy only the address it vouches for counts, as the proxy's own is often this machine's
        req.local = req.proxied ? forwarded && isloopback(req.ip) : isloopback(req.ip);
        ENetAddress a;
        a.host = req.ip;
        if(enet_address_get_host_ip(&a, req.addr, sizeof(req.addr)) < 0) copystring(req.addr, "unknown");
        const char *target = m->target ? m->target : "/", *q = strchr(target, '?');
        req.path = urldecodenew(target, q ? q - target : strlen(target));
        if(q)
        {
            req.query = newstring(q + 1);
            vardecode(req.query, req.vars);
        }
        const char *conn = req.headers.get("Connection");
        req.keepalive = req.version >= 11 ? !(conn && req.headers.hastoken("Connection", "close")) : (conn && req.headers.hastoken("Connection", "keep-alive"));
        req.upgrade = req.method == HTTP_GET && req.headers.hastoken("Upgrade", "websocket") && req.headers.hastoken("Connection", "upgrade") &&
            req.headers.get("Sec-WebSocket-Key") && req.headers.hastoken("Sec-WebSocket-Version", "13");
        req.gzip = req.headers.hastoken("Accept-Encoding", "gzip");
        const char *origin = req.headers.get("Origin");
        if(origin) req.origin = newstring(origin);
        const char *auth = req.headers.get("Authorization");
        if(auth && !strncasecmp(auth, "Bearer ", 7)) req.token = newstring(auth + 7 + strspn(auth + 7, " "));
        const char *type = req.headers.get("Content-Type");
        req.body.put(m->body.getbuf(), m->body.length());
        if(type && !strncasecmp(type, "application/x-www-form-urlencoded", 33) && req.body.length())
        {
            req.body.add('\0');
            vardecode(req.body.getbuf(), req.vars);
            req.body.pop();
        }
        if(req.path[0] != '/') { httpresponse res; res.error(400, "the path must start with /"); res.close = true; respond(req, res); return; }
        int *held = req.proxied ? proxyheld.access(req.ip) : NULL;
        if(held && *held >= httpmaxperaddr) { httpresponse res; res.error(429, "too many connections open from this address"); res.close = true; respond(req, res); return; }
        dispatch(req);
    }

    static socketconn *findsocket(int id)
    {
        loopv(sockets) if(sockets[i].id == id) return &sockets[i];
        return NULL;
    }

    static void socketevent(int type, int id, int opcode, int code, const char *data, int len)
    {
        socketconn *sc = findsocket(id);
        if(!sc) return;
        httpwsevent e;
        e.type = type;
        e.id = id;
        e.opcode = opcode;
        e.code = code;
        e.data = data;
        e.len = len;
        e.req = NULL;
        httpwscb fun = sc->fun;
        void *ctx = sc->ctx;
        if(type == WSEV_OPEN) sc->open = true;
        if(type == WSEV_CLOSE) loopv(sockets) if(sockets[i].id == id) { dropsocket(i); break; }
        fun(e, ctx);
    }

    static httpfetch *inchunk = NULL; // the fetch whose onchunk is running, which cancel leaves for fetchdata to delete

    static void fetchdata(httpnet::event &e)
    {
        loopv(fetches) if(fetches[i]->id == e.id)
        {
            httpfetch *f = fetches[i];
            if(!f->onchunk) return;
            if(e.msg)
            {
                f->status = e.msg->status;
                f->headers.clear();
                loopvj(e.msg->headers.list) f->headers.add(e.msg->headers.list[j].name, e.msg->headers.list[j].value);
            }
            inchunk = f;
            f->onchunk(*f, e.msg ? NULL : e.data.getbuf(), e.msg ? 0 : e.data.length());
            inchunk = NULL;
            if(f->cancelled) delete f;
            return;
        }
    }

    static void fetched(httpnet::event &e)
    {
        loopv(fetches) if(fetches[i]->id == e.id)
        {
            httpfetch *f = fetches.remove(i);
            if(e.msg && !(f->onchunk && f->status)) // a chunked fetch has its head already
            {
                f->status = e.msg->status;
                loopvj(e.msg->headers.list) f->headers.add(e.msg->headers.list[j].name, e.msg->headers.list[j].value);
                f->body.put(e.msg->body.getbuf(), e.msg->body.length());
                if(e.msg->file && f->file)
                {
                    remove(f->file);
                    if(rename(e.msg->file, f->file)) { remove(e.msg->file); f->error = newstring("unable to move the download into place"); f->status = 0; }
                }
            }
            if(e.error) f->error = newstring(e.error);
            if(httpverbose) conoutf(colourwhite, "HTTP fetch %s -> %d%s%s", f->url, f->status, f->error ? " " : "", f->error ? f->error : "");
            if(f->callback && !f->cancelled) f->callback(*f);
            delete f;
            return;
        }
        if(e.msg && e.msg->file) remove(e.msg->file);
    }

    void runframe()
    {
        if(!started) return;
        syncbars();
        if(certpending) loadcert();
        else if(httpserver && boundport && *httpcertfile && totalmillis - lastcertcheck >= httpcertcheck)
        {
            lastcertcheck = totalmillis;
            struct stat cs, ks;
            if(!stat(httpcertfile, &cs) && !stat(*httpkeyfile ? httpkeyfile : httpcertfile, &ks) && (cs.st_mtime != certtime || ks.st_mtime != keytime)) loadcert();
        }
        static vector<httpnet::event *> evs;
        evs.setsize(0);
        httpnet::getevents(evs);
        loopv(evs)
        {
            httpnet::event &e = *evs[i];
            switch(e.type)
            {
                case httpnet::EV_REQUEST: if(e.msg) handlerequest(e); break;
                case httpnet::EV_CLOSED:
                {
                    loopvjrev(deferrals) if(deferrals[j]->conn == e.id && deferrals[j]->reply == HTTP_REPLY_NET) delete deferrals.remove(j);
                    loopvj(replystreams) if(replystreams[j].id == e.id)
                    {
                        httpstreamcb onclose = replystreams[j].onclose;
                        void *ctx = replystreams[j].ctx;
                        dropreply(j);
                        if(onclose) onclose(e.id, ctx);
                        break;
                    }
                    // gone before the network thread took up the upgrade, so it closed as plain HTTP: the socket's owner is still told
                    if(findsocket(e.id)) socketevent(WSEV_CLOSE, e.id, 0, 1006, NULL, 0);
                    break;
                }
                case httpnet::EV_FETCHED: fetched(e); break;
                case httpnet::EV_FETCHDATA: fetchdata(e); break;
                case httpnet::EV_LOG: if(e.error) conoutf(colourorange, "HTTP: %s", e.error); break;
                case httpnet::EV_WSOPEN: socketevent(WSEV_OPEN, e.id, 0, 0, NULL, 0); break;
                case httpnet::EV_WSMESSAGE: socketevent(WSEV_MESSAGE, e.id, e.opcode, 0, e.data.getbuf(), e.data.length()); break;
                case httpnet::EV_WSCLOSE:
                {
                    if(e.error && httpverbose) conoutf(colourorange, "WebSocket %d closed: %s", e.id, e.error);
                    socketevent(WSEV_CLOSE, e.id, 0, e.code, e.error, e.error ? strlen(e.error) : 0);
                    break;
                }
            }
            delete evs[i];
        }
        evs.setsize(0);
        loopvrev(deferrals) if(totalmillis - deferrals[i]->time > (deferrals[i]->maxtime ? deferrals[i]->maxtime : uint(httpdefertime)))
        {
            httpresponse res;
            res.error(504, "timed out waiting for an answer");
            reply(deferrals[i]->id, res);
        }
        loopv(replystreams) if(replystreams[i].sse && totalmillis - replystreams[i].lastsend >= uint(httpstreamping)) replysend(replystreams[i].id, ": ping\n\n", 8);
    }

    httpfetch *newfetch(int method, const char *url, httpfetchcb callback, void *ctx)
    {
        httpfetch *f = new httpfetch;
        f->method = method;
        f->url = newstring(url);
        f->callback = callback;
        f->ctx = ctx;
        return f;
    }

    static void fetchfail(httpfetch *f, const char *error)
    {
        f->error = newstring(error);
        if(f->callback) f->callback(*f);
        delete f;
    }

    int submit(httpfetch *f)
    {
        if(!started) { fetchfail(f, "the network thread is not running"); return -1; }
        if(!f->reqheaders.find("User-Agent")) f->reqheaders.add("User-Agent", getverstr());
        f->id = nextid();
        if(!httpnet::fetch(f->id, *f, false, f->maxsize)) { fetchfail(f, "invalid URL"); return -1; }
        fetches.add(f);
        return f->id;
    }

    int sendmail(httpmail *m, const char *message, httpfetchcb callback, void *ctx)
    {
        httpfetch *f = newfetch(HTTP_POST, "", callback, ctx);
        defformatstring(url, "%s://%s:%d", m->starttls ? "smtp" : "smtps", m->host, m->port);
        DELETEA(f->url);
        f->url = newstring(url);
        f->mail = m;
        // every line ends in CRLF, one starting with a dot gets another, and a lone dot ends it
        bool linestart = true;
        for(const char *s = message; *s; s++)
        {
            if(*s == '\r') continue;
            if(linestart && *s == '.') f->reqbody.add('.');
            if(*s == '\n') { f->reqbody.put("\r\n", 2); linestart = true; continue; }
            f->reqbody.add(*s);
            linestart = false;
        }
        if(!linestart) f->reqbody.put("\r\n", 2);
        f->reqbody.put(".\r\n", 3);
        return submit(f);
    }

    bool cancel(int id)
    {
        loopv(fetches) if(fetches[i]->id == id)
        {
            httpfetch *f = fetches.remove(i);
            if(f == inchunk) f->cancelled = true; // its onchunk is running, fetchdata deletes it after
            else delete f;
            httpnet::close(id);
            return true;
        }
        socketconn *sc = findsocket(id);
        if(sc && sc->client)
        {
            loopv(sockets) if(sockets[i].id == id) { dropsocket(i); break; }
            httpnet::close(id);
            return true;
        }
        return false;
    }

    int fetchprogress(int id, int &total)
    {
        return httpnet::progress(id, total);
    }

    int wsopen(const char *url, httpwscb fun, void *ctx, const char *pin, int maxmessage)
    {
        if(!started) return -1;
        httpfetch f;
        f.url = newstring(url);
        if(pin && *pin) f.pin = newstring(pin);
        f.reqheaders.add("User-Agent", getverstr());
        int id = nextid();
        if(!httpnet::fetch(id, f, true, maxmessage > 0 ? min(maxmessage, httpmaxmessage) : httpmaxmessage)) return -1;
        socketconn &sc = sockets.add();
        sc.id = id;
        sc.fun = fun;
        sc.ctx = ctx;
        sc.client = true;
        sc.open = false;
        sc.stream = false;
        sc.heldip = 0;
        return id;
    }

    int streamopen(const char *host, int port, bool tls, httpwscb fun, void *ctx, const char *pin, const char *bindhost)
    {
        if(!started) return -1;
        int id = nextid();
        if(!httpnet::openstream(id, host, port, tls, pin, bindhost)) return -1;
        socketconn &sc = sockets.add();
        sc.id = id;
        sc.fun = fun;
        sc.ctx = ctx;
        sc.client = true;
        sc.open = false;
        sc.stream = true;
        sc.heldip = 0;
        return id;
    }

    bool streamsend(int id, const char *data, int len)
    {
        socketconn *sc = findsocket(id);
        if(!sc || !sc->open || !sc->stream) return false;
        if(len < 0) len = strlen(data);
        if(len > 0) httpnet::send(id, data, len);
        return true;
    }

    bool wssend(int id, const char *data, int len, int opcode)
    {
        socketconn *sc = findsocket(id);
        if(!sc || !sc->open || sc->stream) return false;
        if(len < 0) len = strlen(data);
        vector<char> frame;
        httpnet::wsframe(frame, opcode, data, len, sc->client);
        httpnet::send(id, frame.getbuf(), frame.length());
        return true;
    }

    int wsbroadcast(const vector<int> &ids, const char *data, int len, int opcode)
    {
        if(len < 0) len = strlen(data);
        vector<int> servers;
        loopv(ids)
        {
            socketconn *sc = findsocket(ids[i]);
            if(!sc || !sc->open || sc->stream) continue;
            if(sc->client) wssend(ids[i], data, len, opcode);
            else servers.add(ids[i]);
        }
        if(servers.empty()) return 0;
        vector<char> frame;
        httpnet::wsframe(frame, opcode, data, len, false);
        return httpnet::sendshared(servers, frame.getbuf(), frame.length());
    }

    bool wsclose(int id, int code)
    {
        socketconn *sc = findsocket(id);
        if(!sc) return false;
        loopv(sockets) if(sockets[i].id == id) { dropsocket(i); break; }
        httpnet::close(id, code);
        return true;
    }

    bool wsalive(int id)
    {
        return findsocket(id) != NULL;
    }

    int serverport() { return boundport; }
    const char *fingerprint() { return certfingerprint; }

    void loadcert()
    {
        if(!started) return;
        certpending = false;
        if(!*httpcertfile) { httpnet::clearservercert(); certfingerprint[0] = '\0'; certtime = keytime = 0; return; }
        struct stat cs, ks;
        const char *keyfile = *httpkeyfile ? httpkeyfile : httpcertfile;
        if(stat(httpcertfile, &cs) || stat(keyfile, &ks)) { conoutf(colourred, "TLS: unable to read %s or %s", httpcertfile, keyfile); return; }
        certtime = cs.st_mtime;
        keytime = ks.st_mtime;
        if(httpnet::servercert(httpcertfile, keyfile, certfingerprint, sizeof(certfingerprint)))
            conoutf(colourwhite, "TLS: serving HTTPS with %s (sha256 %s)", httpcertfile, certfingerprint);
    }

    static struct listenstate
    {
        string ip;
        int port, range;
    } listening = { "", 0, 0 };

    static void listen()
    {
        if(!started) return;
        if(!httpserver) { if(boundport) { httpnet::unlisten(); boundport = 0; conoutf(colourwhite, "HTTP server stopped"); } return; }
        int range = master::masterserver ? 0 : httpserverportrange, port = 0;
        // a rehash sets these again, and binding while the old socket still listens would fail or take the next port
        if(boundport && listening.port == httpserverport && listening.range == range && !strcmp(listening.ip, httpserverip)) return;
        if(!httpnet::listen(httpserverip, httpserverport, range, port))
        {
            conoutf(colourred, "Failed to start the HTTP server on %s:%d%s", *httpserverip ? httpserverip : "*", httpserverport, range ? " or the ports after it" : "");
            if(boundport) conoutf(colourorange, "HTTP server still listening on %s:[%d]", *listening.ip ? listening.ip : "*", boundport); // the old socket is kept
            return;
        }
        copystring(listening.ip, httpserverip);
        listening.port = httpserverport;
        listening.range = range;
        boundport = port;
        conoutf(colourwhite, "HTTP server started on %s:[%d]", *httpserverip ? httpserverip : "*", boundport);
    }

    void check()
    {
        if(!started) return;
        listen();
    }

    // the master's browser viewers each hold a socket, which the usual limit of 1024 open files would cap
    static void raisefilelimit()
    {
#ifndef WIN32
        struct rlimit rl;
        if(getrlimit(RLIMIT_NOFILE, &rl)) return;
        if(rl.rlim_cur < rl.rlim_max)
        {
            rl.rlim_cur = rl.rlim_max;
            setrlimit(RLIMIT_NOFILE, &rl);
            getrlimit(RLIMIT_NOFILE, &rl);
        }
        httpnet::config c;
        getconfig(c);
        if(rl.rlim_cur != RLIM_INFINITY && rl.rlim_cur < rlim_t(c.maxconns) + 256)
            conoutf(colourorange, "Only %d files can be open at once, which caps the Web API below its %d connections; raise the hard limit (ulimit -Hn)", int(rl.rlim_cur), c.maxconns);
#endif
    }

    void init()
    {
        if(started) { check(); return; }
        if(master::masterserver) raisefilelimit();
        httpnet::config c;
        getconfig(c);
        if(!httpnet::start(c)) { conoutf(colourred, "Failed to start the network thread for the Web API"); return; }
        started = true;
        if(httpnet::tlsready()) httpnet::cafile(httpcafile);
        loadcert();
        listen();
    }

    void cleanup()
    {
        if(!started) return;
        httpnet::stop();
        started = false;
        boundport = 0;
        deferrals.deletecontents();
        replystreams.setsize(0);
        fetches.deletecontents(); // no callbacks, nothing that made them is running any more
        sockets.setsize(0);
        proxyheld.clear();
    }
}

// a leading byte order mark is dropped; lines end in CRLF, LF or CR alone; a blank line ends an event and one that starts with a colon is a comment
bool httpsse::feed(const char *buf, int len, httpssecb fun, void *ctx)
{
    static const uchar mark[3] = { 0xEF, 0xBB, 0xBF };
    loopi(len)
    {
        if(bom < 3)
        {
            if(uchar(buf[i]) == mark[bom]) { bom++; continue; }
            int matched = bom; // part of a mark that turned out not to be one is the stream's own
            bom = 3;
            loopj(matched) if(!step(char(mark[j]), fun, ctx)) return false;
        }
        if(!step(buf[i], fun, ctx)) return false; // this reader may be gone
    }
    return true;
}

// the event goes out from copies, with this reader already clear, as fun may free it or feed it more
bool httpsse::dispatch(httpssecb fun, void *ctx)
{
    if(data.empty()) { event.setsize(0); return true; }
    data.pop(); // the line break after its last data line
    data.add('\0');
    event.add('\0');
    vector<char> d, e, id;
    d.move(data);
    e.move(event);
    id.put(lastid.getbuf(), lastid.length()); // the last event ID stays for the events after
    id.add('\0');
    return fun(e.length() > 1 ? e.getbuf() : "message", d.getbuf(), d.length() - 1, id.getbuf(), ctx);
}

bool httpsse::step(char c, httpssecb fun, void *ctx)
{
    if(lastcr && c == '\n') { lastcr = false; return true; } // the rest of a CRLF, which may be split between chunks
    lastcr = c == '\r';
    if(c != '\n' && c != '\r')
    {
        if(line.length() >= maxsize) return false;
        line.add(c);
        return true;
    }
    if(line.empty()) return dispatch(fun, ctx);
    int namelen = line.length(), vallen = 0;
    const char *name = line.getbuf(), *val = "";
    loopj(line.length()) if(line[j] == ':')
    {
        namelen = j;
        val = &line[j + 1];
        vallen = line.length() - j - 1;
        if(vallen && *val == ' ') { val++; vallen--; }
        break;
    }
    bool ok = true;
    if(!namelen) {} // a comment
    else if(namelen == 4 && !memcmp(name, "data", 4))
    {
        if(data.length() + vallen + 1 > maxsize) ok = false;
        else { data.put(val, vallen); data.add('\n'); }
    }
    else if(namelen == 5 && !memcmp(name, "event", 5)) { event.setsize(0); event.put(val, vallen); }
    else if(namelen == 2 && !memcmp(name, "id", 2)) { if(!memchr(val, '\0', vallen)) { lastid.setsize(0); lastid.put(val, vallen); } }
    else if(namelen == 5 && !memcmp(name, "retry", 5))
    {
        bool digits = vallen > 0;
        loopj(vallen) if(!isdigit(uchar(val[j]))) { digits = false; break; }
        if(digits)
        {
            long long ms = 0;
            loopj(vallen) ms = min(ms*10 + (val[j] - '0'), (long long)INT_MAX);
            retry = int(ms);
        }
    }
    line.setsize(0);
    return ok;
}

// CubeScript access for anything but map script: none of these are Safe, so the Sandbox keeps them from maps
namespace http
{
    struct scriptcall
    {
        int id;
        char *done, *onmessage, *onclose, *onopen, *file;

        scriptcall() : id(-1), done(NULL), onmessage(NULL), onclose(NULL), onopen(NULL), file(NULL) {}
        ~scriptcall() { DELETEA(done); DELETEA(onmessage); DELETEA(onclose); DELETEA(onopen); DELETEA(file); }
    };
    static vector<scriptcall *> scriptcalls;

    static void forgetcall(scriptcall *c)
    {
        scriptcalls.removeobj(c);
        delete c;
    }

    // runs a callback the script gave us, with its results as $arg1 and on
    static void runscript(const char *code, tagval *args, int numargs)
    {
        if(!code || !*code) return;
        alias("httpcallback", code, false, true);
        ident *id = getident("httpcallback");
        scriptscope scope(SCRIPT_WEB, NULL, "callback");
        if(id) execute(id, args, numargs);
    }

    // an empty vector has no buffer at all
    static char *newbuf(vector<char> &buf)
    {
        return buf.length() ? newstring(buf.getbuf(), buf.length()) : newstring("");
    }

    static char *cubestring(const char *utf8, int len)
    {
        if(!utf8 || len <= 0) return newstring("");
        vector<char> buf;
        json::tocube(buf, utf8, len);
        return newbuf(buf);
    }

    void utf8string(vector<char> &buf, const char *cube)
    {
        int len = strlen(cube);
        uchar *dst = (uchar *)buf.reserve(len*3 + 1).buf;
        buf.advance(int(encodeutf8(dst, len*3, (const uchar *)cube, len)));
    }

    static void scriptfetched(httpfetch &f)
    {
        scriptcall *c = (scriptcall *)f.ctx;
        if(!c) return;
        tagval args[4];
        args[0].setint(f.status);
        args[1].setstr(c->file ? newstring(f.error ? "" : c->file) : cubestring(f.body.getbuf(), f.body.length()));
        vector<char> list;
        loopv(f.headers.list)
        {
            if(i) list.add(' ');
            const char *n = escapestring(f.headers.list[i].name);
            list.put(n, strlen(n));
            list.add(' ');
            const char *v = escapestring(f.headers.list[i].value);
            list.put(v, strlen(v));
        }
        args[2].setstr(newbuf(list));
        args[3].setstr(newstring(f.error ? f.error : ""));
        char *done = c->done;
        c->done = NULL;
        forgetcall(c);
        runscript(done, args, 4);
        DELETEA(done);
    }

    static void scriptheaders(httpfetch *f, const char *headers)
    {
        vector<char *> elems;
        explodelist(headers, elems);
        for(int i = 0; i + 1 < elems.length(); i += 2) f->reqheaders.set(elems[i], elems[i+1]);
        elems.deletearrays();
    }

    // pin, a certificate's SHA-256 such as the master lists, trusts that certificate alone for a server without a CA-signed one
    static void scriptrequest(char *method, char *url, char *headers, char *body, char *callback, char *pin)
    {
        int m = findmethod(method);
        if(m == HTTP_NONE) { conoutf(colourred, "httprequest: unknown method %s", method); intret(-1); return; }
        scriptcall *c = new scriptcall;
        c->done = newstring(callback);
        httpfetch *f = newfetch(m, url, scriptfetched, c);
        if(*pin) f->pin = newstring(pin);
        scriptheaders(f, headers);
        if(*body) utf8string(f->reqbody, body);
        scriptcalls.add(c);
        c->id = submit(f);
        intret(c->id);
    }
    COMMANDN(0, httprequest, scriptrequest, "ssssss");

    // only below the home directory, and never where downloaded maps live
    static bool safefile(const char *file)
    {
        if(!*file || file[0] == '/' || file[0] == '\\' || strchr(file, ':') || strstr(file, "..")) return false;
        if(intempdir(file)) return false;
        return true;
    }

    static void scriptdownload(char *url, char *file, char *callback)
    {
        if(!safefile(file)) { conoutf(colourred, "httpdownload: %s must be a relative path below the home directory, outside temp/", file); intret(-1); return; }
        const char *dest = findfile(file, "wb");
        if(!dest) { intret(-1); return; }
        scriptcall *c = new scriptcall;
        c->done = newstring(callback);
        c->file = newstring(file);
        httpfetch *f = newfetch(HTTP_GET, url, scriptfetched, c);
        f->file = newstring(dest);
        f->maxsize = 1<<30;
        scriptcalls.add(c);
        c->id = submit(f);
        intret(c->id);
    }
    COMMANDN(0, httpdownload, scriptdownload, "sss");

    static void scriptcancel(int *id)
    {
        bool found = cancel(*id);
        loopv(scriptcalls) if(scriptcalls[i]->id == *id) { forgetcall(scriptcalls[i]); break; }
        intret(found ? 1 : 0);
    }
    COMMANDN(0, httpcancel, scriptcancel, "i");

    static void scriptprogress(int *id)
    {
        int total = 0, got = fetchprogress(*id, total);
        defformatstring(s, "%d %d", got, total);
        result(s);
    }
    COMMANDN(0, httpprogress, scriptprogress, "i");

    static void scriptsocket(httpwsevent &e, void *ctx)
    {
        scriptcall *c = (scriptcall *)ctx;
        if(scriptcalls.find(c) < 0) return;
        switch(e.type)
        {
            case WSEV_OPEN:
            {
                tagval args[1];
                args[0].setint(e.id);
                runscript(c->onopen, args, 1);
                break;
            }
            case WSEV_MESSAGE:
            {
                tagval args[3];
                args[0].setstr(e.opcode == WS_TEXT ? cubestring(e.data, e.len) : newstring(""));
                args[1].setint(e.opcode);
                args[2].setint(e.id);
                runscript(c->onmessage, args, 3);
                break;
            }
            case WSEV_CLOSE:
            {
                tagval args[3];
                args[0].setint(e.code);
                args[1].setstr(newstring(e.data ? e.data : "", e.data ? e.len : 0));
                args[2].setint(e.id);
                char *onclose = c->onclose;
                c->onclose = NULL;
                forgetcall(c);
                runscript(onclose, args, 3);
                DELETEA(onclose);
                break;
            }
        }
    }

    static void scriptwsopen(char *url, char *onmessage, char *onclose, char *onopen, char *pin)
    {
        scriptcall *c = new scriptcall;
        c->onmessage = newstring(onmessage);
        c->onclose = newstring(onclose);
        c->onopen = newstring(onopen);
        c->id = wsopen(url, scriptsocket, c, pin);
        if(c->id < 0) { delete c; intret(-1); return; }
        scriptcalls.add(c);
        intret(c->id);
    }
    COMMANDN(0, wsopen, scriptwsopen, "sssss");

    static void scriptwssend(int *id, char *text)
    {
        vector<char> buf;
        utf8string(buf, text);
        intret(wssend(*id, buf.getbuf(), buf.length()) ? 1 : 0);
    }
    COMMANDN(0, wssend, scriptwssend, "is");

    static void scriptwsclose(int *id)
    {
        bool found = wsclose(*id);
        loopv(scriptcalls) if(scriptcalls[i]->id == *id) { forgetcall(scriptcalls[i]); break; }
        intret(found ? 1 : 0);
    }
    COMMANDN(0, wsclose, scriptwsclose, "i");

    // routes from servinit.cfg; the body's result is the reply, JSON if it parses as JSON
    struct scriptroute
    {
        int method, minpriv;
        char *pattern, *body;
    };
    static vector<scriptroute> scriptroutes;
    static httprequest *scriptreq = NULL;
    static httpresponse *scriptres = NULL;
    static char *scripthtml = NULL; // the last page htmlpage gave this route, which is HTML if it's all the route answers

    static void scriptroutefun(httprequest &req, httpresponse &res)
    {
        loopv(scriptroutes)
        {
            scriptroute &r = scriptroutes[i];
            if(r.method != req.method && !(req.method == HTTP_HEAD && r.method == HTTP_GET)) continue;
            if(!req.route || strcmp(r.pattern, req.route)) continue;
            httprequest *oldreq = scriptreq;
            httpresponse *oldres = scriptres;
            char *oldhtml = scripthtml;
            scriptreq = &req;
            scriptres = &res;
            scripthtml = NULL;
            scriptscope scope(SCRIPT_WEB, r.pattern, "route");
            char *out = executestr(r.body);
            bool html = out && scripthtml && !strcmp(out, scripthtml);
            DELETEA(scripthtml);
            scriptreq = oldreq;
            scriptres = oldres;
            scripthtml = oldhtml;
            vector<char> buf;
            if(out) utf8string(buf, out);
            DELETEA(out);
            jsonvalue *v = buf.length() ? json::parse(buf.getbuf(), buf.length()) : NULL;
            if(!res.headers.find("Content-Type"))
            {
                if(html) { res.settype("text/html; charset=utf-8"); res.body.setsize(0); res.body.put(buf.getbuf(), buf.length()); }
                else if(v) res.json(buf.getbuf(), buf.length());
                else res.text(buf.getbuf(), buf.length());
            }
            else { res.body.setsize(0); res.body.put(buf.getbuf(), buf.length()); }
            DELETEP(v);
            return;
        }
        defformatstring(msg, "%s isn't a route", requestname(req));
        res.error(404, msg);
    }

    static void scriptaddroute(char *method, char *pattern, int *priv, char *body)
    {
        int m = findmethod(method), p = *priv;
        if(m == HTTP_NONE || pattern[0] != '/' || p < PRIV_NONE || p > PRIV_LAST) { conoutf(colourred, "httproute: needs a method, a path starting with / and a privilege from $PRIV_NONE to $PRIV_LAST"); intret(0); return; }
        if(!strncmp(pattern, "/api", 4) || !strncmp(pattern, HTTP_RELAY, strlen(HTTP_RELAY)))
        {
            conoutf(colourred, "httproute: %s and %s are kept for the Web API and the relay", "/api", HTTP_RELAY);
            intret(0);
            return;
        }
        loopv(scriptroutes) if(scriptroutes[i].method == m && !strcmp(scriptroutes[i].pattern, pattern))
        {
            DELETEA(scriptroutes[i].body);
            scriptroutes[i].body = newstring(body);
            scriptroutes[i].minpriv = p;
            vector<httproute> &list = routes();
            loopvj(list) if(list[j].method == m && !strcmp(list[j].pattern, scriptroutes[i].pattern)) list[j].minpriv = p;
            intret(1);
            return;
        }
        scriptroute &r = scriptroutes.add();
        r.method = m;
        r.minpriv = p;
        r.pattern = newstring(pattern);
        r.body = newstring(body);
        if(!addroute(m, r.pattern, p, scriptroutefun))
        {
            conoutf(colourred, "httproute: %s %s is already a built-in route", method, pattern);
            DELETEA(r.pattern);
            DELETEA(r.body);
            scriptroutes.pop();
            intret(0);
            return;
        }
        routes().last().script = true;
        intret(1);
    }
    COMMANDN(0, httproute, scriptaddroute, "ssis");

    static void scriptdelroute(char *method, char *pattern)
    {
        int m = findmethod(method);
        loopv(scriptroutes) if(scriptroutes[i].method == m && !strcmp(scriptroutes[i].pattern, pattern))
        {
            removeroute(m, scriptroutes[i].pattern);
            DELETEA(scriptroutes[i].pattern);
            DELETEA(scriptroutes[i].body);
            scriptroutes.remove(i);
            intret(1);
            return;
        }
        intret(0);
    }
    COMMANDN(0, delhttproute, scriptdelroute, "ss");

    ICOMMAND(0, httpreqmethod, "", (), result(scriptreq ? methodnames[scriptreq->method] : ""));
    ICOMMAND(0, httpreqpath, "", (), result(scriptreq && scriptreq->path ? scriptreq->path : ""));
    ICOMMAND(0, httpreqaddr, "", (), result(scriptreq ? scriptreq->addr : ""));
    ICOMMAND(0, httpreqprivilege, "", (), intret(scriptreq ? scriptreq->privilege : 0));
    ICOMMAND(0, httpreqprivlocal, "", (), intret(scriptreq && scriptreq->privlocal ? 1 : 0));
    ICOMMAND(0, httpreqhandle, "", (), result(scriptreq && scriptreq->handle ? scriptreq->handle : ""));
    ICOMMAND(0, httpreqbody, "", (), { if(scriptreq) stringret(cubestring(scriptreq->body.getbuf(), scriptreq->body.length())); else result(""); });
    ICOMMAND(0, httpreqvar, "s", (char *name), { const char *v = scriptreq ? scriptreq->param(name, scriptreq->var(name)) : NULL; if(v) stringret(cubestring(v, strlen(v))); else result(""); });
    ICOMMAND(0, httpreqheader, "s", (char *name), result(scriptreq ? scriptreq->headers.get(name, "") : ""));
    ICOMMAND(0, httpresstatus, "i", (int *code), { if(scriptres && *code >= 200 && *code <= 599) scriptres->status = *code; });
    ICOMMAND(0, httpresheader, "ss", (char *name, char *value), { if(scriptres) scriptres->headers.set(name, value); });
    httpresponse *scriptresponse() { return scriptres; }
    void scriptpage(const char *html) { if(!scriptres) return; DELETEA(scripthtml); scripthtml = newstring(html); }
}

// a cookie counts only from an origin allowed to send it, so another site's page can't act with it
bool httprequest::cookie(const char *name, char *buf, int len)
{
    if(len > 0) buf[0] = '\0';
    if(!credentialed || len <= 0) return false;
    int nlen = strlen(name);
    loopv(headers.list) if(!strcasecmp(headers.list[i].name, "Cookie"))
    {
        for(const char *p = headers.list[i].value; *p;)
        {
            p += strspn(p, "; \t");
            int plen = strcspn(p, ";");
            if(plen > nlen && !strncmp(p, name, nlen) && p[nlen] == '=')
            {
                const char *v = p + nlen + 1;
                int vlen = plen - nlen - 1;
                while(vlen > 0 && (v[vlen-1] == ' ' || v[vlen-1] == '\t')) vlen--;
                if(vlen <= 0 || vlen >= len) return false;
                memcpy(buf, v, vlen);
                buf[vlen] = '\0';
                return true;
            }
            p += plen;
        }
    }
    return false;
}
