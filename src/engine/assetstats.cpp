// assetstats.cpp: what assets take in memory, what loading each map spent its time on, and loading that held up play

#include "engine.h"
#ifdef __GLIBC__
#include <malloc.h>
#endif

#ifdef WIN32
#include <dxgi1_4.h>
#endif

#ifdef __APPLE__
#include <mach/mach.h>
#elif !defined(WIN32)
#include <unistd.h>
#endif

#ifdef __linux__
#include <sys/resource.h>
#endif

#ifndef GL_TEXTURE_BINDING_RECTANGLE
#define GL_TEXTURE_BINDING_RECTANGLE 0x84F6
#endif
#ifndef GL_TEXTURE_BINDING_2D_MULTISAMPLE
#define GL_TEXTURE_BINDING_2D_MULTISAMPLE 0x9104
#endif

extern hashnameset<model *> models;
extern bool hasext(const char *ext);

int assetowner::current = ASSET_OTHER, assetphase::current = ASSETPHASE_STARTUP;
bool assetphase::loaded = false;
int assetworld = 1; // goes up with each world loaded, so what was asked for since can be told from what only an earlier one used

static const char * const ownernames[ASSET_OWNERS] = { "Other", "Render targets", "Shadow maps and GI", "Map textures", "Model skins", "UI, HUD and images", "Particles and stains", "Sky and envmaps", "Model geometry", "World geometry" };
static const char * const phasenames[ASSETPHASE_MAX] = { "Startup", "Map", "Play" };
static const char * const timenames[LOADTIME_MAX] = { "none", "image", "upload", "model", "sound", "shader", "screen", "wait" };

#define ASSETMIB(size) (double(size)/(1<<20))
VAR(IDF_PERSIST, assetslowframe, 1, 4, 1000); // time spent loading in one frame past which assetstats counts it as slow
VAR(IDF_PERSIST, assetstatinterval, 100, 1000, 60000); // how often the assetstats readout is updated
#define ASSETFRAMETIMES 500 // frame times are counted by the millisecond up to this

// GL memory

struct glmem
{
    size_t faces[6]; // the size of each side of a cube map, everything else uses the first
    uchar owner, phase;

    glmem() : owner(ASSET_OTHER), phase(ASSETPHASE_STARTUP) { memset(faces, 0, sizeof(faces)); }

    size_t size() const
    {
        size_t total = 0;
        loopi(6) total += faces[i];
        return total;
    }
};

struct glmemcount
{
    size_t size;
    int count;

    void add(size_t n, int c) { size += n; count += c; }
};

GLuint glmembound[GLMEM_BINDINGS+1] = { 0 };

static hashtable<GLuint, glmem> *glmems = new hashtable<GLuint, glmem>[GLMEM_TYPES]; // never deleted, as global surfaces free their textures on exit, on Windows after this file's own globals are gone
static glmemcount glowners[ASSET_OWNERS] = { { 0, 0 } }, glphases[ASSETPHASE_MAX] = { { 0, 0 } }, gltotal = { 0, 0 };

static void glmemadd(const glmem &m, bool add)
{
    size_t size = m.size();
    if(add)
    {
        glowners[m.owner].add(size, 1);
        glphases[m.phase].add(size, 1);
        gltotal.add(size, 1);
    }
    else
    {
        glowners[m.owner].add(-size, -1);
        glphases[m.phase].add(-size, -1);
        gltotal.add(-size, -1);
    }
}

// replaces the size of one side of an allocation, or adds to it for the levels of a texture after the first
static void glmemset(int type, GLuint id, int face, size_t size, bool more = false, int owner = -1)
{
    if(!id) return;
    glmem *m = glmems[type].access(id);
    if(m)
    {
        if(!more && m->faces[face] == size) return; // streamed buffers are given fresh storage of the same size over and over
        glmemadd(*m, false);
    }
    else
    {
        m = &glmems[type][id];
        *m = glmem();
        m->owner = owner >= 0 ? owner : assetowner::current;
        m->phase = assetphase::current;
        if(type == GLMEM_BUFFER && m->owner == ASSET_SKIN) m->owner = ASSET_MODEL;
        else if(type == GLMEM_RENDERBUFFER && m->owner == ASSET_OTHER) m->owner = ASSET_TARGET;
    }
    m->faces[face] = more ? m->faces[face] + size : size;
    glmemadd(*m, true);
}

void glmemfree(int type, int n, const GLuint *ids)
{
    loopi(n)
    {
        glmem *m = ids[i] ? glmems[type].access(ids[i]) : NULL;
        if(!m) continue;
        glmemadd(*m, false);
        glmems[type].remove(ids[i]);
    }
}

size_t texturememory(GLuint id)
{
    glmem *m = id ? glmems[GLMEM_TEXTURE].access(id) : NULL;
    return m ? m->size() : 0;
}

// everything goes with the context
void glmemclear()
{
    loopi(GLMEM_TYPES) glmems[i].clear();
    memset(glowners, 0, sizeof(glowners));
    memset(glphases, 0, sizeof(glphases));
    memset(&gltotal, 0, sizeof(gltotal));
    memset(glmembound, 0, sizeof(glmembound));
}

// drivers keep three channel formats as four, and pick the block format for the generic compressed ones
size_t glmemsize(GLenum format, int w, int h, int d)
{
    int bits = 32;
    switch(format)
    {
        case GL_COMPRESSED_RED: case GL_COMPRESSED_RED_RGTC1: case GL_COMPRESSED_RGB: case GL_COMPRESSED_RGB_S3TC_DXT1_EXT: case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT:
        case GL_COMPRESSED_LUMINANCE: case GL_COMPRESSED_LUMINANCE_LATC1_EXT: case GL_COMPRESSED_ALPHA:
            return size_t((w+3)/4)*((h+3)/4)*d*8;
        case GL_COMPRESSED_RG: case GL_COMPRESSED_RG_RGTC2: case GL_COMPRESSED_RGBA: case GL_COMPRESSED_RGBA_S3TC_DXT3_EXT: case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:
        case GL_COMPRESSED_LUMINANCE_ALPHA: case GL_COMPRESSED_LUMINANCE_ALPHA_LATC2_EXT:
            return size_t((w+3)/4)*((h+3)/4)*d*16;

        case GL_RED: case GL_R8: case GL_R3_G3_B2: case GL_ALPHA: case GL_ALPHA8: case GL_LUMINANCE: case GL_LUMINANCE8: case GL_STENCIL_INDEX8:
        case GL_R8UI: case GL_R8I:
            bits = 8; break;

        case GL_RG: case GL_RG8: case GL_R16: case GL_R16F: case GL_RGB5: case GL_RGB565: case GL_RGBA4: case GL_RGB5_A1:
        case GL_ALPHA16: case GL_LUMINANCE16: case GL_LUMINANCE_ALPHA: case GL_LUMINANCE8_ALPHA8: case GL_DEPTH_COMPONENT16:
        case GL_RG8UI: case GL_RG8I: case GL_R16UI: case GL_R16I:
            bits = 16; break;

        case GL_RGB16: case GL_RGB16F: case GL_RGBA16: case GL_RGBA16F: case GL_RG32F:
        case GL_RGB16UI: case GL_RGB16I: case GL_RGBA16UI: case GL_RGBA16I: case GL_RG32UI: case GL_RG32I:
            bits = 64; break;

        case GL_RGB32F: case GL_RGBA32F: case GL_RGB32UI: case GL_RGB32I: case GL_RGBA32UI: case GL_RGBA32I:
            bits = 128; break;
    }
    return size_t(w)*h*d*bits/8;
}

static int glmemface(GLenum target)
{
    return target >= GL_TEXTURE_CUBE_MAP_POSITIVE_X && target <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z ? target - GL_TEXTURE_CUBE_MAP_POSITIVE_X : 0;
}

// the texture an allocation is for; these are rare enough to ask GL, which is always right about it
static GLuint glmemtexture(GLenum target)
{
    GLint id = 0;
    switch(target)
    {
        case GL_TEXTURE_2D: glGetIntegerv(GL_TEXTURE_BINDING_2D, &id); break;
        case GL_TEXTURE_RECTANGLE: glGetIntegerv(GL_TEXTURE_BINDING_RECTANGLE, &id); break;
        case GL_TEXTURE_3D: glGetIntegerv(GL_TEXTURE_BINDING_3D, &id); break;
        case GL_TEXTURE_2D_MULTISAMPLE: glGetIntegerv(GL_TEXTURE_BINDING_2D_MULTISAMPLE, &id); break;
        default: glGetIntegerv(GL_TEXTURE_BINDING_CUBE_MAP, &id); break;
    }
    return id;
}

void glmemimage(GLenum target, int level, size_t size)
{
    glmemset(GLMEM_TEXTURE, glmemtexture(target), glmemface(target), size, level > 0);
}

void glmemstorage(GLenum target, int levels, GLenum format, int w, int h)
{
    size_t size = 0;
    loopi(levels) size += glmemsize(format, max(w>>i, 1), max(h>>i, 1));
    GLuint id = glmemtexture(target);
    loopi(target == GL_TEXTURE_CUBE_MAP ? 6 : 1) glmemset(GLMEM_TEXTURE, id, i, size);
}

void glmembuffer(GLenum target, size_t size)
{
    glmemset(GLMEM_BUFFER, glmembound[glmembinding(target)], 0, size);
}

void glmemrenderbuffer(int samples, GLenum format, int w, int h)
{
    GLint id = 0;
    glGetIntegerv(GL_RENDERBUFFER_BINDING, &id);
    glmemset(GLMEM_RENDERBUFFER, id, 0, glmemsize(format, w, h)*max(samples, 1));
}

// what the driver says of the whole card, other programs included, or false if it doesn't
static bool cardmemory(int &used, int &total)
{
    static int supported = -1;
    if(supported < 0) supported = hasext("GL_NVX_gpu_memory_info") ? 1 : 0;
    if(!supported) return false;
    GLint kb = 0, avail = 0;
    glGetIntegerv(0x9048, &kb); // GL_GPU_MEMORY_INFO_TOTAL_AVAILABLE_MEMORY_NVX
    glGetIntegerv(0x9049, &avail); // GL_GPU_MEMORY_INFO_CURRENT_AVAILABLE_VIDMEM_NVX
    if(kb <= 0) return false;
    total = kb/1024;
    used = (kb - avail)/1024;
    return true;
}

// system memory

// what the process has in memory, or 0 if it isn't known; what was swapped out is still the game's, and on a machine short of
// memory it can be most of it, so none of these are only what's resident
static size_t processmemory()
{
#if defined(WIN32)
    struct memcounters { DWORD size, faults; SIZE_T peakworking, working, pools[4], pagefile, peakpagefile, committed; } counters; // PROCESS_MEMORY_COUNTERS_EX
    typedef BOOL (WINAPI *meminfofunc)(HANDLE, memcounters *, DWORD);
    static meminfofunc meminfo = (meminfofunc)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "K32GetProcessMemoryInfo");
    memset(&counters, 0, sizeof(counters));
    counters.size = sizeof(counters);
    return meminfo && meminfo(GetCurrentProcess(), &counters, sizeof(counters)) ? max(counters.committed, counters.pagefile) : 0; // the same, but Wine only gives the second
#elif defined(__APPLE__)
    // compressed memory is in this too, and so is some of what the GPU uses when it shares memory with the system
    task_vm_info_data_t info;
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    memset(&info, 0, sizeof(info));
    return task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &count) == KERN_SUCCESS ? size_t(info.phys_footprint) : 0;
#else
    FILE *f = fopen("/proc/self/status", "r");
    if(!f) return 0;
    string line;
    unsigned long resident = 0, swapped = 0;
    while(fgets(line, sizeof(line), f))
    {
        sscanf(line, "VmRSS: %lu", &resident);
        sscanf(line, "VmSwap: %lu", &swapped);
    }
    fclose(f);
    return (size_t(resident) + swapped)<<10;
#endif
}

// what Windows says of the GPU, which OpenGL has no way to ask for on every driver

#ifdef WIN32
static struct dxgimemory
{
    bool tried;
    IDXGIAdapter3 *adapter;
    size_t own; // bytes

    dxgimemory() : tried(false), adapter(NULL), own(0) {}

    // whether an adapter is the one OpenGL draws with, as laptops can have two
    static bool matches(const DXGI_ADAPTER_DESC1 &desc, const LUID *luid)
    {
        if(luid) return desc.AdapterLuid.LowPart == luid->LowPart && desc.AdapterLuid.HighPart == luid->HighPart;
        const char *renderer = (const char *)glGetString(GL_RENDERER);
        char name[4*sizeof(desc.Description)/sizeof(desc.Description[0]) + 1];
        if(!renderer || !WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof(name), NULL, NULL) || !name[0]) return false;
        return strstr(renderer, name) || (renderer[0] && strstr(name, renderer));
    }

    void find()
    {
        if(tried) return;
        tried = true;
        static const GUID factoryid = { 0x770aae78, 0xf26f, 0x4dba, { 0xa8, 0x29, 0x25, 0x3c, 0x83, 0xd1, 0xb3, 0x87 } }, // IDXGIFactory1
                          adapterid = { 0x645967a4, 0x1392, 0x4310, { 0xa7, 0x98, 0x80, 0x53, 0xce, 0x3e, 0x93, 0xfd } }; // IDXGIAdapter3
        typedef HRESULT (WINAPI *createfunc)(REFIID, void **);
        HMODULE lib = LoadLibraryA("dxgi.dll"); // kept, as the adapter is
        createfunc create = lib ? (createfunc)(void *)GetProcAddress(lib, "CreateDXGIFactory1") : NULL;
        IDXGIFactory1 *factory = NULL;
        if(!create || FAILED(create(factoryid, (void **)&factory)) || !factory) return;

        LUID luid;
        bool known = false;
        if(hasext("GL_EXT_memory_object_win32") || hasext("GL_EXT_semaphore_win32"))
        {
            typedef void (APIENTRY *getbytesfunc)(GLenum, GLubyte *);
            getbytesfunc getbytes = (getbytesfunc)SDL_GL_GetProcAddress("glGetUnsignedBytevEXT");
            if(getbytes)
            {
                memset(&luid, 0, sizeof(luid));
                getbytes(0x9599, (GLubyte *)&luid); // GL_DEVICE_LUID_EXT
                known = luid.LowPart || luid.HighPart;
            }
        }

        IDXGIAdapter1 *found = NULL, *a = NULL;
        for(UINT i = 0; !found && SUCCEEDED(factory->EnumAdapters1(i, &a)); i++)
        {
            DXGI_ADAPTER_DESC1 desc;
            if(SUCCEEDED(a->GetDesc1(&desc)) && !(desc.Flags&DXGI_ADAPTER_FLAG_SOFTWARE) && matches(desc, known ? &luid : NULL))
            {
                found = a;
                own = desc.DedicatedVideoMemory;
            }
            else a->Release();
        }
        if(found)
        {
            if(FAILED(found->QueryInterface(adapterid, (void **)&adapter))) adapter = NULL; // before Windows 10
            found->Release();
        }
        factory->Release();
    }

    // what it's willing to let the game have and what the game takes, in the GPU's own memory and with what it shares of the system's
    bool get(size_t &ownlimit, size_t &limit, size_t &used)
    {
        find();
        DXGI_QUERY_VIDEO_MEMORY_INFO local, shared;
        if(!adapter || FAILED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local)) ||
            FAILED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &shared))) return false;
        ownlimit = local.Budget;
        limit = local.Budget + shared.Budget;
        used = local.CurrentUsage + shared.CurrentUsage;
        return limit > 0;
    }
} dxgi;
#endif

// memory budget

extern bool mesa, intel, nvidia;

VAR(IDF_PERSIST, assetbudget, 0, 0, 1<<16); // MiB, 0 is worked out from the machine

static void resetbudget();
VARF(IDF_PERSIST, assetbudgetownshare, 10, 75, 100, resetbudget()); // percent of a GPU's own memory that an automatic assetbudget takes
VARF(IDF_PERSIST, assetbudgetsystemshare, 5, 35, 90, resetbudget()); // percent of system memory that an automatic assetbudget takes when the GPU shares it
VARF(IDF_PERSIST, assetbudgetownmin, 0, 1536, 65536, resetbudget()); // a GPU with less memory of its own than this is taken to share system memory, as those that do only have a small part set aside
VARF(IDF_PERSIST, assetbudgetunknown, 256, 2048, 65536, resetbudget()); // the most GPU memory the game takes when nothing says how much there is
VAR(IDF_PERSIST, assetbudgetcounted, 10, 87, 100); // percent of the GPU memory the driver gives the game that the game's own count comes to
VAR(IDF_PERSIST, assetbudgetsharedcounted, 10, 90, 100); // percent of the memory the driver gives the game that its own count comes to when the GPU shares system memory, on top of assetbudgetshareddriver
VAR(IDF_PERSIST, assetbudgetshareddriver, 0, 130, 4096); // memory the driver takes for itself, whatever is loaded, when the GPU shares system memory
VAR(IDF_PERSIST, assetbudgetroom, 10, 90, 100); // percent of the assetbudget that what's in view has to stay under for its detail to come back
VAR(IDF_PERSIST, assetbudgettime, 0, 100, 10000); // how often memory is checked against the assetbudget
VAR(IDF_PERSIST, assetbudgetstall, 100, 1000, 60000); // a gap between frames longer than this counts as nothing having been drawn
VAR(IDF_PERSIST, assetbudgetresume, 0, 2000, 60000); // how long the game draws after a stall before any memory is freed, so what's in view is known again

struct memorybudget
{
    bool known, shared;
    size_t automatic, gpulimit; // the limit is only for when the driver says nothing

    memorybudget() : known(false), shared(false), automatic(0), gpulimit(0) {}

    void find()
    {
        known = true;
        size_t system = size_t(max(SDL_GetSystemRAM(), 1024)), own = 0;
        GLint kb[4] = { 0, 0, 0, 0 };
        if(hasext("GL_NVX_gpu_memory_info")) glGetIntegerv(0x9047, kb); // GL_GPU_MEMORY_INFO_DEDICATED_VIDMEM_NVX
        else if(hasext("GL_ATI_meminfo")) glGetIntegerv(0x87FC, kb); // GL_TEXTURE_FREE_MEMORY_ATI, all there is to go by
        own = size_t(max(kb[0], 0))/1024;
#ifdef WIN32
        dxgi.find();
        if(dxgi.own) own = dxgi.own>>20;
#endif
        // Mesa gives system memory as the GPU's own for Intel chips, which share it
        shared = !own || (!nvidia && own < size_t(assetbudgetownmin)) || (mesa && intel && own >= system/4 && own <= system);
        automatic = (shared ? system*assetbudgetsystemshare : own*assetbudgetownshare)/100;
        gpulimit = own ? 0 : assetbudgetunknown;
#ifdef WIN32
        size_t ownlimit = 0, limit = 0, used = 0;
        if(dxgi.get(ownlimit, limit, used))
        {
            if(!shared) { if(ownlimit) automatic = min(automatic, ownlimit>>20); }
            else gpulimit = limit>>20;
        }
#endif
    }
};
static memorybudget budget;

// works it out again when it's next asked for
static void resetbudget() { budget.known = false; }

static bool overbudget = false; // when last checked
static bool budgetstuck = false; // and there was nothing left to free
static size_t budgetram = 0;
static int evictions = 0, reloads = 0, lowerings = 0, raisings = 0; // since the world was loaded, the last two of what's in view

#define RECENTSECONDS 30

// how often something happened lately, which shows whether it settles
struct recentcount
{
    int counts[RECENTSECONDS], second; // the last one counted in

    recentcount() : second(0) { memset(counts, 0, sizeof(counts)); }

    void add(int n)
    {
        int now = getclockticks()/1000;
        if(now - second >= RECENTSECONDS) memset(counts, 0, sizeof(counts));
        else while(second < now) counts[++second%RECENTSECONDS] = 0;
        second = now;
        counts[now%RECENTSECONDS] += n;
    }

    int total()
    {
        add(0);
        int n = 0;
        loopi(RECENTSECONDS) n += counts[i];
        return n;
    }
};
static recentcount recentevictions, recentreloads;

static void addevictions(int n)
{
    evictions += n;
    if(n) recentevictions.add(n);
}

void assetreloaded()
{
    reloads++;
    recentreloads.add(1);
}
void detailraised() { raisings++; }

static size_t budgetsize() // MiB
{
    if(!budget.known) budget.find();
    return assetbudget ? size_t(assetbudget) : budget.automatic;
}

// what the driver takes for that much by our own count
static size_t drivertakes(size_t size) { return size/(budget.shared ? assetbudgetsharedcounted : assetbudgetcounted)*100; }

static size_t budgetgpu() { return drivertakes(gltotal.size) + (budget.shared ? size_t(assetbudgetshareddriver)<<20 : 0); }
static size_t budgetused() { return budgetgpu() + (budget.shared ? budgetram : 0); }

// whether the game takes more than its budget, going by the system memory found by the last checkbudget()
bool budgetexcess()
{
    size_t size = budgetsize();
    return budgetused() > size<<20 || (!assetbudget && budget.gpulimit && budgetgpu() > budget.gpulimit<<20);
}

// whether that much more GPU memory by our own count would leave room to spare, once some has been freed
bool budgetroom(size_t extra, size_t freed)
{
    size_t size = budgetsize();
    extra = drivertakes(extra);
    freed = drivertakes(freed);
    return budgetused() + extra <= (size<<20)/100*assetbudgetroom + freed && (assetbudget || !budget.gpulimit || budgetgpu() + extra <= (budget.gpulimit<<20)/100*assetbudgetroom + freed);
}

static void checkbudget()
{
    budgetsize();
    if(budget.shared) budgetram = processmemory();
    overbudget = budgetexcess();
}

// keeps the game within its budget during play, by what hasn't been drawn for a while
static void updatebudget()
{
    static int lastcheck = 0, lastframe = 0, resumed = 0;
    static bool done = true;
    int ticks = getclockticks();
    if(hasnoview() || ticks - lastframe > assetbudgetstall) resumed = ticks;
    lastframe = ticks;
    resetsharpening();
    if(recorder::isrecording()) { overbudget = budgetstuck = false; done = true; resetdetail(); return; } // a movie shows everything in full
    measureneeds = false;
    if(done && ticks - lastcheck < assetbudgettime) return;
    lastcheck = ticks;
    checkbudget();
    done = true;
    if(ticks - resumed < assetbudgetresume) budgetstuck = false; // nothing in view was marked as used meanwhile
    else if(overbudget)
    {
        int num = evicttextures(done);
        addevictions(num);
        bool stuck = false;
        if(done && budgetexcess()) lowerings += lowerdetail(done, stuck);
        budgetstuck = stuck;
    }
    else
    {
        budgetstuck = false;
        addevictions(raisedetail(done));
    }
    sharpendetail();
    measureneeds = getdetailstage() > 0;
}

struct rammem
{
    size_t meshes, bih, masks, sounds, world, process;

    size_t counted() const { return meshes + bih + masks + sounds + world; }
};

// counted from what's loaded when it's asked for, rather than as it comes and goes, so it can't drift
static void countram(rammem &m)
{
    static int pass = 0;
    modelmem mem(++pass);
    enumerate(models, model *, mdl, mdl->countmem(mem));
    m.meshes = mem.meshes;
    m.bih = mem.bih;
    m.masks = 0;
    enumerate(textures, Texture, t, if(t.alphamask) m.masks += t.ys*((t.xs+7)/8));
    m.sounds = soundmemory();
    m.world = allocnodes*8*sizeof(cube) + cubeextmem + vbomem;
    m.process = processmemory();
}

// workers

VARF(IDF_PERSIST, assetthreads, 0, 0, 16, updateassetworkers());
VAR(IDF_PERSIST, assetuploadtime, 1, 2, 20);
// for troubleshooting: what's needed is loaded there and then, on the main thread
VARF(IDF_PERSIST, assetsync, 0, 0, 1,
{
    updateassetworkers();
    if(assetsync) assetjobs.finishall();
});

// MiB that running jobs and results waiting to be applied may take: about a 4096x4096 image for each worker, within limits
VARF(IDF_PERSIST, assetjobbytes, 1, 64, 1024, updateassetworkers()); // memory each loading thread allows for work running or waiting to be applied
VARF(IDF_PERSIST, assetjobminbytes, 1, 128, 4096, updateassetworkers()); // the least memory allowed for loading work, whatever assetjobbytes comes to
VARF(IDF_PERSIST, assetjobmaxbytes, 1, 512, 4096, updateassetworkers()); // the most memory allowed for loading work, whatever assetjobbytes comes to

void updateassetworkers()
{
    int play = assetthreads ? assetthreads : max(numcpus - 2, 1), load = assetthreads ? assetthreads : numcpus;
    if(assetsync) play = load = 0;
    assetjobs.setworkers(play, load);
    assetjobs.setmaxbytes(size_t(clamp(load*assetjobbytes, assetjobminbytes, assetjobmaxbytes))<<20);
}

// what the last world's load freed, and what turned out to be needed after all
static struct freedassets
{
    int textures, restored;
    size_t gpu;
    bigstring names;
} freed;

// what a map load leaves loading goes on at the pace of a loading screen until it's done or the player is in the game
static struct loadburst
{
    bool on, played, trim; // played: the player has been in this world's game
    int start;
} burst = { false, false, false, 0 };

VAR(IDF_PERSIST, assetburstuploadtime, 1, 10, 1000); // time each frame may spend finishing assets while a map is still loading behind the menus, if more than assetuploadtime
VAR(IDF_PERSIST, assetbursttime, 0, 3000, 60000); // how long the pace of assetburstuploadtime lasts at least, for what's asked for once the game has begun

static void setloadpace() { assetjobs.setloading(assetsloading.scopes > 0 || burst.on); }

void startburst()
{
    burst.on = !burst.played;
    burst.trim = true;
    burst.start = getclockticks(); // not totalmillis, which stands still during a load
    setloadpace();
}

bool playstarted() { return burst.played; }

// applies finished jobs between frames
void updateassetjobs()
{
    if(game::startedplay()) burst.played = true;
    if(burst.on && (burst.played || (!assetsloading.remaining() && int(getclockticks()) - burst.start > assetbursttime)))
    {
        if(!assetsloading.left[JOB_TEXTURE]) burst.trim = false; // it's been done, or there was nothing to do it for, and it shouldn't come up later in a match
        burst.on = false;
        setloadpace();
    }
    static bool loading = false, sounds = false;
    if(assetsloading.left[JOB_TEXTURE] > 0) loading = true;
    if(assetsloading.left[JOB_SOUND] > 0) sounds = !burst.played;
    int millis = burst.on ? max(int(assetuploadtime), assetburstuploadtime) : int(assetuploadtime), start = getclockticks();
    assetjobs.update(millis);
    if(loading && !assetsloading.left[JOB_TEXTURE])
    {
        loading = false;
        clearcolourtextures();
        freealphamasks();
        if(burst.trim)
        {
            burst.trim = false;
            trimmemory(); // of what the workers used, once and in a frame of its own as it can take a few milliseconds
            return;
        }
    }
    if(sounds && !assetsloading.left[JOB_SOUND] && !loading)
    { // what their files were decoded with
        sounds = false;
        trimmemory();
        return;
    }
    updateshaders(max(millis - (int(getclockticks()) - start), 1));
    updatemodelasks(max(millis - (int(getclockticks()) - start), 1)); // with what's left of the time, though always some
    updatemapviews();
    updatebudget();
}

// waits for the shaders of all that the match can have on screen, as compiling one in the middle of it would hold up a frame
void finishscene()
{
    assetloads loads;
    if(!connected())
    {
        static const char * const names[] = { "modelpreview", "uidepth", "area", "areadepth", "areaglass" }; // what the menus draw with
        loopi(int(sizeof(names)/sizeof(names[0]))) useshaderbyname(names[i]);
        finishshaders();
        return;
    }
    finishmodelasks();
    askmodelshaders();
    asklightshaders();
    static const char * const names[] = { "hazebend", "hazeapply" }; // what only comes up once something in the match does
    loopi(int(sizeof(names)/sizeof(names[0]))) useshaderbyname(names[i]);
    finishshaders();
    finishmapviews();
}

// what the last world was still loading isn't wanted by the next
void nextassetworld()
{
    assetworld++;
    loopi(JOB_KINDS) if(i != JOB_SOUND) assetjobs.cancelall(i);
    cancelmapsounds(); // the game's own go on
    clearmodelasks();
    clearmapviews();
    clearmdlrecords();
    burst.on = burst.played = false;
    evictions = reloads = lowerings = raisings = 0;
    recentevictions = recentreloads = recentcount();
    resetdetail();
    freed.textures = 0;
    freed.gpu = 0;
    setloadpace();
}

#define ASSETFILEMAX (1<<28) // bytes of a file read whole from a zip archive

bool assetfile::findzip(const char *file)
{
    stream *z = openzipfile(file, "rb");
    if(!z) return false;
    stream::offset size = z->size();
    if(size > 0 && size <= ASSETFILEMAX)
    {
        buf = new uchar[size];
        len = int(z->read(buf, size));
    }
    delete z;
    if(len <= 0 || len != size)
    {
        DELETEA(buf);
        len = 0;
        return false;
    }
    zipped = newstring(file);
    return true;
}

bool assetfile::find(const char *file, int pass, int passes)
{
    if(!pass && findzip(file)) return true;
    int prevpass = startredirectpass(pass, passes);
    const char *found = findfile(file, "rb");
    endredirectpass(prevpass);
    if(!found || !*found) return false;
    string fname; // finding a file in a zip looks for others
    copystring(fname, found);
    calltimer timer("opening the file");
    SDL_RWops *f = SDL_RWFromFile(fname, "rb");
    if(f)
    {
        uchar first; // a folder can be opened, but not read
        bool readable = SDL_RWread(f, &first, 1, 1) == 1;
        SDL_RWclose(f);
        if(readable)
        {
            path = newstring(fname);
            return true;
        }
    }
    return strcmp(fname, file) && findzip(fname); // a redirect's replacement can be in a zip
}

SDL_RWops *assetfile::open() const
{
    if(path) return SDL_RWFromFile(path, "rb");
    return buf ? SDL_RWFromConstMem(buf, len) : NULL;
}

bool assetfile::checksum(uint &crc) const
{
    SDL_RWops *f = open();
    if(!f) return false;
    uchar data[1<<14];
    uLong sum = crc32(0, NULL, 0);
    size_t total = 0;
    for(size_t n; (n = SDL_RWread(f, data, 1, sizeof(data))) > 0; total += n) sum = crc32(sum, data, uInt(n));
    SDL_RWclose(f);
    crc = uint(sum);
    return total > 0;
}

// gives back what loading freed in the middle of the heap, which is kept otherwise and grows with each load
void trimmemory()
{
#ifdef __GLIBC__
    malloc_trim(0);
#endif
}

loadingassets assetsloading;

void loadingassets::started(int kind)
{
    if(!remaining())
    {
        asked = 0;
        copystring(last, "assets"); // until one finishes
    }
    asked++;
    left[kind]++;
}

void loadingassets::ended(int kind)
{
    left[kind]--;
    if(!scopes && remaining() <= 0) asked = 0;
}

void loadingassets::loaded(const char *what, const char *name)
{
    formatstring(last, "%s: %s", what, name);
}

static void trimloads();

// uses what the workers have finished, while there is more to come
void applyloads(int millis)
{
    if(!assetsloading.remaining()) return;
    texturestate state;
    assetjobs.update(millis);
    trimloads();
}

VAR(IDF_PERSIST, loadwaittime, 1, 10, 1000); // how often the loading screen is updated while waiting for assets

// waits for what's counted, using whatever else finishes meanwhile
static void waitloads(int &left, const char *name, bool screen)
{
    if(left <= 0) return;
    int start = left;
    loadstep step(name);
    loadtimer timer(LOADTIME_WAIT);
    while(left > 0 && assetjobs.work(loadwaittime))
    {
        trimloads();
        if(screen) progress(clamp((start - left)/float(start), 0.01f, 1.f), "Loading %s", assetsloading.last);
    }
}

void finishtextures() { waitloads(assetsloading.left[JOB_TEXTURE], "Waiting for textures", true); }

// only those a load can't end without
void finishneeded() { waitloads(assetsloading.needed, "Waiting for textures", true); }

// for the middle of play, with no loading screen
void finishsounds()
{
    texturestate state;
    waitloads(assetsloading.left[JOB_SOUND], "Waiting for sounds", false);
    trimmemory();
}

void finishloads()
{
    finishneeded();
}

assetloads::assetloads()
{
    assetsloading.scopes++;
    setloadpace();
}

assetloads::~assetloads()
{
    finishloads();
    assetsloading.scopes--;
    setloadpace();
}

// load times

struct loadstage
{
    const char *name;
    Uint64 ticks[LOADTIME_MAX];
    llong gpu, ram;
};

struct loadrecord
{
    const char *name;
    vector<loadstage> stages;
    Uint64 start, total, playable; // playable is when the first frame after it was shown
    bool waiting; // for that frame

    loadrecord(const char *name) : name(name), start(0), total(0), playable(0), waiting(false) {}
};

static loadrecord loads[2] = { loadrecord("Startup"), loadrecord("Map") };
static loadrecord *curload = NULL, *lastload = NULL;
static assetloads *curloads = NULL;
static int curstage = -1, timekind = LOADTIME_NONE;
static const char *timename = NULL; // what the innermost timer that has one is for
static Uint64 timemark = 0, frameticks[LOADTIME_MAX] = { 0 };
static size_t stagegpu = 0, stageram = 0;

struct frameload
{
    string name;
    Uint64 ticks;
    double cpu; // milliseconds
    int pushed, faults; // times something else was given the processor meanwhile, and that memory had to be read from the disk
};

// a call that only waits spends little of its time on the processor, unlike a driver that's busy
struct slowcall
{
    const char *call;
    string name;
    size_t size;
    Uint64 ticks;
    double cpu; // milliseconds
    int pushed;
};

// loading during play since the map was loaded
struct playloads
{
    int frames, slow, slowshader;
    Uint64 total, totalshader, worst, worstshader;
    Uint64 worstkinds[LOADTIME_MAX]; // what the worst frame's loading went to
    int worstfaults;
    frameload worstload;
    string worstshadername;
    slowcall call;
    int times[ASSETFRAMETIMES+1];
    Uint64 worsttime;

    // how long the given fraction of frames took no longer than, in milliseconds
    int timewithin(float amt) const
    {
        int need = int(ceilf(frames*amt)), found = 0;
        loopi(ASSETFRAMETIMES+1) if((found += times[i]) >= need) return i;
        return ASSETFRAMETIMES;
    }
};
static playloads playstages[2]; // before the player is in the game, when loading may take longer, and since

static playloads &curplays() { return playstages[burst.played ? 1 : 0]; }

static frameload framelongest = { "", 0, 0, 0, 0 }, frameshader = { "", 0, 0, 0, 0 }; // the longest single load this frame
static slowcall framecall = { NULL, "", 0, 0, 0, 0 };

static struct redraws
{
    int count, pending; // frames still to look at for its effect
    Uint64 total, worst, frame; // frame is the longest of those
} redrawn[REDRAW_MAX];

// frees what only the last map used while the next one loads, before there isn't room for both
static void trimloads()
{
    static int lastcheck = 0;
    if(!curload || curload != &loads[1]) return;
    int ticks = getclockticks();
    if(ticks - lastcheck < assetbudgettime) return;
    lastcheck = ticks;
    checkbudget();
    if(budgetroom(0)) return;
    texturestate state;
    size_t before = gltotal.size;
    freed.textures += freeoldtextures();
    freed.gpu += before - min(before, gltotal.size);
    if(!budget.shared || budgetroom(0)) return;
    freesounds();
}

static double ticksms(Uint64 ticks) { return double(ticks)*1000/SDL_GetPerformanceFrequency(); }

// gives the time since the last call to what it was being spent on
static void marktime()
{
    Uint64 now = SDL_GetPerformanceCounter();
    if(timemark)
    {
        frameticks[timekind] += now - timemark;
        if(curload && curload->stages.inrange(curstage)) curload->stages[curstage].ticks[timekind] += now - timemark;
    }
    timemark = now;
}

// milliseconds the main thread has had a processor for, or 0 if it isn't known
static double cputime()
{
#ifdef WIN32
    FILETIME created, exited, kernel, user;
    if(!GetThreadTimes(GetCurrentThread(), &created, &exited, &kernel, &user)) return 0;
    return (double(kernel.dwHighDateTime) + user.dwHighDateTime)*429496.7296 + (double(kernel.dwLowDateTime) + user.dwLowDateTime)/10000;
#else
    struct timespec t;
    return clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t) ? 0 : t.tv_sec*1000.0 + t.tv_nsec/1000000.0;
#endif
}

// how often it lost it to something else, rather than waiting
static int timespushed()
{
#ifdef __linux__
    struct rusage r;
    if(!getrusage(RUSAGE_THREAD, &r)) return int(r.ru_nivcsw);
#endif
    return 0;
}

// how often it had to wait for part of its memory to come from the disk, such as code or a file that wasn't in memory any more
static int timesfaulted()
{
#ifdef __linux__
    struct rusage r;
    if(!getrusage(RUSAGE_THREAD, &r)) return int(r.ru_majflt);
#endif
    return 0;
}

loadtimer::loadtimer(int kind, const char *name) : old(timekind), name(name), oldname(timename)
{
    marktime();
    timekind = kind;
    if(name) timename = name;
    start = timemark;
    pushed = timespushed();
    faults = timesfaulted();
    cpustart = cputime();
}

loadtimer::~loadtimer()
{
    marktime();
    if(name && timekind != LOADTIME_SCREEN)
    {
        frameload &f = timekind == LOADTIME_SHADER ? frameshader : framelongest;
        if(timemark - start > f.ticks)
        {
            f.ticks = timemark - start;
            f.cpu = cputime() - cpustart;
            f.pushed = timespushed() - pushed;
            f.faults = timesfaulted() - faults;
            copystring(f.name, name);
        }
    }
    timekind = old;
    timename = oldname;
}

calltimer::calltimer(const char *call, size_t size) : call(NULL), size(size)
{
    switch(timekind)
    {
        case LOADTIME_NONE: case LOADTIME_SHADER: case LOADTIME_SCREEN: case LOADTIME_WAIT: return;
    }
    this->call = call;
    pushed = timespushed();
    cpustart = cputime();
    start = SDL_GetPerformanceCounter();
}

calltimer::~calltimer()
{
    if(!call) return;
    Uint64 ticks = SDL_GetPerformanceCounter() - start;
    if(ticks <= framecall.ticks) return;
    framecall.call = call;
    framecall.size = size;
    framecall.ticks = ticks;
    framecall.cpu = cputime() - cpustart;
    framecall.pushed = timespushed() - pushed;
    copystring(framecall.name, timename ? timename : "");
}

redrawtimer::redrawtimer(int kind) : kind(kind), start(SDL_GetPerformanceCounter()) {}

redrawtimer::~redrawtimer()
{
    redraws &r = redrawn[kind];
    Uint64 ticks = SDL_GetPerformanceCounter() - start;
    r.count++;
    r.pending = 2; // the GPU can hold up the frame after
    r.total += ticks;
    r.worst = max(r.worst, ticks);
}

static void switchstage(int n)
{
    if(n == curstage) return;
    marktime();
    size_t ram = processmemory();
    if(curload->stages.inrange(curstage))
    {
        loadstage &s = curload->stages[curstage];
        s.gpu += llong(gltotal.size) - llong(stagegpu);
        s.ram += llong(ram) - llong(stageram);
    }
    stagegpu = gltotal.size;
    stageram = ram;
    curstage = n;
}

loadstep::loadstep(const char *name) : old(curstage)
{
    trimloads();
    if(!curload || !*name) return; // a model asked for outside of any load has no step
    loopv(curload->stages) if(!strcmp(curload->stages[i].name, name)) { switchstage(i); return; }
    loadstage &s = curload->stages.add();
    memset(&s, 0, sizeof(s));
    s.name = name;
    switchstage(curload->stages.length()-1);
}

loadstep::~loadstep()
{
    if(curload) switchstage(old);
}

void loadbegin(bool map)
{
    if(curload) loadend();
    marktime();
    if(!curloads) curloads = new assetloads;
    curload = &loads[map ? 1 : 0];
    curload->stages.setsize(0);
    curload->start = timemark;
    curload->total = curload->playable = 0;
    curload->waiting = false;
    curstage = -1;
    loadstage &s = curload->stages.add(); // whatever no step covers
    memset(&s, 0, sizeof(s));
    s.name = "Everything else";
    stagegpu = gltotal.size;
    stageram = processmemory();
    curstage = 0;
}

void loadend()
{
    if(!curload) return;
    finishscene();
    DELETEP(curloads); // waits for what it needs
    startburst();
    freealphamasks();
    trimmemory();
    switchstage(-1);
    curload->total = timemark - curload->start;
    curload->waiting = true;
    lastload = curload;
    curload = NULL;
}

// frees what the world just loaded doesn't use, once everything loaded for it has been asked for
void freeassets()
{
    if(!engineready) return;
    loadstep step("Freeing the last map");
    size_t before = gltotal.size;
    freemodels();
    freed.textures += freetextures();
    freesounds();
    freed.gpu += before - min(before, gltotal.size);
    freed.restored = 0;
    freed.names[0] = '\0';
}

// a texture was freed and then wanted during play, so a load should have asked for it
void assetrestored(const char *name)
{
    if(assetphase::current != ASSETPHASE_PLAY) return;
    if(freed.restored++) concatstring(freed.names, ", ");
    concatstring(freed.names, name);
}

static void reportload(loadrecord &l)
{
    if(!l.total) return;
    conoutf(colourwhite, "%s load: %.0f ms, first frame after %.0f ms", l.name, ticksms(l.total), ticksms(l.playable));
    loopv(l.stages)
    {
        loadstage &s = l.stages[i];
        Uint64 total = 0;
        string kinds = "";
        loopj(LOADTIME_MAX)
        {
            total += s.ticks[j];
            if(j && ticksms(s.ticks[j]) >= 0.5) concformatstring(kinds, ", %s %.0f", timenames[j], ticksms(s.ticks[j]));
        }
        conoutf(colourwhite, "  %s: %.0f ms%s, GPU %+.1f MiB, RAM %+.1f MiB", s.name, ticksms(total), kinds, ASSETMIB(s.gpu), ASSETMIB(s.ram));
    }
}

static void reportplays(const playloads &p, const char *when)
{
    if(p.frames) conoutf(colourwhite, "Frames %s: median %d ms, 99%% within %d ms, worst %.0f ms", when, p.timewithin(0.5f), p.timewithin(0.99f), ticksms(p.worsttime));
    conoutf(colourwhite, "Loading %s: %d frames, %d over %d ms, %.1f ms in total, worst %.2f ms (%s)", when, p.frames, p.slow, assetslowframe, ticksms(p.total), ticksms(p.worst), p.worstload.name);
    if(p.worst)
    {
        string kinds = "";
        loopi(LOADTIME_MAX) if(i != LOADTIME_NONE && i != LOADTIME_SHADER && i != LOADTIME_SCREEN && ticksms(p.worstkinds[i]) >= 0.05)
            concformatstring(kinds, "%s%s %.1f", kinds[0] ? ", " : "", timenames[i], ticksms(p.worstkinds[i]));
        if(kinds[0]) conoutf(colourwhite, "  That frame: %s ms, memory read from the disk %d times", kinds, p.worstfaults);
    }
    if(p.worstload.ticks) conoutf(colourwhite, "  Longest load then: %.2f ms, %.2f of them on the processor, interrupted %d times, memory read from the disk %d times (%s)", ticksms(p.worstload.ticks), p.worstload.cpu, p.worstload.pushed, p.worstload.faults, p.worstload.name);
    const slowcall &c = p.call;
    if(c.call)
    {
        string size = "";
        if(c.size) formatstring(size, " of %.2f MiB", ASSETMIB(c.size));
        conoutf(colourwhite, "  Longest call: %.2f ms, %.2f of them on the processor, interrupted %d times, %s%s (%s)", ticksms(c.ticks), c.cpu, c.pushed, c.call, size, c.name);
    }
    conoutf(colourwhite, "Shaders %s: %d over %d ms, %.1f ms in total, worst %.2f ms (%s)", when, p.slowshader, assetslowframe, ticksms(p.totalshader), ticksms(p.worstshader), p.worstshadername);
}

static void assetreport(int *restart)
{
    marktime();
    int used = 0, total = 0;
    conoutf(colourwhite, "GPU memory: %.1f MiB in %d allocations", ASSETMIB(gltotal.size), gltotal.count);
    loopi(ASSET_OWNERS) if(glowners[i].count) conoutf(colourwhite, "  %s: %.1f MiB in %d", ownernames[i], ASSETMIB(glowners[i].size), glowners[i].count);
    conoutf(colourwhite, "GPU memory by when it was loaded:");
    loopi(ASSETPHASE_MAX) conoutf(colourwhite, "  %s: %.1f MiB in %d", phasenames[i], ASSETMIB(glphases[i].size), glphases[i].count);
    if(cardmemory(used, total)) conoutf(colourwhite, "GPU memory the driver reports: %d of %d MiB, with other programs", used, total);

    checkbudget();
    conoutf(colourwhite, "Memory budget: %.0f of %d MiB, %s%s%s", ASSETMIB(budgetused()), int(budgetsize()), budget.shared ? "for the whole game" : "for GPU memory", assetbudget ? "" : ", automatic",
        !overbudget ? "" : (budgetstuck ? ", over it with nothing left to free" : ", over it"));
    if(!assetbudget && budget.gpulimit) conoutf(colourwhite, "  GPU memory: %.0f of %d MiB at most", ASSETMIB(budgetgpu()), int(budget.gpulimit));
    conoutf(colourwhite, "  Evicted during play: %d, loaded again: %d; in the last %d seconds: %d and %d", evictions, reloads, RECENTSECONDS, recentevictions.total(), recentreloads.total());
    int lowered = 0, inview = 0;
    countdetail(lowered, inview);
    conoutf(colourwhite, "  In view: %d of %d textures lowered, stage %d; lowered %d times, brought back %d", lowered, inview, getdetailstage(), lowerings, raisings);
#ifdef WIN32
    size_t ownlimit = 0, gpulimit = 0, gpuused = 0;
    if(dxgi.get(ownlimit, gpulimit, gpuused)) conoutf(colourwhite, "GPU memory Windows counts for the game: %.1f of %.0f MiB, %.0f of them the GPU's own", ASSETMIB(gpuused), ASSETMIB(gpulimit), ASSETMIB(ownlimit));
    else conoutf(colourwhite, "GPU memory Windows counts for the game: not known");
#endif

    rammem m;
    countram(m);
    conoutf(colourwhite, "System memory: %.1f MiB", ASSETMIB(m.process));
    conoutf(colourwhite, "  Model meshes: %.1f MiB", ASSETMIB(m.meshes));
    conoutf(colourwhite, "  Collision trees: %.1f MiB", ASSETMIB(m.bih));
    conoutf(colourwhite, "  Alpha masks: %.1f MiB", ASSETMIB(m.masks));
    conoutf(colourwhite, "  Sounds: %.1f MiB", ASSETMIB(m.sounds));
    conoutf(colourwhite, "  World: %.1f MiB", ASSETMIB(m.world));
    if(m.process) conoutf(colourwhite, "  Uncounted: %.1f MiB", ASSETMIB(m.process) - ASSETMIB(m.counted()));

    jobstats j;
    assetjobs.getstats(j);
    conoutf(colourwhite, "Loading in the background: %d queued, %d running, %d to apply, %.1f MiB, %d workers", j.queued, j.running, j.finished, ASSETMIB(j.bytes), j.workers);

    int programs = 0, usedprograms = 0;
    countshaders(programs, usedprograms);
    conoutf(colourwhite, "Shader programs: %d, %d of them used", programs, usedprograms);

    loopi(2) reportload(loads[i]);

    conoutf(colourwhite, "Freed by the last map change: %d textures, %.1f MiB of GPU memory", freed.textures, ASSETMIB(freed.gpu));
    conoutf(colourwhite, "Loaded again during play: %d%s%s", freed.restored, freed.restored ? ": " : "", freed.names);

    reportplays(playstages[0], "before spawning");
    reportplays(playstages[1], "during play");
    static const char * const redrawnames[REDRAW_MAX] = { "Minimap", "Environment map sides" };
    loopi(REDRAW_MAX)
    {
        redraws &r = redrawn[i];
        if(r.count) conoutf(colourwhite, "%s drawn again: %d, %.1f ms in total, worst %.2f ms, longest frame with one %.1f ms", redrawnames[i], r.count, ticksms(r.total), ticksms(r.worst), ticksms(r.frame));
    }
    if(!*restart) return;
    memset(playstages, 0, sizeof(playstages));
    memset(redrawn, 0, sizeof(redrawn));
    assetphase::loaded = true; // printing this isn't part of what's measured
}
COMMAND(0, assetreport, "i");
ICOMMAND(0, getassetbudgetshared, "", (), { budgetsize(); intret(budget.shared ? 1 : 0); });

// one row of the readout for each pair in the list
static vector<char> statlist;

static void addstat(const char *name, const char *value)
{
    if(statlist.length()) statlist.add(' ');
    const char *esc = escapestring(name);
    statlist.put(esc, strlen(esc));
    statlist.add(' ');
    esc = escapestring(value);
    statlist.put(esc, strlen(esc));
}

static void addmem(const char *name, size_t size)
{
    string value;
    formatstring(value, "%.0f MiB", ASSETMIB(size));
    addstat(name, value);
}

VAR(0, assetstats, 0, 0, 1);

static void getassetstats()
{
    static int lastupdate = 0;
    if(statlist.empty() || totalmillis - lastupdate >= assetstatinterval)
    {
        lastupdate = totalmillis;
        statlist.setsize(0);
        checkbudget();
        string value;
        formatstring(value, "%.0f / %d MiB", ASSETMIB(budgetused()), int(budgetsize()));
        addstat("Memory budget", value);
        formatstring(value, "%d / %d", evictions, reloads);
        addstat("Evicted, loaded again", value);
        int lowered = 0, inview = 0;
        countdetail(lowered, inview);
        formatstring(value, "%d / %d, stage %d", lowered, inview, getdetailstage());
        addstat("Lowered in view", value);
        addmem("GPU", gltotal.size);
        loopi(ASSET_OWNERS) if(glowners[i].size >= 1<<20) addmem(ownernames[i], glowners[i].size);
        rammem m;
        countram(m);
        addmem("RAM", m.process);
        addmem("Model meshes", m.meshes + m.bih);
        addmem("Alpha masks", m.masks);
        addmem("Sounds", m.sounds);
        addmem("World", m.world);
        jobstats j;
        assetjobs.getstats(j);
        formatstring(value, "%d / %d / %d", j.queued, j.running, j.finished);
        addstat("Queued, running, to apply", value);
        addmem("Waiting to be applied", j.bytes);
        formatstring(value, "%.0f ms", ticksms(loads[1].playable));
        addstat("Map load", value);
        formatstring(value, "%.1f ms", ticksms(curplays().worst));
        addstat("Worst load in a frame", value);
        formatstring(value, "%.1f ms", ticksms(curplays().worstshader));
        addstat("Worst shaders in a frame", value);
        statlist.add('\0');
        statlist.pop();
    }
    vector<char> out;
    out.put(statlist.getbuf(), statlist.length());
    out.add('\0');
    result(out.getbuf());
}
COMMAND(0, getassetstats, "");

// called once a frame has been shown
void assetframe()
{
    static Uint64 lastframe = 0;
    static int lastfaults = 0;
    int faults = timesfaulted();
    marktime();
    if(lastload && lastload->waiting && renderedframe && (lastload != &loads[1] || !hasnoview()))
    {
        lastload->playable = timemark - lastload->start;
        lastload->waiting = false;
        if(lastload == &loads[1])
        {
            memset(playstages, 0, sizeof(playstages));
            memset(redrawn, 0, sizeof(redrawn));
        }
        if(assetstats) reportload(*lastload);
    }
    else if(!assetphase::loaded)
    {
        playloads &p = curplays();
        Uint64 total = 0, shader = frameticks[LOADTIME_SHADER];
        loopi(LOADTIME_MAX) if(i != LOADTIME_NONE && i != LOADTIME_SHADER && i != LOADTIME_SCREEN) total += frameticks[i];
        p.frames++;
        if(lastframe)
        {
            Uint64 time = timemark - lastframe;
            p.times[clamp(int(ticksms(time) + 0.5), 0, ASSETFRAMETIMES)]++;
            p.worsttime = max(p.worsttime, time);
            loopi(REDRAW_MAX) if(redrawn[i].pending > 0)
            {
                redrawn[i].pending--;
                redrawn[i].frame = max(redrawn[i].frame, time);
            }
        }
        p.total += total;
        p.totalshader += shader;
        if(ticksms(total) > assetslowframe) p.slow++;
        if(ticksms(shader) > assetslowframe) p.slowshader++;
        if(total > p.worst)
        {
            p.worst = total;
            p.worstload = framelongest;
            memcpy(p.worstkinds, frameticks, sizeof(p.worstkinds));
            p.worstfaults = faults - lastfaults;
        }
        if(shader > p.worstshader) { p.worstshader = shader; copystring(p.worstshadername, frameshader.name); }
        if(framecall.ticks > p.call.ticks) p.call = framecall;
    }
    lastframe = timemark;
    lastfaults = faults;
    assetphase::loaded = false;
    memset(frameticks, 0, sizeof(frameticks));
    framelongest.ticks = frameshader.ticks = framecall.ticks = 0;
    framelongest.name[0] = frameshader.name[0] = '\0';
}
