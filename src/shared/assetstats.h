// counts what assets take in memory and how long loading them holds up the main thread, for assetstats and assetreport
//
// GL memory is counted by the calls that allocate and free it, wrapped below, so whatever uses them is counted without doing
// anything; what it's counted as comes from the assetowner in scope when it's allocated

// what memory is for
enum
{
    ASSET_OTHER = 0,
    ASSET_TARGET,       // render targets
    ASSET_SHADOW,       // shadow maps and global illumination
    ASSET_SLOT,         // textures of the map's slots
    ASSET_SKIN,         // textures of models
    ASSET_IMAGE,        // the UI, HUD and any other image
    ASSET_PARTICLE,     // particles and stains
    ASSET_SKY,          // sky and environment maps
    ASSET_MODEL,        // vertices and indices of models
    ASSET_WORLD,        // everything the world is drawn from but its textures
    ASSET_OWNERS
};

// when it was first loaded
enum
{
    ASSETPHASE_STARTUP = 0,
    ASSETPHASE_MAP,
    ASSETPHASE_PRELOAD,
    ASSETPHASE_PLAY,
    ASSETPHASE_MAX
};

// what the main thread is held up by
enum
{
    LOADTIME_NONE = 0,
    LOADTIME_IMAGE,     // reading and decoding images, and the image commands
    LOADTIME_UPLOAD,    // making textures from them
    LOADTIME_MODEL,     // configs, meshes, collision and vertex buffers
    LOADTIME_SOUND,
    LOADTIME_SHADER,
    LOADTIME_SCREEN,    // drawing the loading screen
    LOADTIME_WAIT,      // for the workers
    LOADTIME_MAX
};

struct assetowner
{
    static int current;
    int old;

    assetowner(int owner) : old(current) { current = owner; }
    ~assetowner() { current = old; }
};

struct assetphase
{
    static int current;
    static bool loaded; // something other than playing has happened this frame
    int old;

    // reloading one asset can be part of playing, which load is false for
    assetphase(int phase, bool load = true) : old(current) { current = phase; if(load) loaded = true; }
    ~assetphase() { current = old; }
};

// time goes to the innermost of these only, so a texture a model loads isn't counted as the model too
struct loadtimer
{
    int old;
    const char *name;
    Uint64 start;

    loadtimer(int kind, const char *name = NULL);
    ~loadtimer();
};

// likewise for the steps of a load, which split up what loadbegin() to loadend() covers
struct loadstep
{
    int old;

    loadstep(const char *name);
    ~loadstep();
};

extern void loadbegin(bool map);
extern void loadend();
extern const char *loadstepname();

struct maploadscope
{
    assetphase phase;

    maploadscope() : phase(ASSETPHASE_MAP) { loadbegin(true); }
    ~maploadscope() { loadend(); }
};

// the assets a walk over the models has counted
struct modelmem
{
    int pass; // meshes and skeletons are shared, so each is only counted once a pass
    size_t meshes, bih;

    modelmem(int pass) : pass(pass), meshes(0), bih(0) {}
};

enum { GLMEM_TEXTURE = 0, GLMEM_BUFFER, GLMEM_RENDERBUFFER, GLMEM_TYPES };
enum { GLMEM_ARRAY = 0, GLMEM_ELEMENT, GLMEM_UNIFORM, GLMEM_TEXBUFFER, GLMEM_PACK, GLMEM_BINDINGS };

extern GLuint glmembound[GLMEM_BINDINGS+1];

static inline int glmembinding(GLenum target)
{
    switch(target)
    {
        case GL_ARRAY_BUFFER: return GLMEM_ARRAY;
        case GL_ELEMENT_ARRAY_BUFFER: return GLMEM_ELEMENT;
        case GL_UNIFORM_BUFFER: return GLMEM_UNIFORM;
        case GL_TEXTURE_BUFFER: return GLMEM_TEXBUFFER;
        case GL_PIXEL_PACK_BUFFER: return GLMEM_PACK;
        default: return GLMEM_BINDINGS;
    }
}

extern void glmemimage(GLenum target, int level, size_t size);
extern void glmemstorage(GLenum target, int levels, GLenum format, int w, int h);
extern void glmembuffer(GLenum target, size_t size);
extern void glmemrenderbuffer(int samples, GLenum format, int w, int h);
extern void glmemfree(int type, int n, const GLuint *ids);
extern size_t glmemsize(GLenum format, int w, int h, int d = 1);

// these call what they're named after, then count it

static inline void countTexImage2D(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h, GLint border, GLenum format, GLenum type, const void *pixels)
{
    glTexImage2D(target, level, internal, w, h, border, format, type, pixels);
    glmemimage(target, level, glmemsize(internal, w, h));
}

static inline void countTexImage3D(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h, GLsizei d, GLint border, GLenum format, GLenum type, const void *pixels)
{
    glTexImage3D_(target, level, internal, w, h, d, border, format, type, pixels);
    glmemimage(target, level, glmemsize(internal, w, h, d));
}

static inline void countTexImage2DMultisample(GLenum target, GLsizei samples, GLint internal, GLsizei w, GLsizei h, GLboolean fixed)
{
    glTexImage2DMultisample_(target, samples, internal, w, h, fixed);
    glmemimage(target, 0, glmemsize(internal, w, h)*max(int(samples), 1));
}

static inline void countCompressedTexImage2D(GLenum target, GLint level, GLenum internal, GLsizei w, GLsizei h, GLint border, GLsizei size, const void *data)
{
    glCompressedTexImage2D_(target, level, internal, w, h, border, size, data);
    glmemimage(target, level, size);
}

static inline void countTexStorage2D(GLenum target, GLsizei levels, GLenum internal, GLsizei w, GLsizei h)
{
    glTexStorage2D_(target, levels, internal, w, h);
    glmemstorage(target, levels, internal, w, h);
}

static inline void countBindBuffer(GLenum target, GLuint buffer)
{
    glBindBuffer_(target, buffer);
    glmembound[glmembinding(target)] = buffer;
}

static inline void countBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage)
{
    glBufferData_(target, size, data, usage);
    glmembuffer(target, size);
}

static inline void countRenderbufferStorage(GLenum target, GLenum internal, GLsizei w, GLsizei h)
{
    glRenderbufferStorage_(target, internal, w, h);
    glmemrenderbuffer(1, internal, w, h);
}

static inline void countRenderbufferStorageMultisample(GLenum target, GLsizei samples, GLenum internal, GLsizei w, GLsizei h)
{
    glRenderbufferStorageMultisample_(target, samples, internal, w, h);
    glmemrenderbuffer(samples, internal, w, h);
}

static inline void countDeleteTextures(GLsizei n, const GLuint *ids)
{
    glDeleteTextures(n, ids);
    glmemfree(GLMEM_TEXTURE, n, ids);
}

static inline void countDeleteBuffers(GLsizei n, const GLuint *ids)
{
    glDeleteBuffers_(n, ids);
    glmemfree(GLMEM_BUFFER, n, ids);
}

static inline void countDeleteRenderbuffers(GLsizei n, const GLuint *ids)
{
    glDeleteRenderbuffers_(n, ids);
    glmemfree(GLMEM_RENDERBUFFER, n, ids);
}

// function-like, so the names still refer to the real functions where they're loaded; they're already macros on some platforms
#undef glTexImage2D
#undef glTexImage3D_
#undef glTexImage2DMultisample_
#undef glCompressedTexImage2D_
#undef glTexStorage2D_
#undef glBindBuffer_
#undef glBufferData_
#undef glRenderbufferStorage_
#undef glRenderbufferStorageMultisample_
#undef glDeleteTextures
#undef glDeleteBuffers_
#undef glDeleteRenderbuffers_
#define glTexImage2D(...) countTexImage2D(__VA_ARGS__)
#define glTexImage3D_(...) countTexImage3D(__VA_ARGS__)
#define glTexImage2DMultisample_(...) countTexImage2DMultisample(__VA_ARGS__)
#define glCompressedTexImage2D_(...) countCompressedTexImage2D(__VA_ARGS__)
#define glTexStorage2D_(...) countTexStorage2D(__VA_ARGS__)
#define glBindBuffer_(...) countBindBuffer(__VA_ARGS__)
#define glBufferData_(...) countBufferData(__VA_ARGS__)
#define glRenderbufferStorage_(...) countRenderbufferStorage(__VA_ARGS__)
#define glRenderbufferStorageMultisample_(...) countRenderbufferStorageMultisample(__VA_ARGS__)
#define glDeleteTextures(...) countDeleteTextures(__VA_ARGS__)
#define glDeleteBuffers_(...) countDeleteBuffers(__VA_ARGS__)
#define glDeleteRenderbuffers_(...) countDeleteRenderbuffers(__VA_ARGS__)
