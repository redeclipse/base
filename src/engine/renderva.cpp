// renderva.cpp: handles the occlusion and rendering of vertex arrays

#include "engine.h"

static inline void drawtris(GLsizei numindices, const GLvoid *indices, ushort minvert, ushort maxvert)
{
    glDrawRangeElements_(GL_TRIANGLES, minvert, maxvert, numindices, GL_UNSIGNED_SHORT, indices);
    glde++;
}

static inline void drawvatris(vtxarray *va, GLsizei numindices, int offset)
{
    drawtris(numindices, (ushort *)0 + va->eoffset + offset, va->minvert, va->maxvert);
}

static inline void drawvaskytris(vtxarray *va)
{
    drawtris(va->sky, (ushort *)0 + va->skyoffset, va->minvert, va->maxvert);
}

///////// view frustrum culling ///////////////////////

plane vfcP[5];  // perpindictular vectors to view frustrum bounding planes
float vfcDfog;  // far plane culling distance (fog limit).
float vfcDnear[5], vfcDfar[5];

vtxarray *visibleva = NULL;

bool isfoggedsphere(float rad, const vec &cv)
{
    loopi(4) if(vfcP[i].dist(cv) < -rad) return true;
    float dist = vfcP[4].dist(cv);
    return dist < -rad || dist > vfcDfog + rad;
}

int isvisiblesphere(float rad, const vec &cv)
{
    int v = VFC_FULL_VISIBLE;
    float dist;

    loopi(5)
    {
        dist = vfcP[i].dist(cv);
        if(dist < -rad) return VFC_NOT_VISIBLE;
        if(dist < rad) v = VFC_PART_VISIBLE;
    }

    dist -= vfcDfog;
    if(dist > rad) return VFC_FOGGED;  //VFC_NOT_VISIBLE;    // culling when fog is closer than size of world results in HOM
    if(dist > -rad) v = VFC_PART_VISIBLE;

    return v;
}

static inline int ishiddencube(const ivec &o, int size)
{
    loopi(5) if(o.dist(vfcP[i]) < -vfcDfar[i]*size) return true;
    return false;
}

static inline int isfoggedcube(const ivec &o, int size)
{
    loopi(4) if(o.dist(vfcP[i]) < -vfcDfar[i]*size) return true;
    float dist = o.dist(vfcP[4]);
    return dist < -vfcDfar[4]*size || dist > vfcDfog - vfcDnear[4]*size;
}

int isvisiblecube(const ivec &o, int size)
{
    int v = VFC_FULL_VISIBLE;
    float dist;

    loopi(5)
    {
        dist = o.dist(vfcP[i]);
        if(dist < -vfcDfar[i]*size) return VFC_NOT_VISIBLE;
        if(dist < -vfcDnear[i]*size) v = VFC_PART_VISIBLE;
    }

    dist -= vfcDfog;
    if(dist > -vfcDnear[4]*size) return VFC_FOGGED;
    if(dist > -vfcDfar[4]*size) v = VFC_PART_VISIBLE;

    return v;
}

int isvisiblebb(const ivec &bo, const ivec &br)
{
    int v = VFC_FULL_VISIBLE;
    float dnear, dfar;

    loopi(5)
    {
        const plane &p = vfcP[i];
        dnear = dfar = bo.dist(p);
        if(p.x > 0) dfar += p.x*br.x; else dnear += p.x*br.x;
        if(p.y > 0) dfar += p.y*br.y; else dnear += p.y*br.y;
        if(p.z > 0) dfar += p.z*br.z; else dnear += p.z*br.z;
        if(dfar < 0) return VFC_NOT_VISIBLE;
        if(dnear < 0) v = VFC_PART_VISIBLE;
    }

    if(dnear > vfcDfog) return VFC_FOGGED;
    if(dfar > vfcDfog) v = VFC_PART_VISIBLE;

    return v;
}

static inline float vadist(vtxarray *va, const vec &p)
{
    return p.dist_to_bb(va->bbmin, va->bbmax);
}

#define VASORTSIZE 64

static vtxarray *vasort[VASORTSIZE];

static inline void addvisibleva(vtxarray *va)
{
    float dist = vadist(va, camera1->o);
    va->distance = int(dist); /*cv.dist(camera1->o) - va->size*SQRT3/2*/

    int hash = clamp(int(dist*VASORTSIZE/worldsize), 0, VASORTSIZE-1);
    vtxarray **prev = &vasort[hash], *cur = vasort[hash];

    while(cur && va->distance >= cur->distance)
    {
        prev = &cur->next;
        cur = cur->next;
    }

    va->next = cur;
    *prev = va;
}

void sortvisiblevas()
{
    visibleva = NULL;
    vtxarray **last = &visibleva;
    loopi(VASORTSIZE) if(vasort[i])
    {
        vtxarray *va = vasort[i];
        *last = va;
        while(va->next) va = va->next;
        last = &va->next;
    }
}

template<bool fullvis, bool resetocclude>
static inline void findvisiblevas(vector<vtxarray *> &vas)
{
    loopv(vas)
    {
        vtxarray &v = *vas[i];
        int prevvfc = v.curvfc;
        v.curvfc = fullvis ? VFC_FULL_VISIBLE : isvisiblecube(v.o, v.size);
        if(v.curvfc != VFC_NOT_VISIBLE)
        {
            if(pvsoccluded(v.o, v.size))
            {
                v.curvfc += PVS_FULL_VISIBLE - VFC_FULL_VISIBLE;
                continue;
            }
            bool resetchildren = prevvfc >= VFC_NOT_VISIBLE || resetocclude;
            if(resetchildren)
            {
                v.occluded = !v.texs ? OCCLUDE_GEOM : OCCLUDE_NOTHING;
                v.query = NULL;
            }
            addvisibleva(&v);
            if(v.children.length())
            {
                if(fullvis || v.curvfc == VFC_FULL_VISIBLE)
                {
                    if(resetchildren) findvisiblevas<true, true>(v.children);
                    else findvisiblevas<true, false>(v.children);
                }
                else if(resetchildren) findvisiblevas<false, true>(v.children);
                else findvisiblevas<false, false>(v.children);
            }
        }
    }
}

void findvisiblevas()
{
    memclear(vasort);
    findvisiblevas<false, false>(varoot);
    sortvisiblevas();
}

void calcvfcD()
{
    loopi(5)
    {
        plane &p = vfcP[i];
        vfcDnear[i] = vfcDfar[i] = 0;
        loopk(3) if(p[k] > 0) vfcDfar[i] += p[k];
        else vfcDnear[i] += p[k];
    }
}

void setvfcP(const vec &bbmin, const vec &bbmax)
{
    vec4 px = camprojmatrix.rowx(), py = camprojmatrix.rowy(), pz = camprojmatrix.rowz(), pw = camprojmatrix.roww();
    vfcP[0] = plane(vec4(pw).mul(-bbmin.x).add(px)).normalize(); // left plane
    vfcP[1] = plane(vec4(pw).mul(bbmax.x).sub(px)).normalize(); // right plane
    vfcP[2] = plane(vec4(pw).mul(-bbmin.y).add(py)).normalize(); // bottom plane
    vfcP[3] = plane(vec4(pw).mul(bbmax.y).sub(py)).normalize(); // top plane
    vfcP[4] = plane(vec4(pw).add(pz)).normalize(); // near/far planes

    vfcDfog = min(calcfogcull(), float(farplane));
    calcvfcD();
}

void visiblecubes(bool cull)
{
    if(cull)
    {
        setvfcP();
        findvisiblevas();
    }
    else
    {
        memclear(vfcP);
        vfcDfog = farplane;
        memclear(vfcDnear);
        memclear(vfcDfar);
        visibleva = NULL;
        loopv(valist)
        {
            vtxarray *va = valist[i];
            va->distance = 0;
            va->curvfc = VFC_FULL_VISIBLE;
            va->occluded = !va->texs ? OCCLUDE_GEOM : OCCLUDE_NOTHING;
            va->query = NULL;
            va->next = visibleva;
            visibleva = va;
        }
    }
}

// how many pixels something one unit wide covers from one unit away
float screenscale() { return (drawtex == DRAWTEX_MODELPREVIEW ? viewh*modelpreview::tilesy : viewh)/(2*tanf(fovy/2*RAD)); }

VAR(IDF_PERSIST, texturepriorityinterval, 0, 100, 10000); // how often a loading map's textures are put in order by what's on screen

static inline void raiseslot(Slot *slot, int priority)
{
    loopv(slot->sts)
    {
        Texture *t = slot->sts[i].t;
        if(t && t->loading) t->nextpriority = max(t->nextpriority, priority);
    }
}

// has the textures that take up the most of the screen load first
void prioritizeslots()
{
    static int lasttime = 0;
    if(assetsloading.map <= 0 || totalmillis - lasttime < texturepriorityinterval) return;
    lasttime = totalmillis;
    loopv(slots) loopvj(slots[i]->sts) if(slots[i]->sts[j].t) slots[i]->sts[j].t->nextpriority = REQUEST_MAP;
    float scale = screenscale();
    for(vtxarray *va = visibleva; va; va = va->next) if(va->texs && va->occluded < OCCLUDE_GEOM && va->curvfc < VFC_FOGGED)
    {
        float size = scale*va->size/max(va->distance, 1);
        int indices = 0;
        loopi(va->texs + va->blends) indices += va->texelems[i].length;
        loopi(va->texs + va->blends)
        {
            const elementset &e = va->texelems[i];
            int priority = REQUEST_SEEN + clamp(int(log2f(max(size*sqrtf(e.length/float(max(indices, 1))), 1.f))), 0, REQUEST_BODY - REQUEST_SEEN - 1);
            VSlot &vslot = lookupvslot(e.texture, false);
            raiseslot(vslot.slot, priority);
            if(vslot.layer) raiseslot(lookupvslot(vslot.layer, false).slot, priority);
            if(vslot.detail) raiseslot(lookupvslot(vslot.detail, false).slot, priority);
        }
    }
    loopv(slots) loopvj(slots[i]->sts)
    {
        Texture *t = slots[i]->sts[j].t;
        if(t) prioritizetexture(t, t->nextpriority);
    }
}

// scale is the pixels one unit covers
static inline void measureslot(VSlot &vslot, float scale)
{
    Slot *slot = vslot.slot;
    if(slot->sts.empty() || !slot->sts[0].t) return;
    Texture *diffuse = slot->sts[0].t;
    float pixels = scale*max(diffuse->xs, diffuse->ys)*vslot.scale/TEX_SCALE; // the others are stretched to the same size
    loopv(slot->sts) needtexels(slot->sts[i].t, pixels);
}

// finds how many pixels the world's textures need, from the nearest surface that could have them
void measureslots()
{
    if(!measureneeds) return;
    float scale = screenscale();
    for(vtxarray *va = visibleva; va; va = va->next) if(va->texelems && va->occluded < OCCLUDE_GEOM && va->curvfc < VFC_FOGGED)
    {
        float pixels = scale/max(camera1->o.dist_to_bb(va->bbmin, va->bbmax), 1.f);
        int texs = va->texs + va->blends + va->alphaback + va->alphafront + va->refract;
        loopi(texs)
        {
            if(i && va->texelems[i].texture == va->texelems[i-1].texture) continue;
            VSlot &vslot = lookupvslot(va->texelems[i].texture, false);
            measureslot(vslot, pixels);
            if(vslot.layer) measureslot(lookupvslot(vslot.layer, false), pixels);
            if(vslot.detail) measureslot(lookupvslot(vslot.detail, false), pixels);
        }
    }
}

// views drawn into textures share the occlusion state of the vertex arrays, so keep the main view's across them
struct savedocclusion
{
    vtxarray *va;
    occludequery *query;
    uchar curvfc, occluded;
};
static vector<savedocclusion> savedvas;
static vector<occludequery *> savedmms;

void saveocclusion()
{
    savedvas.setsize(0);
    savedmms.setsize(0);
    loopv(valist)
    {
        vtxarray *va = valist[i];
        savedocclusion &s = savedvas.add();
        s.va = va;
        s.query = va->query;
        s.curvfc = va->curvfc;
        s.occluded = va->occluded;
        loopvj(va->mapmodels) savedmms.add(va->mapmodels[j]->query);
    }
    loopv(edgemms) savedmms.add(edgemms[i]->query);
}

void restoreocclusion()
{
    if(savedvas.length() != valist.length()) return;
    int mm = 0;
    loopv(valist)
    {
        vtxarray *va = valist[i];
        const savedocclusion &s = savedvas[i];
        if(s.va != va) return;
        va->query = s.query;
        va->curvfc = s.curvfc;
        va->occluded = s.occluded;
        loopvj(va->mapmodels) if(savedmms.inrange(mm)) va->mapmodels[j]->query = savedmms[mm++];
    }
    loopv(edgemms) if(savedmms.inrange(mm)) edgemms[i]->query = savedmms[mm++];
}

///////// occlusion queries /////////////

int deferquery = 0;

static OQState *globaloqstate = NULL;
static vector<OQState*> activeoqstates;

struct QueryStateContext
{
    OQState *oqstate;  // current active state (NULL = use global)
    QueryStateContext() : oqstate(NULL) {}
};

static QueryStateContext oqcontext;

void initglobaloqstate()
{
    if(!globaloqstate) globaloqstate = new OQState(false); // don't register for cleanup - managed separately
}

OQState *getcurrentoqstate()
{
    if(oqcontext.oqstate) return oqcontext.oqstate;
    initglobaloqstate();
    return globaloqstate;
}

int getnumqueries()
{
    return getcurrentoqstate()->getnumqueries();
}

void flipqueries()
{
    getcurrentoqstate()->flipqueries();
}

occludequery *newquery(void *owner)
{
    return getcurrentoqstate()->newquery(owner);
}

void resetqueries()
{
    if(globaloqstate) globaloqstate->reset();
    loopv(activeoqstates) activeoqstates[i]->reset();
}

void clearqueries()
{
    if(globaloqstate) globaloqstate->cleanup(); // kept, as whatever was last queried still points to its queries
    loopv(activeoqstates) activeoqstates[i]->cleanup();
}

VARF(0, oqany, 0, 0, 2, clearqueries());
VAR(0, oqfrags, 0, 8, 64);
VAR(0, oqwait, 0, 1, 1);

static inline GLenum querytarget()
{
    return oqany ? (oqany > 1 && hasES3 ? GL_ANY_SAMPLES_PASSED_CONSERVATIVE : GL_ANY_SAMPLES_PASSED) : GL_SAMPLES_PASSED;
}

void startquery(occludequery *query)
{
    glBeginQuery_(querytarget(), query->id);
}

void endquery(occludequery *query)
{
    glEndQuery_(querytarget());
}

bool checkquery(occludequery *query, bool nowait)
{
    if(query->fragments < 0)
    {
        if(nowait || !oqwait)
        {
            GLint avail;
            glGetQueryObjectiv_(query->id, GL_QUERY_RESULT_AVAILABLE, &avail);
            if(!avail) return false;
        }

        GLuint fragments;
        glGetQueryObjectuiv_(query->id, GL_QUERY_RESULT, &fragments);
        query->fragments = querytarget() == GL_SAMPLES_PASSED || !fragments ? int(fragments) : oqfrags;
    }
    return query->fragments < oqfrags;
}

void registeroqstate(OQState *state)
{
    if(activeoqstates.find(state) < 0) activeoqstates.add(state);
}

void unregisteroqstate(OQState *state)
{
    activeoqstates.removeobj(state);
}

OQState::OQState(bool docleanup) : flipquery(0), registered(docleanup)
{
    loopi(MAXQUERYFRAMES) 
    {
        frames[i].cur = 0;
        frames[i].max = 0; 
        frames[i].defer = 0;
    }
    if(registered) registeroqstate(this);
}

OQState::~OQState()
{
    if(registered) unregisteroqstate(this);

    loopi(MAXQUERYFRAMES)
    {
        loopj(frames[i].max)
        {
            glDeleteQueries_(1, &frames[i].queries[j].id);
            frames[i].queries[j].owner = NULL;
        }
        frames[i].cur = frames[i].max = frames[i].defer = 0;
    }
}

void OQState::flipqueries()
{
    flipquery = (flipquery + 1) % MAXQUERYFRAMES;

    int curframe = flipquery; // inline the flip() functionality - use current frame directly
    loopi(frames[curframe].cur) frames[curframe].queries[i].owner = NULL;
    while(frames[curframe].defer > 0 && frames[curframe].max < MAXOQQUERIES)
    {
        frames[curframe].queries[frames[curframe].max].owner = NULL;
        frames[curframe].queries[frames[curframe].max].fragments = -1;
        glGenQueries_(1, &frames[curframe].queries[frames[curframe].max++].id);
        frames[curframe].defer--;
    }
    frames[curframe].cur = frames[curframe].defer = 0;
}

occludequery *OQState::newquery(void *owner)
{
    int frameidx = flipquery;
    if(frames[frameidx].cur >= frames[frameidx].max)
    {
        if(frames[frameidx].max >= MAXOQQUERIES) return NULL;
        if(deferquery)
        {
            if(frames[frameidx].max + frames[frameidx].defer < MAXOQQUERIES) frames[frameidx].defer++;
            return NULL;
        }
        glGenQueries_(1, &frames[frameidx].queries[frames[frameidx].max++].id);
    }

    occludequery *query = &frames[frameidx].queries[frames[frameidx].cur++];
    query->owner = owner;
    query->fragments = -1;
    
    return query;
}

int OQState::getnumqueries()
{
    return frames[flipquery].cur;
}

void OQState::reset()
{
    loopi(MAXQUERYFRAMES) loopj(frames[i].max) frames[i].queries[j].owner = NULL;
}

void OQState::cleanup()
{
    loopi(MAXQUERYFRAMES)
    {
        loopj(frames[i].max)
        {
            glDeleteQueries_(1, &frames[i].queries[j].id);
            frames[i].queries[j].owner = NULL;
        }
        frames[i].cur = frames[i].max = frames[i].defer = 0;
    }
}

void pushoqstate(OQState *state)
{
    if(oqcontext.oqstate) return;
    oqcontext.oqstate = state;
}

void popoqstate()
{
    if(!oqcontext.oqstate) return;
    oqcontext.oqstate = NULL;
}

bool isoqstate()
{
    return oqcontext.oqstate != NULL;
}

static GLuint bbvbo = 0, bbebo = 0;

static void setupbb()
{
    if(!bbvbo)
    {
        glGenBuffers_(1, &bbvbo);
        gle::bindvbo(bbvbo);
        vec verts[8];
        loopi(8) verts[i] = vec(i&1, (i>>1)&1, (i>>2)&1);
        glBufferData_(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
        gle::clearvbo();
    }
    if(!bbebo)
    {
        glGenBuffers_(1, &bbebo);
        gle::bindebo(bbebo);
        GLushort tris[3*2*6];
        #define GENFACEORIENT(orient, v0, v1, v2, v3) do { \
            int offset = orient*3*2; \
            tris[offset + 0] = v0; \
            tris[offset + 1] = v1; \
            tris[offset + 2] = v2; \
            tris[offset + 3] = v0; \
            tris[offset + 4] = v2; \
            tris[offset + 5] = v3; \
        } while(0);
        #define GENFACEVERT(orient, vert, ox,oy,oz, rx,ry,rz) (ox | oy | oz)
        GENFACEVERTS(0, 1, 0, 2, 0, 4, , , , , , )
        #undef GENFACEORIENT
        #undef GENFACEVERT
        glBufferData_(GL_ELEMENT_ARRAY_BUFFER, sizeof(tris), tris, GL_STATIC_DRAW);
        gle::clearebo();
    }
}

static void cleanupbb()
{
    if(bbvbo) { glDeleteBuffers_(1, &bbvbo); bbvbo = 0; }
    if(bbebo) { glDeleteBuffers_(1, &bbebo); bbebo = 0; }
}

void startbb(bool mask)
{
    setupbb();
    gle::bindvbo(bbvbo);
    gle::bindebo(bbebo);
    gle::vertexpointer(sizeof(vec), (const vec *)0);
    gle::enablevertex();
    SETSHADER(bbquery);
    if(mask)
    {
        glDepthMask(GL_FALSE);
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    }
}

void endbb(bool mask)
{
    gle::disablevertex();
    gle::clearvbo();
    gle::clearebo();
    if(mask)
    {
        glDepthMask(GL_TRUE);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }
}

void drawbb(const ivec &bo, const ivec &br)
{
    LOCALPARAMF(bborigin, bo.x, bo.y, bo.z);
    LOCALPARAMF(bbsize, br.x, br.y, br.z);
    glDrawRangeElements_(GL_TRIANGLES, 0, 8-1, 3*2*6, GL_UNSIGNED_SHORT, (ushort *)0);
    xtraverts += 8;
}

extern int octaentsize;

static octaentities *visiblemms, **lastvisiblemms;

bool mapmodeltransparent(extentity &e)
{
    if(e.attrs[4] > 0 && e.attrs[4] < 100) return true;
    if(mapmodels.inrange(e.attrs[0]))
    {
        mapmodelinfo &mmi = mapmodels[e.attrs[0]];
        model *m = mmi.m ? mmi.m : loadmodel(mmi.name);
        if(m && m->alphablended()) return true;
    #if 0
        if(m && m->alphatested(true)) return true;
    #endif
    }
    return false;
}

VAR(IDF_PERSIST, mmshadowdist, 0, 1, 1);
FVAR(IDF_PERSIST, mmshadowdistfactor, 0.01f, 1.0f, 100.0f);

// how far from the camera a map model casts a shadow, or 0 for any distance
static inline float mmshadowmaxdist(extentity &e, model *m)
{
    if(!mmshadowdist || e.attrs[21] <= 0) return 0;

    vec center, radius;
    m->boundbox(center, radius);
    if(e.attrs[5] > 0) radius.mul(e.attrs[5]*0.01f);

    float size = max(radius.x, max(radius.y, radius.z));

    // 2nd order polynomial shadow cutoff curve
    // fit from 4 points:
    // 1.8 ->  300
    //  25 ->  750
    // 130 -> 1700
    // 400 -> 3000
    const float x0 = 351.7057f * 0.01f;
    const float x1 = 12.45513f * 0.01f;
    const float x2 = -0.01459957f * 0.01f;
    return max(max(x0 + x1*size + x2*size*size, 0.0f) * mmshadowdistfactor * e.attrs[21], 1e-3f);
}

static inline bool mmshadowreject(extentity &e, model *m)
{
    float maxdist = mmshadowmaxdist(e, m);
    return maxdist > 0 && camera1->o.squaredist(e.o) > maxdist*maxdist;
}

bool mapmodelvisible(extentity &e, int n, int colvis, bool shadowpass)
{
    if(editmode && colvis&1) return true;
    if(!mapmodels.inrange(e.attrs[0])) return false;
    bool ingroup = editmode && (enthover.find(n) >= 0 || entgroup.find(n) >= 0);
    if(!ingroup && (e.flags&EF_NOVIS || e.dynamic() || !mapmodels.inrange(e.attrs[0]) || !entities::isallowed(e))) return false;
    if(colvis&2 && (e.flags&EF_NOCOLLIDE || e.dynamic())) return false;
    if(e.lastemit)
    {
        if(e.flags&EF_HIDE)
        {
            if(e.spawned()) return false;
        }
        else if(!(e.flags&EF_NOTRIGCOL))
        {
            if(colvis && e.lastemit > 0)
            {
                int millis = lastmillis-e.lastemit, delay = entities::triggertime(e, true);
                if(e.spawned() ? millis > delay : millis < delay) return false;
            }
            else if(colvis && e.spawned()) return false;
        }
    }
    mapmodelinfo &mmi = mapmodels[e.attrs[0]];
    model *m = mmi.m ? mmi.m : loadmodel(mmi.name);
    if(!m) return false;
    if(shadowpass && mmshadowreject(e, m)) return false;
    return true;
}

static void addvisiblemm(octaentities *oe, const vector<extentity *> &ents, bool doquery, octaentities *&last)
{
    bool occluded = doquery && oe->query && oe->query->owner == oe && checkquery(oe->query);
    if(occluded)
    {
        oe->distance = -1;

        oe->next = NULL;
        *lastvisiblemms = oe;
        lastvisiblemms = &oe->next;
    }
    else
    {
        int visible = 0;
        loopv(oe->mapmodels)
        {
            extentity &e = *ents[oe->mapmodels[i]];
            if(!mapmodelvisible(e, oe->mapmodels[i]) || mapmodeltransparent(e)) continue;
            e.flags |= EF_RENDER;
            ++visible;
        }
        if(!visible) return;

        oe->distance = int(camera1->o.dist_to_bb(oe->o, oe->size));

        octaentities **prev = last && oe->distance > last->distance ? &last->next : &visiblemms, *cur = *prev; // they come mostly nearest first
        while(cur && cur->distance >= 0 && oe->distance > cur->distance)
        {
            prev = &cur->next;
            cur = cur->next;
        }

        if(*prev == NULL) lastvisiblemms = &oe->next;
        oe->next = *prev;
        *prev = oe;
        last = oe;
    }
}

static inline bool edgemmvisible(const octaentities *oe) // none of what's past the edge is in the potentially visible sets
{
    return isvisiblebb(oe->bbmin, ivec(oe->bbmax).sub(oe->bbmin)) < VFC_FOGGED;
}

void findvisiblemms(const vector<extentity *> &ents, bool doquery)
{
    visiblemms = NULL;
    lastvisiblemms = &visiblemms;
    octaentities *last = NULL;
    for(vtxarray *va = visibleva; va; va = va->next) if(va->occluded < OCCLUDE_BB && va->curvfc < VFC_FOGGED) loopv(va->mapmodels)
    {
        octaentities *oe = va->mapmodels[i];
        if(isfoggedcube(oe->o, oe->size) || pvsoccluded(oe->bbmin, oe->bbmax)) continue;
        addvisiblemm(oe, ents, doquery, last);
    }
    loopv(edgemms) if(edgemmvisible(edgemms[i])) addvisiblemm(edgemms[i], ents, doquery, last);
}

VAR(0, oqmm, 0, 4, 8);
VAR(0, mmanimoverride, -1, 0, ANIM_ALL);

void getmapmodelstate(extentity &e, entmodelstate &mdl)
{
    int anim = (e.attrs[18] > 0 ? e.attrs[18] : ANIM_MAPMODEL);
    mdl.anim = e.attrs[19] < 0 ? anim|ANIM_SETTIME : anim|ANIM_LOOP;
    mdl.basetime = e.attrs[19] < 0 ? e.attrs[20] : e.attrs[19] + e.attrs[20];

    if(e.lastemit)
    {
        mdl.anim = e.spawned() ? ANIM_TRIGGER_ON : ANIM_TRIGGER_OFF;
        int duration = entities::triggertime(e);
        if(e.animemit > 0 && lastmillis-e.animemit < duration)
        {
            mdl.basetime = e.animemit;
            // play it at the speed that has it finish just as the time runs out
            model *m = mapmodels.inrange(e.attrs[0]) ? mapmodels[e.attrs[0]].m : NULL;
            int len = m ? m->animlength(mdl.anim, NULL, mdl.basetime, true) : 0;
            if(len > 0) mdl.speed = len/float(duration);
        }
        else mdl.anim |= ANIM_END;
    }
    if(mmanimoverride)
    {
        mdl.anim = (mmanimoverride<0 ? ANIM_ALL : mmanimoverride)|ANIM_LOOP;
        mdl.basetime = 0;
        mdl.speed = 1;
    }

    mdl.yaw = e.attrs[1];
    mdl.pitch = e.attrs[2];
    mdl.roll = e.attrs[3];
    mdl.color = vec4(1, 1, 1, e.attrs[4] > 0 && e.attrs[4] < 100 ? e.attrs[4]/100.f : 1);
    mdl.size = e.attrs[5] ? max(e.attrs[5]/100.f, 1e-3f) : 1.f;

    if(e.attrs[8] || e.attrs[9])
    {
        vec color = game::getpalette(e.attrs[8], e.attrs[9]);
        if(e.attrs[7]) color.mul(vec::fromcolor(e.attrs[7]));
        loopi(4) mdl.material[i] = bvec::fromcolor(color);
    }
    else if(e.attrs[7])
        loopi(4) mdl.material[i] = bvec::fromcolor(e.attrs[7]);

    if(e.attrs[10]) mdl.yaw += e.attrs[10]*lastmillis/1000.0f;
    if(e.attrs[11]) mdl.pitch = fmodf(mdl.pitch + e.attrs[11]*lastmillis/1000.0f, 360.0f); // models can limit how far they pitch to a full turn
    if(e.attrs[12]) mdl.roll += e.attrs[12]*lastmillis/1000.0f;
    if(e.attrs[10] || e.attrs[11] || e.attrs[12]) mdl.flags |= MDL_FORCEDYNAMIC;
    if(e.attrs[17] > 0) mdl.lodscale = e.attrs[17]/100.f;
    if(e.attrs[22]) mdl.windscale = e.attrs[22] > 0 ? e.attrs[22]/100.f : 0;
    if(e.attrs[19] > 0) mdl.speed = e.attrs[19]/100.f;
    if(e.flags&EF_FULLBRIGHT) mdl.flags |= MDL_FORCEFULLBRIGHT;
    if(e.flags&EF_NOLOD) mdl.flags |= MDL_NOLOD;
    mdl.flags |= mapmodelflips(e);
    if(e.flags&EF_ONLYSHADOW && !editmode) mdl.flags |= MDL_ONLYSHADOW; // mappers still need to see it to select it
    if(e.flags&EF_STATICSHADOW && !e.lastemit && !e.dynamic()) mdl.flags |= MDL_STATICSHADOW; // triggers and rails must keep their shadows with them
}

static inline void rendermapmodelent(extentity &e, int n, bool tpass)
{
    if(!mapmodelvisible(e, n)) return;
    bool blended = mapmodeltransparent(e);
    if(blended != tpass) return;
    entmodelstate mdl;
    mdl.o = e.o;
    mdl.flags = MDL_CULL_VFC|MDL_CULL_SIZE;
    getmapmodelstate(e, mdl);
    if(!tpass) mdl.color.a = 1;
    rendermapmodel(e.attrs[0], mdl, tpass, n);
}

void rendermapmodels()
{
    updatemapmodelholds();
    static int skipoq = 0;
    bool doquery = (!drawtex || isoqstate()) && oqfrags && oqmm;
    const vector<extentity *> &ents = entities::getents();
    findvisiblemms(ents, doquery);

    for(octaentities *oe = visiblemms; oe; oe = oe->next) if(oe->distance>=0)
    {
        bool rendered = false;
        loopv(oe->mapmodels)
        {
            extentity &e = *ents[oe->mapmodels[i]];
            if(!(e.flags&EF_RENDER)) continue;
            if(!rendered)
            {
                rendered = true;
                oe->query = doquery && oe->distance>0 && !(++skipoq%oqmm) ? newquery(oe) : NULL;
                if(oe->query) startmodelquery(oe->query);
            }
            rendermapmodelent(e, oe->mapmodels[i], false);
            e.flags &= ~EF_RENDER;
        }
        if(rendered && oe->query) endmodelquery();
    }
    rendermapmodelbatches();
    clearbatchedmapmodels();

    bool queried = false;
    for(octaentities *oe = visiblemms; oe; oe = oe->next) if(oe->distance<0)
    {
        oe->query = doquery && !camera1->o.insidebb(oe->bbmin, oe->bbmax, 1) ? newquery(oe) : NULL;
        if(!oe->query) continue;
        if(!queried)
        {
            startbb();
            queried = true;
        }
        startquery(oe->query);
        drawbb(oe->bbmin, ivec(oe->bbmax).sub(oe->bbmin));
        endquery(oe->query);
    }
    if(queried)
    {
        endbb();
    }
}

static void rendertransparentmms(octaentities *oe, const vector<extentity *> &ents, vector<int> &drawn)
{
    loopv(oe->mapmodels)
    {
        extentity &e = *ents[oe->mapmodels[i]];
        if(e.flags&EF_RENDER || !mapmodelvisible(e, oe->mapmodels[i]) || !mapmodeltransparent(e)) continue;
        e.flags |= EF_RENDER;
        drawn.add(oe->mapmodels[i]);
        rendermapmodelent(e, oe->mapmodels[i], true);
    }
}

void rendertransparentmapmodels()
{
    static vector<int> drawn; // as a model can be in several nodes
    drawn.setsize(0);
    const vector<extentity *> &ents = entities::getents();
    for(vtxarray *va = visibleva; va; va = va->next) if(va->occluded < OCCLUDE_BB && va->curvfc < VFC_FOGGED) loopv(va->mapmodels)
    {
        octaentities *oe = va->mapmodels[i];
        if(isfoggedcube(oe->o, oe->size) || pvsoccluded(oe->bbmin, oe->bbmax)) continue;
        rendertransparentmms(oe, ents, drawn);
    }
    loopv(edgemms) if(edgemmvisible(edgemms[i])) rendertransparentmms(edgemms[i], ents, drawn);
    loopv(drawn) ents[drawn[i]]->flags &= ~EF_RENDER;
}

static inline bool bbinsideva(const ivec &bo, const ivec &br, vtxarray *va)
{
    return bo.x >= va->bbmin.x && bo.y >= va->bbmin.y && bo.z >= va->bbmin.z &&
        br.x <= va->bbmax.x && br.y <= va->bbmax.y && br.z <= va->bbmax.z;
}

static inline bool bboccluded(const ivec &bo, const ivec &br, cube *c, const ivec &o, int size)
{
    loopoctabox(o, size, bo, br)
    {
        ivec co(i, o, size);
        if(c[i].ext && c[i].ext->va)
        {
            vtxarray *va = c[i].ext->va;
            if(va->curvfc >= VFC_FOGGED || (va->occluded >= OCCLUDE_BB && bbinsideva(bo, br, va))) continue;
        }
        if(c[i].children && bboccluded(bo, br, c[i].children, co, size>>1)) continue;
        return false;
    }
    return true;
}

bool bboccluded(const ivec &bo, const ivec &br)
{
    int diff = (bo.x^br.x) | (bo.y^br.y) | (bo.z^br.z);
    if(diff&~((1<<worldscale)-1)) return false;
    int scale = worldscale-1;
    if(diff&(1<<scale)) return bboccluded(bo, br, worldroot, ivec(0, 0, 0), 1<<scale);
    cube *c = &worldroot[octastep(bo.x, bo.y, bo.z, scale)];
    if(c->ext && c->ext->va)
    {
        vtxarray *va = c->ext->va;
        if(va->curvfc >= VFC_FOGGED || (va->occluded >= OCCLUDE_BB && bbinsideva(bo, br, va))) return true;
    }
    scale--;
    while(c->children && !(diff&(1<<scale)))
    {
        c = &c->children[octastep(bo.x, bo.y, bo.z, scale)];
        if(c->ext && c->ext->va)
        {
            vtxarray *va = c->ext->va;
            if(va->curvfc >= VFC_FOGGED || (va->occluded >= OCCLUDE_BB && bbinsideva(bo, br, va))) return true;
        }
        scale--;
    }
    if(c->children) return bboccluded(bo, br, c->children, ivec(bo).mask(~((2<<scale)-1)), 1<<scale);
    return false;
}

VAR(IDF_PERSIST, outline, 0, 1, 1);
CVAR(IDF_PERSIST, outlinecolour, 0);
VAR(0, dtoutline, 0, 1, 1);

void renderoutline()
{
    ldrnotextureshader->set();

    gle::enablevertex();

    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    gle::color(outlinecolour);

    enablepolygonoffset(GL_POLYGON_OFFSET_LINE);

    if(!dtoutline) glDisable(GL_DEPTH_TEST);

    vtxarray *prev = NULL;
    for(vtxarray *va = visibleva; va; va = va->next) if(va->occluded < OCCLUDE_BB)
    {
        if((!va->texs || va->occluded >= OCCLUDE_GEOM) && !va->alphaback && !va->alphafront && !va->refracttris) continue;

        if(!prev || va->vbuf != prev->vbuf)
        {
            gle::bindvbo(va->vbuf);
            gle::bindebo(va->ebuf);
            const vertex *ptr = 0;
            gle::vertexpointer(sizeof(vertex), ptr->pos.v);
        }

        if(va->texs && va->occluded < OCCLUDE_GEOM)
        {
            drawvatris(va, 3*va->tris, 0);
            xtravertsva += va->verts;
        }
        if(va->alphatris)
        {
            drawvatris(va, 3*va->alphatris, 3*(va->tris + va->blendtris));
            xtravertsva += 3*va->alphatris;
        }

        prev = va;
    }

    if(!dtoutline) glEnable(GL_DEPTH_TEST);

    disablepolygonoffset(GL_POLYGON_OFFSET_LINE);

    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    gle::clearvbo();
    gle::clearebo();
    gle::disablevertex();
}

CVAR(IDF_PERSIST, blendbrushcolour, 0x0000C0);

static struct blendstamptarget
{
    GLuint fbo = 0, tex = 0, depthrb = 0;
    int w = 0, h = 0;
} blendstampfb;

void cleanupblendstampdepth()
{
    if(blendstampfb.fbo) { glDeleteFramebuffers_(1, &blendstampfb.fbo); blendstampfb.fbo = 0; }
    if(blendstampfb.tex) { glDeleteTextures(1, &blendstampfb.tex); blendstampfb.tex = 0; }
    if(blendstampfb.depthrb) { glDeleteRenderbuffers_(1, &blendstampfb.depthrb); blendstampfb.depthrb = 0; }
    blendstampfb.w = blendstampfb.h = 0;
}

// Renders the distance from the camera to the nearest world surface through each pixel of a blend stamp's brush, w by h
// pixels, the matrix mapping the brush's rectangle onto them; false if it can't. Every vertex array in the box is drawn,
// whether or not the camera's last frame found it visible.
bool renderblendstampdepth(const matrix4 &stampmatrix, const vec &camera, int w, int h, const ivec &bbmin, const ivec &bbmax, vector<float> &dists)
{
    GLuint &fbo = blendstampfb.fbo, &tex = blendstampfb.tex, &depthrb = blendstampfb.depthrb;
    int &fbow = blendstampfb.w, &fboh = blendstampfb.h;
    GLint oldfbo = 0, viewport[4];
    GLfloat clearcolor[4];
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &oldfbo);
    glGetIntegerv(GL_VIEWPORT, viewport);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, clearcolor);
    if(!fbo || w > fbow || h > fboh)
    {
        fbow = max(w, fbow);
        fboh = max(h, fboh);
        if(!fbo) { glGenFramebuffers_(1, &fbo); glGenTextures(1, &tex); glGenRenderbuffers_(1, &depthrb); }
        createtexture(tex, fbow, fboh, NULL, 3, 0, GL_R32F);
        glBindRenderbuffer_(GL_RENDERBUFFER, depthrb);
        glRenderbufferStorage_(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, fbow, fboh);
        glBindRenderbuffer_(GL_RENDERBUFFER, 0);
        glBindFramebuffer_(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D_(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        glFramebufferRenderbuffer_(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthrb);
        if(glCheckFramebufferStatus_(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            // drop it, or the next stamp would draw into it
            glBindFramebuffer_(GL_FRAMEBUFFER, oldfbo);
            cleanupblendstampdepth();
            return false;
        }
    }
    else glBindFramebuffer_(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, w, h);
    glClearColor(1e16f, 1e16f, 1e16f, 1e16f);
    glClearDepth(1);
    glDepthMask(GL_TRUE);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    GLboolean culling = glIsEnabled(GL_CULL_FACE), depthtest = glIsEnabled(GL_DEPTH_TEST), blending = glIsEnabled(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);

    SETSHADER(blendstampdepth);
    LOCALPARAM(stampmatrix, stampmatrix);
    LOCALPARAM(stampcamera, camera);
    gle::enablevertex();
    // all the geometry a line of sight stops at: opaque and alpha surfaces, then sky
    loopk(2)
    {
        vtxarray *prev = NULL;
        loopv(valist)
        {
            vtxarray *va = valist[i];
            if(!(k ? va->sky : va->tris + va->alphatris) || va->o.x + va->size <= bbmin.x || va->o.y + va->size <= bbmin.y || va->o.z + va->size <= bbmin.z ||
               va->o.x >= bbmax.x || va->o.y >= bbmax.y || va->o.z >= bbmax.z) continue;
            if(!prev || va->vbuf != prev->vbuf)
            {
                gle::bindvbo(va->vbuf);
                const vertex *ptr = 0;
                gle::vertexpointer(sizeof(vertex), ptr->pos.v);
            }
            gle::bindebo(k ? va->skybuf : va->ebuf);
            if(k) drawvaskytris(va);
            else drawvatris(va, 3*(va->tris + va->alphatris), 0);
            prev = va;
        }
    }
    gle::clearvbo();
    gle::clearebo();
    gle::disablevertex();

    dists.setsize(0);
    dists.pad(w*h);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, w, h, GL_RED, GL_FLOAT, dists.getbuf());

    if(culling) glEnable(GL_CULL_FACE);
    if(!depthtest) glDisable(GL_DEPTH_TEST);
    if(blending) glEnable(GL_BLEND);
    glClearColor(clearcolor[0], clearcolor[1], clearcolor[2], clearcolor[3]);
    glBindFramebuffer_(GL_FRAMEBUFFER, oldfbo);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    return true;
}

// draws the brush projected from the camera onto the geometry in the box: it lies in the plane given by axis, its corner
// at sgen.w and tgen.w along sgen and tgen, w by h units, and covers nothing more than reach behind that plane
void renderblendbrush(GLuint tex, const vec4 &axis, const vec4 &sgen, const vec4 &tgen, float w, float h, float reach, const ivec &bbmin, const ivec &bbmax)
{
    SETSHADER(blendbrush);

    gle::enablevertex();

    glDepthFunc(GL_LEQUAL);

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    glBindTexture(GL_TEXTURE_2D, tex);
    gle::color(blendbrushcolour, 0x40);

    LOCALPARAM(brushaxis, axis);
    LOCALPARAM(brushs, sgen);
    LOCALPARAM(brusht, tgen);
    LOCALPARAMF(brushsize, 1.0f/w, 1.0f/h, reach);

    vtxarray *prev = NULL;
    for(vtxarray *va = visibleva; va; va = va->next) if(va->texs && va->occluded < OCCLUDE_GEOM)
    {
        if(va->o.x + va->size <= bbmin.x || va->o.y + va->size <= bbmin.y || va->o.z + va->size <= bbmin.z ||
           va->o.x >= bbmax.x || va->o.y >= bbmax.y || va->o.z >= bbmax.z) continue;

        if(!prev || va->vbuf != prev->vbuf)
        {
            gle::bindvbo(va->vbuf);
            gle::bindebo(va->ebuf);
            const vertex *ptr = 0;
            gle::vertexpointer(sizeof(vertex), ptr->pos.v);
        }

        drawvatris(va, 3*va->tris, 0);
        xtravertsva += va->verts;

        prev = va;
    }

    glDisable(GL_BLEND);

    glDepthFunc(GL_LESS);

    gle::clearvbo();
    gle::clearebo();
    gle::disablevertex();
}

int calcbbsidemask(const ivec &bbmin, const ivec &bbmax, const vec &lightpos, float lightradius, float bias)
{
    vec pmin = vec(bbmin).sub(lightpos).div(lightradius), pmax = vec(bbmax).sub(lightpos).div(lightradius);
    int mask = 0x3F;
    float dp1 = pmax.x + pmax.y, dn1 = pmax.x - pmin.y, ap1 = fabs(dp1), an1 = fabs(dn1),
          dp2 = pmin.x + pmin.y, dn2 = pmin.x - pmax.y, ap2 = fabs(dp2), an2 = fabs(dn2);
    if(ap1 > bias*an1 && ap2 > bias*an2)
        mask &= (3<<4)
            | (dp1 >= 0 ? (1<<0)|(1<<2) : (2<<0)|(2<<2))
            | (dp2 >= 0 ? (1<<0)|(1<<2) : (2<<0)|(2<<2));
    if(an1 > bias*ap1 && an2 > bias*ap2)
        mask &= (3<<4)
            | (dn1 >= 0 ? (1<<0)|(2<<2) : (2<<0)|(1<<2))
            | (dn2 >= 0 ? (1<<0)|(2<<2) : (2<<0)|(1<<2));

    dp1 = pmax.y + pmax.z, dn1 = pmax.y - pmin.z, ap1 = fabs(dp1), an1 = fabs(dn1),
    dp2 = pmin.y + pmin.z, dn2 = pmin.y - pmax.z, ap2 = fabs(dp2), an2 = fabs(dn2);
    if(ap1 > bias*an1 && ap2 > bias*an2)
        mask &= (3<<0)
            | (dp1 >= 0 ? (1<<2)|(1<<4) : (2<<2)|(2<<4))
            | (dp2 >= 0 ? (1<<2)|(1<<4) : (2<<2)|(2<<4));
    if(an1 > bias*ap1 && an2 > bias*ap2)
        mask &= (3<<0)
            | (dn1 >= 0 ? (1<<2)|(2<<4) : (2<<2)|(1<<4))
            | (dn2 >= 0 ? (1<<2)|(2<<4) : (2<<2)|(1<<4));

    dp1 = pmax.z + pmax.x, dn1 = pmax.z - pmin.x, ap1 = fabs(dp1), an1 = fabs(dn1),
    dp2 = pmin.z + pmin.x, dn2 = pmin.z - pmax.x, ap2 = fabs(dp2), an2 = fabs(dn2);
    if(ap1 > bias*an1 && ap2 > bias*an2)
        mask &= (3<<2)
            | (dp1 >= 0 ? (1<<4)|(1<<0) : (2<<4)|(2<<0))
            | (dp2 >= 0 ? (1<<4)|(1<<0) : (2<<4)|(2<<0));
    if(an1 > bias*ap1 && an2 > bias*ap2)
        mask &= (3<<2)
            | (dn1 >= 0 ? (1<<4)|(2<<0) : (2<<4)|(1<<0))
            | (dn2 >= 0 ? (1<<4)|(2<<0) : (2<<4)|(1<<0));

    return mask;
}

int calcspheresidemask(const vec &p, float radius, float bias)
{
    // p is in the cubemap's local coordinate system
    // bias = border/(size - border)
    float dxyp = p.x + p.y, dxyn = p.x - p.y, axyp = fabs(dxyp), axyn = fabs(dxyn),
          dyzp = p.y + p.z, dyzn = p.y - p.z, ayzp = fabs(dyzp), ayzn = fabs(dyzn),
          dzxp = p.z + p.x, dzxn = p.z - p.x, azxp = fabs(dzxp), azxn = fabs(dzxn);
    int mask = 0x3F;
    radius *= SQRT2;
    if(axyp > bias*axyn + radius) mask &= dxyp < 0 ? ~((1<<0)|(1<<2)) : ~((2<<0)|(2<<2));
    if(axyn > bias*axyp + radius) mask &= dxyn < 0 ? ~((1<<0)|(2<<2)) : ~((2<<0)|(1<<2));
    if(ayzp > bias*ayzn + radius) mask &= dyzp < 0 ? ~((1<<2)|(1<<4)) : ~((2<<2)|(2<<4));
    if(ayzn > bias*ayzp + radius) mask &= dyzn < 0 ? ~((1<<2)|(2<<4)) : ~((2<<2)|(1<<4));
    if(azxp > bias*azxn + radius) mask &= dzxp < 0 ? ~((1<<4)|(1<<0)) : ~((2<<4)|(2<<0));
    if(azxn > bias*azxp + radius) mask &= dzxn < 0 ? ~((1<<4)|(2<<0)) : ~((2<<4)|(1<<0));
    return mask;
}

int calctrisidemask(const vec &p1, const vec &p2, const vec &p3, float bias)
{
    // p1, p2, p3 are in the cubemap's local coordinate system
    // bias = border/(size - border)
    int mask = 0x3F;
    float dp1 = p1.x + p1.y, dn1 = p1.x - p1.y, ap1 = fabs(dp1), an1 = fabs(dn1),
          dp2 = p2.x + p2.y, dn2 = p2.x - p2.y, ap2 = fabs(dp2), an2 = fabs(dn2),
          dp3 = p3.x + p3.y, dn3 = p3.x - p3.y, ap3 = fabs(dp3), an3 = fabs(dn3);
    if(ap1 > bias*an1 && ap2 > bias*an2 && ap3 > bias*an3)
        mask &= (3<<4)
            | (dp1 >= 0 ? (1<<0)|(1<<2) : (2<<0)|(2<<2))
            | (dp2 >= 0 ? (1<<0)|(1<<2) : (2<<0)|(2<<2))
            | (dp3 >= 0 ? (1<<0)|(1<<2) : (2<<0)|(2<<2));
    if(an1 > bias*ap1 && an2 > bias*ap2 && an3 > bias*ap3)
        mask &= (3<<4)
            | (dn1 >= 0 ? (1<<0)|(2<<2) : (2<<0)|(1<<2))
            | (dn2 >= 0 ? (1<<0)|(2<<2) : (2<<0)|(1<<2))
            | (dn3 >= 0 ? (1<<0)|(2<<2) : (2<<0)|(1<<2));

    dp1 = p1.y + p1.z, dn1 = p1.y - p1.z, ap1 = fabs(dp1), an1 = fabs(dn1),
    dp2 = p2.y + p2.z, dn2 = p2.y - p2.z, ap2 = fabs(dp2), an2 = fabs(dn2),
    dp3 = p3.y + p3.z, dn3 = p3.y - p3.z, ap3 = fabs(dp3), an3 = fabs(dn3);
    if(ap1 > bias*an1 && ap2 > bias*an2 && ap3 > bias*an3)
        mask &= (3<<0)
            | (dp1 >= 0 ? (1<<2)|(1<<4) : (2<<2)|(2<<4))
            | (dp2 >= 0 ? (1<<2)|(1<<4) : (2<<2)|(2<<4))
            | (dp3 >= 0 ? (1<<2)|(1<<4) : (2<<2)|(2<<4));
    if(an1 > bias*ap1 && an2 > bias*ap2 && an3 > bias*ap3)
        mask &= (3<<0)
            | (dn1 >= 0 ? (1<<2)|(2<<4) : (2<<2)|(1<<4))
            | (dn2 >= 0 ? (1<<2)|(2<<4) : (2<<2)|(1<<4))
            | (dn3 >= 0 ? (1<<2)|(2<<4) : (2<<2)|(1<<4));

    dp1 = p1.z + p1.x, dn1 = p1.z - p1.x, ap1 = fabs(dp1), an1 = fabs(dn1),
    dp2 = p2.z + p2.x, dn2 = p2.z - p2.x, ap2 = fabs(dp2), an2 = fabs(dn2),
    dp3 = p3.z + p3.x, dn3 = p3.z - p3.x, ap3 = fabs(dp3), an3 = fabs(dn3);
    if(ap1 > bias*an1 && ap2 > bias*an2 && ap3 > bias*an3)
        mask &= (3<<2)
            | (dp1 >= 0 ? (1<<4)|(1<<0) : (2<<4)|(2<<0))
            | (dp2 >= 0 ? (1<<4)|(1<<0) : (2<<4)|(2<<0))
            | (dp3 >= 0 ? (1<<4)|(1<<0) : (2<<4)|(2<<0));
    if(an1 > bias*ap1 && an2 > bias*ap2 && an3 > bias*ap3)
        mask &= (3<<2)
            | (dn1 >= 0 ? (1<<4)|(2<<0) : (2<<4)|(1<<0))
            | (dn2 >= 0 ? (1<<4)|(2<<0) : (2<<4)|(1<<0))
            | (dn3 >= 0 ? (1<<4)|(2<<0) : (2<<4)|(1<<0));

    return mask;
}


int cullfrustumsides(const vec &lightpos, float lightradius, float size, float border)
{
    int sides = 0x3F, masks[6] = { 3<<4, 3<<4, 3<<0, 3<<0, 3<<2, 3<<2 };
    float scale = (size - 2*border)/size, bias = border / (float)(size - border);
    // check if cone enclosing side would cross frustum plane
    scale = 2 / (scale*scale + 2);
    loopi(5) if(vfcP[i].dist(lightpos) <= -0.03125f)
    {
        vec n = vec(vfcP[i]).div(lightradius);
        float len = scale*n.squaredlen();
        if(n.x*n.x > len) sides &= n.x < 0 ? ~(1<<0) : ~(2 << 0);
        if(n.y*n.y > len) sides &= n.y < 0 ? ~(1<<2) : ~(2 << 2);
        if(n.z*n.z > len) sides &= n.z < 0 ? ~(1<<4) : ~(2 << 4);
    }
    if (vfcP[4].dist(lightpos) >= vfcDfog + 0.03125f)
    {
        vec n = vec(vfcP[4]).div(lightradius);
        float len = scale*n.squaredlen();
        if(n.x*n.x > len) sides &= n.x >= 0 ? ~(1<<0) : ~(2 << 0);
        if(n.y*n.y > len) sides &= n.y >= 0 ? ~(1<<2) : ~(2 << 2);
        if(n.z*n.z > len) sides &= n.z >= 0 ? ~(1<<4) : ~(2 << 4);
    }
    // this next test usually clips off more sides than the former, but occasionally clips fewer/different ones, so do both and combine results
    // check if frustum corners/origin cross plane sides
    // infinite version, assumes frustum corners merely give direction and extend to infinite distance
    vec p = vec(camera1->o).sub(lightpos).div(lightradius);
    float dp = p.x + p.y, dn = p.x - p.y, ap = fabs(dp), an = fabs(dn);
    masks[0] |= ap <= bias*an ? 0x3F : (dp >= 0 ? (1<<0)|(1<<2) : (2<<0)|(2<<2));
    masks[1] |= an <= bias*ap ? 0x3F : (dn >= 0 ? (1<<0)|(2<<2) : (2<<0)|(1<<2));
    dp = p.y + p.z, dn = p.y - p.z, ap = fabs(dp), an = fabs(dn);
    masks[2] |= ap <= bias*an ? 0x3F : (dp >= 0 ? (1<<2)|(1<<4) : (2<<2)|(2<<4));
    masks[3] |= an <= bias*ap ? 0x3F : (dn >= 0 ? (1<<2)|(2<<4) : (2<<2)|(1<<4));
    dp = p.z + p.x, dn = p.z - p.x, ap = fabs(dp), an = fabs(dn);
    masks[4] |= ap <= bias*an ? 0x3F : (dp >= 0 ? (1<<4)|(1<<0) : (2<<4)|(2<<0));
    masks[5] |= an <= bias*ap ? 0x3F : (dn >= 0 ? (1<<4)|(2<<0) : (2<<4)|(1<<0));
    loopi(4)
    {
        vec n;
        switch(i)
        {
            case 0: n.cross(vfcP[0], vfcP[2]); break;
            case 1: n.cross(vfcP[3], vfcP[0]); break;
            case 2: n.cross(vfcP[2], vfcP[1]); break;
            case 3: n.cross(vfcP[1], vfcP[3]); break;
        }
        dp = n.x + n.y, dn = n.x - n.y, ap = fabs(dp), an = fabs(dn);
        if(ap > 0) masks[0] |= dp >= 0 ? (1<<0)|(1<<2) : (2<<0)|(2<<2);
        if(an > 0) masks[1] |= dn >= 0 ? (1<<0)|(2<<2) : (2<<0)|(1<<2);
        dp = n.y + n.z, dn = n.y - n.z, ap = fabs(dp), an = fabs(dn);
        if(ap > 0) masks[2] |= dp >= 0 ? (1<<2)|(1<<4) : (2<<2)|(2<<4);
        if(an > 0) masks[3] |= dn >= 0 ? (1<<2)|(2<<4) : (2<<2)|(1<<4);
        dp = n.z + n.x, dn = n.z - n.x, ap = fabs(dp), an = fabs(dn);
        if(ap > 0) masks[4] |= dp >= 0 ? (1<<4)|(1<<0) : (2<<4)|(2<<0);
        if(an > 0) masks[5] |= dn >= 0 ? (1<<4)|(2<<0) : (2<<4)|(1<<0);
    }
    return sides & masks[0] & masks[1] & masks[2] & masks[3] & masks[4] & masks[5];
}

VAR(0, smbbcull, 0, 1, 1);
VAR(0, smdistcull, 0, 1, 1);
VAR(0, smnodraw, 0, 0, 1);

vec shadoworigin(0, 0, 0), shadowdir(0, 0, 0);
float shadowradius = 0, shadowbias = 0;
int shadowside = 0, shadowspot = 0, shadowtransparent = 0;

vtxarray *shadowva = NULL;

static inline void addshadowva(vtxarray *va, float dist)
{
    va->rdistance = int(dist);

    int hash = clamp(int(dist*VASORTSIZE/shadowradius), 0, VASORTSIZE-1);
    vtxarray **prev = &vasort[hash], *cur = vasort[hash];

    while(cur && va->rdistance > cur->rdistance)
    {
        prev = &cur->rnext;
        cur = cur->rnext;
    }

    va->rnext = cur;
    *prev = va;
}

void sortshadowvas()
{
    shadowva = NULL;
    vtxarray **last = &shadowva;
    loopi(VASORTSIZE) if(vasort[i])
    {
        vtxarray *va = vasort[i];
        *last = va;
        while(va->rnext) va = va->rnext;
        last = &va->rnext;
    }
}

static inline void getshadowvabb(vtxarray &v, ivec &bbmin, ivec &bbmax, bool transparent = false)
{
    if(v.children.length() || v.mapmodels.length()) { bbmin = v.bbmin; bbmax = v.bbmax; }
    else { bbmin = v.geommin; bbmax = v.geommax; }
    if(transparent && v.alphatris) { bbmin.min(v.alphamin); bbmax.max(v.alphamax); }
}

void findshadowvas(vector<vtxarray *> &vas, bool transparent)
{
    loopv(vas)
    {
        vtxarray &v = *vas[i];
        float dist = vadist(&v, shadoworigin);
        if(dist < shadowradius || !smdistcull)
        {
            ivec bbmin, bbmax;
            getshadowvabb(v, bbmin, bbmax, transparent);
            v.shadowmask = !smbbcull ? 0x3F : calcbbsidemask(bbmin, bbmax, shadoworigin, shadowradius, shadowbias);
            if(transparent)
            {
                if(v.alphatris)
                {
                    v.shadowtransparent = v.shadowmask & calcbbsidemask(v.alphamin, v.alphamax, shadoworigin, shadowradius, shadowbias);
                    shadowtransparent |= v.shadowtransparent;
                }
                else v.shadowtransparent = 0;
            }
            addshadowva(&v, dist);
            if(v.children.length()) findshadowvas(v.children, transparent);
        }
    }
}

void findcsmshadowvas(vector<vtxarray *> &vas, bool transparent)
{
    loopv(vas)
    {
        vtxarray &v = *vas[i];
        ivec bbmin, bbmax;
        getshadowvabb(v, bbmin, bbmax, transparent);
        v.shadowmask = calcbbcsmsplits(bbmin, bbmax);
        if(v.shadowmask)
        {
            if(transparent)
            {
                if(v.alphatris)
                {
                    v.shadowtransparent = v.shadowmask & calcbbcsmsplits(v.alphamin, v.alphamax);
                    shadowtransparent |= v.shadowtransparent;
                }
                else v.shadowtransparent = 0;
            }
            float dist = shadowdir.project_bb(bbmin, bbmax) - shadowbias;
            addshadowva(&v, dist);
            if(v.children.length()) findcsmshadowvas(v.children, transparent);
        }
    }
}

void findrsmshadowvas(vector<vtxarray *> &vas)
{
    loopv(vas)
    {
        vtxarray &v = *vas[i];
        ivec bbmin, bbmax;
        getshadowvabb(v, bbmin, bbmax);
        v.shadowmask = calcbbrsmsplits(bbmin, bbmax);
        if(v.shadowmask)
        {
            float dist = shadowdir.project_bb(bbmin, bbmax) - shadowbias;
            addshadowva(&v, dist);
            if(v.children.length()) findrsmshadowvas(v.children);
        }
    }
}

void findspotshadowvas(vector<vtxarray *> &vas, bool transparent)
{
    loopv(vas)
    {
        vtxarray &v = *vas[i];
        float dist = vadist(&v, shadoworigin);
        if(dist < shadowradius || !smdistcull)
        {
            ivec bbmin, bbmax;
            getshadowvabb(v, bbmin, bbmax, transparent);
            bool insidespot = bbinsidespot(shadoworigin, shadowdir, shadowspot, bbmin, bbmax);
            v.shadowmask = !smbbcull || insidespot ? 1 : 0;
            if(transparent)
            {
                if(v.alphatris)
                {
                    v.shadowtransparent = v.shadowmask && bbinsidespot(shadoworigin, shadowdir, shadowspot, v.alphamin, v.alphamax) ? 1 : 0;
                    shadowtransparent |= v.shadowtransparent;
                }
                else v.shadowtransparent = 0;
            }
            addshadowva(&v, dist);
            if(v.children.length()) findspotshadowvas(v.children, transparent);
        }
    }
}

void findshadowvas(bool transparent)
{
    shadowtransparent = 0;
    memclear(vasort);
    switch(shadowmapping)
    {
        case SM_REFLECT: findrsmshadowvas(varoot); break;
        case SM_CUBEMAP: findshadowvas(varoot, transparent); break;
        case SM_CASCADE: findcsmshadowvas(varoot, transparent); break;
        case SM_SPOT: findspotshadowvas(varoot, transparent); break;
    }
    sortshadowvas();
}

static int shadowworldsides = -1; // the sides shadowsides holds for the world's draws, which the models' draws change too

// sets shadowsides to the sides of a point light's shadow, or the sun's cascade splits, a world draw goes into, where they differ from the last draw's, returning how many there are
static inline int setshadowworldsides(int sides)
{
    if(sides != shadowworldsides)
    {
        shadowworldsides = sides;
        int packed = 0, n = 0;
        loopk(8) if(sides&(1<<k)) packed |= k<<(3*n++);
        GLOBALPARAMI(shadowsides, packed);
        Shader::lastshader->flushparams();
    }
    return POPCOUNT(sides);
}

// with sides, draws into all those sides of a point light's shadow, or the sun's cascade splits, at once, an instance for each, where the shader places each in its tile
static inline void drawshadowtris(GLsizei numindices, const GLvoid *indices, ushort minvert, ushort maxvert, int sides)
{
    int count = sides ? setshadowworldsides(sides) : 1;
    if(count > 1)
    {
        glDrawElementsInstanced_(GL_TRIANGLES, numindices, GL_UNSIGNED_SHORT, indices, count);
        glde++;
    }
    else drawtris(numindices, indices, minvert, maxvert);
}

// with sides, draws into all those sides of a point light's shadow, which must cull the same way, or the sun's cascade splits, that each vertex array is in at once, otherwise into shadowside
void rendershadowmapworld(int sides)
{
    SETSHADER(smworld);
    shadowworldsides = -1;
    int mask = sides ? sides : 1<<shadowside;

    gle::enablevertex();

    vtxarray *prev = NULL;
    for(vtxarray *va = shadowva; va; va = va->rnext) if(va->tris && va->shadowmask&mask)
    {
        if(!prev || va->vbuf != prev->vbuf)
        {
            gle::bindvbo(va->vbuf);
            gle::bindebo(va->ebuf);
            const vertex *ptr = 0;
            gle::vertexpointer(sizeof(vertex), ptr->pos.v);
        }

        if(!smnodraw) drawshadowtris(3*va->tris, (ushort *)0 + va->eoffset, va->minvert, va->maxvert, sides ? va->shadowmask&sides : 0);
        xtravertsva += va->verts;

        prev = va;
    }

    if(getskyshadow())
    {
        prev = NULL;
        for(vtxarray *va = shadowva; va; va = va->rnext) if(va->sky && va->shadowmask&mask)
        {
            if(!prev || va->vbuf != prev->vbuf)
            {
                gle::bindvbo(va->vbuf);
                gle::bindebo(va->skybuf);
                const vertex *ptr = 0;
                gle::vertexpointer(sizeof(vertex), ptr->pos.v);
            }

            if(!smnodraw) drawshadowtris(va->sky, (ushort *)0 + va->skyoffset, va->minvert, va->maxvert, sides ? va->shadowmask&sides : 0);
            xtravertsva += va->sky/3;

            prev = va;
        }
    }

    gle::clearvbo();
    gle::clearebo();
    gle::disablevertex();
}

static octaentities *shadowmms = NULL;
static vector<int> shadowmmlist; // the map models of every node in shadowmms, one after another, so gathering them doesn't wait on each node in turn

#define SHADOWMMNODEAHEAD 4 // nodes ahead in a vertex array whose boxes are asked for

static inline void addshadowmm(octaentities *oe, octaentities **&lastmms)
{
    switch(shadowmapping)
    {
        case SM_REFLECT:
            break;
        case SM_CASCADE:
            if(!calcbbcsmsplits(oe->bbmin, oe->bbmax))
                return;
            break;
        case SM_CUBEMAP:
            if(smdistcull && shadoworigin.dist_to_bb(oe->bbmin, oe->bbmax) >= shadowradius)
                return;
            break;
        case SM_SPOT:
            if(smdistcull && shadoworigin.dist_to_bb(oe->bbmin, oe->bbmax) >= shadowradius)
                return;
            if(smbbcull && !bbinsidespot(shadoworigin, shadowdir, shadowspot, oe->bbmin, oe->bbmax))
                return;
            break;
    }
    oe->rnext = NULL;
    *lastmms = oe;
    lastmms = &oe->rnext;
    shadowmmlist.put(oe->mapmodels.getbuf(), oe->mapmodels.length());
}

void findshadowmms()
{
    shadowmms = NULL;
    shadowmmlist.setsize(0);
    octaentities **lastmms = &shadowmms;
    for(vtxarray *va = shadowva; va; va = va->rnext) loopvj(va->mapmodels)
    {
        if(j + SHADOWMMNODEAHEAD < va->mapmodels.length()) // each node is its own allocation, its box near its end
        {
            const char *ahead = (const char *)va->mapmodels[j + SHADOWMMNODEAHEAD];
            PREFETCH(ahead);
            PREFETCH(ahead + sizeof(octaentities) - 1);
        }
        addshadowmm(va->mapmodels[j], lastmms);
    }
    if(shadowmapping != SM_REFLECT) loopv(edgemms) addshadowmm(edgemms[i], lastmms); // light only bounces within the world
}

// what every light's shadow takes of each map model: the compact part each light reads for every map model in it,
// kept together so walking them stays in cache, and the state only the ones it batches are given;
// held across frames for map models that can't change during play, and worked out again each view for the rest
struct shadowmapmodel
{
    vec center, o;
    float radius, lodscale;
    float maxdist; // the squared distance from the camera it casts a shadow to, or 0 for any
    model *m; // NULL where it casts no shadow
    int gen; // the view it was worked out for, or where it's fixed, the epoch
    int stamp; // the last light that batched it, as a map model can be in more than one node
    int flags; // its EF_NOSHADOW, EF_NOVIS and EF_SHADOWMESH
    bool nolod, fixed;
    uchar bits; // its SHADOWMM_ flags, for drawing its shadow without its state

    shadowmapmodel() : m(NULL), gen(-1), stamp(-1), fixed(false) {}
};
static vector<shadowmapmodel> shadowmapmodels;
static vector<entmodelstate> shadowmapmodelstates;
static vector<uchar> shadowmapmodellinked; // linked map models can be triggered
static int shadowmapmodelstamp = 0, shadowmapmodelepoch = 0, shadowmapmodellinkepoch = -1;

static vector<int> mapmodelholds; // for each entity, the epoch it was checked in, shifted up a bit, with the bit set where its records can be held

void changedmapmodels(int ent)
{
    if(ent < 0) shadowmapmodelepoch++;
    else
    {
        if(shadowmapmodels.inrange(ent)) shadowmapmodels[ent].gen = -1;
        if(mapmodelholds.inrange(ent)) mapmodelholds[ent] = -1;
        forgetmapmodelrecords(ent);
    }
}

// what of a map model may change during play, without the map being edited or reloaded
static bool shadowmapmodelchanges(const extentity &e, int n)
{
    if(editmode || drawtex || e.lastemit || e.dynamic() || shadowmapmodellinked[n]) return true; // views like the minimap colour some palettes differently
    if(e.attrs[10] || e.attrs[11] || e.attrs[12]) return true; // spins with the time
    if(!e.attrs[8] && e.attrs[9] > 0) return true; // the rainbow palettes pulse
    if(e.attrs[8] == 3) return true; // world colours follow the world colour entities and the darkness every frame
    return false;
}

// notices the settings what's held depends on changing, and works out which map models are linked once for each epoch
void updatemapmodelholds()
{
    const vector<extentity *> &ents = entities::getents();
    static int lasteditmode = -1, lastanimoverride = 0, lastshadowdist = -1, lastfullbright = -1, lastwindmodels = -1;
    static float lastshadowdistfactor = -1;
    if(editmode != lasteditmode || mmanimoverride != lastanimoverride || mmshadowdist != lastshadowdist || mmshadowdistfactor != lastshadowdistfactor || fullbrightmodels != lastfullbright || windmodels != lastwindmodels)
    {
        lasteditmode = editmode;
        lastanimoverride = mmanimoverride;
        lastshadowdist = mmshadowdist;
        lastshadowdistfactor = mmshadowdistfactor;
        lastfullbright = fullbrightmodels;
        lastwindmodels = windmodels;
        changedmapmodels();
    }
    if(shadowmapmodellinkepoch != shadowmapmodelepoch || shadowmapmodellinked.length() < ents.length())
    {
        shadowmapmodellinkepoch = shadowmapmodelepoch;
        shadowmapmodellinked.setsize(0);
        loopv(ents) shadowmapmodellinked.add(0);
        loopv(ents) if(!ents[i]->links.empty())
        {
            shadowmapmodellinked[i] = 1;
            loopvj(ents[i]->links) if(shadowmapmodellinked.inrange(ents[i]->links[j])) shadowmapmodellinked[ents[i]->links[j]] = 1;
        }
    }
}

// the epoch a map model's records can be held through, or -1 where they may change during play
int mapmodelhold(int n)
{
    if(drawtex) return -1; // views like the minimap colour some palettes differently
    const vector<extentity *> &ents = entities::getents();
    if(!ents.inrange(n) || !shadowmapmodellinked.inrange(n)) return -1;
    while(mapmodelholds.length() <= n) mapmodelholds.add(-1);
    int &h = mapmodelholds[n];
    if(h < 0 || (h>>1) != shadowmapmodelepoch) h = (shadowmapmodelepoch<<1) | (shadowmapmodelchanges(*ents[n], n) ? 0 : 1);
    return h&1 ? shadowmapmodelepoch : -1;
}

const entmodelstate &getshadowmapmodelstate(int n) { return shadowmapmodelstates[n]; }

static shadowmapmodel &getshadowmapmodel(const vector<extentity *> &ents, int n)
{
    shadowmapmodel &s = shadowmapmodels[n];
    if(s.fixed ? s.gen == shadowmapmodelepoch : s.gen == modelbatchgen) return s;
    extentity &e = *ents[n];
    s.fixed = !shadowmapmodelchanges(e, n);
    s.gen = s.fixed ? shadowmapmodelepoch : modelbatchgen;
    s.m = NULL;
    if(!mapmodelvisible(e, n) || mapmodeltransparent(e)) return s; // the distance it casts a shadow to is checked for each light, as the camera moves
    entmodelstate &state = shadowmapmodelstates[n];
    state = entmodelstate();
    state.o = e.o;
    state.flags = MDL_CULL_VFC|MDL_CULL_SIZE;
    getmapmodelstate(e, state);
    state.color.a = 1;
    s.m = prepmapmodel(e.attrs[0], state);
    s.center = state.center;
    s.radius = state.radius;
    s.lodscale = state.lodscale;
    s.nolod = (state.flags&MDL_NOLOD) != 0;
    s.flags = e.flags&(EF_NOSHADOW|EF_NOVIS|EF_SHADOWMESH);
    s.bits = 0;
    if(state.flags&MDL_FORCEDYNAMIC) s.bits |= SHADOWMM_FORCEDYNAMIC;
    if(state.flags&MDL_STATICSHADOW) s.bits |= SHADOWMM_STATICSHADOW;
    if(state.windscale > 0) s.bits |= SHADOWMM_WINDY;
    if(state.anim&(ANIM_RAGDOLL|ANIM_NORENDER) || state.flags&MDL_CULL_QUERY) s.bits |= SHADOWMM_NOINSTANCE;
    if(mdlmirrored(state.flags)) s.bits |= SHADOWMM_MIRRORED;
    s.o = e.o;
    if(s.m)
    {
        mapmodelinfo &mmi = mapmodels[e.attrs[0]];
        float maxdist = mmshadowmaxdist(e, mmi.m ? mmi.m : s.m);
        s.maxdist = maxdist*maxdist;
    }
    return s;
}

#define SHADOWMMPREFETCHAHEAD 16 // map models ahead whose records are asked for, as they're in entity order rather than the order the nodes list them in

void batchshadowmapmodels(bool skipmesh)
{
    if(!shadowmms) return;
    int nflags = EF_NOVIS|EF_NOSHADOW;
    if(skipmesh) nflags |= EF_SHADOWMESH;
    const vector<extentity *> &ents = entities::getents();
    while(shadowmapmodels.length() < ents.length()) shadowmapmodels.add();
    while(shadowmapmodelstates.length() < ents.length()) shadowmapmodelstates.add();
    updatemapmodelholds();
    int stamp = ++shadowmapmodelstamp;
    loopv(shadowmmlist)
    {
        if(i + SHADOWMMPREFETCHAHEAD < shadowmmlist.length()) PREFETCH(&shadowmapmodels[shadowmmlist[i + SHADOWMMPREFETCHAHEAD]]);
        int n = shadowmmlist[i];
        shadowmapmodel &s = getshadowmapmodel(ents, n);
        if(!s.m || s.flags&nflags || s.stamp == stamp) continue;
        s.stamp = stamp;
        if(s.maxdist > 0 && camera1->o.squaredist(s.o) > s.maxdist) continue;
        int visible = 0;
        model *m = shadowmapmodellod(s.m, s.center, s.radius, s.lodscale, s.nolod, visible, n);
        if(m) addshadowmapmodel(m, n, visible, s.o, s.radius, s.bits);
    }
}

VAR(0, oqdist, 0, 256, 1024);

struct renderstate
{
    bool colormask, depthmask;
    int alphaing;
    bool shadowing;
    GLuint vbuf;
    bool vattribs, vquery;
    vec colorscale;
    float alphascale;
    float shadowopacity;
    float refractscale;
    vec refractcolor;
    float aspect;
    bool blend;
    bool blendbound;
    int globals, tmu;
    GLuint textures[TEX_MAX];
    Slot *slot, *texgenslot;
    VSlot *vslot, *texgenvslot;
    vec2 texgenscroll;
    int texgenorient, texgenmillis, layer;
    bool touchblendlayer, touching;

    renderstate() : colormask(true), depthmask(true), alphaing(0), shadowing(false), vbuf(0), vattribs(false), vquery(false), colorscale(1, 1, 1), alphascale(0), shadowopacity(-1), refractscale(0), refractcolor(1, 1, 1), aspect(1), blend(false), blendbound(false), globals(-1), tmu(-1), slot(NULL), texgenslot(NULL), vslot(NULL), texgenvslot(NULL), texgenscroll(0, 0), texgenorient(-1), texgenmillis(lastmillis), layer(-1), touchblendlayer(false), touching(false)
    {
        loopk(TEX_MAX) textures[k] = 0;
    }
};

static inline void disablevbuf(renderstate &cur)
{
    gle::clearvbo();
    gle::clearebo();
    cur.vbuf = 0;
}

static inline void enablevquery(renderstate &cur)
{
    if(cur.colormask) { cur.colormask = false; glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE); }
    if(cur.depthmask) { cur.depthmask = false; glDepthMask(GL_FALSE); }
    startbb(false);
    cur.vquery = true;
}

static inline void disablevquery(renderstate &cur)
{
    endbb(false);
    cur.vquery = false;
}

static void renderquery(renderstate &cur, occludequery *query, vtxarray *va, bool full = true)
{
    if(!cur.vquery) enablevquery(cur);

    startquery(query);

    if(full) drawbb(ivec(va->bbmin).sub(1), ivec(va->bbmax).sub(va->bbmin).add(2));
    else drawbb(va->geommin, ivec(va->geommax).sub(va->geommin));

    endquery(query);
}

enum
{
    RENDERPASS_GBUFFER = 0,
    RENDERPASS_Z,
    RENDERPASS_CAUSTICS,
    RENDERPASS_GBUFFER_BLEND,
    RENDERPASS_SMALPHA,
    RENDERPASS_RSM,
    RENDERPASS_RSM_BLEND
};

struct geombatch
{
    const elementset &es;
    VSlot &vslot;
    int offset;
    vtxarray *va;
    int next, batch;

    geombatch(const elementset &es, int offset, vtxarray *va)
      : es(es), vslot(lookupvslot(es.texture)), offset(offset), va(va),
        next(-1), batch(-1)
    {}

    int compare(const geombatch &b) const
    {
        if(va->vbuf < b.va->vbuf) return -1;
        if(va->vbuf > b.va->vbuf) return 1;
        if(es.layer&LAYER_BOTTOM)
        {
            if(!(b.es.layer&LAYER_BOTTOM)) return 1;
        }
        else if(b.es.layer&LAYER_BOTTOM) return -1;
        if(vslot.slot->shader < b.vslot.slot->shader) return -1;
        if(vslot.slot->shader > b.vslot.slot->shader) return 1;
        if(es.texture < b.es.texture) return -1;
        if(es.texture > b.es.texture) return 1;
        if(es.envmap < b.es.envmap) return -1;
        if(es.envmap > b.es.envmap) return 1;
        if(vslot.slot->params.length() < b.vslot.slot->params.length()) return -1;
        if(vslot.slot->params.length() > b.vslot.slot->params.length()) return 1;
        if(es.orient < b.es.orient) return -1;
        if(es.orient > b.es.orient) return 1;
        return 0;
    }
};

static vector<geombatch> geombatches;
static int firstbatch = -1, numbatches = 0;

static void mergetexs(renderstate &cur, vtxarray *va, elementset *texs = NULL, int numtexs = 0, int offset = 0)
{
    if(!texs)
    {
        texs = va->texelems;
        numtexs = va->texs;
        if(cur.alphaing)
        {
            texs += va->texs + va->blends;
            offset += 3*(va->tris + va->blendtris);
            numtexs = va->alphaback;
            if(cur.alphaing > 1) numtexs += va->alphafront + va->refract;
        }
    }

    if(firstbatch < 0)
    {
        firstbatch = geombatches.length();
        numbatches = numtexs;
        loopi(numtexs-1)
        {
            geombatches.add(geombatch(texs[i], offset, va)).next = i+1;
            offset += texs[i].length;
        }
        geombatches.add(geombatch(texs[numtexs-1], offset, va));
        return;
    }

    int prevbatch = -1, curbatch = firstbatch, curtex = 0;
    do
    {
        geombatch &b = geombatches.add(geombatch(texs[curtex], offset, va));
        offset += texs[curtex].length;

        int dir = -1;
        while(curbatch >= 0)
        {
            dir = b.compare(geombatches[curbatch]);
            if(dir <= 0) break;
            prevbatch = curbatch;
            curbatch = geombatches[curbatch].next;
        }
        if(!dir)
        {
            int last = curbatch, next;
            for(;;)
            {
                next = geombatches[last].batch;
                if(next < 0) break;
                last = next;
            }
            if(last==curbatch)
            {
                b.batch = curbatch;
                b.next = geombatches[curbatch].next;
                if(prevbatch < 0) firstbatch = geombatches.length()-1;
                else geombatches[prevbatch].next = geombatches.length()-1;
                curbatch = geombatches.length()-1;
            }
            else
            {
                b.batch = next;
                geombatches[last].batch = geombatches.length()-1;
            }
        }
        else
        {
            numbatches++;
            b.next = curbatch;
            if(prevbatch < 0) firstbatch = geombatches.length()-1;
            else geombatches[prevbatch].next = geombatches.length()-1;
            prevbatch = geombatches.length()-1;
        }
    }
    while(++curtex < numtexs);
}

static inline void enablevattribs(renderstate &cur, bool all = true)
{
    gle::enablevertex();
    if(all)
    {
        gle::enabletexcoord0();
        gle::enablenormal();
        gle::enabletangent();
    }
    cur.vattribs = true;
}

static inline void disablevattribs(renderstate &cur, bool all = true)
{
    gle::disablevertex();
    if(all)
    {
        gle::disabletexcoord0();
        gle::disablenormal();
        gle::disabletangent();
    }
    cur.vattribs = false;
}

static void changevbuf(renderstate &cur, int pass, vtxarray *va)
{
    gle::bindvbo(va->vbuf);
    gle::bindebo(va->ebuf);
    cur.vbuf = va->vbuf;

    vertex *vdata = (vertex *)0;
    gle::vertexpointer(sizeof(vertex), vdata->pos.v);

    if(pass==RENDERPASS_GBUFFER || pass==RENDERPASS_RSM || pass==RENDERPASS_SMALPHA)
    {
        gle::normalpointer(sizeof(vertex), vdata->norm.v, GL_BYTE);
        gle::texcoord0pointer(sizeof(vertex), vdata->tc.v, GL_FLOAT, 3); // z is the orientation of blended faces
        gle::tangentpointer(sizeof(vertex), vdata->tangent.v, GL_BYTE);
    }
}

static void changebatchtmus(renderstate &cur, int pass, geombatch &b)
{
    if(b.vslot.slot->shader && b.vslot.slot->shader->type&SHADER_ENVMAP && b.es.envmap!=EMID_CUSTOM)
    {
        GLuint emtex = lookupenvmap(b.es.envmap);
        if(cur.textures[TEX_ENVMAP]!=emtex)
        {
            cur.tmu = TEX_ENVMAP;
            glActiveTexture_(GL_TEXTURE0 + TEX_ENVMAP);
            glBindTexture(GL_TEXTURE_CUBE_MAP, cur.textures[TEX_ENVMAP] = emtex);
        }
    }

    if(b.es.layer&LAYER_BOTTOM)
    {
        if(!cur.blend)
        {
            cur.blend = true;
            cur.vslot = NULL;
        }
        if(!cur.blendbound)
        {
            cur.tmu = 7;
            glActiveTexture_(GL_TEXTURE0 + TEX_BLENDMAP);
            bindblendtexture();
            cur.blendbound = true;
        }
    }
    else if(cur.blend)
    {
        cur.blend = false;
        cur.vslot = NULL;
    }

    if(cur.tmu != 0)
    {
        cur.tmu = 0;
        glActiveTexture_(GL_TEXTURE0);
    }
}

static inline void bindslottex(renderstate &cur, int type, Texture *tex)
{
    if(tex->freed && !wanttexture(tex)) tex = notexture;
    if(cur.textures[type] != tex->id || tex->loading) // which can share its placeholder with others, but still has to be marked as used
    {
        if(cur.tmu != type)
        {
            cur.tmu = type;
            glActiveTexture_(GL_TEXTURE0 + type);
        }
        settexture(tex);
        cur.textures[type] = tex->id;
    }
}

// a slot's own cubemap, with the sky's in its place until it's there
template<class T> static inline void bindslotenvmap(T &cur, Texture *tex)
{
    if(tex->freed) wanttexture(tex);
    if(tex->id) { bindslottex(cur, TEX_ENVMAP, tex); return; }
    prioritizetexture(tex, REQUEST_SEEN);
    GLuint id = lookupenvmap(ushort(EMID_SKY));
    if(cur.textures[TEX_ENVMAP] == id) return;
    if(cur.tmu != TEX_ENVMAP)
    {
        cur.tmu = TEX_ENVMAP;
        glActiveTexture_(GL_TEXTURE0 + TEX_ENVMAP);
    }
    glBindTexture(GL_TEXTURE_CUBE_MAP, cur.textures[TEX_ENVMAP] = id);
}

static inline void bindslotcolour(renderstate &cur, int type, Texture *tex)
{
    GLuint id = slotcolour(tex);
    if(cur.textures[type] == id) return;
    if(cur.tmu != type)
    {
        cur.tmu = type;
        glActiveTexture_(GL_TEXTURE0 + type);
    }
    glBindTexture(GL_TEXTURE_2D, cur.textures[type] = id);
}

VAR(0, blankgeom, 0, 0, 1);
CVAR(0, lightcolour, 0);
FVAR(0, lightintensity, 0, 1, 10);

#define TOUCHTEXSLOTS 4096 // the size of the table of lit tiles, a power of two
#define TOUCHTEXROW 64 // slots in each row of the table's texture, three texels each
#define TOUCHTEXPROBE 8 // how far past where a tile hashes to it may be kept
VAR(IDF_PERSIST, touchtexrate, 0, 50, 1000); // how often actors and things lying about are checked for the textures they touch
#define TOUCHTEXPLANE 0.5f // how far apart two surfaces may be and still be the same plane
#define TOUCHTEXFACING 0.9f // how closely two surfaces must face the same way to be the same plane, loose enough for the shader's guess at its facing

// a lit tile as the three texels the world shaders read: where it lies on its touch texture, which that is and its
// plane offset, then its plane's normal and when it stops being lit, then how long it takes to fade
struct touchtextile
{
    vec4 tile, plane, fade;
};

struct touchtexstate
{
    touchtextile slots[TOUCHTEXSLOTS];
    GLuint tex;
    int dirtymin, dirtymax; // the rows of the table changed since it was last uploaded
    int lastcheck, lastends, used;
    vector<int> litends; // when each touch texture's last lit tile stops being lit, by its index

    touchtexstate() : tex(0), lastcheck(0), lastends(0) { clear(); }

    bool dirty() const { return dirtymin <= dirtymax; }
    void dirtyall() { dirtymin = 0; dirtymax = TOUCHTEXSLOTS/TOUCHTEXROW - 1; }
    void dirtyslot(int slot)
    {
        dirtymin = min(dirtymin, slot/TOUCHTEXROW);
        dirtymax = max(dirtymax, slot/TOUCHTEXROW);
    }

    void clear()
    {
        loopi(TOUCHTEXSLOTS)
        {
            slots[i].tile = vec4(0, 0, -1, 0);
            slots[i].plane = slots[i].fade = vec4(0, 0, 0, 0);
        }
        dirtyall();
        lastends = used = 0;
        litends.setsize(0);
    }

    // empties a slot, moving the tiles after it back towards where they hash to, so no tile lies past an empty slot
    // from where it hashes to and the shader can stop looking at the first empty one
    void remove(int slot)
    {
        int hole = slot;
        for(int next = (hole + 1)&(TOUCHTEXSLOTS-1); ((next - hole)&(TOUCHTEXSLOTS-1)) < TOUCHTEXPROBE; next = (next + 1)&(TOUCHTEXSLOTS-1))
        {
            touchtextile &t = slots[next];
            if(t.tile.z < 0) break;
            if(((next - home(t))&(TOUCHTEXSLOTS-1)) < ((next - hole)&(TOUCHTEXSLOTS-1))) continue;
            slots[hole] = t;
            dirtyslot(hole);
            hole = next;
        }
        slots[hole].tile = vec4(0, 0, -1, 0);
        slots[hole].plane = slots[hole].fade = vec4(0, 0, 0, 0);
        dirtyslot(hole);
        used--;
    }

    // empties the slots of tiles that have faded back
    void sweep()
    {
        if(!used) return;
        if(!lit()) { clear(); return; }
        loopi(TOUCHTEXSLOTS) while(slots[i].tile.z >= 0 && slots[i].plane.w <= lastmillis) remove(i);
    }

    // whether any tile may still be lit, else touch textures need not be drawn at all
    bool lit() const { return lastmillis < lastends; }
    bool lit(int index) const { return litends.inrange(index) && lastmillis < litends[index]; }

    // the shader half is touchtexweight in config/glsl/shared.cfg, which must hash the same
    static uint hash(const vec2 &tile, int vslot)
    {
        return (uint(int(tile.x))*73856093U) ^ (uint(int(tile.y))*19349663U) ^ (uint(vslot)*83492791U);
    }

    // the slot a lit tile hashes to
    static int home(const touchtextile &t) { return hash(vec2(t.tile.x, t.tile.y), int(t.tile.z))&(TOUCHTEXSLOTS-1); }

    void upload()
    {
        glActiveTexture_(GL_TEXTURE0 + TEX_TOUCHTEX);
        if(!tex)
        {
            glGenTextures(1, &tex);
            glBindTexture(GL_TEXTURE_2D, tex);
            setuptexparameters(tex, NULL, 0, 0, GL_RGBA32F, GL_TEXTURE_2D);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, TOUCHTEXROW*3, TOUCHTEXSLOTS/TOUCHTEXROW, 0, GL_RGBA, GL_FLOAT, slots);
        }
        else
        {
            glBindTexture(GL_TEXTURE_2D, tex);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, dirtymin, TOUCHTEXROW*3, dirtymax - dirtymin + 1, GL_RGBA, GL_FLOAT, &slots[dirtymin*TOUCHTEXROW]);
        }
        glActiveTexture_(GL_TEXTURE0);
        dirtymin = TOUCHTEXSLOTS;
        dirtymax = -1;
    }

    void cleanup()
    {
        if(tex) { glDeleteTextures(1, &tex); tex = 0; }
        dirtyall();
    }
};
static touchtexstate touchtexs;

// where a position on a face of the given orientation lies on a touch texture, in repeats, as its shader lays it
static void touchtexgen(VSlot &touch, int orient, vec4 &sgen, vec4 &tgen)
{
    Texture *tex = touch.slot->sts.empty() ? notexture : touch.slot->sts[0].t;
    if(touch.slot->shader && touch.slot->shader->type&SHADER_TRIPLANAR)
    {
        float scale = TEX_SCALE/touch.scale, sx = scale/tex->xs, sy = scale/tex->ys;
        switch(orient>>1)
        {
            case 0: sgen = vec4(0, sx, 0, 0); tgen = vec4(0, 0, -sy, 0); break;
            case 1: sgen = vec4(sx, 0, 0, 0); tgen = vec4(0, 0, -sy, 0); break;
            default: sgen = vec4(sx, 0, 0, 0); tgen = vec4(0, sy, 0, 0); break;
        }
        return;
    }
    calctexgen(touch, orient, sgen, tgen); // without its scroll, so a lit tile stays where it was touched
    float aspect = float(tex->w)/tex->h;
    vec rot(touch.angle.z, touch.angle.y/aspect, -touch.angle.y*aspect);
    vec4 s = sgen, t = tgen;
    sgen = vec4(s).mul(rot.x).add(vec4(t).mul(rot.y));
    tgen = vec4(t).mul(rot.x).add(vec4(s).mul(rot.z));
}

static void touchtexslot(VSlot &vs, int orient, const vec &pos, const vec &norm, int kind)
{
    if(!vs.hastouchtex() || !((vs.touchtexby < 0 ? int(TOUCHTEX_ALL) : vs.touchtexby)&kind) || !vslots.inrange(vs.touchtex)) return;

    VSlot &touch = lookupvslot(vs.touchtex, false);
    vec4 sgen, tgen;
    touchtexgen(touch, orient, sgen, tgen);
    vec2 tile(floorf(sgen.dot(pos)), floorf(tgen.dot(pos)));
    float offset = norm.dot(pos);
    int ends = lastmillis + vs.touchtexfade;
    uint h = touchtexstate::hash(tile, vs.touchtex);
    touchtextile *best = NULL;
    int slot = -1;
    loopi(TOUCHTEXPROBE)
    {
        int at = (h + i)&(TOUCHTEXSLOTS-1);
        touchtextile &t = touchtexs.slots[at];
        if(t.tile.z < 0) { slot = at; break; } // nothing lies past an empty slot
        if(t.tile.z == vs.touchtex && t.tile.x == tile.x && t.tile.y == tile.y && vec(t.plane).dot(norm) > TOUCHTEXFACING && fabs(t.tile.w - offset) < TOUCHTEXPLANE)
        {
            best = &t;
            slot = at;
            break;
        }
        if(!best || t.plane.w < best->plane.w) { best = &t; slot = at; } // else the one that soonest stops being lit
    }
    best = &touchtexs.slots[slot];
    if(best->tile.z < 0) touchtexs.used++;
    best->tile = vec4(tile.x, tile.y, vs.touchtex, offset);
    best->plane = vec4(norm, ends);
    best->fade = vec4(vs.touchtexfade, 0, 0, 0);
    touchtexs.lastends = max(touchtexs.lastends, ends);
    while(touchtexs.litends.length() <= vs.touchtex) touchtexs.litends.add(0);
    touchtexs.litends[vs.touchtex] = max(touchtexs.litends[vs.touchtex], ends);
    touchtexs.dirtyslot(slot);
}

// lights the tile of the face a ray meets within maxdist, and of its blend layer, if what touched it can
void touchtex(const vec &o, const vec &ray, float maxdist, int kind)
{
    vec pos, norm;
    int orient;
    ushort texture;
    if(!kind || !touchtexfaces || !rayface(o, ray, maxdist, pos, norm, orient, texture)) return;
    VSlot &vs = lookupvslot(texture, false);
    touchtexslot(vs, orient, pos, norm, kind);
    if(vs.layer) touchtexslot(lookupvslot(vs.layer, false), orient, pos, norm, kind);
}

// actors touch the floor under their feet and walls beside them, other things the surface they rest on
static void updatetouchtex()
{
    if(!touchtexfaces) return;
    if(lastmillis < touchtexs.lastcheck || lastmillis - touchtexs.lastcheck >= touchtexrate)
    {
        touchtexs.lastcheck = lastmillis;
        touchtexs.sweep();
        loopi(game::numdynents(2))
        {
            dynent *d = game::iterdynents(i, 2);
            if(!d) continue;
            vec rest;
            int kind = game::touchtexkind(d, rest);
            if(!kind) continue;
            if(d->type != ENT_PLAYER && d->type != ENT_AI)
            {
                touchtex(d->o, rest, d->radius + 1, kind);
                continue;
            }
            vec feet = d->feetpos();
            touchtex(vec(feet).addz(1), vec(0, 0, -1), 2, kind);
            vec mid = vec(feet).addz(d->height*0.5f);
            loopj(8)
            {
                const vec2 &dir = sincos360[j*45];
                touchtex(mid, vec(dir.x, dir.y, 0), d->radius + 1, kind);
            }
        }
    }
    if(touchtexs.dirty()) touchtexs.upload();
}

void cleartouchtex()
{
    touchtexs.clear();
    touchtexs.lastcheck = 0;
}

// a world shader's view of a batch's touch texture: whether it draws a face under its touch texture or the touch texture
// itself, which that is and where its tiles lie for the batch's orientation, the time now and how far to probe
static void settouchtex(const geombatch &b)
{
    VSlot &vslot = b.vslot;
    int side = 0, index = 0;
    if(b.es.layer&LAYER_TOUCH) { side = 2; index = vslot.index; }
    else if(vslot.hastouchtex() && touchtexs.lit(vslot.touchtex)) { side = 1; index = vslot.touchtex; }
    LOCALPARAMF(touchtexparams, side, index, lastmillis, TOUCHTEXPROBE);
    if(!side) return;
    LOCALPARAMF(touchtexmatch, TOUCHTEXPLANE, TOUCHTEXFACING);
    vec4 gen[2];
    touchtexgen(side > 1 ? vslot : lookupvslot(index, false), b.es.orient, gen[0], gen[1]);
    LOCALPARAMV(touchtexgen, gen, 2);
    if(!touchtexs.tex) touchtexs.upload();
    else
    {
        glActiveTexture_(GL_TEXTURE0 + TEX_TOUCHTEX);
        glBindTexture(GL_TEXTURE_2D, touchtexs.tex);
        glActiveTexture_(GL_TEXTURE0);
    }
}

static void changeslottmus(renderstate &cur, int pass, Slot &slot, VSlot &vslot)
{
    Texture *diffuse = !slot.sts.empty() ? slot.sts[0].t : notexture;

    if(pass==RENDERPASS_GBUFFER || pass==RENDERPASS_RSM || pass==RENDERPASS_SMALPHA)
    {
        if(blankgeom && !drawtex) bindslotcolour(cur, TEX_DIFFUSE, diffuse);
        else bindslottex(cur, TEX_DIFFUSE, diffuse);

        if(pass == RENDERPASS_GBUFFER)
        {
            if(msaasamples) GLOBALPARAMF(hashid, vslot.index);

            if(slot.shader && slot.shader->type&SHADER_TRIPLANAR)
            {
                float scale = TEX_SCALE/vslot.scale;
                GLOBALPARAMF(texgenscale, scale/diffuse->xs, scale/diffuse->ys);
            }
        }
    }

    vec colorscale = vslot.getcolorscale();
    if(!lightcolour.iszero()) colorscale = lightcolour.tocolor();
    if(lightintensity != 1.f) colorscale.mul(lightintensity);

    if(cur.alphaing)
    {
        float alpha = cur.alphaing > 1 ? vslot.alphafront : vslot.alphaback;
        if(cur.colorscale != colorscale || cur.alphascale != alpha)
        {
            cur.colorscale = colorscale;
            cur.alphascale = alpha;
            if(pass == RENDERPASS_SMALPHA)
            {
                extern float getalphashadowscale();
                float alphashadowscale = getalphashadowscale();
                GLOBALPARAMF(colorparams, alphashadowscale*colorscale.x, alphashadowscale*colorscale.y, alphashadowscale*colorscale.z, alpha);
            }
            else GLOBALPARAMF(colorparams, alpha*colorscale.x, alpha*colorscale.y, alpha*colorscale.z, alpha);
        }
        if(cur.alphaing > 1 && vslot.refractscale > 0 && (cur.refractscale != vslot.refractscale || cur.refractcolor != vslot.refractcolor))
        {
            cur.refractscale = vslot.refractscale;
            cur.refractcolor = vslot.refractcolor;
            float refractscale = 0.5f/ldrscale;
            GLOBALPARAMF(refractparams, vslot.refractcolor.x*refractscale, vslot.refractcolor.y*refractscale, vslot.refractcolor.z*refractscale, vslot.refractscale*viewh);
        }
        if(cur.shadowopacity != vslot.shadow)
        {
            cur.shadowopacity = vslot.shadow;
                       GLOBALPARAMF(shadowopacity, vslot.shadow);
        }
    }
    else if(cur.colorscale != colorscale)
    {
        cur.colorscale = colorscale;
        GLOBALPARAMF(colorparams, colorscale.x, colorscale.y, colorscale.z, 1);
    }

    loopvj(slot.sts)
    {
        Slot::Tex &t = slot.sts[j];
        switch(t.type)
        {
            case TEX_ENVMAP:
                if(t.t) bindslotenvmap(cur, t.t);
                break;
            case TEX_NORMAL:
            case TEX_GLOW:
            case TEX_DISPMAP:
                bindslottex(cur, t.type, t.t);
                break;
        }
    }

    if(pass == RENDERPASS_GBUFFER && vslot.detail)
    {
        VSlot &detail = lookupvslot(vslot.detail);
        loopvj(detail.slot->sts)
        {
            Slot::Tex &t = detail.slot->sts[j];
            switch(t.type)
            {
                case TEX_DIFFUSE:
                    if(slot.shader && slot.shader->type&SHADER_TRIPLANAR)
                    {
                        float scale = TEX_SCALE/detail.scale;
                        GLOBALPARAMF(detailscale, scale/t.t->xs, scale/t.t->ys);
                    }
                    // fall-through
                case TEX_NORMAL:
                case TEX_DISPMAP:
                    bindslottex(cur,
                        t.type == TEX_DISPMAP ? TEX_DETAIL_DISPMAP : (t.type == TEX_NORMAL ? TEX_DETAIL_NORMAL : TEX_DETAIL_DIFFUSE),
                            t.t);
                    break;
            }
        }
    }

    float aspect = float(diffuse->w) / diffuse->h;
    if(!cur.vslot || vslot.angle.x != cur.vslot->angle.x || aspect != cur.aspect)
    {
        cur.aspect = aspect;
        GLOBALPARAM(rotate, vec(vslot.angle.z, vslot.angle.y / aspect, -vslot.angle.y * aspect));
    }

    if(cur.tmu != 0)
    {
        cur.tmu = 0;
        glActiveTexture_(GL_TEXTURE0);
    }

    cur.slot = &slot;
    cur.vslot = &vslot;
}

static void changetexgen(renderstate &cur, int orient, Slot &slot, VSlot &vslot)
{
    if(cur.texgenslot != &slot || cur.texgenvslot != &vslot)
    {
        Texture *curtex = !cur.texgenslot || cur.texgenslot->sts.empty() ? notexture : cur.texgenslot->sts[0].t,
                *tex = slot.sts.empty() ? notexture : slot.sts[0].t;
        if(!cur.texgenvslot || slot.sts.empty() ||
            (curtex->xs != tex->xs || curtex->ys != tex->ys ||
             cur.texgenvslot->rotation != vslot.rotation || cur.texgenvslot->scale != vslot.scale ||
             cur.texgenvslot->offset != vslot.offset || cur.texgenvslot->scroll != vslot.scroll))
        {
            const texrotation &r = texrotations[vslot.rotation];
            float xs = r.flipx ? -tex->xs : tex->xs,
                  ys = r.flipy ? -tex->ys : tex->ys;
            vec2 scroll(vslot.scroll);
            if(r.swapxy) swap(scroll.x, scroll.y);
            scroll.x *= cur.texgenmillis*tex->xs/xs;
            scroll.y *= cur.texgenmillis*tex->ys/ys;
            if(cur.texgenscroll != scroll)
            {
                cur.texgenscroll = scroll;
                cur.texgenorient = -1;
            }
        }
        cur.texgenslot = &slot;
        cur.texgenvslot = &vslot;
    }

    if(cur.texgenorient == orient) return;
    GLOBALPARAM(texgenscroll, cur.texgenscroll);

    cur.texgenorient = orient;
}

static inline void changeshader(renderstate &cur, int pass, geombatch &b)
{
    VSlot &vslot = b.vslot;
    Slot &slot = *vslot.slot;
    if(pass == RENDERPASS_GBUFFER)
    { // a touch texture over the bottom of a blended face stands in for the bottom, as the main pass draws it
        bool bottom = (b.es.layer&(LAYER_TOUCH|LAYER_BLEND)) == (LAYER_TOUCH|LAYER_BOTTOM);
        if(bottom != cur.touchblendlayer)
        {
            GLOBALPARAMF(blendlayer, bottom ? 1.0f : 0.0f);
            cur.touchblendlayer = bottom;
        }
    }
    if(pass == RENDERPASS_SMALPHA)
    {
        extern Shader *smalphaworldshader;
        if(slot.texmask&(1<<TEX_ALPHA)) smalphaworldshader->setvariant(0, slot.texmask&(1<<TEX_NORMAL) ? 1 : 0, slot, vslot);
        else smalphaworldshader->set(slot, vslot);
    }
    else if(pass == RENDERPASS_RSM)
    {
        extern Shader *rsmworldshader;
        if(b.es.layer&LAYER_BOTTOM) rsmworldshader->setvariant(0, 0, slot, vslot);
        else rsmworldshader->set(slot, vslot);
    }
    else if(cur.alphaing) slot.shader->setvariant(cur.alphaing > 1 && vslot.refractscale > 0 ? 1 : 0, 1, slot, vslot);
    else if(b.es.layer&LAYER_BOTTOM) slot.shader->setvariant(0, 0, slot, vslot);
    else slot.shader->set(slot, vslot);
    if(pass == RENDERPASS_GBUFFER) settouchtex(b);
    cur.layer = b.es.layer;
    cur.globals = GlobalShaderParamState::nextversion;
}

template<class T>
static inline void updateshader(T &cur)
{
    if(cur.globals != GlobalShaderParamState::nextversion)
    {
        if(Shader::lastshader) Shader::lastshader->flushparams();
        cur.globals = GlobalShaderParamState::nextversion;
    }
}

static void renderbatch(renderstate &cur, int pass, geombatch &b)
{
    gbatches++;
    for(geombatch *curbatch = &b;; curbatch = &geombatches[curbatch->batch])
    {
        ushort len = curbatch->es.length;
        if(len)
        {
            drawtris(len, (ushort *)0 + curbatch->va->eoffset + curbatch->offset, curbatch->es.minvert, curbatch->es.maxvert);
            vtris += len/3;
        }
        if(curbatch->batch < 0) break;
    }
}

static void resetbatches()
{
    geombatches.setsize(0);
    firstbatch = -1;
    numbatches = 0;
}

static void renderbatches(renderstate &cur, int pass)
{
    cur.slot = NULL;
    cur.vslot = NULL;
    cur.layer = -1;
    int curbatch = firstbatch;
    if(curbatch >= 0)
    {
        if(!cur.depthmask) { cur.depthmask = true; glDepthMask(GL_TRUE); }
        if(!cur.colormask) { cur.colormask = true; glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE); }
        if(!cur.vattribs)
        {
            if(cur.vquery) disablevquery(cur);
            enablevattribs(cur);
        }
    }
    while(curbatch >= 0)
    {
        geombatch &b = geombatches[curbatch];
        curbatch = b.next;

        if(cur.shadowing && b.vslot.shadow < 0) continue;
        if(b.es.layer&LAYER_TOUCH)
        { // touch textures only colour the view, and see through ones add themselves in a pass of their own
            if(pass != RENDERPASS_GBUFFER || !touchtexs.lit(b.vslot.index) || (cur.alphaing && !cur.touching)) continue;
        }
        else if(cur.touching) continue;

        if(cur.vbuf != b.va->vbuf) changevbuf(cur, pass, b.va);
        if(pass == RENDERPASS_GBUFFER || pass == RENDERPASS_RSM || pass == RENDERPASS_SMALPHA)
            changebatchtmus(cur, pass, b);
        if(cur.vslot != &b.vslot || cur.layer != b.es.layer)
        {
            changeslottmus(cur, pass, *b.vslot.slot, b.vslot);
            if(cur.texgenorient != b.es.orient || (cur.texgenorient < O_ANY && cur.texgenvslot != &b.vslot)) changetexgen(cur, b.es.orient, *b.vslot.slot, b.vslot);
            changeshader(cur, pass, b);

        }
        else
        {
            if(cur.texgenorient != b.es.orient)
            {
                changetexgen(cur, b.es.orient, *b.vslot.slot, b.vslot);
                if(pass == RENDERPASS_GBUFFER) settouchtex(b);
            }
            updateshader(cur);
        }

        renderbatch(cur, pass, b);
    }

    resetbatches();
}

void renderzpass(renderstate &cur, vtxarray *va)
{
    if(!cur.vattribs)
    {
        if(cur.vquery) disablevquery(cur);
        enablevattribs(cur, false);
    }
    if(cur.vbuf!=va->vbuf) changevbuf(cur, RENDERPASS_Z, va);
    if(!cur.depthmask) { cur.depthmask = true; glDepthMask(GL_TRUE); }
    if(cur.colormask) { cur.colormask = false; glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE); }

    int numtris = va->tris, offset = 0;
    if(cur.alphaing)
    {
        offset += 3*(va->tris + va->blendtris);
        numtris = va->alphatris;
        xtravertsva += 3*numtris;
    }
    else xtravertsva += va->verts;
    nocolorshader->set();
    drawvatris(va, 3*numtris, offset);
}

#define startvaquery(va, flush) \
    do { \
        if(va->query) \
        { \
            flush; \
            startquery(va->query); \
        } \
    } while(0)


#define endvaquery(va, flush) \
    do { \
        if(va->query) \
        { \
            flush; \
            endquery(va->query); \
        } \
    } while(0)

VAR(0, batchgeom, 0, 1, 1);

void renderva(renderstate &cur, vtxarray *va, int pass = RENDERPASS_GBUFFER, bool doquery = false)
{
    switch(pass)
    {
        case RENDERPASS_GBUFFER:
            if(!cur.alphaing) vverts += va->verts;
            if(doquery) startvaquery(va, { if(geombatches.length()) renderbatches(cur, pass); });
            mergetexs(cur, va);
            if(doquery) endvaquery(va, { if(geombatches.length()) renderbatches(cur, pass); });
            else if(!batchgeom && geombatches.length()) renderbatches(cur, pass);
            break;

        case RENDERPASS_GBUFFER_BLEND:
            if(doquery) startvaquery(va, { if(geombatches.length()) renderbatches(cur, RENDERPASS_GBUFFER); });
            mergetexs(cur, va, &va->texelems[va->texs], va->blends, 3*va->tris);
            if(doquery) endvaquery(va, { if(geombatches.length()) renderbatches(cur, RENDERPASS_GBUFFER); });
            else if(!batchgeom && geombatches.length()) renderbatches(cur, RENDERPASS_GBUFFER);
            break;

        case RENDERPASS_CAUSTICS:
            if(!cur.vattribs) enablevattribs(cur, false);
            if(cur.vbuf!=va->vbuf) changevbuf(cur, pass, va);
            drawvatris(va, 3*va->tris, 0);
            xtravertsva += va->verts;
            break;

        case RENDERPASS_Z:
            if(doquery) startvaquery(va, );
            renderzpass(cur, va);
            if(doquery) endvaquery(va, );
            break;

        case RENDERPASS_SMALPHA:
            mergetexs(cur, va);
            if(!batchgeom && geombatches.length()) renderbatches(cur, pass);
            break;

        case RENDERPASS_RSM:
            mergetexs(cur, va);
            if(!batchgeom && geombatches.length()) renderbatches(cur, pass);
            break;

        case RENDERPASS_RSM_BLEND:
            mergetexs(cur, va, &va->texelems[va->texs], va->blends, 3*va->tris);
            if(!batchgeom && geombatches.length()) renderbatches(cur, RENDERPASS_RSM);
            break;
    }
}

void cleanupva()
{
    clearvas(worldroot);
    clearqueries();
    cleanupbb();
    cleanupgrass();
    touchtexs.cleanup();
}

void setupgeom(renderstate &cur)
{
    glActiveTexture_(GL_TEXTURE0);
    GLOBALPARAMF(colorparams, 1, 1, 1, 1);
    GLOBALPARAMF(blendlayer, 1.0f);
}

void cleanupgeom(renderstate &cur)
{
    if(cur.vattribs) disablevattribs(cur);
    if(cur.vbuf) disablevbuf(cur);
}

VAR(0, oqgeom, 0, 1, 1);

// the blended faces of a vertex array that are drawn, leaving out touch textures while none are lit
static inline int drawnblends(vtxarray *va) { return touchtexs.lit() ? va->blends : va->blends - va->touchblends; }

void rendergeom()
{
    if(!drawtex) updatetouchtex();

    bool doOQ = oqfrags && oqgeom && (!drawtex || isoqstate()), multipassing = false;
    renderstate cur;

    int blends = 0;
    if(doOQ)
    {
        for(vtxarray *va = visibleva; va; va = va->next) if(va->texs)
        {
            if(!camera1->o.insidebb(va->o, va->size, 2))
            {
                if(va->parent && va->parent->occluded >= OCCLUDE_BB)
                {
                    va->query = NULL;
                    va->occluded = OCCLUDE_PARENT;
                    continue;
                }
                va->occluded = va->query && va->query->owner == va && checkquery(va->query) ? min(va->occluded+1, int(OCCLUDE_BB)) : OCCLUDE_NOTHING;
                va->query = newquery(va);
                if(!va->query || !va->occluded)
                    va->occluded = pvsoccluded(va->geommin, va->geommax) ? OCCLUDE_GEOM : OCCLUDE_NOTHING;
                if(va->occluded >= OCCLUDE_GEOM)
                {
                    if(va->query)
                    {
                        if(cur.vattribs) disablevattribs(cur, false);
                        if(cur.vbuf) disablevbuf(cur);
                        renderquery(cur, va->query, va);
                    }
                    continue;
                }
            }
            else
            {
                va->query = NULL;
                va->occluded = pvsoccluded(va->geommin, va->geommax) ? OCCLUDE_GEOM : OCCLUDE_NOTHING;
                if(va->occluded >= OCCLUDE_GEOM) continue;
            }

            renderva(cur, va, RENDERPASS_Z, true);
        }

        if(cur.vquery) disablevquery(cur);
        if(cur.vattribs) disablevattribs(cur, false);
        if(cur.vbuf) disablevbuf(cur);

        glFlush();
        if(cur.colormask) { cur.colormask = false; glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE); }
        if(cur.depthmask) { cur.depthmask = false; glDepthMask(GL_FALSE); }
        workinoq();
        if(!cur.colormask) { cur.colormask = true; glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE); }
        if(!cur.depthmask) { cur.depthmask = true; glDepthMask(GL_TRUE); }

        if(!multipassing) { multipassing = true; glDepthFunc(GL_LEQUAL); }
        cur.texgenorient = -1;
        setupgeom(cur);
        resetbatches();

        for(vtxarray *va = visibleva; va; va = va->next) if(va->texs && va->occluded < OCCLUDE_GEOM)
        {
            blends += drawnblends(va);
            renderva(cur, va, RENDERPASS_GBUFFER);
        }
        if(geombatches.length()) { renderbatches(cur, RENDERPASS_GBUFFER); glFlush(); }
        for(vtxarray *va = visibleva; va; va = va->next) if(va->texs && va->occluded >= OCCLUDE_GEOM)
        {
            if((va->parent && va->parent->occluded >= OCCLUDE_BB) || (va->query && checkquery(va->query)))
            {
                va->occluded = OCCLUDE_BB;
                continue;
            }
            else
            {
                va->occluded = pvsoccluded(va->geommin, va->geommax) ? OCCLUDE_GEOM : OCCLUDE_NOTHING;
                if(va->occluded >= OCCLUDE_GEOM) continue;
            }

            blends += drawnblends(va);
            renderva(cur, va, RENDERPASS_GBUFFER);
        }
        if(geombatches.length()) renderbatches(cur, RENDERPASS_GBUFFER);
    }
    else
    {
        setupgeom(cur);
        resetbatches();
        for(vtxarray *va = visibleva; va; va = va->next) if(va->texs)
        {
            va->query = NULL;
            va->occluded = pvsoccluded(va->geommin, va->geommax) ? OCCLUDE_GEOM : OCCLUDE_NOTHING;
            if(va->occluded >= OCCLUDE_GEOM) continue;
            blends += drawnblends(va);
            renderva(cur, va, RENDERPASS_GBUFFER);
        }
        if(geombatches.length()) renderbatches(cur, RENDERPASS_GBUFFER);
    }

    if(blends)
    {
        if(cur.vbuf) disablevbuf(cur);

        if(!multipassing) { multipassing = true; glDepthFunc(GL_LEQUAL); }
        glDepthMask(GL_FALSE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);
        maskgbuffer("cn");

        GLOBALPARAMF(blendlayer, 0.0f);
        cur.texgenorient = -1;
        for(vtxarray *va = visibleva; va; va = va->next) if(drawnblends(va) && va->occluded < OCCLUDE_GEOM && va->curvfc != VFC_FOGGED)
        {
            renderva(cur, va, RENDERPASS_GBUFFER_BLEND);
        }
        if(geombatches.length()) renderbatches(cur, RENDERPASS_GBUFFER);

        maskgbuffer("cnd");
        glDisable(GL_BLEND);
        glDepthMask(GL_TRUE);
    }

    if(multipassing) glDepthFunc(GL_LESS);

    cleanupgeom(cur);

    if(!doOQ)
    {
        glFlush();
        if(cur.colormask) { cur.colormask = false; glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE); }
        if(cur.depthmask) { cur.depthmask = false; glDepthMask(GL_FALSE); }
        workinoq();
        if(!cur.colormask) { cur.colormask = true; glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE); }
        if(!cur.depthmask) { cur.depthmask = true; glDepthMask(GL_TRUE); }
    }
}

int dynamicshadowvas()
{
    int vis = 0;
    for(vtxarray *va = shadowva; va; va = va->rnext) if(va->dynalphatexs) vis |= va->shadowtransparent;
    return vis;
}

int dynamicshadowvabounds(int mask, vec &bbmin, vec &bbmax)
{
    int vis = 0;
    for(vtxarray *va = shadowva; va; va = va->rnext) if(va->shadowmask&mask && va->dyntexs)
    {
        bbmin.min(vec(va->geommin));
        bbmax.max(vec(va->geommax));
        vis++;
    }
    return vis;
}

void renderrsmgeom(bool dyntex)
{
    renderstate cur;
    if(!dyntex) cur.texgenmillis = 0;

    setupgeom(cur);

    if(getskyshadow())
    {
        enablevattribs(cur, false);
        SETSHADER(rsmsky);
        vtxarray *prev = NULL;
        for(vtxarray *va = shadowva; va; va = va->rnext) if(va->sky)
        {
            if(!prev || va->vbuf != prev->vbuf)
            {
                gle::bindvbo(va->vbuf);
                gle::bindebo(va->skybuf);
                const vertex *ptr = 0;
                gle::vertexpointer(sizeof(vertex), ptr->pos.v);
            }

            drawvaskytris(va);
            xtravertsva += va->sky/3;

            prev = va;
        }
        if(cur.vattribs) disablevattribs(cur, false);
    }

    resetbatches();

    int blends = 0;
    for(vtxarray *va = shadowva; va; va = va->rnext) if(va->texs)
    {
        blends += va->blends - va->touchblends;
        renderva(cur, va, RENDERPASS_RSM);
    }

    if(geombatches.length()) renderbatches(cur, RENDERPASS_RSM);

    bool multipassing = false;

    if(blends)
    {
        if(cur.vbuf) disablevbuf(cur);

        if(!multipassing) { multipassing = true; glDepthFunc(GL_LEQUAL); }
        glDepthMask(GL_FALSE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);

        GLOBALPARAMF(blendlayer, 0.0f);
        cur.texgenorient = -1;
        for(vtxarray *va = shadowva; va; va = va->rnext) if(va->blends > va->touchblends)
        {
            renderva(cur, va, RENDERPASS_RSM_BLEND);
        }
        if(geombatches.length()) renderbatches(cur, RENDERPASS_RSM);

        glDisable(GL_BLEND);
        glDepthMask(GL_TRUE);
    }

    if(multipassing) glDepthFunc(GL_LESS);

    cleanupgeom(cur);
}

static vector<vtxarray *> alphavas;
static int alphabackvas = 0, alpharefractvas = 0, alphatouchvas = 0; // alphatouchvas counts those holding see through touch textures
float alphafrontsx1 = -1, alphafrontsx2 = 1, alphafrontsy1 = -1, alphafrontsy2 = -1,
      alphabacksx1 = -1, alphabacksx2 = 1, alphabacksy1 = -1, alphabacksy2 = -1,
      alpharefractsx1 = -1, alpharefractsx2 = 1, alpharefractsy1 = -1, alpharefractsy2 = 1;
uint alphatiles[LIGHTTILE_MAXH];

int findalphavas()
{
    alphavas.setsize(0);
    alphafrontsx1 = alphafrontsy1 = alphabacksx1 = alphabacksy1 = alpharefractsx1 = alpharefractsy1 = 1;
    alphafrontsx2 = alphafrontsy2 = alphabacksx2 = alphabacksy2 = alpharefractsx2 = alpharefractsy2 = -1;
    alphabackvas = alpharefractvas = alphatouchvas = 0;
    memclear(alphatiles);
    for(vtxarray *va = visibleva; va; va = va->next) if(va->alphatris)
    {
        if(va->occluded >= OCCLUDE_BB) continue;
        if(va->occluded >= OCCLUDE_GEOM && pvsoccluded(va->alphamin, va->alphamax)) continue;
        if(va->curvfc==VFC_FOGGED) continue;
        float sx1 = -1, sx2 = 1, sy1 = -1, sy2 = 1;
        if(!calcbbscissor(va->alphamin, va->alphamax, sx1, sy1, sx2, sy2)) continue;
        alphavas.add(va);
        if(va->touches > va->touchblends) alphatouchvas++;
        masktiles(alphatiles, sx1, sy1, sx2, sy2);
        alphafrontsx1 = min(alphafrontsx1, sx1);
        alphafrontsy1 = min(alphafrontsy1, sy1);
        alphafrontsx2 = max(alphafrontsx2, sx2);
        alphafrontsy2 = max(alphafrontsy2, sy2);
        if(va->alphabacktris)
        {
            alphabackvas++;
            alphabacksx1 = min(alphabacksx1, sx1);
            alphabacksy1 = min(alphabacksy1, sy1);
            alphabacksx2 = max(alphabacksx2, sx2);
            alphabacksy2 = max(alphabacksy2, sy2);
        }
        if(va->refracttris)
        {
            if(!calcbbscissor(va->refractmin, va->refractmax, sx1, sy1, sx2, sy2)) continue;
            alpharefractvas++;
            alpharefractsx1 = min(alpharefractsx1, sx1);
            alpharefractsy1 = min(alpharefractsy1, sy1);
            alpharefractsx2 = max(alpharefractsx2, sx2);
            alpharefractsy2 = max(alpharefractsy2, sy2);
        }
    }
    return (alpharefractvas ? 4 : 0) | (alphavas.length() ? 2 : 0) | (alphabackvas ? 1 : 0);
}

static void renderalphaside(renderstate &cur, int side)
{
    if(side == 2)
    {
        loopv(alphavas) renderva(cur, alphavas[i], RENDERPASS_GBUFFER);
        if(geombatches.length()) renderbatches(cur, RENDERPASS_GBUFFER);
    }
    else
    {
        glCullFace(GL_FRONT);
        loopv(alphavas) if(alphavas[i]->alphabacktris) renderva(cur, alphavas[i], RENDERPASS_GBUFFER);
        if(geombatches.length()) renderbatches(cur, RENDERPASS_GBUFFER);
        glCullFace(GL_BACK);
    }
}

void renderalphageom(int side)
{
    resetbatches();

    renderstate cur;
    cur.alphaing = side;
    cur.alphascale = -1;

    setupgeom(cur);

    renderalphaside(cur, side);
    if(alphatouchvas && touchtexs.lit())
    { // touch textures add themselves over the faces just drawn, as much as their tiles are lit
        cur.touching = true;
        glDepthFunc(GL_LEQUAL);
        glDepthMask(GL_FALSE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);
        renderalphaside(cur, side);
        glDisable(GL_BLEND);
        glDepthMask(GL_TRUE);
        glDepthFunc(GL_LESS);
    }

    cleanupgeom(cur);
}

// the depth of every alpha face in view, for the shader already set, whose blending keeps the nearest
void renderalphadepth()
{
    renderstate cur;
    enablevattribs(cur, false);
    loopv(alphavas)
    {
        vtxarray *va = alphavas[i];
        if(cur.vbuf != va->vbuf) changevbuf(cur, RENDERPASS_Z, va);
        drawvatris(va, 3*va->alphatris, 3*(va->tris + va->blendtris));
        xtravertsva += 3*va->alphatris;
    }
    disablevattribs(cur, false);
    if(cur.vbuf) disablevbuf(cur);
}

void renderalphashadow(bool cullside)
{
    resetbatches();

    renderstate cur;
    cur.alphascale = -1;
    cur.shadowing = true;

    setupgeom(cur);

    glCullFace(cullside ? GL_FRONT : GL_BACK);

    cur.alphaing = 1;
    for(vtxarray *va = shadowva; va; va = va->rnext)
        if(va->shadowtransparent&(1<<shadowside) && va->alphabacktris)
            renderva(cur, va, RENDERPASS_SMALPHA);
    if(geombatches.length()) renderbatches(cur, RENDERPASS_SMALPHA);

    glCullFace(cullside ? GL_BACK : GL_FRONT);

    cur.alphaing = 2;
    for(vtxarray *va = shadowva; va; va = va->rnext)
        if(va->shadowtransparent&(1<<shadowside) && va->alphatris)
            renderva(cur, va, RENDERPASS_SMALPHA);
    if(geombatches.length()) renderbatches(cur, RENDERPASS_SMALPHA);

    glCullFace(GL_BACK);

    cleanupgeom(cur);
}

CVAR(IDF_PERSIST, explicitskycolour, 0x800080);

bool renderexplicitsky(bool outline)
{
    vtxarray *prev = NULL;
    for(vtxarray *va = visibleva; va; va = va->next) if(va->sky && va->occluded < OCCLUDE_BB &&
        ((va->skymax.x >= 0 && isvisiblebb(va->skymin, ivec(va->skymax).sub(va->skymin)) != VFC_NOT_VISIBLE) ||
         !insideworld(camera1->o)))
    {
        if(!prev || va->vbuf != prev->vbuf)
        {
            if(!prev)
            {
                gle::enablevertex();
                if(outline)
                {
                    ldrnotextureshader->set();
                    gle::color(explicitskycolour);
                    glDepthMask(GL_FALSE);
                    enablepolygonoffset(GL_POLYGON_OFFSET_LINE);
                    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
                }
                else if(editmode)
                {
                    maskgbuffer("d");
                    SETSHADER(depth);
                }
                else
                {
                    nocolorshader->set();
                    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
                }
            }
            gle::bindvbo(va->vbuf);
            gle::bindebo(va->skybuf);
            const vertex *ptr = 0;
            gle::vertexpointer(sizeof(vertex), ptr->pos.v);
        }
        drawvaskytris(va);
        xtraverts += va->sky;
        prev = va;
    }
    if(!prev) return false;
    if(outline)
    {
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        disablepolygonoffset(GL_POLYGON_OFFSET_LINE);
        glDepthMask(GL_TRUE);
    }
    else if(editmode)
    {
        maskgbuffer("cnd");
    }
    else
    {
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }
    gle::disablevertex();
    gle::clearvbo();
    gle::clearebo();
    return true;
}

struct decalrenderer
{
    GLuint vbuf;
    vec4 colorscale;
    int globals, tmu;
    GLuint textures[7];
    DecalSlot *slot;

    decalrenderer() : vbuf(0), colorscale(1, 1, 1, 1), globals(-1), tmu(-1), slot(NULL)
    {
        loopi(7) textures[i] = 0;
    }
};

struct decalbatch
{
    const elementset &es;
    DecalSlot &slot;
    int offset;
    vtxarray *va;
    int next, batch;

    decalbatch(const elementset &es, int offset, vtxarray *va)
      : es(es), slot(lookupdecalslot(es.texture)), offset(offset), va(va),
        next(-1), batch(-1)
    {}

    int compare(const decalbatch &b) const
    {
        if(va->vbuf < b.va->vbuf) return -1;
        if(va->vbuf > b.va->vbuf) return 1;
        if(slot.shader < b.slot.shader) return -1;
        if(slot.shader > b.slot.shader) return 1;
        if(es.texture < b.es.texture) return -1;
        if(es.texture > b.es.texture) return 1;
        if(es.envmap < b.es.envmap) return -1;
        if(es.envmap > b.es.envmap) return 1;
        if(slot.Slot::params.length() < b.slot.Slot::params.length()) return -1;
        if(slot.Slot::params.length() > b.slot.Slot::params.length()) return 1;
        if(es.reuse < b.es.reuse) return -1;
        if(es.reuse > b.es.reuse) return 1;
        return sortentcolor(es.entid, b.es.entid);
    }
};

static vector<decalbatch> decalbatches;

static void mergedecals(decalrenderer &cur, vtxarray *va)
{
    elementset *texs = va->decalelems;
    int numtexs = va->decaltexs, offset = 0;

    if(firstbatch < 0)
    {
        firstbatch = decalbatches.length();
        numbatches = numtexs;
        loopi(numtexs-1)
        {
            decalbatches.add(decalbatch(texs[i], offset, va)).next = i+1;
            offset += texs[i].length;
        }
        decalbatches.add(decalbatch(texs[numtexs-1], offset, va));
        return;
    }

    int prevbatch = -1, curbatch = firstbatch, curtex = 0;
    do
    {
        decalbatch &b = decalbatches.add(decalbatch(texs[curtex], offset, va));
        offset += texs[curtex].length;

        int dir = -1;
        while(curbatch >= 0)
        {
            dir = b.compare(decalbatches[curbatch]);

            if(dir <= 0) break;

            prevbatch = curbatch;
            curbatch = decalbatches[curbatch].next;
        }

        if(!dir)
        {
            int last = curbatch, next;
            for(;;)
            {
                next = decalbatches[last].batch;
                if(next < 0) break;
                last = next;
            }

            if(last==curbatch)
            {
                b.batch = curbatch;
                b.next = decalbatches[curbatch].next;
                if(prevbatch < 0) firstbatch = decalbatches.length()-1;
                else decalbatches[prevbatch].next = decalbatches.length()-1;
                curbatch = decalbatches.length()-1;
            }
            else
            {
                b.batch = next;
                decalbatches[last].batch = decalbatches.length()-1;
            }
        }
        else
        {
            numbatches++;
            b.next = curbatch;

            if(prevbatch < 0) firstbatch = decalbatches.length()-1;
            else decalbatches[prevbatch].next = decalbatches.length()-1;

            prevbatch = decalbatches.length()-1;
        }
    }
    while(++curtex < numtexs);
}

static void resetdecalbatches()
{
    decalbatches.setsize(0);
    firstbatch = -1;
    numbatches = 0;
}

static void changevbuf(decalrenderer &cur, int pass, vtxarray *va)
{
    gle::bindvbo(va->vbuf);
    gle::bindebo(va->decalbuf);
    cur.vbuf = va->vbuf;

    vertex *vdata = (vertex *)0;
    gle::vertexpointer(sizeof(vertex), vdata->pos.v);
    gle::normalpointer(sizeof(vertex), vdata->norm.v, GL_BYTE, 4);
    gle::texcoord0pointer(sizeof(vertex), vdata->tc.v, GL_FLOAT, 3);
    gle::tangentpointer(sizeof(vertex), vdata->tangent.v, GL_BYTE);
}

static void changebatchtmus(decalrenderer &cur, int pass, decalbatch &b)
{
    if(b.slot.shader && b.slot.shader->type&SHADER_ENVMAP && b.es.envmap!=EMID_CUSTOM)
    {
        GLuint emtex = lookupenvmap(b.es.envmap);
        if(cur.textures[TEX_ENVMAP]!=emtex)
        {
            cur.tmu = TEX_ENVMAP;
            glActiveTexture_(GL_TEXTURE0 + TEX_ENVMAP);
            glBindTexture(GL_TEXTURE_CUBE_MAP, cur.textures[TEX_ENVMAP] = emtex);
        }
    }
    if(cur.tmu != 0)
    {
        cur.tmu = 0;
        glActiveTexture_(GL_TEXTURE0);
    }
}

static inline void bindslottex(decalrenderer &cur, int type, Texture *tex)
{
    if(tex->freed && !wanttexture(tex)) tex = notexture;
    if(cur.textures[type] != tex->id || tex->loading) // which can share its placeholder with others, but still has to be marked as used
    {
        if(cur.tmu != type)
        {
            cur.tmu = type;
            glActiveTexture_(GL_TEXTURE0 + type);
        }
        settexture(tex);
        cur.textures[type] = tex->id;
    }
}

static void updateslotcolor(decalrenderer &cur, int pass, DecalSlot &slot, ushort entid)
{
    vec4 colorscale = vec4(slot.getcolorscale(), 1);
    if(entid != USHRT_MAX)
    {
        const vector<extentity *> &ents = entities::getents();
        if(ents.inrange(entid) && ents[entid]->type == ET_DECAL)
        {
            if(ents[entid]->attrs[5] > 0 && ents[entid]->attrs[5] < 100) colorscale.w *= ents[entid]->attrs[5]/100.f;
            if(ents[entid]->attrs[6] > 0) colorscale.mul(vec::fromcolor(ents[entid]->attrs[6]));
            if(ents[entid]->attrs[7] || ents[entid]->attrs[8]) colorscale.mul(game::getpalette(ents[entid]->attrs[7], ents[entid]->attrs[8]));
        }
    }
    if(cur.colorscale != colorscale)
    {
        cur.colorscale = colorscale;
        GLOBALPARAMF(colorparams, colorscale.x, colorscale.y, colorscale.z, colorscale.w);
    }
}

static void changeslottmus(decalrenderer &cur, int pass, DecalSlot &slot)
{
    Texture *diffuse = slot.sts.empty() ? notexture : slot.sts[0].t;
    bindslottex(cur, TEX_DIFFUSE, diffuse);

    loopv(slot.sts)
    {
        Slot::Tex &t = slot.sts[i];
        switch(t.type)
        {
            case TEX_ENVMAP:
                if(t.t) bindslotenvmap(cur, t.t);
                break;
            case TEX_NORMAL:
            case TEX_GLOW:
            case TEX_DISPMAP:
                bindslottex(cur, t.type, t.t);
                break;
            case TEX_SPEC:
                if(t.combined < 0) bindslottex(cur, TEX_GLOW, t.t);
                break;
        }
    }
    if(cur.tmu != 0)
    {
        cur.tmu = 0;
        glActiveTexture_(GL_TEXTURE0);
    }

    cur.slot = &slot;
}

static inline void changeshader(decalrenderer &cur, int pass, decalbatch &b)
{
    DecalSlot &slot = b.slot;
    if(b.es.reuse)
    {
        VSlot &reuse = lookupvslot(b.es.reuse);
        if(pass) slot.shader->setvariant(0, 0, slot, reuse);
        else slot.shader->set(slot, reuse);
    }
    else if(pass) slot.shader->setvariant(0, 0, slot);
    else slot.shader->set(slot);
    cur.globals = GlobalShaderParamState::nextversion;
}

static void renderdecalbatch(decalrenderer &cur, int pass, decalbatch &b)
{
    gbatches++;
    for(decalbatch *curbatch = &b;; curbatch = &decalbatches[curbatch->batch])
    {
        ushort len = curbatch->es.length;
        if(len)
        {
            drawtris(len, (ushort *)0 + curbatch->va->decaloffset + curbatch->offset, curbatch->es.minvert, curbatch->es.maxvert);
            vtris += len/3;
        }
        if(curbatch->batch < 0) break;
    }
}

static void renderdecalbatches(decalrenderer &cur, int pass)
{
    cur.slot = NULL;
    int curbatch = firstbatch;
    while(curbatch >= 0)
    {
        decalbatch &b = decalbatches[curbatch];
        curbatch = b.next;

        if(pass && !b.slot.shader->numvariants(0)) continue;

        if(cur.vbuf != b.va->vbuf) changevbuf(cur, pass, b.va);
        changebatchtmus(cur, pass, b);
        if(cur.slot != &b.slot)
        {
            changeslottmus(cur, pass, b.slot);
            updateslotcolor(cur, pass, b.slot, b.es.entid);
            changeshader(cur, pass, b);
        }
        else
        {
            updateslotcolor(cur, pass, b.slot, b.es.entid);
            updateshader(cur);
        }

        renderdecalbatch(cur, pass, b);
    }

    resetdecalbatches();
}

void setupdecals(decalrenderer &cur)
{
    gle::enablevertex();
    gle::enablenormal();
    gle::enabletexcoord0();
    gle::enabletangent();

    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    enablepolygonoffset(GL_POLYGON_OFFSET_FILL);

    GLOBALPARAMF(colorparams, 1, 1, 1, 1);
}

void cleanupdecals(decalrenderer &cur)
{
    disablepolygonoffset(GL_POLYGON_OFFSET_FILL);
    glDisable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    maskgbuffer("cnd");

    gle::disablevertex();
    gle::disablenormal();
    gle::disabletexcoord0();
    gle::disabletangent();

    gle::clearvbo();
    gle::clearebo();
}

VAR(0, batchdecals, 0, 1, 1);

void renderdecals()
{
    vtxarray *decalva;
    for(decalva = visibleva; decalva; decalva = decalva->next) if(decalva->decaltris && decalva->occluded < OCCLUDE_BB) break;
    if(!decalva) return;

    decalrenderer cur;

    setupdecals(cur);
    resetdecalbatches();

    if(maxdualdrawbufs)
    {
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC1_ALPHA);
        maskgbuffer("c");
        for(vtxarray *va = decalva; va; va = va->next) if(va->decaltris && va->occluded < OCCLUDE_BB)
        {
            mergedecals(cur, va);
            if(!batchdecals && decalbatches.length()) renderdecalbatches(cur, 0);
        }
        if(decalbatches.length()) renderdecalbatches(cur, 0);

        if(usepacknorm())
        {
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
        }
        else glBlendFunc(GL_SRC1_ALPHA, GL_ONE_MINUS_SRC1_ALPHA);
        maskgbuffer("n");
        cur.vbuf = 0;
        for(vtxarray *va = decalva; va; va = va->next) if(va->decaltris && va->occluded < OCCLUDE_BB)
        {
            mergedecals(cur, va);
            if(!batchdecals && decalbatches.length()) renderdecalbatches(cur, 1);
        }
        if(decalbatches.length()) renderdecalbatches(cur, 1);
    }
    else
    {
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
        maskgbuffer("cn");
        for(vtxarray *va = decalva; va; va = va->next) if(va->decaltris && va->occluded < OCCLUDE_BB)
        {
            mergedecals(cur, va);
            if(!batchdecals && decalbatches.length()) renderdecalbatches(cur, 0);
        }
        if(decalbatches.length()) renderdecalbatches(cur, 0);
    }

    cleanupdecals(cur);
}

struct shadowmesh
{
    vec origin;
    float radius;
    vec spotloc;
    int spotangle;
    int type;
    int draws[2]; // a spot light's one list, or a point light's two, for the sides that keep and flip the culling of +X, as in SHADOWSIDEGROUP
};

struct shadowdraw
{
    GLuint ebuf, vbuf;
    int offset, tris, next;
    ushort minvert, maxvert;
    int sides; // the sides of a point light's shadow its triangles are in
};

struct shadowverts
{
    static const int SIZE = 1<<13;
    int table[SIZE];
    vector<vec> verts;
    vector<int> chain;

    shadowverts() { clear(); }

    void clear()
    {
        memset(table, -1, sizeof(table));
        chain.setsize(0);
        verts.setsize(0);
    }

    int add(const vec &v)
    {
        uint h = hthash(v)&(SIZE-1);
        for(int i = table[h]; i>=0; i = chain[i]) if(verts[i] == v) return i;
        if(verts.length() >= int(USHRT_MAX)) return -1;
        verts.add(v);
        chain.add(table[h]);
        return table[h] = verts.length()-1;
    }
} shadowverts;
vector<ushort> shadowtris[2];
vector<GLuint> shadowvbos;
hashtable<int, shadowmesh> shadowmeshes;
vector<shadowdraw> shadowdraws;

struct shadowdrawinfo
{
    int last, sides;
    ushort minvert, maxvert;

    shadowdrawinfo() : last(-1) { reset(); }

    void reset() { minvert = USHRT_MAX; maxvert = 0; sides = 0; }
};

static void flushshadowmeshdraws(shadowmesh &m, int lists, shadowdrawinfo draws[2])
{
    int numindexes = 0;
    loopi(lists) numindexes += shadowtris[i].length();
    if(!numindexes) return;

    GLuint ebuf = 0, vbuf = 0;
    glGenBuffers_(1, &ebuf);
    glGenBuffers_(1, &vbuf);
    ushort *indexes = new ushort[numindexes];
    int offset = 0;
    loopi(lists) if(shadowtris[i].length())
    {
        if(draws[i].last < 0) m.draws[i] = shadowdraws.length();
        else shadowdraws[draws[i].last].next = shadowdraws.length();
        draws[i].last = shadowdraws.length();

        shadowdraw &d = shadowdraws.add();
        d.ebuf = ebuf;
        d.vbuf = vbuf;
        d.offset = offset;
        d.tris = shadowtris[i].length()/3;
        d.minvert = draws[i].minvert;
        d.maxvert = draws[i].maxvert;
        d.sides = draws[i].sides;
        d.next = -1;

        memcpy(indexes + offset, shadowtris[i].getbuf(), shadowtris[i].length()*sizeof(ushort));
        offset += shadowtris[i].length();

        shadowtris[i].setsize(0);
        draws[i].reset();
    }

    gle::bindebo(ebuf);
    glBufferData_(GL_ELEMENT_ARRAY_BUFFER, numindexes*sizeof(ushort), indexes, GL_STATIC_DRAW);
    gle::clearebo();
    delete[] indexes;

    gle::bindvbo(vbuf);
    glBufferData_(GL_ARRAY_BUFFER, shadowverts.verts.length()*sizeof(vec), shadowverts.verts.getbuf(), GL_STATIC_DRAW);
    gle::clearvbo();
    shadowverts.clear();

    shadowvbos.add(ebuf);
    shadowvbos.add(vbuf);
}

static inline void addshadowmeshtri(shadowmesh &m, int lists, shadowdrawinfo draws[2], const vec &v0, const vec &v1, const vec &v2)
{
    extern int smcullside;
    vec l0 = vec(v0).sub(shadoworigin);
    float side = l0.scalartriple(vec(v1).sub(v0), vec(v2).sub(v0));
    if(smcullside ? side > 0 : side < 0) return;
    vec l1 = vec(v1).sub(shadoworigin), l2 = vec(v2).sub(shadoworigin);
    if(l0.squaredlen() > shadowradius*shadowradius && l1.squaredlen() > shadowradius*shadowradius && l2.squaredlen() > shadowradius*shadowradius)
        return;
    int sidemask = 0;
    switch(m.type)
    {
        case SM_SPOT: sidemask = bbinsidespot(shadoworigin, shadowdir, shadowspot, ivec(vec(v0).min(v1).min(v2)), ivec(vec(v0).max(v1).max(v2).add(1))) ? 1 : 0; break;
        case SM_CUBEMAP: sidemask = calctrisidemask(l0.div(shadowradius), l1.div(shadowradius), l2.div(shadowradius), shadowbias); break;
    }
    if(!sidemask) return;
    if(shadowverts.verts.length() + 3 >= int(USHRT_MAX)) flushshadowmeshdraws(m, lists, draws);
    int i0 = shadowverts.add(v0), i1 = shadowverts.add(v1), i2 = shadowverts.add(v2);
    ushort minvert = min(i0, min(i1, i2)), maxvert = max(i0, max(i1, i2));
    loopk(lists)
    {
        int insides = m.type == SM_CUBEMAP ? sidemask&SHADOWSIDEGROUP(k) : sidemask; // a point light's lists each hold the triangles in any side of their group, drawn into all of them at once
        if(!insides) continue;
        shadowdrawinfo &d = draws[k];
        d.minvert = min(d.minvert, minvert);
        d.maxvert = max(d.maxvert, maxvert);
        d.sides |= insides;
        shadowtris[k].add(i0);
        shadowtris[k].add(i1);
        shadowtris[k].add(i2);
    }
}

static void genshadowmeshtris(shadowmesh &m, int lists, shadowdrawinfo draws[2], ushort *edata, int numtris, vertex *vdata)
{
    for(int j = 0; j < 3*numtris; j += 3) addshadowmeshtri(m, lists, draws, vdata[edata[j]].pos, vdata[edata[j+1]].pos, vdata[edata[j+2]].pos);
}

static vector<uchar> shadowmeshlinked; // map models with links, or linked to, which rails can move and triggers can change, so they're left out of the meshes

static void genshadowmeshmapmodels(shadowmesh &m, int lists, shadowdrawinfo draws[2])
{
    const vector<extentity *> &ents = entities::getents();
    for(octaentities *oe = shadowmms; oe; oe = oe->rnext) loopvk(oe->mapmodels)
    {
        int n = oe->mapmodels[k];
        extentity &e = *ents[n];
        if(e.flags&(EF_NOVIS|EF_NOSHADOW) || !mapmodelvisible(e, n)) continue;
        if(e.attrs[10] || e.attrs[11] || e.attrs[12] || (shadowmeshlinked.inrange(n) && shadowmeshlinked[n])) continue; // spins with the time or may move
        e.flags |= EF_RENDER;
    }
    vector<triangle> tris;
    for(octaentities *oe = shadowmms; oe; oe = oe->rnext) loopvj(oe->mapmodels)
    {
        extentity &e = *ents[oe->mapmodels[j]];
        if(!(e.flags&EF_RENDER)) continue;
        e.flags &= ~EF_RENDER;


        model *mm = loadmapmodel(e.attrs[0]);
        if(!mm || !mm->shadow || mm->animated() || mm->pose(e.attrs[2], 0) || (mm->alphashadow && mm->alphatested())) continue;

        mapmodelplace place(e);
        matrix4x3 orient(place.orient(), place.o);
        orient.scale(place.scale);

        vec center;
        float radius = mm->boundsphere(center)*place.scale;
        center = orient.transform(center);
        if(shadowculled(center, radius, 1)) continue; // too small even in the finest shadow the light can have, so it's left out at any size
        if(lodmodels && mm->haslod()) // the LOD for its size in the finest shadow the light can have, as the camera could be anywhere
        {
            float lodradius = radius*(e.attrs[17] > 0 ? e.attrs[17]/100.0f : 1), texels = shadowtexelscale(center, 1);
            model *lm = texels > 0 ? mm->bestlod(4*lodradius*lodradius*texels*texels, lodmodelshadow) : NULL;
            if(lm)
            {
                if(!lm->shadow || (lm->alphashadow && lm->alphatested())) continue; // left to be drawn with the light
                mm = lm;
            }
        }

        tris.setsize(0);
        mm->genshadowmesh(tris, orient);

        loopv(tris)
        {
            triangle &t = tris[i];
            if(place.mirrored()) swap(t.b, t.c); // it's culled by which way it winds
            addshadowmeshtri(m, lists, draws, t.a, t.b, t.c);
        }

        e.flags |= EF_SHADOWMESH;
    }
}

static void genshadowmesh(int idx, extentity &e)
{
    shadowmesh m;
    m.type = calcshadowinfo(e, m.origin, m.radius, m.spotloc, m.spotangle, shadowbias);
    if(!m.type) return;
    memset(m.draws, -1, sizeof(m.draws));

    shadowmapping = m.type;
    shadoworigin = m.origin;
    shadowradius = m.radius;
    shadowmapsize = calcshadowmapsize(m.radius, m.spotangle, 0) - (m.type == SM_SPOT ? 0 : (smfilter > 2 ? smborder2 : smborder)); // the finest it can be
    shadowdir = m.type == SM_SPOT ? vec(m.spotloc).sub(m.origin).normalize() : vec(0, 0, 0);
    shadowspot = m.spotangle;

    findshadowvas();
    findshadowmms();

    int lists = m.type == SM_SPOT ? 1 : 2;
    shadowdrawinfo draws[2];
    for(vtxarray *va = shadowva; va; va = va->rnext) if(va->shadowmask)
    {
        if(va->tris) genshadowmeshtris(m, lists, draws, va->edata + va->eoffset, va->tris, va->vdata);
        if(getskyshadow() && va->sky) genshadowmeshtris(m, lists, draws, va->skydata + va->skyoffset, va->sky/3, va->vdata);
    }
    if(shadowmms) genshadowmeshmapmodels(m, lists, draws);
    flushshadowmeshdraws(m, lists, draws);

    shadowmeshes[idx] = m;

    shadowmapping = 0;
}

static int nextshadowmesh = -1; // while they're made during play, the entity to go on from

void clearshadowmeshes()
{
    nextshadowmesh = -1;
    changedmapmodels(); // shadows hold which map models have their own shadow mesh
    if(shadowvbos.length()) { glDeleteBuffers_(shadowvbos.length(), shadowvbos.getbuf()); shadowvbos.setsize(0); }
    if(shadowmeshes.numelems)
    {
        vector<extentity *> &ents = entities::getents();
        loopv(ents)
        {
            extentity &e = *ents[i];
            if(e.flags&EF_VIRTUAL) continue;
            if(e.flags&EF_SHADOWMESH) e.flags &= ~EF_SHADOWMESH;
        }
    }
    shadowmeshes.clear();
    shadowdraws.setsize(0);
}

VARF(0, smmesh, 0, 1, 1, { if(!smmesh) clearshadowmeshes(); });

static void linkshadowmeshes()
{
    vector<extentity *> &ents = entities::getents();
    shadowmeshlinked.setsize(0);
    loopv(ents) shadowmeshlinked.add(0);
    loopv(ents) if(!ents[i]->links.empty())
    {
        shadowmeshlinked[i] = 1;
        loopvj(ents[i]->links) if(shadowmeshlinked.inrange(ents[i]->links[j])) shadowmeshlinked[ents[i]->links[j]] = 1;
    }
}

static inline bool hasshadowmesh(const extentity &e) { return e.type == ET_LIGHT && !(e.flags&EF_VIRTUAL) && !(e.attrs[6]&L_COLOURONLY); }

void genshadowmeshes(bool loading)
{
    assetowner owner(ASSET_WORLD);
    clearshadowmeshes();
    if(!smmesh || (loading && waitshadowmeshes())) return;

    if(loading) progress(0, "Generating shadow meshes..");

    linkshadowmeshes();
    vector<extentity *> &ents = entities::getents();
    loopv(ents) if(hasshadowmesh(*ents[i])) genshadowmesh(i, *ents[i]);
}

// starts making them again during play, where a light without one yet draws all of its shadow itself
void queueshadowmeshes()
{
    clearshadowmeshes();
    if(!smmesh) return;
    linkshadowmeshes();
    nextshadowmesh = 0;
}

bool makingshadowmeshes() { return nextshadowmesh >= 0; }

// makes the next of them for about this long
void updateshadowmeshes(int millis)
{
    if(nextshadowmesh < 0) return;
    assetowner owner(ASSET_WORLD);
    vector<extentity *> &ents = entities::getents();
    int start = getclockticks();
    while(ents.inrange(nextshadowmesh))
    {
        int n = nextshadowmesh++;
        if(!hasshadowmesh(*ents[n])) continue;
        genshadowmesh(n, *ents[n]);
        if(int(getclockticks()) - start >= millis) return;
    }
    nextshadowmesh = -1;
    changedmapmodels(); // what lights hold of them since the start doesn't say which have a mesh
}

// the LODs baked into them follow the shadow sizes, so they're made again when those change
void changedshadowmeshes()
{
    if(shadowmeshes.numelems) genshadowmeshes(false);
}

shadowmesh *findshadowmesh(int idx, extentity &e)
{
    shadowmesh *m = shadowmeshes.access(idx);
    if(!m || m->type != shadowmapping || m->origin != shadoworigin || m->radius < shadowradius) return NULL;
    switch(m->type)
    {
        case SM_SPOT:
        {
            int slight = -1;
            if(!getlightfx(e, NULL, &slight)) return NULL;
            const vector<extentity *> &ents = entities::getents();
            if(!ents.inrange(slight) || m->spotloc != ents[slight]->o || m->spotangle < clamp(int(ents[slight]->attrs[1]), 1, 89)) return NULL;
            break;
        }
    }
    return m;
}

// with sides, draws a point light's mesh into all those sides at once, which must cull the same way, otherwise into shadowside
void rendershadowmesh(shadowmesh *m, int sides)
{
    int mask = m->type == SM_CUBEMAP ? (sides ? sides : 1<<shadowside) : 0, draw = m->draws[mask&SHADOWSIDEGROUP(1) ? 1 : 0];
    if(draw < 0) return;

    SETSHADER(smworld);
    shadowworldsides = -1;

    gle::enablevertex();

    GLuint ebuf = 0, vbuf = 0;
    while(draw >= 0)
    {
        shadowdraw &d = shadowdraws[draw];
        if(ebuf != d.ebuf) { gle::bindebo(d.ebuf); ebuf = d.ebuf; }
        if(vbuf != d.vbuf) { gle::bindvbo(d.vbuf); vbuf = d.vbuf; gle::vertexpointer(sizeof(vec), 0); }
        draw = d.next;
        if(mask && !(d.sides&mask)) continue;
        drawshadowtris(3*d.tris, (ushort *)0 + d.offset, d.minvert, d.maxvert, sides ? d.sides&sides : 0);
        xtravertsva += 3*d.tris;
    }

    gle::disablevertex();
    gle::clearebo();
    gle::clearvbo();
}
