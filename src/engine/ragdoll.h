VAR(0, ragdolltimestepmin, 1, 10, 50);
VAR(0, ragdolltimestepmax, 1, 20, 50);
FVAR(0, ragdollrotfric, 0, 0.85f, 1);
FVAR(0, ragdollrotfricstop, 0, 0.1f, 1);
FVAR(0, ragdolltouch, 0, 2, 100); // how far outside its points something still touches it, as they don't cover all of it
FVAR(0, ragdollpushrange, 0.1f, 6, 1000); // how far from where it was pushed the push is half of what it was there
FVAR(0, ragdollpushmax, 0, 400, 1e4f); // the fastest a push can get it moving, so that it can't go through a wall in one step

FVAR(0, ragdollrigidelasticity, 0, 0.4f, 1); // how much of its speed a rigid one keeps as it bounces

struct ragdollskel
{
    struct vert
    {
        vec pos;
        float radius, weight;
    };

    struct tri
    {
        int vert[3];

        bool shareverts(const tri &t) const
        {
            loopi(3) loopj(3) if(vert[i] == t.vert[j]) return true;
            return false;
        }
    };

    struct distlimit
    {
        int vert[2];
        float mindist, maxdist;
    };

    struct rotlimit
    {
        int tri[2];
        float maxangle, maxtrace;
        matrix3 middle;
    };

    struct rotfriction
    {
        int tri[2];
        matrix3 middle;
    };

    struct joint
    {
        int bone, tri, vert[3];
        float weight;
        matrix4x3 orient;
    };

    struct reljoint
    {
        int bone, parent;
    };

    bool loaded, animjoints;
    int eye;
    vector<vert> verts;
    vector<tri> tris;
    vector<distlimit> distlimits;
    vector<rotlimit> rotlimits;
    vector<rotfriction> rotfrictions;
    vector<joint> joints;
    vector<reljoint> reljoints;

    ragdollskel() : loaded(false), animjoints(false), eye(-1) {}

    void setupjoints()
    {
        loopv(verts) verts[i].weight = 0;
        loopv(joints)
        {
            joint &j = joints[i];
            j.weight = 0;
            vec pos(0, 0, 0);
            loopk(3) if(j.vert[k]>=0)
            {
                pos.add(verts[j.vert[k]].pos);
                j.weight++;
                verts[j.vert[k]].weight++;
            }
            if(j.weight) j.weight = 1/j.weight;
            pos.mul(j.weight);

            tri &t = tris[j.tri];
            matrix4x3 &m = j.orient;
            const vec &v1 = verts[t.vert[0]].pos,
                      &v2 = verts[t.vert[1]].pos,
                      &v3 = verts[t.vert[2]].pos;
            m.a = vec(v2).sub(v1).normalize();
            m.c.cross(m.a, vec(v3).sub(v1)).normalize();
            m.b.cross(m.c, m.a);
            m.d = pos;
            m.transpose();
        }
        loopv(verts) if(verts[i].weight) verts[i].weight = 1/verts[i].weight;
        reljoints.shrink(0);
    }

    void setuprotfrictions()
    {
        rotfrictions.shrink(0);
        loopv(tris) for(int j = i+1; j < tris.length(); j++) if(tris[i].shareverts(tris[j]))
        {
            rotfriction &r = rotfrictions.add();
            r.tri[0] = i;
            r.tri[1] = j;
        }
    }

    void setup()
    {
        setupjoints();
        setuprotfrictions();

        loaded = true;
    }

    void addreljoint(int bone, int parent)
    {
        reljoint &r = reljoints.add();
        r.bone = bone;
        r.parent = parent;
    }
};

// what makes one rigid, for a model without a skeleton for it: its points keep their places around the middle, and all of the model turns with them
struct rigidshape
{
    vector<vec> verts; // around the middle, as they were at the start
    vec middle, o;
    float yaw, pitch, roll, core; // core: how far the nearest side of it is from the middle
    quat turn; // since the start

    rigidshape() : middle(0, 0, 0), o(0, 0, 0), yaw(0), pitch(0), roll(0), core(0), turn(0, 0, 0, 1) {}

    vec turned(int i) const { return turn.rotate(verts[i]); }
};

struct ragdolldata
{
    struct vert
    {
        vec oldpos, pos, newpos, undo;
        float weight;
        bool collided, stuck;

        vert() : oldpos(0, 0, 0), pos(0, 0, 0), newpos(0, 0, 0), undo(0, 0, 0), weight(0), collided(false), stuck(true) {}
    };

    static vector<ragdolldata *> all;

    ragdollskel *skel;
    dynent *owner;
    int millis, collidemillis, collisions, floating, lastmove, unsticks;
    vec offset, center;
    float radius, ztop, zbottom, timestep, scale;
    vert *verts;
    matrix3 *tris;
    matrix4x3 *animjoints;
    dualquat *reljoints;
    rigidshape *rigid; // has a skeleton of its own with nothing but points
    bool mirrored; // of a model drawn as its mirror image

    ragdolldata(ragdollskel *skel, dynent *owner, float scale = 1, bool mirrored = false)
        : skel(skel),
          owner(owner),
          millis(lastmillis),
          collidemillis(0),
          collisions(0),
          floating(0),
          lastmove(lastmillis),
          unsticks(INT_MAX),
          radius(0),
          timestep(0),
          scale(scale),
          verts(new vert[skel->verts.length()]),
          tris(new matrix3[skel->tris.length()]),
          animjoints(!skel->animjoints || skel->joints.empty() ? NULL : new matrix4x3[skel->joints.length()]),
          reljoints(skel->reljoints.empty() ? NULL : new dualquat[skel->reljoints.length()]),
          rigid(NULL),
          mirrored(mirrored)
    {
        all.add(this);
    }

    ~ragdolldata()
    {
        all.removeobj(this);
        delete[] verts;
        delete[] tris;
        if(animjoints) delete[] animjoints;
        if(reljoints) delete[] reljoints;
        if(rigid)
        {
            delete rigid;
            delete skel;
        }
    }

    void calcanimjoint(int i, const matrix4x3 &anim)
    {
        if(!animjoints) return;
        ragdollskel::joint &j = skel->joints[i];
        vec pos(0, 0, 0);
        loopk(3) if(j.vert[k]>=0) pos.add(verts[j.vert[k]].pos);
        pos.mul(j.weight);

        ragdollskel::tri &t = skel->tris[j.tri];
        matrix4x3 m;
        const vec &v1 = verts[t.vert[0]].pos,
                  &v2 = verts[t.vert[1]].pos,
                  &v3 = verts[t.vert[2]].pos;
        m.a = vec(v2).sub(v1).normalize();
        m.c.cross(m.a, vec(v3).sub(v1)).normalize();
        m.b.cross(m.c, m.a);
        m.d = pos;
        animjoints[i].transposemul(m, anim);
    }

    void calctris()
    {
        loopv(skel->tris)
        {
            ragdollskel::tri &t = skel->tris[i];
            matrix3 &m = tris[i];
            const vec &v1 = verts[t.vert[0]].pos,
                      &v2 = verts[t.vert[1]].pos,
                      &v3 = verts[t.vert[2]].pos;
            m.a = vec(v2).sub(v1).normalize();
            m.c.cross(m.a, vec(v3).sub(v1)).normalize();
            m.b.cross(m.c, m.a);
            if(mirrored) m.c.neg(); // a cross product comes out reversed in a mirror, and this leaves the axes the mirror image of the others
        }
    }

    void calcboundsphere()
    {
        center = vec(0, 0, 0);
        loopv(skel->verts) center.add(verts[i].pos);
        center.div(skel->verts.length());
        radius = ztop = 0;
        zbottom = 1e16f;
        loopv(skel->verts)
        {
            radius = max(radius, verts[i].pos.dist(center));
            ztop = max(ztop, verts[i].pos.z);
            zbottom = min(zbottom, verts[i].pos.z);
        }
        ztop -= center.z;
        zbottom -= center.z;
    }

    void init(dynent *d)
    {
        float ts = ragdolltimestepmin/1000.0f;
        loopv(skel->verts) (verts[i].oldpos = verts[i].pos).sub(vec(d->vel).add(d->falling).mul(ts));
        timestep = ts;

        calctris();
        calcboundsphere();
        offset = d->o;
        offset.sub(skel->eye >= 0 ? verts[skel->eye].pos : center);
        offset.z += (d->height + d->aboveeye)/2;
    }

    void move(dynent *pl, int millis);
    void updatepos();
    void constrain();
    void matchshape();
    void constrainrigid();
    void returnrigid();
    void blockrigid(const vec &from);
    void unstickrigid(float speed);
    void constraindist();
    void applyrotlimit(ragdollskel::tri &t1, ragdollskel::tri &t2, float angle, const vec &axis);
    void constrainrot();
    void calcrotfriction();
    void applyrotfriction(float ts);
    void tryunstick(float speed);
    void warppos(const vec &vel, const vec &offset);
    void wake();
    void pushvert(vert &v, const vec &vel);

    static inline bool collidevert(const vec &pos, const vec &dir, float radius)
    {
        static struct vertent : physent
        {
            vertent()
            {
                type = ENT_RAGDOLL;
                radius = xradius = yradius = height = aboveeye = 1;
            }
        } v;
        v.o = pos;
        if(v.radius != radius) v.radius = v.xradius = v.yradius = v.height = v.aboveeye = radius;
        return collide(&v, dir, 0, false);
    }

    // the same for a move, which also has to look on the way when it is longer than the point is wide, or that would skip over something thin
    static inline bool collidemove(const vert &v, const vec &from, const vec &to, float radius)
    {
        vec dir = vec(to).sub(from);
        if(collidevert(to, dir, radius)) return true;
        float dist = dir.magnitude();
        if(v.stuck || radius <= 0 || dist <= radius*2) return false;
        int steps = min(int(ceilf(dist/(radius*2))), 256);
        loopi(steps - 1) if(collidevert(vec(dir).mul((i + 1)/float(steps)).add(from), dir, radius)) return true;
        return false;
    }
};

/*
    seed particle position = avg(modelview * base2anim * spherepos)
    mapped transform = invert(curtri) * origtrig
    parented transform = parent{invert(curtri) * origtrig} * (invert(parent{base2anim}) * base2anim)
*/

void ragdolldata::constraindist()
{
    float invscale = 1.0f/scale;
    loopv(skel->distlimits)
    {
        ragdollskel::distlimit &d = skel->distlimits[i];
        vert &v1 = verts[d.vert[0]], &v2 = verts[d.vert[1]];
        vec dir = vec(v2.pos).sub(v1.pos);
        float dist = dir.magnitude()*invscale, cdist;
        if(dist < d.mindist) cdist = d.mindist;
        else if(dist > d.maxdist) cdist = d.maxdist;
        else continue;
        if(dist > 1e-4f) dir.mul(cdist*0.5f/dist);
        else dir = vec(0, 0, cdist*0.5f/invscale);
        vec center = vec(v1.pos).add(v2.pos).mul(0.5f);
        v1.newpos.add(vec(center).sub(dir));
        v1.weight++;
        v2.newpos.add(vec(center).add(dir));
        v2.weight++;
    }
}

inline void ragdolldata::applyrotlimit(ragdollskel::tri &t1, ragdollskel::tri &t2, float angle, const vec &axis)
{
    vert &v1a = verts[t1.vert[0]], &v1b = verts[t1.vert[1]], &v1c = verts[t1.vert[2]],
         &v2a = verts[t2.vert[0]], &v2b = verts[t2.vert[1]], &v2c = verts[t2.vert[2]];
    vec m1 = vec(v1a.pos).add(v1b.pos).add(v1c.pos).div(3),
        m2 = vec(v2a.pos).add(v2b.pos).add(v2c.pos).div(3),
        q1a, q1b, q1c, q2a, q2b, q2c;
    float w1 = q1a.cross(axis, vec(v1a.pos).sub(m1)).magnitude() +
               q1b.cross(axis, vec(v1b.pos).sub(m1)).magnitude() +
               q1c.cross(axis, vec(v1c.pos).sub(m1)).magnitude(),
          w2 = q2a.cross(axis, vec(v2a.pos).sub(m2)).magnitude() +
               q2b.cross(axis, vec(v2b.pos).sub(m2)).magnitude() +
               q2c.cross(axis, vec(v2c.pos).sub(m2)).magnitude();
    angle /= w1 + w2 + 1e-9f;
    float a1 = angle*w2, a2 = -angle*w1,
          s1 = sinf(a1), s2 = sinf(a2);
    vec c1 = vec(axis).mul(1 - cosf(a1)), c2 = vec(axis).mul(1 - cosf(a2));
    v1a.newpos.add(vec().cross(c1, q1a).madd(q1a, s1).add(v1a.pos));
    v1a.weight++;
    v1b.newpos.add(vec().cross(c1, q1b).madd(q1b, s1).add(v1b.pos));
    v1b.weight++;
    v1c.newpos.add(vec().cross(c1, q1c).madd(q1c, s1).add(v1c.pos));
    v1c.weight++;
    v2a.newpos.add(vec().cross(c2, q2a).madd(q2a, s2).add(v2a.pos));
    v2a.weight++;
    v2b.newpos.add(vec().cross(c2, q2b).madd(q2b, s2).add(v2b.pos));
    v2b.weight++;
    v2c.newpos.add(vec().cross(c2, q2c).madd(q2c, s2).add(v2c.pos));
    v2c.weight++;
}

void ragdolldata::constrainrot()
{
    calctris();
    loopv(skel->rotlimits)
    {
        ragdollskel::rotlimit &r = skel->rotlimits[i];
        matrix3 rot;
        rot.mul(tris[r.tri[0]], r.middle);
        rot.multranspose(tris[r.tri[1]]);

        vec axis;
        float angle, tr = rot.trace();
        if(tr >= r.maxtrace || !rot.calcangleaxis(tr, angle, axis)) continue;

        angle = r.maxangle - angle + 1e-3f;
        applyrotlimit(skel->tris[r.tri[0]], skel->tris[r.tri[1]], angle, axis);
    }
}

void ragdolldata::calcrotfriction()
{
    loopv(skel->rotfrictions)
    {
        ragdollskel::rotfriction &r = skel->rotfrictions[i];
        r.middle.transposemul(tris[r.tri[0]], tris[r.tri[1]]);
    }
}

void ragdolldata::applyrotfriction(float ts)
{
    calctris();
    float stopangle = 2*M_PI*ts*ragdollrotfricstop, rotfric = 1.0f - pow(ragdollrotfric, ts*1000.0f/ragdolltimestepmin);
    loopv(skel->rotfrictions)
    {
        ragdollskel::rotfriction &r = skel->rotfrictions[i];
        matrix3 rot;
        rot.mul(tris[r.tri[0]], r.middle);
        rot.multranspose(tris[r.tri[1]]);

        vec axis;
        float angle;
        if(!rot.calcangleaxis(angle, axis)) continue;

        angle *= -(fabs(angle) >= stopangle ? rotfric : 1.0f);
        applyrotlimit(skel->tris[r.tri[0]], skel->tris[r.tri[1]], angle, axis);
    }
    loopv(skel->verts)
    {
        vert &v = verts[i];
        if(!v.weight) continue;
        v.pos = v.newpos.div(v.weight);
        v.newpos = vec(0, 0, 0);
        v.weight = 0;
    }
}

void ragdolldata::tryunstick(float speed)
{
    vec unstuck(0, 0, 0);
    int stuck = 0;
    loopv(skel->verts)
    {
        vert &v = verts[i];
        if(v.stuck)
        {
            if(collidevert(v.pos, vec(0, 0, 0), skel->verts[i].radius)) { stuck++; continue; }
            v.stuck = false;
        }
        unstuck.add(v.pos);
    }
    unsticks = 0;
    if(!stuck || stuck >= skel->verts.length()) return;
    unstuck.div(skel->verts.length() - stuck);
    loopv(skel->verts)
    {
        vert &v = verts[i];
        if(v.stuck)
        {
            v.pos.add(vec(unstuck).sub(v.pos).rescale(speed));
            unsticks++;
        }
    }
}

// turns it to fit where its points have got to best
void ragdolldata::matchshape()
{
    center = vec(0, 0, 0);
    loopv(skel->verts) center.add(verts[i].pos);
    center.div(skel->verts.length());
    matrix3 fit(vec(0, 0, 0), vec(0, 0, 0), vec(0, 0, 0));
    loopv(skel->verts)
    {
        vec off = vec(verts[i].pos).sub(center);
        const vec &v = rigid->verts[i];
        fit.a.madd(off, v.x);
        fit.b.madd(off, v.y);
        fit.c.madd(off, v.z);
    }
    loopi(20)
    {
        matrix3 cur(rigid->turn);
        vec axis = vec().cross(cur.a, fit.a).add(vec().cross(cur.b, fit.b)).add(vec().cross(cur.c, fit.c));
        axis.div(fabs(cur.a.dot(fit.a) + cur.b.dot(fit.b) + cur.c.dot(fit.c)) + 1e-9f);
        float angle = axis.magnitude();
        if(angle < 1e-6f) break;
        rigid->turn.mul(quat(axis.div(angle), angle), quat(rigid->turn));
        rigid->turn.normalize();
    }
}

#define RIGIDVERTRADIUS 0.5f // of each of its outer points, which are that far inside it

// its points could each end up on the far side of something thin, but the middle can't get there
void ragdolldata::blockrigid(const vec &from)
{
    vec dir = vec(center).sub(from);
    float dist = dir.magnitude();
    if(dist <= 1e-3f) return;
    float reach = dist + RIGIDVERTRADIUS, hit = raycube(from, vec(dir).div(dist), reach, RAY_CLIPMAT|RAY_POLY);
    if(hit <= 0 || hit >= reach) return;
    loopv(skel->verts)
    {
        verts[i].pos.sub(dir);
        verts[i].oldpos = verts[i].pos;
    }
    center = from;
}

// any of its points that something has come between and the middle come back to this side of it, without that counting as speed
void ragdolldata::returnrigid()
{
    loopv(skel->verts)
    {
        vert &v = verts[i];
        vec dir = vec(v.pos).sub(center);
        float dist = dir.magnitude();
        if(dist <= RIGIDVERTRADIUS) continue;
        dir.div(dist);
        float hit = raycube(center, dir, dist, RAY_CLIPMAT|RAY_POLY);
        if(hit <= 0 || hit >= dist) continue;
        float depth = (dist - hit)*-dir.dot(hitsurface); // straight through it, however it got there
        if(depth <= RIGIDVERTRADIUS) continue;
        dir = vec(hitsurface).mul(depth);
        v.pos.add(dir);
        v.oldpos.add(dir);
    }
}

void ragdolldata::constrainrigid()
{
    returnrigid();
    loopk(4)
    {
        matchshape();
        loopv(skel->verts)
        {
            vert &v = verts[i];
            vec pos = rigid->turned(i).add(center);
            if(!v.stuck && collidemove(v, v.pos, pos, skel->verts[i].radius))
                v.collided = true; // and stays, as what puts it back in place isn't speed to bounce with
            else v.pos = pos;
        }
    }
    matchshape();
}

// what of it is in something can't hold on to it, so all of it goes the way the rest is, if there's room
void ragdolldata::unstickrigid(float speed)
{
    vec in(0, 0, 0), out(0, 0, 0);
    unsticks = 0;
    loopv(skel->verts)
    {
        vert &v = verts[i];
        if(v.stuck) v.stuck = collidevert(v.pos, vec(0, 0, 0), skel->verts[i].radius);
        (v.stuck ? in : out).add(v.pos);
        if(v.stuck) unsticks++;
    }
    int total = skel->verts.length();
    if(!unsticks || unsticks >= total) return;
    vec shift = out.div(total - unsticks).sub(in.div(unsticks)).rescale(speed);
    loopv(skel->verts) if(!verts[i].stuck && collidevert(vec(verts[i].pos).add(shift), shift, skel->verts[i].radius)) return;
    loopv(skel->verts)
    {
        verts[i].pos.add(shift);
        verts[i].oldpos.add(shift);
    }
}

VAR(0, ragdollconstrain, 1, 7, 100);
void ragdolldata::constrain()
{
    if(rigid)
    {
        constrainrigid();
        return;
    }
    loopi(ragdollconstrain)
    {
        constraindist();
        loopvj(skel->verts)
        {
            vert &v = verts[j];
            v.undo = v.pos;
            if(v.weight)
            {
                v.pos = v.newpos.div(v.weight);
                v.newpos = vec(0, 0, 0);
                v.weight = 0;
            }
        }

        constrainrot();
        loopvj(skel->verts)
        {
            vert &v = verts[j];
            if(v.weight)
            {
                v.pos = v.newpos.div(v.weight);
                v.newpos = vec(0, 0, 0);
                v.weight = 0;
            }
            if(v.pos != v.undo && collidemove(v, v.undo, v.pos, skel->verts[j].radius))
            {
                vec dir = vec(v.pos).sub(v.oldpos);
                float facing = dir.dot(collidewall);
                if(facing < 0) v.oldpos = vec(v.undo).sub(dir.msub(collidewall, 2*facing));
                v.pos = v.undo;
                v.collided = true;
            }
        }
    }
}

void ragdolldata::warppos(const vec &vel, const vec &offset)
{
    float ts = ragdolltimestepmin/1000.0f;
    vec frame = vec(vel).mul(ts);
    loopv(skel->verts)
    {
        vert &v = verts[i];
        v.oldpos = v.pos.add(offset);
        v.oldpos.sub(frame);
    }
    collidemillis = 0;
}

// starts it from rest and from now if it had settled, or it would make up for all the time since
void ragdolldata::wake()
{
    if(collidemillis && lastmillis >= collidemillis)
    {
        loopv(skel->verts) verts[i].oldpos = verts[i].pos;
        lastmove = lastmillis;
    }
    collidemillis = 0;
}

// adds to how it is moving, where warppos replaces it
void ragdolldata::pushvert(vert &v, const vec &vel)
{
    if(timestep <= 0) return;
    vec cur = vec(v.pos).sub(v.oldpos).div(timestep);
    float limit = max(ragdollpushmax, cur.magnitude());
    cur.add(vel);
    float speed = cur.magnitude();
    if(speed > limit) cur.mul(limit/speed);
    v.oldpos = vec(v.pos).sub(cur.mul(timestep));
}

void ragdolldata::updatepos()
{
    loopv(skel->verts)
    {
        vert &v = verts[i];
        if(v.weight)
        {
            v.newpos.div(v.weight);
            if(!collidevert(v.newpos, vec(v.newpos).sub(v.pos), skel->verts[i].radius)) v.pos = v.newpos;
            else
            {
                vec dir = vec(v.newpos).sub(v.oldpos);
                if(dir.dot(collidewall) < 0) v.oldpos = vec(v.pos).sub(dir.reflect(collidewall));
                v.collided = true;
            }
        }
        v.newpos = vec(0, 0, 0);
        v.weight = 0;
    }
}

FVAR(0, ragdollelasticity, 0, 1, 1000);
FVAR(0, ragdollunstick, 0, 10, 1e3f);
VAR(0, ragdollexpireoffset, 0, 5000, 30000);

#define RIGIDRESTSPEED 5 // the fastest a rigid one can be going and settle
#define RIGIDRESTTIME 500 // and for how long it can't be any faster

void ragdolldata::move(dynent *pl, int millis)
{
    if(collidemillis && lastmillis > collidemillis) return;

    physics::updatematerial(pl, pl->center(), pl->feetpos(), true);
    calcrotfriction();
    collisions = 0;
    loopv(skel->verts)
    {
        vert &v = verts[i];
        vec dpos(0, 0, 0);
        physics::updateragdoll(pl, i, skel->verts.length(), v.pos, v.oldpos, skel->verts[i].radius, v.collided, dpos, millis);
        v.oldpos = v.pos;
        v.pos.add(dpos);
    }
    float ts = millis/1000.f;
    applyrotfriction(ts);
    loopv(skel->verts)
    {
        vert &v = verts[i];
        vec dir = vec(v.pos).sub(v.oldpos);
        v.collided = (!rigid || !v.stuck) && collidemove(v, v.oldpos, v.pos, skel->verts[i].radius);
        if(v.collided)
        {
            v.pos = v.oldpos;
            if(rigid) v.oldpos.sub(dir.msub(collidewall, min(dir.dot(collidewall), 0.f)*(1 + ragdollrigidelasticity)));
            else v.oldpos.sub(dir.reflect(collidewall).mul(ragdollelasticity));
            collisions++;
        }
    }

    if(unsticks && ragdollunstick)
    {
        if(rigid) unstickrigid(ts*ragdollunstick);
        else tryunstick(ts*ragdollunstick);
    }

    timestep = ts;
    if(collisions)
    {
        floating = 0;
        if(!collidemillis) collidemillis = lastmillis + ragdollexpireoffset;
    }
    else if(++floating > 1 && lastmillis < collidemillis) collidemillis = 0;

    vec oldcenter = center;
    constrain();
    if(rigid) blockrigid(oldcenter);
    calctris();
    calcboundsphere();
    if(rigid && collidemillis && center.dist(oldcenter) > RIGIDRESTSPEED*ts) collidemillis = max(collidemillis, lastmillis + RIGIDRESTTIME); // still rolling
}

#if 0
FVAR(0, ragdolleyesmooth, 0, 0.5f, 1);
VAR(0, ragdolleyesmoothmillis, 1, 250, 10000);
#endif

bool validragdoll(dynent *d, int millis)
{
    return d->ragdoll && d->ragdoll->millis >= millis;
}

// whether its ragdoll is where it is, which is only while a player is dead, and always for a body they left
static inline bool hasragdoll(dynent *d)
{
    if(!d->ragdoll) return false;
    if(d->type == ENT_PROJ) return true;
    return (d->type == ENT_PLAYER || d->type == ENT_AI) && (d->state == CS_DEAD || d->state == CS_WAITING);
}

// whether its bones are where that puts them, which takes until the frame after it starts, and never happens with a rigid one
static inline bool hasragdollpose(dynent *d)
{
    return d && d->ragdoll && !d->ragdoll->rigid && d->ragdoll->millis != lastmillis;
}

// whether it has yet to settle
bool ragdollmoving(dynent *d)
{
    return d->ragdoll && (!d->ragdoll->collidemillis || lastmillis < d->ragdoll->collidemillis);
}

#define RIGIDVERTDIST 1.25f // how close together they can be
#define RIGIDCOREFILL 0.7f // how much of its thickness the inner ones fill, as they collide like boxes and their corners would stick out

static void addrigidvert(ragdollskel &skel, vector<vec> &verts, const vec &pos, float radius, float apart)
{
    loopv(verts) if(skel.verts[i].radius == radius && verts[i].squaredist(pos) < apart*apart) return;
    verts.add(pos);
    ragdollskel::vert &v = skel.verts.add();
    v.pos = pos;
    v.radius = radius;
    v.weight = 0;
}

#define RIGIDDIRS 5 // steps along each side of the cube of directions it looks for the outside in

// the furthest out the model goes each way, which is only worked out once, as it means going through all of it
static const vector<vec> &modeloutline(model *m)
{
    if(!m->outline.empty()) return m->outline;
    vector<triangle> tris;
    matrix4x3 orient;
    orient.identity();
    m->genshadowmesh(tris, orient);
    if(tris.empty()) return m->outline;

    hashset<vec> seen(1<<12); // most corners are shared by several triangles
    vector<vec> corners;
    loopv(tris) loopk(3)
    {
        const vec &v = k ? (k > 1 ? tris[i].c : tris[i].b) : tris[i].a;
        int num = seen.numelems;
        seen.access(v, v);
        if(seen.numelems > num) corners.add(v);
    }

    #define RIGIDDIR(x, y, z) (((x + 2)*RIGIDDIRS + y + 2)*RIGIDDIRS + z + 2)
    loopi(RIGIDDIRS*RIGIDDIRS*RIGIDDIRS) m->outline.add(vec(0, 0, 0));
    for(int x = -2; x <= 2; x++) for(int y = -2; y <= 2; y++) for(int z = -2; z <= 2; z++)
    {
        int n = RIGIDDIR(x, y, z), opposite = m->outline.length() - 1 - n;
        if(n > opposite || max(abs(x), max(abs(y), abs(z))) != 2) continue;
        vec dir(x, y, z);
        float most = -1e16f, least = 1e16f;
        loopv(corners)
        {
            float dist = corners[i].dot(dir);
            if(dist > most)
            {
                most = dist;
                m->outline[n] = corners[i];
            }
            if(dist < least)
            {
                least = dist;
                m->outline[opposite] = corners[i];
            }
        }
    }
    return m->outline;
}

// gets a model ready to have bodies made from it, or asks for it if it isn't there yet
void preloadrigid(const char *mdl)
{
    if(model *m = loadmodel(mdl, -1, true)) modeloutline(m);
}

// gives it one that keeps the shape of its model and starts from how that is drawn
bool rigidragdoll(dynent *d, const char *mdl, const modelstate &state)
{
    model *m = loadmodel(mdl);
    if(!m) return false;
    vec middle, size;
    m->boundbox(middle, size);
    const vector<vec> &outline = modeloutline(m);
    if(outline.empty()) return false;

    rigidshape *rigid = new rigidshape;
    ragdollskel *skel = new ragdollskel;
    rigid->core = max(min(size.x, min(size.y, size.z))*state.size, RIGIDVERTRADIUS);
    rigid->o = state.o;
    rigid->yaw = state.yaw;
    rigid->pitch = state.pitch;
    rigid->roll = state.roll;
    matrix4x3 orient;
    orient.identity();
    orient.settranslation(state.o);
    orient.rotate_around_z(state.yaw*RAD);
    orient.rotate_around_y(-state.roll*RAD);
    if(m->pitches()) orient.rotate_around_x(state.pitch*RAD);
    else if(m->pitchesparts())
    {
        vec pivot = vec(middle).mul(state.size);
        orient.translate(pivot);
        orient.rotate_around_x(state.pitch*RAD);
        orient.translate(pivot.neg());
    }

    middle.mul(state.size);
    size.mul(state.size);
    loopj(3) for(int x = -2; x <= 2; x++) for(int y = -2; y <= 2; y++) for(int z = -2; z <= 2; z++) if(max(abs(x), max(abs(y), abs(z))) == 2)
    {
        // straight along each side first, then its corners, then in between, as they keep others away
        if((abs(x) + abs(y) + abs(z) == 2 ? 0 : (x%2 || y%2 || z%2 ? 2 : 1)) != j) continue;

        vec dir = vec(x, y, z).normalize(), best = vec(outline[RIGIDDIR(x, y, z)]).mul(state.size);
        float reach = vec(best).sub(middle).dot(dir);
        loopk(3) best[k] += clamp(middle[k] - best[k], -RIGIDVERTRADIUS, RIGIDVERTRADIUS);
        addrigidvert(*skel, rigid->verts, best, RIGIDVERTRADIUS, RIGIDVERTDIST);

        // and what fills it, which keeps edges from getting in between those
        vec inner = vec(dir).mul(max(reach - rigid->core, 0.f));
        loopk(3) inner[k] = clamp(inner[k], min(rigid->core - size[k], 0.f), max(size[k] - rigid->core, 0.f));
        addrigidvert(*skel, rigid->verts, inner.add(middle), max(rigid->core*RIGIDCOREFILL, RIGIDVERTRADIUS), rigid->core);
    }
    skel->loaded = true;

    cleanragdoll(d);
    ragdolldata &r = *new ragdolldata(skel, d);
    r.rigid = rigid;
    loopv(rigid->verts) r.verts[i].pos = orient.transform(rigid->verts[i]);
    r.init(d);
    rigid->middle = r.center;
    loopv(rigid->verts) rigid->verts[i] = vec(r.verts[i].pos).sub(r.center);
    d->ragdoll = &r;
    return true;
}

// hands it over as it is, without waking it
void giveragdoll(dynent *from, dynent *to)
{
    if(from == to) return;
    cleanragdoll(to);
    to->ragdoll = from->ragdoll;
    from->ragdoll = NULL;
    if(to->ragdoll) to->ragdoll->owner = to;
}

void moveragdoll(dynent *d)
{
    if(!curtime || !hasragdoll(d)) return;

    if(ragdollmoving(d))
    {
        int lastmove = d->ragdoll->lastmove;
        while(d->ragdoll->lastmove + (lastmove == d->ragdoll->lastmove ? ragdolltimestepmin : ragdolltimestepmax) <= lastmillis)
        {
            int timestep = clamp(lastmillis-d->ragdoll->lastmove, ragdolltimestepmin, ragdolltimestepmax);
            d->ragdoll->move(d, timestep);
            d->ragdoll->lastmove += timestep;
        }
    }
    #if 0
    if(d->state == CS_DEAD || d->state == CS_WAITING)
    {
        vec eye = d->ragdoll->skel->eye >= 0 ? d->ragdoll->verts[d->ragdoll->skel->eye].pos : d->ragdoll->center;
        eye.add(d->ragdoll->offset);
        float k = pow(ragdolleyesmooth, float(curtime)/ragdolleyesmoothmillis);
        d->o.lerp(eye, 1-k);
    }
    #endif
}

void cleanragdoll(dynent *d)
{
    DELETEP(d->ragdoll);
}

vector<ragdolldata *> ragdolldata::all;

// for a skeleton about to be deleted
static void dropragdolls(ragdollskel *skel)
{
    loopvrev(ragdolldata::all) if(ragdolldata::all[i]->skel == skel) cleanragdoll(ragdolldata::all[i]->owner);
}

void warpragdoll(dynent *d, const vec &vel, const vec &offset)
{
    if(!hasragdoll(d)) return;
    d->ragdoll->warppos(vel, offset);
}

// whether something that wide touches it on the way, and if so where
bool touchragdoll(dynent *d, const vec &from, const vec &to, float radius, vec &pos)
{
    if(!hasragdoll(d)) return false;
    ragdolldata &r = *d->ragdoll;
    float reach = radius + ragdolltouch*r.scale, around = r.radius + reach + r.scale, best = 1e16f;
    loopk(3) if(min(from[k], to[k]) > r.center[k] + around || max(from[k], to[k]) < r.center[k] - around) return false;
    vec dir = vec(to).sub(from);
    float len = dir.squaredlen();
    #define NEARESTONLINE(o) vec(dir).mul(len > 0 ? clamp(vec(o).sub(from).dot(dir)/len, 0.f, 1.f) : 0.f).add(from)
    if(NEARESTONLINE(r.center).reject(r.center, around)) return false;
    loopv(r.skel->verts)
    {
        vec nearest = NEARESTONLINE(r.verts[i].pos);
        float dist = nearest.dist(r.verts[i].pos) - r.skel->verts[i].radius*r.scale;
        if(dist >= best) continue;
        best = dist;
        pos = nearest;
    }
    if(r.rigid)
    {   // its points are only around the outside
        vec nearest = NEARESTONLINE(r.center);
        float dist = nearest.dist(r.center) - r.rigid->core;
        if(dist < best)
        {
            best = dist;
            pos = nearest;
        }
    }
    #undef NEARESTONLINE
    return best <= reach;
}

// pushes it at a point, and the parts nearest to that the most, where vel is what all of it gets on average
void pushragdoll(dynent *d, const vec &pos, const vec &vel)
{
    if(!hasragdoll(d)) return;
    ragdolldata &r = *d->ragdoll;
    float total = 0;
    #define PUSHSHARE(o) (1/(1 + pos.squaredist(o)/(ragdollpushrange*ragdollpushrange)))
    loopv(r.skel->verts) total += PUSHSHARE(r.verts[i].pos);
    if(total <= 0) return;
    r.wake();
    loopv(r.skel->verts) r.pushvert(r.verts[i], vec(vel).mul(PUSHSHARE(r.verts[i].pos)*r.skel->verts.length()/total));
    #undef PUSHSHARE
}

// pushes each part of it away from a point by how near it is, or pulls it in, which is as strong from anywhere in reach
void blastragdoll(dynent *d, const vec &pos, float radius, float push)
{
    if(!hasragdoll(d) || radius <= 0) return;
    ragdolldata &r = *d->ragdoll;
    if(r.center.reject(pos, r.radius + radius)) return;
    r.wake();
    loopv(r.skel->verts)
    {
        vec dir = vec(r.verts[i].pos).sub(pos);
        float dist = dir.magnitude();
        if(dist >= radius) continue;
        if(dist > 1e-3f) dir.div(dist);
        else dir = vec(0, 0, 1);
        r.pushvert(r.verts[i], dir.mul(push > 0 ? push*(1 - dist/radius) : push));
    }
}

// how far the nearest part of it is from a point
float ragdolldist(dynent *d, const vec &pos)
{
    if(!hasragdoll(d)) return 1e16f;
    ragdolldata &r = *d->ragdoll;
    float best = 1e16f;
    loopv(r.skel->verts) best = min(best, pos.dist(r.verts[i].pos) - r.skel->verts[i].radius*r.scale);
    if(r.rigid) best = min(best, pos.dist(r.center) - r.rigid->core);
    return max(best, 0.f);
}

// how fast the part of it nearest to a point is moving
vec ragdollspeed(dynent *d, const vec &pos)
{
    vec vel(0, 0, 0);
    if(!hasragdoll(d) || d->ragdoll->timestep <= 0) return vel;
    ragdolldata &r = *d->ragdoll;
    float best = 1e16f;
    loopv(r.skel->verts)
    {
        float dist = pos.squaredist(r.verts[i].pos);
        if(dist >= best) continue;
        best = dist;
        vel = vec(r.verts[i].pos).sub(r.verts[i].oldpos).div(r.timestep);
    }
    return vel;
}

vec rdabove(dynent *d, float offset)
{
    if(!hasragdoll(d)) return d->physent::abovehead(offset);
    return vec(d->ragdoll->center).add(vec(0, 0, 1+d->aboveeye+offset+d->ragdoll->ztop));
}
vec rdbottom(dynent *d, float offset)
{
    if(!hasragdoll(d)) return d->physent::feetpos(offset);
    return vec(d->ragdoll->center).add(vec(0, 0, offset+d->ragdoll->zbottom));
}
vec rdtop(dynent *d, float offset)
{
    if(!hasragdoll(d)) return d->physent::headpos(offset);
    return vec(d->ragdoll->center).add(vec(0, 0, offset+d->ragdoll->ztop));
}
vec rdcenter(dynent *d)
{
    if(!hasragdoll(d)) return d->physent::center();
    return d->ragdoll->center;
}
float rdradius(dynent *d)
{
    if(!hasragdoll(d)) return d->physent::getradius();
    return d->ragdoll->radius;
}
float rdheight(dynent *d)
{
    if(!hasragdoll(d)) return d->physent::getheight();
    return d->ragdoll->ztop-d->ragdoll->zbottom;
}
