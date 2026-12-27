struct md5;

struct md5joint
{
    vec pos;
    quat orient;
};

struct md5weight
{
    int joint;
    float bias;
    vec pos;
};

struct md5vert
{
    vec2 tc;
    ushort start, count;
};

struct md5hierarchy
{
    int parent, flags, start, bone;
};

struct md5 : skelloader<md5>
{
    md5(const char *name) : skelloader(name) {}

    static const char *formatname() { return "md5"; }
    int type() const { return MDL_MD5; }

    struct md5mesh : skelmesh
    {
        md5weight *weightinfo;
        int numweights;
        md5vert *vertinfo;
        char *skinname; // the exporter's own path

        md5mesh() : weightinfo(NULL), numweights(0), vertinfo(NULL), skinname(NULL)
        {
        }

        ~md5mesh()
        {
            cleanup();
            DELETEA(skinname);
        }

        void cleanup()
        {
            DELETEA(weightinfo);
            DELETEA(vertinfo);
        }

        void buildverts(vector<md5joint> &joints)
        {
            loopi(numverts)
            {
                md5vert &v = vertinfo[i];
                vec pos(0, 0, 0);
                loopk(v.count)
                {
                    md5weight &w = weightinfo[v.start+k];
                    md5joint &j = joints[w.joint];
                    vec wpos = j.orient.rotate(w.pos);
                    wpos.add(j.pos);
                    wpos.mul(w.bias);
                    pos.add(wpos);
                }
                vert &vv = verts[i];
                vv.pos = pos;
                vv.tc = v.tc;

                blendcombo c;
                int sorted = 0;
                loopj(v.count)
                {
                    md5weight &w = weightinfo[v.start+j];
                    sorted = c.addweight(sorted, w.bias, w.joint);
                }
                c.finalize(sorted);
                vv.blend = addblendcombo(c);
            }
        }

        // whether every vertex has its weights, and those have their joints
        bool validweights(int numjoints)
        {
            loopi(numverts) if(vertinfo[i].start + vertinfo[i].count > numweights) return false;
            loopi(numweights) if(weightinfo[i].joint < 0 || weightinfo[i].joint >= numjoints) return false;
            return true;
        }

        // a count can't be more than the lines there could be for it
        static bool readcount(int &num, stream *f)
        {
            num = max(num, 0);
            return num <= f->size()/8;
        }

        bool load(stream *f, char *buf, size_t bufsize)
        {
            md5weight w;
            md5vert v;
            tri t;
            int index;

            while(f->getline(buf, bufsize) && buf[0]!='}')
            {
                if(strstr(buf, "// meshes:"))
                {
                    char *start = strchr(buf, ':')+1;
                    if(*start==' ') start++;
                    char *end = start + strlen(start)-1;
                    while(end >= start && isspace(*end)) end--;
                    DELETEA(name);
                    name = newstring(start, end+1-start);
                }
                else if(strstr(buf, "shader"))
                {
                    char *start = strchr(buf, '"'), *end = start ? strchr(start+1, '"') : NULL;
                    if(start && end)
                    {
                        DELETEA(skinname);
                        skinname = newstring(start+1, end-(start+1));
                    }
                }
                else if(sscanf(buf, " numverts %d", &numverts)==1)
                {
                    DELETEA(vertinfo);
                    DELETEA(verts);
                    if(!readcount(numverts, f)) { numverts = 0; return false; }
                    if(numverts)
                    {
                        vertinfo = new md5vert[numverts];
                        loopi(numverts) { vertinfo[i].tc = vec2(0, 0); vertinfo[i].start = vertinfo[i].count = 0; }
                        verts = new vert[numverts];
                    }
                }
                else if(sscanf(buf, " numtris %d", &numtris)==1)
                {
                    DELETEA(tris);
                    if(!readcount(numtris, f)) { numtris = 0; return false; }
                    if(numtris)
                    {
                        tris = new tri[numtris];
                        memclear(tris, numtris);
                    }
                }
                else if(sscanf(buf, " numweights %d", &numweights)==1)
                {
                    DELETEA(weightinfo);
                    if(!readcount(numweights, f)) { numweights = 0; return false; }
                    if(numweights)
                    {
                        weightinfo = new md5weight[numweights];
                        loopi(numweights) { weightinfo[i].joint = -1; weightinfo[i].bias = 0; weightinfo[i].pos = vec(0, 0, 0); }
                    }
                }
                else if(sscanf(buf, " vert %d ( %f %f ) %hu %hu", &index, &v.tc.x, &v.tc.y, &v.start, &v.count)==5)
                {
                    if(index>=0 && index<numverts) vertinfo[index] = v;
                }
                else if(sscanf(buf, " tri %d %hu %hu %hu", &index, &t.vert[0], &t.vert[1], &t.vert[2])==4)
                {
                    if(index>=0 && index<numtris) tris[index] = t;
                }
                else if(sscanf(buf, " weight %d %d %f ( %f %f %f ) ", &index, &w.joint, &w.bias, &w.pos.x, &w.pos.y, &w.pos.z)==6)
                {
                    w.pos.y = -w.pos.y;
                    if(index>=0 && index<numweights) weightinfo[index] = w;
                }
            }
            return true;
        }
    };

    struct md5meshgroup : skelmeshgroup
    {
        md5meshgroup()
        {
        }

        bool loadmesh(const char *filename, float smooth)
        {
            stream *f = openmesh(filename, "rb"); // Windows loses its place in a text file when f->size() seeks
            if(!f) return false;

            char buf[512];
            vector<md5joint> basejoints;
            while(f->getline(buf, sizeof(buf)))
            {
                int tmp;
                if(sscanf(buf, " MD5Version %d", &tmp)==1)
                {
                    if(tmp!=10) { delete f; return false; }
                }
                else if(sscanf(buf, " numJoints %d", &tmp)==1)
                {
                    if(tmp<1 || tmp>f->size()/8) { delete f; return false; }
                    if(skel->numbones>0) continue;
                    skel->numbones = tmp;
                    skel->bones = new boneinfo[skel->numbones];
                }
                else if(sscanf(buf, " numMeshes %d", &tmp)==1)
                {
                    if(tmp<1) { delete f; return false; }
                }
                else if(strstr(buf, "joints {"))
                {
                    string name;
                    int parent;
                    md5joint j;
                    vector<const char *> names;
                    vector<int> parents;
                    while(f->getline(buf, sizeof(buf)) && buf[0]!='}')
                    {
                        char *curbuf = buf, *curname = name;
                        bool allowspace = false;
                        while(*curbuf && isspace(*curbuf)) curbuf++;
                        if(*curbuf == '"') { curbuf++; allowspace = true; }
                        while(*curbuf && curname < &name[sizeof(name)-1])
                        {
                            char c = *curbuf++;
                            if(c == '"') break;
                            if(isspace(c) && !allowspace) break;
                            *curname++ = c;
                        }
                        *curname = '\0';
                        if(sscanf(curbuf, " %d ( %f %f %f ) ( %f %f %f )",
                            &parent, &j.pos.x, &j.pos.y, &j.pos.z,
                            &j.orient.x, &j.orient.y, &j.orient.z)==7)
                        {
                            j.pos.y = -j.pos.y;
                            j.orient.x = -j.orient.x;
                            j.orient.z = -j.orient.z;
                            names.add(newstring(name)); // kept until all of them are known to be good
                            parents.add(parent);
                            j.orient.restorew();
                            basejoints.add(j);
                        }
                    }
                    bool valid = basejoints.length()==skel->numbones && parents.length()==skel->numbones && skel->validparents(parents.getbuf(), parents.length());
                    if(valid) loopv(parents) // only then, as others may share the skeleton
                    {
                        boneinfo &b = skel->bones[i];
                        if(!b.name) swap(b.name, names[i]);
                        b.parent = parents[i];
                    }
                    names.deletearrays();
                    if(!valid)
                    {
                        mesherror("Damaged joints in %s", filename);
                        delete f;
                        return false;
                    }
                }
                else if(strstr(buf, "mesh {"))
                {
                    md5mesh *m = new md5mesh;
                    m->group = this;
                    meshes.add(m);
                    if(!m->load(f, buf, sizeof(buf)))
                    {
                        mesherror("Damaged meshes in %s", filename);
                        delete f;
                        return false;
                    }
                    if(!m->numtris || !m->numverts)
                    {
                        mesherror("Empty mesh in %s", filename);
                        meshes.removeobj(m);
                        delete m;
                        continue;
                    }
                    bool badtris = false;
                    loopi(m->numtris) loopk(3) if(m->tris[i].vert[k] >= m->numverts) badtris = true;
                    if(badtris)
                    {   // it would read outside of its vertices
                        mesherror("Mesh %s has triangles outside of its own vertices in %s", m->name ? m->name : "<unnamed>", filename);
                        meshes.removeobj(m);
                        delete m;
                    }
                }
            }

            if(!skel->based)
            {
                skel->based = skel->numbones > 0;
                skel->linkchildren();
                loopv(basejoints)
                {
                    boneinfo &b = skel->bones[i];
                    b.base = dualquat(basejoints[i].orient, basejoints[i].pos);
                    (b.invbase = b.base).invert();
                }
            }

            loopv(meshes)
            {
                md5mesh &m = *(md5mesh *)meshes[i];
                if(!m.validweights(basejoints.length()))
                {
                    mesherror("Mesh %s uses weights or bones that aren't there in %s", m.name ? m.name : "<unnamed>", filename);
                    meshes.remove(i--);
                    delete &m;
                    continue;
                }
                m.buildverts(basejoints);
                if(smooth <= 1) m.smoothnorms(smooth);
                else m.buildnorms();
                m.calctangents();
                m.cleanup();
            }

            sortblendcombos();

            delete f;
            return true;
        }

        void loadskins(part *p)
        {
            optionalprobe probe; // most are only a path on the computer it was made on
            loopv(meshes)
            {
                const char *skin = ((md5mesh *)meshes[i])->skinname;
                if(skin && *skin && p->skins[i].tex == notexture) p->skins[i].tex = textureload(makerelpath(dir, skin), 0, true, false, false, TEXKIND_COLOUR);
            }
        }

        skelanimspec *loadanim(const char *filename)
        {
            skelanimspec *sa = skel->findskelanim(filename);
            if(sa) return sa;

            stream *f = openmesh(filename, "rb");
            if(!f) return NULL;

            vector<skeladjustment> &adjusts = reader ? adjusting : adjustments;
            vector<md5hierarchy> hierarchy;
            vector<md5joint> basejoints;
            int animdatalen = 0, animframes = 0;
            vector<float> animdata;
            dualquat *animbones = NULL;
            char buf[512];
            while(f->getline(buf, sizeof(buf)))
            {
                int tmp;
                if(sscanf(buf, " MD5Version %d", &tmp)==1)
                {
                    if(tmp!=10) { delete f; return NULL; }
                }
                else if(sscanf(buf, " numJoints %d", &tmp)==1)
                {
                    if(tmp!=skel->numbones) { delete f; return NULL; }
                }
                else if(sscanf(buf, " numFrames %d", &animframes)==1)
                {
                    if(animbones || !skel->validframes(animframes)) { delete f; return NULL; }
                }
                else if(sscanf(buf, " frameRate %d", &tmp)==1);
                else if(sscanf(buf, " numAnimatedComponents %d", &animdatalen)==1)
                {
                    if(animdatalen<0 || animdatalen>6*skel->numbones) { delete f; return NULL; }
                    animdata.setsize(0);
                    loopi(animdatalen) animdata.add(0);
                }
                else if(strstr(buf, "bounds {"))
                {
                    while(f->getline(buf, sizeof(buf)) && buf[0]!='}');
                }
                else if(strstr(buf, "hierarchy {"))
                {
                    while(f->getline(buf, sizeof(buf)) && buf[0]!='}')
                    {
                        string name;
                        md5hierarchy h;
                        if(sscanf(buf, " %100s %d %d %d", name, &h.parent, &h.flags, &h.start)==4)
                        {
                            if(char *start = strchr(name, '"')) if(char *end = strchr(start+1, '"'))
                            {
                                memmove(name, start, end - start);
                                name[end - start] = '\0';
                            }
                            int k = hierarchy.length(), used = 0;
                            loopi(6) if(h.flags&(1<<i)) used++;
                            if(k >= skel->numbones || h.start < 0 || (used && h.start > animdatalen - used))
                            {
                                mesherror("Damaged hierarchy in %s", filename);
                                delete f;
                                return NULL;
                            }
                            h.bone = k;
                            if(skel->bones[k].name && strcmp(skel->bones[k].name, name))
                            {
                                loopi(skel->numbones) if(skel->bones[i].name && !strcmp(skel->bones[i].name, name)) { h.bone = i; break; }
                            }
                            hierarchy.add(h);
                        }
                    }
                }
                else if(strstr(buf, "baseframe {"))
                {
                    while(f->getline(buf, sizeof(buf)) && buf[0]!='}')
                    {
                        md5joint j;
                        if(sscanf(buf, " ( %f %f %f ) ( %f %f %f )", &j.pos.x, &j.pos.y, &j.pos.z, &j.orient.x, &j.orient.y, &j.orient.z)==6)
                        {
                            j.pos.y = -j.pos.y;
                            j.orient.x = -j.orient.x;
                            j.orient.z = -j.orient.z;
                            j.orient.restorew();
                            basejoints.add(j);
                        }
                    }
                    if(animbones || basejoints.length()!=skel->numbones || hierarchy.length()!=skel->numbones || !skel->validframes(animframes)) { delete f; return NULL; }
                    animbones = new dualquat[(skel->numframes+animframes)*skel->numbones];
                    if(skel->framebones)
                    {
                        memcpy(animbones, skel->framebones, skel->numframes*skel->numbones*sizeof(dualquat));
                        delete[] skel->framebones;
                    }
                    skel->framebones = animbones;
                    animbones += skel->numframes*skel->numbones;
                    loopi(animframes*skel->numbones) animbones[i] = dualquat(quat(0, 0, 0, 1), vec(0, 0, 0)); // for any frames that aren't there

                    sa = &skel->addskelanim(filename);
                    sa->frame = skel->numframes;
                    sa->range = animframes;

                    skel->numframes += animframes;
                }
                else if(sscanf(buf, " frame %d", &tmp)==1)
                {
                    for(int numdata = 0; f->getline(buf, sizeof(buf)) && buf[0]!='}';)
                    {
                        for(char *src = buf, *next = src; numdata < animdatalen; numdata++, src = next)
                        {
                            animdata[numdata] = strtod(src, &next);
                            if(next <= src) break;
                        }
                    }
                    if(!animbones || tmp < 0 || tmp >= animframes) continue;
                    dualquat *frame = &animbones[tmp*skel->numbones];
                    loopv(basejoints)
                    {
                        md5hierarchy &h = hierarchy[i];
                        md5joint j = basejoints[i];
                        if(h.start < animdatalen && h.flags)
                        {
                            float *jdata = &animdata[h.start];
                            if(h.flags&1) j.pos.x = *jdata++;
                            if(h.flags&2) j.pos.y = -*jdata++;
                            if(h.flags&4) j.pos.z = *jdata++;
                            if(h.flags&8) j.orient.x = -*jdata++;
                            if(h.flags&16) j.orient.y = *jdata++;
                            if(h.flags&32) j.orient.z = -*jdata++;
                            j.orient.restorew();
                        }
                        dualquat dq(j.orient, j.pos);
                        int k = h.bone;
                        if(adjusts.inrange(k)) adjusts[k].adjust(dq);
                        boneinfo &b = skel->bones[k];
                        dq.mul(b.invbase);
                        dualquat &dst = frame[k];
                        if(b.parent < 0) dst = dq;
                        else dst.mul(skel->bones[b.parent].base, dq);
                        dst.fixantipodal(skel->framebones[k]);
                    }
                }
            }

            delete f;

            return sa;
        }

        bool load(const char *meshfile, float smooth)
        {
            name = newstring(meshfile);

            if(!loadmesh(meshfile, smooth)) return false;

            return true;
        }
    };

    skelmeshgroup *newmeshes() { return new md5meshgroup; }

    void defaultfiles(modelnotes &notes)
    {
        const char *fname = strrchr(name, '/');
        fname = fname ? fname+1 : name;
        if(!notedefault(notes, tempformatstring("%s/%s.md5mesh", name, fname))) return;
        defformatstring(animname, "%s/%s.md5anim", name, fname);
        notes.addanim(path(animname));
    }

    bool loaddefaultparts()
    {
        skelpart &mdl = addpart();
        const char *fname = name + strlen(name);
        do --fname; while(fname >= name && *fname!='/' && *fname!='\\');
        fname++;
        defformatstring(meshname, "%s/%s.md5mesh", name, fname);
        mdl.meshes = sharemeshes(path(meshname));
        if(!mdl.meshes) return false;
        mdl.initanimparts();
        mdl.initskins();
        defformatstring(animname, "%s/%s.md5anim", name, fname);
        ((md5meshgroup *)mdl.meshes)->loadanim(path(animname));
        return true;
    }
};

skelcommands<md5> md5commands;

