// reading models on other threads
//
// A model's config runs on the main thread, and nearly everything in it needs the meshes. So it's run twice: the first time only
// to note which files it names, which workers then read, and the second time to load the model, finding them there. What wasn't
// noted, or a worker couldn't read, is read by the second run on the main thread, which also says what's wrong with it.

// what a config names, while it's run to find out
struct modelnotes
{
    struct meshfile
    {
        char *name, *skel;
        float smooth;
        vector<char *> anims;
        bool adjusted; // changes the animations after this as they're read, which needs the names of the bones

        meshfile(const char *name, const char *skel, float smooth) : name(newstring(name)), skel(skel && *skel ? newstring(skel) : NULL), smooth(smooth), adjusted(false) {}
        ~meshfile() { DELETEA(name); DELETEA(skel); anims.deletearrays(); }
    };

    vector<meshfile *> files;
    vector<char *> models; // its LODs, and the one it collides as

    ~modelnotes() { files.deletecontents(); models.deletearrays(); }

    void addmesh(const char *name, const char *skel = NULL, float smooth = 2) { files.add(new meshfile(name, skel, smooth)); }

    void addanim(const char *name)
    {
        if(files.empty() || files.last()->adjusted) return;
        vector<char *> &anims = files.last()->anims;
        loopv(anims) if(!strcmp(anims[i], name)) return;
        anims.add(newstring(name));
    }

    void addmodel(const char *name) { models.add(newstring(name)); }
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
