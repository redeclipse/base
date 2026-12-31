#include "game.h"

// SpecTV: picks the Subject first, by how interesting each player and loose Objective is,
// then the best Shot of them from the map's cameras or a chase behind them, and cuts like a broadcast.
namespace spectv
{
    FVAR(IDF_PERSIST, spectvaimleadmax, 0, 64.f, 1024); // the furthest ahead of a Subject SpecTV aims

    VAR(IDF_PERSIST, spectvinterestmultitime, 0, 4000, 60000); // how soon after the last a kill counts towards spectvinterestmultikill
    FVAR(IDF_PERSIST, spectvinterestengagedist, 0, 600.f, 4096); // how near an enemy counts for spectvinterestengaged
    FVAR(IDF_PERSIST, spectvinteresttopspeed, 1, 150.f, 1000); // the speed that earns spectvinterestspeed in full, half of which counts an Objective as moving
    VAR(IDF_PERSIST, spectvinterestconvergemax, 0, 4, 64); // the most players counted for spectvinterestconverge
    FVAR(IDF_PERSIST, spectvinterestconvergedist, 0, 400.f, 4096); // how near a loose Objective players must be to count for spectvinterestconverge

    VAR(IDF_PERSIST, spectvsubjectfoetime, 0, 3000, 60000); // a player traded damage with this recently is the Subject's opponent
    VAR(IDF_PERSIST, spectvsubjectthink, 0, 250, 10000); // how often interest, Subjects and opponents are ranked again

    #define TOUR_PASTMAX 32
    #define SHOT_NONE -1
    #define SHOT_CHASE -2            // trailing behind the Subject
    #define SHOT_WIDE -3             // high and to the side of the action
    #define SHOT_SHOULDER -4         // behind the Subject, looking past them at a close opponent
    #define SHOT_ORBIT -5            // a slow arc around the action, for the aftermath of a death and intermission
    FVAR(IDF_PERSIST, spectvgenwallgap, 0, 8.f, 128); // how far a Generated shot's camera keeps from walls
    FVAR(IDF_PERSIST, spectvgentripodgap, 0, 32.f, 256); // how far from walls a wide shot's camera, which stays put, is placed
    FVAR(IDF_PERSIST, spectvgenradius, 1, 6.f, 32); // the size of a Generated shot's camera, which slides along walls rather than passing into them
    FVAR(IDF_PERSIST, spectvgenstep, 1, 4.f, 64); // how far apart a Generated shot's camera checks its way
    FVAR(IDF_PERSIST, spectvgenwidemax, 64, 650.f, 4096); // a wide shot stays put, so has lost the action once it's this far away
    FVAR(IDF_PERSIST, spectvgenwidemin, 0, 72.f, 1024); // a wide shot hemmed in closer to the action than this isn't wide
    FVAR(IDF_PERSIST, spectvgenroom, 0, 24.f, 256); // a Generated shot's camera is only placed, and only moves, where it has this much room on every side
    FVAR(IDF_PERSIST, spectvgenfullreach, 0, 0.9f, 1); // a chase or shoulder shot pushed in nearer than this share of its distance has no room
    FVAR(IDF_PERSIST, spectvgensteep, 0, 55.f, 89); // a wide shot looking down more steeply than this has lost the action below it
    VAR(IDF_PERSIST, spectvshotretry, 0, 250, 10000); // after finding nothing better to cut to, SpecTV looks again no sooner than this
    VAR(IDF_PERSIST, spectvshotcoverpoints, 1, 8, 64); // how many points around the Subject are checked for spectvshotcover
    FVAR(IDF_PERSIST, spectvshotclutternear, 0, 0.5f, 1); // geometry only clutters a view when it's nearer than this share of the Subject's distance
    FVAR(IDF_PERSIST, spectvshotjumpnear, 0, 64.f, 1024); // the next Shot never looks from nearer than this to the last, which reads as the camera jumping whichever way it then faces
    FVAR(IDF_PERSIST, spectvshotmindist, 1, 16.f, 512); // the nearest a Map camera can be to the Subject
    FVAR(IDF_PERSIST, spectvshotmaxdist, 64, 1024.f, 8192); // the furthest a Map camera can be from the Subject, unless it sets its own
    VAR(IDF_PERSIST, spectvshotchecks, 1, 48, 1000); // the most cameras tested for sight on one cut, nearest the ideal distance first
    FVAR(IDF_PERSIST, spectvshotframe, 0.1f, 0.85f, 1); // the share of the view the Subject must be inside to count as framed
    VAR(IDF_PERSIST, spectvshotclutterlost, 0, 400, 30000); // a Shot is cut this soon once geometry fills its view
    VAR(IDF_PERSIST, spectvshotrailsteps, 1, 3, 20); // how many times over the Shot a Map camera on a rail is judged where it will be, spectvshotrailstep apart
    VAR(IDF_PERSIST, spectvshotrailstep, 100, 1000, 10000); // how far apart in time the spectvshotrailsteps are
    VAR(IDF_PERSIST, spectvshotrailahead, 0, 500, 10000); // a Map camera on a rail about to lose the Subject this soon counts as losing them now
    VAR(IDF_PERSIST, spectvzoomhidden, 0, 300, 30000); // a Map camera widens back out once a Subject in frame has been behind something this long, rather than zoom in on a wall
    FVAR(IDF_PERSIST, spectvpacecalm, 0.1f, 4/3.f, 10); // how many times longer Shots and Subjects are held at a calm spectvpace
    FVAR(IDF_PERSIST, spectvpacebusy, 0.1f, 0.75f, 10); // how many times longer Shots and Subjects are held at a busy spectvpace; below 1 is shorter
    VAR(IDF_PERSIST, spectvtourpast, 1, 3, TOUR_PASTMAX); // a Tour's next Shot looks from as far as it can from this many of its last
    FVAR(IDF_PERSIST, spectvtourrails, 0, 1.5f, 10); // how much a Tour favours a Map camera on a rail, which moves; 1 = no more than others
    FVAR(IDF_PERSIST, spectvtourobjective, 0, 1.5f, 10); // how much a Tour favours a Shot of an Objective; 1 = no more than others
    FVAR(IDF_PERSIST, spectvtoursamekind, 0, 0.8f, 10); // in a Tour, a Generated shot of the same kind as the last is worth this much of another
    VAR(IDF_PERSIST, spectvtourplaces, 1, 4, 64); // the most places a Tour tries on one cut on a map without cameras, passing over those it found no Shot of
    VAR(IDF_PERSIST, spectvtourretry, 0, 2000, 60000); // after finding no Shot, a Tour looks again no sooner than this
    VAR(IDF_PERSIST, spectvtourrailsteps, 1, 5, 32); // how many times a Tour judges a Map camera on a rail over its Shot, which runs its full length
    FVAR(IDF_PERSIST, spectvtourpassnear, 0, 64.f, 1024); // a Tour's Map camera on a rail passing nearer than this to what it turns to has to whip round
    FVAR(IDF_PERSIST, spectvtourstartgap, 0, 128.f, 1024); // player starts nearer than this to one already listed are the same place to a Tour
    FVAR(IDF_PERSIST, spectvtourstartheight, 0, 16.f, 256); // how far above the floor a Tour looks at a player start
    FVAR(IDF_PERSIST, spectvtourviewdist, 1, 512.f, 4096); // how far a Tour's Map camera is judged to look when nothing in particular is in its view
    FVAR(IDF_PERSIST, spectvtouropendist, 1, 256.f, 4096); // a Tour's view must see further than this through its middle, or three quarters of the way to what it looks at if that's nearer

    // the look of the broadcast
    FVAR(IDF_PERSIST, spectvaimpointtime, 0.05f, 0.45f, 5); // seconds the point SpecTV aims at takes to settle on a Subject that moved, before spectvsmooth
    FVAR(IDF_PERSIST, spectvaimturntime, 0.05f, 0.35f, 5); // seconds SpecTV's view takes to settle on the point it aims at, before spectvsmooth
    FVAR(IDF_PERSIST, spectvaimturnmax, 10, 120, 1000); // fastest SpecTV's view turns, in degrees a second
    FVAR(IDF_PERSIST, spectvaimdeadzone, 0, 4, 45); // how many degrees the point SpecTV aims at can drift from the middle of the view before the view turns
    FVAR(IDF_PERSIST, spectvaimopponent, 0, 0.35f, 1); // how far towards the opponent SpecTV aims, so the Subject and opponent are both framed; 0 = at the Subject, 1 = at the opponent
    FVAR(IDF_PERSIST, spectvaimlead, 0, 0.4f, 2); // seconds of movement SpecTV aims ahead of a Subject with no opponent
    VAR(IDF_PERSIST, spectvshotmin, 500, 3000, 60000); // shortest SpecTV holds a Shot whose Subject is in frame but hidden, at normal spectvpace
    VAR(IDF_PERSIST, spectvshotmax, 1000, 11000, 120000); // longest SpecTV holds one Shot before cutting, at normal spectvpace
    VAR(IDF_PERSIST, spectvhold, 0, 6000, 60000); // shortest SpecTV keeps watching one Subject before changing to a more interesting one, at normal spectvpace
    VAR(IDF_PERSIST, spectvsubjectaftermath, 0, 2000, 30000); // how long SpecTV holds on a Subject's death, framing the killer
    VAR(IDF_PERSIST, spectvintermwinner, 1000, 7000, 60000); // how long SpecTV shows the winner at intermission, each time it returns to them
    VAR(IDF_PERSIST, spectvintermrunnerup, 1000, 3500, 60000); // how long SpecTV shows each runner-up at intermission, between returns to the winner
    VAR(IDF_PERSIST, spectvintermpodium, 1, 3, 16); // how many players from the top SpecTV shows at intermission, winner included
    VAR(IDF_PERSIST, spectvfadetime, 0, 600, 5000); // how long SpecTV fades in from black on a change of context, such as starting to watch or the match ending
    FVAR(IDF_PERSIST, spectvgentime, 0.05f, 0.5f, 5); // seconds a Generated shot's camera takes to catch up with the action, before spectvsmooth
    FVAR(IDF_PERSIST, spectvshotchaseturn, 0.05f, 0.8f, 5); // seconds a chase takes to swing round behind the Subject's change of direction, before spectvsmooth
    FVAR(IDF_PERSIST, spectvshotchasedist, 16, 48, 256); // how far a chase trails behind the Subject
    FVAR(IDF_PERSIST, spectvshotchasepitch, -45, 14, 80); // how many degrees above the Subject a chase looks down from
    FVAR(IDF_PERSIST, spectvgenshoulderrange, 0, 450, 2048); // an opponent nearer than this can be shown over the Subject's shoulder, 0 = never
    FVAR(IDF_PERSIST, spectvgenshoulderback, 8, 36, 256); // how far behind the Subject a shoulder shot sits
    FVAR(IDF_PERSIST, spectvgenshoulderside, 0, 14, 128); // how far to the side of the Subject a shoulder shot sits
    FVAR(IDF_PERSIST, spectvgenshoulderup, -64, 10, 128); // how far above the Subject a shoulder shot sits
    FVAR(IDF_PERSIST, spectvgenwidedist, 64, 260, 1024); // how far from the action a wide shot is placed
    FVAR(IDF_PERSIST, spectvgenorbitmin, 0, 64, 1024); // an orbit nearer the action than this has no room
    FVAR(IDF_PERSIST, spectvgenorbitspeed, 0, 9, 90); // how fast an orbit circles the action, in degrees a second
    FVAR(IDF_PERSIST, spectvshotidealdist, 16, 200, 1024); // the distance that frames a player best
    FVAR(IDF_PERSIST, spectvzoommin, 5, 35, 150); // how many degrees a Map camera can narrow its view to, to frame a distant Subject
    FVAR(IDF_PERSIST, spectvzoomtime, 0.05f, 0.8f, 5); // seconds a Map camera's zoom takes to settle, before spectvsmooth
    FVAR(IDF_PERSIST, spectvzoomlost, 0.05f, 1.5f, 5); // seconds a Map camera's zoom takes to widen back out from a Subject hidden behind something, before spectvsmooth
    FVAR(IDF_PERSIST, spectvzoomopponent, 0, 1.6f, 4); // how many times wider than the gap between the Subject and opponent a Map camera keeps its view, 0 = frame the Subject alone
    FVAR(IDF_PERSIST, spectvshotmapcambias, 0.1f, 0.8f, 2); // a Generated shot's score is multiplied by this when weighed against Map cameras; below 1 favours Map cameras
    VAR(IDF_PERSIST, spectvshotfloor, 0, 1000, 30000); // no Shot is cut sooner than this, and only then when the Subject is out of frame
    VAR(IDF_PERSIST, spectvshotlost, 0, 800, 30000); // SpecTV cuts once the Subject has been out of frame this long, longer when spectvsmooth is above 1
    VAR(IDF_PERSIST, spectvshothidden, 0, 1500, 30000); // SpecTV cuts once the Subject has been in frame but behind something this long, once the Shot is past spectvshotmin

    // how the director weighs who to watch and which Shot to cut to, working together
    FVAR(IDF_PERSIST, spectvinterestdecay, 0.1f, 3, 60); // seconds for a player's heat, built from the damage and kills below, to fall to about a third
    FVAR(IDF_PERSIST, spectvinterestdealt, 0, 1, 100); // heat a player gains for each 100 damage they deal
    FVAR(IDF_PERSIST, spectvinteresttaken, 0, 0.6f, 100); // heat a player gains for each 100 damage they take
    FVAR(IDF_PERSIST, spectvinterestkill, 0, 2.5f, 100); // heat a player gains for a kill
    FVAR(IDF_PERSIST, spectvinterestmultikill, 0, 1.5f, 100); // more heat for each further kill soon after the last
    FVAR(IDF_PERSIST, spectvinterestspree, 0, 0.2f, 100); // interest for each kill in a player's current spree
    FVAR(IDF_PERSIST, spectvinterestengaged, 0, 0.8f, 100); // interest for a player with an enemy close and in sight
    FVAR(IDF_PERSIST, spectvinterestcarrier, 0, 2, 100); // interest for a player carrying an Objective
    FVAR(IDF_PERSIST, spectvinterestcontest, 0, 1, 100); // interest for a player on a point being fought over
    FVAR(IDF_PERSIST, spectvinterestspeed, 0, 0.3f, 100); // interest for a player moving fast, in full at a fast run
    FVAR(IDF_PERSIST, spectvinterestloose, 0, 2, 100); // interest for an Objective nobody carries, once dropped or thrown
    FVAR(IDF_PERSIST, spectvinterestloosemoving, 0, 1, 100); // more interest for a loose Objective in flight
    FVAR(IDF_PERSIST, spectvinterestconverge, 0, 0.5f, 100); // more interest for a loose Objective for each player near it, up to spectvinterestconvergemax
    FVAR(IDF_PERSIST, spectvsubjectmargin, 1, 1.4f, 10); // a player or Objective must be this many times as interesting as the Subject, plus spectvsubjectlead, to take over
    FVAR(IDF_PERSIST, spectvsubjectlead, 0, 0.5f, 100); // how much more interesting than spectvsubjectmargin times the Subject a challenger must be to take over
    VAR(IDF_PERSIST, spectvsubjectsustain, 0, 1000, 30000); // how long a challenger must stay more interesting than the Subject to take over
    FVAR(IDF_PERSIST, spectvsubjectkillerbonus, 0, 2, 100); // interest added to the killer of the Subject when choosing the next one
    FVAR(IDF_PERSIST, spectvshotsize, 0, 0.6f, 10); // score for a Shot framing the Subject at spectvshotidealdist
    FVAR(IDF_PERSIST, spectvshotopponent, 0, 0.8f, 10); // score for a Shot framing the opponent too
    FVAR(IDF_PERSIST, spectvshotahead, 0, 0.5f, 10); // score for each of the Subject's next positions a Shot can see, taken off for each it can't
    FVAR(IDF_PERSIST, spectvshotcover, 0, 1, 10); // score for a Shot seeing all of the open ground around the Subject, where they're likely to go next
    FVAR(IDF_PERSIST, spectvshotcoverdist, 16, 96, 1024); // how far around the Subject spectvshotcover looks for open ground
    FVAR(IDF_PERSIST, spectvshotclutter, 0, 48, 512); // geometry this close across a Shot's view, and well nearer than the Subject, is in the way
    FVAR(IDF_PERSIST, spectvshotcluttercost, 0, 0.25f, 10); // score taken off a Shot for each of the eight parts of its view that geometry fills
    VAR(IDF_PERSIST, spectvshotcluttermax, 1, 4, 9); // a Shot with geometry filling this many of the eight parts of its view is ruled out, and cut soon after, 9 = never
    FVAR(IDF_PERSIST, spectvshotjumpangle, 0, 30, 180); // the next Shot must look from at least this many degrees away, or from at least spectvshotjumpdist away
    FVAR(IDF_PERSIST, spectvshotjumpdist, 0, 256, 2048); // the next Shot must look from at least this far away, or from at least spectvshotjumpangle degrees away
    FVAR(IDF_PERSIST, spectvshotsides, 0, 0.6f, 10); // score taken off a Shot that crosses the line between the Subject and their opponent
    FVAR(IDF_PERSIST, spectvshotrecent, 0, 0.4f, 10); // score taken off a camera used in the last two Shots
    FVAR(IDF_PERSIST, spectvshotrailsee, 0, 0.15f, 10); // score for each point along its rail a moving Map camera will see the Subject from
    FVAR(IDF_PERSIST, spectvshotrailhide, 0, 0.3f, 10); // score taken off for each point along its rail a moving Map camera won't see the Subject from

    VAR(IDF_PERSIST, spectvpace, 1, 2, 3); // how quickly SpecTV cuts and changes Subject: 1 = calm, 2 = normal, 3 = busy
    FVAR(IDF_PERSIST, spectvsmooth, 0.25f, 1, 4); // how gently SpecTV turns, moves and zooms, as a multiple of its usual settling times
    VAR(IDF_PERSIST, spectvhud, 0, 1, 1); // SpecTV shows a broadcast HUD rather than the followed player's own
    FVAR(IDF_PERSIST, spectvhudscale, 0.5f, 1, 2); // size of the broadcast HUD, which gamehudscale leaves alone
    VAR(IDF_PERSIST, spectvtourdelay, 0, 2000, 60000); // how long SpecTV waits with nobody to watch before touring the map
    VAR(IDF_PERSIST, spectvfollowself, 0, 1, 2); // while waiting to respawn, SpecTV shows your killer, then your team; 0 = off, 1 = not duel/survivor, 2 = always

    static int paced(int millis) { return spectvpace <= 1 ? int(millis*spectvpacecalm) : (spectvpace >= 3 ? int(millis*spectvpacebusy) : millis); }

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

        aim.point.x = smoothdamp(aim.point.x, target.x, aim.pointvel.x, spectvaimpointtime*spectvsmooth, 0, dt);
        aim.point.y = smoothdamp(aim.point.y, target.y, aim.pointvel.y, spectvaimpointtime*spectvsmooth, 0, dt);
        aim.point.z = smoothdamp(aim.point.z, target.z, aim.pointvel.z, spectvaimpointtime*spectvsmooth, 0, dt);

        vec dir = vec(aim.point).sub(from);
        if(dir.squaredlen() < 1e-4f) return;
        float wantyaw, wantpitch;
        vectoyawpitch(dir.normalize(), wantyaw, wantpitch);

        float offyaw = wrapangle(wantyaw - yaw), offpitch = wantpitch - pitch, off = sqrtf(offyaw*offyaw + offpitch*offpitch);
        float scale = off > spectvaimdeadzone ? (off - spectvaimdeadzone)/off : 0.f; // only turn by as much as the point has left the dead zone

        float goalyaw = yaw + offyaw*scale, goalpitch = pitch + offpitch*scale;
        yaw = smoothdamp(yaw, goalyaw, aim.yawvel, spectvaimturntime*spectvsmooth, spectvaimturnmax, dt);
        pitch = smoothdamp(pitch, goalpitch, aim.pitchvel, spectvaimturntime*spectvsmooth, spectvaimturnmax, dt);
        fixrange(yaw, pitch);
    }

    // eases the view to a direction it's given, as a static-view camera's rail turns it
    static void aimturn(float wantyaw, float wantpitch, float &yaw, float &pitch)
    {
        float dt = curtime/1000.f;
        if(dt <= 0) return;
        yaw = smoothdamp(yaw, yaw + wrapangle(wantyaw - yaw), aim.yawvel, spectvaimturntime*spectvsmooth, spectvaimturnmax, dt);
        pitch = smoothdamp(pitch, wantpitch, aim.pitchvel, spectvaimturntime*spectvsmooth, spectvaimturnmax, dt);
        fixrange(yaw, pitch);
    }

    // views

    static float fovyfor(float fovx) { return 2*atanf(tanf(fovx*0.5f*RAD)/max(aspect, 1e-3f))/RAD; }

    static bool inframe(const vec &from, float yaw, float pitch, const vec &point, float margin = spectvshotframe, float fovx = -1)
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
        float reach = min(spectvshotclutter, subjectdist*spectvshotclutternear);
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

    static vector<vec> tourstarts; // the map's player starts, one for each part of the map

    static void buildtourstarts()
    {
        tourstarts.setsize(0);
        loopv(entities::ents)
        {
            gameentity &e = *(gameentity *)entities::ents[i];
            if(e.type != PLAYERSTART || !entities::isallowed(e)) continue;
            vec pos = vec(e.pos()).addz(spectvtourstartheight);
            bool close = false;
            loopvj(tourstarts) if(tourstarts[j].dist(pos) < spectvtourstartgap) { close = true; break; }
            if(!close) tourstarts.add(pos);
        }
    }

    static void buildmapcams()
    {
        mapcams.setsize(0);
        mapcamsbuilt = true;
        buildtourstarts();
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

    // the way a Map camera looks of its own accord: a static-view one as its rail turns it, any other the way it was placed
    static void mapcamview(const mapcam &c, float &yaw, float &pitch)
    {
        gameentity &e = *(gameentity *)entities::ents[c.ent];
        yaw = e.attrs[2];
        pitch = e.attrs[3];
        if(c.fixed && e.dynamic())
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
        mindist = spectvshotmindist;
        maxdist = spectvshotmaxdist;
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
        heats.growbuf(MAXCLIENTS*4); // all at once, so that adding one never moves another that's in use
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
            hv->heat += spectvinterestdealt*damage/100.f;
            hv->foe = d->clientnum;
            hv->foetime = lastmillis;
        }
        if(hd)
        {
            hd->heat += spectvinteresttaken*damage/100.f;
            hd->foe = v->clientnum;
            hd->foetime = lastmillis;
        }
    }

    struct director
    {
        int subject, subjectobj, subjectsince, challenger, challengesince, lastthink;
        int aftermath, killer, dead;
        int shot, chase, shotstart, lostsince, recent[2], opponent, sidesopponent, nextpick;
        int strap, rival;           // who's at each end of the broadcast HUD's bottom bar: the Subject's end, held while there's none, and the Rival
        bool hidden;                // the Subject is in frame but behind something
        float sides, fov, fovvel, genyaw, genside;
        vec genpos, genvel, genoffset;
        vec campos, camvel;         // where the camera was last frame and how fast it moved since, for the listener's Doppler
        bool camvalid;              // campos is from the current shot, so a cut doesn't read as a leap
        bool active, intermission;
        int waitdeath, waitkiller;  // the viewer's death being shown while they wait to respawn, and who killed them
        int intermstep, intermnext;
        int emptysince;             // when there was last nobody to watch, 0 while there is someone
        bool tour, tourfixed;       // on a Tour, and its Map camera looks its own way as nothing in particular is in its view
        int tourobj;                // the mode's number for the Objective the Tour's Shot shows, or -1, as the list of them is rebuilt as they come and go
        vec tourfocus, tourpast[TOUR_PASTMAX];
        int tourpastn;
        int viewframe;              // the frame the view below was directed for...
        vec viewpos;                // ...kept so a second pass in the same frame, after UI viewports drew with their own cameras, puts it back
        float viewyaw, viewpitch, viewfov, viewrestfov;

        void reset()
        {
            subject = subjectobj = challenger = killer = dead = opponent = sidesopponent = chase = strap = rival = -1;
            subjectsince = challengesince = lastthink = aftermath = shotstart = lostsince = nextpick = 0;
            shot = SHOT_NONE;
            recent[0] = recent[1] = SHOT_NONE;
            sides = fov = fovvel = genyaw = genside = 0;
            genpos = genvel = genoffset = campos = camvel = vec(0, 0, 0);
            camvalid = active = intermission = hidden = false;
            waitdeath = intermstep = intermnext = 0;
            waitkiller = -1;
            viewframe = -1;
            emptysince = tourpastn = 0;
            tour = tourfixed = false;
            tourobj = -1;
            tourfocus = vec(0, 0, 0);
        }
    } tv;

    // what the broadcast HUD shows: the player at the Subject's end, the Rival, and a loose Objective that's the Subject, its team and whether it's moving
    static bool directing() { return tv.active && game::tvmode(); }

    vec camvel() { return directing() ? tv.camvel : vec(0, 0, 0); }
    ICOMMANDV(0, spectvopponent, directing() ? tv.opponent : -1);
    ICOMMANDV(0, spectvstrap, directing() ? tv.strap : -1);
    ICOMMANDV(0, spectvrival, directing() ? tv.rival : -1);
    ICOMMANDV(0, spectvsubjectobj, directing() ? tv.subjectobj : -1);
    ICOMMANDV(0, spectvsubjectobjteam, directing() && objs.inrange(tv.subjectobj) ? objs[tv.subjectobj].team : T_NEUTRAL);
    ICOMMANDV(0, spectvsubjectobjmoving, directing() && objspeed.inrange(tv.subjectobj) && objspeed[tv.subjectobj] > spectvinteresttopspeed*0.5f ? 1 : 0);
    ICOMMANDV(0, spectvtour, directing() && tv.tour ? 1 : 0);
    static int findobj(int index)
    {
        if(index >= 0) loopv(objs) if(objs[i].index == index) return i;
        return -1;
    }
    ICOMMANDV(0, spectvtourobj, directing() && tv.tour && findobj(tv.tourobj) >= 0 ? tv.tourobj : -1); // the mode's number for the Objective the Tour shows, or -1

    struct fadestate
    {
        int start;

        fadestate() : start(0) {}
        void begin() { start = lastmillis ? lastmillis : 1; }
        float amount() const
        {
            if(!start || !game::tvmode()) return 0;
            int age = lastmillis - start;
            return age < 0 || age >= spectvfadetime ? 0.f : 1.f - age/float(spectvfadetime);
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
                hv->multikill = hv->lastkill && lastmillis - hv->lastkill <= spectvinterestmultitime ? hv->multikill + 1 : 0;
                hv->heat += spectvinterestkill + spectvinterestmultikill*hv->multikill;
                hv->lastkill = lastmillis;
            }
        }
        if(tv.subject == d->clientnum && tv.dead != d->clientnum)
        {
            tv.dead = d->clientnum;
            tv.killer = v && v != d ? v->clientnum : -1;
            tv.aftermath = lastmillis + spectvsubjectaftermath;
        }
    }

    static float interest(gameent *d)
    {
        heatstate *h = getheat(d->clientnum);
        if(!h) return 0;
        float score = h->heat + d->spree*spectvinterestspree + min(d->vel.magnitude()/spectvinteresttopspeed, 1.f)*spectvinterestspeed;
        if(h->engaged) score += spectvinterestengaged;
        loopv(objs)
        {
            objective &o = objs[i];
            if(o.owner == d) score += spectvinterestcarrier;
            else if(o.contested && o.radius > 0 && d->o.dist(o.o) <= o.radius) score += spectvinterestcontest;
        }
        return score;
    }

    static int converging(const objective &o)
    {
        int count = 0;
        loopv(game::players) if(canwatch(game::players[i]) && game::players[i]->o.dist(o.o) <= spectvinterestconvergedist) count++;
        return count;
    }

    static float objinterest(int n)
    {
        if(!objs.inrange(n) || !objs[n].loose) return 0;
        float score = spectvinterestloose + min(converging(objs[n]), spectvinterestconvergemax)*spectvinterestconverge;
        if(objspeed.inrange(n) && objspeed[n] > spectvinteresttopspeed*0.5f) score += spectvinterestloosemoving;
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
            float best = spectvinterestengagedist;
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

    static bool anywatchable()
    {
        loopv(game::players) if(canwatch(game::players[i])) return true;
        return false;
    }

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
            if(d->clientnum == bonuscn) s += spectvsubjectkillerbonus;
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
                tv.aftermath = lastmillis + spectvsubjectaftermath;
            }
            return; // a followed player stays the Subject, dead or alive
        }

        if(gs_intermission(game::gamestate))
        { // the winner, with cuts to each runner-up in turn
            static vector<gameent *> podium;
            podium.setsize(0);
            hud::podium(podium, spectvintermpodium);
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
            tv.intermnext = lastmillis + (step%2 && n > 1 ? spectvintermrunnerup : spectvintermwinner);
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
            tv.aftermath = lastmillis + spectvsubjectaftermath;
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
        else loopv(objs) if(objs[i].loose && objs[i].lastowner == d && objs[i].owner != d && objspeed.inrange(i) && objspeed[i] > spectvinteresttopspeed*0.5f)
        { // the Subject threw it: follow the throw
            setsubject(-1, i);
            return;
        }

        float cur = subjectscore(), score;
        int best = bestsubject(tv.subjectobj >= 0 ? -2 - tv.subjectobj : tv.subject, score);
        if(best == -1 || score <= cur*spectvsubjectmargin + spectvsubjectlead) { tv.challenger = -1; return; }
        if(tv.challenger != best)
        {
            tv.challenger = best;
            tv.challengesince = lastmillis;
            return;
        }
        if(lastmillis - tv.challengesince < spectvsubjectsustain || lastmillis - tv.subjectsince < paced(spectvhold)) return;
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
            float best = spectvinterestconvergedist;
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
        gameent *foe = h->foe >= 0 && lastmillis - h->foetime <= spectvsubjectfoetime ? game::getclient(h->foe) : NULL;
        if(canwatch(foe) && isenemy(d, foe)) tv.opponent = foe->clientnum;
        else if(h->nearest >= 0 && canwatch(game::getclient(h->nearest))) tv.opponent = h->nearest;
    }

    // whether a player can be the Rival opposite d, the player at the Subject's end: an enemy of theirs, or of a loose Objective's team
    static bool canrival(gameent *e, gameent *d)
    {
        if(!canwatch(e) || e == d) return false;
        if(tv.subjectobj >= 0 && objs.inrange(tv.subjectobj))
        {
            int team = objs[tv.subjectobj].team;
            return team == T_NEUTRAL || !m_team(game::gamemode, game::mutators) || e->team != team;
        }
        return !d || isenemy(d, e);
    }

    // the Rival, shown opposite the Subject on the broadcast HUD: the fallen Subject opposite their killer, the Opponent, the last Rival
    // while they live, or the most interesting enemy
    static void thinkrival()
    {
        if(gs_intermission(game::gamestate)) { tv.rival = -1; return; }
        if(tv.dead >= 0 && tv.dead != tv.strap && game::getclient(tv.dead)) { tv.rival = tv.dead; return; }
        gameent *d = tv.strap >= 0 ? game::getclient(tv.strap) : NULL, *o = tv.opponent >= 0 ? game::getclient(tv.opponent) : NULL;
        if(canwatch(o) && o != d) { tv.rival = tv.opponent; return; }
        if(tv.rival >= 0 && canrival(game::getclient(tv.rival), d)) return;
        tv.rival = -1;
        float best = -1;
        loopv(game::players)
        {
            gameent *e = game::players[i];
            if(!canrival(e, d)) continue;
            float s = interest(e);
            if(s > best) { best = s; tv.rival = e->clientnum; }
        }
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
        if(hasopp && viewangle(from, focus, opp) <= min(curfov, fovy)*0.5f*spectvshotframe*0.8f) return vec(opp).sub(focus).mul(spectvaimopponent).add(focus);
        gameent *d = tv.dead < 0 && tv.subjectobj < 0 ? subjectplayer() : NULL;
        if(d)
        {
            vec lead = vec(d->vel).mul(spectvaimlead);
            if(lead.magnitude() > spectvaimleadmax) lead.normalize().mul(spectvaimleadmax);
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
        else if(vec2(d->vel.x, d->vel.y).magnitude() > spectvinteresttopspeed*0.3f) vectoyawpitch(vec(d->vel.x, d->vel.y, 0).normalize(), yaw, pitch);
        return yaw;
    }

    // pulls a camera in towards what it watches until it's clear of walls, returning how far out it ended up
    static float clearof(const vec &anchor, vec &pos, float gap = spectvgenwallgap)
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
            }
        } c;
        c.height = c.zradius = c.radius = c.xradius = c.yradius = spectvgenradius;
        c.o = from;
        vec dir = vec(to).sub(from);
        float dist = dir.magnitude();
        if(dist <= 0) return from;
        dir.div(dist);
        if(!physics::movecamera(&c, dir, dist, spectvgenstep)) loopi(3)
        {
            float rest = to[i] - c.o[i];
            if(fabs(rest) < 0.01f) continue;
            vec axis(0, 0, 0);
            axis[i] = rest > 0 ? 1 : -1;
            physics::movecamera(&c, axis, fabs(rest), spectvgenstep);
        }
        return c.o;
    }

    // whether a camera has room on every side, so it never fills the view with a wall or ceiling, or touches one
    static bool roomy(const vec &pos)
    {
        static const vec dirs[6] = { vec(1, 0, 0), vec(-1, 0, 0), vec(0, 1, 0), vec(0, -1, 0), vec(0, 0, 1), vec(0, 0, -1) };
        loopi(6)
        {
            float hit = raycube(pos, dirs[i], spectvgenroom, RAY_CLIPMAT|RAY_POLY);
            if(hit >= 0 && hit < spectvgenroom) return false;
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
        float hit = raycube(from, dir, dist + spectvgenradius, RAY_CLIPMAT|RAY_POLY);
        return hit < 0 || hit >= dist + spectvgenradius;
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
                pos = vec(yaw*RAD, widepitches[clamp(int(side), 0, 2)]*RAD).mul(spectvgenwidedist).add(anchor);
                clearof(anchor, pos, spectvgentripodgap);
                pos = slidecam(focus, pos);
                return pos.dist(anchor) >= spectvgenwidemin && cansee(pos, focus) && roomy(pos);
            }
            case SHOT_SHOULDER:
            {
                if(!chase || !hasopp) return false;
                anchor = chase->headpos();
                vec back = vec(anchor).sub(opp);
                back.z = 0;
                if(back.iszero()) return false;
                back.normalize();
                vec across = vec(-back.y, back.x, 0).mul(spectvgenshoulderside*side);
                vec want = vec(back).mul(spectvgenshoulderback).add(across).add(anchor).addz(spectvgenshoulderup);
                pos = slidecam(anchor, want);
                return pos.dist(want) <= spectvgenshoulderback*(1 - spectvgenfullreach) && roomy(pos);
            }
            case SHOT_CHASE:
            {
                if(!chase) return false;
                anchor = chase->headpos();
                pos = slidecam(anchor, vec(yaw*RAD, -spectvshotchasepitch*RAD).mul(-spectvshotchasedist).add(anchor));
                return pos.dist(anchor) >= spectvshotchasedist*spectvgenfullreach && roomy(pos);
            }
            case SHOT_ORBIT:
            {
                anchor = focus;
                int k = clamp(int(side), 0, 1);
                pos = vec(yaw*RAD, orbitpitches[k]*RAD).mul(orbitdists[k]).add(anchor);
                clearof(anchor, pos, spectvgenroom);
                pos = slidecam(anchor, pos);
                return pos.dist(anchor) >= spectvgenorbitmin && roomy(pos);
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
        float width = 2*spectvshotidealdist*tanf(game::specfov*0.5f*RAD), dist = max(pos.dist(focus), 1.f);
        if(hasopp) width = max(width, focus.dist(opp)*spectvzoomopponent);
        return clamp(2*atanf(width*0.5f/dist)/RAD, min(spectvzoommin, widest), widest);
    }

    // how much of the open ground around the Subject a camera sees, so it keeps them in view as they move about
    static float coverage(const vec &pos, const vec &focus)
    {
        int open = 0, seen = 0;
        loopi(spectvshotcoverpoints)
        {
            vec dir(i*360.f/spectvshotcoverpoints*RAD, 0.f), p;
            float hit = raycube(focus, dir, spectvshotcoverdist, RAY_CLIPMAT|RAY_POLY);
            p = vec(dir).mul(hit >= 0 && hit < spectvshotcoverdist ? max(hit - spectvgenwallgap, 0.f) : spectvshotcoverdist).add(focus);
            if(p.dist(focus) < spectvshotcoverdist*0.5f) continue; // a wall, not ground to move into
            open++;
            if(cansee(pos, p)) seen++;
        }
        return open ? seen/float(open) : 1.f;
    }

    static float scoreshot(const vec &pos, const vec &focus, bool hasopp, const vec &opp, int id, bool fixed, float fyaw, float fpitch, bool jumpcheck, const vec &vel, float fov, bool recentcost = true)
    {
        if(!cansee(pos, focus)) return -1;
        vec aimat = aimpoint(pos, focus, hasopp, opp);
        float yaw = fyaw, pitch = fpitch;
        if(!fixed) vectoyawpitch(vec(aimat).sub(pos).normalize(), yaw, pitch);
        if(id == SHOT_WIDE && pitch < -spectvgensteep*0.8f) return -1; // would soon be looking straight down on them
        if(!inframe(pos, yaw, pitch, focus, spectvshotframe, fov)) return -1;
        if(jumpcheck && tv.shot != SHOT_NONE)
        {
            float turned = acosf(clamp(vec(yaw*RAD, pitch*RAD).dot(vec(camera1->yaw*RAD, camera1->pitch*RAD)), -1.f, 1.f))/RAD;
            if((turned < spectvshotjumpangle && pos.dist(camera1->o) < spectvshotjumpdist) || pos.dist(camera1->o) < spectvshotjumpnear) return -1;
        }
        float dist = pos.dist(focus)*tanf(fov*0.5f*RAD)/tanf(game::specfov*0.5f*RAD), // as near as the zoom makes it look
              size = 1 - clamp(fabs(logf(max(dist, 1.f)/spectvshotidealdist))/logf(4.f), 0.f, 1.f), score = 1 + size*spectvshotsize;
        if(hasopp && inframe(pos, yaw, pitch, opp, spectvshotframe, fov) && cansee(pos, opp)) score += spectvshotopponent;
        if(hasopp && tv.sides != 0 && tv.sidesopponent == tv.opponent && sideof(focus, opp, pos)*tv.sides < 0) score -= spectvshotsides;
        if(recentcost && (id == tv.recent[0] || id == tv.recent[1])) score -= spectvshotrecent;
        loopi(2)
        { // will it still see them where they're heading?
            vec ahead = vec(vel).mul(0.75f*(i+1)).add(focus);
            score += cansee(pos, ahead) && inframe(pos, yaw, pitch, ahead, 1, fov) ? spectvshotahead : -spectvshotahead;
        }
        int cluttered = clutter(pos, yaw, pitch, pos.dist(focus), fov);
        if(cluttered >= spectvshotcluttermax) return -1;
        return score + coverage(pos, focus)*spectvshotcover - cluttered*spectvshotcluttercost;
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
            c.order = fabs(logf(max(dist, 1.f)/spectvshotidealdist));
        }
        cands.sort(candorder);

        int best = SHOT_NONE;
        float bestscore = -1;
        loopv(cands)
        {
            if(i >= spectvshotchecks) break;
            mapcam &c = mapcams[cands[i].id];
            float yaw = 0, pitch = 0;
            if(c.fixed) mapcamview(c, yaw, pitch);
            vec pos = mapcampos(c);
            float fov = zoomfov(pos, focus, hasopp, opp, mapcamfov(c)), score = scoreshot(pos, focus, hasopp, opp, cands[i].id, c.fixed, yaw, pitch, jumpcheck, vel, fov);
            if(score > 0 && c.railed)
            { // a rail camera is only as good as where the rail takes it
                float mindist, maxdist;
                mapcamrange(c, mindist, maxdist);
                loopk(spectvshotrailsteps)
                {
                    vec ahead;
                    float ayaw, apitch;
                    if(!mapcamahead(c, (k+1)*spectvshotrailstep, ahead, ayaw, apitch)) break;
                    float dist = ahead.dist(focus);
                    bool sees = dist >= mindist && dist <= maxdist && cansee(ahead, focus) && (!c.fixed || inframe(ahead, ayaw, apitch, focus, 1, fov));
                    score += sees ? spectvshotrailsee : -spectvshotrailhide;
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
                if(score > 0 && score*spectvshotmapcambias > bestscore) { bestscore = score*spectvshotmapcambias; best = SHOT_CHASE; pendinggen.shot = SHOT_CHASE; pendinggen.yaw = yaw; pendinggen.side = 0; }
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
            if(score > 0 && score*spectvshotmapcambias > bestscore) { bestscore = score*spectvshotmapcambias; best = SHOT_WIDE; pendinggen.shot = SHOT_WIDE; pendinggen.yaw = yaw; pendinggen.side = j; }
        }
        if(!interm && chase && hasopp && tv.dead < 0 && focus.dist(opp) <= spectvgenshoulderrange) loopi(2)
        {
            vec anchor, pos;
            float side = (i ? -1 : 1)*chase->handside();
            if(!genwant(SHOT_SHOULDER, 0, side, focus, hasopp, opp, chase, anchor, pos)) continue;
            float score = scoreshot(pos, focus, hasopp, opp, SHOT_SHOULDER, false, 0, 0, jumpcheck, vel, game::specfov);
            if(score > 0 && score*spectvshotmapcambias > bestscore) { bestscore = score*spectvshotmapcambias; best = SHOT_SHOULDER; pendinggen.shot = SHOT_SHOULDER; pendinggen.yaw = 0; pendinggen.side = side; }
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
                if(score > 0 && score*spectvshotmapcambias > bestscore) { bestscore = score*spectvshotmapcambias; best = SHOT_ORBIT; pendinggen.shot = SHOT_ORBIT; pendinggen.yaw = oyaw; pendinggen.side = j; }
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
            tv.genyaw = smoothdamp(tv.genyaw, tv.genyaw + wrapangle(want - tv.genyaw), tv.genside, spectvshotchaseturn*spectvsmooth, spectvaimturnmax, secs);
            offset = vec(tv.genyaw*RAD, -spectvshotchasepitch*RAD).mul(-spectvshotchasedist);
        }
        else if(tv.shot == SHOT_ORBIT)
        {
            float yaw, pitch;
            vectoyawpitch(vec(offset).normalize(), yaw, pitch);
            offset = vec((yaw + spectvgenorbitspeed*secs)*RAD, pitch*RAD).mul(offset.magnitude());
        }
        else if(tv.shot == SHOT_SHOULDER && hasopp)
        { // stays behind the Subject as they and their opponent move around each other
            vec want;
            if(genwant(SHOT_SHOULDER, 0, tv.genside, focus, hasopp, opp, chase, anchor, want)) offset = vec(want).sub(anchor);
        }
        vec want = vec(anchor).add(offset), test = want;
        bool open = clearof(anchor, test, spectvgenroom) >= offset.magnitude()*spectvgenfullreach && roomy(want);
        if(open && tv.shot == SHOT_ORBIT) tv.genoffset = offset; // an orbit that meets a wall waits there for the action to move
        if(!open) want = tv.genpos; // no room: stop and turn to follow, which is cut away from if they're lost
        vec next = tv.genpos, vel = tv.genvel;
        next.x = smoothdamp(next.x, want.x, vel.x, spectvgentime*spectvsmooth, 0, secs);
        next.y = smoothdamp(next.y, want.y, vel.y, spectvgentime*spectvsmooth, 0, secs);
        next.z = smoothdamp(next.z, want.z, vel.z, spectvgentime*spectvsmooth, 0, secs);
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
        tv.camvalid = false;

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
        if(mapcams.inrange(shot) && (mapcams[shot].fixed || tv.tourfixed)) mapcamview(mapcams[shot], yaw, pitch);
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
        bool toofar = hasshot && tv.shot == SHOT_WIDE && pos.dist(focus) > spectvgenwidemax; // it stays put, so the action can leave it behind
        bool blocked = hasshot && clutter(pos, camera1->yaw, camera1->pitch, pos.dist(focus)) >= spectvshotcluttermax,
             steep = tv.shot == SHOT_WIDE && camera1->pitch < -spectvgensteep,
             framed = hasshot && !blocked && !steep && !toofar && inframe(pos, camera1->yaw, camera1->pitch, focus, 1), seen = framed && cansee(pos, focus);
        if(seen && mapcams.inrange(tv.shot) && mapcams[tv.shot].railed)
        { // cut before the rail carries the camera behind something
            vec ahead;
            float ayaw, apitch;
            if(mapcamahead(mapcams[tv.shot], spectvshotrailahead, ahead, ayaw, apitch) && !cansee(ahead, focus)) seen = framed = false;
        }
        tv.hidden = framed && !seen;
        if(seen) tv.lostsince = 0;
        else
        {
            if(!tv.lostsince) tv.lostsince = lastmillis;
        }

        int age = lastmillis - tv.shotstart;
        int lostfor = tv.lostsince ? lastmillis - tv.lostsince : 0;
        bool lost = framed ? age >= paced(spectvshotmin) && lostfor >= spectvshothidden : lostfor >= (blocked ? spectvshotclutterlost : spectvshotlost*max(spectvsmooth, 1.f)), // a gentler camera is given longer to catch up
             cut = !hasshot || (age >= spectvshotfloor && (lost || (tv.shot == SHOT_CHASE && tv.subject >= 0 && tv.chase != tv.subject && tv.dead < 0)));
        bool timeup = hasshot && age >= paced(spectvshotmax);
        if(!cut && !timeup) return;
        if(hasshot && lastmillis < tv.nextpick) return; // nothing better a moment ago: don't search every frame while holding

        int next = pickshot(focus, chase, hasopp, opp, true);
        if(next == SHOT_NONE) next = pickshot(focus, chase, hasopp, opp, false); // allow a jump cut over showing nothing
        if(next == SHOT_NONE)
        {
            tv.nextpick = lastmillis + spectvshotretry;
            if(hasshot && (seen || timeup)) return; // nothing better: hold this one
            if(!chase || (tv.shot == SHOT_CHASE && tv.chase == chase->clientnum)) return;
            next = SHOT_CHASE; // never stay on a view of nothing
        }
        cutto(next, chase, focus, hasopp, opp);
    }

    // the Tour: slow Shots around the map while there's nobody to watch

    // how far a spot is from where the Tour last looked
    static float tourfresh(const vec &pos)
    {
        float best = camera1->o.dist(pos);
        loopi(tv.tourpastn) best = min(best, tv.tourpast[i].dist(pos));
        return max(best, 1.f);
    }

    static void tourremember(const vec &pos)
    {
        for(int i = spectvtourpast-1; i > 0; i--) tv.tourpast[i] = tv.tourpast[i-1];
        tv.tourpast[0] = pos;
        tv.tourpastn = min(tv.tourpastn + 1, spectvtourpast);
    }

    // whether a Tour's view looks out at something, rather than down at the floor or into a wall, 0 lookdist for a view of nothing in particular;
    // only the middle of the view counts, as the walls of a corridor fill its edges however good the view down it
    static bool tourview(const vec &pos, float yaw, float pitch, float lookdist)
    {
        if(pitch < -spectvgensteep) return false;
        float reach = lookdist > 0 ? min(spectvtouropendist, lookdist*0.75f) : spectvtouropendist, hit = raycube(pos, vec(yaw*RAD, pitch*RAD), reach, RAY_CLIPMAT|RAY_POLY);
        return hit < 0 || hit >= reach;
    }

    // whether a rail camera turning to a point gets too close, or right over it, between two places on the rail, where it has to whip round
    static bool tourpassover(const vec &from, const vec &to, const vec &look)
    {
        vec2 seg(to.x - from.x, to.y - from.y), rel(look.x - from.x, look.y - from.y);
        float len = seg.squaredlen(), t = len > 0 ? clamp(rel.dot(seg)/len, 0.f, 1.f) : 0.f;
        vec closest = vec(to).sub(from).mul(t).add(from); // nearest across the floor, where it looks down most steeply
        if(closest.dist(look) < spectvtourpassnear) return true;
        float yaw, pitch;
        vectoyawpitch(vec(look).sub(closest).normalize(), yaw, pitch);
        return pitch < -spectvgensteep;
    }

    // the Map camera a Tour cuts to: from as far as it can from where it last looked from, and better on a rail or showing an Objective,
    // looking at the nearest Objective in its range, or else the furthest player start, or its own way when it sees neither
    static int tourmapcam(int &obj, bool &ownway, vec &focus)
    {
        static vector<shotcand> cands;
        cands.setsize(0);
        loopv(mapcams)
        {
            if(i == tv.shot || !entities::ents.inrange(mapcams[i].ent)) continue;
            shotcand &c = cands.add();
            c.id = i;
            c.order = -tourfresh(mapcampos(mapcams[i]))*(mapcams[i].railed ? spectvtourrails : 1);
        }
        cands.sort(candorder); // freshest first, so the sight checks stop as soon as nothing left can win
        int best = SHOT_NONE;
        float bestscore = 0;
        for(int ci = 0; ci < cands.length(); ci++)
        {
            int i = cands[ci].id;
            mapcam &c = mapcams[i];
            vec pos = mapcampos(c);
            float fresh = -cands[ci].order;
            if(fresh*max(spectvtourobjective, 1.f) <= bestscore) break;
            float yaw, pitch, mindist, maxdist, fov = mapcamfov(c);
            mapcamview(c, yaw, pitch);
            mapcamrange(c, mindist, maxdist);
            int cobj = -1, cstart = -1;
            float cdist = maxdist;
            loopvj(objs)
            {
                float dist = pos.dist(objs[j].o);
                if(dist < mindist || dist > cdist || (c.fixed && !inframe(pos, yaw, pitch, objs[j].o, spectvshotframe, fov)) || !cansee(pos, objs[j].o)) continue;
                cobj = j;
                cdist = dist;
            }
            if(cobj < 0 && !c.fixed && fresh > bestscore)
            { // the furthest, which looks out across the map rather than down at the floor
                cdist = mindist;
                loopvj(tourstarts)
                {
                    float dist = pos.dist(tourstarts[j]);
                    if(dist < cdist || dist > maxdist || !cansee(pos, tourstarts[j])) continue;
                    cstart = j;
                    cdist = dist;
                }
            }
            float score = fresh*(cobj >= 0 ? spectvtourobjective : 1);
            if(score <= bestscore) continue;
            vec look = cobj >= 0 ? objs[cobj].o : (cstart >= 0 ? tourstarts[cstart] : vec(yaw*RAD, pitch*RAD).mul(spectvtourviewdist).add(pos));
            bool own = !c.fixed && cobj < 0 && cstart < 0;
            if(!c.fixed && !own) vectoyawpitch(vec(look).sub(pos).normalize(), yaw, pitch);
            if(clutter(pos, yaw, pitch, pos.dist(look), fov) >= spectvshotcluttermax || !tourview(pos, yaw, pitch, own ? 0.f : pos.dist(look))) continue;
            if(c.railed)
            { // and still does wherever the rail takes it over the whole Shot
                bool good = true, keepsobj = true, openfar = !c.fixed || cobj < 0 || (clutter(pos, yaw, pitch, spectvtourviewdist, fov) < spectvshotcluttermax && tourview(pos, yaw, pitch, 0.f)); // as judged without an Objective to look at
                int length = paced(spectvshotmax);
                vec last = pos;
                loopk(spectvtourrailsteps)
                {
                    vec ahead;
                    float ayaw, apitch;
                    if(!mapcamahead(c, (k+1)*length/spectvtourrailsteps, ahead, ayaw, apitch)) break;
                    if(!c.fixed && !own && tourpassover(last, ahead, look)) { good = false; break; }
                    last = ahead;
                    if(own) mapcamview(c, ayaw, apitch);
                    else if(!c.fixed) vectoyawpitch(vec(look).sub(ahead).normalize(), ayaw, apitch);
                    if(!tourview(ahead, ayaw, apitch, own ? 0.f : ahead.dist(look)) || (!own && !c.fixed && !cansee(ahead, look))) { good = false; break; } // and keeps sight of what it turns to
                    if(c.fixed && cobj >= 0)
                    {
                        if(keepsobj && (!inframe(ahead, ayaw, apitch, look, spectvshotframe, fov) || !cansee(ahead, look))) keepsobj = false;
                        if(openfar && !tourview(ahead, ayaw, apitch, 0.f)) openfar = false;
                    }
                }
                if(!good) continue;
                if(!keepsobj)
                { // the rail turns a static-view camera away from the Objective it saw, so the Shot isn't of it, and its view must do without
                    if(!openfar) continue;
                    cobj = -1;
                    score = fresh;
                    if(score <= bestscore) continue;
                }
            }
            bestscore = score;
            best = i;
            obj = cobj;
            ownway = own;
            focus = look;
        }
        return best;
    }

    struct tourplace { vec o; int obj; float order; };
    static vector<vec> tourbad; // places on this map a Tour found no Shot of

    static bool tourisbad(const vec &o)
    {
        loopv(tourbad) if(tourbad[i].dist(o) < 1) return true;
        return false;
    }

    static bool tourplaceorder(const tourplace &a, const tourplace &b) { return a.order > b.order; }

    // a Generated shot of the place, an Objective or player start, furthest from where the Tour last looked, an orbit or a wide shot,
    // whichever the last wasn't if both will do
    static int tourgenerated(int &obj, vec &focus)
    {
        static vector<tourplace> places;
        places.setsize(0);
        loopv(objs)
        {
            tourplace &p = places.add();
            p.o = objs[i].o;
            p.obj = i;
            p.order = tourfresh(p.o)*spectvtourobjective;
        }
        loopv(tourstarts)
        {
            tourplace &p = places.add();
            p.o = tourstarts[i];
            p.obj = -1;
            p.order = tourfresh(p.o);
        }
        places.sort(tourplaceorder);
        int lastkind = isgenerated(tv.shot) ? tv.shot : SHOT_NONE, tries = 0;
        loopv(places)
        {
            if(tries >= spectvtourplaces) break;
            const vec &at = places[i].o;
            if(tourisbad(at)) continue;
            tries++;
            int best = SHOT_NONE;
            float bestscore = 0;
            genchoice choice = { SHOT_NONE, 0, 0 };
            loopk(2)
            {
                int kind = k ? SHOT_WIDE : SHOT_ORBIT, sides = k ? 3 : 2;
                loopj(8) loopl(sides)
                {
                    vec anchor, pos;
                    float yaw = j*45;
                    if(!genwant(kind, yaw, l, at, false, at, NULL, anchor, pos)) continue;
                    float score = scoreshot(pos, at, false, at, kind, false, 0, 0, false, vec(0, 0, 0), game::specfov, false); // variety comes from spectvtoursamekind alone
                    if(score <= 0) continue;
                    if(kind == lastkind) score *= spectvtoursamekind;
                    if(score <= bestscore) continue;
                    bestscore = score;
                    best = kind;
                    choice.shot = kind;
                    choice.yaw = yaw;
                    choice.side = l;
                }
            }
            if(best == SHOT_NONE)
            {
                tourbad.add(at);
                continue;
            }
            pendinggen = choice;
            obj = places[i].obj;
            focus = at;
            return best;
        }
        return SHOT_NONE;
    }

    static bool tourpick()
    {
        int obj = -1;
        bool ownway = false;
        vec focus(0, 0, 0);
        int shot = tourmapcam(obj, ownway, focus);
        if(shot == SHOT_NONE)
        {
            ownway = false;
            shot = tourgenerated(obj, focus);
        }
        if(shot == SHOT_NONE) return false;
        tv.tourobj = objs.inrange(obj) ? objs[obj].index : -1;
        tv.tourfixed = ownway;
        tv.tourfocus = focus;
        cutto(shot, NULL, focus, false, focus);
        tv.fov = mapcams.inrange(shot) ? mapcamfov(mapcams[shot]) : float(game::specfov); // a Tour stays wide
        tourremember(mapcams.inrange(shot) ? mapcampos(mapcams[shot]) : focus);
        return true;
    }

    // each Shot of a Tour runs its full length, as there's nobody to lose; returns whether there's a Shot to show
    static bool thinktour()
    {
        vec pos;
        bool hasshot = tv.shot != SHOT_NONE && shotpos(pos, camera1->yaw, camera1->pitch);
        if(hasshot && lastmillis - tv.shotstart < paced(spectvshotmax)) return true;
        if(lastmillis < tv.nextpick) return hasshot;
        if(tourpick()) return true;
        tv.nextpick = lastmillis + spectvtourretry;
        return hasshot;
    }

    static void endtour()
    {
        if(!tv.tour) return;
        tv.tour = tv.tourfixed = false;
        tv.tourobj = -1;
        tv.shot = SHOT_NONE; // a hard cut to whoever is there to watch now
        tv.lostsince = tv.nextpick = 0;
    }

    void reset()
    {
        tv.reset();
        mapcams.setsize(0);
        tourstarts.setsize(0);
        tourbad.setsize(0);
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
        if(tv.strap == d->clientnum) tv.strap = -1;
        if(tv.rival == d->clientnum) tv.rival = -1;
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
        else
        {
            game::focus = game::player1;
            return; // nobody new for the Subject's end of the bottom bar, so it holds whoever was there
        }
        tv.strap = game::focus->clientnum;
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
            restfov = tv.viewrestfov;
            if(tv.viewframe == totalmillis) return true; // already directed this frame
        }
        if(!direct()) return false;
        tv.viewframe = totalmillis;
        tv.viewpos = camera1->o;
        tv.viewyaw = camera1->yaw;
        tv.viewpitch = camera1->pitch;
        tv.viewfov = curfov;
        tv.viewrestfov = restfov;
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
            if(game::player1->state != CS_WAITING) fade.begin(); // starting to watch, but not when clicking to respawn hands over from the death view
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
            float decay = expf(-secs/spectvinterestdecay);
            loopv(heats) heats[i].heat *= decay;
        }
        if(!tv.lastthink || lastmillis - tv.lastthink >= spectvsubjectthink || lastmillis < tv.lastthink)
        {
            updateobjectives(tv.lastthink && lastmillis > tv.lastthink ? (lastmillis - tv.lastthink)/1000.f : 0);
            updateengaged();
            thinksubject();
            thinkopponent();
            tv.lastthink = lastmillis;
        }

        vec focus, opp;
        gameent *chase = NULL;
        bool found = focuspoint(focus, chase);
        if(!found)
        {
            choosesubject();
            thinkopponent();
            found = focuspoint(focus, chase);
        }
        bool hasopp = false;
        if(found)
        {
            tv.emptysince = 0;
            endtour();
            hasopp = opponentpoint(opp);
            thinkshot(focus, chase, hasopp, opp);
            setfocus(chase);
            thinkrival();
        }
        else
        { // nobody to watch: hold where we are a moment, then tour the map
            game::focus = game::player1;
            tv.opponent = tv.rival = -1;
            if(teamview() && anywatchable())
            { // only enemies are left, whom a player waiting to respawn doesn't get to see, so hold rather than tour past them
                endtour();
                tv.emptysince = 0;
                return true;
            }
            if(!tv.emptysince) tv.emptysince = lastmillis;
            if(!tv.tour)
            {
                if(lastmillis - tv.emptysince < spectvtourdelay) return true;
                tv.tour = true;
                tv.shot = SHOT_NONE;
                tv.tourpastn = 0;
                tv.hidden = false;
            }
            if(!thinktour()) return true;
            int n = findobj(tv.tourobj);
            if(n >= 0) tv.tourfocus = objs[n].o; // a flag going home moves
            focus = tv.tourfocus;
        }

        if(isgenerated(tv.shot)) genupdate(focus, hasopp, opp, chase, secs);
        vec pos;
        if(!shotpos(pos, camera1->yaw, camera1->pitch)) return true;
        if(mapcams.inrange(tv.shot) && (mapcams[tv.shot].fixed || tv.tourfixed))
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
        tv.camvel = tv.camvalid && secs > 0 ? vec(pos).sub(tv.campos).div(secs) : vec(0, 0, 0);
        tv.campos = pos;
        tv.camvalid = true;

        float want = shotfov(tv.shot, pos, focus, hasopp, opp);
        bool hidden = tv.hidden && tv.lostsince && lastmillis - tv.lostsince >= spectvzoomhidden;
        if(hidden || tv.tour) want = mapcams.inrange(tv.shot) ? mapcamfov(mapcams[tv.shot]) : float(game::specfov); // a Tour stays wide
        if(tv.fov <= 0) tv.fov = want;
        else if(secs > 0) tv.fov = smoothdamp(tv.fov, want, tv.fovvel, (hidden ? spectvzoomlost : spectvzoomtime)*spectvsmooth, 0, secs);
        curfov = tv.fov;
        restfov = mapcams.inrange(tv.shot) ? mapcamfov(mapcams[tv.shot]) : float(game::specfov); // the shot's widest view, so its zoom leaves the lighting still
        return true;
    }
}

namespace game
{
    // whether SpecTV is showing its broadcast HUD in place of the followed player's own
    bool broadcastview() { return tvmode() && spectv::spectvhud; }
}
