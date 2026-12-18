// script binding functionality

struct vec; // need this

enum
{
    MAXARGS = 25,
    MAXRESULTS = 7,
    MAXCOMARGS = 16,
    MAXRET = 8
};

enum { VAL_NULL = 0, VAL_INT, VAL_FLOAT, VAL_STR, VAL_ANY, VAL_CODE, VAL_MACRO, VAL_IDENT, VAL_LOCAL, VAL_CSTR, VAL_CANY, VAL_WORD, VAL_POP, VAL_COND, VAL_MAX };

enum
{
    CODE_START = 0,
    CODE_OFFSET,
    CODE_NULL, CODE_TRUE, CODE_FALSE, CODE_NOT,
    CODE_POP,
    CODE_ENTER, CODE_ENTER_RESULT,
    CODE_EXIT, CODE_RESULT_ARG,
    CODE_VAL, CODE_VALI,
    CODE_DUP,
    CODE_MACRO,
    CODE_BOOL,
    CODE_BLOCK, CODE_EMPTY,
    CODE_COMPILE, CODE_COND,
    CODE_FORCE,
    CODE_RESULT,
    CODE_IDENT, CODE_IDENTU, CODE_IDENTARG,
    CODE_COM, CODE_COMD, CODE_COMC, CODE_COMV,
    CODE_CONC, CODE_CONCW, CODE_CONCM, CODE_DOWN,
    CODE_SVAR, CODE_SVARM, CODE_SVAR1,
    CODE_IVAR, CODE_IVAR1, CODE_IVAR2, CODE_IVAR3,
    CODE_FVAR, CODE_FVAR1,
    CODE_LOOKUP, CODE_LOOKUPU, CODE_LOOKUPARG,
    CODE_LOOKUPM, CODE_LOOKUPMU, CODE_LOOKUPMARG,
    CODE_ALIAS, CODE_ALIASU, CODE_ALIASARG, CODE_CALL, CODE_CALLU, CODE_CALLARG,
    CODE_PRINT,
    CODE_LOCAL,
    CODE_DO, CODE_DOARGS,
    CODE_JUMP, CODE_JUMP_TRUE, CODE_JUMP_FALSE, CODE_JUMP_RESULT_TRUE, CODE_JUMP_RESULT_FALSE,

    CODE_OP_MASK = 0x3F,
    CODE_RET = 6,
    CODE_RET_MASK = 0xC0,

    /* return type flags */
    RET_NULL   = VAL_NULL<<CODE_RET,
    RET_STR    = VAL_STR<<CODE_RET,
    RET_INT    = VAL_INT<<CODE_RET,
    RET_FLOAT  = VAL_FLOAT<<CODE_RET,
};

enum { ID_VAR = 0, ID_FVAR, ID_SVAR, ID_COMMAND, ID_ALIAS, ID_LOCAL, ID_DO, ID_DOARGS, ID_IF, ID_RESULT, ID_NOT, ID_AND, ID_OR, ID_MAX };

#define VAR_MIN INT_MIN+1
#define VAR_MAX INT_MAX-1
#define FVAR_MIN -1e8f
#define FVAR_MAX 1e8f
#define FVAR_NONZERO 1e-6f

enum
{
    IDF_INIT = 1<<0, IDF_PERSIST = 1<<1, IDF_READONLY = 1<<2, IDF_REWRITE = 1<<3, IDF_MAP = 1<<4, IDF_COMPLETE = 1<<5,
    IDF_TEXTURE = 1<<6, IDF_CLIENT = 1<<7, IDF_SERVER = 1<<8, IDF_HEX = 1<<9, IDF_UNKNOWN = 1<<10, IDF_ARG = 1<<11,
    IDF_PRELOAD = 1<<12, IDF_GAMEPRELOAD = 1<<13, IDF_GAMEMOD = 1<<14, IDF_NAMECOMPLETE = 1<<15, IDF_EMUVAR = 1<<16,
    IDF_META = 1<<17, IDF_LOCAL = 1<<18, IDF_NOECHO = 1<<19, IDF_SAFE = 1<<20, IDF_LIFTED = 1<<21, IDF_VARIANT = 1<<22,
    IDF_VARIANTALT = 1<<23
};
// IDF_SAFE: a command Map script may call, or a variable it may set besides World variables; everything else is denied it
// Safe commands that are dangerous only with some arguments check those themselves when Map script calls them:
// showui, pokeui, hideui, toggleui, holdui and pressui only act on the map's own windows
// IDF_LIFTED: only in identflags, while shipped config the engine runs for a map runs with the Sandbox lifted (LIFTMAP)
// IDF_VARIANT, IDF_VARIANTALT: the Default and Alternate idents of a Variant variable, declared together by MPVDECL as name and name##alt


#define IDF_TX_MASK IDF_META

struct ident;
struct identval
{
    union
    {
        int i;      // ID_VAR, VAL_INT
        float f;    // ID_FVAR, VAL_FLOAT
        char *s;    // ID_SVAR, VAL_STR
        const uint *code; // VAL_CODE
        ident *id;  // VAL_IDENT, VAL_LOCAL
        const char *cstr; // VAL_CSTR
    };
};

struct tagval : identval
{
    int type;

    void setint(int val) { type = VAL_INT; i = val; }
    void setfloat(float val) { type = VAL_FLOAT; f = val; }
    void setnumber(double val) { i = int(val); if(val == i) type = VAL_INT; else { type = VAL_FLOAT; f = val; } }
    void setstr(char *val) { type = VAL_STR; s = val; }
    void setnull() { type = VAL_NULL; i = 0; }
    void setcode(const uint *val) { type = VAL_CODE; code = val; }
    void setmacro(const uint *val) { type = VAL_MACRO; code = val; }
    void setcstr(const char *val) { type = VAL_CSTR; cstr = val; }
    void setident(ident *val) { type = VAL_IDENT; id = val; }
    void setlocal(ident *val) { type = VAL_LOCAL; id = val; }

    const char *getstr() const;
    int getint() const;
    float getfloat() const;
    double getnumber() const;
    bool getbool() const;
    void getval(tagval &r) const;

    void cleanup();
    void reset();
};

struct identstack
{
    identval val;
    int valtype;
    identstack *next;
};

union identvalptr
{
    void *p;  // ID_*VAR
    int *i;   // ID_VAR
    float *f; // ID_FVAR
    char **s; // ID_SVAR
};

typedef void (__cdecl *identfun)(ident *id);

struct ident
{
    uchar type; // one of ID_* above
    union
    {
        uchar valtype; // ID_ALIAS
        uchar numargs; // ID_COMMAND
    };
    int flags, index, level;
    const char *name;
    union
    {
        struct // ID_VAR, ID_FVAR, ID_SVAR
        {
            union
            {
                struct { int minval, maxval; };     // ID_VAR
                struct { float minvalf, maxvalf; }; // ID_FVAR
            };
            identvalptr storage;
            identval overrideval;
            identval def; // declared-default (by *init.cfg)
            identval bin; // builtin-default (hard coded or version.cfg)
        };
        struct // ID_ALIAS
        {
            uint *code;
            identval val;
            identstack *stack;
        };
        struct // ID_COMMAND
        {
            const char *args;
            uint argmask;
        };
    };
    identfun fun; // ID_VAR, ID_FVAR, ID_SVAR, ID_COMMAND
    char *desc;
    vector<char *> fields;
    int defsrc = -1, defline = 0; // ID_ALIAS: the file and line its value was set at, while loading a file

    ident() {}
    // ID_VAR
    ident(int t, const char *n, int m, int c, int x, int *s, identfun f = NULL, int flags = IDF_COMPLETE, int level = 0)
        : type(t), flags(flags | ((flags&IDF_HEX && uint(x) == 0xFFFFFFFFU ? uint(m) > uint(x) : m > x) ? IDF_READONLY : 0)), level(level), name(n), minval(m), maxval(x), fun(f), desc(NULL)
    { def.i = c; bin.i = c; storage.i = s; }
    // ID_FVAR
    ident(int t, const char *n, float m, float c, float x, float *s, identfun f = NULL, int flags = IDF_COMPLETE, int level = 0)
        : type(t), flags(flags | ((flags&IDF_HEX && uint(x) == 0xFFFFFFFFU ? uint(m) > uint(x) : m > x) ? IDF_READONLY : 0)), level(level), name(n), minvalf(m), maxvalf(x), fun(f), desc(NULL)
    { def.f = c; bin.f = c; storage.f = s; }
    // ID_SVAR
    ident(int t, const char *n, char *c, char **s, identfun f = NULL, int flags = IDF_COMPLETE, int level = 0)
        : type(t), flags(flags), level(level), name(n), fun(f), desc(NULL)
    { def.s = c; bin.s = newstring(c); storage.s = s; }
    // ID_ALIAS
    ident(int t, const char *n, char *a, int flags, int level)
        : type(t), valtype(VAL_STR), flags(flags), level(level), name(n), code(NULL), stack(NULL), desc(NULL)
    { val.s = a; }
    ident(int t, const char *n, int a, int flags, int level)
        : type(t), valtype(VAL_INT), flags(flags), level(level), name(n), code(NULL), stack(NULL), desc(NULL)
    { val.i = a; }
    ident(int t, const char *n, float a, int flags, int level)
        : type(t), valtype(VAL_FLOAT), flags(flags), level(level), name(n), code(NULL), stack(NULL), desc(NULL)
    { val.f = a; }
    ident(int t, const char *n, int flags, int level)
        : type(t), valtype(VAL_NULL), flags(flags), level(level), name(n), code(NULL), stack(NULL), desc(NULL)
    {}
    ident(int t, const char *n, const tagval &v, int flags, int level)
        : type(t), valtype(v.type), flags(flags), level(level), name(n), code(NULL), stack(NULL), desc(NULL)
    { val = v; }
    // ID_COMMAND
    ident(int t, const char *n, const char *args, uint argmask, int numargs, identfun f = NULL, int flags = IDF_COMPLETE, int level = 0)
        : type(t), numargs(numargs), flags(flags), level(level), name(n), args(args), argmask(argmask), fun(f), desc(NULL)
    {}

    void changed() { if(fun) fun(this); }

    void copyval(const tagval &v)
    {
        reset();
        valtype = v.type;
        switch(valtype)
        {
            case VAL_INT: val.i = v.i; break;
            case VAL_FLOAT: val.f = v.f; break;
            case VAL_STR: val.s = newstring(v.s); break;
            case VAL_CSTR: val.cstr = v.cstr; break;
            default: valtype = VAL_NULL; break;
        }
    }

    void setval(const tagval &v)
    {
        valtype = v.type;
        val = v;
    }

    void setval(const identstack &v)
    {
        valtype = v.valtype;
        val = v.val;
    }

    void forcenull();
    void reset();

    float getfloat() const;
    int getint() const;
    double getnumber() const;
    const char *getstr() const;
    void getval(tagval &r) const;
    void getcstr(tagval &v) const;
    void getcval(tagval &v) const;
};

extern hashnameset<ident> idents;

extern void addident(ident *id);

extern tagval *commandret;
extern const char *intstr(int v);
extern const char *intstr(ident *id);
extern void intret(int v);
extern const char *floatstr(float v);
extern void floatret(float v);
extern const char *numberstr(double v);
extern void numberret(double v);
extern void stringret(char *s);
extern void result(tagval &v);
extern void result(const char *s);
extern void result(const vec &v);
extern char *conc(tagval *v, int n, bool space, const char *prefix, int prefixlen);

#ifdef CSPERF
struct csperfstate
{
    uint64_t runticks, compileticks;
    int64_t ops, compiles, cachehit, cachemiss, aliascall, aliascompile, aliasdiscard, forcecode, comcall, callcmd, strlookup, parselist, listelem, listlen, at, conc,
        lockwalk, floatstr, newstrs, newstrsall, compqueued, compdone, ophist[256];
    int startframe;
};
extern csperfstate csperf;
#define CSPERFADD(name, n) (csperf.name += (n))
#else
#define CSPERFADD(name, n) ((void)0)
#endif
#define CSPERFINC(name) CSPERFADD(name, 1)

static inline char *conc(tagval *v, int n, bool space)
{
    return conc(v, n, space, NULL, 0);
}

static inline char *conc(tagval *v, int n, bool space, const char *prefix)
{
    return conc(v, n, space, prefix, strlen(prefix));
}

static inline int parseint(const char *s)
{
    return int(strtoul(s, NULL, 0));
}

// a plain decimal of up to 15 digits is an exact integer over an exact power of ten, and dividing those gives the nearest
// double just as strtod does; anything else (signs other than '-', spaces, exponents, hex, inf and nan) goes to strtod
static inline bool parsedecimal(const char *s, double &val)
{
    static const double powers[16] = { 1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15 };
    const char *p = s;
    if(*p == '-') p++;
    ullong mant = 0;
    int digits = 0, decimals = 0;
    for(; *p >= '0' && *p <= '9'; p++, digits++) mant = mant*10 + (*p - '0');
    if(*p == '.') for(p++; *p >= '0' && *p <= '9'; p++, digits++, decimals++) mant = mant*10 + (*p - '0');
    if(!digits || digits > 15 || *p == 'e' || *p == 'E' || *p == 'x' || *p == 'X') return false;
    if(*s == '-' && !mant) return false; // fast math leaves the sign of zero to the compiler, so keep strtod's path for it
#if defined(__i386__) && !defined(__SSE2_MATH__)
    return false; // x87 divides at extended precision and rounds twice, so the last bit can differ from strtod's
#endif
    val = double(mant) / powers[decimals];
    if(*s == '-') val = -val;
    return true;
}

#define PARSEFLOAT(name, type) \
    static inline type parse##name(const char *s) \
    { \
        double val; \
        if(parsedecimal(s, val)) return type(val); \
        /* not all platforms (windows) can parse hexadecimal integers via strtod */ \
        char *end; \
        val = strtod(s, &end); \
        return val || end==s || (*end!='x' && *end!='X') ? type(val) : type(parseint(s)); \
    }
PARSEFLOAT(float, float)
PARSEFLOAT(number, double)

static inline void intformat(char *buf, int v, int len = 20)
{
    if(len < 12) { nformatstring(buf, len, "%d", v); return; }
    char digits[10];
    uint u = v < 0 ? 0U - uint(v) : uint(v);
    int n = 0;
    do digits[n++] = '0' + u%10; while(u /= 10);
    if(v < 0) *buf++ = '-';
    while(n > 0) *buf++ = digits[--n];
    *buf = '\0';
}

// writes what %.6g writes for a float from 0.0001 up to 1000000 that isn't a whole number, computing the six digits exactly
// from the float's bits; exact ties, which printf implementations may round either way, and anything else are left to printf
static inline bool formatfloat6g(char *buf, float v, int len)
{
    static const ullong powers[10] = { 1ULL, 10ULL, 100ULL, 1000ULL, 10000ULL, 100000ULL, 1000000ULL, 10000000ULL, 100000000ULL, 1000000000ULL };
    if(len < 16) return false;
    uint bits;
    memcpy(&bits, &v, sizeof(bits));
    int exp = (bits>>23)&0xFF, shift = 150 - exp; // the value is mant / 2^shift
    if(exp == 0 || exp == 0xFF || shift <= 0 || shift > 62) return false;
    ullong mant = (bits&0x7FFFFF) | 0x800000, scaled = 0;
    // pick the decimals so the whole part of the value times 10^decimals has six digits
    int decimals = 5 - ((((exp - 127)*1233 + (1<<20))>>12) - 256); // floor of log10 of the power of two, kept positive to shift
    loopi(3)
    {
        if(decimals < 0 || decimals > 9) return false;
        scaled = (mant*powers[decimals])>>shift;
        if(scaled < 100000) decimals++;
        else if(scaled >= 1000000) decimals--;
        else break;
    }
    if(scaled < 100000 || scaled >= 1000000) return false;
    ullong rem = (mant*powers[decimals]) & ((1ULL<<shift) - 1), half = 1ULL<<(shift - 1);
    if(rem == half) return false;
    if(rem > half && ++scaled == 1000000)
    { // rounding up carried into a seventh digit, so one less decimal holds the six
        if(!decimals) return false;
        scaled = 100000;
        decimals--;
    }
    char digits[6];
    for(int i = 5; i >= 0; i--, scaled /= 10) digits[i] = '0' + scaled%10;
    int whole = 6 - decimals, last = 5; // whole digits before the point, and the last digit kept after trailing zeros
    while(last >= max(whole, 0) && digits[last] == '0') last--;
    if(bits>>31) *buf++ = '-';
    if(whole <= 0) *buf++ = '0';
    else loopi(whole) *buf++ = digits[i];
    if(last >= max(whole, 0))
    {
        *buf++ = '.';
        for(int i = whole; i < 0; i++) *buf++ = '0';
        for(int i = max(whole, 0); i <= last; i++) *buf++ = digits[i];
    }
    *buf = '\0';
    return true;
}

static inline void floatformat(char *buf, float v, int len = 20)
{
    if(v != int(v) && formatfloat6g(buf, v, len)) return;
    nformatstring(buf, len, v==int(v) ? "%.1f" : "%.6g", v);
}

static inline void numberformat(char *buf, double v, int len = 20)
{
    int i = int(v);
    if(v == i) nformatstring(buf, len, "%d", i);
    else nformatstring(buf, len, "%.6g", v);
}

static inline const char *getstr(const identval &v, int type)
{
    switch(type)
    {
        case VAL_STR: case VAL_MACRO: case VAL_CSTR: return v.s;
        case VAL_INT: return intstr(v.i);
        case VAL_FLOAT: return floatstr(v.f);
        default: return "";
    }
}
inline const char *tagval::getstr() const { return ::getstr(*this, type); }
inline const char *ident::getstr() const { return ::getstr(val, valtype); }

#define GETNUMBER(name, ret) \
    static inline ret get##name(const identval &v, int type) \
    { \
        switch(type) \
        { \
            case VAL_FLOAT: return ret(v.f); \
            case VAL_INT: return ret(v.i); \
            case VAL_STR: case VAL_MACRO: case VAL_CSTR: return parse##name(v.s); \
            default: return ret(0); \
        } \
    } \
    inline ret tagval::get##name() const { return ::get##name(*this, type); } \
    inline ret ident::get##name() const { return ::get##name(val, valtype); }
GETNUMBER(int, int)
GETNUMBER(float, float)
GETNUMBER(number, double)

static inline void getval(const identval &v, int type, tagval &r)
{
    switch(type)
    {
        case VAL_STR: case VAL_MACRO: case VAL_CSTR: r.setstr(newstring(v.s)); break;
        case VAL_INT: r.setint(v.i); break;
        case VAL_FLOAT: r.setfloat(v.f); break;
        default: r.setnull(); break;
    }
}

inline void tagval::getval(tagval &r) const { ::getval(*this, type, r); }
inline void ident::getval(tagval &r) const { ::getval(val, valtype, r); }

inline void ident::getcstr(tagval &v) const
{
    switch(valtype)
    {
        case VAL_MACRO: v.setmacro(val.code); break;
        case VAL_STR: case VAL_CSTR: v.setcstr(val.s); break;
        case VAL_INT: v.setstr(newstring(intstr(val.i))); break;
        case VAL_FLOAT: v.setstr(newstring(floatstr(val.f))); break;
        default: v.setcstr(""); break;
    }
}

inline void ident::getcval(tagval &v) const
{
    switch(valtype)
    {
        case VAL_MACRO: v.setmacro(val.code); break;
        case VAL_STR: case VAL_CSTR: v.setcstr(val.s); break;
        case VAL_INT: v.setint(val.i); break;
        case VAL_FLOAT: v.setfloat(val.f); break;
        default: v.setnull(); break;
    }
}

extern int variable(const char *name, int min, int cur, int max, int *storage, identfun fun, int flags, int level = 0);
extern float fvariable(const char *name, float min, float cur, float max, float *storage, identfun fun, int flags, int level = 0);
extern char *svariable(const char *name, const char *cur, char **storage, identfun fun, int flags, int level = 0);
extern void setvar(const char *name, int i, bool dofunc = false, bool def = false, bool force = false);
extern void setfvar(const char *name, float f, bool dofunc = false, bool def = false, bool force = false);
extern void setsvar(const char *name, const char *str, bool dofunc = false, bool def = false);
extern ident *variantsibling(ident *id);
extern void setvarchecked(ident *id, int val);
extern void setfvarchecked(ident *id, float val);
extern void setsvarchecked(ident *id, const char *val);
extern void touchvar(const char *name);
extern int getvar(const char *name);
extern int getvarmin(const char *name);
extern int getvarmax(const char *name);
extern int getvardef(const char *name, bool rb = false);
extern float getfvar(const char *name);
extern float getfvarmin(const char *name);
extern float getfvarmax(const char *name);
extern bool identexists(const char *name);
extern ident *getident(const char *name);
extern ident *newident(const char *name, int flags = 0, int level = 0);
extern ident *readident(const char *name);
extern ident *writeident(const char *name, int flags = 0, int level = 0);
extern bool addcommand(const char *name, identfun fun, const char *args, int type = ID_COMMAND, int flags = IDF_COMPLETE, int level = 0);
template<class F> static inline bool addcommand(const char *name, F *fun, const char *narg, int type = ID_COMMAND, int flags = IDF_COMPLETE, int level = 0) { return ::addcommand(name, (identfun)fun, narg, type, flags, level); }
extern uint *compilecode(const char *p);
extern void keepcode(uint *p);
extern void freecode(uint *p);
extern void executeret(const uint *code, tagval &result = *commandret);
extern void executeret(const char *p, tagval &result = *commandret);
extern void executeret(ident *id, tagval *args, int numargs, bool lookup = false, tagval &result = *commandret);
extern char *executestr(const uint *code);
extern char *executestr(const char *p);
extern char *executestr(ident *id, tagval *args, int numargs, bool lookup = false);
extern char *execidentstr(const char *name, bool lookup = false);
extern int execute(const uint *code);
extern int execute(const char *p);
extern int execute(const char *p, bool nonmapdef);
extern int execute(ident *id, tagval *args, int numargs, bool lookup = false);
extern int execident(const char *name, int noid = 0, bool lookup = false);
extern float executefloat(const uint *code);
extern float executefloat(const char *p);
extern float executefloat(ident *id, tagval *args, int numargs, bool lookup = false);
extern float execidentfloat(const char *name, float noid = 0, bool lookup = false);
extern bool executebool(const uint *code);
extern bool executebool(const char *p);
extern bool executebool(ident *id, tagval *args, int numargs, bool lookup = false);
extern bool execidentbool(const char *name, bool noid = false, bool lookup = false);
enum { EXEC_NOMAP = 1<<0, EXEC_VERSION = 1<<1, EXEC_BUILTIN = 1<<2 };
extern bool execfile(const char *cfgfile, bool msg = true, int flags = 0);
extern void alias(const char *name, const char *action, bool mapdef = false, bool quiet = false);
extern void alias(const char *name, tagval &v, bool mapdef = false, bool quiet = false);
extern void mapalias(const char *name, const char *action);
extern void mapmeta(const char *name, const char *action);
extern const char *getalias(const char *name);
extern const char *escapestring(const char *s);
extern const char *parsestring(const char *p);
extern const char *escapeid(const char *s);
static inline const char *escapeid(ident &id) { return escapeid(id.name); }
extern bool validateblock(const char *s);
extern void explodelist(const char *s, vector<char *> &elems, int limit = -1);
extern char *parsetext(const char *&p);
extern char *indexlist(const char *s, int pos);
extern const char *indexlist(const char *s, int pos, int &len);
extern int listincludes(const char *list, const char *needl, int needlelen);
extern char *shrinklist(const char *list, const char *limit, int failover = 0, bool invert = false);
extern int listlen(const char *s);
extern void printreadonly(ident *id);
extern void printeditonly(ident *id);
extern void printvar(ident *id, int n, const char *str = NULL);
extern void printintvar(ident *id, int n, const char *str = NULL);
extern void printfvar(ident *id, float f, const char *str = NULL);
extern void printfloatvar(ident *id, float f, const char *str = NULL);
extern void printsvar(ident *id, const char *s, const char *str = NULL);
extern void printsvar(ident *id, const vec &v, const char *str = NULL);
extern void printvar(ident *id);
extern int clampvar(ident *id, int i, int minval, int maxval, bool msg = true);
extern float clampfvar(ident *id, float f, float minval, float maxval, bool msg = true);
extern void loopiter(ident *id, identstack &stack, const tagval &v);
extern void loopend(ident *id, identstack &stack);

#define loopstart(id, stack) if((id)->type != ID_ALIAS) return; identstack stack;
static inline void loopiter(ident *id, identstack &stack, int i) { tagval v; v.setint(i); loopiter(id, stack, v); }
static inline void loopiter(ident *id, identstack &stack, float f) { tagval v; v.setfloat(f); loopiter(id, stack, v); }
static inline void loopiter(ident *id, identstack &stack, const char *s) { tagval v; v.setstr(newstring(s)); loopiter(id, stack, v); }

extern int identflags;

extern void triggereventcallbacks(int event);
extern void clearmapcallbacks();
extern bool intempdir(const char *name);
extern bool sandboxpath(const char *name);
extern void clearsandboxdenials();
extern void sandboxdeny(const char *name, const char *what);
// how many instructions Map script may run each time script starts running, so a script that never ends can't hang the game
#define SANDBOX_STEPS 4000000
struct sandboxbudget { int limit, used, scoped; bool spent; };
extern sandboxbudget sandboxsteps;
extern bool sandboxspent(); // the Map script running used up its steps, so loops it runs stop too
extern void sandboxstop(ident *id); // empties a Map script alias the engine runs by itself that used up its steps, so it doesn't each time
// a budget of steps for the Map script run inside it, in place of the one each run from the top gets
struct sandboxscope
{
    sandboxbudget prev;

    sandboxscope(int limit) : prev(sandboxsteps)
    {
        sandboxsteps.limit = limit;
        sandboxsteps.used = 0;
        sandboxsteps.scoped++;
        sandboxsteps.spent = false;
    }
    ~sandboxscope() { sandboxsteps = prev; }
    bool spent() const { return sandboxsteps.spent; }
};

extern void checksleep();
extern void clearsleep(bool clearmapdefs = true);

// the script origin: what started the CubeScript that is running, which the script trace of an error names
enum { SCRIPT_NONE = 0, SCRIPT_FILE, SCRIPT_UI, SCRIPT_BIND, SCRIPT_TIMER, SCRIPT_CONSOLE, SCRIPT_EVENT, SCRIPT_MAP, SCRIPT_WEB, SCRIPT_REMOTE, SCRIPT_STARTUP };
struct scriptorigin
{
    int type;
    const char *name, *action;
    const scriptorigin *from; // SCRIPT_TIMER: what scheduled it
};
extern const scriptorigin *curscriptorigin;
extern bool scriptconsoleerror(const char *msg);
extern void scriptconoutf(int color, const char *s, ...) PRINTFARGS(2, 3);
extern bool scriptdefinedat(const char *str, int &src, int &line, int *fromsrc = NULL, int *fromline = NULL);
extern const char *scriptsourcename(int src);
extern void flushscripterrors();
struct scriptscope
{
    scriptorigin origin;
    const scriptorigin *prev;

    scriptscope(int type, const char *name = NULL, const char *action = NULL, const scriptorigin *from = NULL) : prev(curscriptorigin)
    {
        origin.type = type;
        origin.name = name;
        origin.action = action;
        origin.from = from;
        curscriptorigin = &origin;
    }
    ~scriptscope() { curscriptorigin = prev; }
};

extern int naturalsort(const char *a, const char *b);

extern char *logtimeformat, *filetimeformat;
extern int filetimelocal;
extern const char *gettime(time_t ctime = 0, const char *format = NULL);
extern bool hasflag(const char *flags, char f);
extern char *limitstring(const char *str, size_t len);

extern int colourblack, colourwhite,
    colourgreen, colourblue, colouryellow, colourred, colourgrey, colourmagenta, colourorange,
    colourcyan, colourpink, colourviolet, colourpurple, colourbrown, colourchartreuse,
    colourdarkgreen, colourdarkblue, colourdarkyellow, colourdarkred, colourdarkgrey, colourdarkmagenta, colourdarkorange,
    colourdarkcyan, colourdarkpink, colourdarkviolet, colourdarkpurple, colourdarkbrown, colourdarkchartreuse;

// nasty macros for registering script functions, abuses globals to avoid excessive infrastructure
#define KEYWORD(flags, name, type) UNUSED static bool __dummy_##type = addcommand(#name, NULL, NULL, type, flags|IDF_COMPLETE)
#define COMMANDKN(flags, level, name, type, fun, nargs) UNUSED static bool __dummy_##fun = addcommand(#name, fun, nargs, type, flags|IDF_COMPLETE, level)
#define COMMANDK(flags, name, type, nargs) COMMANDKN(flags, 0, name, type, name, nargs)
#define COMMANDN(flags, name, fun, nargs) COMMANDKN(flags, 0, name, ID_COMMAND, fun, nargs)
#define COMMAND(flags, name, nargs) COMMANDN(flags, name, name, nargs)

// anonymous inline commands, uses nasty template trick with line numbers to keep names unique
#define ICOMMANDNAME(name) _icmd_##name
#define ICOMMANDSNAME _icmds_
#define ICOMMANDKNS(flags, level, name, type, cmdname, nargs, proto, b) template<int N> struct cmdname; template<> struct cmdname<__LINE__> { static bool init; static void run proto; }; bool cmdname<__LINE__>::init = addcommand(name, cmdname<__LINE__>::run, nargs, type, flags|IDF_COMPLETE, level); void cmdname<__LINE__>::run proto { b; }
#define ICOMMANDKN(flags, level, name, type, cmdname, nargs, proto, b) ICOMMANDKNS(flags, level, #name, type, cmdname, nargs, proto, b)
#define ICOMMANDK(flags, name, type, nargs, proto, b) ICOMMANDKN(flags, 0, name, type, ICOMMANDNAME(name), nargs, proto, b)
#define ICOMMANDKS(flags, name, type, nargs, proto, b) ICOMMANDKNS(flags, 0, name, type, ICOMMANDSNAME, nargs, proto, b)
#define ICOMMANDNS(flags, name, cmdname, nargs, proto, b) ICOMMANDKNS(flags, 0, name, ID_COMMAND, cmdname, nargs, proto, b)
#define ICOMMANDN(flags, name, cmdname, nargs, proto, b) ICOMMANDNS(flags, #name, cmdname, nargs, proto, b)
#define ICOMMAND(flags, name, nargs, proto, b) ICOMMANDN(flags, name, ICOMMANDNAME(name), nargs, proto, b)
#define ICOMMANDS(flags, name, nargs, proto, b) ICOMMANDNS(flags, name, ICOMMANDSNAME, nargs, proto, b)
#define ICOMMANDV(flags, name, b) ICOMMANDN(flags, name, ICOMMANDNAME(name), "N$", (int *numargs, ident *id), \
{ \
    if(*numargs > 0) printreadonly(id); \
    else if(*numargs < 0) intret((b)); \
    else printvar(id, (b)); \
})
#define ICOMMANDVF(flags, name, b) ICOMMANDN(flags, name, ICOMMANDNAME(name), "N$", (int *numargs, ident *id), \
{ \
    if(*numargs > 0) printreadonly(id); \
    else if(*numargs < 0) floatret((b)); \
    else printfvar(id, (b)); \
})
#define ICOMMANDVS(flags, name, b) ICOMMANDN(flags, name, ICOMMANDNAME(name), "N$", (int *numargs, ident *id), \
{ \
    if(*numargs > 0) printreadonly(id); \
    else if(*numargs < 0) result((b)); \
    else printsvar(id, (b)); \
})

#define _VAR(name, global, min, cur, max, flags, level) int global = variable(#name, min, cur, max, &global, NULL, flags|IDF_COMPLETE, level)
#define VARN(flags, name, global, min, cur, max) _VAR(name, global, min, cur, max, flags, 0)
#define VAR(flags, name, min, cur, max) _VAR(name, name, min, cur, max, flags, 0)
#define _VARF(name, global, min, cur, max, body, flags, level)  void var_##name(ident *id); int global = variable(#name, min, cur, max, &global, var_##name, flags|IDF_COMPLETE, level); void var_##name(ident *id) { body; }
#define VARFN(flags, name, global, min, cur, max, body) _VARF(name, global, min, cur, max, body, flags, 0)
#define VARF(flags, name, min, cur, max, body) _VARF(name, name, min, cur, max, body, flags, 0)
#define VARR(name, cur) VAR(IDF_READONLY, name, 1, cur, -1)

#define _FVAR(name, global, min, cur, max, flags, level) float global = fvariable(#name, min, cur, max, &global, NULL, flags|IDF_COMPLETE, level)
#define FVARN(flags, name, global, min, cur, max) _FVAR(name, global, min, cur, max, flags, 0)
#define FVAR(flags, name, min, cur, max) _FVAR(name, name, min, cur, max, flags, 0)
#define _FVARF(name, global, min, cur, max, body, flags, level) void var_##name(ident *id); float global = fvariable(#name, min, cur, max, &global, var_##name, flags|IDF_COMPLETE, level); void var_##name(ident *id) { body; }
#define FVARFN(flags, name, global, min, cur, max, body) _FVARF(name, global, min, cur, max, body, flags, 0)
#define FVARF(flags, name, min, cur, max, body) _FVARF(name, name, min, cur, max, body, flags, 0)
#define FVARR(name, cur) FVAR(IDF_READONLY, name, 1, cur, -1)

#define _SVAR(name, global, cur, flags, level) char *global = svariable(#name, cur, &global, NULL, flags|IDF_COMPLETE, level)
#define SVARN(flags, name, global, cur) _SVAR(name, global, cur, flags, 0)
#define SVAR(flags, name, cur) _SVAR(name, name, cur, flags, 0)
#define _SVARF(name, global, cur, body, flags, level) void var_##name(ident *id); char *global = svariable(#name, cur, &global, var_##name, flags|IDF_COMPLETE, level); void var_##name(ident *id) { body; }
#define SVARFN(flags, name, global, cur, body) _SVARF(name, global, cur, body, flags, 0)
#define SVARF(flags, name, cur, body) _SVARF(name, name, cur, body, flags, 0)
#define SVARR(name, cur) SVAR(IDF_READONLY, name, cur)

#define _CVAR(name, cur, init, body, flags, level) bvec name = bvec::fromcolor(cur); _VARF(name, _##name, 0, cur, 0xFFFFFF, { init; name = bvec::fromcolor(_##name); body; }, IDF_HEX|flags, level)
#define CVARF(flags, name, cur, body) _CVAR(name, cur, , body, flags, 0)
#define CVAR(flags, name, cur) _CVAR(name, cur, , , flags, 0)

// a Variant variable, a setting with a value for each Map variant: declares name for Default and name##alt for Alternate with the same limits,
// through any variable macro taking (flags, name, ...), e.g. MPVDECL(FVAR, IDF_MAP, fog, 16, 4000, 1000024); MPV(name) is the active value
#define MPVDECL(decl, flags, name, ...) decl(flags|IDF_VARIANT, name, __VA_ARGS__); decl(flags|IDF_VARIANTALT, name##alt, __VA_ARGS__)
#define MPV(name) (checkmapvariant(MPV_ALTERNATE) ? name##alt : name)
#define GETMPV(name, type) type get##name() { return MPV(name); }

// game world controlling stuff
#define DOMAP(cond, body) { int _oldflags = identflags; if(cond) { identflags = (identflags|IDF_MAP)&~IDF_LIFTED; } else { identflags &= ~IDF_MAP; }; body; identflags = _oldflags; }
#define WITHMAP(body) { int _oldflags = identflags; identflags = (identflags|IDF_MAP)&~IDF_LIFTED; body; identflags = _oldflags; }
// shipped config the engine runs for a map: what it makes still belongs to the map, but the Sandbox is lifted
#define LIFTMAP(body) { int _oldflags = identflags; if(identflags&IDF_MAP) { identflags |= IDF_LIFTED; } body; identflags = _oldflags; }
#define RUNMAP(n) { ident *wid = idents.access(n); if(wid && wid->type==ID_ALIAS && wid->flags&IDF_MAP) { scriptscope _scope(SCRIPT_MAP, wid->name); sandboxscope _budget(SANDBOX_STEPS); WITHMAP(execute(wid->getstr())); if(_budget.spent()) sandboxstop(wid); } }

#if defined(CPP_GAME_MAIN)
#define IDF_GAME (IDF_CLIENT|IDF_REWRITE)
#define G(name) (name)
#define PHYS(name) (G(name)*G(name##scale))
#define GICOMMAND(flags, level, name, nargs, proto, svbody, ccbody) ICOMMANDKNS(flags|IDF_GAME, level, #name, ID_COMMAND, ICOMMANDNAME(name), nargs, proto, ccbody)
#define GVARN(flags, level, name, global, min, cur, max) _VAR(name, global, min, cur, max, flags|IDF_GAME, level)
#define GVAR(flags, level, name, min, cur, max) _VAR(name, name, min, cur, max, flags|IDF_GAME, level)
#define GVARF(flags, level, name, min, cur, max, svbody, ccbody) _VARF(name, name, min, cur, max, ccbody, flags|IDF_GAME, level)
#define GFVARN(flags, level, name, global, min, cur, max) _FVAR(name, global, min, cur, max, flags|IDF_GAME, level)
#define GFVAR(flags, level, name, min, cur, max) _FVAR(name, name, min, cur, max, flags|IDF_GAME, level)
#define GFVARF(flags, level, name, min, cur, max, svbody, ccbody) _FVARF(name, name, min, cur, max, ccbody, flags|IDF_GAME, level)
#define GSVARN(flags, level, name, global, cur) _SVAR(name, global, cur, flags|IDF_GAME, level)
#define GSVAR(flags, level, name, cur) _SVAR(name, name, cur, flags|IDF_GAME, level)
#define GSVARF(flags, level, name, cur, svbody, ccbody) _SVARF(name, name, cur, ccbody, flags|IDF_GAME, level)
#elif defined(CPP_GAME_SERVER)
#define G(name) (sv_##name)
#define IDF_GAME (IDF_SERVER|IDF_REWRITE)
#define GICOMMAND(flags, level, name, nargs, proto, svbody, ccbody) ICOMMANDKNS(flags|(IDF_GAME&~IDF_REWRITE), level, "sv_" #name, ID_COMMAND, ICOMMANDNAME(sv_##name), nargs, proto, svbody)
#define GVARN(flags, level, name, global, min, cur, max) _VAR(sv_##name, global, min, cur, max, flags|IDF_GAME, level)
#define GVAR(flags, level, name, min, cur, max) _VAR(sv_##name, sv_##name, min, cur, max, flags|IDF_GAME, level)
#define GVARF(flags, level, name, min, cur, max, svbody, ccbody) _VARF(sv_##name, sv_##name, min, cur, max, svbody, flags|IDF_GAME, level)
#define GFVARN(flags, level, name, global, min, cur, max) _FVAR(sv_##name, global, min, cur, max, flags|IDF_GAME, level)
#define GFVAR(flags, level, name, min, cur, max) _FVAR(sv_##name, sv_##name, min, cur, max, flags|IDF_GAME, level)
#define GFVARF(flags, level, name, min, cur, max, svbody, ccbody) _FVARF(sv_##name, sv_##name, min, cur, max, svbody, flags|IDF_GAME, level)
#define GSVARN(flags, level, name, global, cur) _SVAR(sv_##name, global, cur, flags|IDF_GAME, level)
#define GSVAR(flags, level, name, cur) _SVAR(sv_##name, sv_##name, cur, flags|IDF_GAME, level)
#define GSVARF(flags, level, name, cur, svbody, ccbody) _SVARF(sv_##name, sv_##name, cur, svbody, flags|IDF_GAME, level)
#else
#define G(name) (name)
#define PHYS(name) (G(name)*G(name##scale))
#define GICOMMAND(flags, level, n, g, proto, svbody, ccbody)
#define GVARN(flags, level, name, global, min, cur, max) extern int name
#define GVAR(flags, level, name, min, cur, max) extern int name
#define GVARF(flags, level, name, min, cur, max, svbody, ccbody) extern int name
#define GVARN(flags, level, name, global, min, cur, max) extern int name
#define GVAR(flags, level, name, min, cur, max) extern int name
#define GVARF(flags, level, name, min, cur, max, svbody, ccbody) extern int name
#define GFVARN(flags, level, name, global, min, cur, max) extern float name
#define GFVAR(flags, level, name, min, cur, max) extern float name
#define GFVARF(flags, level, name, min, cur, max, svbody, ccbody) extern float name
#define GSVARN(flags, level, name, global, cur) extern char *name
#define GSVAR(flags, level, name, cur) extern char *name
#define GSVARF(flags, level, name, cur, svbody, ccbody) extern char *name
#endif
// MPVDECL for game variables, through any G*VAR macro taking (flags, level, name, ...)
#define MPVGDECL(decl, flags, level, name, ...) decl(flags|IDF_VARIANT, level, name, __VA_ARGS__); decl(flags|IDF_VARIANTALT, level, name##alt, __VA_ARGS__)

#ifdef CPP_ENGINE_COMMAND
SVARR(validxname, "null int float str any code macro ident cstr cany word pop cond");
VARR(validxnull, VAL_NULL);
SVARR(valnamenull, "Null");
VARR(validxint, VAL_INT);
SVARR(valnameint, "Integer");
VARR(validxfloat, VAL_FLOAT);
SVARR(valnamefloat, "Float");
VARR(validxstr, VAL_STR);
SVARR(valnamestr, "String");
VARR(validxany, VAL_ANY);
SVARR(valnameany, "Any");
VARR(validxcode, VAL_CODE);
SVARR(valnamecode, "Code");
VARR(validxmacro, VAL_MACRO);
SVARR(valnamemacro, "Macro");
VARR(validxident, VAL_IDENT);
SVARR(valnameident, "Identifier");
VARR(validxlocal, VAL_LOCAL);
SVARR(valnamelocal, "Local");
VARR(validxcstr, VAL_CSTR);
SVARR(valnamecstr, "Constant-string");
VARR(validxcany, VAL_CANY);
SVARR(valnamecany, "Constant-any");
VARR(validxword, VAL_WORD);
SVARR(valnameword, "Word");
VARR(validxpop, VAL_POP);
SVARR(valnamepop, "Pop");
VARR(validxcond, VAL_COND);
SVARR(valnamecond, "Conditional");
VARR(validxmax, VAL_MAX);
SVARR(ididxname, "var fvar svar command alias local do doargs if result not and or");
VARR(ididxvar, ID_VAR);
SVARR(idnamevar, "Integer-variable");
VARR(ididxfvar, ID_FVAR);
SVARR(idnamefvar, "Float-variable");
VARR(ididxsvar, ID_SVAR);
SVARR(idnamesvar, "String-variable");
VARR(ididxcommand, ID_COMMAND);
SVARR(idnamecommand, "Command");
VARR(ididxalias, ID_ALIAS);
SVARR(idnamealias, "Alias");
VARR(ididxlocal, ID_LOCAL);
SVARR(idnamelocal, "Local");
VARR(ididxdo, ID_DO);
SVARR(idnamedo, "Do");
VARR(ididxdoargs, ID_DOARGS);
SVARR(idnamedoargs, "Do-arguments");
VARR(ididxif, ID_IF);
SVARR(idnameif, "If-condition");
VARR(ididxresult, ID_RESULT);
SVARR(idnameresult, "Result");
VARR(ididxnot, ID_NOT);
SVARR(idnamenot, "Not-condition");
VARR(ididxand, ID_AND);
SVARR(idnameand, "And-condition");
VARR(ididxor, ID_OR);
SVARR(idnameor, "Or-condition");
VARR(ididxmax, ID_MAX);
VARR(idbitmax, (1<<ID_VAR)|(1<<ID_FVAR)|(1<<ID_SVAR)|(1<<ID_COMMAND)|(1<<ID_ALIAS)|(1<<ID_LOCAL)|(1<<ID_DO)|(1<<ID_DOARGS)|(1<<ID_IF)|(1<<ID_RESULT)|(1<<ID_NOT)|(1<<ID_AND)|(1<<ID_OR));
SVARR(idfidxname, "init persist readonly rewrite map complete texture client server hex unknown arg preload gamepreload gamemod namecomplete emuvar meta local noecho safe lifted variant variantalt");
VARR(idfbitinit, IDF_INIT);
SVARR(idfnameinit, "Initialiser");
VARR(idfbitpersist, IDF_PERSIST);
SVARR(idfnamepersist, "Persistent");
VARR(idfbitreadonly, IDF_READONLY);
SVARR(idfnamereadonly, "Read-only");
VARR(idfbitrewrite, IDF_REWRITE);
SVARR(idfnamerewrite, "Rewrite");
VARR(idfbitmap, IDF_MAP);
SVARR(idfnamemap, "Map");
VARR(idfbitcomplete, IDF_COMPLETE);
SVARR(idfnamecomplete, "Complete");
VARR(idfbittexture, IDF_TEXTURE);
SVARR(idfnametexture, "Texture");
VARR(idfbitclient, IDF_CLIENT);
SVARR(idfnameclient, "Client");
VARR(idfbitserver, IDF_SERVER);
SVARR(idfnameserver, "Server");
VARR(idfbithex, IDF_HEX);
SVARR(idfnamehex, "Hexadecimal");
VARR(idfbitunknown, IDF_UNKNOWN);
SVARR(idfnameunknown, "Unknown");
VARR(idfbitarg, IDF_ARG);
SVARR(idfnamearg, "Argument");
VARR(idfbitpreload, IDF_PRELOAD);
SVARR(idfnamepreload, "Preload");
VARR(idfbitgamepreload, IDF_GAMEPRELOAD);
SVARR(idfnamegamepreload, "Game-preload");
VARR(idfbitgamemod, IDF_GAMEMOD);
SVARR(idfnamegamemod, "Game-modifier");
VARR(idfbitnamecomplete, IDF_NAMECOMPLETE);
SVARR(idfnamenamecomplete, "Name-complete");
VARR(idfbitemuvar, IDF_EMUVAR);
SVARR(idfnameemuvar, "Emulated-variable");
VARR(idfbitmeta, IDF_META);
SVARR(idfnamemeta, "Meta");
VARR(idfbitlocal, IDF_LOCAL);
SVARR(idfnamelocal, "Local");
VARR(idfbitnoecho, IDF_NOECHO);
SVARR(idfnamenoecho, "No-echo");
VARR(idfbitsafe, IDF_SAFE);
SVARR(idfnamesafe, "Safe");
VARR(idfbitvariant, IDF_VARIANT);
SVARR(idfnamevariant, "Variant");
VARR(idfbitvariantalt, IDF_VARIANTALT);
SVARR(idfnamevariantalt, "Variant-alternate");
VARR(varidxmax, VAR_MAX);
VARR(varidxmin, VAR_MIN);
FVARR(fvaridxmax, FVAR_MAX);
FVARR(fvaridxmin, FVAR_MIN);
FVARR(fvaridxnonzero, FVAR_NONZERO);
#endif // CPP_ENGINE_COMMAND
