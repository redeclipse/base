#define CPP_GAME_MAIN 1
#include "game.h"

namespace game
{
    int nextmode = G_EDITING, nextmuts = 0, gamestate = G_S_WAITING, gamemode = G_EDITING, mutators = 0,
        maptime = 0, mapstart = 0, timeremaining = 0, timeelapsed = 0, timelast = 0, timewait = 0, timesync = 0,
        lastcamera = 0, lastzoom = 0;
    bool zooming = false, inputmouse = false, inputview = false, inputmode = false, wantsloadoutmenu = false, hasspotlights = false;
    float swayfade = 0, swayspeed = 0, swaydist = 0, bobfade = 0, bobdist = 0;
    vec swaydir(0, 0, 0), swaypush(0, 0, 0);

    int attrmap[W_MAX] = {0};
    ICOMMAND(0, getattrmap, "i", (int *i), intret(*i >= 0 && *i < W_MAX ? attrmap[*i] : -1));

    gameent *player1 = new gameent(), *focus = player1, *lastfocus = focus, *previewent = NULL;
    avatarent avatarmodel, bodymodel;
    vector<gameent *> players, waiting;

    VAR(IDF_PERSIST, playersoundpos, 0, 2, 2);

    vec *getplayersoundpos(physent *d)
    {
        static vec nullvec = vec(0);
        if(d && gameent::is(d) && d == focus && !tvmode() && playersoundpos >= (thirdpersonview(true) ? 2 : 1)) // a SpecTV shot can be anywhere, so the Subject is heard where they are
            return &camera1->o;
        return d ? &d->o : &nullvec;
    }

    VAR(0, showweapfx, 0, 1, 1);

    void mapweapsounds()
    {
        static const char *nameprefixes[W_MAX] =
        {
            "S_W_CLAW_", "S_W_PISTOL_",
            "S_W_SWORD_", "S_W_SHOTGUN_", "S_W_SMG_", "S_W_FLAMER_", "S_W_PLASMA_", "S_W_ZAPPER_", "S_W_RIFLE_", "S_W_CORRODER_",
            "S_W_TRIDENT_", "S_W_GRENADE_", "S_W_MINE_", "S_W_ROCKET_", "S_W_MINIGUN_", "S_W_JETSAW_", "S_W_ECLIPSE_", "S_W_MELEE_"
        };

        static const char *names[S_W_MAX] =
        {
            "PRIMARY", "SECONDARY",
            "BEGIN", "END",
            "BEGIN2", "END2",
            "POWER", "POWER2", "ZOOM",
            "SWITCH", "RELOAD", "NOTIFY",
            "EXPLODE", "EXPLODE2",
            "DESTROY", "DESTROY2",
            "IMPACT", "IMPACT2",
            "EXTINGUISH", "EXTINGUISH2",
            "TRANSIT", "TRANSIT2",
            "BOUNCE", "BOUNCE2",
            "USE", "SPAWN"
        };

        loopi(W_MAX) loopj(S_W_MAX)
        {
            if(i < W_OFFSET && j >= S_W_OFFSET) continue;

            string slotname;
            formatstring(slotname, "%s%s", nameprefixes[i], names[j]);
            mapsoundslot(WSND(i, j), slotname);
        }
    }

    int getweapsound(int weap, int sound) { return isweap(weap) ? WSND(weap, sound) : -1; }
    int getweapcolor(int weap) { return isweap(weap) ? W(weap, colour) : 0xFFFFFF; }

    void mapgamesounds()
    {
        static const char *names[S_GAME - S_GAMESPECIFIC] =
        {
            "S_JUMP", "S_IMPULSE", "S_IMPULSE_ACTION", "S_IMPULSE_SLIDE", "S_LAND", "S_FOOTSTEP_L", "S_FOOTSTEP_R", "S_SWIMSTEP", "S_PAIN", "S_DEATH",
            "S_SPLASH1", "S_SPLASH2", "S_SPLOSH", "S_DEBRIS", "S_BURNLAVA",
            "S_EXTINGUISH", "S_SHELL", "S_ITEMUSE", "S_ITEMSPAWN",
            "S_REGEN_BEGIN", "S_REGEN_BOOST", "S_REGEN_DECAY", "S_CRITICAL", "S_DAMAGE_TICK", "S_DAMAGE", "S_DAMAGE2", "S_DAMAGE3", "S_DAMAGE4", "S_DAMAGE5", "S_DAMAGE6", "S_DAMAGE7", "S_DAMAGE8",
            "S_BURNED", "S_BLEED", "S_SHOCK", "S_CORRODE", "S_RESPAWN", "S_CHAT", "S_ERROR", "S_ALARM", "S_PRIZELOOP", "S_OPENPRIZE", "S_CATCH", "S_DROP", "S_BOUNCE"
        };

        for(int i = S_GAMESPECIFIC; i < S_GAME; i++)
            mapsoundslot(i, names[i - S_GAMESPECIFIC]);

        mapweapsounds();
    }

    fx::FxHandle getweapfx(int type)
    {
        static fx::FxHandle weapfx[FX_W_TYPES] =
        {
            fx::getfxhandle("FX_W_MUZZLE1"),
            fx::getfxhandle("FX_W_MUZZLE2"),
            fx::getfxhandle("FX_W_MUZZLE3"),
            fx::getfxhandle("FX_W_MUZZLE4"),
            fx::getfxhandle("FX_W_MUZZLE5"),
            fx::getfxhandle("FX_W_MUZZLE6"),
            fx::getfxhandle("FX_W_FLAME"),
            fx::getfxhandle("FX_W_AIRBLAST"),
            fx::getfxhandle("FX_W_PLASMA1"),
            fx::getfxhandle("FX_W_PLASMA2"),
            fx::getfxhandle("FX_W_PLASMA_P"),
            fx::getfxhandle("FX_W_ENERGY1"),
            fx::getfxhandle("FX_W_ENERGY2"),
            fx::getfxhandle("FX_W_ENERGY_P"),
            fx::getfxhandle("FX_W_BEAM1"),
            fx::getfxhandle("FX_W_BEAM2"),
            fx::getfxhandle("FX_W_SPLASH1"),
            fx::getfxhandle("FX_W_SPLASH2"),
            fx::getfxhandle("FX_W_TRIDENT_P")
        };

        return type >= 0 && type < FX_W_TYPES ? weapfx[type] : fx::FxHandle();
    }

    void mapslots() { projs::mapprojfx(); }

    void start()
    {
        player1->version.major = versionmajor;
        player1->version.minor = versionminor;
        player1->version.patch = versionpatch;
        player1->version.game = VERSION_GAME;
        player1->version.build = versionbuild;
        player1->version.platform = versionplatform;
        player1->version.arch = versionarch;
        player1->version.gpuglver = glversion;
        player1->version.gpuglslver = glslversion;
        player1->version.crc = versioncrc;
        if(player1->version.branch) delete[] player1->version.branch;
        player1->version.branch = newstring(versionbranch, MAXBRANCHLEN);
        if(player1->version.revision) delete[] player1->version.branch;
        player1->version.revision = newstring(versionrevision, MAXREVISIONLEN);
        if(player1->version.gpuvendor) delete[] player1->version.gpuvendor;
        player1->version.gpuvendor = newstring(gfxvendor);
        if(player1->version.gpurenderer) delete[] player1->version.gpurenderer;
        player1->version.gpurenderer = newstring(gfxrenderer);
        if(player1->version.gpuversion) delete[] player1->version.gpuversion;
        player1->version.gpuversion = newstring(gfxversion);

        loopi(2) if(player1->colours[i] < 0)
        {
            player1->colours[i] = i ? client::playercolouraccent : client::playercolourbody;
            if(player1->colours[i] < 0) setvar(i ? "playercolouraccent" : "playercolourbody", rnd(0xFFFFFF), true);
        }
        if(player1->model < 0)
        {
            if(client::playermodel >= 0) player1->model = gameent::cleanmodel(client::playermodel);
            else setvar("playermodel", rnd(PLAYERTYPES), true);
        }
    }

    void cleangl()
    {
        loopv(mixers) mixers[i].cleanup();
    }

    VAR(IDF_PERSIST, flashlightspectator, 0, 0, 1);
    FVAR(IDF_PERSIST, flashlightlevelthird, 0, 0.5f, 1);
    VAR(IDF_PERSIST, flashlightmax, 1, 4, VAR_MAX);
    VAR(IDF_PERSIST, flashlightmaxdark, 1, 16, VAR_MAX);

    MPVDECL(VAR, IDF_MAP|IDF_HEX, flashlightcolour, 0, 0, 0xFFFFFF);
    MPVDECL(FVAR, IDF_MAP, flashlightlevel, 0, 1.5f, FVAR_MAX);
    MPVDECL(FVAR, IDF_MAP, flashlightradius, 0, 512, FVAR_MAX);
    MPVDECL(VAR, IDF_MAP, flashlightspot, 0, 35, 89);

    GETMPV(flashlightcolour, int);
    GETMPV(flashlightlevel, float);
    GETMPV(flashlightradius, float);
    GETMPV(flashlightspot, int);

    #define OBITVARS(name) \
        SVAR(IDF_MAP, obit##name, ""); \
        SVAR(IDF_MAP, obit##name##2, ""); \
        SVAR(IDF_MAP, obit##name##3, ""); \
        SVAR(IDF_MAP, obit##name##4, ""); \
        const char *getobit##name(int mat, const char *def = NULL) \
        { \
            loopi(2) switch(i ? 0 : mat&MATF_INDEX) \
            { \
                default: case 0: if(!def || *obit##name) return obit##name; break; \
                case 1: if(*obit##name##2) return obit##name##2; break; \
                case 2: if(*obit##name##3) return obit##name##3; break; \
                case 3: if(*obit##name##4) return obit##name##4; break; \
            } \
            return def ? def : ""; \
        }
    OBITVARS(lava)
    OBITVARS(water)
    OBITVARS(volfog)
    SVAR(IDF_MAP, obitdeath, "");
    SVAR(IDF_MAP, obithurt, "");
    SVAR(IDF_MAP, obitfall, "");
    SVAR(IDF_MAP, obitcheckpoint, "");
    SVAR(IDF_MAP, obittouch, "");
    SVAR(IDF_MAP, obitcrush, "");

    void stopmapmusic()
    {
        if(connected() && maptime > 0) stopmusic();
    }
    VARF(IDF_PERSIST, musictype, 0, 1, 8, stopmapmusic()); // 0 = no in-game music, 1 = map music (or random if none), 2 = always random, 3 = map music (silence if none), 4-5 = same as 1-2 but pick new tracks when done, 6 = theme, 7 = progress, 8 = intermission
    VARF(IDF_PERSIST, musicedit, -1, 0, 8, stopmapmusic()); // same as above for editmode, -1 = use musictype
    SVARF(IDF_PERSIST, musicdir, "sounds/music", stopmapmusic());
    SVARF(IDF_MAP, mapmusic, "", stopmapmusic());

    VAR(IDF_PERSIST, thirdperson, 0, 0, 1);
    VAR(IDF_PERSIST, dynlighteffects, 0, 2, 2);
    VAR(IDF_PERSIST, fullbrightfocus, 0, 0, 3); // bitwise: 0 = don't fullbright focus, 1 = fullbright non-player1, 2 = fullbright player1

    VAR(IDF_PERSIST, thirdpersonmodel, 0, 1, 1);
    VAR(IDF_PERSIST, thirdpersonfov, 90, 120, 150);
    FVAR(IDF_PERSIST, thirdpersonblend, 0, 1, 1);
    VAR(IDF_PERSIST, thirdpersoninterp, 0, 150, VAR_MAX);
    FVAR(IDF_PERSIST, thirdpersondist, FVAR_NONZERO, 14, 20);

    FVAR(IDF_PERSIST, thirdpersonside, -20, 7, 20);
    VAR(IDF_PERSIST, thirdpersoncursor, 0, 1, 2);
    FVAR(IDF_PERSIST, thirdpersoncursorx, 0, 0.5f, 1);
    FVAR(IDF_PERSIST, thirdpersoncursory, 0, 0.5f, 1);
    FVAR(IDF_PERSIST, thirdpersoncursordist, 0, 256, FVAR_MAX);

    VARF(0, follow, -1, -1, VAR_MAX, followswitch(0));

    VAR(IDF_PERSIST, firstpersonmodel, 0, 3, 3);
    VAR(IDF_PERSIST, firstpersoncamera, 0, 0, 1);
    VAR(IDF_PERSIST, firstpersonfov, 90, 100, 150);
    FVAR(IDF_PERSIST, firstpersondepth, 0, 0.25f, 1);
    FVAR(IDF_PERSIST, firstpersonbodydepth, 0, 1, 1);
    FVAR(IDF_PERSIST, firstpersonbodydepthkick, 0, 0.75f, 1);
    FVAR(IDF_PERSIST, firstpersondepthfov, 0, 70, 150);
    FVAR(IDF_PERSIST, firstpersonbodydepthfov, 0, 0, 150);

    FVAR(IDF_PERSIST, firstpersonbodydist, -10, 0, 10);
    FVAR(IDF_PERSIST, firstpersonbodyside, -10, 0, 10);
    FVAR(IDF_PERSIST, firstpersonbodyoffset, -10, 1, 10);
    FVAR(IDF_PERSIST, firstpersonbodypitch, -1, 1, 1);
    FVAR(IDF_PERSIST, firstpersonbodypitchadjust, -10, 0.75f, 10);

    FVAR(IDF_PERSIST, firstpersonspine, 0, 0.45f, 1);
    FVAR(IDF_PERSIST, firstpersonpitchmin, 0, 90, 90);
    FVAR(IDF_PERSIST, firstpersonpitchmax, 0, 45, 90);
    FVAR(IDF_PERSIST, firstpersonpitchscale, -1, 1, 1);

    VAR(IDF_PERSIST, firstpersonsway, 0, 1, 1);
    FVAR(IDF_PERSIST, firstpersonswayslide, 0, 0.5f, 1);
    FVAR(IDF_PERSIST, firstpersonswaymin, 0, 0.15f, 1);
    FVAR(IDF_PERSIST, firstpersonswaystep, 1, 50.f, 1000);
    FVAR(IDF_PERSIST, firstpersonswayside, 0, 0.05f, 10);
    FVAR(IDF_PERSIST, firstpersonswayup, 0, 0.05f, 10);
    FVAR(IDF_PERSIST, firstpersonjolt, 0, 0.5f, 10); // how far a full Gun jolt moves the weapon
    FVAR(IDF_PERSIST, firstpersonjoltpitch, 0, 2, 45); // how far a full Gun jolt tips the weapon, in degrees

    VAR(IDF_PERSIST, firstpersonbob, 0, 0, 1);
    FVAR(IDF_PERSIST, firstpersonbobmin, 0, 0.2f, 1);
    FVAR(IDF_PERSIST, firstpersonbobstep, 1, 50.f, 1000);
    FVAR(IDF_PERSIST, firstpersonbobroll, 0, 0.3f, 10);
    FVAR(IDF_PERSIST, firstpersonbobside, 0, 0.6f, 10);
    FVAR(IDF_PERSIST, firstpersonbobup, 0, 0.6f, 10);
    FVAR(IDF_PERSIST, firstpersonbobtopspeed, 0, 50, 1000);
    FVAR(IDF_PERSIST, firstpersonbobfocusmindist, 0, 64, 10000);
    FVAR(IDF_PERSIST, firstpersonbobfocusmaxdist, 0, 256, 10000);
    FVAR(IDF_PERSIST, firstpersonbobfocus, 0, 0, 1);

    VAR(IDF_PERSIST, firstpersonslidetime, 0, 200, VAR_MAX);
    FVAR(IDF_PERSIST, firstpersonslideroll, -89.9f, -5.f, 89.9f);

    VAR(IDF_PERSIST, editfov, 10, 100, 150);
    VAR(IDF_PERSIST, specfov, 10, 100, 150);

    VAR(IDF_PERSIST, specresetstyle, 0, 1, 1); // 0 = back to player1, 1 = stay at camera

    VARF(IDF_PERSIST, specmode, 0, 1, 1, specreset()); // 0 = float, 1 = tv
    VARF(IDF_PERSIST, waitmode, 0, 1, 1, specreset()); // 0 = float, 1 = tv
    VARF(IDF_PERSIST, intermmode, 0, 1, 1, specreset()); // 0 = float, 1 = tv

    VAR(IDF_PERSIST, followdead, 0, 1, 2); // 0 = never, 1 = in all but duel/survivor, 2 = always
    VAR(IDF_PERSIST, followthirdperson, 0, 1, 1);
    VAR(IDF_PERSIST, followaiming, 0, 1, 3); // 0 = don't aim, &1 = aim in thirdperson, &2 = aim in first person
    FVAR(IDF_PERSIST, followdist, FVAR_NONZERO, 14, FVAR_MAX);
    FVAR(IDF_PERSIST, followside, FVAR_MIN, 8, FVAR_MAX);
    FVAR(IDF_PERSIST, followblend, 0, 1, 1);

    VAR(0, spectvintermthresh, 0, 1000, VAR_MAX); // wait this long before exiting intermission camera
    int spectvfollow = -1; // the player SpecTV keeps as its Subject, -1 when SpecTV chooses

    // spectvfollow <cn>: SpecTV keeps this player as its Subject, or chooses for itself again when given none
    static void setspectvfollow(int *cn)
    {
        gameent *d = *cn >= 0 ? getclient(*cn) : NULL;
        spectvfollow = d && !d->isspectator() && d->actortype < A_ENEMY ? d->clientnum : -1;
    }
    COMMANDN(0, spectvfollow, setspectvfollow, "b");
    ICOMMANDV(0, spectvfollowing, spectvfollow);

    VAR(IDF_PERSIST, deathcamstyle, 0, 1, 2); // 0 = no follow, 1 = follow attacker, 2 = follow self
    VAR(IDF_PERSIST, deathcamspeed, 0, 250, VAR_MAX);
    VAR(IDF_PERSIST, deathcamfollow, 0, 100, VAR_MAX); // how far behind the body or head it trails, 0 = stays where they died

    VAR(IDF_PERSIST, mouseinvert, 0, 0, 1);
    FVAR(IDF_PERSIST, sensitivity, 1e-4f, 10, 10000);
    FVAR(IDF_PERSIST, sensitivityscale, 1e-4f, 100, 10000);
    FVAR(IDF_PERSIST, yawsensitivity, 1e-4f, 1, 10000);
    FVAR(IDF_PERSIST, pitchsensitivity, 1e-4f, 1, 10000);
    FVAR(IDF_PERSIST, mousesensitivity, 1e-4f, 1, 10000);
    FVAR(IDF_PERSIST, zoomsensitivity, 0, 0.65f, 1000);

    #define QUAKEYAW 0.022f // degrees turned per mouse count at sensitivity 1 in Quake Live (m_yaw)
    FVAR(IDF_PERSIST, mouseaccelexp, 1, 2, 5);
    FVAR(IDF_PERSIST, mouseaccel, 0, 0, 10);
    FVAR(IDF_PERSIST, mouseacceloffset, -1000, 0, 1000);
    FVAR(IDF_PERSIST, mouseaccelsenscap, 0, 0, 10000);

    VARF(IDF_PERSIST, zoomlevel, 0, 4, 10, checkzoom());
    VAR(IDF_PERSIST, zoomlevels, 1, 5, 10);
    VAR(IDF_PERSIST, zoomdefault, -1, -1, 10); // -1 = last used, else defines default level
    VAR(IDF_PERSIST, zoomoffset, 0, 2, 10); // if zoomdefault = -1, then offset from zoomlevels this much for initial default
    VAR(IDF_PERSIST, zoomscroll, 0, 0, 1); // 0 = stop at min/max, 1 = go to opposite end

    FVAR(IDF_PERSIST, aboveheadsmooth, 0, 0.25f, 1);
    VAR(IDF_PERSIST, aboveheadsmoothmillis, 1, 100, 10000);

    VAR(IDF_PERSIST, damageinteger, 0, 1, 1);
    FVAR(IDF_PERSIST, damagedivisor, FVAR_NONZERO, 10, FVAR_MAX);
    FVAR(IDF_PERSIST, damagecritical, 0, 0.25f, 1);
    VAR(IDF_PERSIST, damagecriticalsound, 0, 1, 3);

    VAR(IDF_PERSIST, damagemergedelay, 0, 150, VAR_MAX); // time before being marked as ready
    VAR(IDF_PERSIST, damagemergecombine, 0, 0, VAR_MAX); // time after being ready in which can still merge
    VAR(IDF_PERSIST, damagemergetime, 0, 2000, VAR_MAX); // time that merges last

    VAR(IDF_PERSIST, playdamagetones, 0, 1, 1);
    VAR(IDF_PERSIST, playhitmarkers, 0, 0, 1); // plays the tick sound with each Hit marker
    FVAR(IDF_PERSIST, damagetonealarm, 0, 0.25f, FVAR_MAX);
    FVAR(IDF_PERSIST, damagetonegain, 0, 0.5f, FVAR_MAX);
    VAR(IDF_PERSIST, damagetoneself, 0, 0, 1);

    VAR(IDF_PERSIST, prizeeffects, 0, 7, 7); // bit: 1 = sound, 2 = light, 4 = tone
    VAR(IDF_PERSIST, prizeeffectsself, 0, 2, 7); // bit: 1 = sound, 2 = light, 4 = tone
    VAR(IDF_PERSIST, prizepulsetime, 2000, 4000, 10000); // time from the start of one prize pulse to the next
    VAR(IDF_PERSIST, prizepulselen, 1, 1450, 10000); // how long the colours of each last, matching the length of S_PRIZELOOP
    VAR(IDF_PERSIST, prizepulsein, 1, 250, 10000); // how long the colours of each take to come in
    VAR(IDF_PERSIST, prizepulseout, 1, 400, 10000); // and to go again as it ends
    VAR(IDF_PERSIST, prizepulsecycle, 1, 350, 10000); // time each of its hues takes to turn into the next
    FVAR(IDF_PERSIST, prizeloopself, 0, 0.5f, FVAR_MAX);
    FVAR(IDF_PERSIST, prizeloopplayer, 0, 0.75f, FVAR_MAX);
    FVAR(IDF_PERSIST, prizeloopjanitor, 0, 1.0f, FVAR_MAX);

    VAR(IDF_PERSIST, janitorcollectdelay, 0, 250, VAR_MAX); // least time between the sounds and puffs of the pieces a janitor collects
    VAR(IDF_PERSIST, janitorwispfull, 1, 8, VAR_MAX); // pieces of junk in reach that have the whirl of dust a janitor draws in at its strongest
    VAR(IDF_PERSIST, janitorwispease, 1, 250, VAR_MAX); // how long the whirl takes to follow what is in reach
    VAR(IDF_PERSIST, janitorwisps, 0, 36, 256); // wisps of dust in the whirl
    VAR(IDF_PERSIST, janitorwisptime, 1, 900, VAR_MAX); // how long a wisp takes to reach the nozzle
    VAR(IDF_PERSIST, janitorcoughtime, 1, 4000, 60000); // least time between the coughs of a janitor with a prize, with up to as long again on top

    VAR(IDF_PERSIST, playreloadnotify, 0, 3, 15);
    FVAR(IDF_PERSIST, reloadnotifygain, 0, 1, FVAR_MAX);

    VAR(IDF_PERSIST, deathanim, 0, 2, 3); // 0 = hide player when dead, 1 = old death animation, 2 = ragdolls, 3 = ragdolls, but hide in duke
    VAR(IDF_PERSIST, deathfade, 0, 1, 1); // 0 = don't fade out dead players, 1 = fade them out
    VAR(IDF_PERSIST, corpselimit, 0, 32, 1024); // how many bodies left behind there can be, 0 = none once they respawn
    VAR(IDF_PERSIST, deathfademin, 0, 1000, VAR_MAX);
    VAR(IDF_PERSIST, deathfademax, 0, 5000, VAR_MAX);
    VAR(IDF_PERSIST, deathfadekamikaze, 0, 750, VAR_MAX);
    VAR(IDF_PERSIST, deathfadeedit, 0, 3000, VAR_MAX);
    VAR(IDF_PERSIST, deathbuttonmash, 0, 1000, VAR_MAX);
    FVAR(IDF_PERSIST, bloodscale, 0, 1, 1000);
    VAR(IDF_PERSIST, bloodfade, 1, 5000, VAR_MAX);
    VAR(IDF_PERSIST, bloodsize, 1, 50, 1000);
    VAR(IDF_PERSIST, bloodsparks, 0, 0, 1);
    VAR(IDF_PERSIST, ragdolleffect, 2, 500, VAR_MAX);

    FVAR(IDF_PERSIST, playerblend, 0, 1, 1);
    FVAR(IDF_PERSIST, playereditblend, 0, 1, 1);
    FVAR(IDF_PERSIST, playerghostblend, 0, 0.35f, 1);

    VAR(IDF_PERSIST, playershadow, 0, 2, 2);
    FVAR(IDF_PERSIST, playershadowdist, 32, 256, FVAR_MAX);

    VAR(IDF_PERSIST, playertonebody, -1, CTONE_BODY, CTONE_MAX-1);
    FVAR(IDF_PERSIST, playertonebodylevel, 0.f, 1.f, 10.f);
    FVAR(IDF_PERSIST, playertonebodymix, 0, 0.75f, 1); // when colour and team are combined
    FVAR(IDF_PERSIST, playertonebodybright, 0.f, 1.f, 10.f);

    VAR(IDF_PERSIST, playertoneaccent, -1, CTONE_ACCENT, CTONE_MAX-1);
    FVAR(IDF_PERSIST, playertoneaccentlevel, 0.f, 1.f, 10.f);
    FVAR(IDF_PERSIST, playertoneaccentmix, 0, 0.75f, 1); // when colour and team are combined
    FVAR(IDF_PERSIST, playertoneaccentbright, 0.f, 1.f, 10.f);

    VAR(IDF_PERSIST, playertoneteam, -1, CTONE_TEAM, CTONE_MAX-1);
    FVAR(IDF_PERSIST, playertoneteamlevel, 0.f, 1.f, 10.f);
    FVAR(IDF_PERSIST, playertoneteammix, 0, 0.75f, 1); // when colour and team are combined
    FVAR(IDF_PERSIST, playertoneteambright, 0.f, 1.f, 10.f);

    VAR(IDF_PERSIST, playertonedisplay, -1, CTONE_TEAM, CTONE_MAX-1);
    FVAR(IDF_PERSIST, playertonedisplaylevel, 0.f, 1.f, 10.f);
    FVAR(IDF_PERSIST, playertonedisplaymix, 0, 0.75f, 1); // when colour and team are combined

    VAR(IDF_PERSIST, playerauras, 0, 7, 7); // bitwise: 1 = self, 2 = self in first person, 4 = others
    VAR(IDF_PERSIST, playerauradamage, 0, 3, 7); // bitwise: 1 = from self, 2 = to self, 4 = others
    VAR(IDF_PERSIST, playerauradamagetime, 0, 500, VAR_MAX);
    VAR(IDF_PERSIST, playerauratone, -1, CTONE_TEAM, CTONE_MAX-1);
    FVAR(IDF_PERSIST, playerauratonelevel, 0.f, 1.f, 10.f);
    FVAR(IDF_PERSIST, playerauratonemix, 0, 0.75f, 1); // when colour and team are combined

    // the rim light on what you see through in first person, yourself or whoever you follow in third person, other players and objectives
    FVAR(IDF_PERSIST, firstpersonrimbright, 0, 0.5f, 4); // strength of the light catching the edges, 0 turns it off
    FVAR(IDF_PERSIST, firstpersonrimsharp, 0.5f, 5, 16); // how tightly it hugs the edges
    FVAR(IDF_PERSIST, firstpersonrimglow, 0, 0.4f, 1); // how much it glows, too much and it blooms to white
    FVAR(IDF_PERSIST, thirdpersonrimbright, 0, 0.75f, 4);
    FVAR(IDF_PERSIST, thirdpersonrimsharp, 0.5f, 3, 16);
    FVAR(IDF_PERSIST, thirdpersonrimglow, 0, 0.75f, 1);
    FVAR(IDF_PERSIST, playerrimbright, 0, 0.75f, 4);
    FVAR(IDF_PERSIST, playerrimsharp, 0.5f, 3, 16);
    FVAR(IDF_PERSIST, playerrimglow, 0, 0.75f, 1);
    FVAR(IDF_PERSIST, affinityrimbright, 0, 0.75f, 4);
    FVAR(IDF_PERSIST, affinityrimsharp, 0.5f, 3, 16);
    FVAR(IDF_PERSIST, affinityrimglow, 0, 0.75f, 1);
    VAR(IDF_PERSIST, playerrimlightdamage, 0, 3, 7); // bitwise: 1 = from self, 2 = to self, 4 = others
    VAR(IDF_PERSIST, playerrimlightdamagetime, 0, 500, VAR_MAX);
    VAR(IDF_PERSIST, playerrimlighttone, -1, CTONE_TEAM, CTONE_MAX-1);
    FVAR(IDF_PERSIST, playerrimlighttonelevel, 0.f, 1.f, 10.f);
    FVAR(IDF_PERSIST, playerrimlighttonemix, 0, 0.75f, 1); // when colour and team are combined

    FVAR(IDF_PERSIST, playerrotdecay, 0, 0.994f, 0.9999f);
    FVAR(IDF_PERSIST, playerrotinertia, 0, 0.2f, 1);
    FVAR(IDF_PERSIST, playerrotmaxinertia, 0, 32.0f, FVAR_MAX);
    FVAR(IDF_PERSIST, playerrotthresh, FVAR_NONZERO, 5, FVAR_MAX);

    VAR(IDF_PERSIST, spawnstreak, 0, 1, 1); // a streak across players as they spawn and while they're protected
    VAR(IDF_PERSIST, regenstreak, 0, 1, 1); // a streak across players with each tick of their health regenerating or decaying
    FVAR(IDF_PERSIST, regenstreaktime, 0, 1, 1); // how much of the time between ticks it takes to sweep across
    VAR(IDF_PERSIST, buffstreak, 0, 1, 1); // a streak across players again and again while they're buffed
    VAR(IDF_PERSIST, buffstreaktime, 1, 1500, 30000); // how long it takes to sweep across, in milliseconds, pausing as long between sweeps

    // the streak on what you see through in first person, yourself or whoever you follow in third person, other players and objectives
    FVAR(IDF_PERSIST, firstpersonstreakbright, 0, 0.75f, 4); // strength of the line of light, 0 turns it off
    FVAR(IDF_PERSIST, firstpersonstreaksharp, 0.5f, 5, 64); // how thin it is
    FVAR(IDF_PERSIST, firstpersonstreakglow, 0, 0.5f, 1); // how much it glows, too much and it blooms to white
    FVAR(IDF_PERSIST, thirdpersonstreakbright, 0, 1, 4);
    FVAR(IDF_PERSIST, thirdpersonstreaksharp, 0.5f, 4, 64);
    FVAR(IDF_PERSIST, thirdpersonstreakglow, 0, 0.65f, 1);
    FVAR(IDF_PERSIST, playerstreakbright, 0, 1, 4);
    FVAR(IDF_PERSIST, playerstreaksharp, 0.5f, 4, 64);
    FVAR(IDF_PERSIST, playerstreakglow, 0, 0.65f, 1);
    FVAR(IDF_PERSIST, affinitystreakbright, 0, 1, 4);
    FVAR(IDF_PERSIST, affinitystreaksharp, 0.5f, 4, 64);
    FVAR(IDF_PERSIST, affinitystreakglow, 0, 0.65f, 1);
    VAR(IDF_PERSIST, affinitystreaktime, 1, 1000, VAR_MAX); // how long an objective's streak takes to sweep across, in milliseconds, pausing as long between sweeps that repeat

    // the rings painted on the world at the edge of where an objective is taken, secured or scored, and of where it buffs
    VAR(IDF_PERSIST, affinityrings, 0, 1, 1);
    FVAR(IDF_PERSIST, affinityringedge, 0.01f, 0.25f, 64); // width of the bright band inside the edge
    FVAR(IDF_PERSIST, affinityringfill, 0, 16, 256); // how far inward the fill fades from the edge
    FVAR(IDF_PERSIST, affinityringfillblend, 0, 0.25f, 1); // strength of the fill against the band
    FVAR(IDF_PERSIST, affinityringdarken, 0, 0.5f, 1); // how much the band darkens what's under it, so it shows on bright floors
    FVAR(IDF_PERSIST, affinityringbright, 0, 2, 16); // brightness of the band in the lit scene
    FVAR(IDF_PERSIST, affinityringslopeat, 0, 45, 180); // a ring is full on surfaces up to this many degrees from flat
    FVAR(IDF_PERSIST, affinityringslopecut, 0, 70, 180); // and gone on those this steep, as they can't be stood on; 180 paints walls and ceilings too
    FVAR(IDF_PERSIST, affinityringwallband, 0, 0, 1); // the band stays this strong on walls, closing the ring's edge where it meets them
    FVAR(IDF_PERSIST, affinityringwallfill, 0, 0, 1); // and the fill this strong
    FVAR(IDF_PERSIST, affinityringblend, 0, 1, 1); // strength of an objective's own ring, in its team's colour
    FVAR(IDF_PERSIST, affinityringbuffblend, 0, 1, 1); // strength of a buff ring while it's buffing someone
    FVAR(IDF_PERSIST, affinityringidleblend, 0, 0.35f, 1); // strength of a buff ring nobody is being buffed by, against the above
    FVAR(IDF_PERSIST, affinityringenemyblend, 0, 0.5f, 1); // the other teams' objective and carrier rings are this strong against your own
    FVAR(IDF_PERSIST, affinityringfadeat, 0, 512, FVAR_MAX); // an objective's own ring is full strength up to this far from its edge
    FVAR(IDF_PERSIST, affinityringfadecut, 0, 768, FVAR_MAX); // and gone by this far
    FVAR(IDF_PERSIST, affinityringbufffadeat, 0, 512, FVAR_MAX); // a buff ring is full strength up to this far from its edge
    FVAR(IDF_PERSIST, affinityringbufffadecut, 0, 1024, FVAR_MAX); // and gone by this far
    VAR(IDF_PERSIST, affinityringshift, 1, 250, VAR_MAX); // how long the buff colour takes to shift while buffing, in milliseconds
    VAR(IDF_PERSIST, affinityringpulse, 0, 2000, VAR_MAX); // how long a buff ring takes to brighten and fade again, in milliseconds, 0 holds it steady
    FVAR(IDF_PERSIST, affinityringpulsedepth, 0, 0.4f, 1); // how far it fades between the brightest and dimmest
    VAR(IDF_PERSIST, affinityringcarrycycle, 1, 1000, VAR_MAX); // how long a carrier's ring holds each colour when they carry more than one objective

    FVAR(IDF_PERSIST, affinityfadeat, 0, 64, FVAR_MAX);
    FVAR(IDF_PERSIST, affinityfadecut, 0, 16, FVAR_MAX);
    FVAR(IDF_PERSIST, affinityfollowblend, 0, 0.5f, 1);
    FVAR(IDF_PERSIST, affinitythirdblend, 0, 0.5f, 1);

    VAR(IDF_PERSIST, footstepsounds, 0, 3, 3); // 0 = off, &1 = focus, &2 = everyone else
    FVAR(IDF_PERSIST, footstepsoundmin, 0, 0, FVAR_MAX); // minimum velocity magnitude
    FVAR(IDF_PERSIST, footstepsoundmax, 0, 150, FVAR_MAX); // maximum velocity magnitude
    FVAR(IDF_PERSIST, footstepsoundlevel, 0, 1, 10); // a way to scale the volume
    FVAR(IDF_PERSIST, footstepsoundfocus, 0, 0.85f, 10); // focused player version of above
    FVAR(IDF_PERSIST, footstepsoundlight, 0, 0.35f, 10); // crouch/walk version of above
    FVAR(IDF_PERSIST, footstepsoundmedium, 0, 0.75f, 10); // run version of above
    FVAR(IDF_PERSIST, footstepsoundmingain, 0, 0.2f, FVAR_MAX);
    FVAR(IDF_PERSIST, footstepsoundmaxgain, 0, 1, FVAR_MAX);
    FVAR(IDF_PERSIST, footstepsoundrolloff, 0, 0, FVAR_MAX);
    FVAR(IDF_PERSIST, footstepsoundrefdist, 0, 0, FVAR_MAX);

    VAR(IDF_PERSIST, nogore, 0, 0, 1); // turns off all gore, 0 = off, 1 = replace
    VAR(IDF_PERSIST, vanitymodels, 0, 1, 1);
    FVAR(IDF_PERSIST, vanitymaxdist, FVAR_NONZERO, 1024, FVAR_MAX);

    VAR(IDF_PERSIST, mapstartfadein, 0, 3000, VAR_MAX);
    FVAR(IDF_PERSIST, mapstartreveal, 0, 0.5f, 1);

    ICOMMANDV(0, gamemode, gamemode)
    ICOMMANDV(0, mutators, mutators)

    int mutscheck(int g, int m, int t)
    {
        int mode = g, muts = m;
        modecheck(mode, muts, t);
        return muts;
    }

    int gettimeoffset()
    {
        return (gs_playing(gamestate) ? lastmillis : totalmillis) - timelast;
    }

    int gettimeremain()
    {
        if(!connected() || !timeremaining) return 0;
        return max(timeremaining - gettimeoffset(), 0);
    }

    int gettimeelapsed(bool force)
    {
        if(!timeelapsed || !timelast || !connected()) return 0;
        return timeelapsed + gettimeoffset();
    }

    int gettimetotal()
    {
        return connected() ? (gettimeremain() + gettimeelapsed()) : 0;
    }

    float gettimeprogress()
    {
        float snapshot = client::snapshotprogress();
        if(snapshot >= 0) return snapshot;
        if(!gettimeremain()) return 0.0f;
        int total = gettimetotal();
        return total > 0 ? gettimeelapsed()/float(gettimetotal()) : 0.0f;
    }

    int gettimesync()
    {
        if(!timeelapsed || !timelast || !gs_playing(gamestate) || !connected()) timesync = 0;
        else timesync = max(gettimeelapsed(), timesync);
        return timesync;
    }

    int getprogresswait()
    {
        if(discmillis || discleanup) return PROGRESS_DISCONNECT;
        if(maploading) return PROGRESS_MAPLOAD;
        if(mapsaving) return PROGRESS_MAPSAVE;
        if(client::needsmap || client::gettingmap) return PROGRESS_MAPDL;
        if(curpeer ? client::waiting() != 0 : connpeer != NULL) return PROGRESS_CONNECT;
        if(connected() && !gs_playing(gamestate)) return PROGRESS_GAMESTATE;
        //if(player1->isspectator()) return PROGRESS_GAMEWAIT;
        return PROGRESS_NONE;
    }

    const char *getprogresstitle(bool force)
    {
        if(progressing) return progresstitle;

        int wait = clamp(getprogresswait(), 0, int(PROGRESS_MAX-1));
        if(!force || wait > 0) return PROGRESS_STR[wait];

        return "Loading, please wait";
    }
    ICOMMAND(0, getprogresstitle, "", (), result(getprogresstitle()));

    const char *gamestatename()
    {
        return connected() && gamestate >= 0 && gamestate < G_S_MAX ? G_S_STR[gamestate] : "Main Menu";
    }

    ICOMMAND(0, mutscheck, "iii", (int *g, int *m, int *t), intret(mutscheck(*g, *m, *t)));
    ICOMMAND(0, mutsallowed, "ii", (int *g, int *h), intret(*g >= 0 && *g < G_MAX ? gametype[*g].mutators[*h >= 0 && *h < G_M_GSP+1 ? *h : 0] : 0));
    ICOMMAND(0, mutsimplied, "ii", (int *g, int *m), intret(*g >= 0 && *g < G_MAX ? gametype[*g].implied : 0));
    ICOMMAND(0, gspmutname, "ii", (int *g, int *n), result(*g >= 0 && *g < G_MAX && *n >= 0 && *n < G_M_GSN ? gametype[*g].gsp[*n] : ""));
    ICOMMAND(0, getgameisplay, "b", (int *n), intret(m_play(*n >= 0 ? *n : gamemode) ? 1 :0));
    ICOMMAND(0, getgametimeelapsed, "i", (int *n), intret(gettimeelapsed(*n!=0)));
    ICOMMAND(0, getgametimelimit, "bb", (int *g, int *m), intret(*g < 0 && *m < 0 ? m_timelimit(gamemode, mutators) : m_mmvar(*g >= 0 ? *g : gamemode, *m >= 0 ? *m : mutators, timelimit)));

    ICOMMANDV(0, intermission, gs_intermission(gamestate) ? 1 : 0);
    ICOMMANDV(0, gamestate, gamestate);
    ICOMMANDV(0, gamemaptime, maptime);
    ICOMMANDV(0, gamemapelapsed, maptime > 0 ? (lastmillis - maptime) : 0);
    ICOMMANDV(0, gametimeremain, gettimeremain());
    ICOMMANDV(0, gametimeelapsed, gettimeelapsed());
    ICOMMANDV(0, gametimetotal, gettimetotal());
    ICOMMANDVF(0, gametimeprogress, gettimeprogress());
    ICOMMANDV(0, gametimewait, timewait);
    ICOMMANDV(0, gametimesync, gettimesync());

    const char *gametitle() { return connected() ? server::gamename(gamemode, mutators) : "Ready"; }
    const char *gametext() { return connected() ? mapname : "Not connected"; }

    enum
    {
        VANITYSTYLE_NONE = 0, VANITYSTYLE_PRIV = 1<<0, VANITYSTYLE_MODEL = 1<<1, VANITYSTYLE_HEAD = 1<<2,
        VANITYSTYLE_NOFLIP = 1<<3 // has something to read on it, so it isn't mirrored on a left-hander
    };

    bool vanityflips(int n) { return !vanities.inrange(n) || !(vanities[n].style&VANITYSTYLE_NOFLIP); }

    static int vanitygen = 1; // changes when the names of their models go

    void vanityreset()
    {
        vanitygen++;
        forgetwornshaders();
        projs::removelooks();
        loopvrev(vanities) vanities.remove(i);
        loopv(players) if(players[i])
        {
            players[i]->vitems.shrink(0);
            loopvjrev(players[i]->collects) if(players[i]->collects[j].type == PROJ_VANITY) players[i]->collects.remove(j); // their names are from the list too
        }
        player1->vitems.shrink(0);
        vanitytypetags.deletearrays();
    }
    ICOMMAND(0, resetvanity, "", (), vanityreset());

    ICOMMAND(0, vanitytype, "s", (char *s), vanitytypetags.add(newstring(s)));
    ICOMMAND(0, vanitytypetag, "i", (int *i),
    {
        if(*i < 0) intret(vanitytypetags.length());
        else if(vanitytypetags.inrange(*i)) result(vanitytypetags[*i]);
    });

    // the tag players keep the position of that's nearest to the one a vanity is worn on
    static int vanityplace(const char *tag)
    {
        static const struct { const char *name; int place; } places[] =
        {
            { "tag_crown", TAG_CROWN }, { "tag_head", TAG_CROWN }, { "tag_headtop", TAG_CROWN }, { "tag_glasses", TAG_CROWN }, { "tag_eyepiece", TAG_CROWN },
            { "tag_eyewear", TAG_CROWN }, { "tag_moustache", TAG_CROWN }, { "tag_torso", TAG_TORSO }, { "tag_chest", TAG_TORSO }, { "tag_badge", TAG_TORSO },
            { "tag_lshoulder", TAG_TORSO }, { "tag_rshoulder", TAG_TORSO }, { "tag_back", TAG_JET_BACK }, { "tag_wings", TAG_JET_BACK }, { "tag_waist", TAG_WAIST },
            { "tag_ltoe", TAG_TOE_LEFT }, { "tag_rtoe", TAG_TOE_RIGHT }
        };
        loopi(int(sizeof(places)/sizeof(places[0]))) if(!strcmp(places[i].name, tag)) return places[i].place;
        return -1;
    }

    int vanityitem(int type, const char *ref, const char *name, const char *tag, int cond, int style)
    {
        if(type < 0 || type >= VANITYMAX || !ref || !name || !tag) return -1;
        int num = vanities.length();
        vanity &v = vanities.add();
        v.type = type;
        v.ref = newstring(ref);
        v.setmodel(ref);
        v.name = newstring(name);
        v.tag = newstring(tag);
        v.place = vanityplace(tag);
        v.cond = cond;
        v.style = style;
        forgetwornshaders();

        if(!vanitytypetags.inrange(type)) scriptconoutf(colourorange, "WARNING: Vanity type %d is not declared", type);

        return num;
    }
    ICOMMAND(0, addvanity, "isssii", (int *t, char *r, char *n, char *g, int *c, int *s), intret(vanityitem(*t, r, n, g, *c, *s)));

    void vanityinfo(int id, int value)
    {
        if(id < 0) intret(vanities.length());
        else if(value < 0) intret(7);
        else if(vanities.inrange(id)) switch(value)
        {
            case 0: intret(vanities[id].type); break;
            case 1: result(vanities[id].ref); break;
            case 2: result(vanities[id].name); break;
            case 3: result(vanities[id].tag); break;
            case 4: intret(vanities[id].cond); break;
            case 5: intret(vanities[id].style); break;
            case 6: result(vanities[id].model); break;
            default: break;
        }
    }
    ICOMMAND(0, getvanity, "bb", (int *t, int *v), vanityinfo(*t, *v));

    int vanityfind(const char *name)
    {
        loopv(vanities) if(!strcmp(vanities[i].ref, name)) return i;
        return -1;
    }
    ICOMMAND(0, findvanity, "s", (char *s), intret(vanityfind(s)));

    int vanitybuild(gameent *d)
    {
        int head = -1;
        if(d->vitems.empty())
        {
            if(*d->vanity)
            {
                vector<char *> vanitylist;
                explodelist(d->vanity, vanitylist);
                loopv(vanitylist)
                {
                    if(!vanitylist[i] || !*vanitylist[i]) continue;
                    loopvk(vanities)
                    {
                        if(strcmp(vanities[k].ref, vanitylist[i])) continue;
                        d->vitems.add(k);
                        if(!actors[d->actortype].hashead || vanities[k].type || head >= 0) continue;
                        head = k;
                    }
                }
                vanitylist.deletearrays();
            }
        }
        else
        {
            loopv(d->vitems)
            {
                if(!vanities.inrange(d->vitems[i]) || vanities[d->vitems[i]].type) continue;
                head = d->vitems[i];
                break;
            }
        }
        if(actors[d->actortype].hashead && !vanities.inrange(head)) loopv(vanities)
        {
            if(vanities[i].type) continue;
            d->vitems.add(i);
            head = i;
            break;
        }
        return head;
    }

    const char *vanitymodel(gameent *d)
    {
        if(d->actortype >= A_ENEMY) return actors[d->actortype%A_MAX].name;
        return playertypes[d->playerbody()][5];
    }

    // the model a vanity has for a head, body and privilege, as far as its style goes by them
    static void vanityname(string &id, int n, int head, const char *mdl, const char *priv, bool proj)
    {
        copystring(id, vanities[n].model);
        if(vanities[n].style&VANITYSTYLE_HEAD)
        {
            bool hashead = head >= 0 && vanities.inrange(head);
            concformatstring(id, "/%s", hashead ? vanities[head].ref : mdl);
            if(hashead && vanities[head].style&VANITYSTYLE_MODEL) concformatstring(id, "/%s", mdl);
        }
        else if(vanities[n].style&VANITYSTYLE_MODEL) concformatstring(id, "/%s", mdl);

        if(vanities[n].style&VANITYSTYLE_PRIV) concformatstring(id, "/%s", priv);
        if(proj) concatstring(id, "/proj");
    }

    // shared by drawing and asking for it early, so both always build the same model name
    const char *vanityfile(int n, int head, const char *mdl, const char *priv, bool proj)
    {
        if(!vanities.inrange(n)) return NULL;
        if(vanities[n].style == 0) return proj ? vanities[n].proj : vanities[n].model;
        string id;
        vanityname(id, n, head, mdl, priv, proj);
        loopv(vanities[n].files) if(!strcmp(vanities[n].files[i], id)) return vanities[n].files[i];
        return vanities[n].files.add(newstring(id)); // kept as what's drawn holds on to it, and searched each time, so only for those worn
    }

    // the model of every vanity for each head, body and privilege it can have one for, though not all of those are there
    void wornmodels(vector<char *> &names)
    {
        vector<const char *> bodies, privs;
        loopi(PLAYERTYPES) bodies.add(playertypes[i][5]);
        for(int i = A_ENEMY; i < A_MAX; i++) bodies.add(actors[i].name);
        privs.add(server::privnamex(PRIV_NONE, A_BOT, true));
        loopi(PRIV_LAST+1) loopj(2)
        {
            const char *priv = server::privnamex(j ? i|PRIV_LOCAL : i, A_PLAYER, true);
            bool found = false;
            loopvk(privs) if(!strcmp(privs[k], priv)) { found = true; break; }
            if(!found) privs.add(priv);
        }
        loopv(vanities)
        {
            int style = vanities[i].style;
            for(int head = -1; head < (style&VANITYSTYLE_HEAD ? vanities.length() : 0); head++)
            {
                if(head >= 0 && vanities[head].type) continue; // only those of the first type are heads
                bool hasbody = style&VANITYSTYLE_MODEL || (style&VANITYSTYLE_HEAD && (head < 0 || vanities[head].style&VANITYSTYLE_MODEL));
                loopvj(bodies)
                {
                    if(j && !hasbody) break;
                    loopvk(privs)
                    {
                        if(k && !(style&VANITYSTYLE_PRIV)) break;
                        loopl(vanities[i].cond&6 ? 2 : 1)
                        {
                            string id;
                            vanityname(id, i, head, bodies[j], privs[k], l != 0);
                            names.add(newstring(id));
                        }
                    }
                }
            }
        }
    }

    const char *vanityfname(gameent *d, int n, int head, bool proj)
    {
        return vanityfile(n, head, vanitymodel(d), server::privnamex(d->privilege, d->actortype, true), proj);
    }

    static_assert(VANITYMAX <= MAXLOOKPARTS, "a look has to have room for every type of vanity");

    // what to draw a vanity as: the model it had until the one it has now is there, as nothing waits for it
    static const char *vanityshown(gameent *d, int n, int head)
    {
        int type = vanities[n].type;
        const char *&shown = d->look.parts[type];
        if(type && vanities[n].style&VANITYSTYLE_HEAD && vanities.inrange(head)) // made to fit the head, so it goes on with it
        {
            const char *headfile = vanityfname(d, head, head);
            if(headfile && d->look.parts[0] != headfile && !modelready(headfile)) return shown;
        }
        const char *file = vanityfname(d, n, head);
        int ready = modelready(file, !type); // not every vanity has a model for everyone, but every head should
        if(ready > 0)
        {
            shown = file;
            d->look.partnoflip[type] = !vanityflips(n);
        }
        else if(type) { if(ready < 0) shown = NULL; }
        else if(!shown || ready < 0) loopv(vanities) if(!vanities[i].type)
        {   // nobody goes without a head
            const char *def = vanityfname(d, i, i);
            shown = modelready(def) > 0 ? def : NULL;
            break;
        }
        return shown;
    }

    // and with it the one it's fading in over, which goes once it has
    static const char *vanitylook(gameent *d, int n, int head, const char *&old)
    {
        int type = vanities[n].type;
        bool noflip = d->look.partnoflip[type];
        const char *&was = d->look.old[type], *prev = d->look.parts[type], *shown = vanityshown(d, n, head);
        if(shown != prev)
        {
            was = prev;
            d->look.oldnoflip[type] = noflip;
        }
        if(was && (!shown || was == shown || !modelarriving(shown))) was = NULL;
        old = was;
        return shown;
    }

    ICOMMAND(0, vanityfname, "i", (int *n), result(vanityfname(player1, *n, vanitybuild(player1), false)));
    // the model a vanity is drawn with on a body such as male, female or janitor: on a player body with the player's own head and
    // privilege, and on the janitor as the bots that are janitors wear it
    static const char *vanitybodyfname(int n, const char *body)
    {
        if(!*body) return NULL;
        bool janitor = !strcmp(body, actors[A_JANITOR].name);
        int head = janitor && !actors[A_JANITOR].hashead ? -1 : vanitybuild(player1);
        const char *priv = janitor ? server::privnamex(PRIV_NONE, A_BOT, true) : server::privnamex(player1->privilege, player1->actortype, true);
        return vanityfile(n, head, body, priv, false);
    }
    ICOMMAND(0, vanitybodyfname, "is", (int *n, char *body), { const char *file = vanitybodyfname(*n, body); result(file ? file : ""); });

    bool vanitycheck(gameent *d)
    {
        return vanitymodels && (d == focus || d->o.squaredist(camera1->o) <= vanitymaxdist*vanitymaxdist);
    }

    bool allowspec(gameent *d, int level, int cn = -1)
    {
        if(d->team >= T_ENEMY || !insideworld(d->o)) return false;
        if(d->isspectator() || (d->isnotalive() && !d->lastdeath)) return false;
        if(cn >= 0)
        {
            if(cn == focus->clientnum && !focus->isalive() && d->clientnum == focus->lastattacker) return true;
            return d->clientnum == cn; // override
        }
        switch(level)
        {
            case 0: if(!d->isalive() && !d->isediting()) return false; break;
            case 1: if(m_duke(gamemode, mutators) && !d->isalive() && !d->isediting()) return false; break;
            case 2: break;
        }
        return true;
    }

    // while emoting and blending back out the player's camera orbits them without turning them
    bool emotecamera()
    {
        return focus == player1 && player1->emotebusy(lastmillis, G(emoteblendtime));
    }

    bool thirdpersonview(bool viewonly, physent *d)
    {
        if(!gs_playing(gamestate)) return true;
        if(!d) d = focus;
        if(!viewonly && d->isnotalive()) return true;
        if(d != player1 && tvmode()) return true; // SpecTV only shows players from outside
        if(player1->isediting()) return false;
        if(player1->iswatching() && d == player1) return false;
        if(d == focus && inzoom()) return false;
        if(d == player1 && emotecamera()) return true;
        if(!(d != player1 ? followthirdperson : thirdperson)) return false;
        return true;
    }
    ICOMMAND(0, isthirdperson, "i", (int *viewonly), intret(thirdpersonview(*viewonly ? true : false) ? 1 : 0));
    ICOMMAND(0, thirdpersonswitch, "", (), int *n = (focus != player1 ? &followthirdperson : &thirdperson); *n = !*n);

    int fov()
    {
        if(player1->isediting()) return editfov;
        if((focus == player1 && player1->isspectator()) || tvmode()) return specfov;
        if(thirdpersonview(true)) return thirdpersonfov;
        return firstpersonfov;
    }

    void checkzoom()
    {
        if(zoomdefault > zoomlevels) zoomdefault = zoomlevels;
        if(zoomlevel < 0) zoomlevel = zoomdefault >= 0 ? zoomdefault : max(zoomlevels-zoomoffset, 0);
        if(zoomlevel > zoomlevels) zoomlevel = zoomlevels;
    }

    void setzoomlevel(int level)
    {
        checkzoom();
        zoomlevel += level;
        if(zoomlevel > zoomlevels) zoomlevel = zoomscroll ? 0 : zoomlevels;
        else if(zoomlevel < 0) zoomlevel = zoomscroll ? zoomlevels : 0;
    }
    ICOMMAND(0, setzoom, "i", (int *level), setzoomlevel(*level));

    void zoomset(bool on, int millis)
    {
        if(on != zooming)
        {
            lastzoom = millis - max(W(focus->weapselect, cookzoom) - (millis - lastzoom), 0);
            if(zoomdefault >= 0 && on) zoomlevel = zoomdefault;
        }
        checkzoom();
        zooming = on;
    }

    bool inzoom()
    {
        if(focus != player1 && followthirdperson) return false;
        if(lastzoom && (zooming || lastmillis-lastzoom <= W(focus->weapselect, cookzoom)))
            return true;
        return false;
    }
    ICOMMANDV(0, inzoom, inzoom() ? 1 : 0);

    bool aimteammate()
    {
        if(!m_team(gamemode, mutators)) return false;
        vec pos = focus->headpos();
        gameent *d = intersectclosest(pos, worldpos, focus);
        return d && d->actortype < A_ENEMY && d->team == focus->team;
    }
    ICOMMANDV(0, aimteammate, aimteammate() ? 1 : 0);
    ICOMMAND(0, aimdistance, "", (), floatret(focus->o.dist(worldpos) / 8.f));

    float zoomscale()
    {
        if(!inzoom()) return 0.f;
        float amt = 1;
        int frame = lastmillis-lastzoom;
        if(frame <= 0) amt = 0;
        else if(frame < W(focus->weapselect, cookzoom))
            amt = clamp(frame/float(W(focus->weapselect, cookzoom)), 0.f, 1.f);
        return zooming ? amt : 1-amt;
    }

    void resetsway()
    {
        swaydir = swaypush = vec(0, 0, 0);
        swayfade = swayspeed = swaydist = bobfade = bobdist = 0;
    }

    void addsway(gameent *d)
    {
        float speed = physics::movevelocity(d), step = firstpersonbob ? firstpersonbobstep : firstpersonswaystep;
        bool bobbed = false, sliding = d->hasslide();
        if(d->isalive() && (d->physstate >= PHYS_SLOPE || physics::sticktospecial(d) || sliding))
        {
            float mag = d->vel.magnitude();
            if(sliding) mag *= firstpersonswayslide;
            swayspeed = clamp(mag, speed*firstpersonswaymin, speed);
            swaydist += swayspeed*curtime/1000.0f;
            swaydist = fmod(swaydist, 2*step);
            if(!sliding)
            {
                bobdist += swayspeed*curtime/1000.0f;
                bobdist = fmod(bobdist, 2*firstpersonbobstep);
                bobfade = swayfade = 1;
                bobbed = true;
            }
        }
        else if(swayfade > 0)
        {
            swaydist += swayspeed*swayfade*curtime/1000.0f;
            swaydist = fmod(swaydist, 2*step);
            swayfade -= 0.5f*(curtime*speed)/(step*1000.0f);
        }
        if(!bobbed && bobfade > 0)
        {
            bobdist += swayspeed*bobfade*curtime/1000.0f;
            bobdist = fmod(bobdist, 2*firstpersonbobstep);
            bobfade -= 0.5f*(curtime*speed)/(firstpersonbobstep*1000.0f);
        }

        float k = pow(0.7f, curtime/25.0f);
        swaydir.mul(k);
        vec inertia = vec(d->vel).add(d->falling);
        float speedscale = max(inertia.magnitude(), speed);
        if(d->isalive() && speedscale > 0) swaydir.add(vec(inertia).mul((1-k)/(15*speedscale)));
        swaypush.mul(pow(0.5f, curtime/25.0f));
    }

    FVAR(IDF_PERSIST, playerjolthz, 1, 6, 20);
    FVAR(IDF_PERSIST, playerjoltdamp, 0.1f, 0.5f, 1);
    FVAR(IDF_PERSIST, playerjoltjump, 0, 0.4f, 1);
    FVAR(IDF_PERSIST, playerjoltimpulse, 0, 0.6f, 1);
    FVAR(IDF_PERSIST, playerjoltland, 0, 1, 1);
    FVAR(IDF_PERSIST, playerjoltlandmin, 0, 20, FVAR_MAX); // landing speed below which there is no jolt
    FVAR(IDF_PERSIST, playerjoltlandmax, 1, 250, FVAR_MAX); // landing speed of a full jolt
    FVAR(IDF_PERSIST, playerjoltdamage, 0, 1, 1);
    FVAR(IDF_PERSIST, playerjoltdamagemin, 0, 0.2f, 1);
    VAR(IDF_PERSIST, playerjoltdamagemax, 1, 50, VAR_MAX); // damage of a full jolt
    FVAR(IDF_PERSIST, playerjoltpush, 0, 1, 1);
    FVAR(IDF_PERSIST, playerjoltpushmax, 1, 150, FVAR_MAX); // push speed of a full jolt, added to the jolt of any damage

    FVAR(IDF_PERSIST, playerjoltvel, 0.1f, 1.8f, 10); // launch speed that peaks at a full jolt, in units of the spring's angular frequency
    #define JOLTSTEPS 100 // longest frame simulated, in one millisecond steps

    // jolts are short shoves of the viewed player's head, a damped spring in screen directions from -1 to 1 that gives the Visor jolt and Gun jolt
    struct joltstate
    {
        vec2 pos, vel;
        gameent *last;
        int impulsetime[IM_T_MAX];

        joltstate() { reset(); }

        void reset(gameent *d = NULL)
        {
            pos = vel = vec2(0);
            last = d;
            loopi(IM_T_MAX) impulsetime[i] = d ? d->impulsetime[i] : 0;
        }

        // the head is pushed along dir, the visor lags against it on screen
        void add(const vec &dir, float amount)
        {
            vec right(-cosf(last->yaw*RAD), -sinf(last->yaw*RAD), 0), forward(-sinf(last->yaw*RAD), cosf(last->yaw*RAD), 0);
            vec2 push(-dir.dot(right), dir.z + fabs(dir.dot(forward)) * 0.3f);
            float w = 2 * M_PI * playerjolthz, top = w * playerjoltvel;
            vel.add(push.mul(amount * top));
            vel.clamp(-top, top);
        }

        void update(gameent *d)
        {
            if(d != last) reset(d);
            loopi(IM_T_MAX) if(d->impulsetime[i] != impulsetime[i])
            {
                impulsetime[i] = d->impulsetime[i];
                if(impulsetime[i] && d->isalive()) add(i == IM_T_JUMP ? vec(0, 0, 1) : vec(d->vel).safenormalize(), i == IM_T_JUMP ? playerjoltjump : playerjoltimpulse);
            }
            if(curtime <= 0) return;

            float w = 2 * M_PI * playerjolthz, z = playerjoltdamp, h = 0.001f;
            loopi(min(curtime, JOLTSTEPS))
            {
                vel.sub(vec2(pos).mul(w * w).add(vec2(vel).mul(2 * z * w)).mul(h));
                pos.add(vec2(vel).mul(h));
            }
            pos.clamp(-1, 1);
        }
    } jolts;

    void jolt(gameent *d, const vec &dir, float amount)
    {
        if(d == focus && d == jolts.last) jolts.add(dir, amount);
    }

    void joltland(gameent *d, float speed)
    {
        if(speed > playerjoltlandmin && playerjoltlandmax > playerjoltlandmin)
            jolt(d, vec(0, 0, 1), min((speed - playerjoltlandmin) / (playerjoltlandmax - playerjoltlandmin), 1.0f) * playerjoltland);
    }

    vec2 joltoffset() { return jolts.pos; }

    int errorchan = -1;
    void errorsnd(gameent *d)
    {
        if(d == player1 && !issound(errorchan))
            emitsound(S_ERROR, getplayersoundpos(d), d, &errorchan, SND_PRIORITY|SND_NOENV|SND_NOATTEN);
    }

    void resetfollow()
    {
        follow = spectvfollow = -1;
        if(specresetstyle && (player1->state == CS_WAITING || player1->isspectator()))
        {
            player1->o = camera1->o;
            player1->yaw = camera1->yaw;
            player1->pitch = camera1->pitch;
            player1->resetinterp();
        }
        focus = player1;
        resetcamera();
        resetsway();
    }

    void specreset(gameent *d, bool clear)
    {
        if(d)
        {
            if(d->team >= T_ENEMY || !clear) return;
            spectv::removeplayer(d);
            if(d == focus) resetfollow();
        }
        else
        {
            spectv::reset();
            lastcamera = 0;
            resetfollow();
        }
    }

    bool followaim() { return followaiming&(thirdpersonview(true) ? 1 : 2); }

    bool intermthresh()
    {
        if(!gs_playing(gamestate)) return true;
        if(gamestate == G_S_PLAYING && gettimeelapsed() <= spectvintermthresh && player1->iswatching()) return true;
        return false;
    }

    ICOMMANDV(0, tvmode, tvmode() ? 1 : 0);

    VAR(IDF_PERSIST, spectvdeathview, 0, 3000, 60000); // how long the death view shows before SpecTV takes over

    bool tvmode()
    {
        if(intermthresh() && intermmode) return true;
        switch(player1->state)
        {
            case CS_SPECTATOR: return specmode != 0;
            case CS_WAITING: return waitmode && (!player1->lastdeath || lastmillis - player1->lastdeath >= 500);
            case CS_DEAD: return waitmode && player1->lastdeath && lastmillis - player1->lastdeath >= spectvdeathview; // after the death view, until they choose to respawn
            default: break;
        }
        return false;
    }

    // whose side and rights decide what the view reveals: the player themselves in SpecTV or as a spectator, otherwise whoever they're following
    gameent *viewer()
    {
        if(tvmode() || player1->isspectator()) return player1;
        return focus;
    }

    // whether the viewer may see every player and item, as a spectator or editor may, not a player waiting to respawn
    bool viewall()
    {
        gameent *v = viewer();
        return v->isspectator() || v->isediting();
    }

    // personal audio cues (damage tones, critical health, reload) are only for a view that's the viewer's own
    bool cuefocus(gameent *d)
    {
        return d == focus && d == viewer();
    }

    #define MODESWITCH(name) \
        ICOMMAND(0, name##modeswitch, "", (), \
        { \
            if(tvmode()) name##mode = 0; \
            else name##mode = 1; \
            specreset(); \
        });
    MODESWITCH(spec);
    MODESWITCH(wait);

    void followswitch(int n, bool other)
    {
        if(player1->isspectator() || (player1->state == CS_WAITING && (!player1->lastdeath || !deathbuttonmash || lastmillis-player1->lastdeath > deathbuttonmash)) || (player1->state == CS_DEAD && tvmode()))
        {
            bool istv = tvmode();
            int *f = istv ? &spectvfollow : &follow;
            #define checkfollow \
                if(*f >= players.length()) *f = -1; \
                else if(*f < -1) *f = players.length()-1;
            #define addfollow \
            { \
                *f += n; \
                checkfollow; \
                if(*f == -1) \
                { \
                    if(other) *f += n; \
                    else \
                    { \
                        specreset(); \
                        return; \
                    } \
                    checkfollow; \
                } \
            }
            addfollow;
            if(!n) n = 1;
            loopi(players.length())
            {
                if(!players.inrange(*f)) addfollow
                else
                {
                    gameent *d = players[*f];
                    if(!d || !allowspec(d, istv ? 0 : followdead)) addfollow
                    else
                    {
                        if(!istv)
                        {
                            focus = d;
                            resetcamera();
                            resetsway();
                        }
                        return;
                    }
                }
            }
            specreset();
        }
    }
    ICOMMAND(0, followdelta, "ii", (int *n, int *o), followswitch(*n != 0 ? *n : 1, *o != 0));

    ICOMMAND(0, spectvdelta, "i", (int *n), followswitch(*n != 0 ? *n : 1));

    bool allowmove(physent *d)
    {
        if(gameent::is(d))
        {
            if((d == player1 && tvmode()) || d->state == CS_DEAD || d->state >= CS_SPECTATOR || !gs_playing(gamestate))
                return false;
        }
        return true;
    }

    bool needname(gameent *d)
    {
        if(!d || *d->name) return false; // || client::waiting()) return false;
        return true;
    }
    ICOMMAND(0, needname, "b", (int *cn), intret(needname(*cn >= 0 ? getclient(*cn) : player1) ? 1 : 0));

    void respawn(gameent *d)
    {
        if(d == player1 && (maptime <= 0 || needname(d) || wantsloadoutmenu)) return; // prevent spawning
        if(d->state == CS_DEAD && d->respawned < 0 && (!d->lastdeath || lastmillis-d->lastdeath >= DEATHMILLIS*2))
        {
            client::addmsg(N_TRYSPAWN, "ri", d->clientnum);
            d->respawned = lastmillis;
        }
    }

    void startemote(gameent *d, int emote)
    {
        int len = modelanimlength(playertypes[d->playerbody()][1], EMOTE_ANIM+emote, d, lastmillis);
        d->setemote(emote, lastmillis, len > 0 ? len : EMOTE_LENGTH);
    }

    bool canemote(gameent *d)
    {
        if(!G(emoteallow) || d->actortype != A_PLAYER || d->state != CS_ALIVE) return false;
        if(d->emotetime && lastmillis-d->emotetime < G(emotedelay)) return false;
        if(d->physstate < PHYS_SLOPE || d->move || d->strafe || d->crouching() || d->firelocked() >= 0) return false;
        if(isweap(d->weapselect) && lastmillis-d->weaptime[d->weapselect] < d->weapwait[d->weapselect]) return false;
        loopi(AC_MAX) if(d->action[i]) return false;
        return true;
    }

    void doemote(const char *name)
    {
        defformatstring(anim, "emote %s", name);
        int emote = -1;
        loopi(EMOTE_MAX) if(!strcmp(animnames[EMOTE_ANIM+i], anim))
        {
            emote = i;
            break;
        }
        if(emote < 0)
        {
            conoutf(colourred, "Unknown emote: %s", name);
            return;
        }
        if(!canemote(player1)) return;
        startemote(player1, emote);
        client::addmsg(N_EMOTE, "ri2", player1->clientnum, emote);
    }
    ICOMMAND(0, emote, "s", (char *s), doemote(s));
    ICOMMAND(0, isemoting, "", (), intret(player1->emoting(lastmillis) ? 1 : 0));

    // anything the player does ends their emote, which the others are told about
    void checkemote(gameent *d)
    {
        if(!d->emoting(lastmillis)) return;
        bool cancel = d->move || d->strafe || d->physstate < PHYS_SLOPE || d->lastpain > d->emotetime || (isweap(d->weapselect) && d->weaptime[d->weapselect] > d->emotetime);
        if(!cancel) loopi(AC_MAX) if(d->action[i])
        {
            cancel = true;
            break;
        }
        if(!cancel) return;
        d->stopemote(lastmillis);
        client::addmsg(N_EMOTE, "ri2", d->clientnum, -1);
    }

    void spawneffect(int type, const vec &pos, float radius, int colour, float size)
    {
        vec o = pos;
        o.z -= radius*2.6f;
        loopi(9)
        {
            o.z += radius*0.4f;
            createshape(type, radius*0.25f, colour, 3, 50, 350, o, size, 0.35f, 0, 1, 8);
        }
    }

    float spawnfade(gameent *d)
    {
        int len = m_delay(d->actortype, gamemode, mutators, d->team);
        if(A(d->actortype, abilities)&(1<<A_A_KAMIKAZE)) len = deathfadekamikaze;
        else
        {
            if(m_edit(gamemode) && !len && deathfadeedit) len = deathfadeedit;
            len = clamp(len, min(deathfademin, deathfademax), max(deathfademin, deathfademax));
        }
        if(len > 0)
        {
            int interval = min(len/4, ragdolleffect), over = max(len-interval, 1), millis = lastmillis-d->lastdeath;
            if(millis <= len) { if(millis >= over) return 1.f-((millis-over)/float(interval)); }
            else return 0;
        }
        return 1;
    }

    float protectfade(gameent *d)
    {
        int prot = m_protect(gamemode, mutators), millis = d->protect(lastmillis, prot); // protect returns time left
        if(millis > 0) return 1.f - min(float(millis) / float(prot), 1.0f);
        return 1;
    }

    // whether the dead leave bodies behind at all
    bool bodyallowed()
    {
        return corpselimit && deathanim && (deathanim != 3 || !m_duke(gamemode, mutators));
    }

    int bodydissolve()
    {
        return deathfade ? ragdolleffect : 0;
    }

    static float bodyshown(int left)
    {
        int len = bodydissolve();
        return left < len ? clamp(left / float(len), 0.0f, 1.0f) : (left > 0 ? 1.0f : 0.0f);
    }

    // somewhere that leaves no body
    bool bodylost(const vec &o)
    {
        return !insideworld(o) || o.z <= physics::getdeathplane()*worldsize || lookupmaterial(o)&MAT_DEATH;
    }

    #define TUMBLEANIM (ANIM_IDLE|ANIM_START) // holds still, and keeps the pitch it had

    // whether what they leave is all in one piece and tumbles, as they have no way to fall over
    static bool rigidactor(int actortype)
    {
        const actor &a = actors[clamp(actortype, 0, A_MAX - 1)];
        return !a.isplayer && a.id != A_ROLLER && *a.mdl && !(A(a.id, abilities)&(1<<A_A_DROPKICK));
    }

    bool diesrigid(gameent *d) { return rigidactor(d->actortype); }

    // whether the body they have now stays when they respawn or leave
    bool leavesbody(gameent *d)
    {
        if(!d->corpse || !d->isnotalive() || d->obliterated || d->brokenup || !corpsefade || !bodyallowed()) return false;
        if(!actors[clamp(d->actortype, 0, A_MAX - 1)].isplayer && !(A(d->actortype, abilities)&(1<<A_A_DROPKICK)) && !diesrigid(d)) return false;
        return !bodylost(d->center());
    }

    // whether they fall over and lie in a pose, rather than as a ragdoll
    bool diesposed(gameent *d)
    {
        return !diesrigid(d) && (deathanim == 1 || (deathanim && A(d->actortype, abilities)&(1<<A_A_DROPKICK)));
    }

    static const char *thirdmodel(gameent *d)
    {
        const actor &a = actors[clamp(d->actortype, 0, A_MAX - 1)];
        return a.isplayer ? playertypes[d->playerbody()][1] : a.mdl;
    }

    // whether they've fallen over and are lying there without a ragdoll
    bool liesdead(gameent *d)
    {
        if(d->ragdoll || !diesposed(d) || !leavesbody(d)) return false;
        return lastmillis - d->lastpain >= dyingtime(d, thirdmodel(d));
    }

    // how much of a player or enemy there is to see as they appear and go away, which isn't see-through but missing in places
    float shownfade(gameent *d)
    {
        if(d->isnotalive())
        {
            if(leavesbody(d)) return bodyshown(corpsefade - (lastmillis - d->lastdeath));
            return deathfade ? spawnfade(d) : 1;
        }
        if(!d->isalive() || !d->lastspawn || !spawnfadetime) return 1;
        if(d->lastshoot || d->lastcook || d->lastaffinity) return 1; // all at once if they act, so nobody attacks half hidden
        return clamp((lastmillis - d->lastspawn) / float(spawnfadetime), 0.0f, 1.0f);
    }

    float opacity(gameent *d, bool third)
    {
        if(d->isnotalive() && !deathanim) return 0;

        float total = d == focus ? (third ? (d != player1 ? followblend : thirdpersonblend) : 1.f) : playerblend;
        if(d->isalive())
        {
            if(d == focus && third) total *= min(camera1->o.dist(d->o)/(d != player1 ? followdist : thirdpersondist), 1.0f);
        }
        else if(d->isediting()) total *= playereditblend;

        if(physics::isghost(d, focus)) total *= playerghostblend;

        return total;
    }

    void respawned(gameent *d, bool local, int ent)
    { // remote clients wait until first position update to process this
        d->configure(lastmillis, gamemode, mutators, physics::hasaffinity(d), 0, playerrotdecay, playerrotinertia, playerrotmaxinertia);

        if(local)
        {
            d->state = CS_ALIVE;
            entities::spawnplayer(d, ent, true);
            client::addmsg(N_SPAWN, "ri", d->clientnum);
        }

        if(d == player1) specreset();
        else if(d == focus) resetcamera();
        if(d == focus) resetsway();

        if(d->actortype < A_ENEMY)
        {
            vec center = d->center();
            emitsound(S_RESPAWN, getplayersoundpos(d), d);
            spawneffect(PART_SPARK, center, d->height*0.5f, getcolour(d, playertonebody, playertonebodylevel, playertonebodymix), 0.5f);
            spawneffect(PART_SPARK, center, d->height*0.5f, getcolour(d, playertoneaccent, playertoneaccentlevel, playertoneaccentmix), 0.5f);
            spawneffect(PART_SPARK, center, d->height*0.5f, getcolour(d, playertoneteam, playertoneteamlevel, playertoneteammix), 1);
            if(dynlighteffects) adddynlight(center, d->height*2, vec::fromcolor(getcolour(d, playertoneteam, playertoneteamlevel, playertoneteammix)).mul(2.f), 250, 250, L_NOSHADOW|L_NODYNSHADOW);
            if(entities::ents.inrange(ent) && entities::ents[ent]->type == PLAYERSTART) entities::execlink(d, ent, false);
        }
        ai::respawned(d, local, ent);
    }

    // determines if correct gamemode/mutators are present for displaying palette colours
    // for textures, lights, mapmodels, particles which use a palette colour
    VAR(0, forcepalette, 0, 0, 2); // force palette for teams in edit mode: 0 = off, 1 = neutral, 2 = teams

    int hexpalette(int palette, int index)
    {
        if(palette >= 0 && index >= 0) switch(palette)
        {
            case 0: // misc (rainbow palettes)
            {
                if(index <= 0 || index > PULSE_MAX) break;
                return pulsecols[index-1][clamp((lastmillis/100)%PULSE_COLS, 0, PULSE_COLS-1)];
                break;
            }
            case 1: // teams
            {
                int team = index%T_COUNT;
                if(drawtex != DRAWTEX_MAP && index < T_COUNT)
                {
                    if(m_edit(gamemode) && forcepalette)
                    {
                        if(forcepalette == 1 || team > T_LAST) team = T_NEUTRAL;
                    }
                    else if(!m_team(gamemode, mutators) || team > T_LAST) team = T_NEUTRAL; // abstract team coloured levels to neutral
                }
                return TEAM(team, colour); // return color of weapon
                break;
            }
            case 2: // weapons
            {
                int weap = index%W_MAX;
                if(drawtex != DRAWTEX_MAP && !m_edit(gamemode) && index < W_MAX)
                {
                    weap = m_attr(WEAPON, weap);
                    if(!isweap(weap) || W(weap, disabled) || (m_rotweaps(gamemode, mutators) && weap < W_ITEM) || !m_check(W(weap, modes), W(weap, muts), gamemode, mutators))
                        weap = -1; // blank palette (because weapon not present in mode)
                }
                if(isweap(weap)) return W(weap, colour); // return color of weapon
                break;
            }
            case 3: // worldcols
            {
                if(index < 0 || index >= WORLDCOL_S_MAX) break;
                return getworldcol(index).tohexcolor();
            }
            default: break;
        }
        return 0xFFFFFF;
    }

    vec getpalette(int palette, int index)
    {
        return vec::fromcolor(hexpalette(palette, index));
    }

    void fixpalette(int &palette, int &index, int gver)
    {
        if(gver <= 244 && palette == 1 && index%(T_COUNT+2) > T_LAST)
            index = T_NEUTRAL; // remove kappa and sigma

        if(palette == 2)
        { // weapon colours are the weapon, or the weapon plus W_MAX to always apply, so move both when weapons were inserted
            static const struct { int gver, oldmax, from, count; } inserts[] = {
                { 273, 13, 9, 1 },  // corroder after rifle
                { 279, 14, 13, 3 }, // minigun, jetsaw and eclipse after rocket
                { 282, 17, 10, 1 }  // trident after corroder
            };
            for(size_t i = 0; i < sizeof(inserts)/sizeof(inserts[0]); i++)
            {
                if(gver > inserts[i].gver || index < 0 || index >= inserts[i].oldmax*2) continue;
                int weap = index%inserts[i].oldmax;
                if(weap >= inserts[i].from) weap += inserts[i].count;
                index = index >= inserts[i].oldmax ? weap+inserts[i].oldmax+inserts[i].count : weap;
            }
        }
    }

    float darkness(int type)
    {
        if(DRAWTEX_DARK&(1<<drawtex) && m_dark(gamemode, mutators))
            switch(type)
            {
                case DARK_ENV: return darknessenv;
                case DARK_GLOW: return darknessglow;
                case DARK_SUN: return darknesssun;
                case DARK_PART: return darknesspart;
                case DARK_AURA: return darknessaura;
                case DARK_UI: return darknessui;
                default: break;
            }

        return 1;
    }
    ICOMMAND(0, getdarkness, "i", (int *n), floatret(darkness(*n)));

    bool wantflashlight()
    {
        if(m_dark(gamemode, mutators)) return true;
        if(getflashlightcolour() > 0 && getflashlightlevel() > 0) return true;
        return false;
    }

    void flashlighteffect(gameent *d)
    {
        int fcol = getflashlightcolour(), spot = m_dark(gamemode, mutators) ? darknessflashspot : getflashlightspot();
        bvec color = bvec(fcol ? fcol : 0xFFFFFF);

        float radius = getflashlightradius();
        if(m_dark(gamemode, mutators))
        {
            if(darknessflashcolourmin) color.max(darknessflashcolourmin*255);
            if(darknessflashcolourmax) color.min(darknessflashcolourmax*255);
            if(darknessflashradiusmin) radius = max(radius, darknessflashradiusmin);
            if(darknessflashradiusmax) radius = min(radius, darknessflashradiusmax);
        }
        float level = m_dark(gamemode, mutators) ? darknessflashlevel : getflashlightlevel();
        if(d != focus) level *= flashlightlevelthird;

        static fx::FxHandle flashlight_emit = fx::getfxhandle("FX_PLAYER_FLASHLIGHT_EMIT");
        static fx::FxHandle flashlight_beam = fx::getfxhandle("FX_PLAYER_FLASHLIGHT_BEAM");

        if(d->isalive()) color.mul(shownfade(d));

        fx::createfx(d == focus ? flashlight_emit : flashlight_beam, &d->flashlightfx)
            .setentity(d)
            .setcolor(color)
            .setparam(0, radius)
            .setparam(1, spot)
            .setparam(2, level)
            .setparam(3, d != focus ? 1 : 0);
    }

    void adddynlights()
    {
        if(!dynlighteffects || !(DRAWTEX_GAME&(1<<drawtex))) return;

        if(dynlighteffects >= 2)
        {
            if(m_capture(gamemode)) capture::adddynlights();
            else if(m_defend(gamemode)) defend::adddynlights();
            else if(m_bomber(gamemode)) bomber::adddynlights();
        }

        gameent *d = NULL;
        int numdyns = numdynents();
        loopi(numdyns) if((d = (gameent *)iterdynents(i)) != NULL)
        {
            if(d->burntime && d->burnfunc(lastmillis, d->burntime))
            {
                int millis = lastmillis-d->lastres[W_R_BURN], delay = max(d->burndelay, 1);
                size_t seed = size_t(d) + (millis/50);
                float pc = 1, amt = (millis%50)/50.0f, intensity = 0.75f+(detrnd(seed, 25)*(1-amt) + detrnd(seed + 1, 25)*amt)/100.f;
                if(d->burntime-millis < delay) pc *= float(d->burntime-millis)/float(delay);
                else
                {
                    float fluc = float(millis%delay)*(0.25f+0.03f)/delay;
                    if(fluc >= 0.25f) fluc = (0.25f+0.03f-fluc)*(0.25f/0.03f);
                    pc *= 0.75f+fluc;
                }
                adddynlight(d->center(), d->height*intensity*pc, pulsecolour(d, PULSE_BURN, -1).mul(pc), 0, 0, L_NOSHADOW|L_NODYNSHADOW);
            }

            if(d->shocktime && d->shockfunc(lastmillis, d->shocktime))
            {
                int millis = lastmillis-d->lastres[W_R_SHOCK], delay = max(d->shockdelay, 1);
                size_t seed = size_t(d) + (millis/50);
                float pc = 1, amt = (millis%50)/50.0f, intensity = 0.75f+(detrnd(seed, 25)*(1-amt) + detrnd(seed + 1, 25)*amt)/100.f;
                if(d->shocktime-millis < delay) pc *= float(d->shocktime-millis)/float(delay);
                else
                {
                    float fluc = float(millis%delay)*(0.25f+0.03f)/delay;
                    if(fluc >= 0.25f) fluc = (0.25f+0.03f-fluc)*(0.25f/0.03f);
                    pc *= 0.75f+fluc;
                }
                adddynlight(d->center(), d->height*intensity*pc, pulsecolour(d, PULSE_SHOCK, -1).mul(pc), 0, 0, L_NOSHADOW|L_NODYNSHADOW);
            }

            float pulse = (d != focus ? prizeeffects : prizeeffectsself)&2 ? prizepulse(d) : 0.f;
            if(pulse > 0 || d->lasthacker >= 0)
            {
                vec colour = d->lasthacker >= 0 ? pulsecolour(d, PULSE_ALERT) : vec(0, 0, 0);
                if(pulse > 0) colour.lerp(pulsecolour(d, PULSE_PRIZE, prizepulsecycle), pulse);
                adddynlight(d->center(), d->height * 2, colour, 0, 0, L_NOSHADOW|L_NODYNSHADOW);
            }
        }
    }

    struct flashent
    {
        gameent *owner;
        float dist;

        flashent(gameent *d) : owner(d), dist(0) { dist = owner->o.squaredist(camera1->o); }
        ~flashent() {}

        static inline bool sort(const flashent *x, const flashent *y)
        {
            if(x->owner == focus) return true;
            if(y->owner == focus) return false;
            if(x->owner->actortype > y->owner->actortype) return true;
            if(x->owner->actortype < y->owner->actortype) return false;
            if(x->dist > y->dist) return true;
            return false;
        }
    };

    void checklights(bool reset = false)
    {
        if(wantflashlight())
        {
            if(!hasspotlights || reset) cleardeferredlightshaders();
            hasspotlights = true;

            gameent *d = NULL;
            int numdyns = numdynents();
            vector<flashent *> list;
            loopi(numdyns)
                if(((d = (gameent *)iterdynents(i)) != NULL) && (d->actortype < A_ENVIRONMENT))
                    if(d->isalive() || (flashlightspectator && d == focus && d->isnophys()))
                        list.add(new flashent(d));
            list.sort(flashent::sort);

            int count = min(list.length(), m_dark(gamemode, mutators) ? flashlightmaxdark : flashlightmax);
            loopi(count) flashlighteffect(list[i]->owner);
            list.deletecontents();
        }
        else if(hasspotlights)
        {
            cleardeferredlightshaders(); // drops the spotlight rows the flashlights needed, as turning them on adds them
            hasspotlights = false;
        }
    }

    bool spotlights()
    {
        return hasspotlights;
    }

    bool volumetrics()
    {
        return false;
    }

    void impulseeffect(gameent *d, float gain, int effect)
    {
        static fx::FxHandle impulsesound       = fx::getfxhandle("FX_PLAYER_IMPULSE_SOUND");
        static fx::FxHandle impulseactionsound = fx::getfxhandle("FX_PLAYER_IMPULSE_ACTION_SOUND");
        static fx::FxHandle impulseslidesound  = fx::getfxhandle("FX_PLAYER_IMPULSE_SLIDE_SOUND");
        static fx::FxHandle impulsejet         = fx::getfxhandle("FX_PLAYER_IMPULSE_JET");
        static fx::FxHandle dronefx            = fx::getfxhandle("FX_DRONE");
        static fx::FxHandle janitorfx          = fx::getfxhandle("FX_JANITOR");

        switch(effect)
        {
            case 0:
                if(d->actortype < A_ENEMY)
                {
                    if(d->impulsetimer(IM_T_SLIDE))
                        fx::createfx(impulseslidesound).setparam(0, gain).setentity(d);
                    else if(d->impulsetimer(IM_T_VAULT) || d->impulsetimer(IM_T_WALLRUN))
                        fx::createfx(impulseactionsound).setparam(0, gain).setentity(d);
                    else
                        fx::createfx(impulsesound).setparam(0, gain).setentity(d);
                }
                // fall through
            case 1:
            {
                if(!actors[d->actortype].jetfx || paused) break;

                bool sliding = false;

                fx::FxHandle *curfx = NULL;

                switch(d->actortype)
                {
                    case A_JANITOR: curfx = &janitorfx; break;
                    case A_DRONE: curfx = &dronefx; break;
                    default:
                        sliding = d->impulsetimer(IM_T_SLIDE) && d->physstate >= PHYS_SLOPE;
                        curfx = &impulsejet;
                    break;
                }

                if(curfx) fx::createfx(*curfx, &d->impulsefx)
                    .setentity(d)
                    .setparam(0, effect ? 0.0f : 1.0f)
                    .setparam(1, sliding ? 1.0f : 0.0f)
                    .setcolor(bvec(getcolour(d)));

                break;
            }
            default: break;
        }
    }

    void prizeeffect(gameent *d)
    {
        static fx::FxHandle prizefx = fx::getfxhandle("FX_PRIZE_OPEN");
        fx::createfx(prizefx, &d->prizefx).setentity(d);
    }

    void enveffect(gameent *d)
    {
        if((d->inmaterial&MATF_VOLUME) != MAT_WATER || d->submerged < 0.1f) return;

        static fx::FxHandle underwater = fx::getfxhandle("FX_PLAYER_ENV_WATER");

        fx::createfx(underwater, &d->envfx).setentity(d).setparam(0, d->submerged).setcolor(bvec(getwatercolour(d->inmaterial&MATF_INDEX)));
    }

    void moveeffect(gameent *d)
    { // the loop an actor makes as it moves, a roller's rolling or a drone's hover, param 0 is its speed against its top speed
        static fx::FxHandle rollfx = fx::getfxhandle("FX_ROLLER");
        static fx::FxHandle hoverfx = fx::getfxhandle("FX_DRONE_HOVER");

        fx::FxHandle *curfx = NULL;
        switch(d->actortype)
        {
            case A_ROLLER: curfx = &rollfx; break;
            case A_DRONE: curfx = &hoverfx; break;
            default: return;
        }

        fx::createfx(*curfx, &d->movefx).setentity(d).setparam(0, clamp(d->vel.magnitude() / max(d->speed, 1.f), 0.f, 1.f));
    }

    void collecteffect(gameent *d)
    { // a piece of junk going into a janitor, no more than so many a second or a pile of it is just noise
        static fx::FxHandle collectfx = fx::getfxhandle("FX_JANITOR_COLLECT");
        if(d->lastcollect && lastmillis - d->lastcollect < janitorcollectdelay) return;
        d->lastcollect = max(lastmillis, 1);
        fx::createfx(collectfx).setentity(d).setfrom(d->nozzlepos());
    }

    void janitoreffect(gameent *d)
    { // air drawn in from the junk while it collects, coughs once it has a prize, and smoke and a straining motor when it's full
        static fx::FxHandle suckfx = fx::getfxhandle("FX_JANITOR_SUCK");
        static fx::FxHandle coughfx = fx::getfxhandle("FX_JANITOR_COUGH");
        static fx::FxHandle fullfx = fx::getfxhandle("FX_JANITOR_FULL");

        if(d->actortype != A_JANITOR || paused) return;

        if(d->isfull)
        {
            d->trackfull();
            fx::createfx(fullfx, &d->fullfx).setentity(d);
            return;
        }

        vec nozzle = d->nozzlepos(), pull(0, 0, 0);
        int pieces = 0;
        loopv(projs::junkprojs)
        {
            projent &proj = *projs::junkprojs[i];
            if(!proj.isjunk(m_messy(gamemode, mutators), true)) continue;

            vec dir = vec(proj.o).sub(nozzle);
            float dist = dir.magnitude();
            if(dist < 1 || dist >= janitorsuckdist) continue;

            pull.add(dir.div(dist));
            if(++pieces >= janitorwispfull) break;
        }

        // one whirl of dust for all of it, leaning towards the junk and growing with how much there is
        float ease = min(curtime / float(janitorwispease), 1.f);
        d->suckamt += ((pieces ? 0.5f + 0.5f * pieces / float(janitorwispfull) : 0.f) - d->suckamt) * ease;
        if(pieces)
        {
            pull.div(pieces).add(vec(0, 0, -0.75f)); // always somewhat downwards, so that it reads as coming out of the nozzle
            d->suckdir.lerp(pull.safenormalize(), ease);
        }
        if(d->suckamt > 0.05f)
        {
            vec dir = vec(d->suckdir).safenormalize(), side, up;
            if(dir.iszero()) dir = vec(0, 0, -1);
            side.orthogonal(dir);
            side.normalize();
            up.cross(dir, side);

            float len = janitorsuckdist * 0.4f * d->suckamt;
            loopi(janitorwisps)
            { // each turns up the funnel from its mouth to the nozzle, faster and tighter as it nears
                float amt = fmodf(lastmillis / float(janitorwisptime) + i / float(janitorwisps), 1.f), left = 1 - powf(amt, 1.4f),
                      angle = (i * 137.5f + amt * amt * 540.f) * RAD, radius = 0.5f + len * 0.3f * left;
                vec pos = vec(nozzle).add(vec(dir).mul(len * left)).add(vec(side).mul(cosf(angle) * radius)).add(vec(up).mul(sinf(angle) * radius));
                part_create(PART_SMOKE_SOFT, 1, pos, 0xFFF4E4, 3.f + 3.f * left, 0.65f * d->suckamt * min(amt * 4, 1.f));
            }
            fx::createfx(suckfx, &d->suckfx).setentity(d).setfrom(nozzle).setparam(0, min(d->suckamt, 1.f));
        }

        if(!d->hasprize) return;
        if(d->nextcough && lastmillis >= d->nextcough)
        {
            fx::createfx(coughfx).setentity(d).setfrom(nozzle);
            // HIT_JANITOR keeps the scraps from being junk again
            loopi(1 + rnd(2)) projs::create(nozzle, vec(nozzle).add(vec(rnd(21) - 10, rnd(21) - 10, rnd(11))), true, d, PROJ_DEBRIS, -1, HIT_JANITOR, 1500 + rnd(1500), 0, 0, rnd(25) + 15);
        }
        if(!d->nextcough || lastmillis >= d->nextcough) d->nextcough = lastmillis + janitorcoughtime + rnd(janitorcoughtime);
    }

    float armprogress(gameent *d)
    { // how far an armed kamikaze's fuse has run, or -1 when it isn't armed
        int fuse = A(d->actortype, fuse);
        if(d->lastarm <= 0 || fuse <= 0 || !d->isalive()) return -1;
        return clamp(float(lastmillis - d->lastarm) / fuse, 0.f, 1.f);
    }

    float armflash(gameent *d)
    { // how far the current flash of an armed kamikaze has run, 0 between flashes
        if(armprogress(d) < 0 || !d->lastarmflash) return 0;
        int len = A(d->actortype, fuseflashtime), elapsed = lastmillis - d->lastarmflash;
        return elapsed < len ? elapsed / float(len) : 0.f;
    }

    void lockeffect(gameent *d)
    { // the beam and rising tone of an actor warning its target, param 0 is how far the warning has run
        if(!d->lockmillis) return;
        int delay = A(d->actortype, lockdelay), elapsed = lastmillis - d->lockmillis;
        if(delay <= 0 || elapsed >= delay) return;
        gameent *t = getclient(d->locktarget);
        if(!t || !t->isalive()) return;

        static fx::FxHandle lockfx = fx::getfxhandle("FX_DRONE_LOCK");
        fx::createfx(lockfx, &d->lockfx)
            .setfrom(d->muzzletag(d->weapselect))
            .setto(t->center())
            .setcolor(bvec(getcolour(d)))
            .setentity(d)
            .setparam(0, elapsed / float(delay));
    }

    void armeffect(gameent *d)
    { // flash and beep faster as the fuse runs out, the glow in getplayermaterials follows the same flash
        float progress = armprogress(d);
        if(progress < 0)
        {
            d->lastarmflash = 0;
            if(d->armfx) fx::stopfx(d->armfx);
            return;
        }

        int slow = A(d->actortype, fusepulseslow), fast = A(d->actortype, fusepulsefast), interval = int(slow + (fast - slow) * progress);
        if(!d->lastarmflash || lastmillis - d->lastarmflash >= interval)
        {
            d->lastarmflash = max(lastmillis, 1);
            static fx::FxHandle beepfx = fx::getfxhandle("FX_ROLLER_ARMED_BEEP");
            fx::createfx(beepfx).setentity(d);
        }

        static fx::FxHandle armfx = fx::getfxhandle("FX_ROLLER_ARMED");
        fx::createfx(armfx, &d->armfx).setentity(d).setparam(0, progress).setparam(1, armflash(d));
    }

    void setmode(int nmode, int nmuts) { modecheck(nextmode = nmode, nextmuts = nmuts); }
    ICOMMAND(0, mode, "ii", (int *val, int *mut), setmode(*val, *mut));

    void footstep(gameent *d, int curfoot)
    {
        if(!actors[d->actortype].steps || footstepsoundmaxgain <= 0) return;
        bool moving = d->move || d->strafe, liquid = physics::liquidcheck(d), onfloor = !(A(d->actortype, abilities)&(1<<A_A_FLOAT)) && (d->physstate >= PHYS_SLOPE || physics::sticktospecial(d));
        if(curfoot < 0 || (moving && (liquid || onfloor)))
        {
            float mag = d->vel.magnitude(), m = min(footstepsoundmax, footstepsoundmin), n = max(footstepsoundmax, footstepsoundmin);
            if(n > m && mag > m)
            {
                if(curfoot < 0) curfoot = d->lastfoot;
                if(curfoot < 0 || curfoot > 1) curfoot = 0;
                int sound = -1;

                if(liquid && (!onfloor || rnd(4))) sound = S_SWIMSTEP;
                else sound = (curfoot != 0) != d->lefthanded ? S_FOOTSTEP_R : S_FOOTSTEP_L; // a left-hander's left foot is the model's right one

                float amt = clamp(mag/n, 0.f, 1.f)*(cuefocus(d) ? footstepsoundfocus : footstepsoundlevel);
                if(onfloor && !d->sprinting() && !(d->running() && A(d->actortype, abilities)&(1<<A_A_DROPKICK))) amt *= d->running() ? footstepsoundmedium : footstepsoundlight;
                float gain = clamp(amt*footstepsoundmaxgain, footstepsoundmingain, footstepsoundmaxgain);
                emitsound(sound, d->gettag(TAG_TOE+curfoot), d, &d->sschan[curfoot], d != focus ? SND_PLACED : SND_PLACED|SND_PRIORITY, gain, 1, footstepsoundrolloff > 0 ? footstepsoundrolloff : -1.f, footstepsoundrefdist > 0 ? footstepsoundrefdist : -1.f);;
            }
        }
    }

    float prizepulse(gameent *d)
    { // how strongly the colours of their prize pulse show, coming in and going again with its sound
        if(!d->prizestart) return 0.f;
        int millis = lastmillis - d->prizestart;
        if(millis < 0 || millis >= prizepulselen) return 0.f;
        return min(min(millis / float(prizepulsein), (prizepulselen - millis) / float(prizepulseout)), 1.f);
    }

    void checkprizepulse(gameent *d)
    {
        bool hassound = issound(d->plchan[PLCHAN_ALERT]);
        int prize = d->isprize(viewer());
        if(!prize)
        {
            if(hassound) soundsources[d->plchan[PLCHAN_ALERT]].clear();
            d->prizecycle = -1;
            d->prizestart = 0;
            return;
        }

        bool cansound = prize != 2 && (cuefocus(d) ? prizeeffectsself : prizeeffects)&1; // dominating the viewer only shows
        float gain = cuefocus(d) ? prizeloopself : (d->actortype == A_JANITOR ? prizeloopjanitor : prizeloopplayer);
        if(hassound)
        {
            if(cansound) soundsources[d->plchan[PLCHAN_ALERT]].gain = gain;
            else soundsources[d->plchan[PLCHAN_ALERT]].clear();
        }

        int cycle = lastmillis / prizepulsetime; // the same for everyone, so that they all pulse together and are quiet together
        if(d->prizecycle == cycle) return;
        bool joining = d->prizecycle < 0; // waits for the next one rather than coming in partway
        d->prizecycle = cycle;
        if(joining || (d->prizestart && lastmillis - d->prizestart < prizepulselen)) return; // changing prizepulsetime can skip ahead

        d->prizestart = max(lastmillis, 1);
        if(!cansound) return;
        if(issound(d->plchan[PLCHAN_ALERT])) soundsources[d->plchan[PLCHAN_ALERT]].clear();
        emitsound(S_PRIZELOOP, getplayersoundpos(d), d, &d->plchan[PLCHAN_ALERT], SND_PRIORITY, gain);
    }

    void checkoften(gameent *d, bool local)
    {
        adjustscaled(d->quake, quakedelta, quakefade);
        int prevstate = isweap(d->weapselect) ? d->weapstate[d->weapselect] : W_S_IDLE;
        float offset = d->height, minz = d->feetpos().z;
        d->o.z -= d->height;

        entities::physents(d);
        d->configure(lastmillis, gamemode, mutators, physics::hasaffinity(d), curtime, playerrotdecay, playerrotinertia, playerrotmaxinertia);

        if(d->isalive())
        {
            if(d->floored())
            { // lies low until it gets up
                float low = d->zradius*flooredheight;
                if(d->dropkick == DROPKICK_RISE) d->height = low + (d->zradius - low)*clamp((lastmillis - d->dropkickmillis)/float(A(d->actortype, dropkickrise)), 0.f, 1.f);
                else d->height = max(d->height - (d->zradius - low)*curtime/float(PHYSMILLIS), low);
            }
            else if(!physics::movepitch(d, true))
            {
                bool sliding = d->impulsetimer(IM_T_SLIDE) != 0, crouching = sliding || (d->action[AC_CROUCH] && A(d->actortype, abilities)&(1<<A_A_CROUCH)),
                    moving = d->move || d->strafe || (d->physstate < PHYS_SLOPE && !physics::laddercheck(d)), ishi = moving && !sliding;
                float zradlo = d->zradius*crouchheight, zradhi = d->zradius*crouchheightmoving, zrad = ishi ? zradhi : zradlo;
                vec old = d->o;

                if(A(d->actortype, abilities)&(1<<A_A_CROUCH) && (!crouching || ishi))
                {
                    short wantcrouch[2] = { 0, 0 };
                    loopj(2)
                    {
                        if(j)
                        {
                            vec dir;
                            vecfromyawpitch(d->yaw, 0.f, d->move, d->strafe, dir);
                            d->o.add(dir);
                        }
                        d->o.z += d->zradius;
                        d->height = d->zradius;
                        if(collide(d, vec(0, 0, 1), 0, false) || collideinside) loopk(2)
                        {
                            zrad = k ? zradlo : zradhi;
                            float zoff = d->zradius - zrad;
                            d->o.z -= zoff;
                            d->height = zrad;
                            if(!collide(d, vec(0, 0, 1), 0, false) && !collideinside)
                            {
                                wantcrouch[j] = k + 1;
                                break;
                            }
                            d->o.z += zoff;
                        }
                        d->o = old;
                        d->height = offset;
                    }
                    loopj(2) if(wantcrouch[j])
                    {
                        if(ishi && wantcrouch[j] == 2) ishi = false;
                        crouching = true;
                    }
                    zrad = ishi ? zradhi : zradlo;
                }
                if(crouching || d->crouching(true))
                {
                    float zamt = max(d->zradius - zrad, d->zradius*0.1f)*curtime/float(PHYSMILLIS); // at least some, to get up from lower when moving takes little or no crouching
                    if(crouching)
                    {
                        if(d->actiontime[AC_CROUCH] <= 0) d->actiontime[AC_CROUCH] = lastmillis;
                        if(d->height > zrad && ((d->height -= zamt) < zrad)) d->height = zrad;
                        else if(d->height < zrad && ((d->height += zamt) > zrad)) d->height = zrad;
                    }
                    else
                    {
                        if(d->actiontime[AC_CROUCH] >= 0) d->actiontime[AC_CROUCH] = -lastmillis;
                        if(d->height < d->zradius && ((d->height += zamt) > d->zradius)) d->height = d->zradius;
                        else if(d->height > d->zradius && ((d->height -= zamt) < d->zradius)) d->height = d->zradius;
                    }
                }
                else
                {
                    d->height = d->zradius;
                    d->actiontime[AC_CROUCH] = 0;
                }
            }

            if(d->running() && d->move > 0 && !d->strafe && (movesprintrotvel == 0.0f || movesprintrotvel > fabs(d->rotvel.x)) && d->vel.magnitude() > 0.0f)
            {
                if((d->physstate >= PHYS_SLOPE || physics::sticktospecial(d, false)) && ((d->sprinttime += curtime) > A(d->actortype, sprinttime)))
                    d->sprinttime = A(d->actortype, sprinttime);
            }
            else if(movesprintdecay == 0.0f || ((d->sprinttime -= int(curtime * movesprintdecay)) < 0)) d->sprinttime = 0;

            if(physics::movepitch(d, true) || d->hasparkour() || d->impulseeffect() || d->sprinting()) impulseeffect(d, 1.f, 1);

            enveffect(d);
            moveeffect(d);
            armeffect(d);
            lockeffect(d);
            janitoreffect(d);
        }
        else
        {
            d->height = d->zradius;
            d->actiontime[AC_CROUCH] = d->sprinttime = 0;
        }

        d->o.z += d->airmillis ? offset : d->height;
        float feetz = d->feetpos().z;
        if(feetz < minz) d->o.z += minz - feetz; // ensure player doesn't end up lower than they were

        bool collectcount = false, collectmeter = false;
        if(d->regenimpulse())
        {
            bool onfloor = !(A(d->actortype, abilities)&(1<<A_A_FLOAT)) && (d->physstate >= PHYS_SLOPE || physics::sticktospecial(d, false) || physics::liquidcheck(d)); // collect time until we are able to act upon it

            #define IMPULSEMOD(name, type, test, check, body) \
            { \
                if(impulsecost##name && (test)) \
                { \
                    float skew = d->impulseskew##name(onfloor); \
                    if(skew > 0.0f) \
                    { \
                        int timeslice = int(floorf((curtime + d->impulse[IM_COLLECT_##type]) * skew)); \
                        if(check) { body; } \
                        else \
                        { \
                            d->impulse[IM_COLLECT_##type] += curtime; \
                            if(!d->impulse[IM_LASTCOL_##type]) d->impulse[IM_LASTCOL_##type] = lastmillis; \
                            collect##name = true; \
                        } \
                    } \
                } \
            }

            IMPULSEMOD(count, COUNT, d->impulse[IM_COUNT] > 0, timeslice >= impulsecostcount,
                while(timeslice >= impulsecostcount && d->impulse[IM_COUNT] > 0)
                {
                    timeslice -= impulsecostcount;
                    d->impulse[IM_COUNT]--;
                }
                d->impulse[IM_COLLECT_COUNT] = timeslice;
            );
            IMPULSEMOD(meter, METER, d->impulse[IM_METER] > 0, timeslice > 0,
                d->impulse[IM_METER] = max(d->impulse[IM_METER] - timeslice, 0);
                d->impulse[IM_COLLECT_METER] = 0;
            );
        }
        #define IMPULSECOLLECT(name, type) \
            if(!collect##name) d->impulse[IM_COLLECT_##type] = d->impulse[IM_LASTCOL_##type] = 0;
        IMPULSECOLLECT(count, COUNT);
        IMPULSECOLLECT(meter, METER);

        if(isweap(d->weapselect) && gs_playing(gamestate) && d->isalive())
        {
            bool secondary = physics::secondaryweap(d);
            bool firing = d->weapstate[d->weapselect] == (secondary ? W_S_SECONDARY : W_S_PRIMARY);

            if(d->wasfiring != d->weapselect && firing)
            {
                d->wasfiring = d->weapselect;
                emitsound(WSNDFB(d->weapselect, secondary), weapons::getweapsoundpos(d, d->getmuzzle()), d, &d->wschan[WS_BEGIN_CHAN]);
            }
            else if(d->wasfiring == d->weapselect && !firing)
            {
                d->wasfiring = -1;
                emitsound(WSNDFE(d->weapselect, secondary), weapons::getweapsoundpos(d, d->getmuzzle()), d, &d->wschan[WS_END_CHAN]);
            }

            if(d->weapselect < W_ALL && d->weapstate[d->weapselect] != W_S_RELOAD && prevstate == W_S_RELOAD && playreloadnotify&(cuefocus(d) ? 1 : 2) && (d->weapammo[d->weapselect][W_A_CLIP] >= W(d->weapselect, ammoclip) || playreloadnotify&(cuefocus(d) ? 4 : 8)) && reloadnotifygain > 0)
                    emitsound(WSND(d->weapselect, S_W_NOTIFY), weapons::getweapsoundpos(d, TAG_ORIGIN), d, &d->wschan[WS_MAIN_CHAN], 0, reloadnotifygain);

            if(d->weapstate[d->weapselect] == W_S_POWER || d->weapstate[d->weapselect] == W_S_ZOOM)
            {
                int millis = lastmillis-d->weaptime[d->weapselect];
                if(millis >= 0 && millis <= d->weapwait[d->weapselect])
                {
                    float amt = millis/float(d->weapwait[d->weapselect]), gain = 1.f;
                    int snd = d->weapstate[d->weapselect] == W_S_POWER ? WSND2(d->weapselect, secondary, S_W_POWER) : WSND(d->weapselect, S_W_ZOOM);
                    if(W2(d->weapselect, cooktime, secondary)) switch(W2(d->weapselect, cooked, secondary))
                    {
                        case 4: case 5: gain = 0.1f+((1.f-amt)*0.9f); break; // longer
                        case 1: case 2: case 3: default: gain = 0.1f+(amt*0.9f); break; // shorter
                    }
                    if(issound(d->wschan[WS_POWER_CHAN])) soundsources[d->wschan[WS_POWER_CHAN]].gain = gain;
                    else emitsound(snd, weapons::getweapsoundpos(d, TAG_ORIGIN), d, &d->wschan[WS_POWER_CHAN], SND_LOOP, gain);
                }
                else if(d->wschan[WS_POWER_CHAN] >= 0)
                {
                    if(issound(d->wschan[WS_POWER_CHAN])) soundsources[d->wschan[WS_POWER_CHAN]].clear();
                    d->wschan[WS_POWER_CHAN] = -1;
                }
            }
            else if(d->wschan[WS_POWER_CHAN] >= 0)
            {
                if(issound(d->wschan[WS_POWER_CHAN])) soundsources[d->wschan[WS_POWER_CHAN]].clear();
                d->wschan[WS_POWER_CHAN] = -1;
            }
            if(W2(d->weapselect, cooked, true)&W_C_KEEP && d->prevstate[d->weapselect] == W_S_ZOOM && !d->action[AC_SECONDARY])
            {
                d->prevstate[d->weapselect] = W_S_IDLE;
                d->prevtime[d->weapselect] = 0;
            }
        }
        else if(d->wschan[WS_POWER_CHAN] >= 0)
        {
            if(issound(d->wschan[WS_POWER_CHAN])) soundsources[d->wschan[WS_POWER_CHAN]].clear();
            d->wschan[WS_POWER_CHAN] = -1;
        }

        if(local)
        {
            if(d->respawned >= 0 && lastmillis-d->respawned >= 2500) d->respawned = -1;
            if(d->suicided >= 0 && lastmillis-d->suicided >= 2500) d->suicided = -1;
        }

        int restime[W_R_MAX] = { d->burntime, d->bleedtime, d->shocktime, d->corrodetime };
        loopi(W_R_MAX) if(d->lastres[i] > 0 && lastmillis-d->lastres[i] >= restime[i]) d->resetresidual(i);
        if(gs_playing(gamestate) && d->isalive() && actors[d->actortype].steps)
        {
            int curfoot = d->curfoot();
            bool hassound = footstepsounds&(cuefocus(d) ? 1 : 2);
            if(hassound)
            {
                if(curfoot >= 0 && curfoot != d->lastfoot)
                {
                    footstep(d, curfoot);
                    d->lastfoot = curfoot;
                }
                loopi(2) if(issound(d->sschan[i])) soundsources[d->sschan[i]].pos = d->foottag(i); // each step is heard from its foot
            }
            else loopi(2) if(d->sschan[i] >= 0)
            {
                if(issound(d->sschan[i])) soundsources[d->sschan[i]].clear();
                d->sschan[i] = -1;
            }
        }

        if(actors[d->actortype].weapfx)
        {
            int millis = lastmillis-d->weaptime[d->weapselect];
            bool last = millis > 0 && millis < d->weapwait[d->weapselect],
                 powering = last && d->weapstate[d->weapselect] == W_S_POWER,
                 secondary = physics::secondaryweap(d);
            float amt = last ? (lastmillis-d->weaptime[d->weapselect])/float(d->weapwait[d->weapselect]) : 1.f;
            int color = WHCOL(d, d->weapselect, fxcol, secondary);

            if(powering && showweapfx)
            {
                int fxtype = W2(d->weapselect, fxtypepower, secondary);
                fx::FxHandle fxhandle = getweapfx(fxtype);
                if(fxhandle.isvalid())
                {
                    vec from = d->muzzletag(d->weapselect);
                    vec targ;
                    safefindorientation(d->o, d->yaw, d->pitch, targ);
                    targ.sub(from).normalize().add(from);
                    fx::emitter &e = fx::createfx(fxhandle, &d->weaponfx)
                        .setfrom(from)
                        .setto(targ)
                        .setcolor(bvec(color))
                        .setentity(d);

                    e.setparam(W_FX_POWER_PARAM, amt);
                }
            }
        }

        checkprizepulse(d);
    }

    void checkfloor(gameent *d)
    {
        if(!d->isalive()) return;

        vec pos = d->feetpos();
        if(d->impulsetimer(IM_T_WALLRUN) == 0 && (d->physstate >= PHYS_SLOPE || physics::sticktospecial(d, false) || physics::liquidcheck(d)) && pos.z > 0 && d->floortime(lastmillis))
        {
            int mat = lookupmaterial(pos);
            if(!isclipped(mat&MATF_VOLUME) && !(mat&MAT_DEATH)) d->floorpos = pos;
        }
    }

    void checkplayers()
    {
        checkfloor(player1);

        loopv(players) if(players[i])
        {
            gameent *d = players[i];
            if(d->ai)
            {
                checkfloor(d);
                continue;
            }

            if(!gs_playing(gamestate)) continue;

            entities::checkitems(d);

            const int lagtime = totalmillis-d->lastupdate;
            if(!lagtime) continue;
            //else if(lagtime > 1000) continue;

            physics::smoothplayer(d, 1, false);
        }
    }

    bool burn(gameent *d, int weap, int flags)
    {
        if(wr_burns(weap, flags) && ((d->inmaterial&MATF_VOLUME) != MAT_WATER || d->submerged < WATERPHYS(extinguish, d->inmaterial)))
        {
            d->lastrestime[W_R_BURN] = lastmillis;
            if(isweap(weap) || flags&HIT_MATERIAL) d->lastres[W_R_BURN] = lastmillis;
            else return true;
        }
        return false;
    }

    bool bleed(gameent *d, int weap, int flags)
    {
        if(wr_bleeds(weap, flags))
        {
            d->lastrestime[W_R_BLEED] = lastmillis;
            if(isweap(weap) || flags&HIT_MATERIAL) d->lastres[W_R_BLEED] = lastmillis;
            else return true;
        }
        return false;
    }

    bool shock(gameent *d, int weap, int flags)
    {
        if(wr_shocks(weap, flags))
        {
            d->lastrestime[W_R_SHOCK] = lastmillis;
            if(isweap(weap) || flags&HIT_MATERIAL) d->lastres[W_R_SHOCK] = lastmillis;
            else return true;
        }
        return false;
    }

    bool corrode(gameent *d, int weap, int flags)
    {
        if(wr_corrodes(weap, flags))
        {
            d->lastrestime[W_R_CORRODE] = lastmillis;
            if(isweap(weap) || flags&HIT_MATERIAL) d->lastres[W_R_CORRODE] = lastmillis;
            else return true;
        }
        return false;
    }

    VAR(IDF_READONLY, lasthitmarker, 0, 0, INT_MAX);
    static int damagemergeseqid = 0;

    struct damagemerge
    {

        enum { HURT = 0, BURN, BLEED, SHOCK, CORRODE, MAX };

        gameent *to, *from;
        int type, weap, flags, fromweap, fromflags, amt,
            millis, ready, delay, length, combine, seqid;

        damagemerge() : to(NULL), from(NULL), type(HURT), weap(-1), flags(0), fromweap(-1), fromflags(0), amt(0), millis(totalmillis ? totalmillis : 1), ready(0), delay(0), length(0), combine(0) { advance(); }
        damagemerge(gameent *d, gameent *v, int t, int w, int f, int fw, int ff, int m, int md = 0, int ml = 0, int mc = 0) :
            to(d), from(v), type(t), weap(w), flags(f), fromweap(fw), fromflags(ff), amt(m), millis(totalmillis ? totalmillis : 1), ready(0), delay(md), length(ml), combine(mc) { advance(); }

        void advance()
        {
            seqid = damagemergeseqid++;
            if(damagemergeseqid < 0) damagemergeseqid = 0;
        }

        bool merge(const damagemerge &m)
        {
            if(to != m.to || from != m.from || type != m.type || delay != m.delay || length != m.length || combine != m.combine)
                return false;

            if(ready && (!combine || totalmillis - ready > combine))
                return false;

            amt += m.amt;
            flags |= m.flags;
            return true;
        }

        void effect()
        {
            if(playdamagetones && cuefocus(from) && (damagetoneself || to != focus))
            {
                int snd = -1;
                float gain = damagetonegain;

                if(m_team(gamemode, mutators) && to->team == from->team && from != to)
                {
                    snd = S_ALARM;
                    gain = damagetonealarm;
                }
                else if(type == BURN) snd = S_BURNED;
                else if(type == BLEED) snd = S_BLEED;
                else if(type == SHOCK) snd = S_SHOCK;
                else if(type == CORRODE) snd = S_CORRODE;
                else
                {
                    const float dmgsnd[8] = { 0, 0.1f, 0.25f, 0.5f, 0.75f, 1.f, 1.5f, 2.f };
                    int hp = to->gethealth(gamemode, mutators);

                    loopirev(8) if(amt >= hp * dmgsnd[i])
                    {
                        snd = S_DAMAGE + i;
                        break;
                    }
                }

                if(gain > 0 && snd >= 0) emitsound(snd, getplayersoundpos(to), to, NULL, SND_CLAMPED, gain);
            }

            if(from == player1 && from != to && type == HURT)
            {
                lasthitmarker = lastmillis;
                if(playhitmarkers) emitsound(S_DAMAGE_TICK, getplayersoundpos(from), from);
            }

            ready = totalmillis;
        }
    };

    vector<damagemerge> damagemerges;

    void removedamagemergeall()
    {
        loopvrev(damagemerges) damagemerges.remove(i);
    }

    void removedamagemerges(gameent *d)
    {
        loopvrev(damagemerges)
        {
            damagemerge &m = damagemerges[i];
            if(m.to != d && m.from != d) continue;
            damagemerges.remove(i);
        }
    }

    void flushdamagemerges()
    {
        loopv(damagemerges)
        {
            damagemerge &m = damagemerges[i];
            if(m.ready)
            {
                if(totalmillis - m.ready >= m.length) damagemerges.remove(i--);
                continue;
            }

            if(totalmillis - m.millis >= m.delay) m.effect();
        }
    }

    void checkdamagemerges()
    {
        static int lastcheck = 0; // ensure state is updated
        if(totalmillis == lastcheck) return;
        flushdamagemerges();
        lastcheck = totalmillis;
    }

    void pushdamagemerge(gameent *d, gameent *v, int type, int weap, int flags, int fromweap, int fromflags, int damage, int delay, int length, int combine)
    {
        checkdamagemerges();

        damagemerge dt(d, v, type, weap, flags, fromweap, fromflags, damage, delay, length, combine);
        loopv(damagemerges) if(damagemerges[i].merge(dt)) return;

        damagemerges.add(dt);
    }

    bool candamagemerge(gameent *d, const damagemerge &m)
    {
        if(m.to != d || m.from == d || !m.to->isalive() || m.amt <= 0) return false;
        if(m.to->actortype >= A_ENEMY && m.from->actortype >= A_ENEMY) return false;
        if(m_team(gamemode, mutators) && m.to->team == m.from->team) return false;

        return true;
    }

    gameent *bestdamagemerge(gameent *d)
    {
        static vector<int> totaldamage;
        totaldamage.setsize(0);
        checkdamagemerges();

        gameent *best = NULL;
        int bestamt = 0;
        loopv(damagemerges)
        {
            damagemerge &m = damagemerges[i];

            if(!candamagemerge(d, m)) continue;
            while(m.to->clientnum >= totaldamage.length()) totaldamage.add(0);

            totaldamage[m.to->clientnum] += m.amt;
            if(!best || totaldamage[m.to->clientnum] > bestamt)
            {
                bestamt = totaldamage[m.to->clientnum];
                best = m.to;
            }
        }

        return best;
    }

    bool hasdamagemerge(gameent *d, gameent *e)
    {
        checkdamagemerges();

        loopv(damagemerges)
        {
            damagemerge &m = damagemerges[i];
            if(m.from != e || !candamagemerge(d, m)) continue;
            return true;
        }

        return false;
    }

    int numdamagemerges(int from, int to)
    {
        checkdamagemerges();

        int count = 0;
        loopv(damagemerges)
        {
            damagemerge &m = damagemerges[i];
            if(from >= 0 && m.from->clientnum != from) continue;
            if(to >= 0 && m.to->clientnum != to) continue;
            count++;
        }

        return count;
    }

    ICOMMAND(0, getdamages, "", (), checkdamagemerges(); intret(damagemerges.length()));
    ICOMMAND(0, getdamagefrom, "b", (int *n), checkdamagemerges(); intret(damagemerges.inrange(*n) ? damagemerges[*n].from->clientnum : -1));
    ICOMMAND(0, getdamageclient, "b", (int *n), checkdamagemerges(); intret(damagemerges.inrange(*n) ? damagemerges[*n].to->clientnum : -1));
    ICOMMAND(0, getdamagetype, "b", (int *n), checkdamagemerges(); intret(damagemerges.inrange(*n) ? damagemerges[*n].type : -1));
    ICOMMAND(0, getdamageweap, "b", (int *n), checkdamagemerges(); intret(damagemerges.inrange(*n) ? damagemerges[*n].weap : -1));
    ICOMMAND(0, getdamageflags, "b", (int *n), checkdamagemerges(); intret(damagemerges.inrange(*n) ? damagemerges[*n].flags : 0));
    ICOMMAND(0, getdamagefromweap, "b", (int *n), checkdamagemerges(); intret(damagemerges.inrange(*n) ? damagemerges[*n].fromweap : -1));
    ICOMMAND(0, getdamagefromflags, "b", (int *n), checkdamagemerges(); intret(damagemerges.inrange(*n) ? damagemerges[*n].fromflags : 0));
    ICOMMAND(0, getdamageamt, "b", (int *n), checkdamagemerges(); intret(damagemerges.inrange(*n) ? damagemerges[*n].amt : 0));
    ICOMMAND(0, getdamagemillis, "b", (int *n), checkdamagemerges(); intret(damagemerges.inrange(*n) ? damagemerges[*n].millis : 0));
    ICOMMAND(0, getdamageready, "b", (int *n), checkdamagemerges(); intret(damagemerges.inrange(*n) ? damagemerges[*n].ready : 0));
    ICOMMAND(0, getdamagedelay, "b", (int *n), checkdamagemerges(); intret(damagemerges.inrange(*n) ? damagemerges[*n].delay : 0));
    ICOMMAND(0, getdamagecombine, "b", (int *n), checkdamagemerges(); intret(damagemerges.inrange(*n) ? damagemerges[*n].combine : 0));
    ICOMMAND(0, getdamagelength, "b", (int *n), checkdamagemerges(); intret(damagemerges.inrange(*n) ? damagemerges[*n].length : 0));
    ICOMMAND(0, getdamageseqid, "b", (int *n), checkdamagemerges(); intret(damagemerges.inrange(*n) ? damagemerges[*n].seqid : -1));
    ICOMMAND(0, getdamagemerges, "bb", (int *f, int *t), intret(numdamagemerges(*f, *t)));

    #define LOOPDAMAGE(name,op) \
        ICOMMAND(0, loopdamage##name, "iire", (int *count, int *skip, ident *id, uint *body), \
        { \
            checkdamagemerges(); \
            if(damagemerges.empty()) return; \
            loopstart(id, stack); \
            op(damagemerges, *count, *skip, \
            { \
                loopiter(id, stack, i); \
                execute(body); \
            }); \
            loopend(id, stack); \
        }); \
        ICOMMAND(0, loopdamage##name##if, "iiree", (int *count, int *skip, ident *id, uint *cond, uint *body), \
        { \
            checkdamagemerges(); \
            if(damagemerges.empty()) return; \
            loopstart(id, stack); \
            op(damagemerges, *count, *skip, \
            { \
                loopiter(id, stack, i); \
                if(executebool(cond)) execute(body); \
            }); \
            loopend(id, stack); \
        }); \
        ICOMMAND(0, loopdamage##name##while, "iiree", (int *count, int *skip, ident *id, uint *cond, uint *body), \
        { \
            checkdamagemerges(); \
            if(damagemerges.empty()) return; \
            loopstart(id, stack); \
            op(damagemerges, *count, *skip, \
            { \
                loopiter(id, stack, i); \
                if(!executebool(cond)) break; \
                execute(body); \
            }); \
            loopend(id, stack); \
        });
    LOOPDAMAGE(,loopcsv);
    LOOPDAMAGE(rev,loopcsvrev);

    // Damage indicators: where another player's hits on each player came from, kept apart from damagemerge's tone and marker timings
    VARR(damagedirmax, 16); // per player, the newest are kept
    VAR(IDF_PERSIST, huddamagehold, 0, 800, VAR_MAX); // time a Damage indicator stays at full strength before fading
    VAR(IDF_PERSIST, huddamagetime, 1, 2000, VAR_MAX); // time until a Damage indicator has faded out

    struct damagedirstate
    {
        struct damagedir
        {
            gameent *to, *from;
            vec origin;
            int millis;
            float amt;
        };

        vector<damagedir> dirs; // oldest first

        void flush()
        {
            loopv(dirs) if(totalmillis - dirs[i].millis >= max(huddamagetime, huddamagehold)) dirs.remove(i--);
        }

        void add(gameent *d, gameent *v, int damage)
        {
            flush();
            float amt = damage / float(max(d->gethealth(gamemode, mutators), 1));
            int count = 0;
            loopvrev(dirs)
            {
                damagedir &m = dirs[i];
                if(m.to != d) continue;
                if(m.from == v)
                {
                    amt += m.amt;
                    dirs.remove(i);
                    continue;
                }
                if(++count >= damagedirmax) dirs.remove(i);
            }
            damagedir &m = dirs.add();
            m.to = d;
            m.from = v;
            m.origin = v->center();
            m.millis = totalmillis ? totalmillis : 1;
            m.amt = min(amt, 1.0f);
        }

        void remove(gameent *d)
        {
            loopvrev(dirs) if(dirs[i].to == d || dirs[i].from == d) dirs.remove(i);
        }

        void clear() { dirs.setsize(0); }

        damagedir *get(int n) // the nth newest on the focused player
        {
            flush();
            loopvrev(dirs)
            {
                if(dirs[i].to != focus) continue;
                if(!n--) return &dirs[i];
            }
            return NULL;
        }

        int count()
        {
            flush();
            int num = 0;
            loopv(dirs) if(dirs[i].to == focus) num++;
            return min(num, damagedirmax);
        }
    } damagedirs;

    ICOMMAND(0, getdamagedirs, "", (), intret(damagedirs.count()));

    // the nth newest Damage indicator on the focused player: turns anticlockwise from straight ahead, pitch in degrees, strength, fade and attacker
    void getdamagedir(int n)
    {
        damagedirstate::damagedir *m = damagedirs.get(n);
        if(!m) return;
        vec dir = vec(m->origin).sub(camera1->o);
        float yaw = 0, pitch = 0;
        vectoyawpitch(dir, yaw, pitch);
        float turn = (camera1->yaw - yaw) / 360.0f, offset = totalmillis - m->millis,
              fade = 1.0f - clamp((offset - huddamagehold) / float(max(huddamagetime - huddamagehold, 1)), 0.0f, 1.0f);
        turn -= floorf(turn);
        defformatstring(output, "%s %s %s %s %d", floatstr(turn), floatstr(pitch - camera1->pitch), floatstr(m->amt), floatstr(fade), m->from->clientnum);
        result(output);
    }
    ICOMMAND(0, getdamagedir, "i", (int *n), getdamagedir(*n));

    void hiteffect(int weap, int flags, int fromweap, int fromflags, int damage, gameent *d, gameent *v, vec &dir, vec &vel, float dist, bool local)
    {
        bool burnfunc = burn(d, weap, flags), bleedfunc = bleed(d, weap, flags), shockfunc = shock(d, weap, flags), corrodefunc = corrode(d, weap, flags), material = flags&HIT_MATERIAL;

        if(!local || burnfunc || bleedfunc || shockfunc || corrodefunc || material)
        {
            float scale = isweap(weap) && WF(WK(flags), weap, damage, WS(flags)) != 0 ? abs(damage)/float(WF(WK(flags), weap, damage, WS(flags))) : 1.f;

            if(hitdealt(flags) && damage > 0)
            {
                vec p = d->headpos(-d->height/4);
                int hp = max(d->gethealth(gamemode, mutators)/5, 1);

                if(!nogore && bloodscale > 0)
                    part_splash(PART_BLOOD, int(clamp(damage/hp, 1, 3)*bloodscale)*(bleedfunc || material ? 2 : 1), bloodfade, p, A(d->actortype, abilities)&(1<<A_A_LIVING) ? 0x209090 : 0xE0E0E0, (rnd((bloodsize+1)/2)+((bloodsize+1)/2))/10.f, 1, 0, 0, 100, 1+STAIN_BLOOD, int(d->radius), 10);
                else if(bloodscale <= 0 || bloodsparks)
                    part_splash(PART_PLASMA, int(clamp(damage/hp, 1, 3))*(bleedfunc || material ? 2: 1), bloodfade, p, A(d->actortype, abilities)&(1<<A_A_LIVING) ? 0x902020 : 0x101010, 1, 0.5f, 0, 0, 50, 1+STAIN_STAIN, int(d->radius));

                int damagetype = damagemerge::HURT;
                if(burnfunc) damagetype = damagemerge::BURN;
                else if(bleedfunc) damagetype = damagemerge::BLEED;
                else if(shockfunc) damagetype = damagemerge::SHOCK;
                else if(corrodefunc) damagetype = damagemerge::CORRODE;
                pushdamagemerge(d, v, damagetype, weap, flags, fromweap, fromflags, damage, damagemergedelay, damagemergetime, damagemergecombine);
                if(!material && damagetype == damagemerge::HURT && d != v) damagedirs.add(d, v, damage);

                if(!material && damagetype == damagemerge::HURT)
                {
                    if(d == v || (m_team(gamemode, mutators) && d->team == v->team))
                        v->lastteamhit = totalmillis ? totalmillis : 1;
                    else v->lasthit = totalmillis ? totalmillis : 1;
                }

                if(!issound(d->plchan[PLCHAN_VOICE])) emitsound(S_PAIN, getplayersoundpos(d), d, &d->plchan[PLCHAN_VOICE]);
                d->lastpain = lastmillis;

                if(isweap(weap) && !WK(flags)) emitsoundpos(WSND2(weap, WS(flags), S_W_IMPACT), vec(d->center()).add(vec(dir).mul(dist)), NULL, 0, clamp(scale, 0.2f, 1.f));

                if(isweap(weap) && !burnfunc && !bleedfunc && !material && !shockfunc && !corrodefunc && WF(WK(flags), weap, damage, WS(flags)) != 0)
                    projs::updateattract(d, v, weap, flags);
            }

            if(A(d->actortype, abilities)&(1<<A_A_PUSHABLE))
            {
                if(weap == -1 && shockfunc && d->shockstun)
                {
                    float amt = WRS(flags&HIT_WAVE || !hitdealt(flags) ? wavestunscale : (d->health <= 0 ? deadstunscale : hitstunscale), stun, gamemode, mutators);
                    if(m_dm_gladiator(gamemode, mutators))
                    {
                        float extra = flags&HIT_WAVE || !hitdealt(flags) ? gladiatorextrawavestunscale : (d->health <= 0 ? gladiatorextradeadstunscale : gladiatorextrahitstunscale);
                        amt *= d->gethealth(gamemode, mutators)/max(d->health, 1)*extra;
                    }

                    float s = d->shockstunscale*amt, g = d->shockstunfall*amt;
                    d->addstun(weap, lastmillis, d->shockstuntime, d->shockstun&W_N_STADD ? s : 0.f, d->shockstun&W_N_GRADD ? g : 0.f);

                    if(d->shockstun&W_N_STIMM && s > 0) d->vel.mul(1.f-clamp(s, 0.f, 1.f));
                    if(d->shockstun&W_N_GRIMM && g > 0) d->falling.mul(1.f-clamp(g, 0.f, 1.f));
                    if(d->shockstun&W_N_SLIDE) d->impulse[IM_SLIP] = lastmillis;
                }
                else if(isweap(weap) && !burnfunc && !bleedfunc && !material && !shockfunc && !corrodefunc && WF(WK(flags), weap, damage, WS(flags)) != 0)
                {
                    if(WF(WK(flags), weap, stun, WS(flags)) != 0)
                    {
                        int stun = WF(WK(flags), weap, stun, WS(flags));
                        float amt = scale*WRS(flags&HIT_WAVE || !hitdealt(flags) ? wavestunscale : (d->health <= 0 ? deadstunscale : hitstunscale), stun, gamemode, mutators);
                        if(m_dm_gladiator(gamemode, mutators))
                        {
                            float extra = flags&HIT_WAVE || !hitdealt(flags) ? gladiatorextrawavestunscale : (d->health <= 0 ? gladiatorextradeadstunscale : gladiatorextrahitstunscale);
                            amt *= d->gethealth(gamemode, mutators)/max(d->health, 1)*extra;
                        }

                        float s = WF(WK(flags), weap, stunscale, WS(flags))*amt, g = WF(WK(flags), weap, stunfall, WS(flags))*amt;
                        d->addstun(weap, lastmillis, int(scale*WF(WK(flags), weap, stuntime, WS(flags))), stun&W_N_STADD ? s : 0.f, stun&W_N_GRADD ? g : 0.f);

                        if(stun&W_N_STIMM && s > 0) d->vel.mul(1.f-clamp(s, 0.f, 1.f));
                        if(stun&W_N_GRIMM && g > 0) d->falling.mul(1.f-clamp(g, 0.f, 1.f));
                        if(stun&W_N_SLIDE) d->impulse[IM_SLIP] = lastmillis;
                    }

                    if(WF(WK(flags), weap, hitpush, WS(flags)) != 0 || WF(WK(flags), weap, hitvel, WS(flags)) != 0)
                    {
                        float amt = scale;
                        vec pushed(0, 0, 0);
                        bool doquake = hitdealt(flags) && damage > 0;
                        if(d == v)
                        {
                            float modify = WF(WK(flags), weap, damageself, WS(flags))*G(damageselfscale);
                            if(modify != 0) amt *= 1/modify;
                            else doquake = false;
                        }
                        else if(m_team(gamemode, mutators) && d->team == v->team)
                        {
                            float modify = WF(WK(flags), weap, damageteam, WS(flags))*G(damageteamscale);
                            if(modify != 0) amt *= 1/modify;
                            else doquake = false;
                        }

                        float hit = WF(WK(flags), weap, hitpush, WS(flags));
                        if(d == v) hit *= WF(WK(flags), weap, hitpushself, WS(flags));
                        else hit *= A(v->actortype, hitpush);

                        if(hit != 0)
                        {
                            float modify = WRS(flags&HIT_WAVE || !hitdealt(flags) ? wavepushscale : (d->health <= 0 ? deadpushscale : hitpushscale), push, gamemode, mutators);
                            if(m_dm_gladiator(gamemode, mutators))
                            {
                                float extra = flags&HIT_WAVE || !hitdealt(flags) ? gladiatorextrawavepushscale : (d->health <= 0 ? gladiatorextradeadpushscale : gladiatorextrahitpushscale);
                                modify *= d->gethealth(gamemode, mutators)/max(d->health, 1)*extra;
                            }
                            pushed.add(vec(dir).mul(hit*modify));
                            d->vel.add(vec(dir).mul(hit*modify));
                            if(doquake) d->quake = min(d->quake+max(int(hit), 1), quakelimit);
                        }

                        hit = WF(WK(flags), weap, hitvel, WS(flags))*amt;

                        if(hit != 0)
                        {
                            float modify = WRS(flags&HIT_WAVE || !hitdealt(flags) ? wavevelscale : (d->health <= 0 ? deadvelscale : hitvelscale), vel, gamemode, mutators);
                            if(m_dm_gladiator(gamemode, mutators))
                            {
                                float extra = flags&HIT_WAVE || !hitdealt(flags) ? gladiatorextrawavevelscale : (d->health <= 0 ? gladiatorextradeadvelscale : gladiatorextrahitvelscale);
                                modify *= d->gethealth(gamemode, mutators)/max(d->health, 1)*extra;
                            }
                            pushed.add(vec(vel).mul(hit*modify));
                            d->vel.add(vec(vel).mul(hit*modify));
                            if(doquake) d->quake = min(d->quake+max(int(hit), 1), quakelimit);
                        }

                        float pushspeed = pushed.magnitude();
                        if(pushspeed > 0) jolt(d, pushed.div(pushspeed), min(pushspeed / playerjoltpushmax, 1.0f) * playerjoltpush);
                    }
                }
            }

            ai::damaged(d, v, weap, flags, damage);
        }
    }

    void damaged(int weap, int flags, int fromweap, int fromflags, int damage, int health, gameent *d, gameent *v, int millis, vec &dir, vec &vel, float dist)
    {
        if(!gs_playing(gamestate) || !d->isalive()) return;
        if(hitdealt(flags))
        {
            if(!m_insta(gamemode, mutators) && damagecritical > 0 && damagecriticalsound&(cuefocus(d) ? 1 : 2))
            {
                int hp = d->gethealth(gamemode, mutators), crit = int(hp*damagecritical);
                if(d->health > crit && health <= crit) emitsound(S_CRITICAL, getplayersoundpos(d), d);
            }
            d->health = health;
            if(damage > 0)
            {
                d->lastregen = d->lastregenamt = 0;
                d->lastpain = lastmillis;
                v->totaldamage += damage;
                spectv::damaged(d, v, damage);
                jolt(d, dir, clamp(damage / float(playerjoltdamagemax), playerjoltdamagemin, 1.0f) * playerjoltdamage);
            }
        }
        hiteffect(weap, flags, fromweap, fromflags, damage, d, v, dir, vel, dist, v == player1 || v->ai);
    }

    const actorpart *partlist(int actortype)
    {
        switch(actortype)
        {
            case A_PLAYER: case A_BOT: return playerparts;
            case A_JANITOR: return janitorparts;
            default: return NULL;
        }
    }

    static bool getbodystate(projent &proj, modelstate &mdl);

    // someone coming apart as they die, or a body doing so later: how it looks, where the parts of it and what it wears are, and how they move
    static struct gibsource
    {
        struct gibpose
        {
            vec pos;
            matrix4x3 tag;

            void reset() { tag.a = vec(0, 0, 0); }
            bool found() const { return !tag.a.iszero(); }
        } parts[MAXACTORPARTS], worn[VANITYMAX];

        copiedlook look;
        gameent *owner; // NULL for a body, as whoever's it was may have moved on
        dynent *body;
        vec middle, shove;
        int headof; // whose death camera goes with the head

        void setpose(dynent *d, const char *mdlname, modelstate &mdl)
        {
            loopi(MAXACTORPARTS) parts[i].reset();
            loopi(VANITYMAX) worn[i].reset();
            if(!mdlname || !*mdlname) return;

            modelattach attached[MAXACTORPARTS + VANITYMAX + 1];
            int count = 0;
            const actorpart *list = partlist(look.actortype);
            if(list) loopi(actors[look.actortype].parts) attached[count++] = modelattach(list[i].tag, &parts[i].pos, &parts[i].tag);
            loopi(look.numworn)
            {
                gibpose &p = worn[vanities[look.worn[i].vanity].type];
                attached[count++] = modelattach(look.worn[i].tag, &p.pos, &p.tag);
            }
            if(!count) return;
            mdl.attached = attached;
            rendermodel(mdlname, mdl, d);
        }

        // where everything on someone is, which has to be before they're dead as that changes how their model is posed
        void setpose(gameent *d)
        {
            copylook(d, look, true);
            modelstate mdl;
            const char *mdlname = getplayerstate(d, mdl, 1, d->curscale, MDL_NORENDER|MDL_NOBATCH);
            if(d == focus) mdl.flags |= MDL_NOLOD; // as it's drawn
            setpose(d, mdlname, mdl);
        }

        void setowner(gameent *d)
        {
            copylook(d, look, true);
            body = owner = d;
            headof = d->clientnum;
            middle = d->center();
            shove = vec(0, 0, 0);
        }

        void setbody(dynent *d, const vec &vel)
        {
            body = d;
            owner = NULL;
            middle = d->ragdoll ? d->center() : d->feetpos(d->radius);
            shove = vel;
            modelstate mdl;
            const char *mdlname = NULL;
            if(projent::is(d))
            {
                projent &proj = *(projent *)d;
                look = *proj.look;
                headof = -1;
                if(getbodystate(proj, mdl)) mdlname = look.mdl;
                mdl.flags |= MDL_NORENDER|MDL_NOBATCH;
            }
            else
            {
                gameent *g = (gameent *)d;
                copylook(g, look);
                headof = g->clientnum;
                mdlname = getplayerstate(g, mdl, 1, g->curscale, MDL_NORENDER|MDL_NOBATCH);
            }
            setpose(d, mdlname, mdl);
        }

        bool shownear() const
        {
            return vanitymodels && (body == focus || middle.squaredist(camera1->o) <= vanitymaxdist*vanitymaxdist);
        }

        // where a part is when the model can't say
        vec partpos(int n) const
        {
            const actorpart *list = partlist(look.actortype);
            if(!owner || !list || n < 0 || n >= actors[look.actortype].parts) return middle;

            vec left, ahead;
            vecfromyawpitch(owner->yaw, 0, 0, owner->handside(), left);
            vecfromyawpitch(owner->yaw, 0, 1, 0, ahead);
            return owner->feetpos(list[n].z*owner->height).add(left.mul(list[n].x*owner->height)).add(ahead.mul(list[n].y*owner->height));
        }

        vec wornpos(const vanity &v) const
        {
            const vec *tag = owner ? owner->placetag(v.place) : NULL;
            return tag ? *tag : middle;
        }

        projent *throwpart(const vec &pos, float up, int type, int weap, int flags, int wait, int speed, int id = 0, int head = -1) const
        {
            vec from = pos;
            if(!owner)
            {   // what came off someone is kept on their side of a wall already
                vec dir = vec(pos).sub(middle);
                float dist = dir.magnitude();
                if(dist > 1e-3f)
                {
                    dir.div(dist);
                    float blocked = raycube(middle, dir, dist, RAY_CLIPMAT|RAY_ALPHAPOLY);
                    if(blocked < dist) from = vec(dir).mul(max(blocked - 1, 0.f)).add(middle);
                }
            }
            return projs::create(from, vec(from).addz(up), true, owner, type, weap, flags, rnd(gibfade) + gibfade, 0, wait, speed, -1, id, head, 0, 1, false, NULL, &look);
        }

        // keeps it going the way that part of the body was
        void carry(projent *p, const vec &pos) const
        {
            if(!owner) p->vel.add(body->ragdoll ? ragdollspeed(body, pos) : shove);
        }
    } gibs;

    // what comes off what gibs was last set to. what: 1 vanities, 2 body pieces, gibs and debris; force drops every matching vanity, past the chance, distance and limit
    static void spawngibs(int weap, int flags, int damage, int health, bool obliterated, bool headless, int what = 3, bool force = false)
    {
        if(!giblimit && !force) return;

        const copiedlook &look = gibs.look;
        int gibcount = 0, missed = 0;
        if(what&1 && (gibchancevanity || force) && (headless || obliterated))
        {
            bool check = force ? vanitymodels != 0 : gibs.shownear();
            loopi(look.numworn)
            {
                const copiedlook::part &p = look.worn[i];
                const vanity &v = vanities[p.vanity];
                if(!(v.cond&(obliterated ? 4 : 2))) continue;
                if(v.type && (!check || (!force && rnd(101) > gibchancevanity)))
                {
                    missed++;
                    continue;
                }

                const gibsource::gibpose &worn = gibs.worn[v.type];
                vec pos = gibs.wornpos(v);
                float yaw = 0, pitch = 0, roll = 0;
                bool posed = worn.found() && loosepose(p.loose, p.mdl, worn.tag, look.size, look.mirrored, p.noflip, pos, yaw, pitch, roll);

                projent *proj = gibs.throwpart(pos, rnd(obliterated ? 64 : 8), PROJ_VANITY, weap, flags, 0, rnd(50) + 10, p.vanity);
                if(posed) projs::pose(*proj, pos, gibs.middle, yaw, pitch, roll);
                gibs.carry(proj, pos);
                if(!v.type) proj->headof = gibs.headof;

                if(!force && ++gibcount >= giblimit) return;
            }
        }

        if(what&2 && giblimit && gibchancepieces)
        {
            int numparts = actors[look.actortype].parts;
            if(obliterated) loopi(numparts)
            {
                if(rnd(101) > gibchancepieces)
                {
                    missed++;
                    continue;
                }

                const gibsource::gibpose &part = gibs.parts[i];
                vec pos = gibs.partpos(i);
                float yaw = 0, pitch = 0, roll = 0;
                bool posed = part.found() && loosepose(NULL, NULL, part.tag, look.size, look.mirrored, false, pos, yaw, pitch, roll);

                projent *proj = gibs.throwpart(pos, rnd(64), PROJ_PIECE, weap, flags, 0, rnd(50) + 10, i);
                if(posed) projs::pose(*proj, pos, gibs.middle, yaw, pitch, roll);
                gibs.carry(proj, pos);

                if(++gibcount >= giblimit) return;
            }
            else missed += numparts;

            int divisor = int(ceilf(health*(obliterated ? gibobliterated : (headless ? gibheadless : gibdamage)))),
                count = max(int(ceilf(damage / float(divisor))), 1), amt = clamp(rnd(count) + count + missed, 1, gibpieces),
                type = A(look.actortype, abilities)&(1<<A_A_LIVING) ? PROJ_GIB : PROJ_DEBRIS;
            loopi(amt)
            {
                if(rnd(101) > gibchancepieces) continue;

                gameent *o = gibs.owner;
                vec pos = o && worm::is(o) && !o->joints.empty() ? o->joints[rnd(o->joints.length())] : gibs.middle;
                projent *proj = gibs.throwpart(pos, rnd(obliterated ? 64 : 8), type, weap, flags, rnd(100) + 1, rnd(obliterated || headless ? 50 : 25) + 10);
                gibs.carry(proj, pos);

                if(++gibcount >= giblimit) return;
            }
        }
    }

    // a body that has taken too much comes apart as its owner would have
    void breakbody(dynent *d, const vec &vel, int weap, int flags)
    {
        gibs.setbody(d, vel);
        spawngibs(weap, flags, corpsehealth, corpsehealth, true, false);
        emitsoundpos(S_SPLOSH, gibs.middle);
        gameent *e = gameent::is(d) ? (gameent *)d : projs::bodyowner(*(projent *)d);
        if(e) e->brokenup = true;
    }

    // what someone was carrying
    static void spawncollects(int weap, int flags, gameent *d)
    {
        if(!gibchancecollects) return;

        int count = 0, limit = max(giblimit, 5);

        while(!d->collects.empty())
        {
            int n = rnd(d->collects.length());
            if(rnd(101) > gibchancecollects)
            {
                d->collects.remove(n);
                continue; // let's just say it gets destroyed
            }

            projent *p = projs::create(d->o, vec(d->o).add(vec(rnd(21)-10, rnd(21)-10, rnd(61)-10)), true, d, d->collects[n].type, weap, flags, (rnd(gibfade) + gibfade) / 4, 0, rnd(500) + 1, rnd(d->obliterated ? 50 : 25) + 10);
            if(p)
            {
                p->mdlname = d->collects[n].name;
                p->lifesize = clamp((d->collects[n].size * 0.25f) + ((rnd(31) - 10) / 100.f), 0.05f, 0.25f);
            }

            d->collects.remove(n);
            if(++count >= limit) return;
        }
    }

    // throws a death's gibs from a player locally without killing them, to test how vanities come off
    void gibtest(int style, int what, int cn)
    {
        if(style < 1 || style > 3)
        {
            conoutf(colourred, "Error: gibtest style must be 1 (decapitation), 2 (obliteration) or 3 (both)");
            return;
        }
        gameent *d = cn == INT_MIN ? focus : getclient(cn);
        if(!d || d->isspectator())
        {
            conoutf(colourred, "Error: gibtest needs a player who isn't spectating");
            return;
        }

        gibs.setpose(d);

        bool obliterated = d->obliterated, headless = d->headless;
        static vector<gameent::collectlist> collects;
        collects.setsize(0);
        collects.put(d->collects.getbuf(), d->collects.length());

        d->obliterated = (style&2) != 0;
        d->headless = (style&1) != 0;
        // HIT_JANITOR keeps the pieces from being junk a janitor collects toward a prize
        if(what == INT_MIN) what = 1;
        int health = max(d->gethealth(gamemode, mutators), 1);
        gibs.setowner(d);
        spawngibs(-1, HIT_JANITOR, health, health, d->obliterated, d->headless, what, true);
        if(what&4) spawncollects(-1, HIT_JANITOR, d);

        d->obliterated = obliterated;
        d->headless = headless;
        d->collects.setsize(0);
        d->collects.put(collects.getbuf(), collects.length());
    }
    ICOMMAND(0, gibtest, "ibb", (int *style, int *what, int *cn), gibtest(*style, *what, *cn));

    void killed(int weap, int flags, int fromweap, int fromflags, int damage, gameent *d, gameent *v, vector<gameent *> &assist, int style, int material)
    {
        d->lastregen = d->lastregenamt = 0;
        d->lastpain = lastmillis;
        if(giblimit && (style&(FRAG_OBLITERATE|FRAG_HEADSHOT) || flags&HIT_PRIZE)) gibs.setpose(d);
        d->state = CS_DEAD;
        d->obliterated = (style&FRAG_OBLITERATE) != 0 || (flags&HIT_PRIZE) != 0;
        d->headless = (style&FRAG_HEADSHOT) != 0;
        d->corpse = !(flags&HIT_JANITOR) && !worm::is(d); // one that empties itself leaves nothing, and a worm blows up
        spectv::killed(d, v);

        bool burnfunc = burn(d, weap, flags), bleedfunc = bleed(d, weap, flags), shockfunc = shock(d, weap, flags), corrodefunc = corrode(d, weap, flags);
        int curmat = material&MATF_VOLUME;

        if(d != player1) d->resetinterp();
        formatstring(d->obit, "%s ", colourname(v));

        if(d != v && v->lastattacker == d->clientnum) v->lastattacker = -1;
        d->lastattacker = v->clientnum;
        

        const char *obitctx = "";
        if(d == v)
        {
            if(flags&HIT_SPAWN) obitctx = obitspawn;
            else if(flags&HIT_TOUCH) obitctx = *obittouch ? obittouch : obitsplat;
            else if(flags&HIT_CRUSH) obitctx = *obitcrush ? obitcrush : obitsquish;
            else if(flags&HIT_SPEC) obitctx = obitspectator;
            else if(flags&HIT_MATERIAL && curmat&MAT_WATER && getwaterenabled(curmat)) obitctx = getobitwater(material, obitdrowned);
            else if(flags&HIT_MATERIAL && curmat&MAT_LAVA && getlavaenabled(curmat)) obitctx = getobitlava(material, obitmelted);
            else if(flags&HIT_MATERIAL && curmat&MAT_VOLFOG && getvolfogenabled(curmat)) obitctx = getobitvolfog(material, obitchoked);
            else if(flags&HIT_MATERIAL && material&MAT_HURT) obitctx = *obithurt ? obithurt : obithurtmat;
            else if(flags&HIT_MATERIAL) obitctx = *obitdeath ? obitdeath : obitdeathmat;
            else if(flags&HIT_CHECKPOINT) obitctx = *obitcheckpoint ? obitcheckpoint : obitwrongcp;
            else if(flags && isweap(weap) && !burnfunc && !bleedfunc && !shockfunc && !corrodefunc) obitctx = WF(WK(flags), weap, obitsuicide, WS(flags));
            else if(flags&HIT_BURN || burnfunc) obitctx = obitburnself;
            else if(flags&HIT_BLEED || bleedfunc) obitctx = obitbleedself;
            else if(flags&HIT_SHOCK || shockfunc) obitctx = obitshockself;
            else if(flags&HIT_CORRODE || corrodefunc) obitctx = obitcorrodeself;
            else if(d->obliterated) obitctx = obitobliterated;
            else if(d->headless) obitctx = obitheadless;
            else if(flags&HIT_LOST) obitctx = *obitfall ? obitfall : obitlost;
            else if(flags&HIT_JANITOR) obitctx = obitjanitor;
            else obitctx = obitsuicide;

            concatstring(d->obit, obitctx);
        }
        else
        {
            if(damageinteger) concformatstring(d->obit, "(\fs\fc%d\fS) ", int(ceilf(v->health/damagedivisor)));
            else concformatstring(d->obit, "(\fs\fc%.1f\fS) ", v->health/damagedivisor);

            if(!assist.empty())
            {
                loopv(assist) if(assist[i])
                {
                    concformatstring(d->obit, "+ %s ", colourname(assist[i]));

                    if(damageinteger) concformatstring(d->obit, "(\fs\fc%d\fS) ", int(ceilf(assist[i]->health/damagedivisor)));
                    else concformatstring(d->obit, "(\fs\fc%.1f\fS) ", assist[i]->health/damagedivisor);
                }
            }

            if(burnfunc) obitctx = obitburn;
            else if(bleedfunc) obitctx = obitbleed;
            else if(shockfunc) obitctx = obitshock;
            else if(corrodefunc) obitctx = obitcorrode;
            else if(weap == W_MELEE && worm::is(v)) obitctx = obitworm;
            else if(weap == W_MELEE && A(v->actortype, abilities)&(1<<A_A_DROPKICK)) obitctx = obitdropkick;
            else if(isweap(weap))
            {
                if(d->obliterated) obitctx = WF(WK(flags), weap, obitobliterated, WS(flags));
                else if(d->headless) obitctx = WF(WK(flags), weap, obitheadless, WS(flags));
                else obitctx = WF(WK(flags), weap, obituary, WS(flags));
            }
            else obitctx = obitkilled;

            concatstring(d->obit, obitctx);
            if(m_team(gamemode, mutators) && d->team == v->team) concatstring(d->obit, " \fs\fzawteam-mate\fS");
            concformatstring(d->obit, " %s", colourname(d));

            if(style&FRAG_REVENGE)
            {
                concatstring(d->obit, " \fs\fzoyrevenge\fS");
                v->dominator.removeobj(d);
            }

            if(style&FRAG_DOMINATE)
            {
                concatstring(d->obit, " \fs\fzoydominating\fS");
                if(d->dominator.find(v) < 0) d->dominator.add(v);
            }

            if(style&FRAG_BREAKER)
            {
                concatstring(d->obit, " \fs\fzpwspree-breaking\fS");
            }

            if(style&FRAG_MKILL1)
            {
                if(style&FRAG_BREAKER) concatstring(d->obit, " and");
                concatstring(d->obit, " \fs\fzcwdouble-killing\fS");
            }

            if(style&FRAG_MKILL2)
            {
                if(style&FRAG_BREAKER) concatstring(d->obit, " and");
                concatstring(d->obit, " \fs\fzcwtriple-killing\fS");
            }

            if(style&FRAG_MKILL3)
            {
                if(style&FRAG_BREAKER) concatstring(d->obit, " and");
                concatstring(d->obit, " \fs\fzcwmulti-killing\fS");
            }

            if(style&FRAG_FIRSTBLOOD)
            {
                concatstring(d->obit, " for \fs\fzrwfirst blood\fS");
            }

            if(style&FRAG_SPREE1)
            {
                concatstring(d->obit, " in total \fs\fzywcarnage\fS");
            }

            if(style&FRAG_SPREE2)
            {
                concatstring(d->obit, " on a \fs\fzywslaughter\fS");
            }

            if(style&FRAG_SPREE3)
            {
                concatstring(d->obit, " on a \fs\fzywmassacre\fS");
            }

            if(style&FRAG_SPREE4)
            {
                concatstring(d->obit, " in a \fs\fzyibloodbath\fS");
            }
        }

        if(d != v)
        {
            concformatstring(d->obit, " \fs\fo@\fy%.2f\fom\fS", v->o.dist(d->o)/8.f);
            if(v->isalive() && d->actortype < A_ENEMY)
            {
                copystring(v->obit, d->obit);
                v->lastkill = totalmillis ? totalmillis : 1;
            }
        }

        if(issound(d->plchan[PLCHAN_ALERT])) soundsources[d->plchan[PLCHAN_ALERT]].clear();
        if(flags&HIT_PRIZE) prizeeffect(d);
        if(flags&HIT_JANITOR && d->isfull)
        { // at the end of a match they all go this way, full or not
            static fx::FxHandle emptyfx = fx::getfxhandle("FX_JANITOR_EMPTY");
            fx::createfx(emptyfx).setfrom(d->center());
        }

        if(gs_playing(gamestate))
        {
            gamelog *log = new gamelog(GAMELOG_DEATH);
            log->addlist("args", "type", d == v ? "suicide" : "frag");
            log->addlist("args", "flags", GAMELOG_F_CLIENT2);
            log->addlist("args", "actweap", weap);
            log->addlist("args", "actflags", flags);
            log->addlist("args", "fromweap", fromweap);
            log->addlist("args", "fromflags", fromflags);
            if(d->hasprize > 0) log->addlist("args", "prize", d->hasprize);
            log->addlist("args", "damage", damage);
            log->addlist("args", "style", style);
            log->addlist("args", "material", material);
            log->addlist("args", "burnfunc", burnfunc);
            log->addlist("args", "bleedfunc", bleedfunc);
            log->addlist("args", "shockfunc", shockfunc);
            log->addlist("args", "corrodefunc", corrodefunc);
            log->addlist("args", "distance", v->o.dist(d->o)/8.f);
            log->addlist("args", "context", obitctx);
            log->addlist("args", "console", d->obit);
            log->addclient("client", d);
            log->addclient("client", v);
            loopv(assist) if(assist[i] && assist[i] != d && assist[i] != v) log->addclient("client", assist[i]);
            if(!log->push()) DELETEP(log);
        }

        if(m_bomber(gamemode)) bomber::killed(d, v);
        ai::killed(d, v);
        if(worm::is(d)) worm::killed(d);

        gibs.setowner(d);
        spawngibs(weap, flags, damage, max(d->gethealth(gamemode, mutators), 1), d->obliterated, d->headless);
        spawncollects(weap, flags, d);
        emitsound(d->actortype >= A_ENEMY || d->obliterated ? S_SPLOSH : S_DEATH, getplayersoundpos(d), d, &d->plchan[PLCHAN_VOICE]);
    }

    void timeupdate(int state, int remain, int elapsed, int wait)
    {
        int oldstate = gamestate;
        gamestate = state;
        timeremaining = remain;
        timeelapsed = elapsed;
        timelast = gs_playing(gamestate) ? lastmillis : totalmillis;
        timewait = wait;

        if(gs_playing(gamestate) != gs_playing(oldstate)) entities::updaterails();

        if(gs_intermission(gamestate) && gs_playing(oldstate))
        {
            player1->completehalt();
            loopv(players) if(players[i]) players[i]->completehalt();
            if(gamestate == G_S_INTERMISSION) hud::showscores(true, true);
        }

        if(gamestate == G_S_VOTING && oldstate != G_S_VOTING)
        {
            hud::showscores(false);
            triggereventcallbacks(CMD_EVENT_GAME_VOTE);
        }
    }

    gameent *newclient(int cn)
    {
        if(cn < 0 || cn >= MAXPLAYERS)
        {
            defformatstring(cnmsg, "clientnum [%d]", cn);
            neterr(cnmsg);
            return NULL;
        }

        if(cn == player1->clientnum) return player1;

        while(cn >= players.length()) players.add(NULL);

        if(!players[cn])
        {
            gameent *d = new gameent();
            d->clientnum = cn;
            players[cn] = d;
        }

        return players[cn];
    }

    gameent *getclient(int cn)
    {
        if(cn == player1->clientnum) return player1;
        if(players.inrange(cn)) return players[cn];
        return NULL;
    }

    void clientdisconnected(int cn, int reason)
    {
        if(!players.inrange(cn)) return;
        gameent *d = players[cn];
        if(!d) return;
        if(d->name[0] && client::showpresence >= (client::waiting(false) ? 2 : 1))
        {
            stringz(formattedreason);
            stringz(ipaddr);
            if(reason > DISC_NONE && reason < DISC_NUM) formatstring(formattedreason, " (%s)", disc_reasons[reason]); // a plain quit has none, as on the Event feed
            if(client::showpresencehostinfo && client::haspriv(player1, G(iphostlock))) formatstring(ipaddr, " (%s)", d->hostip);
            if(d->actortype == A_PLAYER)
            {
                int amt = client::otherclients(); // not including self to disclude this player
                stringz(standing); // as their join had it
                if((d->privilege&PRIV_TYPE) > PRIV_NONE)
                {
                    if(d->handle[0]) formatstring(standing, " (\fs\fy%s\fS: \fs\fc%s\fS)", server::privname(d->privilege), d->handle);
                    else formatstring(standing, " (\fs\fy%s\fS)", server::privname(d->privilege));
                }
                client::echomsg(colourorange, "%s%s left the game%s%s (%d %s)", colourname(d), ipaddr, standing, formattedreason, amt, amt != 1 ? "players" : "player");
            }
            else if(d->actortype == A_BOT && ai::showaiinfo)
                client::echomsg(colourorange, "%s was removed from the game%s", colourname(d), formattedreason);
        }
        gameent *e = NULL;
        int numdyns = numdynents();
        loopi(numdyns) if((e = (gameent *)iterdynents(i)))
        {
            e->dominator.removeobj(d);
            if(e->lastattacker == cn) e->lastattacker = -1;
            if(e->lasthacker == cn) e->lasthacker = -1;
            if(e->ai) loopvj(e->ai->state) if(e->ai->state[j].owner == cn) e->ai->state[j].owner = -1;
        }
        projs::leavebody(d);
        ai::leftplay(d);
        specreset(d, true);
        waiting.removeobj(d);
        gamelog::removeclient(d);
        client::clearvotes(d);
        hud::removeplayer(d);
        projs::removeplayer(d);
        removedamagemerges(d);
        damagedirs.remove(d);
        if(m_capture(gamemode)) capture::removeplayer(d);
        else if(m_defend(gamemode)) defend::removeplayer(d);
        else if(m_bomber(gamemode)) bomber::removeplayer(d);
        DELETEP(players[cn]);
        players[cn] = NULL;
        cleardynentcache();
        fx::clear();
        clearwindemitters();
    }

    // which actors and weapons this match can have, weapons by spawning with them, choosing them or picking them up
    static void matchuses(bool *acts, bool *weaps)
    {
        loopi(A_MAX) acts[i] = i < A_ENEMY || (i == A_JANITOR && G(janitorlimit) > 0 && G(janitorbalance) > 0);
        loopi(W_MAX) weaps[i] = false;
        loopv(entities::ents)
        {
            gameentity &e = *(gameentity *)entities::ents[i];
            if((e.type != WEAPON && e.type != ACTOR) || !entities::isallowed(e)) continue;
            if(e.type == ACTOR)
            {
                if(e.attrs[0] >= 0 && e.attrs[0] < A_TOTAL) acts[e.attrs[0] + A_ENEMY] = true;
                if(e.attrs[6] > 0 && isweap(e.attrs[6] - 1)) weaps[e.attrs[6] - 1] = true; // one of its own, offset as 0 is the usual
                continue;
            }
            int attr = m_attr(e.type, e.attrs[0]);
            if(isweap(attr)) weaps[attr] = true;
        }
        loopi(A_MAX) if(acts[i])
        {
            int sweap = m_weapon(i, gamemode, mutators), deploy = A(i, weapondeploy);
            if(isweap(sweap)) weaps[sweap] = true;
            if(isweap(deploy)) weaps[deploy] = true;
        }
        int extra = m_insta(gamemode, mutators) ? 2 : 1;
        if(!W(W_MELEE, disabled)) weaps[W_MELEE] = true;
        if(!W(W_CLAW, disabled) && (m_kaboom(gamemode, mutators) || m_insta(gamemode, mutators) || m_edit(gamemode))) weaps[W_CLAW] = true;
        if(!W(W_GRENADE, disabled) && A(A_PLAYER, spawngrenades) >= extra) weaps[W_GRENADE] = true;
        if(!W(W_MINE, disabled) && (m_kaboom(gamemode, mutators) || A(A_PLAYER, spawnmines) >= extra)) weaps[W_MINE] = true;
        if(m_loadout(gamemode, mutators)) for(int i = W_OFFSET; i < W_ITEM; i++)
            if(!W(i, disabled) && m_check(W(i, modes), W(i, muts), gamemode, mutators)) weaps[i] = true;
    }

    // asks for the shapes of what this match can have, which nothing waits for; it does nothing for those already there
    void askmatch()
    {
        bool acts[A_MAX], weaps[W_MAX];
        matchuses(acts, weaps);
        loopi(A_MAX) if(acts[i])
        {
            if(actors[i].isplayer) loopj(PLAYERTYPES) loopk(3) loadmodel(playertypes[j][k], -1, true);
            else if(rigidactor(i)) preloadrigid(actors[i].mdl);
            else loadmodel(actors[i].mdl, -1, true);
            if(i == A_WORM) worm::preload();
        }
        weapons::askmodels(weaps);
        bool edit = m_edit(gamemode);
        if(edit || m_capture(gamemode) || m_defend(gamemode)) loadmodel("props/point", -1, true);
        if(edit || m_capture(gamemode)) loadmodel("props/flag", -1, true);
        if(edit || m_bomber(gamemode)) loadmodel("props/ball", -1, true);
    }

    void resetmap(bool empty) // called just before a map load
    {
        loopi(SURFACE_ALL) UI::hideui(NULL, i);
    }

    void savemap(bool force, const char *mname)
    {
        ai::savemap(force, mname);
    }

    VAR(IDF_PERSIST, showloadoutmenu, 0, 0, 1); // show the loadout menu at the start of a map

    void startmap(bool empty) // called just after a map load
    {
        if(!*player1->mixer && !mixers.empty())
        {
            int r = rnd(mixers.length());
            if(mixers.inrange(r)) setsvar("playermixer", mixers[r].id, true);
        }
        else if(*player1->mixer)
        {   // one that was removed goes back to the default
            int n = mixerresolve(player1->mixer);
            if(n < 0) setsvar("playermixer", "default", true);
            else if(strcmp(mixers[n].id, player1->mixer)) setsvar("playermixer", mixers[n].id, true);
        }

        checklights(true);
        ai::startmap(empty);
        if(!empty)
        {
            gamestate = G_S_WAITING;
            mapstart = maptime = timesync = timelast = timewait = 0;
        }
        specreset();
        removedamagemergeall();
        damagedirs.clear();
        projs::reset();
        physics::reset();
        resetworld();
        resetcursor();
        if(!empty) askmatch();
        gameent *d;
        int numdyns = numdynents();
        loopi(numdyns) if((d = (gameent *)iterdynents(i)) && gameent::is(d))
        {
            cleanragdoll(d);
            d->mapchange(lastmillis, gamemode, mutators);
        }
        entities::spawnplayer(player1); // prevent the player from being in the middle of nowhere
        if(showloadoutmenu && m_loadout(gamemode, mutators)) triggereventcallbacks(CMD_EVENT_GAME_LOADOUT);
        resetcamera();
        resetsway();

        if(!empty) triggereventcallbacks(CMD_EVENT_MAPLOAD);
    }

    gameent *intersectclosest(vec &from, vec &to, gameent *at)
    {
        gameent *best = NULL, *o;
        float bestdist = 1e16f;
        int numdyns = numdynents();
        loopi(numdyns) if((o = (gameent *)iterdynents(i)))
        {
            if(!o || o == at || !o->isalive() || !physics::issolid(o, at)) continue;
            float dist;
            if(intersect(o, from, to, dist, guardradius) && dist < bestdist)
            {
                best = o;
                bestdist = dist;
            }
        }
        return best;
    }

    int numdynents(int level)
    {
        int i = 1+players.length();
        if(level)
        {
            i += level > 1 ? projs::projs.length() : projs::collideprojs.length();
            i += entities::inanimates.length();
        }
        return i;
    }

    // another player editing the map, for the editor's minimap
    bool editormark(int i, vec &o, float &yaw, int &colour)
    {
        gameent *d = (gameent *)iterdynents(i);
        if(!d || d == player1 || d->actortype != A_PLAYER || d->state != CS_EDITING) return false;
        o = d->o;
        yaw = d->yaw;
        colour = getcolour(d, CTONE_BODY);
        return true;
    }

    dynent *iterdynents(int i, int level)
    {
        if(!i) return player1;
        i--;
        if(i < players.length()) return players[i];
        i -= players.length();
        if(level)
        {
            if(level > 1)
            {
                if(i < projs::projs.length()) return projs::projs[i];
                i -= projs::projs.length();
            }
            else
            {
                if(i < projs::collideprojs.length()) return projs::collideprojs[i];
                i -= projs::collideprojs.length();
            }
            if(i < entities::inanimates.length()) return entities::inanimates[i];
        }
        return NULL;
    }

    // what a dynent counts as when it touches a texture with a touch texture, or 0 for nothing, and which way the surface it
    // rests on lies, below it unless it is stuck to a wall
    int touchtexkind(dynent *d, vec &rest)
    {
        rest = vec(0, 0, -1);
        if(gameent::is(d)) return d->state == CS_ALIVE ? TOUCHTEX_ALIVE : (d->state == CS_DEAD ? TOUCHTEX_DEAD : 0);
        if(!projent::is(d)) return 0;
        projent &proj = *(projent *)d;
        if(proj.stuck && !proj.stick && !proj.sticknrm.iszero()) rest = vec(proj.sticknrm).neg();
        switch(proj.projtype)
        {
            case PROJ_SHOT: case PROJ_DEBRIS: case PROJ_EJECT: return TOUCHTEX_SHOT;
            case PROJ_ENTITY: case PROJ_AFFINITY: return TOUCHTEX_ITEM;
            case PROJ_GIB: case PROJ_VANITY: case PROJ_PIECE: return TOUCHTEX_DEAD;
        }
        return 0;
    }

    dynent *focusedent(bool force)
    {
        if(force) return player1;
        return focus;
    }

    vec listenervel()
    {
        return tvmode() ? spectv::camvel() : focus->vel; // a SpecTV shot moves apart from the Subject
    }

    bool duplicatename(const char *name, int clientnum)
    {
        if(!client::demoplayback && clientnum != player1->clientnum && !strcmp(name, player1->name)) return true;
        loopv(players) if(players[i] && clientnum != players[i]->clientnum && !strcmp(name, players[i]->name)) return true;
        return false;
    }

    bool duplicatename(gameent *d, const char *name = NULL)
    {
        if(!name) name = d->name;
        return duplicatename(name, d->clientnum);
    }

    int levelcolour(int colour, float level)
    {
        if(level != 1)
            return (clamp(int((colour>>16) * level), 0, 255)<<16) | (clamp(int(((colour>>8) & 0xFF) * level), 0, 255)<<8) | (clamp(int((colour & 0xFF) * level), 0, 255));
        return colour;
    }

    int findcolour(int team, int colour, int weapselect, bool tone, float level, float mix)
    {
        if(tone)
        {
            if(mix > 0)
            {
                int r1 = (colour>>16), g1 = ((colour>>8) & 0xFF), b1 = (colour & 0xFF),
                    c = TEAM(team, colour), r2 = (c>>16), g2 = ((c>>8) & 0xFF), b2 = (c & 0xFF),
                    r3 = clamp(int((r1 * (1 - mix)) + (r2 * mix)), 0, 255),
                    g3 = clamp(int((g1 * (1 - mix)) + (g2 * mix)), 0, 255),
                    b3 = clamp(int((b1 * (1 - mix)) + (b2 * mix)), 0, 255);

                colour = (r3<<16) | (g3<<8) | b3;
            }

            return levelcolour(colour, level);
        }

        return levelcolour(TEAM(team, colour), level);
    }

    int findcolour(gameent *d, int comb, bool tone, float level, float mix)
    {
        int col = 0;
        if(d->lasthacker >= 0) col = pulsehexcol(PULSE_ALERT);
        else
        {
            col = d->colours[comb ? 1 : 0];
            if(comb == 2) col = ((col>>1)&0x7F7F7F) + ((d->colours[0]>>1)&0x7F7F7F); // half body, half accent
            col = findcolour(d->team, col, d->weapselect, tone, level, mix);
        }

        if((d != focus ? prizeeffects : prizeeffectsself)&4 && d != previewent && (tone || d->actortype == A_JANITOR))
        {
            float pulse = prizepulse(d);
            if(pulse > 0) col = vec::fromcolor(col).lerp(pulsecolour(tone ? PULSE_READY : PULSE_PRIZE, prizepulsecycle), pulse).tohexcolor();
        }

        return col;
    }

    int getcolour(gameent *d, int type, float level, float mix)
    {
        switch(type)
        {
            case CTONE_TEAM: return findcolour(d, 0, false, level, 0); break;
            case CTONE_BODY: return findcolour(d, 0, true, level, 0); break;
            case CTONE_ACCENT: return findcolour(d, 1, true, level, 0); break;
            case CTONE_COMBINED: return findcolour(d, 2, true, level, 0); break;
            case CTONE_BODY_TEAM: return findcolour(d, 0, d->team == T_NEUTRAL, level, 0); break;
            case CTONE_BODY_ALONE: return findcolour(d, 0, d->team != T_NEUTRAL, level, 0); break;
            case CTONE_BODY_MIX: return findcolour(d, 0, true, level, mix); break;
            case CTONE_BODY_TEAM_MIX: return findcolour(d, 0, true, level, d->team != T_NEUTRAL ? mix : 0.f); break;
            case CTONE_BODY_ALONE_MIX: return findcolour(d, 0, true, level, d->team == T_NEUTRAL ? mix : 0.f); break;
            case CTONE_ACCENT_TEAM: return findcolour(d, 1, d->team == T_NEUTRAL, level, 0); break;
            case CTONE_ACCENT_ALONE: return findcolour(d, 1, d->team != T_NEUTRAL, level, 0); break;
            case CTONE_ACCENT_MIX: return findcolour(d, 1, true, level, mix); break;
            case CTONE_ACCENT_TEAM_MIX: return findcolour(d, 1, true, level, d->team != T_NEUTRAL ? mix : 0.f); break;
            case CTONE_ACCENT_ALONE_MIX: return findcolour(d, 1, true, level, d->team == T_NEUTRAL ? mix : 0.f); break;
            case CTONE_COMBINED_TEAM: return findcolour(d, 2, d->team == T_NEUTRAL, level, 0); break;
            case CTONE_COMBINED_ALONE: return findcolour(d, 2, d->team != T_NEUTRAL, level, 0); break;
            case CTONE_COMBINED_MIX: return findcolour(d, 2, true, level, mix); break;
            case CTONE_COMBINED_TEAM_MIX: return findcolour(d, 2, true, level, d->team != T_NEUTRAL ? mix : 0.f); break;
            case CTONE_COMBINED_ALONE_MIX: return findcolour(d, 2, true, level, d->team == T_NEUTRAL ? mix : 0.f); break;
            case -1: return findcolour(d, 0, true, level, 0); break;
            case -2: default: return levelcolour(d->colours[0], level); break;
        }

        return 0;
    }

    const char *colourname(const char *name, int clientnum, int team, int actortype, int col, int privilege, int weapselect, bool icon, bool dupname, int colour)
    {
        static string colored;
        colored[0] = 0;
        if(!name || !*name) return colored;
        string colortmp;
        if(colour) concatstring(colored, "\fs");
        if(icon)
        {
            if(colour&1)
            {
                formatstring(colortmp, "\f[%d]", findcolour(team, col, weapselect));
                concatstring(colored, colortmp);
            }
            formatstring(colortmp, "\f($priv%stex)", server::privnamex(privilege, actortype, true));
            concatstring(colored, colortmp);
        }
        if(colour&2)
        {
            formatstring(colortmp, "\f[%d]", textcolour(TEAM(team, colour)));
            concatstring(colored, colortmp);
        }
        concatstring(colored, name);
        if(!name[0] || (actortype < A_ENEMY && dupname && duplicatename(name, clientnum)))
        {
            formatstring(colortmp, "%s[%d]", name[0] ? " " : "", clientnum);
            concatstring(colored, colortmp);
        }
        if(colour) concatstring(colored, "\fS");
        return colored;
    }
    ICOMMAND(0, colourname, "siiiiiiibb", (char *name, int *clientnum, int *team, int *actortype, int *col, int *privilege, int *weapselect, int *icon, int *dupname, int *colour),
        result(colourname(name, *clientnum, *team, *actortype, *col, *privilege, *weapselect, *icon != 0, *dupname != 0, *colour >= 0 ? *colour : 3));
    );

    const char *colourname(gameent *d, const char *name, bool icon, bool dupname, int colour)
    {
        if(!name) name = d->name;
        return colourname(name, d->clientnum, d->team, d->actortype, d->colours[0], d->privilege, d->weapselect, icon, dupname, colour);
    }

    const char *teamtexnamex(int team)
    {
        const char *teamtexs[T_MAX] = { "teamneutraltex", "teamalphatex", "teamomegatex", "teamenemytex", "teamenvtex" };
        return teamtexs[clamp(team, 0, T_MAX-1)];
    }

    const char *colourteam(int team, const char *icon)
    {
        if(team < 0 || team >= T_MAX) team = T_NEUTRAL;
        static string teamed;
        teamed[0] = '\0';
        concatstring(teamed, "\fs");
        concformatstring(teamed, "\f[%d]", textcolour(TEAM(team, colour)));
        if(icon != NULL) concformatstring(teamed, "\f($%s)", icon && *icon ? icon : teamtexnamex(team));
        concatstring(teamed, TEAM(team, name));
        concatstring(teamed, "\fS");
        return teamed;
    }

    ICOMMAND(0, getteamname, "ibs", (int *team, int *fmt, char *icon), result(*team >= 0 && *team < T_MAX ? (*fmt ? colourteam(*team, icon && *icon ? icon : NULL) : TEAM(*team, name)) : ""));
    ICOMMAND(0, getteamcolour, "i", (int *team), intret(*team >= 0 && *team < T_MAX ? TEAM(*team, colour) : 0));
    ICOMMAND(0, getteamtextcolour, "i", (int *team), intret(*team >= 0 && *team < T_MAX ? textcolour(TEAM(*team, colour)) : 0));

    void suicide(gameent *d, int flags)
    {
        if((d != player1 && !d->ai) || !d->isalive() || d->suicided >= 0) return;
        burn(d, -1, flags);
        bleed(d, -1, flags);
        shock(d, -1, flags);
        corrode(d, -1, flags);
        client::addmsg(N_SUICIDE, "ri3", d->clientnum, flags, d->inmaterial);
        d->suicided = lastmillis;
    }
    ICOMMAND(0, suicide, "",  (), { suicide(player1); });

    void evadeeffect(gameent *d)
    {
        static fx::FxHandle evadefx = fx::getfxhandle("FX_DRONE_EVADE");
        fx::createfx(evadefx).setentity(d).setcolor(bvec(getcolour(d)));
    }

    void evade(gameent *d, gameent *e)
    { // a hit actor bursts sideways out of the line of fire, towards the side with more room, more often the more skilled it is
        int delay = A(d->actortype, evadedelay);
        float speed = A(d->actortype, evadespeed);
        if(!d->ai || !d->isalive() || delay <= 0 || speed <= 0 || (d->lastevade && lastmillis - d->lastevade < delay) || rnd(100) >= d->skill) return;

        vec line = vec(d->o).sub(e->o);
        line.z = 0;
        if(line.iszero()) line = vec(d->yaw * RAD, 0.f);
        line.normalize();

        vec side(-line.y, line.x, 0);
        float room[2], need = d->radius + speed * 0.5f;
        loopi(2) room[i] = raycube(d->center(), i ? vec(side).neg() : side, need, RAY_CLIPMAT|RAY_POLY);
        if(room[1] > room[0] || (room[1] >= need && room[0] >= need && rnd(2))) side.neg();

        d->vel.add(side.mul(speed));
        d->lastevade = lastmillis;
        client::addmsg(N_SPHY, "ri2", d->clientnum, SPHY_EVADE);
        evadeeffect(d);
    }

    bool lockready(gameent *d, gameent *e)
    { // an actor warns its target before it opens fire, and again once it has held fire for lockreset
        int delay = A(d->actortype, lockdelay);
        if(delay <= 0) return true;
        if(d->lockmillis && d->locktarget == e->clientnum)
        {
            if(lastmillis - d->lockmillis < delay) return false; // still warning
            if(lastmillis - max(d->lockmillis + delay, d->lastlockfire) <= A(d->actortype, lockreset)) return true;
        }
        d->lockmillis = max(lastmillis, 1);
        d->locktarget = e->clientnum;
        client::addmsg(N_SPHY, "ri3", d->clientnum, SPHY_LOCK, e->clientnum);
        return false;
    }

    void spoteffect(gameent *d)
    {
        static fx::FxHandle spotfx = fx::getfxhandle("FX_DRONE_SPOT");
        fx::createfx(spotfx).setentity(d).setcolor(bvec(getcolour(d)));
    }

    void spot(gameent *d, gameent *e)
    { // an actor that sees a player reports them to the enemies nearby, at most once every spotdelay for each player
        if(!d->ai || !d->isalive() || e->actortype >= A_ENEMY || A(d->actortype, spotradius) <= 0) return;
        int delay = A(d->actortype, spotdelay);
        loopv(d->ai->spots) if(d->ai->spots[i].x == e->clientnum)
        {
            if(lastmillis - d->ai->spots[i].y < delay) return;
            d->ai->spots.remove(i);
            break;
        }
        d->ai->spots.add(ivec2(e->clientnum, lastmillis));
        client::addmsg(N_SPHY, "ri3", d->clientnum, SPHY_SPOT, e->clientnum);
        spoteffect(d);
        ai::spotted(d, e);
    }

    void arm(gameent *d)
    { // the server starts the fuse and tells everyone, so the request is only sent once
        if(!d->ai || !d->isalive() || d->suicided >= 0 || d->lastarm || !(A(d->actortype, abilities)&(1<<A_A_KAMIKAZE))) return;
        client::addmsg(N_SPHY, "ri2", d->clientnum, SPHY_ARM);
        d->lastarm = -1;
    }

    void dropkickeffect(gameent *d, int phase)
    { // a cry as it starts, and a thud as it comes down
        static fx::FxHandle kickfx = fx::getfxhandle("FX_DANCER_DROPKICK");
        static fx::FxHandle landfx = fx::getfxhandle("FX_DANCER_LAND");
        if(phase == DROPKICK_WINDUP) fx::createfx(kickfx).setentity(d).setcolor(bvec(getcolour(d)));
        else if(phase == DROPKICK_FLOORED) fx::createfx(landfx).setentity(d).setcolor(bvec(getcolour(d)));
    }

    void setdropkick(gameent *d, int phase)
    {
        d->setdropkick(phase, lastmillis);
        client::addmsg(N_SPHY, "ri3", d->clientnum, SPHY_DROPKICK, phase);
        dropkickeffect(d, phase);
    }

    void particletrack(particle *p, uint type, int &ts, bool step)
    {
        if(!p || !p->owner || !gameent::is(p->owner)) return;

        gameent *d = (gameent *)p->owner;
        switch(type&0xFF)
        {
            case PT_TEXT: case PT_ICON:
            {
                vec q = p->owner->abovehead(p->m.z+4);
                float k = pow(aboveheadsmooth, float(curtime)/float(aboveheadsmoothmillis));
                p->o.mul(k).add(q.mul(1-k));
                break;
            }
            case PT_TAPE: case PT_LIGHTNING:
            {
                float dist = p->o.dist(p->d);
                p->d = p->o = d->muzzletag(d->weapselect);
                p->d.add(vec(d->yaw*RAD, d->pitch*RAD).mul(dist));
                break;
            }
            case PT_PART: case PT_EXPLOSION: case PT_FLARE:
            {
                p->o = d->muzzletag(d->weapselect);
                break;
            }
            default: break;
        }
    }

    void fxtrack(vec &pos, physent *owner, int mode, int tag)
    {
        if(!owner) return;
        physent *posent = owner == focus && focus->isnophys() ? camera1 : owner;

        switch(mode)
        {
            case ENT_POS_ORIGIN: pos = posent->o; break;
            case ENT_POS_BOTTOM: pos = posent->feetpos(); break;
            case ENT_POS_MIDDLE: pos = posent->feetpos(posent->height * 0.5f); break;
            case ENT_POS_TOP:    pos = posent->feetpos(posent->height); break;
            case ENT_POS_DIR:    pos.add(vec(posent->yaw*RAD, posent->pitch*RAD)); break;
            case ENT_POS_MUZZLE:
                if(gameent::is(posent))
                    pos = ((gameent *)posent)->muzzletag();
                else pos = posent->o;
                break;
            case ENT_POS_TAG:
                if(gameent::is(posent) && tag >= 0 && tag < TAG_MAX)
                    pos = *((gameent *)posent)->gettag(tag);
                else pos = posent->o;
                break;
        }
    }

    void dynlighttrack(physent *owner, vec &o, vec &hud)
    {
        if(owner->type != ENT_PLAYER) return;
        physent *posent = owner == focus && focus->isnophys() ? camera1 : owner;
        o = posent->o;
        hud = owner == focus ? vec(posent->o).add(vec(0, 0, 2)) : posent->o;
    }

    void newmap(int size, const char *mname) { if(client::addmsg(N_NEWMAP, "ris", size, mname)) client::addeditcost(editmapcost()); }

    float mapreveal()
    {
        if(game::maptime <= 0) return 0.0f;
        if(game::focus->isactive()) return 1.0f;

        int fadetime = ceilf(mapstartfadein * mapstartreveal);
        if(fadetime <= 0) return 1.0f;

        int offmillis = lastmillis - game::maptime;
        if(offmillis >= fadetime) return 1.0f;

        return offmillis / float(fadetime);
    }
    
    void fixview()
    {
        restfov = fov();
        if(inzoom())
        {
            checkzoom();
            curfov = fov()-(zoomscale()*(fov()-(W(focus->weapselect, cookzoommax)-((W(focus->weapselect, cookzoommax)-W(focus->weapselect, cookzoommin))/float(zoomlevels)*zoomlevel))));
        }
        else curfov = float(fov());
    }

    // Quake Live acceleration: the speed in counts per millisecond beyond the offset is scaled, raised to the power of the exponent
    // minus one, and added to the sensitivity, which can then be capped; the added amount is converted from Quake Live's sensitivity
    // scale so its values can be used unchanged, returns a multiplier for the sensitivity
    float mouseaccelscale()
    {
        if(mouseaccel <= 0) return 1;
        float rate = (mousespeed - mouseacceloffset)*mouseaccel, accelsens = sensitivity;
        if(rate > 0) accelsens += powf(rate, mouseaccelexp - 1)*QUAKEYAW*sensitivityscale;
        if(mouseaccelsenscap > 0) accelsens = min(accelsens, mouseaccelsenscap);
        return accelsens/sensitivity;
    }

    VAR(0, mouseoverride, 0, 0, 3);
    bool mousemove(int dx, int dy, int x, int y, int w, int h)
    {
        #define mousesens(a,b,c) ((float(a)/float(b))*c)

        if(mouseoverride&2 || (!mouseoverride && hud::hasinput(true)))
        {
            float mousemovex = mousesens(dx, w, mousesensitivity);
            float mousemovey = mousesens(dy, h, mousesensitivity);

            UI::mousetrack(mousemovex, mousemovey);

            if(!UI::cursorlock())
            {
                cursorx = clamp(cursorx+mousemovex, 0.f, 1.f);
                cursory = clamp(cursory+mousemovey, 0.f, 1.f);
            }

            if(!(mouseoverride&1)) return true;
        }

        if(!gs_waiting(gamestate) && (mouseoverride&1 || (!mouseoverride && !tvmode())))
        {
            physent *d = (focus == player1 && player1->emoting(lastmillis)) || ((!gs_playing(gamestate) || player1->state >= CS_SPECTATOR) && (focus == player1 || followaim())) ? camera1 : (allowmove(player1) ? player1 : NULL);
            if(d)
            {
                float scale = (focus == player1 && inzoom() && zoomsensitivity > 0 ? (1.f-((zoomlevel+1)/float(zoomlevels+2)))*zoomsensitivity : 1.f)*sensitivity*mouseaccelscale();
                d->yaw += mousesens(dx, sensitivityscale, yawsensitivity*scale);
                d->pitch -= mousesens(dy, sensitivityscale, pitchsensitivity*scale*(mouseinvert ? -1.f : 1.f));
                fixrange(d->yaw, d->pitch);
            }
            return true;
        }
        return false;
    }

    void getyawpitch(const vec &from, const vec &pos, float &yaw, float &pitch)
    {
        float dist = from.dist(pos);
        yaw = -atan2(pos.x - from.x, pos.y - from.y) / RAD;
        pitch = dist > 0 ? asin((pos.z - from.z)/dist) / RAD : 0;
        fixrange(yaw, pitch);
    }

    void scaleyawpitch(float &yaw, float &pitch, float targyaw, float targpitch, float yawspeed, float pitchspeed, float rotate)
    {
        fixrange(yaw, pitch);
        fixrange(targyaw, targpitch);

        if(yaw < targyaw - 180.0f) yaw += 360.0f;
        if(yaw > targyaw + 180.0f) yaw -= 360.0f;

        float offyaw = (rotate < 0 ? fabs(rotate) : (rotate > 0 ? min(float(fabs(targyaw - yaw)), rotate) : fabs(targyaw - yaw))) * max(yawspeed, FVAR_NONZERO),
              offpitch = (rotate < 0 ? fabs(rotate) : (rotate > 0 ? min(float(fabs(targpitch - pitch)), rotate) : fabs(targpitch - pitch))) * max(pitchspeed, FVAR_NONZERO);

        if(targyaw > yaw)
        {
            yaw += offyaw;
            if(targyaw < yaw) yaw = targyaw;
        }
        else if(targyaw < yaw)
        {
            yaw -= offyaw;
            if(targyaw > yaw) yaw = targyaw;
        }
        if(targpitch > pitch)
        {
            pitch += offpitch;
            if(targpitch < pitch) pitch = targpitch;
        }
        else if(targpitch < pitch)
        {
            pitch -= offpitch;
            if(targpitch > pitch) pitch = targpitch;
        }

        fixrange(yaw, pitch);
    }

    vec thirdpos(const vec &pos, float yaw, float pitch, float dist, float side)
    {
        static struct tpcam : physent
        {
            tpcam()
            {
                physent::reset();
                type = ENT_CAMERA;
                state = CS_ALIVE;
                height = zradius = radius = xradius = yradius = 2;
            }
        } c;
        c.o = pos;
        if(dist || side)
        {
            vec dir[3] = { vec(0, 0, 0), vec(0, 0, 0), vec(0, 0, 0) };
            if(dist) vecfromyawpitch(yaw, pitch, -1, 0, dir[0]);
            if(side) vecfromyawpitch(yaw, pitch, 0, -1, dir[1]);
            dir[2] = dir[0].mul(dist).add(dir[1].mul(side));
            float mag = dir[2].magnitude();
            if(mag > 0)
            {
                dir[2].mul(1/mag);
                physics::movecamera(&c, dir[2], mag, 0.1f);
            }
        }
        return c.o;
    }

    float firstpersonspineoffset = 0;
    vec firstpos(physent *d, const vec &pos, float yaw, float pitch)
    {
        if(!d->isalive()) return pos;
        if(firstpersoncamera && gameent::is(d) && d == focus) return ((gameent *)d)->cameratag();

        static struct fpcam : physent
        {
            fpcam()
            {
                physent::reset();
                type = ENT_CAMERA;
                state = CS_ALIVE;
                height = zradius = radius = xradius = yradius = 2;
            }
        } c;

        vec to = pos;
        c.o = pos;
        if(firstpersonspine > 0)
        {
            float spineoff = firstpersonspine*d->zradius*0.5f;
            to.z -= spineoff;
            float lean = clamp(pitch, -firstpersonpitchmin, firstpersonpitchmax);
            if(firstpersonpitchscale >= 0) lean *= firstpersonpitchscale;
            to.add(vec(yaw*RAD, (lean+90)*RAD).mul(spineoff));
        }
        if(firstpersonbob && gs_playing(gamestate) && d->isalive())
        {
            float scale = 1;
            if(gameent::is(d) && d == focus && inzoom()) scale *= 1-zoomscale();
            if(firstpersonbobtopspeed) scale *= clamp(d->vel.magnitude()/firstpersonbobtopspeed, firstpersonbobmin, 1.f);
            if(scale > 0)
            {
                float steps = bobdist/firstpersonbobstep*M_PI;
                vec dir = vec(yaw*RAD, 0.f).mul(firstpersonbobside*cosf(steps)*scale);
                dir.z = firstpersonbobup*(fabs(sinf(steps)) - 1)*scale;
                to.add(dir);
            }
        }
        c.o.z = to.z; // assume inside ourselves is safe
        vec dir = vec(to).sub(c.o), old = c.o;
        float dist = dir.magnitude();
        if(dist <= 0) return c.o;
        dir.mul(1/dist);
        physics::movecamera(&c, dir, dist, 0.1f);
        firstpersonspineoffset = max(dist-old.dist(c.o), 0.f);
        return c.o;
    }

    vec camerapos(physent *d, bool hasfoc, bool hasyp, float yaw, float pitch)
    {
        vec pos = d->headpos();
        if(d == focus || hasfoc)
        {
            if(!hasyp)
            {
                yaw = d->yaw;
                pitch = d->pitch;
            }
            if(thirdpersonview(true, hasfoc ? d : focus))
            {
                float dist = d != player1 ? followdist : thirdpersondist, side = (d != player1 ? followside : thirdpersonside)*((gameent *)d)->handside();
                if(d == player1 && emotecamera())
                { // centre on the player, pulling out from and back into first person as the emote blends
                    float amt = player1->emoteblend(lastmillis, G(emoteblendtime));
                    if(thirdperson) side *= 1-amt;
                    else
                    {
                        dist *= amt;
                        side = 0;
                    }
                }
                pos = thirdpos(pos, yaw, pitch, dist, side);
            }
            else pos = firstpos(d, pos, yaw, pitch);
        }
        return pos;
    }

    // who the view turns towards once someone is dead
    static gameent *deathcamtarget(gameent *d)
    {
        if(!deathcamstyle) return NULL;
        return deathcamstyle > 1 ? d : getclient(d->lastattacker);
    }

    // where the view of someone dead is from: it goes with their body, and with their head once they've been blown apart
    static struct deathcam
    {
        struct trailcam : physent
        {
            trailcam()
            {
                physent::reset();
                type = ENT_CAMERA;
                state = CS_ALIVE;
                height = zradius = radius = xradius = yradius = 2;
            }
        } c;

        int cn;
        vec middle, top, // of what it follows, or where that last was
            trail, trailvel, offset, eye; // trails behind the top, and the view is from that far off it
        float room, roomvel; // how much of the way there isn't blocked

        deathcam() : cn(-1) {}

        void reset() { cn = -1; }
        bool active(gameent *d) const { return deathcamfollow && cn >= 0 && cn == d->clientnum; }

        static projent *findhead(gameent *d)
        {
            loopvrev(projs::typeprojs[PROJ_VANITY])
            {
                projent *p = projs::typeprojs[PROJ_VANITY][i];
                if(p->headof == d->clientnum && p->spawntime >= d->lastdeath) return p; // not one from an earlier death
            }
            return NULL;
        }

        bool roomat(const vec &o)
        {
            c.o = o;
            return !collide(&c, vec(0, 0, 0), 0, false);
        }

        // as far as there's room to go
        vec reach(const vec &from, const vec &to)
        {
            vec dir = vec(to).sub(from);
            float dist = dir.magnitude();
            if(dist <= 1e-3f) return to;
            dir.div(dist);
            if(!roomat(from))
            { // what it follows is smaller, so can be where it has no room itself
                float clear = raycube(from, dir, dist, RAY_CLIPMAT|RAY_POLY);
                return clear < dist ? vec(dir).mul(max(clear - c.radius, 0.f)).add(from) : to;
            }
            return physics::movecamera(&c, dir, dist, 0.5f) ? to : c.o;
        }

        // above what it follows, or still where it was while that's in a corner too tight for it
        void settop(const vec &o)
        {
            if(roomat(o)) top = o;
        }

        void find(gameent *d)
        {
            if(d->obliterated || d->brokenup)
            {
                projent *head = findhead(d);
                if(!head || bodylost(head->o)) return;
                middle = head->o;
                settop(reach(middle, vec(middle).addz(head->radius + c.radius)));
            }
            else if(!bodylost(d->center()))
            {
                middle = d->center();
                settop(d->ragdoll ? reach(middle, d->headpos(c.radius)) : d->headpos());
            }
        }

        void start(gameent *d, bool cut, float yaw, float pitch)
        {
            bool third = thirdpersonview(true, d);
            cn = d->clientnum;
            middle = d->center();
            top = d->headpos();
            if(!roomat(top)) top = d->o;
            find(d);
            if(cut)
            { // the view wasn't of them until now
                bool self = deathcamtarget(d) == d;
                trail = top;
                eye = third || self ? thirdpos(top, yaw, pitch, d != player1 ? followdist : thirdpersondist, third && !self ? (d != player1 ? followside : thirdpersonside)*d->handside() : 0) : top;
            }
            else
            {
                trail = third ? d->o : camera1->o;
                eye = camera1->o;
            }
            offset = vec(eye).sub(trail);
            trailvel = vec(0, 0, 0);
            room = 1;
            roomvel = 0;
        }

        void update(gameent *d)
        {
            if(!active(d)) start(d, false, camera1->yaw, camera1->pitch);
            find(d);
            if(curtime > 0)
            {
                float secs = curtime/1000.f;
                loopk(3) trail[k] = spectv::smoothdamp(trail[k], top[k], trailvel[k], deathcamfollow/1000.f, 0, secs);
                room = spectv::smoothdamp(room, 1, roomvel, deathcamfollow/1000.f, 0, secs);
            }
            vec hit;
            if(!roomat(trail) || !raycubelos(top, trail, hit)) trail = reach(top, trail); // round a corner it has to cut
            if(deathcamtarget(d) == d)
            { // has to be some way off to look at them, so is only pulled along
                float leash = max(d != player1 ? followdist : thirdpersondist, offset.magnitude());
                vec away = vec(eye).sub(trail);
                float dist = away.magnitude();
                if(dist > leash) eye = away.mul(leash/dist).add(trail);
            }
            else eye = vec(offset).mul(room).add(trail);
            vec want = eye;
            camera1->o = eye = reach(trail, want);
            float dist = want.dist(trail), got = eye.dist(trail);
            if(got < dist - 0.5f)
            { // goes no further than that at once, but eases back out
                room *= got/dist;
                roomvel = 0;
            }
        }
    } deathview;

    // whether the view is of someone dead
    static bool deadfocus()
    {
        return (focus->state == CS_DEAD || (focus != player1 && focus->state == CS_WAITING)) && focus->lastdeath;
    }

    void deathcamyawpitch(gameent *d, float &yaw, float &pitch)
    {
        gameent *a = deathcamtarget(d);
        if(!a) return;
        float y = 0, p = 0;
        vec dir = vec(a == d && deathview.active(d) ? deathview.middle : a->center()).sub(camera1->o);
        if(dir.iszero()) return;
        dir.normalize();
        vectoyawpitch(dir, y, p);
        fixrange(y, p);
        if(deathcamspeed > 0)
        {
            float speed = curtime/float(deathcamspeed);
            scaleyawpitch(yaw, pitch, y, p, speed, speed*4.f);
        }
        else
        {
            yaw = y;
            pitch = p;
        }
    }

    bool camcheck(vec &pos, int csize)
    {
        if(!insideworld(pos)) return false;
        static struct cecam : physent
        {
            cecam()
            {
                physent::reset();
                type = ENT_CAMERA;
                state = CS_ALIVE;
                height = zradius = radius = xradius = yradius = actors[A_PLAYER].height;
            }
        } c;

        c.o = pos;

        static const float sphereyawchecks[8] = { 0, 45, 90, 135, 180, 225, 270, 315 },
                           spherepitchchecks[9] = { 0.0f, 22.5f, -22.5f, 45.0f, -45.0f, 67.5f, -67.5f, 89.9f, -89.9f };
        loopk(8) loopi(csize) loopj(9)
        {
            c.o = vec(pos).add(vec(sphereyawchecks[k] * RAD, spherepitchchecks[j] * RAD).mul(i + 1));
            if(!collide(&c, vec(0, 0, 0), 0, false) && !collideinside)
            {
                pos = c.o;
                return true;
            }
        }
        return false;
    }

    void checkcamera()
    {
        camera1 = &camera;
        if(camera1->type != ENT_CAMERA)
        {
            camera1->reset();
            camera1->type = ENT_CAMERA;
            camera1->state = CS_ALIVE;
            camera1->height = camera1->zradius = camera1->radius = camera1->xradius = camera1->yradius = 2;
        }
        if(player1->state < CS_SPECTATOR && focus != player1 && gs_playing(gamestate) && !tvmode()) specreset(); // SpecTV can watch others while the player is dead
        if(tvmode() || player1->state < CS_SPECTATOR)
        {
            camera1->vel = vec(0, 0, 0);
            camera1->move = camera1->strafe = 0;
        }
    }

    float calcroll(gameent *d)
    {
        bool thirdperson = d != focus || thirdpersonview(true);
        float r = thirdperson ? 0 : d->roll, wobble = float(rnd(quakewobble+1)-quakewobble/2)*(float(min(d->quake, quakelimit))/1000.f);
        switch(d->state)
        {
            case CS_SPECTATOR: case CS_WAITING: r = wobble*0.5f; break;
            case CS_ALIVE: if(d->crouching()) wobble *= 0.5f; r += wobble; break;
            case CS_DEAD: r += wobble; break;
            default: break;
        }
        return r;
    }

    void calcangles(physent *c, gameent *d)
    {
        c->roll = calcroll(d);
        if(firstpersonbob && gs_playing(gamestate) && d->isalive() && !thirdpersonview(true))
        {
            float scale = 1;
            if(d == focus && inzoom()) scale *= 1-zoomscale();
            if(firstpersonbobtopspeed) scale *= clamp(d->vel.magnitude()/firstpersonbobtopspeed, firstpersonbobmin, 1.f);
            if(scale > 0)
            {
                vec dir(c->yaw, c->pitch);
                float steps = bobdist/firstpersonbobstep*M_PI, dist = raycube(c->o, dir, firstpersonbobfocusmaxdist, RAY_CLIPMAT|RAY_POLY), yaw, pitch;
                if(dist < 0 || dist > firstpersonbobfocusmaxdist) dist = firstpersonbobfocusmaxdist;
                else if(dist < firstpersonbobfocusmindist) dist = firstpersonbobfocusmindist;
                vectoyawpitch(vec(firstpersonbobside*cosf(steps), dist, firstpersonbobup*(fabs(sinf(steps)) - 1)), yaw, pitch);
                c->yaw -= yaw*firstpersonbobfocus*scale;
                c->pitch -= pitch*firstpersonbobfocus*scale;
                c->roll += (1 - firstpersonbobfocus)*firstpersonbobroll*cosf(steps)*scale;
                fixfullrange(c->yaw, c->pitch, c->roll, false);
            }
        }
    }

    void resetcamera(bool cam, bool input)
    {
        lastcamera = 0;
        if(input && !hud::hasinput(true)) resetcursor();
        checkcamera();

        if(gs_waiting(gamestate) && spectv::update() && entities::getcamera(camera1->o, camera1->yaw, camera1->pitch, curfov))
        {
            restfov = curfov;
            return;
        }

        if(cam || !focus)
        {
            if(!focus) focus = player1;
            if(deathcamfollow && deadfocus())
            {
                deathview.start(focus, true, focus->yaw, focus->pitch);
                camera1->o = deathview.eye;
            }
            else camera1->o = camerapos(focus);
            camera1->yaw = focus->yaw;
            camera1->pitch = focus->pitch;
            camera1->roll = calcroll(focus);
            camera1->resetinterp();
            focus->resetinterp();
        }
    }

    void resetworld()
    {
        specreset();
        hud::showscores(false);
        UI::hideall();
    }

    void resetstate()
    {
        resetworld();
        resetcamera();
        resetsway();
    }

    void updatemusic(int type, bool force)
    {
        if(!engineready) return;

        static int lasttype = 9, nexttype = -1;
        bool playing = playingmusic();

        // type:
        //  0 = no in-game music
        //  1 = map music (or random if none)
        //  2 = always random
        //  3 = map music (silence if none)
        //  4-5 = same as 1-2 but pick new tracks when done
        //  6/9 = theme (9 = game override)
        //  7/10 = progress (10 = game override)
        //  8/11 = intermission (11 = game override)
        if(type < 0)
        {
            if(nexttype >= 0) type = nexttype;
            else if(connected())
            {
                if(maptime <= 0 || client::needsmap) type = 10; // force progress
                else if(gs_intermission(gamestate)) type = 11; // force intermission
                else type = m_edit(gamemode) && musicedit >= 0 ? musicedit : musictype;
            }
            else type = 9; // force theme
        }
        else nexttype = -1;

        // each of these has its own volume, so check there's anything to hear once it's known
        switch(type)
        {
            case 9: musiccontext = MUSIC_MENU; break;
            case 10: musiccontext = MUSIC_PROGRESS; break;
            case 11: musiccontext = MUSIC_INTERMISSION; break;
            default: musiccontext = connected() && m_edit(gamemode) ? MUSIC_EDIT : MUSIC_GAME; break;
        }
        if(!canplaymusic()) return;

        if(type ? (playing && type == lasttype) : !playing) return;

        if(playing && !force)
        {
            nexttype = type;
            if(fademusic(-1, type >= 9)) return;
        }
        if(!type) return;

        fademusic(force ? 0 : 1, type >= 9);
        nexttype = -1;

        if(type >= 6) smartmusic((type - 6) % 3);
        else if((type == 2 || type == 5 || (!playmusic(mapmusic, type < 4) && (type == 1 || type == 4))) && *musicdir)
        {
            vector<char *> files;
            listfiles(musicdir, NULL, files);
            while(!files.empty())
            {
                int r = rnd(files.length());
                if(files[r] && files[r][0])
                {
                    bool goodext = false;
                    int flen = strlen(files[r]);
                    loopk(SOUND_EXTS)
                    {
                        if(!soundexts[k] || !*soundexts[k]) continue;
                        int slen = strlen(soundexts[k]), offset = flen - slen;
                        if(offset > 0 && !strcasecmp(&files[r][offset], soundexts[k]))
                        {
                            goodext = true;
                            break;
                        }
                    }
                    if(!goodext) continue;

                    defformatstring(musicfile, "%s/%s", musicdir, files[r]);
                    if(playmusic(musicfile, type < 4)) break;
                }
                files.remove(r);
            }
            files.deletearrays();
        }

        string title, artist, album;
        if(musicinfo(title, artist, album, sizeof(string)) && *title)
        {
            gamelog *log = new gamelog(GAMELOG_EVENT);
            log->addlist("args", "type", "game");
            log->addlist("args", "action", "music");
            log->addlist("args", "title", title);
            defformatstring(constr, "Now playing: \fs\fM%s\fS", title);
            if(*artist)
            {
                log->addlist("args", "artist", artist);
                concformatstring(constr, " by \fs\fM%s\fS", artist);
            }
            if(*album) log->addlist("args", "album", album);
            log->addlist("args", "colour", colourwhite);
            log->addlist("args", "console", constr);
            if(!log->push()) DELETEP(log);
        }

        lasttype = type;
        nexttype = -1;
    }

    bool startedplay()
    {
        return connected() && (player1->isediting() || (player1->isalive() && gs_playing(gamestate)));
    }

    VAR(IDF_PERSIST, assetrequesttime, 0, 250, 10000); // how often the game looks at what's likely to be drawn soon, to load it ahead

    static void requestplayer(gameent *d, bool *weaps)
    {
        int atype = clamp(d->actortype, 0, A_MAX - 1), sweap = m_weapon(d->actortype, gamemode, mutators);
        bool own = d == player1 || d == focus;
        int priority = own ? REQUEST_OWN : REQUEST_PLAYER;
        if(actors[atype].isplayer)
        {
            loopi(3) if(own || i == 1) requestmodel(playertypes[d->playerbody()][i], priority);
            int mix = mixerresolve(d->mixer);
            if(mixers.inrange(mix)) loopi(own ? 2 : 1) requesttexture(mixers[mix].loadtex(i != 0), priority);
        }
        else requestmodel(actors[atype].mdl, priority);
        loopi(W_ALL) if(d->hasweap(i, sweap) || d->loadweap.find(i) >= 0)
        {
            weaps[i] = true;
            requestmodel(weaptype[i].vwep, priority);
            if(own) requestmodel(weaptype[i].hwep, priority);
        }
        int head = vanitybuild(d);
        bool worn = vanitycheck(d);
        loopv(d->vitems) if(vanities.inrange(d->vitems[i]) && (vanities[d->vitems[i]].type ? worn : actors[atype].hashead))
        {
            requestmodel(vanityfname(d, d->vitems[i], head), priority);
            if(vanities[d->vitems[i]].cond&6) requestmodel(vanityfname(d, d->vitems[i], head, true), REQUEST_PROP); // for when it comes off
        }
    }

    // asks for the skins the match is likely to need before they're drawn, as models only wait for their geometry
    static void requestassets(bool now = false)
    {
        static int lasttime = 0;
        if(!resetrequests() && !now && totalmillis - lasttime < assetrequesttime) return;
        lasttime = totalmillis;
        bool weaps[W_ALL] = { false };
        if(player1->state != CS_SPECTATOR) requestplayer(player1, weaps);
        loopv(players) if(players[i] && !players[i]->isspectator()) requestplayer(players[i], weaps);
        loopv(entities::ents)
        {
            gameentity &e = *(gameentity *)entities::ents[i];
            if(e.type != WEAPON || !entities::isallowed(e)) continue;
            int attr = m_attr(e.type, e.attrs[0]);
            if(!isweap(attr)) continue;
            weaps[attr] = true;
            requestmodel(entities::entmdlname(e.type, e.attrs), REQUEST_PROP);
        }
        askmatch(); // as settings can change what it can have
        if(m_capture(gamemode)) requestmodel("props/flag", REQUEST_PROP);
        if(m_bomber(gamemode)) requestmodel("props/ball", REQUEST_PROP);
        if(m_capture(gamemode) || m_defend(gamemode) || m_bomber(gamemode)) requestmodel("props/point", REQUEST_PROP);
        loopi(W_ALL) if(weaps[i])
        {
            requestmodel(weaptype[i].vwep, REQUEST_PROP); // as it's thrown or dropped too
            loopj(2)
            {
                loopk(weaptype[i].proj[j].count) requestmodel(weaptype[i].proj[j].name[k], REQUEST_PROP);
                loopk(weaptype[i].eprj[j].count) requestmodel(weaptype[i].eprj[j].name[k], REQUEST_PROP);
            }
        }
        projs::requestgibs();
        requesttexture(textureload(hud::zoomtex, 3, true, false), REQUEST_PROP); // without it there's nothing around a scope to hide the view
    }

    void updateworld() // main game update loop
    {
        if(connected())
        {
            if(!curtime || !client::isready)
            {
                if(maptime > 0 && client::isready) requestassets(); // or while paused, bodies and weapons would lose the detail kept for the match
                gets2c();
                if(player1->clientnum >= 0) client::c2sinfo();
                return;
            }

            if(!maptime)
            {
                maptime = -1;
                timesync = timelast = timewait = 0;
                return; // skip the first loop
            }
            else if(maptime < 0)
            {
                requestassets(true);
                finishscene(); // the server has only now said who and what is in the match, and the first of them drawn would hold up the game
                maptime = lastmillis ? lastmillis : 1;
                mapstart = totalmillis ? totalmillis : 1;
                RUNMAP("on_start");
                resetcamera();
                resetsway();
                return;
            }

            checklights();
            requestassets();
            player1->conopen = hud::hasinput(true);
            checkoften(player1, true);
            loopv(players) if(players[i]) checkoften(players[i], players[i]->ai != NULL);
            if(!allowmove(player1)) player1->stopmoving(player1->state < CS_SPECTATOR);
            checkemote(player1);

            if(focus->isalive() && gs_playing(gamestate) && isweap(focus->weapselect))
            {
                int zoomtime = focus->zooming();
                zoomset(zoomtime ? true : false, zoomtime ? zoomtime : lastmillis);
            }
            else if(zooming) zoomset(false, 0);

            physics::update();
            ai::navigate();
            projs::update();
            ai::update();
            worm::update();
            entities::update();

            if(gs_playing(gamestate))
            {
                if(m_capture(gamemode)) capture::update();
                else if(m_bomber(gamemode)) bomber::update();
                if(player1->isalive()) weapons::shoot(player1, worldpos);
            }

            checkplayers();
            flushdamagemerges();
        }

        gets2c();

        if(connected())
        {
            checkcamera();
            if(player1->isnotalive())
            {
                if(player1->brokenup) {} // stays where it was, as the camera is there
                else if(player1->ragdoll) moveragdoll(player1);
                else if(physics::deadmoves(player1, lastmillis-player1->lastpain < 5000))
                    physics::move(player1, 10, true);
            }
            else
            {
                if(player1->ragdoll) cleanragdoll(player1);
                if(player1->isediting()) physics::move(player1, 10, true);
                else if(player1->isalive() && gs_playing(gamestate) && !tvmode())
                {
                    physics::move(player1, 10, true);
                    weapons::checkweapons(player1);
                }
            }

            if(gs_playing(gamestate))
            {
                addsway(focus);
                jolts.update(focus);
                entities::checkitems(player1);

                if(!tvmode() && player1->state >= CS_SPECTATOR)
                {
                    camera1->move = player1->move;
                    camera1->strafe = player1->strafe;
                    physics::move(camera1, 10, true);
                }
            }

            entities::runrails();
            if(hud::canshowscores()) hud::showscores(true);
        }

        if(player1->clientnum >= 0) client::c2sinfo();
        entities::updatepassengers();
    }

    void adjustorientation(vec &pos)
    {
        gameent *best = NULL, *o = NULL;
        float bestdist = 1e16f;
        int numdyns = numdynents();
        loopi(numdyns) if((o = (gameent *)iterdynents(i)))
        {
            if(!o || o == focus || !o->isalive() || !physics::issolid(o, focus)) continue;
            float dist = 1e16f;
            if(intersect(o, camera1->o, pos, dist, guardradius) && dist < bestdist)
            {
                best = o;
                bestdist = dist;
            }
        }
        if(best) pos = vec(pos).sub(camera1->o).normalize().mul(bestdist+best->radius).add(camera1->o);
    }

    void recomputecamera()
    {
        fixview();
        if(client::waiting()) return;

        checkcamera();

        if(!spectv::update())
        {
            if(deadfocus())
            {
                if(deathcamfollow) deathview.update(focus);
                deathcamyawpitch(focus, camera1->yaw, camera1->pitch);
            }
            else
            {
                deathview.reset();
                bool emoting = emotecamera();
                physent *d = player1->state >= CS_SPECTATOR || (!gs_playing(gamestate) && focus == player1) || emoting ? camera1 : focus;

                if(emoting && !player1->emoting(lastmillis))
                { // swing back round to where the player is facing by the time the emote has blended out
                    int left = player1->emoteend+G(emoteblendtime)-lastmillis;
                    float amt = left > curtime ? curtime/float(left) : 1.f, yaw = player1->yaw-camera1->yaw;
                    while(yaw < -180) yaw += 360;
                    while(yaw > 180) yaw -= 360;
                    camera1->yaw += yaw*amt;
                    camera1->pitch += (player1->pitch-camera1->pitch)*amt;
                    fixrange(camera1->yaw, camera1->pitch);
                }

                if(d != camera1 || focus != player1 || !gs_playing(gamestate) || emoting)
                    camera1->o = camerapos(focus, true, true, d->yaw, d->pitch);

                if(d != camera1 || (!gs_playing(gamestate) && focus == player1) || (focus != player1 && !followaim()))
                {
                    camera1->yaw = (d != camera1 ? d : focus)->yaw;
                    camera1->pitch = (d != camera1 ? d : focus)->pitch;
                }
            }

            if(player1->state >= CS_SPECTATOR && focus != player1) camera1->resetinterp();
        }
        else deathview.reset();

        calcangles(camera1, focus);

        bool input = hud::hasinput(true) != 0, view = thirdpersonview(true, focus), mode = tvmode();

        if(input != inputmouse || view != inputview || mode != inputmode || focus != lastfocus)
        {
            if(input != inputmouse) resetcursor();
            else if(!mode) resetcamera(); // SpecTV places the camera itself

            inputmouse = input;
            inputview = view;
            inputmode = mode;
            lastfocus = focus;
        }

        bool hasorient = false;
        switch(view && !input ? (focus != player1 ? 1 : thirdpersoncursor) : 0)
        {
            case 1:
            {
                cursorx = thirdpersoncursorx;
                cursory = thirdpersoncursory;

                break;
            }
            case 2:
            {
                findorientation(focus->o, focus->yaw, focus->pitch, worldpos);
                adjustorientation(worldpos);

                vec pos = worldpos, dir = vec(pos).sub(focus->o);
                if(thirdpersoncursordist > 0 && dir.magnitude() > thirdpersoncursordist)
                    pos = dir.safenormalize().mul(thirdpersoncursordist).add(focus->o);

                vec loc(0, 0, 0);
                if(vectocursor(pos, loc.x, loc.y, loc.z))
                {
                    float amt = curtime / float(thirdpersoninterp);
                    cursorx = clamp(cursorx + ((loc.x - cursorx) * amt), 0.0f, 1.0f);
                    cursory = clamp(cursory + ((loc.y - cursory) * amt), 0.0f, 1.0f);
                }

                hasorient = true;

                break;
            }
            default: break;
        }

        vecfromcursor(cursorx, cursory, 1.0f, cursordir);
        vectoyawpitch(cursordir, cursoryaw, cursorpitch);
        if(!hasorient)
        {
            findorientation(camera1->o, cursoryaw, cursorpitch, worldpos);
            adjustorientation(worldpos);
        }

        camera1->inmaterial = lookupmaterial(camera1->o);
        lastcamera = totalmillis;
    }

    VAR(0, animoverride, -1, 0, ANIM_MAX-1);
    VAR(0, animtargets, 0, 1, 1);
    VAR(0, testanims, 0, 0, 1);

    // set by the player preview actions for one draw only, see renderplayerpreview
    int previewanim = -1, previewanimtime = -1, previewanimoffset = 0, previewanimblend = 0;
    float previewanimspeed = 1, previewfade = 1;

    int numanims() { return ANIM_MAX; }
    const char *animname(int i) { return i >= 0 && i < int(sizeof(animnames)/sizeof(animnames[0])) ? animnames[i] : NULL; }

    void findanims(const char *pattern, vector<int> &anims)
    {
        loopi(sizeof(animnames)/sizeof(animnames[0]))
            if(*animnames[i] && cubepattern(animnames[i], pattern) >= 0)
                anims.add(i);
    }

    void getplayermaterials(gameent *d, modelstate &mdl, int weap)
    {
        #define TONEFX(name, var) \
            mdl.material[var] = bvec::fromcolor(getcolour(d, playertone##name, playertone##name##level, playertone##name##mix)); \
            mdl.matbright[var] = playertone##name##bright;
        TONEFX(body, 0);
        TONEFX(accent, 1);
        TONEFX(team, 2);
        #undef TONEFX

        float flash = armflash(d);
        if(flash > 0)
        { // an armed kamikaze's glow, which takes the body colour, flashes from yellow to red with each beep
            mdl.material[0] = bvec::fromcolor(mdl.material[0].tocolor().lerp(vec(1, 1 - armprogress(d), 0), flash));
            mdl.matbright[0] += flash * A(d->actortype, fuseflashbright);
        }

        if(!isweap(weap)) weap = d->weapselect;
        if(isweap(weap))
        {
            vec color = vec::fromcolor(W(weap, colour));
            if(d != previewent)
            {
                bool secondary = physics::secondaryweap(d);
                if((d->weapstate[weap] == W_S_POWER || d->weapstate[weap] == W_S_ZOOM) && W2(weap, colourcook, secondary) != 0)
                {
                    float amt = clamp(float(lastmillis-d->weaptime[weap])/max(d->weapwait[weap], 1), 0.f, 1.f);
                    color.mul(1-amt).add(vec(WPCOL(d, weap, colourcook, secondary)).mul(amt)).clamp(0.f, 1.f);
                }
                else if(weap >= W_OFFSET && weap < W_ITEM && (W2(weap, ammosub, false) || W2(weap, ammosub, true)))
                {
                    int ammo = d->weapammo[weap][W_A_CLIP], maxammo = max(W(weap, ammoclip), 1);
                    float scale = 1;
                    switch(d->weapstate[weap])
                    {
                        case W_S_RELOAD:
                        {
                            int millis = lastmillis-d->weaptime[weap], check = d->weapwait[weap]/2;
                            scale = millis >= check ? float(millis-check)/check : 0.f;
                            if(d->weapload[weap][W_A_CLIP] > 0)
                                scale = max(scale, float(ammo - d->weapload[weap][W_A_CLIP])/maxammo);
                            break;
                        }
                        default: scale = float(ammo)/maxammo; break;
                    }
                    if(scale < 1) color.mul(scale);
                }
                if(W(weap, lightpersist)&2) color.max(WPCOL(d, weap, lightcol, physics::secondaryweap(d)));
            }
            mdl.material[3] = bvec::fromcolor(color);
        }
        else mdl.material[3] = bvec::fromcolor(colourwhite);
    }

    static void calchwepsway(gameent *d, modelstate &mdl)
    {
        static float speed = 0.0f;
        static int lasthwep = -1;

        if(totalmillis != lasthwep)
        {
            float curspeed = d->vel.magnitude();

            speed += (d->vel.magnitude() - speed) * curtime *
                (curspeed < speed ? 0.01f : 0.001f);

            lasthwep = totalmillis;
        }

        float steplen = firstpersonbob ? firstpersonbobstep : firstpersonswaystep;
        float steps = swaydist/steplen*M_PI;
        float speedfactor = clamp(speed/150.0f, 0.0f, 1.0f);

        // Magic floats to generate the animation cycle
        float f1 = cosf(steps) + 1,
              f2 = sinf(steps*2.0f) + 1,
              f3 = (f1*f1*0.25f)-0.5f,
              f4 = (f2*f2*0.25f)-0.5f,
              f5 = sinf(lastmillis*0.001f); // Low frequency detail

        vec dirforward = vec(mdl.yaw*RAD, 0.0f),
            dirside = vec((mdl.yaw+90)*RAD, 0.0f);

        vec trans = vec(0, 0, 0);
        float rotyaw = 0, rotpitch = 0;

        float up = firstpersonswayup*lerp(1.25f, 0.9f, speedfactor*speedfactor);
        float side = firstpersonswayside*lerp(1.4f, 0.9f, speedfactor*speedfactor);

        // Walk cycle animation
        trans.add(vec(dirforward).mul(side*f4 * 2.0f));
        trans.add(vec(dirside).mul(d->handside()*side*f5 *lerp(2.0f, 4.0f, speedfactor*speedfactor)));
        trans.add(vec(swaydir).mul(-4.0f));
        trans.add(swaypush);
        trans.z += up*f2 * 1.5f;
        trans.z -= speedfactor*0.2f;

        rotyaw += d->handside()*side*f3 * 24.0f;
        rotpitch += up*f2 * -10.0f;

        trans.add(dirside.mul(d->rotvel.x * 0.06f));
        trans.z += d->rotvel.y * 0.045f;
        rotyaw += d->rotvel.x * -0.3f;
        rotpitch += d->rotvel.y * -0.3f;

        if(d == focus)
        {   // Gun jolts move the weapon with the same jolt as the Visor, x is screen right and y screen down
            vec2 jolt = joltoffset();
            trans.add(vec((mdl.yaw+90)*RAD, 0.0f).mul(jolt.x * firstpersonjolt)); // dirside was scaled in place above
            trans.z -= jolt.y * firstpersonjolt;
            rotpitch -= jolt.y * firstpersonjoltpitch;
        }

        mdl.o.add(trans);
        mdl.yaw += rotyaw;
        mdl.pitch += rotpitch;
    }

    VAR(IDF_PERSIST, weapanimfit, 0, 1, 1); // fit weapon animations to the length of their state, 0 plays them at their own speed
    VAR(IDF_PERSIST, weapswitchblend, 0, 300, VAR_MAX); // blend time from a weapon switch or use into idle, 0 for animationinterpolationtime

    // longest length of a weapon animation across the player and weapon models, 0 if unknown
    static int weapanimlength(gameent *d, int third, const char *mdlname, int weap, int anim, int basetime)
    {
        int len = modelanimlength(mdlname, anim, d, basetime);
        const char *weapmdl = third ? weaptype[weap].vwep : weaptype[weap].hwep;
        if(weapmdl && *weapmdl) len = max(len, modelanimlength(weapmdl, anim, d, basetime));
        return len;
    }

    // swaps the animations that go to one side in both parts of anim, as a mirrored player seen going left has to play the one going right
    static int swapsideanims(int anim)
    {
        static const int sides[][2] =
        {
            { ANIM_WALK_LEFT, ANIM_WALK_RIGHT }, { ANIM_RUN_LEFT, ANIM_RUN_RIGHT }, { ANIM_JUMP_LEFT, ANIM_JUMP_RIGHT }, { ANIM_BOOST_LEFT, ANIM_BOOST_RIGHT },
            { ANIM_PARKOUR_LEFT, ANIM_PARKOUR_RIGHT }, { ANIM_CRAWL_LEFT, ANIM_CRAWL_RIGHT }, { ANIM_CROUCH_JUMP_LEFT, ANIM_CROUCH_JUMP_RIGHT }
        };
        loopi(2)
        {
            int shift = i ? ANIM_SECONDARY : 0, index = (anim>>shift)&ANIM_INDEX;
            loopj(sizeof(sides)/sizeof(sides[0])) loopk(2) if(index == sides[j][k])
            {
                anim ^= (sides[j][0]^sides[j][1])<<shift;
                break;
            }
        }
        return anim;
    }

    // how long someone without a ragdoll takes to fall over, which one who died on the floor or barely up from it doesn't
    int dyingtime(gameent *d, const char *mdlname)
    {
        if(!(A(d->actortype, abilities)&(1<<A_A_DROPKICK))) return 1000;
        if(d->dropkick == DROPKICK_FLOORED || (d->dropkick == DROPKICK_RISE && d->lastpain - d->dropkickmillis < A(d->actortype, dropkickrise)/2)) return 0;
        int len = modelanimlength(mdlname, ANIM_DYING, d, d->lastpain);
        return len > 0 ? len : 1000;
    }

    const char *getplayerstate(gameent *d, modelstate &mdl, int third, float size, int flags, modelattach *mdlattach, bool vanitypoints, int *renderedweap)
    {
        int atype = clamp(d->actortype, 0, A_MAX - 1);
        if(!actors[atype].isplayer && third != 1) return NULL; // only the player model supports first person views

        const char *mdlname = actors[atype].isplayer ? playertypes[d->playerbody()][third] : actors[atype].mdl;

        if(!mdlname || !*mdlname) return NULL; // null model, bail out

        int weap = d->weapselect, ai = 0;
        bool placed = !vanitypoints && !(flags&(MDL_NORENDER|MDL_ONLYSHADOW)); // otherwise the tags aren't known yet, and asking for them would leave a guess in their place
        if(renderedweap) *renderedweap = weap;

        mdl.anim = ANIM_IDLE|ANIM_LOOP;
        mdl.flags = flags|(actors[atype].isplayer && d->lefthanded ? MDL_FLIPH : 0);
        mdl.basetime = mdl.basetime2 = 0;
        mdl.size = size;
        mdl.o = third ? d->feetpos() : camerapos(d);

        mdl.yaw = d->yaw;
        if(actors[atype].velrots)
        {
            float yawrad = mdl.yaw * RAD, cyaw = cosf(yawrad), syaw = sinf(yawrad),
                  curx =  d->vel.x * cyaw + d->vel.y * syaw, cury = -d->vel.x * syaw + d->vel.y * cyaw;
            mdl.pitch = clamp(-cury * 22.5f / max(d->speed, 1.0f), -22.5f, 22.5f);
            mdl.roll  = clamp(-curx * 22.5f / max(d->speed, 1.0f), -22.5f, 22.5f);
            if(atype == A_JANITOR && (d->hasprize || d->isfull))
            { // unsteady under the weight, much more so when it's full
                float wobble = d->isfull ? 12.f : 4.f, steps = lastmillis / (d->isfull ? 170.f : 350.f);
                mdl.pitch += wobble * sinf(steps);
                mdl.roll += wobble * cosf(steps * 0.73f);
            }
        }
        else
        {
            mdl.pitch = d->pitch;
            mdl.roll = calcroll(d);
        }

        if(d->isnotalive())
        {
            mdl.anim = ANIM_DYING|ANIM_NOPITCH;
            mdl.basetime = d->lastpain;
            if(diesrigid(d) && leavesbody(d))
            { // as its body is going to be
                mdl.anim = TUMBLEANIM;
                mdl.flags |= MDL_STILL;
            }
            else if(deathanim && A(d->actortype, abilities)&(1<<A_A_DROPKICK))
            { // has no ragdoll
                if(lastmillis - mdl.basetime >= dyingtime(d, mdlname)) mdl.anim = ANIM_DEAD|ANIM_LOOP|ANIM_NOPITCH;
            }
            else switch(deathanim)
            {
                case 0:
                    if(d->ragdoll) cleanragdoll(d);
                    return mdlname;
                case 1:
                {
                    if(d->ragdoll) cleanragdoll(d);
                    int t = lastmillis-mdl.basetime;
                    if(t < 0) return mdlname;
                    if(t >= dyingtime(d, mdlname)) mdl.anim = ANIM_DEAD|ANIM_LOOP|ANIM_NOPITCH;
                    break;
                }
                case 3: if(m_duke(gamemode, mutators))
                {
                    if(d->ragdoll) cleanragdoll(d);
                    return mdlname;
                }
                case 2: mdl.anim |= ANIM_RAGDOLL; break;
            }
        }
        else if(d->isediting()) mdl.anim = ANIM_EDIT|ANIM_LOOP;
        else
        {
            float weapscale = actors[d->actortype].weapscale;
            bool showweap = (third != 2 || firstpersoncamera) && isweap(weap) && weap < W_ALL;
            if(showweap)
            {
                mdl.basetime = d->weaptime[weap];
                int state = d->weapstate[weap], wait = d->weapwait[weap], millis = lastmillis-d->weaptime[weap];
                bool fitanim = false, streaming = false;
                switch(state)
                {
                    case W_S_SWITCH: case W_S_USE:
                    {
                        int off = min(wait / 4, 250), lastweap = d->getlastweap(m_weapon(d->actortype, gamemode, mutators));
                        if(!isweap(lastweap) || lastweap != weap)
                        {
                            if(isweap(lastweap) && millis <= off)
                            {
                                weap = lastweap;
                                if(renderedweap) *renderedweap = weap;
                                weapscale *= 1.f - (millis / float(off));
                            }
                            else if(!d->hasweap(weap, m_weapon(d->actortype, gamemode, mutators))) showweap = false;
                            else if(millis <= off * 2) weapscale *= (millis-off)/float(off);
                        }
                        mdl.anim = state == W_S_SWITCH ? ANIM_SWITCH : ANIM_USE;
                        fitanim = true;
                        break;
                    }
                    case W_S_POWER: case W_S_ZOOM:
                    {
                        mdl.anim = (weaptype[weap].anim + d->weapstate[weap])|ANIM_CLAMP;
                        break;
                    }
                    case W_S_PRIMARY: case W_S_SECONDARY:
                    {
                        if(weaptype[weap].thrown[state == W_S_SECONDARY ? 1 : 0])
                        { // held until it leaves the hand, then the next one comes back in
                            int off = wait / 2, release = W2(weap, timedelay, state == W_S_SECONDARY);
                            if(millis >= release)
                            {
                                if(millis <= off || !d->hasweap(weap, m_weapon(d->actortype, gamemode, mutators)))
                                    showweap = false;
                                else if(millis <= off * 2) weapscale *= (millis - off) / float(off);
                            }
                        }
                        streaming = weaptype[weap].stream[state == W_S_SECONDARY ? 1 : 0];
                        if(streaming)
                        {   // refires every shot, so loop with a fixed base time to keep it running across the stream
                            mdl.anim = (weaptype[weap].anim + state)|ANIM_LOOP;
                            mdl.basetime = 0;
                        }
                        else mdl.anim = (weaptype[weap].anim + state)|ANIM_CLAMP;
                        fitanim = true;
                        break;
                    }
                    case W_S_RELOAD:
                    {
                        if(!d->hasweap(weap, m_weapon(d->actortype, gamemode, mutators))) showweap = false;
                        mdl.anim = weaptype[weap].anim + state;
                        fitanim = true;
                        break;
                    }
                    case W_S_IDLE: case W_S_WAIT: default:
                    {
                        if(!d->hasweap(weap, m_weapon(d->actortype, gamemode, mutators))) showweap = false;
                        int vaulttime = d->impulsetimer(IM_T_VAULT);
                        if(vaulttime)
                        {
                            mdl.basetime = vaulttime;
                            mdl.anim = ANIM_VAULT;
                        }
                        else
                        {
                            mdl.anim = weaptype[weap].anim|ANIM_LOOP;
                            mdl.basetime = 0; // idle loops keep their phase across state changes
                        }
                        break;
                    }
                }
                if(weap == W_TRIDENT && d->getammo(weap) <= 0 && (state != W_S_SECONDARY || millis >= W2(weap, timedelay, true)))
                    showweap = false; // thrown, so not in hand until picked back up
                if(fitanim && weapanimfit && !streaming)
                {   // play the whole animation within the state, sped up when longer, then go straight to idle
                    int len = weapanimlength(d, third, mdlname, weap, mdl.anim, mdl.basetime);
                    if(len > 0)
                    {
                        if(wait > 0 && len > wait)
                        {
                            mdl.speed = len/float(wait);
                            len = wait;
                        }
                        if(millis >= len)
                        {
                            mdl.anim = weaptype[weap].anim|ANIM_LOOP;
                            mdl.basetime = 0; // same as the idle state, so the state ending doesn't restart it
                            mdl.speed = 1;
                            if(state == W_S_SWITCH || state == W_S_USE) mdl.blendtime = weapswitchblend;
                        }
                    }
                }
            }
            if(third && (mdl.anim&ANIM_IDLE) && lastmillis - d->lastpain <= playerpaintime)
            {
                mdl.basetime = d->lastpain;
                mdl.anim = ANIM_PAIN;
                mdl.speed = 1;
            }
            weapscale *= 1.f-d->emoteblend(lastmillis, G(emoteblendtime)); // put away like a switch while emoting
            if(mdlattach && showweap && weapscale > 0.0f)
            {
                const char *weapmdl = third ? weaptype[weap].vwep : weaptype[weap].hwep;
                if(weapmdl && *weapmdl)
                {
                    mdlattach[ai++] = modelattach("tag_weapon", weapmdl, mdl.anim, mdl.basetime, weapscale); // 0
                    if(placed) mdlattach[ai-1].center = d->placetag(TAG_ORIGIN);
                    if(third) mdlattach[ai-1].heldlod = &d->weapheldlod;
                }
            }
        }
        if(mdlattach)
        {
            // Used for showing vanity slots in the UI
            if(vanitypoints)
            {
                loopvk(vanitytypetags)
                    mdlattach[ai++] = modelattach(vanitytypetags[k], &d->tag[k]);
            }
            else
            {
                if(!(mdl.flags&MDL_ONLYSHADOW) && actors[d->actortype].hastags)
                {
                    if(third != 2 || firstpersoncamera)
                    {
                        mdlattach[ai++] = modelattach("tag_weapon", &d->tag[TAG_ORIGIN]); // 1
                        mdlattach[ai++] = modelattach("tag_muzzle", &d->tag[TAG_MUZZLE1]); // 2
                        mdlattach[ai++] = modelattach("tag_muzzle2", &d->tag[TAG_MUZZLE2]); // 3
                        if(weaptype[weap].eject || weaptype[weap].tape)
                        {
                            mdlattach[ai++] = modelattach("tag_eject", &d->tag[TAG_EJECT1]); // 4
                            mdlattach[ai++] = modelattach("tag_eject2", &d->tag[TAG_EJECT2]); // 5
                        }
                    }
                    if(third && actors[d->actortype].hastags > 1)
                    {
                        mdlattach[ai++] = modelattach("tag_camera", &d->tag[TAG_CAMERA]); // 6
                        mdlattach[ai++] = modelattach("tag_crown", &d->tag[TAG_CROWN]); // 7
                        mdlattach[ai++] = modelattach("tag_torso", &d->tag[TAG_TORSO]); // 8
                        mdlattach[ai++] = modelattach("tag_waist", &d->tag[TAG_WAIST]); // 9
                        mdlattach[ai++] = modelattach("tag_ljet", &d->tag[TAG_JET_LEFT]); // 10
                        mdlattach[ai++] = modelattach("tag_rjet", &d->tag[TAG_JET_RIGHT]); // 11
                        mdlattach[ai++] = modelattach("tag_bjet", &d->tag[TAG_JET_BACK]); // 12
                        mdlattach[ai++] = modelattach("tag_ltoe", &d->tag[TAG_TOE_LEFT]); // 13
                        mdlattach[ai++] = modelattach("tag_rtoe", &d->tag[TAG_TOE_RIGHT]); // 14
                    }
                    else if(third) mdlattach[ai++] = modelattach("tag_bjet", &d->tag[TAG_JET_BACK]); // 6
                }
            }

            if(third)
            {
                int count = 0, head = vanitybuild(d), found[VANITYMAX] = {0};
                bool check = vanitycheck(d), worn[VANITYMAX] = {false};
                if(d->look.gen != vanitygen) d->look.reset(vanitygen);
                loopvk(d->vitems) if(vanities.inrange(d->vitems[k])) worn[vanities[d->vitems[k]].type] = true;
                loopk(VANITYMAX) if(!worn[k]) d->look.parts[k] = d->look.old[k] = NULL;
                loopvk(d->vitems) if(vanities.inrange(d->vitems[k]))
                {
                    if(vanities[d->vitems[k]].type ? !check : !actors[d->actortype].hashead) continue;
                    if(found[vanities[d->vitems[k]].type]) continue;
                    if(vanities[d->vitems[k]].cond&1 && third == 2) continue;
                    if(vanities[d->vitems[k]].cond&2 && d->headless) continue;
                    const char *old = NULL, *file = vanitylook(d, d->vitems[k], head, old);
                    if(file)
                    {
                        const vec *center = placed ? d->placetag(vanities[d->vitems[k]].place) : NULL;
                        mdlattach[ai++] = modelattach(vanities[d->vitems[k]].tag, file);
                        mdlattach[ai-1].center = center;
                        mdlattach[ai-1].heldlod = &d->vanityheldlods[0][vanities[d->vitems[k]].type];
                        mdlattach[ai-1].noflip = d->look.partnoflip[vanities[d->vitems[k]].type];
                        if(old)
                        {
                            mdlattach[ai++] = modelattach(vanities[d->vitems[k]].tag, old);
                            mdlattach[ai-1].center = center;
                            mdlattach[ai-1].heldlod = &d->vanityheldlods[1][vanities[d->vitems[k]].type];
                            mdlattach[ai-1].noflip = d->look.oldnoflip[vanities[d->vitems[k]].type];
                        }
                        found[vanities[d->vitems[k]].type]++;
                        if(++count >= VANITYMAX) break;
                    }
                }
            }
        }
        switch(third)
        {
            case 0:
            {
                if(!firstpersoncamera && gs_playing(gamestate) && firstpersonsway)
                    calchwepsway(d, mdl);

                int slidetime = d->impulsetimer(IM_T_SLIDE);
                if(slidetime != 0 && firstpersonslidetime && firstpersonslideroll != 0)
                {
                    int dur = min(impulseslidelen/2, firstpersonslidetime), millis = lastmillis - slidetime;
                    float amt = 1;
                    if(millis > dur)
                    {
                        int off = impulseslidelen-millis;
                        if(off < dur) amt = off/float(dur);
                    }
                    else amt = millis/float(dur);
                    mdl.roll = firstpersonslideroll*amt*d->handside();
                }
                break;
            }
            case 1:
            {
                if(d == focus && d == player1 && thirdpersonview(true, d) && !d->emotebusy(lastmillis, G(emoteblendtime)))
                    vectoyawpitch(vec(worldpos).sub(d->headpos()).normalize(), mdl.yaw, mdl.pitch);
                break;
            }
            case 2:
            {
                if(firstpersoncamera) break;
                if(firstpersonbodydist) mdl.o.sub(vec(mdl.yaw*RAD, 0.f).mul(firstpersonbodydist));
                if(firstpersonbodyoffset) mdl.o.sub(vec(mdl.yaw*RAD, 0.f).mul(firstpersonspineoffset*firstpersonbodyoffset));
                if(firstpersonbodyside) mdl.o.sub(vec(mdl.yaw*RAD, 0.f).rotate_around_z(90*RAD).mul(firstpersonbodyside*d->handside()));
                if(firstpersonbodypitchadjust && mdl.pitch < 0) mdl.o.sub(vec(mdl.yaw*RAD, 0.f).mul(d->radius*(0-mdl.pitch)/90.f*firstpersonbodypitchadjust));
                if(firstpersonbodypitch) mdl.pitch = mdl.pitch*firstpersonbodypitch;
                if(d->zradius != d->height && d->physstate < PHYS_SLOPE && !physics::laddercheck(d) && !physics::liquidcheck(d) && !physics::sticktospecial(d))
                    mdl.o.z -= d->zradius - d->height;
                break;
            }
        }
        if(animoverride && (m_edit(gamemode) ? (animtargets >= (d == focus ? 0 : 1)) : d == focus))
        {
            mdl.anim = (animoverride < 0 ? ANIM_ALL : animoverride)|ANIM_LOOP;
            mdl.basetime = 0;
            mdl.speed = 1;
        }
        else if(d == previewent && previewanim >= 0)
        {   // a set pose, either looping or held at a time into the animation
            int anim = previewanim|(previewanimtime >= 0 ? ANIM_SETTIME : ANIM_LOOP);
            mdl.anim = anim|(anim<<ANIM_SECONDARY); // both parts, so the idle legs don't take over
            mdl.basetime = mdl.basetime2 = previewanimtime >= 0 ? previewanimtime : previewanimoffset;
            mdl.speed = previewanimspeed;
            mdl.blendtime = previewanimblend;
        }
        else if(d->isalive() && d->dropkick)
        { // the kick plays from the wind-up on and holds its last frame, lying on the floor
            bool rise = d->dropkick == DROPKICK_RISE;
            int anim = (rise ? ANIM_GETUP : ANIM_DROPKICK)|ANIM_CLAMP|ANIM_NOPITCH;
            mdl.anim = anim|((anim&((1<<ANIM_SECONDARY)-1))<<ANIM_SECONDARY);
            mdl.basetime = mdl.basetime2 = rise ? d->dropkickmillis : d->dropkickstart;
            mdl.speed = 1;
        }
        else if((third || firstpersoncamera) && d->emoting(lastmillis))
        {
            int anim = (EMOTE_ANIM+d->emote)|ANIM_CLAMP;
            mdl.anim = anim|(anim<<ANIM_SECONDARY);
            mdl.basetime = mdl.basetime2 = d->emotetime;
            mdl.speed = 1;
            mdl.blendtime = G(emoteblendtime);
        }
        else if(third || firstpersoncamera)
        {
            if(d->emotebusy(lastmillis, G(emoteblendtime))) mdl.blendtime = G(emoteblendtime);
            if(allowmove(d))
            {
                // Test if the player is actually moving at a meaningful speed. This may not be the case if the player is running against a wall or another obstacle.
                bool moving = fabsf(d->vel.x) > 5.0f || fabsf(d->vel.y) > 5.0f, turning = fabsf(d->rotvel.x) >= playerrotthresh * (d->crouching() ? 0.5f : 1.f);
                int vaulttime = d->impulsetimer(IM_T_VAULT), dashtime = d->impulsetimer(IM_T_DASH), slidetime = d->impulsetimer(IM_T_SLIDE), parkourtime = d->impulsetimer(IM_T_WALLRUN),
                    impulsetime = d->impulse[IM_TYPE] >= 0 && d->impulse[IM_TYPE] < IM_MAX ? d->impulsetime[d->impulse[IM_TYPE]] : 0;

                if(physics::liquidcheck(d, 0.1f) && d->physstate <= PHYS_FALL)
                {
                    if(d->crouching())
                    {
                        if((moving && d->strafe) || turning)
                            mdl.anim |= ((d->strafe > 0 || (turning && d->rotvel.x > 0) ? ANIM_CRAWL_LEFT : ANIM_CRAWL_RIGHT)|ANIM_LOOP)<<ANIM_SECONDARY;
                        else if(moving && d->move > 0) mdl.anim |= (ANIM_CRAWL_FORWARD|ANIM_LOOP)<<ANIM_SECONDARY;
                        else if(moving && d->move < 0) mdl.anim |= (ANIM_CRAWL_BACKWARD|ANIM_LOOP)<<ANIM_SECONDARY;
                        else mdl.anim |= (ANIM_CROUCH|ANIM_LOOP)<<ANIM_SECONDARY;
                    }
                    else mdl.anim |= ((d->move || d->strafe ? int(ANIM_SWIM) : int(ANIM_SINK))|ANIM_LOOP)<<ANIM_SECONDARY;
                }
                else if(vaulttime)
                {
                    mdl.basetime2 = vaulttime;
                    mdl.anim |= ANIM_VAULT<<ANIM_SECONDARY;
                }
                else if(parkourtime)
                {
                    mdl.basetime2 = parkourtime;
                    mdl.anim |= ((d->turnside > 0 ? ANIM_PARKOUR_LEFT : (d->turnside < 0 ? ANIM_PARKOUR_RIGHT : ANIM_PARKOUR_UP))|ANIM_LOOP)<<ANIM_SECONDARY;
                }
                else if(d->physstate == PHYS_FALL && !physics::laddercheck(d) && impulsetime && lastmillis - impulsetime <= 1000)
                {
                    mdl.basetime2 = impulsetime;
                    if(d->impulse[IM_TYPE] == IM_T_KICK || d->impulse[IM_TYPE] == IM_T_GRAB) mdl.anim |= ANIM_PARKOUR_JUMP<<ANIM_SECONDARY;
                    else if(d->action[AC_SPECIAL] || d->impulse[IM_TYPE] == IM_T_POUND)
                    {
                        mdl.basetime2 = d->weaptime[W_MELEE];
                        mdl.anim |= ANIM_FLYKICK<<ANIM_SECONDARY;
                    }
                    else if(moving && d->strafe) mdl.anim |= (d->strafe > 0 ? ANIM_BOOST_LEFT : ANIM_BOOST_RIGHT)<<ANIM_SECONDARY;
                    else if(moving && d->move > 0) mdl.anim |= ANIM_BOOST_FORWARD<<ANIM_SECONDARY;
                    else if(moving && d->move < 0) mdl.anim |= ANIM_BOOST_BACKWARD<<ANIM_SECONDARY;
                    else mdl.anim |= ANIM_BOOST_UP<<ANIM_SECONDARY;
                }
                else if(d->physstate == PHYS_FALL && !physics::laddercheck(d) && d->airtime(lastmillis) >= 50)
                {
                    mdl.basetime2 = max(d->airmillis, d->impulsetime[IM_T_JUMP]);
                    if(d->action[AC_SPECIAL] || d->impulse[IM_TYPE] == IM_T_POUND)
                    {
                        mdl.anim |= ANIM_FLYKICK<<ANIM_SECONDARY;
                        mdl.basetime2 = d->weaptime[W_MELEE];
                    }
                    else if(d->crouching())
                    {
                        if((moving && d->strafe) || turning)
                            mdl.anim |= (d->strafe > 0 || (turning && d->rotvel.x > 0) ? ANIM_CROUCH_JUMP_LEFT : ANIM_CROUCH_JUMP_RIGHT)<<ANIM_SECONDARY;
                        else if(moving && d->move > 0) mdl.anim |= ANIM_CROUCH_JUMP_FORWARD<<ANIM_SECONDARY;
                        else if(moving && d->move < 0) mdl.anim |= ANIM_CROUCH_JUMP_BACKWARD<<ANIM_SECONDARY;
                        else mdl.anim |= ANIM_CROUCH_JUMP<<ANIM_SECONDARY;
                    }
                    else if(moving && d->strafe) mdl.anim |= (d->strafe > 0 ? ANIM_JUMP_LEFT : ANIM_JUMP_RIGHT)<<ANIM_SECONDARY;
                    else if(moving && d->move > 0) mdl.anim |= ANIM_JUMP_FORWARD<<ANIM_SECONDARY;
                    else if(moving && d->move < 0) mdl.anim |= ANIM_JUMP_BACKWARD<<ANIM_SECONDARY;
                    else mdl.anim |= ANIM_JUMP<<ANIM_SECONDARY;
                    if(!mdl.basetime2) mdl.anim |= ANIM_END<<ANIM_SECONDARY;
                }
                else if(dashtime)
                {
                    mdl.basetime2 = dashtime;
                    if(d->strafe) mdl.anim |= (d->strafe > 0 ? ANIM_BOOST_LEFT : ANIM_BOOST_RIGHT)<<ANIM_SECONDARY;
                    else if(d->move > 0) mdl.anim |= ANIM_BOOST_FORWARD<<ANIM_SECONDARY;
                    else if(d->move < 0) mdl.anim |= ANIM_BOOST_BACKWARD<<ANIM_SECONDARY;
                    else mdl.anim |= ANIM_BOOST_UP<<ANIM_SECONDARY;
                }
                else if(slidetime)
                {
                    mdl.basetime2 = slidetime;
                    mdl.anim |= (ANIM_POWERSLIDE|ANIM_LOOP)<<ANIM_SECONDARY;
                }
                else if(d->crouching())
                {
                    if((moving && d->strafe) || turning)
                        mdl.anim |= ((d->strafe > 0 || (turning && d->rotvel.x > 0) ? ANIM_CRAWL_LEFT : ANIM_CRAWL_RIGHT)|ANIM_LOOP)<<ANIM_SECONDARY;
                    else if(moving && d->move > 0) mdl.anim |= (ANIM_CRAWL_FORWARD|ANIM_LOOP)<<ANIM_SECONDARY;
                    else if(moving && d->move < 0) mdl.anim |= (ANIM_CRAWL_BACKWARD|ANIM_LOOP)<<ANIM_SECONDARY;
                    else mdl.anim |= (ANIM_CROUCH|ANIM_LOOP)<<ANIM_SECONDARY;
                }
                else if(d->running())
                {
                    if(moving && d->sprinting(false)) mdl.anim |= (ANIM_SPRINT|ANIM_LOOP)<<ANIM_SECONDARY;
                    else if((moving && d->strafe) || turning)
                        mdl.anim |= ((d->strafe > 0 || (turning && d->rotvel.x > 0) ? ANIM_RUN_LEFT : ANIM_RUN_RIGHT)|ANIM_LOOP)<<ANIM_SECONDARY;
                    else if(moving && d->move > 0) mdl.anim |= (ANIM_RUN_FORWARD|ANIM_LOOP)<<ANIM_SECONDARY;
                    else if(moving && d->move < 0) mdl.anim |= (ANIM_RUN_BACKWARD|ANIM_LOOP)<<ANIM_SECONDARY;
                }
                else if((moving && d->strafe) || turning)
                    mdl.anim |= ((d->strafe > 0 || (turning && d->rotvel.x > 0) ? ANIM_WALK_LEFT : ANIM_WALK_RIGHT)|ANIM_LOOP)<<ANIM_SECONDARY;
                else if(moving && d->move > 0) mdl.anim |= (ANIM_WALK_FORWARD|ANIM_LOOP)<<ANIM_SECONDARY;
                else if(moving && d->move < 0) mdl.anim |= (ANIM_WALK_BACKWARD|ANIM_LOOP)<<ANIM_SECONDARY;
            }

            if((mdl.anim>>ANIM_SECONDARY)&ANIM_INDEX) switch(mdl.anim&ANIM_INDEX)
            {
                case ANIM_IDLE: case ANIM_CLAW: case ANIM_PISTOL: case ANIM_SWORD:
                case ANIM_SHOTGUN: case ANIM_SMG: case ANIM_FLAMER: case ANIM_PLASMA: case ANIM_ZAPPER:
                case ANIM_RIFLE: case ANIM_CORRODER: case ANIM_TRIDENT: case ANIM_GRENADE: case ANIM_MINE: case ANIM_ROCKET:
                {
                    mdl.anim = (mdl.anim>>ANIM_SECONDARY) | ((mdl.anim&((1<<ANIM_SECONDARY)-1))<<ANIM_SECONDARY);
                    swap(mdl.basetime, mdl.basetime2);
                    break;
                }
                default: break;
            }
        }
        if(third == 1 && testanims && d == focus) mdl.yaw = 0;
        if(!((mdl.anim>>ANIM_SECONDARY)&ANIM_INDEX)) mdl.anim |= (ANIM_IDLE|ANIM_LOOP)<<ANIM_SECONDARY;
        if(mdl.flags&MDL_FLIPH) mdl.anim = swapsideanims(mdl.anim);
        if(mdlattach && mdlattach[0].tag) mdl.attached = mdlattach;
        return mdlname;
    }

    void mixerreset()
    {
        projs::removelooks();
        loopvrev(mixers) mixers.remove(i);
    }
    ICOMMAND(0, resetmixer, "", (), mixerreset());

    int mixerfind(const char *id)
    {
        loopv(mixers) if(!strcmp(mixers[i].id, id)) return i;
        return -1;
    }
    ICOMMAND(0, findmixer, "s", (char *s), intret(mixerfind(s)));

    // mixers used to come in variants, those names still find the mixer they were a variant of
    int mixerresolve(const char *id)
    {
        int n = mixerfind(id);
        if(n >= 0) return n;

        static const char * const variants[] = { "trisoft", "soft", "tri" };
        size_t len = strlen(id);
        loopi(sizeof(variants)/sizeof(variants[0]))
        {
            size_t vlen = strlen(variants[i]);
            if(len <= vlen || strcmp(id + len - vlen, variants[i])) continue;
            string base;
            copystring(base, id, len - vlen + 1);
            return mixerfind(base);
        }
        return -1;
    }

    int mixeritem(const char *id, const char *name, const char *tpname, const char *fpname)
    {
        if(!id || !*id || !name || !*name || !tpname || !*tpname || mixerfind(id) >= 0) return -1;

        mixer &m = mixers.add();
        m.setnames(id, name, tpname, fpname);

        return mixers.length() - 1;
    }
    ICOMMAND(0, addmixer, "ssss", (char *d, char *n, char *tp, char *fp), intret(mixeritem(d, n, tp, fp)));

    void mixerinfo(int id, int value)
    {
        if(id < 0) intret(mixers.length());
        else if(value < 0) intret(4);
        else if(mixers.inrange(id)) switch(value)
        {
            case 0: result(mixers[id].id); break;
            case 1: result(mixers[id].name); break;
            case 2: result(mixers[id].loadtex(false) ? mixers[id].tptex->name : ""); break;
            case 3: result(mixers[id].loadtex(true) ? mixers[id].fptex->name : ""); break;
            default: break;
        }
    }
    ICOMMAND(0, getmixer, "bb", (int *t, int *v), mixerinfo(*t, *v));

    static int playermixer(gameent *d)
    {
        return actors[clamp(d->actortype, 0, A_MAX - 1)].isplayer ? mixerresolve(d->mixer) : -1;
    }

    void getplayermixer(gameent *d, modelstate &mdl, int third)
    {
        int playermix = playermixer(d);
        if(mixers.inrange(playermix)) mdl.mixer = mixers[playermix].loadtex(third == 0);
    }

    // whole: with what is about to come off as well
    void copylook(gameent *d, copiedlook &look, bool whole)
    {
        const actor &a = actors[clamp(d->actortype, 0, A_MAX - 1)];
        look.mdl = thirdmodel(d);
        look.size = d->curscale;
        look.actortype = d->actortype;
        look.mirrored = a.isplayer && d->lefthanded;
        look.headless = d->headless;
        look.mixer = playermixer(d);

        modelstate mdl;
        getplayermaterials(d, mdl);
        loopi(MAXMDLMATERIALS) look.material[i] = mdl.material[i];
        look.matbright = mdl.matbright;

        int head = vanitybuild(d);
        bool found[VANITYMAX] = {false}, drawn = d->look.gen == vanitygen;
        look.numworn = 0;
        loopv(d->vitems)
        {
            if(!vanities.inrange(d->vitems[i])) continue;
            int n = d->vitems[i], type = vanities[n].type;
            if(found[type] || (!type && !a.hashead) || (look.headless && !whole && vanities[n].cond&2)) continue;
            found[type] = true;
            bool shown = drawn && d->look.parts[type]; // what it was last drawn with, which needs no name worked out
            const char *file = shown ? d->look.parts[type] : vanityfname(d, n, head);
            if(!file) continue;
            copiedlook::part &p = look.worn[look.numworn++];
            p.head = !type;
            p.heldlod = d->vanityheldlods[0][type];
            p.tag = vanities[n].tag;
            p.mdl = file;
            p.loose = vanities[n].cond&6 ? vanityfname(d, n, head, true) : NULL;
            p.vanity = n;
            p.noflip = shown ? d->look.partnoflip[type] : !vanityflips(n);
        }
    }

    void setlook(const copiedlook &look, modelstate &mdl)
    {
        if(mixers.inrange(look.mixer)) mdl.mixer = mixers[look.mixer].loadtex(false);
        loopi(MAXMDLMATERIALS) mdl.material[i] = look.material[i];
        mdl.matbright = look.matbright;
    }

    // the pulse of the streak a player shows and how far across it has swept, -1 when there isn't one, as their model and blip show it
    int playerstreak(gameent *d, float &progress)
    {
        int pulse = -1;
        progress = 0;
        if(regenstreak && regentime && d->lastregen)
        {
            int regenoffset = lastmillis - d->lastregen, regenscaled = int(ceilf(regentime * regenstreaktime));
            if(regenoffset <= regenscaled)
            {
                pulse = d->lastbuff ? PULSE_BUFF : PULSE_REGEN; // a buff regenerates health too
                progress = regenoffset / float(regenscaled);
                if(d->lastregenamt < 0)
                {   // decay sweeps back the other way
                    pulse = PULSE_HIT;
                    progress = 1.0f - progress;
                }
            }
        }
        else if(spawnstreak)
        {
            float fade = d->isalive() ? protectfade(d) : spawnfade(d);
            if(fade < 1.0f)
            {
                pulse = d->isalive() ? PULSE_BUFF : PULSE_HIT;
                progress = fade;
            }
        }
        if(pulse < 0 && buffstreak && d->lastbuff && d->isalive())
        {   // a shield sweeping again and again while buffed, in the gaps between the other streaks
            int buffoffset = (lastmillis - d->lastbuff) % (buffstreaktime * 2);
            if(buffoffset >= 0 && buffoffset < buffstreaktime)
            {
                pulse = PULSE_BUFF;
                progress = buffoffset / float(buffstreaktime);
            }
        }
        return pulse;
    }

    void getplayerstreak(gameent *d, modelstate &mdl, int third)
    {
        int pulse = -1;
        float progress = 0;
        if(d == previewent && previewfade < 1)
        {   // materialise like a spawn
            pulse = PULSE_BUFF;
            progress = previewfade;
        }
        else pulse = playerstreak(d, progress);
        if(pulse < 0) return;

        vec colour = vec::fromcolor(pulsehexcol(d, pulse));
        if(d != focus && d != previewent) setstreak(mdl, colour, progress, playerstreakbright, playerstreaksharp, playerstreakglow);
        else if(third != 1 && d == focus) setstreak(mdl, colour, progress, firstpersonstreakbright, firstpersonstreaksharp, firstpersonstreakglow);
        else setstreak(mdl, colour, progress, thirdpersonstreakbright, thirdpersonstreaksharp, thirdpersonstreakglow);
    }

    vec damagecolour(gameent *d, const vec &colour, int mask, int time)
    {
        vec accumcolor = colour;

        if(mask && (d != focus || mask&2))
        {
            int dmgtime = min(time, damagemergetime);

            loopv(damagemerges)
            {
                damagemerge &m = damagemerges[i];
                if(m.to != d || m.amt <= 0) continue;
                if(m.to != focus && (m.from == focus ? !(mask&1) : !(mask&4))) continue;

                int offset = totalmillis - m.millis;
                if(offset >= m.delay + dmgtime) continue;

                vec curcolor;
                switch(m.type)
                {
                    case damagemerge::BURN: curcolor = pulsecolour(m.to, PULSE_BURN, 50); break;
                    case damagemerge::BLEED: curcolor = pulsecolour(m.to, PULSE_BLEED, 50); break;
                    case damagemerge::SHOCK: curcolor = pulsecolour(m.to, PULSE_SHOCK, 50); break;
                    case damagemerge::CORRODE: curcolor = pulsecolour(m.to, PULSE_CORRODE, 50); break;
                    default: curcolor = pulsecolour(m.to, PULSE_HIT, 50); break;
                }

                float amt = offset > damagemergedelay ? 1.0f - ((offset - damagemergedelay) / float(dmgtime)) : offset / float(damagemergedelay);
                accumcolor.mul(1.0f - amt).add(curcolor.mul(amt));
            }
        }

        return accumcolor;
    }

    void setaura(modelstate &mdl, const vec &o, const vec &colour, bool ontop, float blend)
    {
        if(drawtex != DRAWTEX_NONE) return;

        float alpha = clamp(hud::radardepth(o, auradist), 0.0f, 1.0f) * mdl.color.a * (1 - mdl.vanish) * blend;
        if(alpha <= 0) return;

        mdl.aura = vec4(colour, alpha);
        if(ontop) mdl.flags |= MDL_AURA_TOP;
    }

    bool auraallow(const vec &o, gameent *d, bool firstperson)
    {
        if(!aurasurf.check()) return false;
        if(d == focus) return !inzoom() && playerauras&(firstperson ? 2 : 1);
        if(!(playerauras&4)) return false;

        vec dir(0, 0, 0);
        float dist = -1;
        if(!client::radarallow(o, d, dir, dist, false)) return false;
        if(dist > auradist) return false;

        return true;
    }

    void setrimlight(modelstate &mdl, const vec &colour, float bright, float sharp, float glow, float blend)
    {
        if(drawtex != DRAWTEX_NONE || bright <= 0 || mdl.color.a*blend <= 0) return;

        mdl.rimlight = vec4(colour, mdl.color.a*blend);
        mdl.rimparams = vec(bright, sharp, glow);
    }

    // a line of light swept across the model from the viewer's left as progress goes from 0 to 1, whatever the rim light settings
    void setstreak(modelstate &mdl, const vec &colour, float progress, float bright, float sharp, float glow)
    {
        if(bright <= 0) return;
        mdl.streak = vec4(colour, bright);
        mdl.streakprogress = clamp(progress, 0.0f, 1.0f);
        mdl.streakshape = vec2(sharp, glow);
    }

    // how far across an objective's streak has swept, sweeping once from start or, while repeat holds, again after a pause as long as the sweep, -1 when it isn't
    float affinitystreak(int start, bool repeat)
    {
        if(!start || affinitystreakbright <= 0) return -1;
        int millis = lastmillis - start;
        if(millis < 0) return -1;
        if(repeat) millis %= affinitystreaktime*2;
        if(millis >= affinitystreaktime) return -1;
        return millis/float(affinitystreaktime);
    }

    void setaffinitystreak(modelstate &mdl, const vec &colour, int start, bool repeat)
    {
        float progress = affinitystreak(start, repeat);
        if(progress >= 0) setstreak(mdl, colour, progress, affinitystreakbright, affinitystreaksharp, affinitystreakglow);
    }

    static void addaffinityring(const vec &o, float radius, float height, const vec &colour, float blend)
    {
        addarea(o, radius, height, vec(colour).mul(affinityringbright), blend, affinityringedge, affinityringfill, affinityringfillblend, affinityringdarken, affinityringslopeat, affinityringslopecut, affinityringwallband, affinityringwallfill);
    }

    static bool insideaffinityring(const vec &p, const vec &o, float radius, float height)
    {
        vec dir = vec(p).sub(o);
        if(height > 0) return fabs(dir.z) <= height && dir.magnitude2() <= radius;
        return dir.magnitude() <= radius;
    }

    static float affinityringfade(const vec &o, float radius, float fadeat, float fadecut)
    {
        float dist = max(camera1->o.dist(o) - radius, 0.0f);
        if(dist <= fadeat) return 1;
        if(dist >= fadecut || fadecut <= fadeat) return 0;
        return 1 - (dist - fadeat)/(fadecut - fadeat);
    }

    // an objective's own ring and the ring of where it buffs, painted where their edges meet the world, measured from a player's feet;
    // a radius of 0 has no ring, a height of 0 is a sphere, a buff team of 0 isn't buffing anyone and a buff radius of 0 buffs anywhere;
    // a buff ring is only shown to the team it buffs
    void addaffinityrings(int team, const vec &colour, const vec &o, float radius, float height, int buffteam, const vec &buffo, float buffradius, float buffheight)
    {
        if(!affinityrings || !focus) return;
        int viewteam = viewer()->team;
        float teamblend = m_team(gamemode, mutators) && team && team != viewteam ? affinityringenemyblend : 1.0f;
        if(buffteam != viewteam && !viewall()) buffteam = 0;

        bool buffing = false;
        if(buffteam)
        {
            gameent *d;
            int numdyns = numdynents();
            loopi(numdyns) if((d = (gameent *)iterdynents(i)) && d->isalive() && d->team == buffteam && d->lastbuff)
            {
                if(buffradius > 0 && !insideaffinityring(d->feetpos(), buffo, buffradius, buffheight)) continue;
                buffing = true;
                break;
            }
        }
        vec buffcolour = buffing ? pulsecolour(PULSE_BUFF, affinityringshift) : vec::fromcolor(pulsecols[PULSE_BUFF][0]);

        if(radius > 0)
        {
            bool merge = buffteam && (buffradius <= 0 || (fabs(radius - buffradius) <= 4 && o.dist(buffo) <= 4 && (height > 0) == (buffheight > 0)));
            float blend = affinityringblend*teamblend*affinityringfade(o, radius, affinityringfadeat, affinityringfadecut);
            addaffinityring(o, radius, height, merge && buffing ? buffcolour : colour, blend);
            if(merge) return;
        }
        if(buffteam && buffradius > 0)
        {
            float pulse = affinityringpulse ? 1 - affinityringpulsedepth*(0.5f - 0.5f*cosf(2*M_PI*(lastmillis%affinityringpulse)/float(affinityringpulse))) : 1.0f;
            float blend = affinityringbuffblend*pulse*(buffing ? 1.0f : affinityringidleblend)*affinityringfade(buffo, buffradius, affinityringbufffadeat, affinityringbufffadecut);
            addaffinityring(buffo, buffradius, buffheight, buffcolour, blend);
        }
    }

    // a ring around a player carrying objectives, in their colours, shifting from one to the next when there's more than one
    void addaffinitycarrier(gameent *d, const vec *colours, int n)
    {
        if(!affinityrings || !focus || !d || !d->isalive() || n <= 0) return;
        int step = lastmillis/affinityringcarrycycle;
        vec colour = colours[step%n];
        if(n > 1) colour.lerp(colours[(step+1)%n], (lastmillis%affinityringcarrycycle)/float(affinityringcarrycycle));
        vec o = d->feetpos();
        float radius = m_bomber(gamemode) ? bomberarea : capturearea;
        float teamblend = m_team(gamemode, mutators) && d->team && d->team != viewer()->team ? affinityringenemyblend : 1.0f;
        addaffinityring(o, radius, 0, colour, affinityringblend*teamblend*affinityringfade(o, radius, affinityringfadeat, affinityringfadecut));
    }

    bool rimlightallow(const vec &o, gameent *d, bool firstperson)
    {
        if(!rimlights) return false;
        if(d == focus) return !inzoom() && (firstperson ? firstpersonrimbright : thirdpersonrimbright) > 0;
        if(playerrimbright <= 0) return false;

        vec dir(0, 0, 0);
        float dist = -1;
        return client::radarallow(o, d, dir, dist, false, false); // seen at any distance, unlike the radar
    }

    void renderplayer(gameent *d, int third, float size, int flags = 0, const vec4 &color = vec4(1, 1, 1, 1), bool vanitypoints = false)
    {
        float shown = d != previewent ? shownfade(d) : 1.0f;
        if(d->isspectator() || (!d->isalive() && (color.a <= 0 || shown <= 0)) || d->obliterated || d->brokenup || d->leftbody) return;

        modelstate mdl;
        modelattach mdlattach[VANITYMAX + ATTACHMENTMAX];
        dynent *e = third ? (third != 2 ? (dynent *)d : (dynent *)&bodymodel) : (dynent *)&avatarmodel;
        int weap = -1;
        const char *mdlname = getplayerstate(d, mdl, third, size, flags, mdlattach, vanitypoints, &weap);
        if(!mdlname || !*mdlname) return;

        mdl.color = color;
        mdl.vanish = 1 - shown;
        mdl.materialise = true;
        getplayermixer(d, mdl, third);
        getplayermaterials(d, mdl, weap);
        getplayerstreak(d, mdl, third);

        if(actors[d->actortype].mdlflags > 0) mdl.flags |= actors[d->actortype].mdlflags;
        if(d == focus) mdl.flags |= MDL_NOLOD; // the one being looked at, usually from close enough to see a change of detail

        if(DRAWTEX_GAME&(1<<drawtex))
        {
            if(d != focus && !d->ai)
            {   // too few pixels of one that's mostly dissolved would pass a query
                if(!(mdl.anim&ANIM_RAGDOLL)) mdl.flags |= MDL_CULL_VFC | MDL_CULL_OCCLUDED | ((drawtex && !isoqstate()) || mdl.vanish > 0 ? 0 : MDL_CULL_QUERY);
            }

            if(d != focus || (d != player1 ? fullbrightfocus&1 : fullbrightfocus&2)) mdl.flags |= MDL_FULLBRIGHT;

            if((d != focus && playershadow < 2) || playershadow < 1 || (d == focus && d->isediting()) || (camera1->o.squaredist(d->o) > playershadowdist*playershadowdist))
                mdl.flags |= MDL_NOSHADOW;
        }

        if(!(flags&MDL_NORENDER) && auraallow(camera1->o, d, third != 1))
        {
            gameent *v = viewer();
            bool ontop = d == focus || d->ishighlight(v) || viewall() || (m_team(gamemode, mutators) && v->team == d->team);
            setaura(mdl, d->center(), damagecolour(d, vec::fromcolor(getcolour(d, playerauratone, playerauratonelevel, playerauratonemix)), playerauradamage, playerauradamagetime), ontop, client::radarfade(d));
        }

        if(!(flags&MDL_NORENDER) && rimlightallow(camera1->o, d, third != 1))
        {
            vec rimcolour = damagecolour(d, vec::fromcolor(getcolour(d, playerrimlighttone, playerrimlighttonelevel, playerrimlighttonemix)), playerrimlightdamage, playerrimlightdamagetime);
            if(d != focus) setrimlight(mdl, rimcolour, playerrimbright, playerrimsharp, playerrimglow, client::radarfade(d));
            else if(third != 1) setrimlight(mdl, rimcolour, firstpersonrimbright, firstpersonrimsharp, firstpersonrimglow);
            else setrimlight(mdl, rimcolour, thirdpersonrimbright, thirdpersonrimsharp, thirdpersonrimglow);
        }

        if(worm::is(d)) worm::render(d, mdl);
        rendermodel(mdlname, mdl, e);
    }

    // gives an enemy that has no way to fall over a body that starts exactly as it's drawn, returning whether its model was there to do so
    bool tumblebody(gameent *d)
    {
        const char *mdlname = thirdmodel(d);
        if(modelready(mdlname) <= 0) return false;
        modelstate mdl;
        getplayerstate(d, mdl, 1, d->curscale, 0);
        return rigidragdoll(d, mdlname, mdl);
    }

    // how a body someone left behind lies, returning whether there is one
    static bool getbodystate(projent &proj, modelstate &mdl)
    {
        bool posed = proj.value >= 0;
        if(!proj.look || !proj.look->mdl || (!posed && !proj.ragdoll)) return false; // without its ragdoll it would stand up and fall again

        mdl.anim = posed && lastmillis - proj.spawntime >= proj.value ? ANIM_DEAD|ANIM_LOOP|ANIM_NOPITCH : ANIM_DYING|ANIM_NOPITCH;
        if(!posed) mdl.anim |= ANIM_RAGDOLL;
        mdl.anim |= (ANIM_IDLE|ANIM_LOOP)<<ANIM_SECONDARY;
        if(proj.tumbles)
        {
            mdl.anim = TUMBLEANIM;
            mdl.flags |= MDL_STILL;
        }
        mdl.basetime = proj.spawntime;
        mdl.o = proj.feetpos();
        mdl.yaw = proj.yaw;
        mdl.pitch = proj.pitch;
        mdl.size = proj.look->size;
        if(proj.look->mirrored) mdl.flags |= MDL_FLIPH;
        return true;
    }

    // drawn as they were when it was still theirs
    void renderbody(projent &proj)
    {
        float shown = bodyshown(proj.lifetime);
        modelstate mdl;
        if(shown <= 0 || !getbodystate(proj, mdl)) return;

        copiedlook &look = *proj.look;
        mdl.vanish = 1 - shown;
        mdl.materialise = true;
        mdl.flags |= MDL_CULL_VFC|MDL_CULL_OCCLUDED;
        if(fullbrightfocus&1) mdl.flags |= MDL_FULLBRIGHT;
        if(playershadow < 2 || camera1->o.squaredist(proj.o) > playershadowdist*playershadowdist) mdl.flags |= MDL_NOSHADOW;
        mdl.flags |= actors[look.actortype].mdlflags;
        setlook(look, mdl);

        modelattach worn[VANITYMAX + 1];
        int count = 0;
        bool shownear = vanitymodels && proj.o.squaredist(camera1->o) <= vanitymaxdist*vanitymaxdist;
        loopi(look.numworn)
        {
            copiedlook::part &p = look.worn[i];
            if(!p.head && !shownear) continue;
            modelattach &a = worn[count++];
            a = modelattach(p.tag, p.mdl);
            a.noflip = p.noflip;
            a.heldlod = &p.heldlod;
        }
        if(count) mdl.attached = worn;

        rendermodel(look.mdl, mdl, &proj);
    }

    void rendercheck(gameent *d, bool third)
    {
        if(d->obliterated || d->brokenup) return;
        dynent *body = d;
        if(d->leftbody && !(body = projs::findbody(d))) return;

        float blend = opacity(d, third) * shownfade(d);

        if(d->burntime && d->burnfunc(lastmillis, d->burntime))
        {
            int millis = lastmillis - d->lastres[W_R_BURN], delay = max(d->burndelay, 1);
            float pc = 1, intensity = 0.5f + (rnd(51) / 100.f), fade = (d != focus || !d->isalive() ? 0.175f : 0.f) + (rnd(26) / 100.f);

            if(d->burntime - millis < delay) pc *= (d->burntime - millis) / float(delay);
            else pc *= 0.75f + ((millis % delay)/float(delay * 4));

            loopi(2)
            {
                vec pos = vec(body->center()).add(vec(rnd(11) - 5, rnd(11) - 5, rnd(11) - 3).mul(pc));
                regular_part_create(PART_FIREBALL_SOFT, i ? 150 : 300, pos, pulsehexcol(d, i ? PULSE_BURN : PULSE_FIRE, 50), d->height * intensity * blend * pc, fade * blend * pc, 0, 0, i ? -50 : -25);
            }
        }

        if(d->shocktime && d->shockfunc(lastmillis, d->shocktime))
        {
            float radius = body->getradius() * (body->ragdoll ? 0.6f : 1.2f),
                  height = body->getheight() * (body->ragdoll ? 0.9f : 0.4f);
            vec origin = body->center(), rad = vec(radius, radius, max(radius * 0.8f, height)).mul(blend);

            loopi(6 + rnd(6))
            {
                float fade = blend * (d != focus || d->state != CS_ALIVE ? 0.35f : 0.2f) + (rnd(26) / 100.f);
                vec dir = vec(rnd(201) - 100, rnd(201) - 100, rnd(201) - 100).div(100.f).safenormalize(),
                    from = vec(dir).mul(rad).mul(rnd(51) / 100.f).add(origin),
                    col = pulsecolour(d, PULSE_SHOCK, (i + 1) * 11), to = from;
                int count = 6 + rnd(6), colour = (int(col.x * 255) << 16)|(int(col.y * 255) << 8)|(int(col.z * 255));
                loopj(count)
                {
                    float q = 1.f - (j / float(count)), qc = clamp(q + 0.01f, 0.01f, 1.0f);
                    dir.add(vec(rnd(101) - 50, rnd(101) - 50, rnd(101) - 50).div(100.f).safenormalize()).mul(0.5f).safenormalize();
                    to = vec(from).add(vec(dir).mul(rad).mul((rnd(101) + 1) / 50.f * q * 0.5f));
                    part_flare(from, to, 1, PART_LIGHTNING_FLARE, colour, q * 0.75f, fade * qc * 0.75f);
                    part_flare(from, to, 1, PART_LIGHTZAP_FLARE, colour, q * 0.25f, fade * qc);
                    from = to;

                    int r = j ? rnd(j * 4) + 1 : 0;
                    loopk(r)
                    {
                        float qr = qc * qc * (1.f - (k / float(r))), qq = clamp(qr + 0.001f, 0.001f, qc);
                        vec rdir = vec(dir).add(vec(rnd(101) - 50, rnd(101) - 50, rnd(101) - 50).div(100.f).safenormalize()).mul(0.5f).safenormalize();
                        to = vec(from).add(vec(rdir).mul(rad).mul((rnd(101) + 1) / 50.f * qr * 0.5f));
                        part_flare(from, to, 1, PART_LIGHTNING_FLARE, colour, qr * 0.6f, fade * qq * 0.75f);
                        part_flare(from, to, 1, PART_LIGHTZAP_FLARE, colour, qr * 0.2f, fade * qq);
                    }
                }
            }
        }

        if(d->corrodetime && d->corrodefunc(lastmillis, d->corrodetime))
        {
            int millis = lastmillis - d->lastres[W_R_CORRODE], delay = max(d->corrodedelay, 1);
            float pc = 1, intensity = 0.35f + (rnd(36) / 100.f), fade = (d != focus || !d->isalive() ? 0.2f : 0.1f) + (rnd(20) / 100.f);

            if(d->corrodetime - millis < delay) pc *= (d->corrodetime - millis) / float(delay);
            else pc *= 0.75f + ((millis % delay)/float(delay * 4));

            loopi(2)
            {
                vec pos = vec(body->center()).add(vec(rnd(17) - 8, rnd(17) - 8, rnd(17) - 8).mul(pc));
                regular_part_create(i ? PART_BUBBLE_SOFT : PART_SPLASH_SOFT, i ? 500 : 250, pos, pulsehexcol(d, PULSE_CORRODE, i ? -1 : 50), intensity * blend * pc, fade * blend * pc, 0, 0, i ? -25 : -50);
            }
        }
    }

    void renderplayers(int flags = 0)
    {
        gameent *d;
        int numdyns = numdynents();
        bool third = thirdpersonview();
        loopi(numdyns) if((d = (gameent *)iterdynents(i)) != NULL)
        {
            if(flags&MDL_NORENDER) d->cleartags();
            if(d->actortype == A_HAZARD || (worm::is(d) && !d->isalive())) continue; // a worm blows up
            renderplayer(d, 1, d->curscale, flags|(d == focus ? MDL_AVATAR|(third ? MDL_FORCESHADOW : MDL_ONLYSHADOW) : 0), vec4(1, 1, 1, opacity(d, true)));
        }
    }

    void render()
    {
        renderplayers();

        ai::render();
        entities::render();
        projs::render();

        if(m_capture(gamemode)) capture::render();
        else if(m_defend(gamemode)) defend::render();
        else if(m_bomber(gamemode)) bomber::render();
    }

    void renderpost()
    {
        gameent *d;
        int numdyns = numdynents();
        bool third = thirdpersonview();
        loopi(numdyns) if((d = (gameent *)iterdynents(i)) != NULL && (d != focus || third))
            rendercheck(d, true);
    }

    void calcfirstpersontag(gameent *d, int tag)
    {
        if(d->tag[tag].x >= 0) d->tag[tag] = calcavatarpos(d->tag[tag], firstpersondepthfov);
    }

    void calcfirstpersontags(gameent *d)
    {
        calcfirstpersontag(d, TAG_ORIGIN);
        loopi(TAG_N_MUZZLE) calcfirstpersontag(d, TAG_MUZZLE + i);
        loopi(TAG_N_EJECT) calcfirstpersontag(d, TAG_EJECT + i);
    }

    void renderavatar(int flags)
    {
        if(thirdpersonview() || focus->obliterated) return;

        flags |= MDL_NOBATCH;
        vec4 color = vec4(1, 1, 1, opacity(focus, false));
        if(firstpersoncamera) renderplayer(focus, 2, focus->curscale, flags, color);
        else if(firstpersonmodel)
        {
            float depthfov = firstpersondepthfov != 0 ? firstpersondepthfov : curfov;
            if(inzoom()) depthfov *= 1-zoomscale();

            setavatarscale(depthfov, firstpersondepth);

            if(focus->isalive() && firstpersonmodel&1) renderplayer(focus, 0, focus->curscale, flags, color);

            if(focus->isalive() && firstpersonmodel&2)
            {
                bool onfloor = !(A(focus->actortype, abilities)&(1<<A_A_FLOAT)) && (focus->physstate >= PHYS_SLOPE || physics::sticktospecial(focus, false) || physics::liquidcheck(focus));
                float depth = (!onfloor && focus->action[AC_SPECIAL]) || focus->impulse[IM_TYPE] == IM_T_KICK || focus->hasparkour() ? firstpersonbodydepthkick : firstpersonbodydepth;
                setavatarscale(firstpersonbodydepthfov != 0 ? firstpersonbodydepthfov : curfov, depth);
                renderplayer(focus, 2, focus->curscale, flags, color);
            }
        }

        calcfirstpersontags(focus);

        if(!(flags&MDL_NORENDER)) rendercheck(focus, false);
    }

    void renderavatar() { renderavatar(0); }

    void rendertags()
    {   // update animations and tags before anything else in the frame uses them
        renderplayers(MDL_NORENDER|MDL_NOBATCH);
        renderavatar(MDL_NORENDER);
    }

    void initplayerpreview()
    {
        previewent = new gameent;
        previewent->state = CS_ALIVE;
        previewent->actortype = A_PLAYER;
        previewent->physstate = PHYS_FLOOR;
        previewent->spawnstate(G_DEATHMATCH, 0, -1, previewent->gethealth(G_DEATHMATCH, 0));
        loopi(W_MAX) previewent->weapammo[i][W_A_CLIP] = W(i, ammoclip);
        loopi(W_MAX) previewent->weapammo[i][W_A_STORE] = W(i, ammostore) > 0 ? W(i, ammostore) : 0;
        previewent->xradius = previewent->yradius = actors[previewent->actortype].radius;
        previewent->zradius = actors[previewent->actortype].height;
        previewent->radius = max(previewent->xradius, previewent->yradius);
        previewent->aboveeye = 1;
    }

    // loads everything a preview will draw ahead of time, as loading in the middle of drawing it breaks the render
    void prepareplayerpreview(const char *actions, playerlook *look)
    {
        if(!previewent) initplayerpreview();
        previewent->look = look ? *look : playerlook(); // previews share the entity, so each one keeps its own
        if(actions && *actions) execute(actions);
        modelstate mdl;
        modelattach mdlattach[VANITYMAX + ATTACHMENTMAX];
        const char *mdlname = getplayerstate(previewent, mdl, 1, 1, MDL_NORENDER, mdlattach, false);
        if(look) *look = previewent->look;
        if(mdlname && *mdlname) loadmodel(mdlname);
        for(int i = 0; i < VANITYMAX + ATTACHMENTMAX && mdlattach[i].tag; i++) if(mdlattach[i].name) loadmodel(mdlattach[i].name);
        getplayermixer(previewent, mdl, 1);
        previewanim = previewanimtime = -1;
        previewanimoffset = previewanimblend = 0;
        previewanimspeed = previewfade = 1;
    }

    // whether there's anything of it to see yet
    bool renderplayerpreview(float scale, const vec4 &mcolor, const char *actions, float yaw, float offsetyaw, animinterpinfo *interp, playerlook *look)
    {
        if(!previewent) initplayerpreview();
        previewent->look = look ? *look : playerlook(); // likewise, or one would show what another wore
        previewent->yaw = yaw;
        if(actions && *actions) execute(actions);
        float height = previewent->height + previewent->aboveeye, zrad = height/2;
        vec2 xyrad = vec2(previewent->xradius, previewent->yradius).max(height/4);
        previewent->o = calcmodelpreviewpos(vec(xyrad, zrad), previewent->yaw).addz(previewent->height - zrad);
        previewent->yaw += offsetyaw;
        previewent->cleartags();
        // previews share the entity, so each one keeps its own animation blending until endplayerpreview
        if(interp) loopi(MAXANIMPARTS) swap(previewent->animinterp[i], interp[i]);
        renderplayer(previewent, 1, scale, 0, mcolor, true);
        previewanim = previewanimtime = -1;
        previewanimoffset = previewanimblend = 0;
        previewanimspeed = previewfade = 1;
        return modelready(actors[previewent->actortype].isplayer ? playertypes[previewent->playerbody()][1] : actors[previewent->actortype].mdl) > 0;
    }

    void endplayerpreview(animinterpinfo *interp, vector<vec> &tags, vec &origin, playerlook *look)
    {   // called once the preview batches have rendered, keeping what the next preview to use the entity will overwrite
        if(!previewent) return;
        if(interp) loopi(MAXANIMPARTS) swap(previewent->animinterp[i], interp[i]);
        if(look) *look = previewent->look;
        origin = previewent->o;
        tags.setsize(0);
        tags.put(previewent->tag, TAG_MAX);
    }

    #define PLAYERPREV(name, arglist, argexpr, body) ICOMMAND(0, uiplayerpreview##name, arglist, argexpr, if(previewent) { body; });
    PLAYERPREV(state, "b", (int *n), previewent->state = *n >= 0 ? clamp(*n, 0, int(CS_MAX-1)) : int(CS_ALIVE));
    PLAYERPREV(yaw, "f", (float *n), previewent->yaw = *n);
    PLAYERPREV(pitch, "f", (float *n), previewent->pitch = *n);
    PLAYERPREV(roll, "f", (float *n), previewent->roll = *n);
    PLAYERPREV(move, "i", (int *n), previewent->move = *n != 0 ? (*n > 0 ? 1 : -1) : 0);
    PLAYERPREV(strafe, "i", (int *n), previewent->strafe = *n != 0 ? (*n > 0 ? 1 : -1) : 0);
    PLAYERPREV(turnside, "i", (int *n), previewent->turnside = *n != 0 ? (*n > 0 ? 1 : -1) : 0);
    PLAYERPREV(physstate, "b", (int *n), previewent->physstate = *n >= 0 ? clamp(*n, 0, int(PHYS_MAX-1)) : int(PHYS_FLOOR));
    PLAYERPREV(actortype, "b", (int *n), previewent->actortype = *n >= 0 ? clamp(*n, 0, int(A_MAX-1)) : int(A_PLAYER));
    PLAYERPREV(health, "bbb", (int *n, int *m, int *o), previewent->health = *n >= 0 ? *n : previewent->gethealth(*m >= 0 ? *m : G_DEATHMATCH, *o >= 0 ? *o : 0));
    PLAYERPREV(model, "i", (int *n), previewent->model = gameent::cleanmodel(max(*n, 0)); previewent->updatehand());
    PLAYERPREV(colour, "ii", (int *n, int *v), previewent->colours[*v%2] = clamp(*n, 0, 0xFFFFFF));
    PLAYERPREV(team, "i", (int *n), previewent->team = clamp(*n, 0, int(T_LAST)));
    PLAYERPREV(privilege, "i", (int *n), previewent->privilege = clamp(*n, 0, int(PRIV_MAX-1)));
    PLAYERPREV(weapselect, "i", (int *n), previewent->weapselect = clamp(*n, 0, W_MAX-1));
    PLAYERPREV(weapammo, "iii", (int *n, int *o, int *p), previewent->weapammo[clamp(*n, 0, W_MAX-1)][clamp(*p, 0, W_A_MAX-1)] = *o);
    PLAYERPREV(weapclip, "ii", (int *n, int *o), previewent->weapammo[clamp(*n, 0, W_MAX-1)][W_A_CLIP] = *o);
    PLAYERPREV(weapstore, "ii", (int *n, int *o), previewent->weapammo[clamp(*n, 0, W_MAX-1)][W_A_STORE] = *o);
    PLAYERPREV(weapstate, "ii", (int *n, int *o), previewent->weapstate[clamp(*n, 0, W_MAX-1)] = clamp(*o, 0, W_S_MAX-1));
    PLAYERPREV(weapwait, "ii", (int *n, int *o), previewent->weapwait[clamp(*n, 0, W_MAX-1)] = *o);
    PLAYERPREV(weaptime, "ii", (int *n, int *o), previewent->weaptime[clamp(*n, 0, W_MAX-1)] = *o);
    PLAYERPREV(lastdeath, "i", (int *n), previewent->lastdeath = *n);
    PLAYERPREV(lastspawn, "i", (int *n), previewent->lastspawn = *n);
    PLAYERPREV(lastbuff, "i", (int *n), previewent->lastbuff = *n);
    PLAYERPREV(lastshoot, "i", (int *n), previewent->lastshoot = *n);
    PLAYERPREV(airmillis, "i", (int *n), previewent->airmillis = *n);
    PLAYERPREV(floormillis, "i", (int *n), previewent->floormillis = *n);
    PLAYERPREV(action, "ii", (int *n, int *o), previewent->action[clamp(*n, 0, int(AC_MAX-1))] = *o != 0);
    PLAYERPREV(actiontime, "ii", (int *n, int *o), previewent->actiontime[clamp(*n, 0, int(AC_MAX-1))] = *o);
    PLAYERPREV(impulse, "ii", (int *n, int *o), previewent->impulse[clamp(*n, 0, int(IM_MAX-1))] = *o);
    PLAYERPREV(impulsetime, "ii", (int *n, int *o), previewent->impulse[clamp(*n, 0, int(IM_T_MAX-1))] = *o);
    PLAYERPREV(headless, "i", (int *n), previewent->headless = *n != 0);
    PLAYERPREV(vanity, "s", (char *n), previewent->setvanity(n));
    PLAYERPREV(mixer, "s", (char *n), previewent->setmixer(n));
    void setplayerprevresidual(int n, int q, int r, int s)
    {
        if(n < 0 || n >= W_R_MAX) return;
        previewent->lastres[n] = previewent->lastrestime[n] = q >= 0 ? q : lastmillis;
        #define RESIDUAL(name, type, pulse) \
            case W_R_##type: \
            { \
                previewent->name##time = r >= 0 ? r : lavaburntime; \
                previewent->name##delay = s >= 0 ? s : lavaburndelay; \
                break; \
            }
        switch(n)
        {
            RESIDUALS
            default: break;
        }
        #undef RESIDUAL
    }
    PLAYERPREV(residual, "ibbb", (int *n, int *q, int *r, int *s), setplayerprevresidual(*n, *q, *r, *s));

    // 1:<animation name or index> 2:<hold at millis, or loop when negative> 3:<speed> 4:<millis into the loop to start from>
    void setplayerprevanim(const char *name, int time, float speed, int offset)
    {
        previewanim = -1;
        if(isdigit(name[0])) previewanim = clamp(parseint(name), 0, ANIM_MAX-1);
        else if(*name)
        {
            loopi(int(sizeof(animnames)/sizeof(animnames[0]))) if(!strcmp(animnames[i], name)) { previewanim = i; break; }
            if(previewanim < 0)
            {
                vector<int> anims;
                findanims(name, anims);
                if(anims.length()) previewanim = anims[0];
            }
        }
        previewanimtime = time;
        previewanimspeed = speed > 0 ? speed : 1;
        previewanimoffset = -max(offset, 0) - 1; // never 0, which the engine replaces with its own
    }
    ICOMMAND(0, uiplayerpreviewanim, "sbfi", (char *s, int *t, float *f, int *o), setplayerprevanim(s, *t, *f, *o));
    ICOMMAND(0, uiplayerpreviewblend, "i", (int *n), previewanimblend = max(*n, 0)); // millis to blend into a new animation, 0 for animationinterpolationtime
    ICOMMAND(0, uiplayerpreviewfade, "f", (float *n), previewfade = clamp(*n, 0.0f, 1.0f));
    #undef PLAYERPREV

    bool clientoption(char *arg) { return false; }
}
#undef CPP_GAME_MAIN
