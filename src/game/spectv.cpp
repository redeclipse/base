#include "game.h"

namespace spectv
{
    #define AIM_POINTTIME 0.45f // seconds the aim point takes to settle on a target that moved
    #define AIM_TURNTIME 0.35f  // seconds the view takes to settle on the aim point
    #define AIM_TURNMAX 120.f   // fastest the view turns, in degrees a second
    #define AIM_DEADZONE 4.f    // the aim point can drift this many degrees from the middle of the view before the view turns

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

        aim.point.x = smoothdamp(aim.point.x, target.x, aim.pointvel.x, AIM_POINTTIME, 0, dt);
        aim.point.y = smoothdamp(aim.point.y, target.y, aim.pointvel.y, AIM_POINTTIME, 0, dt);
        aim.point.z = smoothdamp(aim.point.z, target.z, aim.pointvel.z, AIM_POINTTIME, 0, dt);

        vec dir = vec(aim.point).sub(from);
        if(dir.squaredlen() < 1e-4f) return;
        float wantyaw, wantpitch;
        vectoyawpitch(dir.normalize(), wantyaw, wantpitch);

        float offyaw = wrapangle(wantyaw - yaw), offpitch = wantpitch - pitch, off = sqrtf(offyaw*offyaw + offpitch*offpitch);
        float scale = off > AIM_DEADZONE ? (off - AIM_DEADZONE)/off : 0.f; // only turn by as much as the point has left the dead zone

        float goalyaw = yaw + offyaw*scale, goalpitch = pitch + offpitch*scale;
        yaw = smoothdamp(yaw, goalyaw, aim.yawvel, AIM_TURNTIME, AIM_TURNMAX, dt);
        pitch = smoothdamp(pitch, goalpitch, aim.pitchvel, AIM_TURNTIME, AIM_TURNMAX, dt);
        fixrange(yaw, pitch);
    }
}
