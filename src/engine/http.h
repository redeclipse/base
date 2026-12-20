// Web API: HTTP/1.1 and WebSockets, over TLS when built with it, on a network thread

#define HTTP_LISTEN 28888
#define HTTP_API "/api/v1" // every route of the Web API is below this, leaving the rest for web pages
#define HTTP_RELAY "/relay" // the master's relay, /relay/<address>/<port> then the path on that server as it is
#define HTTP_PORT 80
#define HTTPS_PORT 443
#define HTTP_PUBLIC PRIV_NONE // privilege of an anonymous request, as PRIV_PLAYER needs an account
#define HTTP_INMEMORY (1<<20) // larger fetches can stream to a file
#define HTTP_REDIRECTS 5

enum { HTTP_NONE = 0, HTTP_GET, HTTP_HEAD, HTTP_POST, HTTP_PUT, HTTP_PATCH, HTTP_DELETE, HTTP_OPTIONS, HTTP_MAXMETHODS };
enum { WS_CONT = 0, WS_TEXT = 1, WS_BINARY = 2, WS_CLOSE = 8, WS_PING = 9, WS_PONG = 10 };
enum { HTTP_REPLY_NET = 0, HTTP_REPLY_RELAY, HTTP_REPLY_SCRIPT };

struct httppair
{
    char *name, *value;

    httppair() : name(NULL), value(NULL) {}
    ~httppair() { DELETEA(name); DELETEA(value); }
};

struct httpheaders
{
    vector<httppair> list;

    ~httpheaders() { clear(); }

    void clear() { list.shrink(0); }
    int length() const { return list.length(); }

    httppair *find(const char *name)
    {
        loopv(list) if(!strcasecmp(list[i].name, name)) return &list[i];
        return NULL;
    }

    const char *get(const char *name, const char *def = NULL)
    {
        httppair *p = find(name);
        return p ? p->value : def;
    }

    void add(const char *name, const char *value, int namelen = -1, int valuelen = -1)
    {
        httppair &p = list.add();
        p.name = namelen >= 0 ? newstring(name, namelen) : newstring(name);
        p.value = valuelen >= 0 ? newstring(value, valuelen) : newstring(value);
    }

    void set(const char *name, const char *value)
    {
        httppair *p = find(name);
        if(!p) { add(name, value); return; }
        DELETEA(p->value);
        p->value = newstring(value);
    }

    void remove(const char *name)
    {
        loopvrev(list) if(!strcasecmp(list[i].name, name)) list.remove(i);
    }

    void copy(httpheaders &h)
    {
        loopv(h.list) add(h.list[i].name, h.list[i].value);
    }

    bool hastoken(const char *name, const char *token); // comma separated header values, case-insensitive
};

// one HTTP message as the network thread parsed it
struct httpmessage
{
    int method, status, version; // version: 10 or 11
    char *target, *reason, *file;
    httpheaders headers;
    vector<char> body;

    httpmessage() : method(HTTP_NONE), status(0), version(11), target(NULL), reason(NULL), file(NULL) {}
    ~httpmessage() { DELETEA(target); DELETEA(reason); DELETEA(file); }
};

struct httpurl
{
    bool tls, ws;
    int port;
    string host;
    char *path; // path and query

    httpurl() : tls(false), ws(false), port(0), path(NULL) { host[0] = '\0'; }
    ~httpurl() { DELETEA(path); }

    bool parse(const char *url);
};

// a request to this server's Web API, directly or through the master's relay
struct httprequest
{
    int id, method, reply, privilege, version;
    uint ip, peer;
    bool secure, local, keepalive, upgrade, gzip, throttled, privlocal, badtoken, credentialed, proxied; // privlocal: the privilege is this server's own, not the master's; badtoken: unknown or expired; credentialed: an origin allowed to send cookies here; proxied: through a reverse proxy named by addproxy
    char *path, *query, *token, *handle, *origin;
    const char *route; // the pattern that matched
    string addr;
    httpheaders headers, params, vars; // params from the route, vars from the query or a form body
    vector<char> body;
    void *relay;

    httprequest() : id(-1), method(HTTP_NONE), reply(HTTP_REPLY_NET), privilege(0), version(11), ip(0), peer(0), secure(false), local(false), keepalive(false),
        upgrade(false), gzip(false), throttled(false), privlocal(false), badtoken(false), credentialed(false), proxied(false), path(NULL), query(NULL), token(NULL), handle(NULL), origin(NULL), route(NULL), relay(NULL) { addr[0] = '\0'; }
    ~httprequest() { DELETEA(path); DELETEA(query); DELETEA(token); DELETEA(handle); DELETEA(origin); }

    const char *param(const char *name, const char *def = NULL) { return params.get(name, def); }
    const char *var(const char *name, const char *def = NULL) { return vars.get(name, def); }
    bool cookie(const char *name, char *buf, int len); // only a credentialed request's cookies count
};

struct httpresponse
{
    int status;
    bool deferred, close;
    httpheaders headers;
    vector<char> body;
    char pagenonce[32]; // what a page's own <script> tags carry for its Content-Security-Policy, made when a page first asks

    httpresponse(int status = 200) : status(status), deferred(false), close(false) { pagenonce[0] = '\0'; }

    void settype(const char *type) { headers.set("Content-Type", type); }
    void text(const char *s, int len = -1) { settype("text/plain; charset=utf-8"); body.setsize(0); body.put(s, len >= 0 ? len : strlen(s)); }
    void json(const char *s, int len = -1) { settype("application/json"); body.setsize(0); body.put(s, len >= 0 ? len : strlen(s)); }
    void error(int code, const char *msg = NULL);
    void defer() { deferred = true; }
    const char *nonce();
};

// an email sent over SMTP; it rides an httpfetch so its answer comes back the same way, status being the server's last reply code
struct httpmail
{
    bool starttls; // false for TLS from the first byte, as on port 465
    int port;
    string host, helo;
    char *user, *pass, *from, *to; // from and to are bare addresses for the envelope, the message carries its own headers

    httpmail() : starttls(true), port(587), user(NULL), pass(NULL), from(NULL), to(NULL) { host[0] = helo[0] = '\0'; }
    ~httpmail() { DELETEA(user); DELETEA(pass); DELETEA(from); DELETEA(to); }

    httpmail *dup() const
    {
        httpmail *m = new httpmail;
        m->starttls = starttls;
        m->port = port;
        copystring(m->host, host);
        copystring(m->helo, helo);
        m->user = newstring(user ? user : "");
        m->pass = newstring(pass ? pass : "");
        m->from = newstring(from ? from : "");
        m->to = newstring(to ? to : "");
        return m;
    }
};

// an outgoing request, as handed back to its callback on the main thread
struct httpfetch;
typedef void (__cdecl *httpfetchcb)(httpfetch &f);
typedef void (__cdecl *httpchunkcb)(httpfetch &f, const char *data, int len);
struct httpfetch
{
    int id, method, status, maxsize;
    int idletime; // the longest silence allowed once connected, in milliseconds, 0 for twice httpidletime
    bool cancelled;
    char *url, *error, *file, *pin;
    httpheaders headers, reqheaders;
    vector<char> body, reqbody;
    httpfetchcb callback;
    // set, the body comes here as it arrives instead of into body: first with no data once status and headers are in, then once for each piece;
    // callback still ends it, with an empty body; the body is asked for without gzip, file is ignored and maxsize caps the whole of it
    httpchunkcb onchunk;
    void *ctx;
    httpmail *mail; // set only by sendmail, so nothing given a URL can send mail
    bool samehost; // follow redirects only on the same scheme, host and port, for fetches from a host that isn't trusted to send us elsewhere

    httpfetch() : id(-1), method(HTTP_GET), status(0), maxsize(HTTP_INMEMORY), idletime(0), cancelled(false), url(NULL), error(NULL), file(NULL), pin(NULL), callback(NULL), onchunk(NULL), ctx(NULL), mail(NULL), samehost(false) {}
    ~httpfetch() { DELETEA(url); DELETEA(error); DELETEA(file); DELETEA(pin); DELETEP(mail); }
};

// Server-Sent Events read from a chunked fetch, as the WHATWG HTML standard's event stream parsing has them: feed it each chunk and every complete
// event goes to fun, its type "message" unless it named one, with the last event ID the stream set ("" for none); data is the UTF-8 as sent, unchecked;
// fun returns false to stop feed at once, dropping the rest of that chunk, as it must when it cancels the fetch or frees what holds the reader
typedef bool (__cdecl *httpssecb)(const char *event, const char *data, int len, const char *id, void *ctx);
struct httpsse
{
    vector<char> line, data, event, lastid;
    int retry, maxsize, bom; // retry: the last retry field's milliseconds, -1 for none; bom: how much of a leading byte order mark has been read, 3 once past it
    bool lastcr;

    httpsse(int maxsize = 1<<20) : retry(-1), maxsize(maxsize), bom(0), lastcr(false) {}

    void reset() { line.setsize(0); data.setsize(0); event.setsize(0); lastid.setsize(0); retry = -1; bom = 0; lastcr = false; } // before another stream; lastid goes too
    bool feed(const char *buf, int len, httpssecb fun, void *ctx); // false once a line or an event outgrows maxsize, or fun stopped it

    // feed's own
    bool step(char c, httpssecb fun, void *ctx);
    bool dispatch(httpssecb fun, void *ctx);
};

// a streamed answer's owner hears of the client going away, but not of its own replyend
typedef void (__cdecl *httpstreamcb)(int id, void *ctx);

// WebSocket events, for both connections this side opened and ones accepted by a socket route
enum { WSEV_OPEN = 0, WSEV_MESSAGE, WSEV_CLOSE };
struct httpwsevent
{
    int type, id, opcode, code;
    const char *data;
    int len;
    httprequest *req; // only for WSEV_OPEN on a socket route
};
typedef void (__cdecl *httpwscb)(httpwsevent &e, void *ctx);

typedef void (__cdecl *httproutefun)(httprequest &req, httpresponse &res);
struct httproute
{
    int method, minpriv;
    const char *pattern;
    httproutefun fun;
    httpwscb ws; // a socket route, upgraded instead of answered
    void *ctx;
    int maxmessage;
    bool script;
};

namespace http
{
    extern const char *methodnames[HTTP_MAXMETHODS];
    extern int findmethod(const char *name, int len = -1);
    extern const char *statusname(int code);
    extern char *urldecode(char *dst, const char *str, size_t len);
    extern void urlencode(vector<char> &buf, const char *str);
    extern int vardecode(const char *str, httpheaders &vars);
    extern void base64(vector<char> &buf, const uchar *data, int len);
    extern void sha1(const uchar *data, int len, uchar digest[20]);
    extern void sha256(const uchar *data, int len, uchar digest[32]);
    extern void randombytes(uchar *buf, int len);
    extern void utf8string(vector<char> &buf, const char *cube); // the engine's charset as UTF-8, unterminated

    // routes; a socket route answers an upgrade request with a WebSocket
    extern bool addroute(int method, const char *pattern, int minpriv, httproutefun fun);
    extern bool addsocket(const char *pattern, int minpriv, httpwscb fun, void *ctx = NULL, int maxmessage = 0);
    extern bool removeroute(int method, const char *pattern);
    extern const vector<httproute> &routelist();
    extern void dispatch(httprequest &req);
    extern void respond(httprequest &req, httpresponse &res);
    extern int deferred(httprequest &req, int maxtime = 0); // maxtime: milliseconds before it is answered 504, 0 for httpdefertime
    extern bool reply(int id, httpresponse &res);
    // a streamed answer: res's status and headers go at once and the body follows as it's sent, chunked, or until the connection closes for HTTP/1.0;
    // the id, or -1 when it was answered whole: a HEAD request, a status with no body, or a request the master relayed (501);
    // text/event-stream answers get a comment every httpstreamping while nothing else goes, and none has a time limit
    extern int replystart(httprequest &req, httpresponse &res, httpstreamcb onclose = NULL, void *ctx = NULL);
    extern bool replysend(int id, const char *data, int len = -1);
    extern bool replysse(int id, const char *event, const char *data, int len = -1); // one event, its data split into data: lines
    extern bool replyend(int id);
    extern void (*relayreply)(void *relay, httpresponse &res); // set by a game server to answer requests the master relayed
    extern void (*peerhook)(httprequest &req, int status); // set by the master to hear of each request, with -1, each it refused, with the status, and 0 for a token that didn't check out

    // outgoing requests
    extern httpfetch *newfetch(int method, const char *url, httpfetchcb callback, void *ctx = NULL);
    extern int submit(httpfetch *f);
    extern int sendmail(httpmail *m, const char *message, httpfetchcb callback, void *ctx = NULL); // takes the mail, the message is its headers, a blank line and its text
    extern bool cancel(int id);
    extern int fetchprogress(int id, int &total);

    // WebSockets, by connection id from either side
    extern int wsopen(const char *url, httpwscb fun, void *ctx = NULL, const char *pin = NULL, int maxmessage = 0); // maxmessage: under httpmaxmessage
    extern bool wssend(int id, const char *data, int len = -1, int opcode = WS_TEXT);
    extern int wsbroadcast(const vector<int> &ids, const char *data, int len = -1, int opcode = WS_TEXT);
    extern bool wsclose(int id, int code = 1000);
    extern bool wsalive(int id);

    // raw streams, such as IRC: their events are a WebSocket's, each WSEV_MESSAGE some bytes as they came; wsclose and wsalive work on them too
    extern int streamopen(const char *host, int port, bool tls, httpwscb fun, void *ctx = NULL, const char *pin = NULL, const char *bindhost = NULL);
    extern bool streamsend(int id, const char *data, int len = -1);

    // which Event feed events a viewer asked for, as ?events= names: feedfilter tidies them, feedwants checks one against them
    #define FEEDFILTERLEN 512
    extern void feedfilter(char *out, const char *in);
    extern bool feedwants(const char *filter, const char *event);

    extern void init();
    extern void cleanup();
    extern void runframe();
    extern int serverport();
    extern const char *fingerprint();
    extern bool trustedproxy(uint ip);
    extern bool alloworigin(const char *origin);
    extern void addcredentials(const char *prefix, bool (*allowed)(const char *origin)); // paths below prefix check their own tokens and cookies, and answer allowed origins with cookies
    extern bool securereq(const httprequest &req); // https, localhost, a trusted proxy's https or httpallowinsecure
    extern httpresponse *scriptresponse(); // the reply an httproute body is making, NULL outside one
    extern void scriptpage(const char *html); // a page htmlpage made there, so the reply is HTML if it's the route's whole answer
}

// a CubeScript block run with $arg1..$argN bound, as page templates and the master's mail templates are; label names it in errors
struct scripttemplate
{
    char *label;
    ident id;
    int running; // runs in progress; set and clear refuse until they finish, as they'd free the code being run

    scripttemplate();
    ~scripttemplate();

    bool set(const char *name, const char *src);
    bool clear();
    bool empty() const;
    char *run(const tagval *args, int numargs); // the result, in the engine's charset, or NULL when empty
};

// page templates, engine/htmlpage.cpp: htmlpagedef in CubeScript, rendered as UTF-8 HTML or NULL when the type isn't defined
extern char *renderhtmlpage(const char *type, const tagval *args = NULL, int numargs = 0, httpresponse *res = NULL);
extern void resethtmlpages(); // back to what config/version.cfg defined, before servinit.cfg runs again on rehash
extern void cleanuphtmlpages();

// the network thread's side, engine/httpnet.cpp
namespace httpnet
{
    struct config
    {
        int maxconns, maxperaddr, maxheaders, maxline, maxbody, maxmessage, idletime, pingtime, handshakethreads, handshakerate, verbose, refusedreport;
    };

    enum { EV_REQUEST = 0, EV_CLOSED, EV_FETCHED, EV_FETCHDATA, EV_WSOPEN, EV_WSMESSAGE, EV_WSCLOSE, EV_LOG }; // EV_FETCHDATA: a chunked fetch's head, as msg, or some of its body
    struct event
    {
        int type, id, code, opcode;
        uint ip;
        bool secure;
        httpmessage *msg;
        vector<char> data;
        char *error;

        event() : type(-1), id(-1), code(0), opcode(0), ip(0), secure(false), msg(NULL), error(NULL) {}
        ~event() { DELETEP(msg); DELETEA(error); }
    };

    enum { SEND_DONE = 1<<0, SEND_CLOSE = 1<<1, SEND_UPGRADE = 1<<2 };

    // what the network thread refuses an address by before TLS: a ban or block holds unless an except or trust lifts it, a local one lifting only entries that aren't global
    enum { BAR_REFUSE = 0, BAR_REFUSEGLOBAL, BAR_LIFT, BAR_LIFTGLOBAL, BAR_PROXY }; // BAR_PROXY: a trusted reverse proxy, held to no limit meant for one address
    struct barrule { uint ip, mask; int kind; };

    extern bool start(config &c);
    extern void stop();
    extern void setconfig(config &c);
    extern void setbarred(const vector<barrule> &rules);
    extern void getevents(vector<event *> &evs);
    extern bool listen(const char *ip, int port, int range, int &bound);
    extern void unlisten();
    extern bool tlsready();
    extern bool servercert(const char *certfile, const char *keyfile, char *fingerprint, int fplen);
    extern void clearservercert();
    extern bool cafile(const char *file);
    extern void send(int id, const char *data, int len, int flags = 0, int maxmessage = 0);
    extern int sendshared(const vector<int> &ids, const char *data, int len);
    extern void close(int id, int code = 1000);
    extern bool fetch(int id, httpfetch &f, bool ws, int maxsize);
    extern bool openstream(int id, const char *host, int port, bool tls, const char *pin, const char *bindhost);
    extern int progress(int id, int &total);
    extern void wsframe(vector<char> &buf, int opcode, const char *data, int len, bool mask);
}
