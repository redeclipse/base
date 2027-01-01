struct mdlrecord;

enum { MDL_MD2 = 0, MDL_MD3, MDL_MD5, MDL_OBJ, MDL_SMD, MDL_IQM, NUMMODELTYPES };
enum { MDL_BLEND_TEST = 0, MDL_BLEND_ALPHA };

struct parenttag
{
    char *name;
    matrix4x3 matrix;

    parenttag() : name(NULL) {}
    ~parenttag() { DELETEA(name); }
};

static inline uint nextanimkey() { static uint last = 0; return ++last; } // never used again, unlike an address

#define MAXPOSEBIHS 32 // poses of a model that can have triangles before those out of use lose theirs
#define POSEBIHTIME 10000
#define POSEFLIPPED 720 // added to the pitch of one that's upside down

// the shape of a model at a pitch only some of its bones turn with
struct modelpose
{
    int pitch, used;
    vec center, radius;
    BIH *bih;
    vector<vec *> verts; // what the triangles are made of
    int numverts;

    modelpose(int pitch) : pitch(pitch), used(0), center(0, 0, 0), radius(0, 0, 0), bih(NULL), numverts(0) {}
    ~modelpose() { clear(); }

    void clear()
    {
        DELETEP(bih);
        loopv(verts) delete[] verts[i];
        verts.shrink(0);
        numverts = 0;
    }

    bool flipped() const { return pitch >= POSEFLIPPED/2; }
    int angle() const { return flipped() ? pitch - POSEFLIPPED : pitch; }

    size_t memsize() const { return sizeof(modelpose) + numverts*sizeof(vec) + (bih ? bih->memsize() : 0); }
};

// a simpler version of a model, used when it's narrower on screen than a size
struct lodmdl
{
    char *name;
    float sqpixels, dist;
    bool written, measured; // somebody wrote its size or distance, and it has a line for its shape error
    float error; // how far its surface is from the model's, as a fraction of the model's width, or 0 if that isn't known
    uint checksum; // of the meshes that was measured with
    model *m;

    lodmdl() : name(NULL), sqpixels(0), dist(0), written(false), measured(false), error(0), checksum(0), m(NULL) {}
    ~lodmdl() { DELETEA(name); }

    bool unmeasured() const { return !written && error <= 0; } // so there's no telling when to use it
};

struct model;
extern float lodmodelerror;
extern const char * const modelformats[NUMMODELTYPES];
extern model *loadmodelnow(const char *name, model *parent = NULL);

struct model
{
    char *name;
    uint key; // see animkey
    float spinyaw, spinpitch, spinroll, offsetyaw, offsetpitch, offsetroll;
    bool shadow, alphashadow;
    float wind, scale;
    vec translate, windback;
    BIH *bih;
    vector<modelpose *> poses;
    vec bbcenter, bbradius, bbextend, collidecenter, collideradius;
    vector<vec> outline; // the furthest out it goes each way, for a body made from it
    float rejectradius, height, collidexyradius, collideheight;
    char *collidemodel;
    int collide, batch;
    int shadowgroup, shadowgroupgen; // where a light's shadow lists its instances, while shadowgroupgen is current
    int shadowinfo; // what lights' gathering asks of it, worked out the first time, or -1
    vector<parenttag> parenttags;
    model *parentlod;
    int wanted; // the world it was last asked for in, see assetworld
    int arrived; // when it loaded if that was during play, while it fades in
    bool scenery; // it's one of the map's models
    bool faded; // an entity of the map draws it partly see-through
    bool held; // it's loaded, but isn't there for anything else until its shaders are
    int skinned; // the world its skins had all loaded in, so they needn't be asked for again

    model(const char *name) : name(name ? newstring(name) : NULL), key(nextanimkey()), spinyaw(0), spinpitch(0), spinroll(0), offsetyaw(0), offsetpitch(0), offsetroll(0),
        shadow(true), alphashadow(true),
        wind(0.0f), scale(1.0f), translate(0, 0, 0), windback(0, 0, 0), bih(0),
            bbcenter(0, 0, 0), bbradius(-1, -1, -1), bbextend(0, 0, 0), collidecenter(0, 0, 0), collideradius(-1, -1, -1), rejectradius(-1),
                height(0.9f), collidexyradius(0), collideheight(0), collidemodel(NULL), collide(COLLIDE_OBB), batch(-1), shadowgroup(-1), shadowgroupgen(-1), shadowinfo(-1), parentlod(NULL), wanted(0), arrived(0), scenery(false), faded(false), held(false), skinned(0) {}
    virtual ~model() { DELETEA(name); DELETEP(bih); poses.deletecontents(); }
    virtual void calcbb(vec &center, vec &radius) = 0;
    virtual void calctransform(matrix4x3 &m) = 0;
    virtual int intersect(int anim, modelstate *state, dynent *d, const vec &o, const vec &ray, float &dist, int mode = 0) = 0;
    virtual void render(int anim, modelstate *state, dynent *d = NULL) = 0;
    virtual bool load(model *parent) = 0;
    virtual int type() const = 0;
    virtual BIH *setBIH() { return NULL; }
    virtual bool envmapped() const { return false; }
    virtual bool skeletal() const { return false; }
    virtual bool instanceable() const { return false; } // its instances differ only in what their records hold, so they can share draws
    virtual bool animated() const
    {
        if(spinyaw || spinpitch || spinroll || wind) return true;
        return false;
    }
    virtual bool windonly() const { return wind && !spinyaw && !spinpitch && !spinroll; } // the wind is all that moves it
    bool spins() const { return spinyaw || spinpitch || spinroll; } // it turns with the time by itself
    virtual uint animkey() { return key; } // what a dynent's animation blending belongs to, shared by detail levels with one skeleton
    virtual int animlength(int anim, dynent *d = NULL, int basetime = 0, bool motion = false) const { return 0; } // motion stops at the last frame, without the time it's held for
    virtual bool pitched() const { return true; }
    virtual bool pitches() const { return pitched(); } // all of it turns with its pitch, by itself or by its bones, rather than none or some
    virtual bool pitchesparts() const { return false; } // only some of its bones turn with its pitch
    virtual void genpose(modelpose &p, bool tris) {} // its box, or its triangles
    virtual bool alphatested() const { return false; }
    virtual bool alphablended() const { return false; }
    virtual bool needscolor() const { return wind != 0.0f; }

    virtual void setshader(Shader *shader) {}
    virtual void setenvmap(float envmapmin, float envmapmax, Texture *envmap) {}
    virtual void setspec(float spec) {}
    virtual void setgloss(int gloss) {}
    virtual void setglow(float glow, float glowdelta, float glowpulse) {}
    virtual void setalphatest(float alpha) {}
    virtual void setdither(bool dither) {}
    virtual void setblend(float blend) {}
    virtual void setblendmode(int mode) {}
    virtual void setfullbright(float fullbright) {}
    virtual void setcullface(int cullface) {}
    virtual void setcullaura(bool cullaura) {}
    virtual void setcolor(const vec &color) {}
    virtual void setmaterial(int material1, int material2, int material3, float split) {}
    virtual void setmixer(int) {}

    virtual void genshadowmesh(vector<triangle> &tris, const matrix4x3 &orient) {}
    virtual void preloadBIH() { if(!bih) setBIH(); }
    virtual void preloadshaders() {}
    virtual void preloadmeshes() {}
    virtual void wanttextures() {}
    virtual void askskins() {} // says the match can show it at any moment
    virtual void measureskins(float pixels, Texture *mixer = NULL) {} // notes how much of the screen they cover, for one unit covering that many pixels
    virtual bool requestskins(int priority, bool map = false) { return true; } // true once they're all there
    virtual void needskins() {} // keeps what rays need of those that can be seen through
    virtual void forgetshaders() {}
    virtual void cleanup() {}
    virtual void countmem(modelmem &m) { if(bih) m.bih += bih->memsize(); loopv(poses) m.bih += poses[i]->memsize(); }

    virtual void startrender() {}
    virtual void endrender() {}
    virtual void collectinstance(int anim, modelstate *state, dynent *d) {}
    virtual void drawinstances(int anim, modelstate *state, dynent *d, int n, GLuint envmap) {}
    virtual void patchwind(mdlrecord &r, const entmodelstate *state, dynent *d) {}

    // which of its poses it has at a pitch, or 0 where that doesn't change its shape
    int pose(int pitch, int flips) const
    {
        pitch %= 360;
        return pitch && !pitches() && pitchesparts() ? (flips&MDL_FLIPV ? pitch + POSEFLIPPED : pitch) : 0;
    }

    modelpose &getpose(int pitch)
    {
        loopv(poses) if(poses[i]->pitch == pitch) return *poses[i];
        modelpose &p = *poses.add(new modelpose(pitch));
        genpose(p, false);
        p.radius.add(bbextend);
        return p;
    }

    // its triangles for rays and collisions, in a pose
    BIH *getBIH(int pose = 0)
    {
        if(!pose) return bih ? bih : setBIH();
        modelpose &p = getpose(pose);
        p.used = totalmillis;
        if(p.bih) return p.bih;
        int built = 0;
        loopv(poses) if(poses[i]->bih) built++;
        if(built >= MAXPOSEBIHS) loopv(poses) if(totalmillis - poses[i]->used > POSEBIHTIME) poses[i]->clear(); // editing can go through every pitch there is
        genpose(p, true);
        return p.bih;
    }

    // has its boxes and triangles worked out again when they're next needed
    void resetshape()
    {
        bbradius = collideradius = vec(-1, -1, -1);
        outline.shrink(0);
        DELETEP(bih);
        poses.deletecontents();
    }

    void boundbox(vec &center, vec &radius)
    {
        if(bbradius.x < 0)
        {
            calcbb(bbcenter, bbradius);
            bbradius.add(bbextend);
        }
        center = bbcenter;
        radius = bbradius;
    }

    void boundbox(vec &center, vec &radius, int pose)
    {
        if(!pose) { boundbox(center, radius); return; }
        const modelpose &p = getpose(pose);
        center = p.center;
        radius = p.radius;
    }

    void fitcollision(vec &center, vec &radius) const
    {
        if(collidexyradius)
        {
            center.x = center.y = 0;
            radius.x = radius.y = collidexyradius;
        }
        if(collideheight) center.z = radius.z = collideheight/2;
    }

    float collisionbox(vec &center, vec &radius, int pose)
    {
        if(!pose) return collisionbox(center, radius);
        boundbox(center, radius, pose);
        fitcollision(center, radius);
        return vec(center).abs().add(radius).magnitude();
    }

    float collisionbox(vec &center, vec &radius)
    {
        if(collideradius.x < 0)
        {
            boundbox(collidecenter, collideradius);
            fitcollision(collidecenter, collideradius);
            rejectradius = vec(collidecenter).abs().add(collideradius).magnitude();
        }
        center = collidecenter;
        radius = collideradius;
        return rejectradius;
    }

    float boundsphere(vec &center)
    {
        vec radius;
        boundbox(center, radius);
        return radius.magnitude();
    }

    float above()
    {
        vec center, radius;
        boundbox(center, radius);
        return center.z+radius.z;
    }

    virtual void addlod(const char *str, float pixels, float dist) {}
    virtual void addloderror(const char *str, float error, uint checksum) {}
    virtual vector<lodmdl> *getlods() { return NULL; }
    virtual void sizelods() {}
    virtual void measuremeshes(vector<BIH::mesh> &meshes) {} // the triangles it has at rest
    virtual void meshfiles(vector<const char *> &files) {} // where they come from
    virtual model *bestlod(float sqpixels, int shift, uchar *held = NULL, float keep = 1) { return NULL; }
    virtual model *getheldlod(uchar held) { return NULL; }
    virtual void loadlods(bool msg) {}
    virtual void forgetlod(model *m) {}
    virtual bool haslod() const { return false; }
};

