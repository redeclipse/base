// server.cpp: little more than enhanced multicaster
// runs dedicated or as client coroutine

#include "engine.h"
#include <signal.h>
#ifdef WIN32
#include <shlobj.h>
#endif

VARR(curtime, 0);
VARR(totalmillis, 1);
VARR(lastmillis, 1);
VARR(elapsedtime, 0);
VARR(timescale, 100);
VARR(paused, 0);
VARR(timeerr, 0);
VARR(shutdownwait, 0);

time_t clocktime = 0, currenttime = 0, clockoffset = 0;
uint totalsecs = 0;

VAR(0, maxruntime, 0, (INT_MAX-1)/1000, VAR_MAX); // time in seconds
VAR(0, maxshutdownwait, 0, 3600, VAR_MAX); // time in seconds

const char *load = NULL;
vector<char *> gameargs;

const char *platnames[MAX_PLATFORMS] = {
    "win", "mac", "nix"
}, *platlongnames[MAX_PLATFORMS] = {
    "windows", "macos", "linux/bsd"
};

VARR(versioning, 0);

VARR(version, CUR_VERSION);
VARR(versionmajor, VERSION_MAJOR);
VARR(versionminor, VERSION_MINOR);
VARR(versionpatch, VERSION_PATCH);
SVARR(versionstring, VERSION_STRING);
SVARR(versionname, VERSION_NAME);
SVARR(versionfname, VERSION_FNAME);
SVARR(versionuname, VERSION_UNAME);
SVARR(versionvname, VERSION_VNAME);
SVARR(versionrelease, VERSION_RELEASE);
SVARR(versionurl, VERSION_URL);
SVARR(versioncopy, VERSION_COPY);
// the version variables go both to the game's own text and to what takes UTF-8 (paths, the caption, Steam, Discord, HTTP, mail), which agree only on ASCII
static constexpr bool versionascii(const char *s) { return !*s || (uchar(*s) < 0x80 && versionascii(s + 1)); }
#define VERSION_ASCII(x) static_assert(versionascii(x), #x " must be ASCII, as the game and the programs it talks to read it differently otherwise")
VERSION_ASCII(VERSION_STRING); VERSION_ASCII(VERSION_NAME); VERSION_ASCII(VERSION_FNAME); VERSION_ASCII(VERSION_UNAME); VERSION_ASCII(VERSION_VNAME);
VERSION_ASCII(VERSION_RELEASE); VERSION_ASCII(VERSION_URL); VERSION_ASCII(VERSION_COPY); VERSION_ASCII(VERSION_PUBLISHER); VERSION_ASCII(VERSION_RDNS);
VERSION_ASCII(VERSION_DESC); VERSION_ASCII(VERSION_DISCORD);
// VERSION_AUTHORS is the exception: the game's own text isn't UTF-8, so the names are converted once before the variable takes them
static const char *versionauthorstext()
{
    static string text = "";
    if(!*text) text[decodeutf8((uchar *)text, sizeof(text)-1, (const uchar *)VERSION_AUTHORS, strlen(VERSION_AUTHORS))] = '\0';
    return text;
}
SVARR(versionauthors, versionauthorstext());
SVARR(versionpublisher, VERSION_PUBLISHER);
SVARR(versionrdns, VERSION_RDNS);
SVARR(versiondesc, VERSION_DESC);
SVARR(versioncomp, VERSION_COMP);
SVARR(versionplatname, plat_name(CUR_PLATFORM));
SVARR(versionplatlongname, plat_longname(CUR_PLATFORM));
VARR(versionbuild, VERSION_BUILD);
VARR(versionplatform, CUR_PLATFORM);
VARR(versionarch, CUR_ARCH);
VARR(versioncrc, 0);
SVARF(IDF_READONLY, versionbranch, VERSION_BRANCH, versionbranch[MAXBRANCHLEN+1] = 0);
SVARF(IDF_READONLY, versionrevision, VERSION_REVISION, versionrevision[MAXREVISIONLEN+1] = 0);
#ifdef STANDALONE
VARR(versionisserver, 1);
#else
VARR(versionisserver, 0);
#endif
VARR(versionsteamid, VERSION_STEAM_APPID);
VARR(versionsteamdepot, VERSION_STEAM_DEPOT);
SVARR(versiondiscordid, VERSION_DISCORD);

static string verstr = "";
const char *getverstr()
{
    if(!*verstr)
    {
        defformatstring(branch, "%s", versionbranch);
        if(versionbuild > 0) concformatstring(branch, "-%d", versionbuild);
        formatstring(verstr, "%s %s-%s%d-%s %s (%s) [%s]", versionname, versionstring, versionplatname, versionarch, branch, versionisserver ? "server" : "client", versionrelease, versioncomp);
    }
    return verstr;
}

ICOMMAND(0, platname, "ii", (int *p, int *g), result(*p >= 0 && *p < MAX_PLATFORMS ? (*g!=0 ? plat_longname(*p) : plat_name(*p)) : ""));

VARR(rehashing, 0);

const char * const disc_reasons[] =
{
    "Connection closed",
    "End of packet",
    "Invalid client number",
    "Kicked from server",
    "Communication error",
    "Address is banned",
    "Server is in private mode",
    "Incorrect password",
    "AI client removed",
    "Server is at maximum capacity",
    "Server and client are incompatible",
    "Connection timed out",
    "Packet overflow",
    "Server shutting down",
    "Hostname lookup failure",
    "Client with same handle authenticated",
};

SVAR(IDF_PERSIST, logtimeformat, "%Y-%m-%d %H:%M.%S");
VAR(IDF_PERSIST, logtimelocal, 0, 1, 1); // use clockoffset to localise
SVAR(IDF_PERSIST, filetimeformat, "%Y%m%d_%H%M%S");
VAR(IDF_PERSIST, filetimelocal, 0, 1, 1); // use clockoffset to localise

const char *gettime(time_t ctime, const char *format)
{
    static string buf;
    if(!ctime) ctime = logtimelocal ? currenttime : clocktime;
    struct tm *t = localtime(&ctime);
    if(!strftime(buf, sizeof(buf), format && *format ? format : logtimeformat, t)) buf[0] = '\0';
    return buf;
}
ICOMMAND(0, gettime, "isi", (int *n, char *a, int *p), result(gettime(*n+(*p!=0 ? clockoffset : 0), a)));

const char *timestr(int dur, int style)
{
    static string buf; buf[0] = '\0';
    int tm = dur, ms = 0, ss = 0, mn = 0;
    if(tm > 0)
    {
        ms = tm%1000;
        tm = (tm-ms)/1000;
    }
    if(style > 0 && tm > 0)
    {
        ss = tm%60;
        tm = (tm-ss)/60;
        if(tm > 0) mn = tm;
    }
    switch(style)
    {
        case 0: formatstring(buf, "%d.%d", tm, ms/100); break;
        case 1: formatstring(buf, "%d:%02d.%03d", mn, ss, ms); break;
        case 2: formatstring(buf, "%d:%02d.%d", mn, ss, ms/100); break;
        case 3: formatstring(buf, "%d:%02d", mn, ss); break;
        case 4:
        {
            if(mn > 0)
            {
                if(ss > 0) formatstring(buf, "%dm%ds", mn, ss);
                else formatstring(buf, "%dm", mn);
                break;
            }
            formatstring(buf, "%ds", ss);
            break;
        }
    }
    return buf;
}
ICOMMAND(0, timestr, "ii", (int *d, int *s), result(timestr(*d, *s)));

vector<ipinfo> control;
int ipinfo::lastid = 0;
void addipinfo(vector<ipinfo> &info, int type, const char *name, const char *reason)
{
    union { uchar b[sizeof(enet_uint32)]; enet_uint32 i; } ip, mask;
    ip.i = 0;
    mask.i = 0;
    loopi(4)
    {
        char *end = NULL;
        int n = strtol(name, &end, 10);
        if(!end) break;
        if(end > name) { ip.b[i] = n; mask.b[i] = 0xFF; }
        name = end;
        while(*name && *name++ != '.');
    }
    ipinfo &p = info.add();
    p.ip = ip.i;
    p.mask = mask.i;
    p.type = clamp(type, 0, int(ipinfo::MAXTYPES)-1);
    p.flag = ipinfo::LOCAL;
    p.time = totalmillis ? totalmillis : 1;
    p.added = int(::time(NULL));
#ifdef STANDALONE
    p.version = master::controlchanged(p.type);
#endif
    if(reason && *reason) p.reason = newstring(reason);
    server::updatecontrols = true;
}
ICOMMAND(0, addallow, "ss", (char *name, char *reason), addipinfo(control, ipinfo::ALLOW, name, reason));
ICOMMAND(0, addban, "ss", (char *name, char *reason), addipinfo(control, ipinfo::BAN, name, reason));
ICOMMAND(0, addmute, "ss", (char *name, char *reason), addipinfo(control, ipinfo::MUTE, name, reason));
ICOMMAND(0, addlimit, "ss", (char *name, char *reason), addipinfo(control, ipinfo::LIMIT, name, reason));
ICOMMAND(0, addexcept, "ss", (char *name, char *reason), addipinfo(control, ipinfo::EXCEPT, name, reason));
ICOMMAND(0, addtrust, "ss", (char *name, char *reason), addipinfo(control, ipinfo::TRUST, name, reason));
ICOMMAND(0, addreap, "ss", (char *name, char *reason), addipinfo(control, ipinfo::REAP, name, reason));
ICOMMAND(0, addblock, "ss", (char *name, char *reason), addipinfo(control, ipinfo::BLOCK, name, reason));
ICOMMAND(0, addwatch, "ss", (char *name, char *reason), addipinfo(control, ipinfo::WATCH, name, reason));
ICOMMAND(0, addproxy, "ss", (char *name, char *reason), addipinfo(control, ipinfo::PROXY, name, reason));

const char *ipinfotypes[] = { "allow", "ban", "mute", "limit", "except", "trust", "reap", "block", "watch", "proxy" };
static_assert(sizeof(ipinfotypes)/sizeof(ipinfotypes[0]) == ipinfo::MAXTYPES, "ipinfotypes needs a name for every ipinfo type");
char *printipinfo(const ipinfo &info, char *buf)
{
    static string ipinfobuf = "";
    char *str = buf ? buf : (char *)&ipinfobuf;
    union { uchar b[sizeof(enet_uint32)]; enet_uint32 i; } ip, mask;
    ip.i = info.ip;
    mask.i = info.mask;
    int lastdigit = -1;
    str += sprintf(str, "[%s] ", ipinfotypes[clamp(info.type, 0, int(ipinfo::MAXTYPES)-1)]);
    loopi(4) if(mask.b[i])
    {
        if(lastdigit >= 0) *str++ = '.';
        loopj(i - lastdigit - 1) { *str++ = '*'; *str++ = '.'; }
        str += sprintf(str, "%d", ip.b[i]);
        lastdigit = i;
    }
    return str;
}

ipinfo *checkipinfo(vector<ipinfo> &info, int type, enet_uint32 ip)
{
    loopv(info) if(info[i].type == type && (ip & info[i].mask) == info[i].ip) return &info[i];
    return NULL;
}

// the entry of a type that holds for an address: any except lifts a server's own entries, but only the master's lift its global ones
ipinfo *checkcontrol(vector<ipinfo> &info, int type, enet_uint32 ip, bool trust)
{
    bool lifted = false, globallifted = false;
    loopv(info) if((info[i].type == ipinfo::EXCEPT || (trust && info[i].type == ipinfo::TRUST)) && (ip & info[i].mask) == info[i].ip)
    {
        lifted = true;
        if(info[i].global()) globallifted = true;
    }
    if(globallifted) return NULL;
    loopv(info) if(info[i].type == type && (ip & info[i].mask) == info[i].ip && (!lifted || info[i].global())) return &info[i];
    return NULL;
}

// whether one of the master's excepts protects an address, which nobody on the server can lift
bool globalexcept(vector<ipinfo> &info, enet_uint32 ip)
{
    loopv(info) if(info[i].type == ipinfo::EXCEPT && info[i].global() && (ip & info[i].mask) == info[i].ip) return true;
    return false;
}

#define LOGSTRLEN 512

FILE *logfile = NULL;

void closelogfile()
{
    if(logfile)
    {
        fclose(logfile);
        logfile = NULL;
    }
}

FILE *getlogfile()
{
#ifdef WIN32
    return logfile;
#else
    return logfile ? logfile : stdout;
#endif
}

void setlogfile(const char *fname)
{
    closelogfile();
    if(fname && fname[0])
    {
        fname = copypath(fname, true);
        if(fname[0] != PATHDIV && (fname[0] != '.' || fname[1] != '.')) fname = findfile(fname, "w");
        if(fname) logfile = fopen(fname, "w");
    }
    FILE *f = getlogfile();
    if(f) setvbuf(f, NULL, _IOLBF, BUFSIZ);
}

void clearlog()
{
    if(logfile) setlogfile(LOG_FILE);
}

COMMAND(0, clearlog, "");

void logoutf(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    logoutfv(fmt, args);
    va_end(args);
}

void conoutf(int color, const char *s, ...)
{
    defvformatbigstring(sf, s, s);
    if(color == colourred && scriptconsoleerror(sf)) return;
    bigstring osf;
    filterstring(osf, sf);
    if(*logtimeformat) logoutf("%s %s", gettime(logtimelocal ? currenttime : clocktime, logtimeformat), osf);
    else logoutf("%s", osf);
#ifndef STANDALONE
    conline(color, sf);
#endif
}

void eventf(int color, const char *s, ...)
{
    defvformatbigstring(sf, s, s);
    bigstring osf;
    filterstring(osf, sf);
    if(*logtimeformat) logoutf("%s %s", gettime(logtimelocal ? currenttime : clocktime, logtimeformat), osf);
    else logoutf("%s", osf);
#ifndef STANDALONE
    conline(color, sf, CON_EVENT);
#endif
}

VAR(IDF_INIT, verbose, 0, 0, 6);

static void writelog(FILE *file, const char *buf)
{
    static uchar ubuf[LOGSTRLEN];
    size_t len = strlen(buf), carry = 0;
    while(carry < len)
    {
        size_t numu = encodeutf8(ubuf, sizeof(ubuf)-1, &((const uchar *)buf)[carry], len - carry, &carry);
        if(carry >= len) ubuf[numu++] = '\n';
        fwrite(ubuf, 1, numu, file);
    }
    fflush(file);
}

static void writelogv(FILE *file, const char *fmt, va_list args)
{
    static char buf[LOGSTRLEN];
    vformatstring(buf, fmt, args, sizeof(buf));
    writelog(file, buf);
}

#ifdef STANDALONE
void localservertoclient(int chan, ENetPacket *packet) {}
VAR(0, servertype, 1, 3, 3); // 1: private, 2: public, 3: dedicated
VAR(0, standalone, 1, 1, -1);
#else
VARF(0, servertype, 0, 0, 3, changeservertype()); // 0: local only, 1: private, 2: public, 3: dedicated
VARR(standalone, 0);
#endif
VAR(0, serveruprate, 0, 0, VAR_MAX);
VAR(0, serverport, 1, SERVER_PORT, VAR_MAX);
VAR(0, serverlanport, 0, LAN_PORT, VAR_MAX);
SVAR(0, serverip, "");

bool filterword(char *src, const char *list)
{
    bool filtered = false;
    int len = listlen(list);
    loopi(len)
    {
        char *word = indexlist(list, i);
        if(word)
        {
            if(*word)
            {
                char *t = src;
                int count = strlen(word);
                while((t = strstr(t, word)) != NULL)
                {
                    loopj(count) if(*t) *t++ = '*';
                    filtered = true;
                }
            }
            delete[] word;
        }
    }
    return filtered;
}

ICOMMAND(0, filterword, "ss", (char *s, char *t),
{
    char *d = newstring(s);
    filterword(d, t);
    stringret(d);
});


#define NAMEFILTERCHARS "(){}<>:"

bool filterstring(char *dst, const char *src, bool newline, bool colour, bool whitespace, bool wsstrip, bool namechars, size_t len)
{
    bool filtered = false;
    size_t n = 0;
    for(int c = uchar(*src); c && n <= len; c = uchar(*++src))
    {
        if(newline && (c=='\n' || c=='\r')) c = ' ';
        if(c=='\f')
        {
            if(!colour) dst[n++] = c;
            else
            {
                filtered = true;
                c = *++src;
                if(!c) break;
                else if(c=='z')
                {
                    c = *++src;
                    if(c) c = *++src;
                    if(!c) break;
                }
                else if(c == '[' || c == '(' || c == '{' || c == '<')
                {
                    const char *end = strchr(src, c == '[' ? ']' : (c == '(' ? ')' : (c == '{' ? '}' : '>')));
                    if(!end) break;
                    src = end;
                }

            }
            continue;
        }
        if(namechars && strchr(NAMEFILTERCHARS, c)) filtered = true;
        else if(iscubeprint(c) || (iscubespace(c) && whitespace && (!wsstrip || n)))
            dst[n++] = c;
        else filtered = true;
    }
    if(whitespace && wsstrip && n) while(iscubespace(dst[n-1])) dst[--n] = '\0';
    dst[n <= len ? n : len] = '\0';
    return filtered;
}
ICOMMAND(0, filter, "siiiiN", (char *s, int *a, int *b, int *c, int *d, int *numargs),
{
    size_t len = strlen(s);
    char *d = newstring(len);
    filterstring(d, s, *numargs >= 2 ? *a>0 : true, *numargs >= 3 ? *b>0 : true, *numargs >= 4 ? *c>0 : true, *numargs >= 5 ? *d>0 : false, false, len);
    stringret(d);
});

vector<clientdata *> clients;

ENetHost *serverhost = NULL;
int laststatus = 0;
ENetSocket pongsock = ENET_SOCKET_NULL, lansock = ENET_SOCKET_NULL;

int localclients = 0, nonlocalclients = 0;

bool hasnonlocalclients() { return nonlocalclients!=0; }
bool haslocalclients() { return localclients!=0; }

void delclient(int n)
{
    if(!clients.inrange(n) || clients[n]->type == ST_EMPTY) return;

    clientdata *c = clients[n];

    if(c->type == ST_TCPIP)
    {
        nonlocalclients--;
        if(c->peer) c->peer->data = NULL;

    }
    else if(c->type == ST_LOCAL) localclients--;

    c->type = ST_EMPTY;
    c->peer = NULL;
    
    if(c->info)
    {
        server::deleteinfo(c->info);
        c->info = NULL;
    }
}

int addclient(int type)
{
    clientdata *c = NULL;
    loopv(clients) if(clients[i]->type==ST_EMPTY)
    {
        c = clients[i];
        break;
    }
    if(!c)
    {
        c = new clientdata;
        c->num = clients.length();
        clients.add(c);
    }
    c->info = server::newinfo();
    c->type = type;
    static uint sessions = 0;
    c->session = ++sessions;
    memset(c->transfers, 0, sizeof(c->transfers));
    switch(type)
    {
        case ST_TCPIP: nonlocalclients++; break;
        case ST_LOCAL: localclients++; break;
    }
    return c->num;
}

void cleanupserversockets()
{
    if(serverhost) enet_host_destroy(serverhost);
    serverhost = NULL;

    if(pongsock != ENET_SOCKET_NULL) enet_socket_destroy(pongsock);
    if(lansock != ENET_SOCKET_NULL) enet_socket_destroy(lansock);
    pongsock = lansock = ENET_SOCKET_NULL;
}

void cleanupserver()
{
    server::shutdown();
    cleanupserversockets();
    master::cleanup();
    cleanuphtmlpages();
    irccleanup();
    http::cleanup();
    cdpi::cleanup();
}

void reloadserver()
{
    loopvrev(control) if(control[i].flag == ipinfo::LOCAL) control.remove(i);
    server::reload();
}

void process(ENetPacket *packet, int sender, int chan);

int getservermtu() { return serverhost ? serverhost->mtu : -1; }
void *getinfo(int i)            { return !clients.inrange(i) || clients[i]->type==ST_EMPTY ? NULL : clients[i]->info; }
const char *gethostip(int i)    { int o = server::peerowner(i); return !clients.inrange(o) || clients[o]->type==ST_EMPTY ? "0.0.0.0" : clients[o]->hostip; }
int getnumclients()             { return clients.length(); }
int freeconnections()           { return serverhost ? max(int(serverhost->peerCount) - nonlocalclients, 0) : 0; } // how many more the network host lets connect
uint getclientip(int n)         { int o = server::peerowner(n); return clients.inrange(o) && clients[o]->type==ST_TCPIP ? clients[o]->peer->address.host : 0; }
int getclientrtt(int n)         { if(!clients.inrange(n)) return -1; switch(clients[n]->type) { case ST_TCPIP: return clients[n]->peer->roundTripTime; case ST_LOCAL: return 0; default: return -1; } } // as measured here, -1 for no connection

void sendpacket(int n, int chan, ENetPacket *packet, int exclude)
{
    if(n < 0 || chan < 0) server::recordpacket(abs(chan), packet->data, packet->dataLength);
    if(chan < 0) return; // was just a record packet
    if(n < 0)
    {
        loopv(clients) if(i != server::peerowner(exclude) && server::allowbroadcast(i)) sendpacket(i, chan, packet, exclude);
        return;
    }
    if(clients.inrange(n)) switch(clients[n]->type)
    {
        case ST_REMOTE:
        {
            int owner = server::peerowner(n);
            if(owner >= 0 && clients.inrange(owner) && owner != n && owner != server::peerowner(exclude))
                sendpacket(owner, chan, packet, exclude);
            break;
        }
        case ST_TCPIP:
        {
            if(chan == 1 && server::holdpacket(n, packet)) break;
            enet_peer_send(clients[n]->peer, chan, packet);
            break;
        }
        case ST_LOCAL:
        {
            if(chan == 1 && server::holdpacket(n, packet)) break;
            localservertoclient(chan, packet);
            break;
        }
        default: break;
    }
}

void sendf(int cn, int chan, const char *format, ...)
{
    int exclude = -1;
    bool reliable = false;
    if(*format=='r') { reliable = true; ++format; }
    packetbuf p(MAXTRANS, reliable ? ENET_PACKET_FLAG_RELIABLE : 0);
    va_list args;
    va_start(args, format);
    while(*format) switch(*format++)
    {
        case 'x':
            exclude = va_arg(args, int);
            break;
        case 'v':
        {
            int n = va_arg(args, int);
            int *v = va_arg(args, int *);
            loopi(n) putint(p, v[i]);
            break;
        }
        case 'i':
        {
            int n = isdigit(*format) ? *format++-'0' : 1;
            loopi(n) putint(p, va_arg(args, int));
            break;
        }
        case 'u':
        {
            int n = isdigit(*format) ? *format++-'0' : 1;
            loopi(n) putuint(p, va_arg(args, uint));
            break;
        }
        case 'f':
        {
            int n = isdigit(*format) ? *format++-'0' : 1;
            loopi(n) putfloat(p, (float)va_arg(args, double));
            break;
        }
        case 's': sendstring(va_arg(args, const char *), p); break;
        case 'm':
        {
            int n = va_arg(args, int);
            p.put(va_arg(args, uchar *), n);
            break;
        }
    }
    va_end(args);
    sendpacket(cn, chan, p.finalize(), exclude);
}

void sendfile(int cn, int chan, stream *file, const char *format, ...)
{
    if(cn < 0)
    {
#ifdef STANDALONE
            return;
#endif
    }
    else if(!clients.inrange(cn)) return;

    int len = file ? (int)min(file->size(), stream::offset(INT_MAX)) : 0;
    if(len < 0 || len > 16<<20) return;

    packetbuf p(MAXTRANS+len, ENET_PACKET_FLAG_RELIABLE);
    va_list args;
    va_start(args, format);
    while(*format) switch(*format++)
    {
        case 'l': putint(p, len); break;
        case 'v':
        {
            int n = va_arg(args, int);
            int *v = va_arg(args, int *);
            loopi(n) putint(p, v[i]);
            break;
        }
        case 'i':
        {
            int n = isdigit(*format) ? *format++-'0' : 1;
            loopi(n) putint(p, va_arg(args, int));
            break;
        }
        case 'u':
        {
            int n = isdigit(*format) ? *format++-'0' : 1;
            loopi(n) putuint(p, va_arg(args, uint));
            break;
        }
        case 'f':
        {
            int n = isdigit(*format) ? *format++-'0' : 1;
            loopi(n) putfloat(p, (float)va_arg(args, double));
            break;
        }
        case 's': sendstring(va_arg(args, const char *), p); break;
        case 'm':
        {
            int n = va_arg(args, int);
            p.put(va_arg(args, uchar *), n);
            break;
        }
    }
    va_end(args);

    if(file)
    {
        file->seek(0, SEEK_SET);
        file->read(p.subbuf(len).buf, len);
    }

    ENetPacket *packet = p.finalize();
    if(cn >= 0) sendtransfer(cn, chan, packet, TRANSFER_MAP);
#ifndef STANDALONE
    else sendclientpacket(packet, chan);
#endif
}

// a file-sized packet (a map file or a demo) is counted against its client until it's acknowledged or dropped,
// so a client can be refused another of the same kind while one is still queued
struct transfertoken
{
    int num, kind;
    uint session;
};

static void transferfreed(ENetPacket *packet)
{
    transfertoken *t = (transfertoken *)packet->userData;
    if(!t) return;
    packet->userData = NULL;
    if(clients.inrange(t->num) && clients[t->num]->session == t->session && clients[t->num]->transfers[t->kind] > 0) clients[t->num]->transfers[t->kind]--;
    delete t;
}

void sendtransfer(int cn, int chan, ENetPacket *packet, int kind)
{
    if(clients.inrange(cn) && clients[cn]->type != ST_EMPTY && kind >= 0 && kind < TRANSFER_MAX && !packet->freeCallback)
    {
        transfertoken *t = new transfertoken;
        t->num = cn;
        t->kind = kind;
        t->session = clients[cn]->session;
        packet->userData = t;
        packet->freeCallback = transferfreed;
        clients[cn]->transfers[kind]++;
    }
    sendpacket(cn, chan, packet);
}

int clienttransfers(int cn, int kind) { return clients.inrange(cn) && clients[cn]->type != ST_EMPTY && kind >= 0 && kind < TRANSFER_MAX ? clients[cn]->transfers[kind] : 0; }

void disconnect_client(int n, int reason)
{
    if(!clients.inrange(n) || clients[n]->type == ST_EMPTY) return; // the slot is already gone, e.g. parsepacket() dropped this sender before process() saw the overread
    bool waslocal = clients[n]->type==ST_LOCAL;
    if(clients[n]->type==ST_TCPIP) enet_peer_disconnect(clients[n]->peer, reason);
    server::clientdisconnect(n, waslocal, reason);
    delclient(n);
    if(waslocal) loopv(clients) if(i != n && clients[i] && clients[i]->type==ST_LOCAL)
    {
        clientdata &c = *clients[i];
        server::clientdisconnect(c.num, true);
        delclient(c.num);
    }
}

// a packed cube is a material, edges and textures, or 0xFF and its eight children, which split at most until the smallest size
static bool checkpackedcube(ucharbuf &buf, int splits)
{
    int mat = buf.get();
    if(buf.overread()) return false;
    if(mat == 0xFF)
    {
        if(splits <= 0) return false;
        loopi(8) if(!checkpackedcube(buf, splits-1)) return false;
        return true;
    }
    if(buf.remaining() < PACKEDIT_CUBELEN-1) return false;
    buf.pad(PACKEDIT_CUBELEN-1);
    return true;
}

// whether an entity in an undo record may be pasted: a known type, a finite position near the world and a bounded index
bool checkundoent(int idx, const entbase &e, int numattrs)
{
    if(idx < 0 || idx >= MAXENTS || numattrs < 0 || numattrs > MAXENTATTRS || !server::validenttype(e.type)) return false;
    loopk(3) if(!isfinite(e.o[k]) || fabs(e.o[k]) > PACKEDIT_ENTRANGE) return false;
    return true;
}

// an undo record's entities, each checked, then exactly their attributes and any number of links
static bool checkpackedents(ucharbuf &buf, int numents)
{
    if(numents > MAXENTS || buf.remaining() < numents*int(sizeof(undoenthdr))) return false;
    const undoenthdr *hdr = (const undoenthdr *)buf.pad(numents*sizeof(undoenthdr));
    int numattrs = 0;
    loopi(numents)
    {
        undoenthdr h;
        memcpy(&h, &hdr[i], sizeof(h));
        h.i = lilswap(h.i);
        if(!checkundoent(h.i, h.e, h.numattrs)) return false;
        numattrs += h.numattrs;
    }
    int linklen = buf.remaining() - numattrs*int(sizeof(int));
    if(linklen < 0 || linklen%int(sizeof(undolink))) return false;
    buf.pad(numattrs*sizeof(int));
    loopi(linklen/int(sizeof(undolink)))
    {
        undolink l;
        memcpy(&l, buf.pad(sizeof(l)), sizeof(l));
        if(lilswap(l.from) >= MAXENTS || lilswap(l.to) >= MAXENTS) return false;
    }
    return true;
}

// whether an unpacked edit holds all it claims: an undo record (its entities, or a block, its grid sizes and what follows),
// or with undo false a copied block; what follows a block (texture slots and paint) is left to whoever pastes it
bool checkpackededit(const uchar *data, int len, bool undo)
{
    ucharbuf buf((uchar *)data, len);
    if(undo)
    {
        if(buf.remaining() < 2) return false;
        int numents = lilswap(*(const ushort *)buf.pad(2));
        if(numents) return checkpackedents(buf, numents);
    }
    if(buf.remaining() < 8*int(sizeof(int))) return false;
    int hdr[8]; // the block's origin, size, grid and orientation
    memcpy(hdr, buf.pad(sizeof(hdr)), sizeof(hdr));
    lilswap(hdr, 8);
    if(undo && !hdr[3] && !hdr[4] && !hdr[5]) return true; // paint only
    loopk(3) if(hdr[3+k] <= 0 || hdr[3+k] > PACKBLOCK_MAXSIZE) return false;
    int grid = hdr[6], orient = hdr[7];
    if((long long)hdr[3]*hdr[4]*hdr[5] > PACKBLOCK_MAXSIZE || grid <= 0 || grid > PACKBLOCK_MAXGRID || grid&(grid-1) || orient < 0 || orient > 5) return false;
    int splits = 0, size = hdr[3]*hdr[4]*hdr[5];
    while(1<<splits < grid) splits++;
    loopi(size) if(!checkpackedcube(buf, splits)) return false;
    if(undo)
    {
        if(buf.remaining() < size) return false;
        buf.pad(size);
    }
    return true;
}

// the bytes a packed edit of a kind (PACKEDIT_*) really unpacks to, or -1 if it doesn't unpack or a block doesn't hold what it
// claims (see checkpackededit)
int uncompressedit(const uchar *inbuf, int inlen, int outlen, int kind)
{
    if(inlen <= 0 || outlen <= 0 || outlen > PACKEDIT_MAXLEN) return -1;
    static uchar *outbuf = NULL;
    if(!outbuf) outbuf = new uchar[PACKEDIT_MAXLEN];
    uLongf len = outlen;
    if(uncompress((Bytef *)outbuf, &len, (const Bytef *)inbuf, inlen) != Z_OK || (kind != PACKEDIT_PAINT && !checkpackededit(outbuf, int(len), kind == PACKEDIT_UNDO))) return -1;
    return int(len);
}

void kicknonlocalclients(int reason)
{
    loopv(clients) if(clients[i]->type==ST_TCPIP) disconnect_client(i, reason);
}

void process(ENetPacket *packet, int sender, int chan)  // sender may be -1
{
    packetbuf p(packet);
    server::parsepacket(sender, chan, p);
    if(p.overread()) { disconnect_client(sender, DISC_EOP); return; }
}

void localclienttoserver(int chan, ENetPacket *packet)
{
    clientdata *c = NULL;
    loopv(clients) if(clients[i]->type==ST_LOCAL) { c = clients[i]; break; }
    if(c) process(packet, c->num, chan);
}

#ifndef STANDALONE
VAR(IDF_PERSIST, autoconnect, 0, 0, 1);

void localconnect(bool force)
{
    if(!initing && !connected() && (force || autoconnect))
    {
        setsvar("connectname", "");
        setvar("connectport", 0);
        int cn = addclient(ST_LOCAL);
        clientdata &c = *clients[cn];
        c.peer = NULL;
        copystring(c.hostip, "127.0.0.1");
        conoutf(colourgreen, "Local client %d connected", c.num);
        client::gameconnect(false);
        cdpi::clientconnect();
        server::clientconnect(c.num, 0, true);
    }
}

void localdisconnect()
{
    loopv(clients) if(clients[i] && clients[i]->type==ST_LOCAL)
    {
        clientdata &c = *clients[i];
        server::clientdisconnect(c.num, true);
        delclient(c.num);
    }
}
#endif

#ifdef STANDALONE
bool resolverwait(const char *name, ENetAddress *address)
{
    return enet_address_set_host(address, name) >= 0;
}

int connectwithtimeout(ENetSocket sock, const char *hostname, const ENetAddress &remoteaddress)
{
    return enet_socket_connect(sock, &remoteaddress);
}
#endif

static ENetSocket mastersock = ENET_SOCKET_NULL;
ENetAddress masteraddress = { ENET_HOST_ANY, ENET_PORT_ANY };
static ENetAddress serveraddress = { ENET_HOST_ANY, ENET_PORT_ANY };

// the address serverip resolved to, as the master takes only an address, or * for any
const char *serveraddressip()
{
    static string ip;
    if(serveraddress.host == ENET_HOST_ANY || enet_address_get_host_ip(&serveraddress, ip, sizeof(ip)) < 0) return "*";
    return ip;
}
static int masterconnecting = 0, masterconnected = 0;
static vector<char> masterout, masterin;
static int masteroutpos = 0, masterinpos = 0, masterscanpos = 0; // masterscanpos: where the newline search resumes
#define MASTERINPUTMAX (64*1024) // most unconsumed master input without a complete line

// the master's Web API link, tried before the legacy socket; the same lines travel over either
VAR(0, servermasterlink, 0, 1, 1);
VAR(0, servermasterlinkport, 1, HTTP_LISTEN, 65535);
VAR(0, servermasterlinktls, 0, 1, 1);
VAR(0, servermasterlinkretry, 10000, 600000, VAR_MAX); // how long after the web link to the master fails before it is tried again, the plain connection being used meanwhile
VAR(0, servermastertimeout, 1000, 60000, VAR_MAX); // how long connecting to the master can take
static int masterlink = -1, linkfailed = 0;
// with a link over checked TLS the plain text protocol is never used instead, as anyone in the way could force that and answer for the master
static bool masterlinkonly() { return servermasterlink && servermasterlinktls; }
static bool linkopen = false, linksecure = false;
void (*serverlinkjson)(const char *data, int len) = NULL; // the relay's messages on the link

bool masterlinked() { return masterlink >= 0 && linkopen; }
bool masterlinksecure() { return masterlinked() && linksecure; } // wss://, so what the relay carries is encrypted the whole way
bool masterlinksend(const char *data, int len, bool binary) { return masterlinked() && http::wssend(masterlink, data, len, binary ? WS_BINARY : WS_TEXT); }

void disconnectmaster()
{
    if(masterlink >= 0)
    {
        http::wsclose(masterlink);
        masterlink = -1;
        if(!linkopen) linkfailed = totalmillis ? totalmillis : 1;
        if(linkopen)
        {
            linkopen = false;
            server::masterdisconnected();
            if(servertype >= 2 && masterconnected) conoutf(colourred, "Disconnected from master server");
        }
    }
    if(mastersock != ENET_SOCKET_NULL)
    {
        server::masterdisconnected();
        enet_socket_destroy(mastersock);
        mastersock = ENET_SOCKET_NULL;
        if(servertype >= 2 && masterconnected) conoutf(colourred, "Disconnected from master server");
    }

    masterout.setsize(0);
    masterin.setsize(0);
    masteroutpos = masterinpos = masterscanpos = 0;

    masteraddress.host = ENET_HOST_ANY;
    masteraddress.port = ENET_PORT_ANY;
    masterconnecting = masterconnected = 0;
}

VARF(0, servermasterport, 1, MASTER_PORT, INT_MAX-1, disconnectmaster());
SVARF(0, servermaster, "", disconnectmaster());

void processmasterinput();

static void masterlinkevent(httpwsevent &e, void *ctx)
{
    if(e.id != masterlink) return;
    switch(e.type)
    {
        case WSEV_OPEN:
            linkopen = true;
            masterconnecting = 0;
            masterconnected = totalmillis ? totalmillis : 1;
            if(servertype >= 2) conoutf(colourwhite, "Connected to master server over its Web API link");
            server::masterconnected();
            break;
        case WSEV_MESSAGE:
            if(e.len && e.data[0] == '{') { if(serverlinkjson) serverlinkjson(e.data, e.len); break; }
            masterin.put(e.data, e.len);
            if(e.len && e.data[e.len-1] != '\n') masterin.add('\n');
            processmasterinput();
            break;
        case WSEV_CLOSE:
        {
            bool wasopen = linkopen;
            masterlink = -1;
            linkopen = false;
            if(!wasopen)
            {
                linkfailed = totalmillis ? totalmillis : 1;
                masterconnecting = 0;
                if(masterlinkonly())
                {
                    if(servertype >= 2) conoutf(colourorange, "Master server link unavailable (%.*s), trying again in a minute; set servermasterlinktls 0 for a master without one", e.len, e.data ? e.data : "closed");
                }
                else
                {
                    if(servertype >= 2) conoutf(colourorange, "Master server link unavailable (%.*s), using the legacy protocol", e.len, e.data ? e.data : "closed");
                    connectmaster(true);
                }
            }
            else
            {
                server::masterdisconnected();
                if(servertype >= 2) conoutf(colourred, "Disconnected from master server");
                masterout.setsize(0);
                masterin.setsize(0);
                masteroutpos = masterinpos = masterscanpos = 0;
                masterconnecting = masterconnected = 0;
            }
            break;
        }
    }
}

ENetSocket connectmaster(bool reuse)
{
    if(reuse && mastersock != ENET_SOCKET_NULL) return mastersock;
    if(!servermaster[0]) return ENET_SOCKET_NULL;
    if(reuse && masterlink >= 0) return ENET_SOCKET_NULL;
    if(reuse && servermasterlink && (masterlinkonly() || !linkfailed || totalmillis - linkfailed >= servermasterlinkretry))
    {
        defformatstring(url, "%s://%s:%d" HTTP_API "/link", servermasterlinktls ? "wss" : "ws", servermaster, servermasterlinkport);
        masterlink = http::wsopen(url, masterlinkevent);
        linksecure = servermasterlinktls != 0;
        if(masterlink >= 0)
        {
            masterconnecting = totalmillis ? totalmillis : 1;
            if(servertype >= 2) conoutf(colourgrey, "Connecting to %s..", url);
            return ENET_SOCKET_NULL;
        }
        linkfailed = totalmillis ? totalmillis : 1;
        if(masterlinkonly())
        {
            if(servertype >= 2) conoutf(colourorange, "Could not open the master server link to %s", url);
            return ENET_SOCKET_NULL;
        }
    }
    if(masteraddress.host == ENET_HOST_ANY)
    {
        if(servertype >= 2) conoutf(colourgrey, "Looking up %s:[%d]..", servermaster, servermasterport);
        masteraddress.port = servermasterport;
        if(!resolverwait(servermaster, &masteraddress))
        {
            conoutf(colourred, "Failed resolving %s:[%d]", servermaster, servermasterport);
            return ENET_SOCKET_NULL;
        }
    }
    ENetSocket sock = enet_socket_create(ENET_SOCKET_TYPE_STREAM);
    if(sock == ENET_SOCKET_NULL)
    {
        conoutf(colourred, "Could not open master server socket");
        return ENET_SOCKET_NULL;
    }
    if(!SOCKETSETVALID(sock))
    {
        enet_socket_destroy(sock);
        conoutf(colourred, "Could not open master server socket, too many open sockets");
        return ENET_SOCKET_NULL;
    }
    if(!reuse || serveraddress.host == ENET_HOST_ANY || !enet_socket_bind(sock, &serveraddress))
    {
        enet_socket_set_option(sock, ENET_SOCKOPT_NONBLOCK, 1);
        if(!reuse)
        {
            if(!connectwithtimeout(sock, servermaster, masteraddress)) return sock;
        }
        else if(!enet_socket_connect(sock, &masteraddress))
        {
            masterconnecting = totalmillis ? totalmillis : 1;
            mastersock = sock;
            return sock;
        }
    }
    enet_socket_destroy(sock);
    conoutf(colourred, "Could not connect to master server");
    return ENET_SOCKET_NULL;
}

bool connectedmaster() { return mastersock != ENET_SOCKET_NULL || masterlink >= 0; }

bool requestmaster(const char *req)
{
    if(mastersock == ENET_SOCKET_NULL && masterlink < 0) return false;
    if(masterout.length() >= 4096) return false;
    masterout.put(req, strlen(req));
    return true;
}

bool requestmasterf(const char *fmt, ...)
{
    defvformatstring(req, fmt, fmt);
    return requestmaster(req);
}

void processmasterinput()
{
    if(masterinpos >= masterin.length()) return;

    // resume past what earlier calls already searched, so a long partial line isn't rescanned
    int scanpos = max(masterscanpos, masterinpos);
    char *input = &masterin[masterinpos], *end = (char *)memchr(&masterin[scanpos], '\n', masterin.length() - scanpos);
    while(end)
    {
        *end = '\0';

        const char *args = input;
        while(args < end && !iscubespace(*args)) args++;
        int cmdlen = args - input;
        while(args < end && iscubespace(*args)) args++;

        server::processmasterinput(input, cmdlen, args);

        end++;
        masterinpos = end - masterin.getbuf();
        input = end;
        end = (char *)memchr(input, '\n', masterin.length() - masterinpos);
    }

    masterscanpos = masterin.length();
    if(masterinpos >= masterin.length())
    {
        masterin.setsize(0);
        masterinpos = masterscanpos = 0;
    }
    else if(masterinpos > 0)
    {
        // keep only the partial line, so consumed input doesn't accumulate
        int remain = masterin.length() - masterinpos;
        memmove(masterin.getbuf(), masterin.getbuf() + masterinpos, remain);
        masterin.setsize(remain);
        masterscanpos -= masterinpos;
        masterinpos = 0;
    }
}

void flushmasteroutput()
{
    if(masterconnecting && totalmillis - masterconnecting >= servermastertimeout)
    {
        conoutf(colourred, "Could not connect to master server");
        disconnectmaster();
    }
    if(masterout.empty() || !masterconnected) return;
    if(masterlink >= 0)
    {
        if(linkopen) http::wssend(masterlink, masterout.getbuf(), masterout.length());
        masterout.setsize(0);
        masteroutpos = 0;
        return;
    }

    ENetBuffer buf;
    buf.data = &masterout[masteroutpos];
    buf.dataLength = masterout.length() - masteroutpos;
    int sent = enet_socket_send(mastersock, NULL, &buf, 1);
    if(sent >= 0)
    {
        masteroutpos += sent;
        if(masteroutpos >= masterout.length())
        {
            masterout.setsize(0);
            masteroutpos = 0;
        }
    }
    else disconnectmaster();
}

void flushmasterinput()
{
    if(masterin.length() >= masterin.capacity())
        masterin.reserve(4096);

    ENetBuffer buf;
    buf.data = masterin.getbuf() + masterin.length();
    buf.dataLength = masterin.capacity() - masterin.length();
    int recv = enet_socket_receive(mastersock, NULL, &buf, 1);
    if(recv > 0)
    {
        masterin.advance(recv);
        processmasterinput();
        if(masterin.length() - masterinpos > MASTERINPUTMAX)
        {
            conoutf(colourred, "Master server sent a line longer than %d bytes, disconnecting", MASTERINPUTMAX);
            disconnectmaster();
        }
    }
    else disconnectmaster();
}

static ENetAddress pongaddr;

void sendqueryreply(ucharbuf &p)
{
    ENetBuffer buf;
    buf.data = p.buf;
    buf.dataLength = p.length();
    enet_socket_send(pongsock, &pongaddr, &buf, 1);
}

#define MAXPINGDATA 32
#define QUERYLIMITSIZE 256

VAR(0, serverqueryrate, 0, 4, VAR_MAX); // info query replies per second to one address, 0 = no limit
VAR(0, serverqueryburst, 1, 16, VAR_MAX); // info query replies one address can use at once
VAR(0, serverquerytotal, 0, 500, VAR_MAX); // info query replies per second to all addresses, 0 = no limit
VAR(0, serverstatusinterval, 1000, 60000, VAR_MAX); // how often a server prints its status, whose averages are worked out over the same time

struct querylimiter
{
    struct entry
    {
        enet_uint32 host;
        int tokens, last;
    };

    entry entries[QUERYLIMITSIZE];
    int numentries, windowstart, windowcount, dropped, lastlog;

    querylimiter() : numentries(0), windowstart(0), windowcount(0), dropped(0), lastlog(0) {}

    bool allowaddress(enet_uint32 host)
    {
        if(!serverqueryrate) return true;
        int full = min(serverqueryburst, VAR_MAX/1000)*1000;
        entry *e = NULL, *oldest = NULL;
        loopi(numentries)
        {
            entry &t = entries[i];
            if(t.host == host) { e = &t; break; }
            if(!oldest || totalmillis - t.last > totalmillis - oldest->last) oldest = &t;
        }
        if(!e)
        {
            e = numentries < QUERYLIMITSIZE ? &entries[numentries++] : oldest;
            e->host = host;
            e->tokens = full;
        }
        else
        {
            int elapsed = totalmillis - e->last;
            if(elapsed < 0 || elapsed >= full/serverqueryrate) e->tokens = full;
            else e->tokens = min(e->tokens + elapsed*serverqueryrate, full);
        }
        e->last = totalmillis;
        if(e->tokens < 1000) return false;
        e->tokens -= 1000;
        return true;
    }

    bool allow(const ENetAddress &addr)
    {
        if(totalmillis - windowstart >= 1000 || totalmillis < windowstart)
        {
            windowstart = totalmillis;
            windowcount = 0;
        }
        if((serverquerytotal && windowcount >= serverquerytotal) || !allowaddress(addr.host))
        {
            dropped++;
            if(!lastlog || totalmillis - lastlog >= 60000)
            {
                conoutf(colouryellow, "Dropped %d server info queries over the rate limit", dropped);
                lastlog = totalmillis ? totalmillis : 1;
                dropped = 0;
            }
            return false;
        }
        windowcount++;
        return true;
    }
} querylimit;

void checkserversockets()        // reply all server info requests
{
    static ENetSocketSet readset, writeset;
    ENET_SOCKETSET_EMPTY(readset);
    ENET_SOCKETSET_EMPTY(writeset);
    ENetSocket maxsock = ENET_SOCKET_NULL;
#define ADDSOCKET(sock, write) \
    if(sock != ENET_SOCKET_NULL && SOCKETSETVALID(sock)) \
    { \
        maxsock = maxsock == ENET_SOCKET_NULL ? sock : max(maxsock, sock); \
        ENET_SOCKETSET_ADD(readset, sock); \
        if(write) ENET_SOCKETSET_ADD(writeset, sock); \
    }
    ADDSOCKET(pongsock, false);
    ADDSOCKET(mastersock, true);
    ADDSOCKET(lansock, false);
    if(maxsock == ENET_SOCKET_NULL || enet_socketset_select(maxsock, &readset, &writeset, 0) <= 0) return;

    if(serverhost)
    {
        ENetBuffer buf;
        uchar pong[MAXTRANS];
        loopi(2)
        {
            ENetSocket sock = i ? lansock : pongsock;
            if(sock == ENET_SOCKET_NULL || !ENET_SOCKETSET_CHECK(readset, sock)) continue;

            buf.data = pong;
            buf.dataLength = sizeof(pong);
            int len = enet_socket_receive(sock, &pongaddr, &buf, 1);
            if(len < 0 || len > MAXPINGDATA || !querylimit.allow(pongaddr)) continue;
            ucharbuf req(pong, len), p(pong, sizeof(pong));
            p.len += len;
            server::queryreply(req, p);
        }
    }

    if(mastersock != ENET_SOCKET_NULL)
    {
        if(!masterconnected)
        {
            if(ENET_SOCKETSET_CHECK(readset, mastersock) || ENET_SOCKETSET_CHECK(writeset, mastersock))
            {
                int error = 0;
                if(enet_socket_get_option(mastersock, ENET_SOCKOPT_ERROR, &error) < 0 || error) disconnectmaster();
                else
                {
                    masterconnecting = 0;
                    masterconnected = totalmillis ? totalmillis : 1;
                    server::masterconnected();
                }
            }
        }
        if(mastersock != ENET_SOCKET_NULL && ENET_SOCKETSET_CHECK(readset, mastersock)) flushmasterinput();
    }

}

volatile sig_atomic_t reloadsig = 0;

void serverslice(uint timeout)  // main server update, called from main loop in sp, or from below in dedicated server
{
    if(reloadsig)
    {
        reloadsig = 0;
        rehash(true);
    }

    http::runframe();
    server::serverupdate();

    flushmasteroutput();
    checkserversockets();
    flushscripterrors();

    if(!serverhost)
    {
        server::sendpackets();
        return;
    }

    if(servertype >= 2 && totalmillis-laststatus >= serverstatusinterval)  // display bandwidth stats, useful for server ops
    {
        laststatus = totalmillis;
        if(serverhost->totalSentData || serverhost->totalReceivedData || server::numclients())
            conoutf(colourwhite, "Status: %d clients, %.1f send, %.1f rec (K/sec)\n", server::numclients(), serverhost->totalSentData/(serverstatusinterval/1000.0f)/1024, serverhost->totalReceivedData/(serverstatusinterval/1000.0f)/1024);
        serverhost->totalSentData = serverhost->totalReceivedData = 0;
    }

    ENetEvent event;
    bool serviced = false;
    while(!serviced)
    {
        if(enet_host_check_events(serverhost, &event) <= 0)
        {
            if(enet_host_service(serverhost, &event, timeout) <= 0) break;
            serviced = true;
        }
        switch(event.type)
        {
            case ENET_EVENT_TYPE_CONNECT:
            {
                int cn = addclient(ST_TCPIP);
                clientdata &c = *clients[cn];
                c.peer = event.peer;
                c.peer->data = &c;
                if(enet_address_get_host_ip(&c.peer->address, c.hostip, sizeof(c.hostip)) >= 0)
                {
                    int reason = server::clientconnect(c.num, c.peer->address.host);
                    if(reason) disconnect_client(c.num, reason);
                }
                else disconnect_client(c.num, DISC_HOSTFAIL);
                break;
            }
            case ENET_EVENT_TYPE_RECEIVE:
            {
                clientdata *c = (clientdata *)event.peer->data;
                if(c) process(event.packet, c->num, event.channelID);
                if(event.packet->referenceCount==0) enet_packet_destroy(event.packet);
                break;
            }
            case ENET_EVENT_TYPE_DISCONNECT:
            {
                clientdata *c = (clientdata *)event.peer->data;
                if(!c) break;
                server::clientdisconnect(c->num);
                delclient(c->num);
                break;
            }
            default:
                break;
        }
    }
    if(server::sendpackets()) enet_host_flush(serverhost);
}

void flushserver(bool force)
{
    if(server::sendpackets(force) && serverhost) enet_host_flush(serverhost);
}

#ifndef STANDALONE
int clockrealbase = 0, clockvirtbase = 0;
void clockreset() { clockrealbase = getclockticks(); clockvirtbase = totalmillis; }
VARF(IDF_PERSIST, clockerror, 990000, 1000000, 1010000, clockreset());
VARF(IDF_PERSIST, clockfix, 0, 0, 1, clockreset());
#endif

Uint32 getclockticks()
{
#ifdef STANDALONE
    return enet_time_get();
#else
    return SDL_GetTicks();
#endif
}
ICOMMANDV(0, clockticks, getclockticks());

#ifndef STANDALONE
static int getclockraw()
{
    int millis = getclockticks() - clockrealbase;
    if(clockfix) millis = int(millis*(double(clockerror)/1000000));
    return millis + clockvirtbase;
}
#endif

Uint32 getclockmillis()
{
#ifdef STANDALONE
    return enet_time_get();
#else
    return max(getclockraw(), totalmillis);
#endif
}
ICOMMANDV(0, clockmillis, getclockmillis());

#ifndef STANDALONE
// hold a movie's fixed steps to real time, falling behind rather than rushing to catch up when a frame takes too long
static void limitmovie(int due, int step)
{
    // only a game on its own can run faster than real time, anyone else would see it as a speed hack
    if(!moviepace && !connected(false, false) && !multiplayer(false)) return;
    int delay = due - getclockraw();
    if(delay > 0) SDL_Delay(delay);
    else if(delay < -step) clockreset(); // carry on from the movie's time
}
#endif

#define FRAMESTEPMAX 200 // most game time a frame plays offline, or online after a stall
VAR(0, serverframestall, 200, 1000, 60000); // a frame of an online game longer than this is a stall, which is played as a much shorter one

int updatetimer(bool limit)
{
    currenttime = time(NULL);
    clocktime = mktime(gmtime(&currenttime));
    clockoffset = currenttime - clocktime;

    int millis = getclockmillis();
#ifndef STANDALONE
    if(limit && recorder::isrecording())
    {
        int step = recorder::step();
        limitmovie(totalmillis + step, step);
        millis = totalmillis + step; // movies take a fixed step each frame, however long it takes
    }
    else if(limit) limitfps(millis, totalmillis);
#endif
    elapsedtime = millis - totalmillis;

    if(paused) curtime = 0;
    else if(timescale != 100)
    {
        int scaledtime = elapsedtime * timescale + timeerr;
        curtime = scaledtime/100;
        timeerr = scaledtime%100;
    }
    else
    {
        curtime = elapsedtime + timeerr;
        timeerr = 0;
    }

#ifndef STANDALONE
    // a long frame plays as one capped step; online only a stall does, as replaying it would flood the server with everything that happened meanwhile
    if(limit && curtime > FRAMESTEPMAX && (curtime > serverframestall || (!connected(false, false) && !hasnonlocalclients()))) curtime = FRAMESTEPMAX;
#endif

    lastmillis += curtime;
    totalmillis = millis;

    static int lastsec = 0;
    if(totalmillis-lastsec >= 1000)
    {
        int cursecs = (totalmillis - lastsec) / 1000;
        totalsecs += cursecs;
        lastsec += cursecs * 1000;

        if(servercheck(maxruntime && !shutdownwait && int(totalsecs) >= maxruntime))
        {
            server::srvoutf(3, colouryellow, "Max run time reached (\fs\fc%s\fS), waiting for server to empty", timestr(maxruntime*1000, 4));
            shutdownwait = totalmillis;
        }
    }

    return elapsedtime;
}

#ifdef WIN32
#include "shellapi.h"

#define IDI_ICON1 1

static string apptip = "";
static HINSTANCE appinstance = NULL;
static ATOM wndclass = 0;
static HWND appwindow = NULL, conwindow = NULL;
static HICON appicon = NULL;
static HMENU appmenu = NULL;
static HANDLE outhandle = NULL;
static const int MAXLOGLINES = 200;
struct logline { int len; char buf[LOGSTRLEN]; };
static queue<logline, MAXLOGLINES> loglines;

static void cleanupsystemtray()
{
    NOTIFYICONDATA nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = appwindow;
    nid.uID = IDI_ICON1;
    Shell_NotifyIcon(NIM_DELETE, &nid);
}

static bool setupsystemtray(UINT uCallbackMessage)
{
    NOTIFYICONDATA nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = appwindow;
    nid.uID = IDI_ICON1;
    nid.uCallbackMessage = uCallbackMessage;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.hIcon = appicon;
    strcpy(nid.szTip, apptip);
    if(Shell_NotifyIcon(NIM_ADD, &nid) != TRUE)
        return false;
    atexit(cleanupsystemtray);
    return true;
}

#if 0
static bool modifysystemtray()
{
    NOTIFYICONDATA nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = appwindow;
    nid.uID = IDI_ICON1;
    nid.uFlags = NIF_TIP;
    strcpy(nid.szTip, apptip);
    return Shell_NotifyIcon(NIM_MODIFY, &nid) == TRUE;
}
#endif

static void cleanupwindow()
{
    if(!appinstance) return;
    if(appmenu)
    {
        DestroyMenu(appmenu);
        appmenu = NULL;
    }
    if(wndclass)
    {
        UnregisterClass(MAKEINTATOM(wndclass), appinstance);
        wndclass = 0;
    }
}

static BOOL WINAPI consolehandler(DWORD dwCtrlType)
{
    switch(dwCtrlType)
    {
        case CTRL_C_EVENT:
        case CTRL_BREAK_EVENT:
        case CTRL_CLOSE_EVENT:
            exit(EXIT_SUCCESS);
            return TRUE;
    }
    return FALSE;
}

static void writeline(logline &line)
{
    static uchar ubuf[512];
    size_t len = strlen(line.buf), carry = 0;
    while(carry < len)
    {
        size_t numu = encodeutf8(ubuf, sizeof(ubuf), &((uchar *)line.buf)[carry], len - carry, &carry);
        DWORD written = 0;
        WriteConsole(outhandle, ubuf, numu, &written, NULL);
    }
}

static void setupconsole()
{
    if(conwindow) return;
    if(!AllocConsole()) return;
    SetConsoleCtrlHandler(consolehandler, TRUE);
    conwindow = GetConsoleWindow();
    SetConsoleTitle(apptip);
    //SendMessage(conwindow, WM_SETICON, ICON_SMALL, (LPARAM)appicon);
    SendMessage(conwindow, WM_SETICON, ICON_BIG, (LPARAM)appicon);
    outhandle = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO coninfo;
    GetConsoleScreenBufferInfo(outhandle, &coninfo);
    coninfo.dwSize.Y = MAXLOGLINES;
    SetConsoleScreenBufferSize(outhandle, coninfo.dwSize);
    SetConsoleCP(CP_UTF8);
    SetConsoleOutputCP(CP_UTF8);
    loopv(loglines) writeline(loglines[i]);
}

enum
{
    MENU_OPENCONSOLE = 0,
    MENU_SHOWCONSOLE,
    MENU_HIDECONSOLE,
    MENU_EXIT
};

static LRESULT CALLBACK handlemessages(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    switch(uMsg)
    {
        case WM_APP:
            SetForegroundWindow(hWnd);
            switch(lParam)
            {
                //case WM_MOUSEMOVE:
                //  break;
                case WM_LBUTTONUP:
                case WM_RBUTTONUP:
                {
                    POINT pos;
                    GetCursorPos(&pos);
                    TrackPopupMenu(appmenu, TPM_CENTERALIGN|TPM_BOTTOMALIGN|TPM_RIGHTBUTTON, pos.x, pos.y, 0, hWnd, NULL);
                    PostMessage(hWnd, WM_NULL, 0, 0);
                    break;
                }
            }
            return 0;
        case WM_COMMAND:
            switch(LOWORD(wParam))
            {
                case MENU_OPENCONSOLE:
                    setupconsole();
                    if(conwindow) ModifyMenu(appmenu, 0, MF_BYPOSITION|MF_STRING, MENU_HIDECONSOLE, "Hide Console");
                    break;
                case MENU_SHOWCONSOLE:
                    ShowWindow(conwindow, SW_SHOWNORMAL);
                    ModifyMenu(appmenu, 0, MF_BYPOSITION|MF_STRING, MENU_HIDECONSOLE, "Hide Console");
                    break;
                case MENU_HIDECONSOLE:
                    ShowWindow(conwindow, SW_HIDE);
                    ModifyMenu(appmenu, 0, MF_BYPOSITION|MF_STRING, MENU_SHOWCONSOLE, "Show Console");
                    break;
                case MENU_EXIT:
                    PostMessage(hWnd, WM_CLOSE, 0, 0);
                    break;
            }
            return 0;
        case WM_CLOSE:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProc(hWnd, uMsg, wParam, lParam);
}

static void setupwindow(const char *title)
{
    copystring(apptip, title);
    //appinstance = GetModuleHandle(NULL);
    if(!appinstance) fatal("Failed getting application instance");
    appicon = LoadIcon(appinstance, MAKEINTRESOURCE(IDI_ICON1));//(HICON)LoadImage(appinstance, MAKEINTRESOURCE(IDI_ICON1), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE);
    if(!appicon) fatal("Failed loading icon");

    appmenu = CreatePopupMenu();
    if(!appmenu) fatal("Failed creating popup menu");
    AppendMenu(appmenu, MF_STRING, MENU_OPENCONSOLE, "Open Console");
    AppendMenu(appmenu, MF_SEPARATOR, 0, NULL);
    AppendMenu(appmenu, MF_STRING, MENU_EXIT, "Exit");
    //SetMenuDefaultItem(appmenu, 0, FALSE);

    WNDCLASS wc;
    memset(&wc, 0, sizeof(wc));
    wc.hCursor = NULL; //LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = appicon;
    wc.lpszMenuName = NULL;
    wc.lpszClassName = title;
    wc.style = 0;
    wc.hInstance = appinstance;
    wc.lpfnWndProc = handlemessages;
    wc.cbWndExtra = 0;
    wc.cbClsExtra = 0;
    wndclass = RegisterClass(&wc);
    if(!wndclass) fatal("Failed registering window class");

    appwindow = CreateWindow(MAKEINTATOM(wndclass), title, 0, CW_USEDEFAULT, CW_USEDEFAULT, 0, 0, HWND_MESSAGE, NULL, appinstance, NULL);
    if(!appwindow) fatal("Failed creating window");

    atexit(cleanupwindow);

    if(!setupsystemtray(WM_APP)) fatal("Failed adding to system tray");
    conoutf(colourwhite, "Version: %s", getverstr());
}

static char *parsecommandline(const char *src, vector<char *> &args)
{
    char *buf = new char[strlen(src) + 1], *dst = buf;
    for(;;)
    {
        while(isspace(*src)) src++;
        if(!*src) break;
        args.add(dst);
        for(bool quoted = false; *src && (quoted || !isspace(*src)); src++)
        {
            if(*src != '"') *dst++ = *src;
            else if(dst > buf && src[-1] == '\\') dst[-1] = '"';
            else quoted = !quoted;
        }
        *dst++ = '\0';
    }
    args.add(NULL);
    return buf;
}


int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR szCmdLine, int sw)
{
    vector<char *> args;
    char *buf = parsecommandline(GetCommandLine(), args);
    appinstance = hInst;
#ifdef STANDALONE
    int standalonemain(int argc, char **argv);
    int status = standalonemain(args.length()-1, args.getbuf());
    #define main standalonemain
#else
    SDL_SetMainReady();
    int status = SDL_main(args.length()-1, args.getbuf());
#endif
    delete[] buf;
    exit(status);
    return 0;
}

void logoutfv(const char *fmt, va_list args)
{
    if(appwindow)
    {
        logline &line = loglines.add();
        vformatstring(line.buf, fmt, args, sizeof(line.buf));
        if(logfile) writelog(logfile, line.buf);
        line.len = min(strlen(line.buf), sizeof(line.buf)-2);
        line.buf[line.len++] = '\n';
        line.buf[line.len] = '\0';
        if(outhandle) writeline(line);
    }
    else if(logfile) writelogv(logfile, fmt, args);
}

#else

void logoutfv(const char *fmt, va_list args)
{
    FILE *f = getlogfile();
    if(f) writelogv(f, fmt, args);
}

#endif

void serverloop()
{
#ifdef WIN32
    defformatstring(cap, "%s server", versionfname);
    setupwindow(cap);
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
#endif
    conoutf(colourgreen, "Dedicated server started, waiting for clients..");
    for(;;)
    {
        updatetimer(false);
        cdpi::runframe();
        master::check();
        serverslice(5);
        ircslice();
#ifdef WIN32
        MSG msg;
        while(PeekMessage(&msg, NULL, 0, 0, PM_REMOVE))
        {
            if(msg.message == WM_QUIT) exit(EXIT_SUCCESS);
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
#endif
    }
    exit(EXIT_SUCCESS);
}

void limitdupclients()
{
    if(!serverhost) return;
    int dupclients = server::dupclients();
    serverhost->duplicatePeers = dupclients ? dupclients : serverhost->peerCount;
}

// whether a game server at this address and port is the one this process runs: from the address it binds, or with none set,
// from one of this machine's, as no other process here can hold its port on any of them then
bool ownserveraddress(enet_uint32 host, int port)
{
    if(!serverhost || port != serverport) return false;
    if(serveraddress.host != ENET_HOST_ANY) return host == serveraddress.host;
    if((ENET_NET_TO_HOST_32(host)>>24) == 127) return true;
    ENetSocket sock = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
    if(sock == ENET_SOCKET_NULL) return false;
    ENetAddress address = { host, ENET_PORT_ANY };
    bool local = enet_socket_bind(sock, &address) >= 0;
    enet_socket_destroy(sock);
    return local;
}

int setupserversockets()
{
    if(!servertype || (serverhost && pongsock != ENET_SOCKET_NULL)) return servertype;

    ENetAddress address = { ENET_HOST_ANY, enet_uint16(serverport) };
    if(*serverip)
    {
        if(enet_address_set_host(&address, serverip) < 0)
        {
            setsvar("serverip", "");
            conoutf(colourred, "WARNING: server address not resolved");
        }
        else serveraddress.host = address.host;
    }

    if(!serverhost)
    {
        serverhost = enet_host_create(&address, server::reserveclients(), server::numchannels(), 0, serveruprate);
        if(!serverhost)
        {
#ifdef STANDALONE
            fatal("Could not create server socket on port %d", serverport);
#else
            conoutf(colourred, "Could not create server socket on port %d", serverport);
            setvar("servertype", 0);
#endif
            return servertype;
        }
        limitdupclients();
    }

    if(pongsock == ENET_SOCKET_NULL)
    {
        address.port = serverport+1;
        pongsock = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
        if(pongsock != ENET_SOCKET_NULL && enet_socket_bind(pongsock, &address) < 0)
        {
            enet_socket_destroy(pongsock);
            pongsock = ENET_SOCKET_NULL;
        }
        if(pongsock == ENET_SOCKET_NULL)
        {
#ifdef STANDALONE
            fatal("Could not create server info socket on port %d", serverport+1);
#else
            conoutf(colourred, "Could not create server info socket on port %d, publicity disabled", serverport+1);
            setvar("servertype", 1);
#endif
            return servertype;
        }
        enet_socket_set_option(pongsock, ENET_SOCKOPT_NONBLOCK, 1);
        if(serverlanport)
        {
            address.port = LAN_PORT;
            lansock = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
            if(lansock != ENET_SOCKET_NULL && (enet_socket_set_option(lansock, ENET_SOCKOPT_REUSEADDR, 1) < 0 || enet_socket_bind(lansock, &address) < 0))
            {
                enet_socket_destroy(lansock);
                lansock = ENET_SOCKET_NULL;
            }
            if(lansock == ENET_SOCKET_NULL) conoutf(colourred, "Could not create LAN server info socket");
            else enet_socket_set_option(lansock, ENET_SOCKOPT_NONBLOCK, 1);
        }
    }

    return servertype;
}

void changeservertype()
{
    if(!servertype)
    {
        kicknonlocalclients(DISC_PRIVATE);
        cleanupserversockets();
    }
    else setupserversockets();
}

bool setupserver()
{
    server::changemap(load && *load ? load : NULL);
    if(servertype)
    {
        master::setup();
        conoutf(colourwhite, "Loading server (%s:%d)..", *serverip ? serverip : "*", serverport);
        if(setupserversockets() && verbose) conoutf(colourwhite, "Game server started");
    }
    if(!cdpi::init()) return false;
    http::init();
#if !defined(STANDALONE) || !defined(WIN32)
    conoutf(colourwhite, "Version: %s", getverstr());
#endif

#ifndef STANDALONE
    if(servertype >= 3) serverloop();
#endif
    return true;
}

bool initgame()
{
    server::start();
    loopv(gameargs)
    {
#ifndef STANDALONE
        if(game::clientoption(gameargs[i])) continue;
#endif
        if(server::serveroption(gameargs[i])) continue;
        conoutf(colourred, "Unknown command-line option: %s", gameargs[i]);
    }
#ifdef STANDALONE
    rehash(false);
#endif
    return setupserver();
}

bool serveroption(char *opt)
{
    switch(opt[1])
    {
        case 'h': sethomedir(&opt[2]); logoutf("Home directory: %s", &opt[2]); return true;
        case 'o': logoutf("Sauerbraten maps are no longer supported, the -o switch no longer works"); return true; // Break Sauerbraten support with 1.9.9 and above
        case 'p': addpackagedir(&opt[2]); logoutf("Add package directory: %s", &opt[2]); return true;
        case 'g': setlogfile(&opt[2]); logoutf("Set log file: %s", opt[2] ? &opt[2] : "<stdout>"); return true;
        case 'v': setvar("verbose", atoi(opt+2)); return true;
        case 's':
        {
            switch(opt[2])
            {
                case 'u': setvar("serveruprate", atoi(opt+3)); return true;
                case 'i': setsvar("serverip", opt+3); return true;
                case 'm': setsvar("servermaster", opt+3); return true;
                case 'l': load = opt+3; return true;
                case 's': setvar("servertype", atoi(opt+3)); return true;
                case 'p': setvar("serverport", atoi(opt+3)); return true;
                case 'a': setvar("servermasterport", atoi(opt+3)); return true;
                case 'g': setvar("logtimelocal", atoi(opt+3)); return true;
                default: return false;
            }
        }
        case 'm':
        {
            switch(opt[2])
            {
                case 's': setvar("masterserver", atoi(opt+3)); return true;
                case 'i': setsvar("masterip", opt+3); return true;
                case 'p': setvar("masterport", atoi(opt+3)); return true;
                default: return false;
            }
            return false;
        }
        default: return false;
    }
    return false;
}

SVARR(startingdir, "");
SVARR(workingdir, "");
SVARR(datapackage, "");
SVARR(extrapackages, "");

void loadextras(const char *dirs)
{
    vector<char *> list;
    explodelist(dirs, list);
    loopv(list) if(list[i] && *list[i])
    {
        defformatstring(fname, "data/%s", list[i]);
        conoutf(colourwhite, "Adding extra content: %s (%s/%s)", list[i], workingdir, fname);
        addpackagedir(fname);
    }
    list.deletearrays();
    setsvar("extrapackages", dirs);
}

VAR(0, homedirappend, 0, 0, 1);
void setlocations(const char *bin)
{
    string cwd;
    cwd[0] = 0;
    // a program started for a link, as from a browser, starts wherever that was, so the binary's own folder is tried next
    if(!fileexists(findfile("config/version.cfg", "r"), "r"))
    {
        string exe = "";
#ifdef WIN32
        DWORD len = GetModuleFileNameA(NULL, exe, sizeof(exe));
        if(len >= sizeof(exe)) len = 0;
#elif defined(__linux__)
        ssize_t len = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
        if(len < 0) len = 0;
#else
        int len = 0;
#endif
        exe[len] = '\0';
        char *sep = strrchr(exe, PATHDIV);
        bool found = false;
        if(sep)
        {
            *sep = '\0';
            for(int i = 0; i < 4 && !found; i++)
            {
                if(i) concformatstring(exe, "%c..", PATHDIV);
                defformatstring(check, "%s%cconfig%cversion.cfg", exe, PATHDIV, PATHDIV);
                found = fileexists(check, "r");
            }
        }
        if(found && chdir(exe) < 0) found = false;
    }
    loopi(4)
    {
        if(!getcwd(cwd, sizeof(cwd))) fatal("Could not query current working directory");
        conoutf(colourwhite, "Checking working directory: %s", path(cwd));
        if(!i) setsvar("startingdir", cwd);
#ifdef __APPLE__
        if(fileexists(findfile("Resources/config/version.cfg", "r"), "r"))
        {
            if(chdir("Resources") < 0) fatal("Could not change directory to app bundle resources from: %s", cwd);
            break;
        }
#endif
        if(fileexists(findfile("config/version.cfg", "r"), "r")) break;
        if(chdir("..") < 0) fatal("Could not change to parent directory to find config files from: %s", cwd);
    }

    setsvar("workingdir", cwd);
    setverinfo(bin);
    if(!execfile("config/version.cfg", false, EXEC_VERSION|EXEC_BUILTIN)) fatal("Could not execute: %s/config/version.cfg", workingdir);

    // pseudo directories with game content
    const char *data = getenv(sup_var("DATADIR"));
    if(!data || !*data) data = "data";
    addpackagedir(data);
    setsvar("datapackage", data);
    if(!fileexists(findfile("maps/readme.txt", "r"), "r")) fatal("Could not find game content in: %s/%s", workingdir, data);

    const char *extras = getenv(sup_var("EXTRADIRS"));
    if(extras && *extras) loadextras(extras);
    else
    {
        char *extrafile = loadfile("extras.txt", NULL);
        if(extrafile)
        {
            if(*extrafile) loadextras(extrafile);
            delete[] extrafile;
        }
    }
    execfile("config/redirect.cfg", false); // before anything loads, so content naming a removed file finds its redirect

    string dir;
    dir[0] = 0;
    const char *hdir = getenv(sup_var("HOME"));
    if(hdir && *hdir) copystring(dir, hdir);
    else
    {
#ifdef WIN32
        string str;
        str[0] = 0;
        if(SHGetFolderPath(NULL, CSIDL_PERSONAL, NULL, SHGFP_TYPE_CURRENT, str) == S_OK)
            formatstring(dir, "%s\\My Games\\%s", str, versionname);
#elif defined(__APPLE__)
        const char *str = getenv("HOME");
        if(str && *str) formatstring(dir, "%s/Library/Application Support/%s", str, versionname);
#else
        const char *str = getenv("HOME");
        if(str && *str) formatstring(dir, "%s/.%s", str, versionuname);
#endif
        if(homedirappend && dir[0] && *versionbranch) appendhomedir(versionbranch);
    }
    if(!dir[0]) copystring(dir, "home"); // failsafe
    #if 0 // paths don't really need to be sanitized by what we can print in-game
    for(int n = 0, len = strlen(dir); n < len; n++)
    {
        if(iscubeprint(dir[n]) || iscubespace(dir[n])) continue;
        dir[n] = 0;
        break;
    }
    #endif
    sethomedir(dir);
    printhomedir();
}

ICOMMAND(0, printhomedir, "", (), printhomedir());

#ifndef STANDALONE
VAR(IDF_INIT, noconfigfile, 0, 0, 1);
VAR(IDF_INIT, firstrun, 0, 1, 1);

void writecfg(const char *name, int flags)
{
    stream *f = openutf8file(name, "w");
    if(!f) return;
    vector<ident *> ids;
    enumerate(idents, ident, id, if(id.flags&flags && !(id.flags&IDF_MAP)) ids.add(&id)); // what a map made is never saved
    ids.sortname();
    bool found = false;
    loopv(ids)
    {
        ident &id = *ids[i];
        switch(id.type)
        {
            case ID_VAR: if(*id.storage.i != id.def.i) { found = true; f->printf("%s %s\n", escapeid(id), intstr(&id)); } break;
            case ID_FVAR: if(*id.storage.f != id.def.f) { found = true; f->printf("%s %s\n", escapeid(id), floatstr(*id.storage.f)); } break;
            case ID_SVAR: if(strcmp(*id.storage.s, id.def.s)) { found = true; f->printf("%s %s\n", escapeid(id), escapestring(*id.storage.s)); } break;
        }
    }
    if(found) f->printf("\n");
    found = false;
    loopv(ids)
    {
        ident &id = *ids[i];
        switch(id.type)
        {
            case ID_ALIAS:
            {
                const char *str = id.getstr();
                found = true;
                if(validateblock(str)) f->printf("%s = [%s]\n", escapeid(id), str);
                else f->printf("%s = %s\n", escapeid(id), escapestring(str));
            }
            break;
        }
    }
    if(flags&IDF_PERSIST)
    {
        if(found) f->printf("\n");
        writebinds(f);
    }
    delete f;
}
ICOMMAND(0, writecfg, "i", (int *icfg), writecfg(*icfg ? "init.cfg" : "config.cfg", *icfg ? IDF_INIT : IDF_PERSIST));
#endif

// a server's secrets.cfg, such as its serverauthkey, goes first, so servinit.cfg can be shared without them and still change anything
void rehash(bool reload)
{
    if(reload)
    {
        rehashing = 1;
#ifndef STANDALONE
        if(!noconfigfile) writecfg("config.cfg", IDF_PERSIST);
        writehistory();
        client::writecfg();
        writeservercfg();
        engineready = false;
#endif
    }
    reloadserver();
    master::reload();
    resethtmlpages();
#ifdef STANDALONE
    execfile("secrets.cfg", false, EXEC_VERSION);
    execfile("servinit.cfg", false, EXEC_VERSION);
    master::loadfiles();
#else
    if(servertype >= 3)
    {
        execfile("secrets.cfg", false, EXEC_VERSION);
        execfile("servinit.cfg", false, EXEC_VERSION);
    }
    else execfile("localinit.cfg", false, EXEC_VERSION);
    master::loadfiles();
    initing = INIT_DEFAULTS;
    execfile("config/defaults.cfg");
    initing = INIT_LOAD;
    loadservercfg();
    if(!noconfigfile) execfile("config.cfg", false);
    triggereventcallbacks(CMD_EVENT_CONFIG); // for settings from older versions, while changing them still takes effect as everything loads
    execfile("history.cfg", false);
    client::rehash();
    execfile("autoexec.cfg", false);
    initing = NOT_INITING;
#endif
    conoutf(colourwhite, "Configuration %s", reload ? "reloaded" : "loaded");
    rehashing = 0;
#ifndef STANDALONE
    if(reload) engineready = true;
#endif
}
ICOMMAND(IDF_NOECHO, rehash, "i", (int *nosave), rehash(*nosave ? false : true));

#ifndef WIN32
#include <pwd.h>
#endif
void setverinfo(const char *bin)
{
    setvar("versioncrc", crcfile(bin));
    string branch;
    copystring(branch, versionbranch);
    char *branchfile = loadfile("branch.txt", NULL);
    if(branchfile && *branchfile) copystring(branch, branchfile);
    if(!branch[0] || !strcmp(branch, "none"))
    {
        const char *vbranch = getenv(sup_var("BRANCH"));
        if(vbranch && *vbranch) copystring(branch, vbranch);
        else if(branchfile && *branchfile) copystring(branch, branchfile);
        else copystring(branch, VERSION_BRANCH);
    }
    if(branchfile) delete[] branchfile;
    if(branch[0])
    {
        for(int n = 0, len = strlen(branch); n < len; n++)
        {
            if(iscubeprint(branch[n])) continue;
            branch[n] = 0;
            break;
        }
    }
    if(strcmp(branch, versionbranch)) setsvar("versionbranch", branch);
}

volatile bool fatalsig = false;
void fatalsignal(int signum)
{
    if(!fatalsig)
    {
        fatalsig = true;
        const char *str = "Fatal signal %d (Unknown Error)";
        switch(signum)
        {
            case SIGINT: str = "Exit signal %d (Interrupt)"; break;
            case SIGILL: str = "Fatal signal %d (Illegal Instruction)"; break;
            case SIGABRT: str = "Fatal signal %d (Aborted)"; break;
            case SIGFPE: str = "Fatal signal %d (Floating-point Exception)"; break;
            case SIGSEGV: str = "Fatal signal %d (Segmentation Violation)"; break;
            case SIGTERM: str = "Exit signal %d (Terminated)"; break;
#if !defined(WIN32) && !defined(__APPLE__)
            case SIGQUIT: str = "Exit signal %d (Quit)"; break;
            case SIGKILL: str = "Fatal signal %d (Killed)"; break;
            case SIGPIPE: str = "Fatal signal %d (Broken Pipe)"; break;
            case SIGALRM: str = "Fatal signal %d (Alarm)"; break;
#endif
            default: break;
        }
        fatal(str, signum);
    }
}

// a rehash frees and runs config, which can't happen inside a signal handler, so the next serverslice does it
void reloadsignal(int signum)
{
    reloadsig = 1;
}

void shutdownsignal(int signum)
{
#ifndef STANDALONE
    if(servertype < 3) fatalsignal(signum);
#endif
    server::srvoutf(3, colouryellow, "Shutdown signal received, waiting for server to empty");
    shutdownwait = totalmillis;
}

#ifdef STANDALONE
volatile int errors = 0;
void fatal(const char *s, ...)    // failure exit
{
    if(++errors <= 2) // print up to one extra recursive error
    {
        defvformatbigstring(msg, s, s);
        if(logfile) logoutf("%s", msg);
#ifndef WIN32
        fprintf(stderr, "Fatal error: %s\n", msg);
#endif
        if(errors <= 1) // avoid recursion
        {
            cleanupserver();
            enet_deinitialize();
#ifdef WIN32
            defformatstring(cap, "%s: Fatal error", versionfname);
            MessageBox(NULL, msg, cap, MB_OK|MB_SYSTEMMODAL);
#endif
        }
    }
    exit(EXIT_FAILURE);
}

int main(int argc, char **argv)
{
    currenttime = time(NULL); // initialise
    clocktime = mktime(gmtime(&currenttime));
    clockoffset = currenttime-clocktime;

    setlogfile(NULL);
    setlocations(argv[0]);

    char *initscript = NULL;
    for(int i = 1; i < argc; i++)
    {
        if(argv[i][0] == '-') switch(argv[i][1])
        {
            case 'x': initscript = &argv[i][2]; break;
            default: if(!serveroption(argv[i])) gameargs.add(argv[i]); break;
        }
        else gameargs.add(argv[i]);
    }

    if(enet_initialize() < 0) fatal("Unable to initialise network module");
    atexit(enet_deinitialize);

#if !defined(_DEBUG)
    signal(SIGINT, fatalsignal);
    signal(SIGILL, fatalsignal);
    signal(SIGABRT, fatalsignal);
    signal(SIGFPE, fatalsignal);
    signal(SIGSEGV, fatalsignal);
    signal(SIGTERM, shutdownsignal);
#if !defined(WIN32) && !defined(__APPLE__)
    signal(SIGHUP, reloadsignal);
    signal(SIGQUIT, fatalsignal);
    signal(SIGKILL, fatalsignal);
    signal(SIGPIPE, fatalsignal);
    signal(SIGALRM, fatalsignal);
    signal(SIGSTOP, fatalsignal);
#endif
#endif

    enet_time_set(0);
    bool shouldload = initgame();
    if(shouldload)
    {
        if(initscript)
        {
            scriptscope scope(SCRIPT_STARTUP);
            execute(initscript);
        }
        serverloop();
    }
    cleanupserver();
    return EXIT_SUCCESS;
}
#endif

ICOMMAND(0, fatal, "s", (char *s), fatal("%s", s));
