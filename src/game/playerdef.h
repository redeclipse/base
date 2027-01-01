#ifdef CPP_GAME_SERVER
#define PD_PREFIX sv_
#define PD_DECLARE(a,b) a = { b };
#else // CPP_GAME_SERVER
#define PD_PREFIX
#ifdef CPP_GAME_MAIN
#define PD_DECLARE(a,b) a = { b };
#else // CPP_GAME_MAIN
#define PD_DECLARE(a,b) extern a;
#endif // CPP_GAME_MAIN
#endif // CPP_GAME_SERVER

// the last value is the janitor's, and a worm that differs from it adds its own after that
#define PD_JANITOR(janitor0, ...) janitor0
#define PD_WORM(janitor0, worm0, ...) worm0
#define PD_SPLIT(x) x // Visual Studio passes __VA_ARGS__ on as one argument otherwise

#define APVAR(flags, level, name, mn, mx, player0, bot0, turret0, grunt0, drone0, roller0, dancer0, hazard0, ...) \
    GVAR(flags, level, player##name, mn, player0, mx); \
    GVAR(flags, level, bot##name, mn, bot0, mx); \
    GVAR(flags, level, turret##name, mn, turret0, mx); \
    GVAR(flags, level, grunt##name, mn, grunt0, mx); \
    GVAR(flags, level, drone##name, mn, drone0, mx); \
    GVAR(flags, level, roller##name, mn, roller0, mx); \
    GVAR(flags, level, dancer##name, mn, dancer0, mx); \
    GVAR(flags, level, hazard##name, mn, hazard0, mx); \
    GVAR(flags, level, janitor##name, mn, PD_SPLIT(PD_JANITOR(__VA_ARGS__, 0)), mx); \
    GVAR(flags, level, worm##name, mn, PD_SPLIT(PD_WORM(__VA_ARGS__, __VA_ARGS__, 0)), mx); \
    PD_DECLARE(int *EXPAND(PD_PREFIX, actor_stat_##name)[], \
        &EXPAND(PD_PREFIX, player##name) NEXTARG \
        &EXPAND(PD_PREFIX, bot##name) NEXTARG \
        &EXPAND(PD_PREFIX, turret##name) NEXTARG \
        &EXPAND(PD_PREFIX, grunt##name) NEXTARG \
        &EXPAND(PD_PREFIX, drone##name) NEXTARG \
        &EXPAND(PD_PREFIX, roller##name) NEXTARG \
        &EXPAND(PD_PREFIX, dancer##name) NEXTARG \
        &EXPAND(PD_PREFIX, hazard##name) NEXTARG \
        &EXPAND(PD_PREFIX, janitor##name) NEXTARG \
        &EXPAND(PD_PREFIX, worm##name) \
    );

#define APFVAR(flags, level, name, mn, mx, player0, bot0, turret0, grunt0, drone0, roller0, dancer0, hazard0, ...) \
    GFVAR(flags, level, player##name, mn, player0, mx); \
    GFVAR(flags, level, bot##name, mn, bot0, mx); \
    GFVAR(flags, level, turret##name, mn, turret0, mx); \
    GFVAR(flags, level, grunt##name, mn, grunt0, mx); \
    GFVAR(flags, level, drone##name, mn, drone0, mx); \
    GFVAR(flags, level, roller##name, mn, roller0, mx); \
    GFVAR(flags, level, dancer##name, mn, dancer0, mx); \
    GFVAR(flags, level, hazard##name, mn, hazard0, mx); \
    GFVAR(flags, level, janitor##name, mn, PD_SPLIT(PD_JANITOR(__VA_ARGS__, 0)), mx); \
    GFVAR(flags, level, worm##name, mn, PD_SPLIT(PD_WORM(__VA_ARGS__, __VA_ARGS__, 0)), mx); \
    PD_DECLARE(float *EXPAND(PD_PREFIX, actor_stat_##name)[], \
        &EXPAND(PD_PREFIX, player##name) NEXTARG \
        &EXPAND(PD_PREFIX, bot##name) NEXTARG \
        &EXPAND(PD_PREFIX, turret##name) NEXTARG \
        &EXPAND(PD_PREFIX, grunt##name) NEXTARG \
        &EXPAND(PD_PREFIX, drone##name) NEXTARG \
        &EXPAND(PD_PREFIX, roller##name) NEXTARG \
        &EXPAND(PD_PREFIX, dancer##name) NEXTARG \
        &EXPAND(PD_PREFIX, hazard##name) NEXTARG \
        &EXPAND(PD_PREFIX, janitor##name) NEXTARG \
        &EXPAND(PD_PREFIX, worm##name) \
    );

#define APSVAR(flags, level, name, player0, bot0, turret0, grunt0, drone0, roller0, dancer0, hazard0, ...) \
    GSVAR(flags, level, player##name, player0); \
    GSVAR(flags, level, bot##name, bot0); \
    GSVAR(flags, level, turret##name, turret0); \
    GSVAR(flags, level, grunt##name, grunt0); \
    GSVAR(flags, level, drone##name, drone0); \
    GSVAR(flags, level, roller##name, roller0); \
    GSVAR(flags, level, dancer##name, dancer0); \
    GSVAR(flags, level, hazard##name, hazard0); \
    GSVAR(flags, level, janitor##name, PD_SPLIT(PD_JANITOR(__VA_ARGS__, 0))); \
    GSVAR(flags, level, worm##name, PD_SPLIT(PD_WORM(__VA_ARGS__, __VA_ARGS__, 0))); \
    PD_DECLARE(char **EXPAND(PD_PREFIX, actor_stat_##name)[], \
        &EXPAND(PD_PREFIX, player##name) NEXTARG \
        &EXPAND(PD_PREFIX, bot##name) NEXTARG \
        &EXPAND(PD_PREFIX, turret##name) NEXTARG \
        &EXPAND(PD_PREFIX, grunt##name) NEXTARG \
        &EXPAND(PD_PREFIX, drone##name) NEXTARG \
        &EXPAND(PD_PREFIX, roller##name) NEXTARG \
        &EXPAND(PD_PREFIX, dancer##name) NEXTARG \
        &EXPAND(PD_PREFIX, hazard##name) NEXTARG \
        &EXPAND(PD_PREFIX, janitor##name) NEXTARG \
        &EXPAND(PD_PREFIX, worm##name) \
    );

#define AISEEMAX 450 // most milliseconds behind an enemy an actor can be set to see it, which MAXSEEN samples must cover

// settings only AI actors read, so there is no player version and the player's slot reads the bot's
#define AIVAR(flags, level, name, mn, mx, bot0, turret0, grunt0, drone0, roller0, dancer0, hazard0, ...) \
    GVAR(flags, level, bot##name, mn, bot0, mx); \
    GVAR(flags, level, turret##name, mn, turret0, mx); \
    GVAR(flags, level, grunt##name, mn, grunt0, mx); \
    GVAR(flags, level, drone##name, mn, drone0, mx); \
    GVAR(flags, level, roller##name, mn, roller0, mx); \
    GVAR(flags, level, dancer##name, mn, dancer0, mx); \
    GVAR(flags, level, hazard##name, mn, hazard0, mx); \
    GVAR(flags, level, janitor##name, mn, PD_SPLIT(PD_JANITOR(__VA_ARGS__, 0)), mx); \
    GVAR(flags, level, worm##name, mn, PD_SPLIT(PD_WORM(__VA_ARGS__, __VA_ARGS__, 0)), mx); \
    PD_DECLARE(int *EXPAND(PD_PREFIX, actor_stat_##name)[], \
        &EXPAND(PD_PREFIX, bot##name) NEXTARG \
        &EXPAND(PD_PREFIX, bot##name) NEXTARG \
        &EXPAND(PD_PREFIX, turret##name) NEXTARG \
        &EXPAND(PD_PREFIX, grunt##name) NEXTARG \
        &EXPAND(PD_PREFIX, drone##name) NEXTARG \
        &EXPAND(PD_PREFIX, roller##name) NEXTARG \
        &EXPAND(PD_PREFIX, dancer##name) NEXTARG \
        &EXPAND(PD_PREFIX, hazard##name) NEXTARG \
        &EXPAND(PD_PREFIX, janitor##name) NEXTARG \
        &EXPAND(PD_PREFIX, worm##name) \
    );

#define AIFVAR(flags, level, name, mn, mx, bot0, turret0, grunt0, drone0, roller0, dancer0, hazard0, ...) \
    GFVAR(flags, level, bot##name, mn, bot0, mx); \
    GFVAR(flags, level, turret##name, mn, turret0, mx); \
    GFVAR(flags, level, grunt##name, mn, grunt0, mx); \
    GFVAR(flags, level, drone##name, mn, drone0, mx); \
    GFVAR(flags, level, roller##name, mn, roller0, mx); \
    GFVAR(flags, level, dancer##name, mn, dancer0, mx); \
    GFVAR(flags, level, hazard##name, mn, hazard0, mx); \
    GFVAR(flags, level, janitor##name, mn, PD_SPLIT(PD_JANITOR(__VA_ARGS__, 0)), mx); \
    GFVAR(flags, level, worm##name, mn, PD_SPLIT(PD_WORM(__VA_ARGS__, __VA_ARGS__, 0)), mx); \
    PD_DECLARE(float *EXPAND(PD_PREFIX, actor_stat_##name)[], \
        &EXPAND(PD_PREFIX, bot##name) NEXTARG \
        &EXPAND(PD_PREFIX, bot##name) NEXTARG \
        &EXPAND(PD_PREFIX, turret##name) NEXTARG \
        &EXPAND(PD_PREFIX, grunt##name) NEXTARG \
        &EXPAND(PD_PREFIX, drone##name) NEXTARG \
        &EXPAND(PD_PREFIX, roller##name) NEXTARG \
        &EXPAND(PD_PREFIX, dancer##name) NEXTARG \
        &EXPAND(PD_PREFIX, hazard##name) NEXTARG \
        &EXPAND(PD_PREFIX, janitor##name) NEXTARG \
        &EXPAND(PD_PREFIX, worm##name) \
    );

#define A(atyp,name) (*EXPAND(PD_PREFIX, actor_stat_##name[clamp(atyp, 0, int(A_MAX)-1)]))
