struct gameent;

namespace ai
{
    const int WAYPOINTVERSION   = 2;
    const int MAXWAYPOINTS      = USHRT_MAX - 2;
    const int MAXWAYPOINTLINKS  = 6;
    const int WAYPOINTRADIUS    = 16;

    const float MINWPDIST       = 8.f;     // is on top of
    const float CLOSEDIST       = 64.f;    // is close
    const float RETRYDIST       = 128.f;   // is close when retrying
    const float FARDIST         = 256.f;   // too far to remap close
    const float JUMPMIN         = 3.f;     // decides to jump
    const float JUMPMAX         = 32.f;    // max jump
    const float SIGHTMIN        = 128.f;   // minimum line of sight
    const float SIGHTMAX        = 1024.f;  // maximum line of sight
    const float ALERTMIN        = 64.f;    // minimum alert distance
    const float ALERTMAX        = 512.f;   // maximum alert distance
    const float SWEEPMAX        = 180.f;   // most degrees a second a target crossing the view adds to how far off a correction of the aim lands
    const float SWEEPSETTLE     = 0.6f;    // the share of that gone once the target has kept its course for a while
    const int SWEEPTIME         = 1500;    // milliseconds of keeping its course that takes
    const int SEENSTEP          = 10;      // least milliseconds between the samples kept of how an enemy in sight moved
    const int MAXSEEN           = 64;      // samples kept, enough to reach back AISEEMAX
    const int SEENGAP           = 250;     // milliseconds out of sight after which what was seen of an enemy before no longer counts
    const int AVOIDDELAY        = 100;     // milliseconds between rebuilding the list of things bots steer clear of
    const float LEADMAX         = 1.f;     // most seconds of flight a bot leads a target by, so a slow shot doesn't send its aim far off
    const int LEADSOLVE         = 3;       // passes solving where a moving target and the shot meet
    const float LEADMOVE        = 10.f;    // speed below which a target counts as standing still when judging its lead

    extern int waypointversion;
    struct waypoint
    {
        vec o;
        float curscore, estscore;
        int pull, drag;
        ushort route, prev;
        ushort links[MAXWAYPOINTLINKS];

        waypoint() {}
        waypoint(const vec &o, int p = 0) : o(o), pull(p), drag(0), route(0) { memset(links, 0, sizeof(links)); }

        int score() const { return int(curscore) + int(estscore); }

        int weight(bool mod = true)
        {
            if(pull < 0) return -1;
            int r = int(pull*aiweightpull);
            if(mod && aiweightdrag) r += int(drag/float(aiweightdrag));
            return r;
        }

        int find(int wp)
        {
            loopi(MAXWAYPOINTLINKS) if(links[i] == wp) return i;
            return -1;
        }

        bool haslinks() { return links[0]!=0; }
    };
    extern vector<waypoint> waypoints;

    extern bool clipped(const vec &o, bool full = true);

    static inline bool iswaypoint(int n)
    {
        return n > 0 && n < waypoints.length();
    }

    struct oldwaypoint
    {
        vec o;
        int ent;
        linkvector links;
    };
    extern vector<oldwaypoint> oldwaypoints;

    extern int showwaypoints, dropwaypoints;
    extern int closestwaypoint(const vec &pos, float mindist = CLOSEDIST, bool links = true);
    extern void findwaypointswithin(const vec &pos, float mindist, float maxdist, vector<int> &results);
    extern void inferwaypoints(gameent *d, const vec &o, const vec &v, float mindist = ai::CLOSEDIST);
    extern void delwaypoint(int n = -1);

    struct avoidset
    {
        struct obstacle
        {
            void *owner;
            int numwaypoints;
            float above;

            obstacle(void *owner, float above = -1) : owner(owner), numwaypoints(0), above(above) {}
        };

        vector<obstacle> obstacles;
        vector<int> waypoints;

        void clear()
        {
            obstacles.setsize(0);
            waypoints.setsize(0);
        }

        void add(void *owner, float above)
        {
            obstacles.add(obstacle(owner, above));
        }

        void add(void *owner, float above, int wp)
        {
            if(obstacles.empty() || owner != obstacles.last().owner) add(owner, above);
            obstacles.last().numwaypoints++;
            waypoints.add(wp);
        }

        void add(avoidset &avoid)
        {
            waypoints.put(avoid.waypoints.getbuf(), avoid.waypoints.length());
            loopv(avoid.obstacles)
            {
                obstacle &o = avoid.obstacles[i];
                if(obstacles.empty() || o.owner != obstacles.last().owner) add(o.owner, o.above);
                obstacles.last().numwaypoints += o.numwaypoints;
            }
        }

        void avoidnear(void *owner, float above, const vec &pos, float limit);

        #define loopavoid(v, d, body) \
            if(!(v).obstacles.empty()) \
            { \
                int cur = 0; \
                loopv((v).obstacles) \
                { \
                    const ai::avoidset::obstacle &ob = (v).obstacles[i]; \
                    int next = cur + ob.numwaypoints; \
                    if(ob.owner != d) \
                    { \
                        for(; cur < next; cur++) \
                        { \
                            int wp = (v).waypoints[cur]; \
                            body; \
                        } \
                    } \
                    cur = next; \
                } \
            }

        bool find(int n, gameent *d) const
        {
            loopavoid(*this, d, { if(wp == n) return true; });
            return false;
        }

        int remap(gameent *d, int n, vec &pos, bool retry = false);
    };

    extern bool route(gameent *d, int node, int goal, vector<int> &route, const avoidset &obstacles, int retries = 0);
    extern void navigate();
    extern void clearwaypoints(bool full = false);
    extern bool loadwaypoints(bool force = false, const char *mname = NULL);
    extern void savewaypoints(bool force = false, const char *mname = NULL);
    extern void loadwaypointsnapshot(stream *f);
    extern void savewaypointsnapshot(stream *f);
    extern bool importwaypoints();
    extern bool getwaypoints(bool force = false, const char *mname = NULL, bool check = true);

    // ai state information for the owner client
    enum
    {
        AI_S_WAIT = 0,      // waiting for next command
        AI_S_DEFEND,        // defend goal target
        AI_S_PURSUE,        // pursue goal target
        AI_S_INTEREST,      // interest in goal entity
        AI_S_OVERRIDE,      // overridden to do a specific thing
        AI_S_MAX
    };

    enum
    {
        AI_T_NODE,
        AI_T_ACTOR,
        AI_T_AFFINITY,
        AI_T_ENTITY,
        AI_T_DROP,
        AI_T_JUNK,
        AI_T_HOME,
        AI_T_COVER,
        AI_T_WATER,
        AI_T_MAX
    };

    enum
    {
        AI_A_NORMAL = 0,
        AI_A_IDLE,
        AI_A_LOCKON,
        AI_A_PROTECT,
        AI_A_HASTE,
        AI_A_MAX
    };

    enum
    {
        AI_O_STAND = 0,
        AI_O_CROUCH,
        AI_O_DANCE,
        AI_O_HACKED,
        AI_O_MAX
    };

    struct interest
    {
        int state, node, target, targtype, acttype, overridetype, priority;
        float score, weight, tolerance;
        bool team;
        interest() : state(-1), node(-1), target(-1), targtype(-1), acttype(AI_A_NORMAL), overridetype(-1), priority(0), score(0.f), weight(1.f), tolerance(1.f), team(false) {}
        ~interest() {}

        // the score is the distance times how much this kind of interest is worth, lowest first, within its priority, highest first
        void setscore(float dist, float w) { weight = w; score = dist * w; }

        static bool compare(const interest &a, const interest &b)
        {
            if(a.priority != b.priority) return a.priority > b.priority;
            return a.score < b.score;
        }
    };

    struct aistate
    {
        int type, millis, started, targtype, target, acttype, owner, overridetype;
        bool override;

        aistate(int m, int t, int r = -1, int v = -1, int a = AI_A_NORMAL, int o = -1, int y = -1) :
            type(t), millis(m), started(m), targtype(r), target(v), acttype(a), owner(o), overridetype(y)
        {
            reset();
        }
        ~aistate() {}

        void reset()
        {
            acttype = AI_A_NORMAL;
            override = false;
        }
    };

    const int NUMPREVNODES = 8;

    enum { AI_U_CLEAR = 0, AI_U_DOUSESELF, AI_U_SHOVE, AI_U_OBJECTIVE, AI_U_DOUSE, AI_U_STICKY, AI_U_MAX }; // the purposes a bot uses a weapon as a tool for, first to last
    enum { AI_R_ALT = 0, AI_R_CARELESS, AI_R_TOPUP, AI_R_SWAP, AI_R_MAX }; // a bot's dice for its next shot
    enum { AI_P_AGGRESSION = 0, AI_P_RANGE, AI_P_STRAFE, AI_P_WATCH, AI_P_FLICK, AI_P_AGILITY, AI_P_OBJECTIVE, AI_P_TEAMWORK, AI_P_SCAVENGE, AI_P_PATIENCE, AI_P_COMPOSURE, AI_P_HEAD, AI_P_LEAD, AI_P_MAX }; // a bot's personality, each from 0 to 1

    struct aiknown
    {
        int enemy, millis;
        vec pos;
    };

    struct aiseen
    {
        int millis;
        vec pos, vel;
    };

    struct aiinfo
    {
        vector<aistate> state;
        vector<int> route;
        vec target, spot, views, aimpos, bottom, lookpos, alertpos, seenpos, seenvel, leaddir, throwat, steerpos, toolat;
        float turnvel[2], trackvel[2], tracklast[2], turnleft, traits[AI_P_MAX], mood, aimmiss[2], climbdist;
        int moodmillis, itemgoal, itemgoalat;
        vector<int> items; // weapons this actor believes are waiting, from seeing them or hearing them announced
        int enemy, enemyseen, enemymillis, prevnodes[NUMPREVNODES], targnode, targlast, targtime, targseq,
            lastrun, lastaction, lastcheck, jumpseed, blocktime, blockseq, blocklast, lastmelee, lastturn, lastbottom, fleeseen,
            rollshot, rolls[AI_R_MAX], strafedir, strafemillis, lostmillis, lostnode, reactto, reactmillis, trackenemy,
            lookmillis, lookuntil, lookkind, glancemillis, dodgemillis, dodgeat, covernode, coverlast, covertry, fightenemy, fightstand, chaseenemy, chasing, steernode, steermillis, steered, steerlen, steerdest, throwweap, throwmillis, throwpress, throwstart, panicmillis, backupmillis, settlemillis, fidgetmillis, fidgetkind, fidgetuntil, alertmillis, alertlast, alerthurt, alertcheck, seenmillis, seenenemy, seencount, seennext, coursemillis, correctmillis, onmillis, onenemy,
            toolkind, toolweap, toolalt, toolkey, toolseen, toolskip, toolnotice, toolcheck, toolstart, toolpress, waternode, waterburn, watercheck, closemillis, outmillis, outenemy, kickmillis, kickcheck, kickenemy, climbnode, climbmillis;
        float targyaw, targpitch;
        bool dontmove, tryreset, dodgeblunder, fleeblunder;
        aiseen seen[MAXSEEN]; // how the enemy in sight has moved lately, a ring of seencount samples with the next going in at seennext
        vector<ivec2> spots; // who this actor last spotted, and when
        vector<aiknown> known; // where this actor last saw, heard or felt each enemy, and when
        avoidset obstacles;

        aiinfo()
        {
            clean();
            reset();
            loopk(3) views[k] = aimpos[k] = 0.f;
            loopk(AI_P_MAX) traits[k] = 0.5f;
            mood = 0; // kept through deaths, so not in clean()
            moodmillis = itemgoalat = 0;
            itemgoal = -1;
        }
        ~aiinfo() {}

        void clean()
        {
            lastaction = lastcheck = enemyseen = enemymillis = 0;
            blocktime = blockseq = blocklast = targtime = targseq = 0;
            lastmelee = lastturn = lastbottom = fleeseen = 0;
            dodgeblunder = fleeblunder = false;
            rollshot = lostnode = -1;
            strafedir = strafemillis = lostmillis = reactmillis = 0;
            reactto = trackenemy = seenenemy = covernode = steernode = fightenemy = chaseenemy = -1;
            fightstand = chasing = 0;
            steermillis = steered = steerlen = 0;
            steerdest = -1;
            coverlast = covertry = throwmillis = throwpress = throwstart = panicmillis = backupmillis = settlemillis = fidgetmillis = fidgetkind = fidgetuntil = 0;
            throwweap = -1;
            toolkind = toolweap = toolkey = toolseen = toolskip = waternode = climbnode = outenemy = kickenemy = -1;
            toolalt = toolnotice = toolcheck = toolstart = toolpress = waterburn = watercheck = closemillis = outmillis = climbmillis = kickmillis = kickcheck = 0;
            toolat = vec(0, 0, 0);
            lookmillis = lookuntil = lookkind = glancemillis = dodgemillis = dodgeat = alertmillis = alertlast = alerthurt = alertcheck = seenmillis = 0;
            loopk(2) turnvel[k] = trackvel[k] = tracklast[k] = 0;
            seenvel = leaddir = vec(0, 0, 0);
            aimmiss[0] = aimmiss[1] = climbdist = 0;
            seencount = seennext = coursemillis = correctmillis = onmillis = 0;
            onenemy = -1;
            known.setsize(0);
            turnleft = 0;
            loopi(AI_R_MAX) rolls[i] = 0;
            lastrun = jumpseed = lastmillis;
            targnode = targlast = enemy = -1;
        }

        void clear(bool tryit = false)
        {
            if(tryit) memset(prevnodes, -1, sizeof(prevnodes));
            route.setsize(0);
            lastcheck = 0;
        }

        void reset(bool tryit = false, bool keepowner = true)
        {
            clear(tryit);
            vector<aistate> keep;
            if(keepowner) loopv(state) if(state[i].owner >= 0) keep.add(state[i]);
            state.setsize(0);
            addstate(AI_S_WAIT);
            if(keepowner) loopv(keep) state.add(keep[i]);
            tryreset = false;
        }

        bool hasprevnode(int n) const
        {
            loopi(NUMPREVNODES) if(prevnodes[i] == n) return true;
            return false;
        }

        void addprevnode(int n)
        {
            if(!hasprevnode(n))
            {
                memmove(&prevnodes[1], prevnodes, sizeof(prevnodes) - sizeof(prevnodes[0]));
                prevnodes[0] = n;
                lastcheck = 0;
            }
        }

        aistate &addstate(int t, int r = -1, int v = -1, int a = AI_A_NORMAL, int o = -1, int y = -1)
        {
            return state.add(aistate(lastmillis, t, r, v, a, o, y));
        }

        void removestate(int index = -1)
        {
            if(index < 0) state.pop();
            else if(state.inrange(index)) state.remove(index);
            if(!state.length()) addstate(AI_S_WAIT);
        }

        aistate &getstate(int idx = -1)
        {
            if(state.inrange(idx)) return state[idx];
            return state.last();
        }

        aistate &switchstate(aistate &b, int t, int r = -1, int v = -1, int a = AI_A_NORMAL, int o = -1, int y = -1)
        {
            if(((b.type == t && b.targtype == r) || (b.type == AI_S_INTEREST && b.targtype == AI_T_NODE)) && b.owner == o)
            { // wandering is given up for the new task in place, anything else is only updated if it's the same kind of task
                if(b.type != t || b.targtype != r || b.target != v) b.started = lastmillis; // re-selecting the same task doesn't restart it
                b.type = t;
                b.targtype = r;
                b.millis = lastmillis;
                b.target = v;
                b.acttype = a;
                b.owner = o;
                b.overridetype = y;
                b.reset();
                return b;
            }
            return addstate(t, r, v, a, o, y);
        }
    };

    extern avoidset obstacles, wpavoid;
    extern vec aitarget;
    extern int aidebug, showaiinfo;

    extern void savemap(bool force = false, const char *mname = "");
    extern void startmap(bool empty);

    extern void setviews(gameent *d);
    extern void setpersonality(gameent *d);
    extern float objectivefocus(gameent *d);

    extern vec getbottom(gameent *d);
    extern bool targetable(gameent *d, gameent *e, bool solid = false);
    extern bool cansee(gameent *d, vec &x, vec &y, bool force = false, vec &targ = aitarget);
    extern bool altfire(gameent *d, gameent *e);
    extern int weappref(gameent *d);

    extern void init(gameent *d, int at, int et, int on, int sk, int bn, char *name, int tm, int c1, int c2, int md, const char *vn, const char *mx, vector<int> &lweaps);

    extern bool badhealth(gameent *d);
    extern int checkothers(vector<int> &targets, gameent *d = NULL, int state = -1, int targtype = -1, int target = -1, bool teams = false, int *members = NULL);
    extern bool makeroute(gameent *d, aistate &b, int node, bool changed = true, int retries = 0, float dist = CLOSEDIST);
    extern bool makeroute(gameent *d, aistate &b, const vec &pos, bool changed = true, int retries = 0, float dist = CLOSEDIST);
    extern bool randomnode(gameent *d, aistate &b, const vec &pos, float guard = ALERTMIN, float wander = ALERTMAX);
    extern bool randomnode(gameent *d, aistate &b, float guard = ALERTMIN, float wander = ALERTMAX);
    extern bool violence(gameent *d, aistate &b, gameent *e, int pursue = 0);

    extern bool patrol(gameent *d, aistate &b, const vec &pos, float guard = CLOSEDIST, float wander = FARDIST, int walk = 1, bool retry = false);
    extern bool defense(gameent *d, aistate &b, const vec &pos, float guard = CLOSEDIST, float wander = FARDIST, int walk = 0, int actoverride = -1);

    extern void respawned(gameent *d, bool local, int ent = -1);
    extern void hacked(gameent *d, int param = -1);
    extern void damaged(gameent *d, gameent *e, int weap, int flags, int damage);
    extern void spotted(gameent *d, gameent *e);
    extern void killed(gameent *d, gameent *e);
    extern void leftplay(gameent *e);
    extern void itemspawned(int ent, int spawned);
    extern void update();
    extern void avoid();
    extern void think(gameent *d, bool run);
    extern void render();

    extern void scanchat(gameent *d, gameent *t, int flags, const char *text);
};
