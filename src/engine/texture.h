struct GlobalShaderParamState
{
    const char *name;
    union
    {
        float fval[32];
        int ival[32];
        uint uval[32];
        uchar buf[32*sizeof(float)];
    };
    int version;

    static int nextversion;

    void resetversions();

    void changed()
    {
        if(++nextversion < 0) resetversions();
        version = nextversion;
    }
};

struct ShaderParamBinding
{
    int loc, size;
    GLenum format;
};

struct GlobalShaderParamUse : ShaderParamBinding
{

    GlobalShaderParamState *param;
    int version;

    void flush()
    {
        if(version == param->version) return;
        switch(format)
        {
            case GL_BOOL:
            case GL_FLOAT:      glUniform1fv_(loc, size, param->fval); break;
            case GL_BOOL_VEC2:
            case GL_FLOAT_VEC2: glUniform2fv_(loc, size, param->fval); break;
            case GL_BOOL_VEC3:
            case GL_FLOAT_VEC3: glUniform3fv_(loc, size, param->fval); break;
            case GL_BOOL_VEC4:
            case GL_FLOAT_VEC4: glUniform4fv_(loc, size, param->fval); break;
            case GL_INT:        glUniform1iv_(loc, size, param->ival); break;
            case GL_INT_VEC2:   glUniform2iv_(loc, size, param->ival); break;
            case GL_INT_VEC3:   glUniform3iv_(loc, size, param->ival); break;
            case GL_INT_VEC4:   glUniform4iv_(loc, size, param->ival); break;
            case GL_UNSIGNED_INT:      glUniform1uiv_(loc, size, param->uval); break;
            case GL_UNSIGNED_INT_VEC2: glUniform2uiv_(loc, size, param->uval); break;
            case GL_UNSIGNED_INT_VEC3: glUniform3uiv_(loc, size, param->uval); break;
            case GL_UNSIGNED_INT_VEC4: glUniform4uiv_(loc, size, param->uval); break;
            case GL_FLOAT_MAT2: glUniformMatrix2fv_(loc, 1, GL_FALSE, param->fval); break;
            case GL_FLOAT_MAT3: glUniformMatrix3fv_(loc, 1, GL_FALSE, param->fval); break;
            case GL_FLOAT_MAT4: glUniformMatrix4fv_(loc, 1, GL_FALSE, param->fval); break;
        }
        version = param->version;
    }
};

struct LocalShaderParamState : ShaderParamBinding
{
    const char *name;
};

struct SlotShaderParam
{
    enum
    {
        REUSE = 1<<0
    };

    const char *name;
    int loc, flags, palette, palindex;
    float val[4];
};

struct SlotShaderParamState : LocalShaderParamState
{
    int flags, palette, palindex;
    float val[4];

    SlotShaderParamState() : palette(0), palindex(0) {}
    SlotShaderParamState(const SlotShaderParam &p)
    {
        name = p.name;
        loc = -1;
        size = 1;
        format = GL_FLOAT_VEC4;
        flags = p.flags;
        palette = p.palette;
        palindex = p.palindex;
        memcpy(val, p.val, sizeof(val));
    }
};

#define SHADER_ENUM(en, um) \
    en(um, Default, DEFAULT, 0) en(um, World, WORLD, 1<<0) en(um, Environment Map, ENVMAP, 1<<1) en(um, Refract, REFRACT, 1<<2) \
    en(um, Option, OPTION, 1<<3) en(um, Dynamic, DYNAMIC, 1<<4) en(um, Triplanar, TRIPLANAR, 1<<5) \
    en(um, Invlaid, INVALID, 1<<6) en(um, Deferred, DEFERRED, 1<<7) \
    en(um, On Demand, ONDEMAND, 1<<8)
ENUM_ALN(SHADER);

#define MAXVARIANTROWS 32

enum { SHADER_UNBUILT = 0, SHADER_ASKED, SHADER_STARTED, SHADER_BUILT }; // how far a shader's program is: the driver may still be compiling one that's started

struct Slot;
struct VSlot;

struct UniformLoc
{
    const char *name, *blockname;
    int loc, version, binding, stride, offset, size;
    void *data;
    UniformLoc(const char *name = NULL, const char *blockname = NULL, int binding = -1, int stride = -1) : name(name), blockname(blockname), loc(-1), version(-1), binding(binding), stride(stride), offset(-1), size(-1), data(NULL) {}
};

struct AttribLoc
{
    const char *name;
    int loc;
    AttribLoc(const char *name = NULL, int loc = -1) : name(name), loc(loc) {}
};

struct FragDataLoc
{
    const char *name;
    int loc;
    GLenum format;
    int index;
    FragDataLoc(const char *name = NULL, int loc = -1, GLenum format = GL_FALSE, int index = 0) : name(name), loc(loc), format(format), index(index) {}
};

struct Shader
{
    static Shader *lastshader;

    char *name, *vsstr, *psstr, *defer;
    int defsrc = -1, defline = 0, fromsrc = -1, fromline = 0; // the file and line that defined it, and that called the alias that did, for its compile errors
    int type, build;
    GLuint program, vsobj, psobj;
    vector<SlotShaderParamState> defaultparams;
    vector<GlobalShaderParamUse> globalparams;
    vector<LocalShaderParamState> localparams;
    vector<uchar> localparamremap;
    Shader *variantshader;
    vector<Shader *> variants;
    ushort *variantrows;
    bool standard, forced, used, mapdef, defermap, ondemand; // ondemand: neither it nor its variants are compiled until something asks for them
    Shader *reusevs, *reuseps;
    vector<UniformLoc> uniformlocs;
    vector<AttribLoc> attriblocs;
    vector<FragDataLoc> fragdatalocs;
    const void *owner;

    Shader() : name(NULL), vsstr(NULL), psstr(NULL), defer(NULL), type(SHADER_DEFAULT), build(SHADER_UNBUILT), program(0), vsobj(0), psobj(0), variantshader(NULL), variantrows(NULL), standard(false), forced(false), used(false), mapdef(false), defermap(false), ondemand(false), reusevs(NULL), reuseps(NULL), owner(NULL)
    {
    }

    ~Shader()
    {
        DELETEA(name);
        DELETEA(vsstr);
        DELETEA(psstr);
        DELETEA(defer);
        DELETEA(variantrows);
    }

    void allocparams(Slot *slot = NULL);
    void setslotparams(Slot &slot);
    void setslotparams(Slot &slot, VSlot &vslot);
    void bindprograms();

    void flushparams(Slot *slot = NULL)
    {
        if(!program) return; // the loading screen can draw with one that's still to be compiled again, which has yet to find its parameters
        if(!used) { allocparams(slot); used = true; }
        loopv(globalparams) globalparams[i].flush();
    }

    void force();

    bool invalid() const { return (type&SHADER_INVALID)!=0; }
    bool deferred() const { return (type&SHADER_DEFERRED)!=0; }
    bool loaded() const { return !(type&(SHADER_DEFERRED|SHADER_INVALID)); }

    bool hasoption() const { return (type&SHADER_OPTION)!=0; }

    bool isdynamic() const { return (type&SHADER_DYNAMIC)!=0; }

    static bool isnull(const Shader *s);

    bool isnull() const { return isnull(this); }

    int numvariants(int row) const
    {
        if(row < 0 || row >= MAXVARIANTROWS || !variantrows) return 0;
        return variantrows[row+1] - variantrows[row];
    }

    Shader *getvariant(int col, int row) const
    {
        if(row < 0 || row >= MAXVARIANTROWS || col < 0 || !variantrows) return NULL;
        int start = variantrows[row], end = variantrows[row+1];
        return col < end - start ? variants[start + col] : NULL;
    }

    void addvariant(int row, Shader *s)
    {
        if(row < 0 || row >= MAXVARIANTROWS || variants.length() >= int(USHRT_MAX)) return;
        if(!variantrows) { variantrows = new ushort[MAXVARIANTROWS+1]; memset(variantrows, 0, (MAXVARIANTROWS+1)*sizeof(ushort)); }
        variants.insert(variantrows[row+1], s);
        for(int i = row+1; i <= MAXVARIANTROWS; ++i) ++variantrows[i];
    }

    // the one drawn with for a variant, which can be a lower one
    Shader *pickvariant(int col, int row)
    {
        if(variantrows)
        {
            int start = variantrows[row], end = variantrows[row+1];
            for(col = min(start + col, end-1); col >= start; --col) if(!variants[col]->invalid()) return variants[col];
        }
        return this;
    }

    void setvariant_(int col, int row)
    {
        Shader *s = pickvariant(col, row);
        if(lastshader!=s) s->bindprograms();
    }

    void setvariant(int col, int row)
    {
        if(isnull() || !loaded()) return;
        setvariant_(col, row);
        lastshader->flushparams();
    }

    void setvariant(int col, int row, Slot &slot)
    {
        if(isnull() || !loaded()) return;
        setvariant_(col, row);
        lastshader->flushparams(&slot);
        lastshader->setslotparams(slot);
    }

    void setvariant(int col, int row, Slot &slot, VSlot &vslot)
    {
        if(isnull() || !loaded()) return;
        setvariant_(col, row);
        lastshader->flushparams(&slot);
        lastshader->setslotparams(slot, vslot);
    }

    void set_()
    {
        if(lastshader!=this) bindprograms();
    }

    void set()
    {
        if(isnull() || !loaded()) return;
        set_();
        lastshader->flushparams();
    }

    void set(Slot &slot)
    {
        if(isnull() || !loaded()) return;
        set_();
        lastshader->flushparams(&slot);
        lastshader->setslotparams(slot);
    }

    void set(Slot &slot, VSlot &vslot)
    {
        if(isnull() || !loaded()) return;
        set_();
        lastshader->flushparams(&slot);
        lastshader->setslotparams(slot, vslot);
    }

    void ask();
    void start();
    bool compiled() const;
    bool finish();
    GLuint getobj(bool vs);
    void cleanup(bool full = false);

    static int uniformlocversion();
};

struct GlobalShaderParam
{
    const char *name;
    GlobalShaderParamState *param;

    GlobalShaderParam(const char *name) : name(name), param(NULL) {}

    GlobalShaderParamState *resolve()
    {
        extern GlobalShaderParamState *getglobalparam(const char *name);
        if(!param) param = getglobalparam(name);
        param->changed();
        return param;
    }

    void setf(float x = 0, float y = 0, float z = 0, float w = 0)
    {
        GlobalShaderParamState *g = resolve();
        g->fval[0] = x;
        g->fval[1] = y;
        g->fval[2] = z;
        g->fval[3] = w;
    }
    void set(const vec &v, float w = 0) { setf(v.x, v.y, v.z, w); }
    void set(const vec2 &v, float z = 0, float w = 0) { setf(v.x, v.y, z, w); }
    void set(const vec4 &v) { setf(v.x, v.y, v.z, v.w); }
    void set(const plane &p) { setf(p.x, p.y, p.z, p.offset); }
    void set(const matrix2 &m) { memcpy(resolve()->fval, m.a.v, sizeof(m)); }
    void set(const matrix3 &m) { memcpy(resolve()->fval, m.a.v, sizeof(m)); }
    void set(const matrix4 &m) { memcpy(resolve()->fval, m.a.v, sizeof(m)); }

    template<class T>
    void setv(const T *v, int n = 1) { memcpy(resolve()->buf, v, n*sizeof(T)); }

    void seti(int x = 0, int y = 0, int z = 0, int w = 0)
    {
        GlobalShaderParamState *g = resolve();
        g->ival[0] = x;
        g->ival[1] = y;
        g->ival[2] = z;
        g->ival[3] = w;
    }
    void set(const ivec &v, int w = 0) { seti(v.x, v.y, v.z, w); }
    void set(const ivec2 &v, int z = 0, int w = 0) { seti(v.x, v.y, z, w); }
    void set(const ivec4 &v) { seti(v.x, v.y, v.z, v.w); }

    void setu(uint x = 0, uint y = 0, uint z = 0, uint w = 0)
    {
        GlobalShaderParamState *g = resolve();
        g->uval[0] = x;
        g->uval[1] = y;
        g->uval[2] = z;
        g->uval[3] = w;
    }

    template<class T>
    T *reserve(int n = 1) { return (T *)resolve()->buf; }
};

struct LocalShaderParam
{
    const char *name;
    int loc;

    LocalShaderParam(const char *name) : name(name), loc(-1) {}

    LocalShaderParamState *resolve()
    {
        Shader *s = Shader::lastshader;
        if(!s) return NULL;
        if(!s->localparamremap.inrange(loc))
        {
            extern int getlocalparam(const char *name);
            if(loc == -1) loc = getlocalparam(name);
            if(!s->localparamremap.inrange(loc)) return NULL;
        }
        uchar remap = s->localparamremap[loc];
        return s->localparams.inrange(remap) ? &s->localparams[remap] : NULL;
    }

    void setf(float x = 0, float y = 0, float z = 0, float w = 0)
    {
        ShaderParamBinding *b = resolve();
        if(b) switch(b->format)
        {
            case GL_BOOL:
            case GL_FLOAT:      glUniform1f_(b->loc, x); break;
            case GL_BOOL_VEC2:
            case GL_FLOAT_VEC2: glUniform2f_(b->loc, x, y); break;
            case GL_BOOL_VEC3:
            case GL_FLOAT_VEC3: glUniform3f_(b->loc, x, y, z); break;
            case GL_BOOL_VEC4:
            case GL_FLOAT_VEC4: glUniform4f_(b->loc, x, y, z, w); break;
            case GL_INT:        glUniform1i_(b->loc, int(x)); break;
            case GL_INT_VEC2:   glUniform2i_(b->loc, int(x), int(y)); break;
            case GL_INT_VEC3:   glUniform3i_(b->loc, int(x), int(y), int(z)); break;
            case GL_INT_VEC4:   glUniform4i_(b->loc, int(x), int(y), int(z), int(w)); break;
            case GL_UNSIGNED_INT:      glUniform1ui_(b->loc, uint(x)); break;
            case GL_UNSIGNED_INT_VEC2: glUniform2ui_(b->loc, uint(x), uint(y)); break;
            case GL_UNSIGNED_INT_VEC3: glUniform3ui_(b->loc, uint(x), uint(y), uint(z)); break;
            case GL_UNSIGNED_INT_VEC4: glUniform4ui_(b->loc, uint(x), uint(y), uint(z), uint(w)); break;
        }
    }
    void set(const vec &v, float w = 0) { setf(v.x, v.y, v.z, w); }
    void set(const vec2 &v, float z = 0, float w = 0) { setf(v.x, v.y, z, w); }
    void set(const vec4 &v) { setf(v.x, v.y, v.z, v.w); }
    void set(const plane &p) { setf(p.x, p.y, p.z, p.offset); }
    void setv(const float *f, int n = 1) { ShaderParamBinding *b = resolve(); if(b) glUniform1fv_(b->loc, n, f); }
    void setv(const vec *v, int n = 1) { ShaderParamBinding *b = resolve(); if(b) glUniform3fv_(b->loc, n, v->v); }
    void setv(const vec2 *v, int n = 1) { ShaderParamBinding *b = resolve(); if(b) glUniform2fv_(b->loc, n, v->v); }
    void setv(const vec4 *v, int n = 1) { ShaderParamBinding *b = resolve(); if(b) glUniform4fv_(b->loc, n, v->v); }
    void setv(const plane *p, int n = 1) { ShaderParamBinding *b = resolve(); if(b) glUniform4fv_(b->loc, n, p->v); }
    void setv(const matrix2 *m, int n = 1) { ShaderParamBinding *b = resolve(); if(b) glUniformMatrix2fv_(b->loc, n, GL_FALSE, m->a.v); }
    void setv(const matrix3 *m, int n = 1) { ShaderParamBinding *b = resolve(); if(b) glUniformMatrix3fv_(b->loc, n, GL_FALSE, m->a.v); }
    void setv(const matrix4 *m, int n = 1) { ShaderParamBinding *b = resolve(); if(b) glUniformMatrix4fv_(b->loc, n, GL_FALSE, m->a.v); }
    void set(const matrix2 &m) { setv(&m); }
    void set(const matrix3 &m) { setv(&m); }
    void set(const matrix4 &m) { setv(&m); }

    template<class T>
    void sett(T x, T y, T z, T w)
    {
        ShaderParamBinding *b = resolve();
        if(b) switch(b->format)
        {
            case GL_FLOAT:      glUniform1f_(b->loc, x); break;
            case GL_FLOAT_VEC2: glUniform2f_(b->loc, x, y); break;
            case GL_FLOAT_VEC3: glUniform3f_(b->loc, x, y, z); break;
            case GL_FLOAT_VEC4: glUniform4f_(b->loc, x, y, z, w); break;
            case GL_BOOL:
            case GL_INT:        glUniform1i_(b->loc, x); break;
            case GL_BOOL_VEC2:
            case GL_INT_VEC2:   glUniform2i_(b->loc, x, y); break;
            case GL_BOOL_VEC3:
            case GL_INT_VEC3:   glUniform3i_(b->loc, x, y, z); break;
            case GL_BOOL_VEC4:
            case GL_INT_VEC4:   glUniform4i_(b->loc, x, y, z, w); break;
            case GL_UNSIGNED_INT:      glUniform1ui_(b->loc, x); break;
            case GL_UNSIGNED_INT_VEC2: glUniform2ui_(b->loc, x, y); break;
            case GL_UNSIGNED_INT_VEC3: glUniform3ui_(b->loc, x, y, z); break;
            case GL_UNSIGNED_INT_VEC4: glUniform4ui_(b->loc, x, y, z, w); break;
        }
    }
    void seti(int x = 0, int y = 0, int z = 0, int w = 0) { sett<int>(x, y, z, w); }
    void set(const ivec &v, int w = 0) { seti(v.x, v.y, v.z, w); }
    void set(const ivec2 &v, int z = 0, int w = 0) { seti(v.x, v.y, z, w); }
    void set(const ivec4 &v) { seti(v.x, v.y, v.z, v.w); }
    void setv(const int *i, int n = 1) { ShaderParamBinding *b = resolve(); if(b) glUniform1iv_(b->loc, n, i); }
    void setv(const ivec *v, int n = 1) { ShaderParamBinding *b = resolve(); if(b) glUniform3iv_(b->loc, n, v->v); }
    void setv(const ivec2 *v, int n = 1) { ShaderParamBinding *b = resolve(); if(b) glUniform2iv_(b->loc, n, v->v); }
    void setv(const ivec4 *v, int n = 1) { ShaderParamBinding *b = resolve(); if(b) glUniform4iv_(b->loc, n, v->v); }

    void setu(uint x = 0, uint y = 0, uint z = 0, uint w = 0) { sett<uint>(x, y, z, w); }
    void setv(const uint *u, int n = 1) { ShaderParamBinding *b = resolve(); if(b) glUniform1uiv_(b->loc, n, u); }
    void set(const bvec &v, int w = 0) { setu(v.x, v.y, v.z, w); }
    void set(const bvec4 &v) { setu(v.x, v.y, v.z, v.w); }
};

#define LOCALPARAM(name, vals) do { static LocalShaderParam param( #name ); param.set(vals); } while(0)
#define LOCALPARAMF(name, ...) do { static LocalShaderParam param( #name ); param.setf(__VA_ARGS__); } while(0)
#define LOCALPARAMI(name, ...) do { static LocalShaderParam param( #name ); param.seti(__VA_ARGS__); } while(0)
#define LOCALPARAMV(name, vals, num) do { static LocalShaderParam param( #name ); param.setv(vals, num); } while(0)
#define GLOBALPARAM(name, vals) do { static GlobalShaderParam param( #name ); param.set(vals); } while(0)
#define GLOBALPARAMF(name, ...) do { static GlobalShaderParam param( #name ); param.setf(__VA_ARGS__); } while(0)
#define GLOBALPARAMI(name, ...) do { static GlobalShaderParam param( #name ); param.seti(__VA_ARGS__); } while(0)
#define GLOBALPARAMV(name, vals, num) do { static GlobalShaderParam param( #name ); param.setv(vals, num); } while(0)

#define SETSHADER(name, ...) \
    do { \
        static Shader *name##shader = NULL; \
        if(!name##shader) name##shader = lookupshaderbyname(#name); \
        if(name##shader) name##shader->set(__VA_ARGS__); \
    } while(0)
#define SETVARIANT(name, ...) \
    do { \
        static Shader *name##shader = NULL; \
        if(!name##shader) name##shader = lookupshaderbyname(#name); \
        if(name##shader) name##shader->setvariant(__VA_ARGS__); \
    } while(0)

extern Shader *shader(int type, char *name, char *vs, char *ps, bool mapdef = false, bool overwrite = false);
extern void resetmapshaders();
extern int savemapshaders(stream *h);

struct ImageData
{
    int w, h, bpp, pitch;
    uchar *data;
    void *owner;
    void (*freefunc)(void *);

    ImageData()
        : data(NULL), owner(NULL), freefunc(NULL)
    {}


    ImageData(int nw, int nh, int nbpp)
    {
        setdata(NULL, nw, nh, nbpp);
    }

    ImageData(int nw, int nh, int nbpp, uchar *data)
        : owner(NULL), freefunc(NULL)
    {
        setdata(data, nw, nh, nbpp);
    }

    ImageData(SDL_Surface *s) { wrap(s); }
    ~ImageData() { cleanup(); }

    void setdata(uchar *ndata, int nw, int nh, int nbpp)
    {
        w = nw;
        h = nh;
        bpp = nbpp;
        pitch = w*bpp;
        data = ndata ? ndata : new uchar[w*h*bpp];
        if(!ndata) { owner = this; freefunc = NULL; }
    }

    void disown()
    {
        data = NULL;
        owner = NULL;
        freefunc = NULL;
    }

    void cleanup()
    {
        if(owner==this) delete[] data;
        else if(freefunc) (*freefunc)(owner);
        disown();
    }

    void replace(ImageData &d)
    {
        cleanup();
        *this = d;
        if(owner == &d) owner = this;
        d.disown();
    }

    void wrap(SDL_Surface *s)
    {
        setdata((uchar *)s->pixels, s->w, s->h, s->format->BytesPerPixel);
        pitch = s->pitch;
        owner = s;
        freefunc = (void (*)(void *))SDL_FreeSurface;
    }
};

// management of texture slots
// each texture slot can have multiple texture frames, of which currently only the first is used
// additional frames can be used for various shaders

struct TextureAnim
{
    int delay, x, y, w, h, skip, count;
    bool throb;
    TextureAnim() : delay(0), x(0), y(0), skip(0), count(0), throb(false) {}
};

extern int texturepause;

// what an image is for, which decides how it can be made smaller
enum
{
    TEXKIND_OTHER = 0, // left as it is unless it has <compress>
    TEXKIND_COLOUR,
    TEXKIND_NORMAL,    // may lose its blue, which unpackbump() in shaders puts back
    TEXKIND_DATA       // a mixer or masks, with channels that have nothing to do with each other
};

extern Uint32 getclockticks();

struct Texture;
extern void canceltexture(Texture *t);

// how a slot's texture was made, which can be from two images, so it can be made again from more than its name
struct texsource
{
    char *name, *combine;
    int type, combinetype;
    bool premul, hidden;

    texsource(const char *name, const char *combine, int type, int combinetype, bool premul, bool hidden) : name(newstring(name)), combine(combine ? newstring(combine) : NULL),
        type(type), combinetype(combinetype), premul(premul), hidden(hidden) {}
    ~texsource()
    {
        delete[] name;
        delete[] combine;
    }

private:
    texsource(const texsource &);
    texsource &operator=(const texsource &);
};

struct Texture
{
    enum
    {
        IMAGE      = 0,
        CUBEMAP    = 1,
        TYPE       = 0xFF,

        STUB       = 1<<8,
        TRANSIENT  = 1<<9,
        COMPRESSED = 1<<10,
        ALPHA      = 1<<11,
        MIRROR     = 1<<12,
        GC         = 1<<13,
        COMPOSITE  = 1<<14,
        NOBLUE     = 1<<15, // a normal map that has only red and green
        FLAGS      = 0xFF00
    };

    char *name, *comp, *args;
    int type, w, h, xs, ys, bpp, tclamp, used, frame, delay, last, rendered;
    bool mipmap, canreduce, throb, mapdef;
    vector<GLuint> frames;
    GLuint id, fbo;
    GLenum format;
    uchar *alphamask;
    int owner, phase; // what its memory was first counted as, so it stays that when reloaded
    int kind; // what it was loaded for, one of TEXKIND_*
    int wanted; // the world it was last asked for in, see assetworld
    int failed; // the world it couldn't be brought back in
    uint loading; // the job loading it, during which it shows its placeholder
    int shown; // when it finished loading during play, to fade in from, or 0
    uint waiting; // for a composite, the job of an image it was drawn without
    bool kept; // for a composite, it shows what it had before it was made again, and hasn't been drawn since
    bvec4 colour; // its average, for a slot's texture or one shown before it has loaded
    bool coloured; // whether that is known
    bool maskused; // something has asked for the alpha mask
    bool freed; // a map change freed its pixels, or it's a skin nothing has drawn yet; they're loaded when it's next wanted
    bool needed; // a load is waiting for it
    bool mapped; // loading for the map, whose kept pictures are drawn again after the last of these
    bool guessed; // its placeholder isn't from its own colour
    bool maskless; // its alpha mask couldn't be made
    int priority, nextpriority; // while it's loading
    uint masking; // the job making its alpha mask
    int detail; // the size it was lowered to, or 0 if it has all of it
    bool viewlowered; // that was for what's in view, rather than by eviction
    int seen, seenstart; // when the main view last drew it, and since when it has without a break
    float need; // the most pixels one repeat of it covered on screen lately, see needtexels()
    int needtime; // when it last needed that many, or 0 if it isn't known
    GLuint blurry; // what it was lowered to, shown while the whole of it is loading
    int asked; // when the match last asked for it, which keeps more of its detail
    int evictions; // since the world was loaded
    bool whole; // it was loaded without the levels to lower it to
    bool evicted; // freed whole during play to stay within the memory budget
    texsource *source; // for a slot's

    Texture() : comp(NULL), args(NULL), bpp(0), used(0), frame(0), delay(0), last(0), rendered(0), canreduce(false), throb(false), mapdef(false), id(0), fbo(0), format(0), alphamask(NULL), owner(ASSET_OTHER), phase(ASSETPHASE_STARTUP), kind(TEXKIND_OTHER), wanted(0), failed(0), loading(0), shown(0), waiting(0), kept(false), colour(128, 128, 128, 255), coloured(false), maskused(false), freed(false),
        needed(false), mapped(false), guessed(false), maskless(false), priority(0), nextpriority(0), masking(0),
        detail(0), viewlowered(false), seen(0), seenstart(0), need(0), needtime(0), blurry(0), asked(0), evictions(0), whole(false), evicted(false), source(NULL)
    {
        frames.shrink(0);
    }

    ~Texture()
    {
        DELETEA(comp);
        DELETEA(args);
        DELETEP(source);
        cleanup();
    }

    void cleanup()
    {
        canceltexture(this);
        DELETEA(alphamask);

        if(fbo)
        {
            glDeleteFramebuffers_(1, &fbo);
            fbo = 0;
        }

        if(frames.empty() && id) glDeleteTextures(1, &id);
        else loopvk(frames) if(frames[k])
        {
            if(frames[k])
            {
                if(frames[k] == id) id = 0; // using a frame directly
                glDeleteTextures(1, &frames[k]);
                frames[k] = 0;
            }
        }
        frames.shrink(0);

        id = 0;
        detail = 0;
        whole = false;
        maskless = false;
        delay = last = 0;
        format = 0;
        rendered = 0;
        kept = false;
    }

    GLuint idframe(int idx)
    {
        if(!frames.empty())
            return frames[clamp(idx, 0, frames.length()-1)];
        return id;
    }

    GLuint getframe(float amt)
    {
        if(!frames.empty())
            return frames[clamp(int((frames.length()-1)*amt), 0, frames.length()-1)];
        return id;
    }

    GLuint retframe(int cur, int total)
    {
        if(!frames.empty())
            return frames[clamp((frames.length()-1)*cur/min(1, total), 0, frames.length()-1)];
        return id;
    }

    bool paused(int ticks)
    {
        return used < last && texturepause && ticks - used >= texturepause;
    }

    // a negative delay is a fixed rate, which the minimum delay doesn't slow
    int update(int &d, int ticks, int mindelay = -1)
    {
        if(!delay || paused(ticks)) return -1;
        int elapsed = ticks - last, wait = abs(delay);
        if(delay > 0 && mindelay >= 0 && wait < mindelay) wait = mindelay;
        if(elapsed < wait) return -1;
        d = wait;
        return elapsed;
    }
};
extern hashnameset<Texture> textures;

#define TEX_ENUM(en, um) \
    en(um, Diffuse, DIFFUSE) en(um, Normalp, NORMAL) en(um, Glow, GLOW) en(um, Environment, ENVMAP) \
    en(um, Specular, SPEC) en(um, Depth, DEPTH) en(um, Alpha, ALPHA) en(um, Displacement, DISPMAP) \
    en(um, Detail Diffuse, DETAIL_DIFFUSE) en(um, Detail Normal, DETAIL_NORMAL) en(um, Detail Displacement, DETAIL_DISPMAP) \
    en(um, Unknown, UNKNOWN) en(um, Maximum, MAX)
ENUM_DLN(TEX);

ENUM_VAR(TEX_BLENDMAP, TEX_UNKNOWN);
ENUM_VAR(TEX_EARLY_DEPTH, TEX_UNKNOWN + 1);
ENUM_VAR(TEX_CURRENT_LIGHT, TEX_UNKNOWN + 2);
ENUM_VAR(TEX_CURRENT_DEPTH, TEX_UNKNOWN + 3);
ENUM_VAR(TEX_BLENDINDEX, TEX_UNKNOWN + 4);
ENUM_VAR(TEX_TOUCHTEX, TEX_SPEC); // the lit tiles of touch textures, as world shaders never read a spec map of their own

ENUM_VAR(TEX_TYPES, TEX_DISPMAP + 1); // NOTE: core texture types end before detail textures start

#define GRASSHEADS 3 // kinds of head a texture's grass may grow, each with its shape, colour, share, size, size variance, stiffness and stalk
#define GRASSHEADVARIANCE 0.2f // heads are up to this much bigger or smaller than their size, unless the texture says

enum
{
    VSLOT_SHPARAM = 0,
    VSLOT_SCALE,
    VSLOT_ROTATION,
    VSLOT_OFFSET,
    VSLOT_SCROLL,
    VSLOT_LAYER,
    VSLOT_ALPHA,
    VSLOT_COLOR,
    VSLOT_PALETTE,
    VSLOT_COAST,
    VSLOT_REFRACT,
    VSLOT_DETAIL,
    VSLOT_ANGLE,
    VSLOT_SHADOW,
    VSLOT_GRASSBLADESHAPE, // a tint over the grass in maps before version 59, which is only imported
    VSLOT_GRASSCOLOURROOT,
    VSLOT_GRASSCOLOURMIDDLE,
    VSLOT_GRASSCOLOURTIP,
    VSLOT_GRASSBLEND,
    VSLOT_GRASSDENSITY,
    VSLOT_GRASSWIDTH,
    VSLOT_GRASSHEIGHT,
    VSLOT_GRASSSPEC,
    VSLOT_GRASSNORMALBLEND,
    VSLOT_GRASSRECOVER,
    VSLOT_GRASSTRAMPLEHOLD,
    VSLOT_GRASSCASTSHADOW,
    VSLOT_GRASSSTIFFNESS,
    VSLOT_GRASSANIMMILLIS,
    VSLOT_GRASSANIMSCALE,
    VSLOT_GRASSVARIATION,
    VSLOT_GRASSMOTTLE,
    VSLOT_GRASSMOTTLESIZE,
    VSLOT_GRASSBLADETAPER,
    VSLOT_GRASSHEADSHAPE,
    VSLOT_GRASSHEADCOLOUR = VSLOT_GRASSHEADSHAPE + GRASSHEADS,
    VSLOT_GRASSHEADSHARE = VSLOT_GRASSHEADCOLOUR + GRASSHEADS,
    VSLOT_GRASSHEADSIZE = VSLOT_GRASSHEADSHARE + GRASSHEADS,
    VSLOT_GRASSHEADVARIANCE = VSLOT_GRASSHEADSIZE + GRASSHEADS,
    VSLOT_GRASSHEADSTIFFNESS = VSLOT_GRASSHEADVARIANCE + GRASSHEADS,
    VSLOT_GRASSHEADSTALKHEIGHT = VSLOT_GRASSHEADSTIFFNESS + GRASSHEADS,
    VSLOT_GRASSHEADSTALKWIDTH = VSLOT_GRASSHEADSTALKHEIGHT + GRASSHEADS,
    VSLOT_GRASSHEADSTALKTAPER = VSLOT_GRASSHEADSTALKWIDTH + GRASSHEADS,
    VSLOT_GRASSHEADACCENT = VSLOT_GRASSHEADSTALKTAPER + GRASSHEADS,
    VSLOT_GRASSHEADSTALKSHAPE = VSLOT_GRASSHEADACCENT + GRASSHEADS,
    VSLOT_GRASSFRONDRIBBONS = VSLOT_GRASSHEADSTALKSHAPE + GRASSHEADS,
    VSLOT_GRASSFRONDWAVES,
    VSLOT_GRASSFRONDSWING,
    VSLOT_GRASSFRONDRUFFLE,
    VSLOT_GRASSFRONDRIPPLE,
    VSLOT_GRASSELEMENTS,
    VSLOT_GRASSSCORCHHOLD,
    VSLOT_GRASSSCORCHREGROW,
    VSLOT_TOUCHTEXFADE,
    VSLOT_TOUCHTEXBY,
    VSLOT_TOUCHTEX,
    VSLOT_NUM
};
static_assert(VSLOT_NUM <= 128, "too many vslot properties for the changed bits");

// a bit for each VSLOT_ property, in two words
struct vslotmask
{
    ullong bits[2];

    vslotmask() : bits{0, 0} {}
    vslotmask(ullong lo, ullong hi) : bits{lo, hi} {}

    static vslotmask bit(int n) { vslotmask m; m.bits[n>>6] = 1ULL<<(n&63); return m; }
    static vslotmask range(int lo, int hi) { vslotmask m; for(int n = lo; n < hi; n++) m.bits[n>>6] |= 1ULL<<(n&63); return m; }
    static vslotmask all() { return vslotmask(VSLOT_NUM >= 64 ? ~0ULL : (1ULL<<(VSLOT_NUM&63)) - 1, VSLOT_NUM <= 64 ? 0 : (VSLOT_NUM >= 128 ? ~0ULL : (1ULL<<(VSLOT_NUM&63)) - 1)); }

    explicit operator bool() const { return bits[0] || bits[1]; }
    bool operator==(const vslotmask &o) const { return bits[0] == o.bits[0] && bits[1] == o.bits[1]; }
    bool operator!=(const vslotmask &o) const { return !(*this == o); }
    vslotmask operator|(const vslotmask &o) const { return vslotmask(bits[0] | o.bits[0], bits[1] | o.bits[1]); }
    vslotmask operator&(const vslotmask &o) const { return vslotmask(bits[0] & o.bits[0], bits[1] & o.bits[1]); }
    vslotmask operator~() const { return vslotmask(~bits[0], ~bits[1]); }
    vslotmask &operator|=(const vslotmask &o) { bits[0] |= o.bits[0]; bits[1] |= o.bits[1]; return *this; }
    vslotmask &operator&=(const vslotmask &o) { bits[0] &= o.bits[0]; bits[1] &= o.bits[1]; return *this; }
};
#define VSLOTBIT(n) vslotmask::bit(n)
#define VSLOTALL vslotmask::all() // every changed bit
#define VSLOTGRASS vslotmask::range(VSLOT_GRASSBLADESHAPE, VSLOT_TOUCHTEXFADE) // every grass setting's bit

#define DEFAULT_ALPHA_FRONT 0.5f
#define DEFAULT_ALPHA_BACK 0.0f

// the kinds of head a texture's grass grows, each with its shape, colour and accent, 0 colour for none and 0 accent for the shape's
struct VSlotGrassHead
{
    int shape = 0, colour = 0, accent = 0;
    float share = 0; // the share of the blades that grows it, or 0 for the usual share
    float size = 1, variance = GRASSHEADVARIANCE; // how big it is against its usual size, and how much more or less it may be
    float stiffness = -1; // how far it resists the wind and trampling, or -1 for its shape's usual stiffness
    float stalkheight = 0, stalkwidth = 0, stalktaper = -1; // its stalk against its shape's usual, 0 for the usual, and how far it narrows, -1 for the usual
    int stalkshape = -1; // the blade shape around its stalk, -1 for its head shape's

    bool operator==(const VSlotGrassHead &o) const
    {
        return shape == o.shape && colour == o.colour && accent == o.accent && share == o.share && size == o.size && variance == o.variance && stiffness == o.stiffness &&
               stalkheight == o.stalkheight && stalkwidth == o.stalkwidth && stalktaper == o.stalktaper && stalkshape == o.stalkshape;
    }
};

// a texture's grass settings, which only the few textures with grass have
struct VSlotGrass
{
    int colours[3] = { 0, 0, 0 }; // at the root, middle and tip, 0 for no grass or to keep the one below
    int bladeshape = 0; // the shape around its blades
    int height = 0, recover = 0, castshadow = 0, animmillis = 0, mottlesize = 0;
    float blend = 0, density = 0, width = 0;
    float spec = -1, normalblend = -1, tramplehold = -1, stiffness = -1, animscale = -1, variation = -1, mottle = -1, bladetaper = -1;
    int elements = -1, scorchhold = 0, scorchregrow = 0; // which elements affect the grass, as bits from fire up, and how long they last and it takes to recover
    int frondribbons = 0; // how many ribbons each blade is drawn as, 0 for a plain blade
    // the waves up each, how far they swing in ribbon widths, how much each ruffles and how fast the waves ripple, below 0 for the usual
    float frondwaves = -1, frondswing = -1, frondruffle = -1, frondripple = -1;
    VSlotGrassHead heads[GRASSHEADS];

    static const VSlotGrass usual;

    bool operator==(const VSlotGrass &o) const
    {
        loopi(GRASSHEADS) if(!(heads[i] == o.heads[i])) return false;
        return colours[0] == o.colours[0] && colours[1] == o.colours[1] && colours[2] == o.colours[2] && bladeshape == o.bladeshape && height == o.height && recover == o.recover &&
               castshadow == o.castshadow && animmillis == o.animmillis && mottlesize == o.mottlesize && blend == o.blend && density == o.density && width == o.width &&
               spec == o.spec && normalblend == o.normalblend && tramplehold == o.tramplehold && stiffness == o.stiffness && animscale == o.animscale &&
               variation == o.variation && mottle == o.mottle && bladetaper == o.bladetaper && elements == o.elements && scorchhold == o.scorchhold &&
               scorchregrow == o.scorchregrow && frondribbons == o.frondribbons && frondwaves == o.frondwaves && frondswing == o.frondswing &&
               frondruffle == o.frondruffle && frondripple == o.frondripple;
    }
    int getcolour(int n) const { while(n > 0 && !colours[n]) n--; return colours[n]; }
};

struct VSlot
{
    Slot *slot;
    VSlot *next;
    int index;
    vslotmask changed; // a bit for each VSLOT_ property set
    vector<SlotShaderParam> params;
    bool linked;
    float scale;
    int rotation;
    vec angle;
    ivec2 offset;
    vec2 scroll;
    int layer, detail, palette, palindex;
    float shadow, alphafront, alphaback;
    vec colorscale, colorscalealt;
    vec glowcolor;
    float coastscale;
    float refractscale;
    vec refractcolor;
    VSlotGrass *grass; // the grass settings, or NULL while none are set, which is all of them at their usual values
    int touchtex, touchtexfade, touchtexby; // the texture shown where touched, how long a touched tile takes to fade back, and what can touch it, as TOUCHTEX_ bits or -1 for all

    Texture *loadthumbnail();

    VSlot(Slot *slot = NULL, int index = -1) : slot(slot), next(NULL), index(index), changed(), grass(NULL)
    {
        reset();
        if(slot) addvariant(slot);
    }
    VSlot(const VSlot &o) : slot(o.slot), next(o.next), index(o.index), changed(o.changed), params(o.params), linked(o.linked), scale(o.scale), rotation(o.rotation),
        angle(o.angle), offset(o.offset), scroll(o.scroll), layer(o.layer), detail(o.detail), palette(o.palette), palindex(o.palindex), shadow(o.shadow),
        alphafront(o.alphafront), alphaback(o.alphaback), colorscale(o.colorscale), colorscalealt(o.colorscalealt), glowcolor(o.glowcolor), coastscale(o.coastscale),
        refractscale(o.refractscale), refractcolor(o.refractcolor), grass(o.grass ? new VSlotGrass(*o.grass) : NULL), touchtex(o.touchtex), touchtexfade(o.touchtexfade),
        touchtexby(o.touchtexby)
    {
    }
    VSlot &operator=(const VSlot &o)
    {
        if(this == &o) return *this;
        VSlotGrass *copy = o.grass ? new VSlotGrass(*o.grass) : NULL;
        DELETEP(grass);
        slot = o.slot; next = o.next; index = o.index; changed = o.changed; params = o.params; linked = o.linked; scale = o.scale; rotation = o.rotation;
        angle = o.angle; offset = o.offset; scroll = o.scroll; layer = o.layer; detail = o.detail; palette = o.palette; palindex = o.palindex; shadow = o.shadow;
        alphafront = o.alphafront; alphaback = o.alphaback; colorscale = o.colorscale; colorscalealt = o.colorscalealt; glowcolor = o.glowcolor; coastscale = o.coastscale;
        refractscale = o.refractscale; refractcolor = o.refractcolor; grass = copy; touchtex = o.touchtex; touchtexfade = o.touchtexfade; touchtexby = o.touchtexby;
        return *this;
    }
    ~VSlot() { DELETEP(grass); }

    void addvariant(Slot *slot);

    void reset()
    {
        params.setsize(0);
        linked = false;
        scale = 1;
        rotation = 0;
        angle = vec(0, 0, 1);
        offset = ivec2(0, 0);
        scroll = vec2(0, 0);
        layer = detail = palette = palindex = 0;
        alphafront = DEFAULT_ALPHA_FRONT;
        alphaback = DEFAULT_ALPHA_BACK;
        colorscale = vec(1, 1, 1);
        glowcolor = vec(1, 1, 1);
        coastscale = 1;
        refractscale = 0;
        refractcolor = vec(1, 1, 1);
        shadow = 1;
        DELETEP(grass);
        touchtex = touchtexfade = 0;
        touchtexby = -1;
    }

    bool hasgrass() const { return grass && grass->colours[0] != 0; }
    bool hastouchtex() const { return touchtex && touchtexfade > 0; }
    const VSlotGrass &getgrass() const { return grass ? *grass : VSlotGrass::usual; }
    VSlotGrass &editgrass() { if(!grass) grass = new VSlotGrass; return *grass; }
    bool samegrass(const VSlot &o) const { return grass == o.grass || getgrass() == o.getgrass(); }

    vec getcolorscale() const { return vec(palette || palindex ? vec(colorscale).mul(game::getpalette(palette, palindex)) : colorscale); }
    vec getglowcolor() const { return vec(palette || palindex ? vec(glowcolor).mul(game::getpalette(palette, palindex)) : glowcolor).clamp(0.f, 1.f); }

    void cleanup()
    {
        linked = false;
    }

    bool isdynamic() const;
};

#define GRASSHEIGHT 4
#define GRASSDENSITY 2.0f // blades per square unit
#define GRASSWIDTH 0.3f
#define GRASSNORMALBLEND 0.75f // how far blade normals lean towards the ground's, so blades catch light from above
#define GRASSVARIATION 0.5f // how far clumps and blades stray from the grass colours, warmer and drier or cooler and lusher
#define GRASSMOTTLE 0.5f // how much the grass changes across the ground, in broad patches of height, colour and density
#define GRASSMOTTLESIZE 384 // how wide those patches are
#define GRASSSCORCHHOLD 20000 // how long scorched or wilted grass stays that way
#define GRASSSCORCHREGROW 10000 // how long it then takes to recover
#define GRASSSCORCHFLASH 1500 // how long the flash lasts as it catches
#define GRASSSCORCHBRIGHT 3.0f // how bright the flash is against the brightness of the blade
#define GRASSRECOVER 1500 // how long trampled grass takes to stand up
#define GRASSTRAMPLEHOLD 0.05f // the share of that time it stays flat before it starts to rise
#define GRASSFRONDWIDTH 1.3f // a lone ribbon's width, unless the texture says
#define GRASSFRONDHEIGHT 32
#define GRASSFRONDWAVELENGTH 16.0f // the height of each wave up a ribbon, unless the texture sets how many there are
#define GRASSFRONDSWING 0.8f // in ribbon widths
#define GRASSFRONDSWINGMAX 4.0f
#define GRASSFRONDRUFFLE 0.3f
#define GRASSFRONDRIPPLE 1.0f
#define GRASSCOLOUR 0x30481E // grass from a texture old maps had no colours for

// grass colours are 0 for none, or below 0 for a pulse colour, and these other grass settings take -1 for the usual, or the map's for its wind
extern int clampgrasscolour(int colour);
extern int clampgrassbladeshape(int shape);
extern int clampgrassstalkshape(int shape);
extern int clampgrassheadshape(int shape);
static inline float clampgrassmap(float val) { return val < 0 ? -1 : min(val, 1.0f); }
#define GRASSELEMENTS 7 // every element affects grass
#define GRASSSCORCHHOLDMAX 40000 // these keep the longest recovery within the 60 seconds a stamp lasts, even for the slowest blade
#define GRASSSCORCHREGROWMAX 15000
static inline int clampgrasselements(int val) { return val < 0 ? -1 : min(val, int(GRASSELEMENTS)); }
static inline int clampgrassscorchhold(int val) { return clamp(val, 0, int(GRASSSCORCHHOLDMAX)); }
static inline int clampgrassscorchregrow(int val) { return clamp(val, 0, int(GRASSSCORCHREGROWMAX)); }
#define TOUCHTEXFADEMAX 60000 // the longest a touched tile takes to fade back
static inline int clamptouchtexfade(int val) { return clamp(val, 0, int(TOUCHTEXFADEMAX)); }
static inline int clamptouchtexby(int val) { return val < 0 ? -1 : min(val, int(TOUCHTEX_ALL)); }
static inline int clampgrassfrondribbons(int val) { return clamp(val, 0, 3); }
static inline float clampgrassfrondrate(float val) { return val < 0 ? -1 : min(val, 16.0f); }
static inline float clampgrassfrondswing(float val) { return val < 0 ? -1 : min(val, GRASSFRONDSWINGMAX); }
static inline int clampgrassmottlesize(int size) { return size > 0 ? clamp(size, 16, 4096) : 0; }
static inline float clampgrassstalk(float scale) { return scale > 0 ? clamp(scale, 0.1f, 4.0f) : 0.0f; }

struct Slot
{
    enum { OCTA, MATERIAL, DECAL };

    struct Tex
    {
        int type;
        Texture *t;
        char *name;
        int combined;

        Tex() : t(NULL), name(NULL), combined(-1) {}
        Tex(const Tex &o) : type(o.type), t(o.t), name(o.name ? newstring(o.name) : NULL), combined(o.combined) {}
        Tex &operator=(const Tex &o)
        {
            if(this == &o) return *this;
            type = o.type; t = o.t; combined = o.combined;
            setname(o.name);
            return *this;
        }
        ~Tex() { DELETEA(name); }

        void setname(const char *s) { char *n = s ? newstring(s) : NULL; DELETEA(name); name = n; }
    };

    int index, smooth;
    vector<Tex> sts;
    Shader *shader;
    vector<SlotShaderParam> params;
    VSlot *variants;
    bool loaded;
    uint texmask;
    Texture *thumbnail;
    char *tags, *group;

    Slot(int index = -1) : index(index), variants(NULL), tags(NULL), group(NULL) { reset(); }
    virtual ~Slot() {}

    virtual int type() const { return OCTA; }
    virtual const char *name() const;

    virtual VSlot &emptyvslot();

    virtual int cancombine(int type) const;
    virtual bool shouldpremul(int type) const { return false; }

    int findtextype(int type, int last = -1) const;

    int texkind(int textype) const;
    void load(int index, Slot::Tex &t);
    void load();

    Texture *loadthumbnail();

    // takes out a texture, freeing its name, which vector::remove would leave behind the end
    void removetex(int i)
    {
        for(int j = i; j < sts.length()-1; j++) swap(sts[j], sts[j+1]);
        sts.drop();
    }

    void reset()
    {
        smooth = -1;
        sts.shrink(0);
        shader = NULL;
        params.setsize(0);
        loaded = false;
        texmask = 0;
        thumbnail = NULL;
        DELETEA(tags);
    }

    void cleanup()
    {
        loaded = false;
        thumbnail = NULL;
        loopv(sts)
        {
            Tex &t = sts[i];
            t.t = NULL;
            t.combined = -1;
        }
    }
};

inline void VSlot::addvariant(Slot *slot)
{
    if(!slot->variants) slot->variants = this;
    else
    {
        VSlot *prev = slot->variants;
        while(prev->next) prev = prev->next;
        prev->next = this;
    }
}

inline bool VSlot::isdynamic() const
{
    return !scroll.iszero() || (slot->shader && slot->shader->isdynamic());
}

struct MatSlot : Slot, VSlot
{
    MatSlot();

    int type() const { return MATERIAL; }
    const char *name() const;

    VSlot &emptyvslot() { return *this; }

    int cancombine(int type) const { return -1; }

    void reset()
    {
        Slot::reset();
        VSlot::reset();
    }

    void cleanup()
    {
        Slot::cleanup();
        VSlot::cleanup();
    }
};

#define DEFAULTDECALDEPTH 1.f
#define DEFAULTDECALFADE  0.5f

struct DecalSlot : Slot, VSlot
{
    float depth, fade;

    DecalSlot(int index = -1) : Slot(index), VSlot(this), depth(DEFAULTDECALDEPTH), fade(DEFAULTDECALFADE) {}

    int type() const { return DECAL; }
    const char *name() const;

    VSlot &emptyvslot() { return *this; }

    int cancombine(int type) const;
    bool shouldpremul(int type) const;

    void reset()
    {
        Slot::reset();
        VSlot::reset();
        depth = DEFAULTDECALDEPTH;
        fade = DEFAULTDECALFADE;
    }

    void cleanup()
    {
        Slot::cleanup();
        VSlot::cleanup();
    }
};

extern void scaleimage(ImageData &s, int w, int h);
extern void texcrop(ImageData &s, ImageData &d, int x, int y, int w, int h);
extern void texmad(ImageData &s, const vec &mul, const vec &add = vec(0 , 0, 0));
extern void findimages();
extern void finishtexture(Texture *t);
extern bool texturebroken(Texture *t);
extern bool texturepending(Texture *t);
extern void needtexture(Texture *t);
extern void requestmaptexture(Texture *t);
extern void prioritizetexture(Texture *t, int priority);
extern float arrivefade(int &arrived); // how much shows of what arrived at that tick, which goes back to 0 once it all does
extern float texturefade(Texture *t);
extern GLuint slotcolour(Texture *t);
extern uint pendingtexture;

// puts back what's bound, as a texture can be loaded in the middle of drawing something
struct texturestate
{
    GLint unit, bound, first, view[4];

    texturestate() : unit(GL_TEXTURE0), bound(0), first(0)
    {
        memset(view, 0, sizeof(view));
        glGetIntegerv(GL_VIEWPORT, view);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &unit);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
        glActiveTexture_(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &first);
    }

    ~texturestate()
    {
        glActiveTexture_(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, first);
        glActiveTexture_(unit);
        glBindTexture(GL_TEXTURE_2D, bound);
        glViewport(view[0], view[1], view[2], view[3]);
    }
};

// for a picture that's kept, such as a mapshot, which during play would otherwise have the placeholders of what's still loading in it
struct texturewhole
{
    bool play;

    texturewhole(bool want = true);
    ~texturewhole();
};

// within an assetloads, code that can go on with a texture that isn't there yet; anything else gets it at once, but during play
// it's the other way around, and only what's denied does
struct texturequeue
{
    static bool on;
    static int denied; // code that has to have them at once also needs what it calls to
    bool old, deny;

    static bool allowed(); // whether a texture may be left loading now

    texturequeue(bool allow = true);
    ~texturequeue()
    {
        on = old;
        if(deny) denied--;
    }
};
extern void updatetextures();
extern int formatsize(GLenum format);

struct texrotation
{
    bool flipx, flipy, swapxy;
};

struct cubemapside
{
    GLenum target;
    const char *name;
    bool flipx, flipy, swapxy;
};

extern const texrotation texrotations[8];
extern const cubemapside cubemapsides[6];
extern Texture *notexture, *blanktexture;
extern Shader *nullshader, *hudshader, *hudrectshader, *hudoutlineshader, *hudtextshader, *hudnotextureshader, *hudbackgroundshader, *nocolorshader, *foggedshader, *foggednotextureshader, *ldrshader, *ldrnotextureshader, *stdworldshader;
extern int maxvsuniforms, maxfsuniforms;

extern Shader *lookupshaderbyname(const char *name);
extern Shader *findshaderbyname(const char *name);
extern Shader *useshaderbyname(const char *name);
extern Shader *generateshader(const char *name, const char *cmd, ...);
extern float *findslotparam(Slot &s, const char *name, float &pal, float &palidx, float *noval = NULL);
extern float *findslotparam(VSlot &s, const char *name, float &pal, float &palidx, float *noval = NULL);
extern void resetslotshader();
extern void setslotshader(Slot &s);
extern void linkslotshader(Slot &s, bool load = true);
extern void linkvslotshader(VSlot &s, bool load = true);
extern void linkslotshaders();
extern const char *getshaderparamname(const char *name, bool insert = true);
extern bool shouldreuseparams(Slot &s, VSlot &p);
extern void setupshaders();
extern void reloadshaders();
extern void cleanupshaders();
extern void countshaders(int &programs, int &used);
extern void askshader(Shader *s);
extern void updateshaders(int millis);
extern void finishshaders();
extern void askblurshaders(int radius);

ENUM_VAR(MAXBLURRADIUS, 7);

extern float blursigma;
extern void setupblurkernel(int radius, float *weights, float *offsets, int stride = 1);
extern void setblurshader(int pass, int size, int radius, float *weights, float *offsets, GLenum target = GL_TEXTURE_2D, bool alpha = false);

enum
{
    IFMT_NONE = 0,
    IFMT_BMP,
    IFMT_PNG,
    IFMT_TGA,
    IFMT_MAX,
};
extern const char *ifmtexts[IFMT_MAX];
extern char *notexturetex, *blanktex, *logotex, *logotexttex, *logocroptex, *icontex;
extern int imageformat;

extern void savepng(const char *filename, ImageData &image, int compress = 9, bool flip = false);
extern void savetga(const char *filename, ImageData &image, int compress = 1, bool flip = false);
extern void saveimage(const char *name, ImageData &image, int format = IFMT_NONE, int compress = 9, bool flip = false, bool skip = false);
extern SDL_Surface *loadsurface(const char *name, bool noload = false);
extern bool loadimage(const char *name, ImageData &image);
extern bool loaddds(const char *filename, ImageData &image);
extern bool loadimage(const char *filename, ImageData &image);

enum
{
    TEXSLOT_NORMAL = 0,
    TEXSLOT_DECAL,
    TEXSLOT_MATERIAL,

    TEXSLOT_TYPES
};

extern MatSlot materialslots[(MATF_VOLUME|MATF_INDEX)+1];
extern MatSlot &lookupmaterialslot(int slot, bool load = true);
extern Slot &lookupslot(int slot, bool load = true);
extern VSlot &lookupvslot(int slot, bool load = true);
extern DecalSlot &lookupdecalslot(int slot, bool load = true);
extern VSlot &universallookup(int slot, int type);
extern VSlot *findvslot(Slot &slot, const VSlot &src, const VSlot &delta);
extern VSlot *editvslot(const VSlot &src, const VSlot &delta);
extern void mergevslot(VSlot &dst, const VSlot &src, const VSlot &delta);
extern void packvslot(vector<uchar> &buf, const VSlot &src);
extern bool unpackvslot(ucharbuf &buf, VSlot &dst, bool delta, bool insert = true);

extern Slot dummyslot;
extern VSlot dummyvslot;
extern DecalSlot dummydecalslot;
extern vector<Slot *> slots;
extern vector<VSlot *> vslots;
extern vector<DecalSlot *> decalslots;

#define _TVAR(f, n, c, m) _SVARF(n, n, c, { if(initing==NOT_INITING && n[0]) textureload(n, m, true); }, f|IDF_TEXTURE, 0)
#define TVAR(f, n, c, m)  _TVAR(f, n, c, m)
