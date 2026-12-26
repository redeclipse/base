// reading models on other threads
//
// A model's config runs on the main thread, and nearly everything in it needs the meshes. So it's run twice: the first time only
// to note which files it names, which workers then read, and the second time to load the model, finding them there. What wasn't
// noted, or a worker couldn't read, is read by the second run on the main thread, which also says what's wrong with it.

// changes the animations read after it, for bones only the mesh has the names of
struct meshadjust
{
    char *bones;
    int anim; // the first it changes
    float v[6];

    meshadjust(const char *bones, int anim, const float *from) : bones(newstring(bones)), anim(anim) { loopi(6) v[i] = from[i]; }
    ~meshadjust() { delete[] bones; }
};

// what a config names, while it's run to find out
struct modelnotes
{
    struct meshfile
    {
        char *name, *skel;
        float smooth;
        vector<char *> anims;
        vector<meshadjust *> adjusts;

        meshfile(const char *name, const char *skel, float smooth) : name(newstring(name)), skel(skel && *skel ? newstring(skel) : NULL), smooth(smooth) {}
        ~meshfile() { DELETEA(name); DELETEA(skel); anims.deletearrays(); adjusts.deletecontents(); }
    };

    vector<meshfile *> files;
    vector<char *> models; // its LODs, and the one it collides as
    vector<char *> images; // of its skins

    ~modelnotes() { files.deletecontents(); models.deletearrays(); images.deletearrays(); }

    void addmesh(const char *name, const char *skel = NULL, float smooth = 2) { files.add(new meshfile(name, skel, smooth)); }

    void addanim(const char *name)
    {
        if(files.empty()) return;
        vector<char *> &anims = files.last()->anims;
        loopv(anims) if(!strcmp(anims[i], name)) return;
        anims.add(newstring(name));
    }

    void addadjust(const char *bones, const float *v) { if(*bones && files.length()) files.last()->adjusts.add(new meshadjust(bones, files.last()->anims.length(), v)); }

    void addmodel(const char *name) { models.add(newstring(name)); }

    void addimage(const char *dir, const char *name) { if(*name) images.add(newstring(makerelpath(dir, name))); }
};

modelnotes *notedmodel = NULL;

#define checknoted if(notedmodel) return // for commands that name no file

// where a worker reads a model's files from, as finding and opening them can wait for the disk
struct meshreader
{
    struct file
    {
        char *name;
        vector<char *> paths; // where it can be, the first that opens being it
        char *data; // of one in a zip archive, which only the main thread can read
        size_t len;

        file(const char *name) : name(newstring(name)), data(NULL), len(0) {}
        ~file() { DELETEA(name); paths.deletearrays(); DELETEA(data); }
    };

    vector<file *> files;
    vector<char *> errors;

    ~meshreader() { files.deletecontents(); errors.deletearrays(); }

    // on the main thread, for each file that will be read
    void add(const char *name)
    {
        loopv(files) if(!strcmp(files[i]->name, name)) return;
        file *f = files.add(new file(name));
        if(stream *z = openzipfile(name, "rb"))
        {
            f->data = loadstream(z, &f->len, false);
            delete z;
        }
        else filepaths(name, f->paths);
    }

    stream *open(const char *name, const char *mode)
    {
        loopv(files) if(!strcmp(files[i]->name, name))
        {
            file &f = *files[i];
            if(f.data)
            {
                memstream *m = new memstream;
                m->write(f.data, f.len);
                m->seek(0);
                return m;
            }
            loopvj(f.paths) if(stream *s = openpath(f.paths[j], mode)) return s;
            return NULL;
        }
        return NULL;
    }

    void error(const char *msg) { errors.add(newstring(msg)); }
};
