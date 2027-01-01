// WARNING * WARNING * WARNING * WARNING * WARNING * WARNING * WARNING * WARNING
//
// Before modifying this file, please read our Guidelines: ./docs/guidelines.txt
// The most recent version can be viewed at: https://redeclipse.net/guidelines
//
// If you plan on using a modified server with our server list, please talk to us
//
// WARNING * WARNING * WARNING * WARNING * WARNING * WARNING * WARNING * WARNING

#define CPP_GAME_SERVER 1
#include "game.h"
#include "errno.h"

namespace server
{
    struct srventity
    {
        vec o;
        int type;
        bool spawned, isvirtual;
        int millis, last;
        attrvector attrs, kin;

        srventity() :  o(0, 0, 0), type(NOTUSED), spawned(false), isvirtual(false), millis(0), last(0) { reset(); }
        ~srventity() { reset(); }

        void reset()
        {
            o = vec(0, 0, 0);
            attrs.shrink(0);
            kin.shrink(0);
        }
    };
    vector<srventity> sents;

    int virtweapent(int weap)
    {
        loopvrev(sents) // reverse to use virtuals first
        {
            if(!sents[i].isvirtual) break; // virtuals are at the end
            if(sents[i].type == WEAPON && sents[i].attrs[0] == weap)
                return i;
        }

        loopv(sents)
            if(sents[i].type == WEAPON && sents[i].attrs[0] == weap)
                return i;

        return -1;
    }

    struct clientinfo;

    struct gameevent
    {
        virtual ~gameevent() {}
        virtual bool flush(clientinfo *ci, int fmillis);
        virtual void process(clientinfo *ci) {}
        virtual bool keepable() const { return false; }
        virtual int cost() const { return 1; }
    };

    struct timedevent : gameevent
    {
        int millis;
        bool flush(clientinfo *ci, int fmillis);
    };

    struct shotevent : timedevent
    {
        int id, weap, flags, scale, target, num;
        ivec from, dest;
        vector<shotmsg> shots;
        int cost() const { return 1+shots.length(); }
        void process(clientinfo *ci);
    };

    struct switchevent : timedevent
    {
        int id, weap;
        void process(clientinfo *ci);
    };

    struct cookevent : timedevent
    {
        int id, weap, etype, offtime;
        void process(clientinfo *ci);
    };

    struct dropevent : timedevent
    {
        int id, weap;
        void process(clientinfo *ci);
    };

    struct reloadevent : timedevent
    {
        int id, weap;
        void process(clientinfo *ci);
    };

    struct hitset
    {
        int flags, proj, target;
        union
        {
            int rays;
            int dist;
        };
        ivec dir, vel;
    };

    struct destroyevent : timedevent
    {
        int id, type, weap, fromweap, fromflags, flags, radial, scale;
        vector<hitset> hits;
        bool keepable() const { return true; }
        int cost() const { return 1+hits.length(); }
        void process(clientinfo *ci);
    };

    struct suicideevent : gameevent
    {
        int flags, material;
        void process(clientinfo *ci);
    };

    struct useevent : timedevent
    {
        int id, cn, ent;
        void process(clientinfo *ci);
    };

    struct stickyevent : timedevent
    {
        int id, weap, flags, target;
        ivec norm, pos;
        bool keepable() const { return true; }
        void process(clientinfo *ci);
    };

    int servprojid = 0;
    int getprojid()
    {
        servprojid++;
        if(servprojid <= 0) servprojid = 1;
        return servprojid;
    }

    struct projectile
    {
        int id, ammo;

        projectile(int n, int a) : id(n), ammo(a) {}
        ~projectile() {}
    };

    struct projectilestate
    {
        vector<projectile> projs;

        projectilestate() { reset(); }

        void reset() { projs.shrink(0); }

        void add(int id, int ammo = -1)
        {
            projs.add(projectile(id, ammo));
        }

        bool remove(int id)
        {
            loopv(projs) if(projs[i].id == id)
            {
                projs.remove(i);
                return true;
            }
            return false;
        }

        int removeall(int id)
        {
            int count = 0;
            loopvrev(projs) if(projs[i].id == id)
            {
                projs.remove(i);
                count++;
            }
            return count;
        }

        bool find(int id)
        {
            loopv(projs) if(projs[i].id == id) return true;
            return false;
        }

        void values(int id, int &a)
        {
            a = -1;
            loopv(projs) if(projs[i].id == id)
            {
                a = projs[i].ammo;
                return;
            }
        }
    };

    struct dmghist
    {
        int clientnum, millis;

        dmghist() {}
        dmghist(int c, int m) : clientnum(c), millis(m) {}
        ~dmghist() {}
    };

    struct teamkill
    {
        int millis, team, points;

        teamkill() {}
        teamkill(int m, int t, int p) : millis(m), team(t), points(p) {}
        ~teamkill() {}
    };

    int gamemode = G_EDITING, mutators = 0, gamemillis = 0, gamelimit = 0;

    enum { WARN_CHAT = 0, WARN_TEAMKILL, WARN_MAX };

    struct servstate : baseent, clientstate
    {
        int rewards[2], shotdamage, damage, aireinit, lastresowner[W_R_MAX], lastresweapon[W_R_MAX], lastresflags[W_R_MAX], lasthurt;
        bool tridentthrown;
        projectilestate dropped, weapshots[W_MAX][2];
        vector<int> fraglog, fragmillis, chatmillis;
        vector<dmghist> damagelog;
        vector<teamkill> teamkills;

        int warnings[WARN_MAX][2];

        servstate() : aireinit(0), lasthurt(0), tridentthrown(false)
        {
            loopi(WARN_MAX) loopj(2) warnings[i][j] = 0;
            loopi(W_R_MAX)
            {
                lastresowner[i] = lastresweapon[i] = -1;
                lastresflags[i] = 0;
            }
        }

        int gethealth(int gamemode, int mutators, bool full = false)
        {
            if(m_insta(gamemode, mutators) && actortype != A_WORM) return 1;
    
            int hp = A(actortype, health), sweap = m_weapon(actortype, gamemode, mutators);
    
            if(actortype >= A_ENEMY && actortype != A_HAZARD && sents.inrange(spawnpoint) && sents[spawnpoint].type == ACTOR && sents[spawnpoint].attrs[7] > 0)
                hp = sents[spawnpoint].attrs[7];
    
            loopi(W_MAX) if(hasweap(i, sweap))
            {
                hp += W(i, modhealth)+(getammo(i, 0, true)*W(i, modhealthammo));
                if(i == weapselect) hp += W(i, modhealthequip);
            }
    
            hp = hp*(m_hard(gamemode, mutators) ? G(healthscalehard) : G(healthscale));
            if(full) hp = hp*(m_vampire(gamemode, mutators) ? G(maxhealthvampire) : G(maxhealth));
    
            return max(hp, 1);
        }

        bool isalive(int millis)
        {
            return state == CS_ALIVE || ((state == CS_DEAD || state == CS_WAITING) && lastdeath && millis-lastdeath <= DEATHMILLIS);
        }

        void mapchange(bool change = false)
        {
            if(state != CS_SPECTATOR) state = CS_DEAD;
            dropped.reset();
            loopi(W_MAX) loopj(2) weapshots[i][j].reset();
            clientstate::mapchange(change);
            rewards[0] = rewards[1] = shotdamage = damage = lasthurt = 0;
            fraglog.shrink(0);
            fragmillis.shrink(0);
            damagelog.shrink(0);
            teamkills.shrink(0);
            respawn(0);
        }

        void resetresidualowner(int n = -1)
        {
            if(n >= 0 && n < W_R_MAX) lastresowner[n] = -1;
            else loopi(W_R_MAX) lastresowner[i] = -1;
        }

        void respawn(int millis)
        {
            baseent::reset();
            rewards[1] = lasthurt = 0;
            tridentthrown = false;
            resetresidualowner();
            clientstate::respawn(millis);
        }

        void updatetimeplayed()
        {
            clientstate::updatetimeplayed();
        }

        int getweapent(int weap)
        {
            if(!isweap(weap)) return -1;
            if(sents.inrange(weapent[weap])) return weapent[weap];
            return virtweapent(weap);
        }

        vec feetpos(float offset = 0) const { return vec(o).add(vec(0, 0, offset)); }
        vec headpos(float offset = 0) const { return vec(o).add(vec(0, 0, offset+actors[actortype].height)); }
        vec center() const { return vec(o).add(vec(0, 0, actors[actortype].height*0.5f)); }
    };

    struct votecount
    {
        char *map;
        int mode, muts, variant, count, cn;
        votecount() {}
        votecount(char *s, int n, int m, int v, int c) : map(s), mode(n), muts(m), variant(v), count(0), cn(c) {}
    };

    #define EVENTSTAMPMAX (1<<30) // the latest a client's map clock can stamp a timed event, about 12 days
    #define CLIENTPINGMAX 9999 // the highest ping a client can report
    #define HOSTSAMPLES 8 // latency samples kept for choosing bot hosts, one per AI refresh

    struct hostlatency
    { // the median of recent samples, so a few spikes never move it and a lasting change shows through within a few
        int samples[HOSTSAMPLES], count, next;

        hostlatency() { reset(); }

        void reset() { count = next = 0; }

        void add(int millis)
        {
            samples[next] = millis;
            next = (next+1)%HOSTSAMPLES;
            if(count < HOSTSAMPLES) count++;
        }

        int median() const
        {
            int sorted[HOSTSAMPLES];
            loopi(count)
            {
                int j = i;
                for(; j > 0 && sorted[j-1] > samples[i]; j--) sorted[j] = sorted[j-1];
                sorted[j] = samples[i];
            }
            return (sorted[(count-1)/2] + sorted[count/2])/2;
        }
    };

    struct clientinfo : servstate
    {
        string name, handle, steamid, mapvote, authname, authsteam, clientmap;
        int clientnum, connectmillis, sessionid, overflow, ping, team, lastteam, lastplayerinfo, wantloadout, lastemote,
            modevote, mutsvote, variantvote, lastvote, privilege, oldprivilege, gameoffset, lastevent, eventcost, wslen, swapteam, clientcrc, connectsteam,
            mapsnap, mapsource, mapstalls, transferwarn, announcedcrc,
            setvote[MSET_MAX], lastsetvote[MSET_MAX];
        bool connected, ready, local, timesync, online, wantsmap, gettingmap, connectauth, kicked, needsresume, eventwarned, mapmarked, mapready, crcannounced, mapheld,
            timenext; // their vote for a time limit is for the next match, not the one being played
        vector<gameevent *> events;
        vector<uchar> position, messages, mapreplay, keptmessages, wskept;
        uchar *wsdata;
        vector<clientinfo *> bots;
        hostlatency latency;
        int hostmarked; // when this bot host went over the spread allowed, 0 while within it
        uint authreq;
        ENetPacket *clipboard;
        int lastclipboard, needclipboard, lastedit;
        int64_t editallowance, copycost; // the editcost this client may still spend (see chargeedit), and what pasting their copy costs

        clientinfo() : clipboard(NULL) { reset(); }
        ~clientinfo() { events.deletecontents(); cleanclipboard(); }

        void addevent(timedevent *e);

        void delevent(gameevent *e)
        {
            eventcost -= e->cost();
            delete e;
        }

        void clearevents()
        {
            events.deletecontents();
            eventcost = 0;
        }

        void mapchange(bool change = true)
        {
            mapvote[0] = '\0';
            modevote = mutsvote = -1;
            variantvote = MPV_ANY;
            loopi(MSET_MAX) { setvote[i] = -1; lastsetvote[i] = 0; }
            timenext = false;
            servstate::mapchange(change);
            clearevents();
            overflow = 0;
            ready = timesync = wantsmap = gettingmap = needsresume = eventwarned = crcannounced = mapheld = false;
            lastevent = gameoffset = lastvote = clientcrc = announcedcrc = 0;
            clearsnapshot();
            if(!change) lastteam = T_NEUTRAL;
            team = swapteam = T_NEUTRAL;
            clientmap[0] = '\0';
        }

        // a player waiting on a map snapshot has their messages kept, to replay once it has loaded
        void clearsnapshot()
        {
            mapsnap = 0;
            mapsource = -1;
            mapmarked = mapready = false;
            delete[] mapreplay.disown();
        }

        void cleanclipboard(bool fullclean = true)
        {
            if(clipboard) { if(--clipboard->referenceCount <= 0) enet_packet_destroy(clipboard); clipboard = NULL; }
            if(fullclean) lastclipboard = 0;
        }

        void reset()
        {
            ping = lastplayerinfo = wantloadout = lastemote = transferwarn = 0;
            latency.reset();
            hostmarked = 0;
            name[0] = handle[0] = steamid[0] = '\0';
            privilege = PRIV_NONE;
            oldprivilege = -1;
            connected = ready = local = online = wantsmap = gettingmap = connectauth = kicked = false;
            authreq = connectsteam = 0;
            position.setsize(0);
            messages.setsize(0);
            keptmessages.setsize(0);
            wskept.setsize(0);
            needclipboard = mapstalls = lastedit = 0;
            editallowance = copycost = 0;
            cleanclipboard();
            mapchange(false);
        }

        bool eventidle(int millis)
        { // nothing queued and no weapon still busy, charged or zoomed, so the gap to the client's clock can be brought down
            if(!events.empty()) return false;
            loopi(W_MAX) if(!weapwaited(i, millis)) return false;
            if(isweap(weapselect) && (weapstate[weapselect] == W_S_POWER || weapstate[weapselect] == W_S_ZOOM)) return false;
            return true;
        }

        int getmillis(int millis, int id)
        { // the stamp is whatever the client sent, so it is kept to what a map clock can show and the sum is done wide
            id = clamp(id, 0, EVENTSTAMPMAX);
            if(!timesync)
            {
                timesync = true;
                gameoffset = millis-id;
                return millis;
            }
            // while idle it only ever comes down, as the least delayed arrival is the truest and a late one mustn't set it
            if(millis-id < gameoffset && eventidle(millis)) gameoffset = millis-id;
            return int(clamp(int64_t(gameoffset)+id, int64_t(0), int64_t(INT_MAX)));
        }

        bool isready()
        {
            return ready && !wantsmap;
        }

        void sendburn()
        {
            sendf(-1, 1, "ri5", N_BURNRES, clientnum, burntime, burndelay, burndamage);
        }

        void sendbleed()
        {
            sendf(-1, 1, "ri5", N_BLEEDRES, clientnum, bleedtime, bleeddelay, bleeddamage);
        }

        void sendshock()
        {
            sendf(-1, 1, "ri6f2i", N_SHOCKRES, clientnum, shocktime, shockdelay, shockdamage, shockstun, shockstunscale, shockstunfall, shockstuntime);
        }

        void sendcorrode()
        {
            sendf(-1, 1, "ri5", N_CORRODERES, clientnum, corrodetime, corrodedelay, corrodedamage);
        }
    };

    struct gamelog;
    bool querysort(const clientinfo *a, const clientinfo *b);
    namespace webapi // the Event feed, game/webapi.h
    {
        extern void gamelogged(gamelog &log);
        extern void join(clientinfo *ci);
        extern void leave(clientinfo *ci, int reason);
        extern void team(clientinfo *ci);
        extern bool identify(clientinfo *ci, const char *text);
        extern bool quietlog;
        extern void frag(clientinfo *victim, clientinfo *killer, int weap, int flags);
        extern void chat(clientinfo *ci, const char *text, int flags);
        extern void mapchange();
        extern void matchended();
        extern void controlchanged(const ipinfo &c, bool added, const char *by);
        extern void checkscores();
        extern void checkpings();
        extern void checkobjectives();
        extern void writeaffinity(jsonwriter &w, int owner, bool dropped);
        extern void checkstatus();
        extern void addroutes();
    }

    #include "gamelog.h"
    struct savedscore
    {
        uint ip;
        string name, handle, steamid;
        int points, frags, deaths, spree, rewards, timeplayed, shotdamage, damage, cptime, actortype;
        int warnings[WARN_MAX][2];
        bool quarantine;
        vector<teamkill> teamkills;

        void save(clientinfo *ci)
        {
            points = ci->points;
            frags = ci->frags;
            deaths = ci->deaths;
            spree = ci->spree;
            rewards = ci->rewards[0];
            timeplayed = ci->timeplayed;
            shotdamage = ci->shotdamage;
            damage = ci->damage;
            cptime = ci->cptime;
            actortype = ci->actortype;
            loopi(WARN_MAX) loopj(2) warnings[i][j] = ci->warnings[i][j];
            quarantine = ci->quarantine;
            teamkills.shrink(0);
            loopv(ci->teamkills) teamkills.add(ci->teamkills[i]);
        }

        void restore(clientinfo *ci)
        {
            ci->points = points;
            ci->frags = frags;
            ci->deaths = deaths;
            ci->spree = spree;
            ci->rewards[0] = rewards;
            ci->timeplayed = timeplayed;
            ci->shotdamage = shotdamage;
            ci->damage = damage;
            ci->cptime = cptime;
            loopi(WARN_MAX) loopj(2) ci->warnings[i][j] = warnings[i][j];
            ci->quarantine = quarantine;
            ci->teamkills.shrink(0);
            loopv(teamkills) ci->teamkills.add(teamkills[i]);
        }

        void mapchange()
        {
            points = frags = spree = rewards = deaths = timeplayed = shotdamage = damage = cptime = 0;
            actortype = A_MAX;
            teamkills.shrink(0);
        }
    };

    namespace aiman
    {
        extern void intermission();
        extern void setskill(clientinfo *ci, bool init = false, bool reroll = false);
        extern bool addai(int type, int ent = -1);
        extern void deleteai(clientinfo *ci);
        extern bool delai(int type, bool skip = true);
        extern void removeai(clientinfo *ci, bool complete = false);
        extern bool reassignai();
        extern void clearai(int type = 0);
        extern void checkai();
        extern void refresh();
    }

    string smapname = "";
    int nextmset[MSET_MAX] = { -1, -1, -1 }; // match settings forced between two matches for the next, or -1
    int smapcrc = 0, smapvariant = MPV_DEFAULT, mapsending = -1, mapsnapid = 0, mapsendtime = 0, mapwaitload = 0, mapgameinfo = -1, mapvoter = -1, gamestate = G_S_WAITING, gametick = 0,
        mastermode = MASTERMODE_OPEN, timeremaining = -1, oldtimelimit = -1, gamewaittime = 0, gamewaitdelay = 0, lastteambalance = 0, nextteambalance = 0, lastrotatecycle = 0;
    bool hasgameinfo = false, updatecontrols = false, shouldcheckvotes = false, firstblood = false;
    enet_uint32 lastsend = 0;
    stream *mapdata[SENDMAP_MAX] = { NULL };
    vector<clientinfo *> clients, connects;

    struct demofile
    {
        string info;
        uchar *data;
        int ctime, len;
    };

    vector<demofile> demos;

    bool demonextmatch = false;
    stream *demotmp = NULL, *demorecord = NULL, *demoplayback = NULL;
    int nextplayback = 0, triggerid = 0;
    struct triggergrp
    {
        int id;
        vector<int> ents;
        triggergrp() { reset(); }
        void reset(int n = 0) { id = n; ents.shrink(0); }
    } triggers[TRIGGERIDS+1];

    bool canplay()
    { // a match that moved on without game info still runs: items, triggers and affinities come up once a client sends it
        if(!demoplayback && !m_demo(gamemode) && !gs_playing(gamestate)) return false;
        return true;
    }

    struct servmode
    {
        servmode() {}
        virtual ~servmode() {}
        virtual bool spawnitems() const { return true; }

        virtual void entergame(clientinfo *ci) {}
        virtual void leavegame(clientinfo *ci, bool disconnecting = false) {}

        virtual void moved(clientinfo *ci, const vec &oldpos, const vec &newpos) {}
        virtual bool canspawn(clientinfo *ci, bool tryspawn = false) { return true; }
        virtual void spawned(clientinfo *ci) {}
        virtual int points(clientinfo *m, clientinfo *v)
        {
            if(m == v || m->team == v->team) return -1;
            return 1;
        }
        virtual void died(clientinfo *m, clientinfo *v = NULL) {}
        virtual void changeteam(clientinfo *ci, int oldteam, int newteam) {}
        virtual void initclient(clientinfo *ci, packetbuf &p, bool connecting) {}
        virtual void update() {}
        virtual void reset() {}
        virtual void layout() {}
        virtual void setupaffinity() {} // builds the mode's affinities from the map's, for the layout in play
        virtual void balance(int oldbalance) {}
        virtual void intermission() {}
        virtual bool wantsovertime() { return false; }
        virtual bool damage(clientinfo *m, clientinfo *v, int damage, int weap, int flags, int fromweap, int fromflags, int material, const ivec &hitpush = ivec(0, 0, 0), const ivec &hitvel = ivec(0, 0, 0), float dist = 0) { return true; }
        virtual void dodamage(clientinfo *m, clientinfo *v, int &damage, int &hurt, int &weap, int &flags, int &fromweap, int &fromflags, int &material, const ivec &hitpush = ivec(0, 0, 0), const ivec &hitvel = ivec(0, 0, 0), float dist = 0) { }
        virtual void regen(clientinfo *ci, int &total, int &amt, int &delay) {}
        virtual void checkclient(clientinfo *ci) {}
        virtual void scoreaffinity(clientinfo *ci, bool win = true) {}
        virtual bool canbalance() { return true; }
        virtual void objectives(jsonwriter &w) {} // what any player sees of the mode's objectives, for the Web API
    };

    vector<savedscore> savedscores;
    servmode *smode;
    vector<servmode *> smuts;
    #define mutate(a,b) { loopvk(a) { servmode *mut = a[k]; { b; } } }
    int curbalance = 0, nextbalance = 0, totalspawns = 0;
    bool teamspawns = false;

    vector<score> scores;
    score &teamscore(int team)
    {
        loopv(scores)
        {
            score &cs = scores[i];
            if(cs.team == team) return cs;
        }
        score &cs = scores.add();
        cs.team = team;
        cs.total = 0;
        return cs;
    }

    bool servermapvariant(int variant)
    {
        if(variant > 0 && smapvariant > 0 && smapvariant != variant) return false;
        return true;
    }

    bool chkloadweap(clientinfo *ci, bool request = true)
    {
        if(ci->actortype == A_PLAYER && ci->loadweap.empty())
        {
            if(request)
            {
                ci->wantloadout = 1; // its answer may set the loadout straight away, and nothing else of the player's info
                sendf(ci->clientnum, 1, "ri", N_LOADOUT);
            }
            return false;
        }
        return true;
    }

    int attrmap[W_MAX] = {0};
    void setupattrmap()
    {
        int sweap = m_weapon(A_PLAYER, gamemode, mutators);
        loopi(W_MAX)
        {
            if(m_edit(gamemode) || (i >= W_ITEM && i < W_ALL)) attrmap[i] = i;
            else if(m_kaboom(gamemode, mutators) || m_medieval(gamemode, mutators)) attrmap[i] = i != W_MINE ? W_GRENADE : W_MINE;
            else if(m_insta(gamemode, mutators)) attrmap[i] = sweap;
            else if(i == sweap || i < W_OFFSET || i >= W_ALL) attrmap[i] = W_REPLACE;
            else attrmap[i] = i;
        }
        sendf(-1, 1, "riv", N_ATTRMAP, W_MAX, &attrmap[0]);
    }

    void setspawn(int ent, bool spawned, bool clear = false, bool msg = false, int delay = 0)
    {
        if(!sents.inrange(ent)) return;
        if(clear) loopvk(clients) if(clients[k]->dropped.removeall(ent))
            sendf(-1, 1, "ri5", N_DESTROY, clients[k]->clientnum, PROJ_ENTITY, -1, ent);
        if(sents[ent].isvirtual) return; // virtual entities are not spawned
        bool oldspawn = sents[ent].spawned;
        sents[ent].spawned = spawned;
        sents[ent].millis = sents[ent].last = gamemillis;
        if(delay) sents[ent].millis += delay;
        else if(sents[ent].type == WEAPON)
        {
            int attr = m_attr(sents[ent].type, sents[ent].attrs[0]);
            if(isweap(attr))
            {
                if(!(sents[ent].attrs[1]&W_F_FORCED)) sents[ent].millis += W(attr, spawntime);
                else sents[ent].millis += PHYSMILLIS;
            }
        }
        else sents[ent].millis += G(itemspawntime);
        if(msg && sents[ent].spawned != oldspawn) sendf(-1, 1, "ri4", N_ITEMSPAWN, ent, sents[ent].spawned ? 1 : 0, sents[ent].millis - gamemillis);
    }

    void takeammo(clientinfo *ci, int weap, int amt = 1)
    {
        ci->weapammo[weap][W_A_CLIP] = max(ci->weapammo[weap][W_A_CLIP]-amt, 0);
    }

    struct droplist { int weap, ent, ammo, target; };
    enum
    {
        DROP_NONE = 0, DROP_WEAPONS = 1<<0, DROP_WCLR = 1<<1, DROP_KAMIKAZE = 1<<2, DROP_EXPLODE = 1<<3, DROP_PRIZE = 1<<4,
        DROP_DEATH = DROP_WEAPONS|DROP_KAMIKAZE|DROP_PRIZE, DROP_RESET = DROP_WEAPONS|DROP_WCLR
    };

    bool dropweapon(clientinfo *ci, int flags, int weap, vector<droplist> &drop)
    {
        if(!isweap(weap) || weap == m_weapon(ci->actortype, gamemode, mutators)) return false;
        if(!ci->hasweap(weap, m_weapon(ci->actortype, gamemode, mutators))) return false;
        if(!m_classic(gamemode, mutators) && !W2(weap, ammosub, false) && !W2(weap, ammosub, true)) return false;

        int ammo = ci->getammo(weap, 0, true);
        if(ammo <= 0) return false; // no ammo to drop

        int dropped = ci->getweapent(weap);
        if(!sents.inrange(dropped)) return false; // no weapon entity to drop

        droplist &d = drop.add();
        d.weap = weap;
        d.ent = dropped;
        d.ammo = ammo;
        d.target = -1;
        ci->dropped.add(d.ent, d.ammo);

        if(flags&DROP_WCLR)
        {
            ci->weapammo[weap][W_A_CLIP] = -1;
            ci->weapammo[weap][W_A_STORE] = 0;
        }

        return true;
    }

    void setprize(clientinfo *ci, int prize)
    {
        prize = pickprize(prize, gamemode, mutators);
        if(!prize) return;

        int oldprize = ci->hasprize;
        if(ci->hasprize <= 0 || prize > ci->hasprize) ci->hasprize = prize;
        if(ci->hasprize != oldprize) sendf(-1, 1, "ri4", N_SPHY, ci->clientnum, SPHY_PRIZE, ci->hasprize);
    }

    bool dropitems(clientinfo *ci, int flags = DROP_RESET, int target = -1)
    {
        vector<droplist> drop;
        bool explode = (flags&DROP_EXPLODE) != 0, exploded = false;

        if(!explode && flags&DROP_KAMIKAZE)
        {
            if(A(ci->actortype, abilities)&(1<<A_A_KAMIKAZE)) explode = true;
            else switch(G(kamikaze))
            {
                case 1: if(ci->weapselect != W_GRENADE) break;
                case 2: if(!ci->hasweap(W_GRENADE, m_weapon(ci->actortype, gamemode, mutators), 2)) break;
                case 3: explode = true;
                case 0: default: break;
            }
        }

        if(explode)
        {
            droplist &d = drop.add();
            d.weap = W_GRENADE;
            d.ent = d.ammo = -1;
            ci->weapshots[W_GRENADE][0].add(1);
            if(!(flags&DROP_EXPLODE) && A(ci->actortype, abilities)&(1<<A_A_AMMO)) takeammo(ci, W_GRENADE, W2(W_GRENADE, ammosub, false));
            exploded = true;
        }

        if(ci->actortype < A_ENEMY && flags&DROP_WEAPONS)
        {
            if(m_arena(gamemode, mutators))
            { // only drop one weapon in arena with priority to selected weapon if it is a loadout weapon
                bool hasdrop = ci->weapselect >= W_OFFSET && ci->weapselect < W_ITEM ? dropweapon(ci, flags, ci->weapselect, drop) : false;
                loopi(W_ALL)
                {
                    bool isdrop = i >= W_OFFSET && i < W_ITEM;
                    if(isdrop && hasdrop) continue; // skip items
                    bool dropped = dropweapon(ci, flags, i, drop);
                    if(isdrop && dropped) hasdrop = true; // only drop one item
                }
            }
            else loopi(W_ALL) dropweapon(ci, flags, i, drop);
        }

        if(flags&DROP_PRIZE && ci->hasprize)
        {
            int weap = ci->hasprize > 0 ? W_PRIZE + ci->hasprize - 1 : W_PRIZE,
                ent = virtweapent(weap);

            if(sents.inrange(ent))
            {
                droplist &d = drop.add();
                d.weap = weap;
                d.ent = ent;
                d.ammo = W(weap, ammoitem);
                d.target = target;
                ci->dropped.add(d.ent, d.ammo);
            }
        }

        if(!drop.empty())
            sendf(-1, 1, "ri3iv", N_WEAPDROP, ci->clientnum, -1, drop.length(), drop.length()*sizeof(droplist)/sizeof(int), drop.getbuf());

        return exploded;
    }

    extern bool canbalancenow();

    struct spawnservmode : servmode // pseudo-mutator to regulate spawning clients
    {
        vector<clientinfo *> spawnq, playing;

        spawnservmode() {}

        bool spawnqueue(bool all = false, bool needinfo = true)
        {
            return m_play(gamemode) && !m_speedrun(gamemode) && !m_duke(gamemode, mutators) && G(maxalive) > 0 && (!needinfo || canplay()) && (!all || G(maxalivequeue)) && numclients() > 1;
        }

        void queue(clientinfo *ci, bool msg = true, bool wait = true, bool top = false)
        {
            if(spawnqueue(true) && ci->online && ci->actortype < A_ENEMY && ci->state != CS_SPECTATOR && ci->state != CS_EDITING)
            {
                int n = spawnq.find(ci);
                playing.removeobj(ci);
                if(top)
                {
                    if(n >= 0) spawnq.remove(n);
                    spawnq.insert(0, ci);
                }
                else if(n < 0) spawnq.add(ci);
                if(wait && ci->state != CS_WAITING) waiting(ci, DROP_RESET);
                if(msg && allowbroadcast(ci->clientnum) && !top)
                {
                    int x = max(int(G(maxalive)*G(maxplayers)), max(int(numclients()*G(maxalivethreshold)), G(maxaliveminimum)));
                    if(m_team(gamemode, mutators))
                    {
                        if(x%2) x++;
                        x = x/2;
                        if(m_coop(gamemode, mutators) && ci->actortype == A_BOT)
                            x = int(x*G(coopbalance));
                    }
                    int slots = x;
                    loopv(playing) if(playing[i] && ci->team == playing[i]->team) slots--;
                    if(!slots)
                    {
                        int qn = 0;
                        loopv(spawnq) if(spawnq[i] && spawnq[i]->team == ci->team && spawnq[i]->actortype == A_PLAYER)
                        {
                            qn++;
                            if(spawnq[i] == ci)
                            {
                                spawnq[i]->queuepos = qn;
                                sendf(-1, 1, "ri3", N_QUEUEPOS, spawnq[i]->clientnum, spawnq[i]->queuepos);
                                break;
                            }
                        }
                    }
                }
            }
        }

        void entergame(clientinfo *ci)
        {
            spawnq.removeobj(ci);
            playing.removeobj(ci);
            queue(ci);
        }

        void leavegame(clientinfo *ci, bool disconnecting = false)
        {
            spawnq.removeobj(ci);
            playing.removeobj(ci);
        }

        bool canspawn(clientinfo *ci, bool tryspawn = false)
        {
            if(ci->actortype >= A_ENEMY)
            {
              //note: if actor spawns < enemylimit, some spawns are never used
              if(!ci->lastdeath || (ci->actortype >= A_ENVIRONMENT && ci->actortype != A_WORM)) return true;
              else if(gamemillis > ci->lastdeath + G(enemyspawntime)) return true;
              else return false;
            }
            else if(tryspawn)
            {
                if(m_loadout(gamemode, mutators) && !chkloadweap(ci)) return false;
                if(spawnqueue(true) && spawnq.find(ci) < 0 && playing.find(ci) < 0) queue(ci);
                return true;
            }
            if(m_balance(gamemode, mutators, teamspawns) && G(balancenospawn) && nextbalance && m_balreset(gamemode, mutators) && canbalancenow()) return false;
            int delay = m_delay(ci->actortype, gamemode, mutators, ci->team);
            if(delay && ci->respawnwait(gamemillis, delay)) return false;
            if(spawnqueue() && playing.find(ci) < 0)
            {
                if(!canplay()) return false;
                if(G(maxalivequeue) && spawnq.find(ci) < 0) queue(ci);
                int x = max(int(G(maxalive)*G(maxplayers)), max(int(numclients()*G(maxalivethreshold)), G(maxaliveminimum)));
                if(m_team(gamemode, mutators))
                {
                    if(x%2) x++;
                    x = x/2;
                    if(m_coop(gamemode, mutators) && ci->actortype == A_BOT)
                        x = int(x*G(coopbalance));
                }
                int alive = 0;
                loopv(playing)
                {
                    if(playing[i]->state != CS_DEAD && playing[i]->state != CS_ALIVE)
                    {
                        if(playing[i]->state != CS_WAITING || !G(maxalivequeue))
                        {
                            playing.removeobj(playing[i--]);
                            continue;
                        }
                    }
                    if(spawnq.find(playing[i]) >= 0) spawnq.removeobj(playing[i]);
                    if(ci->team == playing[i]->team) alive++;
                }
                if(alive >= x)
                {
                    if(ci->actortype == A_PLAYER) loopv(playing)
                    { // kill off bots for the human
                        if(playing[i]->actortype != A_BOT || ci->team != playing[i]->team)
                            continue;
                        queue(playing[i--]);
                        if(--alive < x) break;
                    }
                    if(alive >= x) return false;
                }
                if(G(maxalivequeue))
                {
                    if(ci->actortype == A_BOT) loopv(spawnq) if(spawnq[i]->team == ci->team)
                    {
                        if(spawnq[i] != ci && spawnq[i]->actortype == A_PLAYER) return false;
                        break;
                    }
                    // at this point is where it decides this player is spawning, so tell everyone else their position
                    if(x-alive == 1)
                    {
                        int qn = 0;
                        loopv(spawnq) if(spawnq[i] != ci && spawnq[i]->team == ci->team && spawnq[i]->actortype == A_PLAYER)
                        {
                            qn++;
                            if(allowbroadcast(spawnq[i]->clientnum))
                            {
                                spawnq[i]->queuepos = qn;
                                sendf(-1, 1, "ri3", N_QUEUEPOS, spawnq[i]->clientnum, spawnq[i]->queuepos);
                            }
                        }
                    }
                }
                spawnq.removeobj(ci);
                if(playing.find(ci) < 0) playing.add(ci);
            }
            return true;
        }

        void spawned(clientinfo *ci)
        {
            spawnq.removeobj(ci);
            if(playing.find(ci) < 0) queue(ci);
        }

        void died(clientinfo *ci, clientinfo *at)
        {
            spawnq.removeobj(ci);
            if(G(maxalivequeue)) playing.removeobj(ci);
        }

        void reset()
        {
            spawnq.shrink(0);
            playing.shrink(0);
        }
    } spawnmutator;

    bool canbalancenow()
    {
        bool ret = true;
        if(smode) if(!smode->canbalance()) ret = false;
        if(ret) mutate(smuts, if(!mut->canbalance()) { ret = false; break; });
        return ret;
    }

    // set only by their commands, so no script can read them back
    string serverpass = "", adminpass = "";
    ICOMMAND(0, serverpass, "sN", (char *s, int *n), if(*n > 0) copystring(serverpass, s));
    ICOMMAND(0, adminpass, "sN", (char *s, int *n), if(*n > 0) copystring(adminpass, s));

    int sversion[2] = {0};
    ICOMMAND(0, setversion, "ii", (int *a, int *b), sversion[0] = *a; sversion[1] = *b);

    int mastermask()
    {
        switch(G(serveropen))
        {
            case 0: default: return MASTERMODE_FREESERV; break;
            case 1: return MASTERMODE_OPENSERV; break;
            case 2: return MASTERMODE_COOPSERV; break;
            case 3: return MASTERMODE_VETOSERV; break;
        }
        return 0;
    }

    #define setmod(a,b) \
    { \
        if(a != b) \
        { \
            ident *id = getident(#a); \
            if(id && id->type == ID_VAR && id->flags&IDF_SERVER) \
            { \
                if(id->flags&IDF_HEX && uint(id->maxval) == 0xFFFFFFFFU) \
                    *id->storage.i = clamp(uint(b), uint(id->minval), uint(id->maxval)); \
                else *id->storage.i = clamp(b, id->minval, id->maxval); \
                id->changed(); \
                const char *sval = intstr(id); \
                sendf(-1, 1, "ri2sis", N_COMMAND, -1, &id->name[3], strlen(sval), sval); \
            } \
        } \
    }
    #define setmodf(a,b) \
    { \
        if(a != b) \
        { \
            ident *id = getident(#a); \
            if(id && id->type == ID_FVAR && id->flags&IDF_SERVER) \
            { \
                *id->storage.f = clamp(b, id->minvalf, id->maxvalf); \
                id->changed(); \
                const char *sval = floatstr(id); \
                if(sval) sendf(-1, 1, "ri2sis", N_COMMAND, -1, &id->name[3], strlen(sval), sval); \
            } \
        } \
    }
    #define setmods(a,b) \
    { \
        if(strcmp(a, b)) \
        { \
            ident *id = getident(#a); \
            if(id && id->type == ID_SVAR && id->flags&IDF_SERVER) \
            { \
                delete[] *id->storage.s; \
                *id->storage.s = newstring(b); \
                sendf(-1, 1, "ri2sis", N_COMMAND, -1, &id->name[3], strlen(*id->storage.s), *id->storage.s); \
            } \
        } \
    }

    int numgamevars = 0, numgamemods = 0;
    void resetgamevars(bool all)
    {
        numgamevars = numgamemods = 0;
        enumerate(idents, ident, id,
        {
            if(id.flags&IDF_SERVER && !(id.flags&IDF_READONLY) && (all || !(id.flags&IDF_MAP))) // reset vars
            {
                const char *val = NULL;
                if(id.flags&IDF_GAMEMOD) numgamevars++;
                switch(id.type)
                {
                    case ID_VAR:
                    {
                        if(*id.storage.i != id.def.i)
                        {
                            setvar(id.name, id.def.i, true);
                            val = intstr(&id);
                        }
                        if(id.flags&IDF_GAMEMOD && *id.storage.i != id.bin.i) numgamemods++;
                        break;
                    }
                    case ID_FVAR:
                    {
                        if(*id.storage.f != id.def.f)
                        {
                            setfvar(id.name, id.def.f, true);
                            val = floatstr(*id.storage.f);
                        }
                        if(id.flags&IDF_GAMEMOD && *id.storage.f != id.bin.f) numgamemods++;
                        break;
                    }
                    case ID_SVAR:
                    {
                        if(strcmp(*id.storage.s, id.def.s))
                        {
                            setsvar(id.name, id.def.s && *id.def.s ? id.def.s : "", true);
                            val = *id.storage.s;
                        }
                        if(id.flags&IDF_GAMEMOD && strcmp(*id.storage.s, id.bin.s)) numgamemods++;
                        break;
                    }
                    default: break;
                }
                if(val) sendf(-1, 1, "ri2sis", N_COMMAND, -1, &id.name[3], strlen(val), val);
            }
        });
    }

    void savegamevars()
    {
        enumerate(idents, ident, id,
        {
            if(id.flags&IDF_SERVER && !(id.flags&IDF_READONLY) && !(id.flags&IDF_MAP)) switch(id.type)
            {
                case ID_VAR: id.def.i = *id.storage.i; break;
                case ID_FVAR: id.def.f = *id.storage.f; break;
                case ID_SVAR:
                {
                    delete[] id.def.s;
                    id.def.s = newstring(*id.storage.s);
                    break;
                }
                default: break;
            }
        });
    }

    const char *pickmap(const char *suggest, int mode, int muts, bool notry)
    {
        const char *map = G(defaultmap);
        if(!notry)
        {
            if(!map || !*map) map = choosemap(suggest, mode, muts, G(rotatemaps), true);
            else if(strchr(map, ' '))
            {
                static string defaultmap;
                defaultmap[0] = '\0';
                vector<char *> maps;
                explodelist(map, maps);
                if(*sv_previousmaps)
                {
                    vector<char *> prev;
                    explodelist(sv_previousmaps, prev);
                    loopvj(prev) loopvrev(maps) if(strcmp(prev[j], maps[i]))
                    {
                        delete[] maps[i];
                        maps.remove(i);
                        if(maps.length() <= 1) break;
                    }
                    prev.deletearrays();
                }
                if(!maps.empty())
                {
                    int r = rnd(maps.length());
                    copystring(defaultmap, maps[r]);
                }
                maps.deletearrays();
                map = *defaultmap ? defaultmap : choosemap(suggest, mode, muts, G(rotatemaps), true);
            }
        }
        return map && *map ? map : "maps/untitled";
    }

    void setpause(bool on = false)
    {
        if(on) { setmod(sv_gamepaused, 1); }
        else { setmod(sv_gamepaused, 0); }
    }

    void setdemorecord(bool value, bool msg = false)
    {
        demonextmatch = value;
        if(msg) srvoutf(3, colouryellow, "Demo recording is \fs\fc%s\fS for next match", demonextmatch ? "enabled" : "disabled");
    }

    void enddemorecord(bool full);
    void checkdemorecord(bool full)
    {
        if(demorecord) enddemorecord(full);
        if(G(demoautorec) && !demonextmatch) setdemorecord(true);
    }

    void resetcontrols(int type)
    {
        loopvrev(control) if(control[i].type == type && control[i].flag <= ipinfo::INTERNAL) control.remove(i);
    }

    void setcontrolsource(ipinfo &c, int source, clientinfo *by, clientinfo *on)
    {
        c.source = source;
        if(by)
        {
            copystring(c.addname, by->name);
            copystring(c.addhandle, by->handle);
            c.addip = getclientip(by->clientnum);
            c.addpriv = by->privilege&PRIV_TYPE;
        }
        if(on)
        {
            copystring(c.name, on->name);
            copystring(c.handle, on->handle);
        }
    }

    int controltimeout(int type)
    {
        switch(type)
        {
            case ipinfo::ALLOW: return G(allowtimeout);
            case ipinfo::BAN: return G(bantimeout);
            case ipinfo::MUTE: return G(mutetimeout);
            case ipinfo::LIMIT: return G(limittimeout);
            case ipinfo::EXCEPT: return G(excepttimeout);
            default: break;
        }
        return 0;
    }

    int controllock(int type)
    {
        switch(type)
        {
            case ipinfo::ALLOW: return G(allowlock);
            case ipinfo::BAN: return G(banlock);
            case ipinfo::MUTE: return G(mutelock);
            case ipinfo::LIMIT: return G(limitlock);
            case ipinfo::EXCEPT: return G(exceptlock);
            default: break;
        }
        return PRIV_MAX;
    }

    const char *controlname(int type)
    {
        return type >= 0 && type < ipinfo::SYNCTYPES ? ipinfotypes[type] : "control";
    }

    void cleanup(bool init = false)
    {
        setpause(false);
        setmod(sv_botoffset, 0);
        aiman::clearai();
        if(G(resetmmonend)) { mastermode = MASTERMODE_OPEN; resetcontrols(ipinfo::ALLOW); }
        if(G(resetbansonend)) resetcontrols(ipinfo::BAN);
        if(G(resetmutesonend)) resetcontrols(ipinfo::MUTE);
        if(G(resetlimitsonend)) resetcontrols(ipinfo::LIMIT);
        if(G(resetexceptsonend)) resetcontrols(ipinfo::EXCEPT);
        if(G(resetvarsonend) || init) resetgamevars(true);
        loopi(MSET_MAX) nextmset[i] = -1;
        changemap();
        lastrotatecycle = clocktime;
    }

    void start()
    {
        cleanup(true);
        webapi::addroutes();
    }

    void reload()
    {
        extern void localopreset();
        localopreset();
    }

    void shutdown()
    {
        srvoutf(3, colouryellow, "Server shutdown in progress..");
        aiman::clearai();
        loopv(clients) if(getinfo(i)) disconnect_client(i, DISC_SHUTDOWN);
    }

    void *newinfo() { return new clientinfo; }
    void deleteinfo(void *ci) { delete (clientinfo *)ci; }

    int numchannels() { return 3; }
    bool validenttype(int type) { return isent(type); } // the rule N_EDITENT holds a type to, for the engine's undo records
    int spectatorslots() { return clamp(G(serverspectators) >= 0 ? G(serverspectators) : G(serverclients), 0, MAXCLIENTS); }
    int maxslots() { return clamp(G(serverclients)+spectatorslots(), 1, MAXCLIENTS); }
    int reserveclients() { return maxslots()+4; }
    int dupclients() { return G(serverdupclients); }

    bool hasclient(clientinfo *ci, clientinfo *cp = NULL)
    {
        if(!ci || (ci != cp && ci->clientnum != cp->clientnum && ci->ownernum != cp->clientnum)) return false;
        return true;
    }

    bool timedclient(clientinfo *cp, clientinfo *ci)
    { // a timed event from ci for cp counts only once ci reported the map it is on, as earlier ones are stamped with the old map's clock
        return hasclient(cp, ci) && ci->ready;
    }

    int peerowner(int n)
    {
        clientinfo *ci = (clientinfo *)getinfo(n);
        if(ci && ci->actortype > A_PLAYER) return ci->ownernum;
        return n;
    }

    bool allowbroadcast(int n)
    {
        clientinfo *ci = (clientinfo *)getinfo(n);
        return ci && ci->connected && ci->actortype == A_PLAYER;
    }

    void relayf(int r, int color, const char *s, ...)
    {
        defvformatbigstring(str, s, s);
        ircoutf(r, "\f[%d]%s", color, str);
#ifdef STANDALONE
        bigstring ft;
        filterstring(ft, str);
        logoutf("%s", ft);
#endif
    }

    void srvmsgf(int cn, int color, const char *s, ...)
    {
        defvformatbigstring(str, s, s);
        if(cn < 0 || allowbroadcast(cn)) sendf(cn, 1, "ri2s", N_SERVMSG, color, str);
    }

    void srvmsggamelogf(int cn, int color, const char *s, ...)
    {
        defvformatbigstring(str, s, s);
        if(cn < 0 || allowbroadcast(cn))
        {
            gamelog log(GAMELOG_MESSAGE);

            log.addlist("args", "flags", GAMELOG_F_BROADCAST);
            if(cn >= 0) log.addlist("args", "target", cn);
            log.addlist("args", "type", "servmsg");
            log.addlistf("args", "console", "%s", str);
            log.addlist("args", "relay", 2);
            log.addlist("args", "colour", color);

            log.push();
        }
    }

    void srvoutf(int r, int color, const char *s, ...)
    {
        defvformatbigstring(str, s, s);
        srvmsgf(-1, color, "%s", str);
        relayf(r, color, "%s", str);
    }

    void srvoutgamelogf(int r, int color, const char *s, ...)
    {
        defvformatbigstring(str, s, s);
        srvmsggamelogf(-1, color, "%s", str);
    }

    int numclients(int exclude, bool nospec, int actortype)
    {
        int n = 0;
        loopv(clients)
        {
            if(clients[i]->clientnum >= 0 && clients[i]->name[0] && clients[i]->clientnum != exclude &&
                ((clients[i]->actortype == A_PLAYER && (!nospec || clients[i]->state != CS_SPECTATOR))
                    || (actortype > A_PLAYER && clients[i]->actortype <= actortype && clients[i]->ownernum >= 0)))
                        n++;
        }
        return n;
    }

    int numspectators(int exclude)
    {
        int n = 0;
        loopv(clients)
            if(clients[i]->clientnum >= 0 && clients[i]->name[0] && clients[i]->clientnum != exclude && clients[i]->actortype == A_PLAYER && clients[i]->state == CS_SPECTATOR)
                n++;
        return n;
    }

    bool duplicatename(clientinfo *ci, char *name)
    {
        if(!name) name = ci->name;
        loopv(clients) if(clients[i] != ci && !strcmp(name, clients[i]->name)) return true;
        return false;
    }

    int findcolour(clientinfo *ci, bool sec = false, bool tone = true)
    {
        if(tone)
        {
            int col = ci->actortype != A_ENEMY ? ci->colours[sec ? 1 : 0] : TEAM(T_ENEMY, colour);
            if(!col && isweap(ci->weapselect)) col = W(ci->weapselect, colour);
            if(col) return col;
        }
        return TEAM(ci->team, colour);
    }

    const char *privname(int priv, int actortype)
    {
        if(actortype != A_PLAYER) return "bot";
        const char *privnames[2][PRIV_MAX] = {
            { "none", "player account", "global supporter", "global moderator", "global administrator", "project developer", "project founder" },
            { "none", "player account", "local supporter", "local moderator", "local administrator", "none", "none" }
        };
        return privnames[priv&PRIV_LOCAL ? 1 : 0][clamp(priv&PRIV_TYPE, 0, priv&PRIV_LOCAL ? int(PRIV_ADMINISTRATOR) : int(PRIV_LAST))];
    }

    const char *privnamex(int priv, int actortype, bool local)
    {
        if(actortype != A_PLAYER) return "bot";
        const char *privnames[2][PRIV_MAX] = {
            { "none", "player", "supporter", "moderator", "administrator", "developer", "founder" },
            { "none", "player", "localsupporter", "localmoderator", "localadministrator", "none", "none" }
        };
        return privnames[local && priv&PRIV_LOCAL ? 1 : 0][clamp(priv&PRIV_TYPE, 0, priv&PRIV_LOCAL ? int(PRIV_ADMINISTRATOR) : int(PRIV_LAST))];
    }

    const char *colourname(clientinfo *ci, char *name = NULL, bool icon = false, bool dupname = true, int colour = 3)
    {
        if(!name || !*name) name = ci->name;
        static string colored; colored[0] = '\0'; string colortmp;
        if(colour) concatstring(colored, "\fs");
        if(icon)
        {
            if(colour&1)
            {
                formatstring(colortmp, "\f[%d]", findcolour(ci));
                concatstring(colored, colortmp);
            }
            formatstring(colortmp, "\f($priv%stex)", privnamex(ci->privilege, ci->actortype, true));
            concatstring(colored, colortmp);
        }
        if(colour&2)
        {
            formatstring(colortmp, "\f[%d]", textcolour(TEAM(ci->team, colour)));
            concatstring(colored, colortmp);
        }
        concatstring(colored, name);
        if(!name[0] || (ci->actortype < A_ENEMY && dupname && duplicatename(ci, name)))
        {
            formatstring(colortmp, "%s[%d]", name[0] ? " " : "", ci->clientnum);
            concatstring(colored, colortmp);
        }
        if(colour) concatstring(colored, "\fS");
        return colored;
    }

    const char *teamtexnamex(int team)
    {
        const char *teamtexs[T_MAX] = { "teamneutraltex", "teamalphatex", "teamomegatex", "teamenemytex", "teamenvtex" };
        return teamtexs[clamp(team, 0, T_MAX-1)];
    }

    const char *colourteam(int team, const char *icon = "")
    {
        if(team < 0 || team > T_MAX) team = T_NEUTRAL;
        static string teamed; teamed[0] = '\0'; string teamtmp;
        concatstring(teamed, "\fs");
        formatstring(teamtmp, "\f[%d]", textcolour(TEAM(team, colour)));
        concatstring(teamed, teamtmp);
        if(icon != NULL)
        {
            formatstring(teamtmp, "\f($%s)", *icon ? icon : teamtexnamex(team));
            concatstring(teamed, teamtmp);
        }
        concatstring(teamed, TEAM(team, name));
        concatstring(teamed, "\fS");
        return teamed;
    }

    bool haspriv(clientinfo *ci, int flag, const char *msg = NULL)
    {
        if((ci->local && flag <= PRIV_MAX) || (ci->privilege&PRIV_TYPE) >= flag) return true;
        else if(mastermask()&MASTERMODE_AUTOAPPROVE && flag <= PRIV_ELEVATED && !numclients(ci->clientnum)) return true;
        else if(msg && *msg)
            srvmsggamelogf(ci->clientnum, colourred, "Access denied, you need to be \fs\fc%s\fS to \fs\fc%s\fS", privnamex(flag), msg);
        return false;
    }

    // the Privilege a player needs to set a server variable, before any raise a lock asks
    int varlocklevel(ident *id)
    {
        return clamp(id->level, max(G(varslock), 0), int(PRIV_FOUNDER));
    }

    bool cmppriv(clientinfo *ci, clientinfo *cp, const char *msg = NULL)
    {
        stringz(str);
        if(msg && *msg) formatstring(str, "%s %s", msg, colourname(cp));
        if(haspriv(ci, cp->local ? PRIV_ADMINISTRATOR : cp->privilege&PRIV_TYPE, str)) return true;
        return false;
    }

    // sends only the types the client may see, with addresses only to those who may see them
    void sendcontrols(clientinfo *ci)
    {
        int types = 0, count = 0;
        loopi(ipinfo::SYNCTYPES) if(haspriv(ci, controllock(i))) types |= 1<<i;
        loopv(control) if(control[i].type >= 0 && control[i].type < ipinfo::SYNCTYPES && types&(1<<control[i].type)) count++;
        bool iph = haspriv(ci, G(iphostlock));
        packetbuf p(MAXTRANS, ENET_PACKET_FLAG_RELIABLE);
        putint(p, N_CONTROLS);
        putint(p, types);
        putint(p, count);
        loopv(control)
        {
            ipinfo &c = control[i];
            if(c.type < 0 || c.type >= ipinfo::SYNCTYPES || !(types&(1<<c.type))) continue;
            int timeout = c.flag <= ipinfo::INTERNAL ? controltimeout(c.type) : 0;
            bool global = c.global(); // sent as any server is sent it: the reasons and who added it stay on the master
            putint(p, c.id);
            putint(p, c.type);
            putint(p, global ? int(ipinfo::GLOBAL) : c.flag);
            putint(p, global ? int(ipinfo::SRC_MASTER) : c.source);
            putint(p, (totalmillis-c.time)/1000);
            putint(p, timeout ? max(timeout-(totalmillis-c.time), 0)/1000 : -1);
            putint(p, iph ? int(c.ip) : 0);
            putint(p, iph ? int(c.mask) : 0);
            sendstring(!global && c.reason ? c.reason : "", p);
            sendstring(global ? "" : c.name, p);
            sendstring(global ? "" : c.handle, p);
            sendstring(global ? "" : c.addname, p);
            sendstring(global ? "" : c.addhandle, p);
            putint(p, iph && !global ? int(c.addip) : 0);
            putint(p, global ? 0 : c.addpriv);
        }
        sendpacket(ci->clientnum, 1, p.finalize());
    }

    const char *gameid() { return VERSION_GAMEID; }
    ICOMMANDVS(0, gameid, gameid());

    int getver(int n)
    {
        switch(n)
        {
            case 0: return CUR_VERSION;
            case 1: return VERSION_GAME;
            case 2: case 3: return sversion[n%2];
            case 4: return CUR_ARCH;
            default: break;
        }
        return 0;
    }
    ICOMMAND(0, getversion, "i", (int *a), intret(getver(*a)));

    const char *gamename(int mode, int muts, int compact, int limit, int type)
    {
        if(!m_game(mode)) mode = G_DEATHMATCH;
        if(gametype[mode].implied) muts |= gametype[mode].implied;
        static string gname;
        gname[0] = 0;
        int start = clamp(compact, 0, 3), lps = clamp(4-start, 1, 4);
        loopk(lps)
        {
            int iter = start+k;
            if(muts && type&2)
            {
                int implied = gametype[mode].implied;
                loopi(G_M_MAX) if(muts&(1<<mutstype[i].type)) implied |= mutstype[i].implied&~(1<<mutstype[i].type);
                loopi(G_M_MAX) if(muts&(1<<mutstype[i].type) && (!implied || !(implied&(1<<mutstype[i].type))))
                {
                    const char *mut = i < G_M_GSP ? mutstype[i].name : gametype[mode].gsp[i-G_M_GSP];
                    if(mut && *mut)
                    {
                        string name;
                        switch(iter)
                        {
                            case 2: case 3: formatstring(name, "%s%s%c", *gname ? gname : "", *gname ? "-" : "", mut[0]); break;
                            case 1: formatstring(name, "%s%s%c%c", *gname ? gname : "", *gname ? "-" : "", mut[0], mut[1]); break;
                            case 0: default: formatstring(name, "%s%s%s", *gname ? gname : "", *gname ? "-" : "", mut); break;
                        }
                        copystring(gname, name);
                    }
                }
            }
            if(type&1)
            {
                defformatstring(name, "%s%s%s", *gname ? gname : "", *gname ? " " : "", k < 3 ? gametype[mode].name : gametype[mode].sname);
                copystring(gname, name);
            }
            if(k < 3 && limit > 0 && int(strlen(gname)) >= limit)
            {
                gname[0] = 0;
                continue; // let's try again
            }
            break;
        }
        return gname;
    }
    ICOMMAND(0, gamename, "iiiib", (int *g, int *m, int *c, int *t, int *y), result(gamename(*g, *m, *c, *t, *y >= 0 ? *y : 3)));
    ICOMMAND(0, modename, "iiii", (int *g, int *m, int *c, int *t), result(gamename(*g, *m, *c, *t, 1)));
    ICOMMAND(0, mutsname, "iiii", (int *g, int *m, int *c, int *t), result(gamename(*g, *m, *c, *t, 2)));

    const char *getgamename(int compact, int limit, int type) { return gamename(gamemode, mutators, compact, limit, type); }
    const char *getmapname() { return smapname; }
    const char *getserverdesc() { return G(serverdesc); }

    const char *modedesc(int mode, int muts, int type)
    {
        if(!m_game(mode)) mode = G_DEATHMATCH;
        if(gametype[mode].implied) muts |= gametype[mode].implied;
        static string mdname; mdname[0] = '\0';
        if(type == 1 || type == 3 || type == 4) concatstring(mdname, gametype[mode].name);
        if(type == 3 || type == 4) concatstring(mdname, ": ");
        if(type == 2 || type == 3 || type == 4 || type == 5)
        {
            if((type == 4 || type == 5) && m_ctf_protect(mode, muts)) concatstring(mdname, gametype[mode].gsd[2]);
            else if((type == 4 || type == 5) && m_dac_king(mode, muts)) concatstring(mdname, gametype[mode].gsd[1]);
            else if((type == 4 || type == 5) && m_bb_hold(mode, muts)) concatstring(mdname, gametype[mode].gsd[0]);
            else if((type == 4 || type == 5) && m_bb_assault(mode, muts)) concatstring(mdname, gametype[mode].gsd[2]);
            else if((type == 4 || type == 5) && m_sr_lapped(mode, muts)) concatstring(mdname, gametype[mode].gsd[0]);
            else if((type == 4 || type == 5) && m_sr_gauntlet(mode, muts)) concatstring(mdname, gametype[mode].gsd[2]);
            else concatstring(mdname, gametype[mode].desc);
        }
        return mdname;
    }
    ICOMMAND(0, modedesc, "iii", (int *g, int *m, int *c), result(modedesc(*g, *m, *c)));

    const char *mutsdesc(int mode, int muts, int type)
    {
        if(!m_game(mode)) mode = G_DEATHMATCH;
        static string mtname; mtname[0] = '\0';
        int mutid = -1;
        loopi(G_M_MAX) if(muts == (1<<mutstype[i].type)) mutid = i;
        if(mutid < 0) return "";
        if(type == 4 || type == 5)
        {
            if(m_ctf_protect(mode, muts)) return "";
            else if(m_dac_king(mode, muts)) return "";
            else if(m_bb_hold(mode, muts) || m_bb_assault(mode, muts)) return "";
            else if(m_sr_lapped(mode, muts) || m_sr_gauntlet(mode, muts)) return "";
        }
        if(type == 1 || type == 3 || type == 4)
        {
            const char *n = mutid >= G_M_GSP ? gametype[mode].gsp[mutid-G_M_GSP] : mutstype[mutid].name;
            if(!n || !*n) return "";
            concatstring(mtname, n);
        }
        if(type == 3 || type == 4) concatstring(mtname, ": ");
        if(type == 2 || type == 3 || type == 4 || type == 5)
        {
            const char *n = mutid >= G_M_GSP ? gametype[mode].gsd[mutid-G_M_GSP] : mutstype[mutid].desc;
            if(!n || !*n) return "";
            concatstring(mtname, n);
        }
        return mtname;
    }
    ICOMMAND(0, mutsdesc, "iii", (int *g, int *m, int *c), result(mutsdesc(*g, *m, *c)));

    void changemode(int &mode, int &muts)
    {
        if(mode < 0)
        {
            mode = G(defaultmode);
            if(G(rotatemode))
            {
                int num = 0;
                loopi(G_MAX) if(G(rotatemodefilter)&(1<<i)) num++;
                if(!num) mode = rnd(G_RAND)+G_PLAY;
                else
                {
                    int r = rnd(num), n = 0;
                    loopi(G_MAX) if(G(rotatemodefilter)&(1<<i))
                    {
                        if(n != r) n++;
                        else { mode = i; break; }
                    }
                }
                if(!mode || !(G(rotatemodefilter)&(1<<mode))) mode = rnd(G_RAND)+G_PLAY;
            }
        }
        if(muts < 0)
        {
            muts = G(defaultmuts);
            if(G(rotatemuts))
            {
                int num = rnd(G_M_MAX+1);
                if(num) loopi(num) if(G(rotatemuts) == 1 || !rnd(G(rotatemuts)))
                {
                    int rmut = 1<<rnd(G_M_MAX);
                    if(G(rotatemutsfilter) && !(G(rotatemutsfilter)&rmut)) continue;
                    muts |= rmut;
                    modecheck(mode, muts, rmut);
                }
            }
        }
        modecheck(mode, muts);
    }

    const char *choosemap(const char *suggest, int mode, int muts, int force, bool notry)
    {
        static string chosen;
        if(suggest && *suggest)
        {
            if(!strncasecmp(suggest, "maps/", 5) || !strncasecmp(suggest, "maps\\", 5))
                copystring(chosen, suggest+5);
            else copystring(chosen, suggest);
        }
        else *chosen = 0;
        int rotate = force ? force : G(rotatemaps);
        if(rotate) loopj(2)
        {
            char *list = NULL;
            maplist(list, mode, muts, numclients(), G(rotatemapsfilter), j!=0);
            if(list)
            {
                bool found = false;
                int n = listlen(list), c = n ? rnd(n) : 0;
                if(c >= 0)
                {
                    int len = 0;
                    const char *elem = indexlist(list, c, len);
                    if(len > 0)
                    {
                        copystring(chosen, elem, len+1);
                        found = true;
                    }
                }
                DELETEA(list);
                if(found) break;
            }
        }
        return *chosen ? chosen : pickmap(suggest, mode, muts, notry);
    }

    bool canload(const char *type)
    {
        if(!strcmp(type, gameid())) return true;
        return false;
    }

    int timewait()
    {
        return gamewaittime ? gamewaittime + gamewaitdelay : 0;
    }

    int timeleft()
    {
        switch(gamestate)
        {
            case G_S_PLAYING: case G_S_OVERTIME: return timeremaining;
            default: return max(timewait() - totalmillis, 0);
        }
        return 0;
    }

    int timeelapsed()
    {
        switch(gamestate)
        {
            case G_S_PLAYING: case G_S_OVERTIME: return gamemillis;
            default: return totalmillis - gamewaittime;
        }
        return 0;
    }

    int timewaitdelay()
    {
        switch(gamestate)
        {
            case G_S_PLAYING: case G_S_OVERTIME: return 0;
            default: return gamewaittime ? gamewaitdelay : 0;
        }
        return 0;
    }

    void setphase(int state, int delay = 0)
    {
        gamestate = state;
        gamewaittime = delay ? totalmillis : 0;
        gamewaitdelay = delay;
        gametick = 0;

        // srvoutf(3, colouryellow, "Server entering phase: %s (delay: %d)", G_S_STR[gamestate], delay);
    }

    bool checkvotes(bool force = false);
    void startintermission(bool req = false)
    {
        if(gs_playing(gamestate))
        {
            aiman::intermission();
            setpause(false);
            timeremaining = 0;
            gamelimit = min(gamelimit, gamemillis);
            if(smode) smode->intermission();
            mutate(smuts, mut->intermission());
            webapi::matchended();
        }

        if(req || !G(intermlimit))
        {
            checkdemorecord(true);

            if(gamestate != G_S_VOTING && G(votelimit)) setphase(G_S_VOTING, G(votelimit));
            else checkvotes(true);
        }
        else setphase(G_S_INTERMISSION, G(intermlimit));
    }

    bool wantsovertime()
    {
        if(smode && smode->wantsovertime()) return true;
        mutate(smuts, if(mut->wantsovertime()) return true);
        if(!m_mmvar(gamemode, mutators, overtimeallow) || m_balance(gamemode, mutators, teamspawns)) return false;
        bool result = false;
        if(m_team(gamemode, mutators))
        {
            int best = -1;
            loopi(numteams(gamemode, mutators))
            {
                score &cs = teamscore(i+T_FIRST);
                if(best < 0 || cs.total > teamscore(best).total)
                {
                    best = i+T_FIRST;
                    result = false;
                }
                else if(cs.total == teamscore(best).total) result = true;
            }
        }
        else
        {
            int best = -1;
            loopv(clients) if(clients[i]->actortype < A_ENEMY && clients[i]->state != CS_SPECTATOR)
            {
                if(best < 0 || (m_sr_timed(gamemode, mutators) ? (clients[best]->cptime <= 0 || (clients[i]->cptime > 0 && clients[i]->cptime < clients[best]->cptime)) : clients[i]->points > clients[best]->points))
                {
                    best = i;
                    result = false;
                }
                else if(m_sr_timed(gamemode, mutators) ? clients[i]->cptime == clients[best]->cptime : clients[i]->points == clients[best]->points) result = true;
            }
        }
        return result;
    }

    bool balancecmp(clientinfo *a, clientinfo *b)
    {
        return (a->balancescore() > b->balancescore());
    }

    void doteambalance(bool init)
    {
        vector<clientinfo *> tc[T_NUM];
        int numplaying = 0;
        loopv(clients)
        {
            clientinfo *cp = clients[i];
            if(!isteam(gamemode, mutators, cp->team, T_FIRST) || cp->state == CS_SPECTATOR || cp->actortype > A_PLAYER) continue;
            cp->updatetimeplayed();
            tc[cp->team - T_FIRST].add(cp);
            numplaying++;
        }
        if((G(teambalancestyle) || m_swapteam(gamemode, mutators)) && numplaying >= G(teambalanceplaying))
        {
            int nt = numteams(gamemode, mutators), mid = numplaying/nt, pmax = -1, pmin = -1;
            loopi(nt)
            {
                int cl = tc[i].length();
                if(pmax < 0 || cl > pmax) pmax = cl;
                if(pmin < 0 || cl < pmin) pmin = cl;
            }
            int offset = pmax-pmin;
            if(offset >= G(teambalanceamt))
            {
                if(!init && !nextteambalance)
                {
                    int secs = G(teambalancedelay) / 1000;
                    nextteambalance = gamemillis + G(teambalancedelay);
                    gamelog log(GAMELOG_EVENT);
                    log.addlist("args", "type", "balance");
                    log.addlist("args", "action", "warning");
                    log.addlist("args", "flags", GAMELOG_F_BROADCAST);
                    log.addlist("args", "millis", G(teambalancedelay));
                    log.addlist("args", "colour", colourcyan);
                    log.addlistf("args", "console", "Teams will be \fs\fcbalanced\fS in \fs\fc%d\fS %s", secs, secs != 1 ? "seconds" : "second");
                    log.push();
                }
                else if(init)
                {
                    vector<clientinfo *> pool;
                    loopvj(clients)
                    {
                        clientinfo *cp = clients[j];
                        if(!cp->team || cp->state == CS_SPECTATOR || cp->actortype > A_PLAYER) continue;
                        pool.add(cp);
                        setteam(cp, T_NEUTRAL, 0, false);
                    }
                    pool.sort(balancecmp);
                    loopvj(pool)
                    {
                        clientinfo *cp = pool[j];
                        cp->swapteam = T_NEUTRAL;
                        int t = chooseteam(cp, -1, true);
                        if(t != cp->team)
                        {
                            setteam(cp, t, (m_balreset(gamemode, mutators) ? TT_RESET : 0)|TT_INFOSM, false);
                            cp->lastdeath = 0;
                        }
                    }
                }
                else if(canbalancenow())
                {
                    int moved = 0;
                    loopi(nt) for(int team = i+T_FIRST, iters = tc[i].length(); iters > 0 && tc[i].length() > mid; iters--)
                    {
                        int id = -1;
                        loopvj(tc[i])
                        {
                            clientinfo *cp = tc[i][j];
                            if(m_swapteam(gamemode, mutators) && cp->swapteam && cp->swapteam == team) { id = j; break; }
                            if(G(teambalancestyle) == 0)
                            {
                                if(id < 0) id = j;
                            }
                            else if(G(teambalancehighest))
                            {
                                if(id < 0 || tc[i][id]->balancescore() < cp->balancescore()) id = j;
                            }
                            else
                            {
                                if(id < 0 || tc[i][id]->balancescore() > cp->balancescore()) id = j;
                            }
                        }
                        if(id >= 0)
                        {
                            clientinfo *cp = tc[i][id];
                            cp->swapteam = T_NEUTRAL; // make them rechoose if necessary
                            int t = chooseteam(cp, -1, true);
                            if(t != cp->team)
                            {
                                setteam(cp, t, (m_balreset(gamemode, mutators) ? TT_RESET : 0)|TT_INFOSM, false);
                                cp->lastdeath = 0;
                                tc[i].removeobj(cp);
                                tc[t-T_FIRST].add(cp);
                                moved++;
                            }
                        }
                        else break; // won't get any more
                    }
                    if(!init)
                    {
                        if(moved)
                        {
                            gamelog log(GAMELOG_EVENT);
                            log.addlist("args", "type", "balance");
                            log.addlist("args", "action", "success");
                            log.addlist("args", "flags", GAMELOG_F_BROADCAST);
                            log.addlist("args", "concol", colourcyan);
                            log.addlistf("args", "console", "Teams have now been \fs\fcbalanced\fS");
                            log.push();
                        }
                        else
                        {
                            gamelog log(GAMELOG_EVENT);
                            log.addlist("args", "type", "balance");
                            log.addlist("args", "action", "failure");
                            log.addlist("args", "flags", GAMELOG_F_BROADCAST);
                            log.addlist("args", "concol", colourcyan);
                            log.addlistf("args", "console", "Teams failed to be \fs\fcbalanced\fS");
                            log.push();
                        }
                    }
                    lastteambalance = gamemillis + G(teambalancewait);
                    nextteambalance = 0;
                }
            }
            else
            {
                if(!init && nextteambalance)
                {
                    gamelog log(GAMELOG_EVENT);
                    log.addlist("args", "type", "balance");
                    log.addlist("args", "action", "lapse");
                    log.addlist("args", "flags", GAMELOG_F_BROADCAST);
                    log.addlist("args", "concol", colourcyan);
                    log.addlistf("args", "console", "Teams no longer need to be \fs\fcbalanced\fS");
                    log.push();
                }
                lastteambalance = gamemillis + (nextteambalance ? G(teambalancewait) : G(teambalancedelay));
                nextteambalance = 0;
            }
        }
        else
        {
            if(!init && nextteambalance)
            {
                gamelog log(GAMELOG_EVENT);
                log.addlist("args", "type", "balance");
                log.addlist("args", "action", "unable");
                log.addlist("args", "flags", GAMELOG_F_BROADCAST);
                log.addlist("args", "concol", colourcyan);
                log.addlistf("args", "console", "Teams are no longer able to be \fs\fcbalanced\fS");
                log.push();
            }
            lastteambalance = gamemillis + (nextteambalance ? G(teambalancewait) : G(teambalancedelay));
            nextteambalance = 0;
        }
    }

    void checklimits()
    {
        if(!m_play(gamemode)) return;
        bool wasinovertime = gamestate == G_S_OVERTIME;
        int limit = wasinovertime ? m_mmvar(gamemode, mutators, overtimelimit) : m_timelimit(gamemode, mutators), numt = numteams(gamemode, mutators);
        bool newlimit = limit != oldtimelimit, newtimer = gamemillis - curtime > 0 && gamemillis / 1000 != (gamemillis - curtime) / 1000,
             iterate = newlimit || newtimer;

        if(iterate)
        {
            if(newlimit)
            {
                if(limit && oldtimelimit) gamelimit += (limit - oldtimelimit) * 60000;
                else if(limit) gamelimit = max(gamemillis, limit * 60000);
                oldtimelimit = limit;
            }

            if(timeremaining)
            {
                bool wantsoneminute = timeremaining > 60000;

                if(limit)
                {
                    if(gamemillis >= gamelimit) timeremaining = 0;
                    else timeremaining = max(gamelimit - gamemillis, 0);
                }
                else timeremaining = -1;

                if(!timeremaining)
                {
                    if(gamestate != G_S_OVERTIME && wantsovertime())
                    {
                        limit = oldtimelimit = m_mmvar(gamemode, mutators, overtimelimit);
                        if(limit)
                        {
                            timeremaining = limit*60*1000;
                            int millis = timeremaining;
                            gamelimit += millis;
                            gamelog log(GAMELOG_EVENT);
                            log.addlist("args", "type", "match");
                            log.addlist("args", "action", "overtime");
                            log.addlist("args", "flags", GAMELOG_F_BROADCAST);
                            log.addlist("args", "millis", millis);
                            log.addlist("args", "limit", limit);
                            log.addlist("args", "colour", colouryellow);
                            log.addlistf("args", "console", "Overtime, match extended by \fs\fc%d\fS %s", limit, limit > 1 ? "minutes" : "minute");
                            log.push();
                        }
                        else
                        {
                            timeremaining = -1;
                            gamelimit = 0;
                            gamelog log(GAMELOG_EVENT);
                            log.addlist("args", "type", "match");
                            log.addlist("args", "action", "overtime");
                            log.addlist("args", "flags", GAMELOG_F_BROADCAST);
                            log.addlist("args", "limit", limit);
                            log.addlist("args", "concol", colouryellow);
                            log.addlistf("args", "console", "Overtime, match extended until someone wins");
                            log.push();
                        }
                        setphase(G_S_OVERTIME, 0);
                        wantsoneminute = false;
                    }
                    else
                    {
                        gamelog log(GAMELOG_EVENT);
                        log.addlist("args", "type", "match");
                        log.addlist("args", "action", "timelimit");
                        log.addlist("args", "flags", GAMELOG_F_BROADCAST);
                        log.addlist("args", "concol", colouryellow);
                        log.addlistf("args", "console", "Time limit has been reached");
                        log.push();
                        startintermission();
                        return; // bail
                    }
                }

                if(gs_playing(gamestate) && wantsoneminute && timeremaining > 0 && timeremaining <= 60000)
                {
                    gamelog log(GAMELOG_EVENT);
                    log.addlist("args", "type", "match");
                    log.addlist("args", "action", "oneminute");
                    log.addlist("args", "flags", GAMELOG_F_BROADCAST);
                    log.addlist("args", "colour", colouryellow);
                    log.addlist("args", "console", "One minute remains");
                    log.push();
                }
            }
        }

        if(wasinovertime && !wantsovertime())
        {
            gamelog log(GAMELOG_EVENT);
            log.addlist("args", "type", "match");
            log.addlist("args", "action", "overtime");
            log.addlist("args", "flags", GAMELOG_F_BROADCAST);
            log.addlist("args", "limit", -1);
            log.addlist("args", "concol", colouryellow);
            log.addlistf("args", "console", "Overtime has ended, a winner has been chosen");
            log.push();
            startintermission();
            return; // bail
        }
        if(!m_balance(gamemode, mutators, teamspawns))
        {
            int plimit = 0;
            if(m_dm(gamemode)) plimit = m_dm_oldschool(gamemode, mutators) ? G(fraglimit) : G(pointlimit);
            else if(m_capture(gamemode)) plimit = G(capturelimit);
            else if(m_defend(gamemode)) plimit = G(defendlimit) ? G(defendlimit) : INT_MAX-1;
            else if(m_bomber(gamemode)) plimit = m_bb_hold(gamemode, mutators) ? G(bomberholdlimit) : G(bomberlimit);
            else if(m_speedrun(gamemode) && m_sr_lapped(gamemode, mutators) && !m_sr_gauntlet(gamemode, mutators)) plimit = G(speedrunlimit);
            if(plimit)
            {
                if(m_team(gamemode, mutators))
                {
                    int best = -1;
                    loopi(numt) if(best < 0 || teamscore(i+T_FIRST).total > teamscore(best).total)
                        best = i+T_FIRST;
                    if(best >= 0 && teamscore(best).total >= plimit)
                    {
                        gamelog log(GAMELOG_EVENT);
                        log.addlist("args", "type", "match");
                        log.addlist("args", "action", "scorelimit");
                        log.addlist("args", "flags", GAMELOG_F_BROADCAST);
                        log.addlist("args", "concol", colouryellow);
                        log.addlistf("args", "console", "Score limit has been reached");
                        log.push();
                        startintermission();
                        return; // bail
                    }
                }
                else
                {
                    int best = -1;
                    loopv(clients) if(clients[i]->actortype < A_ENEMY && (best < 0 || clients[i]->points > clients[best]->points))
                        best = i;
                    if(best >= 0 && clients[best]->points >= plimit)
                    {
                        gamelog log(GAMELOG_EVENT);
                        log.addlist("args", "type", "match");
                        log.addlist("args", "action", "scorelimit");
                        log.addlist("args", "flags", GAMELOG_F_BROADCAST);
                        log.addlist("args", "concol", colouryellow);
                        log.addlistf("args", "console", "Score limit has been reached");
                        log.push();
                        startintermission();
                        return; // bail
                    }
                }
            }
        }
        else if(gamelimit > 0 && curbalance < (numt-1))
        {
            int delpart = min(gamelimit/(numt*2), G(balancedelay)), balpart = (gamelimit/numt*(curbalance+1))-delpart;
            if(gamemillis >= balpart)
            {
                if(!nextbalance)
                {
                    nextbalance = gamemillis + delpart;
                    if(delpart >= 1000)
                    {
                        int secs = delpart/1000;
                        gamelog log(GAMELOG_EVENT);
                        log.addlist("args", "type", "balance");
                        log.addlist("args", "action", "swap");
                        log.addlist("args", "flags", GAMELOG_F_BROADCAST);
                        log.addlist("args", "millis", delpart);
                        log.addlist("args", "forcebal", m_forcebal(gamemode, mutators));
                        log.addlist("args", "colour", colourcyan);
                        log.addlistf("args", "console", "Teams will be \fs\fcreassigned\fS in \fs\fc%d\fS %s %s", secs, secs != 1 ? "seconds" : "second", m_forcebal(gamemode, mutators) ? "to switch roles" : "for map symmetry");
                        log.push();
                    }
                }

                if(gamemillis >= nextbalance && canbalancenow())
                {
                    int oldbalance = curbalance;
                    if(++curbalance >= numt) curbalance = 0; // safety first

                    static vector<clientinfo *> assign[T_NUM];
                    loopk(T_NUM) assign[k].setsize(0);
                    loopv(clients) if(isteam(gamemode, mutators, clients[i]->team, T_FIRST))
                        assign[clients[i]->team-T_FIRST].add(clients[i]);

                    int scores[T_NUM] = {0};
                    loopk(numt) scores[k] = teamscore(k + T_FIRST).total;
                    loopk(numt)
                    {
                        int from = mapbals[oldbalance][k], fromt = from - T_FIRST,
                            to = mapbals[curbalance][k], tot = to - T_FIRST;
                        loopv(assign[fromt])
                        {
                            clientinfo *cp = assign[fromt][i];
                            if(cp->swapteam)
                            {
                                loopj(numt) if(mapbals[oldbalance][j] == cp->swapteam)
                                {
                                    cp->swapteam = mapbals[curbalance][j];
                                    break;
                                }
                            }

                            setteam(cp, to, (m_balreset(gamemode, mutators) ? TT_RESET : 0)|TT_INFO, false);
                            cp->lastdeath = 0;
                        }

                        score &cs = teamscore(from);
                        cs.total = scores[tot];
                        sendf(-1, 1, "ri3", N_SCORE, cs.team, cs.total);
                    }

                    gamelog log(GAMELOG_EVENT);
                    log.addlist("args", "type", "balance");
                    log.addlist("args", "action", "swapped");
                    log.addlist("args", "flags", GAMELOG_F_BROADCAST);
                    log.addlist("args", "millis", delpart);
                    log.addlist("args", "forcebal", m_forcebal(gamemode, mutators));
                    log.addlist("args", "colour", colourcyan);
                    log.addlistf("args", "console", "Teams have %sbeen \fs\fcreassigned\fS %s", delpart > 0 ? "now " : "", m_forcebal(gamemode, mutators) ? "to switch roles" : "for map symmetry");
                    log.push();

                    if(smode) smode->balance(oldbalance);
                    mutate(smuts, mut->balance(oldbalance));
                    if(smode) smode->layout();
                    mutate(smuts, mut->layout());
                    nextbalance = 0;
                }
            }
        }
        if(m_balteam(gamemode, mutators, 4) && gamestate != G_S_OVERTIME && gamemillis >= G(teambalancewait) && (!lastteambalance || gamemillis >= lastteambalance) && (!nextteambalance || gamemillis >= nextteambalance))
            doteambalance(false);
    }
    
    bool checktrigid(int i)
    {
        if(!sents.inrange(i) || sents[i].type < 0 || sents[i].type >= MAXENTTYPES) return false; // bad entity
        if(enttype[sents[i].type].idattr < 0) return true; // doesn't have a trigger id attr
        if(sents[i].attrs[enttype[sents[i].type].idattr] <= 0 || sents[i].attrs[enttype[sents[i].type].idattr] > TRIGGERIDS) return true; // falls outside triggerid range
        if(sents[i].attrs[enttype[sents[i].type].idattr] != triggerid) return false; // doesn't match current triggerid
        return true;
    }

    bool checkaffinity(int i)
    { // an affinity entity that belongs to this match's mode, variant and layout
        if(!sents.inrange(i) || sents[i].type != AFFINITY || sents[i].attrs.length() < enttype[AFFINITY].numattrs) return false;
        if(!m_check(sents[i].attrs[enttype[AFFINITY].modesattr], sents[i].attrs[enttype[AFFINITY].modesattr+1], gamemode, mutators)) return false;
        if(!servermapvariant(sents[i].attrs[enttype[AFFINITY].mvattr])) return false;
        return checktrigid(i);
    }

    bool hasitem(int i, bool item = true)
    {
        if((m_speedrun(gamemode) && !m_sr_gauntlet(gamemode, mutators)) || !sents.inrange(i) || sents[i].type != WEAPON) return false;
        if(!servermapvariant(sents[i].attrs[enttype[sents[i].type].mvattr]) || !checktrigid(i) || !m_check(sents[i].attrs[2], sents[i].attrs[3], gamemode, mutators)) return false;
        int attr = m_attr(sents[i].type, sents[i].attrs[0]);
        if(!allowedweap(attr, gamemode, mutators)) return false;
        if(item && m_loadout(gamemode, mutators) && !W2(attr, ammosub, false) && !W2(attr, ammosub, true)) return false;
        return true;
    }

    bool finditem(int i, bool spawned = false)
    {
        if(sents[i].spawned) return true;
        if(spawned && gamemillis < sents[i].millis) return true;
        return false;
    }

    template<class T>
    void sortrandomly(vector<T> &src)
    {
        vector<T> dst;
        dst.reserve(src.length());
        while(src.length()) dst.add(src.removeunordered(rnd(src.length())));
        src.move(dst);
    }

    void setupitems(bool update)
    {
        vector<int> items, enemies;
        bool dospawn = true;
        if(smode && !smode->spawnitems()) dospawn = false;
        mutate(smuts, if(!mut->spawnitems()) dospawn = false);

        loopv(sents)
        {
            if(sents[i].type == ACTOR)
            {
                if(!servermapvariant(sents[i].attrs[enttype[sents[i].type].mvattr])) continue;
                if(sents[i].attrs[0] < 0 || sents[i].attrs[0] >= A_TOTAL || !checktrigid(i)) continue;
                if(!m_check(sents[i].attrs[3], sents[i].attrs[4], gamemode, mutators)) continue;
                if(sents[i].attrs[0] + A_ENEMY == A_TURRET && m_insta(gamemode, mutators)) continue;

                sents[i].millis = gamemillis + G(enemyspawndelay);
                switch(G(enemyspawnstyle) == 3 ? rnd(2)+1 : G(enemyspawnstyle))
                {
                    case 1: enemies.add(i); break;
                    case 2: sents[i].millis += (G(enemyspawntime)+rnd(G(enemyspawntime)))/2; break;
                    default: break;
                }
            }
            else if(!sents[i].isvirtual && enttype[sents[i].type].usetype == EU_ITEM && hasitem(i))
            {
                sents[i].millis = gamemillis;
                if(dospawn)
                {
                    sents[i].millis += G(itemspawndelay);
                    switch(G(itemspawnstyle) == 3 ? rnd(2)+1 : G(itemspawnstyle))
                    {
                        case 1: items.add(i); break;
                        case 2:
                        {
                            int attr = m_attr(sents[i].type, sents[i].attrs[0]), delay = sents[i].type == WEAPON && isweap(attr) ? W(attr, spawntime) : G(itemspawntime);
                            if(delay > 1) sents[i].millis += (delay+rnd(delay))/2;
                            break;
                        }
                        default: break;
                    }
                }
                else sents[i].millis += 60000;
            }
        }

        if(dospawn && !items.empty())
        {
            sortrandomly(items);
            loopv(items) sents[items[i]].millis += G(itemspawndelay)*i;
        }

        if(!enemies.empty())
        {
            sortrandomly(enemies);
            loopv(enemies) sents[enemies[i]].millis += G(enemyspawndelay)*i;
        }
    }

    void setuptriggers(bool update, int id = -1)
    {
        triggerid = id >= 0 ? id : 0;
        loopi(TRIGGERIDS+1) triggers[i].reset(i);
        if(!update) return;

        loopv(sents) if(enttype[sents[i].type].idattr >= 0 && sents[i].attrs[enttype[sents[i].type].idattr] >= 0 && sents[i].attrs[enttype[sents[i].type].idattr] <= TRIGGERIDS)
        {
            if(enttype[sents[i].type].modesattr >= 0 && !m_check(sents[i].attrs[enttype[sents[i].type].modesattr], sents[i].attrs[enttype[sents[i].type].modesattr+1], gamemode, mutators)) continue;
            if(enttype[sents[i].type].mvattr >= 0 && !servermapvariant(sents[i].attrs[enttype[sents[i].type].mvattr])) continue;
            triggers[sents[i].attrs[enttype[sents[i].type].idattr]].ents.add(i);
        }

        if(id < 0)
        {
            vector<int> valid;
            loopi(TRIGGERIDS) if(!triggers[i+1].ents.empty()) valid.add(triggers[i+1].id);
            if(!valid.empty()) triggerid = valid[rnd(valid.length())];
        }

        loopi(TRIGGERIDS) if(triggers[i+1].id != triggerid) loopvk(triggers[i+1].ents)
        {
            if(sents[triggers[i+1].ents[k]].type != TRIGGER) continue;

            if(sents[triggers[i+1].ents[k]].spawned)
            {
                sents[triggers[i+1].ents[k]].spawned = false;
                sents[triggers[i+1].ents[k]].millis = gamemillis;
            }

            sendf(-1, 1, "ri3", N_TRIGGER, triggers[i+1].ents[k], 2);

            loopvj(sents[triggers[i+1].ents[k]].kin) if(sents.inrange(sents[triggers[i+1].ents[k]].kin[j]))
            {
                sents[sents[triggers[i+1].ents[k]].kin[j]].spawned = sents[triggers[i+1].ents[k]].spawned;
                sents[sents[triggers[i+1].ents[k]].kin[j]].millis = sents[triggers[i+1].ents[k]].millis;
            }
        }
    }

    struct spawn
    {
        int current, iteration;
        vector<int> ents;
        vector<int> cycle;

        spawn() { reset(); }
        ~spawn() {}

        void reset()
        {
            ents.shrink(0);
            cycle.shrink(0);
            iteration = 0;
            current = -1;
        }

        void add(int n)
        {
            ents.add(n);
            cycle.add(0);
        }
    } spawns[T_COUNT];

    void setupspawns(bool update)
    {
        totalspawns = 0;
        teamspawns = m_teamspawn(gamemode, mutators);
        loopi(T_COUNT) spawns[i].reset();

        if(update)
        {
            int numt = numteams(gamemode, mutators), cplayers = 0;
            if(m_speedrun(gamemode))
            {
                loopv(sents) if(sents[i].type == PLAYERSTART && servermapvariant(sents[i].attrs[enttype[sents[i].type].mvattr]) && sents[i].attrs[0] == T_NEUTRAL && checktrigid(i) && m_check(sents[i].attrs[3], sents[i].attrs[4], gamemode, mutators))
                {
                    spawns[m_sr_gauntlet(gamemode, mutators) ? T_ALPHA : T_NEUTRAL].add(i);
                    totalspawns++;
                }

                if(!totalspawns) loopv(sents) if(sents[i].type == CHECKPOINT && servermapvariant(sents[i].attrs[enttype[sents[i].type].mvattr]) && sents[i].attrs[6] == CP_START && checktrigid(i) && m_check(sents[i].attrs[3], sents[i].attrs[4], gamemode, mutators))
                {
                    spawns[m_sr_gauntlet(gamemode, mutators) ? T_ALPHA : T_NEUTRAL].add(i);
                    totalspawns++;
                }

                if(m_sr_gauntlet(gamemode, mutators))
                {
                    int enemyspawns = 0;
                    loopv(sents) if(sents[i].type == PLAYERSTART && servermapvariant(sents[i].attrs[enttype[sents[i].type].mvattr]) && sents[i].attrs[0] >= T_OMEGA && checktrigid(i) && m_check(sents[i].attrs[3], sents[i].attrs[4], gamemode, mutators))
                    {
                        loopk(numt-1) spawns[T_OMEGA+k].add(i);
                        totalspawns++;
                        enemyspawns++;
                    }
                    if(!enemyspawns) loopv(sents) if(sents[i].type == CHECKPOINT && servermapvariant(sents[i].attrs[enttype[sents[i].type].mvattr]) && sents[i].attrs[6] == CP_RESPAWN && checktrigid(i) && m_check(sents[i].attrs[3], sents[i].attrs[4], gamemode, mutators))
                    {
                        loopk(numt-1) spawns[T_OMEGA+k].add(i);
                        totalspawns++;
                        enemyspawns++;
                    }
                }

                setmod(sv_numplayers, 0);
                setmod(sv_maxplayers, 0);

                return;
            }

            if(m_duel(gamemode, mutators))
            { // iterate through teams so players spawn on opposite sides in duel
                teamspawns = true;
                numt = T_NUM;
            }

            if(teamspawns)
            {
                loopk(3)
                {
                    loopv(sents) if(sents[i].type == PLAYERSTART && servermapvariant(sents[i].attrs[enttype[sents[i].type].mvattr]) && checktrigid(i) && m_check(sents[i].attrs[3], sents[i].attrs[4], gamemode, mutators))
                    {
                        // a non-team duel keeps only the two opposing sides' spawns, which pickspawn alternates between
                        if(!k && (m_team(gamemode, mutators) ? !isteam(gamemode, mutators, sents[i].attrs[0], T_FIRST) : (sents[i].attrs[0] != T_ALPHA && sents[i].attrs[0] != T_OMEGA)))
                            continue;
                        else if(k == 1 && sents[i].attrs[0] == T_NEUTRAL) continue;
                        else if(k == 2 && sents[i].attrs[0] != T_NEUTRAL) continue;
                        int t = k ? T_NEUTRAL : sents[i].attrs[0];
                        if(t < 0 || t >= T_COUNT) continue; // the map's entities come from a player with N_GAMEINFO
                        spawns[t].add(i);
                        totalspawns++;
                    }

                    if(totalspawns && teamspawns)
                    {
                        loopi(numt) if(spawns[i+T_FIRST].ents.empty())
                        {
                            loopj(T_COUNT) spawns[j].reset();
                            totalspawns = 0;
                            break;
                        }
                    }

                    if(totalspawns) break;
                    teamspawns = false;
                }

                if(totalspawns && teamspawns)
                {
                    int actt = numteams(gamemode, mutators), off = numt-actt;
                    if(off > 0) loopk(off)
                    {
                        int t = T_ALPHA+k*2, v = t+2;
                        if(isteam(gamemode, mutators, t, T_FIRST) && isteam(gamemode, mutators, v, T_FIRST))
                            loopv(spawns[t].ents) spawns[v].add(spawns[t].ents[i]);
                    }
                }
            }

            if(!totalspawns)
            { // use all neutral spawns
                teamspawns = false;
                loopv(sents) if(sents[i].type == PLAYERSTART && servermapvariant(sents[i].attrs[enttype[sents[i].type].mvattr]) && sents[i].attrs[0] == T_NEUTRAL && checktrigid(i) && m_check(sents[i].attrs[3], sents[i].attrs[4], gamemode, mutators))
                {
                    spawns[T_NEUTRAL].add(i);
                    totalspawns++;
                }
            }

            if(!totalspawns)
            { // use all spawns
                teamspawns = false;
                loopk(2)
                {
                    loopv(sents) if(sents[i].type == PLAYERSTART && servermapvariant(sents[i].attrs[enttype[sents[i].type].mvattr]) && (k || (checktrigid(i) && m_check(sents[i].attrs[3], sents[i].attrs[4], gamemode, mutators))))
                    {
                        spawns[T_NEUTRAL].add(i);
                        totalspawns++;
                    }
                    if(totalspawns) break;
                }
            }

            if(totalspawns) cplayers = totalspawns/2;
            else
            { // we can cheat and use weapons for spawns
                teamspawns = false;
                loopv(sents) if(sents[i].type == WEAPON)
                {
                    spawns[T_NEUTRAL].add(i);
                    totalspawns++;
                }
                cplayers = totalspawns/3;
            }

            if(!m_edit(gamemode))
            {
                if(!cplayers) cplayers = totalspawns ? totalspawns : 1;
                int np = G(numplayers) ? G(numplayers) : cplayers, mp = G(maxplayers) ? G(maxplayers) : np*3;
                if(m_team(gamemode, mutators))
                {
                    int offt = np%numt, offq = mp%numt;
                    if(offt) np += numt-offt;
                    if(offq) mp += numt-offq;
                }
                if(mp < np) mp = np;
                setmod(sv_numplayers, np);
                setmod(sv_maxplayers, mp);
            }
        }
    }

    int pickspawn(clientinfo *ci)
    {
        if(ci->actortype >= A_ENEMY) return ci->spawnpoint;

        if(m_speedrun(gamemode) && !ci->cpnodes.empty() && (!m_sr_gauntlet(gamemode, mutators) || ci->team == T_ALPHA) && !m_sr_endurance(gamemode, mutators))
        {
            int checkpoint = ci->cpnodes.last();
            if(sents.inrange(checkpoint)) return checkpoint;
        }

        if(totalspawns)
        {
            int rot = G(spawnrotate), team = teamspawns && m_teamspawn(gamemode, mutators) ? ci->team : T_NEUTRAL;
            if(m_duke(gamemode, mutators))
            {
                if(m_duel(gamemode, mutators) && !m_team(gamemode, mutators)) // only use the opposing teams
                    team = spawns[T_ALPHA].iteration <= spawns[T_OMEGA].iteration ? T_ALPHA : T_OMEGA;
                if(!rot) rot = 2; // letting the client decide would be bad in duel/survivor
            }

            if(team != T_NEUTRAL && spawns[team].ents.empty()) team = T_NEUTRAL; // not that this should happen

            switch(rot)
            {
                case 2:
                { // random
                    static vector<int> lowest; lowest.setsize(0);

                    loopv(spawns[team].cycle) if(lowest.empty() || spawns[team].cycle[i] <= spawns[team].cycle[lowest[0]])
                    {
                        if(spawns[team].cycle.length() >= 2 && spawns[team].current == i) continue; // avoid using this one again straight away
                        if(!lowest.empty() && spawns[team].cycle[i] < spawns[team].cycle[lowest[0]]) lowest.setsize(0);
                        lowest.add(i);
                    }

                    if(!lowest.empty())
                    {
                        spawns[team].current = lowest[lowest.length() >= 2 ? rnd(lowest.length()) : 0];
                        break;
                    }
                    // fall through if this fails..
                }
                case 1:
                { // sequential
                    if(++spawns[team].current >= spawns[team].ents.length()) spawns[team].current = 0;
                    break;
                }
                case 0: default: return -1; // let the client decide..
            }

            if(spawns[team].ents.inrange(spawns[team].current))
            {
                spawns[team].iteration++;
                spawns[team].cycle[spawns[team].current]++;
                return spawns[team].ents[spawns[team].current];
            }
        }
        return -1;
    }

    void setupgameinfo(bool update = false)
    {
        setuptriggers(true, G(forcetriggerid));
        setupitems(true);
        setupspawns(true);
        if(smode) smode->setupaffinity();
        if(!update)
        {
            mapgameinfo = -1;
            hasgameinfo = true;
        }

        sendf(-1, 1, "ri2", N_GAMESERVINFO, triggerid);
    }

    void changelayout()
    { // everything that follows the layout is set up again for the one forced
        if(hasgameinfo) setupgameinfo(true);
    }

    void changemapvariant(int variant)
    {
        if(variant != smapvariant)
        {
            smapvariant = variant;
            setupgameinfo(true);
        }
    }

    void sendspawn(clientinfo *ci)
    {
        int weap = -1, health = ci->gethealth(gamemode, mutators);
        if(ci->actortype >= A_ENEMY)
        {
            bool hasent = sents.inrange(ci->spawnpoint) && sents[ci->spawnpoint].type == ACTOR;
            if(m_sweaps(gamemode, mutators) || A(ci->actortype, abilities)&(1<<A_A_DROPKICK)) weap = m_weapon(ci->actortype, gamemode, mutators);
            else weap = hasent && sents[ci->spawnpoint].attrs[6] > 0 ? sents[ci->spawnpoint].attrs[6]-1 : m_weapon(ci->actortype, gamemode, mutators);
            if(!m_insta(gamemode, mutators) && hasent && sents[ci->spawnpoint].attrs[7] > 0) health = max(sents[ci->spawnpoint].attrs[7], 1);
        }

        int spawn = pickspawn(ci);
        ci->spawnstate(gamemode, mutators, weap, health);
        ci->updatetimeplayed();

        sendf(ci->clientnum, 1, "ri9i5vvi2", N_SPAWNSTATE, ci->clientnum, spawn, ci->state, ci->points, ci->frags, ci->deaths, ci->totalpoints, ci->totalfrags, ci->totaldeaths, ci->timeplayed, ci->health, ci->cptime, ci->weapselect, W_MAX*W_A_MAX, &ci->weapammo[0][0], W_MAX, &ci->weapent[0], ci->firelock, ci->lefthanded ? 1 : 0);

        ci->lastspawn = gamemillis;
    }

    template<class T>
    void sendstate(clientinfo *ci, T &p)
    {
        ci->updatetimeplayed();
        putint(p, ci->state);
        putint(p, ci->points);
        putint(p, ci->frags);
        putint(p, ci->deaths);
        putint(p, ci->totalpoints);
        putint(p, ci->totalfrags);
        putint(p, ci->totaldeaths);
        putint(p, ci->timeplayed);
        putint(p, ci->health);
        putint(p, ci->cptime);
        putint(p, ci->weapselect);
        loopi(W_MAX) loopj(W_A_MAX) putint(p, ci->weapammo[i][j]);
        loopi(W_MAX) putint(p, ci->weapent[i]);
        putint(p, ci->firelock);
        putint(p, ci->lefthanded ? 1 : 0);
    }

    void listdemos(int cn)
    {
        packetbuf p(MAXTRANS, ENET_PACKET_FLAG_RELIABLE);
        putint(p, N_SENDDEMOLIST);
        putint(p, demos.length());
        loopv(demos)
        {
            sendstring(demos[i].info, p);
            putint(p, demos[i].len);
            putint(p, demos[i].ctime);
        }
        sendpacket(cn, 1, p.finalize());
    }

    void cleardemos(int n)
    {
        if(!n)
        {
            loopv(demos) delete[] demos[i].data;
            demos.shrink(0);
            srvoutf(4, colouryellow, "Cleared all demos");
        }
        else if(demos.inrange(n-1))
        {
            delete[] demos[n-1].data;
            demos.remove(n-1);
            srvoutf(4, colouryellow, "Cleared demo \fs\fc%d\fS", n);
        }
    }

    // a map or demo still queued to this client holds back another of its kind, so requests can't queue copies faster than they're taken
    bool transferbusy(clientinfo *ci, int kind)
    {
        if(!clienttransfers(ci->clientnum, kind)) return false;
        if(!ci->transferwarn || totalmillis-ci->transferwarn >= 1000)
        {
            ci->transferwarn = totalmillis ? totalmillis : 1;
            srvmsgf(ci->clientnum, colouryellow, "Still sending you the last %s, please wait..", kind == TRANSFER_DEMO ? "demo" : "map");
        }
        return true;
    }

    void senddemo(clientinfo *ci, int num, int dni)
    {
        if(!num) num = demos.length();
        if(!demos.inrange(num-1) || transferbusy(ci, TRANSFER_DEMO)) return;
        demofile &d = demos[num-1];
        packetbuf p(MAXTRANS+d.len, ENET_PACKET_FLAG_RELIABLE);
        putint(p, N_SENDDEMO);
        putint(p, d.ctime);
        putint(p, dni);
        p.put(d.data, d.len);
        sendtransfer(ci->clientnum, 2, p.finalize(), TRANSFER_DEMO);
    }

    void sendwelcome(clientinfo *ci);
    int welcomepacket(packetbuf &p, clientinfo *ci);

    void enddemoplayback()
    {
        if(!demoplayback) return;
        DELETEP(demoplayback);
        loopv(clients) sendf(clients[i]->clientnum, 1, "ri3", N_DEMOPLAYBACK, 0, clients[i]->clientnum);
        srvoutgamelogf(4, colouryellow, "Demo playback finished");
        loopv(clients) sendwelcome(clients[i]);
        startintermission(true);
        resetgamevars(true);
    }

    void setupdemoplayback()
    {
        demoheader hdr;
        stringz(msg);
        defformatstring(file, strstr(smapname, "maps/") == smapname || strstr(smapname, "maps\\") == smapname ? "%s.dmo" : "demos/%s.dmo", smapname);
        demoplayback = opengzfile(file, "rb");
        if(!demoplayback) formatstring(msg, "Could not read demo \fs\fc%s\fS", file);
        else if(demoplayback->read(&hdr, sizeof(demoheader)) != sizeof(demoheader) || memcmp(hdr.magic, VERSION_DEMOMAGIC, sizeof(hdr.magic)))
            formatstring(msg, "Sorry, \fs\fc%s\fS is not a demo file", file);
        else
        {
            lilswap(&hdr.gamever, 4);
            if(hdr.gamever != VERSION_GAME)
                formatstring(msg, "Demo \fs\fc%s\fS requires %s version of %s (with protocol version %d)", file, hdr.gamever < VERSION_GAME ? "an older" : "a newer", versionname, hdr.gamever);
        }
        if(msg[0])
        {
            DELETEP(demoplayback);
            srvoutgamelogf(4, colourred, "%s", msg);
            return;
        }

        srvoutgamelogf(4, colouryellow, "Playing demo \fs\fc%s\fS", file);
        sendf(-1, 1, "ri3", N_DEMOPLAYBACK, 1, -1);

        if(demoplayback->read(&nextplayback, sizeof(nextplayback)) != sizeof(nextplayback))
        {
            enddemoplayback();
            return;
        }
        lilswap(&nextplayback, 1);
    }

    void readdemo()
    {
        if(!demoplayback || paused) return;
        while(gamemillis >= nextplayback)
        {
            int chan, len;
            if(demoplayback->read(&chan, sizeof(chan)) != sizeof(chan) ||
                demoplayback->read(&len, sizeof(len)) != sizeof(len))
            {
                enddemoplayback();
                return;
            }
            lilswap(&chan, 1);
            lilswap(&len, 1);
            ENetPacket *packet = enet_packet_create(NULL, len, 0);
            if(!packet || demoplayback->read(packet->data, len) != size_t(len))
            {
                if(packet) enet_packet_destroy(packet);
                enddemoplayback();
                return;
            }
            sendpacket(-1, chan, packet);
            if(!packet->referenceCount) enet_packet_destroy(packet);
            if(!demoplayback) break;
            if(demoplayback->read(&nextplayback, sizeof(nextplayback)) != sizeof(nextplayback))
            {
                enddemoplayback();
                return;
            }
            lilswap(&nextplayback, 1);
        }
    }

    void prunedemos(int extra = 0)
    {
        int n = clamp(demos.length()+extra-G(democount), 0, demos.length());
        if(n <= 0) return;
        loopi(n) delete[] demos[i].data;
        demos.remove(0, n);
    }

    struct demoinfo
    {
        demoheader hdr;
        string file;
    };
    vector<demoinfo> demoinfos;
    vector<char *> faildemos;

    int scandemo(const char *name)
    {
        if(!name || !*name) return -1;
        loopv(demoinfos) if(!strcmp(demoinfos[i].file, name)) return i;
        loopv(faildemos) if(!strcmp(faildemos[i], name)) return -1;
        stream *f = opengzfile(name, "rb");
        if(!f)
        {
            faildemos.add(newstring(name));
            return -1;
        }
        int num = demoinfos.length();
        demoinfo &d = demoinfos.add();
        copystring(d.file, name);
        stringz(msg);
        if(f->read(&d.hdr, sizeof(demoheader)) != sizeof(demoheader) || memcmp(d.hdr.magic, VERSION_DEMOMAGIC, sizeof(d.hdr.magic)))
            formatstring(msg, "\fs\fc%s\fS is not a demo file", name);
        else
        {
            lilswap(&d.hdr.gamever, 4);
        }
        delete f;
        if(msg[0])
        {
            conoutf(colourred, "%s", msg);
            demoinfos.pop();
            faildemos.add(newstring(name));
            return -1;
        }
        return num;
    }

    void adddemo()
    {
        if(!demotmp) return;

        int len = (int)min(demotmp->size(), stream::offset(G(demomaxsize) + 0x10000));
        demofile &d = demos.add();
        d.ctime = clocktime;
        d.data = new uchar[len];
        d.len = len;
        formatstring(d.info, "%s on %s", gamename(gamemode, mutators, 0, 32), smapname);
        relayf(4, colouryellow, "Demo \fs\fc%s\fS recorded \fs\fc%s UTC\fS [\fs\fw%.2f%s\fS]", d.info, gettime(d.ctime, "%Y-%m-%d %H:%M.%S"), d.len > 1024*1024 ? d.len/(1024*1024.f) : d.len/1024.0f, d.len > 1024*1024 ? "MB" : "kB");
        sendf(-1, 1, "ri4s", N_DEMOREADY, demos.length(), d.ctime, d.len, d.info);
        demotmp->seek(0, SEEK_SET);
        demotmp->read(d.data, len);
        DELETEP(demotmp);

        if(G(demoautoserversave))
        {
            // a player can vote for any valid map name, so only plain characters of it, and not too many, go in the file name
            string dafilemap;
            copystring(dafilemap, smapname, 64+1);
            for(char *c = dafilemap; *c; c++) if(!isalnum(uchar(*c)) && *c != '-' && *c != '_') *c = '_';
            stringz(dafilepath);
            if(*filetimeformat) formatstring(dafilepath, "demos/sv_%s_%s-%s.dmo", gettime(d.ctime, filetimeformat), gamename(gamemode, mutators, 1, 32, '_'), dafilemap);
            else formatstring(dafilepath, "demos/sv_%u_%s-%s.dmo", uint(d.ctime), gamename(gamemode, mutators, 1, 32, '_'), dafilemap);
            stream *dafile = openrawfile(dafilepath, "w");
            if(dafile)
            {
                dafile->write(d.data, d.len);
                dafile->close();
                DELETEP(dafile);
            }
            else conoutf(colourred, "Could not save demo: %s", dafilepath);
        }

        if(G(demoserverkeeptime))
        {
            vector<char *> files;
            listfiles("demos", "dmo", files);
            loopvrev(files) if(!strncmp(files[i], "sv_", 3))
            {
                defformatstring(dirfile, "demos/%s.dmo", files[i]);
                int q = scandemo(dirfile);
                if(q >= 0 && (clocktime - demoinfos[q].hdr.starttime) >= G(demoserverkeeptime))
                {
                    const char *fullfile = findfile(dirfile, "r");
                    if(fullfile && *fullfile && !unlink(fullfile))
                    {
                        conoutf(colourwhite, "Deleted old demo: %s", files[i]);
                        demoinfos.remove(q);
                    }
                }
            }
            files.deletearrays();
        }
    }

    void enddemorecord(bool full)
    {
        if(!demorecord) return;
        DELETEP(demorecord);
        if(!demotmp) return;
        if(!full && !G(demokeep)) { DELETEP(demotmp); }
        else
        {
            prunedemos(1);
            adddemo();
        }
    }

    void writedemo(int chan, void *data, int len)
    {
        if(!demorecord) return;
        int stamp[3] = { gamemillis, chan, len };
        lilswap(stamp, 3);
        demorecord->write(stamp, sizeof(stamp));
        demorecord->write(data, len);
        if(demorecord->rawtell() >= G(demomaxsize)) enddemorecord(!gs_playing(gamestate));
    }

    void recordpacket(int chan, void *data, int len)
    {
        writedemo(chan, data, len);
    }

    void setupdemorecord()
    {
        if(demorecord) enddemorecord(false);
        if(m_demo(gamemode) || m_edit(gamemode)) return;
        demonextmatch = false;

        demotmp = opentempfile("backups/demorecord", "w+b");
        stream *f = opengzfile(NULL, "wb", demotmp);
        if(!f) { DELETEP(demotmp); return; }

        demorecord = f;

        demoheader hdr;
        memcpy(hdr.magic, VERSION_DEMOMAGIC, sizeof(hdr.magic));
        hdr.gamever = VERSION_GAME;
        hdr.gamemode = gamemode;
        hdr.mutators = mutators;
        hdr.starttime = clocktime;
        lilswap(&hdr.gamever, 4);
        copystring(hdr.mapname, smapname);
        demorecord->write(&hdr, sizeof(demoheader));

        packetbuf p(MAXTRANS, ENET_PACKET_FLAG_RELIABLE);
        welcomepacket(p, NULL);
        writedemo(1, p.buf, p.len);
    }

    void endmatch()
    {
        setpause(false);
        checkdemorecord(true);
        setmod(sv_botoffset, 0);
        if(G(resetmmonend) >= 2) mastermode = MASTERMODE_OPEN;
        if(G(resetvarsonend) >= 2) resetgamevars(false);
        if(G(resetallowsonend) >= 2) resetcontrols(ipinfo::ALLOW);
        if(G(resetbansonend) >= 2) resetcontrols(ipinfo::BAN);
        if(G(resetmutesonend) >= 2) resetcontrols(ipinfo::MUTE);
        if(G(resetlimitsonend) >= 2) resetcontrols(ipinfo::LIMIT);
        if(G(resetexceptsonend) >= 2) resetcontrols(ipinfo::EXCEPT);
    }

    // the privilege needed for this value of a match setting, or 0 when it isn't locked
    int msetlock(int setting, int value)
    {
        if(setting == MSET_TIME) return intimelimits(G(timelimitvotes), value) ? G(timelimitlock) : (G(vetolock) ? G(vetolock) : int(PRIV_MAX));
        if(G(ailock)) switch(G(ailocktype))
        {
            case 1: return G(ailock);
            case 2:
            {
                if(setting == MSET_BOTS && value) break; // only gives back what the server fills
                int bit = setting == MSET_BOTS ? int(AI_BOTSOFF) : value;
                if(!(G(ailockfilter)&(1<<bit))) return G(ailock);
                break;
            }
            case 0: default: break;
        }
        return 0;
    }

    // co-op needs its bots, so they can't be turned off for one
    bool aicooplocked(int setting, int value, int mode, int muts)
    {
        return setting == MSET_BOTS && !value && m_coop(mode, muts);
    }

    int msetcurrent(int setting)
    {
        return setting == MSET_TIME ? m_timelimit(gamemode, mutators) : (setting == MSET_BOTS ? G(aibots) : G(aiskill));
    }

    // whether the match being played has already gone on for longer than a time limit would let it
    bool timelimitpassed(int value)
    {
        if(gamestate == G_S_OVERTIME) return true;
        if(!value || gamestate != G_S_PLAYING) return false;
        int limit = m_timelimit(gamemode, mutators);
        return gamemillis >= (limit ? gamelimit + (value-limit)*60000 : value*60000);
    }

    // whether the match being played can't take this value of a setting, and what to tell someone who asks for it
    const char *msetunfit(int setting, int value)
    {
        if(aicooplocked(setting, value, gamemode, mutators)) return "Bots can't be turned off in a co-op match";
        if(setting == MSET_TIME)
        {
            if(!m_play(gamemode)) return "There is no match to give a time limit";
            if(gamestate == G_S_OVERTIME) return "The time limit can't be changed in overtime";
            if(timelimitpassed(value)) return "The match has already gone on for longer than that";
        }
        return NULL;
    }

    // votes for the time limit of the next match stay when the one being played gets another
    void clearsetvotes(int setting)
    {
        bool next = setting == MSET_TIME && !gs_intermission(gamestate);
        loopv(clients) if(clients[i]->setvote[setting] >= 0 && !(next && clients[i]->timenext))
        {
            clients[i]->setvote[setting] = -1;
            sendf(-1, 1, "ri4", N_SETVOTE, clients[i]->clientnum, setting, -1);
        }
    }

    extern void checkvar(ident *id, const char *arg);
    void setmatchtimelimit(int value)
    {
        string val;
        formatstring(val, "%d", value);
        checkvar(getident("sv_matchtimelimit"), val);
        setmod(sv_matchtimelimit, value);
    }

    void applymset(int setting, int value)
    {
        clearsetvotes(setting);
        if(!msetvalid(setting, value) || value == msetcurrent(setting)) return;
        if(setting == MSET_TIME) { setmatchtimelimit(value); return; }
        string val;
        formatstring(val, "%d", value);
        if(setting == MSET_BOTS)
        {
            checkvar(getident("sv_aibots"), val);
            setmod(sv_aibots, value);
        }
        else
        {
            checkvar(getident("sv_aiskill"), val);
            setmod(sv_aiskill, value);
        }
    }

    // the value of a match setting voted in, or -1. Unless forced by the time running out it must reach the style's share by itself, however the map's vote went.
    // With current set it is for the match being played, leaving out time limits asked for the next
    int setvotewinner(int setting, int style, bool force, bool current = false)
    {
        struct valuecount { int value, count; };
        vector<valuecount> counts;
        int votes = 0, maxvotes = 0, best = 0, ties = 0;
        loopv(clients)
        {
            clientinfo *oi = clients[i];
            if(oi->actortype > A_PLAYER) continue;
            bool voted = msetvalid(setting, oi->setvote[setting]) && !(current && setting == MSET_TIME && oi->timenext);
            if(G(votefilter) && !gs_waiting(gamestate) && oi->state == CS_SPECTATOR && !voted) continue; // filter out spectators who haven't voted
            maxvotes++;
            if(!voted) continue;
            votes++;
            int n = -1;
            loopvj(counts) if(counts[j].value == oi->setvote[setting]) { n = j; break; }
            if(n < 0)
            {
                n = counts.length();
                valuecount &c = counts.add();
                c.value = oi->setvote[setting];
                c.count = 0;
            }
            counts[n].count++;
        }
        if(!votes) return -1;
        if(style == 3)
        {
            if(!force) return -1;
            int r = rnd(votes);
            loopv(counts) if((r -= counts[i].count) < 0) return counts[i].value;
            return -1;
        }
        loopv(counts) best = max(best, counts[i].count);
        loopv(counts) if(counts[i].count == best) ties++;
        if(!force && (ties > 1 || (style == 2 ? best < maxvotes : (style != 1 || best < maxvotes*G(votethreshold))))) return -1;
        int r = rnd(ties);
        loopv(counts) if(counts[i].count == best && !r--) return counts[i].value;
        return -1;
    }

    // applies the votes on its settings during a match, which goes on
    void checksetvotes()
    {
        loopi(MSET_MAX)
        {
            int value = setvotewinner(i, G(votestyle), false, true);
            if(value < 0 || msetunfit(i, value)) continue;
            if(value != msetcurrent(i)) srvoutf(3, colouryellow, "Vote passed: %s \fs\fy%s\fS", msetname(i), msetvalue(i, value));
            applymset(i, value);
        }
    }

    bool checkvotes(bool force)
    {
        shouldcheckvotes = false;
        int style = gamestate == G_S_VOTING ? G(voteinterm) : G(votestyle);
        if(style == 3 && !force) return false;
        vector<votecount> votes;
        int maxvotes = 0;
        loopv(clients)
        {
            clientinfo *oi = clients[i];
            if(oi->actortype > A_PLAYER) continue;
            if(G(votefilter) && !gs_waiting(gamestate) && oi->state == CS_SPECTATOR && !*oi->mapvote) continue; // filter out spectators who haven't voted
            maxvotes++;
            if(!*oi->mapvote) continue;
            if(style == 3) votes.add(votecount(oi->mapvote, oi->modevote, oi->mutsvote, oi->variantvote, oi->clientnum));
            else
            {
                votecount *vc = NULL;
                loopvj(votes) if(!strcmp(oi->mapvote, votes[j].map) && oi->modevote == votes[j].mode && oi->mutsvote == votes[j].muts && oi->variantvote == votes[j].variant)
                {
                    vc = &votes[j];
                    break;
                }
                if(!vc) vc = &votes.add(votecount(oi->mapvote, oi->modevote, oi->mutsvote, oi->variantvote, oi->clientnum));
                vc->count++;
            }
        }

        votecount *best = NULL;
        bool passed = force;
        if(style == 3) best = !votes.empty() ? &votes[rnd(votes.length())] : NULL;
        else
        {
            int morethanone = 0;
            loopv(votes) if(!best || votes[i].count >= best->count)
            {
                if(best && votes[i].count == best->count) morethanone++;
                else morethanone = 0;
                best = &votes[i];
            }
            if(force && morethanone)
            {
                int r = rnd(morethanone+1), n = 0;
                loopv(votes) if(votes[i].count == best->count)
                {
                    if(n != r) n++;
                    else { best = &votes[i]; break; }
                }
            }
            if(!passed && best) switch(style)
            {
                case 2: passed = best->count >= maxvotes; break;
                case 1: passed = best->count >= maxvotes*G(votethreshold); break;
                case 0: default: break;
            }
        }
        if(passed)
        {
            int setwins[MSET_MAX], minutes = -1;
            loopi(MSET_MAX) setwins[i] = nextmset[i] >= 0 ? -1 : setvotewinner(i, style, force); // one forced stands
            #define APPLYSETWINS(mode, muts) \
                loopi(MSET_MAX) if(setwins[i] >= 0 && (i == MSET_TIME ? m_play(mode) : !aicooplocked(i, setwins[i], mode, muts))) \
                { \
                    if(i == MSET_TIME || setwins[i] != msetcurrent(i)) srvoutf(3, colouryellow, "Vote passed: %s \fs\fy%s\fS", msetname(i), msetvalue(i, setwins[i])); \
                    if(i == MSET_TIME) minutes = setwins[i]; \
                    else applymset(i, setwins[i]); \
                }
            sendpackets(true);
            endmatch();
            if(best)
            {
                APPLYSETWINS(best->mode, best->muts);
                relayf(3, colouryellow, "Vote passed: \fs\fy%s\fS on \fs\fo%s\fS%s", gamename(best->mode, best->muts), best->map, votevariantname(best->variant));
                changemap(best->map, best->mode, best->muts, -2, best->cn, best->variant, minutes);
            }
            else
            {
                int mode = G(rotatemode) ? -1 : gamemode, muts = G(rotatemuts) ? -1 : mutators;
                changemode(mode, muts);
                const char *map = choosemap(smapname, mode, muts);
                APPLYSETWINS(mode, muts);
                relayf(3, colouryellow, "Server chooses: \fs\fy%s\fS on \fs\fo%s\fS", gamename(mode, muts), map);
                changemap(map, mode, muts, -1, -1, MPV_ANY, minutes);
            }
            #undef APPLYSETWINS
            return true;
        }
        if(!gs_intermission(gamestate)) checksetvotes(); // once a match is over they wait for the next
        return false;
    }

    bool mutscmp(int req, int limit)
    {
        if(req)
        {
            if(!limit) return false;
            loopi(G_M_MAX) if(req&(1<<i) && !(limit&(1<<i))) return false;
        }
        return true;
    }

    // the privilege votelock asks of this game, or 0 when it isn't locked
    int votelocked(const char *reqmap, int reqmode, bool israndom)
    {
        if(G(votelock)) switch(G(votelocktype))
        {
            case 1: return G(votelock);
            case 2:
                if(!israndom && !m_edit(reqmode))
                {
                    int n = listincludes(sv_previousmaps, reqmap, strlen(reqmap));
                    if(n >= 0 && n < G(maphistory)) return G(votelock);
                }
                break;
            case 0: default: break;
        }
        return 0;
    }

    // the privilege modelock asks of this mode, or 0 when it isn't locked
    int modelocked(int reqmode, int reqmuts)
    {
        if(G(modelock)) switch(G(modelocktype))
        {
            case 1: return G(modelock);
            case 2: if(!((1<<reqmode)&G(modelockfilter)) || !mutscmp(reqmuts, G(mutslockfilter))) return G(modelock); break;
            case 0: default: break;
        }
        return 0;
    }

    // the privilege mapslock asks of this map, or 0 when it isn't locked
    int mapslocked(const char *reqmap, int reqmode, int reqmuts, bool israndom)
    {
        if(m_edit(reqmode) || !G(mapslock) || israndom) return 0;
        char *list = NULL;
        switch(G(mapslocktype))
        {
            case 1:
            {
                list = newstring(G(allowmaps));
                mapcull(list, reqmode, reqmuts, numclients(), G(mapsfilter), true);
                break;
            }
            case 2:
            {
                maplist(list, reqmode, reqmuts, numclients(), G(mapsfilter), true);
                break;
            }
            case 0: default: break;
        }
        if(!list) return 0;
        bool found = listincludes(list, reqmap, strlen(reqmap)) >= 0;
        DELETEA(list);
        return found ? 0 : G(mapslock);
    }

    // whether a player's votes are carried out without waiting for anyone else's
    bool canforce(clientinfo *ci)
    {
        return (G(vetolock) && haspriv(ci, G(vetolock))) || !numclients(ci->clientnum);
    }

    bool autoforce(clientinfo *ci)
    {
        return (mastermode == MASTERMODE_VETO && G(vetolock) && haspriv(ci, G(vetolock))) || !numclients(ci->clientnum);
    }

    bool denyforce(clientinfo *ci)
    {
        if(canforce(ci)) return false;
        haspriv(ci, G(vetolock) ? G(vetolock) : int(PRIV_MAX), "force a vote");
        return true;
    }

    // tells the player why when they can't have this value of a match setting. Someone may second a vote already made, but not force it
    bool setvotedenied(clientinfo *ci, int setting, int value, bool force)
    {
        if(!force) loopv(clients) if(clients[i] != ci && clients[i]->actortype == A_PLAYER && clients[i]->setvote[setting] == value) return false;
        int lock = msetlock(setting, value);
        return lock && !haspriv(ci, lock, setting == MSET_TIME ? (intimelimits(G(timelimitvotes), value) ? "change the time limit" : "suggest that time limit") : setting == MSET_BOTS ? (value ? "turn bots on" : "turn bots off") : (G(ailocktype) == 2 ? "choose a locked AI skill" : "change the AI skill"));
    }

    // tells the player when a match setting was already forced for the next match, which votes can't change
    bool msetsettled(clientinfo *ci, int setting)
    {
        if(nextmset[setting] < 0) return false;
        srvmsgf(ci->clientnum, colourred, "The next match already has %s \fs\fy%s\fS", msetname(setting), msetvalue(setting, nextmset[setting]));
        return true;
    }

    void castsetvote(clientinfo *ci, int setting, int value)
    {
        ci->setvote[setting] = value;
        ci->lastsetvote[setting] = totalmillis ? totalmillis : 1;
        sendf(-1, 1, "ri4", N_SETVOTE, ci->clientnum, setting, value);
        relayf(3, colouryellow, "%s suggests %s \fs\fy%s\fS", colourname(ci), msetname(setting), msetvalue(setting, value));
    }

    void forcemset(int setting, int value, const char *who)
    {
        if(gs_intermission(gamestate)) nextmset[setting] = value; // the match is over, so it's for the next
        if(setting == MSET_TIME && gs_intermission(gamestate))
        {
            clearsetvotes(setting);
            srvoutf(3, colouryellow, "%s forced %s \fs\fy%s\fS for the next match", who, msetname(setting), msetvalue(setting, value));
            return;
        }
        if(value != msetcurrent(setting))
        {
            if(setting == MSET_BOTS) srvoutf(3, colouryellow, "%s turned bots \fs\fy%s\fS", who, msetvalue(setting, value));
            else srvoutf(3, colouryellow, "%s forced %s \fs\fy%s\fS", who, msetname(setting), msetvalue(setting, value));
        }
        applymset(setting, value);
    }

    void setvote(int setting, int value, bool force, int sender)
    {
        clientinfo *ci = (clientinfo *)getinfo(sender);
        if(!ci || !msetvalid(setting, value)) return;
        if(force && denyforce(ci)) return;
        bool now = force || autoforce(ci);
        if(!now)
        {
            if(ci->setvote[setting] == value && !(setting == MSET_TIME && ci->timenext)) return;
            if(ci->lastsetvote[setting] && totalmillis-ci->lastsetvote[setting] <= G(votewait))
            {
                srvmsgf(ci->clientnum, colourred, "Please wait a moment before changing your vote");
                return;
            }
        }
        // the next match may take what this one can't, and a player may already have voted for one
        const char *unfit = gs_intermission(gamestate) ? NULL : msetunfit(setting, value);
        if(unfit && (now || !*ci->mapvote || (setting == MSET_TIME ? !m_play(ci->modevote) : m_coop(ci->modevote, ci->mutsvote))))
        {
            srvmsgf(ci->clientnum, colourred, "%s", unfit);
            return;
        }
        if(setvotedenied(ci, setting, value, force) || (!now && msetsettled(ci, setting))) return;
        if(now)
        {
            forcemset(setting, value, colourname(ci));
            return;
        }
        if(setting == MSET_TIME) ci->timenext = unfit != NULL;
        castsetvote(ci, setting, value);
        checkvotes();
    }

    // variant is the map variant asked for or MPV_ANY, skill, bots and minutes the settings of the match or -1
    void vote(const char *reqmap, int &reqmode, int &reqmuts, int sender, bool force = false, int variant = MPV_ANY, int skill = -1, int bots = -1, int minutes = -1)
    {
        clientinfo *ci = (clientinfo *)getinfo(sender);
        if(!ci) return;
        if(force && denyforce(ci)) return;
        reqmuts |= G(mutslockforce);
        modecheck(reqmode, reqmuts);
        if(!m_game(reqmode)) return;
        if(!reqmap || !*reqmap) reqmap = "<random>";
        bool israndom = !strcmp(reqmap, "<random>");
        if(!israndom && !validmapname(reqmap))
        {
            srvmsgf(ci->clientnum, colourred, "That isn't a map's name");
            return;
        }
        if(m_local(reqmode) && !ci->local)
        {
            srvmsgf(ci->clientnum, colourred, "Access denied, you must be a local client to start a %s game", gametype[reqmode].name);
            return;
        }
        // a demo brings its own, and the server's choice stands whatever is asked for, so votes that would play the same count together
        variant = m_demo(reqmode) ? int(MPV_ANY) : (G(forcemapvariant) ? G(forcemapvariant) : votevariant(variant));
        bool hasvote = false, hasveto = force || autoforce(ci), samevote = false;
        if(!hasveto)
        {
            if(ci->lastvote && totalmillis-ci->lastvote <= G(votewait)) return;
            samevote = ci->modevote == reqmode && ci->mutsvote == reqmuts && ci->variantvote == variant && !strcmp(ci->mapvote, reqmap);
        }
        int mset[MSET_MAX];
        mset[MSET_SKILL] = skill;
        mset[MSET_BOTS] = bots;
        mset[MSET_TIME] = m_play(reqmode) ? minutes : -1;
        loopi(MSET_MAX) if(!msetvalid(i, mset[i])) mset[i] = -1;
        if(!force) loopv(clients)
        {
            clientinfo *oi = clients[i];
            if(oi->actortype > A_PLAYER || !*oi->mapvote || ci == oi) continue;
            if(!strcmp(oi->mapvote, reqmap) && oi->modevote == reqmode && oi->mutsvote == reqmuts)
            {
                hasvote = true;
                break;
            }
        }
        if(!hasvote)
        {
            int lock = votelocked(reqmap, reqmode, israndom);
            if(lock && !haspriv(ci, lock, G(votelocktype) == 2 ? "vote for a recently played map" : "vote for a new game")) return;
            lock = modelocked(reqmode, reqmuts);
            if(lock && !haspriv(ci, lock, G(modelocktype) == 2 ? "change to a locked game mode" : "change game modes")) return;
            lock = mapslocked(reqmap, reqmode, reqmuts, israndom);
            if(lock && !haspriv(ci, lock, "select maps not in the rotation")) return;
        }
        loopi(MSET_MAX) if(mset[i] >= 0)
        {
            bool coop = aicooplocked(i, mset[i], reqmode, reqmuts);
            if(coop) srvmsgf(ci->clientnum, colourred, "Bots can't be turned off in a co-op match");
            if(!coop && !setvotedenied(ci, i, mset[i], force) && (hasveto || !msetsettled(ci, i))) continue;
            if(hasveto) return; // all of it or none
            mset[i] = -1;
        }
        copystring(ci->mapvote, reqmap);
        ci->modevote = reqmode;
        ci->mutsvote = reqmuts;
        ci->variantvote = variant;
        ci->lastvote = totalmillis ? totalmillis : 1;
        if(hasveto)
        {
            sendpackets(true);
            endmatch();
            loopi(MSET_MAX) if(i != MSET_TIME && mset[i] >= 0) forcemset(i, mset[i], colourname(ci));
            if(mset[MSET_TIME] >= 0) srvoutf(3, colouryellow, "%s forced %s \fs\fy%s\fS", colourname(ci), msetname(MSET_TIME), msetvalue(MSET_TIME, mset[MSET_TIME]));
            relayf(3, colouryellow, "%s forced: \fs\fy%s\fS on \fs\fo%s\fS%s", colourname(ci), gamename(ci->modevote, ci->mutsvote), ci->mapvote, votevariantname(ci->variantvote));
            changemap(ci->mapvote, ci->modevote, ci->mutsvote, ci->clientnum, ci->clientnum, ci->variantvote, mset[MSET_TIME]);
            return;
        }
        if(!samevote)
        {
            sendf(-1, 1, "ri2si3", N_MAPVOTE, ci->clientnum, ci->mapvote, ci->modevote, ci->mutsvote, ci->variantvote);
            relayf(3, colouryellow, "%s suggests: \fs\fy%s\fS on \fs\fo%s\fS%s", colourname(ci), gamename(ci->modevote, ci->mutsvote), ci->mapvote, votevariantname(ci->variantvote));
        }
        if(mset[MSET_TIME] >= 0) ci->timenext = true;
        loopi(MSET_MAX) if(mset[i] >= 0 && ci->setvote[i] != mset[i]) castsetvote(ci, i, mset[i]);
        checkvotes();
    }

    bool scorecmp(clientinfo *ci, uint ip, const char *name, const char *handle, const char *steamid, uint clientip)
    {
        if(ci->handle[0] && !strcmp(handle, ci->handle)) return true;
        if(ci->steamid[0] && !strcmp(steamid, ci->steamid)) return true;
        if(!ci->handle[0] && ip && clientip == ip && !strcmp(name, ci->name)) return true;
        return false;
    }

    savedscore *findscore(vector<savedscore> &scores, clientinfo *ci, bool insert)
    {
        uint ip = getclientip(ci->clientnum);
        if(!insert) loopv(clients)
        {
            clientinfo *oi = clients[i];
            if(oi->clientnum != ci->clientnum && scorecmp(ci, ip, oi->name, oi->handle, oi->steamid, getclientip(oi->clientnum)))
            {
                oi->updatetimeplayed();
                static savedscore curscore;
                curscore.save(oi);
                return &curscore;
            }
        }
        loopv(scores)
        {
            savedscore &sc = scores[i];
            if(scorecmp(ci, ip, sc.name, sc.handle, sc.steamid, sc.ip)) return &sc;
        }
        if(!insert) return NULL;
        savedscore &sc = scores.add();
        copystring(sc.name, ci->name);
        copystring(sc.handle, ci->handle);
        copystring(sc.steamid, ci->steamid);
        sc.ip = ip;
        return &sc;
    }

    void givepoints(clientinfo *ci, int points, bool give, bool team = true)
    {
        if(!ci) return;

        ci->totalpoints += points;

        if(give)
        {
            ci->points += points;
            sendf(-1, 1, "ri5", N_POINTS, ci->clientnum, points, ci->points, ci->totalpoints);

            if(team && m_team(gamemode, mutators) && m_dm(gamemode))
            {
                score &ts = teamscore(ci->team);
                ts.total += points;
                sendf(-1, 1, "ri3", N_SCORE, ts.team, ts.total);
            }
        }
        else if(points) sendf(-1, 1, "ri5", N_POINTS, ci->clientnum, points, ci->points, ci->totalpoints);
    }

    void savescore(clientinfo *ci)
    {
        if(!ci) return;

        ci->updatetimeplayed();

        savedscore *sc = findscore(savedscores, ci, true);
        if(sc)
        {
            if(ci->actortype == A_PLAYER && m_dm(gamemode) && m_team(gamemode, mutators) && !m_nopoints(gamemode, mutators) && G(teamkillrestore) && canplay())
            {
                int restorepoints[T_MAX] = {0};
                loopv(ci->teamkills) restorepoints[ci->teamkills[i].team] += ci->teamkills[i].points;
                loopi(T_MAX) if(restorepoints[i] >= G(teamkillrestore))
                {
                    score &ts = teamscore(i);
                    ts.total += restorepoints[i];
                    sendf(-1, 1, "ri3", N_SCORE, ts.team, ts.total);
                }
            }

            sc->save(ci);
        }
    }

    void swapteam(clientinfo *ci, int oldteam, int newteam = T_NEUTRAL, bool swaps = true)
    {
        if(ci->swapteam && (!newteam || ci->swapteam == newteam)) ci->swapteam = T_NEUTRAL;
        if(!swaps || ci->actortype != A_PLAYER || !oldteam || oldteam == newteam || !m_swapteam(gamemode, mutators)) return;
        loopv(clients) if(clients[i] && clients[i] != ci)
        {
            clientinfo *cp = clients[i];
            if(cp->actortype != A_PLAYER || (newteam && cp->team != newteam) || !cp->swapteam || cp->swapteam != oldteam) continue;
            int prevteam = cp->team;
            setteam(cp, oldteam, TT_RESET|TT_INFOSM, false);
            cp->lastdeath = 0;

            if(allowbroadcast(cp->clientnum))
            {
                gamelog log(GAMELOG_EVENT);
                log.addlist("args", "target", cp->clientnum);
                log.addlist("args", "type", "team");
                log.addlist("args", "action", "request");
                log.addlist("args", "flags", GAMELOG_F_BROADCAST);
                log.addlist("args", "team", cp->team);
                log.addlist("args", "prev", prevteam);
                log.addlist("args", "colour", colouryellow);
                log.addlistf("args", "console", "You have been moved to %s as previously requested", colourteam(cp->team));
                log.addclient("client", cp);
                log.push();
            }

            return;
        }
        if(haspriv(ci, G(teambalancelock)))
        {
            int worst = -1;
            float csk = 0, wsk = 0;
            csk = ci->balancescore();
            loopv(clients) if(clients[i] && clients[i] != ci)
            {
                clientinfo *cp = clients[i];
                if(cp->actortype != A_PLAYER || (newteam && cp->team != newteam)) continue;
                float psk = 0;
                psk = cp->balancescore();
                if(psk > csk || psk > wsk) continue;
                worst = i;
                wsk = psk;
            }
            if(worst >= 0)
            {
                clientinfo *cp = clients[worst];
                int prevteam = cp->team;
                setteam(cp, oldteam, TT_RESET|TT_INFOSM, false);
                cp->lastdeath = 0;

                if(allowbroadcast(cp->clientnum))
                {
                    gamelog log(GAMELOG_EVENT);
                    log.addlist("args", "target", cp->clientnum);
                    log.addlist("args", "type", "team");
                    log.addlist("args", "action", "moved");
                    log.addlist("args", "flags", GAMELOG_F_BROADCAST);
                    log.addlist("args", "team", cp->team);
                    log.addlist("args", "prev", prevteam);
                    log.addlist("args", "colour", colouryellow);
                    log.addlistf("args", "console", "Moved to %s by %s %s", colourteam(oldteam), privname(ci->privilege), colourname(ci));
                    log.addclient("client", cp);
                    log.addclient("client", ci);
                    log.push();
                }
                return;
            }
        }
    }

    void setteam(clientinfo *ci, int team, int flags, bool swaps)
    {
        swapteam(ci, ci->team, team, swaps);
        if(ci->team != team)
        {
            bool reenter = false;
            if(flags&TT_RESET) waiting(ci, DROP_WEAPONS, false);
            else if(flags&TT_SMODE && ci->state == CS_ALIVE)
            {
                if(smode) smode->leavegame(ci);
                mutate(smuts, mut->leavegame(ci));
                reenter = true;
            }
            if(m_speedrun(gamemode))
            {
                ci->resetcheckpoint();
                sendf(-1, 1, "ri3", N_CHECKPOINT, ci->clientnum, -1);
            }
            ci->lastteam = ci->team;
            ci->team = team;
            if(reenter)
            {
                if(smode) smode->entergame(ci);
                mutate(smuts, mut->entergame(ci));
            }
        }
        if(flags&TT_INFO) sendf(-1, 1, "ri3", N_SETTEAM, ci->clientnum, ci->team);
        if(flags&TT_INFO) webapi::team(ci);
    }

    struct teamcheck
    {
        int team;
        float score;
        int clients;

        teamcheck() : team(T_NEUTRAL), score(0.f), clients(0) {}
        teamcheck(int n) : team(n), score(0.f), clients(0) {}
        teamcheck(int n, float r) : team(n), score(r), clients(0) {}
        teamcheck(int n, int s) : team(n), score(s), clients(0) {}

        ~teamcheck() {}
    };

    bool allowteam(clientinfo *ci, int team, int first = T_FIRST, bool check = true)
    {
        if(isteam(gamemode, mutators, team, first))
        {
            if(!m_coop(gamemode, mutators))
            {
                if(check && m_balteam(gamemode, mutators, 3) && team != chooseteam(ci, team)) return false;
                return true;
            }
            else if(ci->actortype >= A_BOT) return team != mapbals[curbalance][0];
            else return team == mapbals[curbalance][0];
        }
        return false;
    }

    int chooseteam(clientinfo *ci, int suggest, bool wantbal)
    {
        if(ci->actortype >= A_ENEMY) return ci->actortype >= A_ENVIRONMENT ? T_ENVIRONMENT : T_ENEMY;
        else if(m_team(gamemode, mutators) && ci->state != CS_SPECTATOR && ci->state != CS_EDITING)
        {
            bool human = ci->actortype == A_PLAYER;
            int team = -1, bal = human && !wantbal && (G(teambalance) != 6 || !gs_playing(gamestate)) ? G(teambalance) : 1;
            if(human)
            {
                if(m_coop(gamemode, mutators)) return mapbals[curbalance][0];
                int teams[3][3] = {
                    { suggest, ci->team, -1 },
                    { suggest, ci->team, ci->lastteam },
                    { suggest, ci->lastteam, ci->team }
                };
                loopi(3) if(allowteam(ci, teams[G(teampersist)][i], T_FIRST, false))
                {
                    team = teams[G(teampersist)][i];
                    if(bal <= 2 && G(teampersist) == 2) return team;
                    break;
                }
            }

            teamcheck teamchecks[T_NUM];
            loopk(T_NUM) teamchecks[k].team = T_FIRST + k;
            loopv(clients) if(clients[i] != ci)
            {
                clientinfo *cp = clients[i];
                if(!isteam(gamemode, mutators, cp->team, T_FIRST) || cp->state == CS_SPECTATOR) continue;
                if((cp->actortype > A_PLAYER && cp->ownernum < 0) || cp->actortype >= A_ENEMY) continue;

                teamcheck &ts = teamchecks[cp->team - T_FIRST];
                if(team > 0 && m_swapteam(gamemode, mutators) && ci->actortype == A_PLAYER && cp->actortype == A_PLAYER && cp->swapteam && ci->team == cp->swapteam && cp->team == team)
                    return team; // swapteam

                if(ci->actortype > A_PLAYER || (ci->actortype == A_PLAYER && cp->actortype == A_PLAYER))
                {   // remember: ai just balance teams
                    ts.score += cp->balancescore(1);
                    ts.clients++;
                }
            }

            if(bal || team <= 0) loopj(team > 0 ? 2 : 1)
            {
                teamcheck *worst = NULL;
                loopi(numteams(gamemode, mutators)) if(allowteam(ci, teamchecks[i].team, T_FIRST, false))
                {
                    teamcheck &ts = teamchecks[i];
                    switch(bal)
                    {
                        case 2: case 5: case 6:
                        {
                            if(!worst || (team > 0 && ts.team == team && ts.score <= worst->score) || ts.score < worst->score || ((team <= 0 || worst->team != team) && ts.score == worst->score && ts.clients < worst->clients))
                                worst = &ts;
                            break;
                        }
                        case 1: case 3: case 4: default:
                        {
                            if(!worst || (team > 0 && ts.team == team && ts.clients <= worst->clients) || ts.clients < worst->clients || ((team <= 0 || worst->team != team) && ts.clients == worst->clients && ts.score < worst->score))
                                worst = &ts;
                            break;
                        }
                    }
                }

                if(worst)
                {
                    vector <int> possibleteams;
                    loopi(numteams(gamemode, mutators)) if(allowteam(ci, teamchecks[i].team, T_FIRST, false))
                    {
                        teamcheck &ts = teamchecks[i];
                        if(ts.score == worst->score && ts.clients == worst->clients)
                        {
                            possibleteams.add(ts.team);
                        }
                    }

                    team = possibleteams[rnd(possibleteams.length())];
                    break;
                }

                team = -1;
            }

            return allowteam(ci, team, T_FIRST, false) ? team : T_ALPHA;
        }
        return T_NEUTRAL;
    }

    void stopdemo()
    {
        if(m_demo(gamemode)) enddemoplayback();
        else checkdemorecord(!gs_playing(gamestate));
    }

    void connected(clientinfo *ci);
    void welcomeinitclient(clientinfo *ci, packetbuf &p, int exclude = -1, bool nobots = false);

    #include "auth.h"
    #include "webapi.h"

    // every player slot is taken, counting those kept for others the Matchmaking queue sent here
    bool slotsfull(clientinfo *ci) { return numclients(ci->clientnum, true) + webapi::reserved(ci) >= G(serverclients); }

    enum { ALST_TRY = 0, ALST_SPAWN, ALST_SPEC, ALST_EDIT, ALST_WALK, ALST_MAX };

    bool getmap(clientinfo *ci = NULL, bool force = false);

    bool crclocked(clientinfo *ci, bool msg = false)
    {
        if(m_play(gamemode) && G(crclock) && ci->actortype == A_PLAYER && (smapcrc ? ci->clientcrc != smapcrc : !ci->clientcrc) && !haspriv(ci, G(crclock)))
        {
            if(msg) srvmsggamelogf(ci->clientnum, colouryellow, "You are \fs\fccrc locked\fS, please wait for the correct map version..");
            return true;
        }
        return false;
    }

    void spectator(clientinfo *ci, bool quarantine = false, int sender = -1)
    {
        if(!ci || ci->actortype >= A_ENEMY) return;
        ci->state = CS_SPECTATOR;
        ci->quarantine = quarantine;
        sendf(sender, 1, "ri3", N_SPECTATOR, ci->clientnum, quarantine ? 2 : 1);
        setteam(ci, T_NEUTRAL, TT_INFOSM);
    }

    bool spectate(clientinfo *ci, bool val, bool quarantine = false)
    {
        if(ci->state != CS_SPECTATOR && val)
        {
            if(ci->state == CS_ALIVE)
            {
                suicideevent ev;
                ev.flags = HIT_SPEC;
                ev.process(ci); // process death immediately
            }
            if(smode) smode->leavegame(ci);
            mutate(smuts, mut->leavegame(ci));
            sendf(-1, 1, "ri3", N_SPECTATOR, ci->clientnum, quarantine ? 2 : 1);
            ci->state = CS_SPECTATOR;
            ci->quarantine = quarantine;
            ci->updatetimeplayed();
            setteam(ci, T_NEUTRAL, TT_INFO);
        }
        else if(ci->state == CS_SPECTATOR && !val)
        {
            if(crclocked(ci, true))
            {
                getmap(ci);
                return false;
            }
            int nospawn = 0;
            if(slotsfull(ci)) nospawn++;
            if(smode && !smode->canspawn(ci, true)) { nospawn++; }
            mutate(smuts, if(!mut->canspawn(ci, true)) { nospawn++; });
            ci->state = CS_DEAD;
            if(nospawn)
            {
                spectate(ci, true);
                return false;
            }
            ci->lasttimeplayed = totalmillis ? totalmillis : 1;
            ci->quarantine = false;
            waiting(ci, DROP_RESET);
            if(smode) smode->entergame(ci);
            mutate(smuts, mut->entergame(ci));
        }
        return true;
    }

    struct clientcrcs
    {
        int id;
        vector<clientinfo *> clients;
        clientcrcs() {}
        clientcrcs(int n, clientinfo *m) { id = n; clients.add(m); }
        ~clientcrcs() { clients.setsize(0); }
    };

    // Sends a player what was kept for them while they waited on a snapshot, and stops waiting. Given up on, the edits in
    // it go to a map the next snapshot or their own copy replaces, but the rest (who left, joined or renamed) is needed.
    void sendreplay(clientinfo *ci)
    {
        int len = ci->mapreplay.length();
        uchar *data = ci->mapreplay.disown();
        ci->clearsnapshot();
        if(len > 0)
        {
            packetbuf p(len, ENET_PACKET_FLAG_RELIABLE);
            p.put(data, len);
            sendpacket(ci->clientnum, 1, p.finalize());
        }
        delete[] data;
    }

    void resetmapdata(bool get = false)
    {
        smapcrc = 0;
        mapsending = -1;
        loopi(SENDMAP_MAX) if(mapdata[i]) DELETEP(mapdata[i]);
        loopv(clients)
        {
            sendreplay(clients[i]);
            clients[i]->mapstalls = 0;
        }
        mapwaitload = 0;
        if(get) getmap();
    }

    bool hasmapdata()
    {
        if(!smapcrc) return false;
        loopi(m_edit(gamemode) ? SENDMAP_EDIT : SENDMAP_HAS) if(!mapdata[i]) return false;
        return true;
    }

    // in edit mode the map is streamed as a snapshot from another player; what would go to the joiner after the sender's marker,
    // edits included, is held until the snapshot has loaded, so each edit arrives exactly once
    VAR(0, snapshotstalls, 1, 2, 100); // times a player may stop sending the map before they're no longer asked to, when others join an edited map

    void abortsnapshot(clientinfo *ci, bool retry)
    {
        sendf(ci->clientnum, 2, "ri4", N_SNAPSHOTDATA, ci->mapsnap, 0, SNAPSHOT_ABORT);
        sendreplay(ci);
        ci->wantsmap = retry;
        ci->gettingmap = false;
    }

    void finishsnapshot(clientinfo *ci)
    {
        if(!ci->mapsnap || !ci->mapmarked || !ci->mapready) return;
        sendreplay(ci);
    }

    void addreplay(clientinfo *ci, const uchar *data, int len)
    {
        ci->mapreplay.put(data, len);
    }

    // checked once all of a packet is kept, so going over sends the whole of it
    void checkreplay(clientinfo *ci)
    {
        if(!ci->mapsnap || ci->mapreplay.length() <= G(mapreplaylimit)<<10) return;
        abortsnapshot(ci, true);
        srvmsggamelogf(ci->clientnum, colourred, "Too much happened while the map was being sent, trying again..");
    }

    // Edits only go out queued with their sender's messages, so a packet sent straight to a player waiting on a snapshot
    // holds no edit and none of it is in the snapshot; it's all kept, the clipboards a later paste needs included.
    bool holdpacket(int n, ENetPacket *packet)
    {
        clientinfo *ci = (clientinfo *)getinfo(n);
        if(!ci || !ci->mapsnap || !ci->online) return false;
        addreplay(ci, packet->data, packet->dataLength);
        checkreplay(ci);
        return true;
    }

    // the messages that change the map, which a snapshot holds once they've been made
    static inline bool ismapedit(int type) { return type >= N_EDITENT && type <= N_PRUNEBLENDMAP; }

    // whether a player waits on a snapshot from this one that hasn't been marked yet, so its messages are told apart
    static bool keepsmessages(clientinfo *ci)
    {
        loopv(clients) if(clients[i]->mapsnap && !clients[i]->mapmarked && clients[i]->mapsource == ci->clientnum) return true;
        return false;
    }

    // copies what the last message queued, unless it changed the map, so players waiting on this one's snapshot get it
    static int keepmessage(clientinfo *ci, int type, int from)
    {
        int len = ci->messages.length();
        if(len > from && !ismapedit(type)) ci->keptmessages.put(&ci->messages[from], len - from);
        return len;
    }

    bool snapshotsource(clientinfo *cs)
    {
        return cs && cs->actortype == A_PLAYER && cs->name[0] && cs->online && cs->ready && !cs->wantsmap && !cs->mapsnap && cs->mapstalls < snapshotstalls;
    }

    bool snapshotwaiting(clientinfo *cs)
    {
        return cs->actortype == A_PLAYER && cs->online && cs->wantsmap && !cs->mapsnap;
    }

    void checksnapshots()
    {
        if(mapsending >= 0)
        {
            if(!G(waitforplayermaps) || totalmillis-mapsendtime < G(waitforplayermaps)) return;
            // the map source stopped sending, so ask someone else
            clientinfo *cs = (clientinfo *)getinfo(mapsending);
            if(cs)
            {
                srvoutf(4, colourred, "%s stopped sending the map, asking someone else..", colourname(cs));
                cs->mapstalls++;
            }
            loopv(clients) if(clients[i]->mapsnap == mapsnapid) abortsnapshot(clients[i], true);
            mapsending = -1;
        }
        if(gs_intermission(gamestate)) return;
        bool waiting = false;
        loopv(clients) if(snapshotwaiting(clients[i])) { waiting = true; break; }
        if(!waiting)
        {
            mapwaitload = 0;
            return;
        }

        clientinfo *best = (clientinfo *)getinfo(mapvoter);
        if(!snapshotsource(best) || best->mapstalls) best = NULL;
        // whoever stopped sending it before is only asked again when nobody else can
        if(!best) loopv(clients)
        {
            clientinfo *cs = clients[i];
            if(!snapshotsource(cs)) continue;
            cs->updatetimeplayed();
            if(!best || cs->mapstalls < best->mapstalls || (cs->mapstalls == best->mapstalls && cs->timeplayed > best->timeplayed)) best = cs;
        }
        if(!best)
        {
            // wait a while for anyone still loading the map, as they can send it once they have
            loopv(clients)
            {
                clientinfo *cs = clients[i];
                if(cs->actortype != A_PLAYER || !cs->online || cs->ready || cs->wantsmap || cs->mapsnap) continue;
                if(!mapwaitload) mapwaitload = totalmillis ? totalmillis : 1;
                if(totalmillis-mapwaitload < G(waitforplayerload)) return;
                break;
            }
            mapwaitload = 0;
            loopv(clients) if(snapshotwaiting(clients[i]))
            {
                clients[i]->wantsmap = false;
                sendf(clients[i]->clientnum, 1, "ri", N_FAILMAP);
            }
            return;
        }

        mapwaitload = 0;
        loopv(clients) if(snapshotwaiting(clients[i]) && clients[i]->state != CS_SPECTATOR) spectate(clients[i], true);
        // everything already accepted reaches the map source before its request, so it's in the snapshot
        flushserver(true);
        mapsending = best->clientnum;
        mapsendtime = totalmillis;
        if(++mapsnapid <= 0) mapsnapid = 1;
        loopv(clients)
        {
            clientinfo *cs = clients[i];
            if(!snapshotwaiting(cs)) continue;
            cs->clearsnapshot();
            cs->mapsnap = mapsnapid;
            cs->mapsource = best->clientnum;
            cs->gettingmap = true;
            cs->needclipboard = 0;
        }
        srvoutf(4, colouryellow, "The map is being sent by %s..", colourname(best));
        sendf(best->clientnum, 1, "ri2", N_SNAPSHOT, mapsnapid);
    }

    void snapshotmarked(clientinfo *ci, int id, int size)
    {
        if(size < 0)
        { // the map source has no map to send yet, so it is waiting for one too; try someone else
            if(ci->clientnum != mapsending || id != mapsnapid) return;
            loopv(clients) if(clients[i]->mapsnap == id) abortsnapshot(clients[i], true);
            mapsending = -1;
            ci->wantsmap = true;
            return;
        }
        if(ci->clientnum == mapsending && id == mapsnapid) mapsendtime = totalmillis;
        bool flushed = false;
        loopv(clients)
        {
            clientinfo *cs = clients[i];
            if(cs->mapsnap != id || cs->mapsource != ci->clientnum || cs->mapmarked) continue;
            // send what came before the marker while it's still left out
            if(!flushed) { flushserver(true); flushed = true; }
            cs->mapmarked = true;
            finishsnapshot(cs);
        }
    }

    bool receivesnapshot(clientinfo *ci, packetbuf &p)
    {
        ucharbuf q(p.buf, p.maxlen);
        if(getint(q) != N_SNAPSHOTDATA) return false;
        int id = getint(q), size = getint(q), flags = getint(q);
        if(!ci || ci->clientnum != mapsending || id != mapsnapid) return true;
        if(size > G(mapsnapshotlimit)<<20)
        {
            srvoutf(4, colourred, "The map from %s is too large to send (\fs\fc%d\fS MB, the limit is \fs\fc%d\fS MB)", colourname(ci), size>>20, G(mapsnapshotlimit));
            // anyone else would send much the same map, so those waiting use their own
            loopv(clients) if(clients[i]->mapsnap == id)
            {
                abortsnapshot(clients[i], false);
                sendf(clients[i]->clientnum, 1, "ri", N_FAILMAP);
            }
            mapsending = -1;
            return true;
        }
        loopv(clients) if(clients[i]->mapsnap == id) sendpacket(clients[i]->clientnum, 2, p.packet);
        mapsendtime = totalmillis;
        if(flags&SNAPSHOT_LAST)
        {
            mapsending = -1; // they stay held until they've loaded it
            ci->mapstalls = 0;
        }
        return true;
    }

    void snapshotleft(int n)
    {
        loopv(clients)
        {
            clientinfo *cs = clients[i];
            if(!cs->mapsnap || cs->mapsource != n) continue;
            if(n == mapsending && cs->mapsnap == mapsnapid) abortsnapshot(cs, true);
            else
            { // the snapshot arrived, anything else it sent has too
                cs->mapmarked = true;
                finishsnapshot(cs);
            }
        }
        if(n == mapsending) mapsending = -1;
    }

    bool getmap(clientinfo *ci, bool force)
    {
        if(m_edit(gamemode))
        {
            if(ci)
            { // asking again gives up on a snapshot it couldn't use
                sendreplay(ci);
                ci->clientcrc = 0;
                ci->wantsmap = true;
            }
            return ci != NULL;
        }

        if(gs_intermission(gamestate)) return false; // pointless

        if(ci && !numclients(ci->clientnum) && !hasmapdata())
        {
            ci->wantsmap = false;
            mapsending = ci->clientnum;
            sendf(ci->clientnum, 1, "ri", N_FAILMAP);
            return false;
        }

        if(ci)
        {
            ci->clientcrc = 0;
            ci->wantsmap = true;
            if(mapsending == ci->clientnum)
            {
                resetmapdata();
                return false;
            }
            if(mapsending >= 0)
            {
                srvmsggamelogf(ci->clientnum, colouryellow, "The map is being uploaded, please wait..");
                return true;
            }
            if(hasmapdata())
            {
                if(ci->gettingmap) return true;
                if(transferbusy(ci, TRANSFER_MAP))
                { // sent once the last copy is taken, rather than on the player's next request
                    ci->mapheld = true;
                    return true;
                }
                ci->gettingmap = true;
                srvmsggamelogf(ci->clientnum, colouryellow, "Sending you the map, please wait..");
                loopi(SENDMAP_MAX) if(mapdata[i]) sendfile(ci->clientnum, 2, mapdata[i], "ri3s", N_SENDMAPFILE, i, smapcrc, smapname);
                sendwelcome(ci);
                ci->needclipboard = 0;
                return true;
            }
            else srvmsggamelogf(ci->clientnum, colouryellow, "Attempting to download the map, please wait..");
        }

        if((!force && gs_waiting(gamestate)) || mapsending >= 0 || hasmapdata()) return false;

        clientinfo *best = NULL;
        if(mapvoter >= 0)
        {
            clientinfo *cs = (clientinfo *)getinfo(mapvoter);
            if(cs->actortype == A_PLAYER && cs->name[0] && cs->online && !cs->wantsmap && cs->ready)
                best = cs;
        }

        if(!best && (!m_edit(gamemode) || force))
        {
            vector<clientcrcs> crcs;
            loopv(clients)
            {
                clientinfo *cs = clients[i];
                if(cs->actortype > A_PLAYER || !cs->name[0] || !cs->online || cs->wantsmap || !cs->clientcrc || !cs->ready) continue;

                bool found = false;
                loopvj(crcs) if(crcs[j].id == cs->clientcrc)
                {
                    crcs[j].clients.add(cs);
                    found = true;
                    break;
                }

                if(!found) crcs.add(clientcrcs(cs->clientcrc, cs));
            }

            int n = -1;
            loopv(crcs) if(n < 0 || crcs[n].clients.length() < crcs[i].clients.length()) n = i;

            if(n > 0) loopv(crcs[n].clients)
            {
                clientinfo *cs = crcs[n].clients[i];
                cs->updatetimeplayed();
                if(!best || cs->timeplayed > best->timeplayed) best = cs;
            }
        }

        if(!best) loopv(clients)
        {
            clientinfo *cs = clients[i];
            if(cs->actortype > A_PLAYER || !cs->name[0] || !cs->online || cs->wantsmap || !cs->ready) continue;
            cs->updatetimeplayed();
            if(!best || cs->timeplayed > best->timeplayed) best = cs;
        }

        if(best)
        {
            mapsending = best->clientnum;
            if(m_edit(gamemode))
            {
                smapcrc = 0;
                srvoutf(4, colouryellow, "The map is being requested from %s..", colourname(best));
            }
            else
            {
                smapcrc = best->clientcrc;
                srvoutf(4, colouryellow, "The map crc \fs\fc0x%.8x\fS is being requested from %s..", smapcrc, colourname(best));
            }
            sendf(best->clientnum, 1, "ri", N_GETMAP);
            loopv(clients)
            {
                clientinfo *cs = clients[i];
                if(cs->actortype > A_PLAYER || !cs->name[0] || !cs->online || !cs->ready) continue;
                if(cs->wantsmap || crclocked(cs, true))
                {
                    cs->clientcrc = 0;
                    cs->wantsmap = true;
                    spectate(cs, true);
                }
            }
            return true;
        }

        mapvoter = -1;
        mapsending = -2; // accept from anyone then
        sendf(-1, 1, "ri", N_FAILMAP);

        return false;
    }

    bool allowstate(clientinfo *ci, int n, int lock = -1)
    {
        if(!ci) return false;
        uint ip = getclientip(ci->clientnum);
        switch(n)
        {
            case ALST_TRY: // try spawn
            {
                if(ci->quarantine || (ci->state == CS_SPECTATOR && slotsfull(ci))) return false;
                if(ci->actortype == A_PLAYER)
                    if(mastermode >= MASTERMODE_LOCKED && ip && !checkipinfo(control, ipinfo::ALLOW, ip) && !haspriv(ci, lock, "spawn"))
                        return false;
                if(ci->state == CS_ALIVE || ci->state == CS_WAITING) return false;
                if(ci->lastdeath && gamemillis - ci->lastdeath <= DEATHMILLIS) return false;
                if(crclocked(ci, true))
                {
                    getmap(ci);
                    return false;
                }
                break;
            }
            case ALST_SPAWN: // spawn
            {
                if(ci->quarantine || (ci->state == CS_SPECTATOR && slotsfull(ci))) return false;
                if(ci->state != CS_DEAD && ci->state != CS_WAITING) return false;
                if(ci->lastdeath && gamemillis - ci->lastdeath <= DEATHMILLIS) return false;
                if(crclocked(ci, true))
                {
                    getmap(ci);
                    return false;
                }
                break;
            }
            case ALST_SPEC: return ci->actortype == A_PLAYER; // spec
            case ALST_WALK: if(ci->state != CS_EDITING) return false;
            case ALST_EDIT: // edit on/off
            {
                if(ci->quarantine || (ci->state == CS_SPECTATOR && slotsfull(ci)) || ci->actortype != A_PLAYER || !m_edit(gamemode)) return false;
                if(mastermode >= MASTERMODE_LOCKED && ip && !checkipinfo(control, ipinfo::ALLOW, ip) && !haspriv(ci, lock, "edit")) return false;
                break;
            }
            default: break;
        }
        return true;
    }

    #include "capturemode.h"
    #include "defendmode.h"
    #include "bombermode.h"
    #include "duelmut.h"
    #include "aiman.h"

    void changemap(const char *name, int mode, int muts, int clientnum, int voter, int variant, int minutes)
    {
        if(!msetvalid(MSET_TIME, minutes)) minutes = nextmset[MSET_TIME];
        loopi(MSET_MAX)
        { // the end of the match may have reset those already in effect
            if(i != MSET_TIME && nextmset[i] >= 0 && !aicooplocked(i, nextmset[i], mode, muts)) applymset(i, nextmset[i]);
            nextmset[i] = -1;
        }
        setmatchtimelimit(m_play(mode) ? minutes : -1); // one voted for lasts a match
        hasgameinfo = shouldcheckvotes = firstblood = false;
        mapgameinfo = mapvoter = voter;
        smapvariant = G(forcemapvariant) ? G(forcemapvariant) : votevariant(variant);
        if(!smapvariant) smapvariant = m_edit(mode) ? int(MPV_DEFAULT) : 1+rnd(MPV_MAX-1);
        stopdemo();
        resetmapdata();
        changemode(gamemode = mode, mutators = muts);
        curbalance = nextbalance = lastteambalance = nextteambalance = gamemillis = 0;
        setphase(G_S_WAITING, max(G(waitforplayerload), 500));
        bool hastime = m_play(gamemode) && m_timelimit(gamemode, mutators);
        oldtimelimit = hastime ? m_timelimit(gamemode, mutators) : -1;
        timeremaining = hastime ? m_timelimit(gamemode, mutators)*60*1000 : -1;
        gamelimit = hastime ? timeremaining : 0;
        loopv(savedscores) savedscores[i].mapchange();
        setuptriggers(false);
        setupspawns(false);
        if(smode) smode->reset();
        mutate(smuts, mut->reset());
        smode = NULL;
        smuts.shrink(0);
        sents.shrink(0);
        scores.shrink(0);
        aiman::clearai(numclients() && m_bots(gamemode) ? 2 : 0);
        const char *reqmap = name && *name && strcmp(name, "<random>") ? name : pickmap(NULL, gamemode, mutators);
        if(!m_edit(gamemode) && servercheck(reqmap && *reqmap))
        {
            loopi(SENDMAP_MAX)
            {
                defformatstring(reqfile, strstr(reqmap, "maps/") == reqmap || strstr(reqmap, "maps\\") == reqmap ? "%s.%s" : "maps/%s.%s", reqmap, sendmaptypes[i]);
                if(i == SENDMAP_MPZ) smapcrc = crcfile(reqfile);
                mapdata[i] = openfile(reqfile, "rb");
            }
            if(!hasmapdata()) resetmapdata();
        }
        copystring(smapname, reqmap);
        sendf(-1, 1, "risi5", N_MAPCHANGE, smapname, gamemode, mutators, hasmapdata() ? smapcrc : -1, smapvariant, clientnum);

        // server modes
        if(m_capture(gamemode)) smode = &capturemode;
        else if(m_defend(gamemode)) smode = &defendmode;
        else if(m_bomber(gamemode)) smode = &bombermode;
        if(m_duke(gamemode, mutators)) smuts.add(&duelmutator);
        smuts.add(&spawnmutator);
        if(smode) smode->reset();
        mutate(smuts, mut->reset());

        if(m_local(gamemode)) kicknonlocalclients(DISC_PRIVATE);

        loopv(clients)
        {
            clients[i]->mapchange(true);
            spectator(clients[i]);
        }

        if(!demoplayback && m_play(gamemode) && numclients())
        {
            vector<char> buf;
            buf.put(smapname, strlen(smapname));
            if(*sv_previousmaps && G(maphistory))
            {
                vector<char *> prev;
                explodelist(sv_previousmaps, prev);
                loopvrev(prev) if(!strcmp(prev[i], smapname))
                {
                    delete[] prev[i];
                    prev.remove(i);
                }
                while(prev.length() >= G(maphistory))
                {
                    int last = prev.length()-1;
                    delete[] prev[last];
                    prev.remove(last);
                }
                loopv(prev)
                {
                    buf.add(' ');
                    buf.put(prev[i], strlen(prev[i]));
                }
                prev.deletearrays();
            }
            buf.add(0);
            const char *str = buf.getbuf();
            if(*str) setmods(sv_previousmaps, str);
        }
        else setmods(sv_previousmaps, "");

        setupattrmap();
        if(numclients())
        {
            if(m_demo(gamemode)) setupdemoplayback();
            else if(demonextmatch) setupdemorecord();
        }
        webapi::mapchange();
    }

    void checkvar(ident *id, const char *arg)
    {
        if(id && id->flags&IDF_SERVER && id->flags&IDF_GAMEMOD) switch(id->type)
        {
            case ID_VAR:
            {
                int ret = parseint(arg);
                if(*id->storage.i == id->bin.i) { if(ret != id->bin.i) numgamemods++; }
                else if(ret == id->bin.i) numgamemods--;
                break;
            }
            case ID_FVAR:
            {
                int ret = parsefloat(arg);
                if(*id->storage.f == id->bin.f) { if(ret != id->bin.f) numgamemods++; }
                else if(ret == id->bin.f) numgamemods--;
                break;
            }
            case ID_SVAR:
            {
                if(!strcmp(*id->storage.s, id->bin.s)) { if(strcmp(arg, id->bin.s)) numgamemods++; }
                else if(!strcmp(arg, id->bin.s)) numgamemods--;
                break;
            }
            default: break;
        }
    }

    // runs a server command with what was sent as its arguments, taken as a list and never run as code itself
    static char *runservcmd(ident *id, int nargs, const char *arg)
    {
        tagval args[MAXARGS];
        int numargs = 0;
        if(arg && nargs > 1)
        {
            vector<char *> words;
            explodelist(arg, words, MAXARGS);
            loopv(words) args[numargs++].setstr(words[i]);
        }
        return executestr(id, args, numargs);
    }

    bool servcmd(int nargs, const char *cmd, const char *arg)
    { // incoming commands
#ifndef STANDALONE
        if(::connected(false, false)) return false;
#endif
        ident *id = idents.access(cmd);
        if(id && id->flags&IDF_SERVER)
        {
            const char *val = NULL;
            switch(id->type)
            {
                case ID_COMMAND:
                {
                    char *ret = NULL;
                    {
                        scriptscope scope(SCRIPT_REMOTE, id->name);
                        ret = runservcmd(id, nargs, arg);
                    }
                    conoutf(colouryellow, "\fs\fc%s\fS returned \fs\fc%s\fS", id->name, ret && *ret ? ret : "failed");
                    DELETEA(ret);
                    return true;
                }
                case ID_VAR:
                {
                    if(nargs <= 1 || !arg)
                    {
                        conoutf(colouryellow, id->flags&IDF_HEX && *id->storage.i >= 0 ? (id->maxval == 0xFFFFFF ? "%s = 0x%.6X" : (uint(id->maxval) == 0xFFFFFFFFU ? "%s = 0x%.8X" : "%s = 0x%X")) : "%s = %d", id->name, id->flags&IDF_HEX && uint(id->maxval) == 0xFFFFFFFFU ? uint(*id->storage.i) : *id->storage.i);
                        return true;
                    }
                    if(id->flags&IDF_READONLY)
                    {
                        conoutf(colourred, "Cannot override variable: %s", id->name);
                        return true;
                    }
                    int ret = parseint(arg);
                    if(id->flags&IDF_HEX && uint(id->maxval) == 0xFFFFFFFFU)
                    {
                        if(uint(ret) < uint(id->minval) || uint(ret) > uint(id->maxval))
                        {
                            conoutf(colourred, "Valid range for %s is 0x%X..0x%X", id->name, uint(id->minval), uint(id->maxval));
                            return true;
                        }
                    }
                    else if(ret < id->minval || ret > id->maxval)
                    {
                        conoutf(colourred,
                            id->flags&IDF_HEX ?
                                    (id->minval <= 255 ? "Valid range for %s is %d..0x%X" : "Valid range for %s is 0x%X..0x%X") :
                                    "Valid range for %s is %d..%d", id->name, id->minval, id->maxval);
                        return true;
                    }
                    if(versioning)
                    {
                        id->def.i = ret;
                        if(versioning == 2) id->bin.i = ret;
                    }
                    checkvar(id, arg);
                    *id->storage.i = ret;
                    id->changed();
#ifndef STANDALONE
                    if(versioning) setvar(&id->name[3], ret, true);
#endif
                    val = intstr(id);
                    break;
                }
                case ID_FVAR:
                {
                    if(nargs <= 1 || !arg)
                    {
                        conoutf(colouryellow, "%s = %s", id->name, floatstr(*id->storage.f));
                        return true;
                    }
                    if(id->maxvalf < id->minvalf || id->flags&IDF_READONLY)
                    {
                        conoutf(colourred, "Cannot override variable: %s", id->name);
                        return true;
                    }
                    float ret = parsefloat(arg);
                    if(ret < id->minvalf || ret > id->maxvalf)
                    {
                        conoutf(colourred, "Valid range for %s is %s..%s", id->name, floatstr(id->minvalf), floatstr(id->maxvalf));
                        return true;
                    }
                    if(versioning)
                    {
                        id->def.f = ret;
                        if(versioning == 2) id->bin.f = ret;
                    }
                    checkvar(id, arg);
                    *id->storage.f = ret;
                    id->changed();
#ifndef STANDALONE
                    if(versioning) setfvar(&id->name[3], ret, true);
#endif
                    val = floatstr(*id->storage.f);
                    break;
                }
                case ID_SVAR:
                {
                    if(nargs <= 1 || !arg)
                    {
                        conoutf(colouryellow, strchr(*id->storage.s, '"') ? "%s = [%s]" : "%s = \"%s\"", id->name, *id->storage.s);
                        return true;
                    }
                    if(id->flags&IDF_READONLY)
                    {
                        conoutf(colourred, "Cannot override variable: %s", id->name);
                        return true;
                    }
                    if(versioning)
                    {
                        delete[] id->def.s;
                        id->def.s = newstring(arg);
                        if(versioning == 2)
                        {
                            delete[] id->bin.s;
                            id->bin.s = newstring(arg);
                        }
                    }
                    checkvar(id, arg);
                    delete[] *id->storage.s;
                    *id->storage.s = newstring(arg);
                    id->changed();
#ifndef STANDALONE
                    if(versioning) setsvar(&id->name[3], arg, true);
#endif
                    val = *id->storage.s;
                    break;
                }
                default: return false;
            }
            if(val) sendf(-1, 1, "ri2sis", N_COMMAND, -1, &id->name[3], strlen(val), val);
            return true;
        }
        return false; // parse will spit out "unknown command" in this case
    }

    void parsecommand(clientinfo *ci, int nargs, const char *cmd, const char *arg)
    { // incoming commands from clients
        defformatstring(cmdname, "sv_%s", cmd);
        ident *id = idents.access(cmdname);
        if(id && id->flags&IDF_SERVER)
        {
            const char *name = &id->name[3], *val = NULL, *oldval = NULL;
            bool needfreeoldval = false;
            int locked = varlocklevel(id);
            if(id->type == ID_VAR)
            {
                int len = strlen(id->name);
                if(len > 4 && !strcmp(&id->name[len-4], "lock"))
                    locked = min(max(max(*id->storage.i, parseint(arg)), locked), int(PRIV_FOUNDER));
            }
#ifndef STANDALONE
            if(servertype < 3 && (!strcmp(id->name, "sv_gamespeed") || !strcmp(id->name, "sv_gamepaused"))) locked = PRIV_MAX;
#endif
            switch(id->type)
            {
                case ID_COMMAND:
                {
                    if(locked && !haspriv(ci, locked, "execute that command")) return;
                    char *ret = NULL;
                    {
                        scriptscope scope(SCRIPT_REMOTE, id->name, ci->name);
                        ret = runservcmd(id, nargs, arg);
                    }
                    srvoutf(3, colouryellow, "%s executed \fs\fc%s\fS (returned: \fs\fc%s\fS)", colourname(ci), name, ret && * ret ? ret : "failed");
                    DELETEA(ret);
                    return;
                }
                case ID_VAR:
                {
                    if(nargs <= 1 || !arg)
                    {
                        srvmsgf(ci->clientnum, colouryellow, id->flags&IDF_HEX && *id->storage.i >= 0 ? (id->maxval == 0xFFFFFF ? "%s = 0x%.6X" : (uint(id->maxval) == 0xFFFFFFFFU ? "%s = 0x%.8X" : "%s = 0x%X")) : "%s = %d", name, id->flags&IDF_HEX && uint(id->maxval) == 0xFFFFFFFFU ? uint(*id->storage.i) : *id->storage.i);
                        return;
                    }
                    else if(locked && !haspriv(ci, locked, "change that variable"))
                    {
                        val = intstr(id);
                        sendf(ci->clientnum, 1, "ri2sis", N_COMMAND, -1, name, strlen(val), val);
                        return;
                    }
                    if(id->flags&IDF_READONLY)
                    {
                        srvmsgf(ci->clientnum, colourred, "Cannot override variable: %s", name);
                        return;
                    }
                    int ret = parseint(arg);
                    if(id->flags&IDF_HEX && uint(id->maxval) == 0xFFFFFFFFU)
                    {
                        if(uint(ret) < uint(id->minval) || uint(ret) > uint(id->maxval))
                        {
                            srvmsgf(ci->clientnum, colourred, "Valid range for %s is 0x%X..0x%X", id->name, uint(id->minval), uint(id->maxval));
                            return;
                        }
                    }
                    else if(ret < id->minval || ret > id->maxval)
                    {
                        srvmsgf(ci->clientnum, colourred,
                            id->flags&IDF_HEX ?
                                (id->minval <= 255 ? "Valid range for %s is %d..0x%X" : "Valid range for %s is 0x%X..0x%X") :
                                "Valid range for %s is %d..%d", name, id->minval, id->maxval);
                        return;
                    }
                    checkvar(id, arg);
                    oldval = intstr(id);
                    *id->storage.i = ret;
                    id->changed();
                    val = intstr(id);
                    break;
                }
                case ID_FVAR:
                {
                    if(nargs <= 1 || !arg)
                    {
                        srvmsgf(ci->clientnum, colouryellow, "%s = %s", name, floatstr(*id->storage.f));
                        return;
                    }
                    else if(locked && !haspriv(ci, locked, "change that variable"))
                    {
                        val = floatstr(*id->storage.f);
                        sendf(ci->clientnum, 1, "ri2sis", N_COMMAND, -1, name, strlen(val), val);
                        return;
                    }
                    if(id->maxvalf < id->minvalf || id->flags&IDF_READONLY)
                    {
                        srvmsgf(ci->clientnum, colourred, "Cannot override variable: %s", name);
                        return;
                    }
                    float ret = parsefloat(arg);
                    if(ret < id->minvalf || ret > id->maxvalf)
                    {
                        srvmsgf(ci->clientnum, colourred, "Valid range for %s is %s..%s", name, floatstr(id->minvalf), floatstr(id->maxvalf));
                        return;
                    }
                    checkvar(id, arg);
                    oldval = floatstr(*id->storage.f);
                    *id->storage.f = ret;
                    id->changed();
                    val = floatstr(*id->storage.f);
                    break;
                }
                case ID_SVAR:
                {
                    if(nargs <= 1 || !arg)
                    {
                        srvmsgf(ci->clientnum, colouryellow, strchr(*id->storage.s, '"') ? "%s = [%s]" : "%s = \"%s\"", name, *id->storage.s);
                        return;
                    }
                    else if(locked && !haspriv(ci, locked, "change that variable"))
                    {
                        val = *id->storage.s;
                        sendf(ci->clientnum, 1, "ri2sis", N_COMMAND, -1, name, strlen(val), val);
                        return;
                    }
                    if(id->flags&IDF_READONLY)
                    {
                        srvmsgf(ci->clientnum, colourred, "Cannot override variable: %s", name);
                        return;
                    }
                    checkvar(id, arg);
                    oldval = newstring(*id->storage.s);
                    needfreeoldval = true;
                    delete[] *id->storage.s;
                    *id->storage.s = newstring(arg);
                    id->changed();
                    val = *id->storage.s;
                    break;
                }
                default: return;
            }
            if(val)
            {
                sendf(-1, 1, "ri2sis", N_COMMAND, ci->clientnum, name, strlen(val), val);
                if(oldval)
                {
                    relayf(3, colouryellow, "%s set %s to %s (was: %s)", colourname(ci), name, val, oldval);
                    if(needfreeoldval) delete[] oldval;
                }
                else relayf(3, colouryellow, "%s set %s to %s", colourname(ci), name, val);
            }
        }
        else srvmsgf(ci->clientnum, colourred, "Unknown command: %s", cmd);
    }

    bool rewritecommand(ident *id, tagval *args, int numargs)
    {
        if(!id) return false; // a name the client doesn't know, the server can't either
        bool found = false;
        const char *argstr = numargs > 2 ? conc(&args[1], numargs-1, true) : (numargs > 1 ? args[1].getstr() : "");
        if(id->flags&IDF_MAP && identflags&IDF_MAP) found = true;
        else if(id->flags&IDF_SERVER && id->type != ID_COMMAND) found = servcmd(numargs, args[0].getstr(), argstr);
#ifndef STANDALONE
        else if(id->flags&IDF_CLIENT) found = client::sendcmd(numargs, args[0].getstr(), argstr);
#endif
        if(numargs > 2) delete[] (char *)argstr;
        return found;
    }

    void sendservinit(clientinfo *ci)
    {
        int flags = 0;
        if(cdpi::steam::serverauthmode()) flags |= SS_F_STEAMAUTH;
        sendf(ci->clientnum, 1, "ri3si2", N_SERVERINIT, ci->clientnum, VERSION_GAME, gethostip(ci->clientnum), ci->sessionid, flags);
    }

    bool restorescore(clientinfo *ci)
    {
        savedscore *sc = findscore(savedscores, ci, false);
        if(sc)
        {
            sc->restore(ci);
            if(ci->actortype == A_PLAYER && m_dm(gamemode) && m_team(gamemode, mutators) && !m_nopoints(gamemode, mutators) && G(teamkillrestore) && canplay())
            {
                int restorepoints[T_MAX] = {0};
                loopv(ci->teamkills) restorepoints[ci->teamkills[i].team] += ci->teamkills[i].points;
                loopi(T_MAX) if(restorepoints[i] >= G(teamkillrestore))
                {
                    score &ts = teamscore(i);
                    ts.total -= restorepoints[i];
                    sendf(-1, 1, "ri3", N_SCORE, ts.team, ts.total);
                }
            }
            return true;
        }
        return false;
    }

    void sendresume(clientinfo *ci, int reset = 0)
    {
        int target = -1, state = ci->state;
        switch(reset)
        {
            case 2:
                if(ci->state != CS_ALIVE || ci->needsresume) return; // useless / waiting for ack
                target = ci->clientnum;
                ci->needsresume = true;
                // fall-through
            case 1:
                state = -1;
                ci->weapreset(false);
                break;
            default: break;
        }
        ci->updatetimeplayed();
        sendf(target, 1, "ri9i4vvi3", N_RESUME, ci->clientnum, state, ci->points, ci->frags, ci->deaths, ci->totalpoints, ci->totalfrags, ci->totaldeaths, ci->timeplayed, ci->health, ci->cptime, ci->weapselect, W_MAX*W_A_MAX, &ci->weapammo[0][0], W_MAX, &ci->weapent[0], ci->firelock, ci->lefthanded ? 1 : 0, -1);
    }

    void putinitclient(clientinfo *ci, packetbuf &p, bool allow)
    {
        if(ci->actortype > A_PLAYER)
        {
            if(ci->ownernum >= 0)
            {
                putint(p, N_INITAI);
                putint(p, ci->clientnum);
                putint(p, ci->ownernum);
                putint(p, ci->actortype);
                putint(p, ci->spawnpoint);
                putint(p, ci->skill);
                sendstring(ci->name, p);
                putint(p, ci->team);
                loopk(2) putint(p, ci->colours[k]);
                putint(p, ci->model);
                sendstring(ci->vanity, p);
                sendstring(ci->mixer, p);
                putint(p, ci->loadweap.length());
                loopv(ci->loadweap) putint(p, ci->loadweap[i]);
            }
        }
        else
        {
            putint(p, N_CLIENTINIT);
            putint(p, ci->clientnum);
            loopk(2) putint(p, ci->colours[k]);
            putint(p, ci->model);
            putint(p, ci->checkpointspawn);
            putint(p, ci->team);
            putint(p, ci->privilege);
            sendstring(ci->name, p);
            sendstring(ci->vanity, p);
            sendstring(ci->mixer, p);
            putint(p, ci->loadweap.length());
            loopv(ci->loadweap) putint(p, ci->loadweap[i]);
            putint(p, ci->randweap.length());
            loopv(ci->randweap) putint(p, ci->randweap[i]);
            sendstring(ci->handle, p);
            sendstring(ci->steamid, p);
            sendstring(allow ? gethostip(ci->clientnum) : "*", p);
            ci->version.put(p);
        }
    }

    void sendinitclient(clientinfo *ci)
    {
        packetbuf p(MAXTRANS, ENET_PACKET_FLAG_RELIABLE), q(MAXTRANS, ENET_PACKET_FLAG_RELIABLE);
        putinitclient(ci, p, true);
        p.finalize();
        putinitclient(ci, q, false);
        q.finalize();
        loopv(clients) if(clients[i] != ci && allowbroadcast(clients[i]->clientnum))
            sendpacket(clients[i]->clientnum, 1, haspriv(clients[i], G(iphostlock)) ? p.packet : q.packet);
        sendpacket(-1, -1, q.packet); // anonymous packet just for recording
    }

    void sendinitclientself(clientinfo *ci)
    {
        packetbuf p(MAXTRANS, ENET_PACKET_FLAG_RELIABLE);
        putinitclient(ci, p, true);
        sendpacket(ci->clientnum, 1, p.finalize());
    }

    void welcomeinitclient(clientinfo *ci, packetbuf &p, int exclude, bool nobots)
    {
        bool iph = ci ? haspriv(ci, G(iphostlock)) : false;
        loopv(clients)
        {
            clientinfo *cp = clients[i];
            if(!cp->connected || cp->clientnum == exclude || (nobots && cp->actortype != A_PLAYER)) continue;
            putinitclient(cp, p, iph);
        }
    }

    void sendwelcome(clientinfo *ci)
    {
        packetbuf p(MAXTRANS, ENET_PACKET_FLAG_RELIABLE);
        int chan = welcomepacket(p, ci);
        sendpacket(ci->clientnum, chan, p.finalize());

        if(ci && !ci->online && *G(servermotd))
            srvmsggamelogf(ci->clientnum, colourwhite, G(servermotd));

        if(ci) ci->online = true;
    }

    int welcomepacket(packetbuf &p, clientinfo *ci)
    {
        putint(p, N_WELCOME);
        putint(p, mastermode);
        putint(p, N_MAPCHANGE);
        sendstring(smapname, p);
        putint(p, gamemode);
        putint(p, mutators);

        if(ci && !ci->online && m_edit(gamemode))
        {
            if(numclients(ci->clientnum))
            {
                getmap(ci);
                putint(p, -2); // start with an empty map and wait for it
            }
            else putint(p, -1); // start with an empty map and use it
        }
        else putint(p, smapcrc);

        putint(p, smapvariant);
        putint(p, -3); // quiet

        enumerate(idents, ident, id,
        {
            if(id.flags&IDF_SERVER && !(id.flags&IDF_MAP)) // reset vars
            {
                const char *val = NULL;
                switch(id.type)
                {
                    case ID_VAR:
                    {
                        val = intstr(&id);
                        break;
                    }
                    case ID_FVAR:
                    {
                        val = floatstr(*id.storage.f);
                        break;
                    }
                    case ID_SVAR:
                    {
                        val = *id.storage.s;
                        break;
                    }
                    default: break;
                }
                if(val)
                {
                    putint(p, N_COMMAND);
                    putint(p, -1);
                    sendstring(&id.name[3], p);
                    putint(p, strlen(val));
                    sendstring(val, p);
                }
            }
        });

        if(!ci || numclients())
        {
            putint(p, N_TICK);
            putint(p, gamestate);
            putint(p, timeleft());
            putint(p, gamemillis);
            putint(p, timewaitdelay());
        }

        if(hasgameinfo)
        {
            putint(p, N_GAMEINFO);
            loopv(sents) if(!sents[i].isvirtual && enttype[sents[i].type].resyncs)
            {
                putint(p, i);
                if(enttype[sents[i].type].usetype == EU_ITEM) putint(p, finditem(i) ? 1 : 0);
                else putint(p, sents[i].spawned ? 1 : 0);
            }
            putint(p, -1);

            putint(p, N_GAMESERVINFO);
            putint(p, triggerid);
        }
        putint(p, N_ATTRMAP);
        loopi(W_MAX) putint(p, attrmap[i]);

        if(ci)
        {
            ci->state = CS_SPECTATOR;
            ci->team = T_NEUTRAL;
            putint(p, N_SPECTATOR);
            putint(p, ci->clientnum);
            putint(p, ci->quarantine ? 2 : 1);
            sendf(-1, 1, "ri3x", N_SPECTATOR, ci->clientnum, ci->quarantine ? 2 : 1, ci->clientnum);
            putint(p, N_SETTEAM);
            putint(p, ci->clientnum);
            putint(p, ci->team);
        }

        if(!ci || clients.length() > 1)
        {
            putint(p, N_RESUME);
            loopv(clients)
            {
                clientinfo *oi = clients[i];
                if(ci && oi->clientnum == ci->clientnum) continue;
                putint(p, oi->clientnum);
                sendstate(oi, p);
            }
            putint(p, -1);
            welcomeinitclient(ci, p, ci ? ci->clientnum : -1);
            
            loopv(clients)
            {
                clientinfo *oi = clients[i];
                
                if(oi->hasprize)
                {
                    putint(p, N_SPHY);
                    putint(p, oi->clientnum);
                    putint(p, SPHY_PRIZE);
                    putint(p, oi->hasprize);
                }

                if(oi->homepos.x >= 0)
                {
                    putint(p, N_SPHY);
                    putint(p, oi->clientnum);
                    putint(p, SPHY_HOME);
                    loopk(3) putint(p, int(oi->homepos[k]*DMF));
                }

                if(oi->isfull)
                {
                    putint(p, N_SPHY);
                    putint(p, oi->clientnum);
                    putint(p, SPHY_FULL);
                }
                
                if(oi->dropkick && oi->state == CS_ALIVE)
                {
                    putint(p, N_SPHY);
                    putint(p, oi->clientnum);
                    putint(p, SPHY_DROPKICK);
                    putint(p, oi->dropkick);
                }

                if(oi->lasthacker >= 0)
                {
                    putint(p, N_SPHY);
                    putint(p, oi->clientnum);
                    putint(p, SPHY_HACKED);
                    putint(p, oi->lasthacker);
                }
                
                if(oi->actortype > A_PLAYER || (ci && oi->clientnum == ci->clientnum)) continue;
                
                if(*oi->mapvote)
                {
                    putint(p, N_MAPVOTE);
                    putint(p, oi->clientnum);
                    sendstring(oi->mapvote, p);
                    putint(p, oi->modevote);
                    putint(p, oi->mutsvote);
                    putint(p, oi->variantvote);
                }
                loopj(MSET_MAX) if(oi->setvote[j] >= 0)
                {
                    putint(p, N_SETVOTE);
                    putint(p, oi->clientnum);
                    putint(p, j);
                    putint(p, oi->setvote[j]);
                }
            }
        }

        if(m_team(gamemode, mutators)) loopv(scores)
        {
            score &cs = scores[i];
            putint(p, N_SCORE);
            putint(p, cs.team);
            putint(p, cs.total);
        }

        if(smode) smode->initclient(ci, p, true);
        mutate(smuts, mut->initclient(ci, p, true));

        return 1;
    }

    // out of line so the virtual cost() isn't speculatively devirtualized at each parsepacket call site
    void clientinfo::addevent(timedevent *e)
    {
        if(state == CS_SPECTATOR && !e->keepable())
        {
            delete e;
            return;
        }
        bool future = G(eventfuture) && e->millis > gamemillis && e->millis-gamemillis > G(eventfuture);
        if(future || (G(eventlimit) && eventcost+e->cost() > G(eventlimit)))
        {
            if(!eventwarned && canplay() && !paused) // not while the match clock is stopped, as in intermission
            {
                conoutf(colourorange, "Dropping events from %s [%d]: %s", name, clientnum, future ? "scheduled too far ahead" : "too many queued");
                eventwarned = true;
            }
            delete e;
            return;
        }
        eventcost += e->cost();
        events.add(e);
    }

    void clearevent(clientinfo *ci) { ci->delevent(ci->events.remove(0)); }

    void addhistory(clientinfo *m, clientinfo *v, int millis)
    {
        if(m->actortype >= A_ENEMY || v->actortype >= A_ENEMY)
            return; // don't give extra for enemies

        bool found = false;
        loopv(m->damagelog) if (m->damagelog[i].clientnum == v->clientnum)
        {
            m->damagelog[i].millis = millis;
            found = true;
            break;
        }

        if(!found) m->damagelog.add(dmghist(v->clientnum, millis));
    }

    void gethistory(clientinfo *m, clientinfo *v, int millis, vector<int> &log, bool clear = false, int points = 0, int lastpoints = 0)
    {
        int last = -1;
        if(lastpoints)
        {
            loopv(m->damagelog) if(m->damagelog[i].clientnum != v->clientnum && millis-m->damagelog[i].millis <= G(lasthitdelay))
            {
                if(last < 0 || m->damagelog[i].millis > m->damagelog[last].millis) last = i;
            }
        }

        loopv(m->damagelog) if(m->damagelog[i].clientnum != v->clientnum)
        {
            clientinfo *assist = (clientinfo *)getinfo(m->damagelog[i].clientnum);
            if(assist)
            {
                if(millis-m->damagelog[i].millis <= G(assistkilldelay)) log.add(assist->clientnum);
                if(points)
                {
                    if(!lastpoints || i != last)
                    {
                        if(millis-m->damagelog[i].millis <= G(assistkilldelay)) givepoints(assist, points, m_points(gamemode, mutators), true);
                    }
                    else givepoints(assist, lastpoints, m_points(gamemode, mutators), true);
                }
            }
        }

       if(clear) m->damagelog.shrink(0);
    }

    bool isghost(clientinfo *d, clientinfo *e, bool team = true)
    { // d is target, e is from, as the clients judge a shot, with team leaving out the team rules
        if(!e) return false;
        if(!(A(d->actortype, abilities)&(1<<A_A_DAMAGE))) return true;
        if(d->actortype < A_ENEMY && e->actortype < A_ENEMY && m_ghost(gamemode, mutators)) return true;

        switch(d->actortype)
        {
            case A_JANITOR: if(G(janitorghost) && d->weapselect == W_MELEE) return true; break;
            case A_PLAYER: if(!(A(e->actortype, collide)&(1<<A_C_PLAYERS))) return true; break;
            case A_BOT: if(!(A(e->actortype, collide)&(1<<A_C_BOTS))) return true; break;
            default: if(!(A(e->actortype, collide)&(1<<A_C_ENEMIES))) return true; break;
        }

        if(team && m_team(gamemode, mutators) && d->team == e->team) switch(d->actortype)
        {
            case A_PLAYER: if(!(A(e->actortype, teamdamage)&(1<<A_T_PLAYERS))) return true; break;
            case A_BOT: if(!(A(e->actortype, teamdamage)&(1<<A_T_BOTS))) return true; break;
            default: if(!(A(e->actortype, teamdamage)&(1<<A_T_ENEMIES))) return true; break;
        }

        return false;
    }

#define SVMPV(name) (servermapvariant(MPV_ALTERNATE) ? sv_##name##alt : sv_##name)
#define GETMATIDX(name, var, type, pick) \
    type get##name##var(int mat) \
    { \
        switch(mat&MATF_INDEX) \
        { \
            default: case 0: return pick(name##var); \
            case 1: return pick(name##2##var); \
            case 2: return pick(name##3##var); \
            case 3: return pick(name##4##var); \
        } \
    }
#define GETMATVAR(name, var, type) GETMATIDX(name, var, type, SVMPV)
#define GETMATSCALE(name, var) GETMATIDX(name, var, float, G) // the operator scales don't vary by Map variant

    GETMATVAR(lava, burntime, int)
    GETMATVAR(lava, burndelay, int)
    GETMATVAR(water, extinguish, float)
    GETMATSCALE(water, extinguishscale)

    void undoresiduals(clientinfo *m, int weap, int flags)
    { // what a shot of this kind puts out on the actor it reaches
        int undo = isweap(weap) ? WF(WK(flags), weap, residualundo, WS(flags)) : 0;
        if(!undo) return;

        if(undo&(1<<W_R_BURN) && m->burnfunc(gamemillis, m->burntime))
        {
            m->lastres[W_R_BURN] = m->lastrestime[W_R_BURN] = 0;
            sendf(-1, 1, "ri3", N_SPHY, m->clientnum, SPHY_EXTINGUISH);
        }

        if(undo&(1<<W_R_BLEED) && m->bleedfunc(gamemillis, m->bleedtime))
            m->lastres[W_R_BLEED] = m->lastrestime[W_R_BLEED] = 0;

        if(undo&(1<<W_R_SHOCK) && m->shockfunc(gamemillis, m->shocktime))
            m->lastres[W_R_SHOCK] = m->lastrestime[W_R_SHOCK] = 0;

        if(undo&(1<<W_R_CORRODE) && m->corrodefunc(gamemillis, m->corrodetime))
            m->lastres[W_R_CORRODE] = m->lastrestime[W_R_CORRODE] = 0;
    }

    void dodamage(clientinfo *m, clientinfo *v, int damage, int weap, int flags, int fromweap, int fromflags, int material, const ivec &hitpush = ivec(0, 0, 0), const ivec &hitvel = ivec(0, 0, 0), float dist = 0, bool first = true)
    {
        int realdamage = damage, realflags = flags, nodamage = 0, hurt = 0, statweap = fromweap >= 0 ? fromweap : weap, statflags = fromweap >= 0 ? fromflags : flags;
        realflags &= ~HIT_SFLAGS;
        if(realflags&HIT_MATERIAL && (material&MATF_VOLUME) == MAT_LAVA)
        {
            realflags |= HIT_BURN;
            m->burntime = getlavaburntime(material);
            m->burndelay = getlavaburndelay(material);
            m->sendburn();
        }

        if(smode && !smode->damage(m, v, realdamage, weap, realflags, fromweap, fromflags, material, hitpush, hitvel, dist)) { nodamage++; }
        mutate(smuts, if(!mut->damage(m, v, realdamage, weap, realflags, fromweap, fromflags, material, hitpush, hitvel, dist)) { nodamage++; });

        if(!(realflags&HIT_MATERIAL) && v->actortype < A_ENEMY)
        {
            if(v == m && !G(damageself)) nodamage++;
            else if(isghost(m, v)) nodamage++;
        }

        undoresiduals(m, weap, flags);

        if(nodamage || !hitdealt(realflags))
        {
            realflags &= ~HIT_CLEAR;
            realflags |= HIT_WAVE;
        }
        else
        {
            m->health = min(m->health-realdamage, m->gethealth(gamemode, mutators, true));

            if(realdamage > 0)
            {
                hurt = min(m->health, realdamage);
                m->lastregen = m->lastregenamt = 0;
                m->lastpain = gamemillis;
                v->damage += realdamage;

                if(weap == -1)
                {
                    if(flags&HIT_BURN)
                    {
                        fromweap = statweap = m->lastresweapon[W_R_BURN];
                        fromflags = statflags = m->lastresflags[W_R_BURN];
                    }
                    if(flags&HIT_BLEED)
                    {
                        fromweap = statweap = m->lastresweapon[W_R_BLEED];
                        fromflags = statflags = m->lastresflags[W_R_BLEED];
                    }
                    if(flags&HIT_SHOCK)
                    {
                        fromweap = statweap = m->lastresweapon[W_R_SHOCK];
                        fromflags = statflags = m->lastresflags[W_R_SHOCK];
                    }
                }

                if(m->health <= 0) realflags |= HIT_KILL;

                if(weap >= 0)
                {
                    if(wr_burnfunc(weap, flags))
                    {
                        m->burntime = WF(WK(flags), weap, burntime, WS(flags));
                        m->burndelay = WF(WK(flags), weap, burndelay, WS(flags));
                        m->burndamage = WF(WK(flags), weap, burndamage, WS(flags));
                        m->sendburn();
                    }
                    if(wr_bleedfunc(weap, flags))
                    {
                        m->bleedtime = WF(WK(flags), weap, bleedtime, WS(flags));
                        m->bleeddelay = WF(WK(flags), weap, bleeddelay, WS(flags));
                        m->bleeddamage = WF(WK(flags), weap, bleeddamage, WS(flags));
                        m->sendbleed();
                    }
                    if(wr_shockfunc(weap, flags))
                    {
                        m->shocktime = WF(WK(flags), weap, shocktime, WS(flags));
                        m->shockdelay = WF(WK(flags), weap, shockdelay, WS(flags));
                        m->shockdamage = WF(WK(flags), weap, shockdamage, WS(flags));
                        m->shockstun = WF(WK(flags), weap, shockstun, WS(flags));
                        m->shockstunscale = WF(WK(flags), weap, shockstunscale, WS(flags));
                        m->shockstunfall = WF(WK(flags), weap, shockstunfall, WS(flags));
                        m->shockstuntime = WF(WK(flags), weap, shockstuntime, WS(flags));
                        m->sendshock();
                    }
                    if(wr_corrodefunc(weap, flags))
                    {
                        m->corrodetime = WF(WK(flags), weap, corrodetime, WS(flags));
                        m->corrodedelay = WF(WK(flags), weap, corrodedelay, WS(flags));
                        m->corrodedamage = WF(WK(flags), weap, corrodedamage, WS(flags));
                        m->sendcorrode();
                    }
                }

                if(wr_burnfunc(weap, flags) && (m->submerged < WATERPHYS(extinguish, m->inmaterial) || (m->inmaterial&MATF_VOLUME) != MAT_WATER))
                {
                    m->lastres[W_R_BURN] = m->lastrestime[W_R_BURN] = gamemillis;
                    m->lastresowner[W_R_BURN] = v->clientnum;
                    m->lastresweapon[W_R_BURN] = fromweap >= 0 ? fromweap : weap;
                    m->lastresflags[W_R_BURN] = fromweap >= 0 ? fromflags : flags;
                }

                if(wr_bleedfunc(weap, flags))
                {
                    m->lastres[W_R_BLEED] = m->lastrestime[W_R_BLEED] = gamemillis;
                    m->lastresowner[W_R_BLEED] = v->clientnum;
                    m->lastresweapon[W_R_BLEED] = fromweap >= 0 ? fromweap : weap;
                    m->lastresflags[W_R_BLEED] = fromweap >= 0 ? fromflags : flags;
                }

                if(wr_shockfunc(weap, flags))
                {
                    m->lastres[W_R_SHOCK] = m->lastrestime[W_R_SHOCK] = gamemillis;
                    m->lastresowner[W_R_SHOCK] = v->clientnum;
                    m->lastresweapon[W_R_SHOCK] = statweap;
                    m->lastresflags[W_R_SHOCK] = fromweap >= 0 ? fromflags : flags;
                }

                if(wr_corrodefunc(weap, flags))
                {
                    m->lastres[W_R_CORRODE] = m->lastrestime[W_R_CORRODE] = gamemillis;
                    m->lastresowner[W_R_CORRODE] = v->clientnum;
                    m->lastresweapon[W_R_CORRODE] = fromweap >= 0 ? fromweap : weap;
                    m->lastresflags[W_R_CORRODE] = fromweap >= 0 ? fromflags : flags;
                }
            }

            if(m->actortype >= A_ENEMY && m->lasthacker != v->clientnum && A(m->actortype, aihackchance) > 0 && weap == A(m->actortype, aihackweap))
            {
                bool allow = false;
                if(A(m->actortype, aihacktype)&1 && !(realflags&HIT_ALT) && !(realflags&HIT_FLAK)) allow = true;
                else if(A(m->actortype, aihacktype)&2 && (realflags&HIT_ALT) && !(realflags&HIT_FLAK)) allow = true;
                else if(A(m->actortype, aihacktype)&4 && !(realflags&HIT_ALT) && (realflags&HIT_FLAK)) allow = true;
                else if(A(m->actortype, aihacktype)&8 && (realflags&HIT_ALT) && (realflags&HIT_FLAK)) allow = true;

                if(allow && (A(m->actortype, aihackchance) == 1 || !rnd(A(m->actortype, aihackchance))))
                {
                    m->lasthacker = v->clientnum;
                    sendf(-1, 1, "ri4", N_SPHY, m->clientnum, SPHY_HACKED, m->lasthacker);
                }
            }

        }

        if(smode) smode->dodamage(m, v, realdamage, hurt, weap, realflags, fromweap, fromflags, material, hitpush, hitvel, dist);
        mutate(smuts, mut->dodamage(m, v, realdamage, hurt, weap, realflags, fromweap, fromflags, material, hitpush, hitvel, dist));

        if(v != m && v->state == CS_ALIVE && hurt)
        {
            int collect = isweap(weap) ? int(ceilf(hurt*WF(WK(realflags), weap, damagecollect, WS(realflags)))) : 0;
            if(m_vampire(gamemode, mutators) && (!m_team(gamemode, mutators) || v->team != m->team))
                collect += int(ceilf(hurt*G(vampirescale)));
            if(collect)
            {
                int heal = min(v->health + collect, v->gethealth(gamemode, mutators, true)), eff = heal - v->health;
                if(eff)
                {
                    v->health = heal;
                    v->lastregen = gamemillis;
                    v->lastregenamt = eff;
                    sendf(-1, 1, "ri4", N_REGEN, v->clientnum, v->health, v->lastregenamt);
                }
            }
        }

        if(realdamage >= 0 && m != v && (!m_team(gamemode, mutators) || m->team != v->team)) addhistory(m, v, gamemillis);

        sendf(-1, 1, "ri9i7", N_DAMAGE, m->clientnum, v->clientnum, weap, realflags, fromweap, fromflags, realdamage, m->health, hitpush.x, hitpush.y, hitpush.z, hitvel.x, hitvel.y, hitvel.z, int(dist*DNF));

        if(realflags&HIT_KILL)
        {
            int fragvalue = 1;
            if(m != v && (!m_team(gamemode, mutators) || m->team != v->team))
            {
                v->frags++;
                v->totalfrags++;
            }
            else fragvalue = -fragvalue;

            bool isai = m->actortype >= A_ENEMY, isteamkill = false;
            int pointvalue = fragvalue, style = FRAG_NONE;

            if(!m_dm_oldschool(gamemode, mutators))
                pointvalue = (smode && !isai ? smode->points(m, v) : fragvalue)*(isai ? G(enemybonus) : G(fragbonus));

            if(A(m->actortype, abilities)&(1<<A_A_KAMIKAZE) || realdamage >= (realflags&HIT_EXPLODE ? max(m->gethealth(gamemode, mutators)/4, 1) : m->gethealth(gamemode, mutators)))
                style = FRAG_OBLITERATE;

            m->spree = 0;

            if(m_team(gamemode, mutators) && v->team == m->team)
            {
                v->spree = 0;
                if(isweap(weap) && (v == m || WF(WK(realflags), weap, damagepenalty, WS(realflags)) != 0))
                {
                    switch(m->actortype == A_PLAYER ? 0 : G(teamkillrelax))
                    {
                        default: // full penalty
                            if(v != m) isteamkill = true;
                            [[fallthrough]];
                        case 1: // don't count as team kill
                            if(!m_dm_oldschool(gamemode, mutators)) pointvalue *= G(teamkillpenalty);
                            break;
                        case 2: pointvalue = 0; break; // no penalty
                    }
                }
                else pointvalue = 0; // no penalty
            }
            else if(v != m && v->actortype < A_ENEMY)
            {
                if(!firstblood && !m_duel(gamemode, mutators) && ((v->actortype == A_PLAYER && m->actortype < A_ENEMY) || (v->actortype < A_ENEMY && m->actortype == A_PLAYER)))
                {
                    firstblood = true;
                    style |= FRAG_FIRSTBLOOD;
                    if(!m_dm_oldschool(gamemode, mutators)) pointvalue += G(firstbloodpoints);
                }

                if(m->actortype < A_ENEMY)
                {
                    if(realflags&HIT_HEAD) // NOT HZONE
                    {
                        style |= FRAG_HEADSHOT;
                        if(!m_dm_oldschool(gamemode, mutators)) pointvalue += G(headshotpoints);
                    }

                    int logs = 0;
                    v->spree++;
                    v->fraglog.add(m->clientnum);

                    if(G(multikilldelay))
                    {
                        logs = 0;
                        loopv(v->fragmillis)
                        {
                            if(gamemillis - v->fragmillis[i] > G(multikilldelay)) v->fragmillis.remove(i--);
                            else logs++;
                        }

                        if(!logs) v->rewards[0] &= ~FRAG_MULTI;
                        v->fragmillis.add(gamemillis);
                        logs++;

                        if(logs >= 2)
                        {
                            int offset = clamp(logs - 2, 0, 2), type = 1<<(FRAG_MKILL + offset); // double, triple, multi..
                            if(!(v->rewards[0]&type))
                            {
                                style |= type;
                                v->rewards[0] |= type;
                                if(!m_dm_oldschool(gamemode, mutators))
                                    pointvalue += (G(multikillbonus) ? offset+1 : 1) * G(multikillpoints);
                            }
                        }
                    }

                    loopj(FRAG_SPREES) if(m->rewards[1]&(1<<(FRAG_SPREE + j)))
                    {
                        style |= FRAG_BREAKER;
                        if(!m_dm_oldschool(gamemode, mutators)) pointvalue += G(spreebreaker);
                        break;
                    }

                    if(v->spree <= G(spreecount) * FRAG_SPREES && !(v->spree % G(spreecount)))
                    {
                        int offset = clamp((v->spree / G(spreecount)), 1, int(FRAG_SPREES)), type = 1<<(FRAG_SPREE + offset - 1);
                        if(!(v->rewards[0]&type))
                        {
                            style |= type;
                            loopj(2) v->rewards[j] |= type;
                            if(!m_dm_oldschool(gamemode, mutators)) pointvalue += G(spreepoints);
                        }

                        if(G(spreebreakprize)) setprize(v, G(spreebreakprize));

                        if(offset == FRAG_SPREES) { if(G(spreemaxprize)) setprize(m, G(spreemaxprize)); }
                        else if(G(spreeprize)) setprize(m, G(spreeprize));
                    }

                    logs = 0;
                    loopv(m->fraglog) if(m->fraglog[i] == v->clientnum) { logs++; m->fraglog.remove(i--); }
                    if(logs >= G(dominatecount))
                    {
                        style |= FRAG_REVENGE;
                        if(!m_dm_oldschool(gamemode, mutators)) pointvalue += G(revengepoints);
                        if(G(revengeprize)) setprize(m, G(revengeprize));
                    }

                    logs = 0;
                    loopv(v->fraglog) if(v->fraglog[i] == m->clientnum) logs++;
                    if(logs == G(dominatecount))
                    {
                        style |= FRAG_DOMINATE;
                        if(!m_dm_oldschool(gamemode, mutators)) pointvalue += G(dominatepoints);
                    }
                }
            }

            if(m->actortype < A_ENEMY && m_speedrun(gamemode) && (!m_sr_gauntlet(gamemode, mutators) || m->team == T_ALPHA) && (m_sr_endurance(gamemode, mutators) || m->cpnodes.length() == 1))
            {  // reset if endurance or hasn't reached another checkpoint yet
                m->resetcheckpoint();
                sendf(-1, 1, "ri3", N_CHECKPOINT, m->clientnum, -1);
            }

            if(pointvalue)
            {
                if(v != m && v->actortype >= A_ENEMY && m->actortype < A_ENEMY)
                {
                    pointvalue = -pointvalue;
                    givepoints(m, pointvalue, m_points(gamemode, mutators) || m_dm_oldschool(gamemode, mutators), true);
                }
                else if(v->actortype < A_ENEMY) givepoints(v, pointvalue, m_points(gamemode, mutators) || m_dm_oldschool(gamemode, mutators), true);
            }

            m->deaths++;
            m->totaldeaths++;
            m->rewards[1] = 0;

            dropitems(m, DROP_DEATH, m != v ? v->clientnum : -1);
            if(m->hasprize && m != v) realflags |= HIT_PRIZE;

            static vector<int> dmglog;
            dmglog.setsize(0);
            gethistory(m, v, gamemillis, dmglog, true, m_dm_oldschool(gamemode, mutators) ? 0 : 1);

            sendf(-1, 1, "ri9i7v", N_DIED, m->clientnum, m->deaths, m->totaldeaths, v->clientnum, v->frags, v->totalfrags, v->spree, style, weap, realflags, fromweap, fromflags, realdamage, material, dmglog.length(), dmglog.length(), dmglog.getbuf());
            webapi::frag(m, v, weap, realflags);

            m->position.setsize(0);
            if(smode) smode->died(m, v);
            mutate(smuts, mut->died(m, v));
            m->updatetimeplayed();
            m->state = CS_DEAD; // don't issue respawn yet until DEATHMILLIS has elapsed
            m->lastdeath = gamemillis;
            if(m->actortype == A_BOT) aiman::setskill(m);
            if(m != v && v->actortype == A_BOT) aiman::setskill(v);

            if(isteamkill && v->actortype == A_PLAYER) // don't punish the idiot bots
            {
                v->teamkills.add(teamkill(totalmillis, v->team, 0-pointvalue));
                if(G(teamkilllock) && !haspriv(v, G(teamkilllock)))
                {
                    int numkills = 0;
                    if(!G(teamkilltime)) numkills = v->teamkills.length();
                    else loopv(v->teamkills)
                        if(totalmillis-v->teamkills[i].millis <= G(teamkilltime)*1000*60) numkills++;
                    if(numkills >= G(teamkillwarn) && numkills%G(teamkillwarn) == 0)
                    {
                        uint ip = getclientip(v->clientnum);
                        v->warnings[WARN_TEAMKILL][0]++;
                        v->warnings[WARN_TEAMKILL][1] = totalmillis ? totalmillis : 1;
                        if(ip && G(teamkillban) && v->warnings[WARN_TEAMKILL][0] >= G(teamkillban) && !checkipinfo(control, ipinfo::EXCEPT, ip))
                        {
                            ipinfo &c = control.add();
                            c.ip = ip;
                            c.mask = 0xFFFFFFFFU;
                            c.type = ipinfo::BAN;
                            c.flag = ipinfo::INTERNAL;
                            c.time = totalmillis ? totalmillis : 1;
                            c.reason = newstring("team killing is not permitted");
                            setcontrolsource(c, ipinfo::SRC_AUTO, NULL, v);
                            srvoutgamelogf(3, colourcyan, "banned %s: %s", colourname(v), c.reason);
                            updatecontrols = true;
                        }
                        else if(G(teamkillkick) && v->warnings[WARN_TEAMKILL][0] >= G(teamkillkick))
                        {
                            srvoutgamelogf(3, colourcyan, "kicked %s: team killing is not permitted", colourname(v));
                            v->kicked = updatecontrols = true;
                        }
                        else srvmsggamelogf(v->clientnum, colouryellow, "\fs\fzoyWARNING:\fS team killing is not permitted, action will be taken if you continue");
                    }
                }
            }
        }
    }

    void suicideevent::process(clientinfo *ci)
    {
        if(ci->state != CS_ALIVE) return;

        int fromweap = -1, fromflags = 0;

        if(flags&HIT_MATERIAL && (material&MATF_VOLUME) == MAT_LAVA)
        {
            flags |= HIT_BURN;
            ci->burntime = getlavaburntime(material);
            ci->burndelay = getlavaburndelay(material);
            ci->sendburn();
        }
        else if(flags&HIT_BURN)
        {
            ci->lastres[W_R_BURN] = ci->lastrestime[W_R_BURN] = gamemillis;
            ci->lastresowner[W_R_BURN] = ci->clientnum;
            fromweap = ci->lastresweapon[W_R_BURN];
            fromflags = ci->lastresflags[W_R_BURN];
        }
        else if(flags&HIT_BLEED)
        {
            ci->lastres[W_R_BLEED] = ci->lastrestime[W_R_BLEED] = gamemillis;
            ci->lastresowner[W_R_BLEED] = ci->clientnum;
            fromweap = ci->lastresweapon[W_R_BLEED];
            fromflags = ci->lastresflags[W_R_BLEED];
        }
        else if(flags&HIT_SHOCK)
        {
            ci->lastres[W_R_SHOCK] = ci->lastrestime[W_R_SHOCK] = gamemillis;
            ci->lastresowner[W_R_SHOCK] = ci->clientnum;
            fromweap = ci->lastresweapon[W_R_SHOCK];
            fromflags = ci->lastresflags[W_R_SHOCK];
        }
        else if(flags&HIT_CORRODE)
        {
            ci->lastres[W_R_CORRODE] = ci->lastrestime[W_R_CORRODE] = gamemillis;
            ci->lastresowner[W_R_CORRODE] = ci->clientnum;
            fromweap = ci->lastresweapon[W_R_CORRODE];
            fromflags = ci->lastresflags[W_R_CORRODE];
        }

        if(!(flags&HIT_MATERIAL) && !(flags&HIT_LOST) && !(flags&HIT_JANITOR) && !(flags&HIT_SPEC))
        {
            if(smode && !smode->damage(ci, ci, ci->health, -1, flags, fromweap, fromflags, material)) { return; }
            mutate(smuts, if(!mut->damage(ci, ci, ci->health, -1, flags, fromweap, fromflags, material)) { return; });
        }

        ci->spree = 0;
        ci->deaths++;
        ci->totaldeaths++;

        bool kamikaze = dropitems(ci, flags&HIT_JANITOR ? DROP_DEATH&~DROP_PRIZE : DROP_DEATH); // a janitor that empties itself takes its prize with it
        if(ci->actortype < A_ENEMY && m_speedrun(gamemode) && (!m_sr_gauntlet(gamemode, mutators) || ci->team == T_ALPHA) && (m_sr_endurance(gamemode, mutators) || ci->cpnodes.length() == 1 || !ci->checkpointspawn))
        { // reset if endurance, suicided, or hasn't reached another checkpoint yet
            ci->resetcheckpoint();
            sendf(-1, 1, "ri3", N_CHECKPOINT, ci->clientnum, -1);
        }
        else if(!m_dm_gladiator(gamemode, mutators) && !(flags&HIT_LOST) && !(flags&HIT_JANITOR) && !(flags&HIT_SPEC))
        {
            int pointvalue = -1;
            if(!m_dm_oldschool(gamemode, mutators))
            {
                pointvalue = (smode ? smode->points(ci, ci) : -1)*G(fragbonus);
                if(kamikaze) pointvalue *= G(teamkillpenalty);
            }
            givepoints(ci, pointvalue, m_points(gamemode, mutators) || m_dm_oldschool(gamemode, mutators), true);
        }

        static vector<int> dmglog;
        dmglog.setsize(0);
        gethistory(ci, ci, gamemillis, dmglog, true, m_dm_oldschool(gamemode, mutators) ? 0 : 1, m_lasthit(gamemode, mutators) ? G(lasthitbonus) : 0);

        sendf(-1, 1, "ri9i7v", N_DIED, ci->clientnum, ci->deaths, ci->totaldeaths, ci->clientnum, ci->frags, ci->totalfrags, 0, 0, -1, flags, fromweap, fromflags, ci->health*2, material, dmglog.length(), dmglog.length(), dmglog.getbuf());
        webapi::frag(ci, ci, -1, flags);

        ci->position.setsize(0);
        if(smode) smode->died(ci, NULL);
        mutate(smuts, mut->died(ci, NULL));
        ci->updatetimeplayed();
        ci->state = CS_DEAD;
        ci->lastdeath = gamemillis;
        if(ci->actortype == A_BOT) aiman::setskill(ci);
    }

    int calcdamage(clientinfo *v, clientinfo *m, int weap, int &flags, float radial, float size, float dist, float scale, bool self)
    {
        flags &= ~HIT_SFLAGS;
        if(!hitdealt(flags))
        {
            flags &= ~HIT_CLEAR;
            flags |= HIT_WAVE;
        }

        float skew = clamp(scale, 0.f, 1.f) * G(damagescale) * A(v->actortype, damage);

        if(flags&HIT_WHIPLASH) skew *= WF(WK(flags), weap, damagewhiplash, WS(flags));
        else if(flags&HIT_HEAD || flags&HIT_FULL) skew *= WF(WK(flags), weap, damagehead, WS(flags));
        else if(flags&HIT_TORSO) skew *= WF(WK(flags), weap, damagetorso, WS(flags));
        else if(flags&HIT_LIMB) skew *= WF(WK(flags), weap, damagelimb, WS(flags));
        else return 0;

        if(radial > 0) skew *= clamp(1.f-dist/size, FVAR_NONZERO, 1.f);
        else if(WF(WK(flags), weap, taper, WS(flags)) != 0)
            skew *= clamp(dist, WF(WK(flags), weap, tapermin, WS(flags)), WF(WK(flags), weap, tapermax, WS(flags)));

        if(!m_insta(gamemode, mutators))
        {
            if(m_capture(gamemode) && G(capturebuffdelay))
            {
                if(v->lastbuff) skew *= G(capturebuffdamage);
                if(m->lastbuff) skew /= G(capturebuffshield);
            }
            else if(m_defend(gamemode) && G(defendbuffdelay))
            {
                if(v->lastbuff) skew *= G(defendbuffdamage);
                if(m->lastbuff) skew /= G(defendbuffshield);
            }
            else if(m_bomber(gamemode) && G(bomberbuffdelay))
            {
                if(v->lastbuff) skew *= G(bomberbuffdamage);
                if(m->lastbuff) skew /= G(bomberbuffshield);
            }
        }

        if(self)
        {
            float modify = WF(WK(flags), weap, damageself, WS(flags))*G(damageselfscale);
            if(modify != 0) skew *= modify;
            else
            {
                flags &= ~HIT_CLEAR;
                flags |= HIT_WAVE;
            }
        }
        else if(m_team(gamemode, mutators) && v->team == m->team)
        {
            float modify = WF(WK(flags), weap, damageteam, WS(flags))*G(damageteamscale);
            if(modify != 0) skew *= modify;
            else
            {
                flags &= ~HIT_CLEAR;
                flags |= HIT_WAVE;
            }
        }

        return int(ceilf(WF(WK(flags), weap, damage, WS(flags))*skew));
    }

    void stickyevent::process(clientinfo *ci)
    {
        if(isweap(weap))
        {
            if(!ci->weapshots[weap][WS(flags) ? 1 : 0].find(id))
            {
                srvmsgf(ci->clientnum, colourorange, "Sync error: %s sticky [%d (%d)] failed - not found", colourname(ci), weap, id);
                return;
            }
            clientinfo *m = target >= 0 ? (clientinfo *)getinfo(target) : NULL;
            if(target < 0 || (m && m->state == CS_ALIVE && !m->protect(gamemillis, m_protect(gamemode, mutators))))
                sendf(-1, 1, "ri9ix", N_STICKY, ci->clientnum, target, id, norm.x, norm.y, norm.z, pos.x, pos.y, pos.z, ci->clientnum);
        }
    }

    void returntrident(clientinfo *ci)
    { // a thrown trident that was never picked up goes back to its owner
        if(!ci->tridentthrown || ci->state != CS_ALIVE) return;
        ci->tridentthrown = false;

        int sweap = m_weapon(ci->actortype, gamemode, mutators);
        if(ci->getammo(W_TRIDENT) > 0) return;
        if(!ci->hasweap(W_TRIDENT, sweap) && ci->carry(sweap) >= m_maxcarry(ci->actortype, gamemode, mutators)) return;

        ci->weapammo[W_TRIDENT][W_A_CLIP] = W(W_TRIDENT, ammoclip);
        sendf(-1, 1, "ri5", N_WEAPAMMO, ci->clientnum, W_TRIDENT, ci->weapammo[W_TRIDENT][W_A_CLIP], ci->weapammo[W_TRIDENT][W_A_STORE]);
    }

    void destroyevent::process(clientinfo *ci)
    {
        switch(type)
        {
            case PROJ_ENTITY:
            {
                if(ci->dropped.remove(id))
                {
                    sendf(-1, 1, "ri5x", N_DESTROY, ci->clientnum, PROJ_ENTITY, 1, id, ci->clientnum);
                    if(sents.inrange(id) && sents[id].type == WEAPON && sents[id].attrs[0] == W_TRIDENT) returntrident(ci);
                }
                break;
            }
            case PROJ_SHOT:
            {
                if(!isweap(weap)) break;
                if(!ci->weapshots[weap][WS(flags) ? 1 : 0].find(id))
                {
                    srvmsgf(ci->clientnum, colourorange, "Sync error: %s destroy [%d:%d (%d)] failed - not found", colourname(ci), weap, WS(flags) ? 1 : 0, id);
                    return;
                }

                if(hits.empty())
                {
                    ci->weapshots[weap][WS(flags) ? 1 : 0].remove(id);
                    if(id >= 0 && !m_insta(gamemode, mutators))
                    {
                        int f = W2(weap, fragweap, WS(flags));
                        if(f >= 0)
                        {
                            int w = f%W_MAX, r = min(W2(weap, fragrays, WS(flags)), MAXPARAMS);
                            loopi(r) ci->weapshots[w][f >= W_MAX ? 1 : 0].add(-id);
                        }
                    }
                    sendf(-1, 1, "ri5x", N_DESTROY, ci->clientnum, PROJ_SHOT, 1, id, ci->clientnum);
                    if(weap == W_TRIDENT && WS(flags) && id >= 0 && !sents.inrange(ci->getweapent(weap))) returntrident(ci);
                }
                else loopv(hits)
                {
                    hitset &h = hits[i];
                    clientinfo *m = (clientinfo *)getinfo(h.target);
                    if(!m || !(A(m->actortype, abilities)&(1<<A_A_DAMAGE))) continue;
                    if(h.proj)
                    {
                        loopj(W_MAX) loopk(2) if(m->weapshots[j][k].find(h.proj))
                        {
                            sendf(m->clientnum, 1, "ri5", N_DESTROY, m->clientnum, PROJ_SHOT, 1, h.proj);
                            break;
                        }
                    }
                    else
                    {
                        int hflags = flags|h.flags;
                        float skew = float(scale)/DNF, rad = radial > 0 ? clamp(radial/DNF, 0.f, WX(WK(flags), weap, radial, WS(flags), gamemode, mutators, skew)) : 0.f,
                              size = rad > 0 ? (hflags&HIT_WAVE ? rad*WF(WK(flags), weap, wavepush, WS(flags)) : rad) : 0.f, dist = float(h.dist)/DNF;
                        if(m->state == CS_ALIVE && !m->protect(gamemillis, m_protect(gamemode, mutators)))
                        {
                            if(m != ci && isghost(m, ci))
                            { // the shot passes through them, only putting out what it removes on a team mate kept from it by the team rules
                                if(!isghost(m, ci, false)) undoresiduals(m, weap, hflags);
                                continue;
                            }
                            int damage = calcdamage(ci, m, weap, hflags, rad, size, dist, skew, ci == m);
                            if(damage) dodamage(m, ci, damage, weap, hflags, fromweap, fromflags, 0, h.dir, h.vel, dist);
                        }
                    }
                }
                break;
            }
        }
    }

    void checkweapload(clientinfo *ci, int weap)
    {
        if(ci->weapload[ci->weapselect][W_A_CLIP] <= 0) return;

        takeammo(ci, ci->weapselect, ci->weapload[ci->weapselect][W_A_CLIP]);

        if(W(ci->weapselect, ammostore) > 0)
            ci->weapammo[ci->weapselect][W_A_STORE] = clamp(ci->weapammo[ci->weapselect][W_A_STORE]+ci->weapload[ci->weapselect][W_A_CLIP], 0, W(ci->weapselect, ammostore));
        ci->weapload[ci->weapselect][W_A_CLIP] = -ci->weapload[ci->weapselect][W_A_CLIP]; // the client should already do this for themself

        sendf(-1, 1, "ri6x", N_RELOAD, ci->clientnum, ci->weapselect, ci->weapload[ci->weapselect][W_A_CLIP], ci->weapammo[ci->weapselect][W_A_CLIP], ci->weapammo[ci->weapselect][W_A_STORE], ci->clientnum);
    }

    void shotevent::process(clientinfo *ci)
    {
        if(!ci->isalive(gamemillis) || !isweap(weap))
        {
            srvmsgf(ci->clientnum, colourorange, "Sync error: %s shoot [%d] failed - unexpected message", colourname(ci), weap);
            return;
        }

        int sweap = m_weapon(ci->actortype, gamemode, mutators), sub = A(ci->actortype, abilities)&(1<<A_A_AMMO) ? W2(weap, ammosub, WS(flags)) : 0;
        if(sub > 1 && W2(weap, cooktime, WS(flags)))
        {
            if(ci->weapammo[weap][W_A_CLIP] < sub)
            {
                int maxscale = int(ci->weapammo[weap][W_A_CLIP]/float(sub)*W2(weap, cooktime, WS(flags)));
                if(scale > maxscale) scale = maxscale;
            }
            sub = clamp(int(ceilf(sub*scale/float(W2(weap, cooktime, WS(flags))))), 1, W2(weap, ammosub, WS(flags)));
        }

        if(!ci->canshoot(weap, flags, sweap, millis))
        {
            if(!ci->canshoot(weap, flags, sweap, millis, (1<<W_S_RELOAD)))
            {
                if(sub && W(weap, ammoclip)) ci->weapammo[weap][W_A_CLIP] = max(ci->weapammo[weap][W_A_CLIP]-sub, 0);
                srvmsgf(ci->clientnum, colourorange, "Sync error: %s shoot [%d] failed - current state disallows it", colourname(ci), weap);
                sendresume(ci, 2);
                return;
            }
            checkweapload(ci, ci->weapselect);
        }

        takeammo(ci, weap, sub);
        ci->setweapstate(weap, WS(flags) ? W_S_SECONDARY : W_S_PRIMARY, ci->attackdelay(weap, flags), millis);
        ci->setfirelock(weap, WS(flags));

        sendf(-1, 1, "ri9i4vx", N_SHOTFX, ci->clientnum, weap, flags, scale, target, from.x, from.y, from.z, dest.x, dest.y, dest.z, shots.length(), shots.length()*sizeof(shotmsg)/sizeof(int), shots.getbuf(), ci->clientnum);

        ci->weapshot[weap] = sub;
        ci->shotdamage += W2(weap, damage, WS(flags))*shots.length();
        loopv(shots) ci->weapshots[weap][WS(flags) ? 1 : 0].add(shots[i].id);

        if(W2(weap, ammosub, WS(flags)) && A(ci->actortype, abilities)&(1<<A_A_AMMO))
        {
            if(ci->state != CS_ALIVE)
            {
                int dropped = ci->getweapent(weap);
                if(sents.inrange(dropped)) loopv(ci->dropped.projs)
                {
                    int pid = ci->dropped.projs[i].id;
                    if(pid != dropped) continue;
                    if((ci->dropped.projs[i].ammo -= sub) <= 0 && ci->dropped.remove(pid))
                        sendf(-1, 1, "ri5", N_DESTROY, ci->clientnum, PROJ_ENTITY, 1, pid);
                    break;
                }
            }
            else if(!ci->hasweap(weap, sweap, m_classic(gamemode, mutators) ? 5 : 6))
            {
                sendf(-1, 1, "ri8", N_WEAPDROP, ci->clientnum, -1, 1, weap, -1, 0, -1);
                ci->weapammo[weap][W_A_CLIP] = -1;
                ci->weapammo[weap][W_A_STORE] = 0;
            }
        }

        if(weap == W_TRIDENT && WS(flags) && sub > 0)
        { // clients drop the thrown trident as a pickup where the shot ends
            int dropped = ci->getweapent(weap);
            if(sents.inrange(dropped)) ci->dropped.add(dropped, sub);
            ci->tridentthrown = true; // without an entity to drop as (edit mode has no virtuals), it returns when the shot ends
        }
    }

    void switchevent::process(clientinfo *ci)
    {
        if(!ci->isalive(gamemillis) || !isweap(weap))
        {
            srvmsgf(ci->clientnum, colourorange, "Sync error: %s switch [%d] failed - unexpected message", colourname(ci), weap);
            return;
        }

        if(!ci->canswitch(weap, m_weapon(ci->actortype, gamemode, mutators), millis, (1<<W_S_SWITCH)))
        {
            if(!ci->canswitch(weap, m_weapon(ci->actortype, gamemode, mutators), millis, (1<<W_S_SWITCH)|(1<<W_S_RELOAD)))
            {
                srvmsgf(ci->clientnum, colourorange, "Sync error: %s switch [%d] failed - current state disallows it", colourname(ci), weap);
                sendresume(ci, 2);
                return;
            }
            checkweapload(ci, ci->weapselect);
        }

        ci->weapswitch(weap, millis, W(weap, delayswitch));

        sendf(-1, 1, "ri3x", N_WEAPSELECT, ci->clientnum, weap, ci->clientnum);
    }

    void cookevent::process(clientinfo *ci)
    {
        if(!ci->isalive(gamemillis) || !isweap(weap) || etype < -1 || etype > 2)
        {
            srvmsgf(ci->clientnum, colourorange, "Sync error: %s cook [%d] failed - unexpected message", colourname(ci), weap);
            return;
        }

        if(ci->weapstate[weap] == W_S_RELOAD && !ci->weapwaited(weap, gamemillis))
        {
            if(!ci->weapwaited(weap, gamemillis, (1<<W_S_RELOAD)))
            {
                srvmsgf(ci->clientnum, colourorange, "Sync error: %s cook [%d] failed - current state disallows it", colourname(ci), weap);
                sendresume(ci, 2);
                return;
            }
            checkweapload(ci, weap);
        }

        if(etype >= 0)
        {
            float maxscale = 1;
            int sub = A(ci->actortype, abilities)&(1<<A_A_AMMO) ? W2(weap, ammosub, etype >= 1) : 0;
            if(sub > 1 && ci->weapammo[weap][W_A_CLIP] < sub) maxscale = ci->weapammo[weap][W_A_CLIP]/float(sub);
            ci->setweapstate(weap, etype >= 2 ? W_S_ZOOM : W_S_POWER, max(int(W2(weap, cooktime, etype >= 1)*maxscale), 1), millis, offtime);
        }
        else ci->setweapstate(weap, W_S_IDLE, 0, millis, 0, true);

        ci->lastcook = millis;

        sendf(-1, 1, "ri5x", N_WEAPCOOK, ci->clientnum, weap, etype, offtime, ci->clientnum);
    }

    void dropevent::process(clientinfo *ci)
    {
        if(!ci->isalive(gamemillis) || !isweap(weap))
        {
            srvmsgf(ci->clientnum, colourorange, "Sync error: %s drop [%d] failed - unexpected message", colourname(ci), weap);
            return;
        }

        int sweap = m_weapon(ci->actortype, gamemode, mutators);
        if(!ci->candrop(weap, sweap, millis, m_classic(gamemode, mutators), (1<<W_S_SWITCH)))
        {
            if(!ci->candrop(weap, sweap, millis, m_classic(gamemode, mutators), (1<<W_S_SWITCH)|(1<<W_S_RELOAD)))
            {
                srvmsgf(ci->clientnum, colourorange, "Sync error: %s drop [%d] failed - current state disallows it", colourname(ci), weap);
                sendresume(ci, 2);
                return;
            }
            checkweapload(ci, ci->weapselect);
        }

        int dropped = ci->getweapent(weap), ammo = -1, nweap = ci->bestweap(sweap, false, true, weap); // switch to best weapon
        if(sents.inrange(dropped))
        {
            ammo = ci->getammo(weap, 0, true);
            if(ammo > 0) ci->dropped.add(dropped, ammo);
        }

        ci->weapammo[weap][W_A_CLIP] = -1;
        ci->weapammo[weap][W_A_STORE] = 0;
        ci->weapswitch(nweap, millis, W(nweap, delayswitch));

        sendf(-1, 1, "ri8", N_WEAPDROP, ci->clientnum, nweap, 1, weap, dropped, ammo, -1);
    }

    void reloadevent::process(clientinfo *ci)
    {
        if(!ci->isalive(gamemillis) || !isweap(weap))
        {
            srvmsgf(ci->clientnum, colourorange, "Sync error: %s reload [%d] failed - unexpected message", colourname(ci), weap);
            return;
        }

        if(!ci->canreload(weap, m_weapon(ci->actortype, gamemode, mutators), true, millis))
        {
            srvmsgf(ci->clientnum, colourorange, "Sync error: %s reload [%d] failed - current state disallows it", colourname(ci), weap);
            sendresume(ci, 2);
            return;
        }

        int oldammo = max(ci->weapammo[weap][W_A_CLIP], 0), ammoadd = W(weap, ammoadd);
        if(ci->actortype < A_ENEMY && W(weap, ammostore) > 0) ammoadd = min(ci->weapammo[weap][W_A_STORE], ammoadd);
        if(!ammoadd)
        {
            srvmsgf(ci->clientnum, colourorange, "Sync error: %s reload [%d] failed - no ammo available", colourname(ci), weap);
            sendresume(ci, 2);
            return;
        }

        ci->setweapstate(weap, W_S_RELOAD, W(weap, delayreload), millis);
        ci->weapammo[weap][W_A_CLIP] = min(oldammo+ammoadd, W(weap, ammoclip));

        int diff = ci->weapammo[weap][W_A_CLIP]-oldammo;
        if(W(weap, ammostore) > 0) ci->weapammo[weap][W_A_STORE] = clamp(ci->weapammo[weap][W_A_STORE]-diff, 0, W(weap, ammostore));
        ci->weapload[weap][W_A_CLIP] = diff;

        sendf(-1, 1, "ri6x", N_RELOAD, ci->clientnum, weap, ci->weapload[weap][W_A_CLIP], ci->weapammo[weap][W_A_CLIP], ci->weapammo[weap][W_A_STORE], ci->clientnum);
    }

    void useevent::process(clientinfo *ci)
    {
        if(ci->state != CS_ALIVE || !sents.inrange(ent) || sents[ent].type != WEAPON)
        {
            srvmsgf(ci->clientnum, colourorange, "Sync error: %s use [%d] failed - unexpected message", colourname(ci), ent);
            return;
        }

        clientinfo *cp = NULL;
        if(cn >= 0)
        {
            cp = (clientinfo *)getinfo(cn);
            if(!cp || !cp->dropped.find(ent))
            {
                srvmsgf(ci->clientnum, colourorange, "Sync error: %s use [%d:%d] failed - doesn't seem to be dropped anywhere", colourname(ci), ent, cn);
                return;
            }
        }
        else if(!finditem(ent))
        {
            srvmsgf(ci->clientnum, colourorange, "Sync error: %s use [%d] failed - doesn't seem to be spawned anywhere", colourname(ci), ent);
            return;
        }

        int sweap = m_weapon(ci->actortype, gamemode, mutators), attr = m_attr(sents[ent].type, sents[ent].attrs[0]);
        if(!isweap(attr)) return;

        if(!ci->canuse(gamemode, mutators, sents[ent].type, attr, sents[ent].attrs, sweap, millis, (1<<W_S_SWITCH)))
        {
            if(!ci->canuse(gamemode, mutators, sents[ent].type, attr, sents[ent].attrs, sweap, millis, (1<<W_S_SWITCH)|(1<<W_S_RELOAD)))
            {
                srvmsgf(ci->clientnum, colourorange, "Sync error: %s use [%d] failed - current state disallows it", colourname(ci), ent);
                sendresume(ci, 2);
                return;
            }
            checkweapload(ci, ci->weapselect);
        }

        int weap = -1, ammoamt = W(attr, ammoitem), dropped = -1, ammo = -1;
        if(m_classic(gamemode, mutators) && !ci->hasweap(attr, sweap) && w_carry(attr, sweap) && ci->carry(sweap) >= m_maxcarry(ci->actortype, gamemode, mutators))
            weap = ci->drop(sweap);

        if(isweap(weap))
        {
            dropped = ci->getweapent(weap);
            if(sents.inrange(dropped))
            {
                ammo = ci->getammo(weap, 0, true);
                ci->setweapstate(weap, W_S_SWITCH, W(weap, delayswitch), millis);
                if(ammo > 0) ci->dropped.add(dropped, ammo);
            }
            ci->weapammo[weap][W_A_CLIP] = -1;
            ci->weapammo[weap][W_A_STORE] = 0;
        }

        if(cn >= 0)
        {
            cp->dropped.values(ent, ammoamt);
            cp->dropped.remove(ent);
        }
        else setspawn(ent, false);

        ci->useitem(ent, sents[ent].type, attr, ammoamt, sweap, millis, W(attr, delayitem));
        if(attr == W_TRIDENT) ci->tridentthrown = false;

        sendf(-1, 1, "ri9i", N_ITEMACC, ci->clientnum, cn, ent, ammoamt, cn < 0 && sents[ent].spawned ? 1 : 0, weap, dropped, ammo, sents[ent].millis - gamemillis);
    }

    bool gameevent::flush(clientinfo *ci, int fmillis)
    {
        process(ci);
        return true;
    }

    bool timedevent::flush(clientinfo *ci, int fmillis)
    {
        if(millis > fmillis) return false;
        // one placed before the last is taken as happening with it, so the weapon's own checks refuse it with a sync error
        // if it really came too soon, rather than it being lost without a word
        if(millis < ci->lastevent) millis = ci->lastevent;
        ci->lastevent = millis;
        process(ci);
        return true;
    }

    void flushevents(clientinfo *ci, int millis)
    {
        while(ci->events.length())
        {
            gameevent *ev = ci->events[0];
            if(ev->flush(ci, millis)) clearevent(ci);
            else break;
        }
    }

    void processevents()
    {
        loopv(clients)
        {
            clientinfo *ci = clients[i];
            flushevents(ci, gamemillis);
        }
    }

    void cleartimedevents(clientinfo *ci)
    {
        int keep = 0;
        loopv(ci->events)
        {
            if(ci->events[i]->keepable())
            {
                if(keep < i)
                {
                    for(int j = keep; j < i; j++) ci->delevent(ci->events[j]);
                    ci->events.remove(keep, i - keep);
                    i = keep;
                }
                keep = i+1;
                continue;
            }
        }
        while(ci->events.length() > keep) ci->delevent(ci->events.pop());
        ci->timesync = false;
    }

    int requestswap(clientinfo *ci, int team)
    {
        if(!allowteam(ci, team, T_FIRST, numclients() > 1))
        {
            if(team && m_swapteam(gamemode, mutators) && ci->team != team && ci->actortype == A_PLAYER && ci->swapteam != team && canplay())
            {
                gamelog log(GAMELOG_EVENT);
                log.addlist("args", "type", "team");
                log.addlist("args", "action", "swap");
                log.addlist("args", "flags", GAMELOG_F_BROADCAST);
                log.addlist("args", "team", team);
                log.addlist("args", "prev", ci->team);
                log.addlist("args", "colour", colouryellow);
                log.addlistf("args", "console", "%s requests swap to team %s, change teams to accept", colourname(ci), colourteam(team));
                log.addclient("client", ci);
                log.push();
                ci->swapteam = team;
            }
            team = chooseteam(ci);
        }
        return team;
    }

    void waiting(clientinfo *ci, int drop, bool doteam, bool exclude)
    {
        ci->updatetimeplayed();
        if(ci->state == CS_ALIVE)
        {
            if(drop) dropitems(ci, drop);
            if(smode) smode->died(ci);
            mutate(smuts, mut->died(ci));
            ci->lastdeath = gamemillis;
        }
        if(exclude) sendf(-1, 1, "ri2x", N_WAITING, ci->clientnum, ci->clientnum);
        else sendf(-1, 1, "ri2", N_WAITING, ci->clientnum);
        ci->state = CS_WAITING;
        ci->weapreset(true);
        if(doteam && !allowteam(ci, ci->team, T_FIRST, false)) setteam(ci, chooseteam(ci), TT_INFO);
    }

    // a trigger's own duration or the map's, 0 is unset and negative is none
    int triggertime(int n)
    {
        int millis = min(sents[n].attrs[enttype[TRIGGER].durattr], TRIGTIMEMAX);
        return millis ? max(millis, 0) : G(triggerduration);
    }

    // how long until a trigger resets itself, from the map's duration for one that has none so it doesn't reset at once
    int triggerresettime(int n)
    {
        int millis = triggertime(n), scale = min(sents[n].attrs[10], TRIGRESETMAX);
        return (millis ? millis : G(triggerduration)) * (scale > 0 ? scale : G(triggerresetscale));
    }

    void checkents()
    {
        loopv(sents) switch(sents[i].type)
        {
            case TRIGGER:
            {
                if(!checktrigid(i) || gamemillis < sents[i].millis) continue;
                if(!m_check(sents[i].attrs[5], sents[i].attrs[6], gamemode, mutators)) continue;
                if(!servermapvariant(sents[i].attrs[enttype[sents[i].type].mvattr])) continue;
                if(sents[i].attrs[4]&(1<<TRIG_S_PERSIST) || (sents[i].attrs[1] != TRIG_TOGGLE && sents[i].attrs[1] != TRIG_LINKED)) continue;

                if(!sents[i].spawned) continue;

                sents[i].spawned = false; // inverted ones rest off too, as it's what they switch that clients invert
                sents[i].millis = gamemillis + triggertime(i);

                sendf(-1, 1, "ri3", N_TRIGGER, i, 0);

                loopvj(sents[i].kin) if(sents.inrange(sents[i].kin[j]))
                {
                    if(sents[sents[i].kin[j]].type == TRIGGER && !m_check(sents[sents[i].kin[j]].attrs[5], sents[sents[i].kin[j]].attrs[6], gamemode, mutators))
                        continue;
                    sents[sents[i].kin[j]].spawned = sents[i].spawned;
                    sents[sents[i].kin[j]].millis = sents[i].millis;
                }

                break;
            }
            default:
            {
                if(enttype[sents[i].type].usetype != EU_ITEM) break;

                bool allowed = hasitem(i);
                if((allowed && !sents[i].spawned && !finditem(i, true)) || (!allowed && sents[i].spawned))
                    setspawn(i, allowed, false, true);
                break;
            }
        }
    }

    void checkclients()
    {
        loopv(clients) if(clients[i]->name[0] && clients[i]->online)
        {
            clientinfo *ci = clients[i];
            if(smode) smode->checkclient(ci);
            mutate(smuts, mut->checkclient(ci));

            if(ci->state == CS_ALIVE)
            {
                // an armed kamikaze explodes when its fuse runs out
                if(ci->lastarm && gamemillis - ci->lastarm >= A(ci->actortype, fuse))
                {
                    suicideevent ev;
                    ev.flags = 0;
                    ev.material = ci->inmaterial;
                    ev.process(ci);
                    continue;
                }

                // hurt material
                if(ci->inmaterial&MAT_HURT)
                {
                    if(!ci->lasthurt || gamemillis - ci->lasthurt >= G(hurtdelay))
                    {
                        int flags = HIT_MATERIAL;
                        if(G(hurtresidual)&(1<<W_R_BURN))
                        {
                            flags |= HIT_BURN;
                            ci->burntime = G(hurtburntime);
                            ci->burndelay = G(hurtburndelay);
                            ci->burndamage = G(hurtburndamage);
                            ci->sendburn();
                        }

                        if(G(hurtresidual)&(1<<W_R_BLEED))
                        {
                            flags |= HIT_BLEED;
                            ci->bleedtime = G(hurtbleedtime);
                            ci->bleeddelay = G(hurtbleeddelay);
                            ci->bleeddamage = G(hurtbleeddamage);
                            ci->sendbleed();
                        }

                        if(G(hurtresidual)&(1<<W_R_SHOCK))
                        {
                            flags |= HIT_SHOCK;
                            ci->shocktime = G(hurtshocktime);
                            ci->shockdelay = G(hurtshockdelay);
                            ci->shockdamage = G(hurtshockdamage);
                            ci->shockstun = G(hurtshockstun);
                            ci->shockstunscale = G(hurtshockstunscale);
                            ci->shockstunfall = G(hurtshockstunfall);
                            ci->shockstuntime = G(hurtshockstuntime);
                            ci->sendshock();
                        }

                        if(G(hurtresidual)&(1<<W_R_CORRODE))
                        {
                            flags |= HIT_CORRODE;
                            ci->corrodetime = G(hurtcorrodetime);
                            ci->corrodedelay = G(hurtcorrodedelay);
                            ci->corrodedamage = G(hurtcorrodedamage);
                            ci->sendcorrode();
                        }

                        dodamage(ci, ci, G(hurtdamage), -1, flags, -1, 0, ci->inmaterial);

                        if(!ci->lasthurt) ci->lasthurt = gamemillis;
                        else ci->lasthurt += G(hurtdelay);
                        if(ci->state != CS_ALIVE) continue;
                    }
                }
                else if(ci->lasthurt && gamemillis - ci->lasthurt >= G(hurtdelay)) ci->lasthurt = 0;

                // burn residual
                if(ci->burnfunc(gamemillis, ci->burntime))
                {
                    if(gamemillis - ci->lastrestime[W_R_BURN] >= ci->burndelay)
                    {
                        clientinfo *co = (clientinfo *)getinfo(ci->lastresowner[W_R_BURN]);
                        dodamage(ci, co ? co : ci, ci->burndamage, -1, HIT_BURN, ci->lastresweapon[W_R_BURN], ci->lastresflags[W_R_BURN], 0);
                        ci->lastrestime[W_R_BURN] += ci->burndelay;
                        if(ci->state != CS_ALIVE) continue;
                    }
                }
                else if(ci->lastres[W_R_BURN]) ci->lastres[W_R_BURN] = ci->lastrestime[W_R_BURN] = 0;

                // bleed residual
                if(ci->bleedfunc(gamemillis, ci->bleedtime))
                {
                    if(gamemillis - ci->lastrestime[W_R_BLEED] >= ci->bleeddelay)
                    {
                        clientinfo *co = (clientinfo *)getinfo(ci->lastresowner[W_R_BLEED]);
                        dodamage(ci, co ? co : ci, ci->bleeddamage, -1, HIT_BLEED, ci->lastresweapon[W_R_BLEED], ci->lastresflags[W_R_BLEED], 0);
                        ci->lastrestime[W_R_BLEED] += ci->bleeddelay;
                        if(ci->state != CS_ALIVE) continue;
                    }
                }
                else if(ci->lastres[W_R_BLEED]) ci->lastres[W_R_BLEED] = ci->lastrestime[W_R_BLEED] = 0;

                // shock residual
                if(ci->shockfunc(gamemillis, ci->shocktime))
                {
                    if(gamemillis - ci->lastrestime[W_R_SHOCK] >= ci->shockdelay)
                    {
                        clientinfo *co = (clientinfo *)getinfo(ci->lastresowner[W_R_SHOCK]);
                        dodamage(ci, co ? co : ci, ci->shockdamage, -1, HIT_SHOCK, ci->lastresweapon[W_R_SHOCK], ci->lastresflags[W_R_SHOCK], 0);
                        ci->lastrestime[W_R_SHOCK] += ci->shockdelay;
                        if(ci->state != CS_ALIVE) continue;
                    }
                }
                else if(ci->lastres[W_R_SHOCK]) ci->lastres[W_R_SHOCK] = ci->lastrestime[W_R_SHOCK] = 0;

                // corrode residual
                if(ci->corrodefunc(gamemillis, ci->corrodetime))
                {
                    if(gamemillis - ci->lastrestime[W_R_CORRODE] >= ci->corrodedelay)
                    {
                        clientinfo *co = (clientinfo *)getinfo(ci->lastresowner[W_R_CORRODE]);
                        dodamage(ci, co ? co : ci, ci->corrodedamage, -1, HIT_CORRODE, ci->lastresweapon[W_R_CORRODE], ci->lastresflags[W_R_CORRODE], 0);
                        ci->lastrestime[W_R_CORRODE] += ci->corrodedelay;
                        if(ci->state != CS_ALIVE) continue;
                    }
                }
                else if(ci->lastres[W_R_CORRODE]) ci->lastres[W_R_CORRODE] = ci->lastrestime[W_R_CORRODE] = 0;

                // regen wear-off
                if(m_regen(gamemode, mutators) && A(ci->actortype, abilities)&(1<<A_A_REGEN))
                {
                    int total = ci->gethealth(gamemode, mutators), amt = G(regenhealth),
                        delay = ci->lastregen ? G(regentime) : G(regendelay);
                    if(smode) smode->regen(ci, total, amt, delay);
                    if(delay && ci->health != total)
                    {
                        int millis = gamemillis - (ci->lastregen ? ci->lastregen : ci->lastpain);
                        if(millis >= delay)
                        {
                            int low = 0;
                            if(ci->health > total)
                            {
                                amt = -G(regendecay);
                                total = ci->health;
                                low = ci->gethealth(gamemode, mutators);
                            }
                            int heal = clamp(ci->health+amt, low, total), eff = heal-ci->health;
                            if(eff)
                            {
                                ci->health = heal;
                                ci->lastregen = gamemillis;
                                ci->lastregenamt = eff;
                                sendf(-1, 1, "ri4", N_REGEN, ci->clientnum, ci->health, ci->lastregenamt);
                            }
                        }
                    }
                }
            }
            else if(ci->state == CS_WAITING)
            {
                int nospawn = 0;
                if(smode && !smode->canspawn(ci, false)) { nospawn++; }
                mutate(smuts, if(!mut->canspawn(ci, false)) { nospawn++; });

                if(!nospawn)
                {
                    if(ci->lastdeath) flushevents(ci, ci->lastdeath + DEATHMILLIS);
                    cleartimedevents(ci);
                    ci->state = CS_DEAD; // safety
                    ci->respawn(gamemillis);
                    sendspawn(ci);
                }
            }

            if(G(autospectate) && !m_duke(gamemode, mutators) && ci->state == CS_DEAD && ci->lastdeath && gamemillis - ci->lastdeath >= G(autospecdelay))
            {
                if(ci->actortype > A_PLAYER) waiting(ci, DROP_RESET);
                else spectate(ci, true);
            }
        }
    }

    // Steam couldn't vouch for a connecting client: refused when Steam is required, otherwise it joins without a Steam ID
    // returns false when the client was disconnected
    static bool steamfailed(clientinfo *ci, const char *msg)
    {
        ci->steamid[0] = '\0';
        ci->connectsteam = -1;
        if(cdpi::steam::serverauthmode() >= 2) { disconnect_client(ci->clientnum, DISC_AUTH); return false; }
        int disc = auth::allowconnect(ci);
        if(disc) { disconnect_client(ci->clientnum, disc); return false; }
        if(!ci->connectauth) connected(ci);
        srvmsgf(ci->clientnum, colourorange, "%s", msg); // after connecting, as nothing is sent to a client before then
        return true;
    }

    void serverupdate()
    {
        webapi::checkscores();
        webapi::checkpings();
        webapi::checkobjectives();
        webapi::checkstatus();
        loopv(clients) if(clients[i]->mapheld && !clienttransfers(clients[i]->clientnum, TRANSFER_MAP))
        {
            clientinfo *ci = clients[i];
            ci->mapheld = false;
            if(ci->wantsmap && !ci->gettingmap) getmap(ci); // unless the player has the map by now
        }
        loopvrev(connects) if(totalmillis - connects[i]->connectmillis >= G(connecttimeout))
        {
            clientinfo *ci = connects[i];
            if(ci->connectauth)
            { // auth might have stalled
                ci->connectauth = false;
                ci->authreq = ci->authname[0] = ci->handle[0] = '\0';

                srvmsgf(ci->clientnum, colourorange, "Unable to verify, authority request timed out");

                int disc = auth::allowconnect(ci);
                if(disc) disconnect_client(ci->clientnum, disc);
                else
                {
                    ci->connectmillis = totalmillis ? totalmillis : 1; // in case it doesn't work
                    if(ci->connectsteam <= 0) connected(ci);
                }
            }
            else if(ci->connectsteam > 0)
            { // Steam never answered
                if(ci->authsteam[0]) cdpi::steam::servercancelticket(ci->authsteam);
                steamfailed(ci, "Steam identity could not be confirmed in time");
            }
            else disconnect_client(ci->clientnum, DISC_TIMEOUT);
        }

        loopvrev(control) if(control[i].flag <= ipinfo::INTERNAL)
        {
            int timeout = controltimeout(control[i].type);
            if(timeout && totalmillis-control[i].time >= timeout) control.remove(i);
        }

        if(updatecontrols)
        {
            loopvrev(clients)
            {
                uint ip = getclientip(clients[i]->clientnum);
                if(ip && !haspriv(clients[i], G(banlock)) && checkcontrol(control, ipinfo::BAN, ip))
                {
                    disconnect_client(clients[i]->clientnum, DISC_IPBAN);
                    continue;
                }

                if(clients[i]->kicked)
                {
                    disconnect_client(clients[i]->clientnum, DISC_KICK);
                    continue;
                }
            }
            updatecontrols = false;
        }

        if(m_edit(gamemode)) checksnapshots();

        if(numclients())
        {
            if(servercheck(shutdownwait))
            {
                int waituntil = maxshutdownwait * (gs_playing(gamestate) ? 2000 : 1000);
                if(totalmillis >= shutdownwait + waituntil)
                {
                    srvoutf(3, colourred, "Waited \fs\fc%s\fS to shutdown, overriding and exiting..", timestr(totalmillis - shutdownwait, 4));
#ifdef STANDALONE
                    cleanupserver();
                    exit(EXIT_SUCCESS);
#else
                    quit();
#endif
                    return;
                }
            }

            if(gs_waiting(gamestate))
            {
                int numwait = 0, numgetmap = 0, numnotready = 0;
                loopv(clients)
                {
                    clientinfo *cs = clients[i];
                    if(cs->actortype > A_PLAYER) continue;
                    if(cs->wantsmap || cs->gettingmap) numgetmap++;
                    if(G(waitforplayers) == 2 && cs->state == CS_SPECTATOR) numwait++;
                    if(!cs->ready) numnotready++;
                }

                while(gamestate < G_S_PLAYING)
                {
                    bool retry = false;

                    switch(gamestate)
                    {
                        case G_S_WAITING: // start check
                        {
                            if(!G(waitforplayermaps))
                            {
                                setphase(G_S_READYING, G(waitforplayertime));
                                retry = true;

                                break;
                            }

                            if(!gamewaittime) setphase(G_S_WAITING, max(G(waitforplayerload), 500));

                            if(numnotready && timewait() >= totalmillis) break;

                            if(!m_edit(gamemode) && !hasmapdata())
                            {
                                if(mapsending < 0) getmap(NULL, true);

                                if(mapsending >= 0)
                                {
                                    srvoutgamelogf(4, colouryellow, "Please wait while the server downloads the map..");

                                    setphase(G_S_GETMAP, G(waitforplayermaps));
                                    retry = true;
                                    break;
                                }

                                setphase(G_S_READYING, G(waitforplayertime));
                                retry = true;

                                break;
                            }

                            setphase(G_S_SENDMAP, G(waitforplayermaps));
                            retry = true;

                            break;
                        }

                        case G_S_GETMAP: // waiting for server
                        {
                            if(!hasmapdata() && timewait() >= totalmillis) break;

                            if(numgetmap && hasmapdata())
                            {
                                srvoutgamelogf(4, colouryellow, "Please wait for \fs\fc%d\fS %s to download the map..", numgetmap, numgetmap != 1 ? "players" : "player");

                                setphase(G_S_SENDMAP, G(waitforplayermaps));
                                retry = true;

                                break;
                            }

                            setphase(G_S_READYING, G(waitforplayertime));
                            retry = true;

                            break;
                        }

                        case G_S_SENDMAP: // waiting for players
                        {
                            if(numgetmap && timewait() >= totalmillis && hasmapdata()) break;

                            setphase(G_S_READYING, G(waitforplayertime));
                            retry = true;

                            break;
                        }

                        case G_S_READYING: // waiting for ready
                        {
                            if((numwait || numnotready) && timewait() >= totalmillis) break;

                            if(!hasgameinfo)
                            {
                                clientinfo *best = NULL;
                                
                                if(mapvoter >= 0)
                                {
                                    clientinfo *cs = (clientinfo *)getinfo(mapvoter);
                                    if(cs->actortype == A_PLAYER && cs->name[0] && cs->online && !cs->wantsmap && cs->ready)
                                        best = cs;
                                }

                                if(!best) loopv(clients)
                                {
                                    clientinfo *cs = clients[i];
                                    if(cs->actortype > A_PLAYER || !cs->name[0] || !cs->online || cs->wantsmap || !cs->ready) continue;
                                    cs->updatetimeplayed();
                                    if(!best || cs->timeplayed > best->timeplayed) best = cs;
                                }

                                if(best)
                                {
                                    mapgameinfo = best->clientnum;
                                    srvoutf(4, colouryellow, "Requesting game information from %s..", colourname(best));
                                    sendf(best->clientnum, 1, "ri", N_GETGAMEINFO);

                                    setphase(G_S_GAMEINFO, G(waitforplayerinfo));
                                    retry = true;
                                }

                                break;
                            }

                            setphase(G_S_GAMEINFO, 0);
                            break;
                        }

                        case G_S_GAMEINFO:
                        {
                            if(!hasgameinfo)
                            {
                                if(timewait() >= totalmillis) break;

                                mapgameinfo = -2; // broadcast allowed
                                sendf(-1, 1, "ri", N_GETGAMEINFO);
                                srvoutf(4, colouryellow, "No game information response, broadcasting and moving on..");
                            }
                            else
                            {
                                srvoutf(4, colouryellow, "Game information received, starting..");
                                mapgameinfo = -1;
                            }

                            setphase(G_S_PLAYING, 0);
                            break;
                        }

                        default:
                            setphase(G_S_PLAYING, 0);
                            break;
                    }

                    if(!retry) break;
                }

                if(gamestate == G_S_PLAYING)
                {
                    if(m_team(gamemode, mutators)) doteambalance(true);

                    if(m_play(gamemode))
                    {
                        gamelog log(GAMELOG_EVENT);
                        log.addlist("args", "type", "match");
                        log.addlist("args", "action", "start");
                        log.addlist("args", "flags", GAMELOG_F_BROADCAST);
                        log.addlist("args", "millis", timeremaining);
                        log.addlist("args", "concol", colouryellow);
                        log.addlistf("args", "console", "Match start, FIGHT!");
                        log.push();
                    }

                    gametick = 0;
                }
            }

            if(canplay() && !paused) gamemillis += curtime;

            if(m_demo(gamemode)) readdemo();
            else if(canplay() && !paused)
            {
                processevents();
                checkents();
                checklimits();
                checkclients();
                if(smode) smode->update();
                mutate(smuts, mut->update());
            }

            if(gs_intermission(gamestate) && timewait() < totalmillis) startintermission(true); // wait then call for next map
            if(shouldcheckvotes) checkvotes();

            if(!m_demo(gamemode) && (!gametick || gametick > totalmillis || totalmillis - gametick >= 1000))
            {
                sendf(-1, 1, "ri5", N_TICK, gamestate, timeleft(), timeelapsed(), timewaitdelay());
                gametick = gametick > 0 && gametick < totalmillis ? totalmillis - ((totalmillis - gametick) % 1000) : totalmillis;
            }
        }
        else if(servercheck(shutdownwait))
        {
            srvoutf(4, colouryellow, "Server empty, shutting down as scheduled");
            #ifdef STANDALONE
            cleanupserver();
            exit(EXIT_SUCCESS);
            #else
            quit();
            #endif
            return;
        }
        else if(G(rotatecycle) && clocktime - lastrotatecycle >= G(rotatecycle) * 60) cleanup();

        aiman::checkai();
        auth::update();
    }

    int lastquerysort = 0;
    bool querysort(const clientinfo *a, const clientinfo *b)
    {
        if(a->points > b->points) return true;
        if(a->points < b->points) return false;
        return strcmp(a->name, b->name) < 0;
    }
    vector<clientinfo *> queryplayers;

    int clientconnect(int n, uint ip, bool local)
    {
        clientinfo *ci = (clientinfo *)getinfo(n);
        ci->clientnum = n;
        ci->connectmillis = totalmillis ? totalmillis : 1;
        ci->sessionid = (rnd(0x1000000)*((totalmillis%10000)+1))&0xFFFFFF;
        ci->local = local;
        connects.add(ci);
        conoutf(colourwhite, "%s peer connection attempt from %s [%d]", ci->local ? "Local" : "Remote", gethostip(ci->clientnum), ci->clientnum);
        if(!local && (m_local(gamemode) || servertype <= 0)) return DISC_PRIVATE;
        sendservinit(ci);
        return DISC_NONE;
    }

    void clientdisconnect(int n, bool local, int reason)
    {
        clientinfo *ci = (clientinfo *)getinfo(n);
        if(!ci) return; // the slot was already emptied by an earlier disconnect
        bool complete = !numclients(n);
        if(local && m_demo(gamemode)) enddemoplayback();
        if(ci->steamid[0]) cdpi::steam::servercancelticket(ci->steamid);

        if(ci->connected)
        {
            webapi::leave(ci, reason); // while they still have their team, account and privilege
            if(reason != DISC_SHUTDOWN)
            {
                aiman::removeai(ci, complete);

                if(!complete) swapteam(ci, ci->team);

                loopv(clients) if(clients[i] != ci)
                {
                    loopvk(clients[i]->fraglog) if(clients[i]->fraglog[k] == ci->clientnum)
                        clients[i]->fraglog.remove(k--);
                    
                    if(clients[i]->lasthacker == ci->clientnum) clients[i]->lasthacker = -1;
                }
                if(ci->privilege) auth::setprivilege(ci, -1);

                if(smode) smode->leavegame(ci, true);
                mutate(smuts, mut->leavegame(ci, true));

                savescore(ci);
            }

            sendf(-1, 1, "ri3", N_DISCONNECT, n, reason);

            ci->connected = false;
            if(ci->name[0])
            {
                int amt = numclients(ci->clientnum);
                relayf(2, colourorange, "%s has left the game (%s, %d %s)", colourname(ci), reason >= 0 ? disc_reasons[reason] : "normal", amt, amt != 1 ? "players" : "player");
            }

            clients.removeobj(ci);
            queryplayers.removeobj(ci);
        }
        else connects.removeobj(ci);

        if(complete) cleanup();
        else shouldcheckvotes = true;

        if(m_edit(gamemode)) snapshotleft(n);
        else if(n == mapsending) resetmapdata(true);
        if(n == mapgameinfo) mapgameinfo = -1;
        if(n == mapvoter) mapvoter = -1;
    }

    void clientsteamticket(const char *id, bool result)
    {
        loopv(connects) if(connects[i]->clientnum >= 0)
        {
            clientinfo *ci = connects[i];
            if(ci->connectsteam <= 0 || strcmp(ci->authsteam, id)) continue;
            if(!result)
            {
                cdpi::steam::servercancelticket(id);
                defformatstring(msg, "Steam identity could not be confirmed (%s)", id);
                steamfailed(ci, msg);
                return;
            }
            ci->connectsteam = -1;
            copystring(ci->steamid, id);
            int disc = auth::allowconnect(ci);
            if(disc) { disconnect_client(ci->clientnum, disc); return; }
            if(!ci->connectauth) connected(ci);
            srvmsgf(ci->clientnum, colourgreen, "Steam identity confirmed (%s)", ci->steamid);
            return;
        }
    }

    void queryreply(ucharbuf &req, ucharbuf &p)
    {
        if(!getint(req)) return;
        if(req.remaining() && getint(req) == -1)
        {
            sendqueryreply(p); // only a ping, the rest is in the Server list; older servers ignore the marker and send it all
            return;
        }

        if(!lastquerysort || totalmillis-lastquerysort >= G(queryinterval))
        {
            queryplayers.setsize(0);
            loopv(clients) if(clients[i]->clientnum >= 0 && clients[i]->name[0] && clients[i]->actortype == A_PLAYER) queryplayers.add(clients[i]);
            queryplayers.sort(querysort);
            lastquerysort = totalmillis ? totalmillis : 1;
        }

        putint(p, queryplayers.length());
        putint(p, 17); // number of attrs following
        putint(p, VERSION_GAME); // 1
        putint(p, gamemode); // 2
        putint(p, mutators); // 3
        putint(p, timeremaining / 1000); // 4
        putint(p, maxslots()); // 5
        putint(p, serverpass[0] || G(connectlock) ? MASTERMODE_PASSWORD : (m_local(gamemode) ? MASTERMODE_PRIVATE : mastermode)); // 6
        putint(p, numgamevars); // 7
        putint(p, numgamemods); // 8
        putint(p, versionmajor); // 9
        putint(p, versionminor); // 10
        putint(p, versionpatch); // 11
        putint(p, versionplatform); // 12
        putint(p, versionarch); // 13
        putint(p, gamestate); // 14
        putint(p, timeleft()); // 15
        putint(p, G(aiskill)); // 16
        putint(p, G(aibots)); // 17
        sendstring(smapname, p);

        if(*G(serverdesc)) sendstring(limitstring(G(serverdesc), MAXSDESCLEN+1), p);
        else
        {
            #ifdef STANDALONE
            sendstring("", p);
            #else
            const char *cname = client::getname();
            if(!cname || !cname[0]) cname = "";
            sendstring(cname, p);
            #endif
        }
        sendstring(versionbranch, p);

        if(!queryplayers.empty())
        {
            loopv(queryplayers) sendstring(colourname(queryplayers[i], NULL, true), p);
            loopv(queryplayers) sendstring(queryplayers[i]->handle, p);
        }

        sendqueryreply(p);
    }

    int receivefile(int sender, uchar *data, int len)
    {
        clientinfo *ci = (clientinfo *)getinfo(sender);
        ucharbuf p(data, len);
        int type = getint(p), n = getint(p), crc = getint(p);
        data += p.length();
        len -= p.length();

        if(type != N_SENDMAPFILE) return -1;
        if(n < 0 || n >= SENDMAP_MAX) return -1;
        if(mapsending != -2 && ci->clientnum != mapsending) return -1;
        if(mapdata[n]) DELETEP(mapdata[n]);
        if(!len) return n; // zero len is no file

        defformatstring(fname, "backups/tempfile.%s", sendmaptypes[n]);
        mapdata[n] = opentempfile(fname, "w+b");
        if(!mapdata[n])
        {
            srvmsggamelogf(-1, colourred, "Failed to open temporary file for map");
            return n;
        }

        mapdata[n]->write(data, len);

        if(n == SENDMAP_MPZ)
        {
            if(mapsending == -2) mapsending = sender;
            smapcrc = crcstream(mapdata[n]);
            if(crc != smapcrc)
            {
                if(m_edit(gamemode)) ci->clientcrc = smapcrc;
                else srvmsgf(-1, colourred, "Warning: new crc 0x%.8x doesn't match client 0x%.8x [0x%.8x]", smapcrc, crc, ci->clientcrc);
            }
        }

        return n;
    }

    static struct msgfilter
    {
        uchar msgmask[NUMMSG];

        msgfilter(int msg, ...)
        {
            memset(msgmask, 0, sizeof(msgmask));
            va_list msgs;
            va_start(msgs, msg);
            for(uchar val = 1; msg < NUMMSG; msg = va_arg(msgs, int))
            {
                if(msg < 0) val = uchar(-msg);
                else msgmask[msg] = val;
            }
            va_end(msgs);
        }

        uchar operator[](int msg) const { return msg >= 0 && msg < NUMMSG ? msgmask[msg] : 0; }
    } msgfilter(
        -1, N_CONNECT, N_SERVERINIT, N_WELCOME, N_CLIENTINIT,N_GAMELOG, N_DISCONNECT,
            N_DIED, N_POINTS,
            N_DAMAGE, N_BURNRES, N_BLEEDRES, N_SHOCKRES, N_CORRODERES,
            N_SHOTFX, N_LOADOUT, N_SPAWNSTATE, N_WEAPAMMO,
            N_PONG, N_TICK, N_ITEMACC, N_SERVMSG, N_GAMESERVINFO, N_ATTRMAP,
            N_MAPCHANGE, N_ITEMSPAWN,
            N_SENDMAP, N_FAILMAP, N_SNAPSHOTDATA,
            N_CURRENTPRIV, N_WAITING,
            N_INFOAFFIN,
            N_SCOREAFFIN, N_SCORE,
            N_SENDDEMOLIST, N_SENDDEMO, N_DEMOREADY, N_DEMOPLAYBACK,
            N_CLIENT, N_REGEN, N_INITAI,
            N_AUTHCHAL, N_QUEUEPOS, N_STEAMCHAL, N_CONTROLS, N_BRIDGETEXT,
        -2, N_REMIP, N_CLIPBOARD, N_NEWMAP, N_SHRINKMAP, N_COMPACTVSLOTS, N_FIXINSIDEFACES, N_PRUNEBLENDMAP,
        -3, N_EDITENT, N_EDITLINK, N_EDITVAR, N_EDITF, N_EDITT, N_EDITM, N_FLIP,
            N_COPY, N_PASTE, N_ROTATE, N_REPLACE, N_DELCUBE,
            N_CALCLIGHT, N_EDITVSLOT, N_UNDO, N_REDO, N_EDITBLEND, N_EDITPAINT, N_EDITBLOCK,
        -4, N_POS, N_DESTROY, N_STICKY, N_SPAWN, NUMMSG
    ), connectfilter(
        -1, N_CONNECT,
        -2, N_AUTHANS, N_STEAMANS, N_STEAMFAIL,
        -3, N_PING, NUMMSG
    );

    int checktype(int type, clientinfo *ci)
    {
        if(ci)
        {
            if(!ci->connected) switch(connectfilter[type])
            {
                // allow only before authconnect
                case 1: return !ci->connectauth && !ci->connectsteam ? type : -1;
                // allow only during authconnect
                case 2: return ci->connectauth || ci->connectsteam > 0 ? type : -1;
                // always allow
                case 3: return type;
                // never allow
                default: return -1;
            }
            if(ci->local) return type;
        }
        switch(msgfilter[type])
        {
            // server-only messages
            case 1: return ci ? -1 : type;
            // only allowed in coop-edit
            case 2: if(m_edit(gamemode) && ci && ci->state == CS_EDITING) break; return -1;
            // only allowed in coop-edit, no overflow check
            case 3: return m_edit(gamemode) && ci && ci->state == CS_EDITING ? type : -1;
            // no overflow check
            case 4: return type;
        }
        if(ci && !haspriv(ci, G(overflowlock)) && ++ci->overflow >= G(overflowsize)) return -2;
        return type;
    }

    #define WORLDSTATEMILLIS 40 // how often the server sends a world update

    struct worldstate
    {
        int uses, len;
        uchar *data;

        worldstate() : uses(0), len(0), data(NULL) {}

        void setup(int n) { len = n; data = new uchar[n]; }
        void cleanup() { DELETEA(data); len = 0; }
        bool contains(const uchar *p) const { return p >= data && p < &data[len]; }
    };
    vector<worldstate> worldstates;
    bool reliablemessages = false;

    void cleanworldstate(ENetPacket *packet)
    {
        loopv(worldstates)
        {
            worldstate &ws = worldstates[i];
            if(!ws.contains(packet->data)) continue;
            ws.uses--;
            if(ws.uses <= 0)
            {
                ws.cleanup();
                worldstates.removeunordered(i);
            }
            break;
        }
    }

    static void sendpositions(worldstate &ws, ucharbuf &wsbuf)
    {
        if(wsbuf.empty()) return;
        int wslen = wsbuf.length();
        recordpacket(0, wsbuf.buf, wslen);
        wsbuf.put(wsbuf.buf, wslen);
        loopv(clients)
        {
            clientinfo &ci = *clients[i];
            if(ci.actortype != A_PLAYER) continue;
            uchar *data = wsbuf.buf;
            int size = wslen;
            if(ci.wsdata >= wsbuf.buf) { data = ci.wsdata + ci.wslen; size -= ci.wslen; }
            if(size <= 0) continue;
            ENetPacket *packet = enet_packet_create(data, size, ENET_PACKET_FLAG_NO_ALLOCATE);
            sendpacket(ci.clientnum, 0, packet);
            if(packet->referenceCount) { ws.uses++; packet->freeCallback = cleanworldstate; }
            else enet_packet_destroy(packet);
        }
        wsbuf.offset(wsbuf.length());
    }

    static inline void addposition(worldstate &ws, ucharbuf &wsbuf, int mtu, clientinfo &bi, clientinfo &ci)
    {
        if(bi.position.empty()) return;
        if(wsbuf.length() + bi.position.length() > mtu) sendpositions(ws, wsbuf);
        int offset = wsbuf.length();
        wsbuf.put(bi.position.getbuf(), bi.position.length());
        bi.position.setsize(0);
        int len = wsbuf.length() - offset;
        if(ci.wsdata < wsbuf.buf) { ci.wsdata = &wsbuf.buf[offset]; ci.wslen = len; }
        else ci.wslen += len;
    }

    // Keeps a player's messages while they wait on a snapshot, so each edit reaches them exactly once: the map source's
    // messages before its marker are swapped for the ones among them that aren't edits, as its edits are in the snapshot.
    static void holdmessages(clientinfo &ci, uchar *buf, int wslen, uchar *data, int size)
    {
        clientinfo *src = ci.mapmarked ? NULL : (clientinfo *)getinfo(ci.mapsource);
        if(src && src->wsdata >= buf && src->wsdata < buf + wslen)
        {
            int start = data - buf, skip = src->wsdata - buf;
            if(skip < start) skip += wslen;
            if(skip < start + size)
            {
                int rest = start + size - (skip + src->wslen);
                if(skip > start) addreplay(&ci, data, skip - start);
                if(src->wskept.length())
                {
                    uchar header[16];
                    ucharbuf h(header, sizeof(header));
                    putint(h, N_CLIENT);
                    putint(h, src->clientnum);
                    putuint(h, src->wskept.length());
                    addreplay(&ci, header, h.length());
                    addreplay(&ci, src->wskept.getbuf(), src->wskept.length());
                }
                if(rest > 0) addreplay(&ci, buf + skip + src->wslen, rest);
                checkreplay(&ci);
                return;
            }
        }
        addreplay(&ci, data, size);
        checkreplay(&ci);
    }

    static void sendmessages(worldstate &ws, ucharbuf &wsbuf)
    {
        if(wsbuf.empty()) return;
        int wslen = wsbuf.length();
        recordpacket(1, wsbuf.buf, wslen);
        wsbuf.put(wsbuf.buf, wslen);
        loopv(clients)
        {
            clientinfo &ci = *clients[i];
            if(ci.actortype != A_PLAYER) continue;
            uchar *data = wsbuf.buf;
            int size = wslen;
            if(ci.wsdata >= wsbuf.buf) { data = ci.wsdata + ci.wslen; size -= ci.wslen; }
            if(size <= 0) continue;
            if(ci.mapsnap && ci.online)
            {
                holdmessages(ci, wsbuf.buf, wslen, data, size);
                continue;
            }
            ENetPacket *packet = enet_packet_create(data, size, (reliablemessages ? ENET_PACKET_FLAG_RELIABLE : 0) | ENET_PACKET_FLAG_NO_ALLOCATE);
            sendpacket(ci.clientnum, 1, packet);
            if(packet->referenceCount) { ws.uses++; packet->freeCallback = cleanworldstate; }
            else enet_packet_destroy(packet);
        }
        wsbuf.offset(wsbuf.length());
    }

    static inline void addmessages(worldstate &ws, ucharbuf &wsbuf, int mtu, clientinfo &bi, clientinfo &ci)
    {
        if(bi.messages.empty()) return;
        if(wsbuf.length() + 10 + bi.messages.length() > mtu) sendmessages(ws, wsbuf);
        int offset = wsbuf.length();
        putint(wsbuf, N_CLIENT);
        putint(wsbuf, bi.clientnum);
        putuint(wsbuf, bi.messages.length());
        wsbuf.put(bi.messages.getbuf(), bi.messages.length());
        bi.messages.setsize(0);
        bi.wskept.move(bi.keptmessages);
        int len = wsbuf.length() - offset;
        if(ci.wsdata < wsbuf.buf) { ci.wsdata = &wsbuf.buf[offset]; ci.wslen = len; }
        else ci.wslen += len;
    }

    // takes an edit's cost (see editselcost) from the client's allowance of editcost a second, saved up to editburst's worth;
    // false when that leaves it short, to kick them
    bool chargeedit(clientinfo *ci, int64_t cost)
    {
        int64_t rate = editcostrate();
        if(!rate || ci->local || haspriv(ci, G(overflowlock))) return true;
        int64_t burst = rate * max(G(editburst), 1000) / 1000;
        if(!ci->lastedit) ci->editallowance = burst;
        else ci->editallowance = min(ci->editallowance + int64_t(totalmillis - ci->lastedit) * rate / 1000, burst);
        ci->lastedit = totalmillis ? totalmillis : 1;
        ci->editallowance -= cost;
        return ci->editallowance >= 0;
    }

    // the cost of a packed edit a client sent, which must hold what it claims (see checkpackededit): 0 if it doesn't, to
    // drop it, or -1 when the client can't afford it, to kick them; one that doesn't is still charged for what it claimed
    // to unpack, as the inflating is done either way
    int64_t packededit(clientinfo *ci, int type, const uchar *buf, int packlen, int unpacklen)
    {
        int kind = type == N_CLIPBOARD ? PACKEDIT_COPY : (type == N_EDITPAINT ? PACKEDIT_PAINT : PACKEDIT_UNDO);
        int len = uncompressedit(buf, packlen, unpacklen, kind);
        if(len < 0)
        {
            conoutf(colouryellow, "[edit error] from: %d, msg: %d, an edit that isn't a valid one", ci->clientnum, type);
            return chargeedit(ci, editpackedcost(clamp(unpacklen, 0, PACKEDIT_MAXLEN))) ? 0 : -1;
        }
        int64_t cost = editpackedcost(len);
        return chargeedit(ci, cost) ? cost : -1;
    }

    // the cost of any other map edit, read ahead of the message without taking it from p (see editselcost)
    int64_t editcostof(clientinfo *ci, int type, ucharbuf p)
    {
        switch(type)
        {
            case N_EDITF: case N_EDITT: case N_EDITM: case N_FLIP: case N_COPY: case N_ROTATE: case N_REPLACE: case N_DELCUBE: case N_EDITVSLOT:
            {
                int args[16]; // the selection's origin, size, grid, orientation, corners, then the edit's own
                loopi(16) args[i] = getint(p);
                // replacing a texture everywhere goes over the whole map
                int64_t cost = type == N_REPLACE && args[15] <= 0 ? editmapcost() : editselcost(args[3], args[4], args[5], args[6], type == N_FLIP || type == N_COPY || type == N_ROTATE);
                if(type == N_COPY) ci->copycost = cost;
                return cost;
            }
            case N_PASTE: return max(ci->copycost, int64_t(1));
            case N_CALCLIGHT: case N_REMIP: case N_NEWMAP: case N_SHRINKMAP: case N_COMPACTVSLOTS: case N_FIXINSIDEFACES: case N_PRUNEBLENDMAP:
                return editmapcost();
            case N_EDITBLEND:
            {
                int args[BLENDEDIT_ARGS];
                loopi(BLENDEDIT_ARGS) args[i] = getint(p);
                return editblendcost(args);
            }
            case N_EDITENT: case N_EDITLINK: return EDITCOST_ENT;
            case N_EDITVAR: return EDITCOST_VAR;
            default: return 0;
        }
    }

    bool buildworldstate(bool elapsed)
    {
        int wsmax = 0;
        // each update gives a client overflowsize more messages, and what it leaves unused is saved up to overflowburst's worth
        int64_t saved = clamp(int64_t(G(overflowburst)) * G(overflowsize) / WORLDSTATEMILLIS - G(overflowsize), int64_t(0), int64_t(VAR_MAX));
        loopv(clients)
        {
            clientinfo &ci = *clients[i];
            if(elapsed) ci.overflow = int(max(int64_t(ci.overflow) - G(overflowsize), -saved));
            ci.wsdata = NULL;
            ci.wskept.setsize(0);
            wsmax += ci.position.length();
            if(ci.messages.length()) wsmax += 10 + ci.messages.length();
        }
        if(wsmax <= 0) return false;
        worldstate &ws = worldstates.add();
        ws.setup(2*wsmax);
        int mtu = getservermtu() - 100;
        if(mtu <= 0) mtu = ws.len;
        ucharbuf wsbuf(ws.data, ws.len);
        loopv(clients)
        {
            clientinfo &ci = *clients[i];
            if(ci.actortype != A_PLAYER) continue;
            addposition(ws, wsbuf, mtu, ci, ci);
            loopvj(ci.bots) addposition(ws, wsbuf, mtu, *ci.bots[j], ci);
        }
        sendpositions(ws, wsbuf);
        loopv(clients)
        {
            clientinfo &ci = *clients[i];
            if(ci.actortype != A_PLAYER) continue;
            addmessages(ws, wsbuf, mtu, ci, ci);
            loopvj(ci.bots) addmessages(ws, wsbuf, mtu, *ci.bots[j], ci);
        }
        sendmessages(ws, wsbuf);
        if(ws.uses) return true;
        ws.cleanup();
        worldstates.drop();
        return false;
    }

    bool sendpackets(bool force)
    {
        if(clients.empty() || (!hasnonlocalclients() && !demorecord)) return false;
        enet_uint32 millis = enet_time_get()-lastsend;
        if(millis < WORLDSTATEMILLIS && !force) return false;
        bool flush = buildworldstate(millis >= WORLDSTATEMILLIS); // one forced early doesn't give clients more messages
        if(!force) reliablemessages = false; // one that is forced may come part way through a packet, the rest of which has to arrive too
        lastsend += millis - (millis%WORLDSTATEMILLIS);
        return flush;
    }

    void sendclipboard(clientinfo *ci)
    {
        if(!ci->lastclipboard || !ci->clipboard) return;
        bool flushed = false;
        loopv(clients)
        {
            clientinfo &e = *clients[i];
            if(e.clientnum != ci->clientnum && e.actortype == A_PLAYER && e.needclipboard < ci->lastclipboard)
            {
                if(!flushed) { flushserver(true); flushed = true; }
                sendpacket(e.clientnum, 1, ci->clipboard);
                e.needclipboard = ci->lastclipboard;
            }
        }
    }

    void connected(clientinfo *ci)
    {
        if(ci->connected) return;
        if(!m_demo(gamemode) && !numclients() && demonextmatch) setupdemorecord();

        connects.removeobj(ci);
        clients.add(ci);

        ci->connected = true;
        webapi::join(ci);
        ci->needclipboard = 0;
        ci->lasttimeplayed = totalmillis ? totalmillis : 1;

        if(ci->handle[0]) // kick old logins
        {
            loopvrev(clients) if(clients[i] != ci && clients[i]->handle[0] && !strcmp(clients[i]->handle, ci->handle))
                disconnect_client(clients[i]->clientnum, DISC_AUTH);
        }
        if(ci->steamid[0])
        {
            loopvrev(clients) if(clients[i] != ci && clients[i]->steamid[0] && !strcmp(clients[i]->steamid, ci->steamid))
                disconnect_client(clients[i]->clientnum, DISC_AUTH);
        }
        sendwelcome(ci);
        if(restorescore(ci)) sendresume(ci);
        sendinitclient(ci);
        int amt = numclients();
        if((ci->privilege&PRIV_TYPE) > PRIV_NONE)
        {
            if(ci->handle[0]) relayf(2, colourgreen, "%s has joined the game (\fs\fy%s\fS: \fs\fc%s\fS) [%d.%d.%d-%s%d-%s] (%d %s)", colourname(ci), privname(ci->privilege), ci->handle, ci->version.major, ci->version.minor, ci->version.patch, plat_name(ci->version.platform), ci->version.arch, ci->version.branch, amt, amt != 1 ? "players" : "player");
            else relayf(2, colourgreen, "%s has joined the game (\fs\fy%s\fS) [%d.%d.%d-%s%d-%s] (%d %s)", colourname(ci), privname(ci->privilege), ci->version.major, ci->version.minor, ci->version.patch, plat_name(ci->version.platform), ci->version.arch, ci->version.branch, amt, amt != 1 ? "players" : "player");
        }
        else relayf(2, colourgreen, "%s has joined the game [%d.%d.%d-%s%d-%s] (%d %s)", colourname(ci), ci->version.major, ci->version.minor, ci->version.patch, plat_name(ci->version.platform), ci->version.arch, ci->version.branch, amt, amt != 1 ? "players" : "player");

        if(m_demo(gamemode)) setupdemoplayback();
    }

    void parsepacket(int sender, int chan, packetbuf &p)     // has to parse exactly each byte of the packet
    {
        if(sender < 0 || p.packet->flags&ENET_PACKET_FLAG_UNSEQUENCED || chan > 2) return;
        char text[MAXTRANS];
        int type = -1, prevtype = -1;
        clientinfo *ci = sender >= 0 ? (clientinfo *)getinfo(sender) : NULL;
        if(ci && !ci->connected)
        {
            if(chan == 0) return;
            else if(chan != 1)
            {
                conoutf(colouryellow, "[msg error] from: %d, chan: %d while connecting", sender, chan);
                disconnect_client(sender, DISC_MSGERR);
                return;
            }
            else while(!ci->connected && p.length() < p.maxlen) // anything after the connect is dropped
            {
                int curtype = getint(p);
                prevtype = type;
                switch(type = checktype(curtype, ci))
                {
                    case N_CONNECT:
                    {
                        getstring(text, p);
                        stringz(namestr);
                        filterstring(namestr, text, true, true, true, true, true, MAXNAMELEN);
                        if(!*namestr) copystring(namestr, "unnamed");
                        copystring(ci->name, namestr, MAXNAMELEN+1);
                        loopk(2) ci->colours[k] = max(getint(p), 0);
                        ci->model = clientinfo::cleanmodel(max(getint(p), 0));
                        getstring(text, p);
                        ci->setvanity(text);
                        getstring(text, p);
                        ci->setmixer(text);
                        
                        int maxlen = min(getint(p), int(W_LOADOUT));
                        ci->loadweap.shrink(0);
                        loopk(maxlen) ci->loadweap.add(getint(p));
                        
                        maxlen = min(getint(p), int(W_LOADOUT));
                        ci->randweap.shrink(0);
                        loopk(maxlen) ci->randweap.add(getint(p));

                        stringz(password);
                        stringz(authname);
                        getstring(password, p);
                        getstring(text, p);
                        filterstring(authname, text, true, true, true, true, false, 100);

                        ci->version.get(p);

                        int disc = auth::allowconnect(ci, authname, password);
                        if(disc)
                        {
                            disconnect_client(sender, disc);
                            return;
                        }

                        if(!ci->connectauth && ci->connectsteam <= 0) connected(ci);

                        break;
                    }

                    case N_AUTHANS:
                    {
                        uint id = (uint)getint(p);
                        getstring(text, p);
                        if(ci->authreq && !auth::answerchallenge(ci, id, text)) auth::authfailed(ci);
                        break;
                    }

                    case N_STEAMANS:
                    {
                        getstring(text, p);
                        uint tokenlen = getuint(p);
                        if(tokenlen > uint(p.remaining())) { p.forceoverread(); return; } // the ticket is longer than what was sent
                        const uchar *token = p.subbuf(tokenlen).buf;
                        if(!tokenlen || tokenlen > (1<<16) || ci->connectsteam <= 0) break;
                        if(cdpi::steam::serverparseticket(text, token, tokenlen)) copystring(ci->authsteam, text);
                        else if(!steamfailed(ci, "Steam identity could not be verified!")) return;
                        break;
                    }

                    case N_STEAMFAIL:
                    {
                        if(ci->connectsteam <= 0) break;
                        if(!steamfailed(ci, "Steam identity could not be verified!")) return;
                        break;
                    }

                    case N_PING:
                        getint(p);
                        break;

                    default:
                        conoutf(colouryellow, "[msg error] from: %d, cur: %d, msg: %d, prev: %d", sender, curtype, type, prevtype);
                        disconnect_client(sender, DISC_MSGERR);
                        return;
                }
            }
            return;
        }
        else if(chan == 2)
        {
            if(m_edit(gamemode) && receivesnapshot((clientinfo *)getinfo(sender), p)) return;
            int ret = receivefile(sender, p.buf, p.maxlen);
            if(ret == SENDMAP_ALL)
            {
                clientinfo *cs = (clientinfo *)getinfo(mapsending);
                if(hasmapdata())
                {
                    if(cs && !hasgameinfo && !gs_waiting(gamestate)) sendf(cs->clientnum, 1, "ri", N_GETGAMEINFO);
                    mapsending = -1;
                    sendf(-1, 1, "ri", N_SENDMAP);
                    loopv(clients)
                    {
                        clientinfo *cs = clients[i];
                        if(cs->actortype > A_PLAYER || !cs->online || !cs->name[0] || !cs->ready) continue;
                        if(cs->wantsmap || crclocked(cs, true)) getmap(cs);
                    }
                    if(m_edit(gamemode)) resetmapdata();
                }
                else
                {
                    if(cs) cs->wantsmap = true;
                    resetmapdata(true);
                }
            }
            return;
        }
        if(p.packet->flags&ENET_PACKET_FLAG_RELIABLE) reliablemessages = true;
        #define QUEUE_MSG { if(ci && (!ci->local || demorecord || hasnonlocalclients())) while(curmsg < p.length()) ci->messages.add(p.buf[curmsg++]); }
        #define QUEUE_BUF(body) { \
            if(ci && (!ci->local || demorecord || hasnonlocalclients())) \
            { \
                curmsg = p.length(); \
                { body; } \
            } \
        }
        #define QUEUE_INT(n) QUEUE_BUF(putint(ci->messages, n))
        #define QUEUE_UINT(n) QUEUE_BUF(putuint(ci->messages, n))
        #define QUEUE_FLT(n) QUEUE_BUF(putfloat(ci->messages, n))
        #define QUEUE_STR(text) QUEUE_BUF(sendstring(text, ci->messages))

        bool keep = ci && keepsmessages(ci);
        int curmsg, keptfrom = ci ? ci->messages.length() : 0;
        bool acceptedgameinfo = false; // affinities are only taken from the packet carrying the accepted game info
        while((curmsg = p.length()) < p.maxlen)
        {
            if(keep) keptfrom = keepmessage(ci, type, keptfrom);
            int curtype = getint(p);
            prevtype = type;
            type = checktype(curtype, ci);
            if(type >= 0 && ci)
            {
                int64_t cost = editcostof(ci, type, p);
                if(cost > 0 && !chargeedit(ci, cost)) type = -2;
            }
            switch(type)
            {
                case N_POS:
                {
                    int lcn = getuint(p);
                    if(lcn < 0)
                    {
                        disconnect_client(sender, DISC_CN);
                        return;
                    }

                    bool havecn = true;
                    clientinfo *cp = (clientinfo *)getinfo(lcn);
                    if(!hasclient(cp, ci)) havecn = false;
                    getuint(p);
                    getuint(p);
                    uint flags = getuint(p);
                    vec pos, floorpos, vel, falling;
                    float yaw, pitch, roll;
                    loopk(3)
                    {
                        int n = p.get();
                        n |= p.get()<<8;
                        if(flags&(1<<k))
                        {
                            n |= p.get()<<16;
                            if(n&0x800000) n |= ~0U<<24;
                        }
                        pos[k] = n/DMF;
                    }
                    loopk(3)
                    {
                        int n = p.get();
                        n |= p.get()<<8;
                        if(flags&(1<<(k+3)))
                        {
                            n |= p.get()<<16;
                            if(n&0x800000) n |= ~0U<<24;
                        }
                        floorpos[k] = n/DMF;
                    }
                    if(flags&(1<<12))
                    {
                        getuint(p);
                        loopk(3)
                        {
                            int n = p.get();
                            n |= p.get()<<8;
                            if(flags&(1<<(k+13)))
                            {
                                n |= p.get()<<16;
                                if(n&0x800000) n |= ~0U<<24;
                            }
                        }
                    }
                    int dir = p.get();
                    dir |= p.get()<<8;
                    yaw = dir%360;
                    pitch = clamp(dir/360, 0, 180)-90;
                    roll = clamp(int(p.get()), 0, 180)-90;
                    int mag = p.get();
                    if(flags&(1<<6)) mag |= p.get()<<8;
                    dir = p.get();
                    dir |= p.get()<<8;
                    vecfromyawpitch(dir%360, clamp(dir/360, 0, 180)-90, 1, 0, vel);
                    vel.mul(mag/DVELF);
                    if(flags&(1<<7))
                    {
                        mag = p.get();
                        if(flags&(1<<8)) mag |= p.get()<<8;
                        if(flags&(1<<9))
                        {
                            dir = p.get();
                            dir |= p.get()<<8;
                            vecfromyawpitch(dir%360, clamp(dir/360, 0, 180)-90, 1, 0, falling);
                        }
                        else falling = vec(0, 0, -1);
                        falling.mul(mag/DVELF);
                    }
                    else falling = vec(0, 0, 0);
                    if(havecn)
                    {
                        vec oldpos = cp->o;
                        cp->o = pos;
                        if(cp->actortype == A_JANITOR && cp->state == CS_ALIVE && cp->homepos.x < 0) cp->homepos = pos;
                        cp->floorpos = floorpos;
                        cp->vel = vel;
                        cp->falling = falling;
                        cp->yaw = yaw;
                        cp->pitch = pitch;
                        cp->roll = roll;
                        if((!ci->local || demorecord || hasnonlocalclients()) && (cp->state == CS_ALIVE || cp->state == CS_EDITING))
                        {
                            cp->position.setsize(0);
                            while(curmsg < p.length()) cp->position.add(p.buf[curmsg++]);
                        }
                        if(cp->state == CS_ALIVE)
                        {
                            if(smode) smode->moved(cp, oldpos, cp->o);
                            mutate(smuts, mut->moved(cp, oldpos, cp->o));
                        }
                    }
                    break;
                }

                case N_SPHY:
                {
                    int lcn = getint(p), idx = getint(p);
                    clientinfo *cp = (clientinfo *)getinfo(lcn);
                    bool proceed = hasclient(cp, ci), qmsg = false;
                    switch(idx)
                    {
                        case SPHY_MATERIAL:
                        {
                            int inmaterial = getint(p);
                            float submerged = getfloat(p);
                            if(!proceed || cp->state != CS_ALIVE) break;

                            cp->inmaterial = inmaterial;
                            cp->submerged = submerged;

                            if((cp->inmaterial&MATF_VOLUME) == MAT_WATER && cp->burnfunc(gamemillis, ci->burntime) && cp->submerged >= WATERPHYS(extinguish, cp->inmaterial))
                            {
                                cp->lastres[W_R_BURN] = cp->lastrestime[W_R_BURN] = 0;
                                sendf(-1, 1, "ri3", N_SPHY, cp->clientnum, SPHY_EXTINGUISH);
                            }

                            if(cp->inmaterial&MAT_DEATH)
                            {
                                suicideevent ev;
                                ev.flags = HIT_MATERIAL;
                                ev.material = cp->inmaterial;
                                ev.process(cp); // process death immediately
                            }

                            break; // does not get sent to clients
                        }
                        case SPHY_PRIZE:
                        {
                            if(!proceed || cp->actortype != A_JANITOR || cp->state != CS_ALIVE) break;
                            setprize(cp, G(janitorprize));
                            break;
                        }
                        case SPHY_FULL:
                        {
                            if(!proceed || cp->actortype != A_JANITOR || cp->state != CS_ALIVE || cp->isfull) break;
                            cp->isfull = true;
                            sendf(-1, 1, "ri3", N_SPHY, cp->clientnum, SPHY_FULL);
                            break;
                        }
                        case SPHY_ARM:
                        {
                            if(!proceed || cp->state != CS_ALIVE || cp->lastarm || !(A(cp->actortype, abilities)&(1<<A_A_KAMIKAZE))) break;
                            if(A(cp->actortype, fuse) <= 0)
                            {
                                suicideevent ev;
                                ev.flags = 0;
                                ev.material = cp->inmaterial;
                                ev.process(cp); // no fuse, explode at once
                                break;
                            }
                            cp->lastarm = max(gamemillis, 1);
                            sendf(-1, 1, "ri3", N_SPHY, cp->clientnum, SPHY_ARM);
                            break;
                        }
                        case SPHY_DROPKICK:
                        {
                            int phase = getint(p);
                            if(!proceed || cp->state != CS_ALIVE || !(A(cp->actortype, abilities)&(1<<A_A_DROPKICK)) || phase < 0 || phase >= DROPKICK_MAX) break;
                            cp->dropkick = phase;
                            qmsg = true;
                            break;
                        }
                        case SPHY_WALLRUN: case SPHY_LOCK: case SPHY_SPOT: getint(p); // eat the data
                        default:
                        {
                            if(!proceed || cp->state != CS_ALIVE || idx < 0 || idx >= SPHY_MAX || (SPHY_SERVER&(1<<idx))) break;
                            qmsg = true;
                            break;
                        }
                    }
                    if(qmsg) QUEUE_MSG;
                    break;
                }

                case N_EMOTE:
                {
                    int lcn = getint(p), emote = getint(p);
                    clientinfo *cp = (clientinfo *)getinfo(lcn);
                    if(!hasclient(cp, ci) || cp->actortype != A_PLAYER) break;
                    if(emote >= 0)
                    { // half the delay the client keeps to, so latency jitter doesn't drop emotes the player already sees
                        if(!G(emoteallow) || emote >= EMOTE_MAX || cp->state != CS_ALIVE) break;
                        if(cp->lastemote && totalmillis-cp->lastemote < G(emotedelay)/2) break;
                        cp->lastemote = totalmillis ? totalmillis : 1;
                    }
                    QUEUE_MSG;
                    break;
                }

                case N_EDITMODE:
                {
                    int val = getint(p);
                    if(!ci || ci->actortype > A_PLAYER) break;
                    if(!allowstate(ci, val ? ALST_EDIT : ALST_WALK, G(editlock)))
                    {
                        srvmsgf(ci->clientnum, colourorange, "Sync error: %s unable to switch state - %d [%d, %d]", colourname(ci), ci->state, ci->lastdeath, gamemillis);
                        spectator(ci);
                        break;
                    }
                    ci->editspawn(gamemode, mutators, ci->gethealth(gamemode, mutators));
                    if(val)
                    {
                        if(smode) smode->leavegame(ci);
                        mutate(smuts, mut->leavegame(ci));
                        ci->state = CS_EDITING;
                        ci->clearevents();
                    }
                    else
                    {
                        ci->state = CS_ALIVE;
                        if(smode) smode->entergame(ci);
                        mutate(smuts, mut->entergame(ci));
                        sendresume(ci, 1); // workaround for randomised loadout sync
                    }
                    QUEUE_MSG;
                    break;
                }

                case N_MAPCRC:
                {
                    getstring(text, p);
                    int crc = getint(p);
                    if(!ci) break;
                    copystring(ci->clientmap, text);
                    ci->clientcrc = crc;
                    if(!ci->ready) aiman::refresh(); // a new possible bot host, only once so resending can't force the AI checks every frame
                    ci->ready = true;
                    if(ci->mapsnap)
                    {
                        ci->mapready = true;
                        finishsnapshot(ci);
                    }
                    // a snapshot thrown out after it loaded still needs replacing
                    else if(m_edit(gamemode) && ci->wantsmap) break;
                    ci->wantsmap = ci->gettingmap = false;
                    if(!ci->crcannounced || ci->clientcrc != ci->announcedcrc) // each CRC is said once a map, so resending can't flood everyone
                    {
                        ci->crcannounced = true;
                        ci->announcedcrc = ci->clientcrc;
                        if(!m_edit(gamemode) && hasmapdata() && ci->clientcrc != smapcrc) srvoutgamelogf(4, colouryellow, "%s has a modified map (CRC \fs\fc0x%.8x\fS, server has \fs\fc0x%.8x\fS)", colourname(ci), ci->clientcrc, smapcrc);
                        else srvoutf(4, colouryellow, "%s has map CRC: \fs\fc0x%.8x\fS", colourname(ci), ci->clientcrc);
                    }
                    if(crclocked(ci, true)) getmap(ci);
                    break;
                }

                case N_TRYSPAWN:
                {
                    int lcn = getint(p);
                    clientinfo *cp = (clientinfo *)getinfo(lcn);
                    if(!hasclient(cp, ci)) break;
                    if(!allowstate(cp, ALST_TRY, m_edit(gamemode) ? G(spawneditlock) : G(spawnlock)))
                    {
                        srvmsgf(cp->clientnum, colourorange, "Sync error: %s unable to spawn - %d [%d, %d]", colourname(cp), cp->state, cp->lastdeath, gamemillis);
                        break;
                    }
                    int nospawn = 0;
                    if(smode && !smode->canspawn(cp, true)) { nospawn++; }
                    mutate(smuts, if(!mut->canspawn(cp, true)) { nospawn++; });
                    if(!nospawn)
                    {
                        cp->state = CS_DEAD;
                        waiting(cp, DROP_RESET);
                    }
                    break;
                }

                case N_WEAPSELECT:
                {
                    int lcn = getint(p), id = getint(p), weap = getint(p);
                    clientinfo *cp = (clientinfo *)getinfo(lcn);
                    if(!timedclient(cp, ci) || !isweap(weap) || weap >= W_ALL || cp->needsresume) break;
                    switchevent *ev = new switchevent;
                    ev->id = id;
                    ev->weap = weap;
                    ev->millis = cp->getmillis(gamemillis, ev->id);
                    cp->addevent(ev);
                    break;
                }

                case N_WEAPCOOK:
                {
                    int lcn = getint(p), id = getint(p), weap = getint(p), etype = getint(p), offtime = getint(p);
                    clientinfo *cp = (clientinfo *)getinfo(lcn);
                    if(!timedclient(cp, ci) || !isweap(weap) || weap >= W_ALL || cp->needsresume) break;
                    cookevent *ev = new cookevent;
                    ev->id = id;
                    ev->weap = weap;
                    ev->etype = etype;
                    ev->offtime = clamp(offtime, 0, clamp(id, 0, EVENTSTAMPMAX)); // a charge resumed on this map began no earlier than it
                    ev->millis = cp->getmillis(gamemillis, ev->id);
                    cp->addevent(ev);
                    break;
                }

                case N_SPAWN:
                {
                    int lcn = getint(p);
                    clientinfo *cp = (clientinfo *)getinfo(lcn);
                    if(!hasclient(cp, ci)) break;
                    if(!allowstate(cp, ALST_SPAWN))
                    {
                        srvmsgf(cp->clientnum, colourorange, "Sync error: %s unable to spawn - %d [%d, %d]", colourname(cp), cp->state, cp->lastdeath, gamemillis);
                        break;
                    }
                    cp->updatetimeplayed();
                    cp->state = CS_ALIVE;
                    if(smode) smode->spawned(cp);
                    mutate(smuts, mut->spawned(cp););
                    QUEUE_BUF({
                        putint(ci->messages, N_SPAWN);
                        putint(ci->messages, cp->clientnum);
                        sendstate(cp, ci->messages);
                    });
                    break;
                }

                case N_RESUME:
                {
                    int lcn = getint(p);
                    clientinfo *cp = (clientinfo *)getinfo(lcn);
                    if(!hasclient(cp, ci) || !cp->needsresume) break;
                    cp->needsresume = false;
                    break;
                }

                case N_SUICIDE:
                {
                    int lcn = getint(p), flags = getint(p), material = getint(p);
                    clientinfo *cp = (clientinfo *)getinfo(lcn);
                    if(!hasclient(cp, ci)) break;
                    suicideevent ev;
                    ev.flags = flags;
                    cp->inmaterial = ev.material = material;
                    ev.process(cp); // process death immediately
                    break;
                }

                case N_SHOOT:
                {
                    int lcn = getint(p);
                    clientinfo *cp = (clientinfo *)getinfo(lcn);
                    bool havecn = timedclient(cp, ci) && !cp->needsresume;
                    shotevent *ev = new shotevent;
                    ev->id = getint(p);
                    ev->weap = getint(p);
                    ev->flags = getint(p);
                    ev->scale = getint(p);
                    ev->target = getint(p);
                    if(!isweap(ev->weap)) havecn = false;
                    else
                    {
                        ev->scale = clamp(ev->scale, 0, W2(ev->weap, cooktime, WS(ev->flags)));
                        if(havecn) ev->millis = cp->getmillis(gamemillis, ev->id);
                    }
                    loopk(3) ev->from[k] = getint(p);
                    loopk(3) ev->dest[k] = getint(p);
                    ev->num = getint(p);
                    loopj(ev->num)
                    {
                        if(p.overread()) break;
                        if(j >= MAXPARAMS || !havecn)
                        {
                            loopk(4) getint(p);
                            continue;
                        }
                        shotmsg &s = ev->shots.add();
                        s.id = getint(p);
                        loopk(3) s.pos[k] = getint(p);
                    }
                    if(havecn)
                    {
                        int rays = min(W2(ev->weap, rays, WS(ev->flags)), MAXPARAMS);
                        int cooktime = W2(ev->weap, cooktime, WS(ev->flags));
                        // the same rule the client fires by, or the rays it fires that are dropped here fail to sync
                        if(rays > 1 && W2(ev->weap, cooked, WS(ev->flags))&W_C_RAYS && cooktime && ev->scale < cooktime)
                            rays = max(1, int(ceilf(rays*ev->scale/float(cooktime))));
                        while(ev->shots.length() > rays) ev->shots.remove(rnd(ev->shots.length()));
                        cp->addevent(ev);
                        cp->lastshoot = gamemillis;
                    }
                    else delete ev;
                    break;
                }

                case N_WEAPDROP:
                {
                    int lcn = getint(p), id = getint(p), weap = getint(p);
                    clientinfo *cp = (clientinfo *)getinfo(lcn);
                    if(!timedclient(cp, ci) || cp->needsresume) break;
                    dropevent *ev = new dropevent;
                    ev->id = id;
                    ev->weap = weap;
                    ev->millis = cp->getmillis(gamemillis, ev->id);
                    cp->addevent(ev);
                    break;
                }

                case N_RELOAD:
                {
                    int lcn = getint(p), id = getint(p), weap = getint(p);
                    clientinfo *cp = (clientinfo *)getinfo(lcn);
                    if(!timedclient(cp, ci) || cp->needsresume) break;
                    reloadevent *ev = new reloadevent;
                    ev->id = id;
                    ev->weap = weap;
                    ev->millis = cp->getmillis(gamemillis, ev->id);
                    cp->addevent(ev);
                    break;
                }

                case N_DESTROY:
                {
                    int lcn = getint(p), millis = getint(p);
                    clientinfo *cp = (clientinfo *)getinfo(lcn);
                    bool havecn = timedclient(cp, ci);
                    destroyevent *ev = new destroyevent;
                    ev->type = getint(p);
                    if(ev->type != PROJ_SHOT && ev->type != PROJ_ENTITY) havecn = false;
                    ev->weap = getint(p);
                    ev->flags = getint(p);
                    ev->fromweap = getint(p);
                    ev->fromflags = getint(p);
                    if(havecn) ev->millis = cp->getmillis(gamemillis, millis);
                    ev->id = getint(p);
                    ev->radial = getint(p);
                    ev->scale = getint(p);
                    int hits = getint(p);
                    loopj(hits)
                    {
                        if(p.overread()) break;
                        static hitset dummy;
                        hitset &hit = havecn && j < 100 ? ev->hits.add() : dummy;
                        hit.flags = getint(p);
                        hit.proj = getint(p);
                        hit.target = getint(p);
                        hit.dist = max(getint(p), 0);
                        loopk(3) hit.dir[k] = getint(p);
                        loopk(3) hit.vel[k] = getint(p);
                    }
                    if(havecn) cp->addevent(ev);
                    else delete ev;
                    break;
                }

                case N_STICKY:
                {
                    int lcn = getint(p), millis = getint(p);
                    clientinfo *cp = (clientinfo *)getinfo(lcn);
                    bool havecn = timedclient(cp, ci);
                    stickyevent *ev = new stickyevent;
                    ev->weap = getint(p);
                    ev->flags = getint(p);
                    if(havecn) ev->millis = cp->getmillis(gamemillis, millis);
                    ev->id = getint(p);
                    ev->target = getint(p);
                    loopk(3) ev->norm[k] = getint(p);
                    loopk(3) ev->pos[k] = getint(p);
                    if(havecn) cp->addevent(ev);
                    else delete ev;
                    break;
                }

                case N_ITEMUSE:
                {
                    int lcn = getint(p), id = getint(p), cn = getint(p), ent = getint(p);
                    clientinfo *cp = (clientinfo *)getinfo(lcn);
                    if(!timedclient(cp, ci) || cp->needsresume) break;
                    useevent *ev = new useevent;
                    ev->id = id;
                    ev->cn = cn;
                    ev->ent = ent;
                    ev->millis = cp->getmillis(gamemillis, ev->id);
                    cp->addevent(ev);
                    break;
                }

                case N_TRIGGER:
                {
                    int lcn = getint(p), ent = getint(p);
                    clientinfo *cp = (clientinfo *)getinfo(lcn);
                    if(!hasclient(cp, ci) || cp->state != CS_ALIVE) break;
                    if(!sents.inrange(ent))
                    {
                        srvmsgf(cp->clientnum, colourorange, "Sync error: %s cannot trigger %d - entity does not exist (max: %d)", colourname(cp), ent, sents.length());
                        break;
                    }

                    if(sents[ent].type == CHECKPOINT)
                    {
                        if(!checktrigid(ent)) break;
                        if(!servermapvariant(sents[ent].attrs[enttype[sents[ent].type].mvattr])) break;
                        if(!m_check(sents[ent].attrs[3], sents[ent].attrs[4], gamemode, mutators)) break;
                        if(!m_speedrun(gamemode) || (m_sr_gauntlet(gamemode, mutators) && cp->team != T_ALPHA)) break;
                        if(cp->cpnodes.find(ent) >= 0) break;

                        if(G(speedruncheckpointstrict))
                        {
                            bool suicide = false;
                            if(cp->cpnodes.empty())
                            {
                                if(sents[ent].attrs[6] != CP_START) suicide = true;
                            }
                            else
                            {
                                int last = cp->cpnodes.last();
                                if(sents.inrange(last) && !sents[last].kin.empty() && sents[last].kin.find(ent) < 0) suicide = true;
                            }
                            if(suicide)
                            {
                                suicideevent ev;
                                ev.flags = HIT_CHECKPOINT;
                                ev.process(cp); // process death immediately
                                break;
                            }
                        }

                        switch(sents[ent].attrs[6])
                        {
                            case CP_LAST: case CP_FINISH:
                            {
                                if(cp->cpmillis)
                                {
                                    int laptime = gamemillis-cp->cpmillis, total = 0;
                                    if(cp->cptime <= 0 || laptime < cp->cptime) cp->cptime = laptime;
                                    cp->points++;
                                    sendf(-1, 1, "ri6", N_CHECKPOINT, cp->clientnum, ent, laptime, cp->cptime, cp->points);
                                    if(m_team(gamemode, mutators))
                                    {
                                        if(m_sr_timed(gamemode, mutators))
                                        {
                                            score &ts = teamscore(cp->team);
                                            if(!ts.total || ts.total > laptime)
                                            {
                                                total = ts.total = laptime;
                                                sendf(-1, 1, "ri3", N_SCORE, ts.team, ts.total);
                                            }
                                        }
                                        else
                                        {
                                            score &ts = teamscore(cp->team);
                                            total = ++ts.total;
                                            sendf(-1, 1, "ri3", N_SCORE, ts.team, ts.total);
                                        }
                                        if(total && m_sr_gauntlet(gamemode, mutators) && G(speedrungauntletwinner))
                                        {
                                            int numt = numteams(gamemode, mutators);
                                            if(curbalance == numt-1)
                                            {
                                                bool found = false;
                                                loopi(numt)
                                                {
                                                    int t = i+T_FIRST, s = teamscore(t).total;
                                                    if(t != T_OMEGA && (m_sr_timed(gamemode, mutators) ? s <= total : s >= total))
                                                    {
                                                        found = true;
                                                        break;
                                                    }
                                                }
                                                if(!found)
                                                {
                                                    gamelog log(GAMELOG_EVENT);
                                                    log.addlist("args", "type", "match");
                                                    log.addlist("args", "action", "scorereach");
                                                    log.addlist("args", "flags", GAMELOG_F_BROADCAST);
                                                    log.addlist("args", "concol", colouryellow);
                                                    log.addlistf("args", "console", "Best score has been reached");
                                                    log.push();
                                                    startintermission();
                                                }
                                            }
                                        }
                                    }
                                }
                                else waiting(cp);
                                cp->resetcheckpoint();
                                if(sents[ent].attrs[6] == CP_FINISH) waiting(cp);
                                break;
                            }
                            case CP_START: case CP_RESPAWN:
                            {
                                switch(cp->setcheckpoint(ent, gamemillis, sents[ent].attrs[6]))
                                {
                                    case -1: waiting(cp); break;
                                    case 0: sendf(-1, 1, "ri4", N_CHECKPOINT, cp->clientnum, ent, -1); break;
                                    case 1: break;
                                }
                                break;
                            }
                            default: break;
                        }
                    }
                    else if(sents[ent].type == TRIGGER)
                    {
                        if(sents[ent].attrs[1] == TRIG_SCRIPT || sents[ent].attrs[2] == TRIG_A_MANUAL) break;
                        if(!checktrigid(ent)) break;
                        if(!servermapvariant(sents[ent].attrs[enttype[sents[ent].type].mvattr])) break;
                        if(!m_check(sents[ent].attrs[5], sents[ent].attrs[6], gamemode, mutators)) break;

                        if(m_edit(gamemode)) flushserver(true); // an edit of it from before this resets it, so has to arrive first

                        bool commit = false, kin = false;
                        switch(sents[ent].attrs[1])
                        {
                            case TRIG_TOGGLE:
                            {
                                if(sents[ent].attrs[4]&(1<<TRIG_S_ONEWAY) && sents[ent].spawned) break;
                                sents[ent].millis = gamemillis + triggerresettime(ent);
                                sents[ent].spawned = !sents[ent].spawned;
                                commit = kin = true;
                                break;
                            }
                            case TRIG_ONCE: if(sents[ent].spawned) break;
                            case TRIG_LINKED:
                            {
                                sents[ent].millis = gamemillis + triggerresettime(ent);
                                kin = true;
                                if(!sents[ent].spawned)
                                {
                                    sents[ent].spawned = true;
                                    commit = true;
                                }
                                break;
                            }
                            case TRIG_EXIT:
                            {
                                if(sents[ent].spawned) break;
                                sents[ent].spawned = true;
                            }
                        }

                        if(commit) sendf(-1, 1, "ri3", N_TRIGGER, ent, sents[ent].spawned ? 1 : 0); // the user too, as someone else may have used it first
                        else if(!kin) sendf(cp->clientnum, 1, "ri3", N_TRIGGER, ent, sents[ent].spawned ? 1 : 0);

                        if(kin) loopvj(sents[ent].kin) if(sents.inrange(sents[ent].kin[j]))
                        {
                            if(sents[sents[ent].kin[j]].type == TRIGGER && !servermapvariant(sents[sents[ent].kin[j]].attrs[enttype[sents[sents[ent].kin[j]].type].mvattr]) && !m_check(sents[sents[ent].kin[j]].attrs[5], sents[sents[ent].kin[j]].attrs[6], gamemode, mutators))
                                continue;
                            sents[sents[ent].kin[j]].spawned = sents[ent].spawned;
                            sents[sents[ent].kin[j]].millis = sents[ent].millis;
                        }
                    }
                    break;
                }

                case N_TEXT:
                {
                    int fcn = getint(p), tcn = getint(p), flags = getint(p);
                    getstring(text, p);
                    clientinfo *fcp = (clientinfo *)getinfo(fcn);
                    clientinfo *tcp = (clientinfo *)getinfo(tcn);
                    if(!hasclient(fcp, ci)) break;
                    if(!haspriv(fcp, G(messagelock), "send messages on this server")) break;
                    uint ip = getclientip(fcp->clientnum);
                    if(ip && checkcontrol(control, ipinfo::MUTE, ip) && !haspriv(fcp, G(mutelock), "send messages while muted")) break;
                    if(G(floodlock))
                    {
                        int numlines = 0;
                        loopvrev(fcp->chatmillis)
                        {
                            if(totalmillis-fcp->chatmillis[i] <= G(floodtime)) numlines++;
                            else fcp->chatmillis.remove(i);
                        }
                        if(numlines >= G(floodlines))
                        {
                            if((!fcp->warnings[WARN_CHAT][1] || totalmillis-fcp->warnings[WARN_CHAT][1] >= G(floodwarntime)) && !haspriv(fcp, G(floodlock), "send too many messages consecutively"))
                            {
                                fcp->warnings[WARN_CHAT][0]++;
                                fcp->warnings[WARN_CHAT][1] = totalmillis ? totalmillis : 1;
                                if(ip && G(floodmute) && fcp->warnings[WARN_CHAT][0] >= G(floodmute) && !checkipinfo(control, ipinfo::EXCEPT, ip) && !haspriv(fcp, G(mutelock)))
                                {
                                    ipinfo &c = control.add();
                                    c.ip = ip;
                                    c.mask = 0xFFFFFFFFU;
                                    c.type = ipinfo::MUTE;
                                    c.flag = ipinfo::INTERNAL;
                                    c.time = totalmillis ? totalmillis : 1;
                                    c.reason = newstring("exceeded the number of allowed flood warnings");
                                    setcontrolsource(c, ipinfo::SRC_AUTO, NULL, fcp);
                                    srvoutf(3, colourcyan, "mute added on %s: %s", colourname(fcp), c.reason);
                                }
                            }
                            break;
                        }
                        fcp->chatmillis.add(totalmillis ? totalmillis : 1);
                    }
                    bigstring output;
                    copystring(output, text);
                    cutmessage(output, G(messagelength)); // the client cuts it already, so this only catches others
                    filterstring(text, text, true, true, true, true, false, G(messagelength));
                    if(*(G(censorwords))) filterword(output, G(censorwords));
                    if(flags&SAY_TEAM && !m_team(gamemode, mutators)) flags &= ~SAY_TEAM;
                    // only chat everyone could see goes in the demo, which any player may download
                    if(!(flags&(SAY_TEAM|SAY_WHISPER))) sendf(-1, -1, "ri4s", N_TEXT, fcp->clientnum, tcp ? tcp->clientnum : -1, flags, output); // sent to negative chan for recordpacket
                    webapi::chat(fcp, output, flags);
                    if(flags&SAY_WHISPER && tcp)
                    {
                        int scn = allowbroadcast(tcp->clientnum) ? tcp->clientnum : tcp->ownernum;
                        if(allowbroadcast(scn)) sendf(scn, 1, "ri4s", N_TEXT, fcp->clientnum, tcp->clientnum, flags, output);
                        if(allowbroadcast(fcp->clientnum) && scn != fcp->clientnum)
                            sendf(fcp->clientnum, 1, "ri4s", N_TEXT, fcp->clientnum, tcp->clientnum, flags, output);
                    }
                    else
                    {
                        static vector<int> sentto;
                        sentto.setsize(0);
                        loopv(clients)
                        {
                            clientinfo *t = clients[i];
                            if(flags&SAY_TEAM && fcp->team != t->team) continue;
                            int scn = t->clientnum;
                            if(!allowbroadcast(scn) && t->ownernum >= 0)
                            {
                                if(strncmp(text, "bots", 4))
                                {
                                    size_t len = strlen(t->name);
                                    if(!len || strncasecmp(text, t->name, len)) continue;
                                    switch(text[len])
                                    {
                                        case 0: break;
                                        case ':': case ',': case ';': len++; break;
                                        default: continue;
                                    }
                                    if(text[len] != 0) continue;
                                }
                                scn = t->ownernum;
                            }
                            if(!allowbroadcast(scn) || sentto.find(scn) >= 0) continue;
                            sendf(scn, 1, "ri4s", N_TEXT, fcp->clientnum, tcp ? tcp->clientnum : -1, flags, output);
                            sentto.add(scn);
                        }
                        defformatstring(m, "%s", colourname(fcp));
                        if(flags&SAY_TEAM)
                        {
                            defformatstring(t, " (to team %s)", colourteam(fcp->team));
                            concatstring(m, t);
                        }
                        if(flags&SAY_ACTION) relayf(0, colourmagenta, "* %s %s", m, output);
                        else relayf(0, colourwhite, "<%s> %s", m, output);
                    }
                    break;
                }

                case N_COMMAND:
                {
                    int lcn = getint(p), nargs = getint(p);
                    clientinfo *cp = (clientinfo *)getinfo(lcn);
                    getstring(text, p);
                    int alen = getint(p);
                    if(alen < 0 || alen > p.remaining()) break;
                    char *arg = newstring(alen);
                    getstring(arg, p, alen+1);
                    if(hasclient(cp, ci)) parsecommand(cp, nargs, text, arg);
                    delete[] arg;
                    break;
                }

                case N_SETPLAYERINFO: // name colour model checkpoint vanity mixer count <loadweaps> count <randweaps>
                {
                    uint ip = getclientip(ci->clientnum);
                    getstring(text, p);
                    stringz(namestr);
                    filterstring(namestr, text, true, true, true, true, true, MAXNAMELEN);
                    if(!namestr[0]) copystring(namestr, ci->name[0] ? ci->name : "unnamed");
                    // the first info after connecting is always taken, later ones only within setinfolock, a mute and setinfowait;
                    // the answer to a loadout request is the exception, and only its loadout is taken if the rest isn't allowed
                    bool allow = true;
                    if(ci->lastplayerinfo)
                    {
                        if(!haspriv(ci, G(setinfolock), ci->wantloadout ? NULL : "change player info on this server")) allow = false;
                        else if(ip && strcmp(ci->name, namestr) && checkcontrol(control, ipinfo::MUTE, ip) && !haspriv(ci, G(mutelock), ci->wantloadout ? NULL : "change player name while muted")) allow = false;
                        else if(totalmillis-ci->lastplayerinfo < G(setinfowait)) allow = false;
                    }
                    int infocolours[2], infomodel, infocheckpoint;
                    loopk(2) infocolours[k] = max(getint(p), 0);
                    infomodel = clientinfo::cleanmodel(max(getint(p), 0));
                    infocheckpoint = max(getint(p), 0);
                    string infovanity, infomixer;
                    getstring(infovanity, p);
                    getstring(infomixer, p);
                    vector<int> infoload, inforand;
                    int lw = getint(p);
                    loopk(lw)
                    {
                        int weap = getint(p);
                        if(p.overread()) break;
                        if(k < W_LOADOUT) infoload.add(weap);
                    }
                    int rw = getint(p);
                    loopk(rw)
                    {
                        int weap = getint(p);
                        if(p.overread()) break;
                        if(k < W_LOADOUT) inforand.add(weap);
                    }
                    if(!allow && !ci->wantloadout)
                    {
                        sendinitclientself(ci);
                        break;
                    }
                    if(allow)
                    {
                        defformatstring(oldname, "%s", colourname(ci));
                        if(strcmp(ci->name, namestr))
                        {
                            copystring(ci->name, namestr, MAXNAMELEN+1);
                            relayf(2, colourmagenta, "* %s is now known as %s", oldname, colourname(ci));
                        }
                        loopk(2) ci->colours[k] = infocolours[k];
                        ci->model = infomodel;
                        if(ci->state == CS_EDITING) ci->updatehand();
                        ci->checkpointspawn = infocheckpoint;
                        ci->setvanity(infovanity);
                        ci->setmixer(infomixer);
                        ci->lastplayerinfo = totalmillis ? totalmillis : 1;
                    }
                    else sendinitclientself(ci); // its other info stays as it was
                    ci->wantloadout = 0;
                    ci->loadweap.shrink(0);
                    loopv(infoload) ci->loadweap.add(infoload[i]);
                    ci->randweap.shrink(0);
                    loopv(inforand) ci->randweap.add(inforand[i]);
                    QUEUE_INT(N_SETPLAYERINFO);
                    QUEUE_STR(ci->name);
                    loopk(2) QUEUE_INT(ci->colours[k]);
                    QUEUE_INT(ci->model);
                    QUEUE_INT(ci->checkpointspawn);
                    QUEUE_STR(ci->vanity);
                    QUEUE_STR(ci->mixer);
                    QUEUE_INT(ci->loadweap.length());
                    loopvk(ci->loadweap) QUEUE_INT(ci->loadweap[k]);
                    QUEUE_INT(ci->randweap.length());
                    loopvk(ci->randweap) QUEUE_INT(ci->randweap[k]);
                    break;
                }

                case N_SWITCHTEAM:
                {
                    int team = getint(p);
                    if(!m_team(gamemode, mutators) || ci->actortype >= A_ENEMY || !isteam(gamemode, mutators, team, T_FIRST)) break;
                    if(team == ci->team)
                    {
                        if(ci->swapteam)
                        {
                            if(m_swapteam(gamemode, mutators))
                                srvoutgamelogf(4, colouryellow, "%s no longer wishes to swap to team %s", colourname(ci), colourteam(ci->swapteam));
                            ci->swapteam = T_NEUTRAL;
                        }
                        break;
                    }
                    uint ip = getclientip(ci->clientnum);
                    if(ip && checkcontrol(control, ipinfo::LIMIT, ip) && !haspriv(ci, G(limitlock), "change teams while limited")) break;
                    int newteam = requestswap(ci, team);
                    if(newteam != team || newteam == ci->team) break;
                    bool reset = true;
                    if(ci->state == CS_SPECTATOR)
                    {
                        if(!allowstate(ci, ALST_TRY, m_edit(gamemode) ? G(spawneditlock) : G(spawnlock)))
                        {
                            srvmsgf(ci->clientnum, colourorange, "Sync error: %s unable to spawn - %d [%d, %d]", colourname(ci), ci->state, ci->lastdeath, gamemillis);
                            spectator(ci);
                            break;
                        }
                        if(!spectate(ci, false)) break;
                        reset = false;
                    }
                    setteam(ci, newteam, (reset ? TT_RESET : 0)|TT_INFOSM);
                    break;
                }

                case N_MAPVOTE:
                {
                    getstring(text, p);
                    filterstring(text, text);
                    const char *s = text;
                    if(!strncasecmp(s, "maps/", 5) || !strncasecmp(s, "maps\\", 5)) s += 5;
                    int reqmode = getint(p), reqmuts = getint(p), force = getint(p), variant = getint(p), skill = getint(p), bots = getint(p), minutes = getint(p);
                    if(p.overread()) break;
                    vote(s, reqmode, reqmuts, sender, force != 0, variant, skill, bots, minutes);
                    break;
                }

                case N_SETVOTE:
                {
                    int setting = getint(p), value = getint(p), force = getint(p);
                    if(p.overread()) break;
                    setvote(setting, value, force != 0, sender);
                    break;
                }

                case N_CLEARVOTE:
                {
                    int mask = getint(p), cleared = 0;
                    if(p.overread()) break;
                    if(mask&VOTE_MAP && ci->mapvote[0])
                    {
                        ci->mapvote[0] = '\0';
                        ci->modevote = ci->mutsvote = -1;
                        ci->variantvote = MPV_ANY;
                        ci->timenext = false; // no longer goes with a map
                        cleared |= VOTE_MAP;
                    }
                    loopi(MSET_MAX) if(mask&(VOTE_SKILL<<i) && ci->setvote[i] >= 0)
                    {
                        ci->setvote[i] = -1;
                        cleared |= VOTE_SKILL<<i;
                    }
                    if(cleared)
                    {
                        sendf(-1, 1, "ri3", N_CLEARVOTE, ci->clientnum, cleared);
                        shouldcheckvotes = true; // fewer to agree with
                    }
                    break;
                }

                case N_GAMEINFO:
                {
                    bool skip = hasgameinfo || (mapgameinfo == -2 ? crclocked(ci) : mapgameinfo != sender);
                    int n;
                    while((n = getint(p)) != -1)
                    {
                        if(p.overread()) break;
                        getstring(text, p);
                        defformatstring(cmdname, "sv_%s", text);
                        ident *id = idents.access(cmdname);
                        if(!skip && id && id->flags&IDF_SERVER && id->flags&IDF_MAP && n == id->type)
                        {
                            switch(id->type)
                            {
                                case ID_VAR:
                                {
                                    int ret = getint(p);
                                    if(id->flags&IDF_HEX && uint(id->maxval) == 0xFFFFFFFFU)
                                    {
                                         if(uint(ret) < uint(id->minval) || uint(ret) > uint(id->maxval)) break;
                                    }
                                    else if(ret < id->minval || ret > id->maxval) break;
                                    *id->storage.i = ret;
                                    id->changed();
                                    break;
                                }
                                case ID_FVAR:
                                {
                                    float ret = getfloat(p);
                                    if(ret < id->minvalf || ret > id->maxvalf) break;
                                    *id->storage.f = ret;
                                    id->changed();
                                    break;
                                }
                                case ID_SVAR:
                                {
                                    getstring(text, p);
                                    delete[] *id->storage.s;
                                    *id->storage.s = newstring(text);
                                    id->changed();
                                    break;
                                }
                                default: break;
                            }
                        }
                        else switch(n)
                        {
                            case ID_VAR: getint(p); break;
                            case ID_FVAR: getfloat(p); break;
                            case ID_SVAR: getstring(text, p); break;
                            default: break;
                        }
                    }
                    while((n = getint(p)) != -1)
                    {
                        bool isvirtual = false;
                        int type = getint(p), numattr = getint(p);
                        if(type < 0)
                        {
                            type = 0 - type;
                            isvirtual = true;
                        }
                        if(p.overread() || type < 0 || type >= MAXENTTYPES || n < 0 || n >= MAXENTS) break;
                        if(!skip && enttype[type].syncs)
                        {
                            while(sents.length() <= n) sents.add();
                            sents[n].reset();
                            sents[n].type = type;
                            sents[n].spawned = false; // wait a bit then load 'em up
                            sents[n].isvirtual = isvirtual;
                            sents[n].millis = gamemillis;
                            sents[n].attrs.add(0, clamp(numattr, max(type >= 0 && type < MAXENTTYPES ? enttype[type].numattrs : 0, 5), MAXENTATTRS));
                            loopk(numattr)
                            {
                                if(p.overread()) break;
                                int attr = getint(p);
                                if(sents[n].attrs.inrange(k)) sents[n].attrs[k] = attr;
                            }
                            if(enttype[type].syncpos) loopj(3)
                            {
                                if(p.overread()) break;
                                sents[n].o[j] = getint(p)/DMF;
                            }
                            if(enttype[type].synckin)
                            {
                                int numkin = getint(p);
                                sents[n].kin.add(0, clamp(numkin, 0, MAXENTKIN));
                                loopk(numkin)
                                {
                                    if(p.overread()) break;
                                    int kin = getint(p);
                                    if(k < MAXENTKIN && sents[n].kin.inrange(k)) sents[n].kin[k] = kin;
                                }
                            }
                        }
                        else
                        {
                            loopk(numattr) { if(p.overread()) break; getint(p); }
                            if(enttype[type].syncpos) loopj(3) { if(p.overread()) break; getint(p); }
                            if(enttype[type].synckin)
                            {
                                int numkin = getint(p);
                                loopk(numkin) { if(p.overread()) break; getint(p); }
                            }
                        }
                    }
                    if(!skip)
                    {
                        setupgameinfo();
                        acceptedgameinfo = true;
                    }
                    break;
                }

                case N_SCORE:
                    getint(p);
                    getint(p);
                    QUEUE_MSG;
                    break;

                case N_INFOAFFIN:
                    getint(p);
                    getint(p);
                    getint(p);
                    getint(p);
                    getint(p);
                    getint(p);
                    getint(p);
                    QUEUE_MSG;
                    break;

                case N_SETUPAFFIN:
                    defendmode.parsenames(p, acceptedgameinfo && smode == &defendmode);
                    break;

                case N_MOVEAFFIN:
                {
                    int cn = getint(p), id = getint(p);
                    vec o, inertia;
                    loopi(3) o[i] = getint(p)/DMF;
                    loopi(3) inertia[i] = getint(p)/DMF;
                    clientinfo *cp = (clientinfo *)getinfo(cn);
                    if(!cp || !hasclient(cp, ci)) break;
                    if(smode == &capturemode) capturemode.moveaffinity(cp, cn, id, o, inertia);
                    else if(smode == &bombermode) bombermode.moveaffinity(cp, cn, id, o, inertia);
                    break;
                }

                case N_TAKEAFFIN:
                {
                    int lcn = getint(p), flag = getint(p);
                    clientinfo *cp = (clientinfo *)getinfo(lcn);
                    if(!hasclient(cp, ci) || cp->state == CS_SPECTATOR) break;
                    cp->lastaffinity = gamemillis;
                    if(smode == &capturemode) capturemode.takeaffinity(cp, flag);
                    else if(smode == &bombermode) bombermode.takeaffinity(cp, flag);
                    break;
                }

                case N_RESETAFFIN:
                {
                    int flag = getint(p);
                    if(!ci) break;
                    if(smode == &capturemode) capturemode.resetaffinity(ci, flag);
                    else if(smode == &bombermode) bombermode.resetaffinity(ci, flag);
                    break;
                }

                case N_DROPAFFIN:
                {
                    int lcn = getint(p), otc = getint(p);
                    vec droploc, inertia;
                    loopk(3) droploc[k] = getint(p)/DMF;
                    loopk(3) inertia[k] = getint(p)/DMF;
                    clientinfo *cp = (clientinfo *)getinfo(lcn);
                    if(!hasclient(cp, ci) || cp->state == CS_SPECTATOR) break;
                    if(smode == &capturemode) capturemode.dropaffinity(cp, droploc, inertia, -1);
                    else if(smode == &bombermode) bombermode.dropaffinity(cp, droploc, inertia, otc);
                    break;
                }

                case N_PING:
                    sendf(sender, 1, "i2", N_PONG, getint(p));
                    break;

                case N_CLIENTPING:
                {
                    int ping = clamp(getint(p), 0, CLIENTPINGMAX); // whatever the client says, so kept to what can be shown
                    if(ci)
                    {
                        ci->ping = ping;
                        loopv(clients) if(clients[i]->ownernum == ci->clientnum) clients[i]->ping = ping;
                    }
                    QUEUE_INT(N_CLIENTPING);
                    QUEUE_INT(ping);
                    break;
                }

                case N_MASTERMODE:
                {
                    int mm = getint(p);
                    if(haspriv(ci, G(masterlock), "change mastermode") && mm >= MASTERMODE_OPEN && mm <= MASTERMODE_PRIVATE)
                    {
                        if(haspriv(ci, G(serveropenlock)) || (mastermask()&(1<<mm)))
                        {
                            mastermode = mm;
                            resetcontrols(ipinfo::ALLOW);
                            if(mastermode >= MASTERMODE_PRIVATE) loopv(clients)
                            {
                                ipinfo &allow = control.add();
                                allow.ip = getclientip(clients[i]->clientnum);
                                allow.mask = 0xFFFFFFFFU;
                                allow.type = ipinfo::ALLOW;
                                allow.time = totalmillis ? totalmillis : 1;
                                allow.reason = newstring("mastermode set private");
                                setcontrolsource(allow, ipinfo::SRC_PLAYER, ci, clients[i]);
                            }
                            sendf(-1, 1, "ri3", N_MASTERMODE, ci->clientnum, mastermode);
                        }
                        else srvmsgf(ci->clientnum, colourorange, "The \fs\fcmastermode\fS of \fs\fc%d\fS (\fs\fc%s\fS) is disabled on this server", mm, mastermodename(mm));
                    }
                    break;
                }

                case N_CLRCONTROL:
                {
                    int value = getint(p);
                    #define CONTROLSWITCH(x,y) \
                        case x: \
                        { \
                            if(haspriv(ci, G(y##lock), "clear " #y "s")) \
                            { \
                                resetcontrols(x); \
                                srvoutf(3, colouryellow, "%s cleared existing \fs\fc" #y "s\fS", colourname(ci)); \
                            } \
                            break; \
                        }

                    switch(value)
                    {
                        CONTROLSWITCH(ipinfo::ALLOW, allow);
                        CONTROLSWITCH(ipinfo::BAN, ban);
                        CONTROLSWITCH(ipinfo::MUTE, mute);
                        CONTROLSWITCH(ipinfo::LIMIT, limit);
                        CONTROLSWITCH(ipinfo::EXCEPT, except);
                        default: break;
                    }
                    #undef CONTROLSWITCH
                    break;
                }

                case N_ADDCONTROL:
                {
                    int m = getint(p), value = getint(p);
                    getstring(text, p);
                    #define CONTROLSWITCH(x,y) \
                        case x: \
                        { \
                            if(haspriv(ci, G(y##lock), #y " players") && m >= 0) \
                            { \
                                clientinfo *cp = (clientinfo *)getinfo(m); \
                                if(!cp || cp->ownernum >= 0 || (value != ipinfo::EXCEPT && !cmppriv(ci, cp, #y))) break; \
                                uint ip = getclientip(cp->clientnum); \
                                if(!ip) break; \
                                if(checkipinfo(control, ipinfo::EXCEPT, ip)) \
                                { \
                                    if(!haspriv(ci, G(protectlock), #y " protected players")) break; \
                                    if(value >= ipinfo::BAN && globalexcept(control, ip)) \
                                    { \
                                        srvmsgf(ci->clientnum, colourorange, "%s is protected by the master server", colourname(cp)); \
                                        break; \
                                    } \
                                    if(value >= ipinfo::BAN) loopvrev(control) \
                                        if(control[i].type == ipinfo::EXCEPT && (ip & control[i].mask) == control[i].ip) \
                                            control.remove(i); \
                                } \
                                string name; \
                                copystring(name, colourname(ci)); \
                                if(value >= 0) \
                                { \
                                    ipinfo &c = control.add(); \
                                    c.ip = ip; \
                                    c.mask = 0xFFFFFFFFU; \
                                    c.type = value; \
                                    c.time = totalmillis ? totalmillis : 1; \
                                    c.reason = newstring(text); \
                                    setcontrolsource(c, ipinfo::SRC_PLAYER, ci, cp); \
                                    if(text[0]) srvoutf(3, colouryellow, "%s added \fs\fc" #y "\fS on %s: %s", name, colourname(cp), text); \
                                    else srvoutf(3, colouryellow, "%s added \fs\fc" #y "\fS on %s", name, colourname(cp)); \
                                    if(value == ipinfo::BAN) updatecontrols = true; \
                                    else if(value == ipinfo::LIMIT) cp->swapteam = 0; \
                                    webapi::controlchanged(c, true, name); \
                                } \
                                else \
                                { \
                                    if(text[0]) srvoutf(3, colouryellow, "%s \fs\fckicked\fS %s: %s", name, colourname(cp), text); \
                                    else srvoutf(3, colouryellow, "%s \fs\fckicked\fS %s", name, colourname(cp)); \
                                    cp->kicked = updatecontrols = true; \
                                } \
                            } \
                            break; \
                        }
                    switch(value)
                    {
                        CONTROLSWITCH(-1, kick);
                        CONTROLSWITCH(ipinfo::ALLOW, allow);
                        CONTROLSWITCH(ipinfo::BAN, ban);
                        CONTROLSWITCH(ipinfo::MUTE, mute);
                        CONTROLSWITCH(ipinfo::LIMIT, limit);
                        CONTROLSWITCH(ipinfo::EXCEPT, except);
                        default: break;
                    }
                    #undef CONTROLSWITCH
                    break;
                }

                case N_GETCONTROLS:
                {
                    sendcontrols(ci);
                    break;
                }

                case N_DELCONTROL:
                {
                    int id = getint(p);
                    loopv(control) if(control[i].id == id)
                    {
                        ipinfo &c = control[i];
                        if(c.type < 0 || c.type >= ipinfo::SYNCTYPES) break;
                        if(c.global())
                        {
                            srvmsgf(ci->clientnum, colourorange, "That \fs\fc%s\fS comes from the master server and can't be removed here", controlname(c.type));
                            break;
                        }
                        defformatstring(msg, "remove %ss", controlname(c.type));
                        if(!haspriv(ci, controllock(c.type), msg)) break;
                        if(c.name[0]) srvoutf(3, colouryellow, "%s removed \fs\fc%s\fS on %s", colourname(ci), controlname(c.type), c.name);
                        else srvoutf(3, colouryellow, "%s removed a \fs\fc%s\fS", colourname(ci), controlname(c.type));
                        if(c.type == ipinfo::EXCEPT) updatecontrols = true;
                        webapi::controlchanged(c, false, colourname(ci));
                        control.remove(i);
                        break;
                    }
                    break;
                }

                case N_SPECTATOR:
                {
                    int sn = getint(p), val = getint(p);
                    clientinfo *cp = (clientinfo *)getinfo(sn);
                    
                    if(!cp)
                    {
                        srvmsgf(ci->clientnum, colourorange, "Sync error: unable to modify spectator - %d - invalid", sn);
                        break;
                    }
                    if(val ? (cp->state == CS_SPECTATOR || cp->actortype > A_PLAYER) : cp->state != CS_SPECTATOR)
                    {
                        srvmsgf(ci->clientnum, colourorange, "Sync error: %s unable to modify spectator - %d [%d, %d] - invalid", colourname(cp), cp->state, cp->lastdeath, gamemillis);
                        break;
                    }
                    
                    if(!hasclient(ci, cp))
                    {
                        if(!haspriv(ci, max(m_edit(gamemode) ? G(spawneditlock) : G(spawnlock), G(speclock)), "control spectator state")) break;
                    }
                    else if(!allowstate(cp, val ? ALST_SPEC : ALST_TRY, m_edit(gamemode) ? G(spawneditlock) : G(spawnlock)))
                    {
                        if(!haspriv(ci, max(m_edit(gamemode) ? G(spawneditlock) : G(spawnlock), G(speclock)), "override spectator state")) break;
                    }

                    bool spec = val != 0, quarantine = cp != ci && val == 2, wasq = cp->quarantine;
                    if(quarantine && (ci->privilege&PRIV_TYPE) <= (cp->privilege&PRIV_TYPE))
                    {
                        srvmsgf(ci->clientnum, colourred, "Access denied, you may not quarantine higher or equally privileged player %s", colourname(cp));
                        break;
                    }
                    
                    if(!spectate(cp, spec, quarantine))
                    {
                        srvmsgf(ci->clientnum, colourorange, "Sync error: %s unable to modify spectator - %d [%d, %d] - failed", colourname(cp), cp->state, cp->lastdeath, gamemillis);
                        break;
                    }
                    
                    if(quarantine && cp->quarantine)
                    {
                        defformatstring(name, "%s", colourname(ci));
                        srvoutf(3, colouryellow, "%s \fs\fcquarantined\fS %s", name, colourname(cp));
                    }
                    else if(wasq && !cp->quarantine)
                    {
                        defformatstring(name, "%s", colourname(ci));
                        srvoutf(3, colouryellow, "%s \fs\fcreleased\fS %s from \fs\fcquarantine\fS", name, colourname(cp));
                    }
                    
                    break;
                }

                case N_SETTEAM:
                {
                    int who = getint(p), team = getint(p);
                    clientinfo *cp = (clientinfo *)getinfo(who);
                    if(!cp || !m_team(gamemode, mutators) || m_local(gamemode) || cp->actortype >= A_ENEMY) break;
                    if(who < 0 || who >= getnumclients() || !haspriv(ci, G(teamlock), "change the team of others")) break;
                    if(cp->state == CS_SPECTATOR || !allowteam(cp, team, T_FIRST, false)) break;
                    setteam(cp, team, TT_RESETX);
                    break;
                }

                case N_RECORDDEMO:
                {
                    int val = getint(p);
                    if(!haspriv(ci, G(demolock), "record demos")) break;
                    setdemorecord(val != 0, true);
                    break;
                }

                case N_STOPDEMO:
                {
                    if(!haspriv(ci, G(demolock), "stop demos")) break;
                    if(m_demo(gamemode)) enddemoplayback();
                    else checkdemorecord(!gs_playing(gamestate));
                    break;
                }

                case N_CLEARDEMOS:
                {
                    int demo = getint(p);
                    if(!haspriv(ci, G(demolock), "clear demos")) break;
                    cleardemos(demo);
                    break;
                }

                case N_LISTDEMOS:
                    listdemos(sender);
                    break;

                case N_GETDEMO:
                {
                    int n = getint(p);
                    int dni = getint(p);
                    senddemo(ci, n, dni);
                    break;
                }

                case N_EDITENT:
                {
                    int n = getint(p), oldtype = NOTUSED, newtype = NOTUSED;
                    ivec o(0, 0, 0);
                    bool tweaked = false, inrange = n >= 0 && n < MAXENTS;
                    loopk(3) o[k] = getint(p);
                    if(p.overread()) break;
                    if(sents.inrange(n)) oldtype = sents[n].type;
                    else if(inrange) while(sents.length() <= n) sents.add();
                    newtype = getint(p);
                    if(!isent(newtype)) newtype = NOTUSED; // an unknown type would index past the table of them
                    if(newtype != oldtype && inrange)
                    {
                        sents[n].type = newtype;
                        sents[n].spawned = false;
                        tweaked = true;
                    }
                    int numattrs = getint(p), realattrs = min(max(max(5, numattrs), inrange ? enttype[sents[n].type].numattrs : 0), MAXENTATTRS);
                    if(inrange) while(sents[n].attrs.length() < realattrs) sents[n].attrs.add(0);
                    loopk(numattrs)
                    {
                        int attr = getint(p);
                        if(p.overread()) break;
                        if(inrange && k < MAXENTATTRS) sents[n].attrs[k] = attr;
                    }
                    if(inrange)
                    {
                        hasgameinfo = true;
                        sents[n].o = vec(o).div(DMF);
                        // sent as the server has it, queued like other edits so it stays in order with them
                        QUEUE_BUF({
                            putint(ci->messages, N_EDITENT);
                            putint(ci->messages, n);
                            putint(ci->messages, o.x);
                            putint(ci->messages, o.y);
                            putint(ci->messages, o.z);
                            putint(ci->messages, sents[n].type);
                            putint(ci->messages, sents[n].attrs.length());
                            loopvk(sents[n].attrs) putint(ci->messages, sents[n].attrs[k]);
                        });
                        if(sents[n].type == TRIGGER && (sents[n].spawned || tweaked))
                        { // the edit resets it for everyone but the editor, who has to be told
                            sents[n].spawned = false;
                            sents[n].millis = gamemillis;
                            sendf(ci->clientnum, 1, "ri3", N_TRIGGER, n, tweaked ? 2 : 0); // 2 has what it switches there at once
                        }
                        if(tweaked)
                        {
                            bool item = enttype[sents[n].type].usetype == EU_ITEM, start = oldtype == PLAYERSTART || sents[n].type == PLAYERSTART,
                                 trigger = oldtype == TRIGGER || sents[n].type == TRIGGER;
                            if(item || start || trigger) flushserver(true); // what these send about the entity has to arrive after it
                            if(item) setspawn(n, true, false, true);
                            if(start) setupspawns(true);
                            if(trigger) setuptriggers(true);
                        }
                    }
                    break;
                }

                case N_EDITVAR:
                {
                    int t = getint(p), flags = getint(p)&IDF_TX_MASK;
                    getstring(text, p);
                    if(!ci || ci->state != CS_EDITING)
                    {
                        switch(t)
                        {
                            case ID_VAR: getint(p); break;
                            case ID_FVAR: getfloat(p); break;
                            case ID_SVAR: case ID_ALIAS:
                            {
                                int vlen = getint(p);
                                if(vlen < 0 || vlen > p.remaining()) break;
                                // discard the value without a buffer, consuming what getstring(val, p, vlen+1) would
                                loopj(vlen+1) if(!p.remaining() || !getint(p)) break;
                                break;
                            }
                            default: break;
                        }
                        break;
                    }
                    QUEUE_INT(N_EDITVAR);
                    QUEUE_INT(t);
                    QUEUE_INT(flags);
                    QUEUE_STR(text);
                    switch(t)
                    {
                        case ID_VAR:
                        {
                            int val = getint(p);

                            if(!(flags&IDF_META))
                                relayf(3, colouryellow, "%s set map variable %s to %d", colourname(ci), text, val);

                            QUEUE_INT(val);
                            break;
                        }
                        case ID_FVAR:
                        {
                            float val = getfloat(p);

                            if(!(flags&IDF_META))
                                relayf(3, colouryellow, "%s set map variable %s to %s", colourname(ci), text, floatstr(val));

                            QUEUE_FLT(val);
                            break;
                        }
                        case ID_SVAR:
                        case ID_ALIAS:
                        {
                            int vlen = getint(p);
                            if(vlen < 0 || vlen > p.remaining()) break;
                            char *val = newstring(vlen);
                            getstring(val, p, vlen+1);

                            if(!(flags&IDF_META))
                                relayf(3, colouryellow, "%s set map %s %s to %s", colourname(ci), t == ID_ALIAS ? "alias" : "variable", text, val);

                            QUEUE_INT(vlen);
                            QUEUE_STR(val);
                            delete[] val;
                            break;
                        }
                        default: break;
                    }
                    break;
                }

                case N_GETMAP:
                {
                    if(!ci->ready) aiman::refresh(); // a new possible bot host, only once so resending can't force the AI checks every frame
                    ci->ready = true;
                    getmap(ci);
                    break;
                }

                case N_SNAPSHOT:
                {
                    int id = getint(p), size = getint(p);
                    if(ci && m_edit(gamemode)) snapshotmarked(ci, id, size);
                    break;
                }

                case N_NEWMAP:
                {
                    int size = getint(p);
                    getstring(text, p);
                    if(ci->state != CS_EDITING) break;
                    QUEUE_INT(N_NEWMAP);
                    QUEUE_INT(size);
                    if(size >= 0)
                    {
                        const char *name = !strncasecmp(text, "maps/", 5) || !strncasecmp(text, "maps\\", 5) ? text + 5 : text;
                        if(*name && validmapname(name)) formatstring(smapname, "maps/%s", name);
                        else copystring(smapname, "maps/untitled");
                        sents.shrink(0);
                        hasgameinfo = true;
                        mapgameinfo = -1;
                        if(smode) smode->reset();
                        mutate(smuts, mut->reset());
                        QUEUE_STR(smapname);
                    }
                    else QUEUE_STR(text);
                    break;
                }

                case N_SETPRIV:
                {
                    int val = getint(p);
                    getstring(text, p);
                    if(val != 0)
                    {
                        if(text[0])
                        {
                            if(!adminpass[0]) srvmsgf(ci->clientnum, colourred, "Access denied, no administrator password set");
                            else switch(trypasswords(ci, text, adminpass))
                            {
                                case 0: auth::setprivilege(ci, 1, PRIV_ADMINISTRATOR|PRIV_LOCAL); break;
                                case -1: srvmsgf(ci->clientnum, colourred, "Access denied, too many failed attempts, try again in a minute"); break;
                                default: srvmsgf(ci->clientnum, colourred, "Access denied, invalid administrator password"); break;
                            }
                        }
                        else if((ci->privilege&PRIV_TYPE) < PRIV_ELEVATED)
                        {
                            bool fail = false;
                            if(!(mastermask()&MASTERMODE_AUTOAPPROVE))
                            {
                                srvmsgf(ci->clientnum, colourred, "Access denied, you need a \fs\fcpassword/account\fS to \fs\fcelevate privileges\fS");
                                fail = true;
                            }
                            else loopv(clients) if(ci != clients[i] && (clients[i]->privilege&PRIV_TYPE) >= PRIV_ELEVATED)
                            {
                                srvmsgf(ci->clientnum, colourred, "Access denied, there is already another player with elevated privileges");
                                fail = true;
                                break;
                            }
                            if(!fail) auth::setprivilege(ci, 1, PRIV_ELEVATED|PRIV_LOCAL);
                        }
                    }
                    else auth::setprivilege(ci, 0);
                    break; // don't broadcast the password
                }

                case N_AUTHTRY:
                {
                    getstring(text, p);
                    stringz(authname);
                    filterstring(authname, text, true, true, true, true, false, 100);
                    auth::tryauth(ci, authname);
                    break;
                }

                case N_AUTHANS:
                {
                    uint id = (uint)getint(p);
                    getstring(text, p);
                    auth::answerchallenge(ci, id, text);
                    break;
                }

                case N_COPY:
                    ci->cleanclipboard();
                    ci->lastclipboard = totalmillis ? totalmillis : 1;
                    goto genericmsg;

                case N_PASTE:
                    if(ci->state == CS_EDITING) sendclipboard(ci);
                    goto genericmsg;

                case N_CLIPBOARD:
                {
                    int unpacklen = getint(p), packlen = getint(p);
                    ci->cleanclipboard();
                    ci->lastclipboard = totalmillis ? totalmillis : 1;
                    if(ci->state != CS_EDITING)
                    {
                        if(packlen > 0) p.subbuf(packlen);
                        break;
                    }
                    if(packlen <= 0 || packlen > (1<<16) || unpacklen <= 0)
                    {
                        if(packlen > 0) p.subbuf(packlen);
                        packlen = unpacklen = 0;
                        ci->copycost = 1; // the others paste nothing, as the client reckons it
                    }
                    else
                    {
                        if(p.remaining() < packlen) { disconnect_client(sender, DISC_MSGERR); return; }
                        int64_t cost = packededit(ci, type, &p.buf[p.len], packlen, unpacklen);
                        if(cost < 0) { disconnect_client(sender, DISC_OVERFLOW); return; }
                        if(!cost)
                        {
                            p.subbuf(packlen);
                            packlen = unpacklen = 0;
                        }
                        ci->copycost = max(cost, int64_t(1));
                    }
                    packetbuf q(32 + packlen, ENET_PACKET_FLAG_RELIABLE);
                    putint(q, N_CLIPBOARD);
                    putint(q, ci->clientnum);
                    putint(q, unpacklen);
                    putint(q, packlen);
                    if(packlen > 0) p.get(q.subbuf(packlen).buf, packlen);
                    ci->clipboard = q.finalize();
                    ci->clipboard->referenceCount++;
                    break;
                }

                case N_EDITT:
                case N_REPLACE:
                case N_EDITVSLOT:
                case N_FIXINSIDEFACES:
                {
                    int size = msgsizelookup(type);
                    if(size <= 0) { disconnect_client(sender, DISC_MSGERR); return; }
                    loopi(size-1) getint(p);
                    if(p.remaining() < 2) { disconnect_client(sender, DISC_MSGERR); return; }
                    int extra = lilswap(*(const ushort *)p.pad(2));
                    if(p.remaining() < extra) { disconnect_client(sender, DISC_MSGERR); return; }
                    p.pad(extra);
                    if(ci && ci->state != CS_SPECTATOR) QUEUE_MSG;
                    break;
                }

                case N_UNDO:
                case N_REDO:
                case N_EDITPAINT:
                case N_EDITBLOCK:
                {
                    int unpacklen = getint(p), packlen = getint(p);
                    if(!ci || ci->state == CS_SPECTATOR || packlen <= 0 || packlen > (1<<16) || unpacklen <= 0)
                    {
                        if(packlen > 0) p.subbuf(packlen);
                        break;
                    }
                    if(p.remaining() < packlen) { disconnect_client(sender, DISC_MSGERR); return; }
                    int64_t cost = packededit(ci, type, &p.buf[p.len], packlen, unpacklen);
                    if(cost < 0) { disconnect_client(sender, DISC_OVERFLOW); return; }
                    if(!cost) { p.subbuf(packlen); break; }
                    packetbuf q(32 + packlen, ENET_PACKET_FLAG_RELIABLE);
                    putint(q, type);
                    putint(q, ci->clientnum);
                    putint(q, unpacklen);
                    putint(q, packlen);
                    if(packlen > 0) p.get(q.subbuf(packlen).buf, packlen);
                    ci->messages.put(q.buf, q.length());
                    curmsg += q.length();
                    break;
                }

                case N_ADDPRIV:
                {
                    int sn = getint(p), priv = getint(p);
                    clientinfo *cp = (clientinfo *)getinfo(sn);
                    if(!cp)
                    {
                        srvmsgf(ci->clientnum, colourred, "That client does not exist");
                        break;
                    }
                    if(priv != -1 && (priv < PRIV_SUPPORTER || priv > PRIV_ADMINISTRATOR || cp->actortype != A_PLAYER))
                    {
                        srvmsgf(ci->clientnum, colourred, "You may not add that privilege");
                        break;
                    }
                    // nobody but the host and founders gives or changes a standing at or above their own
                    int mine = ci->privilege&PRIV_TYPE;
                    bool outranks = ci->local || mine >= PRIV_LAST || cp == ci;
                    if(!outranks && (cp->privilege&PRIV_TYPE) >= mine)
                    {
                        srvmsgf(ci->clientnum, colourred, "You must be a \fs\fc%s\fS to change that client's privileges", privname((cp->privilege & PRIV_TYPE) + 1));
                        break;
                    }
                    if(priv != -1 && !outranks && priv >= mine)
                    {
                        srvmsgf(ci->clientnum, colourred, "You may only add a privilege below your own");
                        break;
                    }
                    if(priv != -1 && !haspriv(ci, priv, "add that privilege")) break;
                    if(priv == -1)
                    {
                        if(cp->oldprivilege == -1)
                        {
                            srvmsgf(ci->clientnum, colourred, "%s does not have any added privilege", colourname(cp));
                            break;
                        }
                        else
                        {
                            auth::setprivilege(cp, 1, cp->oldprivilege, false, ci);
                            cp->oldprivilege = -1;
                            break;
                        }
                    }
                    if(priv <= (cp->privilege&PRIV_TYPE))
                    {
                        srvmsgf(ci->clientnum, colourred, "%s is already elevated to \fs\fc%s\fS", colourname(cp), privname(cp->privilege));
                        break;
                    }
                    if(cp->oldprivilege == -1) cp->oldprivilege = cp->privilege;
                    auth::setprivilege(cp, 1, priv|PRIV_LOCAL, false, ci);
                    break;
                }

                case -1:
                    conoutf(colouryellow, "[msg error] from: %d, cur: %d, msg: %d, prev: %d", sender, curtype, type, prevtype);
                    disconnect_client(sender, DISC_MSGERR);
                    return;

                case -2:
                    disconnect_client(sender, DISC_OVERFLOW);
                    return;

                default: genericmsg:
                {
                    int size = msgsizelookup(type);
                    if(size <= 0)
                    {
                        conoutf(colouryellow, "[msg error] from: %d, cur: %d, msg: %d, prev: %d", sender, curtype, type, prevtype);
                        disconnect_client(sender, DISC_MSGERR);
                        return;
                    }
                    loopi(size-1) getint(p);
                    if(ci) QUEUE_MSG;
                    break;
                }
            }
            if(verbose > 5) conoutf(colouryellow, "[server] from: %d, cur: %d, msg: %d, prev: %d", sender, curtype, type, prevtype);
        }
        if(keep) keepmessage(ci, type, keptfrom);
    }

    bool serveroption(char *arg)
    {
        if(arg[0] == '-' && arg[1] == 's') switch(arg[2])
        {
            case 'P': copystring(adminpass, &arg[3]); return true;
            case 'k': copystring(serverpass, &arg[3]); return true;
            default: break;
        }
        return false;
    }
};
#undef CPP_GAME_SERVER
