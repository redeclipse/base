#ifndef MASTER_H
#define MASTER_H

// Master server internal header, shared by the units in src/master/

#define MASTER_LIMIT 4096
#define CLIENT_TIME (60*1000)
#define SERVER_TIME (35*60*1000)
#define AUTH_TIME (30*1000)
#define AUTHRATE_TIME (60*1000) // the window challenges and wrong answers are counted over
#define AUTHRATE_MAX 4096 // addresses counted at once, the oldest going first
#define STATUS_LIMIT 65536
#define LINK_MAXVALUES 65536 // values one JSON message on a link may hold, many times what a full server's status has
#define OUTPUT_LIMIT (1024*1024) // the most a peer may have queued to it before it is dropped
#define MASTER_VERIFIED 256 // handles a server is believed about
#define MASTER_VOUCHED 64 // Sessions a server made from the master's vouches, kept by hash so the relay passes them back to it
#define DISPLAY_HOURLY 3600 // seconds between an owner's display name changes
#define LISTPORT_MAX 65534 // the highest port a server may list on, as it is pinged on the next one
#define CONTROL_RESEND (60*1000) // a server clears the global controls each time it registers, so they go again, but no more often than this

#define SHIELD_NAMELEN 64
#define SHIELD_BODYLEN 16384
#define SHIELD_MODULATORS 64
#define SHIELD_DECOYS 64
#define MASTERFILE_SAVEDELAY 1000
#define SHIELD_DECOYLEN 120
#define CONTROL_MINDURATION 60 // seconds, as entries that expire are only looked for once a minute
#define CONTROL_MAXDURATION (3650*86400) // seconds, ten years
#define SHIELD_EVENTKEEP 2048 // Peer events kept for administrators to look back over
#define SHIELD_PEERS 16384 // addresses Master shield keeps Peer event buckets for
#define SHIELD_RECORDS 16384 // addresses Master shield keeps offences for
#define SHIELD_STEPS 800000 // how many instructions one modulator may run on one server before it is stopped and turned off

#define SIGNIN_PATH HTTP_API "/signin"
#define SIGNIN_DAY 86400

#define MAIL_MAXADDR 254

#define ADMIN_PATH SIGNIN_PATH "/admin"
#define ACCOUNT_PATH HTTP_API "/accounts"

namespace master
{
    enum { NOTICE_INFO = 0, NOTICE_WARNING, NOTICE_ERROR, NOTICE_LEVELS };
    enum { MFILE_USER = 0, MFILE_SERV, MFILE_CTRL, MFILE_SHIELD, MFILE_MAX };
    enum { SHIELD_NONE = 0, SHIELD_BAN, SHIELD_FLAG, SHIELD_BAD, SHIELD_REAP, SHIELD_SPENT, SHIELD_BLOCK, SHIELD_WATCH };
    // Peer events: what a peer did at the master that Master shield may weigh, saying what happened and never how bad it is
    #define PEERKINDS(k) \
        k(HTTPMISSING, "httpmissing") k(HTTPMETHOD, "httpmethod") k(HTTPDENIED, "httpdenied") k(TOKENFAIL, "tokenfail") \
        k(RELAYMISS, "relaymiss") k(RELAYREFUSED, "relayrefused") k(TCPHTTP, "tcphttp") k(TCPUNKNOWN, "tcpunknown") \
        k(CLAIMMISMATCH, "claimmismatch") k(PINGFAILED, "pingfailed") k(REGISTER, "register") k(OLDVERSION, "oldversion") \
        k(LINKREFUSED, "linkrefused") k(SIGNINFAIL, "signinfail") k(WEBSIGNINFAIL, "websigninfail") \
        k(REQUEST, "request") k(LINE, "line") k(DECOY, "decoy")
    #define PEERKIND(name, word) PEER_##name,
    enum { PEERKINDS(PEERKIND) PEER_MAX };
    #undef PEERKIND
    enum { PEERTARGET_NONE = 0, PEERTARGET_PUBLIC, PEERTARGET_SPECIAL, PEERTARGET_NAME, PEERTARGET_SELF, PEERTARGET_MAX }; // what a relay or claimed address names

    enum { TICKET_REGISTER = 0, TICKET_RESET, TICKET_EMAIL, TICKET_SERVER, TICKET_MAX };

    enum
    {
        STATUS_INC_MAP    = 1 << 0,
        STATUS_INC_VARS   = 1 << 1,
        STATUS_INC_CONFIG = 1 << 2,
        STATUS_INC_IPS    = 1 << 3,
        STATUS_INC_PUBLIC = STATUS_INC_MAP | STATUS_INC_VARS | STATUS_INC_CONFIG,
        STATUS_INC_ALL    = STATUS_INC_PUBLIC | STATUS_INC_IPS
    };

    struct authuser
    {
        char *name, *flags, *email, *desc, *owner, *steamid, *key, *discord, *display;
        char *addrs; // a server account's known addresses, "host:lastseen" with the latest first; NULL until they're kept for it
        void *pubkey;
        time_t displayed; // when its owner last changed its display name, not kept

        authuser() : name(NULL), flags(NULL), email(NULL), desc(NULL), owner(NULL), steamid(NULL), key(NULL), discord(NULL), display(NULL), addrs(NULL), pubkey(NULL), displayed(0) {}
    };

    struct authreq
    {
        enet_uint32 reqtime;
        uint id;
        void *answer;
        string name, key, hostname; // a rehash frees the accounts, so the answer finds its account again by these

        authreq() { reset(); }
        ~authreq() {}

        void reset()
        {
            reqtime = 0;
            id = 0;
            answer = NULL;
            name[0] = key[0] = hostname[0] = '\0';
        }
    };

    struct masterclient
    {
        ENetAddress address;
        ENetSocket socket;
        string name, desc, flags, authhandle, branch;
        string authkey; // the server account's key it signed in with, so one given a new key since loses its standing
        string lastmap; // the map it last reported, so only changes are logged
        int lastmode, lastmuts; // its mode and mutators as last reported, for Master shield
        vector<char *> lastnames; // its players' names, likewise
        vector<char *> lastflags; // what Master shield said of it since its state last changed, so a rehash doesn't say it again
        bool changed; // something Master shield looks at changed since its modulators last ran on it

        char input[4096];
        vector<char> output;
        int inputpos, outputpos, port, numpings, lastcontrol, version, link, webport, relay, bridge; // bridge: -1 when the server doesn't say
        bool linksecure, vouch; // vouch: it takes Sessions the master vouches for, from remembered sign-ins
        string fingerprint;
        char *status; // the last status it reported over the link, as public JSON
        char *fullstatus; // the full status it reported over the link, including extra/private groups for Master shield and privileged callers
        char *polled; // what its query reply last said, as JSON, while it reports no status
        uint lastshieldhash; // hash of fullstatus excluding clock-drift fields, so Master shield re-runs on any real change
        int connected; // unix time when this server registered on the master
        vector<int> mapchanges, authfails; // timestamps within the last hour, for Master shield
        uchar pollreq[8];
        int pollreqlen, pollmisses, polledends, polledstateends, polledstate, numplayers; // numplayers: from its status or poll, -1 when neither says
        int statusmax, statusmode, statusver, gamever, statusbuild[3]; // from its reported status or registration: room, master mode, protocol and version
        int statusslots, statusplaying, statusreserved, statusconnections; // the same: player slots (0 from servers too old to say), those playing, slots it keeps for pops, and how many more can connect (-1 unknown)
        vector<char *> queuehandles; // the Accounts on it, by its status, that the master signed in there
        enet_uint32 lastping, lastpong, lastactivity, lastpoll, lastcontrolsent;
        vector<authreq> authreqs;
        authreq serverauthreq;
        vector<char *> verified; // handles the master told it were real, the only ones whose names it believes
        vector<char *> vouched; // hashes of the Sessions it made from the master's vouches, which the relay always passes back to it
        bool isserver, isquick, ishttp, listserver, shouldping, shouldpurge, pollwaiting, outputfull, replaced; // outputfull: it passed OUTPUT_LIMIT, replaced: a newer server connection took its port; either is dropped
        bool own; // the game server this process runs itself, which holds the control lists already

        masterclient() : link(-1), status(NULL), fullstatus(NULL), polled(NULL) { reset(); }
        ~masterclient()
        {
            DELETEA(status);
            DELETEA(fullstatus);
            DELETEA(polled);
            loopv(authreqs) if(authreqs[i].answer) freechallenge(authreqs[i].answer);
            if(serverauthreq.answer) freechallenge(serverauthreq.answer);
            verified.deletearrays();
            vouched.deletearrays();
            queuehandles.deletearrays();
            lastnames.deletearrays();
            lastflags.deletearrays();
        }

        void reset()
        {
            name[0] = desc[0] = flags[0] = authhandle[0] = authkey[0] = branch[0] = lastmap[0] = '\0';
            lastmode = lastmuts = 0;
            lastnames.deletearrays();
            lastflags.deletearrays();
            changed = false;
            lastshieldhash = 0;
            connected = 0;
            mapchanges.shrink(0);
            authfails.shrink(0);
            DELETEA(fullstatus);
            lastcontrol = -1;
            inputpos = outputpos = numpings = version = webport = relay = 0;
            bridge = -1;
            linksecure = vouch = own = false;
            fingerprint[0] = '\0';
            lastping = lastpong = lastactivity = lastpoll = lastcontrolsent = 0;
            pollreqlen = pollmisses = polledends = polledstateends = polledstate = 0;
            numplayers = -1;
            statusmax = statusmode = statusver = gamever = 0;
            statusslots = statusplaying = statusreserved = 0;
            statusconnections = -1;
            statusbuild[0] = statusbuild[1] = statusbuild[2] = 0;
            queuehandles.deletearrays();
            vouched.deletearrays();
            isserver = isquick = ishttp = listserver = shouldping = shouldpurge = pollwaiting = outputfull = replaced = false;
            port = MASTER_PORT;
            output.shrink(0);
            authreqs.shrink(0);
            verified.deletearrays();
        }

        bool reports() { return link >= 0 && status; }

        // queried for what it is playing only when it doesn't report its status over the link
        bool shouldpoll() { return !reports(); }

        bool hasflag(char f)
        {
            if(f == 'b' && *flags) return true;
            return ::hasflag(flags, f);
        }

        int priority()
        {
            if(!isserver || !listserver) return -1;
            if(!*authhandle || !*flags) return 0;
            int ret = 1;
            for(const char *c = flags; *c; c++) switch(*c)
            {
                case 'm': ret = max(ret, 4); break;
                case 'u': ret = max(ret, 3); break;
                case 'b': ret = max(ret, 2); break;
                default: break;
            }
            return ret;
        }
    };

    // restored, it came from its .bak; blocked, neither would load, so it isn't saved
    struct masterfileguard
    {
        bool loaded, restored, blocked, warned;
        masterfileguard() : loaded(false), restored(false), blocked(false), warned(false) {}
    };

    struct knownaddr
    {
        string host;
        time_t seen;
    };

    struct shieldmodulator
    {
        int id; // for the website's routes, not kept, as the name can change
        string name, link; // link: the GitHub issue or security advisory it answers, if any
        char *body;
        uint *code; // its body compiled in the Sandbox, for one that runs on each Peer event it subscribes to
        int events; // the kinds of Peer event it subscribes to, one bit each; 0 for one that tests listed servers
        bool enabled;
        vector<int> bans; // when it banned, within the last hour

        shieldmodulator() : id(0), body(NULL), code(NULL), events(0), enabled(true) { name[0] = link[0] = '\0'; }
        ~shieldmodulator() { DELETEA(body); clearcode(); }
        void clearcode();
    };

    struct shieldstate
    {
        vector<shieldmodulator *> modulators, old; // old: those before a load, whose recent bans carry over to the same names
        vector<int> bans, blocks; // when any modulator banned or reaped, or blocked, within the last hour
        vector<char *> loaded; // the names after the last load, so a change can be told
        bool rescan;
        int passbans, lastlapse, lastid, legacylapse; // legacylapse: shieldbanlapse from a file saved before entries had their own expiry, -1 when none

        shieldstate() : rescan(false), passbans(0), lastlapse(0), lastid(0), legacylapse(-1) {}

        shieldmodulator *find(const char *name, shieldmodulator *other = NULL)
        {
            loopv(modulators) if(modulators[i] != other && !strcasecmp(modulators[i]->name, name)) return modulators[i];
            return NULL;
        }
        shieldmodulator *find(int id)
        {
            loopv(modulators) if(modulators[i]->id == id) return modulators[i];
            return NULL;
        }
    };

    struct signin
    {
        string id, hash, name, key, flags, label, firstaddr, lastaddr; // hash: of the token, which is never kept
        time_t created, lastused, expires;
        bool remember;
        int asked, askedat; // Sessions asked for in the minute from askedat, kept in memory only

        signin() : created(0), lastused(0), expires(0), remember(false), asked(0), askedat(0)
        {
            id[0] = hash[0] = name[0] = key[0] = flags[0] = label[0] = firstaddr[0] = lastaddr[0] = '\0';
        }
    };

    // the master's secrets, which only commands set so no script can read them back
    struct mastersecretstate
    {
        string smtppass, turnstile, discord;

        mastersecretstate() { smtppass[0] = turnstile[0] = discord[0] = '\0'; }
    };

    // something waiting on its owner: a registration, key reset or email change until its link is followed or runs out;
    // for a server account, its handle, the owner's handle, its level (or none for a new key for one that's there) and its description
    struct ticket
    {
        int kind;
        string handle, email, hash, cancelhash, addr, pubkey, owner, level, desc;
        time_t created, expires;

        ticket() : kind(TICKET_REGISTER), created(0), expires(0)
        {
            handle[0] = email[0] = hash[0] = cancelhash[0] = addr[0] = pubkey[0] = owner[0] = level[0] = desc[0] = '\0';
        }
    };

    // master.cpp
    extern int masterserver, masterport, mastermainver, mastergamever;
    extern char *masterip, *masterscriptclient;
    extern vector<masterclient *> masterclients;
    extern hashnameset<authuser> authusers, serverauthusers;
    extern mastersecretstate mastersecrets;

    extern void masteroutf(masterclient &c, const char *fmt, ...) PRINTFARGS(2, 3);
    extern const char *noticedate(time_t t);
    extern int parseduration(const char *s);
    extern const char *durationname(int secs);
    extern const char *accountlinks(authuser &u);
    extern const char *serverdetails(masterclient &c);
    extern bool validpubkey(const char *key);
    extern bool validsteamid(const char *s);
    extern void displayfromutf8(char *dst, const char *src);
    extern void descfromutf8(char *dst, const char *src, size_t maxlen = MAXSTRLEN-1);
    extern char userflag(const char *flags);
    extern char serverflag(const char *flags);
    extern bool newauth(const char *name, const char *flags, const char *pubkey, const char *email, const char *steamid = NULL, const char *discord = NULL, const char *display = NULL);
    extern bool newserverauth(const char *name, const char *flags, const char *pubkey, const char *desc = NULL, const char *owner = NULL, const char *addrs = NULL);
    extern void freeauth(authuser &u);
    extern void purgemasterclient(int n);
    extern void checkserverauth(const char *name = NULL);
    extern void readknownaddrs(const char *s, vector<knownaddr> &out);
    extern const char *knownlast(authuser &u);
    extern void noteserverstate(masterclient &c, const char *map, int mode, int muts, const vector<const char *> &names);
    extern masterclient *findlink(int id);
    extern bool reaped(masterclient &c);
    extern bool showserver(masterclient &c, uint host, int priv);

    // files.cpp
    extern char *mastershieldfile;
    extern void dirtymasterfile(int type);
    extern bool parsecontroladdr(const char *s, enet_uint32 &ip, enet_uint32 &mask);
    extern void controladdr(const ipinfo &c, string &addr);
    extern const char * const controlsources[];
    extern bool masterfileblocked(int type);
    extern void setmasterfilesloading(bool loading);
    extern stream *openmasterfile(const char *name, bool gz);
    extern int masterfileolder(stream *f, const char *name);
    extern int masterfilemissing(const char *name);
    extern bool loadguarded(const char *name, int (*load)(const char *, int), int arg, masterfileguard &g, const char *what);
    extern bool saveblocked(masterfileguard &g, const char *name);
    extern void commitmasterfile(const char *name, masterfileguard &g, bool dated);
    extern void savemasterfiles(bool now = false);

    // relay.cpp
    extern int masterhistorydays;
    extern uint listhash(const vector<char> &buf);
    extern void writestatusfiltered(jsonwriter &w, jsonvalue *st, int inc, bool hashmode = false);
    extern void routeservers(httprequest &req, httpresponse &res);
    extern void routehistory(httprequest &req, httpresponse &res);
    extern void routeglobalhistory(httprequest &req, httpresponse &res);
    extern void routejoin(httprequest &req, httpresponse &res);
    extern void loadhistory();
    extern void savehistory();
    extern bool knownhost(const char *host);
    extern void viewerevent(httpwsevent &e, void *ctx);
    extern masterclient *findrelay(httprequest &req);
    extern void relayresubscribe(masterclient &c);
    extern void relayroute(httprequest &req, httpresponse &res);
    extern void relayviewerevent(httpwsevent &e, void *ctx);
    extern bool relayjson(masterclient &c, const char *data, int len, const char *body = NULL, int bodylen = 0);
    extern void relayclosed(masterclient &c);
    extern void checkmasterlinks();

    // queue.cpp
    extern const char *serverchannelname(masterclient &s);
    extern void routequeue(httprequest &req, httpresponse &res);
    extern void loadqueue();
    extern void savequeue();
    extern void checkqueue();
    extern void queueviewerjoined(httpwsevent &e);
    extern void recheckqueueviewers();
    extern void queueviewermessage(httpwsevent &e);
    extern void queueviewerclosed(int id);
    extern void queuehandles(masterclient &c, jsonvalue *players);
    extern void broadcastnotice(int minpriv, const char *buf, int len);

    // shield.cpp
    extern int mastershieldlock, shielddryrun, shieldbantime, shieldbanmax, shieldbanlimit, shieldmodulatorlimit, shieldblocklimit, shieldbangrow, shieldbanjitter, shieldrecall;
    extern const char * const shieldsettings[];
    extern const int numshieldsettings;
    extern shieldstate shield;
    extern void noticeviewerjoined(httpwsevent &e);
    extern void postnotice(const char *kind, int level, const char *text);
    extern void noticef(const char *kind, int level, const char *fmt, ...) PRINTFARGS(3, 4);
    extern void foldnotice(const char *kind, int level, const char *key, const char *text);
    extern void foldnoticef(const char *kind, int level, const char *key, const char *fmt, ...) PRINTFARGS(4, 5);
    extern void checknotices();
    extern void checkshield();
    extern void noteauthfail(masterclient &c);
    extern void notereconnect(enet_uint32 host);
    extern void marksiblingschanged(enet_uint32 host, const char *handle);
    extern bool shieldname(char *dst, const char *name);
    extern bool shieldlink(const char *s);
    extern shieldmodulator *addshieldmodulator(const char *name, const char *link, bool enabled, const char *body, int events = 0);
    extern bool shieldfileline(vector<char *> &args, bool apply);
    extern void writeshield(stream *f);
    extern void shieldloading();
    extern bool shieldloaded();
    extern int shieldrun(const char *code, masterclient &c, char *out, int &duration, bool *fixed = NULL, int *bits = NULL);
    extern bool shieldhideips;
    extern int masteriplock;
    extern int shieldresult(const char *ret, char *text, int &duration, bool *fixed = NULL, int *bits = NULL);
    extern int shieldescalate(uint ip, int duration, bool fixed, int &offences, int bits = 32);
    extern void shieldoffence(uint ip, int bits = 32);
    extern void shieldrange(shieldmodulator &m, uint ip, int action, int bits, int duration, bool fixed, const char *text, const char *where);
    extern void shieldwatch(shieldmodulator &m, uint ip, int duration, const char *text, const char *where);
    extern void prunebans(vector<int> &bans, int now);
    extern void loadpeerrecord();
    extern void savepeerrecord();
    extern void checkpeers();
    extern void writepeers(vector<char> &buf, bool byoffences, int limit);
    extern bool forgetpeer(uint ip, uint mask);
    extern const char *shieldoffencesaid(int offences);
    extern const char *shieldactionname(int action);
    extern bool shieldparseevents(const char *words, int &mask);
    extern void shieldeventwords(int mask, char *buf);

    struct peerevent
    {
        int id, kind, port, status, target; // status: an HTTP status, 0 when none; target: PEERTARGET_*
        uint ip;
        int time;
        bool listed; // the address had a listed server then
        string what, path, name, detail; // what: the method, command or failure; path: what was asked for; name: an account or address tried

        peerevent(int kind, uint ip, int port = 0) : id(0), kind(kind), port(port), status(0), target(PEERTARGET_NONE), ip(ip), time(0), listed(false)
        {
            what[0] = path[0] = name[0] = detail[0] = '\0';
        }
        peerevent &setwhat(const char *s);
        peerevent &setpath(const char *s);
        peerevent &setname(const char *s);
        peerevent &setdetail(const char *fmt, ...) PRINTFARGS(2, 3);
    };
    extern const char * const peerkinds[PEER_MAX];
    extern const char * const peertargets[PEERTARGET_MAX];
    extern int peertarget(const char *addr, uint from);
    extern bool notepeer(peerevent &e);
    extern uint shieldpeerip();
    extern bool signedinfrom(const char *addr, int minpriv);
    extern bool signedinwithin(uint net, uint mask, int minpriv);
    extern bool barred(uint host);
    extern bool shieldownaddress(uint ip);
    extern void notepeerline(masterclient &c, const char *line);
    extern const char *adddecoy(const char *path, const char *detail);
    extern bool removedecoy(const char *path);
    extern void cleardecoys();
    extern void writedecoys(stream *f);
    extern void writedecoysjson(jsonwriter &w);
    extern bool replaypeerevents(const char *body, int mask, jsonwriter &w, int &tested, char *spent);
    extern void setuppeers();
    extern void writepeerevents(vector<char> &buf, int since, int kind, uint ip, int limit);

    // signin.cpp
    extern bool signindirty, signincheck;
    extern void hexbytes(char *dst, const uchar *src, int len);
    extern void hashtoken(char *dst, const char *token);
    extern bool signinready(httprequest &req, httpresponse &res);
    extern signin *findsignin(httprequest &req, bool &tried);
    extern bool signinrefused(httprequest &req, httpresponse &res, signin *s, bool tried);
    extern int requestpriv(httprequest &req);
    extern bool signinknown(const char *token);
    extern bool signinvouchedby(masterclient &c, const char *token);
    extern jsonvalue *signinbody(httprequest &req);
    extern const char *signinfield(httprequest &req, jsonvalue *v, const char *name);
    extern bool signinflag(httprequest &req, jsonvalue *v, const char *name, bool def = false);
    extern void signinfailed(uint ip);
    extern void savesignins();
    extern void checksignins();
    extern void signinvouched(masterclient &c, uint id, const char *token, const char *priv, bool local, int expires, const char *err);
    extern void signinlinkclosed(masterclient &c);
    extern void setupsignin();

    // mail.cpp
    extern bool validemail(const char *s);
    extern bool queuemaildef(const char *name, const char *to, const char *subject, const char *text, const tagval *args = NULL, int numargs = 0);
    extern void checkmail();
    extern void cleanupmail();

    // admin.cpp
    extern int accountpriv(const char *flags);
    extern bool removeauth(hashnameset<authuser> &users, const char *name);
    extern void setdisplay(authuser &u, const char *raw);
    extern void setupadmin();

    // accounts.cpp
    extern char *masteraccounturl;
    extern bool parsehandle(const char *s, char *out);
    extern void dropticket(ticket *t);
    extern void purgeaccountstate(const char *handle);
    extern ticket *serverticket(const char *handle);
    extern ticket *serverlink(const char *handle, const authuser &owner, const char *level, const char *desc, const char *by);
    extern void writependingserver(jsonwriter &w, ticket &t);
    extern vector<ticket *> &accounttickets();
    extern void dirtyaccounts();
    extern signin *ownersignin(httprequest &req, httpresponse &res, authuser *&u);
    extern void writeowner(jsonwriter &w, authuser &u);
    extern void fillname(masterclient &c, const char *handle, const char *shown);
    extern void fillnames(masterclient &c, jsonvalue *players);
    extern void checktickets();
    extern void cleanupaccounts();
    extern void setupowner();
    extern void setupaccounts();

    // link.cpp
    extern authuser *discordaccount(const char *id);
    extern void droplinks(const char *handle);
    extern void cleanuplinks();
    extern void setuplinks();
    extern void routediscordlookup(httprequest &req, httpresponse &res);
    extern void routesteamlookup(httprequest &req, httpresponse &res);
}

#endif
