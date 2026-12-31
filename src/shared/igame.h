// the interface the engine uses to run the gameplay module
#ifndef STANDALONE
namespace entities
{
    extern int numattrs(int type, bool unused = true);
    extern bool isallowed(const extentity &e);
    extern bool isallowedmap(const extentity &e);
    extern bool isallowed(int n);
    extern bool startspawned(const extentity &e);
    extern bool getdynamic(const extentity &e, vec &pos, float *yaw = NULL, float *pitch = NULL);
    extern bool getdynamic(int n, vec &pos, float *yaw = NULL, float *pitch = NULL);
    extern int triggertime(extentity &e, bool delay = false);
    extern void editent(int i, bool local);
    extern void readent(stream *g, int mver, char *gid, int gver, int id);
    extern void writeent(stream *g, int id);
    extern void remapents(vector<int> &idxs);
    extern void initents(int mver, char *gid, int gver);
    extern float dropheight(extentity &e);
    extern void attrflags(extentity &e); // the entity flags its attributes ask for
    extern void flipattrs(extentity &e, int n, int axis); // turns it to face as its mirror image across the axis does
    extern void turnattrs(extentity &e, int n, int axis, int dir); // turns it a quarter turn about the axis, anticlockwise from above where it's upright
    extern void fixentity(int n, bool recurse = true, bool create = false, bool alter = false);
    extern bool cansee(int n);
    extern const char *entinfo(int type, attrvector &attr, bool full = false, bool icon = false);
    extern const char *entinfo(entity &e, bool full = false, bool icon = false);
    extern const char *entmdlname(int type, attrvector &attr);
    extern const char *findname(int type);
    extern const char *getenttex(int id);
    extern int findtype(char *type);
    extern void execlink(dynent *d, int index, bool local, int ignore = -1);
    extern bool maylink(int type, int ver = 0);
    extern bool canlink(int index, int node, bool msg = false);
    extern bool linkents(int index, int node, bool add = true, bool local = true, bool toggle = true);
    extern void unlinkent(int index, bool local = true);
    extern void prunelinks(int index, int oldtype);
    extern void restorelinks(const vector<int> &group, const undolink *links, int numlinks, bool local = true);
    extern extentity *newent();
    extern void deleteent(extentity *e);
    extern void clearents();
    extern vector<extentity *> &getents();
    extern int firstent(int type);
    extern int firstuse(int type);
    extern int lastent(int type);
    extern int lastuse(int type);
    extern bool checkparticle(extentity &e);
    extern void drawparticles();
    extern void allchanged(bool load = false);
    extern bool getcamera(vec &pos, float &yaw, float &pitch, float &fov);
}

struct jsonvalue;

namespace client
{
    extern int getcn(physent *d);
    extern int parseplayer(const char *arg);
    extern bool moveeditor(float x, float y, float climb = 0);
    extern int maxmsglen();
    extern void rehash();
    extern void writecfg();
    extern void gamedisconnect(int clean);
    extern void parsepacketclient(int chan, packetbuf &p);
    extern void gameconnect(bool _remote);
    extern bool allowedittoggle(bool edit);
    extern void edittoggled(bool edit);
    extern void toserver(int flags, const char *text, const char *target = NULL);
    extern void editvar(ident *id, bool local);
    extern const char *editselproblem(const selinfo &sel);
    extern bool edittrigger(const selinfo &sel, int op, int arg1 = 0, int arg2 = 0, int arg3 = 0, const VSlot *vs = NULL);
    extern bool editblend(const int *args);
    extern void editpaint(const uchar *buf, int inlen, int outlen);
    extern void editcubes(int op, const uchar *buf, int inlen, int outlen);
    extern void changemap(const char *name);
    extern int waiting(bool state = true);
    extern void connectattempt(const char *name, int port, const char *password, const ENetAddress &address);
    extern void connectfail();
    extern int state();
    extern int otherclients(bool self = false, bool nospec = false);
    extern int numplayers();
    extern bool serveropen(int listedmastermode);
    extern bool matchplaying();
    extern bool playingdemo();
    extern int servercompare(serverinfo *a, serverinfo *b);
    extern const char *serverprivname(const char *privilege); // a Privilege named as the Web API does, NULL when the game knows no such Privilege
    extern const char *serverplayername(const char *name, int cn, const char *team, const char *privilege, bool local, int colour, bool dup, bool bot = false);
    extern const char *serverplayerjson(jsonvalue *p);
    extern void serverlastmatch(char *dst, jsonvalue *m);
    extern bool servereventline(char *dst, jsonvalue *e);
    extern const char *feedaccount(); // the account the server browser signs in on a server's Event feed with, NULL for none
    extern bool signinanswer(const char *challenge, char *answer); // the Schnorr signature for the master's own sign-in, AUTH_SIGNINANSWER long
    extern const char *getname();
    extern bool sendcmd(int nargs, const char *cmd, const char *arg);
    extern void completeplayers(const char **nextcomplete, const char *start, int commandsize, const char *lastcomplete, bool reverse);
    extern void echomsg(int color, const char *s, ...);
}

namespace hud
{
    extern int statrate, hudsize, hudwidth, hudheight;
    extern char *progresstex, *progringtex;
    extern float cursorsize;
    extern const char *modeimage();

    extern float radarlimit(float dist = -1);
    extern float radardepth(const vec &o, float dist = -1);
    extern bool radarlimited(float dist);

    extern int hasinput(bool pass = false, bool cursor = false);
    extern bool textinput(const char *str, int len);
    extern bool keypress(int code, bool isdown);

    extern void startrender(int w, int h, bool wantvisor, bool noview = false);
    extern void visorrender(int w, int h, bool wantvisor, bool noview = false);
    extern void endrender(int w, int h, bool wantvisor, bool noview = false);

    extern bool getcolour(vec &colour);
    extern void update(int w, int h);
    extern bool needminimap();
    extern void drawquad(float x, float y, float w, float h, float tx1 = 0, float ty1 = 0, float tx2 = 1, float ty2 = 1, bool flipx = false, bool flipy = false);
    extern void drawcoord(float x, float y, float w, float h, float tx = 0, float ty = 0, float tw = 1, float th = 1, bool flipx = false, bool flipy = false);
    extern void drawtexture(float x, float y, float w, float h, bool flipx = false, bool flipy = false);
    extern void drawsized(float x, float y, float s, bool flipx = false, bool flipy = false);
    extern void drawblend(int x, int y, int w, int h, float v);
}

namespace physics
{
    extern int physsteps, physframetime;
    extern float floorz, slopez, wallz;
    extern bool laddercheck(physent *d);
    extern bool liquidcheck(physent *d, float val = -1.0f);
    extern float liquidmerge(physent *d, float from, float to);
    extern vec gravityvel(physent *d, const vec &center, float secs, float radius = 1.f, float height = 1.f, int matid = 0, float submerged = 0.f);
    extern bool isfloating(physent *d);
    extern float movevelocity(physent *d, bool floating = false);
    extern bool issolid(physent *d, physent *e = NULL, bool esc = true, bool impact = true, bool reverse = false);
    extern bool move(physent *d, vec &dir);
    extern void move(physent *d, int moveres = 10, bool local = true);
    extern bool entinmap(physent *d, bool avoidplayers);
    extern void updatephysstate(physent *d);
    extern bool droptofloor(vec &o, int type = ENT_CAMERA, float radius = 1, float height = 1);
    extern bool moveplayer(physent *d, int moveres, bool local, int millis);
    extern void interppos(physent *d);
    extern void updateragdoll(dynent *d, int index, int count, const vec &pos, const vec &oldpos, float radius, bool collided, vec &dpos, int millis);
    extern void updatematerial(physent *d, const vec &center, const vec &bottom, bool local = false);
    extern float shotreach(physent *d, physent *e = NULL); // how far out from its middle a shot, or this one, can hit something lying flat, 0 = only within its radius
    extern bool checkcollide(physent *d, const vec &dir, physent *o);
    extern bool checktracecollide(physent *d, const vec &from, const vec &to, float &dist, physent *o, float x1, float x2, float y1, float y2);
    extern void collided(physent *d, const vec &dir, physent *o, bool inside = false);
    extern void renderboundboxes(physent *d, const vec &rad, const vec &o);
    extern void drawenvlayers(bool skyplane, bool shadowpass = false);
}

namespace game
{
    extern vec *getplayersoundpos(physent *d);
    extern int getweapsound(int weap, int sound);
    extern int getweapcolor(int weap);
    extern void mapslots();
    extern void mapgamesounds();
    extern void start();
    extern bool clientoption(char *arg);
    extern void askmatch();
    extern void wornmodels(vector<char *> &names);
    extern void cleangl();
    extern void start();
    extern void updatemusic(int type = -1, bool force = false);
    extern void updateworld();
    extern bool startedplay(); // whether the player is in a running game, so frames matter more than loading
    extern void newmap(int size, const char *mname = "");
    extern void resetmap(bool empty);
    extern void savemap(bool force = false, const char *mname = "");
    extern void startmap(bool empty = false);
    extern bool allowmove(physent *d);

    extern dynent *iterdynents(int i, int level = 0);
    extern bool editormark(int i, vec &o, float &yaw, int &colour);
    extern dynent *focusedent(bool force = false);
    extern vec listenervel();
    extern bool broadcastview();
    extern int numdynents(int level = 0 );
    extern int touchtexkind(dynent *d, vec &rest);

    extern int hexpalette(int palette, int index);
    extern vec getpalette(int palette, int index);
    extern void fixpalette(int &palette, int &index, int gver);
    extern float darkness(int type);
    extern void adddynlights();
    extern bool spotlights();
    extern bool volumetrics();

    enum
    {
        ENT_POS_NONE = -1,

        ENT_POS_ORIGIN,
        ENT_POS_BOTTOM,
        ENT_POS_MIDDLE,
        ENT_POS_TOP,
        ENT_POS_DIR,

        // gameent only
        ENT_POS_MUZZLE,
        ENT_POS_TAG
    };

    extern void fxtrack(vec &pos, physent *owner, int mode, int tag = 0);
    extern void particletrack(particle *p, uint type, int &ts, bool step);
    extern void dynlighttrack(physent *owner, vec &o, vec &hud);
    extern bool mousemove(int dx, int dy, int x, int y, int w, int h);
    extern void recomputecamera();
    extern void adjustorientation(vec &pos);
    extern int gettimeremain();
    extern int gettimeelapsed(bool force = false);
    extern int gettimesync();
    extern int getprogresswait();
    extern const char *getprogresstitle(bool force = false);
    extern const char *gamestatename();
    extern const char *gametitle();
    extern const char *gametext();
    extern int numanims();
    extern const char *animname(int i);
    extern void findanims(const char *pattern, vector<int> &anims);
    extern void render();
    extern void rendertags();
    extern void renderpost();
    extern void renderavatar();
    extern bool renderplayerpreview(float scale = 1, const vec4 &mcolor = vec4(1, 1, 1, 1), const char *actions = NULL, float yaw = -1, float offsetyaw = 0, animinterpinfo *interp = NULL, playerlook *look = NULL);
    extern void prepareplayerpreview(const char *actions, playerlook *look = NULL);
    extern void endplayerpreview(animinterpinfo *interp, vector<vec> &tags, vec &origin, playerlook *look = NULL);
    extern bool thirdpersonview(bool viewonly = false, physent *d = NULL);
    extern vec thirdpos(const vec &pos, float yaw, float pitch, float dist = 1, float side = 0);
    extern vec camerapos(physent *d, bool hasfoc = false, bool hasyp = false, float yaw = 0, float pitch = 0);
}
#endif
struct httprequest;
namespace server
{
    extern bool updatecontrols;
    extern void start();
    extern void reload();
    extern void shutdown();
    extern void changemapvariant(int variant);
    extern void srvmsgf(int cn, int color, const char *s, ...);
    extern void srvmsggamelogf(int cn, int color, const char *s, ...);
    extern void srvoutf(int r, int color, const char *s, ...);
    extern void srvoutgamelogf(int r, int color, const char *s, ...);
    extern bool serveroption(char *arg);
    extern void *newinfo();
    extern void deleteinfo(void *ci);
    extern int numchannels();
    extern bool validenttype(int type);
    extern int spectatorslots();
    extern int maxslots();
    extern int reserveclients();
    extern int dupclients();
    extern int numclients(int exclude = -1, bool nospec = false, int actortype = -1);
    extern int numspectators(int exclude = -1);
    extern void clientdisconnect(int n, bool local = false, int reason = DISC_NONE);
    extern int clientconnect(int n, uint ip, bool local = false);
    extern void clientsteamticket(const char *id, bool result);
    extern bool allowbroadcast(int n);
    extern bool holdpacket(int n, ENetPacket *packet);
    extern int peerowner(int n);
    extern void recordpacket(int chan, void *data, int len);
    extern void parsepacket(int sender, int chan, packetbuf &p);
    extern bool sendpackets(bool force = false);
    extern void queryreply(ucharbuf &req, ucharbuf &p);
    extern void serverupdate();
    extern const char *gameid();
    extern int getver(int n = 0);
    extern const char *gamename(int mode, int muts, int compact = 0, int limit = 0, int type = 3);
    extern const char *getgamename(int compact = 0, int limit = 0, int type = 3);
    extern const char *pickmap(const char *suggest = NULL, int mode = -1, int muts = -1, bool notry = false);
    extern const char *choosemap(const char *suggest = NULL, int mode = -1, int muts = -1, int force = 0, bool notry = false);
    extern const char *getmapname();
    extern const char *getserverdesc();
    extern void changemap(const char *name = NULL, int mode = -1, int muts = -1, int clientnum = -3, int voter = -1, int variant = 0, int minutes = -1);
    extern bool canload(const char *type);
    extern bool rewritecommand(ident *id, tagval *args, int numargs);
    extern void processmasterinput(const char *cmd, int cmdlen, const char *args);
    extern void masterconnected();
    extern void masterdisconnected();
    extern void httpaccess(httprequest &req);
    enum { LOCALSESSION_MADE = 0, LOCALSESSION_REFUSED, LOCALSESSION_FULL, LOCALSESSION_FULLREPORT };
    extern int localsession(const char *signin, const char *name, const char *flags, char *token, char *priv, int &expires);
    extern void localunvouch(const char *signin);
    extern bool localtoken(const char *token, int &privilege, char *handle);
}
