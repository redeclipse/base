// server-side ai manager
namespace aiman
{
    int lastcheck = 0;
    bool oldcancheck = false, hostsmarked = false;

    void intermission()
    {
        loopv(clients)
        {
            clientinfo *ci = clients[i];
            if(ci->actortype != A_JANITOR || ci->state != CS_ALIVE) continue;
            suicideevent ev;
            ev.flags = HIT_JANITOR;
            ev.process(ci); // process death immediately
        }
    }

    int botrnd(clientinfo *ci, int t, int m, int r = 0)
    {
        if(G(botcolourseed)&t) return ci->colours[r % 2] % m;
        return rnd(m);
    }

    int hostsample(clientinfo *ci)
    { // the server's own measure where there is one, as a client can report any ping
        int rtt = getclientrtt(ci->clientnum);
        return rtt >= 0 ? rtt : ci->ping;
    }

    int hostlatency(clientinfo *ci)
    {
        return ci->latency.count ? ci->latency.median() : hostsample(ci);
    }

    float clientbotscore(clientinfo *ci)
    {
        return (ci->bots.length() * G(aihostnum)) + (hostlatency(ci) * G(aihostping));
    }

    bool aihostable(clientinfo *ci)
    { // a connected player whose game has the map loaded can run bots
        return ci->clientnum >= 0 && ci->actortype == A_PLAYER && ci->online && ci->isready();
    }

    clientinfo *findaiclient(clientinfo *exclude = NULL)
    {
        clientinfo *least = NULL;
        loopv(clients)
        {
            clientinfo *ci = clients[i];
            if(!aihostable(ci) || ci == exclude) continue;
            if(!least || clientbotscore(ci) < clientbotscore(least)) least = ci;
        }
        return least;
    }

    int getlimit(int type = A_BOT)
    {
        if(type >= A_ENEMY) return type >= A_ENVIRONMENT ? MAXAI : G(enemylimit);
        if(m_coop(gamemode, mutators))
        {
            int people = numclients(-1, true, -1), numt = numteams(gamemode, mutators) - 1;
            return min(int(ceilf(people * numt * G(coopbalance))), MAXAI);
        }
        return G(botlimit);
    }

    float skillscale(clientinfo *ci)
    {
        float scale = A(ci->actortype, aiskillscale);
        if(ci->actortype != A_BOT || m_coop(gamemode, mutators)) scale *= A(ci->actortype, aiskillenemy);
        return scale;
    }

    // the range an actor's skill is picked from before it is scaled, false for the tier above any range
    bool getskillrange(clientinfo *ci, int &n, int &m)
    {
        #define SKILLTIER(id, name) case SKILL_##id: n = A(ci->actortype, aiskill##name##min); m = A(ci->actortype, aiskill##name##max); break;
        switch(G(aiskill))
        {
            SKILLTIER(DUMMY, dummy)
            SKILLTIER(ROOKIE, rookie)
            SKILLTIER(REGULAR, regular)
            SKILLTIER(VETERAN, veteran)
            SKILLTIER(ELITE, elite)
            default: return false;
        }
        #undef SKILLTIER
        if(n > m) swap(n, m);
        return true;
    }

    int scaleskill(int skill, float scale)
    { // only the aimbot tier goes above 100
        return int(clamp(roundf(skill * scale), 1.f, 100.f));
    }

    void setskill(clientinfo *ci, bool init, bool reroll)
    {
        int n = 101, m = 101, skill = 101;
        if(getskillrange(ci, n, m))
        {
            float scale = skillscale(ci);
            skill = !init && !reroll && ci->skill >= scaleskill(n, scale) && ci->skill <= scaleskill(m, scale) ?
                ci->skill : scaleskill(n + botrnd(ci, 2, m - n + 1), scale);
        }
        if(ci->skill == skill) return;
        ci->skill = skill;
        if(!init && !ci->aireinit) ci->aireinit = 1;
    }

    void reskillall()
    { // tiers can share an end, so everyone picks again even when still within range
        loopv(clients) if(clients[i]->actortype > A_PLAYER && clients[i]->ownernum >= 0) setskill(clients[i], false, true);
    }

    bool addai(int type, int ent)
    {
        int count = 0, limit = getlimit(type);
        if(!limit) return false;

        loopv(clients) if(clients[i]->actortype == type)
        {
            clientinfo *ci = clients[i];
            if(ci->ownernum < 0)
            { // reuse a slot that was going to removed
                clientinfo *owner = findaiclient();
                if(!owner) return false;
                ci->ownernum = owner->clientnum;
                ci->ping = owner->ping;
                owner->bots.add(ci);
                ci->aireinit = 1;
                ci->actortype = type;
                ci->spawnpoint = ent;
                return true;
            }

            if(++count >= limit) return false;
        }

        int cn = addclient(ST_REMOTE);
        if(cn >= 0)
        {
            clientinfo *ci = (clientinfo *)getinfo(cn);
            if(ci)
            {
                ci->clientnum = cn;
                clientinfo *owner = findaiclient();
                ci->ownernum = owner ? owner->clientnum : -1;
                if(owner)
                {
                    ci->ping = owner->ping;
                    owner->bots.add(ci);
                }
                ci->aireinit = 2;
                ci->actortype = type;
                ci->spawnpoint = ent;
                clients.add(ci);
                ci->lasttimeplayed = totalmillis;
                loopk(2) ci->colours[k] = rnd(0xFFFFFF);
                ci->model = botrnd(ci, 4, PLAYERTYPES);
                if(ci->actortype == A_BOT && botrnd(ci, 4, 100, 1) < G(botlefthanded)) ci->model |= PLAYERMODEL_LEFT;
                setskill(ci, true);
                copystring(ci->name, A(ci->actortype, vname), MAXNAMELEN);
                ci->loadweap.shrink(0);

                if(ci->actortype == A_BOT)
                {
                    vector<char *> list;

                    explodelist(ci->playerbody() ? G(botfemalenames) : G(botmalenames), list);

                    while(!list.empty())
                    {
                        int r = botrnd(ci, 1, list.length(), 1);
                        char *name = list[r];
                        loopv(clients) if(clients[i] != ci && !strcasecmp(name, clients[i]->name))
                        {
                            list.remove(r);
                            DELETEA(name);
                            break;
                        }
                        if(name)
                        {
                            copystring(ci->name, name, MAXNAMELEN);
                            if(G(botrandomcase) && rnd(G(botrandomcase)))
                                ci->name[0] = iscubeupper(ci->name[0]) ? cubelower(ci->name[0]) : cubeupper(ci->name[0]);
                            break;
                        }
                    }
                    list.deletearrays();

                    vector<int> weaplist;
                    loopi(W_LOADOUT) weaplist.add(W_OFFSET+i);
                    while(!weaplist.empty())
                    {
                        int iter = botrnd(ci, 8, weaplist.length(), rnd(2));
                        ci->loadweap.add(weaplist[iter]);
                        weaplist.remove(iter);
                    }
                }

                loopj(2)
                {
                    const char *itemlist = NULL;
                    if(ci->actortype == A_JANITOR) itemlist = j ? NULL : G(janitorvanities);
                    else if(ci->actortype == A_BOT)
                    {
                        if(j) itemlist = ci->playerbody() ? G(botfemalemixers) : G(botmalemixers);
                        else itemlist = ci->playerbody() ? G(botfemalevanities) : G(botmalevanities);
                    }

                    if(itemlist && *itemlist)
                    {
                        vector<char *> list;
                        explodelist(itemlist, list);
                        while(!list.empty())
                        {
                            int r = botrnd(ci, 1, list.length());
                            char *name = list[r];
                            if(!name || !*name)
                            {
                                list.remove(r);
                                DELETEA(name);
                                continue;
                            }
                            if(j) ci->setmixer(name);
                            else ci->setvanity(name);
                            break;
                        }
                        list.deletearrays();
                    }
                }

                ci->state = CS_DEAD;
                ci->team = type == A_BOT ? T_NEUTRAL : (type >= A_ENVIRONMENT ? T_ENVIRONMENT : T_ENEMY);
                ci->online = ci->connected = ci->ready = true;
                webapi::join(ci); // so the Event feed's scoreboards have them as /players does

                return true;
            }

            delclient(cn);
        }

        return false;
    }

    void deleteai(clientinfo *ci)
    {
        if(ci->actortype == A_PLAYER) return;
        int cn = ci->clientnum;
        loopv(clients) if(clients[i] != ci)
        {
            loopvk(clients[i]->fraglog) if(clients[i]->fraglog[k] == ci->clientnum)
                clients[i]->fraglog.remove(k--);
            if(clients[i]->lasthacker == ci->clientnum) clients[i]->lasthacker = -1;
        }
        if(smode) smode->leavegame(ci, true);
        mutate(smuts, mut->leavegame(ci, true));
        savescore(ci);
        webapi::leave(ci, DISC_NONE);
        sendf(-1, 1, "ri3", N_DISCONNECT, cn, DISC_AI);
        clientinfo *owner = (clientinfo *)getinfo(ci->ownernum);
        if(owner) owner->bots.removeobj(ci);
        clients.removeobj(ci);
        delclient(cn);
    }

    bool delai(int type, bool skip)
    {
        bool retry = false;
        loopvrev(clients) if(clients[i]->actortype == type && clients[i]->ownernum >= 0)
        {
            if(!skip || clients[i]->state == CS_DEAD || clients[i]->state == CS_WAITING)
            {
                deleteai(clients[i]);
                return true;
            }
            else if(skip && !retry) retry = true;
        }
        if(skip && retry) delai(type, false);
        return false;
    }

    void reinitai(clientinfo *ci)
    {
        if(ci->actortype == A_PLAYER) return;

        if(ci->ownernum < 0) deleteai(ci);
        else if(ci->aireinit >= 1)
        {
            if(ci->aireinit == 2) loopk(W_MAX) loopj(2) ci->weapshots[k][j].reset();

            sendf(-1, 1, "ri6si4ssiv", N_INITAI, ci->clientnum, ci->ownernum, ci->actortype, ci->spawnpoint, ci->skill, ci->name, ci->team, ci->colours[0], ci->colours[1], ci->model, ci->vanity, ci->mixer, ci->loadweap.length(), ci->loadweap.length(), ci->loadweap.getbuf());

            if(ci->aireinit == 2)
            {
                waiting(ci, DROP_RESET);
                if(smode) smode->entergame(ci);
                mutate(smuts, mut->entergame(ci));
            }
            else if(ci->state == CS_SPECTATOR) spectate(ci, false);

            ci->aireinit = 0;
        }
        else if(ci->state == CS_SPECTATOR) spectate(ci, false);
    }

    void shiftai(clientinfo *ci, clientinfo *owner = NULL)
    {
        clientinfo *prevowner = (clientinfo *)getinfo(ci->ownernum);
        if(prevowner) prevowner->bots.removeobj(ci);
        if(!owner) { ci->aireinit = 0; ci->ownernum = -1; }
        else if(ci->ownernum != owner->clientnum)
        {
            ci->aireinit = 1;
            ci->ownernum = owner->clientnum;
            ci->ping = owner->ping; // a bot shows its host's ping
            owner->bots.add(ci);
            ci->timesync = false; // its events now come stamped with the new owner's clock; what is queued was converted already and still holds
        }
    }

    void removeai(clientinfo *ci, bool complete)
    { // either schedules a removal, or someone else to assign to
        loopvrev(ci->bots) shiftai(ci->bots[i], complete ? NULL : findaiclient(ci));
    }

    bool reassignai()
    { // moves one bot off a host whose score is over one bot's worth above the least loaded, so no move can be undone by the next
        // a host over that is marked, and gives up a bot only once one is dead or waiting, or once it has been over for aihostlivewait
        clientinfo *lo = NULL;
        float loscore = 0;
        loopv(clients)
        {
            clientinfo *ci = clients[i];
            if(!aihostable(ci)) { ci->hostmarked = 0; continue; }
            float score = clientbotscore(ci);
            if(!lo || score < loscore) { lo = ci; loscore = score; }
        }
        hostsmarked = false;
        if(!lo) return false;

        float shift = max(G(aihostshift), G(aihostnum));
        clientinfo *hi = NULL, *bot = NULL;
        float hiscore = 0;
        loopv(clients)
        {
            clientinfo *ci = clients[i];
            if(!aihostable(ci)) continue;
            float score = clientbotscore(ci);
            if(ci == lo || ci->bots.empty() || score - loscore <= shift) { ci->hostmarked = 0; continue; }
            if(!ci->hostmarked) ci->hostmarked = max(totalmillis, 1);
            hostsmarked = true;
            clientinfo *pick = NULL;
            loopvjrev(ci->bots) if(ci->bots[j]->state == CS_DEAD || ci->bots[j]->state == CS_WAITING)
            { // nothing in play to interrupt
                pick = ci->bots[j];
                break;
            }
            if(!pick && G(aihostlivewait) && totalmillis - ci->hostmarked >= G(aihostlivewait)) pick = ci->bots.last();
            if(pick && (!hi || score > hiscore)) { hi = ci; hiscore = score; bot = pick; }
        }
        if(!bot) return false;
        shiftai(bot, lo);
        return true;
    }

    void balanceai()
    {
        int numbots = 0;
        loopv(clients) if(clients[i]->actortype > A_PLAYER && clients[i]->ownernum >= 0) numbots++;
        loopi(numbots) if(!reassignai()) break; // every move lowers the spread, the cap only guards against float rounding
    }

    void checksetup()
    {
        int numbots = 0, numenemies = 0, blimit = getlimit(A_BOT), elimit = getlimit(A_ENEMY);
        loopv(clients) if(clients[i]->actortype > A_PLAYER && clients[i]->ownernum >= 0)
        {
            clientinfo *ci = clients[i];
            if(ci->actortype == A_BOT && ++numbots >= blimit) { shiftai(ci, NULL); continue; }
            if(ci->team == T_ENEMY && ++numenemies >= elimit) { shiftai(ci, NULL); continue; }
            setskill(ci);
        }

        int people = numclients(-1, true, -1), balance = people, numt = numteams(gamemode, mutators);
        if(m_coop(gamemode, mutators))
        {
            numt--; // filter out the human team
            balance += int(ceilf(people *numt * G(coopbalance)));
            balance += G(botoffset) * numt;
        }
        else if(!G(aibots)) balance = 0; // whatever the fill or offset
        else if(m_bots(gamemode) && blimit > 0)
        {
            int bb = m_botbal(gamemode, mutators);
            switch(bb)
            {
                case -1: balance = max(people, G(numplayers)); break; // use distributed map players
                case  0: balance = 0; break; // no bots
                default: balance = max(people, bb); break; // balance to at least this
            }
            balance += G(botoffset) * numt;

            if(!m_duke(gamemode, mutators) && G(botbalancescale) != 1) balance = int(ceilf(balance * G(botbalancescale)));

            if(balance > 0 && m_team(gamemode, mutators))
            { // skew this if teams are unbalanced
                int plrs[T_NUM] = {0}, highest = -1, bots = 0, offset = balance%numt; // we do this because humans can unbalance in odd ways
                if(offset) balance += numt-offset;

                loopv(clients) if(isteam(gamemode, mutators, clients[i]->team, T_FIRST))
                {
                    if(clients[i]->actortype == A_BOT)
                    {
                        bots++;
                        continue;
                    }
                    int team = clients[i]->team - T_FIRST;
                    plrs[team]++;
                    if(highest < 0 || plrs[team] > plrs[highest]) highest = team;
                }

                if(highest >= 0) loopi(numt) if(i != highest && plrs[i] < plrs[highest]) loopj(plrs[highest]-plrs[i])
                {
                    if(bots > 0) bots--;
                    else balance++;
                }
            }
        }
        else balance += G(botoffset) * numt;

        int bots = balance - people;
        if(bots > blimit) balance -= bots - blimit;
        if(numt > 1 && (balance%numt) != 0) balance -= balance % numt;

        if(balance > 0)
        {
            while(numclients(-1, true, A_BOT) < balance) if(!addai(A_BOT)) break;
            while(numclients(-1, true, A_BOT) > balance) if(!delai(A_BOT)) break;
            loopvrev(clients)
            {
                clientinfo *ci = clients[i];
                if(ci->actortype == A_BOT && ci->ownernum >= 0)
                {
                    int teamb = chooseteam(ci, ci->team);
                    if(ci->team != teamb) setteam(ci, teamb, TT_RESETX);
                }
            }
        }
        else clearai(1);
    }

    void checkjanitors()
    {
        int numjanitors = 0, maxjanitors = min(G(janitorlimit), int(ceilf(numclients(-1, true, A_BOT) * G(janitorbalance))));
        loopvrev(clients) if(clients[i]->actortype == A_JANITOR) numjanitors++;

        if(numjanitors == maxjanitors) return;

        if(numjanitors > maxjanitors)
        {
            loopvrev(clients) if(clients[i]->actortype == A_JANITOR)
            {
                deleteai(clients[i]);
                if(--numjanitors <= maxjanitors) break;
            }

            return;
        }

        vector<int> candidates[2];
        int count = 0;
        loopvj(sents) if(sents[j].type == ACTOR)
        {
            if(!servermapvariant(sents[j].attrs[enttype[sents[j].type].mvattr])) continue;
            if(sents[j].attrs[0] < 0 || sents[j].attrs[0] >= A_TOTAL || gamemillis < sents[j].millis) continue;

            int atype = sents[j].attrs[0] + A_ENEMY;
            if(atype != A_JANITOR) continue;

            if(sents[j].attrs[5] && sents[j].attrs[5] != triggerid) continue;
            if(!m_check(sents[j].attrs[3], sents[j].attrs[4], gamemode, mutators)) continue;

            bool found = false;
            loopvrev(clients) if(clients[i]->actortype == A_JANITOR && clients[i]->spawnpoint == j) { found = true; break; }
            candidates[found ? 1 : 0].add(j);
            count++;
        }

        int amt = max(maxjanitors - numjanitors, 0);
        loopk(amt)
        {
            if(!count)
            {
                addai(A_JANITOR); // with no spawnpoint
                continue;
            }

            loopj(2)
            {
                if(candidates[j].empty()) continue;
                int r = rnd(candidates[j].length()), q = candidates[j][r];

                addai(A_JANITOR, q);
                sents[q].millis = gamemillis;

                candidates[j].remove(r);
            }
        }
    }

    void checkenemies()
    {
        loopvrev(clients) if(clients[i]->actortype >= A_ENEMY && clients[i]->spawnpoint >= 0)
        { // goes when its entity is deleted or changed to another actor
            int n = clients[i]->spawnpoint;
            if(!sents.inrange(n) || sents[n].type != ACTOR || sents[n].attrs[0] + A_ENEMY != clients[i]->actortype) deleteai(clients[i]);
        }

        loopvj(sents) if(sents[j].type == ACTOR)
        {
            if(!servermapvariant(sents[j].attrs[enttype[sents[j].type].mvattr])) continue;
            if(sents[j].attrs[0] < 0 || sents[j].attrs[0] >= A_TOTAL || gamemillis < sents[j].millis) continue;

            int atype = sents[j].attrs[0] + A_ENEMY;
            if(atype == A_JANITOR || (!m_onslaught(gamemode, mutators) && atype < A_ENVIRONMENT)) continue;
            if(atype == A_TURRET && m_insta(gamemode, mutators)) continue;

            if(sents[j].attrs[5] && sents[j].attrs[5] != triggerid) continue;
            if(!m_check(sents[j].attrs[3], sents[j].attrs[4], gamemode, mutators)) continue;

            if(atype >= A_ENVIRONMENT)
            {
                bool found = false;
                loopvrev(clients) if(clients[i]->actortype >= A_ENVIRONMENT && clients[i]->spawnpoint == j)
                {
                    if(found) deleteai(clients[i]);
                    found = true;
                }

                if(!found)
                {
                    addai(atype, j);
                    sents[j].millis = gamemillis;
                }

                continue;
            }

            int count = 0, numenemies = 0;
            loopvrev(clients) if(clients[i]->team == T_ENEMY)
            {
                if(clients[i]->spawnpoint == j)
                {
                    count++;
                    if(count > G(enemybalance))
                    {
                        deleteai(clients[i]);
                        count--;
                        continue;
                    }
                }

                numenemies++;
            }

            if(numenemies < G(enemylimit) && count < G(enemybalance))
            {
                int amt = min(G(enemybalance) - count, G(enemylimit) - numenemies);
                loopk(amt) addai(atype, j);
                sents[j].millis = gamemillis + G(enemyspawndelay);
            }
        }
    }

    void clearai(int type)
    { // clear and remove all ai immediately
        lastcheck = 0;
        oldcancheck = false;

        loopvrev(clients)
        {
            switch(type)
            {
                case 0: if(clients[i]->actortype < A_BOT) continue; break; // everything
                case 1: if(clients[i]->actortype != A_BOT) continue; break; // bots only
                case 2: if(clients[i]->actortype < A_ENEMY) continue; break; // enemies only
            }
            deleteai(clients[i]);
        }
    }

    void refresh()
    { // checked again on the next frame rather than at the next refresh
        lastcheck = 0;
    }

    void checkai()
    {
        if(demoplayback || m_demo(gamemode) || !numclients())
        {
            clearai();
            return;
        }

        bool cancheck = canplay();
        
        if(cancheck)
        {
            if(cancheck != oldcancheck || !lastcheck || (totalmillis - lastcheck >= G(airefreshdelay)))
            {
                if(canbalancenow()) checksetup();
                checkenemies();
                checkjanitors();
                loopv(clients) if(aihostable(clients[i])) clients[i]->latency.add(hostsample(clients[i]));
                balanceai();
                lastcheck = totalmillis;
            }
            else if(hostsmarked) balanceai(); // a bot on a marked host can move the moment it dies

            loopvrev(clients) if(clients[i]->actortype > A_PLAYER) reinitai(clients[i]);
        }

        oldcancheck = cancheck;
    }
}
