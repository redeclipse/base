#include "engine.h"

// measures how far the shape of each LOD is from that of its model, which gives the size on screen it can be used at. It's only done
// when asked, and kept in the model's config as a mdlloderror line with a checksum of both meshes to tell when they've changed since

extern char *datapackage;
extern size_t fixdir(char *dir);

#define LODSAMPLES 20000 // points measured from each surface
#define LODPERCENTILE 0.99f // the share of them that are no further out than the error, as a stray corner shouldn't decide it
#define LODLEAF 4 // triangles in a leaf of the tree
#define LODVIEWS 16 // directions a model is looked at from to see how much of the view it covers
#define LODVIEWSIZE 96 // rays across each of them
#define LODHOLESAMPLES 32 // points of each triangle looked at for holes
#define LODHOLES 0.001f // the share of a model's surface that is holes in its skin for it to count as see-through
#define LODCOVERLOSS 0.1f // how much less or more of the view an LOD can cover and still be measured
#define LODERRORMIN 0.002f // the smallest written, as shading and skins can differ where the shape does not, so close up it is always the model itself

static inline float squaredistsegment(const vec &p, const vec &a, const vec &b)
{
    vec ab = vec(b).sub(a), ap = vec(p).sub(a);
    float len = ab.squaredlen(), t = len > 0 ? clamp(ap.dot(ab)/len, 0.0f, 1.0f) : 0;
    return ap.sub(ab.mul(t)).squaredlen();
}

static float squaredisttriangle(const vec &p, const triangle &t)
{
    vec ab = vec(t.b).sub(t.a), ac = vec(t.c).sub(t.a), ap = vec(p).sub(t.a), n = vec().cross(ab, ac);
    float nn = n.squaredlen();
    if(nn > 0)
    {
        float v = vec().cross(ap, ac).dot(n), w = vec().cross(ab, ap).dot(n);
        if(v >= 0 && w >= 0 && v + w <= nn) { float d = ap.dot(n); return d*d/nn; }
    }
    return min(min(squaredistsegment(p, t.a, t.b), squaredistsegment(p, t.b, t.c)), squaredistsegment(p, t.c, t.a));
}

// the triangles of a model that are drawn, in a tree for finding the nearest
struct lodsurface
{
    struct face : triangle
    {
        vec normal;
        float area;
        bool culled; // only seen from the front
    };

    struct node
    {
        vec bbmin, bbmax;
        int first, count, right; // the left child is the next node
    };

    vector<face> tris;
    vector<node> nodes;
    float holes; // the share of it that can be seen through

    lodsurface(model *m) : holes(0)
    {
        double area = 0, hole = 0;
        vector<BIH::mesh> meshes;
        m->measuremeshes(meshes);
        loopv(meshes)
        {
            const BIH::mesh &b = meshes[i];
            if(!(b.flags&BIH::MESH_RENDER)) continue;
            loopj(b.numtris)
            {
                const BIH::tri &t = b.tris[j];
                face &f = tris.add();
                f.a = b.xform.transform(b.getpos(t.vert[0]));
                f.b = b.xform.transform(b.getpos(t.vert[1]));
                f.c = b.xform.transform(b.getpos(t.vert[2]));
                f.normal = vec().cross(vec(f.b).sub(f.a), vec(f.c).sub(f.a));
                f.area = f.normal.magnitude();
                f.culled = (b.flags&BIH::MESH_CULLFACE) != 0;
                area += f.area;
                if(b.flags&BIH::MESH_ALPHA && (b.tex->alphamask || loadalphamask(b.tex))) hole += f.area*holeshare(b, t);
            }
        }
        if(area > 0) holes = float(hole/area);
        if(tris.length()) build(0, tris.length());
    }

    // how much of a triangle is holes in its skin
    static float holeshare(const BIH::mesh &m, const BIH::tri &t)
    {
        vec2 a = m.gettc(t.vert[0]), b = m.gettc(t.vert[1]), c = m.gettc(t.vert[2]);
        int count = 0;
        loopi(LODHOLESAMPLES)
        {
            float u, v;
            spread(i, u, v);
            float x = a.x*(1-u) + b.x*u*(1-v) + c.x*u*v, y = a.y*(1-u) + b.y*u*(1-v) + c.y*u*v;
            int si = clamp(int(m.tex->xs*(x - floorf(x))), 0, m.tex->xs-1), ti = clamp(int(m.tex->ys*(y - floorf(y))), 0, m.tex->ys-1);
            if(!(m.tex->alphamask[ti*((m.tex->xs+7)/8) + si/8] & (1<<(si%8)))) count++;
        }
        return count/float(LODHOLESAMPLES);
    }

    // the same points spread evenly over a triangle each time, so the same meshes always give the same error
    static void spread(int i, float &u, float &v)
    {
        u = sqrtf(fmodf(0.5f + i*0.7548777f, 1.0f));
        v = fmodf(0.5f + i*0.5698403f, 1.0f);
    }

    static vec middle(const triangle &t) { return vec(t.a).add(t.b).add(t.c); }
    static bool sortx(const face &a, const face &b) { return middle(a).x < middle(b).x; }
    static bool sorty(const face &a, const face &b) { return middle(a).y < middle(b).y; }
    static bool sortz(const face &a, const face &b) { return middle(a).z < middle(b).z; }

    void build(int first, int count)
    {
        int n = nodes.length();
        node &b = nodes.add();
        b.first = first;
        b.count = count;
        b.right = -1;
        b.bbmin = vec(1e16f, 1e16f, 1e16f);
        b.bbmax = vec(-1e16f, -1e16f, -1e16f);
        loopi(count)
        {
            const triangle &t = tris[first+i];
            b.bbmin.min(t.a).min(t.b).min(t.c);
            b.bbmax.max(t.a).max(t.b).max(t.c);
        }
        if(count <= LODLEAF) return;
        vec size = vec(b.bbmax).sub(b.bbmin);
        if(size.x >= size.y && size.x >= size.z) tris.sort(sortx, first, count);
        else if(size.y >= size.z) tris.sort(sorty, first, count);
        else tris.sort(sortz, first, count);
        build(first, count/2);
        nodes[n].right = nodes.length(); // adding nodes can move them
        build(first + count/2, count - count/2);
    }

    static float squaredistbox(const vec &p, const node &n)
    {
        float d = 0;
        loopk(3)
        {
            float o = p[k] < n.bbmin[k] ? n.bbmin[k] - p[k] : (p[k] > n.bbmax[k] ? p[k] - n.bbmax[k] : 0);
            d += o*o;
        }
        return d;
    }

    // the nearest that is seen from the side the normal is on
    void nearest(int i, const vec &p, const vec &normal, float &best) const
    {
        const node &n = nodes[i];
        if(n.right < 0)
        {
            loopj(n.count)
            {
                const face &f = tris[n.first+j];
                if(!f.culled || f.normal.dot(normal) > 0) best = min(best, squaredisttriangle(p, f));
            }
            return;
        }
        int a = i+1, b = n.right;
        float da = squaredistbox(p, nodes[a]), db = squaredistbox(p, nodes[b]);
        if(db < da) { swap(a, b); swap(da, db); }
        if(da < best) nearest(a, p, normal, best);
        if(db < best) nearest(b, p, normal, best);
    }

    static bool sortdists(float a, float b) { return a < b; }

    // how far a point of a face is from another surface, from each side it's seen from
    static void measure(const face &f, const vec &p, const lodsurface &to, vector<float> &dists)
    {
        float front = 1e16f, back = 0;
        to.nearest(0, p, f.normal, front);
        if(!f.culled) { back = 1e16f; to.nearest(0, p, vec(f.normal).neg(), back); }
        dists.add(max(front, back));
    }

    // how far from another surface this one is, leaving out the furthest points
    float distance(const lodsurface &to) const
    {
        vector<float> dists, areas;
        float area = 0;
        loopv(tris) areas.add(area += tris[i].area);
        int at = 0;
        if(area > 0) loopi(LODSAMPLES)
        {
            float pick = area*((i + 0.5f)/LODSAMPLES), u, v;
            spread(i, u, v);
            while(at < tris.length()-1 && areas[at] < pick) at++;
            const face &f = tris[at];
            measure(f, vec(f.a).mul(1-u).add(vec(f.b).mul(u*(1-v))).add(vec(f.c).mul(u*v)), to, dists);
        }
        int step = max(tris.length()*3/LODSAMPLES, 1); // and the corners, as that's where the shape ends
        for(int i = 0; i < tris.length(); i += step)
        {
            const face &f = tris[i];
            if(f.area <= 0) continue;
            measure(f, f.a, to, dists);
            measure(f, f.b, to, dists);
            measure(f, f.c, to, dists);
        }
        if(dists.empty()) return 0;
        dists.sort(sortdists);
        return sqrtf(dists[min(int(dists.length()*LODPERCENTILE), dists.length()-1)]);
    }
};

// the width a model's size on screen goes by
static float modelwidth(model *m)
{
    vec center, radius;
    m->boundbox(center, radius);
    return 2*radius.magnitude();
}

static float shapeerror(model *m, const lodsurface &full, const lodsurface &simple)
{
    return max(max(full.distance(simple), simple.distance(full))/max(modelwidth(m), 1e-6f), LODERRORMIN);
}

// how much of the view around a model it covers, which for one that can be seen through goes by the holes in its skin
static int modelcoverage(model *m, const vec &center, float radius)
{
    m->preloadBIH();
    BIH *bih = m->setBIH();
    if(!bih) return 0;
    int hits = 0;
    loopi(LODVIEWS)
    {   // spread evenly over a sphere
        float z = 1 - 2*(i + 0.5f)/LODVIEWS, r = sqrtf(1 - z*z), a = i*2.3999632f;
        vec dir(r*cosf(a), r*sinf(a), z), right = vec().cross(dir, vec(0, 0, 1)).normalize(), up = vec().cross(right, dir);
        loop(y, LODVIEWSIZE) loop(x, LODVIEWSIZE)
        {
            float dist = 0;
            vec o = vec(center).sub(vec(dir).mul(2*radius))
                .add(vec(right).mul(radius*(2*(x + 0.5f)/LODVIEWSIZE - 1)))
                .add(vec(up).mul(radius*(2*(y + 0.5f)/LODVIEWSIZE - 1)));
            if(bih->traverse(o, dir, 4*radius, dist, RAY_ALPHAPOLY)) hits++;
        }
    }
    return hits;
}

// how much less of the view an LOD covers than its model, as a fraction
static float coverageloss(model *m, model *lm)
{
    vec center, radius;
    m->boundbox(center, radius);
    int full = modelcoverage(m, center, radius.magnitude());
    return full ? 1 - modelcoverage(lm, center, radius.magnitude())/float(full) : 0;
}

static bool addmeshes(model *m, uint &crc)
{
    vector<const char *> files;
    m->meshfiles(files);
    loopv(files)
    {
        assetfile f;
        uint sum = 0;
        if(!f.find(files[i], 0, 2) || !f.checksum(sum)) return false;
        uchar bytes[4] = { uchar(sum), uchar(sum>>8), uchar(sum>>16), uchar(sum>>24) };
        crc = uint(crc32(crc, bytes, 4));
    }
    return !files.empty();
}

static bool lodchecksum(model *m, model *lm, uint &crc)
{
    crc = uint(crc32(0, NULL, 0));
    return addmeshes(m, crc) && addmeshes(lm, crc);
}

static bool seethrough(const lodsurface &full, const lodsurface &simple) { return max(full.holes, simple.holes) > LODHOLES; }

// a mdlloderror in a config, and where its numbers are
struct loderrorline
{
    string name;
    size_t start, end;
};

static void findloderrors(const char *text, vector<loderrorline> &lines)
{
    static const char command[] = "mdlloderror";
    size_t len = strlen(command);
    bool starting = true, quoted = false; // a command can only be where one starts
    for(const char *s = text; *s;)
    {
        if(quoted) { if(*s == '"' || *s == '\n') quoted = false; s++; continue; }
        if(s[0] == '/' && s[1] == '/') { while(*s && *s != '\n') s++; continue; }
        if(starting && !strncmp(s, command, len) && (s[len] == ' ' || s[len] == '\t'))
        {
            s += len;
            while(*s == ' ' || *s == '\t') s++;
            bool quotes = *s == '"';
            if(quotes) s++;
            const char *name = s;
            while(*s && *s != '\n' && *s != '\r' && (quotes ? *s != '"' : !strchr(" \t;]", *s))) s++;
            loderrorline &l = lines.add();
            copystring(l.name, name, min(size_t(s - name + 1), sizeof(string)));
            if(quotes && *s == '"') s++;
            l.start = l.end = s - text;
            for(;;)
            {
                while(*s == ' ' || *s == '\t') s++;
                if(!isdigit(uchar(*s)) && *s != '.') break;
                while(*s && !strchr(" \t\r\n;]", *s)) s++;
                l.end = s - text;
            }
            s = text + l.end;
            starting = false;
            continue;
        }
        if(*s == '"') quoted = true;
        starting = strchr("\r\n;[(", *s) || (starting && (*s == ' ' || *s == '\t'));
        s++;
    }
}

// a model's config, from the game's own content where it's there
struct lodconfig
{
    string model, file;
    char *text;

    lodconfig() : text(NULL) { model[0] = file[0] = '\0'; }
    ~lodconfig() { delete[] text; }

    bool load(const char *name)
    {
        loopi(NUMMODELTYPES)
        {
            formatstring(file, "%s/%s.cfg", name, modelformats[i]);
            defformatstring(content, "%s/%s", datapackage, file);
            text = loadfile(path(content), NULL, false);
            if(!text) text = loadfile(file, NULL, false);
            if(text) { copystring(model, name); return true; }
        }
        return false;
    }

    bool haslods() const { return strstr(text, "mdllod") != NULL; }
};

static bool sortnames(const char *a, const char *b) { return strcmp(a, b) < 0; }

// the configs with LODs of a model and of those in the folders in it
static void listlodconfigs(const char *name, vector<lodconfig *> &configs)
{
    if(*name)
    {
        lodconfig *c = new lodconfig;
        if(c->load(name) && c->haslods()) configs.add(c);
        else delete c;
    }
    string folder;
    if(*name) formatstring(folder, "%s/%s", datapackage, name);
    else copystring(folder, datapackage);
    vector<char *> dirs;
    listdir(folder, folder[0] != '/' && folder[0] != '\\' && !strchr(folder, ':'), NULL, dirs, LIST_DIRS);
    dirs.sort(sortnames);
    loopv(dirs) if(dirs[i][0] != '.')
    {
        string sub;
        if(*name) formatstring(sub, "%s/%s", name, dirs[i]);
        else copystring(sub, dirs[i]);
        listlodconfigs(sub, configs);
    }
    dirs.deletearrays();
}

static bool startlodconfigs(const char *name, vector<lodconfig *> &configs)
{
    string folder;
    copystring(folder, name);
    for(char *s = folder; (s = strchr(s, '\\')); *s++ = '/');
    for(size_t len = strlen(folder); len && folder[len-1] == '/'; len--) folder[len-1] = '\0';
    listlodconfigs(folder, configs);
    if(configs.length()) return true;
    conoutf(colourred, "No models with simpler versions in %s", *folder ? folder : datapackage);
    return false;
}

// its model and LOD for a line, saying what's wrong where there's something
static bool loadlod(const lodconfig &c, const char *lod, model *&m, model *&lm, lodmdl *&l)
{
    l = NULL;
    lm = NULL;
    m = loadmodelnow(c.model);
    if(!m)
    {
        conoutf(colourred, "Could not load model: %s", c.model);
        return false;
    }
    defformatstring(name, "%s/%s", c.model, lod);
    lm = loadmodelnow(name, m);
    if(!lm)
    {
        conoutf(colourred, "Could not load model: %s", name);
        return false;
    }
    vector<lodmdl> *lods = m->getlods();
    if(lods) loopv(*lods) if(!strcmp((*lods)[i].name, name)) { l = &(*lods)[i]; break; }
    return true;
}

ICOMMAND(0, modellodcheck, "s", (char *name),
{
    texturequeue queue(false); // holes in a skin count, so it has to be there
    vector<lodconfig *> configs;
    if(!startlodconfigs(name, configs)) { intret(-1); return; }
    int count = 0;
    loopv(configs)
    {
        progress(i/float(configs.length()), "Checking model detail: %s", configs[i]->model);
        vector<loderrorline> lines;
        findloderrors(configs[i]->text, lines);
        loopvj(lines)
        {
            model *m = NULL;
            model *lm = NULL;
            lodmdl *l = NULL;
            uint checksum = 0;
            if(!loadlod(*configs[i], lines[j].name, m, lm, l)) { count++; continue; }
            bool measured = l && l->error > 0;
            if(measured && lodchecksum(m, lm, checksum) && l->checksum == checksum) continue;
            conoutf(colouryellow, "%s: %s/%s", measured ? "Changed" : "Not measured", configs[i]->model, lines[j].name);
            count++;
        }
    }
    configs.deletecontents();
    if(count) conoutf(colouryellow, "%d simpler version%s of models to measure", count, count != 1 ? "s" : "");
    else conoutf(colourgreen, "All simpler versions of models are up to date");
    intret(count);
});

// fills in the lines of a config that aren't up to date, and writes it to the home folder away from where it would be used
static bool writeloderrors(const lodconfig &c, int &measured)
{
    vector<loderrorline> lines;
    findloderrors(c.text, lines);
    vector<char> out;
    size_t at = 0;
    bool all = true;
    int made = 0;
    lodsurface *full = NULL;
    loopv(lines)
    {
        model *m = NULL, *lm = NULL;
        lodmdl *l = NULL;
        uint checksum = 0;
        if(!loadlod(c, lines[i].name, m, lm, l)) { all = false; continue; }
        if(!lodchecksum(m, lm, checksum))
        {
            conoutf(colourred, "Could not read the meshes of %s/%s", c.model, lines[i].name);
            all = false;
            continue;
        }
        if(l && l->error > 0 && l->checksum == checksum) continue;
        if(!full) full = new lodsurface(m);
        lodsurface simple(lm);
        if(simple.tris.empty() || simple.tris.length() >= full->tris.length())
        {
            conoutf(colourred, "%s/%s isn't simpler: %d of %d triangles", c.model, lines[i].name, simple.tris.length(), full->tris.length());
            all = false;
            continue;
        }
        float loss = coverageloss(m, lm);
        if(seethrough(*full, simple) || fabs(loss) > LODCOVERLOSS) // how far its surface is says little about leaves going missing, or about thin parts
        {
            conoutf(colourred, "%s/%s %s, so it needs a size in mdllodpixels instead: it covers %.0f%% %s", c.model, lines[i].name, loss > LODCOVERLOSS ? "looks thinner" : (loss < -LODCOVERLOSS ? "looks thicker" : "can be seen through"), fabs(loss)*100, loss < 0 ? "more" : "less");
            all = false;
            continue;
        }
        if(m->shadow && !lm->shadow) // which would be missed from closer up than someone meant it to be
        {
            conoutf(colourred, "%s/%s casts no shadow, so it needs a size in mdllodpixels instead", c.model, lines[i].name);
            all = false;
            continue;
        }
        float error = shapeerror(m, *full, simple);
        defformatstring(numbers, " %.5f 0x%.8X", error, checksum);
        out.put(&c.text[at], int(lines[i].start - at));
        out.put(numbers, int(strlen(numbers)));
        at = lines[i].end;
        made++;
        conoutf(colourwhite, "%s/%s: %d of %d triangles, used under %.0f pixels", c.model, lines[i].name, simple.tris.length(), full->tris.length(), lodmodelerror/error);
    }
    delete full;
    if(!made) return all;
    out.put(&c.text[at], int(strlen(&c.text[at])));
    defformatstring(fname, "lods/%s", c.file);
    stream *f = openrawfile(path(fname), "wb");
    if(!f)
    {
        conoutf(colourred, "Could not write %s", fname);
        return false;
    }
    f->write(out.getbuf(), out.length());
    delete f;
    measured += made;
    return all;
}

ICOMMAND(0, modellodwrite, "s", (char *name),
{
    texturequeue queue(false); // holes in a skin count, so it has to be there
    vector<lodconfig *> configs;
    if(!startlodconfigs(name, configs)) { intret(0); return; }
    bool all = true;
    int measured = 0;
    loopv(configs)
    {
        progress(i/float(configs.length()), "Measuring model detail: %s", configs[i]->model);
        if(!writeloderrors(*configs[i], measured)) all = false;
    }
    configs.deletecontents();
    conoutf(colourgreen, "Measured %d simpler version%s of models, written to the lods folder", measured, measured != 1 ? "s" : "");
    intret(all ? 1 : 0);
});

// measures every LOD without writing anything, to compare with the sizes people wrote
ICOMMAND(0, modellodreport, "s", (char *name),
{
    texturequeue queue(false); // holes in a skin count, so it has to be there
    vector<lodconfig *> configs;
    if(!startlodconfigs(name, configs)) return;
    conoutf(colourwhite, "model, triangles, of, error, measured pixels, used pixels, covers less, see-through");
    loopv(configs)
    {
        progress(i/float(configs.length()), "Measuring model detail: %s", configs[i]->model);
        model *m = loadmodelnow(configs[i]->model);
        vector<lodmdl> *lods = m ? m->getlods() : NULL;
        if(!lods || lods->empty()) continue;
        lodsurface full(m);
        if(full.tris.empty()) continue;
        loopvj(*lods)
        {
            lodmdl &l = (*lods)[j];
            model *lm = loadmodelnow(l.name, m);
            if(!lm) { conoutf(colourred, "Could not load model: %s", l.name); continue; }
            lodsurface simple(lm);
            if(simple.tris.empty()) continue;
            float error = shapeerror(m, full, simple);
            conoutf(colourwhite, "%s, %d, %d, %.5f, %.1f, %.1f, %.1f%%, %d", l.name, simple.tris.length(), full.tris.length(), error, lodmodelerror/error, sqrtf(l.sqpixels), coverageloss(m, lm)*100, seethrough(full, simple) ? 1 : 0);
        }
    }
    configs.deletecontents();
});
