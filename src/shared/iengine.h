// the interface the game uses to access the engine

extern int verbose, curtime, lastmillis, totalmillis, elapsedtime, timescale, paused;
extern float mousespeed;
extern uint totalsecs;
extern time_t clocktime, currenttime, clockoffset;
extern int servertype, serverport, serverlanport, servermasterport, servermasterlinkport, servermasterlinktls;
namespace master { extern int masterserver; }
extern char *servermaster, *serverip;
#ifdef STANDALONE
#define servercheck(x) (x)
#else
#define servercheck(x) (servertype >= 3 && (x))
#endif
extern ENetAddress masteraddress;
extern void fatal(const char *s, ...) PRINTFARGS(1, 2);
extern void conoutf(int color, const char *s, ...) PRINTFARGS(2, 3);
extern void eventf(int color, const char *s, ...) PRINTFARGS(2, 3);

extern FILE *logfile;
extern FILE *getlogfile();
extern void setlogfile(const char *fname);
extern void closelogfile();
extern void logoutfv(const char *fmt, va_list args);
extern void logoutf(const char *fmt, ...) PRINTFARGS(1, 2);

#ifdef __GNUC__
#define _dbg_ fprintf(stderr, "%s:%d:%s\n", __FILE__, __LINE__, __PRETTY_FUNCTION__);
#else
#define _dbg_ fprintf(stderr, "%s:%d\n", __FILE__, __LINE__);
#endif

struct namemap { const char *name; int id; };

extern void lightent(extentity &e, float height = 8);

enum { RAY_BB = 1, RAY_POLY = 3, RAY_ALPHAPOLY = 7, RAY_ENTS = 9, RAY_CLIPMAT = 16, RAY_SKIPFIRST = 32, RAY_EDITMAT = 64, RAY_PASS = 128 };

// what a shot is made of
enum { ELEMENT_NONE = 0, ELEMENT_FIRE, ELEMENT_ENERGY, ELEMENT_ACID, ELEMENT_MAX };

extern void grassblast(const vec &o, float radius, bool pull = false);
extern void grassscorch(const vec &o, float radius, int element);

#define MAXNAMELEN 32 // a player's name, and an account's display name

// Privileges, an account's or player's standing, shared by the game, its servers and the master
#define PRIV_ENUM(en, um) \
    en(um, None, NONE) en(um, Player, PLAYER) en(um, Supporter, SUPPORTER) en(um, Moderator, MODERATOR) \
    en(um, Administrator, ADMINISTRATOR) en(um, Developer, DEVELOPER) en(um, Founder, FOUNDER) en(um, Max, MAX)
ENUM_DLN(PRIV);
ENUM_VAR(PRIV_START, PRIV_PLAYER);
ENUM_VAR(PRIV_ELEVATED, PRIV_MODERATOR);
ENUM_VAR(PRIV_LAST, PRIV_FOUNDER);
ENUM_VAR(PRIV_TYPE, 0xFF);
ENUM_VAR(PRIV_LOCAL, 1<<8);

// what can light the tiles of a touch texture
#define TOUCHTEX_ENUM(en, um) \
    en(um, Alive, ALIVE, 1<<0) en(um, Dead, DEAD, 1<<1) en(um, Item, ITEM, 1<<2) en(um, Shot, SHOT, 1<<3) \
    en(um, All, ALL, um##_ALIVE|um##_DEAD|um##_ITEM|um##_SHOT)
ENUM_ALN(TOUCHTEX);

extern void touchtex(const vec &o, const vec &ray, float maxdist, int kind);

extern float raycube   (const vec &o, const vec &ray,           float radius = 0, int mode = RAY_CLIPMAT, int size = 0, vector<int> *t = NULL);
extern float rayent    (const vec &o, const vec &ray,           float radius,     int mode,               int size, int &orient, vector<int> &ents, vector<int> *filter);
extern float raycubepos(const vec &o, const vec &ray, vec &hit, float radius = 0, int mode = RAY_CLIPMAT, int size = 0);
extern float rayfloor  (const vec &o, vec &floor, int mode = 0, float radius = 0);
extern bool  raycubelos(const vec &o, const vec &dest, vec &hitpos);
extern bool  rayoccluded(const vec &o, const vec &dest);

struct Texture;
extern bool settexture(Texture *t = NULL);
extern bool settexture(const char *name, int tclamp = 0);

// world
extern bool emptymap(int scale, bool force = false, const char *mname = NULL, bool usecfg = true);
extern bool enlargemap(bool split = false, bool force = false);
extern int findentity(int type, int index, vector<int> &attr);
extern void mpeditent(int i, const vec &o, int type, attrvector &attr, bool local = true);
extern void changedmapmodels(int ent = -1); // what shadows hold of map models across frames, for one entity or all of them

// octa
extern int lookupmaterial(const vec &o);

static inline bool insideworld(const vec &o)
{
    extern int worldsize;
    return o.x>=0 && o.x<worldsize && o.y>=0 && o.y<worldsize && o.z>=0 && o.z<worldsize;
}

static inline bool insideworld(const ivec &o)
{
    extern int worldsize;
    return uint(o.x)<uint(worldsize) && uint(o.y)<uint(worldsize) && uint(o.z)<uint(worldsize);
}

// octaedit

enum { EDIT_FACE = 0, EDIT_TEX, EDIT_MAT, EDIT_FLIP, EDIT_COPY, EDIT_PASTE, EDIT_ROTATE, EDIT_REPLACE, EDIT_DELCUBE, EDIT_CALCLIGHT, EDIT_REMIP, EDIT_VSLOT, EDIT_UNDO, EDIT_REDO, EDIT_CUBES, EDIT_SHRINKMAP, EDIT_COMPACTVSLOTS, EDIT_FIXINSIDEFACES, EDIT_PRUNEBLENDMAP };

struct selinfo
{
    int corner;
    int cx, cxs, cy, cys;
    ivec o, s;
    int grid, orient;
    selinfo() : corner(0), cx(0), cxs(0), cy(0), cys(0), o(0, 0, 0), s(0, 0, 0), grid(8), orient(0) {}
    int size() const    { return s.x*s.y*s.z; }
    int us(int d) const { return s[d]*grid; }
    bool operator==(const selinfo &sel) const { return o==sel.o && s==sel.s && grid==sel.grid && orient==sel.orient; }
    bool validate()
    {
        extern int worldsize;
        if(grid <= 0 || grid >= worldsize) return false;
        if(o.x >= worldsize || o.y >= worldsize || o.z >= worldsize) return false;
        if(o.x < 0) { s.x -= (grid - 1 - o.x)/grid; o.x = 0; }
        if(o.y < 0) { s.y -= (grid - 1 - o.y)/grid; o.y = 0; }
        if(o.z < 0) { s.z -= (grid - 1 - o.z)/grid; o.z = 0; }
        s.x = clamp(s.x, 0, (worldsize - o.x)/grid);
        s.y = clamp(s.y, 0, (worldsize - o.y)/grid);
        s.z = clamp(s.z, 0, (worldsize - o.z)/grid);
        return s.x > 0 && s.y > 0 && s.z > 0;
    }
};
extern selinfo sel;
extern bool havesel;
struct editinfo;
extern bool editmode;

extern int shouldpacktex(int index);
extern bool packeditinfo(editinfo *e, int &inlen, uchar *&outbuf, int &outlen);
extern bool unpackeditinfo(editinfo *&e, const uchar *inbuf, int inlen, int outlen);
extern void freeeditinfo(editinfo *&e);
extern void rendereditcursor();
extern void boxs(int orient, vec o, const vec &s, float size);
extern void boxs(int orient, vec o, const vec &s);
extern void boxs3D(const vec &o, vec s, int g);
extern void boxsgrid(int orient, vec o, vec s, int g);
extern void renderboundboxes();
extern void pruneundos(int maxremain = 0);
extern bool packundo(int op, int &inlen, uchar *&outbuf, int &outlen);
extern bool unpackundo(const uchar *inbuf, int inlen, int outlen);
extern bool noedit(bool view = false, bool msg = true);
extern void toggleedit(bool force = true);
extern int mpeditface(int dir, int mode, selinfo &sel, bool local);
extern void mpedittex(int tex, int allfaces, selinfo &sel, bool local);
extern bool mpedittex(int tex, int allfaces, selinfo &sel, ucharbuf &buf);
extern void mpeditmat(int matid, int filter, int style, selinfo &sel, bool local);
extern bool mpflip(selinfo &sel, bool local);
extern void mpeditblend(const int *args);
extern void deferallchanged(bool defer);
extern bool unpackblendpaint(const uchar *inbuf, int inlen, int outlen);
extern void mpcopy(editinfo *&e, selinfo &sel, bool local);
extern void mppaste(editinfo *&e, selinfo &sel, bool local);
extern bool mprotate(int cw, selinfo &sel, bool local);
extern void mpreplacetex(int oldtex, int newtex, bool insel, selinfo &sel, bool local);
extern bool mpreplacetex(int oldtex, int newtex, bool insel, selinfo &sel, ucharbuf &buf);
extern void mpdelcube(selinfo &sel, bool local);
extern void mpremip(bool local);
extern void mpshrinkmap(bool local);
extern void mpcompactvslots(int cull, int from, int to, bool local);
extern void mpfixinsidefaces(int tex, bool local);
extern bool mpfixinsidefaces(int tex, ucharbuf &buf);
extern void mppruneblendmap(bool local);
extern bool mpeditvslot(int delta, int allfaces, selinfo &sel, ucharbuf &buf);
extern void mpcalclight(bool local);
extern void filltexlist();
extern void edittex(int i, bool save = true, bool edit = true);

// console
extern int changedkeys;

extern void processtextinput(const char *str, int len);
extern void processkey(int code, bool isdown);
extern void resetcomplete();
extern void complete(char *str, bool reverse);
extern const char *searchbind(const char *action, int type, int modifiers = 0);
extern void searchbindlist(const char *action, int type, int modifiers, int limit, const char *s1, const char *s2, const char *sep1, const char *sep2, vector<char> &names, bool force = true);

extern bool capslocked();
extern bool numlocked();

struct bindlist
{
    vector<char> names;
    int lastsearch;

    bindlist() : lastsearch(-1) {}

    const char *search(const char *action, int type = 0, int modifiers = 0, const char *s1 = "\f{", const char *s2 = "}", const char *sep1 = " ", const char *sep2 = " ", int limit = 5)
    {
        if(names.empty() || lastsearch != changedkeys)
        {
            names.shrink(0);
            searchbindlist(action, type, modifiers, limit, s1, s2, sep1, sep2, names);
            lastsearch = changedkeys;
        }
        return names.getbuf();
    }
};

// texture

struct VSlot;

extern void packvslot(vector<uchar> &buf, int index);
extern void packvslot(vector<uchar> &buf, const VSlot *vs);

// renderlights

enum { L_NOSHADOW = 1<<0, L_NODYNSHADOW = 1<<1, L_VOLUMETRIC = 1<<2, L_NOSPEC = 1<<3, L_SMALPHA = 1<<4, L_DYNWORLDCHECK = 1<<5, L_COLOURONLY = 1<<6, L_ALL = L_NOSHADOW|L_NODYNSHADOW|L_VOLUMETRIC|L_NOSPEC|L_SMALPHA|L_DYNWORLDCHECK|L_COLOURONLY };

// dynlight
enum
{
    DL_SHRINK = 1<<8,
    DL_EXPAND = 1<<9,
    DL_FLASH  = 1<<10
};

extern void adddynlight(const vec &o, float radius, const vec &color, int fade = 0, int peak = 0, int flags = 0, float initradius = 0, const vec &initcolor = vec(0, 0, 0), physent *owner = NULL, const vec &dir = vec(0, 0, 0), int spot = 0);
extern void removetrackeddynlights(physent *owner = NULL);

// rendergl
extern vec worldpos, camdir, camright, camup;
extern void gettextres(int &w, int &h);

extern vec calcavatarpos(const vec &pos, float fov);
extern vec calcmodelpreviewpos(const vec &radius, float &yaw);

extern int minimapsize, minimapstale;
extern vec minimapcenter, minimapradius, minimapscale;
extern void bindminimap();

extern matrix4 hudmatrix;
extern void setcamprojmatrix(bool init = true, bool flush = false);
extern void resethudmatrix();
extern void pushhudmatrix();
extern void flushhudmatrix(bool flushparams = true);
extern void pophudmatrix(bool flush = true, bool flushparams = true);
extern void pushhudscale(float sx, float sy = 0);
extern void pushhudtranslate(float tx, float ty, float sx = 0, float sy = 0);
extern void resethudshader();

// renderparticles
enum
{
    PT_PART = 0,
    PT_TAPE,
    PT_TRAIL,
    PT_TEXT,
    PT_EXPLOSION,
    PT_LIGHTNING,
    PT_FLARE,
    PT_PORTAL,
    PT_ICON,
    PT_LINE,
    PT_TRIANGLE,
    PT_ELLIPSE,
    PT_CONE,
    PT_TYPE     = 0xFF,

    PT_MOD      = 1<<8,
    PT_RND4     = 1<<9,     // uses random image quarters
    PT_LERP     = 1<<10,    // use very sparingly - order of blending issues
    PT_BRIGHT   = 1<<11,
    PT_SOFT     = 1<<12,    // use soft quad rendering when available
    PT_HFLIP    = 1<<13,    // uses random horizontal flipping
    PT_VFLIP    = 1<<14,    // uses random vertical flipping
    PT_ROT      = 1<<15,    // uses random rotation
    PT_CULL     = 1<<16,
    PT_FEW      = 1<<17,    // allocate smaller number of particles
    PT_ONTOP    = 1<<18,    // render on top of everything else, remove depth testing
    PT_NOTEX    = 1<<19,
    PT_SHADER   = 1<<20,
    PT_NOLAYER  = 1<<21,
    PT_RND16    = 1<<22,    // uses random image sixteenths
    PT_MATERIAL = 1<<23,    // can only exist in same material
    PT_WIND     = 1<<24,    // particles affected by the wind
    PT_HAZE     = 1<<25,    // creates haze effect
    PT_ENVMAP   = 1<<26,    // has envmap
    PT_FLIP     = PT_HFLIP | PT_VFLIP | PT_ROT
};

#define PART_ENUM(en, um) \
    en(um, Portal, PORTAL) en(um, Portal Env, PORTAL_ENV) en(um, Icon, ICON) en(um, Icon Ontop, ICON_ONTOP) \
    en(um, Line, LINE) en(um, Line Ontop, LINE_ONTOP) en(um, Triangle, TRIANGLE) en(um, Triangle Ontop, TRIANGLE_ONTOP) \
    en(um, Ellipse, ELLIPSE) en(um, Ellipse Ontop, ELLIPSE_ONTOP) en(um, Cone, CONE) en(um, Cone Ontop, CONE_ONTOP) \
    en(um, Fireball Lerp, FIREBALL_LERP) en(um, Plasma Lerp, PLASMA_LERP) \
    en(um, Flare Lerp, FLARE_LERP) en(um, Muzzle Flare Lerp, MUZZLE_FLARE_LERP) \
    en(um, Smoke Lerp Soft, SMOKE_LERP_SOFT) en(um, Smoke Lerp, SMOKE_LERP) \
    en(um, Smoke Soft, SMOKE_SOFT) en(um, Smoke, SMOKE) \
    en(um, Hint Soft, HINT_SOFT) en(um, Hint, HINT) \
    en(um, Hint Bold Soft, HINT_BOLD_SOFT) en(um, Hint Bold, HINT_BOLD) \
    en(um, Hint Vert Soft, HINT_VERT_SOFT) en(um, Vert Bold, VERT_BOLD) \
    en(um, Hint Horz Soft, HINT_HORZ_SOFT) en(um, Horz Bold, HORZ_BOLD) \
    en(um, Blood, BLOOD) \
    en(um, Entity, ENTITY) en(um, Entity Ontop, ENTITY_ONTOP) \
    en(um, Spark, SPARK) \
    en(um, Fireball Soft, FIREBALL_SOFT) en(um, Fireball, FIREBALL) \
    en(um, Plasma Soft, PLASMA_SOFT) en(um, Plasma, PLASMA) \
    en(um, Electric Soft, ELECTRIC_SOFT) en(um, Electric, ELECTRIC) \
    en(um, Eleczap Soft, ELECZAP_SOFT) en(um, Eleczap, ELECZAP) \
    en(um, Flame, FLAME) \
    en(um, Flare, FLARE) en(um, Clean Flare, CLEAN_FLARE) en(um, Noisy Flare, NOISY_FLARE) en(um, Muzzle Flare, MUZZLE_FLARE) \
    en(um, Lightning Flare, LIGHTNING_FLARE) en(um, Lightzap Flare, LIGHTZAP_FLARE) \
    en(um, Muzzle Flash, MUZZLE_FLASH) en(um, Snow, SNOW) \
    en(um, Haze, HAZE) en(um, Haze Flame, FLAME_HAZE) en(um, Haze Tape, TAPE_HAZE) \
    en(um, Rain, RAIN) \
    en(um, Bubble Soft, BUBBLE_SOFT) en(um, Bubble, BUBBLE) \
    en(um, Splash Soft, SPLASH_SOFT) en(um, Splash, SPLASH) \
    en(um, Bubble Haze, BUBBLE_HAZE) en(um, Bubble Material, BUBBLE_MATERIAL) \
    en(um, Ring Soft, RING_SOFT) en(um, Ring, RING) \
    en(um, Tracer, TRACER) \
    en(um, Text, TEXT) en(um, Text Ontop, TEXT_ONTOP) \
    en(um, Explosion, EXPLOSION) en(um, Shockwave, SHOCKWAVE) en(um, Shockball, SHOCKBALL) en(um, Glimmery, GLIMMERY) \
    en(um, Lightning, LIGHTNING) en(um, Lightzap, LIGHTZAP) \
    en(um, Lens Flare, LENS_FLARE) \
    en(um, Max, MAX)
ENUM_DLN(PART);
ENUM_VAR(PART_LAST, PART_TEXT - 1);

// how a tracer looks unless it sets its own: how much of its width is the core, how much of its glow fades out towards the edge,
// how even its width is drawn from end to end, from 0 in true perspective to 1 as wide on screen all along, and how bright the
// glow is next to the core
#define PART_TRACER_CORE        0.35f
#define PART_TRACER_SOFT        1.0f
#define PART_TRACER_EVEN        0.0f
#define PART_TRACER_GLOW        1.0f
#define PART_TRACER_MINSIZE     1.0f // smallest half width in pixels, so those far away don't flicker, and no setting, so nobody sees shots better than another

// how a haze particle bends what lies behind it unless it sets its own: how strongly, how large its ripple is and how fast
// the ripple drifts, as a fraction of the haze texture a second; each can be set up to its limit
#define PART_HAZE_REFRACT       3.0f
#define PART_HAZE_REFRACT_MAX   10.0f
#define PART_HAZE_SCALE         1.0f
#define PART_HAZE_SCALE_MAX     4.0f
#define PART_HAZE_SCROLLX       0.0f
#define PART_HAZE_SCROLLY       -0.5f
#define PART_HAZE_SCROLL_MAX    2.0f

struct particle
{
    vec o, d, m, prev;
    int collide, fade, gravity, millis, inmaterial;
    bvec4 haze; // the bend of a haze particle or the shape of a tracer, packed as a vertex attribute
    bvec color, hintcolor, envcolor;
    uchar flags;
    windprobe wind;
    float size, sizechange, blend, hintblend, envblend;
    bool enviro, precollide;
    union
    {
        const char *text;
        float val;
        struct
        {
            uchar color2[3];
            uchar progress;
        };
    };
    physent *owner;
};

extern void setparticlehaze(float refract = PART_HAZE_REFRACT, float scale = PART_HAZE_SCALE, float scrollx = PART_HAZE_SCROLLX, float scrolly = PART_HAZE_SCROLLY);
extern void setparticletracer(float core = PART_TRACER_CORE, float soft = PART_TRACER_SOFT, float even = PART_TRACER_EVEN, float glow = PART_TRACER_GLOW, int corecolor = 0xFFFFFF);
extern void removetrackedparticles(physent *pl = NULL);
extern int particletext, maxparticledistance, flarelights;

extern particle *newparticle(const vec &o, const vec &d, int fade, int type, int color = colourwhite, float size = 2, float blend = 1, int hintcolor = 0, float hintblend = 0, float gravity = 0, int collide = 0, float val = 0, physent *pl = NULL, float sizechange = 0, int envcolor = 0xFFFFFF, float envblend = 0.5f);
extern void create(int type, int color, int fade, const vec &p, float size = 2, float blend = 1, int hintcolor = 0, float hintblend = 0, float gravity = 0, int collide = 0, physent *pl = NULL, float sizechange = 0, int envcolor = 0xFFFFFF, float envblend = 0.5f);
extern void regularcreate(int type, int color, int fade, const vec &p, float size = 2, float blend = 1, int hintcolor = 0, float hintblend = 0, float gravity = 0, int collide = 0, physent *pl = NULL, int delay = 0, float sizechange = 0, int envcolor = 0xFFFFFF, float envblend = 0.5f);
extern void splash(int type, int color, float radius, int num, int fade, const vec &p, float size = 2, float blend = 1, int hintcolor = 0, float hintblend = 0, float gravity = 0, int collide = 0, float vel = 1, float sizechange = 0, int envcolor = 0xFFFFFF, float envblend = 0.5f);
extern void regularsplash(int type, int color, float radius, int num, int fade, const vec &p, float size = 2, float blend = 1, int hintcolor = 0, float hintblend = 0, float gravity = 0, int collide = 0, float vel = 1, int delay = 0, float sizechange = 0, int envcolor = 0xFFFFFF, float envblend = 0.5f);
extern void createshape(int type, float radius, int color, int dir, int num, int fade, const vec &p, float size = 2, float blend = 1, int hintcolor = 0, float hintblend = 0, float gravity = 0, int collide = 0, float vel = 1, float sizechange = 0, int envcolor = 0xFFFFFF, float envblend = 0.5f);
extern void regularshape(int type, float radius, int color, int dir, int num, int fade, const vec &p, float size = 2, float blend = 1, int hintcolor = 0, float hintblend = 0, float gravity = 0, int collide = 0, float vel = 1, float sizechange = 0, int envcolor = 0xFFFFFF, float envblend = 0.5f);
extern void regularflame(int type, const vec &p, float radius, float height, int color, int density = 3, int fade = 500, float size = 2, float blend = 1, int hintcolor = 0, float hintblend = 0, float gravity = -1, int collide = 0, float vel = 1, int envcolor = 0xFFFFFF, float envblend = 0.5f);
extern void lensflare(const vec &o, const vec &color, bool sun, int sparkle, float scale = 1);

// stain
#define STAIN_ENUM(en, um) \
    en(um, Smoke, SMOKE) en(um, Scorch, SCORCH) en(um, Short Scorch, SCORCH_SHORT) \
    en(um, Blood, BLOOD) en(um, Bullet, BULLET) en(um, Energy, ENERGY) \
    en(um, Splash, SPLASH) en(um, Envmap Splash, ENVSPLASH) en(um, Envmap Splash Glow, ENVSPLASH_GLOW) \
    en(um, Splat, SPLAT) en(um, Envmap Splat, ENVSPLAT) en(um, Envmap Splat Glow, ENVSPLAT_GLOW) \
    en(um, Stain, STAIN)  en(um, Maximum, MAX)
ENUM_DLN(STAIN);

extern void addstain(int type, const vec &center, const vec &surface, float radius, const bvec &color = bvec(0xFF, 0xFF, 0xFF), int info = 0, const bvec4 &envcolor = bvec4(0xFF, 0xFF, 0xFF, 0x80));

static inline void addstain(int type, const vec &center, const vec &surface, float radius, const bvec &color = bvec(0xFF, 0xFF, 0xFF), int info = 0, const bvec &envcolor = bvec(0xFF, 0xFF, 0xFF), float envblend = 0.5f)
{
    addstain(type, center, surface, radius, color, info, bvec4(envcolor, uchar(envblend * 255)));
}

static inline void addstain(int type, const vec &center, const vec &surface, float radius, int color, int info = 0, int envcolor = 0xFFFFFF, float envblend = 0.5f)
{
    addstain(type, center, surface, radius, bvec::fromcolor(color), info, bvec4::fromcolor(envcolor, envblend));
}

// worldio
extern const char *striptempname(const char *name);
extern char *findmapcrc(char *name);
extern void setnames(const char *fname, int crc = 0);
extern bool load_world(const char *mname, int crc = 0, int variant = MPV_DEFAULT, stream *snapmap = NULL, const char *snapcfg = NULL, const char *snaptxt = NULL);
extern void savemapsnapshot(stream *map, stream *cfg);
extern void save_world(const char *mname, bool nodata = false, bool forcesave = false);
extern char *mapctitle(const char *s);
extern int mapccrc(const char *s);
extern char *mapcauthor(const char *s);
extern char *mapcdesc(const char *s);

// physics
extern bool ellipsecollide(physent *d, const vec &dir, const vec &o, const vec &center, float yaw, float xr, float yr, float hi, float lo);
extern bool collide(physent *d, const vec &dir = vec(0, 0, 0), float cutoff = 0, bool playercol = true, bool insideplayercol = false, float guard = 0, bool npcol = true);
extern bool plcollide(physent *d, const vec &dir = vec(0, 0, 0), bool insideplayercol = false, float guard = 0);
extern bool plcollide(physent *d, const vec &dir, physent *o, float guard = 0);
extern float pltracecollide(physent *d, const vec &o, const vec &ray, float maxdist, float guard = 0);
extern float tracecollide(physent *d, const vec &o, const vec &ray, float maxdist, int mode = RAY_CLIPMAT|RAY_ALPHAPOLY, bool playercol = true, float guard = 0);
extern bool intersect(physent *d, const vec &from, const vec &to, float &dist, float guard);
extern bool overlapsbox(const vec &d, float h1, float r1, const vec &v, float h2, float r2);
extern const vector<physent *> &checkdynentcache(int x, int y);
extern void updatedynentcache(physent *d);
extern void cleardynentcache();

template<class T> static inline bool overlapsbb(const T &bbmin1, const T &bbmax1, const T &bbmin2, const T &bbmax2)
{
    if (bbmax1.x < bbmin2.x || bbmin1.x > bbmax2.x) return false;
    if (bbmax1.y < bbmin2.y || bbmin1.y > bbmax2.y) return false;
    if (bbmax1.z < bbmin2.z || bbmin1.z > bbmax2.z) return false;
    return true;
}

// rendermodel
extern void rendermodel(const char *mdl, modelstate &state, dynent *d = NULL);
extern bool loosepose(const char *loose, const char *worn, const matrix4x3 &tag, float size, bool mirror, bool noflip, vec &o, float &yaw, float &pitch, float &roll);
extern int intersectmodel(const char *mdl, modelstate &state, const vec &o, const vec &ray, float &dist, int mode = 0, dynent *d = NULL);
extern void abovemodel(vec &o, const char *mdl);
extern void interpolateorientation(dynent *d, float &interpyaw, float &interppitch);
extern void setbbfrommodel(dynent *d, const char *mdl, float size = 1);
extern const char *mapmodelname(int i);
extern model *loadmodel(const char *name, int i = -1, bool msg = false, model *parent = NULL);
extern int modelready(const char *name, bool msg = false); // 1 if it's loaded, 0 having asked for it, -1 if it can't be, which msg says once
extern bool modelarriving(const char *name); // it's still fading in

// the order textures and sounds load in while nothing waits for them, later ones first; what's on screen is ordered by its size there too
enum
{
    REQUEST_MAP = 0, // the rest of the map's
    REQUEST_PROP,    // pickups, projectiles and the mode's props
    REQUEST_PLAYER,  // everyone else in the match
    REQUEST_OWN,     // the player's own body and weapons
    REQUEST_SOUND,   // all of them, after the images a loading screen waits for
    REQUEST_HUD,
    REQUEST_SEEN,
    REQUEST_BODY = REQUEST_SEEN + 16, // models that move, such as players and what they hold
    REQUEST_ICON = REQUEST_BODY + 16, // images that show nothing until they're there
    REQUEST_HEARD,   // sounds that should be playing
    REQUEST_NEEDED   // a load is waiting for it
};
extern void requestmodel(const char *name, int priority);
extern void finishscene();
extern bool requesttexture(Texture *t, int priority);
extern bool resetrequests();
extern int modelanimlength(const char *name, int anim, dynent *d = NULL, int basetime = 0);
extern void forgetwornshaders();
extern void resetmapmodels(int n = 0);

// ragdoll
extern float ragdollpushmax;
extern bool validragdoll(dynent *d, int millis);
extern void moveragdoll(dynent *d);
extern void preloadrigid(const char *mdl);
extern bool rigidragdoll(dynent *d, const char *mdl, const modelstate &state);
extern void cleanragdoll(dynent *d);
extern bool ragdollmoving(dynent *d);
extern void giveragdoll(dynent *from, dynent *to);
extern void warpragdoll(dynent *d, const vec &vel, const vec &offset = vec(0, 0, 0));
extern bool touchragdoll(dynent *d, const vec &from, const vec &to, float radius, vec &pos);
extern void pushragdoll(dynent *d, const vec &pos, const vec &vel);
extern void blastragdoll(dynent *d, const vec &pos, float radius, float push);
extern float ragdolldist(dynent *d, const vec &pos);
extern vec ragdollspeed(dynent *d, const vec &pos);

// server
#define MAXCLIENTS 256  // in a multiplayer game, can be arbitrarily changed
#define MAXTRANS 5000   // max amount of data to swallow in 1 go
#define MAXSDESCLEN 80  // max length of server description field

enum { DISC_NONE = 0, DISC_EOP, DISC_CN, DISC_KICK, DISC_MSGERR, DISC_IPBAN, DISC_PRIVATE, DISC_PASSWORD, DISC_AI, DISC_MAXCLIENTS, DISC_INCOMPATIBLE, DISC_TIMEOUT, DISC_OVERFLOW, DISC_SHUTDOWN, DISC_HOSTFAIL, DISC_AUTH, DISC_NUM };

extern void *getinfo(int i);
extern const char *gethostip(int i);
extern void sendf(int cn, int chan, const char *format, ...);
extern void sendfile(int cn, int chan, stream *file, const char *format = "", ...);
extern void sendpacket(int cn, int chan, ENetPacket *packet, int exclude = -1);
enum { TRANSFER_MAP = 0, TRANSFER_DEMO, TRANSFER_MAX }; // each kind of file a client is sent is counted on its own
extern void sendtransfer(int cn, int chan, ENetPacket *packet, int kind);
extern int clienttransfers(int cn, int kind);
extern void flushserver(bool force);
extern int getservermtu();
extern int getnumclients();
extern int freeconnections();
extern uint getclientip(int n);
extern int getclientrtt(int n);
extern bool filterword(char *src, const char *list);
extern bool filterstring(char *dst, const char *src, bool newline, bool colour, bool whitespace, bool wsstrip, bool namechars, size_t len); // namechars drops the characters names may not hold
template<size_t N> static inline bool filterstring(char (&dst)[N], const char *src, bool newline = true, bool colour = true, bool whitespace = true, bool wsstrip = false, bool namechars = false) { return filterstring(dst, src, newline, colour, whitespace, wsstrip, namechars, N-1); }
extern void disconnect_client(int n, int reason);
#define PACKBLOCK_MAXSIZE (1<<20) // the most cells a packed block may have
#define PACKBLOCK_MAXGRID (1<<12) // the largest grid size a packed block may have
#define PACKEDIT_MAXLEN (1<<20)   // the most bytes a packed edit may unpack to
#define PACKEDIT_CUBELEN 26       // the bytes of one packed cube without children
#define BM_SCALE 1 // a blendmap sample covers 1<<BM_SCALE world units on a side
#define BLENDEDIT_ARGS 15 // ints in a blendmap edit, see blend.cpp: the edit, then a box from and to with its grid size, or a move
enum { BLENDEDIT_CLEARSEL = 0, BLENDEDIT_INVERTSEL, BLENDEDIT_INVERT, BLENDEDIT_CLEAR, BLENDEDIT_MOVE };
#define PACKEDIT_ENTRANGE (1<<17) // the farthest from the origin on any axis an entity in an undo record may lie, twice the largest world
struct undoenthdr // an entity in a packed undo record, followed by its attributes after the last of them, then the links of them all
{
    ushort i;
    entbase e;
    uchar numattrs;
};
struct undolink { ushort from, to, pos; }; // a link to or from an entity in an undo record, and its place among those of the entity it's from
extern bool checkundoent(int idx, const entbase &e, int numattrs);
extern bool checkpackededit(const uchar *data, int len, bool undo);
enum { PACKEDIT_PAINT = 0, PACKEDIT_COPY, PACKEDIT_UNDO }; // what a packed edit holds: blend paint, a copied block, or an undo record
extern int uncompressedit(const uchar *inbuf, int inlen, int outlen, int kind);
extern const char *serveraddressip();
extern void kicknonlocalclients(int reason);
extern bool hasnonlocalclients();
extern bool haslocalclients();
extern void limitdupclients();
extern void sendqueryreply(ucharbuf &p);
extern bool resolverwait(const char *name, ENetAddress *address);
extern int connectwithtimeout(ENetSocket sock, const char *hostname, const ENetAddress &address);
extern bool connectedmaster();
extern bool masterlinked();
extern bool masterlinksecure();
extern bool masterlinksend(const char *data, int len, bool binary = false);
extern void (*serverlinkjson)(const char *data, int len);
extern ENetSocket connectmaster(bool reuse = true);
extern void disconnectmaster();
extern void writemastersignin(stream *f); // the client's remembered sign-in on the master, for auth.cfg
extern void masteraccountchanged();
extern bool requestmaster(const char *req);
extern bool requestmasterf(const char *fmt, ...) PRINTFARGS(1, 2);
extern void flushmasteroutput();
extern void flushmasterinput();

extern void setverinfo(const char *bin);
extern void setlocations(const char *bin);

// client
struct serverinfo
{
    enum
    {
        MAXPINGS = 3,
        WAITING = INT_MAX
    };
    enum { UNRESOLVED = 0, RESOLVING, RESOLVED };
    enum { MANUAL = 0, MASTER, LAN }; // where it came from, master ones are kept only while the master lists them

    string name, map, sdesc, authhandle, flags, branch, fingerprint, maptitle, mapauthor, lastmatch, url, motd, channel; // the map's title and author when its status gives them, who won the last match there, and what the operator wrote about it; channel: the Matchmaking queue's, devel or release, that it takes pops for
    uint mapcrc; // the map's crc when the server can send its preview
    int numplayers, lastping, lastinfo, nextping, ping, resolved, port, priority, source, statusends, stateends, webport, relay, lastended;
    bool listed, inlist, purge, hasstatus, polled; // inlist: the last Server list has it, whatever added it; hasstatus: what it's playing comes from the Server list, and queries only ask for a ping; polled: the list has the master's own query of it, so it is only a start
    int pings[MAXPINGS];
    vector<int> attr;
    vector<char *> players, handles;
    vector<int> cns; // each player's cn when a Reported status gives them, negated while they spectate
    ENetAddress address;

    serverinfo(uint ip, int port, int priority = 0, int source = MANUAL)
     : mapcrc(0), numplayers(0), resolved(ip==ENET_HOST_ANY ? UNRESOLVED : RESOLVED), port(port), priority(priority), source(source), statusends(-1), stateends(0), webport(0), relay(0), lastended(0), listed(true), inlist(false), purge(false), hasstatus(false), polled(false)
    {
        name[0] = map[0] = sdesc[0] = authhandle[0] = flags[0] = branch[0] = fingerprint[0] = maptitle[0] = mapauthor[0] = lastmatch[0] = url[0] = motd[0] = channel[0] = '\0';
        address.host = ip;
        address.port = port+1;
        clearpings();
    }
    ~serverinfo() { cleanup(); }

    void clearpings()
    {
        ping = WAITING;
        loopk(MAXPINGS) pings[k] = WAITING;
        nextping = 0;
        lastping = lastinfo = -1;
    }

    void cleanup()
    {
        clearpings();
        attr.setsize(0);
        players.deletearrays();
        handles.deletearrays();
        cns.setsize(0);
        numplayers = 0;
        maptitle[0] = mapauthor[0] = lastmatch[0] = url[0] = motd[0] = '\0';
        mapcrc = 0;
        lastended = 0;
    }

    void reset()
    {
        lastping = lastinfo = -1;
    }

    void checkdecay(int decay)
    {
        if(lastping >= 0 && totalmillis - lastping >= decay)
        {
            if(hasstatus || polled)
            {
                ping = WAITING;
                loopk(MAXPINGS) pings[k] = WAITING;
                nextping = 0;
                lastping = -1;
            }
            else cleanup();
        }
        if(lastping < 0) lastping = totalmillis ? totalmillis : 1;
    }

    void calcping()
    {
        int numpings = 0, totalpings = 0;
        loopk(MAXPINGS) if(pings[k] != WAITING) { totalpings += pings[k]; numpings++; }
        ping = numpings ? totalpings/numpings : WAITING;
    }

    void addping(int rtt, int millis)
    {
        if(millis >= lastping) lastping = -1;
        pings[nextping] = rtt;
        nextping = (nextping+1)%MAXPINGS;
        calcping();
    }
};

extern vector<serverinfo *> servers;
extern bool sortedservers;

extern void sendclientpacket(ENetPacket *packet, int chan);
extern void flushclient();
extern void disconnect(bool onlyclean = false, bool async = false);
extern const ENetAddress *connectedpeer();
extern bool multiplayer(bool msg = true);
extern void neterr(const char *s);
extern void gets2c();

// crypto
#define AUTH_SIGNINLABEL "Master Sign-in "
#define AUTH_GAMELABEL "Game Auth "
#define AUTH_SERVERLABEL "Server Auth "
#define AUTH_LEGACYVER 297
#define AUTH_HASHANSWER 65
#define AUTH_SIGNINANSWER 113

extern void genprivkey(const char *seed, vector<char> &privstr, vector<char> &pubstr);
extern bool calcpubkey(const char *privstr, vector<char> &pubstr);
extern bool hashstring(const char *str, char *result, int maxlen);
extern bool answerchallenge(const char *privstr, const char *challenge, vector<char> &answerstr);
extern void *parsepubkey(const char *pubstr);
extern void freepubkey(void *pubkey);
extern void *genchallenge(void *pubkey, const void *seed, int seedlen, vector<char> &challengestr);
extern void freechallenge(void *answer);
extern bool checkchallenge(const char *answerstr, void *correct);
extern void challengeanswer(void *correct, vector<char> &answerstr);
extern bool signmaster(const char *privstr, const char *name, const char *challenge, char *out, const uchar *randseed = NULL, int randlen = 0);
extern bool checkmastersignin(void *pubkey, const char *name, const char *challenge, const char *answer);
extern bool answergamechallenge(const char *privstr, const char *challenge, const char *name, const char *target, char *out);
extern bool checkgamechallenge(const char *answer, void *correct, const char *name, const char *host, int port);
extern bool answerserverchallenge(const char *privstr, const char *challenge, const char *name, char *out);
extern bool checkserverchallenge(const char *answer, void *correct, const char *name);

// UI
enum { CURSOR_DEFAULT = 0, CURSOR_HOVER, CURSOR_HIDDEN, CURSOR_MAX };

// events scripts can follow with onevent: the engine's, then the game's
#define CMD_EVENT_ENUM(en, um) \
    en(um, mapload, MAPLOAD) en(um, firstrun, FIRSTRUN) en(um, config, CONFIG) en(um, setupdisplay, SETUPDISPLAY) \
    en(um, vote, GAME_VOTE) en(um, loadout, GAME_LOADOUT) en(um, guidelines, GAME_GUIDELINES) en(um, disconnect, GAME_DISCONNECT) \
    en(um, leave, GAME_LEAVE) en(um, joinlink, GAME_JOINLINK) en(um, queuepop, GAME_QUEUEPOP) \
    en(um, gameevent, GAME_EVENT) en(um, gamedeath, GAME_DEATH) en(um, maximum, MAX)
ENUM_DLN(CMD_EVENT);

#define SURFACE_ENUM(en, um) \
    en(um, Visor, VISOR) en(um, Background, BACKGROUND) en(um, Foreground, FOREGROUND) en(um, World, WORLD) \
    en(um, Progress, PROGRESS) en(um, Composite, COMPOSITE) en(um, Maximum, MAX)
ENUM_DLN(SURFACE);
ENUM_VAR(SURFACE_MAIN, SURFACE_FOREGROUND);
ENUM_VAR(SURFACE_LOOP, SURFACE_MAIN+1);
ENUM_VAR(SURFACE_LAST, SURFACE_WORLD);
ENUM_VAR(SURFACE_ALL, SURFACE_LAST+1);

namespace UI
{
    static const vec nullvec = vec(-FLT_MAX);

    enum
    {
        MAPUI_NONE = 0, MAPUI_SHOWPROX = 1<<0, MAPUI_INPUTPROX = 1<<1, MAPUI_VISOR = 1<<2, MAPUI_BACKGROUND = 1<<3, MAPUI_FOREGROUND = 1<<4,
        MAPUI_ALL = MAPUI_SHOWPROX|MAPUI_INPUTPROX|MAPUI_VISOR|MAPUI_BACKGROUND|MAPUI_FOREGROUND, MAPUI_PROXIMITY = MAPUI_SHOWPROX|MAPUI_INPUTPROX
    };

    extern bool showui(const char *name, int stype = SURFACE_FOREGROUND, int param = -1, const vec &origin = nullvec, float maxdist = 0, float yaw = -1, float pitch = 0, float scale = 1, float detentyaw = 0, float detentpitch = 0);
    extern bool pokeui(const char *name, int stype = SURFACE_FOREGROUND, int param = -1, const vec &origin = nullvec, float maxdist = 0, float yaw = -1, float pitch = 0, float scale = 1, float detentyaw = 0, float detentpitch = 0);
    extern bool hideui(const char *name = NULL, int stype = SURFACE_FOREGROUND, int param = -1);
    extern bool toggleui(const char *name, int stype = SURFACE_FOREGROUND, int param = -1, const vec &origin = nullvec, float maxdist = 0, float yaw = -1, float pitch = 0, float scale = 1, float detentyaw = 0, float detentpitch = 0);
    extern int openui(const char *name, int stype = SURFACE_FOREGROUND);
    extern int closeui(const char *name, int stype = SURFACE_FOREGROUND);
    extern void hideall();

    extern void holdui(const char *name, bool on, int stype = SURFACE_FOREGROUND, int param = -1, const vec &origin = nullvec, float maxdist = 0, float yaw = -1, float pitch = 0, float scale = 1, float detentyaw = 0, float detentpitch = 0);
    extern void pressui(const char *name, bool on, int stype = SURFACE_FOREGROUND, int param = -1, const vec &origin = nullvec, float maxdist = 0, float yaw = -1, float pitch = 0, float scale = 1, float detentyaw = 0, float detentpitch = 0);
    extern bool uitest(const char *name, int stype = SURFACE_FOREGROUND, int param = -1);
    extern int hasinput(bool cursor = false, int stype = -1);
    extern bool hasmenu(bool pass = true, int stype = -1);
    extern bool keypress(int code, bool isdown);
    extern bool textinput(const char *str, int len);
    extern void consolefocus(bool on);
    extern void consolekey(int code, bool isdown);

    extern void closedynui(const char *name, int stype = -1, bool mapdef = false);
    extern void cleardynui(const char *name, int stype = -1, bool mapdef = false);
    extern void closemapuis(int n, int stype = -1);

    extern Texture *composite(const char *name, int tclamp = 0, bool mipit = true, bool msg = true, bool gc = false, Texture *tex = NULL, bool reload = false);
    extern void removecomposite(Texture *t);

    extern void mousetrack(float dx, float dy);
    extern bool cursorlock();
    extern bool interactive();

    extern int savemap(stream *h);
    extern void resetmap();

    extern int processviewports();
    extern void updatetextures();

    extern void setup();
    extern void cleanup();
    extern void cleangl();
    extern void poke(bool ticks = true);
    extern void update();
    extern void build(bool noview);
    extern void render(int stype);
}

// menus
extern void addchange(const char *desc, int type);
extern void clearchanges(int type);

// client
enum { ST_EMPTY, ST_LOCAL, ST_TCPIP, ST_REMOTE };

struct clientdata
{
    int type;
    int num;
    ENetPeer *peer;
    string hostip;
    void *info;
    int transfers[TRANSFER_MAX]; // file-sized packets queued to this client and not yet acknowledged or dropped, by kind
    uint session; // which connection in this slot a queued transfer belongs to
};

extern void process(ENetPacket *packet, int sender, int chan);
extern void delclient(int n);
extern int addclient(int type = ST_EMPTY);
extern ENetHost *serverhost;

// world

extern int collideinside, collidematerial;
extern physent *collideplayer;
extern int collidezones;
extern vec collidewall, hitsurface;

enum { CLZ_NONE = 0, CLZ_LIMBS = 1<<0, CLZ_TORSO = 1<<1, CLZ_HEAD = 1<<2, CLZ_FULL = 1<<3, CLZ_NOHEAD = CLZ_LIMBS|CLZ_TORSO, CLZ_ALL = CLZ_LIMBS|CLZ_TORSO|CLZ_HEAD };

enum
{
    MATF_INDEX_SHIFT  = 0,
    MATF_VOLUME_SHIFT = 2,
    MATF_CLIP_SHIFT   = 5,
    MATF_FLAG_SHIFT   = 8,

    MATF_INDEX  = 3 << MATF_INDEX_SHIFT,
    MATF_VOLUME = 7 << MATF_VOLUME_SHIFT,
    MATF_CLIP   = 7 << MATF_CLIP_SHIFT,
    MATF_FLAGS  = 0xFF << MATF_FLAG_SHIFT,

    MATF_NUMVOL = MATF_VOLUME >> MATF_VOLUME_SHIFT
};

enum // cube empty-space materials
{
    MAT_AIR    = 0,                      // the default, fill the empty space with air
    MAT_WATER  = 1 << MATF_VOLUME_SHIFT, // fill with water, showing waves at the surface
    MAT_LAVA   = 2 << MATF_VOLUME_SHIFT, // fill with lava
    MAT_GLASS  = 3 << MATF_VOLUME_SHIFT, // behaves like clip but is textured, etc
    MAT_VOLFOG = 4 << MATF_VOLUME_SHIFT, // volumetric fog

    MAT_NOCLIP = 1 << MATF_CLIP_SHIFT,   // collisions always treat cube as empty
    MAT_CLIP   = 2 << MATF_CLIP_SHIFT,   // collisions always treat cube as solid
    MAT_AICLIP = 3 << MATF_CLIP_SHIFT,   // clip AI, waypoints, etc

    MAT_DEATH  = 1 << MATF_FLAG_SHIFT,   // force player suicide
    MAT_LADDER = 2 << MATF_FLAG_SHIFT,   // acts as ladder (move up/down)
    MAT_ALPHA  = 4 << MATF_FLAG_SHIFT,   // alpha blended
    MAT_HURT   = 8 << MATF_FLAG_SHIFT,   // hurt at intervals
    MAT_NOGI   = 16 << MATF_FLAG_SHIFT   // disable global illumination
};
