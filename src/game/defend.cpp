#include "game.h"
namespace defend
{
    defendstate st;

    VAR(IDF_PERSIST, defendauras, 0, 1, 1);

    ICOMMAND(0, getdefendnum, "b", (int *n), intret(*n >= 0 ? (st.flags.inrange(*n) ? 1 : 0) : st.flags.length()));
    ICOMMAND(0, getdefendowner, "i", (int *n), intret(st.flags.inrange(*n) ? st.flags[*n].owner : -1));
    ICOMMAND(0, getdefendowners, "i", (int *n), intret(st.flags.inrange(*n) ? st.flags[*n].owners : 0));
    ICOMMAND(0, getdefendenemy, "i", (int *n), intret(st.flags.inrange(*n) ? st.flags[*n].enemy : -1));
    ICOMMAND(0, getdefendenemies, "i", (int *n), intret(st.flags.inrange(*n) ? st.flags[*n].enemies : 0));
    ICOMMAND(0, getdefendconverted, "i", (int *n), intret(st.flags.inrange(*n) ? st.flags[*n].converted : 0));
    ICOMMAND(0, getdefendpoints, "i", (int *n), intret(st.flags.inrange(*n) ? st.flags[*n].points : 0));
    ICOMMAND(0, getdefendoccupied, "i", (int *n), floatret(st.flags.inrange(*n) ? (st.flags[*n].enemy ? clamp(st.flags[*n].converted/float(defendcount), 0.f, 1.f) : (st.flags[*n].owner ? 1.f : 0.f)) : 0));

    ICOMMAND(0, getdefendkinship, "i", (int *n), intret(st.flags.inrange(*n) ? st.flags[*n].kinship : -1));
    ICOMMAND(0, getdefendname, "i", (int *n), result(st.flags.inrange(*n) ? st.flags[*n].name : ""));
    ICOMMAND(0, getdefendinside, "isi", (int *n, const char *who), gameent *d = game::getclient(client::parseplayer(who)); intret(d && d->isalive() && st.flags.inrange(*n) && st.insideaffinity(st.flags[*n], d->feetpos()) ? 1 : 0));

    // how far across a point's streak has swept, as its model shows it, -1 when it isn't
    ICOMMAND(0, getdefendstreak, "i", (int *n),
    {
        if(!st.flags.inrange(*n)) { floatret(-1); return; }
        defendstate::flag &b = st.flags[*n];
        if(b.enemies) floatret(game::affinitystreak(1, true)); // again and again while enemies are on it
        else floatret(game::affinitystreak(b.changetime, false)); // once as it changes hands
    });

    bool radarallow(const vec &o, int id, int render, vec &dir, float &dist, bool justtest = false)
    {
        if(!st.flags.inrange(id) || (m_hard(game::gamemode, game::mutators) && !G(radarhardaffinity))) return false;
        if(justtest) return true;
        dir = vec(render > 0 ? st.flags[id].render : st.flags[id].o).sub(o);
        dist = dir.magnitude();
        if(hud::radarlimited(dist)) return false;
        return true;
    }

    bool auraallow(const vec &o, int id, int render, bool justtest)
    {
        if(!defendauras || !aurasurf.check()) return false;

        vec dir(0, 0, 0);
        float dist = -1;
        if(!radarallow(o, id, render, dir, dist, justtest)) return false;
        if(dist > auradist) return false;

        return true;
    }

    bool rimlightallow(const vec &o, int id, int render, bool justtest)
    {
        if(!rimlights || game::affinityrimbright <= 0) return false;

        vec dir(0, 0, 0);
        float dist = -1;
        return radarallow(o, id, render, dir, dist, true); // seen at any distance, unlike the radar
    }

    ICOMMAND(0, getdefendradarallow, "ibi", (int *n, int *v, int *q),
    {
        vec dir(0, 0, 0);
        float dist = -1;
        intret(radarallow(camera1->o, *n, *v, dir, dist, *q != 0) ? 1 : 0);
    });
    ICOMMAND(0, getdefendradardist, "ib", (int *n, int *v),
    {
        vec dir(0, 0, 0);
        float dist = -1;
        if(!radarallow(camera1->o, *n, *v, dir, dist)) return;
        floatret(dist);
    });
    ICOMMAND(0, getdefendradardir, "ib", (int *n, int *v),
    {
        vec dir(0, 0, 0);
        float dist = -1;
        if(!radarallow(camera1->o, *n, *v, dir, dist)) return;
        dir.rotate_around_z(-camera1->yaw*RAD).normalize();
        floatret(-atan2(dir.x, dir.y)/RAD);
    });

    #define LOOPDEFEND(name,op) \
        ICOMMAND(0, loopdefend##name, "iire", (int *count, int *skip, ident *id, uint *body), \
        { \
            if(!m_defend(game::gamemode) || st.flags.empty()) return; \
            loopstart(id, stack); \
            op(st.flags, *count, *skip, \
            { \
                loopiter(id, stack, i); \
                execute(body); \
            }); \
            loopend(id, stack); \
        }); \
        ICOMMAND(0, loopdefend##name##if, "iiree", (int *count, int *skip, ident *id, uint *cond, uint *body), \
        { \
            if(!m_defend(game::gamemode) || st.flags.empty()) return; \
            loopstart(id, stack); \
            op(st.flags, *count, *skip, \
            { \
                loopiter(id, stack, i); \
                if(executebool(cond)) execute(body); \
            }); \
            loopend(id, stack); \
        }); \
        ICOMMAND(0, loopdefend##name##while, "iiree", (int *count, int *skip, ident *id, uint *cond, uint *body), \
        { \
            if(!m_defend(game::gamemode) || st.flags.empty()) return; \
            loopstart(id, stack); \
            op(st.flags, *count, *skip, \
            { \
                loopiter(id, stack, i); \
                if(!executebool(cond)) break; \
                execute(body); \
            }); \
            loopend(id, stack); \
        });
    LOOPDEFEND(,loopcsv);
    LOOPDEFEND(rev,loopcsvrev);

    int hasaffinity(gameent *d)
    {
        if(!d->isalive()) return 0;
        int n = 0;
        loopv(st.flags) if(st.insideaffinity(st.flags[i], d->feetpos())) n++;
        return n;
    }

    void preload()
    {
        preloadmodel("props/point");
    }

    static vec skewcolour(int owner, int enemy, float occupy)
    {
        vec colour = vec::fromcolor(TEAM(owner, colour));
        if(enemy)
        {
            int team = owner && enemy && !m_dac_quick(game::gamemode, game::mutators) ? T_NEUTRAL : enemy;
            int timestep = totalmillis%1000;
            float amt = clamp((timestep <= 500 ? timestep/500.f : (1000-timestep)/500.f)*occupy, 0.f, 1.f);
            colour.lerp(vec::fromcolor(TEAM(team, colour)), amt);
        }
        return colour;
    }

    void spectvobjectives(vector<spectv::objective> &objs)
    {
        loopv(st.flags)
        {
            defendstate::flag &f = st.flags[i];
            spectv::objective &o = objs.add();
            o.o = f.o;
            o.contested = f.enemies > 0;
            o.radius = G(defendarea);
        }
    }

    DEFUIVARS(defend, SURFACE_WORLD, -1.f, 0.f, 1.f, 4.f, 512.f, 0.f, 0.f);

    void checkui()
    {
        if(defendui < 0) return;

        loopv(st.flags)
        {
            defendstate::flag &f = st.flags[i];

            vec curpos = vec(f.render).addz(enttype[AFFINITY].radius * 0.375f);
            MAKEUI(defend, i, true, curpos);
        }
    }

    // whether the point buffs a team, as the server tests it
    static bool buffsteam(defendstate::flag &f, int team)
    {
        if(!defendbuffing || m_insta(game::gamemode, game::mutators)) return false;
        bool occupied = defendbuffing&4 && f.occupied(m_dac_quick(game::gamemode, game::mutators), defendcount) >= defendbuffoccupy;
        if(defendbuffing&1 && f.owner == team && (!f.enemy || occupied)) return true;
        return defendbuffing&2 && f.owner == T_NEUTRAL && (f.enemy == team || occupied);
    }

    void render()
    {
        loopv(st.flags)
        {
            defendstate::flag &b = st.flags[i];
            modelstate mdl;
            float occupy = b.occupied(m_dac_quick(game::gamemode, game::mutators), defendcount);
            vec effect = skewcolour(b.owner, b.enemy, occupy);
            int colour = effect.tohexcolor();

            loopk(MAXMDLMATERIALS) mdl.material[k] = bvec::fromcolor(effect);
            mdl.anim = ANIM_MAPMODEL|ANIM_LOOP;
            mdl.flags = MDL_CULL_VFC|MDL_CULL_OCCLUDED;
            mdl.yaw = b.yaw;
            mdl.o = b.render;

            if(auraallow(camera1->o, i)) game::setaura(mdl, mdl.o, effect, true);
            if(rimlightallow(camera1->o, i)) game::setrimlight(mdl, effect, game::affinityrimbright, game::affinityrimsharp, game::affinityrimglow);
            if(b.enemies) game::setaffinitystreak(mdl, effect, 1, true); // again and again while enemies are on it
            else game::setaffinitystreak(mdl, effect, b.changetime, false); // once as it changes hands
            rendermodel("props/point", mdl);

            float blend = camera1->o.distrange(b.o, game::affinityfadeat, game::affinityfadecut);
            part_explosion(b.o, 3, PART_GLIMMERY, 1, colour, 1, blend);
            part_create(PART_HINT_SOFT, 1, b.o, colour, 6, blend);

            // where the point is secured and where it buffs, as the server tests them from the feet
            int buffteam = 0, viewteam = game::viewer()->team; // only its own team sees a buff ring, and a spectator sees either team's
            if(buffsteam(b, viewteam)) buffteam = viewteam;
            else if(game::viewall()) buffteam = b.owner != T_NEUTRAL && buffsteam(b, b.owner) ? b.owner : (b.enemy != T_NEUTRAL && buffsteam(b, b.enemy) ? b.enemy : 0);
            game::addaffinityrings(b.owner, effect, b.o, defendarea, defendarea, buffteam, b.o, defendbuffarea, defendbuffarea);
        }
    }


    void adddynlights()
    {
        loopv(st.flags)
        {
            defendstate::flag &f = st.flags[i];
            float occupy = f.occupied(m_dac_quick(game::gamemode, game::mutators), defendcount);
            adddynlight(vec(f.o).addz(2), enttype[AFFINITY].radius, skewcolour(f.owner, f.enemy, occupy), 0, 0, L_NOSHADOW|L_NODYNSHADOW);
        }
    }

    void reset()
    {
        st.reset();
    }

    struct DefendSort;
    vector<DefendSort> defendsort;

    struct DefendSort
    {
        static vec average;

        int ent, team;
        float dist;
        vec pos;

        DefendSort() : ent(-1), team(T_NEUTRAL), dist(0), pos(0) {}
        DefendSort(int n, int t, const vec &o) : ent(n), team(t), dist(0), pos(o)
        {
            bool iszero = DefendSort::average.iszero();
            DefendSort::average.add(o);
            if(!iszero) DefendSort::average.mul(0.5f);
        }
        ~DefendSort() {}

        static bool compare(const DefendSort &x, const DefendSort &y)
        {
            if(x.dist < y.dist) return true;
            if(x.dist > y.dist) return false;
            return x.team < y.team; // distance first, then team if equal
        }

        static void reset()
        {
            defendsort.shrink(0);
            DefendSort::average = vec(0);
        }

        static void process(int kinship)
        {
            bool neutral = m_dac_king(game::gamemode, game::mutators) || kinship == 0;
            int bases[T_COUNT] = {0};
            loopv(defendsort)
            {
                DefendSort &d = defendsort[i];
                d.dist = d.pos.squaredist(DefendSort::average);
                bases[d.team]++;
            }

            defendsort.sort(DefendSort::compare); // sort with center first

            if(!neutral) loopi(numteams(game::gamemode, game::mutators)-1) if(!bases[i+1] || (bases[i+1] != bases[i+2]))
            { // check equal kinships otherwise set all neutral
                neutral = true;
                break;
            }

            loopv(defendsort)
            {
                DefendSort &d = defendsort[i];
                gameentity &e = *(gameentity *)entities::ents[d.ent];

                defformatstring(alias, "point_%d", e.attrs[5]);
                const char *name = m_dac_king(game::gamemode, game::mutators) ? "Hilltop" : getalias(alias);
                if(!name || !*name) name = "Point";

                st.addaffinity(d.ent, d.pos, neutral ? T_NEUTRAL : d.team, e.attrs[1], e.attrs[2], name);

                if(m_dac_king(game::gamemode, game::mutators)) break; // only need the center for king
            }
        }
    };

    vec DefendSort::average = vec(0);

    void setup()
    {
        int kinship = m_dac_king(game::gamemode, game::mutators) ? 0 : defendflags;

        DefendSort::reset();

        loopv(entities::ents) if(entities::ents[i]->type == AFFINITY)
        {
            gameentity &e = *(gameentity *)entities::ents[i];
            if(!entities::isallowed(e)) continue;

            int team = e.attrs[0];
            switch(kinship)
            {
                case 3:
                    if(team && !isteam(game::gamemode, game::mutators, team, T_NEUTRAL)) team = T_NEUTRAL;
                    break;
                case 2:
                    if(!isteam(game::gamemode, game::mutators, team, T_FIRST)) continue;
                    break;
                case 1:
                    if(team && !isteam(game::gamemode, game::mutators, team, T_NEUTRAL)) continue;
                    break;
                case 0: team = T_NEUTRAL; break;
            }

            defendsort.add(DefendSort(i, team, e.o));
        }

        if(defendsort.empty()) return; // map doesn't seem to support this mode at all..

        DefendSort::process(kinship);

        loopv(entities::ents) ((gameentity *)entities::ents[i])->affinity = -1;
        loopv(st.flags)
        {
            defendstate::flag &f = st.flags[i];
            if(!entities::ents.inrange(f.ent)) continue;
            ((gameentity *)entities::ents[f.ent])->affinity = i;
        }
    }

    void sendaffinity(packetbuf &p)
    {
        putint(p, N_SETUPAFFIN);
        putint(p, st.flags.length());
        loopv(st.flags)
        {
            defendstate::flag &b = st.flags[i];
            putint(p, b.ent);
            putint(p, b.kinship);
            putint(p, b.yaw);
            putint(p, b.pitch);
            loopj(3) putint(p, int(b.o[j]*DMF));
            sendstring(b.name, p);
        }
    }

    void parseaffinity(ucharbuf &p)
    {
        int numflags = getint(p);
        if(numflags < 0) return;
        while(st.flags.length() > numflags) st.flags.pop();
        loopi(numflags)
        {
            int ent = getint(p), kin = getint(p), yaw = getint(p), pitch = getint(p), converted = getint(p), owner = getint(p), enemy = getint(p);
            vec o;
            loopj(3) o[j] = getint(p)/DMF;
            string name;
            getstring(name, p);
            if(p.overread()) break;
            if(i >= MAXPARAMS) continue;
            while(!st.flags.inrange(i)) st.flags.add();
            st.initaffinity(i, ent, clamp(kin, int(T_NEUTRAL), int(T_MAX-1)), yaw, pitch, o, clamp(owner, int(T_NEUTRAL), int(T_MAX-1)), clamp(enemy, int(T_NEUTRAL), int(T_MAX-1)), converted, name);
        }
    }

    void buildevent(defendstate::flag &b, int i, const char *action, int owner, int enemy, int converted)
    {
        gamelog *log = new gamelog(GAMELOG_EVENT);
        log->addlist("args", "type", "defend");
        log->addlist("args", "action", action);
        log->addlist("args", "flags", GAMELOG_F_BROADCAST);
        log->addlist("args", "affinity", i);
        log->addlist("args", "oldowner", b.owner);
        log->addlist("args", "owner", owner);
        log->addlist("args", "oldenemy", b.enemy);
        log->addlist("args", "enemy", enemy);
        log->addlist("args", "oldconverted", b.converted);
        log->addlist("args", "converted", converted);
        log->addlist("args", "colour", colourgrey);
        log->addlistf("args", "console", "Team %s secured \fw\f($pointtex)%s", game::colourteam(owner), b.name);

        gameent *d = NULL;
        int numdyns = game::numdynents();
        loopi(numdyns) if((d = (gameent *)game::iterdynents(i)) && d->isalive() && d->actortype < A_ENEMY && st.insideaffinity(b, d->feetpos()))
            log->addclient("client", d);

        if(!log->push()) DELETEP(log);
    }

    void updateaffinity(int i, int owner, int owners, int enemy, int enemies, int converted, int points)
    {
        if(!st.flags.inrange(i)) return;
        owner = clamp(owner, int(T_NEUTRAL), int(T_MAX-1));
        enemy = clamp(enemy, int(T_NEUTRAL), int(T_MAX-1));
        defendstate::flag &b = st.flags[i];
        if(converted >= 0)
        {
            if(owner)
            {
                if(b.owner != owner)
                {
                    if(game::dynlighteffects) adddynlight(b.o, enttype[AFFINITY].radius*2, vec::fromcolor(TEAM(owner, colour)).mul(2.f), 500, 250, L_NOSHADOW|L_NODYNSHADOW);
                    buildevent(b, i, "secure", owner, enemy, converted);
                }
            }
            else if(b.owner) buildevent(b, i, "overthrow", owner, enemy, converted);
            if(b.owner != owner) b.changetime = lastmillis;
            b.converted = converted;
        }
        b.owner = owner;
        b.owners = owners;
        b.enemy = enemy;
        b.enemies = enemies;
        b.points = points;
    }

    void setscore(int team, int total)
    {
        hud::teamscore(team).total = total;
    }

    bool getpos(int idx, vec &o)
    {
        if(!st.flags.inrange(idx)) return false;
        o = st.flags[idx].o;
        return true;
    }

    bool aicheck(gameent *d, ai::aistate &b)
    {
        return false;
    }

    // how far around the point a team is buffed by it, or 0 when it isn't or buffs anywhere
    static float aibuffarea(defendstate::flag &f, int team)
    {
        return defendbuffarea > 0 && buffsteam(f, team) ? defendbuffarea : 0;
    }

    void aifind(gameent *d, ai::aistate &b, vector<ai::interest> &interests)
    {
        if(d->actortype != A_BOT) return;
        vec pos = d->feetpos();
        loopvj(st.flags)
        {
            defendstate::flag &f = st.flags[j];
            bool regen = !m_regen(game::gamemode, game::mutators) || d->health >= d->gethealth(game::gamemode, game::mutators);
            static vector<int> targets; // build a list of others who are interested in this
            targets.setsize(0);

            if(!m_gsp2(game::gamemode, game::mutators))
            {
                ai::checkothers(targets, d, ai::AI_S_DEFEND, ai::AI_T_AFFINITY, j, d->actortype < A_ENEMY);
                gameent *e = NULL;
                int numdyns = game::numdynents();
                loopi(numdyns) if((e = (gameent *)game::iterdynents(i)) && !e->ai && e->state == CS_ALIVE && d->team == e->team)
                {
                    if(targets.find(e->clientnum) < 0 && st.insideaffinity(f, e->feetpos())) // standing where it's secured
                        targets.add(e->clientnum);
                }
            }
            if((!regen && f.owner == d->team) || (targets.empty() && (f.owner != d->team || f.enemy)))
            {
                ai::interest &n = interests.add();
                n.state = ai::AI_S_DEFEND;
                n.node = ai::closestwaypoint(f.o, ai::CLOSEDIST, false);
                n.target = j;
                n.targtype = ai::AI_T_AFFINITY;
                n.setscore(pos.dist(f.o), G(aigoalobjective)/ai::objectivefocus(d)*(!regen ? G(aigoalheal) : 1.f));
                n.tolerance = 0.5f;
                n.team = true;
                n.acttype = ai::AI_A_PROTECT;
            }
        }
    }

    bool aidefense(gameent *d, ai::aistate &b)
    {
        if(!st.flags.inrange(b.target)) return false;
        
        defendstate::flag &f = st.flags[b.target];
        bool regen = d->actortype != A_BOT || !m_regen(game::gamemode, game::mutators) || d->health >= d->gethealth(game::gamemode, game::mutators);
        int walk = regen && f.owner == d->team && !f.enemy ? 1 : 0;

        if(!m_gsp2(game::gamemode, game::mutators) && walk)
        {
            int teammembers = 1;
            static vector<int> targets; // build a list of others who are interested in this
            targets.setsize(0);
            ai::checkothers(targets, d, ai::AI_S_DEFEND, ai::AI_T_AFFINITY, b.target, d->actortype < A_ENEMY);
            if(d->actortype == A_BOT)
            {
                gameent *e = NULL;
                int numdyns = game::numdynents();
                float buff = aibuffarea(f, d->team); // teammates where it buffs them are looking after it, or near enough when it doesn't
                loopi(numdyns) if((e = (gameent *)game::iterdynents(i)) && d->team == e->team)
                {
                    teammembers++;
                    if(e->state != CS_ALIVE || e->ai || targets.find(e->clientnum) < 0) continue;
                    if(st.insideaffinity(f, e->feetpos(), buff > 0 ? max(buff, defendarea) : defendarea*2)) targets.add(e->clientnum);
                }
            }
            if(targets.length() >= teammembers*0.5f)
            {
                if(lastmillis-b.millis >= (201-d->skill)*33)
                {
                    d->ai->tryreset = true; // re-evaluate so as not to herd
                    return true;
                }
                else walk = 2;
            }
        }

        // stand where it's secured, and keep within where it buffs us when it does
        float buff = aibuffarea(f, d->team);
        return ai::defense(d, b, f.o, defendarea, buff > 0 ? max(buff, defendarea) : defendarea*(walk+2), m_dac_king(game::gamemode, game::mutators) ? 0 : walk);
    }

    bool aicheckpos(gameent *d, ai::aistate &b)
    {   // routes end at the nearest waypoint, so walk into the point
        if(b.override || !st.flags.inrange(b.target)) return false; // wandering so as not to herd
        defendstate::flag &f = st.flags[b.target];
        float dist = f.o.dist(d->feetpos());
        if(dist > ai::CLOSEDIST || dist <= defendarea * 0.5f) return false; // well inside where it's secured
        d->ai->spot = f.o;
        d->ai->targnode = -1;
        return true;
    }

    bool aitask(gameent *d, ai::aistate &b, vec &pos, float &radius)
    { // a point is secured or defended from anywhere inside it
        if(!st.flags.inrange(b.target)) return false;
        pos = st.flags[b.target].o;
        radius = defendarea;
        return true;
    }

    bool aipursue(gameent *d, ai::aistate &b)
    {
        b.type = ai::AI_S_DEFEND;
        return aidefense(d, b);
    }

    void removeplayer(gameent *d)
    {
    }
}
