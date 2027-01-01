// the worm: the actor is its head, which steers itself over open ground, and every client lays its body along the way the head went
#include "game.h"

namespace worm
{
    // the joints and sizes of the models at mdlscale 100, see actors/worm
    const float LINK = 40, WIDTH = 22, HEADAHEAD = 36, TRAILGAP = 4, TRAILJUMP = 256;
    const float STEP = 40, CLIMB = 30, TURN = 24, TILT = 18, STEEP = 40; // length of each step it looks ahead, the most it climbs, turns and tilts in one, and the steepest it goes
    const float BITE = 44, REACHUP = 64; // how far from its mouth it gets someone, and how far above the ground it notices them
    const float LUNGE = 320, LUNGETURN = 36; // how close it stops weaving and opens its mouth, and what it turns by from there
    const float REAR = 90, STRIKE = 150; // how far above someone it rears up, and how close it comes down on them from there
    const float WEAVELEN = 400, BURROWLEN = 520; // how far it goes for each swing from side to side and each dip into the ground
    const int EFFECTMILLIS = 80, GOALS = 20, GOALNEAR = 500, LOOKS = 10, AHEAD = 3, DIVE = 6, CHECKMILLIS = 250, LUNGEMILLIS = 50, GOALMILLIS = 20000, LOSTMILLIS = 10000;

    bool is(physent *d) { return gameent::is(d) && ((gameent *)d)->actortype == A_WORM; }

    int links() { return G(wormsegments) + 1; } // one for each body and the tail

    const char *linkmodel(int i) { return i < G(wormsegments) ? "actors/worm/body" : "actors/worm/tail"; }

    void preload()
    {
        loopi(2) loadmodel(linkmodel(i ? 0 : G(wormsegments)), -1, true);
    }

    // rays here go by what can be seen, as the sand out of bounds can have nothing solid about it
    static bool outside(const vec &p, float clear)
    { // whether a spot on the ground is out where players die or the map has no waypoints
        return ai::clipped(vec(p).addz(WIDTH), false) || ai::closestwaypoint(p, clear, false, false) < 0;
    }

    static bool ground(vec &p, bool out, bool room, float clear)
    { // moves a spot to the ground, and whether the worm can go over it: on its own side of outside(), not in clip and under open sky
        vec o = vec(p).addz(STEP*2);
        float dist = raycube(o, vec(0, 0, -1), STEP*4, RAY_POLY);
        if(dist <= 0 || dist >= STEP*4 || fabs(o.z - dist - p.z) > CLIMB) return false;
        p.z = o.z - dist;
        int clip = lookupmaterial(vec(p).addz(WIDTH))&MATF_CLIP;
        return clip != MAT_CLIP && clip != MAT_AICLIP && outside(p, clear) == out && (!room || raycube(vec(p).addz(1), vec(0, 0, 1), G(wormroom), RAY_POLY) >= G(wormroom));
    }

    static int lookalong(gameent *d, vec p, float want, bool out, float clear, vec &next)
    { // how many steps are clear as it turns to a heading, and where it is after AHEAD of them
        float yaw = d->yaw, size = WIDTH*d->curscale;
        loopi(LOOKS)
        {
            float off = want - yaw;
            off -= 360*floorf((off + 180)/360);
            yaw += clamp(off, -TURN, TURN);
            vec dir(yaw*RAD, 0.f), side(-dir.y, dir.x, 0);
            p.add(vec(dir).mul(STEP));
            if(!ground(p, out, true, clear)) return i;
            loopk(2)
            {
                vec q = vec(side).mul(k ? size : -size).add(p);
                if(!ground(q, out, false, clear)) return i;
            }
            if(i < AHEAD) next = p;
        }
        return LOOKS;
    }

    static bool edible(gameent *d, gameent *e)
    {
        return e->actortype < A_ENEMY && ai::targetable(d, e) && !physics::isghost(e, d, true) && !e->protect(lastmillis, m_protect(game::gamemode, game::mutators));
    }

    #define loopedible(d, e) \
        loopi(game::numdynents()) if(gameent *e = (gameent *)game::iterdynents(i)) if(edible(d, e))

    static float keepclear(bool out, bool lunge) { return G(wormclear)*(out && lunge ? 0.5f : 1.f); } // comes some way in for someone it's about to get

    static gameent *findprey(gameent *d, const vec &pos, bool out)
    { // the nearest player on the ground it can go over
        gameent *best = NULL;
        float dist = G(wormhunt);
        loopedible(d, e)
        {
            vec p = e->feetpos(1);
            float len = p.dist(pos), drop = raycube(p, vec(0, 0, -1), REACHUP, RAY_POLY);
            if(len >= dist || drop >= REACHUP) continue;
            p.z -= drop;
            if(!ground(p, out, true, keepclear(out, p.dist2(pos) < LUNGE*d->curscale))) continue;
            best = e;
            dist = len;
        }
        return best;
    }

    static void bite(gameent *d)
    { // swallows whoever its head runs into
        vec mouth = vec(d->yaw*RAD, d->pitch*RAD).mul(HEADAHEAD*d->curscale).add(d->center());
        loopedible(d, e)
        {
            vec pos = e->center();
            if(pos.dist(mouth) > BITE*d->curscale) continue;
            if(weapons::doshot(d, pos, W_MELEE, true, false, 0, e)) d->ai->kickcheck = lastmillis + CHECKMILLIS; // the server takes a moment to say they died
            return;
        }
    }

    static bool tooclose(gameent *d, const vec &pos, const vec &o)
    { // whether it would only go round and round someone: inside the circle it turns in, or behind it without room to come back
        float radius = STEP*d->curscale/(LUNGETURN*RAD);
        vec dir(d->yaw*RAD, 0.f), side(-dir.y, dir.x, 0), off = vec(o).sub(pos);
        if(off.dot2(dir) < 0 && off.magnitude2() < radius*3) return true;
        if(off.dot(side) < 0) side.neg();
        return vec(side).mul(radius).add(pos).dist2(o) < radius - BITE*d->curscale*0.25f;
    }

    void steer(gameent *d)
    { // run by the client that has the AI, in place of the usual waypoints
        vec pos = d->center(), &goal = d->ai->spot; // the height of the goal is that of the ground where it last was
        d->move = 1;
        d->strafe = 0;
        d->ai->dontmove = true; // nothing to do with waypoints, so they have no say in whether it's stuck

        vec home = entities::ents.inrange(d->spawnpoint) ? entities::ents[d->spawnpoint]->o : pos;
        home.z -= max(raycube(home, vec(0, 0, -1), 0, RAY_POLY), 0.f);
        bool out = outside(home, G(wormclear)), lost = !d->ai->lastturn || (d->ai->lostmillis && lastmillis - d->ai->lostmillis >= LOSTMILLIS);

        gameent *prey = lost ? NULL : findprey(d, pos, out);
        bool lunge = prey && prey->o.dist2(pos) < LUNGE*d->curscale, pass = lunge && tooclose(d, pos, prey->o);
        d->action[AC_WALK] = !prey; // runs when it's after someone
        if(prey)
        {
            goal.x = prey->o.x;
            goal.y = prey->o.y;
            d->ai->lastturn = max(lastmillis, 1);
        }
        else if(lost || lastmillis - d->ai->lastturn >= GOALMILLIS || goal.dist2(pos) <= STEP*8)
        { // somewhere near and mostly ahead, or its entity when it has been under for too long
            vec next = home;
            if(!lost) loopi(GOALS)
            {
                vec p(pos.x, pos.y, goal.z), dir = vec((d->yaw + (i < GOALS/2 ? rnd(181) - 90 : rnd(360)))*RAD, 0.f).mul(STEP);
                int steps = (GOALNEAR + rnd(GOALNEAR*2))/int(STEP);
                while(steps > 0 && ground(p.add(dir), out, true, G(wormclear))) steps--; // only where it can go over the ground all the way
                if(steps > 0 || p.dist2(home) > G(wormroam)) continue;
                next = p;
                break;
            }
            goal = vec(next.x, next.y, lost ? home.z : goal.z);
            d->ai->lastturn = max(lastmillis, 1);
            d->ai->lostmillis = d->ai->lastcheck = 0;
        }

        if(!d->ai->lastcheck || lastmillis - d->ai->lastcheck >= (lunge ? LUNGEMILLIS : CHECKMILLIS))
        {
            float want, pitch;
            game::getyawpitch(pos, goal, want, pitch);
            if(pass) want = d->yaw; // on and under, to come back at them
            vec floor(pos.x, pos.y, goal.z), ahead = floor;
            int best = 0, need = prey ? clamp(int(goal.dist2(pos)/STEP), 1, LOOKS) : LOOKS; // no further than to its prey
            loopi(18)
            { // straight for the goal, then further and further to either side of it
                float yaw = want + (i%2 ? 1 : -1)*((i + 1)/2)*TURN;
                vec next = floor;
                int clear = lookalong(d, floor, yaw, out, keepclear(out, lunge), next);
                if(clear <= best) continue;
                best = clear;
                d->ai->targyaw = yaw;
                ahead = next;
                if(best >= need) break;
            }
            if(best >= min(need, DIVE))
            {
                d->ai->lostmillis = 0;
                ground(floor, out, false, keepclear(out, lunge));
                goal.z = floor.z;
                ahead.z += G(wormheight)*d->curscale;
                if(pass) ahead.z -= G(wormburrow)*d->curscale;
                else if(lunge)
                { // up, then down on them
                    float away = prey->o.dist2(pos);
                    ahead = away < STRIKE*d->curscale ? prey->center() : vec(d->yaw*RAD, 0.f).mul(STEP*d->curscale).add(pos);
                    if(away >= STRIKE*d->curscale) ahead.z = prey->center().z + REAR*d->curscale;
                }
                else ahead.z -= G(wormburrow)*d->curscale*(0.5f - 0.5f*cosf((d->ai->travelled + STEP*AHEAD)*2*M_PI/(BURROWLEN*d->curscale)));
            }
            else
            { // no way on, so it goes under until there is
                if(!d->ai->lostmillis) d->ai->lostmillis = max(lastmillis, 1);
                d->ai->targyaw = want;
                ahead = vec(d->yaw*RAD, 0.f).mul(STEP*AHEAD).add(floor).subz(G(wormdepth)*d->curscale);
            }
            game::getyawpitch(pos, ahead, want, d->ai->targpitch);
            d->ai->targpitch = clamp(d->ai->targpitch, -(lunge ? 60.f : STEEP), lunge ? 60.f : STEEP);
            d->ai->lastcheck = max(lastmillis, 1);
        }

        // never turns faster than its body can follow
        float speed = d->vel.magnitude(), dist = speed*clamp(lastmillis - d->ai->lastrun, 0, 100)/1000.f, steps = dist/(STEP*d->curscale), yaw = d->ai->targyaw;
        d->ai->travelled = fmodf(d->ai->travelled + dist, WEAVELEN*BURROWLEN*d->curscale);
        if(!lunge) yaw += G(wormweave)*(prey ? 0.5f : 1.f)*sinf(d->ai->travelled*2*M_PI/(WEAVELEN*d->curscale)); // less of it in a hurry
        game::scaleyawpitch(d->yaw, d->pitch, yaw, d->ai->targpitch, (lunge ? LUNGETURN : TURN)*steps, (lunge ? LUNGETURN : TILT)*steps, -1);
        d->vel = vec(d->yaw*RAD, d->pitch*RAD).mul(speed); // no drifting, the body goes where the head points

        if(lastmillis >= d->ai->kickcheck) bite(d);
    }

    static void follow(gameent *d)
    { // joints an exact link apart in a straight line along the trail, as the pieces don't stretch
        vector<vec> &trail = d->trail, &joints = d->joints;
        vec pos = d->center(), last = pos, from = pos, back = vec(d->yaw*RAD, d->pitch*RAD).neg();
        float link = LINK*d->curscale;

        if(!trail.empty() && trail[0].dist(pos) > TRAILJUMP) trail.setsize(0); // moved rather than went there
        if(trail.empty() || trail[0].dist(pos) >= TRAILGAP) trail.insert(0, pos);

        joints.setsize(0);
        joints.add(pos);
        int n = 0;
        loopi(links())
        {
            while(n < trail.length() && trail[n].dist(last) < link) from = trail[n++];
            if(n >= trail.length()) trail.add(vec(back).mul(link*2).add(from)); // no more trail, so straight on
            vec dir = vec(trail[n]).sub(from).safenormalize(), off = vec(from).sub(last);
            float b = off.dot(dir), c = off.squaredlen() - link*link;
            from.add(vec(dir).mul(sqrtf(max(b*b - c, 0.f)) - b));
            back = vec(from).sub(last).safenormalize();
            last = joints.add(from);
        }
        trail.setsize(min(trail.length(), n + 1));
    }

    static void gape(gameent *d)
    { // opens its mouth for whoever is close in front of it
        bool open = false;
        vec dir(d->yaw*RAD, 0.f), from = d->center();
        loopedible(d, e)
        {
            vec off = vec(e->center()).sub(from);
            if((open = off.magnitude() <= LUNGE*d->curscale && off.dot2(dir) > off.magnitude2()*0.5f)) break;
        }
        if(!open) d->gape = 0;
        else if(!d->gape) d->gape = max(lastmillis, 1);
    }

    static void effects(gameent *d)
    { // sand where each piece goes through the ground, and the sound from the piece nearest to the camera
        static fx::FxHandle sandfx = fx::getfxhandle("FX_WORM_SAND");
        static fx::FxHandle movefx = fx::getfxhandle("FX_WORM_MOVE");
        float size = WIDTH*d->curscale;
        int under = 0, nearest = 0;
        loopv(d->joints)
        {
            if(d->joints[i].squaredist(camera1->o) < d->joints[nearest].squaredist(camera1->o)) nearest = i;
            vec dir = vec(i ? d->joints[i - 1] : d->joints[i]).sub(d->joints[i ? i : 1]).safenormalize(), o = vec(d->joints[i]).addz(size*2);
            o.add(vec(-dir.y, dir.x, 0).mul(rnd(2) ? size : -size)).add(vec(dir).mul(rnd(int(LINK))*d->curscale)); // from either side of it
            float dist = raycube(o, vec(0, 0, -1), size*3, RAY_POLY);
            if(dist <= size) under++; // the top of it is in the ground
            if(dist <= 0 || dist >= size*3) continue; // all of it is under or over the ground
            o.z -= dist;
            fx::createfx(sandfx).setfrom(o).setscale(d->curscale).setcolor(bvec::fromcolor(G(wormcoloursand)));
        }
        fx::createfx(movefx, &d->movefx).setfrom(d->joints[nearest]).setparam(0, under/float(d->joints.length()))
            .setparam(1, clamp(d->vel.magnitude()/max(d->speed*movestraight*moverun, 1.f), 0.f, 1.f));
    }

    void update()
    {
        static int lasteffects = 0;
        bool doeffects = lastmillis < lasteffects || lastmillis - lasteffects >= EFFECTMILLIS;
        if(doeffects) lasteffects = lastmillis;
        loopv(game::players) if(is(game::players[i]))
        {
            gameent *d = game::players[i];
            if(d->state == CS_ALIVE)
            {
                follow(d);
                gape(d);
                if(doeffects) effects(d);
            }
            else
            {
                d->trail.setsize(0);
                d->joints.setsize(0);
            }
        }
    }

    void render(gameent *d, modelstate &mdl)
    { // the head is drawn by the caller, as for any other actor
        mdl.o = d->center();
        int bitten = d->weaptime[W_MELEE];
        if(bitten && lastmillis - bitten < 1000)
        {
            mdl.anim = ANIM_TRIGGER_OFF;
            mdl.basetime = bitten;
        }
        else if(d->gape)
        {
            mdl.anim = ANIM_TRIGGER_ON;
            mdl.basetime = d->gape;
        }
        #define WORMCOL(n, name) { mdl.material[n] = bvec::fromcolor(G(name)); mdl.matbright[n] = 1; }
        WORMCOL(0, wormcolour);
        WORMCOL(1, wormcolouraccent);
        WORMCOL(2, wormcolourlight);
        WORMCOL(3, wormcoloureye);
        #undef WORMCOL
        if(mdl.flags&MDL_NORENDER) return;
        loopi(d->joints.length() - 1)
        {
            modelstate piece = mdl;
            piece.o = d->joints[i];
            piece.anim = ANIM_MAPMODEL|ANIM_LOOP;
            game::getyawpitch(d->joints[i + 1], d->joints[i], piece.yaw, piece.pitch);
            piece.roll = 0;
            rendermodel(linkmodel(i), piece, NULL);
        }
    }

    void killed(gameent *d)
    {
        static fx::FxHandle explodefx = fx::getfxhandle("FX_WORM_EXPLODE");
        loopv(d->joints)
        {
            fx::createfx(explodefx).setfrom(d->joints[i]).setscale(d->curscale);
            if(i%3) continue;
            adddynlight(d->joints[i], WIDTH*10*d->curscale, vec(1.f, 0.5f, 0.1f), 1000);
            emitsoundpos(WSND2(W_GRENADE, false, S_W_EXPLODE), d->joints[i]);
        }
    }

    float reach(gameent *d) { return (links() + 2)*LINK*d->curscale; }

    static vec volume(gameent *d, int i)
    { // the middle of the head, then of each link behind it
        if(!i) return vec(d->yaw*RAD, d->pitch*RAD).mul(HEADAHEAD*d->curscale).add(d->joints[0]);
        return vec(d->joints[i - 1]).add(d->joints[i]).mul(0.5f);
    }

    bool collide(physent *d, const vec &dir, gameent *e)
    {
        float size = WIDTH*e->curscale;
        loopv(e->joints) if(ellipsecollide(d, dir, volume(e, i), vec(0, 0, 0), 0, size, size, size, size)) return true;
        return false;
    }

    bool trace(const vec &from, const vec &to, float &dist, gameent *e)
    {
        float size = WIDTH*e->curscale, best = 1e16f;
        loopv(e->joints)
        {
            vec o = volume(e, i);
            float t = 1e16f;
            if(linecylinderintersect(from, to, vec(o).subz(size), vec(o).addz(size), size, t)) best = min(best, t);
        }
        if(best > 1) return false;
        dist = best*from.dist(to);
        return true;
    }

    float distance(const vec &o, gameent *e)
    { // to the nearest part of it, so a blast hurts it once
        float size = WIDTH*e->curscale, best = 1e16f;
        loopv(e->joints)
        {
            vec p = volume(e, i);
            best = min(best, closestpointcylinder(o, vec(p).subz(size), vec(p).addz(size), size).dist(o));
        }
        return best;
    }
}
