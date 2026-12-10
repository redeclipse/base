#include "game.h"

// SpecTV: picks the Subject first, by how interesting each player and loose Objective is,
// then the best Shot of them from the map's cameras or a chase behind them, and cuts like a broadcast.
namespace spectv
{
    #define AIM_POINTTIME 0.45f // seconds the aim point takes to settle on a target that moved
    #define AIM_TURNTIME 0.35f  // seconds the view takes to settle on the aim point
    #define AIM_TURNMAX 120.f   // fastest the view turns, in degrees a second
    #define AIM_DEADZONE 4.f    // the aim point can drift this many degrees from the middle of the view before the view turns
    #define AIM_OPPONENT 0.35f  // how far towards the opponent the aim point sits, so both are framed
    #define AIM_LEAD 0.4f       // seconds of movement the aim point leads a Subject with no opponent by
    #define AIM_LEADMAX 64.f

    #define INTEREST_DECAY 3.f       // seconds for a player's heat to fall to about a third
    #define INTEREST_DEALT 1.f       // heat for each 100 damage dealt
    #define INTEREST_TAKEN 0.6f      // heat for each 100 damage taken
    #define INTEREST_KILL 2.5f
    #define INTEREST_MULTIKILL 1.5f  // more for each further kill within INTEREST_MULTITIME of the last
    #define INTEREST_MULTITIME 4000
    #define INTEREST_SPREE 0.2f      // for each kill in the current spree
    #define INTEREST_ENGAGED 0.8f    // an enemy is close and in sight
    #define INTEREST_ENGAGEDIST 600.f
    #define INTEREST_CARRIER 2.f     // carrying an Objective
    #define INTEREST_CONTEST 1.f     // on a point being fought over
    #define INTEREST_SPEED 0.3f      // moving at INTEREST_TOPSPEED or faster
    #define INTEREST_TOPSPEED 150.f
    #define INTEREST_LOOSE 2.f       // an Objective nobody carries, once dropped or thrown
    #define INTEREST_LOOSEMOVING 1.f
    #define INTEREST_CONVERGE 0.5f   // for each player near a loose Objective, up to INTEREST_CONVERGEMAX
    #define INTEREST_CONVERGEMAX 4
    #define INTEREST_CONVERGEDIST 400.f

    #define SUBJECT_MARGIN 1.4f      // a challenger must score this many times the Subject...
    #define SUBJECT_LEAD 0.5f        // ...plus this...
    #define SUBJECT_SUSTAIN 1000     // ...for this long
    #define SUBJECT_AFTERMATH 2000   // how long a Subject's death is held, framing the killer
    #define SUBJECT_KILLERBONUS 2.f  // the killer's head start as the next Subject
    #define SUBJECT_FOETIME 3000     // a player traded damage with this recently is the opponent
    #define SUBJECT_THINK 250        // how often interest, Subjects and opponents are re-ranked

    #define INTERM_WINNER 7000       // at intermission the winner is held this long...
    #define INTERM_RUNNERUP 3500     // ...between this long on each runner-up in turn...
    #define INTERM_PODIUM 3          // ...counting this many players from the top

    #define FADE_TIME 600            // a change of context, such as starting to watch or the match ending, fades in from black over this long

    #define SHOT_NONE -1
    #define SHOT_CHASE -2            // trailing behind the Subject
    #define SHOT_WIDE -3             // high and to the side of the action
    #define SHOT_SHOULDER -4         // behind the Subject, looking past them at a close opponent
    #define SHOT_ORBIT -5            // a slow arc around the action, for the aftermath of a death and intermission
    #define GEN_TIME 0.5f            // seconds a Generated shot's camera takes to catch up with the action
    #define GEN_WALLGAP 8.f          // how far a Generated shot's camera keeps from walls
    #define GEN_TRIPODGAP 32.f       // how far a wide shot's camera, which stays put, is placed from walls
    #define GEN_RADIUS 6.f           // the size of a Generated shot's camera, which slides along walls rather than passing into them
    #define GEN_STEP 4.f
    #define GEN_WIDEDIST 260.f
    #define GEN_WIDEMAX 650.f        // a wide shot stays put, so has lost the action once it's this far away
    #define GEN_WIDEMIN 72.f         // a wide shot hemmed in closer than this isn't wide
    #define GEN_ROOM 24.f            // a Generated shot's camera is only placed, and only moves, where it has this much room on every side
    #define GEN_FULLREACH 0.9f       // a chase or shoulder shot pushed in nearer than this much of its distance has no room
    #define GEN_SHOULDERRANGE 450.f  // an opponent nearer than this can be shown over the Subject's shoulder
    #define GEN_SHOULDERBACK 36.f
    #define GEN_SHOULDERSIDE 14.f
    #define GEN_SHOULDERUP 10.f
    #define GEN_ORBITMIN 64.f
    #define GEN_ORBITSPEED 9.f       // degrees a second
    #define GEN_STEEP 55.f           // a wide shot looking down more steeply than this has lost the action below it
    #define SHOT_RETRY 250           // after finding nothing better to cut to, look again no sooner than this
    #define SHOT_FLOOR 1000          // no Shot is cut shorter than this, and only when the Subject is out of frame
    #define SHOT_LOST 800            // cut early once the Subject has been out of frame this long...
    #define SHOT_HIDDEN 1500         // ...or in frame but behind something this long, once the Shot is past the pace's shortest
    #define SHOT_AHEAD 0.5f          // score for each of the Subject's next positions the camera can see
    #define SHOT_COVER 1.f           // score for seeing all of the open ground around the Subject, where they're likely to go next...
    #define SHOT_COVERDIST 96.f      // ...out to this far
    #define SHOT_COVERPOINTS 8
    #define SHOT_CLUTTER 48.f        // geometry this close across the view, and well nearer than the Subject, is in the way...
    #define SHOT_CLUTTERNEAR 0.5f    // ...where well nearer is this much of their distance...
    #define SHOT_CLUTTERCOST 0.25f   // ...marking a Shot down for each part of the view it fills...
    #define SHOT_CLUTTERMAX 4        // ...and ruling it out when it fills this many
    #define SHOT_JUMPANGLE 30.f      // the next Shot must look from at least this many degrees away...
    #define SHOT_JUMPDIST 256.f      // ...or from at least this far away...
    #define SHOT_JUMPNEAR 64.f       // ...and never from nearer than this, which reads as the camera jumping whichever way it then faces
    #define SHOT_IDEALDIST 200.f     // the distance that frames a player best
    #define SHOT_MINDIST 16.f
    #define SHOT_MAXDIST 1024.f
    #define SHOT_SIZE 0.6f           // score for framing at the ideal distance
    #define SHOT_OPPONENT 0.8f       // score for framing the opponent too
    #define SHOT_SIDES 0.6f          // penalty for crossing the line between the Subject and their opponent
    #define SHOT_RECENT 0.4f         // penalty for a camera used in the last two Shots
    #define SHOT_MAPCAMBIAS 0.8f     // a Map camera wins within this fraction of the best other Shot
    #define SHOT_CHECKS 48           // most cameras tested for sight on one cut, nearest the ideal distance first
    #define SHOT_FRAME 0.85f         // the part of the view the Subject must be inside to count as framed
    #define SHOT_CHASEDIST 48.f      // how far a chase trails behind...
    #define SHOT_CHASEPITCH 14.f     // ...and how many degrees above
    #define SHOT_CHASETURN 0.8f      // seconds a chase takes to swing round behind a change of direction
    #define SHOT_CLUTTERLOST 400     // cut a Shot this soon once geometry fills the view
    #define SHOT_RAILSTEPS 3         // a rail camera is judged where it will be this many times over the Shot...
    #define SHOT_RAILSTEP 1000       // ...this far apart
    #define SHOT_RAILSEE 0.15f       // score for each of those it will see the Subject from
    #define SHOT_RAILHIDE 0.3f       // penalty for each it won't
    #define SHOT_RAILAHEAD 500       // a rail camera about to lose the Subject this soon counts as losing them now
    #define ZOOM_MIN 35.f            // a Map camera can narrow its view to this many degrees to frame a distant Subject
    #define ZOOM_TIME 0.8f           // seconds a zoom takes to settle
    #define ZOOM_HIDDEN 300          // a Subject lost from view this long has the camera widen back out, rather than zoom in on a wall
    #define ZOOM_OPPONENT 1.6f       // the view is kept this many times wider than the gap between the Subject and opponent

    VAR(IDF_PERSIST, spectvpace, 1, 2, 3); // how quickly SpecTV cuts and changes Subject: 1 = calm, 2 = normal, 3 = busy
    FVAR(IDF_PERSIST, spectvsmooth, 0.25f, 1, 4); // how gently SpecTV turns, moves and zooms, as a multiple of its usual settling times
    VAR(IDF_PERSIST, spectvhud, 0, 1, 1); // SpecTV shows a broadcast HUD rather than the followed player's own
    VAR(IDF_PERSIST, spectvfollowself, 0, 1, 2); // while waiting to respawn, SpecTV shows your killer, then your team; 0 = off, 1 = not duel/survivor, 2 = always

    static const int paceminshot[3] = { 4000, 3000, 2200 }, pacemaxshot[3] = { 15000, 11000, 8000 }, pacehold[3] = { 8000, 6000, 4500 };
    static int pace() { return clamp(spectvpace, 1, 3) - 1; }

    // aiming

    struct aimstate
    {
        vec point, pointvel;
        float yawvel, pitchvel;
        bool valid;

        aimstate() : point(0, 0, 0), pointvel(0, 0, 0), yawvel(0), pitchvel(0), valid(false) {}
    } aim;

    // critically damped: eases in and out of a move, never overshoots, and copes with a target that keeps moving
    static float smoothdamp(float cur, float target, float &vel, float time, float maxspeed, float dt)
    {
        float omega = 2.f/max(time, 1e-3f), x = omega*dt, decay = 1.f/(1.f + x + 0.48f*x*x + 0.235f*x*x*x),
              change = cur - target;
        if(maxspeed > 0)
        {
            float maxchange = maxspeed*time;
            change = clamp(change, -maxchange, maxchange);
        }
        float goal = cur - change, temp = (vel + omega*change)*dt;
        vel = (vel - omega*temp)*decay;
        float result = goal + (change + temp)*decay;
        if((target - cur > 0) == (result > target))
        {
            result = target;
            vel = 0;
        }
        return result;
    }

    static float wrapangle(float a)
    {
        while(a > 180) a -= 360;
        while(a <= -180) a += 360;
        return a;
    }

    void aimreset(const vec &point)
    {
        aim.point = point;
        aim.pointvel = vec(0, 0, 0);
        aim.yawvel = aim.pitchvel = 0;
        aim.valid = true;
    }

    void aimclear() { aim.valid = false; }

    void aimupdate(const vec &from, const vec &target, float &yaw, float &pitch)
    {
        if(!aim.valid) aimreset(target);
        float dt = curtime/1000.f;
        if(dt <= 0) return;

        aim.point.x = smoothdamp(aim.point.x, target.x, aim.pointvel.x, AIM_POINTTIME*spectvsmooth, 0, dt);
        aim.point.y = smoothdamp(aim.point.y, target.y, aim.pointvel.y, AIM_POINTTIME*spectvsmooth, 0, dt);
        aim.point.z = smoothdamp(aim.point.z, target.z, aim.pointvel.z, AIM_POINTTIME*spectvsmooth, 0, dt);

        vec dir = vec(aim.point).sub(from);
        if(dir.squaredlen() < 1e-4f) return;
        float wantyaw, wantpitch;
        vectoyawpitch(dir.normalize(), wantyaw, wantpitch);

        float offyaw = wrapangle(wantyaw - yaw), offpitch = wantpitch - pitch, off = sqrtf(offyaw*offyaw + offpitch*offpitch);
        float scale = off > AIM_DEADZONE ? (off - AIM_DEADZONE)/off : 0.f; // only turn by as much as the point has left the dead zone

        float goalyaw = yaw + offyaw*scale, goalpitch = pitch + offpitch*scale;
        yaw = smoothdamp(yaw, goalyaw, aim.yawvel, AIM_TURNTIME*spectvsmooth, AIM_TURNMAX, dt);
        pitch = smoothdamp(pitch, goalpitch, aim.pitchvel, AIM_TURNTIME*spectvsmooth, AIM_TURNMAX, dt);
        fixrange(yaw, pitch);
    }

    // eases the view to a direction it's given, as a static-view camera's rail turns it
    static void aimturn(float wantyaw, float wantpitch, float &yaw, float &pitch)
    {
        float dt = curtime/1000.f;
        if(dt <= 0) return;
        yaw = smoothdamp(yaw, yaw + wrapangle(wantyaw - yaw), aim.yawvel, AIM_TURNTIME*spectvsmooth, AIM_TURNMAX, dt);
        pitch = smoothdamp(pitch, wantpitch, aim.pitchvel, AIM_TURNTIME*spectvsmooth, AIM_TURNMAX, dt);
        fixrange(yaw, pitch);
    }

    // views

    static float fovyfor(float fovx) { return 2*atanf(tanf(fovx*0.5f*RAD)/max(aspect, 1e-3f))/RAD; }

    static bool inframe(const vec &from, float yaw, float pitch, const vec &point, float margin = SHOT_FRAME, float fovx = -1)
    {
        if(fovx <= 0) fovx = curfov;
        vec fwd(yaw*RAD, pitch*RAD), right, up, rel = vec(point).sub(from);
        right.cross(fwd, vec(0, 0, 1));
        if(right.iszero()) right = vec(1, 0, 0);
        right.normalize();
        up.cross(right, fwd).normalize();
        float z = rel.dot(fwd);
        if(z <= 1) return false;
        return fabs(rel.dot(right)/z) <= tanf(fovx*0.5f*RAD)*margin && fabs(rel.dot(up)/z) <= tanf(fovyfor(fovx)*0.5f*RAD)*margin;
    }

    static bool cansee(const vec &from, const vec &to)
    {
        vec hit;
        return raycubelos(from, to, hit);
    }

    // how many parts of the view have geometry close in front of the camera, as a wall, pillar or ceiling filling it
    static int clutter(const vec &from, float yaw, float pitch, float subjectdist, float fovx = -1)
    {
        if(fovx <= 0) fovx = curfov;
        float reach = min(SHOT_CLUTTER, subjectdist*SHOT_CLUTTERNEAR);
        static const float spots[8][2] = { { -0.45f, 0 }, { 0.45f, 0 }, { 0, -0.45f }, { 0, 0.45f }, { -0.45f, -0.45f }, { 0.45f, -0.45f }, { -0.45f, 0.45f }, { 0.45f, 0.45f } }; // the middle of the view, as a wall at its edges is no matter
        vec fwd(yaw*RAD, pitch*RAD), right, up;
        right.cross(fwd, vec(0, 0, 1));
        if(right.iszero()) right = vec(1, 0, 0);
        right.normalize();
        up.cross(right, fwd).normalize();
        float tx = tanf(fovx*0.5f*RAD), ty = tanf(fovyfor(fovx)*0.5f*RAD);
        int count = 0;
        loopi(8)
        {
            vec dir = vec(fwd).add(vec(right).mul(spots[i][0]*tx)).add(vec(up).mul(spots[i][1]*ty)).normalize();
            float hit = raycube(from, dir, reach, RAY_CLIPMAT|RAY_POLY);
            if(hit >= 0 && hit < reach) count++;
        }
        return count;
    }

    static float viewangle(const vec &from, const vec &a, const vec &b)
    {
        vec da = vec(a).sub(from), db = vec(b).sub(from);
        if(da.iszero() || db.iszero()) return 0;
        return acosf(clamp(da.normalize().dot(db.normalize()), -1.f, 1.f))/RAD;
    }

    // the camera pool: the map's cameras, or stand-in spots on maps without any

    struct mapcam
    {
        int ent;
        bool fixed, railed;
    };
    static vector<mapcam> mapcams;
    static bool mapcamsbuilt = false;

    static void buildmapcams()
    {
        mapcams.setsize(0);
        mapcamsbuilt = true;
        loopv(entities::ents)
        {
            gameentity &e = *(gameentity *)entities::ents[i];
            if(e.type != CAMERA || e.attrs[0] != CAMERA_NORMAL || !entities::isallowed(e)) continue;
            mapcam &c = mapcams.add();
            c.ent = i;
            c.fixed = (e.attrs[1]&(1<<CAMERA_F_STATIC)) != 0;
            vec pos;
            float yaw, pitch;
            c.railed = entities::railpredict(i, 0, pos, yaw, pitch);
        }
    }

    static vec mapcampos(const mapcam &c)
    {
        gameentity &e = *(gameentity *)entities::ents[c.ent];
        return vec(e.pos()).addz(enttype[e.type].radius);
    }

    static void mapcamview(const mapcam &c, float &yaw, float &pitch)
    {
        gameentity &e = *(gameentity *)entities::ents[c.ent];
        yaw = e.attrs[2];
        pitch = e.attrs[3];
        if(e.dynamic())
        {
            yaw += e.yaw;
            pitch += e.pitch;
        }
        fixrange(yaw, pitch);
    }

    // where a rail camera will be, and which way a fixed one will look, this far ahead
    static bool mapcamahead(const mapcam &c, int ahead, vec &pos, float &yaw, float &pitch)
    {
        gameentity &e = *(gameentity *)entities::ents[c.ent];
        float ryaw, rpitch;
        if(!entities::railpredict(c.ent, ahead, pos, ryaw, rpitch)) return false;
        pos.addz(enttype[e.type].radius);
        yaw = e.attrs[2] + ryaw;
        pitch = e.attrs[3] + rpitch;
        fixrange(yaw, pitch);
        return true;
    }

    // the widest view a Map camera has: its own field of view if it sets one
    static float mapcamfov(const mapcam &c)
    {
        gameentity &e = *(gameentity *)entities::ents[c.ent];
        if(e.type == CAMERA && e.attrs.inrange(11) && e.attrs[11] > 0) return clamp(float(e.attrs[11]), 10.f, 150.f);
        return game::specfov;
    }

    static void mapcamrange(const mapcam &c, float &mindist, float &maxdist)
    {
        gameentity &e = *(gameentity *)entities::ents[c.ent];
        mindist = SHOT_MINDIST;
        maxdist = SHOT_MAXDIST;
        if(e.type == CAMERA)
        {
            if(e.attrs[4] > 0) maxdist = e.attrs[4];
            if(e.attrs[5] > 0) mindist = e.attrs[5];
        }
        maxdist = min(maxdist, float(getfog()*2/3));
        mindist = min(mindist, maxdist);
    }

    // interest

    struct heatstate
    {
        float heat;
        int lastkill, multikill, foe, foetime, nearest;
        bool engaged;

        void reset() { heat = 0; lastkill = multikill = foetime = 0; foe = nearest = -1; engaged = false; }
    };
    static vector<heatstate> heats;

    static heatstate *getheat(int cn)
    {
        if(cn < 0 || cn >= MAXCLIENTS*4) return NULL;
        while(heats.length() <= cn) heats.add().reset();
        return &heats[cn];
    }

    static vector<objective> objs;
    static vector<vec> objlast;
    static vector<float> objspeed;

    static bool canwatch(gameent *d) { return d && !d->isspectator() && d->team < T_ENEMY && d->isalive() && insideworld(d->o); }

    static bool isenemy(gameent *a, gameent *b) { return a != b && (!m_team(game::gamemode, game::mutators) || a->team != b->team); }

    void damaged(gameent *d, gameent *v, int damage)
    {
        if(!d || !v || d == v || damage <= 0) return;
        heatstate *hd = getheat(d->clientnum), *hv = getheat(v->clientnum);
        if(hv)
        {
            hv->heat += INTEREST_DEALT*damage/100.f;
            hv->foe = d->clientnum;
            hv->foetime = lastmillis;
        }
        if(hd)
        {
            hd->heat += INTEREST_TAKEN*damage/100.f;
            hd->foe = v->clientnum;
            hd->foetime = lastmillis;
        }
    }

    struct director
    {
        int subject, subjectobj, subjectsince, challenger, challengesince, lastthink;
        int aftermath, killer, dead;
        int shot, chase, shotstart, lostsince, recent[2], opponent, sidesopponent, nextpick;
        float sides, fov, fovvel, genyaw, genside;
        vec genpos, genvel, genoffset;
        bool active, intermission;
        int waitdeath, waitkiller;  // the viewer's death being shown while they wait to respawn, and who killed them
        int intermstep, intermnext;
        int viewframe;              // the frame the view below was directed for...
        vec viewpos;                // ...kept so a second pass in the same frame, after UI viewports drew with their own cameras, puts it back
        float viewyaw, viewpitch, viewfov;

        void reset()
        {
            subject = subjectobj = challenger = killer = dead = opponent = sidesopponent = chase = -1;
            subjectsince = challengesince = lastthink = aftermath = shotstart = lostsince = nextpick = 0;
            shot = SHOT_NONE;
            recent[0] = recent[1] = SHOT_NONE;
            sides = fov = fovvel = genyaw = genside = 0;
            genpos = genvel = genoffset = vec(0, 0, 0);
            active = intermission = false;
            waitdeath = intermstep = intermnext = 0;
            waitkiller = -1;
            viewframe = -1;
        }
    } tv;

    // what the broadcast HUD shows: the Subject's opponent, and a loose Objective that's the Subject, its team and whether it's moving
    static bool directing() { return tv.active && game::tvmode(); }
    ICOMMANDV(0, spectvopponent, directing() ? tv.opponent : -1);
    ICOMMANDV(0, spectvsubjectobj, directing() ? tv.subjectobj : -1);
    ICOMMANDV(0, spectvsubjectobjteam, directing() && objs.inrange(tv.subjectobj) ? objs[tv.subjectobj].team : T_NEUTRAL);
    ICOMMANDV(0, spectvsubjectobjmoving, directing() && objspeed.inrange(tv.subjectobj) && objspeed[tv.subjectobj] > INTEREST_TOPSPEED*0.5f ? 1 : 0);

    struct fadestate
    {
        int start;

        fadestate() : start(0) {}
        void begin() { start = lastmillis ? lastmillis : 1; }
        float amount() const
        {
            if(!start || !game::tvmode()) return 0;
            int age = lastmillis - start;
            return age < 0 || age >= FADE_TIME ? 0.f : 1.f - age/float(FADE_TIME);
        }
    } fade;
    ICOMMAND(0, spectvfade, "", (), floatret(fade.amount())); // how far the view is faded to black, 0 to 1

    void killed(gameent *d, gameent *v)
    {
        if(!d) return;
        if(v && v != d)
        {
            heatstate *hv = getheat(v->clientnum);
            if(hv)
            {
                hv->multikill = hv->lastkill && lastmillis - hv->lastkill <= INTEREST_MULTITIME ? hv->multikill + 1 : 0;
                hv->heat += INTEREST_KILL + INTEREST_MULTIKILL*hv->multikill;
                hv->lastkill = lastmillis;
            }
        }
        if(tv.subject == d->clientnum && tv.dead != d->clientnum)
        {
            tv.dead = d->clientnum;
            tv.killer = v && v != d ? v->clientnum : -1;
            tv.aftermath = lastmillis + SUBJECT_AFTERMATH;
        }
    }

    static float interest(gameent *d)
    {
        heatstate *h = getheat(d->clientnum);
        if(!h) return 0;
        float score = h->heat + d->spree*INTEREST_SPREE + min(d->vel.magnitude()/INTEREST_TOPSPEED, 1.f)*INTEREST_SPEED;
        if(h->engaged) score += INTEREST_ENGAGED;
        loopv(objs)
        {
            objective &o = objs[i];
            if(o.owner == d) score += INTEREST_CARRIER;
            else if(o.contested && o.radius > 0 && d->o.dist(o.o) <= o.radius) score += INTEREST_CONTEST;
        }
        return score;
    }

    static int converging(const objective &o)
    {
        int count = 0;
        loopv(game::players) if(canwatch(game::players[i]) && game::players[i]->o.dist(o.o) <= INTEREST_CONVERGEDIST) count++;
        return count;
    }

    static float objinterest(int n)
    {
        if(!objs.inrange(n) || !objs[n].loose) return 0;
        float score = INTEREST_LOOSE + min(converging(objs[n]), INTEREST_CONVERGEMAX)*INTEREST_CONVERGE;
        if(objspeed.inrange(n) && objspeed[n] > INTEREST_TOPSPEED*0.5f) score += INTEREST_LOOSEMOVING;
        return score;
    }

    static void updateobjectives(float secs)
    {
        objs.setsize(0);
        if(m_capture(game::gamemode)) capture::spectvobjectives(objs);
        else if(m_defend(game::gamemode)) defend::spectvobjectives(objs);
        else if(m_bomber(game::gamemode)) bomber::spectvobjectives(objs);
        while(objlast.length() < objs.length()) objlast.add(objs[objlast.length()].o);
        while(objspeed.length() < objs.length()) objspeed.add(0);
        loopv(objs)
        {
            objspeed[i] = secs > 0 ? objs[i].o.dist(objlast[i])/secs : 0;
            objlast[i] = objs[i].o;
        }
    }

    static void updateengaged()
    {
        loopv(game::players)
        {
            gameent *d = game::players[i];
            heatstate *h = d ? getheat(d->clientnum) : NULL;
            if(!h) continue;
            h->engaged = false;
            h->nearest = -1;
            if(!canwatch(d)) continue;
            float best = INTEREST_ENGAGEDIST;
            loopvj(game::players)
            {
                gameent *e = game::players[j];
                if(!canwatch(e) || !isenemy(d, e)) continue;
                float dist = d->o.dist(e->o);
                if(dist >= best || !cansee(d->o, e->o)) continue;
                best = dist;
                h->nearest = e->clientnum;
                h->engaged = true;
            }
        }
    }

    // the Subject

    static gameent *subjectplayer() { return tv.subject >= 0 ? game::getclient(tv.subject) : NULL; }

    static void setsubject(int cn, int obj)
    {
        if(tv.subject == cn && tv.subjectobj == obj) return;
        tv.subject = cn;
        tv.subjectobj = obj;
        tv.subjectsince = lastmillis;
        tv.challenger = -1;
        tv.dead = -1;
        tv.aftermath = 0;
    }

    // while the viewer waits to respawn, SpecTV shows who killed them, and then their own team
    static bool waitview()
    {
        gameent *p = game::player1;
        return !p->isspectator() && !p->isalive() && gs_playing(game::gamestate) && spectvfollowself >= (m_duke(game::gamemode, game::mutators) ? 2 : 1);
    }

    static bool teamview() { return waitview() && m_team(game::gamemode, game::mutators); }

    // the most interesting player or loose Objective; Objectives are returned as -2 - index
    static int bestsubject(int exclude, float &score, int bonuscn = -1)
    {
        int best = -1;
        bool team = teamview();
        score = -1;
        loopv(game::players)
        {
            gameent *d = game::players[i];
            if(!canwatch(d) || d->clientnum == exclude || (team && d->team != game::player1->team)) continue;
            float s = interest(d);
            if(d->clientnum == bonuscn) s += SUBJECT_KILLERBONUS;
            if(s > score) { score = s; best = d->clientnum; }
        }
        if(!team) loopv(objs)
        {
            if(-2 - i == exclude) continue;
            float s = objinterest(i);
            if(s > 0 && s > score) { score = s; best = -2 - i; }
        }
        return best;
    }

    static float subjectscore()
    {
        if(tv.subjectobj >= 0) return objinterest(tv.subjectobj);
        gameent *d = subjectplayer();
        return canwatch(d) ? interest(d) : -1;
    }

    static void choosesubject(int bonuscn = -1)
    {
        float score;
        int best = bestsubject(-1, score, bonuscn);
        if(best >= 0) setsubject(best, -1);
        else if(best <= -2) setsubject(-1, -2 - best);
        else setsubject(-1, -1);
    }

    static void thinksubject()
    {
        int lock = game::spectvfollow;
        gameent *locked = lock >= 0 ? game::getclient(lock) : NULL;
        if(locked && !locked->isspectator())
        {
            if(tv.subject != lock) setsubject(lock, -1);
            if(locked->isalive())
            {
                tv.dead = -1;
                tv.aftermath = 0;
            }
            else if(tv.dead != lock)
            {
                tv.dead = lock;
                tv.killer = locked->lastattacker != lock ? locked->lastattacker : -1;
                tv.aftermath = lastmillis + SUBJECT_AFTERMATH;
            }
            return; // a followed player stays the Subject, dead or alive
        }

        if(gs_intermission(game::gamestate))
        { // the winner, with cuts to each runner-up in turn
            static vector<gameent *> podium;
            podium.setsize(0);
            hud::podium(podium, INTERM_PODIUM);
            loopvrev(podium) if(!canwatch(podium[i])) podium.remove(i);
            if(podium.empty())
            {
                if(!canwatch(subjectplayer())) choosesubject();
                return;
            }
            if(tv.intermnext && lastmillis < tv.intermnext && canwatch(subjectplayer())) return;
            int step = tv.intermnext ? tv.intermstep + 1 : 0, n = podium.length();
            gameent *d = step%2 && n > 1 ? podium[1 + (step/2)%(n - 1)] : podium[0];
            tv.intermstep = step;
            tv.intermnext = lastmillis + (step%2 && n > 1 ? INTERM_RUNNERUP : INTERM_WINNER);
            if(tv.subject != d->clientnum)
            {
                setsubject(d->clientnum, -1);
                tv.shot = SHOT_NONE; // a new player at intermission is a cut, not a glide
            }
            return;
        }

        if(waitview())
        { // the killer stays the Subject until they die, then the view moves on through the aftermath as usual
            gameent *p = game::player1;
            if(tv.waitdeath != p->lastdeath)
            {
                tv.waitdeath = p->lastdeath;
                tv.waitkiller = p->lastattacker != p->clientnum ? p->lastattacker : -1;
            }
            gameent *k = tv.waitkiller >= 0 ? game::getclient(tv.waitkiller) : NULL;
            if(canwatch(k))
            {
                if(tv.subject != k->clientnum) setsubject(k->clientnum, -1);
                return;
            }
            tv.waitkiller = -1;
            if(teamview() && tv.subjectobj < 0 && canwatch(subjectplayer()) && subjectplayer()->team != p->team) { choosesubject(); return; }
        }

        gameent *d = subjectplayer();
        if(d && !d->isalive() && tv.dead != d->clientnum && !d->isspectator())
        { // died without us hearing of it
            tv.dead = d->clientnum;
            tv.killer = d->lastattacker != d->clientnum ? d->lastattacker : -1;
            tv.aftermath = lastmillis + SUBJECT_AFTERMATH;
        }
        if(tv.aftermath)
        {
            if(lastmillis < tv.aftermath) return;
            int killer = tv.killer;
            tv.aftermath = 0;
            choosesubject(killer);
            return;
        }

        if(tv.subjectobj >= 0)
        {
            if(!objs.inrange(tv.subjectobj)) { choosesubject(); return; }
            objective &o = objs[tv.subjectobj];
            if(o.owner && canwatch(o.owner)) { setsubject(o.owner->clientnum, -1); return; } // picked up: the carrier takes over, still in shot
            if(!o.loose) { choosesubject(); return; }
        }
        else if(!canwatch(d)) { choosesubject(); return; }
        else loopv(objs) if(objs[i].loose && objs[i].lastowner == d && objs[i].owner != d && objspeed.inrange(i) && objspeed[i] > INTEREST_TOPSPEED*0.5f)
        { // the Subject threw it: follow the throw
            setsubject(-1, i);
            return;
        }

        float cur = subjectscore(), score;
        int best = bestsubject(tv.subjectobj >= 0 ? -2 - tv.subjectobj : tv.subject, score);
        if(best == -1 || score <= cur*SUBJECT_MARGIN + SUBJECT_LEAD) { tv.challenger = -1; return; }
        if(tv.challenger != best)
        {
            tv.challenger = best;
            tv.challengesince = lastmillis;
            return;
        }
        if(lastmillis - tv.challengesince < SUBJECT_SUSTAIN || lastmillis - tv.subjectsince < pacehold[pace()]) return;
        if(best >= 0) setsubject(best, -1);
        else setsubject(-1, -2 - best);
    }

    static void thinkopponent()
    {
        tv.opponent = -1;
        if(gs_intermission(game::gamestate)) return; // the fighting's over
        if(tv.subjectobj >= 0)
        {
            if(!objs.inrange(tv.subjectobj)) return;
            float best = INTEREST_CONVERGEDIST;
            loopv(game::players)
            {
                gameent *e = game::players[i];
                if(!canwatch(e)) continue;
                float dist = e->o.dist(objs[tv.subjectobj].o);
                if(dist < best) { best = dist; tv.opponent = e->clientnum; }
            }
            return;
        }
        gameent *d = subjectplayer();
        heatstate *h = d ? getheat(d->clientnum) : NULL;
        if(!h || !canwatch(d)) return;
        gameent *foe = h->foe >= 0 && lastmillis - h->foetime <= SUBJECT_FOETIME ? game::getclient(h->foe) : NULL;
        if(canwatch(foe) && isenemy(d, foe)) tv.opponent = foe->clientnum;
        else if(h->nearest >= 0 && canwatch(game::getclient(h->nearest))) tv.opponent = h->nearest;
    }

    // what to frame: the Subject, or in the aftermath of their death the killer, or where they fell
    static bool focuspoint(vec &pos, gameent *&chase)
    {
        chase = NULL;
        if(tv.dead >= 0)
        {
            gameent *k = tv.killer >= 0 ? game::getclient(tv.killer) : NULL, *d = game::getclient(tv.dead);
            if(canwatch(k)) { pos = k->center(); chase = k; return true; }
            if(d) { pos = d->o; return true; }
            return false;
        }
        if(tv.subjectobj >= 0)
        {
            if(!objs.inrange(tv.subjectobj)) return false;
            pos = objs[tv.subjectobj].o;
            gameent *o = tv.opponent >= 0 ? game::getclient(tv.opponent) : NULL;
            if(canwatch(o)) chase = o;
            return true;
        }
        gameent *d = subjectplayer();
        if(!canwatch(d)) return false;
        pos = d->center();
        chase = d;
        return true;
    }

    static bool opponentpoint(vec &pos)
    {
        if(tv.dead >= 0) return false;
        gameent *o = tv.opponent >= 0 ? game::getclient(tv.opponent) : NULL;
        if(!canwatch(o)) return false;
        pos = o->center();
        return true;
    }

    static vec aimpoint(const vec &from, const vec &focus, bool hasopp, const vec &opp)
    {
        if(hasopp && viewangle(from, focus, opp) <= min(curfov, fovy)*0.5f*SHOT_FRAME*0.8f) return vec(opp).sub(focus).mul(AIM_OPPONENT).add(focus);
        gameent *d = tv.dead < 0 && tv.subjectobj < 0 ? subjectplayer() : NULL;
        if(d)
        {
            vec lead = vec(d->vel).mul(AIM_LEAD);
            if(lead.magnitude() > AIM_LEADMAX) lead.normalize().mul(AIM_LEADMAX);
            return vec(focus).add(lead);
        }
        return focus;
    }

    // Shots

    static bool isgenerated(int shot) { return shot == SHOT_CHASE || shot == SHOT_WIDE || shot == SHOT_SHOULDER || shot == SHOT_ORBIT; }

    // the way a chase looks: towards the opponent, or the way the player is going, or facing
    static float chaseheading(gameent *d, bool hasopp, const vec &opp)
    {
        float yaw = d->yaw, pitch;
        if(hasopp) vectoyawpitch(vec(opp).sub(d->o).normalize(), yaw, pitch);
        else if(vec2(d->vel.x, d->vel.y).magnitude() > INTEREST_TOPSPEED*0.3f) vectoyawpitch(vec(d->vel.x, d->vel.y, 0).normalize(), yaw, pitch);
        return yaw;
    }

    // pulls a camera in towards what it watches until it's clear of walls, returning how far out it ended up
    static float clearof(const vec &anchor, vec &pos, float gap = GEN_WALLGAP)
    {
        vec dir = vec(pos).sub(anchor);
        float dist = dir.magnitude();
        if(dist <= 0) return 0;
        dir.div(dist);
        float hit = raycube(anchor, dir, dist, RAY_CLIPMAT|RAY_POLY);
        if(hit >= 0 && hit < dist)
        {
            dist = max(hit - gap, 0.f);
            pos = vec(dir).mul(dist).add(anchor);
        }
        return dist;
    }

    // moves a camera body from one place towards another, sliding along whatever it meets
    static vec slidecam(const vec &from, const vec &to)
    {
        static struct gencam : physent
        {
            gencam()
            {
                physent::reset();
                type = ENT_CAMERA;
                state = CS_ALIVE;
                height = zradius = radius = xradius = yradius = GEN_RADIUS;
            }
        } c;
        c.o = from;
        vec dir = vec(to).sub(from);
        float dist = dir.magnitude();
        if(dist <= 0) return from;
        dir.div(dist);
        if(!physics::movecamera(&c, dir, dist, GEN_STEP)) loopi(3)
        {
            float rest = to[i] - c.o[i];
            if(fabs(rest) < 0.01f) continue;
            vec axis(0, 0, 0);
            axis[i] = rest > 0 ? 1 : -1;
            physics::movecamera(&c, axis, fabs(rest), GEN_STEP);
        }
        return c.o;
    }

    // whether a camera has room on every side, so it never fills the view with a wall or ceiling, or touches one
    static bool roomy(const vec &pos)
    {
        static const vec dirs[6] = { vec(1, 0, 0), vec(-1, 0, 0), vec(0, 1, 0), vec(0, -1, 0), vec(0, 0, 1), vec(0, 0, -1) };
        loopi(6)
        {
            float hit = raycube(pos, dirs[i], GEN_ROOM, RAY_CLIPMAT|RAY_POLY);
            if(hit >= 0 && hit < GEN_ROOM) return false;
        }
        return true;
    }

    // whether a camera can move from one spot to another without touching anything on the way
    static bool clearpath(const vec &from, const vec &to)
    {
        vec dir = vec(to).sub(from);
        float dist = dir.magnitude();
        if(dist <= 1e-3f) return true;
        dir.div(dist);
        float hit = raycube(from, dir, dist + GEN_RADIUS, RAY_CLIPMAT|RAY_POLY);
        return hit < 0 || hit >= dist + GEN_RADIUS;
    }

    static const float widepitches[3] = { 28, 14, 4 }; // degrees above the action, lower where a ceiling is in the way
    static const float orbitpitches[2] = { 22, 40 }, orbitdists[2] = { 150, 96 }; // an orbit's distance and height, nearer and higher where there's less room

    // where a Generated shot wants its camera: shot is the kind, yaw and side its choice of angle
    static bool genwant(int shot, float yaw, float side, const vec &focus, bool hasopp, const vec &opp, gameent *chase, vec &anchor, vec &pos)
    {
        switch(shot)
        {
            case SHOT_WIDE:
            {
                anchor = hasopp ? vec(focus).add(opp).mul(0.5f) : focus;
                pos = vec(yaw*RAD, widepitches[clamp(int(side), 0, 2)]*RAD).mul(GEN_WIDEDIST).add(anchor);
                clearof(anchor, pos, GEN_TRIPODGAP);
                pos = slidecam(focus, pos);
                return pos.dist(anchor) >= GEN_WIDEMIN && cansee(pos, focus) && roomy(pos);
            }
            case SHOT_SHOULDER:
            {
                if(!chase || !hasopp) return false;
                anchor = chase->headpos();
                vec back = vec(anchor).sub(opp);
                back.z = 0;
                if(back.iszero()) return false;
                back.normalize();
                vec across = vec(-back.y, back.x, 0).mul(GEN_SHOULDERSIDE*side);
                vec want = vec(back).mul(GEN_SHOULDERBACK).add(across).add(anchor).addz(GEN_SHOULDERUP);
                pos = slidecam(anchor, want);
                return pos.dist(want) <= GEN_SHOULDERBACK*(1 - GEN_FULLREACH) && roomy(pos);
            }
            case SHOT_CHASE:
            {
                if(!chase) return false;
                anchor = chase->headpos();
                pos = slidecam(anchor, vec(yaw*RAD, -SHOT_CHASEPITCH*RAD).mul(-SHOT_CHASEDIST).add(anchor));
                return pos.dist(anchor) >= SHOT_CHASEDIST*GEN_FULLREACH && roomy(pos);
            }
            case SHOT_ORBIT:
            {
                anchor = focus;
                int k = clamp(int(side), 0, 1);
                pos = vec(yaw*RAD, orbitpitches[k]*RAD).mul(orbitdists[k]).add(anchor);
                clearof(anchor, pos, GEN_ROOM);
                pos = slidecam(anchor, pos);
                return pos.dist(anchor) >= GEN_ORBITMIN && roomy(pos);
            }
            default: break;
        }
        return false;
    }

    struct genchoice { int shot; float yaw, side; } pendinggen;

    static float sideof(const vec &focus, const vec &opp, const vec &p)
    {
        vec2 line(opp.x - focus.x, opp.y - focus.y), rel(p.x - focus.x, p.y - focus.y);
        return line.cross(rel);
    }

    // how far a Map camera narrows its view so a distant Subject, and their opponent, fill it as they would at the ideal distance
    static float zoomfov(const vec &pos, const vec &focus, bool hasopp, const vec &opp, float widest)
    {
        float width = 2*SHOT_IDEALDIST*tanf(game::specfov*0.5f*RAD), dist = max(pos.dist(focus), 1.f);
        if(hasopp) width = max(width, focus.dist(opp)*ZOOM_OPPONENT);
        return clamp(2*atanf(width*0.5f/dist)/RAD, min(ZOOM_MIN, widest), widest);
    }

    // how much of the open ground around the Subject a camera sees, so it keeps them in view as they move about
    static float coverage(const vec &pos, const vec &focus)
    {
        int open = 0, seen = 0;
        loopi(SHOT_COVERPOINTS)
        {
            vec dir(i*360.f/SHOT_COVERPOINTS*RAD, 0.f), p;
            float hit = raycube(focus, dir, SHOT_COVERDIST, RAY_CLIPMAT|RAY_POLY);
            p = vec(dir).mul(hit >= 0 && hit < SHOT_COVERDIST ? max(hit - GEN_WALLGAP, 0.f) : SHOT_COVERDIST).add(focus);
            if(p.dist(focus) < SHOT_COVERDIST*0.5f) continue; // a wall, not ground to move into
            open++;
            if(cansee(pos, p)) seen++;
        }
        return open ? seen/float(open) : 1.f;
    }

    static float scoreshot(const vec &pos, const vec &focus, bool hasopp, const vec &opp, int id, bool fixed, float fyaw, float fpitch, bool jumpcheck, const vec &vel, float fov)
    {
        if(!cansee(pos, focus)) return -1;
        vec aimat = aimpoint(pos, focus, hasopp, opp);
        float yaw = fyaw, pitch = fpitch;
        if(!fixed) vectoyawpitch(vec(aimat).sub(pos).normalize(), yaw, pitch);
        if(id == SHOT_WIDE && pitch < -GEN_STEEP*0.8f) return -1; // would soon be looking straight down on them
        if(!inframe(pos, yaw, pitch, focus, SHOT_FRAME, fov)) return -1;
        if(jumpcheck && tv.shot != SHOT_NONE)
        {
            float turned = acosf(clamp(vec(yaw*RAD, pitch*RAD).dot(vec(camera1->yaw*RAD, camera1->pitch*RAD)), -1.f, 1.f))/RAD;
            if((turned < SHOT_JUMPANGLE && pos.dist(camera1->o) < SHOT_JUMPDIST) || pos.dist(camera1->o) < SHOT_JUMPNEAR) return -1;
        }
        float dist = pos.dist(focus)*tanf(fov*0.5f*RAD)/tanf(game::specfov*0.5f*RAD), // as near as the zoom makes it look
              size = 1 - clamp(fabs(logf(max(dist, 1.f)/SHOT_IDEALDIST))/logf(4.f), 0.f, 1.f), score = 1 + size*SHOT_SIZE;
        if(hasopp && inframe(pos, yaw, pitch, opp, SHOT_FRAME, fov) && cansee(pos, opp)) score += SHOT_OPPONENT;
        if(hasopp && tv.sides != 0 && tv.sidesopponent == tv.opponent && sideof(focus, opp, pos)*tv.sides < 0) score -= SHOT_SIDES;
        if(id == tv.recent[0] || id == tv.recent[1]) score -= SHOT_RECENT;
        loopi(2)
        { // will it still see them where they're heading?
            vec ahead = vec(vel).mul(0.75f*(i+1)).add(focus);
            score += cansee(pos, ahead) && inframe(pos, yaw, pitch, ahead, 1, fov) ? SHOT_AHEAD : -SHOT_AHEAD;
        }
        int cluttered = clutter(pos, yaw, pitch, pos.dist(focus), fov);
        if(cluttered >= SHOT_CLUTTERMAX) return -1;
        return score + coverage(pos, focus)*SHOT_COVER - cluttered*SHOT_CLUTTERCOST;
    }

    // a Map camera or a wide shot zooms in on a distant Subject; the others are near enough already
    static float shotfov(int shot, const vec &pos, const vec &focus, bool hasopp, const vec &opp)
    {
        if(mapcams.inrange(shot)) return zoomfov(pos, focus, hasopp, opp, mapcamfov(mapcams[shot]));
        if(shot == SHOT_WIDE) return zoomfov(pos, focus, hasopp, opp, game::specfov);
        return game::specfov;
    }

    struct shotcand { int id; float order; };

    static bool candorder(const shotcand &a, const shotcand &b) { return a.order < b.order; }

    // the best Shot other than the current one, or SHOT_NONE
    static int pickshot(const vec &focus, gameent *chase, bool hasopp, const vec &opp, bool jumpcheck)
    {
        vec vel = chase && tv.dead < 0 ? chase->vel : vec(0, 0, 0);
        bool interm = gs_intermission(game::gamestate); // intermission is a slow orbit
        static vector<shotcand> cands;
        cands.setsize(0);
        if(!interm) loopv(mapcams)
        {
            if(i == tv.shot || !entities::ents.inrange(mapcams[i].ent)) continue;
            float mindist, maxdist, dist = mapcampos(mapcams[i]).dist(focus);
            mapcamrange(mapcams[i], mindist, maxdist);
            if(dist < mindist || dist > maxdist) continue;
            shotcand &c = cands.add();
            c.id = i;
            c.order = fabs(logf(max(dist, 1.f)/SHOT_IDEALDIST));
        }
        cands.sort(candorder);

        int best = SHOT_NONE;
        float bestscore = -1;
        loopv(cands)
        {
            if(i >= SHOT_CHECKS) break;
            mapcam &c = mapcams[cands[i].id];
            float yaw = 0, pitch = 0;
            if(c.fixed) mapcamview(c, yaw, pitch);
            vec pos = mapcampos(c);
            float fov = zoomfov(pos, focus, hasopp, opp, mapcamfov(c)), score = scoreshot(pos, focus, hasopp, opp, cands[i].id, c.fixed, yaw, pitch, jumpcheck, vel, fov);
            if(score > 0 && c.railed)
            { // a rail camera is only as good as where the rail takes it
                float mindist, maxdist;
                mapcamrange(c, mindist, maxdist);
                loopk(SHOT_RAILSTEPS)
                {
                    vec ahead;
                    float ayaw, apitch;
                    if(!mapcamahead(c, (k+1)*SHOT_RAILSTEP, ahead, ayaw, apitch)) break;
                    float dist = ahead.dist(focus);
                    bool sees = dist >= mindist && dist <= maxdist && cansee(ahead, focus) && (!c.fixed || inframe(ahead, ayaw, apitch, focus, 1, fov));
                    score += sees ? SHOT_RAILSEE : -SHOT_RAILHIDE;
                }
            }
            if(score > bestscore) { bestscore = score; best = cands[i].id; }
        }
        if(!interm && chase && (tv.shot != SHOT_CHASE || tv.chase != chase->clientnum))
        {
            vec anchor, pos;
            float yaw = chaseheading(chase, hasopp, opp);
            if(genwant(SHOT_CHASE, yaw, 0, focus, hasopp, opp, chase, anchor, pos))
            {
                float score = scoreshot(pos, focus, hasopp, opp, SHOT_CHASE, false, 0, 0, jumpcheck, vel, game::specfov);
                if(score > 0 && score*SHOT_MAPCAMBIAS > bestscore) { bestscore = score*SHOT_MAPCAMBIAS; best = SHOT_CHASE; pendinggen.shot = SHOT_CHASE; pendinggen.yaw = yaw; pendinggen.side = 0; }
            }
        }

        float baseyaw = camera1->yaw, basepitch;
        if(hasopp) vectoyawpitch(vec(opp).sub(focus).normalize(), baseyaw, basepitch);
        else if(chase) baseyaw = chase->yaw;
        static const float wideyaws[] = { 90, -90, 60, -60, 120, -120, 180 };
        if(!interm) loopi(sizeof(wideyaws)/sizeof(wideyaws[0])) loopj(3)
        {
            vec anchor, pos;
            float yaw = baseyaw + wideyaws[i];
            if(!genwant(SHOT_WIDE, yaw, j, focus, hasopp, opp, chase, anchor, pos)) continue;
            float score = scoreshot(pos, focus, hasopp, opp, SHOT_WIDE, false, 0, 0, jumpcheck, vel, zoomfov(pos, focus, hasopp, opp, game::specfov));
            if(score > 0 && score*SHOT_MAPCAMBIAS > bestscore) { bestscore = score*SHOT_MAPCAMBIAS; best = SHOT_WIDE; pendinggen.shot = SHOT_WIDE; pendinggen.yaw = yaw; pendinggen.side = j; }
        }
        if(!interm && chase && hasopp && tv.dead < 0 && focus.dist(opp) <= GEN_SHOULDERRANGE) loopi(2)
        {
            vec anchor, pos;
            float side = i ? -1 : 1;
            if(!genwant(SHOT_SHOULDER, 0, side, focus, hasopp, opp, chase, anchor, pos)) continue;
            float score = scoreshot(pos, focus, hasopp, opp, SHOT_SHOULDER, false, 0, 0, jumpcheck, vel, game::specfov);
            if(score > 0 && score*SHOT_MAPCAMBIAS > bestscore) { bestscore = score*SHOT_MAPCAMBIAS; best = SHOT_SHOULDER; pendinggen.shot = SHOT_SHOULDER; pendinggen.yaw = 0; pendinggen.side = side; }
        }
        if(tv.dead >= 0 || !gs_playing(game::gamestate))
        {
            float yaw, pitch;
            vectoyawpitch(vec(camera1->o).sub(focus).normalize(), yaw, pitch);
            loopi(8) loopj(2)
            {
                vec anchor, pos;
                float oyaw = yaw + i*45;
                if(!genwant(SHOT_ORBIT, oyaw, j, focus, hasopp, opp, chase, anchor, pos)) continue;
                float score = scoreshot(pos, focus, hasopp, opp, SHOT_ORBIT, false, 0, 0, jumpcheck, vel, game::specfov);
                if(score > 0 && score*SHOT_MAPCAMBIAS > bestscore) { bestscore = score*SHOT_MAPCAMBIAS; best = SHOT_ORBIT; pendinggen.shot = SHOT_ORBIT; pendinggen.yaw = oyaw; pendinggen.side = j; }
            }
        }
        return best;
    }

    static bool shotpos(vec &pos, float yaw, float pitch)
    {
        if(tv.shot == SHOT_CHASE)
        {
            gameent *d = tv.chase >= 0 ? game::getclient(tv.chase) : NULL;
            if(!d || d->isspectator()) return false;
        }
        if(isgenerated(tv.shot))
        {
            pos = tv.genpos;
            return true;
        }
        if(!mapcams.inrange(tv.shot) || !entities::ents.inrange(mapcams[tv.shot].ent)) return false;
        pos = mapcampos(mapcams[tv.shot]);
        return true;
    }

    // moves a Generated shot's camera after the action, keeping the offset it was given at the cut, but only through open space:
    // a wide shot stays put like a camera on a tripod, and the others stop where they are, turning to follow, rather than touch a wall
    static void genupdate(const vec &focus, bool hasopp, const vec &opp, gameent *chase, float secs)
    {
        if(secs <= 0 || tv.shot == SHOT_WIDE) return;
        vec anchor = tv.shot == SHOT_SHOULDER && chase ? chase->headpos() : focus, offset = tv.genoffset;
        if(tv.shot == SHOT_CHASE)
        { // swings round behind the player as they change direction, at its own pace
            gameent *d = tv.chase >= 0 ? game::getclient(tv.chase) : NULL;
            if(!d) return;
            anchor = d->headpos();
            float want = chaseheading(d, hasopp && d == chase, opp);
            tv.genyaw = smoothdamp(tv.genyaw, tv.genyaw + wrapangle(want - tv.genyaw), tv.genside, SHOT_CHASETURN*spectvsmooth, AIM_TURNMAX, secs);
            offset = vec(tv.genyaw*RAD, -SHOT_CHASEPITCH*RAD).mul(-SHOT_CHASEDIST);
        }
        else if(tv.shot == SHOT_ORBIT)
        {
            float yaw, pitch;
            vectoyawpitch(vec(offset).normalize(), yaw, pitch);
            offset = vec((yaw + GEN_ORBITSPEED*secs)*RAD, pitch*RAD).mul(offset.magnitude());
        }
        else if(tv.shot == SHOT_SHOULDER && hasopp)
        { // stays behind the Subject as they and their opponent move around each other
            vec want;
            if(genwant(SHOT_SHOULDER, 0, tv.genside, focus, hasopp, opp, chase, anchor, want)) offset = vec(want).sub(anchor);
        }
        vec want = vec(anchor).add(offset), test = want;
        bool open = clearof(anchor, test, GEN_ROOM) >= offset.magnitude()*GEN_FULLREACH && roomy(want);
        if(open && tv.shot == SHOT_ORBIT) tv.genoffset = offset; // an orbit that meets a wall waits there for the action to move
        if(!open) want = tv.genpos; // no room: stop and turn to follow, which is cut away from if they're lost
        vec next = tv.genpos, vel = tv.genvel;
        next.x = smoothdamp(next.x, want.x, vel.x, GEN_TIME*spectvsmooth, 0, secs);
        next.y = smoothdamp(next.y, want.y, vel.y, GEN_TIME*spectvsmooth, 0, secs);
        next.z = smoothdamp(next.z, want.z, vel.z, GEN_TIME*spectvsmooth, 0, secs);
        if(!clearpath(tv.genpos, next) || (!roomy(next) && roomy(tv.genpos)))
        { // never brushes past anything on the way, and never moves into a tight spot, though one that started in one may move out
            tv.genvel = vec(0, 0, 0);
            return;
        }
        tv.genpos = next;
        tv.genvel = vel;
    }

    static void cutto(int shot, gameent *chase, const vec &focus, bool hasopp, const vec &opp)
    {
        tv.recent[1] = tv.recent[0];
        tv.recent[0] = tv.shot;
        tv.shot = shot;
        tv.chase = shot == SHOT_CHASE && chase ? chase->clientnum : -1;
        tv.shotstart = lastmillis;
        tv.lostsince = 0;
        tv.nextpick = 0;

        float yaw = camera1->yaw, pitch = camera1->pitch;
        vec pos;
        if(isgenerated(shot))
        {
            vec anchor;
            if(pendinggen.shot != shot && shot == SHOT_CHASE && chase)
            { // a chase chosen without being scored, as nothing else would do
                pendinggen.yaw = chaseheading(chase, hasopp, opp);
                pendinggen.side = 0;
            }
            tv.genyaw = pendinggen.yaw;
            tv.genside = shot == SHOT_CHASE ? 0 : pendinggen.side; // a chase keeps its turning speed here
            if(!genwant(shot, tv.genyaw, tv.genside, focus, hasopp, opp, chase, anchor, pos) && shot != SHOT_CHASE) pos = anchor = focus; // a chase without room still trails as far as it can
            tv.genpos = pos;
            tv.genvel = vec(0, 0, 0);
            tv.genoffset = vec(pos).sub(anchor);
        }
        else if(!shotpos(pos, yaw, pitch)) return;
        vec aimat = aimpoint(pos, focus, hasopp, opp);
        if(mapcams.inrange(shot) && mapcams[shot].fixed) mapcamview(mapcams[shot], yaw, pitch);
        else vectoyawpitch(vec(aimat).sub(pos).normalize(), yaw, pitch);
        camera1->yaw = yaw;
        camera1->pitch = pitch;
        camera1->roll = 0;
        camera1->o = pos;
        aimreset(aimat);
        tv.fov = shotfov(shot, pos, focus, hasopp, opp);
        tv.fovvel = 0;
        tv.sides = hasopp ? sideof(focus, opp, pos) : 0;
        tv.sidesopponent = hasopp ? tv.opponent : -1;
    }

    static void thinkshot(const vec &focus, gameent *chase, bool hasopp, const vec &opp)
    {
        vec pos;
        bool hasshot = tv.shot != SHOT_NONE && shotpos(pos, camera1->yaw, camera1->pitch);
        bool toofar = hasshot && tv.shot == SHOT_WIDE && pos.dist(focus) > GEN_WIDEMAX; // it stays put, so the action can leave it behind
        bool blocked = hasshot && clutter(pos, camera1->yaw, camera1->pitch, pos.dist(focus)) >= SHOT_CLUTTERMAX,
             steep = tv.shot == SHOT_WIDE && camera1->pitch < -GEN_STEEP,
             framed = hasshot && !blocked && !steep && !toofar && inframe(pos, camera1->yaw, camera1->pitch, focus, 1), seen = framed && cansee(pos, focus);
        if(seen && mapcams.inrange(tv.shot) && mapcams[tv.shot].railed)
        { // cut before the rail carries the camera behind something
            vec ahead;
            float ayaw, apitch;
            if(mapcamahead(mapcams[tv.shot], SHOT_RAILAHEAD, ahead, ayaw, apitch) && !cansee(ahead, focus)) seen = framed = false;
        }
        if(seen) tv.lostsince = 0;
        else
        {
            if(!tv.lostsince) tv.lostsince = lastmillis;
        }

        int age = lastmillis - tv.shotstart;
        int lostfor = tv.lostsince ? lastmillis - tv.lostsince : 0;
        bool lost = framed ? age >= paceminshot[pace()] && lostfor >= SHOT_HIDDEN : lostfor >= (blocked ? SHOT_CLUTTERLOST : SHOT_LOST*max(spectvsmooth, 1.f)), // a gentler camera is given longer to catch up
             cut = !hasshot || (age >= SHOT_FLOOR && (lost || (tv.shot == SHOT_CHASE && tv.subject >= 0 && tv.chase != tv.subject && tv.dead < 0)));
        bool timeup = hasshot && age >= pacemaxshot[pace()];
        if(!cut && !timeup) return;
        if(hasshot && lastmillis < tv.nextpick) return; // nothing better a moment ago: don't search every frame while holding

        int next = pickshot(focus, chase, hasopp, opp, true);
        if(next == SHOT_NONE) next = pickshot(focus, chase, hasopp, opp, false); // allow a jump cut over showing nothing
        if(next == SHOT_NONE)
        {
            tv.nextpick = lastmillis + SHOT_RETRY;
            if(hasshot && (seen || timeup)) return; // nothing better: hold this one
            if(!chase || (tv.shot == SHOT_CHASE && tv.chase == chase->clientnum)) return;
            next = SHOT_CHASE; // never stay on a view of nothing
        }
        cutto(next, chase, focus, hasopp, opp);
    }

    void reset()
    {
        tv.reset();
        mapcams.setsize(0);
        mapcamsbuilt = false;
        heats.setsize(0);
        objs.setsize(0);
        objlast.setsize(0);
        objspeed.setsize(0);
        aimclear();
    }

    void removeplayer(gameent *d)
    {
        if(!d) return;
        if(tv.subject == d->clientnum) tv.subject = -1;
        if(tv.opponent == d->clientnum) tv.opponent = -1;
        if(tv.killer == d->clientnum) tv.killer = -1;
        if(tv.dead == d->clientnum) { tv.dead = -1; tv.aftermath = 0; }
        if(tv.chase == d->clientnum && tv.shot == SHOT_CHASE) tv.shot = SHOT_NONE;
        heatstate *h = getheat(d->clientnum);
        if(h) h->reset();
    }

    static void setfocus(gameent *chase)
    {
        gameent *d = subjectplayer();
        if(canwatch(d) || (d && tv.dead == d->clientnum && tv.killer < 0)) game::focus = d;
        else if(canwatch(chase)) game::focus = chase;
        else if(tv.subjectobj >= 0 && objs.inrange(tv.subjectobj) && objs[tv.subjectobj].lastowner && !objs[tv.subjectobj].lastowner->isspectator()) game::focus = objs[tv.subjectobj].lastowner;
        else game::focus = game::player1;
    }

    static bool direct();

    bool update()
    {
        if(gs_waiting(game::gamestate)) return true; // the map's own camera holds until the match starts
        if(!game::tvmode())
        {
            if(tv.active)
            {
                tv.active = false;
                aimclear();
            }
            return false;
        }
        if(tv.active && tv.viewframe >= 0)
        { // start from the view SpecTV left, as UI viewports draw with cameras of their own
            camera1->o = tv.viewpos;
            camera1->yaw = tv.viewyaw;
            camera1->pitch = tv.viewpitch;
            camera1->roll = 0;
            camera1->resetinterp();
            curfov = tv.viewfov;
            if(tv.viewframe == totalmillis) return true; // already directed this frame
        }
        if(!direct()) return false;
        tv.viewframe = totalmillis;
        tv.viewpos = camera1->o;
        tv.viewyaw = camera1->yaw;
        tv.viewpitch = camera1->pitch;
        tv.viewfov = curfov;
        return true;
    }

    static bool direct()
    {

        if(!gs_playing(game::gamestate) || game::spectvfollow == game::player1->clientnum) game::spectvfollow = -1;
        if(game::spectvfollow >= 0)
        {
            gameent *d = game::getclient(game::spectvfollow);
            if(!d || d->isspectator()) game::spectvfollow = -1;
        }

        if(!mapcamsbuilt) buildmapcams();
        if(!tv.active)
        {
            int follow = game::spectvfollow;
            tv.reset();
            tv.active = true;
            tv.intermission = gs_intermission(game::gamestate);
            game::spectvfollow = follow;
            fade.begin(); // starting to watch
        }
        if(tv.intermission != gs_intermission(game::gamestate))
        { // into or out of intermission: a fresh start
            tv.intermission = !tv.intermission;
            tv.intermnext = tv.intermstep = 0;
            tv.subject = tv.subjectobj = -1;
            tv.dead = -1;
            tv.aftermath = 0;
            tv.shot = SHOT_NONE;
            tv.lastthink = 0;
            fade.begin();
        }

        float secs = curtime/1000.f;
        if(secs > 0)
        {
            float decay = expf(-secs/INTEREST_DECAY);
            loopv(heats) heats[i].heat *= decay;
        }
        if(!tv.lastthink || lastmillis - tv.lastthink >= SUBJECT_THINK || lastmillis < tv.lastthink)
        {
            updateobjectives(tv.lastthink && lastmillis > tv.lastthink ? (lastmillis - tv.lastthink)/1000.f : 0);
            updateengaged();
            thinksubject();
            thinkopponent();
            tv.lastthink = lastmillis;
        }

        vec focus, opp;
        gameent *chase = NULL;
        if(!focuspoint(focus, chase))
        {
            choosesubject();
            thinkopponent();
            if(!focuspoint(focus, chase))
            { // nobody to watch: hold where we are
                game::focus = game::player1;
                return true;
            }
        }
        bool hasopp = opponentpoint(opp);
        thinkshot(focus, chase, hasopp, opp);
        setfocus(chase);

        if(isgenerated(tv.shot)) genupdate(focus, hasopp, opp, chase, secs);
        vec pos;
        if(!shotpos(pos, camera1->yaw, camera1->pitch)) return true;
        if(mapcams.inrange(tv.shot) && mapcams[tv.shot].fixed)
        {
            float yaw, pitch;
            mapcamview(mapcams[tv.shot], yaw, pitch);
            aimturn(yaw, pitch, camera1->yaw, camera1->pitch);
        }
        else
        {
            aimupdate(pos, aimpoint(pos, focus, hasopp, opp), camera1->yaw, camera1->pitch);
        }
        camera1->roll = 0;
        camera1->o = pos;
        camera1->resetinterp();

        float want = shotfov(tv.shot, pos, focus, hasopp, opp);
        bool hidden = tv.lostsince && lastmillis - tv.lostsince >= ZOOM_HIDDEN;
        if(hidden) want = mapcams.inrange(tv.shot) ? mapcamfov(mapcams[tv.shot]) : float(game::specfov);
        if(tv.fov <= 0) tv.fov = want;
        else if(secs > 0) tv.fov = smoothdamp(tv.fov, want, tv.fovvel, (hidden ? ZOOM_TIME*0.5f : ZOOM_TIME)*spectvsmooth, 0, secs); // widening on a wall is quicker
        curfov = tv.fov;
        return true;
    }
}

namespace game
{
    // whether SpecTV is showing its broadcast HUD in place of the followed player's own
    bool broadcastview() { return tvmode() && spectv::spectvhud; }
}
