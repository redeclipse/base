// Player and other actor definitions

#define A_ENUM(en, um) \
    en(um, player, PLAYER) en(um, bot, BOT) en(um, turret, TURRET) en(um, grunt, GRUNT) \
    en(um, drone, DRONE) en(um, roller, ROLLER) en(um, dancer, DANCER) en(um, hazard, HAZARD) en(um, janitor, JANITOR) en(um, worm, WORM) \
    en(um, max, MAX)
ENUM_DLN(A);
ENUM_VAR(A_ENEMY, A_TURRET);
ENUM_VAR(A_ENVIRONMENT, A_HAZARD);
ENUM_VAR(A_TOTAL, A_MAX - A_ENEMY);
ENUM_VAR(A_CLAMP, A_ENVIRONMENT - A_ENEMY);

// the named tiers a match picks the skill of its bots and enemies from
#define SKILL_ENUM(en, um) \
    en(um, Dummy, DUMMY) en(um, Rookie, ROOKIE) en(um, Regular, REGULAR) \
    en(um, Veteran, VETERAN) en(um, Elite, ELITE) en(um, Aimbot, AIMBOT) en(um, Maximum, MAX)
ENUM_DLN(SKILL);
ENUM_VAR(AI_BOTSOFF, SKILL_MAX); // the bit of ailockfilter for turning bots off, after those of the tiers
ENUM_VAR(AI_LOCK_ALL, (1<<(AI_BOTSOFF+1))-1);

#define TIMELIMITMAX 1440 // the longest time limit a match can be given by itself, in minutes

enum { MSET_SKILL = 0, MSET_BOTS, MSET_TIME, MSET_MAX }; // the settings of a match voted on beside the map, each by itself
enum { VOTE_MAP = 1<<0, VOTE_SKILL = 1<<1, VOTE_BOTS = 1<<2, VOTE_TIME = 1<<3, VOTE_ALL = VOTE_MAP|VOTE_SKILL|VOTE_BOTS|VOTE_TIME }; // which votes to clear, VOTE_SKILL<<setting

static inline int msetvalues(int setting) { return setting == MSET_SKILL ? int(SKILL_MAX) : (setting == MSET_BOTS ? 2 : TIMELIMITMAX+1); } // a time limit is its minutes, 0 = unlimited
static inline bool msetvalid(int setting, int value) { return setting >= 0 && setting < MSET_MAX && value >= 0 && value < msetvalues(setting); }
static inline const char *msetvalue(int setting, int value)
{
    if(setting == MSET_SKILL) return SKILL_STR[value];
    if(setting == MSET_BOTS) return value ? "on" : "off";
    return value ? tempformatstring("%d %s", value, value != 1 ? "minutes" : "minute") : "unlimited";
}
static inline const char *msetname(int setting) { return setting == MSET_SKILL ? "AI skill:" : (setting == MSET_BOTS ? "bots" : "time limit:"); } // as it reads before the value
static inline int msetparse(int setting, const char *s) // from its number or name, or -1 when left out or unknown
{
    if(!s || !*s) return -1;
    if(setting == MSET_TIME) { if(!strcasecmp(s, "unlimited")) return 0; }
    else loopi(msetvalues(setting)) if(!strcasecmp(s, msetvalue(setting, i))) return i;
    char *end = NULL;
    long value = strtol(s, &end, 10);
    return !*end && value >= 0 && value < msetvalues(setting) ? int(value) : -1;
}
static inline void gettimelimits(const char *list, vector<int> &limits) // the minutes in a list, in order and once each
{
    for(const char *s = list; *s;)
    {
        char *end = NULL;
        long minutes = strtol(s, &end, 10);
        if(end == s) { s++; continue; }
        if(minutes > 0 && minutes <= TIMELIMITMAX && limits.find(int(minutes)) < 0) limits.add(int(minutes));
        s = end;
    }
    limits.sort();
}
static inline bool intimelimits(const char *list, int value) // whether a list of minutes has it
{
    vector<int> limits;
    gettimelimits(list, limits);
    return limits.find(value) >= 0;
}

// the map variant asked for with a map, or MPV_ANY for the server to pick one at random
static inline int votevariant(int variant) { return variant > MPV_ANY && variant < MPV_MAX ? variant : int(MPV_ANY); }
static inline const char *votevariantname(int variant) { return variant == MPV_DEFAULT ? " (default)" : (variant == MPV_ALTERNATE ? " (alternate)" : ""); } // as it reads after the map

struct actor
{
    const char *name;
    int id, collidezones, hastags, parts, mdlflags;
    bool hashead, jetfx, weapfx, steps, onlyfwd, isplayer, velrots;
    float height, radius, aboveeye, weapscale;
    const char *mdl;
};

#define PLAYERTYPES 2
ENUM_VAR(PLAYERMODEL_TYPE, 0xFF); // the body in a player model value, the rest being flags
ENUM_VAR(PLAYERMODEL_LEFT, 1<<8); // left-handed, the whole player mirrored
#define PLAYERPARTS 14
#define JANITORPARTS 7
#define MAXACTORPARTS PLAYERPARTS // the most any actor has

#ifdef CPP_GAME_SERVER
actor actors[] = {
    { "player",         A_PLAYER,   CLZ_ALL,    2,  PLAYERPARTS,    0,                      true,   true,   true,   true,   false,  true,   false,  20.4f,      4.25f,  1.0f,   1.0f,   NULL },
    { "bot",            A_BOT,      CLZ_ALL,    2,  PLAYERPARTS,    0,                      true,   true,   true,   true,   false,  true,   false,  20.4f,      4.25f,  1.0f,   1.0f,   NULL },
    { "turret",         A_TURRET,   CLZ_NONE,   1,  0,              0,                      false,  false,  true,   false,  false,  false,  false,  12.0f,      6.0f,   1.0f,   1.0f,   "actors/turret/sphere" },
    { "grunt",          A_GRUNT,    CLZ_NOHEAD, 2,  0,              0,                      false,  true,   true,   true,   false,  true,   false,  18.5f,      4.25f,  1.0f,   1.0f,   NULL },
    { "drone",          A_DRONE,    CLZ_NONE,   1,  0,              0,                      false,  false,  true,   false,  false,  false,  false,  7.75f,      5.5f,   1.0f,   0.0f,   "actors/drone" },
    { "roller",         A_ROLLER,   CLZ_NONE,   0,  0,              0,                      false,  false,  false,  false,  true,   false,  false,  11.475f,    5.75f,  1.0f,   0.0f,   "actors/roller" },
    { "dancer",         A_DANCER,   CLZ_ALL,    2,  0,              0,                      false,  false,  false,  true,   true,   false,  false,  22.0f,      4.25f,  1.0f,   0.0f,   "actors/dancer" },
    { "hazard",         A_HAZARD,   CLZ_NONE,   0,  0,              0,                      false,  false,  false,  false,  false,  false,  false,  2.0f,       1.0f,   1.0f,   0.0f,   "" },
    { "janitor",        A_JANITOR,  CLZ_NONE,   1,  JANITORPARTS,   MDL_FORCETRANSPARENT,   false,  false,  true,   false,  false,  false,  true,   3.0f,       4.5f,   1.0f,   0.5f,   "actors/janitor" },
    { "worm",           A_WORM,     CLZ_NONE,   0,  0,              0,                      false,  false,  false,  false,  false,  false,  false,  40.0f,      20.0f,  1.0f,   0.0f,   "actors/worm/head" },
};
#else
extern actor actors[];
#endif

#define AA(type) (1<<A_A_##type)

#define A_A_ENUM(en, um) \
    en(um, move, MOVE) en(um, jump, JUMP) en(um, crouch, CROUCH) en(um, melee, MELEE) \
    en(um, primary, PRIMARY) en(um, secondary, SECONDARY) en(um, pushable, PUSHABLE) \
    en(um, affinity, AFFINITY) en(um, regen, REGEN) en(um, kamikaze, KAMIKAZE) \
    en(um, living, LIVING) en(um, damage, DAMAGE) en(um, ammo, AMMO) en(um, float, FLOAT) \
    en(um, dropkick, DROPKICK) en(um, max, MAX)
ENUM_DLN(A_A);
ENUM_VAR(A_A_ATTACK, (1<<A_A_MELEE)|(1<<A_A_PRIMARY)|(1<<A_A_SECONDARY)|(1<<A_A_KAMIKAZE));
ENUM_VAR(A_A_ALL, (1<<A_A_MOVE)|(1<<A_A_JUMP)|(1<<A_A_CROUCH)|(1<<A_A_MELEE)|(1<<A_A_PRIMARY)|(1<<A_A_SECONDARY)|(1<<A_A_PUSHABLE)|(1<<A_A_AFFINITY)|(1<<A_A_REGEN)|(1<<A_A_LIVING)|(1<<A_A_DAMAGE)|(1<<A_A_AMMO)|(1<<A_A_FLOAT)|(1<<A_A_DROPKICK));
ENUM_VAR(A_A_PLAYER, (1<<A_A_MOVE)|(1<<A_A_JUMP)|(1<<A_A_CROUCH)|(1<<A_A_MELEE)|(1<<A_A_PRIMARY)|(1<<A_A_SECONDARY)|(1<<A_A_PUSHABLE)|(1<<A_A_AFFINITY)|(1<<A_A_REGEN)|(1<<A_A_LIVING)|(1<<A_A_DAMAGE)|(1<<A_A_AMMO));
ENUM_VAR(A_A_BOT, (1<<A_A_MOVE)|(1<<A_A_JUMP)|(1<<A_A_CROUCH)|(1<<A_A_MELEE)|(1<<A_A_PRIMARY)|(1<<A_A_SECONDARY)|(1<<A_A_PUSHABLE)|(1<<A_A_AFFINITY)|(1<<A_A_REGEN)|(1<<A_A_LIVING)|(1<<A_A_DAMAGE)|(1<<A_A_AMMO));
ENUM_VAR(A_A_GRUNT, (1<<A_A_MOVE)|(1<<A_A_JUMP)|(1<<A_A_CROUCH)|(1<<A_A_MELEE)|(1<<A_A_PRIMARY)|(1<<A_A_SECONDARY)|(1<<A_A_PUSHABLE)|(1<<A_A_AFFINITY)|(1<<A_A_REGEN)|(1<<A_A_LIVING)|(1<<A_A_DAMAGE));
ENUM_VAR(A_A_DRONE, (1<<A_A_MOVE)|(1<<A_A_PRIMARY)|(1<<A_A_SECONDARY)|(1<<A_A_PUSHABLE)|(1<<A_A_AFFINITY)|(1<<A_A_REGEN)|(1<<A_A_DAMAGE)|(1<<A_A_FLOAT));
ENUM_VAR(A_A_TURRET, (1<<A_A_PRIMARY)|(1<<A_A_SECONDARY)|(1<<A_A_DAMAGE)|(1<<A_A_REGEN)|(1<<A_A_FLOAT));
ENUM_VAR(A_A_ROLLER, (1<<A_A_MOVE)|(1<<A_A_JUMP)|(1<<A_A_PUSHABLE)|(1<<A_A_KAMIKAZE)|(1<<A_A_DAMAGE));
ENUM_VAR(A_A_DANCER, (1<<A_A_MOVE)|(1<<A_A_JUMP)|(1<<A_A_MELEE)|(1<<A_A_PRIMARY)|(1<<A_A_PUSHABLE)|(1<<A_A_DAMAGE)|(1<<A_A_DROPKICK));
ENUM_VAR(A_A_HAZARD, (1<<A_A_PRIMARY)|(1<<A_A_SECONDARY));
ENUM_VAR(A_A_WORM, (1<<A_A_MOVE)|(1<<A_A_MELEE)|(1<<A_A_PRIMARY)|(1<<A_A_DAMAGE)|(1<<A_A_FLOAT)|(1<<A_A_DROPKICK));
ENUM_VAR(A_A_JANITOR, (1<<A_A_MOVE)|(1<<A_A_PRIMARY)|(1<<A_A_SECONDARY)|(1<<A_A_PUSHABLE)|(1<<A_A_DAMAGE)|(1<<A_A_FLOAT));

#define A_C_ENUM(en, um) \
    en(um, players, PLAYERS) en(um, bots, BOTS) en(um, enemies, ENEMIES) en(um, max, MAX)
ENUM_DLN(A_C);
ENUM_VAR(A_C_ALL, (1<<A_C_PLAYERS)|(1<<A_C_BOTS)|(1<<A_C_ENEMIES));

#define A_T_ENUM(en, um) \
    en(um, players, PLAYERS) en(um, bots, BOTS) en(um, enemies, ENEMIES) en(um, ghost, GHOST) en(um, max, MAX)
ENUM_DLN(A_T);
ENUM_VAR(A_T_ALL, (1<<A_T_PLAYERS)|(1<<A_T_BOTS)|(1<<A_T_ENEMIES)|(1<<A_T_GHOST));
ENUM_VAR(A_T_PLAYER, (1<<A_T_PLAYERS)|(1<<A_T_BOTS)|(1<<A_T_ENEMIES));
ENUM_VAR(A_T_AI, (1<<A_T_BOTS)|(1<<A_T_ENEMIES));

#define T_ENUM(en, um) \
    en(um, neutral, NEUTRAL) en(um, alpha, ALPHA) en(um, omega, OMEGA) \
    en(um, enemy, ENEMY) en(um, environment, ENVIRONMENT) en(um, max, MAX)
ENUM_DLN(T);
ENUM_VAR(T_FIRST, T_ALPHA);
ENUM_VAR(T_LAST, T_OMEGA);
ENUM_VAR(T_COUNT, T_LAST + 1);
ENUM_VAR(T_NUM, T_LAST - T_FIRST + 1);

enum
{
    TT_INFO = 1<<0, TT_RESET = 1<<1, TT_SMODE = 1<<2,
    TT_INFOSM = TT_INFO|TT_SMODE,
    TT_RESETX = TT_INFO|TT_RESET
};

#ifdef CPP_GAME_SERVER
int mapbals[T_NUM][T_NUM] = {
    { T_ALPHA, T_OMEGA },
    { T_OMEGA, T_ALPHA },
};
#else
extern int mapbals[T_NUM][T_NUM];
#endif

#include "teamdef.h"

TPSVAR(IDF_GAMEMOD, 0, name,
    "Neutral",  "Alpha",    "Omega",    "Enemy",    "Environment"
);
TPVAR(IDF_GAMEMOD|IDF_HEX, 0, colour, 0, 0xFFFFFF,
    0x808080,   0x3030F0,   0xF03030,   0xF0F030,   0x30F030
);

struct score
{
    int team, total;
    score(int s = -1, int n = 0) : team(s), total(n) {}
    ~score() {}
};

#define numteams(a,b)   (m_team(a,b) ? T_NUM : 1)
#define teamcount(a,b)  (m_team(a,b) ? T_COUNT : 1)
#define isteam(a,b,c,d) (m_team(a,b) ? (c >= d && c <= numteams(a,b)) : c == T_NEUTRAL)
#define valteam(a,b)    (a >= b && a <= T_NUM)

#define TAG_ENUM(en, um) \
    en(um, Camera, CAMERA) en(um, Crown, CROWN) en(um, Crown Radius, R_CROWN) en(um, Torso, TORSO) \
    en(um, Torso Radius, R_TORSO) en(um, Limbs, LIMBS) en(um, Limbs Radius, R_LIMBS) en(um, Waist, WAIST) \
    en(um, Origin, ORIGIN) en(um, Muzzle 1, MUZZLE1) en(um, Muzzle 2, MUZZLE2) en(um, Eject 1, EJECT1) en(um, Eject 2, EJECT2) \
    en(um, Left Jet, JET_LEFT) en(um, Right Jet, JET_RIGHT) en(um, Back Jet, JET_BACK) \
    en(um, Left Toe, TOE_LEFT) en(um, Right Toe, TOE_RIGHT) en(um, Max, MAX)
ENUM_DLN(TAG);
ENUM_VAR(TAG_MUZZLE, TAG_MUZZLE1);
ENUM_VAR(TAG_N_MUZZLE, 2);
ENUM_VAR(TAG_EJECT, TAG_EJECT1);
ENUM_VAR(TAG_N_EJECT, 2);
ENUM_VAR(TAG_JET, TAG_JET_LEFT);
ENUM_VAR(TAG_N_JET, 3);
ENUM_VAR(TAG_TOE, TAG_TOE_LEFT);
ENUM_VAR(TAG_N_TOE, 2);

struct actorpart
{
    const char *filename, *tag; // the tag is where the model has this part, and the way it faces there
    float x, y, z; // left, ahead and up from the feet as a share of the height, for when the model isn't there to ask
};

#ifdef CPP_GAME_SERVER
extern const char * const playertypes[PLAYERTYPES][7] = {
    { "actors/player/male/hwep",        "actors/player/male/headless",      "actors/player/male/body",      "actors/player/male",       "player",   "male",     "Male" },
    { "actors/player/female/hwep",      "actors/player/female/headless",    "actors/player/male/body",      "actors/player/female",     "player",   "female",   "Female" }
};

extern const actorpart playerparts[PLAYERPARTS] = {
    { "projectiles/parts/player/torso/lower",            "tag_part_torso_lower",          0,        -0.007f,  0.646f  },
    { "projectiles/parts/player/torso/upper",            "tag_part_torso_upper",          0,        -0.036f,  0.822f  },
    { "projectiles/parts/player/foot/left",              "tag_part_foot_left",            0.086f,   -0.034f,  0.072f  },
    { "projectiles/parts/player/foot/right",             "tag_part_foot_right",           -0.086f,  -0.034f,  0.072f  },
    { "projectiles/parts/player/calf/left",              "tag_part_calf_left",            0.072f,   -0.064f,  0.254f  },
    { "projectiles/parts/player/calf/right",             "tag_part_calf_right",           -0.072f,  -0.064f,  0.254f  },
    { "projectiles/parts/player/thigh/left",             "tag_part_thigh_left",           0.055f,   -0.035f,  0.445f  },
    { "projectiles/parts/player/thigh/right",            "tag_part_thigh_right",          -0.055f,  -0.035f,  0.445f  },
    { "projectiles/parts/player/hand/left",              "tag_part_hand_left",            0.430f,   -0.009f,  0.678f  },
    { "projectiles/parts/player/hand/right",             "tag_part_hand_right",           -0.430f,  -0.009f,  0.678f  },
    { "projectiles/parts/player/forearm/left",           "tag_part_forearm_left",         0.303f,   -0.029f,  0.756f  },
    { "projectiles/parts/player/forearm/right",          "tag_part_forearm_right",        -0.303f,  -0.029f,  0.756f  },
    { "projectiles/parts/player/upperarm/left",          "tag_part_upperarm_left",        0.177f,   -0.041f,  0.840f  },
    { "projectiles/parts/player/upperarm/right",         "tag_part_upperarm_right",       -0.177f,  -0.041f,  0.840f  },
};
extern const actorpart janitorparts[JANITORPARTS] = {
    { "projectiles/parts/janitor/armlower",              "tag_part_armlower",             0,        0,        0.732f  },
    { "projectiles/parts/janitor/armupper",              "tag_part_armupper",             0,        0,        0.618f  },
    { "projectiles/parts/janitor/bladeslower",           "tag_part_bladeslower",          0,        0,        0.753f  },
    { "projectiles/parts/janitor/bladesupper",           "tag_part_bladesupper",          0,        0,        1.212f  },
    { "projectiles/parts/janitor/centre",                "tag_part_centre",               0,        0,        0.771f  },
    { "projectiles/parts/janitor/flap",                  "tag_part_flap",                 0,        0,        0.096f  },
    { "projectiles/parts/janitor/ring",                  "tag_part_ring",                 0,        0,        0.771f  },
};
#else
extern const char * const playertypes[PLAYERTYPES][7];
extern const actorpart playerparts[PLAYERPARTS];
extern const actorpart janitorparts[JANITORPARTS];
#endif

#include "playerdef.h"

APSVAR(IDF_GAMEMOD, 0, vname,
    "Player",       "Bot",          "Turret",       "Grunt",        "Drone",        "Roller",       "Dancer",       "Hazard",       "Janitor",      "Worm"
);
APVAR(IDF_GAMEMOD, 0, abilities, 0, A_A_ALL,
    A_A_PLAYER,     A_A_BOT,        A_A_TURRET,     A_A_GRUNT,      A_A_DRONE,      A_A_ROLLER,     A_A_DANCER,     A_A_HAZARD,     A_A_JANITOR,    A_A_WORM
);
AIFVAR(IDF_GAMEMOD, 0, aiaggressionmax, 0, 1,
                    1,              1,              1,              1,              1,              1,              1,              1
);
AIFVAR(IDF_GAMEMOD, 0, aiaggressionmin, 0, 1,
                    0,              0,              0,              0,              0,              0,              0,              0
);
AIFVAR(IDF_GAMEMOD, 0, aiagilitymax, 0, FVAR_MAX,
                    1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f
);
AIFVAR(IDF_GAMEMOD, 0, aiagilitymin, 0, FVAR_MAX,
                    0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f
);
AIVAR(IDF_GAMEMOD, 0, aialerttime, 0, VAR_MAX,
                    2500,           2500,           2500,           2500,           2500,           2500,           2500,           2500
);
APFVAR(IDF_GAMEMOD, 0, aiavoidteam, 0, 1,
    0.9f,           0.9f,           0.9f,           0.9f,           0.9f,           0.9f,           0.9f,           0.9f,           0.9f
);
AIVAR(IDF_GAMEMOD, 0, aichasetime, 0, VAR_MAX,
                    5000,           5000,           5000,           5000,           5000,           5000,           5000,           5000
);
AIFVAR(IDF_GAMEMOD, 0, aicomposuremax, 0, 1,
                    1,              1,              1,              1,              1,              1,              1,              1
);
AIFVAR(IDF_GAMEMOD, 0, aicomposuremin, 0, 1,
                    0,              0,              0,              0,              0,              0,              0,              0
);
AIVAR(IDF_GAMEMOD, 0, aicorrectfast, 1, VAR_MAX,
                    90,             90,             90,             90,             90,             90,             90,             90
);
AIVAR(IDF_GAMEMOD, 0, aicorrectslow, 1, VAR_MAX,
                    500,            500,            500,            500,            500,            500,            500,            500
);
AIFVAR(IDF_GAMEMOD, 0, aicoverrange, 0, FVAR_MAX,
                    512,            512,            512,            512,            512,            512,            512,            512
);
AIVAR(IDF_GAMEMOD, 0, aicovertime, 0, VAR_MAX,
                    8000,           8000,           8000,           8000,           8000,           8000,           8000,           8000
);
AIVAR(IDF_GAMEMOD, 0, aidisciplinedelay, 0, VAR_MAX,
                    200,            200,            200,            200,            200,            200,            200,            200
);
AIFVAR(IDF_GAMEMOD, 0, aidisciplinenarrow, 0, FVAR_MAX,
                    1,              1,              1,              1,              1,              1,              1,              1
);
AIFVAR(IDF_GAMEMOD, 0, aidisciplinequick, 0, FVAR_MAX,
                    1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f
);
AIFVAR(IDF_GAMEMOD, 0, aidisciplinewide, 0, FVAR_MAX,
                    3,              3,              3,              3,              3,              3,              3,              3
);
AIFVAR(IDF_GAMEMOD, 0, aidodgeangle, 0, 180,
                    10,             10,             10,             10,             10,             10,             10,             10
);
AIFVAR(IDF_GAMEMOD, 0, aidodgeblunder, 0, 1,
                    0.2f,           0.2f,           0.2f,           0.2f,           0.2f,           0.2f,           0.2f,           0.2f
);
AIVAR(IDF_GAMEMOD, 0, aidodgefast, 0, VAR_MAX,
                    800,            800,            800,            800,            800,            800,            800,            800
);
AIVAR(IDF_GAMEMOD, 0, aidodgeslow, 0, VAR_MAX,
                    5000,           5000,           5000,           5000,           5000,           5000,           5000,           5000
);
AIFVAR(IDF_GAMEMOD, 0, aierrorfloor, 0, 1,
                    0.25f,          0.25f,          0.25f,          0.25f,          0.25f,          0.25f,          0.25f,          0.25f
);
AIVAR(IDF_GAMEMOD, 0, aifidgettime, 0, VAR_MAX,
                    15000,          15000,          15000,          15000,          15000,          15000,          15000,          15000
);
AIVAR(IDF_GAMEMOD, 0, aifleemargin, 0, VAR_MAX,
                    250,            250,            250,            250,            250,            250,            250,            250
);
AIVAR(IDF_GAMEMOD, 0, aifleereact, 0, VAR_MAX,
                    500,            500,            500,            500,            500,            500,            500,            500
);
AIFVAR(IDF_GAMEMOD, 0, aiflickmax, 0, 1,
                    1,              1,              1,              1,              1,              1,              1,              1
);
AIFVAR(IDF_GAMEMOD, 0, aiflickmin, 0, 1,
                    0,              0,              0,              0,              0,              0,              0,              0
);
AIFVAR(IDF_GAMEMOD, 0, aifloatduck, 0, FVAR_MAX,
                    4.0f,           4.0f,           4.0f,           12.0f,          4.0f,           4.0f,           0.0f,           16.0f
);
AIFVAR(IDF_GAMEMOD, 0, aifloatheight, 0, FVAR_MAX,
                    8.0f,           8.0f,           8.0f,           24.0f,          8.0f,           8.0f,           0.0f,           48.0f
);
AIVAR(IDF_GAMEMOD, 0, aifollowfast, 0, VAR_MAX,
                    600,            600,            600,            600,            600,            600,            600,            600
);
AIVAR(IDF_GAMEMOD, 0, aifollowslow, 0, VAR_MAX,
                    200,            200,            200,            200,            200,            200,            200,            200
);
AIVAR(IDF_GAMEMOD, 0, aiglancefast, 0, VAR_MAX,
                    2500,           2500,           2500,           2500,           2500,           2500,           2500,           2500
);
AIVAR(IDF_GAMEMOD, 0, aiglanceslow, 0, VAR_MAX,
                    9000,           9000,           9000,           9000,           9000,           9000,           9000,           9000
);
AIVAR(IDF_GAMEMOD, 0, aiglancetime, 1, VAR_MAX,
                    600,            600,            600,            600,            600,            600,            600,            600
);
AIVAR(IDF_GAMEMOD, 0, aihackchance, 0, VAR_MAX,
                    0,              0,              0,              0,              0,              0,              0,              100,            0
);
AIVAR(IDF_GAMEMOD, 0, aihacktype, 0, 15,
                    0,              0,              0,              0,              0,              0,              0,              15
);
AIVAR(IDF_GAMEMOD, 0, aihackweap, 0, W_MAX-1,
                    0,              0,              0,              0,              0,              0,              0,              W_ZAPPER
);
AIFVAR(IDF_GAMEMOD, 0, aiheadmax, -1, 1,
                    0.25f,          0.25f,          0.25f,          0.25f,          0.25f,          0.25f,          0.25f,          0.25f
);
AIFVAR(IDF_GAMEMOD, 0, aiheadmin, -1, 1,
                    -0.25f,         -0.25f,         -0.25f,         -0.25f,         -0.25f,         -0.25f,         -0.25f,         -0.25f
);
AIVAR(IDF_GAMEMOD, 0, aihearrange, 0, VAR_MAX,
                    1024,           1024,           1024,           1024,           1024,           1024,           1024,           1024
);
AIVAR(IDF_GAMEMOD, 0, aijudgefast, 0, VAR_MAX,
                    50,             50,             50,             50,             50,             50,             50,             50
);
AIVAR(IDF_GAMEMOD, 0, aijudgeslow, 0, VAR_MAX,
                    1000,           1000,           1000,           1000,           1000,           1000,           1000,           1000
);
AIFVAR(IDF_GAMEMOD, 0, aikick, 0, 1,
                    0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f
);
AIVAR(IDF_GAMEMOD, 0, aikickfast, 0, VAR_MAX,
                    1500,           1500,           1500,           1500,           1500,           1500,           1500,           1500
);
AIVAR(IDF_GAMEMOD, 0, aikickslow, 0, VAR_MAX,
                    6000,           6000,           6000,           6000,           6000,           6000,           6000,           6000
);
AIFVAR(IDF_GAMEMOD, 0, aileadbiasmax, -1, 1,
                    0.2f,           0.2f,           0.2f,           0.2f,           0.2f,           0.2f,           0.2f,           0.2f
);
AIFVAR(IDF_GAMEMOD, 0, aileadbiasmin, -1, 1,
                    -0.2f,          -0.2f,          -0.2f,          -0.2f,          -0.2f,          -0.2f,          -0.2f,          -0.2f
);
AIVAR(IDF_GAMEMOD, 0, aileadfast, 1, VAR_MAX,
                    80,             80,             80,             80,             80,             80,             80,             80
);
AIVAR(IDF_GAMEMOD, 0, aileadslow, 1, VAR_MAX,
                    1200,           1200,           1200,           1200,           1200,           1200,           1200,           1200
);
AIFVAR(IDF_GAMEMOD, 0, aileadturn, 0, 180,
                    45,             45,             45,             45,             45,             45,             45,             45
);
AIVAR(IDF_GAMEMOD, 0, ailookahead, 0, VAR_MAX,
                    160,            160,            160,            160,            160,            160,            160,            160
);
AIVAR(IDF_GAMEMOD, 0, ailookscan, 1, VAR_MAX,
                    2000,           2000,           2000,           2000,           2000,           2000,           2000,           2000
);
AIVAR(IDF_GAMEMOD, 0, ailostswitch, 0, VAR_MAX,
                    5000,           5000,           5000,           5000,           5000,           5000,           5000,           5000
);
AIVAR(IDF_GAMEMOD, 0, ailosttime, 0, VAR_MAX,
                    10000,          10000,          10000,          10000,          10000,          10000,          10000,          10000
);
AIFVAR(IDF_GAMEMOD, 0, aimissfast, 0, FVAR_MAX,
                    0.02f,          0.02f,          0.02f,          0.02f,          0.02f,          0.02f,          0.02f,          0.02f
);
AIFVAR(IDF_GAMEMOD, 0, aimissslow, 0, FVAR_MAX,
                    0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f
);
AIFVAR(IDF_GAMEMOD, 0, aimoodstep, 0, 1,
                    0.35f,          0.35f,          0.35f,          0.35f,          0.35f,          0.35f,          0.35f,          0.35f
);
AIFVAR(IDF_GAMEMOD, 0, aimoodsway, 0, 1,
                    0.3f,           0.3f,           0.3f,           0.3f,           0.3f,           0.3f,           0.3f,           0.3f
);
AIVAR(IDF_GAMEMOD, 0, aimoodtime, 1, VAR_MAX,
                    60000,          60000,          60000,          60000,          60000,          60000,          60000,          60000
);
AIFVAR(IDF_GAMEMOD, 0, aiobjectivemax, 0.01f, FVAR_MAX,
                    1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f
);
AIFVAR(IDF_GAMEMOD, 0, aiobjectivemin, 0.01f, FVAR_MAX,
                    0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f
);
AIFVAR(IDF_GAMEMOD, 0, aipanic, 0, 1,
                    0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f
);
AIFVAR(IDF_GAMEMOD, 0, aipatiencemax, 0, FVAR_MAX,
                    1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f
);
AIFVAR(IDF_GAMEMOD, 0, aipatiencemin, 0, FVAR_MAX,
                    0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f
);
AIFVAR(IDF_GAMEMOD, 0, aipitchangle, 0, 89.9f,
                    22.5f,          22.5f,          22.5f,          22.5f,          22.5f,          22.5f,          22.5f,          22.5f
);
AIFVAR(IDF_GAMEMOD, 0, aipitchscale, FVAR_NONZERO, FVAR_MAX,
                    0.5f,           0.5f,           0.5f,           1,              0.5f,           0.5f,           1,              2
);
AIFVAR(IDF_GAMEMOD, 0, airangemax, 0, 1,
                    0.75f,          0.75f,          0.75f,          0.75f,          0.75f,          0.75f,          0.75f,          0.75f
);
AIFVAR(IDF_GAMEMOD, 0, airangemin, 0, 1,
                    0.25f,          0.25f,          0.25f,          0.25f,          0.25f,          0.25f,          0.25f,          0.25f
);
AIFVAR(IDF_GAMEMOD, 0, aireactangle, 0, 180,
                    15,             15,             15,             15,             15,             15,             15,             15
);
AIFVAR(IDF_GAMEMOD, 0, aireactexpect, 0, 1,
                    0.6f,           0.6f,           0.6f,           0.6f,           0.6f,           0.6f,           0.6f,           0.6f
);
AIVAR(IDF_GAMEMOD, 0, aireactfast, 0, VAR_MAX,
                    150,            150,            150,            150,            150,            150,            150,            150
);
AIVAR(IDF_GAMEMOD, 0, aireactforget, 0, VAR_MAX,
                    4000,           4000,           4000,           4000,           4000,           4000,           4000,           4000
);
AIVAR(IDF_GAMEMOD, 0, aireactslow, 0, VAR_MAX,
                    700,            700,            700,            700,            700,            700,            700,            700
);
AIVAR(IDF_GAMEMOD, 0, aireleasefast, 0, VAR_MAX,
                    80,             80,             80,             80,             80,             80,             80,             80
);
AIVAR(IDF_GAMEMOD, 0, aireleaseslow, 0, VAR_MAX,
                    500,            500,            500,            500,            500,            500,            500,            500
);
AIFVAR(IDF_GAMEMOD, 0, airetreathealth, 0, 1,
                    0.35f,          0.35f,          0.35f,          0.35f,          0.35f,          0.35f,          0.35f,          0.35f
);
AIFVAR(IDF_GAMEMOD, 0, airevenge, 0, 1,
                    0.3f,           0.3f,           0.3f,           0.3f,           0.3f,           0.3f,           0.3f,           0.3f
);
AIFVAR(IDF_GAMEMOD, 0, aiscavengemax, 0.01f, FVAR_MAX,
                    1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f
);
AIFVAR(IDF_GAMEMOD, 0, aiscavengemin, 0.01f, FVAR_MAX,
                    0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f
);
AIVAR(IDF_GAMEMOD, 0, aiseefast, 0, AISEEMAX,
                    45,             45,             45,             45,             45,             45,             45,             45
);
AIVAR(IDF_GAMEMOD, 0, aiseeslow, 0, AISEEMAX,
                    340,            340,            340,            340,            340,            340,            340,            340
);
AIFVAR(IDF_GAMEMOD, 0, aisightmax, 0, FVAR_MAX,
                    1024,           1024,           1024,           1024,           1024,           1024,           1024,           1024
);
AIFVAR(IDF_GAMEMOD, 0, aisightmin, 0, FVAR_MAX,
                    128,            128,            128,            128,            128,            128,            128,            128
);
AIVAR(IDF_GAMEMOD, 0, aiskilldummymax, 1, 100,
                    35,             35,             35,             35,             35,             35,             35,             35
);
AIVAR(IDF_GAMEMOD, 0, aiskilldummymin, 1, 100,
                    1,              1,              1,              1,              1,              1,              1,              1
);
AIVAR(IDF_GAMEMOD, 0, aiskillelitemax, 1, 100,
                    100,            100,            100,            100,            100,            100,            100,            100
);
AIVAR(IDF_GAMEMOD, 0, aiskillelitemin, 1, 100,
                    90,             90,             90,             90,             90,             90,             90,             90
);
AIFVAR(IDF_GAMEMOD, 0, aiskillenemy, FVAR_NONZERO, FVAR_MAX,
                    1,              1,              1,              1,              1,              1,              1,              1
);
AIVAR(IDF_GAMEMOD, 0, aiskillregularmax, 1, 100,
                    75,             75,             75,             75,             75,             75,             75,             75
);
AIVAR(IDF_GAMEMOD, 0, aiskillregularmin, 1, 100,
                    55,             55,             55,             55,             55,             55,             55,             55
);
AIVAR(IDF_GAMEMOD, 0, aiskillrookiemax, 1, 100,
                    55,             55,             55,             55,             55,             55,             55,             55
);
AIVAR(IDF_GAMEMOD, 0, aiskillrookiemin, 1, 100,
                    35,             35,             35,             35,             35,             35,             35,             35
);
AIFVAR(IDF_GAMEMOD, 0, aiskillscale, FVAR_NONZERO, FVAR_MAX,
                    1,              1,              1,              1,              1,              1,              1,              1
);
AIVAR(IDF_GAMEMOD, 0, aiskillveteranmax, 1, 100,
                    90,             90,             90,             90,             90,             90,             90,             90
);
AIVAR(IDF_GAMEMOD, 0, aiskillveteranmin, 1, 100,
                    75,             75,             75,             75,             75,             75,             75,             75
);
AIVAR(IDF_GAMEMOD, 0, aispawnlookfast, 0, VAR_MAX,
                    500,            500,            500,            500,            500,            500,            500,            500
);
AIVAR(IDF_GAMEMOD, 0, aispawnlookslow, 0, VAR_MAX,
                    1500,           1500,           1500,           1500,           1500,           1500,           1500,           1500
);
AIFVAR(IDF_GAMEMOD, 0, aisteer, 0, FVAR_MAX,
                    80,             80,             80,             80,             80,             80,             80,             80
);
AIFVAR(IDF_GAMEMOD, 0, aistrafemax, 0, FVAR_MAX,
                    1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f
);
AIFVAR(IDF_GAMEMOD, 0, aistrafemin, 0, FVAR_MAX,
                    0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f
);
AIVAR(IDF_GAMEMOD, 0, aistrafetime, 0, VAR_MAX,
                    1000,           1000,           1000,           1000,           1000,           1000,           1000,           1000
);
AIFVAR(IDF_GAMEMOD, 0, aisweepfast, 0, FVAR_MAX,
                    0.003f,         0.003f,         0.003f,         0.003f,         0.003f,         0.003f,         0.003f,         0.003f
);
AIFVAR(IDF_GAMEMOD, 0, aisweepslow, 0, FVAR_MAX,
                    0.26f,          0.26f,          0.26f,          0.26f,          0.26f,          0.26f,          0.26f,          0.26f
);
AIFVAR(IDF_GAMEMOD, 0, aitargetcarrier, 0, FVAR_MAX,
                    0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f
);
AIFVAR(IDF_GAMEMOD, 0, aitargetfloored, 0, FVAR_MAX,
                    0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f
);
AIFVAR(IDF_GAMEMOD, 0, aitargethurt, 0, FVAR_MAX,
                    0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f
);
AIVAR(IDF_GAMEMOD, 0, aitargethurttime, 0, VAR_MAX,
                    3000,           3000,           3000,           3000,           3000,           3000,           3000,           3000
);
AIFVAR(IDF_GAMEMOD, 0, aitargetrevenge, 0, FVAR_MAX,
                    0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f
);
AIFVAR(IDF_GAMEMOD, 0, aitargetvisible, 0, FVAR_MAX,
                    0.25f,          0.25f,          0.25f,          0.25f,          0.25f,          0.25f,          0.25f,          0.25f
);
AIFVAR(IDF_GAMEMOD, 0, aitargetweak, 0, FVAR_MAX,
                    0.75f,          0.75f,          0.75f,          0.75f,          0.75f,          0.75f,          0.75f,          0.75f
);
AIFVAR(IDF_GAMEMOD, 0, aiteamworkmax, 0, 1,
                    1,              1,              1,              1,              1,              1,              1,              1
);
AIFVAR(IDF_GAMEMOD, 0, aiteamworkmin, 0, 1,
                    0,              0,              0,              0,              0,              0,              0,              0
);
AIVAR(IDF_GAMEMOD, 0, aithrowtime, 0, VAR_MAX,
                    10000,          10000,          10000,          10000,          10000,          10000,          10000,          10000
);
AIFVAR(IDF_GAMEMOD, 0, aiturndampfast, 0.1f, 10,
                    1.15f,          1.15f,          1.15f,          1.15f,          1.15f,          1.15f,          1.15f,          1.15f
);
AIFVAR(IDF_GAMEMOD, 0, aiturndampslow, 0.1f, 10,
                    0.6f,           0.6f,           0.6f,           0.6f,           0.6f,           0.6f,           0.6f,           0.6f
);
AIFVAR(IDF_GAMEMOD, 0, aiturnfast, 1, FVAR_MAX,
                    1440,           1440,           1440,           1440,           1440,           1440,           1440,           1440
);
AIVAR(IDF_GAMEMOD, 0, aiturnsettlefast, 1, VAR_MAX,
                    80,             80,             80,             80,             80,             80,             80,             80
);
AIVAR(IDF_GAMEMOD, 0, aiturnsettleslow, 1, VAR_MAX,
                    1600,           1600,           1600,           1600,           1600,           1600,           1600,           1600
);
AIFVAR(IDF_GAMEMOD, 0, aiturnslow, 1, FVAR_MAX,
                    180,            180,            180,            180,            180,            180,            180,            180
);
AIFVAR(IDF_GAMEMOD, 0, aiturntrackfast, 0, 1,
                    1,              1,              1,              1,              1,              1,              1,              1
);
AIFVAR(IDF_GAMEMOD, 0, aiturntrackslow, 0, 1,
                    0.8f,           0.8f,           0.8f,           0.8f,           0.8f,           0.8f,           0.8f,           0.8f
);
AIFVAR(IDF_GAMEMOD, 0, aiviewmax, 1, 360,
                    180,            180,            180,            180,            180,            180,            180,            180
);
AIFVAR(IDF_GAMEMOD, 0, aiviewmin, 1, 360,
                    90,             90,             90,             90,             90,             90,             90,             90
);
AIFVAR(IDF_GAMEMOD, 0, aiwanderrate, 0, FVAR_MAX,
                    1,              1,              1,              1,              1,              1,              1,              1
);
AIFVAR(IDF_GAMEMOD, 0, aiwanderscale, 0, FVAR_MAX,
                    1,              1,              1,              1,              1,              1,              1,              1
);
AIFVAR(IDF_GAMEMOD, 0, aiwatchmax, 0, FVAR_MAX,
                    1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f,           1.5f
);
AIFVAR(IDF_GAMEMOD, 0, aiwatchmin, 0, FVAR_MAX,
                    0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f,           0.5f
);
AIFVAR(IDF_GAMEMOD, 0, aiyawscale, FVAR_NONZERO, FVAR_MAX,
                    1,              1,              1,              1,              1,              1,              1,              2
);
APFVAR(IDF_GAMEMOD, 0, coastscale, 0, FVAR_MAX,
    1,              1,              1,              1,              1,              1,              1,              1,              1
);
APVAR(IDF_GAMEMOD, 0, collide, 0, A_C_ALL,
    A_C_ALL,        A_C_ALL,        A_C_ALL,        A_C_ALL,        A_C_ALL,        A_C_ALL,        A_C_ALL,        A_C_ALL,        A_C_ALL
);
APFVAR(IDF_GAMEMOD, 0, damage, 1, FVAR_MAX,
    1.0f,           1.0f,           1.0f,           1.0f,           1.0f,           1.0f,           1.0f,           1.0f,           0.25f,          5.0f
);
APVAR(IDF_GAMEMOD, 0, dropkickdelay, 0, VAR_MAX,
    0,              0,              0,              0,              0,              0,              1000,           0,              0
);
APVAR(IDF_GAMEMOD, 0, dropkickfloor, 0, VAR_MAX,
    0,              0,              0,              0,              0,              0,              1000,           0,              0
);
APFVAR(IDF_GAMEMOD, 0, dropkicklift, 0, FVAR_MAX,
    0,              0,              0,              0,              0,              0,              75,             0,              0
);
APFVAR(IDF_GAMEMOD, 0, dropkickrange, 0, FVAR_MAX,
    0,              0,              0,              0,              0,              0,              80,             0,              0
);
APVAR(IDF_GAMEMOD, 0, dropkickrise, 1, VAR_MAX,
    1000,           1000,           1000,           1000,           1000,           1000,           1000,           1000,           1000
);
APFVAR(IDF_GAMEMOD, 0, dropkickspeed, 0, FVAR_MAX,
    0,              0,              0,              0,              0,              0,              260,            0,              0
);
APVAR(IDF_GAMEMOD, 0, dropkickwindup, 0, VAR_MAX,
    0,              0,              0,              0,              0,              0,              250,            0,              0
);
APVAR(IDF_GAMEMOD, 0, evadedelay, 0, VAR_MAX,
    0,              0,              0,              0,              5000,           0,              0,              0,              0
);
APFVAR(IDF_GAMEMOD, 0, evadespeed, 0, FVAR_MAX,
    0,              0,              0,              0,              150,            0,              0,              0,              0
);
APVAR(IDF_GAMEMOD, 0, fuse, 0, VAR_MAX,
    0,              0,              0,              0,              0,              1000,           0,              0,              0
);
APFVAR(IDF_GAMEMOD, 0, fuseflashbright, 0, FVAR_MAX,
    3,              3,              3,              3,              3,              3,              3,              3,              3
);
APVAR(IDF_GAMEMOD, 0, fuseflashtime, 1, VAR_MAX,
    250,            250,            250,            250,            250,            250,            250,            250,            250
);
APVAR(IDF_GAMEMOD, 0, fusepulsefast, 1, VAR_MAX,
    100,            100,            100,            100,            100,            100,            100,            100,            100
);
APVAR(IDF_GAMEMOD, 0, fusepulseslow, 1, VAR_MAX,
    1000,           1000,           1000,           1000,           1000,           1000,           1000,           1000,           1000
);
APVAR(IDF_GAMEMOD, 0, health, 1, VAR_MAX,
    1000,           1000,           1000,           500,            500,            500,            500,            1000,           250,            5000
);
APFVAR(IDF_GAMEMOD, 0, hitpush, 0, FVAR_MAX,
    1,              1,              1,              1,              1,              1,              4,              1,              1,              0
);
APVAR(IDF_GAMEMOD, 0, hurtstop, 0, VAR_MAX,
    0,              0,              0,              250,            250,            250,            250,            0,              50,             0
);
APVAR(IDF_GAMEMOD, 0, impulse, 0, IM_T_ALL,
    IM_T_ALL,       IM_T_MVAI,      0,              IM_T_MVAI,      0,              IM_T_ROLLER,    IM_T_LSAI,      0,              0
);
APFVAR(IDF_GAMEMOD, 0, liquidboost, 0, FVAR_MAX,
    8,              8,              8,              8,              8,              8,              8,              8,              8
);
APVAR(IDF_GAMEMOD, 0, lockdelay, 0, VAR_MAX,
    0,              0,              0,              0,              1000,           0,              0,              0,              0
);
APVAR(IDF_GAMEMOD, 0, lockreset, 0, VAR_MAX,
    0,              0,              0,              0,              3000,           0,              0,              0,              0
);
APVAR(IDF_GAMEMOD, 0, maxcarry, 0, W_LOADOUT,
    2,              2,              0,              0,              0,              0,              0,              W_LOADOUT,      0
);
APFVAR(IDF_GAMEMOD, 0, scale, FVAR_NONZERO, FVAR_MAX,
    1,              1,              1,              1,              1,              1,              1,              1,              1
);
APVAR(IDF_GAMEMOD, 0, spawndelay, DEATHMILLIS, VAR_MAX,
    5000,           5000,           30000,          30000,          30000,          30000,          30000,          DEATHMILLIS,    DEATHMILLIS,    60000
);
APVAR(IDF_GAMEMOD, 0, spawndelayedit, DEATHMILLIS, VAR_MAX,
    DEATHMILLIS,    5000,           30000,          30000,          30000,          30000,          30000,          DEATHMILLIS,    DEATHMILLIS,    60000
);
APVAR(IDF_GAMEMOD, 0, spawndelaybomber, DEATHMILLIS, VAR_MAX,
    3000,           3000,           30000,          30000,          30000,          30000,          30000,          DEATHMILLIS,    DEATHMILLIS,    60000
);
APVAR(IDF_GAMEMOD, 0, spawndelaycapture, DEATHMILLIS, VAR_MAX,
    5000,           5000,           30000,          30000,          30000,          30000,          30000,          DEATHMILLIS,    DEATHMILLIS,    60000
);
APVAR(IDF_GAMEMOD, 0, spawndelaydefend, DEATHMILLIS, VAR_MAX,
    5000,           5000,           30000,          30000,          30000,          30000,          30000,          DEATHMILLIS,    DEATHMILLIS,    60000
);
APVAR(IDF_GAMEMOD, 0, spawndelaygauntlet, DEATHMILLIS, VAR_MAX,
    3000,           3000,           30000,          30000,          30000,          30000,          30000,          DEATHMILLIS,    DEATHMILLIS,    60000
);
APFVAR(IDF_GAMEMOD, 0, spawndelayinstascale, 0, FVAR_MAX,
    0.5f,           0.5f,           0.75f,          0.75f,          0.75f,          0.75f,          0.75f,          1,              1
);
APVAR(IDF_GAMEMOD, 0, spawndelayspeedrun, DEATHMILLIS, VAR_MAX,
    1000,           1000,           10000,          10000,          10000,          10000,          10000,          DEATHMILLIS,    DEATHMILLIS,    60000
);
APVAR(IDF_GAMEMOD, 0, spawngrenades, 0, 2,
    0,              0,              0,              0,              0,              0,              0,              0,              0
);
APVAR(IDF_GAMEMOD, 0, spawnmines, 0, 2,
    0,              0,              0,              0,              0,              0,              0,              0,              0
);
APVAR(IDF_GAMEMOD, 0, spotdelay, 0, VAR_MAX,
    0,              0,              0,              0,              5000,           0,              0,              0,              0
);
APFVAR(IDF_GAMEMOD, 0, spotradius, 0, FVAR_MAX,
    0,              0,              0,              0,              512,            0,              0,              0,              0
);
APVAR(IDF_GAMEMOD, 0, teamdamage, 0, A_T_ALL,
    A_T_PLAYER,     A_T_AI,         A_T_AI,         A_T_AI,         A_T_AI,         A_T_AI,         A_T_AI,         A_T_PLAYER,     A_T_PLAYER
);
APVAR(IDF_GAMEMOD, 0, weapondeploy, -1, W_MAX-1,
    -1,             -1,             -1,             -1,             -1,             -1,             -1,             -1,             W_MELEE,        -1
);
APVAR(IDF_GAMEMOD, 0, weapongladiator, 0, W_MAX-1,
    W_CLAW,         W_CLAW,         W_RIFLE,        W_SHOTGUN,      W_SMG,          W_CLAW,         W_MELEE,        W_PISTOL,       W_ZAPPER,       W_MELEE
);
APVAR(IDF_GAMEMOD, 0, weaponinsta, 0, W_MAX-1,
    W_RIFLE,        W_RIFLE,        W_RIFLE,        W_RIFLE,        W_RIFLE,        W_CLAW,         W_MELEE,        W_RIFLE,        W_RIFLE,        W_MELEE
);
APVAR(IDF_GAMEMOD, 0, weaponkaboom, 0, W_MAX-1,
    W_GRENADE,      W_GRENADE,      W_RIFLE,        W_SHOTGUN,      W_SMG,          W_CLAW,         W_MELEE,        W_PISTOL,       W_ZAPPER,       W_MELEE
);
APVAR(IDF_GAMEMOD, 0, weaponmedieval, 0, W_MAX-1,
    W_SWORD,        W_SWORD,        W_RIFLE,        W_SHOTGUN,      W_SMG,          W_CLAW,         W_MELEE,        W_PISTOL,       W_ZAPPER,       W_MELEE
);
APVAR(IDF_GAMEMOD, 0, weaponspeedrun, 0, W_MAX-1,
    W_CLAW,         W_CLAW,         W_RIFLE,        W_SHOTGUN,      W_SMG,          W_CLAW,         W_MELEE,        W_PISTOL,       W_ZAPPER,       W_MELEE
);
APVAR(IDF_GAMEMOD, 0, weaponspawn, 0, W_MAX-1,
    W_PISTOL,       W_PISTOL,       W_RIFLE,        W_SHOTGUN,      W_SMG,          W_CLAW,         W_MELEE,        W_PISTOL,       W_ZAPPER,       W_MELEE
);
APFVAR(IDF_GAMEMOD, 0, walkscale, 0, FVAR_MAX,
    1,              1,              1,              1,              1,              1,              0.45f,          1,              1,              0.8f
);
// these are modified by gameent::configure() et al
APFVAR(IDF_GAMEMOD, 0, airtolerance, 0, FVAR_MAX,
    125,            125,            1000,           100,            125,            125,            125,            125,            125
);
APFVAR(IDF_GAMEMOD, 0, speed, 0, FVAR_MAX,
    100,            100,            0,              100,            150,            50,             110,            150,            150,            150
);
APFVAR(IDF_GAMEMOD, 0, speedextra, FVAR_MIN, FVAR_MAX,
    0,              0,              0,              0,              0,              0,              0,              0,              0
);
APFVAR(IDF_GAMEMOD, 0, speedprize, 0, FVAR_MAX,
    1,              1,              1,              1,              1,              1,              1,              1,              0.5f
);
APVAR(IDF_GAMEMOD, 0, sprinttime, 0, VAR_MAX,
    1000,           1000,           1000,           1000,           1000,           1000,           VAR_MAX,        1000,           1000
);
APFVAR(IDF_GAMEMOD, 0, impulsespeed, 0, FVAR_MAX,
    75,             75,             0,              75,             75,             50,             75,             75,             75
);
APFVAR(IDF_GAMEMOD, 0, impulsespeedextra, FVAR_MIN, FVAR_MAX,
    0,              0,              0,              0,              0,              0,              0,              0,              0
);
APFVAR(IDF_GAMEMOD, 0, weight, 0, FVAR_MAX,
    250,            250,            250,            250,            100,            200,            250,            0,              100
);
APFVAR(IDF_GAMEMOD, 0, weightextra, FVAR_MIN, FVAR_MAX,
    0,              0,              0,              0,              0,              0,              0,              0,              0
);
APFVAR(IDF_GAMEMOD, 0, buoyancy, 0, FVAR_MAX,
    500,            500,            0,              500,            0,              400,            500,            0,              0
);
APFVAR(IDF_GAMEMOD, 0, buoyancyextra, FVAR_MIN, FVAR_MAX,
    0,              0,              0,              0,              0,              0,              0,              0,              0
);

#ifndef STANDALONE
struct mixer
{
    char *id, *name, *tpname, *fpname;
    bool tpload, fpload;
    Texture *tptex, *fptex;

    mixer() : id(NULL), name(NULL), tpname(NULL), fpname(NULL), tpload(false), fpload(false), tptex(NULL), fptex(NULL) {}
    ~mixer()
    {
        if(id) delete[] id;
        if(name) delete[] name;
        if(tpname) delete[] tpname;
        if(fpname) delete[] fpname;
    }

    void cleanup()
    {
        tptex = fptex = NULL;
        tpload = fpload = false;
    }

    // each channel of a mixer is a colour, so a single channel texture can't be one
    void checktex(Texture *&t, const char *texname)
    {
        if(!t || t == notexture) return;
        t->wanted = assetworld;
        if(texturebroken(t)) t = notexture;
        else if(t->bpp && t->bpp <= 2) // which its header says before it has loaded
        {
            conoutf(colourred, "Error: mixer %s needs an RGBA texture: %s", id, texname);
            t = NULL;
        }
    }

    Texture *loadtex(bool fp)
    {
        assetowner owner(ASSET_SKIN);
        if(!engineready) return fp ? fptex : tptex;

        if(!tpload)
        {
            tptex = textureload(tpname, 0, true, false, false, TEXKIND_DATA);
            tpload = true;
        }
        checktex(tptex, tpname);
        if(fp && !fpload)
        {
            fptex = fpname && *fpname ? textureload(fpname, 0, true, false, false, TEXKIND_DATA) : tptex;
            fpload = true;
        }
        if(fp) checktex(fptex, fpname && *fpname ? fpname : tpname);

        return fp ? fptex : tptex;
    }

    void setnames(const char *d, const char *n, const char *t, const char *f)
    {
        id = newstring(d);
        name = newstring(n);
        tpname = newstring(t);
        fpname = f && *f ? newstring(f) : NULL;
    }
};
#ifdef CPP_GAME_MAIN
vector<mixer> mixers;
#else
extern vector<mixer> mixers;
#endif
#endif

// WARNING: ensure this value is less than or equal to TAG_MAX (see above)
#define VANITYMAX 16 // at most MAXLOOKPARTS
// WARNING: ensure this value is at least equal to VANITYMAX (currently only needs 14 of them), plus the vanities being replaced
#define ATTACHMENTMAX (16+VANITYMAX)

struct vanity
{
    int type, cond, style, place; // place is the player's tag nearest to the one it's worn on, or -1
    char *ref, *model, *proj, *name, *tag;
    vector<char *> files;

    vanity() : type(-1), cond(0), style(0), place(-1), ref(NULL), model(NULL), proj(NULL), name(NULL), tag(NULL) {}
    vanity(int t, const char *r, const char *n, const char *g, int c, int s) : type(t), cond(c), style(s), place(-1), ref(newstring(r)), model(NULL), proj(NULL), name(newstring(n)), tag(newstring(g)) { setmodel(r); }
    ~vanity()
    {
        if(ref) delete[] ref;
        if(model) delete[] model;
        if(proj) delete[] proj;
        if(name) delete[] name;
        if(tag) delete[] tag;
        files.deletearrays();
    }

    void setmodel(const char *r)
    {
        if(model) delete[] model;
        defformatstring(m, "vanities/%s", r);
        model = newstring(m);
        if(proj) delete[] proj;
        formatstring(m, "%s/proj", model);
        proj = newstring(m);
    }
};
#ifdef CPP_GAME_MAIN
vector<vanity> vanities;
vector<char *> vanitytypetags;
#else
extern vector<vanity> vanities;
extern vector<char *> vanitytypetags;
#endif
