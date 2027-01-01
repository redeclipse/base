#include "engine.h"

VAR(0, oqdynent, 0, 1, 1);
VAR(0, animationinterpolationtime, 0, 200, 1000);

model *loadingmodel = NULL;

#include "ragdoll.h"
#include "modelparse.h"
#include "animmodel.h"
#include "vertmodel.h"
#include "skelmodel.h"
#include "hitzone.h"

static model *(__cdecl *modeltypes[NUMMODELTYPES])(const char *);

static int addmodeltype(int type, model *(__cdecl *loader)(const char *))
{
    modeltypes[type] = loader;
    return type;
}

#define MODELTYPE(modeltype, modelclass) \
static model *__loadmodel__##modelclass(const char *filename) \
{ \
    return new modelclass(filename); \
} \
UNUSED static int __dummy__##modelclass = addmodeltype((modeltype), __loadmodel__##modelclass);

#include "md2.h"
#include "md3.h"
#include "md5.h"
#include "obj.h"
#include "smd.h"
#include "iqm.h"

MODELTYPE(MDL_MD2, md2);
MODELTYPE(MDL_MD3, md3);
MODELTYPE(MDL_MD5, md5);
MODELTYPE(MDL_OBJ, obj);
MODELTYPE(MDL_SMD, smd);
MODELTYPE(MDL_IQM, iqm);

#define checkmdl checknoted; if(!loadingmodel) { conoutf(colourred, "Not loading a model"); return; }

void mdlwind(float *wind)
{
    checkmdl;
    loadingmodel->wind = max(*wind, 0.0f);
}
COMMAND(0, mdlwind, "f");

void mdlwindback(float *x, float *y, float *z)
{
    checkmdl;
    loadingmodel->windback = vec(*x, *y, *z).safenormalize();
}
COMMAND(0, mdlwindback, "fff");

void mdlmaterial(int *material1, int *material2, int *material3, float *split)
{
    checkmdl;
    loadingmodel->setmaterial(clamp(*material1, 0, int(MAXMDLMATERIALS)), clamp(*material2, 0, int(MAXMDLMATERIALS)), clamp(*material3, 0, int(MAXMDLMATERIALS)), clamp(*split, 0.0f, 1.0f));
}
COMMAND(0, mdlmaterial, "iiif");

void mdlmixer(int *mixer)
{
    checkmdl;
    loadingmodel->setmixer(*mixer);
}
COMMAND(0, mdlmixer, "i");

void mdlcullface(int *cullface)
{
    checkmdl;
    loadingmodel->setcullface(*cullface);
}
COMMAND(0, mdlcullface, "i");

void mdlcullaura(int *cullaura)
{
    checkmdl;
    loadingmodel->setcullaura(*cullaura != 0);
}
COMMAND(0, mdlcullaura, "i");

void mdlcolor(float *r, float *g, float *b)
{
    checkmdl;
    loadingmodel->setcolor(vec(*r, *g, *b));
}
COMMAND(0, mdlcolor, "fff");

void mdlcollide(int *collide)
{
    checkmdl;
    loadingmodel->collide = *collide!=0 ? (loadingmodel->collide ? loadingmodel->collide : COLLIDE_OBB) : COLLIDE_NONE;
}
COMMAND(0, mdlcollide, "i");

void mdlellipsecollide(int *collide)
{
    checkmdl;
    loadingmodel->collide = *collide!=0 ? COLLIDE_ELLIPSE : COLLIDE_NONE;
}
COMMAND(0, mdlellipsecollide, "i");

void mdltricollide(char *collide)
{
    char *end = NULL;
    int val = strtol(collide, &end, 0);
    if(notedmodel) { if(*end) notedmodel->addmodel(collide); return; }
    checkmdl;
    DELETEA(loadingmodel->collidemodel);
    if(*end) { val = 1; loadingmodel->collidemodel = newstring(collide); }
    loadingmodel->collide = val ? COLLIDE_TRI : COLLIDE_NONE;
}
COMMAND(0, mdltricollide, "s");

void mdlspec(float *percent)
{
    checkmdl;
    float spec = *percent > 0 ? *percent/100.0f : 0.0f;
    loadingmodel->setspec(spec);
}
COMMAND(0, mdlspec, "f");

void mdlgloss(int *gloss)
{
    checkmdl;
    loadingmodel->setgloss(clamp(*gloss, 0, 2));
}
COMMAND(0, mdlgloss, "i");

void mdlalphatest(float *cutoff)
{
    checkmdl;
    loadingmodel->setalphatest(max(0.0f, min(1.0f, *cutoff)));
}
COMMAND(0, mdlalphatest, "f");

void mdldither(int *dither)
{
    checkmdl;
    loadingmodel->setdither(*dither != 0);
}
COMMAND(0, mdldither, "i");

void mdlblend(float *blend)
{
    checkmdl;
    loadingmodel->setblend(max(0.0f, min(1.0f, *blend)));
}
COMMAND(0, mdlblend, "f");

void mdlblendmode(int *blendmode)
{
    checkmdl;
    loadingmodel->setblendmode(max((int)MDL_BLEND_TEST, min((int)MDL_BLEND_ALPHA, *blendmode)));
}
COMMAND(0, mdlblendmode, "f");

void mdlglow(float *percent, float *delta, float *pulse)
{
    checkmdl;
    float glow = *percent > 0 ? *percent/100.0f : 0.0f, glowdelta = *delta/100.0f, glowpulse = *pulse > 0 ? *pulse/1000.0f : 0;
    glowdelta -= glow;
    loadingmodel->setglow(glow, glowdelta, glowpulse);
}
COMMAND(0, mdlglow, "fff");

void mdlenvmap(float *envmapmax, float *envmapmin, char *envmap)
{
    checkmdl;
    loadingmodel->setenvmap(*envmapmin, *envmapmax, envmap[0] ? cubemapload(envmap) : NULL);
}
COMMAND(0, mdlenvmap, "ffs");

void mdlfullbright(float *fullbright)
{
    checkmdl;
    loadingmodel->setfullbright(*fullbright);
}
COMMAND(0, mdlfullbright, "f");

void mdlshader(char *shader)
{
    checkmdl;
    loadingmodel->setshader(lookupshaderbyname(shader));
}
COMMAND(0, mdlshader, "s");

void mdlspin(float *yaw, float *pitch, float *roll)
{
    checkmdl;
    loadingmodel->spinyaw = *yaw;
    loadingmodel->spinpitch = *pitch;
    loadingmodel->spinroll = *roll;
}
COMMAND(0, mdlspin, "fff");

void mdlscale(float *percent)
{
    checkmdl;
    float scale = *percent > 0 ? *percent/100.0f : 1.0f;
    loadingmodel->scale = scale;
}
COMMAND(0, mdlscale, "f");

void mdlscalef(float *amt)
{
    checkmdl;
    loadingmodel->scale = *amt;
}
COMMAND(0, mdlscalef, "f");

void mdltrans(float *x, float *y, float *z)
{
    checkmdl;
    loadingmodel->translate = vec(*x, *y, *z);
}
COMMAND(0, mdltrans, "fff");

void mdlyaw(float *angle)
{
    checkmdl;
    loadingmodel->offsetyaw = *angle;
}
COMMAND(0, mdlyaw, "f");

void mdlpitch(float *angle)
{
    checkmdl;
    loadingmodel->offsetpitch = *angle;
}
COMMAND(0, mdlpitch, "f");

void mdlroll(float *angle)
{
    checkmdl;
    loadingmodel->offsetroll = *angle;
}
COMMAND(0, mdlroll, "f");

void mdlshadow(int *shadow)
{
    checkmdl;
    loadingmodel->shadow = *shadow!=0;
}
COMMAND(0, mdlshadow, "i");

void mdlalphashadow(int *alphashadow)
{
    checkmdl;
    loadingmodel->alphashadow = *alphashadow!=0;
}
COMMAND(0, mdlalphashadow, "i");

void mdlbb(float *rad, float *h, float *height)
{
    checkmdl;
    loadingmodel->collidexyradius = *rad;
    loadingmodel->collideheight = *h;
    loadingmodel->height = *height;
}
COMMAND(0, mdlbb, "fff");

void mdlextendbb(float *x, float *y, float *z)
{
    checkmdl;
    loadingmodel->bbextend = vec(*x, *y, *z);
}
COMMAND(0, mdlextendbb, "fff");

static void notelod(const char *name)
{
    if(*name) notedmodel->addmodel(tempformatstring("%s/%s", loadingmodel->name, name));
}

void mdllod(char *name, float *dist)
{
    if(notedmodel) { notelod(name); return; }
    checkmdl;
    loadingmodel->addlod(name, 0, *dist);
}
COMMAND(0, mdllod, "sf");

void mdllodpixels(char *name, float *pixels)
{
    if(notedmodel) { notelod(name); return; }
    checkmdl;
    loadingmodel->addlod(name, *pixels, 0);
}
COMMAND(0, mdllodpixels, "sf");

void mdlloderror(char *name, float *error, int *checksum)
{
    if(notedmodel) { notelod(name); return; }
    checkmdl;
    loadingmodel->addloderror(name, *error, uint(*checksum));
}
COMMAND(0, mdlloderror, "sfi");

void mdlparenttag(char *name, float *tx, float *ty, float *tz, float *rx, float *ry, float *rz)
{
    checkmdl;
    float cx = *rx ? cosf(*rx/2*RAD) : 1, sx = *rx ? sinf(*rx/2*RAD) : 0, cy = *ry ? cosf(*ry/2*RAD) : 1, sy = *ry ? sinf(*ry/2*RAD) : 0, cz = *rz ? cosf(*rz/2*RAD) : 1, sz = *rz ? sinf(*rz/2*RAD) : 0;
    parenttag &m = loadingmodel->parenttags.add();
    m.name = newstring(name);
    m.matrix = matrix4x3(matrix3(quat(sx*cy*cz - cx*sy*sz, cx*sy*cz + sx*cy*sz, cx*cy*sz - sx*sy*cz, cx*cy*cz + sx*sy*sz)),
                vec(*tx, *ty, *tz));
}
COMMAND(0, mdlparenttag, "sffffff");

void mdlname()
{
    if(!loadingmodel) { conoutf(colourred, "Not loading a model"); return; }
    result(loadingmodel->name);
}
COMMAND(0, mdlname, "");

#define checkragdoll \
    checkmdl; \
    if(!loadingmodel->skeletal()) { conoutf(colourred, "Not loading a skeletal model"); return; } \
    skelmodel *m = (skelmodel *)loadingmodel; \
    if(m->parts.empty()) return; \
    skelmodel::skelmeshgroup *meshes = (skelmodel::skelmeshgroup *)m->parts.last()->meshes; \
    if(!meshes) return; \
    skelmodel::skeleton *skel = meshes->skel; \
    if(!skel->ragdoll) skel->ragdoll = new ragdollskel; \
    ragdollskel *ragdoll = skel->ragdoll; \
    if(ragdoll->loaded) return;


void rdvert(float *x, float *y, float *z, float *radius)
{
    checkragdoll;
    ragdollskel::vert &v = ragdoll->verts.add();
    v.pos = vec(*x, *y, *z);
    v.radius = *radius > 0 ? *radius : 1;
}
COMMAND(0, rdvert, "ffff");

void rdeye(int *v)
{
    checkragdoll;
    ragdoll->eye = *v;
}
COMMAND(0, rdeye, "i");

void rdtri(int *v1, int *v2, int *v3)
{
    checkragdoll;
    ragdollskel::tri &t = ragdoll->tris.add();
    t.vert[0] = *v1;
    t.vert[1] = *v2;
    t.vert[2] = *v3;
}
COMMAND(0, rdtri, "iii");

void rdjoint(int *n, int *t, int *v1, int *v2, int *v3)
{
    checkragdoll;
    if(*n < 0 || *n >= skel->numbones) return;
    ragdollskel::joint &j = ragdoll->joints.add();
    j.bone = *n;
    j.tri = *t;
    j.vert[0] = *v1;
    j.vert[1] = *v2;
    j.vert[2] = *v3;
}
COMMAND(0, rdjoint, "iibbb");

void rdlimitdist(int *v1, int *v2, float *mindist, float *maxdist)
{
    checkragdoll;
    ragdollskel::distlimit &d = ragdoll->distlimits.add();
    d.vert[0] = *v1;
    d.vert[1] = *v2;
    d.mindist = *mindist;
    d.maxdist = max(*maxdist, *mindist);
}
COMMAND(0, rdlimitdist, "iiff");

void rdlimitrot(int *t1, int *t2, float *maxangle, float *qx, float *qy, float *qz, float *qw)
{
    checkragdoll;
    ragdollskel::rotlimit &r = ragdoll->rotlimits.add();
    r.tri[0] = *t1;
    r.tri[1] = *t2;
    r.maxangle = *maxangle * RAD;
    r.maxtrace = 1 + 2*cos(r.maxangle);
    r.middle = matrix3(quat(*qx, *qy, *qz, *qw));
}
COMMAND(0, rdlimitrot, "iifffff");

void rdanimjoints(int *on)
{
    checkragdoll;
    ragdoll->animjoints = *on!=0;
}
COMMAND(0, rdanimjoints, "i");

// mapmodels

vector<mapmodelinfo> mapmodels;

void mapmodel(char *name)
{
    mapmodelinfo &mmi = mapmodels.add();
    copystring(mmi.name, name);
    mmi.m = mmi.collide = NULL;
}

void resetmapmodels(int n)
{
    mapmodels.shrink(clamp(n, 0, mapmodels.length()));
}

const char *mapmodelname(int i) { return mapmodels.inrange(i) ? mapmodels[i].name : NULL; }

// a map model whose folder is gone is saved as the folder its redirect leads to, found from the files each model type
// loads first; a folder needs a name/* redirect, so the replacement ends with the same file
void portmapmodels()
{
    static const char *const prefixes[] = { "" };
    static const char *const files[] = { "/md2.cfg", "/md3.cfg", "/md5.cfg", "/obj.cfg", "/smd.cfg", "/iqm.cfg", "/tris.md2", "/tris.md3", "/tris.obj" };
    loopv(mapmodels)
    {
        mapmodelinfo &mmi = mapmodels[i];
        redirectprobed found;
        if(redirectprobe(mmi.name, prefixes, 1, files, sizeof(files)/sizeof(files[0]), found) != REDIRECT_REPLACED) continue;
        const char *file = files[found.suffix];
        int len = strlen(found.replacement) - strlen(file);
        if(len <= 0 || strcmp(&found.replacement[len], file))
        {
            scriptconoutf(colouryellow, "Map model %s is redirected to %s, which isn't a model folder", mmi.name, found.replacement);
            continue;
        }
        string name;
        copystring(name, found.replacement, len + 1);
        conoutf(colourwhite, "Ported map model %s to %s", mmi.name, name);
        copystring(mmi.name, name);
    }
}

COMMAND(IDF_SAFE, mapmodel, "s");
ICOMMAND(IDF_SAFE, mmodel, "s", (char *name), mapmodel(name));
// a map's config cuts the list back as it loads, while in the editor nothing may still use a slot it cuts
ICOMMAND(IDF_SAFE, mapmodelreset, "i", (int *n),
{
    if(identflags&IDF_MAP) resetmapmodels(*n);
    else if(!noslotedit())
    {
        if(*n < mapmodels.length() && !entslotfree(ET_MAPMODEL, "map model slot", max(*n, 0), mapmodels.length()-1)) return;
        resetmapmodels(*n);
        allchanged();
    }
});

// drops the map model slots remap marks -1, the rest keeping their order, and moves map model entities to where their slot went
static void dropmapmodels(const vector<int> &remap)
{
    loopvrev(mapmodels) if(remap.inrange(i) && remap[i] < 0) mapmodels.remove(i);
    remapentslots(ET_MAPMODEL, remap);
    allchanged();
}

ICOMMAND(0, remmapmodel, "i", (int *index),
{
    intret(0);
    if(!mapmodels.inrange(*index) || noslotedit() || !entslotfree(ET_MAPMODEL, "map model slot", *index)) return;
    static vector<int> remap;
    remap.setsize(0);
    loopv(mapmodels) remap.add(i == *index ? -1 : (i > *index ? i-1 : i));
    dropmapmodels(remap);
    intret(1);
});

ICOMMAND(0, clearmapmodels, "", (),
{
    intret(0);
    if(noslotedit() || !entslotfree(ET_MAPMODEL, "map model slot")) return;
    static vector<int> remap;
    remap.setsize(0);
    loopv(mapmodels) remap.add(-1);
    dropmapmodels(remap);
    intret(1);
});

// removes the map model slots from to to that nothing uses, all of them without a range
static void mapmodelcull(int *from, int *to, int *numargs)
{
    if(noslotedit()) return;
    static vector<int> remap;
    int held = 0, removed = cullentslots(ET_MAPMODEL, *numargs > 0 ? *from : 0, *numargs > 1 ? *to : -1, remap, held);
    if(removed) dropmapmodels(remap);
    cullentslotsmsg("map model slot", removed, held);
}
COMMAND(0, mapmodelcull, "iiN");
ICOMMAND(IDF_SAFE, mapmodelindex, "s", (char *a),
{
    if(!*a) intret(mapmodels.length());
    else
    {
        int num = parseint(a);
        if(mapmodels.inrange(num)) result(mapmodels[num].name);
    }
});

// model registry

hashnameset<model *> models;
hashset<char *> failedmodels;

// has a model that couldn't be loaded tried again the next time it's asked for
static void forgetfailedmodel(const char *name)
{
    char **failed = failedmodels.access(name);
    if(!failed) return;
    char *old = *failed;
    failedmodels.remove(name);
    delete[] old;
}

// a required model that couldn't load, noted for fileredirectmissing when its folder is gone rather than broken
static void modelmissing(const char *name)
{
    if(fileredirectmissing && !fileexists(findfile(name, "d"), "d")) filemissing(name);
}

// the scripts models are loaded with, looked for by workers once a model is asked for, as finding and opening one can wait for the
// disk to wake

#define MODELSCRIPTBATCH 32 // models each job looks for those of, as opening one takes far longer than reading it
#define MODELSCRIPTBYTES (1<<16) // about what those come to

const char * const modelformats[NUMMODELTYPES] = { "md2", "md3", "md5", "obj", "smd", "iqm" };

static struct modelscriptcache
{
    struct script
    {
        char *buf; // NULL until it's read
        bool gone; // looked for and not there
        uint job; // that looks for it
    };

    struct scriptjob : assetjob
    {
        struct file
        {
            char *name, *buf;
            int type;
            bool looked;

            file(const char *s, int type) : name(newstring(s)), buf(NULL), type(type), looked(false) {}
            ~file() { delete[] name; delete[] buf; }
        };

        struct modelfiles
        {
            char *name;
            vector<char *> folders; // everywhere its folder could be
            vector<file *> files; // in the order the formats are tried
            bool looked;

            modelfiles(const char *s) : name(newstring(s)), looked(false) { filepaths(name, folders); }
            ~modelfiles() { delete[] name; folders.deletearrays(); files.deletecontents(); }

            // drops the folders that aren't there, as most aren't
            void findfolders()
            {
                loopvrev(folders) if(!pathexists(folders[i])) delete[] folders.remove(i);
                looked = true;
            }

            void read(file *f)
            {
                loopv(folders)
                {
                    string path;
                    formatstring(path, "%s%c%s.cfg", folders[i], PATHDIV, modelformats[f->type]);
                    stream *s = openpath(path, "rb");
                    if(!s) continue;
                    f->buf = loadstream(s, NULL);
                    delete s;
                    break;
                }
                f->looked = true;
            }
        };

        vector<modelfiles *> models;
        int gen;

        scriptjob(int gen) : assetjob(MODELSCRIPTBYTES), gen(gen) {}
        ~scriptjob() { models.deletecontents(); }

        void run()
        {
            loopv(models)
            {
                if(cancelled()) return;
                models[i]->findfolders();
                loopvj(models[i]->files)
                {
                    if(cancelled()) return;
                    models[i]->read(models[i]->files[j]);
                    if(models[i]->files[j]->buf) break; // the other formats are only tried if this one loads nothing
                }
            }
        }

        void dropped()
        {
            assetsloading.ended(JOB_MODEL);
            done(false);
        }

        bool apply()
        {
            assetsloading.ended(JOB_MODEL);
            done(true);
            return true;
        }

        void done(bool read);
    };

    hashtable<const char *, script> scripts;
    enum { LOOKUP_NONE = 0, LOOKUP_ASKED, LOOKUP_DONE, LOOKUP_NOFOLDER };
    hashtable<const char *, int> lookups; // how far looking for that of each model is
    scriptjob *batch; // still being added to
    int sources; // filesources when these were found
    int gen; // changes when what's being read isn't wanted any more

    modelscriptcache() : batch(NULL), sources(-1), gen(0) {}

    void clear()
    {
        enumeratekt(scripts, const char *, name, script, s, { delete[] name; delete[] s.buf; });
        scripts.clear();
        enumeratekt(lookups, const char *, name, int, state, { (void)state; delete[] name; });
        lookups.clear();
        DELETEP(batch);
        gen++;
        sources = filesources;
        forgetwornshaders();
    }

    // forgets them all if they could have moved since
    void update() { if(sources != filesources) clear(); }

    const char *read(const char *name)
    {
        update();
        string file; // as opening one uses what copypath returns
        copystring(file, copypath(name));
        script *s = scripts.access(file);
        if(s && s->job)
        {
            loadtimer timer(LOADTIME_WAIT, name);
            assetjobs.finish(s->job);
            s = scripts.access(file);
        }
        if(s && s->buf) return s->buf;
        int prevpass = REDIRECT_PASS_ALL;
        bool gone = s && s->gone;
        if(gone)
        {
            if(!hasredirects()) return NULL;
            prevpass = startredirectpass(1, 2);
        }
        char *buf = loadfile(file, NULL);
        if(gone) endredirectpass(prevpass);
        if(buf) add(file).buf = buf;
        return buf;
    }

    script &add(const char *file)
    {
        if(script *old = scripts.access(file)) return *old;
        script &s = scripts[newstring(file)];
        s.buf = NULL;
        s.gone = false;
        s.job = 0;
        return s;
    }

    // has a worker look for the script of a model unless one has, and says whether that's done; start() has to follow
    bool look(const char *name)
    {
        update();
        int *state = lookups.access(name);
        if(state && *state != LOOKUP_NONE) return *state != LOOKUP_ASKED;
        if(!state) state = &lookups[newstring(name)];
        *state = LOOKUP_ASKED;
        scriptjob::modelfiles *m = new scriptjob::modelfiles(name);
        loopi(NUMMODELTYPES)
        {
            defformatstring(cfgname, "%s/%s.cfg", name, modelformats[i]);
            string file;
            copystring(file, copypath(cfgname));
            if(findzipfile(file)) break; // only the main thread can read what's in a zip, which comes before a file on disk
            script &s = add(file);
            if(s.buf) break;
            if(!s.gone) m->files.add(new scriptjob::file(file, i));
        }
        if(m->files.empty())
        {
            delete m;
            *state = LOOKUP_DONE;
            return true;
        }
        if(!batch) batch = new scriptjob(gen);
        batch->models.add(m);
        if(batch->models.length() >= MODELSCRIPTBATCH) start();
        return false;
    }

    // once every model wanted now has been looked for
    void start()
    {
        if(!batch) return;
        scriptjob *job = batch;
        batch = NULL;
        vector<script *> waiting;
        loopv(job->models) loopvj(job->models[i]->files) waiting.add(scripts.access(job->models[i]->files[j]->name));
        assetsloading.started(JOB_MODEL);
        uint id = assetjobs.submit(job, JOB_MODEL, REQUEST_NEEDED);
        loopv(waiting) waiting[i]->job = id;
    }

    // whether the folder of a model isn't anywhere on disk, once it has been looked for
    bool nofolder(const char *name) { return lookups.find(name, LOOKUP_NONE) == LOOKUP_NOFOLDER; }

    // waits for all that's being looked for, behind a loading screen
    void finish(const char *title)
    {
        start();
        vector<uint> jobs;
        enumerate(scripts, script, s, if(s.job && (jobs.empty() || jobs.last() != s.job) && jobs.find(s.job) < 0) jobs.add(s.job));
        loopv(jobs)
        {
            progress(i/float(jobs.length()), "%s", title);
            assetjobs.finish(jobs[i]);
        }
    }

    // has what wasn't there looked for again, for someone making models
    void retry(const char *name)
    {
        int *state = lookups.access(name);
        if(!state || *state < LOOKUP_DONE) return;
        *state = LOOKUP_NONE;
        loopi(NUMMODELTYPES)
        {
            defformatstring(file, "%s/%s.cfg", name, modelformats[i]);
            if(script *s = scripts.access(copypath(file))) s->gone = false;
        }
    }
} modelscripts;

void modelscriptcache::scriptjob::done(bool read)
{
    if(gen != modelscripts.gen) return;
    loopv(models)
    {
        if(int *state = modelscripts.lookups.access(models[i]->name)) *state = read && models[i]->looked && models[i]->folders.empty() ? LOOKUP_NOFOLDER : LOOKUP_DONE;
        loopvj(models[i]->files)
        {
            file *f = models[i]->files[j];
            script *s = modelscripts.scripts.access(f->name);
            if(!s) continue;
            s->job = 0;
            if(!read || s->buf || !f->looked) continue; // then the main thread looks if it's needed
            s->buf = f->buf;
            s->gone = !f->buf;
            f->buf = NULL;
        }
    }
}

char *loadmodelscript(const char *name)
{
    const char *buf = modelscripts.read(name);
    return buf ? newstring(buf) : NULL;
}

int modelanimlength(const char *name, int anim, dynent *d, int basetime)
{
    if(!name || !name[0]) return 0;
    model **m = models.access(name); // only models already loaded, never load mid-frame
    return m && *m ? (*m)->animlength(anim, d, basetime) : 0;
}

// meshes and animations read by workers, for the models of one load

#define MESHJOBBYTES (1<<18) // a guess at what one takes in memory, as its size isn't known until it's opened

struct parsedmesh
{
    char *name, *skel; // skel is NULL for a skeleton of its own
    float smooth;
    vector<char *> anims;
    vector<meshadjust *> adjusts;
    meshreader reader;
    animmodel::meshgroup *group;
    bool loaded;

    parsedmesh(const modelnotes::meshfile &f, animmodel::meshgroup *group) : name(newstring(f.name)), skel(f.skel ? newstring(f.skel) : NULL), smooth(f.smooth), group(group), loaded(false)
    {
        reader.add(name);
        loopv(f.adjusts) adjusts.add(new meshadjust(f.adjusts[i]->bones, f.adjusts[i]->anim, f.adjusts[i]->v));
        loopv(f.anims)
        {
            anims.add(newstring(f.anims[i]));
            string file;
            copystring(file, f.anims[i]);
            if(char *clip = strchr(file, ':')) *clip = '\0'; // one of several in the file
            reader.add(file);
        }
    }

    ~parsedmesh()
    {
        DELETEA(name);
        DELETEA(skel);
        anims.deletearrays();
        adjusts.deletecontents();
        DELETEP(group);
    }

    // on a worker
    void parse()
    {
        group->reader = &reader;
        loaded = group->load(name, smooth);
        if(loaded) loopv(anims)
        {
            int errors = reader.errors.length();
            loopvj(adjusts) if(adjusts[j]->anim == i) group->parseadjust(adjusts[j]->bones, adjusts[j]->v);
            if(group->parseanim(anims[i])) continue;
            while(reader.errors.length() > errors) delete[] reader.errors.pop();
            break; // the config reads it again and says what's wrong, with the rest after it so they stay in order
        }
        group->reader = NULL;
    }
};

struct meshslot
{
    char *name;
    uint job; // that reads it, until it's done
    bool held; // until everything that shares its skeleton is known
    parsedmesh *mesh; // since then
};
static hashnameset<meshslot> meshslots;

// what one worker reads in order: a single mesh, or all those that share a skeleton, as each adds to it
struct meshjob : assetjob
{
    vector<parsedmesh *> meshes; // its own until it's applied, as a worker can still be reading one that's cancelled

    meshjob() : assetjob(MESHJOBBYTES) {}
    ~meshjob() { meshes.deletecontents(); }

    void run() { loopv(meshes) if(!cancelled()) meshes[i]->parse(); }

    void dropped() { assetsloading.ended(JOB_MODEL); }

    bool apply()
    {
        assetsloading.ended(JOB_MODEL);
        assetsloading.loaded("model", meshes.last()->name);
        loopv(meshes)
        {
            meshslot *s = meshslots.access(meshes[i]->name);
            if(!s) { delete meshes[i]; continue; }
            s->job = 0;
            s->mesh = meshes[i];
        }
        meshes.setsize(0);
        return true;
    }
};

// what a worker has read of a mesh the config being run asks for, or NULL if it has to be read now
animmodel::meshgroup *animmodel::takeparsed(const char *name, const char *skel, float smooth)
{
    meshslot *s = meshslots.access(name);
    if(!s) return NULL;
    if(s->job)
    {
        loadtimer timer(LOADTIME_WAIT, name);
        assetjobs.finish(s->job);
        s = meshslots.access(name);
        if(!s) return NULL;
    }
    parsedmesh *m = s->mesh;
    s->mesh = NULL;
    if(!m) return NULL;
    // the first config to load it decides how, and another may have been noted first
    bool same = m->loaded && m->smooth == smooth && (skel ? m->skel && !strcmp(m->skel, skel) : !m->skel);
    meshgroup *group = NULL;
    if(same && m->group->claimskeleton())
    {
        group = m->group;
        m->group = NULL;
        loopv(m->reader.errors) conoutf(colourred, "%s", m->reader.errors[i]);
    }
    delete m;
    return group;
}

struct modelreads
{
    char *name;
    vector<char *> files; // the meshes being read for it, and the images being looked for
    vector<char *> models; // those that come with it

    modelreads() : name(NULL) {}
};

// has workers read what models are made of before they're loaded
static struct modelparses
{
    hashnameset<modelreads> noted; // until they're deleted or the world changes
    vector<meshjob *> skeletons; // those with a named skeleton, until every model that shares it is known

    void clear()
    {
        enumerate(noted, modelreads, n, { delete[] n.name; n.files.deletearrays(); n.models.deletearrays(); });
        noted.clear();
        loopv(skeletons) delete skeletons[i];
        skeletons.setsize(0);
        enumerate(meshslots, meshslot, s,
        {
            if(s.job) assetjobs.cancel(s.job);
            DELETEP(s.mesh);
            DELETEA(s.name);
        });
        meshslots.clear();
    }

    void submit(meshjob *job)
    {
        vector<meshslot *> slots;
        loopv(job->meshes) if(meshslot *s = meshslots.access(job->meshes[i]->name)) { s->held = false; slots.add(s); }
        assetsloading.started(JOB_MODEL);
        uint id = assetjobs.submit(job, JOB_MODEL, REQUEST_NEEDED);
        loopv(slots) slots[i]->job = id; // 0 when it's too late for more, and the job is gone
    }

    void read(animmodel *m, const modelnotes::meshfile &f, vector<char *> &files)
    {
        if(animmodel::meshgroups.access(f.name)) return;
        files.add(newstring(f.name));
        if(meshslots.access(f.name)) return;
        if(f.skel && skelmodel::skeletons.access(f.skel)) return; // one in use can't be added to from another thread
        meshjob *job = NULL;
        if(f.skel) loopv(skeletons) if(!strcmp(skeletons[i]->meshes[0]->skel, f.skel)) { job = skeletons[i]; break; }
        animmodel::meshgroup *group = m->newmeshgroup();
        group->newskeleton(f.skel, job ? job->meshes[0]->group : NULL);
        if(!job)
        {
            job = new meshjob;
            if(f.skel) skeletons.add(job);
        }
        job->meshes.add(new parsedmesh(f, group));
        meshslot s;
        s.name = newstring(f.name);
        s.job = 0;
        s.held = f.skel != NULL;
        s.mesh = NULL;
        meshslots.add(s);
        if(!f.skel) submit(job);
    }

    // whether a model still has to be read
    static bool wanted(const char *name)
    {
        return name && *name && !assetsync && !models.access(name) && !failedmodels.find(name, NULL) && sandboxpath(name);
    }

    // whether the script of a model has been looked for, having a worker do so if not
    bool ready(const char *name) { return !wanted(name) || noted.access(name) || modelscripts.look(name); }

    // runs the config of a model to find what it's made of, and lists the meshes being read for it, and the models that come with
    // it, which are its LODs and what it collides as
    void add(const char *name, vector<char *> &files, vector<char *> &with)
    {
        if(!wanted(name)) return;
        modelreads *n = noted.access(name);
        if(!n)
        {
            char *key = newstring(name);
            n = &noted[key];
            n->name = key;
            note(name, n->files, n->models);
        }
        loopv(n->files) files.add(newstring(n->files[i]));
        loopv(n->models)
        {
            bool listed = false;
            loopvj(with) if(!strcmp(with[j], n->models[i])) { listed = true; break; }
            if(!listed) with.add(newstring(n->models[i]));
        }
    }

    void note(const char *name, vector<char *> &files, vector<char *> &with)
    {
        loadtimer timer(LOADTIME_MODEL, name);
        bool configured = false;
        loopj(2) loopi(NUMMODELTYPES) // those without a config can be made of files with set names
        {
            animmodel *m = (animmodel *)modeltypes[i](name);
            modelnotes notes;
            loadingmodel = m;
            if(j) m->defaultfiles(notes);
            else LIFTMAP(if(m->note(notes)) configured = true);
            loadingmodel = NULL;
            loopvk(notes.files) read(m, *notes.files[k], files);
            delete m;
            if(notes.files.empty()) continue;
            lookforimages(notes.images, files);
            with.move(notes.models);
            return;
        }
        if(!configured) failedmodels.add(newstring(name)); // there's nothing to load, so it isn't looked for again
    }

    // once every model has been added
    void start()
    {
        loopv(skeletons) submit(skeletons[i]);
        skeletons.setsize(0);
    }

    // when it's deleted, so it's read again if it's asked for again
    void forget(const char *name)
    {
        modelreads *n = noted.access(name);
        if(!n) return;
        char *old = n->name;
        n->files.deletearrays();
        n->models.deletearrays();
        noted.remove(name);
        delete[] old;
    }

    // once what they were read for has been loaded, or can't be
    void done(const vector<char *> &files)
    {
        loopv(files) if(meshslot *m = meshslots.access(files[i])) if(!m->job && !m->held)
        {
            char *old = m->name;
            DELETEP(m->mesh);
            meshslots.remove(files[i]);
            delete[] old;
        }
    }
} parses;

// models asked for and not loaded yet, which nothing waits for during play
VAR(IDF_PERSIST, loadmodeltime, 1, 50, 1000); // how often the loading screen is updated while loading models

struct modelask
{
    char *name;
    vector<char *> files; // the meshes being read for it and what comes with it, and the images being looked for
    vector<char *> models; // itself and what comes with it
    int noted; // how many of those have had their configs run to find what they're made of
    bool looked; // the config of the next one has been looked for
    int priority;
    bool msg;
    model *m; // once it's loaded, while it's held until its shaders have been compiled
    vector<Shader *> shaders;

    modelask(const char *name, int priority) : name(newstring(name)), noted(0), looked(false), priority(priority), msg(false), m(NULL) { models.add(newstring(name)); }
    ~modelask() { if(m) m->held = false; delete[] name; files.deletearrays(); models.deletearrays(); }

    // whether the config of the next one can be run
    bool canread()
    {
        if(noted >= models.length()) return false;
        if(!looked) looked = parses.ready(models[noted]);
        return looked;
    }

    void read()
    {
        string s; // as the list it's in can grow
        copystring(s, models[noted++]);
        looked = false;
        parses.add(s, files, models);
    }

    bool ready() const
    {
        if(noted < models.length()) return false;
        if(m)
        {
            if(assetsloading.scopes) return true; // the load waits for its shaders by itself
            loopv(shaders) if(shaders[i]->build == SHADER_ASKED || shaders[i]->build == SHADER_STARTED) return false;
            return true;
        }
        loopv(files)
        {
            if(meshslot *m = meshslots.access(files[i])) if(m->job || m->held) return false;
            if(lookingforimage(files[i])) return false;
        }
        return true;
    }
};
static vector<modelask *> modelasks;
static hashtable<const char *, modelask *> modelasked;
static int loadingnow = 0; // while over 0, loadmodel loads a model rather than ask for it
static bool lateshadows = false; // map models arrived that lights have cached shadows without
static bool latemeshes = false; // the shadow meshes are to be made once every map model asked for is there

static void askmodel(const char *name, int priority, bool msg)
{
    if(modelask **old = modelasked.access(name))
    {
        (*old)->priority = max((*old)->priority, priority);
        if(msg) (*old)->msg = true;
        return;
    }
    if(editmode) modelscripts.retry(name);
    modelask *a = new modelask(name, priority);
    a->msg = msg;
    modelasks.add(a);
    modelasked[a->name] = a;
}

void clearmodelasks()
{
    modelasked.clear();
    modelasks.deletecontents();
    parses.clear();
    lateshadows = latemeshes = false;
}

// whether any of the map's models are still to come, which what's drawn once of the map waits for
bool mapmodelsasked()
{
    loopv(modelasks) if(modelasks[i]->priority >= REQUEST_NEEDED) return true;
    return false;
}

// has the shadow meshes made later if there are, as they'd only be made twice
bool waitshadowmeshes()
{
    latemeshes = mapmodelsasked();
    return latemeshes;
}

void remakeshadowmeshes() { latemeshes = true; }

// gives a map model its slot, which has to happen here as the octree holds its entities by its bounds
static void bindmapmodel(int n, model *m)
{
    loadingnow++;
    if(m->collide) m->setBIH(); // rays need it whatever the shape it collides with
    if(m->collidemodel) if(model *c = loadmodel(m->collidemodel)) if(!c->bih) c->setBIH();
    loadingnow--;
    vector<int> taken;
    takemapmodel(n, taken);
    mapmodels[n].m = m;
    m->scenery = true;
    putmapmodels(taken);
}

extern vector<Shader *> *askedshaders;

static void finishmodel(modelask *a)
{
    loadingnow++;
    model *m = a->m;
    if(!m && (m = loadmodel(a->name, -1)))
    {
        m->preloadmeshes();
        loopv(mapmodels) if(mapmodels[i].name[0] && !strcmp(mapmodels[i].name, a->name)) { m->scenery = true; break; } // which needs fewer
        askedshaders = &a->shaders;
        m->preloadshaders();
        askedshaders = NULL;
        parses.done(a->files);
        if(!assetsloading.scopes && a->shaders.length())
        { // compiling them as it's drawn would hold up a frame
            a->m = m;
            m->held = true;
            loadingnow--;
            return;
        }
    }
    else if(!m) parses.done(a->files);
    modelasks.removeobj(a);
    modelasked.remove(a->name);
    if(m)
    {
        if(m->held)
        {
            m->held = false;
            if(m->arrived) m->arrived = max(int(getclockticks()), 1);
        }
        bool mapped = false;
        loopv(mapmodels) if(!mapmodels[i].m && mapmodels[i].name[0])
        {
            model *mm = models.find(mapmodels[i].name, NULL); // also those that came along with it, such as its LODs
            if(!mm || mm->held) continue;
            bindmapmodel(i, mm);
            mapped = true;
        }
        if(mapped)
        {
            texturequeue queue; // or a load wouldn't ask for them, and what's drawn again after the last of them wouldn't wait
            m->requestskins(REQUEST_MAP, true);
            lateshadows = true;
            if(makingshadowmeshes()) latemeshes = true; // those made so far lack it
        }
    }
    else if(a->msg)
    {
        modelmissing(a->name);
        conoutf(colourred, "Could not load model: %s", a->name);
    }
    loadingnow--;
    a->m = NULL;
    delete a;
}

// loads all that's been asked for, for the end of a load, as the shaders to wait for can't be known before
void finishmodelasks(const char *title)
{
    if(modelasks.empty()) return;
    loadstep step(title);
    int total = modelasks.length(), idle = 0;
    while(modelasks.length() && idle < 1000)
    {
        int left = modelasks.length();
        progress(clamp((total - left)/float(total), 0.01f, 1.f), "Loading model: %s", modelasks[0]->name);
        updatemodelasks(loadmodeltime);
        if(modelasks.length() < left || assetjobs.work(1)) idle = 0;
        else idle++; // nothing is on its way, so what's left can't be loaded
    }
}

static bool wornasked = false; // whether the shaders of all that players can wear have been asked for
static void deletemodels(vector<model *> &gone);

void forgetwornshaders() { wornasked = false; }

// whether a model has a folder at all, as looking for each file it could have takes far longer
static bool hasmodelfolder(const char *name)
{
    string s;
    copystring(s, copypath(name));
    bool found = !modelscripts.nofolder(name);
    if(found && assetsync) // no worker has looked
    {
        int prevpass = startredirectpass(0, 2);
        found = findfile(s, "e") != NULL;
        endredirectpass(prevpass);
    }
    if(found) return true;
    vector<char *> files;
    found = listzipfiles(s, NULL, files) > 0;
    files.deletearrays();
    if(found) return true;
    string file, to;
    formatstring(file, "%s/iqm.cfg", name); // a removed model's redirect takes its whole folder, so any file of it will do
    return findredirect(file, to);
}

// has compiled what a player or bot who joins later can turn up wearing, whatever that is. Only their models know which shaders
// they need, so all of them are loaded and deleted again, once, as the shaders are kept.
static void askwornshaders()
{
    static int skelmode = -1;
    modelscripts.update();
    if(wornasked && skelmode == gpuskel) return;
    wornasked = true;
    skelmode = gpuskel;
    loadstep step("Shaders of vanities");
    vector<char *> names, asked;
    vector<model *> had, gone;
    enumerate(models, model *, m, had.add(m));
    game::wornmodels(names);
    loopv(names) parses.ready(names[i]);
    modelscripts.finish("Looking for vanities..");
    loopv(names) if(!models.access(names[i]) && !failedmodels.find(names[i], NULL) && hasmodelfolder(names[i]))
    {
        askmodel(names[i], REQUEST_PROP, false);
        asked.add(names[i]);
    }
    finishmodelasks("Shaders of vanities");
    loopv(asked) if(failedmodels.access(asked[i]))
    { // which is only worth saying of what someone wears, so that has to find out for itself
        forgetfailedmodel(asked[i]);
        parses.forget(asked[i]);
    }
    names.deletearrays();
    enumerate(models, model *, m, if(had.find(m) < 0) gone.add(m));
    deletemodels(gone);
}

// has what the world being loaded can draw compiled
void askmodelshaders()
{
    askwornshaders();
    vector<extentity *> &ents = entities::getents();
    loopv(ents) if(ents[i]->type == ET_MAPMODEL && ents[i]->attrs[4] > 0 && ents[i]->attrs[4] < 100 && mapmodels.inrange(ents[i]->attrs[0]))
    {
        if(model *m = mapmodels[ents[i]->attrs[0]].m) m->faded = true;
    }
    enumerate(models, model *, m, if(m->wanted == assetworld) m->preloadshaders());
}

// moves on what's been asked for, for about this long
void updatemodelasks(int millis)
{
    if((lateshadows || latemeshes) && !maploading && !mapmodelsasked())
    {
        if(latemeshes) queueshadowmeshes();
        clearshadowmapcache();
        lateshadows = latemeshes = false;
    }
    if(modelasks.empty()) { updateshadowmeshes(millis); return; }
    if(makingshadowmeshes() && !mapmodelsasked()) updateshadowmeshes(max(millis/2, 1));
    texturestate state;
    int start = getclockticks();
    bool more = false;
    vector<modelask *> reads; // those whose configs are there to run
    loopk(2) // bodies and what's needed don't wait for the rest to be looked for
    {
        loopv(modelasks) if((modelasks[i]->priority >= REQUEST_PLAYER) == !k && modelasks[i]->canread()) reads.add(modelasks[i]);
        modelscripts.start();
    }
    while(reads.length()) // the most wanted first, leaving half of the time for those already read
    {
        int next = 0;
        loopv(reads) if(reads[i]->priority > reads[next]->priority) next = i;
        if(int(getclockticks()) - start >= max(millis/2, 1)) break;
        reads[next]->read();
        if(!reads[next]->canread()) reads.remove(next);
    }
    loopv(modelasks) if(modelasks[i]->noted < modelasks[i]->models.length() && modelasks[i]->priority >= REQUEST_PLAYER) { more = true; break; }
    modelscripts.start();
    if(!more) parses.start(); // bodies share a skeleton, which is read in one go, so they have to be known by then
    do
    {
        modelask *best = NULL;
        loopv(modelasks) if((!best || modelasks[i]->priority > best->priority) && modelasks[i]->ready()) best = modelasks[i];
        if(!best) break;
        finishmodel(best);
    }
    while(int(getclockticks()) - start < millis);
}

void preloadusedmapmodels(bool msg, bool bih)
{
    vector<extentity *> &ents = entities::getents();
    vector<int> used;
    loopv(ents) if(ents[i]->type == ET_MAPMODEL && ents[i]->attrs[0] >= 0 && used.find(ents[i]->attrs[0]) < 0) used.add(ents[i]->attrs[0]);
    loopv(used)
    {
        int n = used[i];
        if(!mapmodels.inrange(n)) { if(msg) conoutf(colourred, "Could not find map model: %d", n); continue; }
        if(!mapmodels[n].name[0]) continue;
        model *m = loadmodel(NULL, n, msg);
        if(!m) continue;
        if(bih) m->preloadBIH();
        else if(m->collide) m->setBIH();
        m->preloadmeshes();
        m->preloadshaders();
    }
    needmapskins();
}

// for what the map now allows or no longer does, before the world is built again
void reloadmapmodels()
{
    if(maploading || !connected()) return;
    assetloads loads;
    preloadusedmapmodels();
    finishshaders();
}

// how players, items and objectives dissolve as they appear and go away
VAR(IDF_PERSIST, materialise, 0, 1, 1); // 0 = evenly, as other models do, 1 = in patches with a glowing edge
FVAR(IDF_PERSIST, materialisesize, 0.1f, 1.25f, 16); // how big the patches are
FVAR(IDF_PERSIST, materialiseedge, 0, 0.2f, 1); // how wide the edge is, 0 turns it off
FVAR(IDF_PERSIST, materialiseglow, 0, 0.65f, 1); // how much the edge glows, too much and it blooms to white

model *loadmodel(const char *name, int i, bool msg, model *parent)
{
    if(!name)
    {
        if(!mapmodels.inrange(i)) return NULL;
        mapmodelinfo &mmi = mapmodels[i];
        if(mmi.m) return mmi.m;
        name = mmi.name;
    }
    model **mm = models.access(name);
    texturequeue queue;
    model *m;
    if(mm)
    {
        m = *mm;
        if(m->wanted != assetworld)
        {
            if(msg && assetsloading.scopes) progress(loadprogress, "Loading model: %s", name);
            wantmodel(m);
        }
        if(m->held && !loadingnow && !assetsync) return NULL;
        if(parent && !m->parentlod) m->parentlod = parent; // cleared since this LOD loaded
    }
    else
    {
        if(!name[0] || loadingmodel || failedmodels.find(name, NULL)) return NULL;
        if(!loadingnow && !assetsync)
        {
            askmodel(name, i >= 0 ? REQUEST_NEEDED : REQUEST_PLAYER, msg);
            return NULL;
        }
        loadingnow++; // its LODs come with it
        if(!sandboxpath(name))
        {
            conoutf(colourred, "Not loading model %s from outside the game's folders", name);
            failedmodels.add(newstring(name));
            loadingnow--;
            return NULL;
        }
        assetowner owner(ASSET_SKIN);
        loadtimer timer(LOADTIME_MODEL, name);
        loopi(NUMMODELTYPES)
        {
            if(msg && assetsloading.scopes) progress(loadprogress, "Loading model: %s", name);
            m = modeltypes[i](name);
            if(!m) continue;
            loadingmodel = m;
            bool loaded = false;
            LIFTMAP(loaded = m->load(parent));
            if(loaded) break;
            DELETEP(m);
        }
        loadingmodel = NULL;
        if(!m)
        {
            failedmodels.add(newstring(name));
            loadingnow--;
            return NULL;
        }
        models.access(m->name, m);
        m->wanted = assetworld;
        if(!assetsync && !assetsloading.scopes) m->arrived = max(int(getclockticks()), 1);
        m->loadlods(msg);
        loadingnow--;
    }
    if(mapmodels.inrange(i) && !mapmodels[i].m) bindmapmodel(i, m);
    return m;
}

// loads a model at once, with its LODs, for what can't wait for it
model *loadmodelnow(const char *name, model *parent)
{
    loadingnow++;
    model *m = loadmodel(name, -1, false, parent);
    loadingnow--;
    return m;
}

void clear_models()
{
    enumerate(models, model *, m, delete m);
    changedmapmodels();
}

#define MDLRECORDSTART 4096 // records the stream starts with room for
#define MDLRECORDLIMIT (1<<29) // the most texels the stream holds, as list entries keep their top 3 bits for a shadow side

VARR(mdlrecordtexels, int(sizeof(mdlrecord)/16));
VARR(mdlrimbrightmax, 4); // the brightest a rim light can be, which its strength in a model's record is a fraction of

int mdlrecordgen = 1; // changes whenever the records already uploaded can't be used again, which a frame starts afresh and orphaning the buffer does

// the stream of instance records and lists of them model shaders read, appended to and orphaned when full
static struct mdlrecordstream
{
    GLuint buf = 0, tex = 0;
    int size = 0, offset = 0; // in texels
    int texsize = 0; // the size of the storage the texture was last attached to
    int viewused = 0; // texels the view being drawn has uploaded
    vector<uint> staged; // records and lists to upload together, as the words of texels

    void cleanup()
    {
        if(tex) { glDeleteTextures(1, &tex); tex = 0; }
        if(buf) { glDeleteBuffers_(1, &buf); buf = 0; }
        size = offset = texsize = 0;
        mdlrecordgen++;
    }

    // gives the buffer new storage
    void orphan()
    {
        assetowner owner(ASSET_MODEL);
        if(!buf) glGenBuffers_(1, &buf);
        glBindBuffer_(GL_TEXTURE_BUFFER, buf);
        glBufferData_(GL_TEXTURE_BUFFER, size*16, NULL, GL_STREAM_DRAW);
        glBindBuffer_(GL_TEXTURE_BUFFER, 0);
        if(!tex) glGenTextures(1, &tex);
        if(texsize != size)
        {   // attached again when the storage changes size, rather than trusting every driver to see the new size of storage it already had
            GLint active = GL_TEXTURE0;
            glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
            glActiveTexture_(GL_TEXTURE0 + TEX_MDLRECORDS);
            glBindTexture(GL_TEXTURE_BUFFER, tex);
            glTexBuffer_(GL_TEXTURE_BUFFER, GL_RGBA32UI, buf);
            glActiveTexture_(active);
            texsize = size;
        }
        offset = 0;
        mdlrecordgen++;
    }

    // makes room for n texels at once, so the records already in the buffer stay usable while they're added
    void reserve(int n)
    {
        if(n <= size - offset) return;
        // filling it partway through a view loses the records the view already has, so it grows until a view fits
        if(n > size || viewused > 0) size = min(max(size*2, n, int(MDLRECORDSTART)*mdlrecordtexels), max(min(hwtexbuffersize, int(MDLRECORDLIMIT)), mdlrecordtexels));
        orphan();
    }

    // a view starts, which gives the buffer new storage now if what the last one used wouldn't fit in what's left
    void startview()
    {
        int lastused = viewused;
        viewused = 0;
        if(buf && size - offset < lastused + lastused/4) orphan();
    }

    mdlrecord &addrecord()
    {
        int at = staged.length();
        staged.pad(sizeof(mdlrecord)/sizeof(uint));
        return *(mdlrecord *)&staged[at];
    }

    mdlrecord &last() { return *(mdlrecord *)&staged[staged.length() - sizeof(mdlrecord)/sizeof(uint)]; }

    // the texel the next staged texel goes to, once room has been reserved for everything staged
    int next() const { return offset + staged.length()/4; }

    // adds a list of the texels records start at, four to a texel
    void addlist(const uint *list, int n)
    {
        staged.put(list, n);
        while(staged.length()%4) staged.add(0);
    }

    // uploads everything staged, returning false where it didn't all fit in what the hardware can hold, which drops the rest and
    // forgets where every record already uploaded is, as some of those places were never written
    bool flush()
    {
        if(staged.empty()) return true;
        int n = staged.length()/4;
        reserve(n);
        bool fits = n <= size - offset;
        n = min(n, size - offset);
        glBindBuffer_(GL_TEXTURE_BUFFER, buf);
        glBufferSubData_(GL_TEXTURE_BUFFER, offset*16, n*16, staged.getbuf()); // cheaper than mapping for the few records a pass has, and never mixed with it, which makes drivers wait
        glBindBuffer_(GL_TEXTURE_BUFFER, 0);
        staged.setsize(0);
        offset += n;
        viewused += n;
        if(!fits) mdlrecordgen++;
        return fits;
    }
} mdlrecords;

// for the next world to start it afresh, or it would stay as large as the busiest one needed
void clearmdlrecords() { mdlrecords.cleanup(); }

mdlrecord &addmdlrecord() { return mdlrecords.addrecord(); }

// where an instance's record is, for each of the last two models it was drawn with, while they can still be used
struct mdlrecordcache
{
    model *m[2];
    int record[2], gen[2];

    mdlrecordcache() { gen[0] = gen[1] = 0; m[0] = m[1] = NULL; record[0] = record[1] = 0; }

    int find(model *mdl) const
    {
        loopi(2) if(m[i] == mdl && gen[i] == mdlrecordgen) return record[i];
        return -1;
    }

    void store(model *mdl, int rec)
    {
        int i = m[0] == mdl || gen[0] != mdlrecordgen ? 0 : 1;
        m[i] = mdl;
        record[i] = rec;
        gen[i] = mdlrecordgen;
    }
};
static vector<mdlrecordcache> mapmodelrecords; // by entity, as each light gathers map models again

// copies of the records of map models that can't change during play, for each of the last two models they were drawn with,
// so they're copied into the stream each frame rather than worked out again
struct mdlheldrecord
{
    model *m[2];
    int epoch[2];
    mdlrecord r[2];

    mdlheldrecord() { m[0] = m[1] = NULL; epoch[0] = epoch[1] = -1; }

    const mdlrecord *find(model *mdl, int ep) const
    {
        loopi(2) if(m[i] == mdl && epoch[i] == ep) return &r[i];
        return NULL;
    }

    void store(model *mdl, int ep, const mdlrecord &rec)
    {
        int i = m[0] == mdl || epoch[0] != ep ? 0 : 1;
        m[i] = mdl;
        epoch[i] = ep;
        r[i] = rec;
    }
};
static vector<mdlheldrecord> mapmodelheld;

void forgetmapmodelrecords(int ent)
{
    if(mapmodelheld.inrange(ent)) mapmodelheld[ent] = mdlheldrecord();
}

void cleanupmodels()
{
    enumerate(models, model *, m, { m->cleanup(); m->skinned = 0; });
    mdlrecords.cleanup();
}

int modelready(const char *name, bool msg)
{
    if(!name || !*name) return -1;
    if(loadmodel(name, -1, msg)) return 1;
    return failedmodels.find(name, NULL) ? -1 : 0;
}

bool modelarriving(const char *name)
{
    model *m = name && *name ? models.find(name, NULL) : NULL;
    return m && !m->held && arrivefade(m->arrived) < 1;
}

// asks for a model that will be drawn, and for its skins once it has been loaded
void requestmodel(const char *name, int priority)
{
    if(!name || !*name) return;
    model *m = models.find(name, NULL);
    if(!m)
    {
        if(!assetsync && !loadingmodel && !failedmodels.find(name, NULL)) askmodel(name, priority, false);
        return;
    }
    if(priority > REQUEST_MAP && priority < REQUEST_SEEN) m->askskins();
    m->requestskins(priority);
}

// asks for the skins of the map's models
void needmapskins()
{
    texturequeue queue;
    loopv(mapmodels)
    {
        model *m = mapmodels[i].m;
        if(!m || m->wanted != assetworld) continue;
        m->needskins();
        m->requestskins(REQUEST_MAP, true);
    }
}

// a skin turned out to have an alpha channel its header didn't say it had, or the other way around
void forgetskinshaders()
{
    enumerate(models, model *, m, m->forgetshaders());
}

// says the world being loaded or played uses a model already loaded, bringing back textures a map change freed
void wantmodel(model *m)
{
    if(m->wanted == assetworld) return;
    m->wanted = assetworld;
    m->wanttextures();
}

static void deletemodels(vector<model *> &gone)
{
    if(gone.empty()) return;
    loopv(modelasks) if(modelasks[i]->m && gone.find(modelasks[i]->m) >= 0) modelasks[i]->m = NULL; // loaded again
    resetmodelbatches(); // nothing drawn before now is drawn again
    clearauramodels();
    vector<int> taken;
    loopv(mapmodels)
    {
        mapmodelinfo &mmi = mapmodels[i];
        if(mmi.m && gone.find(mmi.m) >= 0)
        {
            takemapmodel(i, taken);
            mmi.m = NULL;
        }
        if(gone.find(mmi.collide) >= 0) mmi.collide = NULL;
    }
    const vector<extentity *> &ents = entities::getents();
    loopv(taken) if(ents[taken[i]]->flags&EF_SHADOWMESH) { remakeshadowmeshes(); break; } // they hold the shape it had, which can be another when it's back
    enumerate(models, model *, m,
    {
        if(m->parentlod && gone.find(m->parentlod) >= 0) m->parentlod = NULL;
        if(m->haslod()) loopv(gone) m->forgetlod(gone[i]);
    });
    loopv(gone) models.remove(gone[i]->name);
    loopv(gone) parses.forget(gone[i]->name);
    loopv(gone) delete gone[i];
    putmapmodels(taken);
    changedmapmodels();
}

namespace modeledit { static bool touched(const char *name); }

// deletes every model the world just loaded didn't ask for, along with the meshes and skeletons only they used
void freemodels()
{
    vector<model *> gone;
    enumerate(models, model *, m, if(m->wanted != assetworld && !modeledit::touched(m->name)) gone.add(m));
    deletemodels(gone);
}

void clearmodel(const char *name, bool msg)
{
    modelscripts.clear(); // its config may have been changed, also if the model isn't loaded any more
    forgetfailedmodel(name); // or it's been made since
    model *m = models.find(name, NULL);
    if(!m) { if(msg) conoutf(colourred, "Model %s is not loaded", name); return; }
    vector<model *> gone;
    gone.add(m);
    deletemodels(gone);
    if(msg) conoutf(colouryellow, "Cleared model %s", name);
}

ICOMMAND(0, clearmodel, "s", (char *name), clearmodel(name, true));

void enummodels()
{
    vector<char> buf;
    enumerate(models, model *, m,
    {
        if(buf.length()) buf.add(' ');
        buf.put(m->name, strlen(m->name));
    });
    buf.add('\0');
    result(buf.getbuf());
}

COMMAND(0, enummodels, "");

bool modeloccluded(const vec &center, float radius)
{
    ivec bbmin(vec(center).sub(radius)), bbmax(vec(center).add(radius+1));
    if(!insideworld(bbmin) || !insideworld(bbmax)) return false;
    return pvsoccluded(bbmin, bbmax) || bboccluded(bbmin, bbmax);
}

struct batchedmodel
{
    modelstate state;
    int attached, ent; // the map model entity, or -1 where the record cache is its own
    mdlrecordcache records;
    int visible; // the sides or splits of the shadow being drawn it's in
    int culled; // the test the main pass culled it by, if any, which the later passes of the view take theirs from
    dynent *d;
    int next;
    model *shadowm; // the LOD drawn in the shadow pass under way, when it isn't the batch's
};
struct modelbatch
{
    model *m;
    int flags, batched;
};
static vector<batchedmodel> batchedmodels;
static vector<modelbatch> batches;
static vector<modelattach> modelattached;

// a map model a light's shadow draws, listed straight from the light's gathering rather than batched, as with thousands of them
// copying each one's state into a batched model and reading it back cost more than drawing them; what drawing the shadow
// needs to know of it is worked out as it's listed, so its state is only looked at to work out its record
#define SHADOWMME_DYNAMIC (1<<0) // animated or spinning, so drawn with the models that move
#define SHADOWMME_MOVING (1<<1) // moving now, so lights can't keep the sides they've cached of it
#define SHADOWMME_NOSHADOW (1<<2) // its LOD is alpha blended, which no shadow draws
#define SHADOWMME_NOINSTANCE (1<<3) // drawn on its own
#define SHADOWMME_MIRRORED (1<<6) // drawn as its mirror image
struct shadowmapmodelentry
{
    model *m; // with its LOD for this light
    int ent;
    ushort visible, flags; // the sides or splits of the light's shadow it's in, and its SHADOWMME_ flags
};
static vector<shadowmapmodelentry> shadowmapmodelentries;

int modelbatchgen = 0; // changes each time the batches are reset, which every view does before its shadows
static int shadowlistgen = 0; // changes whenever the batches or which shadows their models are in do

void resetmodelbatches()
{
    shadowlistgen++;
    shadowmapmodelentries.setsize(0);
    mdlrecords.startview();
    mdlrecordgen++;
    modelbatchgen++;
    batchedmodels.setsize(0);
    batches.setsize(0);
    modelattached.setsize(0);
}

void addbatchedmodel(model *m, batchedmodel &bm, int idx)
{
    shadowlistgen++;
    modelbatch *b = NULL;
    if(batches.inrange(m->batch))
    {
        b = &batches[m->batch];
        if(b->m == m && (b->flags&MDL_MAPMODEL) == (bm.state.flags&MDL_MAPMODEL))
            goto foundbatch;
    }

    m->batch = batches.length();
    b = &batches.add();
    b->m = m;
    b->flags = 0;
    b->batched = -1;

foundbatch:
    b->flags |= bm.state.flags;
    bm.next = b->batched;
    b->batched = idx;
}

static inline bool isbatchdynamic(modelbatch &b)
{
    return b.m->animated() || b.flags&MDL_FORCEDYNAMIC;
}

static inline int batchedanim(const entmodelstate &state)
{
    int anim = state.anim;
    if(shadowmapping > SM_REFLECT || drawtex == DRAWTEX_AURA || transdepthmodels) anim |= ANIM_NOSKIN;
    else if(state.flags&MDL_FULLBRIGHT) anim |= ANIM_FULLBRIGHT;
    return anim;
}

static inline int batchedanim(const batchedmodel &b) { return batchedanim(b.state); }

// the state a map model a light's shadow lists is drawn with, as a batched one would have, for the few times drawing it needs all of it
static modelstate &shadowmapmodelstate(int ent)
{
    static modelstate state;
    state.reset();
    (entmodelstate &)state = getshadowmapmodelstate(ent);
    state.flags |= MDL_MAPMODEL;
    return state;
}

static inline void renderbatchedmodel(model *m, batchedmodel &b)
{
    if(b.attached>=0) b.state.attached = &modelattached[b.attached];
    m->render(batchedanim(b), &b.state, b.d);
}

VAR(IDF_PERSIST, instancemodels, 0, 1, 1); // draw the models that differ only in their records together, 0 draws each on its own from the same records
#define MDLINSTANCEMAX 1024 // the most instances one draw takes

int mdlinstdraws = 0, mdlinstances = 0;

// a batched model waiting to share a draw, with what it must share with the others in it
struct batchedinstance
{
    batchedmodel *bm; // NULL for a map model a light's shadow lists
    int ent; // the map model entity, or -1
    model *m;
    Texture *mixer;
    int aamask; // aamask is -1 where the pass leaves it alone
    GLuint envmap;
    uint record;
    int sides; // the sides of a point light's shadow it's drawn into at once, or 0 for a pass that has one view
    GLenum cull; // the faces culled for those sides, or 0 where the pass leaves it alone
    bool mirrored; // drawn as its mirror image, which takes a reversed front face
};

// a run of batched instances drawn at once
struct instancerun
{
    int first, count, draws; // draws counts each instance once for each of its sides
    uint list; // the texel its list of records starts at, or its record where it has one instance
};

// packs the sides into shadowsides, three bits each, for instances to pick from by gl_InstanceID, returning how many there are
static inline int setshadowsides(int sides)
{
    int packed = 0, n = 0;
    loopk(8) if(sides&(1<<k)) packed |= k<<(3*n++);
    GLOBALPARAMI(shadowsides, packed);
    return n;
}

// holds the models of a pass that can share draws, then uploads the records they lack and the lists of where each run's are at once, and draws them in runs that share a model, mixer, envmap and mirroring
static struct mdlinstancer
{
    vector<batchedinstance> pending;
    vector<instancerun> runs;
    vector<uint> lists;
    bool shadow = false; // shadow passes bind no mixer or envmap, and get their models grouped already, by mirroring too
    model *started = NULL; // the model whose render state is set up for draws on their own, which flush and the draws it makes set up again

    // sets up the render state for drawing m on its own, only when a pass draws one, as the instanced runs set up their own
    void begin(model *m)
    {
        if(started == m) return;
        end();
        m->startrender();
        started = m;
    }

    void end()
    {
        if(!started) return;
        started->endrender();
        started = NULL;
    }

    static bool samerun(const batchedinstance &a, const batchedinstance &b) { return a.m == b.m && a.mixer == b.mixer && a.envmap == b.envmap && a.aamask == b.aamask && a.cull == b.cull && a.mirrored == b.mirrored; }

    static bool runless(const batchedinstance &a, const batchedinstance &b)
    {
        if(a.m != b.m) return a.m < b.m;
        if(a.aamask != b.aamask) return a.aamask < b.aamask;
        if(a.mirrored != b.mirrored) return a.mirrored < b.mirrored;
        if(a.mixer != b.mixer) return a.mixer < b.mixer;
        return a.envmap < b.envmap;
    }

    #define MDLPREFETCHAHEAD 8 // instances ahead whose records are asked for, as they're found by entity rather than in the order they're drawn

    static void prefetchrecords(const batchedinstance &inst)
    {
        if(inst.ent < 0) return;
        if(mapmodelrecords.inrange(inst.ent)) PREFETCH(&mapmodelrecords[inst.ent]);
        if(mapmodelheld.inrange(inst.ent))
        {
            const char *held = (const char *)&mapmodelheld[inst.ent];
            for(size_t k = 0; k < sizeof(mdlheldrecord); k += 64) PREFETCH(held + k);
        }
        if(!inst.bm && inst.m->wind) PREFETCH(&getshadowmapmodelstate(inst.ent)); // the wind patching a held record reads its state
    }

    static mdlrecordcache &records(batchedinstance &inst)
    {
        if(inst.ent < 0) return inst.bm->records;
        while(mapmodelrecords.length() <= inst.ent) mapmodelrecords.add();
        return mapmodelrecords[inst.ent];
    }

    // draws it now if it can't share a draw, otherwise holds it until flush
    // with sides, it's drawn into each of those sides of a point light's shadow or splits of the sun's, culling the faces cull gives
    void add(model *m, batchedmodel &bm, int aamask = -1, int sides = 0, GLenum cull = 0)
    {
        if(bm.attached >= 0 || bm.state.flags&MDL_CULL_QUERY || (bm.d && bm.d->ragdoll) || bm.state.anim&(ANIM_RAGDOLL|ANIM_NORENDER) || !m->instanceable())
        {
            begin(m);
            if(aamask >= 0) setaamask(aamask != 0);
            if(cull) glCullFace(cull);
            if(sides) animmodel::instancecount = setshadowsides(sides); // its record is a uniform, so its instances are its sides
            renderbatchedmodel(m, bm);
            animmodel::instancecount = 1;
            return;
        }
        batchedinstance &i = pending.add();
        i.bm = &bm;
        i.ent = bm.ent;
        i.m = m;
        i.aamask = aamask;
        i.sides = sides;
        i.cull = cull;
        i.mirrored = mdlmirrored(bm.state.flags);
        if(shadow)
        {
            i.mixer = NULL;
            i.envmap = 0;
            return;
        }
        i.mixer = bm.state.mixer;
        i.envmap = m->envmapped() ? lookupenvmap(closestenvmap(bm.state.o)) : 0;
    }

    // adds a map model a light's shadow lists, which has no batched model
    void addmapmodel(model *m, int ent, bool noinstance, bool mirrored, int sides, GLenum cull)
    {
        if(noinstance)
        {
            begin(m);
            if(cull) glCullFace(cull);
            if(sides) animmodel::instancecount = setshadowsides(sides);
            modelstate &state = shadowmapmodelstate(ent);
            m->render(batchedanim(state), &state, NULL);
            animmodel::instancecount = 1;
            return;
        }
        batchedinstance &i = pending.add();
        i.bm = NULL;
        i.ent = ent;
        i.m = m;
        i.aamask = -1;
        i.sides = sides;
        i.cull = cull;
        i.mirrored = mirrored;
        i.mixer = NULL;
        i.envmap = 0;
    }

    void flush()
    {
        end();
        if(pending.empty()) return;
        // the passes add each model's instances together, so only the spans of one model whose mixer, envmap or mirroring differ need sorting,
        // and shadow passes bind none of them; a model a pass has in more than one place just gets more than one run
        if(!shadow) for(int i = 0; i < pending.length();)
        {
            int n = 1;
            bool same = true;
            while(i+n < pending.length() && pending[i+n].m == pending[i].m && pending[i+n].aamask == pending[i].aamask)
            {
                if(same && !samerun(pending[i+n], pending[i+n-1])) same = false;
                n++;
            }
            if(!same) pending.sort(runless, i, n);
            i += n;
        }

        // the runs, and room for every record and list at once, so the records already in the buffer stay usable
        runs.setsize(0);
        int most = instancemodels ? MDLINSTANCEMAX : 1, listtexels = 0;
        for(int i = 0; i < pending.length();)
        {
            int n = 1;
            while(i+n < pending.length() && n < most && samerun(pending[i], pending[i+n])) n++;
            instancerun &r = runs.add();
            r.first = i;
            r.count = n;
            r.draws = 0;
            loopj(n) r.draws += pending[i+j].sides ? POPCOUNT(pending[i+j].sides) : 1;
            if(n > 1) listtexels += (r.draws+3)/4;
            i += n;
        }
        mdlrecords.reserve(pending.length()*mdlrecordtexels + listtexels);

        // the records earlier passes this frame wrote, and the rest worked out, then the lists, all uploaded at once
        int staged = 0, first = mdlrecords.next();
        loopi(min(pending.length(), int(MDLPREFETCHAHEAD))) prefetchrecords(pending[i]);
        loopv(pending)
        {
            if(i + MDLPREFETCHAHEAD < pending.length()) prefetchrecords(pending[i + MDLPREFETCHAHEAD]);
            batchedinstance &inst = pending[i];
            dynent *d = inst.bm ? inst.bm->d : NULL;
            float dissolve = !shadow && inst.bm ? inst.bm->state.dissolve : 0; // one partly dissolved has a record of its own, as shadows use the same ones
            int rec = dissolve > 0 ? -1 : records(inst).find(inst.m);
            if(rec >= 0) inst.record = rec;
            else
            {
                int hold = inst.ent >= 0 && !d && !inst.m->spins() && arrivefade(inst.m->arrived) >= 1 ? mapmodelhold(inst.ent) : -1; // a model that spins by itself turns every frame
                if(hold >= 0) while(mapmodelheld.length() <= inst.ent) mapmodelheld.add();
                const mdlrecord *held = hold >= 0 ? mapmodelheld[inst.ent].find(inst.m, hold) : NULL;
                if(held)
                {
                    mdlrecord &r = addmdlrecord();
                    r = *held;
                    if(dissolve > 0) r.setdissolve(dissolve);
                    if(inst.m->wind) inst.m->patchwind(r, inst.bm ? &inst.bm->state : &getshadowmapmodelstate(inst.ent), d); // the wind follows the camera and the time
                }
                else
                {
                    int before = mdlrecords.staged.length();
                    modelstate &state = inst.bm ? inst.bm->state : shadowmapmodelstate(inst.ent);
                    float missing = state.dissolve;
                    if(hold >= 0) state.dissolve = 0; // held without it, as it changes with the view
                    inst.m->collectinstance(batchedanim(state), &state, d);
                    state.dissolve = missing;
                    if(mdlrecords.staged.length() == before)
                    {   // one that can't be drawn still takes its slot, so the rest stay where they're expected, and its size of 0 draws nothing
                        mdlrecord &empty = addmdlrecord();
                        memset((void *)&empty, 0, sizeof(mdlrecord));
                        empty.rotation[3] = SHRT_MAX; // the identity, as shaders normalize the rotation and a zero one gives NaN positions
                    }
                    else if(hold >= 0)
                    {
                        mapmodelheld[inst.ent].store(inst.m, hold, mdlrecords.last());
                        if(dissolve > 0) mdlrecords.last().setdissolve(dissolve);
                    }
                }
                // where it'll be once uploaded, kept now so an instance a pass has more than once, like one in both a point light's cull groups, finds it
                inst.record = first + staged++*mdlrecordtexels;
                if(dissolve <= 0) records(inst).store(inst.m, inst.record);
            }
            if(d) d->lastrendered = lastmillis;
        }

        loopv(runs)
        {
            instancerun &r = runs[i];
            if(r.count <= 1) { r.list = pending[r.first].record; continue; } // its sides, if any, come from shadowsides, so it needs no list uploaded
            lists.setsize(0);
            loopj(r.count)
            {
                batchedinstance &inst = pending[r.first+j];
                if(!inst.sides) { lists.add(inst.record); continue; }
                loopk(8) if(inst.sides&(1<<k)) lists.add(inst.record | (uint(k)<<29));
            }
            r.list = mdlrecords.next();
            mdlrecords.addlist(lists.getbuf(), lists.length());
        }
        if(!mdlrecords.flush()) { pending.setsize(0); return; } // drawing them would read records past the end of the buffer

        model *m = NULL;
        GLenum cull = 0;
        loopv(runs)
        {
            instancerun &r = runs[i];
            batchedinstance &last = pending[r.first + r.count - 1];
            if(last.cull && last.cull != cull) glCullFace(cull = last.cull);
            if(last.m != m)
            {
                if(m) m->endrender();
                m = last.m;
                m->startrender();
            }
            if(last.aamask >= 0) setaamask(last.aamask != 0);
            if(r.count <= 1 && last.sides) setshadowsides(last.sides);
            GLOBALPARAMI(mdlrecord, r.list, r.count > 1 ? 1 : 0);
            modelstate &state = last.bm ? last.bm->state : shadowmapmodelstate(last.ent);
            m->drawinstances(batchedanim(state), &state, last.bm ? last.bm->d : NULL, r.draws, last.envmap);
        }
        if(m) m->endrender();
        pending.setsize(0);
    }
} mdlinstancer;

static inline void enablecullmodelquery()
{
    startbb();
}

static inline void rendercullmodelquery(model *m, dynent *d, const vec &center, float radius)
{
    if(fabs(camera1->o.x-center.x) < radius+1 &&
       fabs(camera1->o.y-center.y) < radius+1 &&
       fabs(camera1->o.z-center.z) < radius+1)
    {
        d->query = NULL;
        return;
    }
    d->query = newquery(d);
    if(!d->query) return;
    startquery(d->query);
    int br = int(radius*2)+1;
    drawbb(ivec(int(center.x-radius), int(center.y-radius), int(center.z-radius)), ivec(br, br, br));
    endquery(d->query);
}

static inline void disablecullmodelquery()
{
    endbb();
}

// whether the main pass culled a model for a later pass that leaves out the tests in skip, as cullmodel returns the first test that culls it,
// so it passed every test before that one
static inline bool culledwithout(int culled, int skip) { return (culled&~skip) != 0; }

FVAR(IDF_PERSIST, mdlcullpixels, 0, 4, 8); // how many pixels wide scenery has to be on screen to be drawn, 0 for any size
FVAR(IDF_PERSIST, mdlculldissolve, 0, 0.25f, 4); // how much wider than mdlcullpixels it starts to dissolve, as a fraction of it, 0 to disappear at once

// the squared pixels a unit covers at a distance of one unit, only worked out again when the view changes
static inline float viewsqpixelscale()
{
    static struct { float fovy, sqpixels; int viewh; } last = { -1, 0, -1 };
    if(fovy != last.fovy || viewh != last.viewh)
    {
        last.fovy = fovy;
        last.viewh = viewh;
        float pixels = max(viewh, 1)/(2*tanf(fovy/2*RAD));
        last.sqpixels = pixels*pixels;
    }
    return last.sqpixels;
}

// how much of some scenery is left out for how small it is on screen, where 1 isn't drawn at all. Players can't hide more of it by
// how much detail they ask for, and only a mapper can keep it for longer
static inline float sizedissolve(const entmodelstate &state)
{
    if(!(state.flags&MDL_CULL_SIZE) || state.flags&MDL_NOLOD || mdlcullpixels <= 0 || drawtex != DRAWTEX_NONE || editmode) return 0;
    float scale = max(state.lodscale, 1.0f), sqdist = camera1->o.squaredist(state.center),
          sqwidth = 4*state.radius*state.radius*scale*scale*viewsqpixelscale(),
          full = mdlcullpixels*(1 + mdlculldissolve);
    if(sqwidth >= full*full*sqdist) return 0;
    if(sqwidth < mdlcullpixels*mdlcullpixels*sqdist) return 1;
    return clamp((full - sqrtf(sqwidth/sqdist))/(full - mdlcullpixels), 0.0f, 1.0f);
}

static inline int cullmodel(model *m, const entmodelstate &state, float &dissolve, dynent *d = NULL)
{
    const vec &center = state.center;
    float radius = state.radius;
    int flags = state.flags;
    dissolve = sizedissolve(state);
    if(dissolve >= 1) return MDL_CULL_SIZE;
    if(flags&MDL_CULL_VFC && isfoggedsphere(radius, center)) return MDL_CULL_VFC;
    if(flags&MDL_CULL_OCCLUDED && modeloccluded(center, radius)) return MDL_CULL_OCCLUDED;
    else if(flags&MDL_CULL_QUERY && d->query && d->query->owner==d && checkquery(d->query)) return MDL_CULL_QUERY;
    return 0;
}

static inline int shadowmaskmodel(const vec &center, float radius)
{
    switch(shadowmapping)
    {
        case SM_REFLECT:
            return calcspherersmsplits(center, radius);
        case SM_CUBEMAP:

        {
            vec scenter = vec(center).sub(shadoworigin);
            float sradius = radius + shadowradius;
            if(scenter.squaredlen() >= sradius*sradius) return 0;
            return calcspheresidemask(scenter, radius, shadowbias);
        }
        case SM_CASCADE:
            return calcspherecsmsplits(center, radius);
        case SM_SPOT:
        {
            vec scenter = vec(center).sub(shadoworigin);
            float sradius = radius + shadowradius;
            return scenter.squaredlen() < sradius*sradius && sphereinsidespot(shadowdir, shadowspot, scenter, radius) ? 1 : 0;
        }
    }
    return 0;
}

model *loadbestlod(model *m, const vec &center, float sqradius, float scale, int shadowmask = 0, uchar *held = NULL);

FVAR(IDF_PERSIST, smcullsize, 0, 1, 16); // how many texels wide a model has to be in a shadow to cast one, 0 for any size

// whether a model is too small in the finest side of the shadow being drawn to show in it
bool shadowculled(const vec &center, float radius, int shadowmask)
{
    if(smcullsize <= 0) return false;
    float texels = shadowtexelscale(center, shadowmask);
    return texels > 0 && 2*radius*texels < smcullsize;
}

// models are batched once with their LOD on screen, so each shadow pass picks theirs from their width in its texels
static model *shadowbatchedlod(model *m, const batchedmodel &b)
{
    if(b.state.flags&MDL_NOLOD) return NULL;
    model *lm = loadbestlod(m->parentlod ? m->parentlod : m, b.state.center, b.state.radius*b.state.radius, b.state.lodscale, b.visible, b.state.heldlod);
    if(lm == m || (b.d && lm->animkey() != m->animkey())) return NULL; // one with its own skeleton would restart the dynent's animation blending every frame
    return lm;
}

void shadowmaskbatchedmodels(bool dynshadow, bool noavatar)
{
    shadowlistgen++;
    loopv(batches)
    {
        modelbatch &mb = batches[i];
        if(mb.flags&MDL_MAPMODEL) continue;
        for(int j = mb.batched; j >= 0;)
        {
            batchedmodel &b = batchedmodels[j];
            j = b.next;
            if(b.state.flags&(MDL_MAPMODEL|MDL_NOSHADOW)) continue;
            bool isavatar = (b.state.flags&MDL_AVATAR) != 0;
            b.visible = dynshadow && (!noavatar || !isavatar) && (b.state.color.a >= 1 || isavatar) && b.state.vanish <= 0.5f ? shadowmaskmodel(b.state.center, b.state.radius) : 0;
            if(b.visible && shadowculled(b.state.center, b.state.radius, b.visible)) b.visible = 0;
            b.shadowm = b.visible ? shadowbatchedlod(mb.m, b) : NULL;
        }
    }
}

VAR(IDF_PERSIST, smstaticdist, 0, 256, VAR_MAX); // how far from the camera models that stay in place can have their spinning left still in lights' cached shadows

static inline bool isbatchedstaticshadow(const batchedmodel &b)
{
    if(b.d && b.d->ragdoll && (b.d->ragdoll->rigid || b.state.anim&ANIM_RAGDOLL)) return b.state.vanish <= 0 && !ragdollmoving(b.d); // a settled one is still from any distance
    return b.state.flags&MDL_STATICSHADOW && camera1->o.dist(b.state.o) >= smstaticdist;
}

#define SHADOWMODEL_ANIMATED (1<<4) // what a model's shadowinfo holds beside its SHADOWMME_NOSHADOW and SHADOWMME_NOINSTANCE
#define SHADOWMODEL_NOTWINDONLY (1<<5)

// what of a model the gathering asks for every map model it's on, which walks its parts, meshes and skins, so it's worked out once
static inline int shadowmodelinfo(model *m)
{
    if(m->shadowinfo >= 0) return m->shadowinfo;
    m->shadowinfo = 0;
    if(!m->shadow || m->alphablended()) m->shadowinfo |= SHADOWMME_NOSHADOW;
    if(!m->instanceable()) m->shadowinfo |= SHADOWMME_NOINSTANCE;
    if(m->animated()) m->shadowinfo |= SHADOWMODEL_ANIMATED;
    if(!m->windonly()) m->shadowinfo |= SHADOWMODEL_NOTWINDONLY;
    return m->shadowinfo;
}

void addshadowmapmodel(model *m, int ent, int visible, const vec &o, float radius, int bits)
{
    shadowlistgen++;
    int info = shadowmodelinfo(m);
    shadowmapmodelentry &e = shadowmapmodelentries.add();
    e.m = m;
    e.ent = ent;
    e.visible = visible;
    e.flags = info&(SHADOWMME_NOSHADOW|SHADOWMME_NOINSTANCE);
    if(bits&SHADOWMM_NOINSTANCE) e.flags |= SHADOWMME_NOINSTANCE;
    if(bits&SHADOWMM_MIRRORED) e.flags |= SHADOWMME_MIRRORED;
    if(!(info&SHADOWMODEL_ANIMATED) && !(bits&SHADOWMM_FORCEDYNAMIC)) return;
    e.flags |= SHADOWMME_DYNAMIC;
    // whether it's moving now, where the wind leaves one out of its range exactly at rest, so lights can keep the shadows they've cached of it
    float dist = camera1->o.dist(o);
    if(bits&SHADOWMM_STATICSHADOW && dist >= smstaticdist) return;
    if(bits&SHADOWMM_FORCEDYNAMIC || info&SHADOWMODEL_NOTWINDONLY || (windmodels && bits&SHADOWMM_WINDY && dist < getwindanimdist() + windanimfalloff + radius))
        e.flags |= SHADOWMME_MOVING;
}

// what decides which sides of a light's shadow it can keep cached, in one walk of the models batched for it: the sides moving models are in, returned,
// and a hash of the still models in each side in sides, for it to redo a cached side when they change, like a pickup being taken, a body being removed,
// or a map model coming within the distance from the camera it casts a shadow to, or changing the LOD it casts it with
int batchedshadowmodels(uint *sides)
{
    int moving = 0;
    loopi(6) sides[i] = 0;
    loopv(batchedmodels)
    {
        batchedmodel &b = batchedmodels[i];
        if(b.state.flags&MDL_MAPMODEL) continue;
        if(!isbatchedstaticshadow(b)) { moving |= b.visible; continue; }
        if(!b.visible) continue;
        uint hash = hthash(b.d && b.d->ragdoll ? b.state.center : b.state.o);
        loopj(6) if(b.visible&(1<<j)) sides[j] += hash;
    }
    loopv(shadowmapmodelentries)
    {
        shadowmapmodelentry &e = shadowmapmodelentries[i];
        if(e.flags&SHADOWMME_MOVING) moving |= e.visible;
        if(!e.visible || e.flags&SHADOWMME_NOSHADOW) continue; // no shadow draws it, so it mustn't redo the sides lights have cached either
        uint hash = hthash(e.ent)^hthash(int(size_t(e.m)>>4));
        loopk(6) if(e.visible&(1<<k)) sides[k] += hash;
    }
    return moving;
}

int batcheddynamicmodelbounds(int mask, vec &bbmin, vec &bbmax)
{
    int vis = 0;
    loopv(batchedmodels)
    {
        batchedmodel &b = batchedmodels[i];
        if(b.state.flags&MDL_MAPMODEL) continue;
        if(b.visible&mask)
        {
            bbmin.min(vec(b.state.center).sub(b.state.radius));
            bbmax.max(vec(b.state.center).add(b.state.radius));
            ++vis;
        }
    }
    loopv(shadowmapmodelentries)
    {
        shadowmapmodelentry &e = shadowmapmodelentries[i];
        if(!(e.flags&SHADOWMME_DYNAMIC) || !(e.visible&mask)) continue;
        const entmodelstate &state = getshadowmapmodelstate(e.ent);
        bbmin.min(vec(state.center).sub(state.radius));
        bbmax.max(vec(state.center).add(state.radius));
        ++vis;
    }
    return vis;
}

// what each side of a light's shadow draws: the model, with its LOD for the shadow, and the sides it's in, with the instances of each model together,
// made once for all the light's sides
struct shadowentry
{
    model *m;
    int bm; // the batched model, or -1 for a map model the light lists
    int ent, sides;
    bool noinstance, mirrored;
};
static vector<shadowentry> shadowentries;

static void makeshadowentries(bool dynmodel)
{
    static vector<model *> lods;
    static vector<shadowentry> batchentries;
    static vector<int> batchlods;
    static vector<int> groupcounts;
    static int groupgen = 0;
    shadowentries.setsize(0);
    loopv(batches)
    {
        modelbatch &b = batches[i];
        if(!dynmodel && (!(b.flags&MDL_MAPMODEL) || isbatchdynamic(b))) continue;
        lods.setsize(0);
        batchentries.setsize(0);
        batchlods.setsize(0);
        bool mirrors[2] = { false, false };
        for(int j = b.batched; j >= 0;)
        {
            batchedmodel &bm = batchedmodels[j];
            int idx = j;
            j = bm.next;
            if(!bm.visible || bm.state.flags&MDL_NOSHADOW) continue;
            model *m = bm.shadowm ? bm.shadowm : b.m;
            int lod = lods.find(m);
            if(lod < 0) { lod = lods.length(); lods.add(m); }
            shadowentry &e = batchentries.add();
            e.m = m;
            e.bm = idx;
            e.ent = bm.ent;
            e.sides = bm.visible;
            e.noinstance = false;
            e.mirrored = mdlmirrored(bm.state.flags);
            mirrors[e.mirrored ? 1 : 0] = true;
            batchlods.add(lod);
        }
        loopvk(lods) // one run per LOD the batch's models have in the shadow, and another for its mirror images
        {
            if(!lods[k]->shadow || lods[k]->alphablended()) continue;
            loopi(2) if(mirrors[i]) loopvj(batchentries) if(batchlods[j] == k && batchentries[j].mirrored == (i != 0)) shadowentries.add(batchentries[j]);
        }
    }

    // the map models the light lists, put together by model with its mirror images after the rest: count each model's of both kinds, then place them after the counts before them
    groupgen++;
    groupcounts.setsize(0);
    int skip = SHADOWMME_NOSHADOW|(dynmodel ? 0 : SHADOWMME_DYNAMIC);
    loopv(shadowmapmodelentries)
    {
        shadowmapmodelentry &e = shadowmapmodelentries[i];
        if(e.flags&skip) continue;
        if(e.m->shadowgroupgen != groupgen)
        {
            e.m->shadowgroupgen = groupgen;
            e.m->shadowgroup = groupcounts.length();
            loopk(2) groupcounts.add(0);
        }
        groupcounts[e.m->shadowgroup + (e.flags&SHADOWMME_MIRRORED ? 1 : 0)]++;
    }
    int next = shadowentries.length();
    loopv(groupcounts)
    {
        int count = groupcounts[i];
        groupcounts[i] = next;
        next += count;
    }
    shadowentries.pad(next - shadowentries.length());
    shadowentry *placed = shadowentries.getbuf();
    loopv(shadowmapmodelentries)
    {
        shadowmapmodelentry &e = shadowmapmodelentries[i];
        if(e.flags&skip) continue;
        bool mirrored = (e.flags&SHADOWMME_MIRRORED) != 0;
        shadowentry &p = placed[groupcounts[e.m->shadowgroup + (mirrored ? 1 : 0)]++];
        p.m = e.m;
        p.bm = -1;
        p.ent = e.ent;
        p.sides = e.visible;
        p.noinstance = (e.flags&SHADOWMME_NOINSTANCE) != 0;
        p.mirrored = mirrored;
    }
}

extern int smcullside;

// with sides, draws the models into all those sides of a point light's shadow, or splits of the sun's, at once, uploading what they need of the stream once,
// as each upload makes the GPU wait for the draws reading it; a point light's take a draw for the sides that cull front faces and one for those that cull back faces
void rendershadowmodelbatches(bool dynmodel, int sides)
{
    static int lastgen = -1;
    static bool lastdynmodel = false;
    if(lastgen != shadowlistgen || lastdynmodel != dynmodel)
    {
        makeshadowentries(dynmodel);
        lastgen = shadowlistgen;
        lastdynmodel = dynmodel;
    }
    mdlinstancer.shadow = true;
    // the sides that keep and flip the culling of +X, as a point light's sides' views don't all have the same handedness, while the splits' all do
    bool cube = sides && shadowmapping == SM_CUBEMAP;
    int groups[2] = { cube ? sides&SHADOWSIDEGROUP(0) : (sides ? sides : 1<<shadowside), cube ? sides&SHADOWSIDEGROUP(1) : 0 };
    loopk(2) if(groups[k])
    {
        GLenum cull = cube ? (k ^ smcullside ? GL_FRONT : GL_BACK) : 0;
        loopv(shadowentries)
        {
            shadowentry &e = shadowentries[i];
            int drawn = e.sides&groups[k];
            if(!drawn) continue;
            if(e.bm >= 0) mdlinstancer.add(e.m, batchedmodels[e.bm], -1, sides ? drawn : 0, cull);
            else mdlinstancer.addmapmodel(e.m, e.ent, e.noinstance, e.mirrored, sides ? drawn : 0, cull);
        }
    }
    mdlinstancer.flush();
    mdlinstancer.shadow = false;
}

// models drawn straight away instead of batched, like the first person avatar, with the projection they used
struct auraimmediate
{
    model *m;
    modelstate state;
    dynent *d;
    int attached;
    matrix4 proj;
};
static vector<auraimmediate> auraimmediates;
static vector<modelattach> auraattached;

void clearauramodels()
{
    auraimmediates.setsize(0);
    auraattached.setsize(0);
}

static void addauraimmediate(model *m, const modelstate &state, dynent *d)
{
    auraimmediate &a = auraimmediates.add();
    a.m = m;
    a.state = state;
    a.d = d;
    a.proj = projmatrix;
    a.attached = state.attached ? auraattached.length() : -1;
    if(state.attached) for(int i = 0;; i++) { auraattached.add(state.attached[i]); if(!state.attached[i].tag) break; }
}

// the mask shader takes the aura colour from the third material and the on-top flag from the alpha
static void setauramask(modelstate &state, bool ontop)
{
    bvec colour = bvec::fromcolor(vec(state.aura.r, state.aura.g, state.aura.b).mul(state.aura.a).clamp(0.f, 1.f));
    loopk(MAXMDLMATERIALS) state.material[k] = colour;
    state.matbright = vec4(1, 1, 1, 1);
    state.color = vec4(1, 1, 1, ontop ? 1 : 0);
    state.streak = vec4(0, 0, 0, 0);
}

void renderauramaskbatches()
{
    loopv(batches)
    {
        modelbatch &b = batches[i];
        if(b.flags&MDL_MAPMODEL) continue;
        bool rendered = false;
        for(int j = b.batched; j >= 0;)
        {
            batchedmodel &bm = batchedmodels[j];
            j = bm.next;
            if(bm.state.aura.a <= 0 || bm.state.flags&MDL_ONLYSHADOW) continue;
            // queries may not be ready yet, and an aura on top shows through what occludes its model
            bool ontop = (bm.state.flags&MDL_AURA_TOP) != 0;
            if(culledwithout(bm.culled, MDL_CULL_QUERY|(ontop ? MDL_CULL_OCCLUDED : 0))) continue;
            batchedmodel mask = bm;
            setauramask(mask.state, ontop);
            if(!rendered) { b.m->startrender(); rendered = true; }
            renderbatchedmodel(b.m, mask);
        }
        if(rendered) b.m->endrender();
    }

    if(auraimmediates.empty()) return;

    loopv(auraimmediates)
    {
        auraimmediate &a = auraimmediates[i];
        modelstate mask = a.state;
        if(a.attached >= 0) mask.attached = &auraattached[a.attached];
        setauramask(mask, (mask.flags&MDL_AURA_TOP) != 0);
        projmatrix = a.proj;
        setcamprojmatrix(false);
        a.m->startrender();
        a.m->render(mask.anim|ANIM_NOSKIN, &mask, a.d);
        a.m->endrender();
    }
}

// finds how many pixels the skins of a model on screen need
static inline void measuredrawn(model *m, const modelstate &state, const modelattach *attached)
{
    if(!measureneeds || (drawtex && drawtex != DRAWTEX_MODELPREVIEW)) return;
    float pixels = screenscale()*state.size/max(camera1->o.dist(state.center) - state.radius, 1.f);
    m->measureskins(pixels, state.mixer);
    if(attached) for(int i = 0; attached[i].tag; i++) if(attached[i].m) attached[i].m->measureskins(pixels*max(attached[i].sizescale, 0.f), state.mixer);
}

// asks for the skins of a model on screen, those that take up more of it first
static inline void requestdrawn(model *m, const modelstate &state, const modelattach *attached, int priority)
{
    if(drawtex == DRAWTEX_ENVMAP || drawtex == DRAWTEX_MINIMAP) return;
    bool ready = m->skinned == assetworld && (!state.mixer || (!state.mixer->freed && !state.mixer->loading));
    if(attached) for(int i = 0; ready && attached[i].tag; i++) if(attached[i].m && attached[i].m->skinned != assetworld) ready = false;
    if(ready) return;
    float size = viewh*state.radius/(tanf(fovy/2*RAD)*max(camera1->o.dist(state.center), 1.f));
    priority += clamp(int(log2f(max(size, 1.f))), 0, REQUEST_BODY - REQUEST_SEEN - 1);
    m->requestskins(priority);
    if(state.mixer) requesttexture(state.mixer, priority);
    if(attached) for(int i = 0; attached[i].tag; i++) if(attached[i].m) attached[i].m->requestskins(priority);
}

void rendermapmodelbatches()
{
    enableaamask();
    loopv(batches)
    {
        modelbatch &b = batches[i];
        if(!(b.flags&MDL_MAPMODEL)) continue;
        int aamask = isbatchdynamic(b) ? 1 : 0;
        for(int j = b.batched; j >= 0;)
        {
            batchedmodel &bm = batchedmodels[j];
            if(!(bm.state.flags&MDL_ONLYSHADOW))
            {
                if(b.m->skinned != assetworld) requestdrawn(b.m, bm.state, NULL, REQUEST_SEEN);
                measuredrawn(b.m, bm.state, NULL);
                mdlinstancer.add(b.m, bm, aamask);
            }
            j = bm.next;
        }
    }
    mdlinstancer.flush();
    disableaamask();
}

float transmdlsx1 = -1, transmdlsy1 = -1, transmdlsx2 = 1, transmdlsy2 = 1;
uint transmdltiles[LIGHTTILE_MAXH];

void rendermodelbatches()
{
    transmdlsx1 = transmdlsy1 = 1;
    transmdlsx2 = transmdlsy2 = -1;
    memset(transmdltiles, 0, sizeof(transmdltiles));

    enableaamask();
    loopv(batches)
    {
        modelbatch &b = batches[i];
        if(b.flags&MDL_MAPMODEL) continue;
        bool rendered = false;
        for(int j = b.batched; j >= 0;)
        {
            batchedmodel &bm = batchedmodels[j];
            j = bm.next;
            bm.culled = cullmodel(b.m, bm.state, bm.state.dissolve, bm.d);
            if(bm.culled || bm.state.flags&MDL_ONLYSHADOW) continue;
            requestdrawn(b.m, bm.state, bm.attached >= 0 ? &modelattached[bm.attached] : NULL, REQUEST_BODY);
            measuredrawn(b.m, bm.state, bm.attached >= 0 ? &modelattached[bm.attached] : NULL);
            if(bm.state.color.a < 1 || bm.state.flags&MDL_FORCETRANSPARENT)
            {
                float sx1, sy1, sx2, sy2;
                ivec bbmin(vec(bm.state.center).sub(bm.state.radius)), bbmax(vec(bm.state.center).add(bm.state.radius+1));
                if(calcbbscissor(bbmin, bbmax, sx1, sy1, sx2, sy2))
                {
                    transmdlsx1 = min(transmdlsx1, sx1);
                    transmdlsy1 = min(transmdlsy1, sy1);
                    transmdlsx2 = max(transmdlsx2, sx2);
                    transmdlsy2 = max(transmdlsy2, sy2);
                    masktiles(transmdltiles, sx1, sy1, sx2, sy2);
                }
                continue;
            }
            rendered = true;
            if(bm.state.flags&MDL_CULL_QUERY)
            {
                bm.d->query = newquery(bm.d);
                if(bm.d->query)
                {
                    mdlinstancer.begin(b.m);
                    setaamask(true);
                    startquery(bm.d->query);
                    renderbatchedmodel(b.m, bm);
                    endquery(bm.d->query);
                    continue;
                }
            }
            mdlinstancer.add(b.m, bm, 1);
        }
        if(b.flags&MDL_CULL_QUERY)
        {
            bool queried = false;
            for(int j = b.batched; j >= 0;)
            {
                batchedmodel &bm = batchedmodels[j];
                j = bm.next;
                if(bm.culled&(MDL_CULL_OCCLUDED|MDL_CULL_QUERY) && bm.state.flags&MDL_CULL_QUERY)
                {
                    if(!queried)
                    {
                        mdlinstancer.end(); // the queries draw boxes, not models
                        if(rendered) setaamask(false);
                        enablecullmodelquery();
                        queried = true;
                    }
                    rendercullmodelquery(b.m, bm.d, bm.state.center, bm.state.radius);
                }
            }
            if(queried) disablecullmodelquery();
        }
    }
    mdlinstancer.flush();
    disableaamask();
}

bool transdepthmodels = false;

// the depth of the models rendertransparentmodelbatches draws, for the transparent depth, whose blending keeps the nearest
void rendertransdepthmodelbatches()
{
    transdepthmodels = true;
    loopv(batches)
    {
        modelbatch &b = batches[i];
        if(b.flags&MDL_MAPMODEL) continue;
        bool rendered = false;
        for(int j = b.batched; j >= 0;)
        {
            batchedmodel &bm = batchedmodels[j];
            j = bm.next;
            if(!(bm.state.color.a < 1 || bm.state.flags&MDL_FORCETRANSPARENT) || bm.state.flags&MDL_ONLYSHADOW) continue;
            if(culledwithout(bm.culled, MDL_CULL_QUERY)) continue; // queries are left to the transparent pass
            if(!rendered) { b.m->startrender(); rendered = true; }
            renderbatchedmodel(b.m, bm);
        }
        if(rendered) b.m->endrender();
    }
    transdepthmodels = false;
}

void rendertransparentmodelbatches(int stencil)
{
    enableaamask(stencil);
    loopv(batches)
    {
        modelbatch &b = batches[i];
        if(b.flags&MDL_MAPMODEL) continue;
        bool rendered = false;
        for(int j = b.batched; j >= 0;)
        {
            batchedmodel &bm = batchedmodels[j];
            j = bm.next;
            if(bm.culled || !(bm.state.color.a < 1 || bm.state.flags&MDL_FORCETRANSPARENT) || bm.state.flags&MDL_ONLYSHADOW) continue;
            if(!rendered)
            {
                b.m->startrender();
                rendered = true;
                setaamask(true);
            }
            if(bm.state.flags&MDL_CULL_QUERY)
            {
                bm.d->query = newquery(bm.d);
                if(bm.d->query)
                {
                    startquery(bm.d->query);
                    renderbatchedmodel(b.m, bm);
                    endquery(bm.d->query);
                    continue;
                }
            }
            renderbatchedmodel(b.m, bm);
        }
        if(rendered) b.m->endrender();
    }
    disableaamask();
}

static occludequery *modelquery = NULL;
static int modelquerybatches = -1, modelquerymodels = -1, modelqueryattached = -1;

void startmodelquery(occludequery *query)
{
    modelquery = query;
    modelquerybatches = batches.length();
    modelquerymodels = batchedmodels.length();
    modelqueryattached = modelattached.length();
}

void endmodelquery()
{
    if(batchedmodels.length() == modelquerymodels)
    {
        modelquery->fragments = 0;
        modelquery = NULL;
        return;
    }
    enableaamask();
    startquery(modelquery);
    loopv(batches)
    {
        modelbatch &b = batches[i];
        int j = b.batched;
        if(j < modelquerymodels) continue;
        b.m->startrender();
        setaamask(!(b.flags&MDL_MAPMODEL) || isbatchdynamic(b));
        do
        {
            batchedmodel &bm = batchedmodels[j];
            renderbatchedmodel(b.m, bm);
            j = bm.next;
        }
        while(j >= modelquerymodels);
        b.batched = j;
        b.m->endrender();
    }
    endquery(modelquery);
    modelquery = NULL;
    batches.setsize(modelquerybatches);
    batchedmodels.setsize(modelquerymodels);
    shadowlistgen++;
    modelattached.setsize(modelqueryattached);
    disableaamask();
}

void clearbatchedmapmodels()
{
    shadowlistgen++;
    shadowmapmodelentries.setsize(0);
    loopv(batches)
    {
        modelbatch &b = batches[i];
        if(b.flags&MDL_MAPMODEL)
        {
            batchedmodels.setsize(b.batched);
            batches.setsize(i);
            break;
        }
    }
}

VARF(IDF_PERSIST, lodmodels, 0, 1, 1, changedshadowmeshes());
VARF(IDF_PERSIST, lodmodelshadow, 0, 1, 2, changedshadowmeshes()); // how many LODs simpler models are in shadows than their size in its texels or on screen gives
FVAR(IDF_PERSIST, lodmodelscale, 0.01f, 1, 100); // how large models count as on screen when choosing their LOD, higher keeps detail further away
FVARF(IDF_PERSIST, lodmodelerror, 0.1f, 1, 10, { enumerate(models, model *, m, m->sizelods()); changedshadowmeshes(); }); // how many pixels the shape of a model can be out by on screen for a simpler LOD to be used
FVAR(IDF_PERSIST, lodmodelmargin, 0, 0.15f, 0.9f); // how much smaller than the size a model switches to a simpler LOD at it has to get first, so it doesn't flicker between the two

static inline float lodsqpixelscale() { return lodmodelscale*lodmodelscale*viewsqpixelscale(); }

// in a shadow pass, shadowmask has the sides the model is in, and a shadow shows no more than the texels of the finest one or the pixels it lands on
// held remembers the LOD it was last drawn with in the main view, which shadows go by but don't change, and other views ignore
model *loadbestlod(model *m, const vec &center, float sqradius, float scale, int shadowmask, uchar *held)
{
    if(!lodmodels || !m || !m->haslod() || drawtex == DRAWTEX_ENVMAP) return m; // environment maps are small and kept, so their pixels don't say what's seen

    float sqdist = camera1->o.squaredist(center);
    if(sqdist <= 0) return m;

    float sqpixels = 4*sqradius*scale*scale*lodsqpixelscale()/sqdist, // the model's squared width on screen
          texels = shadowmapping ? shadowtexelscale(center, shadowmask) : 0;
    if(texels > 0) sqpixels = min(sqpixels, 4*sqradius*scale*scale*texels*texels); // and in shadow texels

    uchar cur = held && !drawtex ? *held : 0;
    model *lm = m->bestlod(sqpixels, shadowmapping ? lodmodelshadow : 0, &cur, (1-lodmodelmargin)*(1-lodmodelmargin));
    if(held && !drawtex && !shadowmapping) *held = cur;
    return lm ? lm : m;
}

VAR(0, showmapmodels, 0, 1, 1);

// the map model's model and the centre and radius of its bounds, which don't depend on the light a shadow pass draws for
model *prepmapmodel(int idx, entmodelstate &state)
{
    if(!mapmodels.inrange(idx) || (editmode && !showmapmodels)) return NULL;

    mapmodelinfo &mmi = mapmodels[idx];
    model *m = mmi.m ? mmi.m : loadmodel(mmi.name);
    if(!m) return NULL;

    vec bbradius;
    m->boundbox(state.center, bbradius);
    state.flipz = state.center.z; // a detail level's or a separate collision model's own middle can differ
    if(int pose = m->pose(int(state.pitch), state.flags))
    {
        m->boundbox(state.center, bbradius, pose);
        if(state.flags&MDL_FLIPV) state.center.z = 2*state.flipz - state.center.z; // it turns over about its middle when it isn't pitched
    }
    state.radius = bbradius.magnitude();
    state.center.mul(state.size);
    if(state.flags&MDL_FLIPH) state.center.x = -state.center.x;
    if(state.roll) state.center.rotate_around_y(-state.roll*RAD);
    if(state.pitch && m->pitches()) state.center.rotate_around_x(state.pitch*RAD);
    state.center.rotate_around_z(state.yaw*RAD);
    state.center.add(state.o);
    state.radius *= state.size;
    return m;
}

// what remembers the LOD a map model entity was last drawn with
static inline uchar *mapmodelheldlod(int ent)
{
    static vector<uchar> held;
    if(ent < 0) return NULL;
    while(held.length() <= ent) held.add(0);
    return &held[ent];
}

// the LOD a map model casts the shadow being drawn with, and the sides of it, or NULL where it casts none
model *shadowmapmodellod(model *m, const vec &center, float radius, float lodscale, bool nolod, int &visible, int ent)
{
    visible = shadowmaskmodel(center, radius);
    if(!visible || shadowculled(center, radius, visible)) return NULL;
    if(!nolod) m = loadbestlod(m, center, radius*radius, lodscale, visible, mapmodelheldlod(ent));
    return m->shadow ? m : NULL;
}

void addmapmodelbatch(model *m, const entmodelstate &state, int visible, bool tpass, int ent)
{
    batchedmodel &b = batchedmodels.add();
    (entmodelstate &)b.state = state;
    b.state.flags |= tpass ? MDL_FORCETRANSPARENT : MDL_MAPMODEL;
    if(!m->shadow || m->alphablended()) b.state.flags |= MDL_NOSHADOW; // no light's shadow draws it, so it must not redo the sides they've cached either
    b.visible = visible;
    b.culled = 0;
    b.d = NULL;
    b.attached = -1;
    b.ent = ent;
    b.shadowm = NULL;
    addbatchedmodel(m, b, batchedmodels.length()-1);
}

void batchmapmodel(model *m, const entmodelstate &state, bool tpass, int ent)
{
    int visible = 0;
    float dissolve = 0;
    if(shadowmapping)
    {
        m = shadowmapmodellod(m, state.center, state.radius, state.lodscale, (state.flags&MDL_NOLOD) != 0, visible, ent);
        if(!m) return;
    }
    else
    {
        if(cullmodel(m, state, dissolve)) return;
        if(!(state.flags&MDL_NOLOD)) m = loadbestlod(m, state.center, state.radius*state.radius, state.lodscale, 0, mapmodelheldlod(ent));
    }
    addmapmodelbatch(m, state, visible, tpass, ent);
    batchedmodels.last().state.dissolve = dissolve;
}

void rendermapmodel(int idx, entmodelstate &state, bool tpass, int ent)
{
    model *m = prepmapmodel(idx, state);
    if(m) batchmapmodel(m, state, tpass, ent);
}

// the LOD to draw a model with, or to only animate, which goes by the one it was last drawn with so its tags are where they'll be seen
static model *drawnlod(model *m, const vec &center, float sqradius, const modelstate &state, uchar *held)
{
    if(!(state.flags&MDL_NORENDER) || !held || !*held || !lodmodels) return loadbestlod(m, center, sqradius, state.lodscale, 0, state.flags&MDL_NORENDER ? NULL : held);
    model *lm = m->getheldlod(*held);
    return lm ? lm : m;
}

// where a model on its own has to be, and which way it has to face, to take the place of the worn one on a tag, or to be on it itself without one
bool loosepose(const char *loose, const char *worn, const matrix4x3 &tag, float size, bool mirror, bool noflip, vec &o, float &yaw, float &pitch, float &roll)
{
    matrix4x3 m = tag;
    if(worn && *worn)
    {
        model *w = loadmodel(worn), *l = loose && *loose ? loadmodel(loose) : NULL;
        if(!w || !l) return false;

        // turned as what's on a tag is, which isn't in the same order as what's on its own
        if(w->offsetyaw) m.rotate_around_z(w->offsetyaw*RAD);
        if(w->offsetroll) m.rotate_around_x(-w->offsetroll*RAD);
        if(w->offsetpitch) m.rotate_around_y(w->offsetpitch*RAD);
        if(mirror && noflip) m.scale(-1, 1, 1);
        m.translate(w->translate, w->scale*size);

        matrix4x3 own;
        own.identity();
        if(l->offsetyaw) own.rotate_around_z(l->offsetyaw*RAD);
        if(l->offsetpitch) own.rotate_around_x(l->offsetpitch*RAD);
        if(l->offsetroll) own.rotate_around_y(-l->offsetroll*RAD);
        own.translate(l->translate, l->scale*size);
        own.invert();
        m.mul(own);
    }
    if(mirror && !noflip) m.scale(-1, 1, 1); // it's mirrored again when it's drawn

    o = m.d;
    yaw = atan2f(-m.b.x, m.b.y)/RAD;
    pitch = asinf(clamp(m.b.z, -1.f, 1.f))/RAD;
    roll = atan2f(m.a.z, m.c.z)/RAD;
    return true;
}

void rendermodel(const char *mdl, modelstate &state, dynent *d)
{
    model *m = loadmodel(mdl);
    if(!m) return;

    if(drawtex == DRAWTEX_MODELPREVIEW)
    {
        state.flags |= MDL_NOLOD;
        state.flags &= ~(MDL_CULL_VFC | MDL_CULL_OCCLUDED | MDL_CULL_QUERY);
    }

    vec bbradius;
    m->boundbox(state.center, bbradius);
    state.radius = bbradius.magnitude();

    if(d)
    {
        if(d->ragdoll)
        {
            if(rigidshape *rigid = d->ragdoll->rigid)
            {
                state.o = rigid->o;
                state.yaw = rigid->yaw;
                state.pitch = rigid->pitch;
                state.roll = rigid->roll;
                state.center = d->ragdoll->center;
                state.radius = max(state.radius, d->ragdoll->radius);
                goto hasboundbox;
            }
            if(state.anim&ANIM_RAGDOLL && d->ragdoll->millis >= state.basetime)
            {
                state.radius = max(state.radius, d->ragdoll->radius);
                state.center = d->ragdoll->center;
                goto hasboundbox;
            }
            DELETEP(d->ragdoll);
        }
        if(state.anim&ANIM_RAGDOLL) state.flags &= ~(MDL_CULL_VFC | MDL_CULL_OCCLUDED | MDL_CULL_QUERY);
    }

    state.flipz = state.center.z; // a detail level's or a separate collision model's own middle can differ
    state.center.mul(state.size);
    if(state.flags&MDL_FLIPH) state.center.x = -state.center.x;
    if(state.roll) state.center.rotate_around_y(-state.roll*RAD);
    if(state.pitch && (state.flags&MDL_PITCH || m->pitches())) state.center.rotate_around_x(state.pitch*RAD);
    state.center.rotate_around_z(state.yaw*RAD);
    state.center.add(state.o);
hasboundbox:
    state.radius *= state.size;

    if(drawtex == DRAWTEX_NONE && state.aura.a > 0 && !(state.flags&(MDL_NORENDER|MDL_ONLYSHADOW)))
        aurasurf.add(state.center, state.radius);

    if(state.flags&MDL_ONLYSHADOW) state.heldlod = NULL; // isn't what's seen, which another draw of the same dynent can be
    else if(!state.heldlod && d) state.heldlod = &d->heldlod;
    if(!(state.flags&MDL_NOLOD)) m = drawnlod(m, state.center, state.radius*state.radius, state, state.heldlod);

    if(state.flags&MDL_NORENDER) state.anim |= ANIM_NORENDER;

    if(state.attached) for(int i = 0; state.attached[i].tag; i++) if(state.attached[i].name)
    {
        model *am = state.attached[i].m = loadmodel(state.attached[i].name);
        if(am && am->haslod() && !(state.flags&MDL_NOLOD))
        {
            vec acenter, aradius;
            am->boundbox(acenter, aradius);
            float asize = state.size*max(state.attached[i].sizescale, 0.f);
            state.attached[i].m = drawnlod(am, state.attached[i].center ? *state.attached[i].center : state.center, aradius.squaredlen()*asize*asize, state, state.flags&MDL_ONLYSHADOW ? NULL : state.attached[i].heldlod);
        }
    }

    if(state.flags&MDL_CULL_QUERY)
    {
        if(!oqfrags || !oqdynent || !d) state.flags &= ~MDL_CULL_QUERY;
    }

    if(state.flags&MDL_NOBATCH)
    {
        if(state.flags&MDL_NORENDER)
        {   // only update animation state and tags, nothing is drawn
            m->startrender();
            m->render(state.anim, &state, d);
            m->endrender();
            return;
        }
        int culled = cullmodel(m, state, state.dissolve, d);
        if(culled)
        {
            if(culled&(MDL_CULL_OCCLUDED|MDL_CULL_QUERY) && state.flags&MDL_CULL_QUERY)
            {
                enablecullmodelquery();
                rendercullmodelquery(m, d, state.center, state.radius);
                disablecullmodelquery();
            }
            return;
        }
        requestdrawn(m, state, state.attached, REQUEST_BODY);
        measuredrawn(m, state, state.attached);
        enableaamask();
        if(state.flags&MDL_CULL_QUERY)
        {
            d->query = newquery(d);
            if(d->query) startquery(d->query);
        }
        if(drawtex == DRAWTEX_NONE && state.aura.a > 0) addauraimmediate(m, state, d);
        m->startrender();
        setaamask(true);
        if(state.flags&MDL_FULLBRIGHT) state.anim |= ANIM_FULLBRIGHT;
        m->render(state.anim, &state, d);
        m->endrender();
        if(state.flags&MDL_CULL_QUERY && d->query) endquery(d->query);
        disableaamask();
        return;
    }

    batchedmodel &b = batchedmodels.add();
    b.state = state;
    if(!(m->parentlod ? m->parentlod : m)->shadow || m->alphablended()) b.state.flags |= MDL_NOSHADOW; // shadows pick their own LOD, which may cast one
    b.visible = 0;
    b.culled = 0;
    b.shadowm = NULL;
    b.d = d;
    b.ent = -1;
    b.attached = state.attached ? modelattached.length() : -1;
    if(state.attached) for(int i = 0;; i++) { modelattached.add(state.attached[i]); if(!state.attached[i].tag) break; }
    addbatchedmodel(m, b, batchedmodels.length()-1);
}

int intersectmodel(const char *mdl, modelstate &state, const vec &o, const vec &ray, float &dist, int mode, dynent *d)
{
    model *m = loadmodel(mdl);
    if(!m) return -1;
    if(d && d->ragdoll && (!(state.anim&ANIM_RAGDOLL) || d->ragdoll->millis < state.basetime)) DELETEP(d->ragdoll);
    if(state.attached) for(int i = 0; state.attached[i].tag; i++)
    {
        if(state.attached[i].name) state.attached[i].m = loadmodel(state.attached[i].name);
    }
    return m->intersect(state.anim, &state, d, o, ray, dist, mode);
}

void abovemodel(vec &o, const char *mdl)
{
    model *m = loadmodel(mdl);
    if(!m) return;
    o.z += m->above();
}

ICOMMAND(0, findanims, "s", (char *name),
{
    vector<int> anims;
    game::findanims(name, anims);
    vector<char> buf;
    string num;
    loopv(anims)
    {
        formatstring(num, "%d", anims[i]);
        if(i > 0) buf.add(' ');
        buf.put(num, strlen(num));
    }
    buf.add('\0');
    result(buf.getbuf());
});

void loadskin(const char *dir, const char *altdir, Texture *&skin, Texture *&masks) // model skin sharing
{
    string dirs[3];
    formatstring(dirs[0], "%s/", dir);
    formatstring(dirs[1], "%s/", altdir);
    formatstring(dirs[2], "textures/");
    masks = notexture;

    #define tryload(tex, prefix, cmd, path, kind) loopi(4) { if((tex = textureload(makerelpath(i < 3 ? dirs[i] : "", path, prefix, cmd), 0, true, false, false, kind)) != notexture) break; }
    tryload(skin, NULL, NULL, "skin", TEXKIND_COLOUR);
    tryload(masks, NULL, NULL, "masks", TEXKIND_DATA);
}

void setbbfrommodel(dynent *d, const char *mdl, float size)
{
    model *m = loadmodel(mdl);
    if(!m) return;
    vec center, radius;
    m->collisionbox(center, radius);
    center.mul(size);
    radius.mul(size);
    if(m->collide != COLLIDE_ELLIPSE) d->collidetype = COLLIDE_OBB;
    d->xradius  = radius.x + fabs(center.x);
    d->yradius  = radius.y + fabs(center.y);
    d->radius   = d->collidetype==COLLIDE_OBB ? sqrtf(d->xradius*d->xradius + d->yradius*d->yradius) : max(d->xradius, d->yradius);
    d->height   = d->zradius = (center.z-radius.z) + radius.z*2*m->height;
    d->aboveeye = radius.z*2*(1.0f-m->height);
    if (d->aboveeye + d->height <= 0.5f)
    {
        float zrad = (0.5f - (d->aboveeye + d->height)) / 2;
        d->aboveeye += zrad;
        d->height += zrad;
    }
}


namespace UI { extern int uihidden; }

// The model editor: a loaded model's placement and its skeleton's tags changed live, put back by clearing the model so it reloads
#define MODELEDIT_SAME 0.00005f // a value this close to the current one is the same, as the editor shows them to 0.0001

namespace modeledit
{
    enum { SCALE = 0, X, Y, Z, YAW, PITCH, ROLL, NUMFIELDS };
    static const char * const fieldnames[NUMFIELDS] = { "scale", "x", "y", "z", "yaw", "pitch", "roll" };

    // the editor's setup, kept for next time: the host model, its attachments as model and tag pairs, its animation, and where to save
    SVAR(IDF_PERSIST, modeledithost, "actors/player/male/hwep");
    SVAR(IDF_PERSIST, modeleditattached, "");
    SVAR(IDF_PERSIST, modeleditanim, "");
    SVAR(IDF_PERSIST, modeleditfile, "mdledit.cfg");

    struct savedtag
    {
        char *name;
        int bone;
        matrix4x3 matrix;

        savedtag() : name(NULL) {}
        ~savedtag() { DELETEA(name); }
    };

    struct savedskel
    {
        skelmodel::skeleton *skel;
        uint key; // of the skeleton, as another could be put where it was
        vector<savedtag> tags;
    };

    struct tagangles
    {
        uint skel; // the key of the skeleton
        char *name;
        vec rot;

        tagangles() : skel(0), name(NULL), rot(0, 0, 0) {}
        ~tagangles() { DELETEA(name); }
    };

    struct state
    {
        vector<char *> touched; // models changed, cleared when the editor lets go of them
        vector<savedskel *> skels; // tags as they were before the editor first changed a skeleton
        vector<tagangles> angles; // the angles a tag was last given, which its matrix can't give back exactly
        bool kept, release; // whether the editor's Panel was in the interface last built, and if not, to let go of its changes
        bool unsaved; // changed since the last save

        state() : kept(false), release(false), unsaved(false) {}
    } st;

    static int findfield(const char *name)
    {
        loopi(NUMFIELDS) if(!strcmp(fieldnames[i], name)) return i;
        return -1;
    }

    static bool canedit()
    {
        if(!curpeer) return true;
        conoutf(colourred, "The model editor can't change models while connected to a server");
        return false;
    }

    static model *getmodel(const char *name)
    {
        return name && *name ? loadmodel(name) : NULL;
    }

    static bool touched(const char *name)
    {
        loopv(st.touched) if(!strcmp(st.touched[i], name)) return true;
        return false;
    }

    static void touch(model *m)
    {
        if(!touched(m->name)) st.touched.add(newstring(m->name));
        st.unsaved = true;
    }

    static void getskels(model *m, vector<skelmodel::skeleton *> &skels)
    {
        if(!m || !m->skeletal()) return;
        skelmodel *sm = (skelmodel *)m;
        loopv(sm->parts)
        {
            skelmodel::skelmeshgroup *g = (skelmodel::skelmeshgroup *)sm->parts[i]->meshes;
            if(g && g->skel) skels.addunique(g->skel);
        }
    }

    // the skeleton holding a tag, and the tag's index in it
    static skelmodel::skeleton *findtag(model *m, const char *name, int &idx)
    {
        vector<skelmodel::skeleton *> skels;
        getskels(m, skels);
        loopv(skels) loopvj(skels[i]->tags) if(!strcmp(skels[i]->tags[j].name, name))
        {
            idx = j;
            return skels[i];
        }
        idx = -1;
        return NULL;
    }

    static void saveskel(skelmodel::skeleton *skel)
    {
        loopv(st.skels) if(st.skels[i]->key == skel->key) return;
        savedskel *s = st.skels.add(new savedskel);
        s->skel = skel;
        s->key = skel->key;
        loopv(skel->tags)
        {
            savedtag &t = s->tags.add();
            t.name = newstring(skel->tags[i].name);
            t.bone = skel->tags[i].bone;
            t.matrix = skel->tags[i].matrix;
        }
    }

    static void restoreskel(savedskel *s)
    {
        vector<skelmodel::tag> &tags = s->skel->tags;
        loopvrev(tags)
        {
            savedtag *t = NULL;
            loopvj(s->tags) if(!strcmp(s->tags[j].name, tags[i].name)) { t = &s->tags[j]; break; }
            if(t)
            {
                tags[i].bone = t->bone;
                tags[i].matrix = t->matrix;
                continue;
            }
            // added by the editor, so close the gap; nothing keeps a tag's index between draws
            DELETEA(tags[i].name);
            for(int j = i; j < tags.length()-1; j++)
            {
                tags[j].name = tags[j+1].name;
                tags[j].bone = tags[j+1].bone;
                tags[j].matrix = tags[j+1].matrix;
            }
            tags.last().name = NULL;
            tags.drop();
        }
    }

    // whether a skeleton saved before is still there, as it goes along with the last model that has it
    static bool liveskel(savedskel *s)
    {
        bool live = false;
        enumerate(models, model *, m,
        {
            vector<skelmodel::skeleton *> skels;
            getskels(m, skels);
            loopv(skels) if(skels[i]->key == s->key) live = true;
        });
        return live;
    }

    static void clearangles(skelmodel::skeleton *skel)
    {
        loopvrev(st.angles) if(!skel || st.angles[i].skel == skel->key) st.angles.remove(i);
    }

    // puts back a model, or every model the editor changed
    static void reset(const char *name = NULL)
    {
        loopvrev(st.touched)
        {
            if(name && strcmp(st.touched[i], name)) continue;
            model *m = models.find(st.touched[i], NULL);
            if(m)
            {
                vector<skelmodel::skeleton *> skels;
                getskels(m, skels);
                loopvj(skels) loopvkrev(st.skels) if(st.skels[k]->key == skels[j]->key)
                {
                    restoreskel(st.skels[k]);
                    clearangles(skels[j]);
                    delete st.skels.remove(k);
                }
            }
            clearmodel(st.touched[i], false);
            delete[] st.touched.remove(i);
        }
        if(!name)
        {
            loopv(st.skels) if(liveskel(st.skels[i])) restoreskel(st.skels[i]);
            st.skels.deletecontents();
            clearangles(NULL);
        }
        if(st.touched.empty()) st.unsaved = false;
    }

    static float getvalue(model *m, int field)
    {
        bool flip = ((animmodel *)m)->flipy(); // these formats' loading turned mdltrans's y around
        switch(field)
        {
            case SCALE: return m->scale*100;
            case X: return m->translate.x;
            case Y: return flip ? -m->translate.y : m->translate.y;
            case Z: return m->translate.z;
            case YAW: return m->offsetyaw;
            case PITCH: return m->offsetpitch;
            case ROLL: return m->offsetroll;
        }
        return 0;
    }

    static void setvalue(model *m, int field, float val)
    {
        bool flip = ((animmodel *)m)->flipy();
        switch(field)
        {
            case SCALE: m->scale = val > 0 ? val/100 : 1; break;
            case X: m->translate.x = val; break;
            case Y: m->translate.y = flip ? -val : val; break;
            case Z: m->translate.z = val; break;
            case YAW: m->offsetyaw = val; break;
            case PITCH: m->offsetpitch = val; break;
            case ROLL: m->offsetroll = val; break;
            default: return;
        }
        m->resetshape();
    }

    // the angles iqmtag takes, the inverse of how it builds the tag's rotation
    static vec tagrot(skelmodel::skeleton *skel, const skelmodel::tag &t)
    {
        loopv(st.angles) if(st.angles[i].skel == skel->key && !strcmp(st.angles[i].name, t.name)) return st.angles[i].rot;
        quat q(t.matrix);
        float rx = atan2f(2*(q.w*q.x + q.y*q.z), 1 - 2*(q.x*q.x + q.y*q.y)),
              ry = asinf(clamp(2*(q.w*q.y - q.z*q.x), -1.0f, 1.0f)),
              rz = atan2f(2*(q.w*q.z + q.x*q.y), 1 - 2*(q.y*q.y + q.z*q.z));
        vec rot(rx/RAD, ry/RAD, rz/RAD);
        loopk(3) rot[k] = roundf(rot[k]*1000)/1000 + 0.0f; // no float noise or negative zero in what's saved
        return rot;
    }

    static void settagrot(skelmodel::skeleton *skel, skelmodel::tag &t, const vec &rot)
    {
        tagangles *a = NULL;
        loopv(st.angles) if(st.angles[i].skel == skel->key && !strcmp(st.angles[i].name, t.name)) { a = &st.angles[i]; break; }
        if(!a)
        {
            a = &st.angles.add();
            a->skel = skel->key;
            a->name = newstring(t.name);
        }
        a->rot = rot;
        float cx = cosf(rot.x/2*RAD), sx = sinf(rot.x/2*RAD), cy = cosf(rot.y/2*RAD), sy = sinf(rot.y/2*RAD), cz = cosf(rot.z/2*RAD), sz = sinf(rot.z/2*RAD);
        t.matrix = matrix4x3(matrix3(quat(sx*cy*cz - cx*sy*sz, cx*sy*cz + sx*cy*sz, cx*cy*sz - sx*sy*cz, cx*cy*cz + sx*sy*sz)), t.matrix.d);
    }

    // the lines to paste into the model's configuration for what's on screen
    static void writemodel(model *m, vector<char> &buf)
    {
        defformatstring(line, "// %s\n", m->name);
        buf.put(line, strlen(line));
        formatstring(line, "mdlscale %s\n", floatstr(getvalue(m, SCALE)));
        buf.put(line, strlen(line));
        formatstring(line, "mdltrans %s", floatstr(getvalue(m, X)));
        concformatstring(line, " %s", floatstr(getvalue(m, Y)));
        concformatstring(line, " %s\n", floatstr(getvalue(m, Z)));
        buf.put(line, strlen(line));
        formatstring(line, "mdlyaw %s\nmdlpitch %s\nmdlroll %s\n", floatstr(getvalue(m, YAW)), floatstr(getvalue(m, PITCH)), floatstr(getvalue(m, ROLL)));
        buf.put(line, strlen(line));
        vector<skelmodel::skeleton *> skels;
        getskels(m, skels);
        loopv(skels) loopvj(skels[i]->tags)
        {
            skelmodel::tag &t = skels[i]->tags[j];
            vec rot = tagrot(skels[i], t);
            const char *bone = skels[i]->bones[t.bone].name;
            formatstring(line, "%stag %s", modelformats[m->type()], escapestring(bone ? bone : ""));
            concformatstring(line, " %s", escapestring(t.name));
            concformatstring(line, " %s", floatstr(t.matrix.d.x));
            concformatstring(line, " %s", floatstr(t.matrix.d.y));
            concformatstring(line, " %s", floatstr(t.matrix.d.z));
            concformatstring(line, " %s", floatstr(rot.x));
            concformatstring(line, " %s", floatstr(rot.y));
            concformatstring(line, " %s\n", floatstr(rot.z));
            buf.put(line, strlen(line));
        }
    }

    // after the interface is built: an interface without the editor's Panel lets go of its changes
    void built()
    {
        if(UI::uihidden) return; // hiding the interface for a screenshot isn't leaving the editor
        if(!st.kept && (st.touched.length() || st.skels.length())) st.release = true;
        st.kept = false;
    }

    // once a frame, outside drawing, so nothing being drawn has its model cleared
    void update()
    {
        if(st.touched.empty() && st.skels.empty()) st.release = false;
        else if(curpeer || st.release)
        {
            reset();
            st.release = false;
        }
    }

    ICOMMAND(0, modeleditkeep, "", (), st.kept = true);
    ICOMMAND(0, modeleditreset, "", (), reset());
    ICOMMAND(0, modeleditrevert, "s", (char *name), reset(name));
    ICOMMAND(0, modeleditchanged, "s", (char *name), intret(touched(name) ? 1 : 0));
    ICOMMAND(0, modeleditunsaved, "", (), intret(st.unsaved ? 1 : 0));

    ICOMMAND(0, modeleditformat, "s", (char *name),
    {
        model *m = getmodel(name);
        result(m ? modelformats[m->type()] : "");
    });

    ICOMMAND(0, modeleditget, "ss", (char *name, char *field),
    {
        model *m = getmodel(name);
        int f = findfield(field);
        floatret(m && f >= 0 ? getvalue(m, f) : 0);
    });

    ICOMMAND(0, modeleditset, "ssf", (char *name, char *field, float *val),
    {
        model *m = getmodel(name);
        int f = findfield(field);
        if(!m || f < 0 || fabs(getvalue(m, f) - *val) < MODELEDIT_SAME || !canedit()) return; // a field or slider let go unchanged changes nothing
        touch(m);
        setvalue(m, f, *val);
    });

    ICOMMAND(0, modeledittags, "s", (char *name),
    {
        model *m = getmodel(name);
        vector<char> buf;
        if(m)
        {
            animmodel *am = (animmodel *)m;
            vector<const char *> names;
            loopv(am->parts) if(am->parts[i]->meshes)
            {
                const char *tag;
                for(int j = 0; (tag = am->parts[i]->meshes->tagname(j)); j++) names.addunique(tag);
            }
            loopv(names)
            {
                if(buf.length()) buf.add(' ');
                const char *s = escapestring(names[i]);
                buf.put(s, strlen(s));
            }
        }
        buf.add('\0');
        result(buf.getbuf());
    });

    ICOMMAND(0, modeleditbones, "s", (char *name),
    {
        vector<skelmodel::skeleton *> skels;
        getskels(getmodel(name), skels);
        vector<char> buf;
        loopv(skels) loopj(skels[i]->numbones) if(skels[i]->bones[j].name)
        {
            if(buf.length()) buf.add(' ');
            const char *s = escapestring(skels[i]->bones[j].name);
            buf.put(s, strlen(s));
        }
        buf.add('\0');
        result(buf.getbuf());
    });

    // bone, x, y, z, rx, ry, rz, or editable for whether the editor can change it
    ICOMMAND(0, modeledittagget, "sss", (char *name, char *tag, char *field),
    {
        int idx = -1;
        skelmodel::skeleton *skel = findtag(getmodel(name), tag, idx);
        if(!strcmp(field, "editable")) { intret(skel ? 1 : 0); return; }
        if(!skel) { if(!strcmp(field, "bone")) result(""); else floatret(0); return; }
        skelmodel::tag &t = skel->tags[idx];
        if(!strcmp(field, "bone")) { result(skel->bones[t.bone].name ? skel->bones[t.bone].name : ""); return; }
        vec rot = tagrot(skel, t);
        if(!strcmp(field, "x")) floatret(t.matrix.d.x);
        else if(!strcmp(field, "y")) floatret(t.matrix.d.y);
        else if(!strcmp(field, "z")) floatret(t.matrix.d.z);
        else if(!strcmp(field, "rx")) floatret(rot.x);
        else if(!strcmp(field, "ry")) floatret(rot.y);
        else if(!strcmp(field, "rz")) floatret(rot.z);
        else floatret(0);
    });

    ICOMMAND(0, modeledittagset, "sssf", (char *name, char *tag, char *field, float *val),
    {
        model *m = getmodel(name);
        int idx = -1;
        skelmodel::skeleton *skel = findtag(m, tag, idx);
        if(!skel) return;
        skelmodel::tag &t = skel->tags[idx];
        vec rot = tagrot(skel, t);
        float cur = !strcmp(field, "x") ? t.matrix.d.x : (!strcmp(field, "y") ? t.matrix.d.y : (!strcmp(field, "z") ? t.matrix.d.z :
                    (!strcmp(field, "rx") ? rot.x : (!strcmp(field, "ry") ? rot.y : (!strcmp(field, "rz") ? rot.z : *val)))));
        if(fabs(cur - *val) < MODELEDIT_SAME || !canedit()) return;
        saveskel(skel);
        touch(m);
        if(!strcmp(field, "x")) t.matrix.d.x = *val;
        else if(!strcmp(field, "y")) t.matrix.d.y = *val;
        else if(!strcmp(field, "z")) t.matrix.d.z = *val;
        else if(!strcmp(field, "rx")) { rot.x = *val; settagrot(skel, t, rot); }
        else if(!strcmp(field, "ry")) { rot.y = *val; settagrot(skel, t, rot); }
        else if(!strcmp(field, "rz")) { rot.z = *val; settagrot(skel, t, rot); }
    });

    ICOMMAND(0, modeledittagadd, "sss", (char *name, char *bone, char *tag),
    {
        model *m = getmodel(name);
        vector<skelmodel::skeleton *> skels;
        getskels(m, skels);
        if(skels.empty()) { conoutf(colourred, "Only a skeletal model can have tags added"); intret(0); return; }
        if(!*tag) { conoutf(colourred, "A tag needs a name"); intret(0); return; }
        if(!canedit()) { intret(0); return; }
        loopv(skels) if(skels[i]->findtag(tag) >= 0) { conoutf(colourred, "Model %s already has a tag called %s", m->name, tag); intret(0); return; }
        loopv(skels)
        {
            int b = skels[i]->findbone(bone);
            if(b < 0) continue;
            saveskel(skels[i]);
            touch(m);
            matrix4x3 ident;
            ident.identity();
            skelmodel::tag &t = skels[i]->tags.add();
            t.name = newstring(tag);
            t.bone = b;
            t.matrix = ident;
            intret(1);
            return;
        }
        conoutf(colourred, "Model %s has no bone called %s", m->name, bone);
        intret(0);
    });

    ICOMMAND(0, modeleditanims, "s", (char *name),
    {
        model *m = getmodel(name);
        vector<char> buf;
        if(m)
        {
            animmodel *am = (animmodel *)m;
            loopi(game::numanims())
            {
                bool has = false;
                loopvj(am->parts) loopk(am->parts[j]->numanimparts) if(am->parts[j]->anims[k] && am->parts[j]->anims[k][i].length()) has = true;
                const char *anim = has ? game::animname(i) : NULL;
                if(!anim || !*anim) continue;
                if(buf.length()) buf.add(' ');
                const char *s = escapestring(anim);
                buf.put(s, strlen(s));
            }
        }
        buf.add('\0');
        result(buf.getbuf());
    });

    ICOMMAND(0, modeleditanimlength, "ss", (char *name, char *anim),
    {
        model *m = getmodel(name);
        vector<int> anims;
        if(m && *anim) game::findanims(anim, anims);
        intret(anims.length() ? m->animlength(anims[0]) : 0);
    });

    // the lines for each model on screen, to paste into its configuration
    ICOMMAND(0, modeleditcopy, "s", (char *name),
    {
        model *m = getmodel(name);
        if(!m) return;
        vector<char> buf;
        writemodel(m, buf);
        buf.add('\0');
        SDL_SetClipboardText(buf.getbuf());
    });

    ICOMMAND(0, modeleditsave, "ss", (char *file, char *names),
    {
        if(!*file) file = *modeleditfile ? modeleditfile : (char *)"mdledit.cfg";
        vector<char *> list;
        explodelist(names, list);
        loopv(list) if(!modelready(list[i]))
        {
            conoutf(colourred, "Model %s is still loading, so nothing was saved", list[i]);
            list.deletearrays();
            intret(0);
            return;
        }
        vector<char> buf;
        loopv(list)
        {
            model *m = getmodel(list[i]);
            if(!m) continue;
            if(buf.length()) buf.add('\n');
            writemodel(m, buf);
        }
        list.deletearrays();
        stream *f = openutf8file(file, "w");
        if(!f) { conoutf(colourred, "Could not write %s", file); intret(0); return; }
        f->write(buf.getbuf(), buf.length());
        delete f;
        st.unsaved = false;
        conoutf(colourwhite, "Saved model placement to %s", file);
        intret(1);
    });
}
