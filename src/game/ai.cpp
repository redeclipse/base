#include "game.h"
namespace ai
{
    avoidset obstacles, wpavoid;
    int avoidmillis = 0, iteration = -1, itermillis = 0, itercount = 0;
    vec aitarget(0, 0, 0);

    VAR(0, aidebug, 0, 0, 7);
    VAR(0, aidebugfocus, 0, 1, 2);

    #define AISTATESPARE 8 // room kept in a bot's state list so pushing states mid-run never moves the one being run
    #define AISTEERDROP (JUMPMIN*3) // the furthest drop a shortcut an actor steers along may cross, so it never cuts through a pit

    static int playstart = 0;

    VARF(0, showwaypoints, 0, 0, 1, if(showwaypoints) getwaypoints());

    VAR(IDF_PERSIST, autosavewaypoints, 0, 1, 1);
    VAR(IDF_PERSIST, showwaypointsdrop, 0, 1, 1);
    VAR(IDF_PERSIST, showwaypointsradius, 0, 256, VAR_MAX);
    VAR(IDF_PERSIST|IDF_HEX, showwaypointscolour, 0, 0xFF00FF, 0xFFFFFF);
    VAR(IDF_PERSIST, showaiinfo, 0, 0, 2); // 0/1 = shows/hides bot join/parts, 2 = show more verbose info

    bool dbgfocus(gameent *d)  { return d->ai && (!aidebugfocus || d == game::focus || (aidebugfocus != 2 && !game::focus->ai)); }

    void savemap(bool force, const char *mname)
    {
        if(autosavewaypoints || force) savewaypoints(true, mname);
    }

    void startmap(bool empty)    // called just after a map load
    {
        if(autosavewaypoints) savewaypoints();
        clearwaypoints(true);
        waypointversion = -1;
        showwaypoints = dropwaypoints = 0;
        if(!empty) getwaypoints();
        loopv(game::players) if(game::players[i] && game::players[i]->ai)
        { // what a bot believed about the last map's weapons, and how it felt, don't carry over
            aiinfo &a = *game::players[i]->ai;
            a.items.setsize(0);
            a.itemgoal = -1;
            a.mood = 0;
            a.moodmillis = 0;
        }
    }

    void setpersonality(gameent *d)
    { // each trait from a hash of the actor's colours, so it plays the same whichever client runs it, or at random when botcolourseed doesn't seed personality
        loopk(AI_P_MAX)
        {
            if(!(G(botcolourseed)&16))
            {
                d->ai->traits[k] = rnd(1001)/1000.f;
                continue;
            }
            uint h = uint(d->colours[0])*0x9E3779B1U ^ uint(d->colours[1])*0x85EBCA77U ^ uint(k + 1)*0xC2B2AE3DU;
            h ^= h >> 15;
            h *= 0x2C1B3C6DU;
            h ^= h >> 12;
            d->ai->traits[k] = (h&0xFFFF)/65535.f;
        }
    }

    static int reactdelay(gameent *d);

    static float trait(gameent *d, int k, float lo, float hi) { return lo + (hi - lo)*d->ai->traits[clamp(k, 0, AI_P_MAX-1)]; }
    static float agility(gameent *d) { return max(trait(d, AI_P_AGILITY, A(d->actortype, aiagilitymin), A(d->actortype, aiagilitymax)), 0.01f); }
    float objectivefocus(gameent *d) { return d->ai ? max(trait(d, AI_P_OBJECTIVE, A(d->actortype, aiobjectivemin), A(d->actortype, aiobjectivemax)), 0.01f) : 1.f; }
    static float teamwork(gameent *d) { return trait(d, AI_P_TEAMWORK, A(d->actortype, aiteamworkmin), A(d->actortype, aiteamworkmax)); }
    static float scavenge(gameent *d) { return max(trait(d, AI_P_SCAVENGE, A(d->actortype, aiscavengemin), A(d->actortype, aiscavengemax)), 0.01f); }
    static float patience(gameent *d) { return trait(d, AI_P_PATIENCE, A(d->actortype, aipatiencemin), A(d->actortype, aipatiencemax)); }
    static float mood(gameent *d)
    { // how the actor's recent kills and deaths sway it, from -1 on a bad run to 1 on a good one, fading back to calm
        if(!d->ai->moodmillis) return 0;
        return d->ai->mood*expf(-(lastmillis - d->ai->moodmillis)/float(max(A(d->actortype, aimoodtime), 1)));
    }

    static void moodshift(gameent *d, float amt)
    {
        d->ai->mood = clamp(mood(d) + amt*A(d->actortype, aimoodstep), -1.f, 1.f);
        d->ai->moodmillis = max(lastmillis, 1);
    }

    static float composure(gameent *d)
    { // steadier on a good run, and on a bad run shaken the more it lacked composure
        float lo = A(d->actortype, aicomposuremin), hi = A(d->actortype, aicomposuremax), c = trait(d, AI_P_COMPOSURE, lo, hi), m = mood(d)*A(d->actortype, aimoodsway);
        return clamp(c + (m > 0 ? m : m*(1 - c)), min(lo, hi), max(lo, hi));
    }

    static float aggression(gameent *d)
    { // bolder on a good run, and on a bad run reckless without composure or cautious with it
        float lo = A(d->actortype, aiaggressionmin), hi = A(d->actortype, aiaggressionmax), m = mood(d)*A(d->actortype, aimoodsway),
              a = trait(d, AI_P_AGGRESSION, lo, hi) + (m > 0 ? m : -m*(1 - 2*trait(d, AI_P_COMPOSURE, A(d->actortype, aicomposuremin), A(d->actortype, aicomposuremax))));
        return clamp(a, min(lo, hi), max(lo, hi));
    }

    static float stress(gameent *d)
    { // how much being hurt, and shot at in the last second, shakes an actor that lacks composure, from 1 = unshaken
        int hp = max(d->gethealth(game::gamemode, game::mutators), 1);
        float hurt = clamp(1 - d->health/float(hp), 0.f, 1.f) + (d->lastpain && lastmillis - d->lastpain <= aistresspaintime ? aistresspain : 0.f);
        return 1 + (1 - composure(d))*hurt;
    }

    void setviews(gameent *d)
    { // how wide and how far an actor sees, by skill, and never beyond the fog
        float skill = clamp(d->skill, 0, 100)/100.f, fog = max(float(getfog()), aisightfloor);
        if(d->skill > 100) skill = 1;
        d->ai->views[0] = A(d->actortype, aiviewmin) + (A(d->actortype, aiviewmax) - A(d->actortype, aiviewmin))*skill;
        d->ai->views[1] = d->ai->views[0]*3.f/4.f;
        d->ai->views[2] = d->skill > 100 ? fog : min(A(d->actortype, aisightmin) + (A(d->actortype, aisightmax) - A(d->actortype, aisightmin))*skill, fog);
    }

    static bool weapswing(int weap, bool alt) { return weap == W_MELEE || WF(false, weap, collide, alt)&COLLIDE_LENGTH; } // hits with a swing rather than a shot

    static bool weaptool(int weap, bool alt) { return isweap(weap) && W(weap, aiflags)&(alt ? AIW(SECONDARYTOOL) : AIW(PRIMARYTOOL)); } // a weapon as a tool: an action fired for a purpose, not to deal damage
    static bool weapfights(int weap, bool alt) { return isweap(weap) && !weaptool(weap, alt); } // an action a bot fights with
    static bool fightalt(int weap, bool alt) { return weaptool(weap, alt) && weapfights(weap, !alt) ? !alt : alt; } // the action whose range a bot fights at: the other one while this is a tool

    static int residuals(gameent *e) { return e->residuals(lastmillis); }
    static bool undoes(gameent *e, int weap, bool alt) { return e->undoes(lastmillis, weap, alt ? HIT_ALT : 0); } // this action would put out what's on them

    static float weapflight(int weap, bool alt, float scale, float *secs = NULL)
    { // how fast a shot flies, and for how long, charged by this much as firing works it out
        int cooked = W2(weap, cooktime, alt) ? W2(weap, cooked, alt) : 0;
        float speed = W2(weap, speed, alt), limit = W2(weap, speedlimit, alt), life = W2(weap, time, alt);
        if(cooked&W_C_LIFE) life *= scale;
        if(cooked&W_C_LIFEN) life *= 1 - scale;
        if(cooked&W_C_SPEED) speed = limit + max(speed - limit, 0.f)*scale;
        if(cooked&W_C_SPEEDN) speed = limit + max(speed - limit, 0.f)*(1 - scale);
        if(secs) *secs = life/1000.f;
        return speed;
    }

    static bool weapholds(int weap, bool alt) { return W2(weap, cooktime, alt) && W2(weap, cooked, alt) && !(W2(weap, cooked, alt)&W_C_LIFEN); } // charged until full before it fires, rather than let go at once as charging only shortens its life

    static float weaprelease(int weap, bool alt) { return weapholds(weap, alt) ? 1.f : 0.f; } // how charged a bot's shot is when it leaves

    float weapmindist(int weap, bool alt)
    { // the near end of the effective range: inside its own blast
        if(weapswing(weap, alt)) return 0.f;
        if(WX(false, weap, radial, alt, game::gamemode, game::mutators, 1.f) > 0) return WX(false, weap, radial, alt, game::gamemode, game::mutators, 1.f);
        return 1.f;
    }

    float weapmaxdist(int weap, bool alt)
    { // the far end of the effective range: as far as a swing reaches, or where a shot can't get to, spreads wider than a body or flies long enough to get out of the way of
        const actor &body = actors[A_PLAYER];
        float size = WF(false, weap, radius, alt), blast = WX(false, weap, radial, alt, game::gamemode, game::mutators, 1.f);
        if(weapswing(weap, alt)) return body.radius*2 + size;
        float reach = SIGHTMAX, secs = 0, speed = weapflight(weap, alt, weaprelease(weap, alt), &secs), spread = WSP(weap, alt, game::gamemode, game::mutators, 1.f);
        if(speed > 0)
        {
            secs = min(secs, G(aiweaprangedodge)/1000.f + (body.radius + size + blast)/max(A(A_PLAYER, speed)*G(movespeed), 1.f)); // reacting, then running clear of it
            reach = min(reach, speed*secs);
        }
        if(spread > 0) reach = min(reach, (sqrtf(body.radius*2*body.height/M_PI) + size + blast)*G(aiweaprangespread)*200/spread); // a body seen from the side as a disc, grown by the shot's size and blast
        return reach;
    }

    bool weaprange(gameent *d, int weap, bool alt, float dist, bool farend = true)
    { // within the weapon's effective range, or anywhere past its near end without the far end
        if(!isweap(weap) || (W2(weap, extinguish, alt) && isliquid(d->inmaterial&MATF_VOLUME))) return false;
        float mindist = weapmindist(weap, alt);
        if(dist < mindist*mindist) return false;
        if(!farend) return true;
        float maxdist = weapmaxdist(weap, alt);
        return dist <= maxdist*maxdist;
    }

    static bool pastfight(gameent *d, gameent *e)
    { // holding a weapon one of whose actions is a tool, with the enemy past the reach of the other
        int weap = d->weapselect;
        if(!isweap(weap) || weaptool(weap, false) == weaptool(weap, true)) return false;
        return !weaprange(d, weap, !weaptool(weap, true), d->o.squaredist(e->o));
    }

    bool isfriendly(gameent *d, gameent *e)
    {
        if(!d || !e) return false;
        if(d == e || d->lasthacker == e->clientnum) return true;
        if(d->lasthacker >= 0 && m_team(game::gamemode, game::mutators))
        {
            gameent *hacker = game::getclient(d->lasthacker);
            if(hacker && hacker->team == e->team) return true; // don't attack their hacker's team either
        }
        if(d->team < T_ENEMY && !m_team(game::gamemode, game::mutators)) return false;
        return d->team == e->team;
    }
    
    bool targetable(gameent *d, gameent *e, bool solid)
    {
        if(!d || !e || d == e || !e->isalive() || !(A(d->actortype, abilities)&A_A_ATTACK) || isfriendly(d, e)) return false;

        if(d->actortype == A_JANITOR)
        {
            if(!d->hasprize && d->lasthacker < 0) return false; // janitors without a prize don't attack
            if(!game::hasdamagemerge(d, e)) // janitors only attack if they're attacked first
            {
                if(!d->ai) return false;
                if(d->ai->enemy != e->clientnum)
                {
                    aistate &b = d->ai->getstate();
                    if(b.type != AI_S_PURSUE || b.targtype != AI_T_ACTOR || b.target != e->clientnum)
                        return false;
                }
            }
        }

        if(!solid || physics::issolid(e, d))
        {
            if(e->actortype >= A_ENVIRONMENT)
            {
                if(d->actortype >= A_ENEMY) return false; // don't let actors just attack each other
                if(!e->hasprize || e->lasthacker < 0) return false; // and don't have bots chase down janitors all the time, etc
            }
            if(!m_team(game::gamemode, game::mutators) || d->team != e->team) return true;
        }

        return false;
    }

    bool cansee(gameent *d, vec &x, vec &y, bool force, vec &targ)
    {
        if(force) return raycubelos(x, y, targ);
        return getsight(x, d->yaw, d->pitch, y, targ, d->ai->views[2], d->ai->views[0], d->ai->views[1]);
    }

    bool badhealth(gameent *d)
    {
        int hp = d->gethealth(game::gamemode, game::mutators);
        if(d->skill < 100 && d->health < hp) return d->health <= (111-d->skill)*max(hp*0.01f, 1.f);
        return false;
    }

    bool canshoot(gameent *d, gameent *e, bool alt = true, bool farend = true)
    {
        if(isweap(d->weapselect) && d->weapselect < W_ALL && weaprange(d, d->weapselect, alt, e->o.squaredist(d->o), farend))
        {
            int prot = m_protect(game::gamemode, game::mutators);
            if((d->actortype >= A_ENEMY || !d->protect(lastmillis, prot)) && targetable(d, e, true))
                return d->canshoot(d->weapselect, alt ? HIT_ALT : 0, m_weapon(d->actortype, game::gamemode, game::mutators), lastmillis, (1<<W_S_RELOAD));
        }
        return false;
    }

    static bool carried(gameent *d, int weap)
    { // a loadout weapon the bot spawned with or picked up, which may not be in its loadout when that was filled at random
        return isweap(weap) && weap >= W_OFFSET && weap < W_ITEM && d->hasweap(weap, m_weapon(d->actortype, game::gamemode, game::mutators));
    }

    static int airoll(gameent *d, int n)
    { // a bot's dice for its next shot, kept until it fires so it doesn't change its mind every frame
        if(d->ai->rollshot != d->lastshoot)
        {
            d->ai->rollshot = d->lastshoot;
            loopi(AI_R_MAX) d->ai->rolls[i] = rnd(100);
        }
        return d->ai->rolls[clamp(n, 0, AI_R_MAX-1)];
    }

    static bool holdthrow(gameent *d, gameent *e)
    { // a thrown trident lands as a pickup, so careful bots only throw it where they can get it back and while they have something else to fight with
        if(airoll(d, AI_R_CARELESS) >= d->skill) return false;

        int sweap = m_weapon(d->actortype, game::gamemode, game::mutators);
        bool other = false;
        loopi(W_ITEM)
        {
            int weap = i;
            if(weap == W_TRIDENT || weap == W_CLAW || !d->hasweap(weap, sweap, 3)) continue;
            other = true;
            break;
        }
        if(!other) return true;

        vec dir = vec(e->o).sub(d->o);
        if(dir.iszero()) return true;
        dir.normalize();
        float maxdist = weapmaxdist(W_TRIDENT, true), dist = raycube(d->o, dir, maxdist, RAY_CLIPMAT|RAY_POLY);
        if(dist >= maxdist) return true; // it would fly on out of reach if it missed
        return closestwaypoint(vec(dir).mul(dist).add(d->o), CLOSEDIST, true) < 0; // or land where it can't be got back
    }

    bool altfire(gameent *d, gameent *e)
    {
        int weap = d->weapselect;
        if(!e || !isweap(weap)) return false;
        if(d->firelocked() >= 0) return d->firelocked() != 0;
        if(d->weapstate[weap] == W_S_POWER) loopk(2)
        { // keep charging in the mode it started, even once the enemy is past that mode's range
            int act = k ? AC_SECONDARY : AC_PRIMARY, other = k ? AC_PRIMARY : AC_SECONDARY;
            if(d->action[act] && (!d->action[other] || d->actiontime[act] > d->actiontime[other])) return k != 0;
        }
        if(W2(weap, cooked, true)&W_C_ZOOM) return false;
        if(weaptool(weap, false) != weaptool(weap, true))
        { // a tool action is a plain attack only at the weapon's chance and never on someone it would help, otherwise the other action, even out of its reach, so the bot closes in
            bool toolalt = weaptool(weap, true);
            float chance = clamp(W(weap, aialtchance), 0, 100);
            if(!toolalt) chance = 100 - chance;
            bool use = canshoot(d, e, toolalt) && !undoes(e, weap, toolalt) && airoll(d, AI_R_ALT) < chance;
            return use ? toolalt : !toolalt;
        }
        if(!canshoot(d, e, true)) return false;

        bool alt = true; // when only the secondary reaches
        if(canshoot(d, e, false))
        { // both reach, so choose by the weapon's chance, which skilled bots move towards the mode made for the closer range
            float chance = clamp(W(weap, aialtchance), 0, 100), primary = weapmaxdist(weap, false), secondary = weapmaxdist(weap, true);
            if(chance > 0 && chance < 100 && primary != secondary)
                chance += ((secondary < primary ? 100 : 0) - chance)*clamp(d->skill, 0, 100)/200.f;
            if(primary != secondary) // and leaning towards the mode for the range the bot likes
                chance += ((secondary > primary ? 100 : 0) - chance)*(d->ai->traits[AI_P_RANGE] - 0.5f)*0.5f;
            alt = airoll(d, AI_R_ALT) < chance;
        }
        if(alt && weap == W_TRIDENT && holdthrow(d, e)) return false;
        return alt;
    }

    static float skillcurve(gameent *d)
    { // skill as a share of how much an actor slows down and errs, rising a little faster at the low end
        float skill = clamp(d->skill, 0, 100)/100.f;
        return skill*(1.25f - 0.25f*skill);
    }

    static float skillrange(gameent *d, float slow, float fast) { return slow + (fast - slow)*skillcurve(d); }

    static float revenge(gameent *d, gameent *e) { return e && d->dominator.find(e) >= 0 ? A(d->actortype, airevenge) : 0.f; } // how desperate it is to get back at this enemy for dominating it

    static float hothead(gameent *d) { return 1 - composure(d)*skillcurve(d); } // how it goes about that, from 0 = biding its time to 1 = losing its head

    static float boldness(gameent *d, gameent *e) { return min(aggression(d) + revenge(d, e)*hothead(d), 1.f); } // aggression towards this enemy

    static bool shotcarries(gameent *d, int weap, bool alt, float dist)
    { // whether a shot gets this far at all, though past the weapon's effective range
        if(!isweap(weap) || weapswing(weap, alt)) return false;
        float secs = 0, speed = weapflight(weap, alt, weaprelease(weap, alt), &secs);
        return speed <= 0 || speed*secs >= dist;
    }

    bool hastarget(gameent *d, aistate &b, gameent *e, bool alt, bool insight, float yaw, float pitch, bool farend = true)
    { // fires once the aim, or the spread of its shot, is on where the actor believes the target's body to be, allowing more the less skilled, and starting early and letting go late with a quick weapon
        int weap = d->weapselect;
        if(!weaprange(d, weap, alt, e->o.squaredist(d->o), farend)) return false;
        if(weapswing(weap, alt)) return insight;

        bool quick = W2(weap, delayattack, alt) < A(d->actortype, aidisciplinedelay);
        if(insight)
        {
            float offy = yaw - d->yaw, dist = max(d->o.dist(e->center()), 1.f), widths = skillrange(d, A(d->actortype, aidisciplinewide), A(d->actortype, aidisciplinenarrow))*(quick ? A(d->actortype, aidisciplinequick) : 1.f)*(1 + revenge(d, e)*hothead(d)),
                  spread = atanf(WSP(weap, alt, game::gamemode, game::mutators, 1.f)/200.f)/RAD;
            offy -= 360*floorf((offy + 180)/360);
            if(fabs(offy) <= atan2f(e->radius*widths, dist)/RAD + spread && fabs(pitch - d->pitch) <= atan2f(e->height*0.5f*widths, dist)/RAD + spread)
            {
                d->ai->onmillis = lastmillis;
                d->ai->onenemy = e->clientnum;
                return true;
            }
        }
        return quick && d->ai->onmillis && d->ai->onenemy == e->clientnum && lastmillis - d->ai->onmillis <= int(skillrange(d, A(d->actortype, aireleaseslow), A(d->actortype, aireleasefast))*(1 + revenge(d, e)*hothead(d)));
    }

    static bool canhurt(gameent *d, gameent *owner, int weap, int flags);
    static float yawdiff(float a, float b);

    static bool spareteam(gameent *d, bool alt, float reach, float &yaw, float pitch)
    { // turn the aim to the nearest way clear of every teammate the weapon would hit before it gets this far, if any are in it
        if(!m_team(game::gamemode, game::mutators)) return false;
        struct mate { vec o; float yaw, wide; };
        static vector<mate> mates; mates.setsize(0);
        int weap = d->weapselect, numdyns = game::numdynents();
        float secs = 0, speed = weapflight(weap, alt, weaprelease(weap, alt), &secs), size = G(guardradius) + WF(false, weap, radius, alt),
              spread = atanf(WSP(weap, alt, game::gamemode, game::mutators, 1.f)/200.f)/RAD + G(aifirelockspare);
        if(speed > 0) reach = min(reach, speed*secs); // it hurts them well past where it would likely hit an enemy
        loopi(numdyns)
        {
            gameent *f = (gameent *)game::iterdynents(i);
            if(!f || f == d || !f->isalive() || f->team != d->team || !canhurt(f, d, weap, alt ? HIT_ALT : 0)) continue;
            vec center = f->center();
            if(d->o.dist(center) >= reach) continue;
            float dist = max(d->o.dist2(center), 1.f), fyaw, fpitch;
            game::getyawpitch(d->o, center, fyaw, fpitch);
            if(fabs(pitch - fpitch) >= atan2f(f->height*0.5f + size, dist)/RAD + spread) continue;
            mate &m = mates.add();
            m.o = center;
            m.yaw = fyaw;
            m.wide = asinf(min((f->radius*SQRT2 + size)/dist, 1.f))/RAD + spread; // to the corners of their box
        }
        #define SPARED(way, skip) \
            bool clear = true; \
            loopvj(mates) if(j != (skip) && fabs(yawdiff(way, mates[j].yaw)) < mates[j].wide) { clear = false; break; }
        loopk(2)
        { // only checks for walls between them once someone is in the way
            SPARED(yaw, -1);
            if(clear) return false;
            vec hit;
            if(!k) loopvrev(mates) if(!raycubelos(d->o, mates[i].o, hit)) mates.remove(i);
        }
        float best = 1e16f, found = yaw;
        loopv(mates) loopk(2)
        { // the nearest clear way is beside one of them
            float way = mates[i].yaw + (k ? mates[i].wide : -mates[i].wide), off = fabs(yawdiff(way, yaw));
            if(off >= best) continue;
            SPARED(way, i);
            if(!clear) continue;
            best = off;
            found = way;
        }
        #undef SPARED
        yaw = found; // left as it is when they are all around
        return true;
    }

    static bool firelockready(gameent *d, gameent *e, bool alt, bool insight)
    { // whether to begin firing a mode that goes on until it's empty: with the enemy in sight, well within reach and no teammate in the way, though the less skilled often don't wait for that
        int weap = d->weapselect;
        if(!isweap(weap) || W2(weap, fullauto, alt) < 2 || d->firelocked() >= 0 || !d->canfirelock(weap, alt)) return true;
        if(airoll(d, AI_R_CARELESS) >= d->skill) return true;
        float dist = d->o.dist(e->o), yaw, pitch;
        if(!insight || (!d->ai->dontmove && dist > weapmaxdist(weap, alt)*G(aifirelockrange))) return false; // one that holds its ground can't get any closer
        game::getyawpitch(d->o, e->center(), yaw, pitch);
        return !spareteam(d, alt, dist, yaw, pitch);
    }

    static float humanerror(gameent *d) { return d->skill > 100 ? 0.f : skillrange(d, 1, A(d->actortype, aierrorfloor)); } // how much of skill 0's lead bias an actor has

    static float leadbias(gameent *d)
    { // how much more or less than it should this actor leads, a habit of its personality
        return max(1 + trait(d, AI_P_LEAD, A(d->actortype, aileadbiasmin), A(d->actortype, aileadbiasmax))*humanerror(d), 0.f);
    }

    static vec holdpos(gameent *d)
    { // where an enemy out of sight should be by now, following the movement last seen for a while and then stopping there
        int follow = int(skillrange(d, A(d->actortype, aifollowslow), A(d->actortype, aifollowfast)));
        return vec(d->ai->seenvel).mul(min(lastmillis - d->ai->seenmillis, follow)/1000.f).add(d->ai->seenpos);
    }

    static bool seenat(gameent *d, int millis, vec &pos, vec &vel)
    { // where the enemy was this long ago and how it was moving, between the samples either side, or by the oldest there is, carried on to now by how the actor judges they move
        if(!d->ai->seencount) return false;
        const aiseen *newer = NULL, *n = NULL;
        loopi(d->ai->seencount)
        {
            newer = n;
            n = &d->ai->seen[(d->ai->seennext + MAXSEEN - 1 - i)%MAXSEEN];
            if(lastmillis - n->millis >= millis) break;
        }
        int ago = lastmillis - n->millis;
        pos = n->pos;
        vel = n->vel;
        if(newer && ago > millis && newer->millis > n->millis)
        {
            float amt = (ago - millis)/float(newer->millis - n->millis);
            pos.lerp(newer->pos, amt);
            vel.lerp(newer->vel, amt);
            ago = millis;
        }
        pos.add(vec(d->ai->seenvel).mul(ago/1000.f));
        return true;
    }

    static int seelag(gameent *d) { return d->skill > 100 ? 0 : int(skillrange(d, A(d->actortype, aiseeslow), A(d->actortype, aiseefast))); } // how far behind an actor sees an enemy move

    static vec seenoffset(gameent *d, gameent *e)
    { // how far from the enemy the actor believes them to be: where it saw them a moment ago, carried on by how it judges they were moving
        vec pos, vel;
        if(d->skill > 100 || !seenat(d, seelag(d), pos, vel)) return vec(0, 0, 0);
        return pos.sub(e->o);
    }

    static void observe(gameent *d, gameent *e, bool fresh)
    { // judge how the enemy in sight is moving, seeing it late and catching up with changes the quicker the more skilled
        if(fresh)
        {
            d->ai->seencount = d->ai->seennext = 0;
            d->ai->coursemillis = lastmillis;
            d->ai->correctmillis = 0;
            d->ai->leaddir = d->ai->seenvel = vec(0, 0, 0);
        }
        else if(d->ai->seencount && lastmillis - d->ai->seenmillis > aiseengap)
        { // back in sight, so what it saw before they left it no longer says where they are
            d->ai->seencount = d->ai->seennext = 0;
            d->ai->coursemillis = lastmillis;
        }
        if(!d->ai->seencount || lastmillis - d->ai->seen[(d->ai->seennext + MAXSEEN - 1)%MAXSEEN].millis >= SEENSTEP)
        {
            aiseen &n = d->ai->seen[d->ai->seennext];
            n.millis = lastmillis;
            n.pos = e->o;
            n.vel = vec(e->vel).add(e->falling); // jumping and falling change course too
            d->ai->seennext = (d->ai->seennext + 1)%MAXSEEN;
            d->ai->seencount = min(d->ai->seencount + 1, MAXSEEN);
        }

        vec pos, vel(0, 0, 0);
        seenat(d, seelag(d), pos, vel);
        vec dir = vel;
        if(dir.magnitude() < aileadmove) dir = vec(0, 0, 0);
        else dir.normalize();
        if(!dir.iszero() && (d->ai->leaddir.iszero() || dir.dot(d->ai->leaddir) < cosf(A(d->actortype, aileadturn)*RAD)))
        { // measured from the course it was last judged on, so a gradual turn counts too
            d->ai->coursemillis = lastmillis;
            d->ai->leaddir = dir;
        }
        else if(dir.iszero()) d->ai->leaddir = dir;
        if(fresh) return;
        float window = max(skillrange(d, A(d->actortype, aileadslow), A(d->actortype, aileadfast)), 1.f);
        d->ai->seenvel.add(vel.sub(d->ai->seenvel).mul(min((lastmillis - d->ai->lastrun)/window, 1.f)));
    }

    static float missroll() { return (rndscale(1.f) + rndscale(1.f) + rndscale(1.f) - 1.5f)*2; } // near enough a normal distribution

    static void correct(gameent *d, gameent *e, float yaw, float pitch)
    { // every so often move the aim onto where the enemy is believed to be, landing off by a share of how far it had to go and of how fast they cross the view, so it homes in on one that stands still or keeps its course and loses one that turns
        if(d->skill > 100)
        {
            d->ai->aimmiss[0] = d->ai->aimmiss[1] = 0;
            return;
        }
        if(d->ai->correctmillis && lastmillis < d->ai->correctmillis) return;
        float every = skillrange(d, A(d->actortype, aicorrectslow), A(d->actortype, aicorrectfast));
        d->ai->correctmillis = max(lastmillis + int(every*(0.75f + rndscale(0.5f))), 1);

        float offy = yaw - d->yaw, offp = pitch - d->pitch, shaken = stress(d)*(1 + revenge(d, e)*(hothead(d) - 0.5f)), miss = skillrange(d, A(d->actortype, aimissslow), A(d->actortype, aimissfast))*shaken,
              along = (missroll() - 0.25f)*miss, across = missroll()*0.4f*miss; // more often short than long, and less to the side
        offy -= 360*floorf((offy + 180)/360);
        vec dir = vec(e->o).sub(d->o);
        float dist = max(dir.magnitude(), 1.f);
        dir.div(dist);
        float sweep = min(vec(d->ai->seenvel).sub(vec(dir).mul(d->ai->seenvel.dot(dir))).magnitude()/dist/RAD, aisweepmax),
              lost = sweep*skillrange(d, A(d->actortype, aisweepslow), A(d->actortype, aisweepfast))*shaken*(1 - aisweepsettle*clamp((lastmillis - d->ai->coursemillis)/float(aisweeptime), 0.f, 1.f));
        d->ai->aimmiss[0] = offy*along - offp*across + missroll()*lost;
        d->ai->aimmiss[1] = offp*along + offy*across + missroll()*0.5f*lost;
    }

    vec &getaimpos(gameent *d, gameent *e, bool alt, bool insight)
    { // ahead of where the bot believes the target is going and above it for shots that fall, with a slight tremor, or where it should be when out of sight
        int weap = d->weapselect;
        vec base = insight ? e->o : holdpos(d);
        float speed = weapflight(weap, alt, weaprelease(weap, alt)), head = clamp(clamp(d->skill, 0, 100)/100.f + trait(d, AI_P_HEAD, A(d->actortype, aiheadmin), A(d->actortype, aiheadmax)), 0.f, 1.f);
        if(insight && e->physstate >= PHYS_SLOPE && WX(false, weap, radial, alt, game::gamemode, game::mutators, 1.f) > e->height) base = e->feetpos(); // a blast wider than the target is aimed at its feet
        else base.add(vec(e->center()).sub(e->o).mul(e->floored() ? 1 : 1 - head)); // from the middle of the body at low skill up to the head at high skill, which isn't above it on the floor
        if(insight) base.add(seenoffset(d, e));
        d->ai->aimpos = base;
        if(!(A(d->actortype, abilities)&(1<<A_A_KAMIKAZE)) && d->skill < 100)
        { // three slow waves on each axis, out of step with every other bot, so the aim trembles smoothly instead of jumping
            static const float waves[3] = { 0.31f, 0.67f, 1.43f };
            float radius = e->radius*W2(weap, aiskew, alt)*A(d->actortype, aiwanderscale)*stress(d)*(100 - d->skill)/100.f, secs = lastmillis/1000.f*A(d->actortype, aiwanderrate);
            loopk(3)
            {
                float drift = 0;
                loopj(3) drift += sinf(secs*waves[j]*2*M_PI + (d->clientnum*7 + k*3 + j)*1.7f);
                d->ai->aimpos[k] += drift/3*radius;
            }
        }
        if(insight && speed > 0)
        { // ahead by as far as the target moves, as the bot judges it, while the shot flies to meet it, less what the shot carries of the bot's own movement
            vec vel = vec(d->ai->seenvel).mul(W2(weap, aileadscale, alt)*leadbias(d)).sub(vec(d->vel).add(d->falling).mul(W2(weap, relativity, alt))),
                off = vec(d->ai->aimpos).sub(d->o);
            float secs = 0;
            loopi(aileadsolve) secs = min(vec(vel).mul(secs).add(off).magnitude()/speed, aileadmax);
            d->ai->aimpos.add(vel.mul(secs));
        }

        float weight = WF(false, weap, weight, alt);
        if(speed > 0 && weight > 0)
        {
            float travel = d->o.dist(d->ai->aimpos), secs = travel/speed, fall = PHYS(gravity)*(weight/100.f)*0.5f*secs*secs;
            d->ai->aimpos.z += min(fall, travel);
        }

        return d->ai->aimpos;
    }

    int weappref(gameent *d)
    {
        if(d->loadweap.length()) return d->loadweap[0];
        return m_weapon(d->actortype, game::gamemode, game::mutators);
    }

    bool hasweap(gameent *d, int weap)
    {
        if(!isweap(weap) || !d->hasweap(weap, m_weapon(d->actortype, game::gamemode, game::mutators), 2)) return false;
        return true;
    }

    bool wantsweap(gameent *d, int weap, bool noitems = true)
    {
        if(!isweap(weap) || !m_maxcarry(d->actortype, game::gamemode, game::mutators)) return false;
        if(itemweap(weap)) { if(noitems) return false; }
        else
        {
            int weapnum = min(m_maxcarry(d->actortype, game::gamemode, game::mutators), d->loadweap.length()),
                weaphas = d->loadweap.find(weap);
            if(!carried(d, weap) && (weaphas < 0 || weaphas >= m_maxcarry(d->actortype, game::gamemode, game::mutators)))
            {
                bool force = false;
                if(m_classic(game::gamemode, game::mutators))
                { // we can pick up non-preferential weapons when we're empty
                    loopi(weapnum) if(d->getammo(d->loadweap[i], 0, true) < 0)
                    {
                        force = true;
                        break;
                    }
                }
                if(!force) return false;
            }
        }
        return d->canuseweap(game::gamemode, game::mutators, weap, m_weapon(d->actortype, game::gamemode, game::mutators), lastmillis);
    }

    void create(gameent *d)
    {
        if(!d->ai && !(d->ai = new aiinfo()))
        {
            fatal("Could not create ai");
            return;
        }
        d->respawned = -1;
    }

    void destroy(gameent *d)
    {
        if(d->ai) DELETEP(d->ai);
    }

    void checkinfo(gameent *d)
    {
        gameent *o = game::getclient(d->ownernum);
        if(o)
        {
            copystring(d->hostip, o->hostip);
            d->version.grab(o->version);
        }
    }

    void init(gameent *d, int at, int et, int on, int sk, int bn, char *name, int tm, int c1, int c2, int md, const char *vn, const char *mx, vector<int> &lweaps)
    {
        getwaypoints();

        gameent *o = game::newclient(on);
        if(!o) return;
        bool resetthisguy = false;
        string m;
        copystring(m, game::colourname(o));
        if(!d->name[0])
        {
            if(at == A_BOT && showaiinfo && client::showpresence >= (client::waiting(false) ? 2 : 1))
            {
                if(showaiinfo > 1) conoutf(colourgreen, "%s assigned to %s at skill %d", game::colourname(d, name), m, sk);
                else conoutf(colourgreen, "%s was added to the game", game::colourname(d, name));
            }
            game::specreset(d);
            resetthisguy = true;
        }
        else
        {
            if(d->ownernum != on)
            {
                if(at == A_BOT && showaiinfo && client::showpresence >= (client::waiting(false) ? 2 : 1))
                    conoutf(colourgreen, "%s reassigned to %s", game::colourname(d, name), m);
                resetthisguy = true;
            }
            if(at == A_BOT && d->skill != sk && showaiinfo > 1 && client::showpresence >= (client::waiting(false) ? 2 : 1))
                conoutf(colourgreen, "%s changed skill to %d", game::colourname(d, name), sk);
        }

        if((d->actortype = at) >= A_ENEMY) d->type = ENT_AI;
        else
        {
            d->loadweap.shrink(0);
            loopv(lweaps) d->loadweap.add(lweaps[i]);
        }
        d->setname(name);
        d->spawnpoint = et;
        d->ownernum = on;
        d->ping = o->ping; // a bot shows its host's ping
        d->skill = sk;
        d->team = tm;
        d->colours[0] = c1;
        d->colours[1] = c2;
        d->model = md;
        d->setvanity(vn);
        d->setmixer(mx);

        if(resetthisguy) projs::removeplayer(d);
        if(d->ownernum >= 0 && game::player1->clientnum == d->ownernum)
        {
            create(d);
            if(d->ai)
            {
                setviews(d);
                setpersonality(d);
            }
        }
        else if(d->ai) destroy(d);
        checkinfo(d);
    }

    void update()
    {
        if(!gs_playing(game::gamestate)) playstart = 0; // when play began, as the match starts a while after the map loads
        else if(!playstart) playstart = max(lastmillis, 1);
        if(!gs_playing(game::gamestate))
        {
            loopv(game::players) if(game::players[i] && game::players[i]->ai) game::players[i]->completehalt();
        }
        else // fixed rate logic done out-of-sequence at 1 frame per second for each ai
        {
            if(totalmillis-avoidmillis >= aiavoiddelay)
            {
                avoid();
                avoidmillis = totalmillis;
            }
            if(totalmillis-itermillis >= 1000)
            {
                iteration = itercount = 0;
                loopv(game::players) if(game::players[i] && game::players[i]->ai) itercount++;
                itermillis = totalmillis;
            }
            if(itercount > 0)
            {
                int x = 999/itercount, y = totalmillis-itermillis, c = 0;
                loopv(game::players) if(game::players[i] && game::players[i]->ai)
                {
                    gameent *d = game::players[i];
                    bool iterate = c == iteration && y >= c*x;
                    if(iterate)
                    {
                        iteration++;
                        switch(d->state)
                        {
                            case CS_DEAD:
                            {
                                if(d->respawned >= 0 || (d->lastdeath && lastmillis-d->lastdeath <= DEATHMILLIS*2)) break;
                                client::addmsg(N_TRYSPAWN, "ri", d->clientnum);
                                d->respawned = lastmillis;
                                break;
                            }
                            case CS_SPECTATOR:
                            {
                                if(d->respawned >= 0) break;
                                client::addmsg(N_SPECTATOR, "ri2", d->clientnum, 0);
                                d->respawned = lastmillis;
                                break;
                            }
                            default: break;
                        }
                    }
                    think(d, iterate);
                    c++;
                }
            }
        }
    }

    int checkothers(vector<int> &targets, gameent *d, int state, int targtype, int target, bool teams, int *members)
    { // checks the states of other ai for a match
        targets.setsize(0);
        gameent *e = NULL;
        int numdyns = game::numdynents();
        loopi(numdyns) if((e = (gameent *)game::iterdynents(i)))
        {
            if(targets.find(e->clientnum) >= 0) continue;
            if(teams && !isfriendly(d, e)) continue;
            if(members) (*members)++;
            if(e == d || !e->ai || e->state != CS_ALIVE || e->actortype != d->actortype) continue;
            aistate &b = e->ai->getstate();
            if(state >= 0 && b.type != state) continue;
            if(target >= 0 && b.target != target) continue;
            if(targtype >=0 && b.targtype != targtype) continue;
            targets.add(e->clientnum);
        }
        return targets.length();
    }

    bool makeroute(gameent *d, aistate &b, int node, bool changed, int retries, float dist)
    {
        if(changed && !d->ai->route.empty() && d->ai->route[0] == node) return true;
        if(route(d, d->lastnode, node, d->ai->route, d->ai->obstacles, retries))
        {
            b.override = false;
            return true;
        }
        // retry fails: 0 = first attempt, 1 = try ignoring obstacles, 2 = try ignoring prevnodes too
        if(retries <= 1) return makeroute(d, b, node, false, retries+1, dist);
        return false;
    }

    bool makeroute(gameent *d, aistate &b, const vec &pos, bool changed, int retries, float dist)
    {
        int node = closestwaypoint(pos, dist, true);
        return makeroute(d, b, node, changed, retries, dist);
    }

    bool randomnode(gameent *d, aistate &b, const vec &pos, float guard, float wander)
    {
        static vector<int> candidates;
        candidates.setsize(0);
        findwaypointswithin(pos, guard, wander, candidates);
        while(!candidates.empty())
        {
            int w = rnd(candidates.length()), n = candidates.removeunordered(w);
            if(n != d->lastnode && !d->ai->hasprevnode(n) && !d->ai->obstacles.find(n, d) && makeroute(d, b, n)) return true;
        }
        return false;
    }

    int closenode(gameent *d, int retries = 0)
    {
        vec pos = getbottom(d);
        int node1 = -1, node2 = -1, node3 = -1;
        float mindist1 = retries >= 0 ? CLOSEDIST*CLOSEDIST : MINWPDIST*MINWPDIST, mindist2 = retries > 0 ? RETRYDIST*RETRYDIST : mindist1, mindist3 = retries > 0 ? FARDIST*FARDIST : mindist2;
        loopv(d->ai->route) if(iswaypoint(d->ai->route[i]))
        {
            vec epos = waypoints[d->ai->route[i]].o;
            float dist = epos.squaredist(pos);
            if(dist > mindist3) continue;
            if(dist < mindist1) { node1 = i; mindist1 = dist; }
            else if(retries >= 0)
            {
                int entid = d->ai->obstacles.remap(d, d->ai->route[i], epos);
                if(entid >= 0)
                {
                    if(entid != i) dist = epos.squaredist(pos);
                    if(dist < mindist2) { node2 = i; mindist2 = dist; }
                }
                else if(dist < mindist3) { node3 = i; mindist3 = dist; }
            }
        }
        int n = node1 >= 0 ? node1 : (node2 >= 0 ? node2 : node3);
        return n >= 0 || retries ? n : closenode(d, retries + 1);
    }

    vec getbottom(gameent *d)
    {
        if(!d->ai) return d->feetpos();
        if(totalmillis == d->ai->lastbottom) return d->ai->bottom;

        d->ai->bottom = d->feetpos();
        d->ai->lastbottom = totalmillis;

        if(physics::movepitch(d, true))
        {
            int n = closenode(d, -1);
            if(d->ai->route.inrange(n)) d->ai->bottom.z = waypoints[d->ai->route[n]].o.z;
            else
            {
                physics::droptofloor(d->ai->bottom, 3, d->radius, d->height);
                n = closenode(d, -1);
                if(d->ai->route.inrange(n)) d->ai->bottom.z = waypoints[d->ai->route[n]].o.z;
            }
        }

        return d->ai->bottom;
    }

    bool randomnode(gameent *d, aistate &b, float guard, float wander)
    {
        return randomnode(d, b, getbottom(d), guard, wander);
    }

    static float targetscore(gameent *d, gameent *e, bool visible)
    { // the enemy's distance times how much less it's worth for each thing that makes it a better target, lowest first
        float weight = 1;
        if(visible) weight *= A(d->actortype, aitargetvisible);
        if(d->dominator.find(e) >= 0) weight *= A(d->actortype, aitargetrevenge);
        if(d->lastattacker == e->clientnum && lastmillis-d->lastpain <= A(d->actortype, aitargethurttime)) weight *= A(d->actortype, aitargethurt);
        if(physics::hasaffinity(e)) weight *= A(d->actortype, aitargetcarrier);
        if(e->health <= e->gethealth(game::gamemode, game::mutators)/2) weight *= A(d->actortype, aitargetweak);
        if(e->floored()) weight *= A(d->actortype, aitargetfloored);
        return d->o.dist(e->o)*weight;
    }

    bool enemy(gameent *d, aistate &b, const vec &pos, float guard, int pursue, bool force, bool retry = false)
    {
        if(d->ai->enemy >= 0 && lastmillis - d->ai->enemymillis >= (111 - d->skill) * aienemyswitch) return false;

        gameent *t = NULL, *e = NULL;
        float mindist = guard * guard, bestscore = 0;
        int numdyns = game::numdynents();
        loopi(numdyns) if((e = (gameent *)game::iterdynents(i)) && targetable(d, e))
        {
            bool visible = cansee(d, d->o, e->o, d->actortype >= A_ENEMY);
            if(!force && !visible && d->o.squaredist(e->o) > mindist) continue;
            float score = targetscore(d, e, visible);
            if(!t || score < bestscore)
            {
                t = e;
                bestscore = score;
            }
        }

        if(t && violence(d, b, t, pursue)) return true;
        if(retry && !force) return enemy(d, b, pos, guard, pursue, true, false);

        return false;
    }

    bool patrol(gameent *d, aistate &b, const vec &pos, float guard, float wander, int walk, bool retry)
    {
        if(A(d->actortype, abilities)&(1<<A_A_MOVE))
        {
            float dist = getbottom(d).squaredist(pos);
            if(walk == 2 || b.override || (walk && dist <= guard*guard) || !makeroute(d, b, pos))
            { // run away and back to keep ourselves busy
                if(!b.override && wander > 0 && randomnode(d, b, pos, guard, wander))
                {
                    b.override = true;
                    return true;
                }
                if(d->ai->route.empty())
                {
                    b.override = false;
                    if(!retry) return patrol(d, b, pos, guard, wander, walk, true);
                }
                if(wander <= 0)
                {
                    b.acttype = AI_A_IDLE;
                    return true;
                }
                b.override = false;
                return false;
            }
        }
        b.override = false;
        return true;
    }

    bool defense(gameent *d, aistate &b, const vec &pos, float guard, float wander, int walk, int actoverride)
    {
        bool canmove = A(d->actortype, abilities)&(1<<A_A_MOVE);
        if(!canmove || (!walk && getbottom(d).squaredist(pos) <= guard*guard))
        {
            if(actoverride >= 0) b.acttype = actoverride;
            else b.acttype = enemy(d, b, pos, wander >= 0 ? wander : guard*2, canmove && weapswing(d->weapselect, false) ? 1 : 0, false, !canmove) ? AI_A_PROTECT : AI_A_IDLE;

            return true;
        }

        return patrol(d, b, pos, guard, wander, walk);
    }

    static bool knowsitem(gameent *d, int ent)
    { // whether the actor believes a weapon is waiting there: seen there or heard announced, and not seen gone since
        gameentity &e = *(gameentity *)entities::ents[ent];
        vec pos = e.pos();
        pos.z += WAYPOINTRADIUS;
        if(cansee(d, d->o, pos))
        {
            bool up = e.spawned();
            int i = d->ai->items.find(ent);
            if(up && i < 0) d->ai->items.add(ent);
            else if(!up && i >= 0) d->ai->items.remove(i);
            return up;
        }
        if(playstart && lastmillis - playstart <= aiitemstart && e.spawned())
        { // everything is up when a match begins, and players know where it spawns
            if(d->ai->items.find(ent) < 0) d->ai->items.add(ent);
            return true;
        }
        return d->ai->items.find(ent) >= 0;
    }

    static bool radarknows(gameent *d, gameent *e)
    { // whether a player in the actor's place would have the enemy on the radar, under the same rules
        if(m_hard(game::gamemode, game::mutators) || m_duke(game::gamemode, game::mutators) || e->state != CS_ALIVE || e->actortype >= A_ENVIRONMENT) return false;
        return G(radardistlimit) <= 0 || e->o.dist(d->o) <= G(radardistlimit);
    }

    static void know(gameent *d, gameent *e, const vec &pos)
    { // remember where an enemy was last seen, heard or felt
        aiknown *k = NULL;
        loopv(d->ai->known) if(d->ai->known[i].enemy == e->clientnum) k = &d->ai->known[i];
        if(!k)
        {
            k = &d->ai->known.add();
            k->enemy = e->clientnum;
        }
        k->pos = pos;
        k->millis = lastmillis;
    }

    static bool knows(gameent *d, gameent *e, vec &pos, int *age = NULL)
    { // where the actor knows an enemy to be: on the radar now, or where it last saw, heard or felt them, for a while, longer the more patient
        if(age) *age = 0;
        if(radarknows(d, e))
        {
            pos = e->feetpos();
            return true;
        }
        loopv(d->ai->known) if(d->ai->known[i].enemy == e->clientnum)
        {
            int since = lastmillis - d->ai->known[i].millis;
            if(since > A(d->actortype, aichasetime)*patience(d)*(d->ai->chasing && d->ai->chaseenemy == e->clientnum ? 1.5f : 1.f)*(1 + 2*revenge(d, e)*(1 - hothead(d)))) return false; // a bold chase searches longer, as does one biding its time for revenge
            pos = d->ai->known[i].pos;
            if(age) *age = since;
            return true;
        }
        return false;
    }

    bool violence(gameent *d, aistate &b, gameent *e, int pursue)
    {
        if(!targetable(d, e)) return false;

        if(d->ai->enemy != e->clientnum)
        {
            gameent *f = game::getclient(d->ai->enemy);
            if(f && targetable(d, f) && (targetscore(d, f, false) <= targetscore(d, e, false) || (d->ai->enemyseen && lastmillis - d->ai->enemyseen <= (d->skill * aienemymemoryskill) + aienemymemory))) return false;
        }

        if(pursue && d->actortype < A_ENVIRONMENT)
        {
            vec pos;
            bool known = knows(d, e, pos);
            if((b.targtype != AI_T_AFFINITY || (pursue && !(pursue%2))) && known && (radarknows(d, e) ? makeroute(d, b, e->lastnode) : makeroute(d, b, pos)))
                d->ai->switchstate(b, AI_S_PURSUE, AI_T_ACTOR, e->clientnum, b.targtype != AI_T_AFFINITY ? AI_A_NORMAL : AI_A_HASTE);
            else if(pursue >= 3) return false; // can't pursue
        }

        if(d->ai->enemy != e->clientnum)
        {
            d->ai->enemymillis = lastmillis;
            d->ai->enemyseen = 0; // set when actually seen
            d->ai->enemy = e->clientnum;
        }

        return true;
    }


    struct targcache
    {
        gameent *d;
        bool revenge;
        float score;

        targcache() : d(NULL), revenge(false), score(0) {}
        ~targcache() {}

        static bool tcsort(targcache &a,  targcache &b)
        {
            return a.score < b.score;
        }
    };

    bool target(gameent *d, aistate &b, int pursue = 0, bool force = false)
    {
        static vector<targcache> targets;
        targets.setsize(0);

        gameent *e = NULL;
        int numdyns = game::numdynents();
        loopi(numdyns) if((e = (gameent *)game::iterdynents(i)) && targetable(d, e))
        {
            bool visible = cansee(d, d->o, e->o, d->actortype >= A_ENEMY);
            vec pos;
            if(visible) know(d, e, e->feetpos());
            else if(!knows(d, e, pos)) continue; // only enemies a player in its place would know of
            targcache &c = targets.add();
            c.d = e;
            c.revenge = d->dominator.find(e) >= 0;
            c.score = targetscore(d, e, force || visible);
        }

        if(targets.empty()) return false;

        targets.sort(targcache::tcsort);
        int enemy = d->ai->enemy, enemyseen = d->ai->enemyseen, enemymillis = d->ai->enemymillis;
        d->ai->enemy = -1;
        d->ai->enemymillis = d->ai->enemyseen = 0;
        loopv(targets) if(violence(d, b, targets[i].d, pursue || targets[i].revenge ? 1 : 0))
        {
            if(d->ai->enemy == enemy)
            {   // same enemy, keep when we last saw them
                d->ai->enemyseen = enemyseen;
                d->ai->enemymillis = enemymillis;
            }
            return true;
        }

        return false;
    }

    void assist(gameent *d, aistate &b, vector<interest> &interests, bool all = false, bool force = false)
    {
        gameent *e = NULL;
        int numdyns = game::numdynents();
        loopi(numdyns) if((e = (gameent *)game::iterdynents(i)) && e != d && (all || e->actortype == A_PLAYER) && (b.overridetype == AI_O_HACKED || d->team == e->team))
        {
            interest &n = interests.add();
            n.state = AI_S_DEFEND;
            n.node = e->lastnode;
            n.target = e->clientnum;
            n.targtype = AI_T_ACTOR;
            n.setscore(e->o.dist(d->o), G(aigoalassist)/(0.5f + teamwork(d))); // the team-minded escort more
            if(force) n.priority = 1;
            n.tolerance = 0.25f;
            n.team = true;
            n.acttype = AI_A_PROTECT;
        }
    }

    static bool armed(gameent *d)
    { // carries a loadout weapon with ammo or one it can reload
        int sweap = m_weapon(d->actortype, game::gamemode, game::mutators);
        for(int weap = W_OFFSET; weap < W_ITEM; weap++) if(carried(d, weap) && d->hasweap(weap, sweap, 3)) return true;
        return false;
    }

    static bool restocking(gameent *d)
    { // carries nothing, or a loadout weapon it carries has run dry
        int sweap = m_weapon(d->actortype, game::gamemode, game::mutators);
        if(!d->carry(sweap)) return true;
        for(int weap = W_OFFSET; weap < W_ITEM; weap++) if(carried(d, weap) && !d->hasweap(weap, sweap, 3)) return true;
        return false;
    }

    static bool ownthrown(gameent *d, projent &proj, int weap)
    { // a trident a bot threw lands as its own drop, while it still holds the trident with nothing to throw
        return proj.owner == d && weap == W_TRIDENT && d->hasweap(weap, m_weapon(d->actortype, game::gamemode, game::mutators)) && d->getammo(weap, 0, true) <= 0;
    }

    static void itemscore(gameent *d, interest &n, int weap, float dist, bool force, bool isarmed)
    {
        if(wantsweap(d, weap))
        {
            n.setscore(dist, (isarmed ? G(aigoalrestock) : G(aigoalweapon))/scavenge(d)); // scavengers go further for weapons
            if(force && !d->carry(m_weapon(d->actortype, game::gamemode, game::mutators))) n.priority = 1; // nothing to fight with
        }
        else n.setscore(dist, G(aigoalitem)/scavenge(d));
    }

    void items(gameent *d, aistate &b, vector<interest> &interests, bool force = false)
    { // armed bots only go for the loadout weapons they have run dry of, unless they have nothing better to do
        vec pos = getbottom(d);
        int sweap = m_weapon(d->actortype, game::gamemode, game::mutators);
        bool isarmed = armed(d);
        loopusej(EU_ITEM)
        {
            gameentity &e = *(gameentity *)entities::ents[j];
            if(enttype[e.type].usetype != EU_ITEM || e.type != WEAPON || !entities::isallowed(e)) continue;
            int attr = m_attr(e.type, e.attrs[0]);
            if(isweap(attr) && wantsweap(d, attr, !force) && (force || !isarmed || !d->hasweap(attr, sweap, 3)) && knowsitem(d, j))
            { // go get a weapon upgrade
                interest &n = interests.add();
                n.state = AI_S_INTEREST;
                n.node = closestwaypoint(e.pos(), CLOSEDIST, true);
                n.target = j;
                n.targtype = AI_T_ENTITY;
                itemscore(d, n, attr, pos.dist(e.pos()), force, isarmed);
                n.tolerance = 0;
            }
        }

        loopvj(projs::typeprojs[PROJ_ENTITY]) if(projs::typeprojs[PROJ_ENTITY][j]->projtype == PROJ_ENTITY && projs::typeprojs[PROJ_ENTITY][j]->ready())
        {
            projent &proj = *projs::typeprojs[PROJ_ENTITY][j];
            if(!entities::ents.inrange(proj.id)) continue;
            gameentity &e = *(gameentity *)entities::ents[proj.id];
            if(enttype[e.type].usetype != EU_ITEM || e.type != WEAPON || !entities::isallowed(e)) continue;
            int attr = m_attr(e.type, e.attrs[0]);
            bool thrown = ownthrown(d, proj, attr);
            if(isweap(attr) && wantsweap(d, attr, !force) && (proj.owner != d || thrown) && (force || !isarmed || !d->hasweap(attr, sweap, 3)))
            { // go get a weapon upgrade
                interest &n = interests.add();
                n.state = AI_S_INTEREST;
                n.node = closestwaypoint(proj.o, CLOSEDIST, true);
                n.target = proj.id;
                n.targtype = AI_T_DROP;
                itemscore(d, n, attr, pos.dist(proj.o), force, isarmed);
                if(thrown)
                { // their own trident is worth a little more than other weapons
                    n.score *= G(aigoaltrident);
                    n.weight *= G(aigoaltrident);
                }
                n.tolerance = 0;
            }
        }
    }

    void sethome(gameent *d)
    { // everyone keeps track of it, as any of them can end up running the janitor, and the server tells those who join later
        if(d->homepos.x >= 0) return;
        d->homepos = entities::ents.inrange(d->spawnpoint) ? ((gameentity *)entities::ents[d->spawnpoint])->pos() : d->o;
    }

    void janitor(gameent *d, aistate &b, vector<interest> &interests)
    {
        sethome(d);

        if(d->isfull)
        {
            int node = closestwaypoint(d->homepos, SIGHTMAX, true);
            if(!iswaypoint(node) || d->fullstuck())
            { // no way home, so it empties itself where it is
                game::suicide(d, HIT_JANITOR);
                return;
            }

            interest &n = interests.add();
            n.state = AI_S_INTEREST;
            n.node = n.target = node;
            n.targtype = AI_T_HOME; // go home
            n.setscore(d->o.dist(d->homepos), 1);
            n.tolerance = 0;

            return;
        }

        loopv(projs::junkprojs)
        {
            projent &proj = *projs::junkprojs[i];

            if(!proj.isjunk(m_messy(game::gamemode, game::mutators))) continue;

            int v = closestwaypoint(proj.o, janitorsuckdist, true);
            bool found = false;

            loopvj(interests)
            {
                interest &n = interests[j];
                if(n.state != AI_S_INTEREST || n.targtype != AI_T_JUNK || n.node != v) continue;
                n.score *= 0.9f; // don't scale too much to prioritise nearby junk
                n.weight *= 0.9f;
                found = true;
                break;
            }

            if(found) continue;

            interest &n = interests.add();
            n.state = AI_S_INTEREST;
            n.node = n.target = v;
            n.targtype = AI_T_JUNK;
            n.setscore(d->o.dist(proj.o), 1);
            n.tolerance = 0;
        }

        int numdyns = game::numdynents(1);
        loopi(numdyns)
        {   // reject junk with nearby janitors
            dynent *e = game::iterdynents(i);
            if(!e || !gameent::is(e)) continue;

            gameent *f = (gameent *)e;
            if(f == d || f->actortype != A_JANITOR || !f->isalive()) continue;

            loopvkrev(interests)
            {
                interest &n = interests[k];

                if(n.state != AI_S_INTEREST || n.targtype != AI_T_JUNK || !iswaypoint(interests[k].node)) continue;
                if(f->o.squaredist(waypoints[interests[k].node].o) > janitorreject*janitorreject) continue;

                interests.remove(k);
            }
        }
    }

    extern const char *stnames[AI_S_MAX], *sttypes[AI_T_MAX+1];

    static float routedist(gameent *d, int node, vector<int> &path)
    { // how far a bot goes to get to a waypoint, trying as makeroute does, or -1 if it can't
        loopk(3) if(route(d, d->lastnode, node, path, d->ai->obstacles, k))
        {
            float dist = 0;
            vec prev = getbottom(d);
            loopvrev(path)
            {
                dist += waypoints[path[i]].o.dist(prev);
                prev = waypoints[path[i]].o;
            }
            return dist;
        }
        return -1;
    }

    bool find(gameent *d, aistate &b, bool spare = false)
    { // with spare, just weapons a bot has no need of, for when it has nothing else to do, not even an enemy to hunt
        static vector<interest> interests; interests.setsize(0);
        int sweap = m_weapon(d->actortype, game::gamemode, game::mutators);
        bool canspare = d->actortype < A_ENEMY && A(d->actortype, abilities)&(1<<A_A_MOVE) && A(d->actortype, abilities)&A_A_ATTACK,
             canmove = A(d->actortype, abilities)&(1<<A_A_MOVE);
        if(spare)
        {
            if(!canspare) return false;
            items(d, b, interests, true);
        }
        else if(A(d->actortype, abilities)&(1<<A_A_MOVE))
        {
            if(d->actortype == A_JANITOR) janitor(d, b, interests);
            else
            {
                if(d->actortype < A_ENEMY && (A(d->actortype, abilities)&(1<<A_A_PRIMARY) || A(d->actortype, abilities)&(1<<A_A_SECONDARY)) && restocking(d))
                    items(d, b, interests, d->carry(sweap) == 0);
                if(m_team(game::gamemode, game::mutators) && !m_duke(game::gamemode, game::mutators))
                    assist(d, b, interests, false, false);
            }
        }
        else if(entities::ents.inrange(d->spawnpoint)) loopv(entities::ents[d->spawnpoint]->links)
        {
            int t = entities::ents[d->spawnpoint]->links[i];
            if(!entities::ents.inrange(t)) continue;
            interest &n = interests.add();
            n.state = AI_S_DEFEND;
            n.target = t;
            n.node = closestwaypoint(((gameentity *)entities::ents[t])->pos(), CLOSEDIST, true);
            n.targtype = AI_T_ENTITY;
            n.priority = 1;
            n.tolerance = 1;
        }

        if(!spare && m_play(game::gamemode) && A(d->actortype, abilities)&(1<<A_A_AFFINITY))
        {
            if(m_capture(game::gamemode)) capture::aifind(d, b, interests);
            else if(m_defend(game::gamemode)) defend::aifind(d, b, interests);
            else if(m_bomber(game::gamemode)) bomber::aifind(d, b, interests);
        }

        static vector<int> path;
        { // the best few goals are weighed again by how far their routes go, as a goal close by can be a long way around
            interests.sort(interest::compare);
            int best = -1, routed = 0, failed = 0;
            float bestscore = 0;
            loopv(interests)
            {
                interest &n = interests[i];
                if(best >= 0 && n.priority < interests[best].priority) break;
                if(d->actortype == A_BOT && m_team(game::gamemode, game::mutators))
                {
                    int members = 0;
                    static vector<int> targets; targets.setsize(0);
                    int others = checkothers(targets, d, n.state, n.targtype, n.target, n.team, &members);
                    if(n.state == AI_S_DEFEND && members == 1) continue;
                    if(others >= max(int(ceilf(members*n.tolerance)), 1)) continue; // a tolerance of none still lets one go
                }
                if(!canmove)
                {
                    best = i;
                    break;
                }
                float dist = routedist(d, n.node, path);
                if(dist < 0)
                {
                    if(++failed >= aigoalfails) break;
                    continue;
                }
                float score = dist*n.weight;
                if(best < 0 || score < bestscore)
                {
                    best = i;
                    bestscore = score;
                }
                if(++routed >= aigoalroutes) break;
            }
            if(best >= 0 && (!canmove || makeroute(d, b, interests[best].node)))
            {
                interest &n = interests[best];
                if(aidebug >= 6 && dbgfocus(d))
                {
                    int attr = (n.targtype == AI_T_ENTITY || n.targtype == AI_T_DROP) && entities::ents.inrange(n.target) && entities::ents[n.target]->type == WEAPON ? m_attr(WEAPON, entities::ents[n.target]->attrs[0]) : -1;
                    conoutf(colourwhite, "%s goal %s %s %d%s%s priority %d score %.1f route %.1f", game::colourname(d), stnames[n.state], sttypes[n.targtype+1], n.target, isweap(attr) ? " " : "", isweap(attr) ? W(attr, name) : "", n.priority, n.score, bestscore);
                }
                d->ai->switchstate(b, n.state, n.targtype, n.target, n.acttype);
                return true;
            }
        }

        return false;
    }

    void hacked(gameent *d, int cn)
    {
        if(!d || !d->ai) return; // shrug it off

        loopvj(d->ai->state) if(d->ai->state[j].owner >= 0) d->ai->state.remove(j--);

        gameent *e = game::getclient(cn);
        if(!e) return;

        d->ai->clear();
        d->ai->switchstate(d->ai->getstate(), AI_S_DEFEND, AI_T_ACTOR, e->clientnum, AI_A_PROTECT, e->clientnum, AI_O_HACKED);
    }

    void damaged(gameent *d, gameent *e, int weap, int flags, int damage)
    {
        if(!d || !e || d == e) return;
        if(d->ai && hitdealt(flags) && damage > 0) game::evade(d, e);
        if(!targetable(d, e)) return; // shrug it off

        if(d->ai && ((hitdealt(flags) && damage > 0 && d->ai->enemy < 0) || d->dominator.find(e) >= 0)) // see if this ai is interested in a grudge
        {
            aistate &b = d->ai->getstate();
            if(violence(d, b, e, d->actortype != A_BOT || weapswing(d->weapselect, false) ? 1 : 0) && d->ai->enemy == e->clientnum)
                d->ai->enemyseen = lastmillis; // they hurt us
        }

        static vector<int> targets; // check if one of our ai is defending them
        targets.setsize(0);
        if(checkothers(targets, d, AI_S_DEFEND, AI_T_ACTOR, d->clientnum, d->actortype < A_ENEMY))
        {
            gameent *t;
            loopv(targets) if((t = game::getclient(targets[i])) && t->ai && ((hitdealt(flags) && damage > 0) || t->ai->enemy < 0 || t->dominator.find(e) >= 0))
            {
                aistate &c = t->ai->getstate();
                violence(t, c, e, weapswing(d->weapselect, false) ? 1 : 0);
            }
        }
    }

    void spotted(gameent *d, gameent *e)
    { // the enemies near an actor that spotted someone go after them, those this client runs the AI for
        float radius = A(d->actortype, spotradius);
        if(radius <= 0 || !e->isalive()) return;
        loopv(game::players)
        {
            gameent *f = game::players[i];
            if(!f || f == d || !f->ai || !f->isalive() || f->actortype < A_ENEMY || f->actortype >= A_ENVIRONMENT) continue;
            if(f->o.dist(d->o) > radius) continue;
            aistate &b = f->ai->getstate();
            if(b.type == AI_S_PURSUE && b.targtype == AI_T_ACTOR && b.target == e->clientnum) continue; // already after them
            if(!violence(f, b, e)) continue;
            if(b.targtype == AI_T_AFFINITY || b.type == AI_S_DEFEND || b.type == AI_S_OVERRIDE) continue; // they know, but keep to what matters more
            if(A(f->actortype, abilities)&(1<<A_A_MOVE))
            { // a new task on top of what they were doing, so they go back to it once the chase is over
                aistate &c = f->ai->addstate(AI_S_PURSUE, AI_T_ACTOR, e->clientnum);
                if(!makeroute(f, c, e->feetpos())) f->ai->removestate(); // head for where they were seen
            }
        }
    }

    void setup(gameent *d, int ent = -1)
    {
        d->spawnpoint = ent;
        if(d->ai)
        {
            d->ai->clean();
            d->ai->reset(true);
            d->ai->lastrun = lastmillis;
            setviews(d);
            safefindorientation(d->o, d->yaw, d->pitch, d->ai->target);
        }
    }

    void respawned(gameent *d, bool local, int ent)
    {
        if(d->ai) setup(d, ent);
        if(d->actortype == A_JANITOR) sethome(d);
    }

    void killed(gameent *d, gameent *e)
    {
        if(d->ai)
        {
            d->ai->reset(true);
            moodshift(d, -1);
        }
        if(e && e != d && e->ai) moodshift(e, 1);
    }

    void leftplay(gameent *e)
    { // a player gone to spectate or out of the game drops out of every actor's mind, as they vanish for players too
        gameent *d = NULL;
        int numdyns = game::numdynents();
        loopi(numdyns) if((d = (gameent *)game::iterdynents(i)) && d != e && d->ai)
        {
            loopvjrev(d->ai->known) if(d->ai->known[j].enemy == e->clientnum) d->ai->known.remove(j);
            loopvjrev(d->ai->spots) if(d->ai->spots[j].x == e->clientnum) d->ai->spots.remove(j);
            loopvjrev(d->ai->state) if(d->ai->state[j].targtype == AI_T_ACTOR && d->ai->state[j].target == e->clientnum)
            {
                if(j == d->ai->state.length()-1) d->ai->clear(); // the route was for the state being run
                d->ai->state.remove(j);
            }
            if(d->ai->enemy == e->clientnum)
            {
                d->ai->enemy = -1;
                d->ai->enemyseen = d->ai->enemymillis = 0;
            }
            if(d->ai->seenenemy == e->clientnum)
            {
                d->ai->seenenemy = -1;
                d->ai->seenmillis = 0;
            }
            if(d->ai->reactto == e->clientnum) d->ai->reactto = -1;
            if(d->ai->trackenemy == e->clientnum) d->ai->trackenemy = -1;
            if(d->ai->chaseenemy == e->clientnum) d->ai->chaseenemy = -1;
            if(d->ai->fightenemy == e->clientnum) d->ai->fightenemy = -1;
        }
    }

    void itemspawned(int ent, int spawned)
    { // bots hear of announced weapons like players do; on each side the one with the best claim to it goes, after a moment, if no known enemy is nearer
        if(!m_play(game::gamemode) || !entities::ents.inrange(ent) || entities::ents[ent]->type != WEAPON || spawned <= 0 || !entities::isallowed(ent)) return;
        gameentity &e = *(gameentity *)entities::ents[ent];
        int attr = m_attr(e.type, e.attrs[0]);
        if(!isweap(attr) || !(G(itemannouncespawn)&(1<<attr))) return; // others they find out about by seeing them

        static vector<gameent *> best;
        best.setsize(0);
        loopv(game::players) if(game::players[i] && game::players[i]->ai && game::players[i]->actortype == A_BOT)
        {
            gameent *d = game::players[i];
            if(d->ai->items.find(ent) < 0) d->ai->items.add(ent);
            if(d->state != CS_ALIVE || !iswaypoint(d->lastnode)) continue;
            aistate &b = d->ai->getstate();
            int sweap = m_weapon(d->actortype, game::gamemode, game::mutators);
            if(b.type == AI_S_OVERRIDE || b.targtype == AI_T_AFFINITY || b.targtype == AI_T_COVER || b.targtype == AI_T_WATER || d->ai->itemgoal >= 0) continue; // orders, objectives, cover and water come first
            if(!(A(d->actortype, abilities)&((1<<A_A_PRIMARY)|(1<<A_A_SECONDARY))) || d->hasweap(attr, sweap, 3) || !wantsweap(d, attr)) continue;
            if(rnd(1000) >= int(min(scavenge(d)*0.67f, 1.f)*1000)) continue; // not everyone fancies it
            float dist = d->o.dist(e.pos()), enemy = 1e16f;
            gameent *f = NULL;
            int numdyns = game::numdynents();
            loopj(numdyns) if((f = (gameent *)game::iterdynents(j)) && f != d && f->isalive() && !isfriendly(d, f) && f->actortype < A_ENEMY && (radarknows(d, f) || cansee(d, d->o, f->o)))
                enemy = min(enemy, f->o.dist(e.pos()));
            if(dist > enemy) continue; // a known enemy would get there first
            int side = -1;
            loopvj(best) if(m_team(game::gamemode, game::mutators) ? best[j]->team == d->team : best[j] == d) side = j;
            if(side < 0) best.add(d);
            else if(dist < best[side]->o.dist(e.pos())) best[side] = d;
        }
        loopv(best)
        {
            gameent *d = best[i];
            d->ai->itemgoal = ent;
            d->ai->itemgoalat = lastmillis + reactdelay(d) + int(skillrange(d, aiitemgoalslow, aiitemgoalfast));
        }
    }

    bool check(gameent *d, aistate &b)
    {
        if(d->actortype == A_BOT)
        {
            if(m_capture(game::gamemode) && capture::aicheck(d, b)) return true;
            else if(m_defend(game::gamemode) && defend::aicheck(d, b)) return true;
            else if(m_bomber(game::gamemode) && bomber::aicheck(d, b)) return true;
        }
        return false;
    }

    bool dowait(gameent *d, aistate &b)
    {
        if(check(d, b) || find(d, b)) return true;
        if(target(d, b, 4, false)) return true;
        if(target(d, b, 4, true)) return true;
        if(find(d, b, true)) return true;
        if(A(d->actortype, abilities)&(1<<A_A_MOVE) && randomnode(d, b, FARDIST, 1e16f))
        {
            d->ai->switchstate(b, AI_S_INTEREST, AI_T_NODE, d->ai->route[0]);
            return true;
        }
        return false;
    }

    bool dodefense(gameent *d, aistate &b)
    {
        if(d->state != CS_ALIVE) return false;
        switch(b.targtype)
        {
            case AI_T_COVER:
            { // hide out of the enemy's sight until recovered, or for a while if it doesn't, then go back to what it was doing
                if(!iswaypoint(b.target) || lastmillis - b.millis >= A(d->actortype, aicovertime)*patience(d) || d->health >= d->gethealth(game::gamemode, game::mutators)) return false;
                return defense(d, b, waypoints[b.target].o, CLOSEDIST/2, 0, 0, AI_A_IDLE);
            }
            case AI_T_WATER:
            { // into the water until the burning is out
                if(!iswaypoint(b.target) || !(residuals(d)&WR(BURN))) return false;
                return defense(d, b, waypoints[b.target].o, MINWPDIST, 0, 0, AI_A_IDLE);
            }
            case AI_T_ENTITY:
            {
                if(check(d, b)) return true;
                if(entities::ents.inrange(b.target) && entities::isallowed(b.target))
                    return defense(d, b, ((gameentity *)entities::ents[b.target])->pos());
                break;
            }
            case AI_T_AFFINITY:
            {
                if(m_capture(game::gamemode)) return capture::aidefense(d, b);
                else if(m_defend(game::gamemode)) return defend::aidefense(d, b);
                else if(m_bomber(game::gamemode)) return bomber::aidefense(d, b);
                break;
            }
            case AI_T_ACTOR:
            {
                if(check(d, b)) return true;
                gameent *e = game::getclient(b.target);
                if(e && (b.overridetype == AI_O_HACKED || d->team == e->team))
                {
                    if(b.owner < 0 && b.overridetype != AI_O_HACKED && (m_capture(game::gamemode) || m_bomber(game::gamemode)) &&
                        lastmillis - b.started >= aihunttime*max(2 - objectivefocus(d), 0.1f) && !physics::hasaffinity(e)) // the objective-minded go back sooner
                        return false; // re-evaluate unless they're carrying
                    if(e->state == CS_ALIVE) return defense(d, b, getbottom(e));
                    if(b.owner >= 0) return patrol(d, b, getbottom(d));
                }
                break;
            }
            default:
            {
                if(check(d, b)) return true;
                if(iswaypoint(b.target)) return defense(d, b, waypoints[b.target].o, FARDIST, 0, 0);
                break;
            }
        }
        return false;
    }

    static projent *nearbody(gameent *d, int node)
    { // a body it has come for and can go straight to, as unlike other junk it has to stay by one
        projent *nearest = NULL;
        float bestdist = RETRYDIST;
        vec hit;
        loopv(projs::typeprojs[PROJ_CORPSE])
        {
            projent &proj = *projs::typeprojs[PROJ_CORPSE][i];
            if(!proj.isjunk(m_messy(game::gamemode, game::mutators)) || proj.o.dist(waypoints[node].o) > janitorsuckdist) continue;
            float dist = d->nozzlepos().dist(proj.o);
            if(dist >= bestdist || !raycubelos(d->nozzlepos(), proj.o, hit)) continue;
            nearest = &proj;
            bestdist = dist;
        }
        return nearest;
    }

    bool dojanitorjunk(gameent *d, aistate &b)
    {
        if(d->isfull) return false; // go home

        int count = 0, numdyns = game::numdynents(1);
        loopi(numdyns)
        {
            dynent *e = game::iterdynents(i);
            if(!e || !gameent::is(e)) continue;

            gameent *f = (gameent *)e;
            if(f == d || f->actortype != A_JANITOR || !f->isalive()) continue;
            if(f->o.squaredist(waypoints[b.target].o) <= janitorreject*janitorreject) return false;
        }

        loopv(projs::junkprojs)
        {
            projent &proj = *projs::junkprojs[i];

            if(!proj.isjunk(m_messy(game::gamemode, game::mutators))) continue;
            float dist = proj.projtype == PROJ_CORPSE ? janitorsuckdist : RETRYDIST; // a body won't come any closer
            if(proj.o.squaredist(waypoints[b.target].o) > dist*dist) continue;
            count++;
        }

        if(!count) return false;
        if(nearbody(d, b.target))
        {
            d->ai->route.setsize(0);
            return true;
        }

        return makeroute(d, b, waypoints[b.target].o, true, 0, janitorsuckdist);
    }

    bool dojanitorhome(gameent *d, aistate &b)
    {
        if(!d->isfull) return false;
        if(d->o.dist(waypoints[b.target].o) <= janitorsuckdist || d->fullstuck())
        {
            game::suicide(d, HIT_JANITOR);
            return defense(d, b, waypoints[b.target].o, MINWPDIST, janitorsuckdist, 0, AI_A_IDLE);
        }
        return makeroute(d, b, waypoints[b.target].o, true, 0, janitorsuckdist);
    }

    bool dointerest(gameent *d, aistate &b)
    {
        if(d->state != CS_ALIVE || !(A(d->actortype, abilities)&(1<<A_A_MOVE))) return false;

        switch(b.targtype)
        {
            case AI_T_ENTITY:
            {
                if(entities::ents.inrange(b.target))
                {
                    gameentity &e = *(gameentity *)entities::ents[b.target];
                    if(enttype[e.type].usetype != EU_ITEM || e.type != WEAPON || !entities::isallowed(e)) return false;
                    int attr = m_attr(e.type, e.attrs[0]);
                    if(!isweap(attr) || !knowsitem(d, b.target) || !wantsweap(d, attr, false)) return false; // until it sees the weapon gone
                    return makeroute(d, b, e.pos());
                }
                break;
            }
            case AI_T_DROP:
            {
                loopvj(projs::typeprojs[PROJ_ENTITY]) if(projs::typeprojs[PROJ_ENTITY][j]->projtype == PROJ_ENTITY && projs::typeprojs[PROJ_ENTITY][j]->ready() && projs::typeprojs[PROJ_ENTITY][j]->id == b.target)
                {
                    projent &proj = *projs::typeprojs[PROJ_ENTITY][j];
                    if(!entities::ents.inrange(proj.id)) return false;
                    gameentity &e = *(gameentity *)entities::ents[proj.id];
                    if(enttype[entities::ents[proj.id]->type].usetype != EU_ITEM || e.type != WEAPON || !entities::isallowed(e)) return false;
                    int attr = m_attr(e.type, e.attrs[0]);
                    if(!isweap(attr) || !wantsweap(d, attr, false) || (proj.owner == d && !ownthrown(d, proj, attr))) return false;
                    return makeroute(d, b, proj.o);
                }
                break;
            }
            case AI_T_JUNK:
            {
                return dojanitorjunk(d, b);
                break;
            }
            case AI_T_HOME:
            {
                return dojanitorhome(d, b);
                break;
            }
            default: // this is like a wait state without sitting still..
            {
                if(check(d, b) || (b.owner < 0 && find(d, b))) return true;
                if(target(d, b, b.owner < 0 ? 0 : 4, true)) return true;
                if(iswaypoint(b.target) && (b.owner >= 0 || d->lastnode != b.target))
                    return defense(d, b, waypoints[b.target].o, CLOSEDIST, b.owner >= 0 ? 0.f : FARDIST, b.owner >= 0 ? 0 : 2);
                break;
            }
        }

        return false;
    }

    bool dopursue(gameent *d, aistate &b)
    {
        if(d->state != CS_ALIVE) return false;
        switch(b.targtype)
        {
            case AI_T_AFFINITY:
            {
                if(m_capture(game::gamemode)) return capture::aipursue(d, b);
                else if(m_defend(game::gamemode)) return defend::aipursue(d, b);
                else if(m_bomber(game::gamemode)) return bomber::aipursue(d, b);
                break;
            }

            case AI_T_ACTOR:
            {
                //if(check(d, b)) return true;
                gameent *e = game::getclient(b.target);
                if(e && targetable(d, e))
                {
                    if(b.owner < 0 && m_play(game::gamemode) && (m_capture(game::gamemode) || m_bomber(game::gamemode) || m_defend(game::gamemode)) &&
                        lastmillis - b.started >= aihunttime*max(2 - objectivefocus(d), 0.1f) && !physics::hasaffinity(e)) // the objective-minded go back sooner
                        return false; // get back to the objective
                    if(e->state == CS_ALIVE)
                    {
                        bool alt = fightalt(d->weapselect, altfire(d, e));
                        if(!(A(d->actortype, abilities)&(1<<A_A_MOVE)))
                        {
                            if(cansee(d, d->o, e->o, d->actortype >= A_ENEMY) || (e->clientnum == d->ai->enemy && d->ai->enemyseen && lastmillis - d->ai->enemyseen <= (d->skill * aipursuememoryskill) + aipursuememory))
                                return true;
                            return false;
                        }
                        vec pos; // chase where it knows them to be, searching there for a while once it loses track
                        int age = 0;
                        if(!knows(d, e, pos, &age)) return false;
                        if(age <= aiseengap) age = 0; // seen a frame ago is still in sight
                        if(!age) d->ai->chaseenemy = -1; // in sight or on the radar, so the next time they slip away is a fresh decision
                        else if(d->ai->chaseenemy != e->clientnum)
                        { // a hurt enemy breaking away gets chased straight down by the bold, as does one dominating it however hurt
                            d->ai->chaseenemy = e->clientnum;
                            d->ai->chasing = (revenge(d, e) > 0 || e->health <= e->gethealth(game::gamemode, game::mutators)/2) && rnd(1000) < int(boldness(d, e)*1000) ? 1 : 0;
                        }
                        if(age > 0 && !d->ai->chasing && age < A(d->actortype, aichasetime)*(0.5f - boldness(d, e))) // the cautious hold where they are for a while before following
                            return defense(d, b, getbottom(d), CLOSEDIST, 0, 0, AI_A_IDLE);
                        return patrol(d, b, radarknows(d, e) ? getbottom(e) : pos, weapmindist(d->weapselect, alt), weapmaxdist(d->weapselect, alt));
                    }
                    if(b.owner >= 0) return patrol(d, b, getbottom(d));
                }
                break;
            }
            default:
            {
                if(check(d, b)) return true;
                if(iswaypoint(b.target)) return defense(d, b, waypoints[b.target].o);
                break;
            }
        }
        return false;
    }

    bool dooverride(gameent *d, aistate &b)
    {
        if(d->state != CS_ALIVE) return false;
        switch(b.targtype)
        {
            case AI_T_NODE:
            {
                if(iswaypoint(b.target)) switch(b.overridetype)
                {
                    case AI_O_DANCE:
                        return defense(d, b, waypoints[b.target].o, MINWPDIST, FARDIST, 2, AI_A_HASTE); break;
                    case AI_O_STAND: case AI_O_CROUCH: default:
                        return defense(d, b, waypoints[b.target].o, MINWPDIST, 0, 0, AI_A_IDLE);
                }
                break;
            }
            case AI_T_ACTOR:
            {
                gameent *e = game::getclient(b.target);
                if(e && e->state == CS_ALIVE && iswaypoint(e->lastnode) && waypoints[e->lastnode].haslinks())
                {
                    switch(b.overridetype)
                    {
                        case AI_O_DANCE:
                            return defense(d, b, waypoints[e->lastnode].o, MINWPDIST, FARDIST, 2, AI_A_HASTE);
                        case AI_O_STAND: case AI_O_CROUCH: default:
                        {
                            int closest = -1;
                            float closedist = 1e16f;
                            loopi(MAXWAYPOINTLINKS)
                            {
                                int n = waypoints[e->lastnode].links[i];
                                if(!n) break;
                                if(d->ai->obstacles.find(n, d)) continue;
                                float dist = waypoints[n].o.dist(getbottom(d));
                                if(closest < 0 || dist < closedist)
                                {
                                    closest = n;
                                    closedist = dist;
                                }
                            }
                            if(iswaypoint(closest)) return defense(d, b, waypoints[closest].o, MINWPDIST, 0, 0, AI_A_IDLE);
                            break;
                        }
                    }
                }
                break;
            }
            default:
            {
                if(iswaypoint(b.target)) return defense(d, b, waypoints[b.target].o, MINWPDIST, 0, 0, AI_A_IDLE);
                break;
            }
        }

        if(b.owner >= 0) return defense(d, b, getbottom(d), CLOSEDIST, FARDIST, 0, AI_A_IDLE);

        return false;
    }

    void setspot(gameent *d, const vec &pos, int targ = -1)
    {
        if(!d || !d->ai) return;

        // vec lastspot = d->ai->spot;

        d->ai->spot = pos;
        d->ai->targnode = targ;

        if(physics::movepitch(d, true))
        {
            if(!d->blocked)
            {
                d->ai->spot.z += A(d->actortype, aifloatheight) * (d->isfull ? G(janitorfullfloat) : (d->actortype == A_JANITOR && d->hasprize ? G(janitorprizefloat) : 1.f));

                int blockmillis = d->ai->blocklast ? lastmillis - d->ai->blocklast : 3000;

                if(blockmillis < 3000)
                {
                    if(blockmillis < 500) d->ai->spot.z -= A(d->actortype, aifloatduck) * (blockmillis / 500.f);
                    else if(blockmillis > 1500) d->ai->spot.z -= A(d->actortype, aifloatduck) * (1.0f - ((blockmillis - 1500) / 1500.f));
                    else d->ai->spot.z -= A(d->actortype, aifloatduck);
                }
            }

            #if 0 // conflicts with ducking
            if(d->ai->spot != lastspot)
            {
                vec dir = vec(d->ai->spot).sub(d->o).normalize();
                if(!dir.iszero())
                {
                    bool reroute = false, found = false;
                    vec pos = vec(dir).mul(d->radius + guardradius * 2).add(d->o);
                    loopk(3)
                    {
                        if(clipped(pos))
                        {
                            if(k == 2) pos = d->o;
                            pos.z -= guardradius * (k + 1);
                            reroute = true;
                        }
                        else
                        {
                            if(reroute) found = true;
                            break;
                        }
                    }

                    if(found) d->ai->spot = pos;
                }
            }
            #endif
        }
    }

    int wpspot(gameent *d, int n, bool check = false)
    {
        if(iswaypoint(n)) loopk(2)
        {
            vec epos = waypoints[n].o;
            int entid = d->ai->obstacles.remap(d, n, epos, k!=0);
            if(iswaypoint(entid))
            {
                vec feet = getbottom(d);

                if(!physics::movepitch(d) && !physics::onladder(d))
                {
                    float zoff = epos.z - feet.z;
                    if(!d->canimpulse(IM_T_JUMP) && !d->airtime(lastmillis) && zoff >= JUMPMIN) epos.z = feet.z;
                    else if(d->canimpulse(IM_T_JUMP) && d->airtime(lastmillis) >= 25 && zoff <= -JUMPMIN) epos.z = feet.z;
                }

                setspot(d, epos, entid);

                return !check || feet.squaredist(epos) > MINWPDIST*MINWPDIST ? 1 : 2;
            }
        }
        return 0;
    }

    int randomlink(gameent *d, int n)
    {
        if(iswaypoint(n) && waypoints[n].haslinks())
        {
            waypoint &w = waypoints[n];
            static vector<int> linkmap; linkmap.setsize(0);
            loopi(MAXWAYPOINTLINKS)
            {
                if(!w.links[i]) break;
                if(iswaypoint(w.links[i]) && !d->ai->hasprevnode(w.links[i]) && d->ai->route.find(w.links[i]) < 0)
                    linkmap.add(w.links[i]);
            }
            if(!linkmap.empty()) return linkmap[rnd(linkmap.length())];
        }
        return -1;
    }

    bool anynode(gameent *d, aistate &b, int len = NUMPREVNODES)
    {
        if(iswaypoint(d->lastnode)) loopk(2)
        {
            int n = randomlink(d, d->lastnode);
            if(wpspot(d, n))
            {
                d->ai->route.add(n);
                d->ai->route.add(d->lastnode);
                loopi(len)
                {
                    n = randomlink(d, n);
                    if(iswaypoint(n)) d->ai->route.insert(0, n);
                    else break;
                }
                return true;
            }
        }
        return false;
    }

    bool checkroute(gameent *d, int n)
    {
        if(d->ai->route.empty() || !d->ai->route.inrange(n)) return false;

        int len = d->ai->route.length();
        if(len <= 2 || (d->ai->lastcheck && lastmillis - d->ai->lastcheck <= 1000)) return false;

        int w = d->ai->route[n], c = min(len, NUMPREVNODES);
        if(c >= 3) loopj(c)
        {   // check ahead to see if we need to go around something
            int m = len-j-1;
            if(m <= 1) return false; // route length is too short from this point

            int v = d->ai->route[j];
            if(d->ai->hasprevnode(v) || d->ai->obstacles.find(v, d))
            {   // something is in the way, try to remap around it
                d->ai->lastcheck = lastmillis;
                loopi(m)
                {
                    int q = j+i+1, t = d->ai->route[q];
                    if(!d->ai->hasprevnode(t) && !d->ai->obstacles.find(t, d))
                    {
                        static vector<int> remap; remap.setsize(0);
                        if(route(d, w, t, remap, d->ai->obstacles))
                        {   // kill what we don't want and put the remap in
                            while(d->ai->route.length() > i) d->ai->route.pop();
                            loopvk(remap) d->ai->route.add(remap[k]);
                            return true;
                        }
                        return false; // we failed
                    }
                }
                return false;
            }
        }
        return false;
    }

    bool hunt(gameent *d, aistate &b, bool allowrnd)
    {
        if(!d->ai->route.empty())
        {
            int n = closenode(d);
            if(d->ai->route.inrange(n) && checkroute(d, n)) n = closenode(d);
            if(d->ai->route.inrange(n))
            {
                if(!n)
                {
                    switch(wpspot(d, d->ai->route[n], true))
                    {
                        case 2: d->ai->clear(false);
                        case 1: return true; // not close enough to pop it yet
                        case 0: default: break;
                    }
                }
                else if(n >= 0)
                {
                    while(d->ai->route.length() > n+1) d->ai->route.pop(); // waka-waka-waka-waka
                    int m = n-1; // next, please!
                    if(d->ai->route.inrange(m) && wpspot(d, d->ai->route[m])) return true;
                }
            }
        }

        if(b.targtype == AI_T_AFFINITY && (b.type == AI_S_PURSUE || b.type == AI_S_DEFEND))
        {   // walk onto the objective at the end of the route
            if(m_capture(game::gamemode)) { if(capture::aicheckpos(d, b)) return true; }
            else if(m_defend(game::gamemode)) { if(defend::aicheckpos(d, b)) return true; }
            else if(m_bomber(game::gamemode)) { if(bomber::aicheckpos(d, b)) return true; }
        }
        else if(b.type == AI_S_INTEREST && b.targtype == AI_T_ENTITY)
        {
            if(entities::ents.inrange(b.target))
            {
                gameentity &e = *(gameentity *)entities::ents[b.target];
                if(e.pos().dist(getbottom(d)) <= WAYPOINTRADIUS*2 && entities::isallowed(b.target))
                    setspot(d, e.pos());
            }
        }
        else if(b.type == AI_S_INTEREST && b.targtype == AI_T_JUNK && !d->isfull && iswaypoint(b.target))
        {
            if(projent *p = nearbody(d, b.target))
            {
                setspot(d, p->o);
                return true;
            }
        }

        b.override = false;

        return allowrnd ? anynode(d, b) : false;
    }

    static bool taskarea(gameent *d, aistate &b, vec &pos, float &radius)
    { // the objective a bot is taking, returning, scoring, securing or defending, or the spot a bot command has it defend, and how close counts as there
        if(b.targtype == AI_T_AFFINITY && (b.type == AI_S_PURSUE || b.type == AI_S_DEFEND))
        {
            if(m_capture(game::gamemode)) return capture::aitask(d, b, pos, radius);
            if(m_defend(game::gamemode)) return defend::aitask(d, b, pos, radius);
            if(m_bomber(game::gamemode)) return bomber::aitask(d, b, pos, radius);
            return false;
        }
        if(b.type == AI_S_DEFEND && b.targtype == AI_T_NODE && b.owner >= 0 && iswaypoint(b.target))
        {
            pos = waypoints[b.target].o;
            radius = CLOSEDIST;
            return true;
        }
        return false;
    }

    static bool ontask(gameent *d, aistate &b)
    { // on its way into or inside the area of its objective task, where it moves with care
        vec pos;
        float radius = 0;
        return taskarea(d, b, pos, radius) && getbottom(d).dist(pos) <= radius + CLOSEDIST;
    }

    static gameent *kicktarget(gameent *d)
    { // who a kick would land on now, as physics tests it: someone touching the actor a step ahead along its view or a step below
        vec ahead = vec(d->yaw*RAD, 0.f).add(d->o), below = vec(d->o).sub(vec(0, 0, 1));
        gameent *f = NULL;
        int numdyns = game::numdynents();
        loopi(numdyns) if((f = (gameent *)game::iterdynents(i)) && f != d && f->isalive()) loopk(2)
        {
            const vec &o = k ? below : ahead;
            float r = d->radius + f->radius;
            if(fabs(o.x - f->o.x) <= r && fabs(o.y - f->o.y) <= r && o.z - d->height <= f->o.z + f->aboveeye && o.z + d->aboveeye >= f->o.z - f->height) return f;
        }
        return NULL;
    }

    static bool safespot(const vec &pos, float drop)
    { // floor within this drop below a spot at knee height, with nothing deadly at the floor or on the way down to it
        if(clipped(pos, false)) return false;
        float floor = raycube(pos, vec(0, 0, -1), drop + JUMPMIN, RAY_CLIPMAT);
        if(floor >= drop + JUMPMIN) return false;
        return !clipped(vec(pos).subz(max(floor - 1, 0.f)), false); // just above the floor, inside any lava or death covering it
    }

    static bool safealong(const vec &from, const vec &dir, float dist, float drop = ailanddrop)
    { // whether the floor holds at every spot along this far from a point at knee height
        int probes = max(int(ceilf(dist/ailandstep)), 1);
        loopi(probes) if(!safespot(vec(dir).mul(dist*(i + 1)/probes).add(from), drop)) return false;
        return true;
    }

    static bool safeway(gameent *d, const vec &dir, float dist, bool walls)
    { // whether the floor holds all along a dash or step of this length in this direction, up to any wall that would stop it, or with walls, stepping into one
        vec from = getbottom(d).addz(JUMPMIN); // from knee height, so a step up ahead counts as floor
        float clear = raycube(from, dir, dist, RAY_CLIPMAT);
        if(walls && clear < dist) return false;
        return safealong(from, dir, clear);
    }

    static bool safedash(gameent *d, int move, int strafe)
    { // whether a dash with these keys lands somewhere safe, along the way physics sends it
        vec dir;
        vecfromyawpitch(d->yaw, 0, move || strafe ? move : 1, strafe, dir);
        return safeway(d, dir.normalize(), aidashreach, false);
    }

    static bool safecarry(gameent *d)
    { // whether a running jump lands somewhere safe, along the way the actor is already moving
        vec dir(d->vel.x, d->vel.y, 0);
        if(dir.magnitude() < 1) return true; // up and down on the spot
        return safeway(d, dir.normalize(), aidashreach, false);
    }

    static bool safekeys(gameent *d, int move, int strafe)
    { // whether a step with these keys keeps to the floor
        vec dir;
        vecfromyawpitch(d->yaw, 0, move, strafe, dir);
        return safeway(d, dir.normalize(), d->radius*4, false);
    }

    static bool blunders(gameent *d)
    { // whether a very unskilled or rattled actor dashes this time without judging where it lands, rolled once per dash it decides on
        if(d->skill > 100) return false;
        float unskilled = 1 - clamp(d->skill, 0, 100)/100.f;
        return rnd(10000) < int(A(d->actortype, aidodgeblunder)*unskilled*unskilled*stress(d)*10000);
    }

    static float armedradius(gameent *e);

    static bool kickready(gameent *d)
    { // able to kick, and not too soon after the last one, on a frame that physics runs in or the press would be lost
        return physics::physsteps > 0 && (!d->ai->lastmelee || lastmillis - d->ai->lastmelee >= int(skillrange(d, A(d->actortype, aikickslow), A(d->actortype, aikickfast)))) &&
            d->canmelee(m_weapon(d->actortype, game::gamemode, game::mutators), lastmillis);
    }

    static bool kickfree(gameent *d)
    { // off the floor long enough for special to kick, as just after leaving it special still dashes
        return d->airtime(lastmillis) > A(d->actortype, airtolerance) || !d->canimpulse(IM_T_DASH);
    }

    void jumpto(gameent *d, aistate &b, const vec &pos)
    {
        bool task = ontask(d, b), crowded = d->blocked && !d->blockedworld; // pressed on only by players, which is no reason to climb
        vec off = vec(task && iswaypoint(d->ai->targnode) ? waypoints[d->ai->targnode].o : pos).sub(getbottom(d)); // on a task only the route's own rises count, not a point steered for
        int airtime = d->airtime(lastmillis);
        bool sequenced = !crowded && (d->ai->blockseq > 1 || d->ai->targseq > 1), offground = airtime && !physics::liquidcheck(d) && !physics::laddercheck(d),
             wallrun = d->impulsetimer(IM_T_WALLRUN) != 0 && d->turnside, // not climbing
             impulse = (wallrun ? d->canimpulse(IM_T_KICK) : !d->hasparkour() && d->canimpulse(IM_T_BOOST) && d->vel.z + d->falling.z <= 0) &&
                airtime > (b.acttype >= AI_A_LOCKON ? 100 : 250) && (b.acttype >= AI_A_LOCKON || (off.z >= JUMPMIN && vec(off.x, off.y, 0).magnitude() <= CLOSEDIST)),
             jumper = d->canimpulse(IM_T_JUMP) && !offground && ((b.acttype == AI_A_LOCKON && !(A(d->actortype, abilities)&(1<<A_A_DROPKICK))) || // one that dropkicks keeps to the floor to do it
                 sequenced || off.z >= JUMPMIN),
             jump = (impulse || jumper) && lastmillis >= d->ai->jumpseed, allowspecial = !sequenced && !physics::laddercheck(d) && airtime;
        if(jump && jumper && !impulse && off.z < JUMPMIN && !safecarry(d)) jump = false; // a jump of its own rather than one up the route lands where it's safe

        if(jump)
        {
            vec old = d->o;
            d->o = vec(pos).add(vec(0, 0, d->height));
            if(collide(d, vec(0, 0, 1))) jump = false;
            d->o = old;

            if(jump) loopenti(PUSHER)
            {
                gameentity &e = *(gameentity *)entities::ents[i];
                if(e.type != PUSHER || !entities::isallowed(e)) continue;
                int radius = (e.attrs[3] ? e.attrs[3] : enttype[e.type].radius)*2;
                radius *= radius;
                if(e.pos().squaredist(pos) <= radius)
                {
                    jump = allowspecial = false;
                    break;
                }
            }

            if(jump) loopvrev(d->used) if(entities::ents.inrange(d->used[i].ent))
            {
                gameentity &e = *(gameentity *)entities::ents[d->used[i].ent];
                if(e.type != PUSHER || !entities::isallowed(e)) continue;
                int fmillis = d->used[i].millis;
                if(fmillis && lastmillis-fmillis < entities::triggertime(e))
                {
                    jump = allowspecial = false;
                    break;
                }
            }

        }

        if(d->action[AC_JUMP] != jump)
        {
            d->action[AC_JUMP] = jump;
            d->actiontime[AC_JUMP] = jump ? lastmillis : -lastmillis;
        }

        if(jumper && d->action[AC_JUMP])
        {
            int seed = (111-d->skill)*(b.acttype == AI_A_LOCKON ? 2 : 10);
            d->ai->jumpseed = lastmillis+seed+rnd(seed);
        }

        if(allowspecial)
        { // special in the air kicks whoever is in the way, so it's only pressed to climb with nobody there or to kick an enemy
            bool climb = (off.z >= JUMPMIN || d->blockedworld) && !d->hasparkour() && (d->skill >= 100 || !rnd(max(int((101-d->skill)/agility(d)), 1))) && d->canimpulse(airtime > impulsejumpdelay ? IM_T_DASH : IM_T_WALLRUN), // only when the way on needs it
                 melee = kickready(d) && kickfree(d);
            gameent *kick = climb || melee ? kicktarget(d) : NULL;
            if(climb && !kick) d->action[AC_SPECIAL] = true;
            else if(melee && kick && targetable(d, kick) && armedradius(kick) <= 0)
            {
                d->action[AC_SPECIAL] = true;
                d->ai->lastmelee = lastmillis;
            }
        }
    }

    bool lockon(gameent *d, gameent *e, float maxdist)
    {
        if(d->blocked) return false;
        vec dir = vec(e->o).sub(d->o);
        float xydist = dir.x*dir.x+dir.y*dir.y, zdist = dir.z*dir.z, mdist = maxdist*maxdist, ddist = d->radius*d->radius+e->radius*e->radius;
        if(zdist <= ddist && xydist >= ddist+4 && xydist <= mdist+ddist) return true;
        return false;
    }

    static float yawdiff(float a, float b)
    {
        float off = a - b;
        return off - 360*floorf((off + 180)/360);
    }

    static bool climbing(gameent *d, float &rise)
    { // on a ladder with the way on above it, or holding on with no floor underfoot, and how far up or down that is
        rise = 0;
        if(!physics::onladder(d) || d->ai->dontmove || !(A(d->actortype, abilities)&(1<<A_A_MOVE)) || physics::movepitch(d, true)) return false;
        rise = d->ai->spot.z - d->feetpos().z;
        return rise >= JUMPMIN || d->physstate < PHYS_SLOPE;
    }

    static float climbreach(gameent *d) { return vec(d->ai->spot).sub(d->o).magnitude2(); } // how far to the side the way on is

    static void climb(gameent *d, float rise)
    { // up by walking into the ladder while looking up it, or straight up when facing elsewhere, and down by crouching, as players do
        bool up = rise >= JUMPMIN, down = rise <= -JUMPMIN, facing = climbreach(d) > 1 && fabs(yawdiff(d->ai->targyaw, d->yaw)) <= 45, press[2] = { up && (!facing || d->pitch < aiclimbup/2), down };
        loopk(2)
        {
            int act = k ? AC_CROUCH : AC_JUMP;
            if(d->action[act] == press[k]) continue;
            d->action[act] = press[k];
            d->actiontime[act] = press[k] ? lastmillis : -lastmillis;
        }
        d->move = d->strafe = 0;
        if(up) d->move = facing ? 1 : 0;
        else if(!down)
        { // level with the way on, so step across to it
            float off = yawdiff(d->ai->targyaw, d->yaw);
            d->move = fabs(off) < 67.5f ? 1 : (fabs(off) > 112.5f ? -1 : 0);
            d->strafe = fabs(off) > 22.5f && fabs(off) < 157.5f ? (off > 0 ? -1 : 1) : 0;
        }
    }

    bool updatemovement(gameent *d, bool occupied)
    {
        bool ret = true;

        if(d->ai->dontmove || !(A(d->actortype, abilities)&(1<<A_A_MOVE)) || (A(d->actortype, hurtstop) && lastmillis-d->lastpain <= A(d->actortype, hurtstop)))
        {
            d->move = d->strafe = 0;
            ret = false;
        }
        else if(actors[d->actortype].onlyfwd)
        {
            d->move = 1;
            d->strafe = 0;
            ret = true;
        }
        else
        { // our guys move one way.. but turn another?! :)
            const struct aimdir { int move, strafe, offset; } aimdirs[8] =
            {
                {  1,  0,   0 },
                {  1,  -1,  45 },
                {  0,  -1,  90 },
                { -1,  -1,  135 },
                { -1,  0,   180 },
                { -1,  1,   225 },
                {  0,  1,   270 },
                {  1,  1,   315 }
            };

            float rise = 0;
            if(climbing(d, rise) && physics::laddercheck(d))
            {
                climb(d, rise);
                return false;
            }

            if(physics::movepitch(d))
            { // floating or swimming moves along the view's pitch, so pick the keys that move closest to the way on, rising or sinking with jump or crouch once it lies far enough above or below the view
                vec want, up;
                vecfromyawpitch(d->ai->targyaw, d->ai->targpitch, 1, 0, want);
                vecfromyawpitch(d->yaw, clamp(d->pitch + 90.f, -89.9f, 89.9f), 1, 0, up);
                float rise = asinf(clamp(want.dot(up), -1.f, 1.f))/RAD, angle = A(d->actortype, aipitchangle), best = -2;
                int vert = rise > angle ? 1 : (rise < -angle && d->physstate < PHYS_SLOPE ? -1 : 0), bestmove = 0, beststrafe = 0;
                loopi(vert ? 1 : 3) loopj(3)
                {
                    int move = vert ? 1 : i - 1, strafe = j - 1;
                    if(!move && !strafe) continue;
                    vec dir;
                    vecfromyawpitch(d->yaw, vert ? clamp(d->pitch + vert*90.f, -89.9f, 89.9f) : d->pitch, move, strafe, dir);
                    float dot = dir.normalize().dot(want);
                    if(dot <= best) continue;
                    best = dot;
                    bestmove = vert ? 0 : move;
                    beststrafe = strafe;
                }

                bool wantjump = vert > 0, wantcrouch = vert < 0;
                if(d->action[AC_JUMP] != wantjump)
                {
                    d->action[AC_JUMP] = wantjump;
                    d->actiontime[AC_JUMP] = wantjump ? lastmillis : -lastmillis;
                }
                if(d->action[AC_CROUCH] != wantcrouch)
                {
                    d->action[AC_CROUCH] = wantcrouch;
                    d->actiontime[AC_CROUCH] = wantcrouch ? lastmillis : -lastmillis;
                }

                d->move = bestmove;
                d->strafe = beststrafe;
                return false;
            }

            float yaw = d->ai->targyaw - d->yaw;
            if(yaw < 0.0f) yaw = 360.0f - fmodf(-yaw, 360.0f);
            else if(yaw >= 360.0f) yaw = fmodf(yaw, 360.0f);

            int dir = clamp(((int)floor((yaw + 22.5f) / 45.0f))&7, 0, 7);
            float drift = yaw - aimdirs[dir].offset;
            if(drift > 180) drift -= 360;
            if(fabs(drift) > aidriftangle && d->physstate >= PHYS_SLOPE)
            { // keys that walk it off its way, as when it aims elsewhere, take the other keys either side of the way if those keep to the floor, or none
                int other = (dir + (drift > 0 ? 1 : 7))&7;
                if(!safekeys(d, aimdirs[dir].move, aimdirs[dir].strafe)) dir = safekeys(d, aimdirs[other].move, aimdirs[other].strafe) ? other : -1;
            }
            d->move = dir >= 0 ? aimdirs[dir].move : 0;
            d->strafe = dir >= 0 ? aimdirs[dir].strafe : 0;
        }

        return ret;
    }

    void runhazard(gameent *d, aistate &b, bool &occupied, bool &firing, bool &wantitem)
    {
        d->move = d->strafe = 0;
        d->ai->dontmove = true;
        setspot(d, getbottom(d));

        int weap = m_weapon(d->actortype, game::gamemode, game::mutators);
        bool wantsfire = false, hastrigger = false, hasspawned = false, alt = false;

        if(entities::ents.inrange(d->spawnpoint))
        {
            gameentity &e = *(gameentity *)entities::ents[d->spawnpoint];
            loopv(e.links) if(entities::ents.inrange(e.links[i]))
            {
                gameentity &f = *(gameentity *)entities::ents[e.links[i]];
                if(f.type != TRIGGER) continue;
                hastrigger = true;
                if(!entities::isallowed(f) || !TRIGSTATE(f.spawned(), f.attrs[4])) continue;
                hasspawned = true;
                break;
            }

            weap = clamp(e.attrs[6] - 1, int(W_CLAW), int(W_MAX)-1);
            if(isweap(weap) && weap == d->weapselect && (d->weapstate[weap] == W_S_POWER || d->weapstate[weap] == W_S_ZOOM))
                alt = d->weapstate[weap] == W_S_ZOOM || physics::secondaryweap(d);
            else switch(e.attrs[9])
            {
                case 0: case 1: alt = false; break;
                case 2: alt = true; break;
                case 3:
                    if((!d->action[AC_PRIMARY] && !d->action[AC_SECONDARY]) || d->lastshoot >= d->ai->lastaction)
                        alt = d->actiontime[AC_PRIMARY] > d->actiontime[AC_SECONDARY];
                    else alt = d->action[AC_SECONDARY];
                    break;
                default:
                    if((!d->action[AC_PRIMARY] && !d->action[AC_SECONDARY]) || d->lastshoot >= d->ai->lastaction)
                    {
                        alt = rnd(2) != 0;
                        d->ai->lastaction = lastmillis;
                    }
                    else alt = d->action[AC_SECONDARY];
                    break;
            }

            int abilities = A(d->actortype, abilities); // fall back to whichever fire mode is allowed
            if(alt && !(abilities&(1<<A_A_SECONDARY))) alt = false;
            else if(!alt && !(abilities&(1<<A_A_PRIMARY)) && abilities&(1<<A_A_SECONDARY)) alt = true;

            if((!hastrigger || hasspawned) && (!e.attrs[8] || !d->lastshoot || lastmillis - d->lastshoot >= e.attrs[8]))
                wantsfire = true;
        }
        else wantsfire = true;

        if(isweap(weap) && weap != d->weapselect)
        {
            wantsfire = false;
            occupied = true;
            weapons::weapselect(d, weap, (1<<W_S_SWITCH)|(1<<W_S_RELOAD));
        }

        bool zooming = wantsfire && alt && (W2(weap, cooked, true)&W_C_ZOOM) != 0,
             zoomfire = zooming && d->weapstate[weap] == W_S_ZOOM && lastmillis - d->weaptime[weap] >= W2(weap, cooktime, true),
             releasecook = W2(weap, cooktime, alt) && W2(weap, cooked, alt) && !weapholds(weap, alt) && d->weapstate[weap] == W_S_POWER;

        if(wantsfire && !releasecook)
        {
            int act = (alt && !zoomfire) ? AC_SECONDARY : AC_PRIMARY,
                other = act == AC_SECONDARY ? AC_PRIMARY : AC_SECONDARY;
            if(!d->action[act])
            {
                d->action[act] = true;
                if(!zoomfire) d->actiontime[act] = lastmillis;
                d->ai->lastaction = lastmillis;
            }
            if(d->action[other]) d->action[other] = false;
            firing = occupied = true;
        }
        else loopk(2) if(d->action[k ? AC_SECONDARY : AC_PRIMARY])
            d->action[k ? AC_SECONDARY : AC_PRIMARY] = false;

        float oldyaw = d->yaw, oldpitch = d->pitch;
        if(!entities::getdynamic(d->spawnpoint, d->o, &d->yaw, &d->pitch))
        {
            if(entities::ents.inrange(d->spawnpoint))
            {
                d->yaw = entities::ents[d->spawnpoint]->attrs[1];
                d->pitch = entities::ents[d->spawnpoint]->attrs[2];
            }
            else
            {
                d->yaw = oldyaw;
                d->pitch = oldpitch;
            }
        }

        fixrange(d->yaw, d->pitch);
        safefindorientation(d->o, d->yaw, d->pitch, d->ai->target);
        d->resetinterp();
    }

    static bool canhurt(gameent *d, gameent *owner, int weap, int flags)
    { // whether a blast from this owner could hurt the bot at all
        if(!owner || !isweap(weap)) return true;
        if(owner == d) return G(damageself) && WF(WK(flags), weap, damageself, WS(flags)) * G(damageselfscale) != 0;
        if(m_team(game::gamemode, game::mutators) && owner->team == d->team) return WF(WK(flags), weap, damageteam, WS(flags)) * G(damageteamscale) != 0;
        return true;
    }

    static float armedradius(gameent *e)
    { // the blast of an armed kamikaze, or 0 when it isn't armed
        if(!e->isalive() || e->lastarm <= 0 || A(e->actortype, fuse) <= 0 || !(A(e->actortype, abilities)&(1<<A_A_KAMIKAZE))) return 0;
        return WX(0, W_GRENADE, radial, false, game::gamemode, game::mutators, 1.f);
    }

    static bool findthreat(gameent *d, vec &pos, float &radius)
    { // the live explosive the bot must run from now, the one going off soonest
        vec center = d->center();
        float speed = max(d->speed, 1.f);
        int best = -1;

        #define CHECKTHREAT(o, r, left) do { \
            float reach = (r) + d->radius, dist = center.dist(o); \
            if(dist >= reach || (left) > (reach - dist) / speed * 1000 + A(d->actortype, aifleemargin) || (best >= 0 && (left) >= best)) break; \
            best = (left); \
            pos = (o); \
            radius = (r); \
        } while(0)

        int numdyns = game::numdynents(1);
        loopi(numdyns)
        {
            dynent *n = game::iterdynents(i, 1);
            if(!n || n == d) continue;
            if(projent::is(n))
            {
                projent *p = (projent *)n;
                if(p->projtype != PROJ_SHOT || p->state == CS_DEAD || !p->lifemillis || !isweap(p->weap)) continue;
                if(WF(WK(p->flags), p->weap, proxtype, WS(p->flags))) continue; // mines only go off when approached
                if(!p->stuck && p->projcollide&(IMPACT_GEOM|IMPACT_PLAYER)) continue; // goes off on impact, too fast to escape
                float r = WX(WK(p->flags), p->weap, radial, WS(p->flags), game::gamemode, game::mutators, p->curscale);
                if(r < G(aifleeradius) || !canhurt(d, p->owner, p->weap, p->flags)) continue;
                CHECKTHREAT(p->o, r, p->lifetime);
            }
            else if(gameent::is(n))
            {
                gameent *e = (gameent *)n;
                float r = armedradius(e);
                if(r <= 0 || !canhurt(d, e, W_GRENADE, 0)) continue;
                CHECKTHREAT(e->center(), r, A(e->actortype, fuse) - (lastmillis - e->lastarm));
            }
        }

        #undef CHECKTHREAT
        return best >= 0;
    }

    static bool flee(gameent *d)
    { // run out of the blast of a live explosive about to go off, once the bot has noticed it
        vec pos;
        float radius;
        if(!(A(d->actortype, abilities)&(1<<A_A_MOVE)) || A(d->actortype, abilities)&(1<<A_A_KAMIKAZE) || !findthreat(d, pos, radius))
        {
            d->ai->fleeseen = 0;
            return false;
        }

        if(!d->ai->fleeseen)
        {
            d->ai->fleeseen = max(lastmillis, 1);
            d->ai->fleeblunder = blunders(d);
        }
        int react = d->skill <= 100 ? A(d->actortype, aifleereact) * (101 - d->skill) / 100 : 0;
        if(lastmillis - d->ai->fleeseen < react) return false;

        vec bottom = getbottom(d), away = vec(bottom).sub(pos);
        away.z = 0;
        if(away.iszero()) vecfromyawpitch(d->yaw + 180, 0, 1, 0, away);
        away.normalize();

        static vector<int> candidates;
        candidates.setsize(0);
        findwaypointswithin(bottom, 0, (radius + d->radius) * 2, candidates);

        int best = -1;
        float bestscore = 0;
        loopv(candidates)
        { // the closest waypoint outside the blast, favouring those leading away from it
            const vec &o = waypoints[candidates[i]].o;
            if(o.dist(pos) <= radius + d->radius) continue;
            vec dir = vec(o).sub(bottom);
            float dist = dir.magnitude(), score = dist * (2 - dir.normalize().dot(away));
            if(best < 0 || score < bestscore)
            {
                best = candidates[i];
                bestscore = score;
            }
        }

        setspot(d, best >= 0 ? waypoints[best].o : vec(away).mul(radius + d->radius).add(bottom));
        game::getyawpitch(d->o, d->ai->spot, d->ai->targyaw, d->ai->targpitch);
        if(d->canimpulse(IM_T_DASH) && d->physstate >= PHYS_SLOPE)
        { // dash for it only where the floor holds, unless too shaken to look
            vec dir = vec(d->ai->spot).sub(bottom);
            dir.z = 0;
            if(d->ai->fleeblunder || (!dir.iszero() && safeway(d, dir.normalize(), aidashreach, false))) d->action[AC_SPECIAL] = true;
        }
        return true;
    }

    static int lostnode(gameent *d, int exclude)
    { // the nearest waypoint a lost bot can see, of the closest few
        static vector<int> candidates;
        candidates.setsize(0);
        vec pos = getbottom(d);
        findwaypointswithin(pos, 0, SIGHTMAX, candidates);
        loopk(ailostlooks)
        {
            int q = -1;
            float qdist = 0;
            loopv(candidates)
            {
                float dist = waypoints[candidates[i]].o.squaredist(pos);
                if(q < 0 || dist < qdist)
                {
                    q = i;
                    qdist = dist;
                }
            }
            if(q < 0) break;
            int n = candidates.removeunordered(q);
            if(n == exclude) continue;
            vec hit;
            if(raycubelos(d->o, waypoints[n].o, hit)) return n;
        }
        return -1;
    }

    static void strafe(gameent *d, aistate &b, bool ranged, bool hold = false, bool outranged = false)
    { // bots fighting at range step side to side, the skilled ones more often and less predictably, but not off ledges or into walls, nor out of the area they hold, and always when the enemy is out of reach
        if(!ranged || (d->ai->dontmove && !hold) || A(d->actortype, aistrafetime) <= 0)
        {
            d->ai->strafedir = 0;
            return;
        }
        if(lastmillis >= d->ai->strafemillis)
        {
            int skill = clamp(d->skill, 0, 100), time = int(A(d->actortype, aistrafetime)*skillrange(d, 1.5f, 1)); // the unskilled take longer to change direction
            d->ai->strafedir = rnd(100) < skill*trait(d, AI_P_STRAFE, A(d->actortype, aistrafemin), A(d->actortype, aistrafemax)) ? (d->ai->strafedir > 0 ? -1 : 1) : 0;
            d->ai->strafemillis = lastmillis + time + (time*(rnd(101)-50)/100)*skill/100;
        }
        if(!d->ai->strafedir && hold && outranged) d->ai->strafedir = rnd(2) ? 1 : -1;
        if(!d->ai->strafedir || d->strafe) return;
        vec side, pos;
        vecfromyawpitch(d->yaw, 0, 0, d->ai->strafedir, side);
        float radius = 0;
        bool leaving = false;
        if(hold && taskarea(d, b, pos, radius))
        {
            vec in = vec(pos).sub(getbottom(d));
            leaving = in.magnitude2() > radius*0.5f && side.dot2(in) < 0;
        }
        if(leaving || !safeway(d, side, d->radius*4, true))
        {
            d->ai->strafedir = -d->ai->strafedir;
            return;
        }
        d->strafe = d->ai->strafedir;
    }

    static void keeprange(gameent *d, aistate &b, gameent *e, bool alt)
    { // chasing this enemy at range, step in or back towards the distance the bot likes within its weapon's reach, but not off ledges
        if(d->ai->dontmove || b.type != AI_S_PURSUE || b.targtype != AI_T_ACTOR || b.target != e->clientnum) return;
        float rangemin = weapmindist(d->weapselect, alt), rangemax = weapmaxdist(d->weapselect, alt);
        if(rangemax <= rangemin) return;
        float like = d->ai->fightstand && d->ai->fightenemy == e->clientnum ? A(d->actortype, airangemin) : trait(d, AI_P_RANGE, A(d->actortype, airangemin), A(d->actortype, airangemax)), // standing its ground, it closes to the near end of what it likes
              want = rangemin + (rangemax - rangemin)*like*(1 - revenge(d, e)*hothead(d)), dist = d->o.dist(e->o);
        int move = dist > want*1.2f ? 1 : (dist < want*0.8f ? -1 : 0);
        if(move)
        {
            vec dir;
            vecfromyawpitch(d->yaw, 0, move, 0, dir);
            if(!safeway(d, dir, d->radius*4, true)) move = 0;
        }
        d->move = move;
    }

    static int reactdelay(gameent *d)
    { // how long the bot takes to start turning to something new, give or take a quarter
        if(d->skill > 100) return 0;
        int base = int(skillrange(d, A(d->actortype, aireactslow), A(d->actortype, aireactfast)));
        return base*3/4 + rnd(base/2 + 1);
    }

    static void turn(gameent *d, float yaw, float pitch, float speed, int tracking)
    { // turn the view like a hand on a mouse: quickly at first, easing in, overshooting a little at low skill, and matching the sweep of a tracked enemy, off by as much as its last correction was
        fixrange(yaw, pitch);
        if(d->skill > 100)
        {
            d->yaw = yaw;
            d->pitch = pitch;
            loopk(2) d->ai->turnvel[k] = d->ai->trackvel[k] = 0;
            d->ai->trackenemy = -1;
            return;
        }

        int elapsed = lastmillis - d->ai->lastrun;
        float top = skillrange(d, A(d->actortype, aiturnslow), A(d->actortype, aiturnfast)),
              settle = max(skillrange(d, A(d->actortype, aiturnsettleslow), A(d->actortype, aiturnsettlefast)), 1.f)/1000.f,
              damp = skillrange(d, A(d->actortype, aiturndampslow), A(d->actortype, aiturndampfast)),
              track = skillrange(d, A(d->actortype, aiturntrackslow), A(d->actortype, aiturntrackfast)),
              flick = trait(d, AI_P_FLICK, A(d->actortype, aiflickmin), A(d->actortype, aiflickmax)) - 0.5f; // flickers settle faster, overshoot more and follow less
        settle *= (1 - flick*0.6f)*stress(d);
        damp *= 1 - flick*0.3f;
        track = min(track*(1 - flick*0.3f), 1.f);
        float freq = 4.74f/settle, // a critically damped turn is within 5% after this long
              targ[2] = { yaw, pitch }, view[2] = { d->yaw, d->pitch },
              scale[2] = { A(d->actortype, aiyawscale), A(d->actortype, aipitchscale) };

        loopk(2)
        { // how fast the tracked enemy sweeps across the view, smoothed over a tenth of a second
            float diff = targ[k] - d->ai->tracklast[k];
            if(!k) diff -= 360*floorf((diff + 180)/360);
            if(tracking >= 0 && tracking == d->ai->trackenemy && elapsed > 0)
                d->ai->trackvel[k] += (clamp(diff*1000/elapsed, -top*scale[k], top*scale[k]) - d->ai->trackvel[k])*min(elapsed/100.f, 1.f);
            else d->ai->trackvel[k] = 0;
            d->ai->tracklast[k] = targ[k];
        }
        d->ai->trackenemy = tracking;

        const float step = 0.002f;
        float left = min(d->ai->turnleft + max(elapsed, 0)/1000.f*speed, 0.25f);
        for(; left >= step; left -= step) loopk(2)
        {
            float off = targ[k] + (tracking >= 0 ? d->ai->aimmiss[k] : 0.f) - view[k], w = min(freq*scale[k], 0.5f/step), cap = top*scale[k]; // no stiffer than the step can follow, whatever the settings
            if(!k) off -= 360*floorf((off + 180)/360);
            float &vel = d->ai->turnvel[k], drag = 2*damp*w*step;
            vel = clamp((vel + (w*w*off + 2*damp*w*d->ai->trackvel[k]*track)*step)/(1 + drag), -cap, cap); // damping taken implicitly so it can't overshoot itself
            view[k] += vel*step;
            if(k && fabs(view[k]) >= 89.9f)
            {
                view[k] = clamp(view[k], -89.9f, 89.9f);
                vel = 0;
            }
        }
        d->ai->turnleft = left;
        d->yaw = view[0];
        d->pitch = view[1];
        fixrange(d->yaw, d->pitch);
    }

    enum { AI_L_NONE = 0, AI_L_AHEAD, AI_L_SCAN, AI_L_GLANCE };


    static float eyeheight(gameent *d) { return max(d->o.z - getbottom(d).z, 0.f); }

    static bool lookahead(gameent *d, vec &pos)
    { // the furthest of the next waypoints on the route the bot can see, up to ailookahead along it, at eye height
        vec bottom = getbottom(d), hit;
        float eye = eyeheight(d);
        bool found = false;
        loopvrev(d->ai->route)
        {
            int n = d->ai->route[i];
            if(!iswaypoint(n)) continue;
            float dist = waypoints[n].o.dist(bottom);
            if(dist < CLOSEDIST/2) continue; // too close to give a steady direction
            vec o = vec(waypoints[n].o).add(vec(0, 0, eye));
            if(found && !raycubelos(d->o, o, hit)) break;
            pos = o;
            found = true;
            if(dist >= A(d->actortype, ailookahead)) break;
        }
        return found;
    }

    static bool scanspot(gameent *d, vec &pos, float centre, float spread)
    { // somewhere worth watching: a far waypoint in sight, within spread degrees of centre and away from where the bot already looks
        static vector<int> found;
        found.setsize(0);
        vec bottom = getbottom(d), hit;
        float eye = eyeheight(d), best = 0;
        findwaypointswithin(bottom, CLOSEDIST*2, min(d->ai->views[2], SIGHTMAX), found);
        bool got = false;
        for(int tries = min(found.length(), 16); tries > 0; tries--)
        {
            int n = found.removeunordered(rnd(found.length()));
            vec o = vec(waypoints[n].o).add(vec(0, 0, eye));
            float yaw, pitch;
            game::getyawpitch(d->o, o, yaw, pitch);
            if(fabs(yawdiff(yaw, centre)) > spread || fabs(yawdiff(yaw, d->yaw)) < 30 || !raycubelos(d->o, o, hit)) continue;
            float score = o.dist(d->o)*(0.5f + rnd(101)/200.f); // further is a longer sightline, more likely to bring an enemy
            if(got && score <= best) continue;
            pos = o;
            best = score;
            got = true;
        }
        return got;
    }

    static void setalert(gameent *d, const vec &pos, bool hurt)
    { // a new alert takes a moment to react to, while one still fresh just moves
        if(!d->ai->alertlast || lastmillis - d->ai->alertlast >= A(d->actortype, aialerttime)) d->ai->alertmillis = lastmillis + reactdelay(d);
        else if(d->ai->alerthurt && !hurt) return; // a hit matters more than a noise
        d->ai->alertpos = pos;
        d->ai->alertlast = lastmillis;
        d->ai->alerthurt = hurt ? 1 : 0;
    }

    static void listen(gameent *d)
    { // notice a hit from an enemy, or failing that the closest enemy gunfire or movement within earshot
        int since = d->ai->alertcheck;
        d->ai->alertcheck = lastmillis;
        if(!since) return;
        if(d->lastpain > since)
        {
            gameent *e = game::getclient(d->lastattacker);
            if(e && e != d && !isfriendly(d, e))
            {
                know(d, e, e->feetpos());
                setalert(d, e->o, true);
                return;
            }
        }
        float range = A(d->actortype, aihearrange)*(0.5f + clamp(d->skill, 0, 100)/200.f), best = range*range;
        gameent *e = NULL, *heard = NULL;
        int numdyns = game::numdynents();
        loopi(numdyns) if((e = (gameent *)game::iterdynents(i)))
        {
            if(e == d || !e->isalive() || isfriendly(d, e)) continue;
            int noise = e->lastshoot;
            loopk(IM_T_MAX) noise = max(noise, e->impulsetime[k]);
            if(noise <= since) continue;
            float dist = e->o.squaredist(d->o);
            if(dist >= best) continue;
            best = dist;
            heard = e;
        }
        if(heard)
        {
            know(d, heard, heard->feetpos());
            setalert(d, heard->o, false);
        }
    }

    static void lookaround(gameent *d, aistate &b, float &yaw, float &pitch)
    { // where a bot looks when it isn't aiming: at an alert or where it last saw an enemy, along its route with the odd glance aside, or around while it stands or defends
        float rise = 0;
        if(climbing(d, rise))
        { // looking down lets go of a ladder, so look up it to climb, and just above level to climb down or step off
            yaw = climbreach(d) > 1 ? d->ai->targyaw : d->yaw;
            pitch = rise >= JUMPMIN ? aiclimbup : aiclimbhold;
            return;
        }
        vec pos;
        bool haspos = false, mover = A(d->actortype, abilities)&(1<<A_A_MOVE);
        if(d->ai->alertlast && lastmillis >= d->ai->alertmillis && lastmillis - d->ai->alertlast < A(d->actortype, aialerttime))
        {
            pos = d->ai->alertpos;
            haspos = true;
        }
        else if(d->ai->seenmillis && (lastmillis - d->ai->seenmillis < A(d->actortype, aialerttime) || (b.targtype == AI_T_COVER && aggression(d) >= 0.5f))) // the aggressive in cover hold the corner
        {
            gameent *e = game::getclient(d->ai->seenenemy);
            if(e && e->isalive())
            {
                pos = holdpos(d);
                haspos = true;
            }
        }
        if(!haspos)
        {
            if(!mover)
            { // those that can't move keep looking where they are
                yaw = d->yaw;
                pitch = d->pitch;
                return;
            }
            float skill = clamp(d->skill, 0, 100)/100.f, watch = trait(d, AI_P_WATCH, A(d->actortype, aiwatchmin), A(d->actortype, aiwatchmax));
            if(d->ai->dontmove || b.type == AI_S_DEFEND)
            { // watch the far sightlines, which is where enemies come from
                if(d->ai->lookkind != AI_L_SCAN || lastmillis >= d->ai->lookuntil)
                {
                    if(!scanspot(d, d->ai->lookpos, d->yaw, 180))
                        d->ai->lookpos = vec((d->yaw + 90 + rnd(181))*RAD, 0.f).mul(CLOSEDIST*4).add(d->o);
                    d->ai->lookkind = AI_L_SCAN;
                    d->ai->lookuntil = lastmillis + int(A(d->actortype, ailookscan)*patience(d)*(1.25f - skill*0.5f)*(0.5f + rnd(101)/100.f)/max(watch, 0.01f));
                }
            }
            else if(d->ai->lookkind != AI_L_GLANCE || lastmillis >= d->ai->lookuntil)
            { // look ahead along the route, glancing aside now and then, more often the more skilled
                int every = int((A(d->actortype, aiglanceslow) + (A(d->actortype, aiglancefast) - A(d->actortype, aiglanceslow))*skill)/max(watch, 0.01f));
                bool glance = false;
                if(every > 0)
                {
                    if(!d->ai->glancemillis) d->ai->glancemillis = lastmillis + every/2 + rnd(every + 1);
                    else if(lastmillis >= d->ai->glancemillis)
                    {
                        d->ai->glancemillis = lastmillis + every/2 + rnd(every + 1);
                        glance = scanspot(d, d->ai->lookpos, d->ai->targyaw, 100);
                    }
                }
                if(glance)
                {
                    d->ai->lookkind = AI_L_GLANCE;
                    d->ai->lookuntil = lastmillis + A(d->actortype, aiglancetime)*3/4 + rnd(A(d->actortype, aiglancetime)/2 + 1);
                }
                else if(d->ai->lookkind != AI_L_AHEAD || lastmillis - d->ai->lookmillis >= 100)
                {
                    if(!lookahead(d, d->ai->lookpos)) d->ai->lookpos = vec(d->ai->targyaw*RAD, 0.f).mul(CLOSEDIST*2).add(d->o);
                    d->ai->lookkind = AI_L_AHEAD;
                    d->ai->lookmillis = lastmillis;
                }
            }
            pos = d->ai->lookpos;
        }
        game::getyawpitch(d->o, pos, yaw, pitch);
    }

    static bool dropkickat(gameent *d, gameent *e)
    { // whether this enemy is starting a dropkick or in the air with one, coming this way
        if((e->dropkick != DROPKICK_WINDUP && !e->dropkicking()) || d->o.dist(e->o) > A(e->actortype, dropkickrange)*2 || !cansee(d, d->o, e->o)) return false;
        float yaw, pitch;
        game::getyawpitch(e->o, d->center(), yaw, pitch);
        return fabs(yawdiff(yaw, e->yaw)) <= dropkickangle;
    }

    static bool shotat(gameent *d)
    { // hurt by an enemy just now, or an enemy in sight is firing with its aim on the actor
        if(d->lastpain && lastmillis - d->lastpain <= ailookpaintime)
        {
            gameent *e = game::getclient(d->lastattacker);
            if(e && e != d && !isfriendly(d, e)) return true;
        }
        gameent *e = NULL;
        int numdyns = game::numdynents();
        loopi(numdyns) if((e = (gameent *)game::iterdynents(i)))
        {
            if(e != d && e->isalive() && !isfriendly(d, e) && dropkickat(d, e)) return true;
            if(e == d || !e->isalive() || isfriendly(d, e) || !e->lastshoot || lastmillis - e->lastshoot > ailookshottime || !cansee(d, d->o, e->o)) continue;
            float yaw, pitch;
            game::getyawpitch(e->o, d->center(), yaw, pitch);
            float offyaw = yaw - e->yaw;
            offyaw -= 360*floorf((offyaw + 180)/360);
            if(fabs(offyaw) <= A(d->actortype, aidodgeangle) && fabs(pitch - e->pitch) <= A(d->actortype, aidodgeangle)) return true;
        }
        return false;
    }

    static void dodge(gameent *d, aistate &b, gameent *e, bool alt)
    { // dash aside a moment after being shot at, or dash to close or open the distance the weapon wants, the skilled more often, and only where it lands safely
        int every = int(skillrange(d, A(d->actortype, aidodgeslow), A(d->actortype, aidodgefast))/agility(d));
        if(every <= 0 || lastmillis < d->ai->dodgemillis || d->physstate < PHYS_SLOPE || d->hasparkour() || !d->canimpulse(IM_T_DASH)) return;
        bool aside = false;
        if(shotat(d))
        {
            if(!d->ai->dodgeat)
            {
                d->ai->dodgeat = lastmillis + reactdelay(d);
                d->ai->dodgeblunder = blunders(d);
                if(d->skill < 100 && d->canimpulse(IM_T_JUMP) && rnd(1000) < int(A(d->actortype, aipanic)*(100 - d->skill)*10))
                    d->ai->panicmillis = lastmillis; // the less skilled jump in panic, pressed once jumpto has had its say
            }
            aside = lastmillis >= d->ai->dodgeat;
        }
        else d->ai->dodgeat = 0;
        vec taskpos;
        float taskradius = 0;
        if(taskarea(d, b, taskpos, taskradius) && getbottom(d).dist(taskpos) <= taskradius + CLOSEDIST && (!aside || getbottom(d).dist(taskpos) > taskradius*0.5f))
        {
            d->ai->dodgeat = 0; // a dodge put off now isn't owed once it's well inside
            return; // on a task it only dodges a shot, and only well inside the area so the dash keeps it there
        }
        if(!aside)
        { // too far for the weapon and moving in, or too close and backing off
            float dist = d->o.dist(e->o), rangemin = weapmindist(d->weapselect, alt), rangemax = weapmaxdist(d->weapselect, alt);
            if(!((dist > rangemax && d->move > 0) || (dist < rangemin && d->move < 0)) || !safedash(d, d->move, d->strafe)) return;
        }
        else
        { // to whichever side lands safely, unless too shaken to look; with neither, it looks again next time
            int side = d->strafe ? d->strafe : (rnd(2) ? 1 : -1);
            if(!d->ai->dodgeblunder && !safedash(d, 0, side))
            {
                side = -side;
                if(!safedash(d, 0, side)) return;
            }
            d->strafe = side;
            d->move = 0;
        }
        d->action[AC_SPECIAL] = true;
        d->ai->dodgeat = 0;
        d->ai->dodgemillis = lastmillis + every/2 + rnd(every + 1);
    }


    static void steer(gameent *d)
    { // head for a point further along the route when the floor there is level, clear and solid, cutting corners instead of zigzagging between waypoints
        float reach = A(d->actortype, aisteer);
        if(reach <= 0 || physics::movepitch(d) || physics::onladder(d) || d->blocked) return;
        int k = d->ai->route.find(d->ai->targnode);
        if(k <= 0) return; // at the end, or avoiding someone in the way
        if(d->ai->steernode == d->ai->targnode && d->ai->steerlen == d->ai->route.length() && d->ai->steerdest == d->ai->route[0] && lastmillis - d->ai->steermillis < aisteertime)
        { // the rays are costly, so keep the last answer for a moment while the route stays the same
            if(d->ai->steered) d->ai->spot = d->ai->steerpos;
            return;
        }
        d->ai->steernode = d->ai->targnode;
        d->ai->steerlen = d->ai->route.length();
        d->ai->steerdest = d->ai->route[0];
        d->ai->steermillis = lastmillis;
        d->ai->steered = 0;
        vec feet = getbottom(d), knee(0, 0, JUMPMIN + 1), waist(0, 0, d->height/2), hit;
        for(int i = k - 1; i >= 0; i--)
        {
            if(!iswaypoint(d->ai->route[i])) break;
            const vec &o = waypoints[d->ai->route[i]].o;
            if(fabs(o.z - feet.z) >= JUMPMIN || o.dist(feet) > reach) break; // jumps and drops keep to their waypoints
            vec side = vec(o).sub(feet);
            side.z = 0;
            if(side.iszero()) continue;
            side = vec(-side.y, side.x, 0).normalize().mul(d->radius); // check along both sides of the actor's body, not only its middle
            if(!raycubelos(vec(feet).add(knee).add(side), vec(o).add(knee).add(side), hit) || !raycubelos(vec(feet).add(knee).sub(side), vec(o).add(knee).sub(side), hit) ||
               !raycubelos(vec(feet).add(waist), vec(o).add(waist), hit)) break;
            vec way = vec(o).sub(feet);
            float dist = way.magnitude();
            if(!safealong(vec(feet).add(knee), way.div(dist), dist, AISTEERDROP)) break; // no floor, or something deadly, along the way
            d->ai->spot = d->ai->steerpos = o;
            d->ai->steered = 1;
        }
    }

    bool hasrange(gameent *d, gameent *e, int weap)
    {
        if(!targetable(d, e)) return false;
        loopk(2)
        {
            float dist = e->o.squaredist(d->o);
            if(weapfights(weap, k!=0) && weaprange(d, weap, k!=0, dist)) return true;
        }
        return false;
    }

    static bool kickreach(gameent *d, gameent *e)
    { // next to this enemy and facing them, so a hop towards them can land a kick
        float r = d->radius + e->radius + MINWPDIST;
        if(fabs(d->o.x - e->o.x) > r || fabs(d->o.y - e->o.y) > r || fabs(d->feetpos().z - e->feetpos().z) > e->height*0.5f) return false;
        float yaw, pitch;
        game::getyawpitch(d->o, e->o, yaw, pitch);
        return fabs(yawdiff(yaw, d->yaw)) <= 45;
    }

    static void kick(gameent *d, aistate &b, gameent *e)
    { // hop up at an enemy it's touching and kick them, as a kick only works in the air
        if(d->ai->kickmillis)
        {
            bool grounded = d->physstate >= PHYS_SLOPE;
            int since = lastmillis - d->ai->kickmillis;
            if(!e || e->clientnum != d->ai->kickenemy || since > (grounded ? aikickpress : aikicktime))
            {
                d->ai->kickmillis = 0;
                d->ai->kickcheck = lastmillis + int(skillrange(d, A(d->actortype, aikickslow), A(d->actortype, aikickfast))); // missed, so it doesn't keep hopping at them
                return;
            }
            d->move = 1; // into them
            d->strafe = 0;
            if(grounded)
            {
                if(!d->action[AC_JUMP]) d->actiontime[AC_JUMP] = lastmillis;
                d->action[AC_JUMP] = true;
            }
            else if(kickready(d) && kickfree(d) && kicktarget(d) == e)
            {
                d->action[AC_SPECIAL] = true;
                d->ai->lastmelee = lastmillis;
                d->ai->kickmillis = 0;
            }
            return;
        }

        if(!e || A(d->actortype, aikick) <= 0 || b.type == AI_S_OVERRIDE || lastmillis < d->ai->kickcheck || lastmillis < d->ai->reactmillis) return;
        if(d->physstate < PHYS_SLOPE || d->action[AC_SPECIAL] || d->hasparkour() || physics::onladder(d) || physics::liquidcheck(d)) return;
        if(armedradius(e) > 0 || !kickreach(d, e) || !kickready(d) || !d->canimpulse(IM_T_JUMP)) return;
        d->ai->kickcheck = lastmillis + reactdelay(d); // thinks of it once in a while rather than every frame

        int weap = d->weapselect;
        bool useless = !isweap(weap) || d->weapammo[weap][W_A_CLIP] <= 0 || d->weapstate[weap] == W_S_RELOAD || !hasrange(d, e, weap); // empty, reloading or too close for its own blast
        float chance = A(d->actortype, aikick)*skillrange(d, aikickunskilled, 1)*(0.5f + (useless ? 1.f : 0.f) + boldness(d, e));
        if(rnd(1000) >= int(chance*1000)) return;

        vec dir(d->yaw*RAD, 0.f);
        if(!safeway(d, dir, aidashreach, false)) return; // it may carry on past them
        d->ai->kickmillis = max(lastmillis, 1);
        d->ai->kickenemy = e->clientnum;
        d->move = 1;
        d->strafe = 0;
        d->action[AC_JUMP] = true;
        d->actiontime[AC_JUMP] = lastmillis;
    }

    static int findcover(gameent *d, gameent *e)
    { // the nearest waypoint within reach the enemy can't see, favouring those away from them
        static vector<int> found;
        found.setsize(0);
        vec bottom = getbottom(d), away = vec(bottom).sub(e->feetpos()), hit;
        away.z = 0;
        if(away.iszero()) vecfromyawpitch(d->yaw + 180, 0, 1, 0, away);
        away.normalize();
        float eye = eyeheight(d), bestscore = 0;
        findwaypointswithin(bottom, CLOSEDIST/2, A(d->actortype, aicoverrange), found);
        int best = -1;
        loopv(found)
        {
            const vec &o = waypoints[found[i]].o;
            vec dir = vec(o).sub(bottom);
            float score = dir.magnitude()*(2 - dir.normalize().dot(away));
            if(best >= 0 && score >= bestscore) continue;
            if(raycubelos(e->o, vec(o).add(vec(0, 0, eye)), hit)) continue; // they'd see it there
            best = found[i];
            bestscore = score;
        }
        return best;
    }

    static void retreat(gameent *d, aistate &b, gameent *e, bool outranged)
    { // when hurt and losing to the enemy in sight, or hurt or cautious and unable to reach them, break away to cover or stand and fight, by a roll on aggression once per fight
        if(m_insta(game::gamemode, game::mutators) || A(d->actortype, aicoverrange) <= 0 || !(A(d->actortype, abilities)&(1<<A_A_MOVE)) || A(d->actortype, abilities)&(1<<A_A_KAMIKAZE)) return;
        if(b.targtype == AI_T_AFFINITY || b.targtype == AI_T_COVER || b.targtype == AI_T_WATER || b.type == AI_S_OVERRIDE || physics::hasaffinity(d)) return; // objectives, orders and water come first
        if(d->ai->covernode >= 0 || (d->ai->coverlast && lastmillis - d->ai->coverlast < A(d->actortype, aicovertime)*patience(d))) return;
        if(d->ai->covertry && lastmillis - d->ai->covertry < aicoverretry) return; // the search is costly, so not every frame
        int hp = d->gethealth(game::gamemode, game::mutators);
        bool losing = d->health <= hp*A(d->actortype, airetreathealth)*clamp(d->skill, 0, 100)/100.f && e->health > d->health;
        if(!losing && (!outranged || b.owner >= 0 || (d->health > hp/2 && boldness(d, e) >= 0.25f))) return;
        if(d->ai->fightenemy != e->clientnum)
        { // once per fight, the cautious break away and the aggressive stand their ground
            d->ai->fightenemy = e->clientnum;
            d->ai->fightstand = rnd(1000) < int(boldness(d, e)*1000) ? 1 : 0;
        }
        if(d->ai->fightstand) return;
        d->ai->covertry = lastmillis;
        int n = findcover(d, e);
        if(n < 0) return; // nowhere to go, so fight on
        d->ai->covernode = n;
        d->ai->coverlast = lastmillis;
    }

    static bool toolreach(gameent *d, int weap, bool alt, const vec &pos)
    { // within a tool action's reach, minding its own blast only when that would hurt the bot
        if(W2(weap, extinguish, alt) && isliquid(d->inmaterial&MATF_VOLUME)) return false;
        float dist = d->o.squaredist(pos), maxdist = weapmaxdist(weap, alt);
        if(dist > maxdist*maxdist) return false;
        if(G(damageself) && WF(false, weap, damageself, alt)*G(damageselfscale) != 0 && dist < weapmindist(weap, alt)*weapmindist(weap, alt)) return false;
        return true;
    }

    static vec toolaim(gameent *d, gameent *e, int weap, bool alt)
    { // where a tool action meets someone, at their feet when its blast is wider than they are tall, where they will be when it gets there
        vec pos = WX(false, weap, radial, alt, game::gamemode, game::mutators, 1.f) > e->height && e->physstate >= PHYS_SLOPE ? e->feetpos() : e->center();
        float speed = weapflight(weap, alt, weaprelease(weap, alt));
        if(speed > 0) pos.add(vec(e->vel).mul(min(d->o.dist(pos)/speed, aileadmax)));
        return pos;
    }

    static bool toolsafe(gameent *e, const vec &dir)
    { // whether someone shoved this way keeps to the floor
        return safealong(getbottom(e).addz(JUMPMIN), dir, aishovereach);
    }

    static float projblast(projent *p)
    { // how far a projectile's explosion reaches
        return max(WX(WK(p->flags), p->weap, radial, WS(p->flags), game::gamemode, game::mutators, p->curscale), p->radius);
    }

    static vec toolintercept(gameent *d, projent *p, int weap, bool alt, float &secs)
    { // where a tool action meets a projectile in flight, solved as a lead on a moving target, and how soon
        float speed = weapflight(weap, alt, weaprelease(weap, alt));
        secs = 0;
        if(speed <= 0) return p->o;
        vec off = vec(p->o).sub(d->o);
        secs = min(off.magnitude()/speed, aileadmax);
        loopi(aileadsolve) secs = min(vec(p->vel).mul(secs).add(off).magnitude()/speed, aileadmax);
        return vec(p->vel).mul(secs).add(p->o);
    }

    static bool toolfind(gameent *d, aistate &b, int kind, int weap, bool alt, vec &at, int &key)
    { // a purpose for this tool action now, where to aim it and who or what it is for
        if(!(A(d->actortype, abilities)&(1<<(alt ? A_A_SECONDARY : A_A_PRIMARY)))) return false;
        if(kind != AI_U_STICKY && !weaptool(weap, alt)) return false; // setting off a stuck explosive is for any action that hits shots
        int collide = WF(false, weap, collide, alt);
        switch(kind)
        {
            case AI_U_CLEAR:
            { // an enemy projectile coming at the bot or a team mate beside it, seen early enough to meet it in reach, the soonest to arrive
                if(!(collide&IMPACT_SHOTS) || (W2(weap, extinguish, alt) && isliquid(d->inmaterial&MATF_VOLUME))) return false;
                float blast = WX(false, weap, radial, alt, game::gamemode, game::mutators, 1.f), maxdist = weapmaxdist(weap, alt), best = -1;
                int numdyns = game::numdynents(1), numcheck = game::numdynents();
                loopi(numdyns)
                {
                    dynent *n = game::iterdynents(i, 1);
                    if(!n || !projent::is(n)) continue;
                    projent *p = (projent *)n;
                    if(p->projtype != PROJ_SHOT || p->state == CS_DEAD || p->stuck || !(p->projcollide&COLLIDE_PROJ) || !p->owner || isfriendly(d, p->owner) || !isweap(p->weap)) continue;
                    float pspeed = p->vel.magnitude(), r = projblast(p), soonest = -1;
                    if(pspeed < 1 || d->o.dist(p->o) > maxdist + pspeed*aiclearahead) continue; // not here soon enough to matter
                    loopj(numcheck)
                    {
                        gameent *t = (gameent *)game::iterdynents(j);
                        if(!t || !t->isalive() || (t != d && (!isfriendly(d, t) || physics::isghost(t, p->owner, true) || t->o.dist(d->o) > blast + t->radius))) continue;
                        vec rel = vec(t->center()).sub(p->o);
                        float secs = rel.dot(p->vel)/(pspeed*pspeed);
                        if(secs <= 0 || secs > aiclearahead || (soonest >= 0 && secs >= soonest)) continue;
                        if(vec(p->vel).mul(secs).add(p->o).dist(t->center()) > r + t->radius + t->height*0.5f) continue; // passing by
                        soonest = secs;
                    }
                    if(soonest < 0 || (best >= 0 && soonest >= best)) continue;
                    float meetsecs = 0;
                    vec meet = toolintercept(d, p, weap, alt, meetsecs);
                    if(meetsecs >= soonest) continue; // it gets there first
                    if(!toolreach(d, weap, alt, meet) && d->o.squaredist(meet) <= maxdist*maxdist) continue; // too close to meet without hurting itself
                    if(!cansee(d, d->o, p->o)) continue;
                    best = soonest;
                    at = meet;
                    key = p->seqid;
                }
                return best >= 0;
            }
            case AI_U_STICKY:
            { // an enemy explosive stuck to the world in sight, set off while none of the bot's side is in its blast or the shot's, mid fight only when it catches an enemy, the nearest
                if(!(collide&IMPACT_SHOTS) || weap >= W_ITEM || W2(weap, cooked, alt)&W_C_ZOOM || weapholds(weap, alt)) return false; // a plain shot, not a thrown or super weapon or one that must zoom or charge
                float own = WX(false, weap, radial, alt, game::gamemode, game::mutators, 1.f);
                gameent *foe = d->ai->enemy >= 0 ? game::getclient(d->ai->enemy) : NULL;
                bool fighting = foe && foe->isalive() && d->ai->enemyseen && lastmillis - d->ai->enemyseen < aitoolwait;
                float bestdist = -1;
                int numdyns = game::numdynents(1), numcheck = game::numdynents();
                loopi(numdyns)
                {
                    dynent *n = game::iterdynents(i, 1);
                    if(!n || !projent::is(n)) continue;
                    projent *p = (projent *)n;
                    if(p->projtype != PROJ_SHOT || p->state == CS_DEAD || !p->stuck || p->stick || !(p->projcollide&COLLIDE_PROJ) || !p->owner || isfriendly(d, p->owner) || !isweap(p->weap)) continue;
                    float dist = d->o.dist(p->o);
                    if((bestdist >= 0 && dist >= bestdist) || !toolreach(d, weap, alt, p->o)) continue;
                    float r = projblast(p), safe = max(r, own)*aistickysafe;
                    bool unsafe = false, catches = false;
                    loopj(numcheck)
                    {
                        gameent *t = (gameent *)game::iterdynents(j);
                        if(!t || !t->isalive() || t->actortype >= A_ENVIRONMENT) continue;
                        float tdist = closestpointcylinder(p->o, t->feetpos(), vec(t->o).addz(t->aboveeye), t->radius).dist(p->o);
                        if(t == d || isfriendly(d, t))
                        {
                            if(tdist <= safe && (!physics::isghost(t, p->owner, true) || (own > 0 && t != d && !physics::isghost(t, d, true)))) unsafe = true;
                        }
                        else if(tdist <= r && !physics::isghost(t, p->owner, true)) catches = true;
                        if(unsafe) break;
                    }
                    if(unsafe || (fighting && !catches) || !cansee(d, d->o, p->o)) continue;
                    bestdist = dist;
                    at = p->o;
                    key = p->seqid;
                }
                return bestdist >= 0;
            }
            case AI_U_DOUSESELF:
            { // its own burning and the like, put out by bouncing the action back at itself off the floor, or off a wall close by in the air
                if(!undoes(d, weap, alt) || !(collide&COLLIDE_OWNER) || !(collide&BOUNCE_GEOM)) return false;
                key = d->clientnum;
                if(d->physstate >= PHYS_SLOPE)
                {
                    at = d->feetpos();
                    return true;
                }
                vec center = d->center();
                float bestdist = aidousewall;
                bool found = false;
                loopi(8)
                {
                    vec dir;
                    vecfromyawpitch(d->yaw + i*45, 0, 1, 0, dir);
                    float dist = raycube(center, dir, aidousewall, RAY_CLIPMAT);
                    if(dist >= bestdist || !safealong(getbottom(d).addz(JUMPMIN), vec(dir).neg(), aishovereach)) continue; // pushed off the wall, it lands safely
                    bestdist = dist;
                    at = dir.mul(dist).add(center);
                    found = true;
                }
                return found;
            }
            case AI_U_SHOVE: case AI_U_OBJECTIVE:
            { // an enemy in sight with a drop or something deadly behind them, or holding or carrying the objective, the closest
                if(WF(false, weap, hitpush, alt) <= 0) return false;
                vec taskpos;
                float taskradius = 0, bestdist = -1;
                bool task = kind == AI_U_OBJECTIVE && taskarea(d, b, taskpos, taskradius);
                gameent *e = NULL;
                int numdyns = game::numdynents();
                loopi(numdyns) if((e = (gameent *)game::iterdynents(i)))
                {
                    if(!targetable(d, e, true) || physics::isghost(e, d, true) || !toolreach(d, weap, alt, e->o) || !cansee(d, d->o, e->o)) continue;
                    float dist = d->o.dist(e->o);
                    if(bestdist >= 0 && dist >= bestdist) continue;
                    if(kind == AI_U_OBJECTIVE)
                    {
                        if(!physics::hasaffinity(e) && (!task || getbottom(e).dist(taskpos) > taskradius)) continue;
                    }
                    else
                    {
                        vec dir = vec(e->o).sub(d->o);
                        dir.z = 0;
                        if(dir.iszero() || toolsafe(e, dir.normalize())) continue;
                    }
                    bestdist = dist;
                    at = toolaim(d, e, weap, alt);
                    key = e->clientnum;
                }
                return bestdist >= 0;
            }
            case AI_U_DOUSE:
            { // a team mate it would help, in sight, not in a close fight and clear of edges along the push, the closest
                float bestdist = -1;
                gameent *f = NULL, *g = NULL;
                int numdyns = game::numdynents();
                loopi(numdyns) if((f = (gameent *)game::iterdynents(i)))
                {
                    if(f == d || !f->isalive() || !isfriendly(d, f) || !undoes(f, weap, alt) || (physics::isghost(f, d, true) && !physics::douses(f, d, weap, alt ? HIT_ALT : 0)) || !toolreach(d, weap, alt, f->o) || !cansee(d, d->o, f->o)) continue; // only those its shots reach
                    float dist = d->o.dist(f->o);
                    if(bestdist >= 0 && dist >= bestdist) continue;
                    bool close = false, pushed = !physics::douses(f, d, weap, alt ? HIT_ALT : 0); // one the shot only puts out isn't shoved, so needn't be clear of a fight or an edge
                    if(pushed) loopj(numdyns) if((g = (gameent *)game::iterdynents(j)) && g->isalive() && g->actortype < A_ENVIRONMENT && !isfriendly(f, g) && g->o.dist(f->o) < CLOSEDIST)
                    {
                        close = true;
                        break;
                    }
                    if(close) continue;
                    vec dir = vec(f->o).sub(d->o);
                    dir.z = 0;
                    if(pushed && !dir.iszero() && !toolsafe(f, dir.normalize())) continue;
                    bestdist = dist;
                    at = toolaim(d, f, weap, alt);
                    key = f->clientnum;
                }
                return bestdist >= 0;
            }
            default: break;
        }
        return false;
    }

    static bool toolready(gameent *d, int weap, bool alt)
    { // whether the action can fire now, or once switched to, so the bot doesn't stand aiming a tool it can't use
        int sweap = m_weapon(d->actortype, game::gamemode, game::mutators);
        if(weap == d->weapselect) return d->canshoot(weap, alt ? HIT_ALT : 0, sweap, lastmillis, (1<<W_S_RELOAD));
        return d->hasweap(weap, sweap) && d->getammo(weap, lastmillis) >= max(W2(weap, ammosub, alt), 1);
    }

    static void plantool(gameent *d, aistate &b)
    { // a purpose for a weapon as a tool, the first that comes up, noticed after a moment and taken by the skilled more often
        if(d->ai->toolkind >= 0 || isweap(d->ai->throwweap) || d->firelocked() >= 0 || lastmillis < d->ai->toolcheck || !(A(d->actortype, abilities)&(1<<A_A_MOVE))) return;
        d->ai->toolcheck = lastmillis + aitoolcheck;
        int sweap = m_weapon(d->actortype, game::gamemode, game::mutators), kind = -1, weap = -1, key = -1;
        bool alt = false;
        vec at(0, 0, 0);
        for(int u = 0; u < AI_U_MAX && kind < 0; u++)
        {
            for(int w = 0; w < W_ALL && kind < 0; w++)
            {
                if(w != d->weapselect && (u != AI_U_DOUSESELF || !d->hasweap(w, sweap, 2))) continue; // only putting out its own burning is worth a switch
                loopk(2) if(toolready(d, w, k != 0) && toolfind(d, b, u, w, k != 0, at, key))
                {
                    kind = u;
                    weap = w;
                    alt = k != 0;
                    break;
                }
            }
        }
        if(kind < 0)
        { // nothing to do, so the next chance is a fresh one
            d->ai->toolseen = d->ai->toolskip = -1;
            return;
        }
        key = key*AI_U_MAX + kind;
        if(key == d->ai->toolskip) return; // passed up
        if(key != d->ai->toolseen)
        { // a new chance, noticed after the bot reacts to it, and missed now and then by the unskilled
            d->ai->toolseen = key;
            d->ai->toolnotice = lastmillis + reactdelay(d);
            if(d->skill <= 100 && rnd(100) >= 50 + clamp(d->skill, 0, 100)/2)
            {
                d->ai->toolskip = key;
                return;
            }
        }
        if(lastmillis < d->ai->toolnotice) return;
        d->ai->toolkind = kind;
        d->ai->toolweap = weap;
        d->ai->toolalt = alt ? 1 : 0;
        d->ai->toolkey = key;
        d->ai->toolat = at;
        d->ai->toolstart = lastmillis;
        d->ai->toolpress = 0;
    }

    static projent *toolproj(int seqid)
    { // an enemy shot a bot has a purpose for, while it lasts
        projent *p = projs::findprojseq(PROJ_SHOT, seqid);
        return p && p->state != CS_DEAD ? p : NULL;
    }

    static bool toolfollow(gameent *d, vec &at)
    { // where the purpose is now, without looking for it afresh, between the full checks
        int kind = d->ai->toolkind, key = d->ai->toolkey/AI_U_MAX, weap = d->ai->toolweap;
        bool alt = d->ai->toolalt != 0;
        switch(kind)
        {
            case AI_U_CLEAR: case AI_U_STICKY:
            {
                projent *p = toolproj(key);
                if(!p || (kind == AI_U_STICKY) != (p->stuck != 0)) return false;
                float secs = 0;
                at = kind == AI_U_STICKY ? p->o : toolintercept(d, p, weap, alt, secs);
                return true;
            }
            case AI_U_DOUSESELF:
                at = d->physstate >= PHYS_SLOPE ? d->feetpos() : d->ai->toolat;
                return true;
            default:
            {
                gameent *e = game::getclient(key);
                if(!e || !e->isalive()) return false;
                at = toolaim(d, e, weap, alt);
                return true;
            }
        }
    }

    static bool tooling(gameent *d, aistate &b, float &yaw, float &pitch, bool &firing)
    { // with the tool in hand, turn to where the purpose is and fire once the aim is there and it is in reach
        if(d->ai->toolkind < 0) return false;
        int weap = d->ai->toolweap, kind = d->ai->toolkind, key = -1;
        bool alt = d->ai->toolalt != 0, gone = false;
        vec at;
        if(!d->ai->toolpress)
        { // the full check, with its sight and floor traces, only now and then
            if(lastmillis >= d->ai->toolcheck)
            {
                d->ai->toolcheck = lastmillis + aitoolcheck;
                gone = !toolfind(d, b, kind, weap, alt, at, key) || key*AI_U_MAX + kind != d->ai->toolkey;
            }
            else gone = !toolfollow(d, at);
        }
        if(gone || (d->ai->toolpress && (d->lastshoot >= d->ai->toolpress || lastmillis - d->ai->toolpress > aitoolpress)) || lastmillis - d->ai->toolstart > aitoolwait)
        { // used, given up on, or the purpose is gone
            d->ai->toolkind = d->ai->toolweap = -1;
            d->ai->toolpress = 0;
            return false;
        }
        if(d->weapselect != weap) return false;
        if(!d->ai->toolpress) d->ai->toolat = at;
        game::getyawpitch(d->o, d->ai->toolat, yaw, pitch);
        bool projaim = kind == AI_U_CLEAR || kind == AI_U_STICKY; // a projectile is far smaller than a body
        float offyaw = yaw - d->yaw, dist = max(d->o.dist(d->ai->toolat), 1.f), blast = WX(false, weap, radial, alt, game::gamemode, game::mutators, 1.f),
              allow = projaim ? max(atan2f(blast*0.5f + W2(weap, radius, alt) + 1, dist)/RAD, 0.25f) : max(atan2f(max(blast, 1.f)*0.5f, dist)/RAD, 3.f);
        offyaw -= 360*floorf((offyaw + 180)/360);
        if(d->ai->toolpress || (fabs(offyaw) <= allow && fabs(pitch - d->pitch) <= allow && toolreach(d, weap, alt, d->ai->toolat) && d->canshoot(weap, alt ? HIT_ALT : 0, m_weapon(d->actortype, game::gamemode, game::mutators), lastmillis, (1<<W_S_RELOAD))))
        { // pressed just long enough to fire
            if(!d->ai->toolpress) d->ai->toolpress = lastmillis;
            if(lastmillis - d->ai->toolpress < 150)
            {
                int act = alt ? AC_SECONDARY : AC_PRIMARY, other = alt ? AC_PRIMARY : AC_SECONDARY;
                d->action[other] = false;
                d->action[act] = true;
                d->actiontime[act] = d->ai->toolpress;
                firing = true;
            }
        }
        return true;
    }

    static bool waterdeep(const vec &pos, float height)
    { // whether standing on this spot puts enough of a body under water to put out burning
        int mat = lookupmaterial(vec(pos).addz(height*WATERPHYS(extinguish, lookupmaterial(pos)) + 1));
        return (mat&MATF_VOLUME) == MAT_WATER;
    }

    static void seekwater(gameent *d, aistate &b)
    { // burning with no tool to put it out, head for water close enough to reach well before the burn ends, unless the objective comes first
        if(!(residuals(d)&WR(BURN)))
        {
            d->ai->waterburn = 0;
            return;
        }
        if(!d->ai->waterburn)
        { // a fresh burn, thought of after the bot reacts to it, however often the flames catch it again
            d->ai->waterburn = 1;
            d->ai->watercheck = lastmillis + reactdelay(d);
        }
        if(d->ai->waternode >= 0 || b.targtype == AI_T_WATER || b.targtype == AI_T_AFFINITY || b.type == AI_S_OVERRIDE || physics::hasaffinity(d) || ontask(d, b)) return;
        if(!(A(d->actortype, abilities)&(1<<A_A_MOVE)) || isliquid(d->inmaterial&MATF_VOLUME)) return;
        if(lastmillis < d->ai->watercheck) return;
        d->ai->watercheck = lastmillis + aiwatercheck; // the search is costly, so not every frame
        if(d->ai->toolkind == AI_U_DOUSESELF) return;
        int sweap = m_weapon(d->actortype, game::gamemode, game::mutators), key;
        vec at;
        loopi(W_ALL) if(d->hasweap(i, sweap, 2)) loopk(2) if(toolfind(d, b, AI_U_DOUSESELF, i, k != 0, at, key)) return; // its tool will do
        float left = (d->burntime - (lastmillis - d->lastres[W_R_BURN]))/1000.f, reach = max(d->speed, 1.f)*left*0.5f;
        if(reach <= MINWPDIST) return;
        static vector<int> candidates, path;
        candidates.setsize(0);
        vec bottom = getbottom(d);
        findwaypointswithin(bottom, 0, reach, candidates);
        int best = -1, tries = 0;
        float bestdist = reach;
        while(candidates.length() && tries < aiwatertries)
        { // the nearest few deep enough, by how far the way there is
            int n = -1;
            float close = 1e16f;
            loopv(candidates) if(waterdeep(waypoints[candidates[i]].o, d->height))
            {
                float dist = waypoints[candidates[i]].o.squaredist(bottom);
                if(n < 0 || dist < close)
                {
                    n = i;
                    close = dist;
                }
            }
            if(n < 0) break;
            int node = candidates.removeunordered(n);
            tries++;
            float dist = routedist(d, node, path);
            if(dist >= 0 && dist < bestdist)
            {
                best = node;
                bestdist = dist;
            }
        }
        if(best >= 0) d->ai->waternode = best;
    }

    static void planthrow(gameent *d, aistate &b, gameent *e)
    { // now and then, a grenade at an enemy at middle range or where one just went out of sight, or a mine while guarding or hiding
        int every = A(d->actortype, aithrowtime), sweap = m_weapon(d->actortype, game::gamemode, game::mutators);
        if(every <= 0 || isweap(d->ai->throwweap)) return;
        if(!d->ai->throwmillis)
        {
            d->ai->throwmillis = lastmillis + rnd(every + 1);
            return;
        }
        if(lastmillis < d->ai->throwmillis) return;
        bool fighting = e && d->ai->enemyseen && lastmillis - d->ai->enemyseen <= aithrowfighting;
        if(e && d->hasweap(W_GRENADE, sweap, 2))
        {
            bool insight = d->ai->enemyseen == lastmillis;
            vec at = insight ? e->o : holdpos(d);
            float dist = d->o.dist(at);
            if((insight || (d->ai->seenenemy == e->clientnum && lastmillis - d->ai->seenmillis <= aithrowmemory)) && dist >= weapmindist(W_GRENADE, false)*2 && weaprange(d, W_GRENADE, false, dist*dist))
            {
                d->ai->throwweap = W_GRENADE;
                d->ai->throwat = at;
                d->ai->throwstart = lastmillis;
            }
        }
        if(!isweap(d->ai->throwweap) && !fighting && d->ai->dontmove && (b.targtype == AI_T_AFFINITY || b.targtype == AI_T_COVER) && d->hasweap(W_MINE, sweap, 2))
        { // on the floor a little way towards where it watches
            vec dir = vec(d->ai->lookpos).sub(d->o);
            dir.z = 0;
            if(!dir.iszero())
            {
                d->ai->throwweap = W_MINE;
                d->ai->throwat = dir.normalize().mul(CLOSEDIST).add(getbottom(d));
                d->ai->throwstart = lastmillis;
            }
        }
        float keen = (0.5f + aggression(d))*agility(d);
        d->ai->throwmillis = lastmillis + int(every*(0.5f + rnd(101)/100.f)/max(keen, 0.1f));
    }

    static bool throwing(gameent *d, float &yaw, float &pitch, bool &firing)
    { // with the grenade or mine in hand, turn to where it goes, allowing for its drop, and throw it once the aim is there
        if(!isweap(d->ai->throwweap)) return false;
        int weap = d->ai->throwweap;
        if((d->ai->throwpress && (d->lastshoot >= d->ai->throwpress || lastmillis - d->ai->throwpress > aithrowpress)) ||
           (!d->ai->throwpress && (!d->hasweap(weap, m_weapon(d->actortype, game::gamemode, game::mutators), 2) || lastmillis - d->ai->throwstart > aithrowwait)))
        { // thrown, or given up on when it's gone from the bot or never came to hand
            d->ai->throwweap = -1;
            d->ai->throwpress = 0;
            return false;
        }
        if(d->weapselect != weap) return false;
        vec at = d->ai->throwat;
        float dist = d->o.dist(at), speed = W2(weap, speed, false), weight = WF(false, weap, weight, false);
        if(speed > 0 && weight > 0)
        {
            float secs = dist/speed;
            at.z += min(PHYS(gravity)*(weight/100.f)*0.5f*secs*secs, dist);
        }
        game::getyawpitch(d->o, at, yaw, pitch);
        float offyaw = yaw - d->yaw;
        offyaw -= 360*floorf((offyaw + 180)/360);
        if(d->ai->throwpress || (fabs(offyaw) <= 3 && fabs(pitch - d->pitch) <= 3 && d->weapstate[weap] == W_S_IDLE))
        { // hold just long enough to throw, not to cook it
            if(!d->ai->throwpress) d->ai->throwpress = lastmillis;
            if(lastmillis - d->ai->throwpress < 150)
            {
                d->action[AC_PRIMARY] = true;
                d->actiontime[AC_PRIMARY] = d->ai->throwpress;
                firing = true;
            }
        }
        return true;
    }

    static void backup(gameent *d, aistate &b)
    { // a team-minded actor not already fighting joins a team mate's fight against an enemy it can see too
        if(lastmillis < d->ai->backupmillis) return;
        d->ai->backupmillis = lastmillis + aibackupcheck + rnd(aibackupcheck + 1);
        if((d->ai->enemyseen && lastmillis - d->ai->enemyseen < aibackupbusy) || rnd(1000) >= int(teamwork(d)*1000)) return;
        gameent *f = NULL;
        int numdyns = game::numdynents();
        loopi(numdyns) if((f = (gameent *)game::iterdynents(i)) && f != d && f->isalive() && isfriendly(d, f))
        {
            gameent *e = NULL;
            if(f->ai)
            {
                if(f->ai->enemyseen && lastmillis - f->ai->enemyseen < aibackupmemory) e = game::getclient(f->ai->enemy);
            }
            else if(f->lastshoot && lastmillis - f->lastshoot < aibackupmemory)
            { // a player firing: the enemy nearest the line of their aim
                vec dir;
                vecfromyawpitch(f->yaw, f->pitch, 1, 0, dir);
                float best = 0.95f;
                gameent *g = NULL;
                loopj(numdyns) if((g = (gameent *)game::iterdynents(j)) && g->isalive() && !isfriendly(f, g))
                {
                    float dot = vec(g->o).sub(f->o).normalize().dot(dir);
                    if(dot <= best) continue;
                    best = dot;
                    e = g;
                }
            }
            if(e && targetable(d, e) && cansee(d, d->o, e->o) && violence(d, b, e, 0)) return; // takes them on where it stands, keeping to orders, cover and objectives
        }
    }

    static bool crowdedend(gameent *d)
    { // close to the end of its route with someone already standing there, so it settles where it is instead of pushing in
        if(d->ai->route.empty() || d->ai->route.length() > 3 || !iswaypoint(d->ai->route[0])) return false;
        vec end = waypoints[d->ai->route[0]].o, bottom = getbottom(d);
        float mydist = vec2(bottom).dist(vec2(end));
        if(mydist > CLOSEDIST) return false;
        bool pressed = d->blocked && !d->blockedworld;
        gameent *f = NULL;
        int numdyns = game::numdynents();
        loopi(numdyns) if((f = (gameent *)game::iterdynents(i)) && f != d && f->isalive())
        {
            vec other = getbottom(f);
            if(fabs(other.z - end.z) > f->height) continue;
            float dist = vec2(other).dist(vec2(end));
            if(dist > d->radius + f->radius || dist >= mydist) continue; // nobody on the spot, or they are further from it
            if(pressed || mydist <= (d->radius + f->radius)*3) return true;
        }
        return false;
    }

    static void fidget(gameent *d, aistate &b)
    { // waiting with nothing to do, now and then a hop, a crouch or a look at a team mate in sight, the agile more often
        int every = int(A(d->actortype, aifidgettime)/agility(d));
        bool hop = d->ai->fidgetkind == 1 && lastmillis < d->ai->fidgetuntil, duck = d->ai->fidgetkind == 2 && lastmillis < d->ai->fidgetuntil;
        if(!hop && !duck && every > 0 && d->physstate >= PHYS_SLOPE)
        {
            if(!d->ai->fidgetmillis) d->ai->fidgetmillis = lastmillis + every/2 + rnd(every + 1);
            else if(lastmillis >= d->ai->fidgetmillis)
            {
                d->ai->fidgetmillis = lastmillis + every/2 + rnd(every + 1);
                d->ai->fidgetkind = ontask(d, b) ? 2 + rnd(2) : 1 + rnd(3); // no hopping about on an objective
                d->ai->fidgetuntil = lastmillis + (d->ai->fidgetkind == 1 ? 100 : 600 + rnd(600));
                if(d->ai->fidgetkind == 3)
                { // a look at the nearest team mate in sight
                    gameent *f = NULL, *best = NULL;
                    float bestdist = 1e16f;
                    int numdyns = game::numdynents();
                    loopi(numdyns) if((f = (gameent *)game::iterdynents(i)) && f != d && f->isalive() && isfriendly(d, f) && cansee(d, d->o, f->o))
                    {
                        float dist = f->o.squaredist(d->o);
                        if(dist >= bestdist) continue;
                        bestdist = dist;
                        best = f;
                    }
                    if(best)
                    {
                        d->ai->lookpos = best->o;
                        d->ai->lookkind = AI_L_SCAN;
                        d->ai->lookuntil = d->ai->fidgetuntil;
                    }
                }
                hop = d->ai->fidgetkind == 1;
                duck = d->ai->fidgetkind == 2;
            }
        }
        if(d->action[AC_JUMP] != hop)
        {
            d->action[AC_JUMP] = hop;
            d->actiontime[AC_JUMP] = hop ? lastmillis : -lastmillis;
        }
        if(d->action[AC_CROUCH] != duck)
        {
            d->action[AC_CROUCH] = duck;
            d->actiontime[AC_CROUCH] = duck ? lastmillis : -lastmillis;
        }
    }

    static float fightreach(gameent *d, gameent *e, int weap)
    { // the furthest this weapon reaches of the actions the bot would use on an enemy at this distance, or -1 if none gets there
        float reach = -1, dist = e->o.squaredist(d->o);
        loopk(2) if(weapfights(weap, k!=0) && weaprange(d, weap, k!=0, dist) && (!k || weap != W_TRIDENT || !holdthrow(d, e))) reach = max(reach, weapmaxdist(weap, k!=0));
        return reach;
    }

    static bool judgedout(gameent *d, gameent *e)
    { // has had time to realise the weapon in hand doesn't reach this enemy
        return d->ai->outmillis && d->ai->outenemy == e->clientnum && lastmillis - d->ai->outmillis >= int(skillrange(d, A(d->actortype, aijudgeslow), A(d->actortype, aijudgefast)));
    }

    static bool canreach(gameent *d, gameent *e)
    { // whether another loadout weapon it carries reaches this enemy
        for(int w = W_OFFSET; w < W_ITEM; w++) if(w != d->weapselect && carried(d, w) && hasweap(d, w) && fightreach(d, e, w) >= 0) return true;
        return false;
    }

    static void dropkick(gameent *d, gameent *e);

    void process(gameent *d, aistate &b, bool &occupied, bool &firing, bool &wantitem)
    {
        if(d->actortype == A_HAZARD)
        {
            runhazard(d, b, occupied, firing, wantitem);
            return; // override
        }
        if(worm::is(d))
        {
            worm::steer(d);
            return;
        }

        listen(d);
        if(m_team(game::gamemode, game::mutators)) backup(d, b);
        plantool(d, b);
        seekwater(d, b);

        float frame = 1, lookyaw = d->ai->targyaw, lookpitch = d->ai->targpitch; // turning speeds up for a prize carrier, a kamikaze and haste
        bool looked = false;
        int tracking = -1;

        if(d->isfull) frame *= G(janitorfullspeed); // adjust for the change of speed
        else if(d->hasprize) frame *= A(d->actortype, speedprize);

        bool dancing = b.type == AI_S_OVERRIDE && b.overridetype == AI_O_DANCE,
            allowrnd = dancing || b.type == AI_S_WAIT || b.type == AI_S_PURSUE || b.type == AI_S_INTEREST;

        d->action[AC_SPECIAL] = d->ai->dontmove = false;

        bool fleeing = flee(d), ranged = false, foealt = false, settling = false, outranged = false, outsight = false;
        gameent *foe = NULL; // the enemy in sight being fought
        if(fleeing) d->ai->lastturn = 0; // running from a live explosive comes before anything else
        else if(b.acttype == AI_A_IDLE || !(A(d->actortype, abilities)&(1<<A_A_MOVE)))
        {
            d->ai->lastturn = 0;
            d->ai->dontmove = true;
            setspot(d, getbottom(d));
        }
        else if(hunt(d, b, allowrnd))
        {
            d->ai->lastturn = 0;
            steer(d);
            game::getyawpitch(d->o, d->ai->spot, d->ai->targyaw, d->ai->targpitch);
            if(d->ai->route.length() <= 1 && d->ai->spot.squaredist(getbottom(d)) <= MINWPDIST*MINWPDIST)
                d->ai->dontmove = true;
            else if(!ontask(d, b) && crowdedend(d))
            { // waits beside whoever stands there, and after a moment takes itself to have arrived, unless it was ordered there
                d->ai->dontmove = true;
                if(!d->ai->settlemillis) d->ai->settlemillis = lastmillis;
                else if(b.owner < 0 && lastmillis - d->ai->settlemillis >= aisettletime) d->ai->tryreset = true;
                settling = true;
            }
        }
        else if(!allowrnd)
        {
            d->ai->lastturn = 0;
            d->ai->dontmove = true;
        }
        else if(d->blocked || !d->ai->lastturn || lastmillis - d->ai->lastturn >= A(d->actortype, ailostswitch))
        { // off the waypoints, so walk back to the nearest one in sight, trying another one in sight if that doesn't get there, before giving up
            bool lost = d->ai->lastturn && !d->blocked;
            if(!d->ai->lastturn) d->ai->lostmillis = lastmillis;
            int n = lostnode(d, lost ? d->ai->lostnode : -1);
            if(!iswaypoint(n)) n = closestwaypoint(getbottom(d), SIGHTMAX, true);
            if(iswaypoint(n))
            {
                if(lost && lastmillis - d->ai->lostmillis >= A(d->actortype, ailosttime)) game::suicide(d, HIT_LOST);
                else
                {
                    d->ai->lostnode = n;
                    setspot(d, waypoints[n].o);
                }
            }
            else setspot(d, vec((d->ai->targyaw + 90 + rnd(180)) * RAD, (physics::movepitch(d) ? rnd(51) - 25 : 0) * RAD).mul(CLOSEDIST).add(getbottom(d)));

            d->ai->lastturn = lastmillis;
            game::getyawpitch(d->o, d->ai->spot, d->ai->targyaw, d->ai->targpitch);
        }
        if(!settling) d->ai->settlemillis = 0;

        if(dancing)
        {
            if(!d->ai->lastturn || lastmillis-d->ai->lastturn >= aiidleturn)
            {
                d->ai->targyaw = rnd(360);
                d->ai->targpitch = rnd(91) - 45;
                d->ai->lastturn = lastmillis;
                if(rnd(d->skill*2) >= d->skill) d->ai->spot.z += rnd(int(d->height * 3 / 2));
            }
        }
        else if(A(d->actortype, abilities)&((1<<A_A_PRIMARY)|(1<<A_A_SECONDARY)|(1<<A_A_KAMIKAZE)))
        {
            gameent *e = game::getclient(d->ai->enemy);
            if(e && !targetable(d, e))
            { // dead or gone, so no longer the enemy, instead of being fought where it was last seen
                d->ai->enemy = -1;
                d->ai->enemyseen = d->ai->enemymillis = 0;
                e = NULL;
            }
            bool shootable = false;

            if(!wantitem)
            {   // allow a random intersection to cause us to get aggressive
                shootable = e && targetable(d, e, true);

                if(!shootable || d->skill >= rnd(101) || d->ai->dontmove)
                {
                    gameent *f = game::intersectclosest(d->o, d->ai->target, d);
                    if(f)
                    {
                        if(targetable(d, f, true))
                        {
                            if(f != e && shootable && cansee(d, d->o, e->o)) f = e; // stays on the one it's fighting while they are in sight
                            if(!shootable)
                                violence(d, b, f, !d->ai->dontmove && (b.type != AI_S_DEFEND || b.targtype != AI_T_AFFINITY) && weapswing(d->weapselect, altfire(d, f)) ? 1 : 0);
                            shootable = true;
                            e = f;
                        }
                        else shootable = false; // would hit non-targetable person
                    }
                    else if((!shootable || d->ai->dontmove) && target(d, b, 0, d->ai->dontmove && (b.type != AI_S_DEFEND || b.targtype != AI_T_AFFINITY)))
                        shootable = (e = game::getclient(d->ai->enemy)) != NULL;
                }
            }

            if(e)
            {
                bool alt = altfire(d, e), insight = cansee(d, d->o, e->o), hasseen = d->ai->enemyseen && lastmillis - d->ai->enemyseen <= (d->skill * aienemymemoryskill) + aienemymemory;
                if(insight)
                { // a new enemy, or one out of sight for a while, takes a moment to react to
                    bool fresh = d->ai->reactto != e->clientnum || !d->ai->enemyseen || lastmillis - d->ai->enemyseen > A(d->actortype, aireactforget);
                    if(fresh)
                    { // quick when a known enemy shows up close to where the bot is already aiming, slow when it comes as a surprise
                        int delay = reactdelay(d);
                        vec known;
                        float ey, ep;
                        game::getyawpitch(d->o, e->o, ey, ep);
                        if(fabs(yawdiff(ey, d->yaw)) <= A(d->actortype, aireactangle) && fabs(ep - d->pitch) <= A(d->actortype, aireactangle) && knows(d, e, known))
                            delay = int(delay*A(d->actortype, aireactexpect));
                        d->ai->reactto = e->clientnum;
                        d->ai->reactmillis = lastmillis + delay;
                        if(d->ai->fightenemy == e->clientnum) d->ai->fightenemy = -1; // a new fight, so a fresh choice to stand or break away
                    }
                    observe(d, e, fresh || d->ai->seenenemy != e->clientnum);
                    d->ai->enemyseen = d->ai->seenmillis = lastmillis;
                    d->ai->seenpos = e->o;
                    know(d, e, e->feetpos());
                    d->ai->seenenemy = e->clientnum;
                    game::spot(d, e);
                }
                if(insight && !d->ai->dontmove && lastmillis >= d->ai->closemillis && b.owner < 0 && b.type != AI_S_OVERRIDE && b.targtype != AI_T_AFFINITY && b.targtype != AI_T_COVER && b.targtype != AI_T_WATER &&
                   (b.type != AI_S_PURSUE || b.targtype != AI_T_ACTOR || b.target != e->clientnum) && (pastfight(d, e) || !firelockready(d, e, alt, insight)))
                { // closes in on an enemy past the reach of what it fights with, when the weapon's other action is a tool, or too far off to begin firing until it's empty
                    d->ai->closemillis = lastmillis + aiclosecheck;
                    violence(d, b, e, 1);
                }
                bool reacting = d->ai->reactto == e->clientnum && lastmillis < d->ai->reactmillis, overreach = false;
                if(insight && !fleeing && !reacting && A(d->actortype, abilities)&(1<<A_A_MOVE) && !(A(d->actortype, abilities)&((1<<A_A_KAMIKAZE)|(1<<A_A_DROPKICK))) && isweap(d->weapselect) && d->weapselect != d->ai->throwweap && fightreach(d, e, d->weapselect) < 0)
                { // the weapon in hand doesn't reach: fires it anyway until it realises, then draws one that does, else closes in, or where it has to stay fires while the shot might still get there
                    outsight = true;
                    if(!d->ai->outmillis || d->ai->outenemy != e->clientnum)
                    {
                        d->ai->outmillis = max(lastmillis, 1);
                        d->ai->outenemy = e->clientnum;
                    }
                    outranged = judgedout(d, e);
                    bool other = outranged && canreach(d, e), pursuing = b.type == AI_S_PURSUE && b.targtype == AI_T_ACTOR && b.target == e->clientnum;
                    if(outranged && !other && !pursuing && lastmillis >= d->ai->closemillis && b.owner < 0 && b.type != AI_S_OVERRIDE && b.targtype != AI_T_AFFINITY && b.targtype != AI_T_WATER && d->ai->dontmove)
                    {
                        d->ai->closemillis = lastmillis + aiclosecheck;
                        violence(d, b, e, 1);
                        pursuing = b.type == AI_S_PURSUE && b.targtype == AI_T_ACTOR && b.target == e->clientnum;
                    }
                    overreach = (!outranged || (!other && (pursuing ? lastmillis - b.started > aiclosecheck && d->ai->dontmove : d->ai->dontmove || b.owner >= 0 || b.targtype == AI_T_AFFINITY))) && shotcarries(d, d->weapselect, alt, d->o.dist(e->o));
                }
                bool aimable = insight || d->ai->seenenemy == e->clientnum; // never aim at an enemy the bot hasn't seen
                float yaw = d->yaw, pitch = d->pitch;
                if(aimable) game::getyawpitch(d->o, getaimpos(d, e, alt, insight), yaw, pitch);

                if(insight || hasseen || !(A(d->actortype, abilities)&(1<<A_A_MOVE)))
                {
                    bool dropkicker = A(d->actortype, abilities)&(1<<A_A_DROPKICK), kamikaze = !dropkicker && A(d->actortype, abilities)&(1<<A_A_KAMIKAZE), charger = kamikaze || dropkicker; // runs straight at them
                    ranged = insight && !fleeing && !charger && d->o.dist(e->o) >= CLOSEDIST;
                    if(insight && !fleeing && !charger)
                    {
                        foe = e;
                        foealt = alt;
                    }

                    if(charger || d->o.dist(e->o) < CLOSEDIST)
                    {
                        if(charger) frame *= 2.f;
                        d->ai->dontmove = false;

                        if(!fleeing && (charger || weapswing(d->weapselect, alt)) && lockon(d, e, CLOSEDIST))
                        {
                            b.acttype = AI_A_LOCKON;
                            d->ai->targyaw = yaw;
                            d->ai->targpitch = pitch;
                            setspot(d, getbottom(e));
                        }
                    }

                    if(!reacting && aimable)
                    {
                        lookyaw = yaw;
                        lookpitch = pitch;
                        looked = true;
                        tracking = e->clientnum;
                        if(charger) d->ai->aimmiss[0] = d->ai->aimmiss[1] = 0; // it hits by running into them
                        else if(insight) correct(d, e, yaw, pitch);
                    }

                    if(shootable && !reacting && d->weapselect != d->ai->throwweap) // a grenade or mine in hand is thrown on purpose, not fired at will
                    {
                        if(kamikaze)
                        {
                            // arm once in reach, then keep chasing until the fuse runs out
                            if(d->suicided < 0 && !d->lastarm && d->feetpos().dist(e->feetpos()) <= d->radius + e->radius + W2(W_GRENADE, radial, false) * 0.25f)
                                game::arm(d);
                            occupied = true; // kamikaze actors never shoot
                        }
                        else if(dropkicker)
                        {
                            if(insight && !fleeing) dropkick(d, e);
                            occupied = true; // nor do those that dropkick
                        }
                        else
                        { // shooting an armed kamikaze from inside its blast would set it off
                            float r = armedradius(e);
                            if(r > 0 && d->center().dist(e->center()) <= r + d->radius) occupied = true;
                        }

                        if(!occupied)
                        {
                            bool charging = d->action[alt ? AC_SECONDARY : AC_PRIMARY] && W2(d->weapselect, cooktime, alt) && W2(d->weapselect, cooked, alt),
                                 held = charging && weapholds(d->weapselect, alt) && d->weapstate[d->weapselect] == W_S_POWER, // letting go fires it short and wherever the aim has slipped to
                                 shoot = canshoot(d, e, alt, !held && !overreach); // so a charge under way is held even once the enemy is past the weapon's range
                            if(charging && !weapholds(d->weapselect, alt)) shoot = false; // let go at once, as charging only shortens its life
                            if(!weapfights(d->weapselect, false) && !weapfights(d->weapselect, true)) shoot = false; // a weapon that is only a tool isn't fought with
                            if(shoot && !firelockready(d, e, alt, insight)) shoot = false;
                            if(shoot && (held || hastarget(d, b, e, alt, insight, yaw, pitch, !overreach)) && game::lockready(d, e))
                            {
                                d->action[alt ? AC_SECONDARY : AC_PRIMARY] = true;
                                d->actiontime[alt ? AC_SECONDARY : AC_PRIMARY] = lastmillis;
                                d->lastlockfire = lastmillis;
                                firing = true;
                            }
                        }
                    }

                    occupied = true;
                }
            }
        }
        else occupied = false;

        if(!outsight) d->ai->outmillis = 0;
        if(A(d->actortype, abilities)&(1<<A_A_DROPKICK)) d->action[AC_WALK] = !fleeing && tracking < 0 && b.type != AI_S_PURSUE; // walks about until it's after someone

        if(d->firelocked() >= 0) firing = true; // nothing else to do with its hands until it's empty
        else if(throwing(d, lookyaw, lookpitch, firing) || tooling(d, b, lookyaw, lookpitch, firing))
        {
            looked = true;
            tracking = -1;
        }

        if(!firing) d->action[AC_PRIMARY] = d->action[AC_SECONDARY] = false;

        if(!foe && A(d->actortype, abilities)&(1<<A_A_MOVE) && d->lastspawn && lastmillis - d->lastspawn < int(skillrange(d, A(d->actortype, aispawnlookslow), A(d->actortype, aispawnlookfast))))
            d->ai->dontmove = true; // a look around after spawning before setting off

        if(updatemovement(d, occupied))
        {
            strafe(d, b, ranged && b.acttype != AI_A_LOCKON);
            if(foe && ranged && b.acttype != AI_A_LOCKON) keeprange(d, b, foe, fightalt(d->weapselect, foealt));
            if(foe && b.acttype != AI_A_LOCKON) dodge(d, b, foe, fightalt(d->weapselect, foealt));
            if(foe) retreat(d, b, foe, outranged);
            if(d->canimpulse(IM_T_JUMP) || d->canimpulse(IM_T_BOOST) || d->canimpulse(IM_T_KICK)) jumpto(d, b, d->ai->spot);
            if(d->ai->panicmillis == lastmillis && !d->action[AC_JUMP] && (d->ai->dodgeblunder || safecarry(d)))
            {
                d->action[AC_JUMP] = true;
                d->actiontime[AC_JUMP] = lastmillis;
            }

            kick(d, b, foe);

            bool crouch = d->actortype == A_TURRET || (d->ai->dontmove && (b.type != AI_S_OVERRIDE || b.overridetype == AI_O_CROUCH));
            if(d->action[AC_CROUCH] != crouch)
            {
                d->action[AC_CROUCH] = crouch;
                d->actiontime[AC_CROUCH] = crouch ? lastmillis : -lastmillis;
            }
        }
        else if(!physics::movepitch(d))
        {
            if(foe && d->ai->dontmove && b.type != AI_S_OVERRIDE && A(d->actortype, abilities)&(1<<A_A_MOVE) && (!A(d->actortype, hurtstop) || lastmillis - d->lastpain > A(d->actortype, hurtstop)))
            { // holds its ground without standing still in a fight
                strafe(d, b, ranged, true, outranged);
                if(outranged) retreat(d, b, foe, outranged);
            }

            // standing still: bots ordered to crouch do, the rest fidget now and then while they wait
            if(b.type == AI_S_OVERRIDE && b.overridetype == AI_O_CROUCH)
            {
                if(!d->action[AC_CROUCH])
                {
                    d->action[AC_CROUCH] = true;
                    d->actiontime[AC_CROUCH] = lastmillis;
                }
            }
            else if(d->ai->dontmove && !foe && !dancing && A(d->actortype, abilities)&(1<<A_A_MOVE)) fidget(d, b);
            else
            { // a fight or anything else cut a fidget short, or an order to crouch ended, so let go of any hop or crouch left held
                if(d->ai->fidgetkind == 1 && d->action[AC_JUMP])
                {
                    d->action[AC_JUMP] = false;
                    d->actiontime[AC_JUMP] = -lastmillis;
                }
                if(d->action[AC_CROUCH])
                {
                    d->action[AC_CROUCH] = false;
                    d->actiontime[AC_CROUCH] = -lastmillis;
                }
                d->ai->fidgetkind = 0;
            }
        }

        if(dancing || !occupied)
        {
            if(dancing || actors[d->actortype].onlyfwd) frame *= 2;
            else if(!m_insta(game::gamemode, game::mutators))
            {
                int hp = max(d->gethealth(game::gamemode, game::mutators) / 3, 1);
                if(b.acttype == AI_A_NORMAL && (d->health <= hp || (iswaypoint(d->ai->targnode) && d->ai->obstacles.find(d->ai->targnode, d))))
                    b.acttype = AI_A_HASTE;
                if(b.acttype == AI_A_HASTE) frame *= 1 + (hp / float(max(d->health, 1)));
            }
        }

        float rise = 0;
        if(looked && climbing(d, rise) && (lookpitch < aiclimbaim || fabs(rise) < MINWPDIST))
        { // finish the climb first, aiming only where it can without letting go, and not while getting off
            looked = false;
            tracking = -1;
        }
        if(!looked && !dancing) lookaround(d, b, lookyaw, lookpitch);
        if(d->firelocked() >= 0)
        {
            float oldyaw = lookyaw;
            if(spareteam(d, d->firelocked() != 0, tracking >= 0 && foe ? d->o.dist(foe->o) : SIGHTMAX, lookyaw, lookpitch) && lookyaw != oldyaw) tracking = -1;
        }
        turn(d, lookyaw, lookpitch, frame, tracking);

        safefindorientation(d->o, d->yaw, d->pitch, d->ai->target);
    }

    static void dropkick(gameent *d, gameent *e)
    { // starts one when the enemy is close, ahead and about level, with a clear and solid way to them
        if(d->dropkick || lastmillis < d->ai->kickcheck || lastmillis - d->lastdropkick < A(d->actortype, dropkickdelay)) return;
        if(d->physstate < PHYS_SLOPE || physics::onladder(d) || physics::liquidcheck(d)) return;
        vec from = d->feetpos(), dir = vec(e->feetpos()).sub(from);
        float rise = fabs(dir.z);
        dir.z = 0;
        float dist = dir.magnitude();
        if(dist > A(d->actortype, dropkickrange) || rise > d->zradius*0.75f) return;
        float yaw, pitch;
        game::getyawpitch(d->o, e->o, yaw, pitch);
        if(fabs(yawdiff(yaw, d->yaw)) > dropkickangle) return;
        d->ai->kickcheck = lastmillis + dropkickcheck;
        if(rnd(100) >= int(skillrange(d, dropkickchancemin, dropkickchancemax))) return; // the less skilled take longer to commit
        if(dist > 0)
        {
            dir.div(dist);
            from.z += JUMPMIN; // from knee height, so a step up ahead counts as floor
            if(raycube(from, dir, dist, RAY_CLIPMAT) < dist || !safealong(from, dir, dist)) return;
        }
        d->ai->kickenemy = e->clientnum;
        game::setdropkick(d, DROPKICK_WINDUP);
    }

    static void dropkickhits(gameent *d)
    { // everyone in the way is kicked once
        vec feet = vec(d->yaw * RAD, 0.f).mul(d->radius).add(d->feetpos());
        gameent *e = NULL;
        int numdyns = game::numdynents();
        loopi(numdyns) if((e = (gameent *)game::iterdynents(i)) && e != d && e->isalive())
        {
            float r = d->radius + e->radius;
            vec o = e->feetpos();
            if(o.z > feet.z + d->height || o.z + e->height + e->aboveeye < feet.z || vec(o.x - feet.x, o.y - feet.y, 0).squaredlen() > r*r) continue;
            if(d->dropkicked.find(e->clientnum) >= 0 || !targetable(d, e) || physics::isghost(e, d, true) || e->protect(lastmillis, m_protect(game::gamemode, game::mutators))) continue;
            vec pos = e->headpos();
            if(weapons::doshot(d, pos, W_MELEE, true, false, 0, e)) d->dropkicked.add(e->clientnum);
        }
    }

    static bool standingon(gameent *d)
    { // whether anyone is on top of an actor on the floor, rather than beside it or lying in the same place
        vec feet = d->feetpos();
        gameent *e = NULL;
        int numdyns = game::numdynents();
        loopi(numdyns) if((e = (gameent *)game::iterdynents(i)) && e != d && e->isalive())
        {
            float r = d->radius + e->radius;
            vec o = vec(e->feetpos()).sub(feet);
            if(o.z >= d->height*0.75f && o.z <= d->zradius + d->aboveeye && vec(o.x, o.y, 0).squaredlen() < r*r && physics::issolid(e, d)) return true;
        }
        return false;
    }

    static bool headroom(gameent *d)
    { // whether an actor on the floor can stand up, going only by what is above it as it may well touch a step or slope beside it
        vec o = d->o;
        float height = d->height, radius = d->radius, xradius = d->xradius, yradius = d->yradius, low = height*0.5f;
        d->o.z += d->zradius - height;
        d->height = d->zradius - low;
        d->radius *= 0.75f;
        d->xradius *= 0.75f;
        d->yradius *= 0.75f;
        bool room = !collide(d, vec(0, 0, 1), 0, false) && !collideinside;
        d->o = o;
        d->height = height;
        d->radius = radius;
        d->xradius = xradius;
        d->yradius = yradius;
        return room;
    }

    static bool rundropkick(gameent *d)
    { // carries out a dropkick from the wind-up until it is back on its feet, during which it does nothing else
        if(!d->dropkick) return false;
        int millis = lastmillis - d->dropkickmillis;
        bool grounded = d->physstate >= PHYS_SLOPE;
        loopi(AC_MAX) d->action[i] = false;
        d->move = d->strafe = 0;
        d->ai->dontmove = true;
        switch(d->dropkick)
        {
            case DROPKICK_WINDUP:
            { // runs on, turning to where the enemy is until it leaves the ground
                gameent *e = game::getclient(d->ai->kickenemy);
                d->move = 1;
                if(e && e->isalive())
                {
                    float yaw, pitch, turn = dropkickturn*curtime/1000.f;
                    game::getyawpitch(d->o, e->o, yaw, pitch);
                    d->yaw += clamp(yawdiff(yaw, d->yaw), -turn, turn);
                    d->yaw -= 360*floorf(d->yaw/360);
                }
                d->pitch = 0;
                if(millis < A(d->actortype, dropkickwindup)) break;
                if(!grounded || physics::liquidcheck(d))
                { // ran off the floor before it could kick
                    game::setdropkick(d, DROPKICK_NONE);
                    break;
                }
                d->move = 0;
                d->vel = vec(d->yaw * RAD, 0.f).mul(A(d->actortype, dropkickspeed)).addz(A(d->actortype, dropkicklift));
                d->falling = vec(0, 0, 0);
                game::setdropkick(d, DROPKICK_FLIGHT);
                break;
            }
            case DROPKICK_FLIGHT:
                dropkickhits(d);
                if(physics::liquidcheck(d)) game::setdropkick(d, DROPKICK_NONE); // swims on
                else if((grounded && millis >= dropkickair) || millis >= dropkickmax) game::setdropkick(d, DROPKICK_FLOORED);
                break;
            case DROPKICK_FLOORED:
            {
                if(millis < A(d->actortype, dropkickfloor) || standingon(d)) break; // whoever is on top of it will move
                bool room = headroom(d);
                if(room) game::setdropkick(d, DROPKICK_RISE);
                else if(millis >= dropkickstuck) game::suicide(d, HIT_LOST);
                break;
            }
            case DROPKICK_RISE: default:
                if(millis >= A(d->actortype, dropkickrise)) game::setdropkick(d, DROPKICK_NONE);
                break;
        }
        return true;
    }

    static int superweap(gameent *d, gameent *e)
    { // the super weapon with ammo the bot carries that suits the enemy's distance best, the shortest reach that still gets there, or any of them with no enemy
        int sweap = m_weapon(d->actortype, game::gamemode, game::mutators), best = -1;
        float bestreach = 0, dist = e ? e->o.squaredist(d->o) : 0;
        for(int w = W_SUPER; w < W_SUPER + W_SUPERS; w++)
        {
            if(!d->hasweap(w, sweap, 2)) continue;
            float reach = e ? -1 : 0;
            if(e) loopk(2) if(weapfights(w, k!=0) && weaprange(d, w, k!=0, dist)) reach = max(reach, weapmaxdist(w, k!=0));
            if(reach < 0) continue; // a rocket too close to fire safely, or the enemy out of reach
            if(best < 0 || reach < bestreach)
            {
                best = w;
                bestreach = reach;
            }
        }
        return best;
    }

    bool request(gameent *d, aistate &b)
    {
        int sweap = m_weapon(d->actortype, game::gamemode, game::mutators);
        bool occupied = false, firing = false,
             haswaited = d->weapwaited(d->weapselect, lastmillis, (1<<W_S_RELOAD));

        bool wantitem = false;
        if(m_maxcarry(d->actortype, game::gamemode, game::mutators) && d->actortype < A_ENEMY && d->hasitems() && entities::ents.inrange(d->actitems[0].ent))
        {
            extentity &e = *entities::ents[d->actitems[0].ent];
            if(enttype[e.type].usetype == EU_ITEM && e.type == WEAPON && entities::isallowed(e))
            {
                int attr = m_attr(e.type, e.attrs[0]);
                if(isweap(attr) && d->canuse(game::gamemode, game::mutators, e.type, attr, e.attrs, sweap, lastmillis, (1<<W_S_SWITCH)|(1<<W_S_RELOAD)) && wantsweap(d, attr, false))
                    wantitem = true;
            }
        }

        process(d, b, occupied, firing, wantitem);
        if(A(d->actortype, abilities)&(1<<A_A_DROPKICK))
        { // always unarmed, with no kicks or dashes of the usual sort
            d->action[AC_SPECIAL] = false;
            return occupied;
        }

        if(haswaited && !firing && !d->action[AC_USE] && wantitem)
        {
            d->action[AC_USE] = true;
            d->ai->lastaction = d->actiontime[AC_USE] = lastmillis;
        }

        gameent *f = game::getclient(d->ai->enemy), *out = d->ai->outmillis ? game::getclient(d->ai->outenemy) : NULL; // the one in sight out of reach, who needn't be its chosen enemy
        bool unreached = out && !firing && d->weapstate[d->weapselect] == W_S_IDLE && judgedout(d, out) && canreach(d, out), // draws a weapon that reaches at once
             timepassed = unreached || (d->weapstate[d->weapselect] == W_S_IDLE && (d->weapammo[d->weapselect][W_A_CLIP] <= 0 || lastmillis-d->weaptime[d->weapselect] >= max(aiswitchdelay-(d->skill*aiswitchdelayskill), W(d->weapselect, delayswitch))));

        bool empty = d->weapammo[d->weapselect][W_A_CLIP] <= 0,
             topup = !occupied && (empty || airoll(d, AI_R_TOPUP) < aitopupchance + d->skill/2); // the less skilled now and then forget to top up after a fight
        int swap = -1;
        if(occupied && empty && airoll(d, AI_R_SWAP) < d->skill)
        { // out of rounds in a fight, the skilled draw another loaded weapon rather than reload
            for(int w = W_OFFSET; w < W_ALL && !isweap(swap); w++)
                if(w != d->weapselect && w != W_GRENADE && w != W_MINE && d->weapammo[w][W_A_CLIP] > 0 && d->hasweap(w, sweap, 2) && (!f || hasrange(d, f, w))) swap = w;
        }
        if(isweap(swap) && !firing && d->weapstate[d->weapselect] == W_S_IDLE && weapons::weapselect(d, swap, (1<<W_S_SWITCH)|(1<<W_S_RELOAD)))
        {
            d->ai->lastaction = lastmillis;
            return true;
        }

        if(!firing && !unreached && (topup || (occupied && empty)) && timepassed && d->hasweap(d->weapselect, sweap) && weapons::weapreload(d, d->weapselect))
        {
            d->ai->lastaction = lastmillis;
            return true;
        }

        bool usedeploy = d->actortype == A_JANITOR && !d->hasprize && d->lasthacker < 0;
        gameent *e = unreached ? out : game::getclient(d->ai->enemy);
        if(e && !targetable(d, e)) e = NULL;
        if(!usedeploy && d->actortype != A_HAZARD && !firing) planthrow(d, b, e);
        int super = usedeploy || d->actortype == A_HAZARD ? -1 : (isweap(d->ai->throwweap) ? d->ai->throwweap : (isweap(d->ai->toolweap) ? d->ai->toolweap : superweap(d, e)));
        bool thrown = (d->weapselect == W_GRENADE || d->weapselect == W_MINE) && d->weapselect != d->ai->throwweap; // put away once used
        if(d->actortype != A_HAZARD && !firing && (timepassed || ((thrown || (isweap(super) && super != d->weapselect)) && d->weapstate[d->weapselect] == W_S_IDLE)))
        { // a super weapon comes out as soon as the bot can switch, and stays out while it has ammo and reaches
            int weap = usedeploy ? A(d->actortype, weapondeploy) : weappref(d);

            if(isweap(super)) weap = super;
            else if(!usedeploy && e)
            { // the carried loadout weapon made for the enemy's distance, the one whose furthest reach is the shortest that still gets there, in loadout order when they match
                int best = -1, bestorder = 0;
                float bestdist = 0;
                for(int w = W_OFFSET; w < W_ITEM; w++)
                {
                    if(!carried(d, w) || !hasweap(d, w)) continue;
                    float reach = fightreach(d, e, w);
                    if(reach < 0) continue;
                    int order = d->loadweap.find(w);
                    if(order < 0) order = W_MAX;
                    if(best < 0 || reach < bestdist || (reach == bestdist && order < bestorder))
                    {
                        best = w;
                        bestdist = reach;
                        bestorder = order;
                    }
                }
                if(isweap(best)) weap = best;
            }
            if(!isweap(weap) || (!usedeploy && weap != super && (!hasweap(d, weap) || (e && !hasrange(d, e, weap)))))
            {
                weap = -1;
                loopj(2)
                {
                    loopv(d->loadweap) if(hasweap(d, d->loadweap[i]) && (j || !e || hasrange(d, e, d->loadweap[i])))
                    {
                        weap = d->loadweap[i];
                        break;
                    }
                    if(isweap(weap)) break;
                }
                if(!isweap(weap)) weap = d->bestweap(sweap, true, true);
            }

            if(isweap(weap) && weap != d->weapselect && weapons::weapselect(d, weap, (1<<W_S_SWITCH)|(1<<W_S_RELOAD)))
            {
                d->ai->lastaction = lastmillis;
                return true;
            }
        }

        return occupied;
    }

    bool transport(gameent *d, int find = 0)
    {
        vec pos = getbottom(d);
        static vector<int> candidates; candidates.setsize(0);
        if(find) findwaypointswithin(pos, WAYPOINTRADIUS, RETRYDIST*find, candidates);
        if(find ? !candidates.empty() : !d->ai->route.empty()) loopk(2)
        {
            int best = -1;
            float dist = 1e16f;
            loopv(find ? candidates : d->ai->route)
            {
                int n = find ? candidates[i] : d->ai->route[i];
                if((k || (!d->ai->hasprevnode(n) && n != d->lastnode)) && !d->ai->obstacles.find(n, d))
                {
                    float v = waypoints[n].o.squaredist(pos);
                    if(!iswaypoint(best) || v < dist)
                    {
                        best = n;
                        dist = v;
                    }
                }
            }
            if(iswaypoint(best))
            {
                d->o = waypoints[best].o;
                d->o.z += d->height;
                d->resetinterp();
                return true;
            }
        }
        if(find <= 1) return transport(d, find+1);
        return false;
    }

    void timeouts(gameent *d, aistate &b)
    {
        if(physics::onladder(d))
        { // pressing against a ladder isn't being stuck while it gets closer to the way on
            float dist = d->feetpos().dist(d->ai->spot);
            if(!d->ai->climbmillis || (d->ai->climbnode != d->ai->targnode ? !d->ai->hasprevnode(d->ai->targnode) : dist <= d->ai->climbdist - JUMPMIN))
            {
                d->ai->climbnode = d->ai->targnode;
                d->ai->climbdist = dist;
                d->ai->climbmillis = lastmillis;
            }
            if(lastmillis - d->ai->climbmillis < G(aitimeout))
            {
                d->ai->blocktime = d->ai->blockseq = d->ai->targtime = d->ai->targseq = 0;
                return;
            }
        }
        else d->ai->climbmillis = 0;

        bool crowded = d->blocked && !d->blockedworld; // other players in the way only ever make it find another way, never move it or end it
        if(d->blocked)
        {
            d->ai->blocklast = lastmillis;
            d->ai->blocktime += lastmillis - d->ai->lastrun;
            if(d->ai->blocktime > (d->ai->blockseq + 1) * G(aitimeout))
            {
                d->ai->blockseq++;
                if(crowded && d->ai->blockseq > 2) d->ai->blockseq = 2;
                switch(d->ai->blockseq)
                {
                    case 1: break;
                    case 2:
                        d->ai->clear(d->ai->blockseq != 1);
                        if(d->ai->blockseq != 1 && iswaypoint(d->ai->targnode))
                        {
                            if(!d->ai->hasprevnode(d->ai->targnode)) d->ai->addprevnode(d->ai->targnode);
                            wpavoid.avoidnear(NULL, waypoints[d->ai->targnode].o.z + WAYPOINTRADIUS, waypoints[d->ai->targnode].o, WAYPOINTRADIUS);
                        }
                        break;
                    case 3: if(!transport(d)) d->ai->reset(false); break;
                    case 4: default:
                        if(b.type != AI_S_WAIT) { game::suicide(d, HIT_LOST); return; } // this is our last resort..
                        else d->ai->blocktime = d->ai->blockseq = 0; // waiting, so just try again..
                        break;
                }
                if(aidebug >= 7 && dbgfocus(d))
                    conoutf(colourwhite, "%s blocked %dms sequence %d", game::colourname(d), d->ai->blocktime, d->ai->blockseq);
                if(crowded && d->ai->blockseq >= 2) d->ai->blocktime = d->ai->blockseq = 0;
            }
        }
        else d->ai->blocktime = d->ai->blockseq = 0;

        if(iswaypoint(d->ai->targnode) && (d->ai->targnode == d->ai->targlast || d->ai->hasprevnode(d->ai->targnode)))
        {
            d->ai->targtime += lastmillis - d->ai->lastrun;
            if(d->ai->targtime > (d->ai->targseq + 1) * G(aitimeout))
            {
                d->ai->targseq++;
                if(crowded && d->ai->targseq > 2) d->ai->targseq = 2;
                switch(d->ai->targseq)
                {
                    case 1: break;
                    case 2:
                        d->ai->clear(d->ai->targseq != 1);
                        if(iswaypoint(d->ai->targnode) && !d->ai->hasprevnode(d->ai->targnode))
                            d->ai->addprevnode(d->ai->targnode);
                        break;
                    case 3: if(!transport(d)) d->ai->reset(false); break;
                    case 4: default:
                        if(b.type != AI_S_WAIT) { game::suicide(d, HIT_LOST); return; } // this is our last resort..
                        else d->ai->targtime = d->ai->targseq = 0; // waiting, so just try again..
                        break;
                }
                if(aidebug >= 7 && dbgfocus(d))
                    conoutf(colourwhite, "%s targeted %d too long %dms sequence %d", game::colourname(d), d->ai->targnode, d->ai->targtime, d->ai->targseq);
                if(crowded && d->ai->targseq >= 2) d->ai->targtime = d->ai->targseq = 0;
            }
        }
        else
        {
            d->ai->targtime = d->ai->targseq = 0;
            d->ai->targlast = d->ai->targnode;
        }
    }

    void logic(gameent *d, aistate &b)
    {
        if(d->state != CS_ALIVE || !game::allowmove(d)) d->stopmoving(true);
        else
        {
            if(!rundropkick(d))
            {
                if(!request(d, b)) target(d, b, weapswing(d->weapselect, false) ? 1 : 0);
                weapons::shoot(d, d->ai->target);
            }
        }

        if(d->actortype == A_HAZARD) return;

        if(d->state == CS_DEAD || d->state == CS_WAITING)
        {
            if(d->brokenup || d->leftbody) {} // stays where it was, or goes with the body
            else if(d->ragdoll) moveragdoll(d);
            else if(physics::deadmoves(d, lastmillis-d->lastpain < 5000))
                physics::move(d, 1, false);
        }
        else
        {
            if(d->ragdoll) cleanragdoll(d);
            if(d->state == CS_ALIVE && gs_playing(game::gamestate))
            {
                physics::move(d, 1, true);
                if(A(d->actortype, abilities)&(1<<A_A_MOVE) && !d->ai->dontmove) timeouts(d, b);
            }
        }
        if(gs_playing(game::gamestate) && (d->state == CS_ALIVE || d->state == CS_DEAD || d->state == CS_WAITING))
            entities::checkitems(d);
    }

    void avoid()
    {
        obstacles.clear();
        obstacles.add(wpavoid);

        int numdyns = game::numdynents(1);
        loopi(numdyns)
        {
            dynent *d = game::iterdynents(i, 1);
            if(!d || !d->isalive() || !physics::issolid(d)) continue;
            if(projent::is(d))
            {
                projent *p = (projent *)d;
                if(p->projtype != PROJ_SHOT) continue;
                float expl = WX(WK(p->flags), p->weap, radial, WS(p->flags), game::gamemode, game::mutators, p->curscale);
                if(expl > 0) obstacles.avoidnear(p, p->o.z + expl + 1, p->o, WAYPOINTRADIUS + expl + 1);
            }
            else if(gameent::is(d))
            {
                gameent *e = (gameent *)d;
                float r = max(armedradius(e), e->radius); // keep out of an armed kamikaze's blast
                obstacles.avoidnear(e, e->o.z + e->height + e->aboveeye + 1, getbottom(e), WAYPOINTRADIUS + r + 1);
            }
        }

        #if 0
        loopenti(MAPMODEL) if(entities::ents[i]->type == MAPMODEL)
        {
            gameentity &e = *(gameentity *)entities::ents[i];
            if(e.attrs[6]&(1<<MDLF_NOCLIP) || !mapmodelvisible(e, i, 2)) continue;
            mapmodelinfo *mmi = getmminfo(e.attrs[0]);
            if(!mmi || !mmi->m || mmi->m->collide == COLLIDE_NONE|| mmi->m->collide == COLLIDE_TRI) continue;
            vec center, radius;
            mmi->m->collisionbox(center, radius);
            if(e.attrs[5])
            {
                float scale = e.attrs[5]/100.f;
                center.mul(scale);
                radius.mul(scale);
            }
            rotatebb(center, radius, int(e.attrs[1]), int(e.attrs[2]), int(e.attrs[3]));
            float xy = max(radius.x, radius.y), z = radius.z;
            xy += WAYPOINTRADIUS;
            z += WAYPOINTRADIUS;
            obstacles.avoidnear(NULL, e.o.z + z + 1, e.o, xy + 1);
        }
        #endif

        loopv(game::players) if(game::players[i] && game::players[i]->ai)
        {
            gameent *e = game::players[i];
            e->ai->obstacles.clear();
            e->ai->obstacles.add(obstacles);

            if(A(e->actortype, aiavoidteam) > 0.0f)
            {
                numdyns = game::numdynents(1);
                loopj(numdyns)
                {
                    dynent *d = game::iterdynents(j, 1);
                    if(!d || !d->isalive() || !physics::issolid(d) || !gameent::is(d)) continue;
                    gameent *f = (gameent *)d;
                    if(f == e || f->actortype == A_HAZARD || !isfriendly(e, f)) continue;
                    
                    vec aimdir(f->yaw * RAD, f->pitch * RAD), pos = f->feetpos();
                    static vector<int> candidates;
                    candidates.setsize(0);
                    findwaypointswithin(pos, 0.0f, aiavoidteamdist, candidates);

                    loopvk(candidates) if(iswaypoint(candidates[k]))
                    {
                        waypoint &w = waypoints[candidates[k]];
                        if(aimdir.dot(vec(w.o).sub(pos).normalize()) >= A(e->actortype, aiavoidteam))
                            e->ai->obstacles.avoidnear(d, -1, w.o, MINWPDIST);
                    }
                }
            }
        }
    }

    void think(gameent *d, bool run)
    {
        // the state stack works like a chain of commands, certain commands simply replace each other
        // others spawn new commands to the stack the ai reads the top command from the stack and executes
        // it or pops the stack and goes back along the history until it finds a suitable command to execute
        bool cleannext = false;
        if(d->ai->state.empty()) d->ai->addstate(AI_S_WAIT);
        if(d->ai->itemgoal >= 0 && lastmillis >= d->ai->itemgoalat)
        { // off for the announced weapon it decided on
            int ent = d->ai->itemgoal;
            d->ai->itemgoal = -1;
            if(d->state == CS_ALIVE && entities::ents.inrange(ent) && d->ai->getstate().type != AI_S_OVERRIDE && d->ai->getstate().targtype != AI_T_AFFINITY)
            {
                aistate &c = d->ai->addstate(AI_S_INTEREST, AI_T_ENTITY, ent);
                if(!makeroute(d, c, ((gameentity *)entities::ents[ent])->pos())) d->ai->removestate();
            }
        }
        if(d->ai->waternode >= 0)
        { // run for the water chosen while burning
            aistate &c = d->ai->addstate(AI_S_DEFEND, AI_T_WATER, d->ai->waternode, AI_A_HASTE);
            if(!makeroute(d, c, d->ai->waternode)) d->ai->removestate();
            d->ai->waternode = -1;
        }
        if(d->ai->covernode >= 0)
        { // run for the cover chosen while fighting
            aistate &c = d->ai->addstate(AI_S_DEFEND, AI_T_COVER, d->ai->covernode, AI_A_HASTE);
            if(!makeroute(d, c, d->ai->covernode)) d->ai->removestate();
            d->ai->covernode = -1;
        }
        d->ai->state.reserve(AISTATESPARE); // a state pushed while one is being run, as violence can, mustn't move the one held by reference
        loopvrev(d->ai->state)
        {
            aistate &c = d->ai->state[i];
            if(c.owner >= 0)
            {
                gameent *e = game::getclient(c.owner);
                if(!e || e->team != d->team) c.owner = -1;
            }
            if(cleannext)
            {
                c.millis = lastmillis;
                c.override = false;
                cleannext = false;
            }
            if(d->state == CS_ALIVE && run)
            {
                bool result = false;
                c.acttype = m_insta(game::gamemode, game::mutators) ? AI_A_HASTE : AI_A_NORMAL;
                switch(c.type)
                {
                    case AI_S_WAIT: result = dowait(d, c); break;
                    case AI_S_DEFEND: result = dodefense(d, c); break;
                    case AI_S_PURSUE: result = dopursue(d, c); break;
                    case AI_S_INTEREST: result = dointerest(d, c); break;
                    case AI_S_OVERRIDE: result = dooverride(d, c); break;
                    default: result = false; break;
                }
                if(!result && c.type != AI_S_WAIT && c.owner < 0)
                {
                    d->ai->removestate(i);
                    cleannext = true;
                    continue; // logic is run on working states
                }
            }
            logic(d, c);
            break;
        }
        if(d->ai->tryreset) d->ai->reset();
        d->ai->lastrun = lastmillis;
    }

    void drawroute(gameent *d, float amt)
    {
        int colour = game::getcolour(d, game::playertonedisplay, game::playertonedisplaylevel, game::playertonedisplaymix), last = -1;
        loopvrev(d->ai->route)
        {
            if(d->ai->route.inrange(last))
            {
                int index = d->ai->route[i], prev = d->ai->route[last];
                if(iswaypoint(index) && iswaypoint(prev))
                {
                    waypoint &w = waypoints[index], &v = waypoints[prev];
                    vec fr = v.o, dr = w.o;
                    fr.z += amt; dr.z += amt;
                    part_trace(fr, dr, 1, 1, 1, colour);
                }
            }
            last = i;
        }
        if(aidebug >= 5)
        {
            vec pos = getbottom(d);
            if(!d->ai->spot.iszero()) part_trace(pos, d->ai->spot, 1, 1, 1, colourcyan);
            if(iswaypoint(d->ai->targnode)) part_trace(pos, waypoints[d->ai->targnode].o, 1, 1, 1, colourpurple);
            if(iswaypoint(d->lastnode)) part_trace(pos, waypoints[d->lastnode].o, 1, 1, 1, colouryellow);
            loopi(NUMPREVNODES) if(iswaypoint(d->ai->prevnodes[i]))
            {
                part_trace(pos, waypoints[d->ai->prevnodes[i]].o, 1, 1, 1, colourbrown);
                pos = waypoints[d->ai->prevnodes[i]].o;
            }
        }
    }

    const char *stnames[AI_S_MAX] = {
        "wait", "defend", "pursue", "interest", "override"
    }, *sttypes[AI_T_MAX+1] = {
        "none", "node", "actor", "affinity", "entity", "drop", "junk", "home", "cover", "water"
    }, *attypes[AI_A_MAX] = {
        "normal", "idle", "lockon", "protect", "haste"
    };
    void render()
    {
        if(drawtex) return;
        if(aidebug >= 2)
        {
            int total = 0, alive = 0;
            loopv(game::players) if(game::players[i] && dbgfocus(game::players[i])) total++;
            loopv(game::players) if(game::players[i] && game::players[i]->state == CS_ALIVE && dbgfocus(game::players[i]))
            {
                gameent *d = game::players[i];
                vec pos = d->abovehead();
                pos.z += 3;
                alive++;
                if(aidebug >= 4 && A(d->actortype, abilities)&(1<<A_A_MOVE)) drawroute(d, 4.f*(alive/float(total)));
                if(aidebug >= 3)
                {
                    defformatstring(q, "node: %d route: %d (%d)",
                        d->lastnode,
                        !d->ai->route.empty() ? d->ai->route[0] : -1,
                        d->ai->route.length()
                    );
                    part_textcopy(pos, q);
                    pos.z += 2;
                }
                bool top = true;
                loopvrev(d->ai->state)
                {
                    aistate &b = d->ai->state[i];
                    gameent *e = b.owner >= 0 ? game::getclient(b.owner) : NULL;
                    defformatstring(s, "%s%s (%s) %s:%d (\fs%s%s\fS%s%s%s)",
                        top ? "<default>\fg" : "<sub>\fa",
                        stnames[b.type],
                        timestr(lastmillis-b.millis),
                        sttypes[b.targtype+1], b.target,
                        top ? "\fc" : "", attypes[b.acttype],
                        e ? " [" : "", e ? game::colourname(e) : "", e ? "]" : ""
                    );
                    part_textcopy(pos, s);
                    pos.z += 2;
                    if(top)
                    {
                        if(aidebug >= 3) top = false;
                        else break;
                    }
                }
                if(aidebug >= 3)
                {
                    if(isweap(weappref(d)))
                    {
                        part_textcopy(pos, W(weappref(d), name));
                        pos.z += 2;
                    }
                    gameent *e = game::getclient(d->ai->enemy);
                    if(e)
                    {
                        part_textcopy(pos, game::colourname(e));
                        pos.z += 2;
                    }
                }
                if(aidebug >= 4)
                {
                    int cur = 0;
                    loopv(d->ai->obstacles.obstacles)
                    {
                        const avoidset::obstacle &ob = d->ai->obstacles.obstacles[i];
                        int next = cur + ob.numwaypoints;
                        for(; cur < next; cur++)
                        {
                            int ent = d->ai->obstacles.waypoints[cur];
                            if(iswaypoint(ent))
                                part_create(PART_ENTITY, 1, waypoints[ent].o, game::getcolour(d, game::playertonedisplay, game::playertonedisplaylevel, game::playertonedisplaymix), 0.5f);
                        }
                        cur = next;
                    }
                }
            }
        }
        if(showwaypoints || (dropwaypoints && showwaypointsdrop) || aidebug >= 7)
        {
            vector<int> close;
            int len = waypoints.length(), col = vec::fromcolor(showwaypointscolour).mul(0.5f).tohexcolor();
            if(showwaypointsradius)
            {
                findwaypointswithin(camera1->o, 0, showwaypointsradius, close);
                len = close.length();
            }
            loopi(len)
            {
                int idx = showwaypointsradius ? close[i] : i;
                waypoint &w = waypoints[idx];
                if(!w.haslinks()) part_create(PART_ENTITY, 1, w.o, showwaypointscolour, 1.f);
                else loopj(MAXWAYPOINTLINKS)
                {
                     int link = w.links[j];
                     if(!link) break;
                     waypoint &v = waypoints[link];
                     bool both = false;
                     loopk(MAXWAYPOINTLINKS) if(v.links[k] == idx) { both = true; break; }
                     part_trace(w.o, v.o, 1, 1, 1, both ? showwaypointscolour : col);
                }
            }
            if(game::player1->state == CS_ALIVE && iswaypoint(game::player1->lastnode))
                part_trace(game::player1->feetpos(), waypoints[game::player1->lastnode].o, 1, 1, 1, colouryellow);
        }
    }

    void botsay(gameent *d, gameent *t, const char *fmt, ...)
    {
        if(!d || !t) return;
        defvformatbigstring(msg, fmt, fmt);
        client::addmsg(N_TEXT, "ri3s", d->clientnum, t->clientnum, SAY_WHISPER, msg);
    }

    static const int AFFIRMNUM = 5;
    static const char *affirm[AFFIRMNUM] = { "Roger", "Okay", "OK", "Will do", "I'm on it" };
    static const int QUIPFORGETNUM = 4;
    static const char *quip_forget[QUIPFORGETNUM] = { "Back to what I was doing then", "Resuming previous operations", "I am no longer your slave", "Jolly good show then" };
    static const int QUIPRESETNUM = 4;
    static const char *quip_reset[QUIPRESETNUM] = { "What was I doing again?", "Duh.. off I go..", "Who were you again?", "Ummmm.. wtf do I do now?" };

    void scanchat(gameent *d, gameent *t, int flags, const char *text)
    {
        if(flags&SAY_ACTION || d->actortype != A_PLAYER) return;
        bigstring msg;
        filterstring(msg, text, true, true, true, true);

        const int MAXWORDS = 8;
        int numargs = MAXWORDS;
        char *w[MAXWORDS];
        const char *p = (const char *)msg;
        loopi(MAXWORDS)
        {
            w[i] = (char *)"";
            if(i >= numargs) continue;
            char *s = parsetext(p);
            if(s) w[i] = s;
            else numargs = i;
        }

        if(*w[0]) loopvj(game::players) if(game::players[j] && game::players[j]->actortype == A_BOT && game::players[j]->ai)
        {
            gameent *e = game::players[j];
            int pos = 0;
            bool aimed = false;
            if(!(flags&SAY_WHISPER))
            {
                if(!strncmp(w[0], "bots", 4)) pos = 1;
                else
                {
                    size_t len = strlen(e->name);
                    if(!len || strncasecmp(w[0], e->name, len)) continue;
                    switch(w[0][len])
                    {
                        case 0: break;
                        case ':': case ',': case ';': len++; break;
                        default: continue;
                    }
                    if(w[0][len] != 0) continue;
                    pos = 1;
                    aimed = true;
                }
            }
            else aimed = true;

            if(flags&SAY_WHISPER && t != e) continue;
            else if(!m_edit(game::gamemode))
            {
                bool obey = m_team(game::gamemode, game::mutators) ? d->team == e->team || (aimed && client::haspriv(d, botoverridelock)) : client::haspriv(d, botoverrideffalock);
                if(!obey)
                {
                    if(aimed) botsay(e, d, "Sorry, I can't obey you due to commands being locked on this server");
                    continue;
                }
            }

            if(!strcasecmp(w[pos], "defend"))
            {
                pos++;
                if(!strcasecmp(w[pos], "me"))
                {
                    e->ai->clear();
                    e->ai->addstate(AI_S_DEFEND, AI_T_ACTOR, d->clientnum, AI_A_PROTECT, d->clientnum);
                    botsay(e, d, "%s, defending you", affirm[rnd(AFFIRMNUM)]);
                }
                else if(!strcasecmp(w[pos], "here"))
                {
                    e->ai->clear();
                    e->ai->addstate(AI_S_DEFEND, AI_T_NODE, e->lastnode, AI_A_PROTECT, d->clientnum);
                    botsay(e, d, "%s, defending your position", affirm[rnd(AFFIRMNUM)]);
                }
                else
                {
                    gameent *f = game::getclient(client::parseplayer(w[pos]));
                    if(f && f != e && f->team == e->team)
                    {
                        e->ai->clear();
                        e->ai->addstate(AI_S_DEFEND, AI_T_ACTOR, f->clientnum, AI_A_PROTECT, d->clientnum);
                        botsay(e, d, "%s, defending %s", affirm[rnd(AFFIRMNUM)], f->name);
                    }
                    else
                    {
                        if(!strcasecmp(w[pos], "the")) pos++;
                        switch(game::gamemode)
                        {
                            case G_CAPTURE:
                            {
                                if(!strcasecmp(w[pos], "flag"))
                                {
                                    loopv(capture::st.flags) if(capture::st.flags[i].team == e->team)
                                    {
                                        e->ai->clear();
                                        e->ai->addstate(AI_S_DEFEND, AI_T_AFFINITY, i, AI_A_PROTECT, d->clientnum);
                                        botsay(e, d, "%s, defending the flag", affirm[rnd(AFFIRMNUM)]);
                                        break;
                                    }
                                }
                                else botsay(e, d, "Usage: me, here, or flag");
                                break;
                            }
                            case G_BOMBER:
                            {
                                if(!strcasecmp(w[pos], "goal") || !strcasecmp(w[pos], "base"))
                                {
                                    loopv(bomber::st.flags) if(!isbomberaffinity(bomber::st.flags[i]) && bomber::st.flags[i].team == e->team)
                                    {
                                        e->ai->clear();
                                        e->ai->addstate(AI_S_DEFEND, AI_T_AFFINITY, i, AI_A_PROTECT, d->clientnum);
                                        botsay(e, d, "%s, defending the goal", affirm[rnd(AFFIRMNUM)]);
                                        break;
                                    }
                                }
                                else botsay(e, d, "Usage: me, here, or goal");
                                break;
                            }
                            default: botsay(e, d, "Usage: me, or here"); break;
                        }
                    }
                }
            }
            else if(!strcasecmp(w[pos], "attack"))
            {
                pos++;
                if(!strcasecmp(w[pos], "the")) pos++;
                switch(game::gamemode)
                {
                    case G_CAPTURE:
                    {
                        if(!strcasecmp(w[pos], "flag"))
                        {
                            loopv(capture::st.flags) if(capture::st.flags[i].team != e->team)
                            {
                                e->ai->clear();
                                e->ai->addstate(AI_S_PURSUE, AI_T_AFFINITY, i, AI_A_HASTE, d->clientnum);
                                botsay(e, d, "%s, attacking the flag", affirm[rnd(AFFIRMNUM)]);
                                break;
                            }
                        }
                        else botsay(e, d, "Sorry, flag is the only option");
                        break;
                    }
                    case G_BOMBER:
                    {
                        if(!strcasecmp(w[pos], "goal") || !strcasecmp(w[pos], "base"))
                        {
                            loopv(bomber::st.flags) if(!isbomberaffinity(bomber::st.flags[i]) && bomber::st.flags[i].team != e->team)
                            {
                                e->ai->clear();
                                e->ai->addstate(AI_S_PURSUE, AI_T_AFFINITY, i, AI_A_HASTE, d->clientnum);
                                botsay(e, d, "%s, attacking the goal", affirm[rnd(AFFIRMNUM)]);
                                break;
                            }
                        }
                        else if(!strcasecmp(w[pos], "ball") || !strcasecmp(w[pos], "bomb"))
                        {
                            loopv(bomber::st.flags) if(isbomberaffinity(bomber::st.flags[i]))
                            {
                                e->ai->clear();
                                e->ai->addstate(AI_S_PURSUE, AI_T_AFFINITY, i, AI_A_HASTE, d->clientnum);
                                botsay(e, d, "%s, attacking the ball", affirm[rnd(AFFIRMNUM)]);
                                break;
                            }
                        }
                        else botsay(e, d, "Usage: goal, or ball");
                        break;
                    }
                    default: botsay(e, d, "Sorry, no attack directions in this game type"); break;
                }
            }
            else if(!strcasecmp(w[pos], "stand") || !strcasecmp(w[pos], "crouch") || !strcasecmp(w[pos], "dance"))
            {
                int state = AI_O_STAND, act = AI_A_NORMAL;
                const char *cmd = "stand";
                if(!strcasecmp(w[pos], "crouch"))
                {
                    state = AI_O_CROUCH;
                    cmd = "crouch";
                }
                else if(!strcasecmp(w[pos], "dance"))
                {
                    state = AI_O_DANCE;
                    act = AI_A_HASTE;
                    cmd = "dance";
                }
                pos++;
                if(!strcasecmp(w[pos], "here"))
                {
                    e->ai->clear();
                    e->ai->addstate(AI_S_OVERRIDE, AI_T_NODE, d->lastnode, act, d->clientnum, state);
                    botsay(e, d, "%s, will %s at your position (%d)", affirm[rnd(AFFIRMNUM)], cmd, d->lastnode);
                }
                else if(!strcasecmp(w[pos], "with") || !strcasecmp(w[pos], "next"))
                {
                    pos++;
                    if(!strcasecmp(w[pos], "me"))
                    {
                        e->ai->clear();
                        e->ai->addstate(AI_S_OVERRIDE, AI_T_ACTOR, d->clientnum, act, d->clientnum, state);
                        botsay(e, d, "%s, will %s next to you", affirm[rnd(AFFIRMNUM)], cmd);
                    }
                    else
                    {
                        gameent *f = game::getclient(client::parseplayer(w[pos]));
                        if(f && f != e)
                        {
                            e->ai->clear();
                            e->ai->addstate(AI_S_OVERRIDE, AI_T_ACTOR, f->clientnum, act, d->clientnum, state);
                            botsay(e, d, "%s, will %s next to %s", affirm[rnd(AFFIRMNUM)], cmd, f->name);
                        }
                    }
                }
            }
            else if(!strcasecmp(w[pos], "forget"))
            {
                loopvrev(e->ai->state) if(e->ai->state[i].owner == d->clientnum) e->ai->state.remove(i);
                botsay(e, d, "%s, %s", affirm[rnd(AFFIRMNUM)], quip_forget[rnd(QUIPFORGETNUM)]);
            }
            else if(!strcasecmp(w[pos], "reset"))
            {
                e->ai->reset(true, false);
                botsay(e, d, "%s, %s", affirm[rnd(AFFIRMNUM)], quip_reset[rnd(QUIPRESETNUM)]);
            }
            else botsay(e, d, "Usage: defend, attack, stand, crouch, dance, forget, or reset");
        }
        loopi(numargs) DELETEA(w[i]);
    }

}
