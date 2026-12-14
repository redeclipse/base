struct defendservmode : defendstate, servmode
{
    struct pointname
    {
        int ent;
        string name;
    };

    struct pointsort
    {
        int ent, team;
        float dist;

        static bool compare(const pointsort &x, const pointsort &y)
        {
            if(x.dist < y.dist) return true;
            if(x.dist > y.dist) return false;
            return x.team < y.team; // distance first, then team if equal
        }
    };

    int scoresec;
    bool hasflaginfo;
    vector<pointname> names;

    defendservmode() : scoresec(0), hasflaginfo(false) {}

    void reset()
    {
        defendstate::reset();
        scoresec = 0;
        hasflaginfo = false;
        names.shrink(0);
    }

    const char *pointnamed(int ent)
    {
        if(m_dac_king(gamemode, mutators)) return "Hilltop";
        loopv(names) if(names[i].ent == ent) return names[i].name;
        return "Point";
    }

    void stealaffinity(int n, int team)
    {
        flag &b = flags[n];
        loopv(clients) if(A(clients[i]->actortype, abilities)&(1<<A_A_AFFINITY))
        {
            server::clientinfo *ci = clients[i];
            if(ci->state == CS_ALIVE && ci->team && ci->team == team && insideaffinity(b, ci->o))
                b.enter(ci->team);
        }
        sendaffinity(n);
    }

    void moveaffinity(int team, const vec &oldpos, const vec &newpos)
    {
        if(!team) return;
        loopv(flags)
        {
            flag &b = flags[i];
            bool leave = insideaffinity(b, oldpos),
                 enter = insideaffinity(b, newpos);
            if(leave && !enter && b.leave(team)) sendaffinity(i);
            else if(enter && !leave && b.enter(team)) sendaffinity(i);
            else if(leave && enter && b.steal(team)) stealaffinity(i, team);
        }
    }

    void leaveaffinity(int team, const vec &o)
    {
        moveaffinity(team, o, vec(-1e10f, -1e10f, -1e10f));
    }

    void enteraffinity(int team, const vec &o)
    {
        moveaffinity(team, vec(-1e10f, -1e10f, -1e10f), o);
    }

    void addscore(int i, int team, int points)
    {
        if(!points) return;
        flag &b = flags[i];
        loopvk(clients) if(clients[k]->state == CS_ALIVE && A(clients[k]->actortype, abilities)&(1<<A_A_AFFINITY) && team == clients[k]->team && insideaffinity(b, clients[k]->o))
            givepoints(clients[k], points, m_points(gamemode, mutators), false);
        score &cs = teamscore(team);
        cs.total += points;
        sendf(-1, 1, "ri3", N_SCORE, team, cs.total);
    }

    void update()
    {
        int t = (gamemillis/G(defendinterval))-((gamemillis-(curtime+scoresec))/G(defendinterval));
        if(t < 1) { scoresec += curtime; return; }
        else scoresec = 0;
        loopv(flags)
        {
            flag &b = flags[i];
            if(b.enemy)
            {
                if(!b.owners || !b.enemies)
                {
                    int pts = b.occupy(b.enemy, G(defendpoints)*(b.enemies ? b.enemies : -(1+b.owners))*t, defendcount, m_dac_quick(gamemode, mutators));
                    if(pts > 0) loopvk(clients) if(clients[k]->state == CS_ALIVE && A(clients[k]->actortype, abilities)&(1<<A_A_AFFINITY) && b.owner == clients[k]->team && insideaffinity(b, clients[k]->o))
                        givepoints(clients[k], G(defendpoints), m_points(gamemode, mutators), false);
                }
                sendaffinity(i);
            }
            else if(b.owner)
            {
                if(!m_dac_king(gamemode, mutators) || b.owners)
                {
                    b.points += G(defendpoints)*t;
                    int score = 0;
                    while(b.points >= G(defendhold))
                    {
                        b.points -= G(defendhold);
                        score++;
                    }
                    if(score) addscore(i, b.owner, score);
                }
                sendaffinity(i);
            }
        }
    }

    void sendaffinity(int i, bool interim = false)
    {
        flag &b = flags[i];
        sendf(-1, 1, "ri8", N_INFOAFFIN, i, interim ? -1 : (b.enemy ? b.converted : 0), b.owner, b.owners, b.enemy, b.enemies, b.points);
    }

    void sendaffinity()
    {
        packetbuf p(MAXTRANS, ENET_PACKET_FLAG_RELIABLE);
        initclient(NULL, p, false);
        sendpacket(-1, 1, p.finalize());
    }

    void initclient(clientinfo *ci, packetbuf &p, bool connecting)
    {
        if(!hasflaginfo) return;
        putint(p, N_SETUPAFFIN);
        putint(p, flags.length());
        loopv(flags)
        {
            flag &b = flags[i];
            putint(p, b.ent);
            putint(p, b.kinship);
            putint(p, b.yaw);
            putint(p, b.pitch);
            putint(p, b.converted);
            putint(p, b.owner);
            putint(p, b.enemy);
            loopj(3) putint(p, int(b.o[j]*DMF));
            sendstring(b.name, p);
        }
        loopv(clients)
        {
            clientinfo *oi = clients[i];
            if(!oi || !oi->connected || (ci && oi->clientnum == ci->clientnum) || !oi->lastbuff) continue;
            putint(p, N_SPHY);
            putint(p, oi->clientnum);
            putint(p, SPHY_BUFF);
            putint(p, 1);
        }
    }

    void entergame(clientinfo *ci)
    {
        if(!canplay() || !hasflaginfo || ci->state != CS_ALIVE || !(A(ci->actortype, abilities)&(1<<A_A_AFFINITY))) return;
        enteraffinity(ci->team, ci->o);
    }

    void spawned(clientinfo *ci)
    {
        if(!canplay() || !hasflaginfo || !(A(ci->actortype, abilities)&(1<<A_A_AFFINITY))) return;
        enteraffinity(ci->team, ci->o);
    }

    void leavegame(clientinfo *ci, bool disconnecting = false)
    {
        if(!canplay() || !hasflaginfo || ci->state != CS_ALIVE || !(A(ci->actortype, abilities)&(1<<A_A_AFFINITY))) return;
        leaveaffinity(ci->team, ci->o);
    }

    void died(clientinfo *ci, clientinfo *v)
    {
        if(!canplay() || !hasflaginfo || !(A(ci->actortype, abilities)&(1<<A_A_AFFINITY))) return;
        leaveaffinity(ci->team, ci->o);
    }

    void moved(clientinfo *ci, const vec &oldpos, const vec &newpos)
    {
        if(!canplay() || !hasflaginfo || !(A(ci->actortype, abilities)&(1<<A_A_AFFINITY)) || ci->state != CS_ALIVE) return;
        moveaffinity(ci->team, oldpos, newpos);
    }

    void regen(clientinfo *ci, int &total, int &amt, int &delay)
    {
        if(!canplay() || !hasflaginfo || !G(defendregenbuff) || !ci->lastbuff) return;
        if(G(maxhealth)) total = max(ci->gethealth(gamemode, mutators, true), total);
        if(ci->lastregen && G(defendregendelay)) delay = G(defendregendelay);
        if(G(defendregenextra)) amt += G(defendregenextra);
    }

    void checkclient(clientinfo *ci)
    {
        if(!canplay() || !hasflaginfo || ci->state != CS_ALIVE || m_insta(gamemode, mutators)) return;
        #define defendbuff4 (G(defendbuffing)&4 && b.occupied(m_dac_quick(gamemode, mutators), defendcount) >= G(defendbuffoccupy))
        #define defendbuff1 (G(defendbuffing)&1 && b.owner == ci->team && (!b.enemy || defendbuff4))
        #define defendbuff2 (G(defendbuffing)&2 && b.owner == T_NEUTRAL && (b.enemy == ci->team || defendbuff4))
        if(G(defendbuffing)) loopv(flags)
        {
            flag &b = flags[i];
            if((defendbuff1 || defendbuff2) && (G(defendbuffarea) ? insideaffinity(b, ci->o, G(defendbuffarea)) : true))
            {
                if(!ci->lastbuff) sendf(-1, 1, "ri4", N_SPHY, ci->clientnum, SPHY_BUFF, 1);
                ci->lastbuff = gamemillis;
                return;
            }
        }
        if(ci->lastbuff && (!G(defendbuffing) || gamemillis-ci->lastbuff >= G(defendbuffdelay)))
        {
            ci->lastbuff = 0;
            sendf(-1, 1, "ri4", N_SPHY, ci->clientnum, SPHY_BUFF, 0);
        }
    }

    void setupaffinity()
    {
        bool first = !hasflaginfo;
        defendstate::reset();

        int kinship = m_dac_king(gamemode, mutators) ? 0 : G(defendflags);
        static vector<pointsort> points;
        points.setsize(0);
        vec average(0, 0, 0);
        loopv(sents) if(checkaffinity(i))
        {
            int team = sents[i].attrs[0];
            switch(kinship)
            {
                case 3:
                    if(team && !isteam(gamemode, mutators, team, T_NEUTRAL)) team = T_NEUTRAL;
                    break;
                case 2:
                    if(!isteam(gamemode, mutators, team, T_FIRST)) continue;
                    break;
                case 1:
                    if(team && !isteam(gamemode, mutators, team, T_NEUTRAL)) continue;
                    break;
                case 0: team = T_NEUTRAL; break;
            }
            pointsort &n = points.add();
            n.ent = i;
            n.team = team;
            n.dist = 0;
            bool iszero = average.iszero();
            average.add(sents[i].o);
            if(!iszero) average.mul(0.5f);
        }

        if(!points.empty())
        {
            bool neutral = m_dac_king(gamemode, mutators) || kinship == 0;
            int bases[T_COUNT] = {0};
            loopv(points)
            {
                points[i].dist = sents[points[i].ent].o.squaredist(average);
                bases[points[i].team]++;
            }
            points.sort(pointsort::compare); // centre first

            if(!neutral) loopi(numteams(gamemode, mutators)-1) if(!bases[i+1] || bases[i+1] != bases[i+2])
            { // only equal kinships keep their teams, otherwise all are neutral
                neutral = true;
                break;
            }

            loopv(points)
            {
                srventity &e = sents[points[i].ent];
                addaffinity(points[i].ent, e.o, neutral ? T_NEUTRAL : points[i].team, e.attrs[1], e.attrs[2], pointnamed(points[i].ent));
                if(m_dac_king(gamemode, mutators) || flags.length() >= MAXPARAMS) break; // only need the centre for king
            }
        }

        hasflaginfo = true;
        sendaffinity();
        if(first) loopv(clients) if(clients[i]->state == CS_ALIVE) entergame(clients[i]);
    }

    void parsenames(ucharbuf &p, bool allow)
    {
        int numnames = getint(p);
        if(numnames < 0) return;
        if(allow) names.shrink(0);
        loopi(numnames)
        {
            int ent = getint(p);
            string name;
            getstring(name, p);
            if(p.overread()) break;
            if(!allow || i >= MAXPARAMS) continue;
            filterstring(name, name, false);
            pointname &n = names.add();
            n.ent = ent;
            copystring(n.name, name);
        }
        if(!allow || !hasflaginfo) return;
        loopv(flags) copystring(flags[i].name, pointnamed(flags[i].ent));
        sendaffinity();
    }

    int points(clientinfo *m, clientinfo *v)
    {
        bool isteam = m == v || m->team == v->team;
        int p = isteam ? -1 : 1, q = p;
        loopv(flags) if(insideaffinity(flags[i], m->o)) p += q;
        return p;
    }

    void balance(int oldbalance)
    {
        static vector<int> owners[T_NUM], enemies[T_NUM], modified;
        loopk(T_NUM)
        {
            owners[k].setsize(0);
            enemies[k].setsize(0);
        }
        modified.setsize(0);
        loopv(flags)
        {
            if(isteam(gamemode, mutators, flags[i].owner, T_FIRST))
                owners[clamp(flags[i].owner-T_FIRST, 0, 1)].add(i);
            if(isteam(gamemode, mutators, flags[i].enemy, T_FIRST))
                enemies[clamp(flags[i].enemy-T_FIRST, 0, 1)].add(i);
        }
        loopk(numteams(gamemode, mutators))
        {
            int from = mapbals[oldbalance][k], fromt = from-T_FIRST, to = mapbals[curbalance][k];
            loopv(owners[fromt])
            {
                flags[owners[fromt][i]].owner = to;
                if(modified.find(owners[fromt][i]) < 0) modified.add(owners[fromt][i]);
            }
            loopv(enemies[fromt])
            {
                flags[enemies[fromt][i]].enemy = to;
                if(modified.find(enemies[fromt][i]) < 0) modified.add(enemies[fromt][i]);
            }
        }
        loopv(modified) sendaffinity(modified[i], true);
    }

    // who holds each point, and who is taking it and how far, as everyone's HUD shows
    void objectives(jsonwriter &w)
    {
        w.beginarray("points");
        loopv(flags)
        {
            flag &b = flags[i];
            w.beginobject();
            w.str("id", getprintable(i)); // the letter the HUD shows it by
            w.str("name", b.name);
            w.str("owner", T_STR[clamp(b.owner, 0, T_MAX-1)]);
            if(b.enemy) w.str("enemy", T_STR[clamp(b.enemy, 0, T_MAX-1)]);
            w.num("progress", int(b.occupied(m_dac_quick(gamemode, mutators), defendcount)*100));
            w.endobject();
        }
        w.endarray();
    }
} defendmode;
