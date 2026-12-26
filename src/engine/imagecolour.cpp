#include "engine.h"

// the average colour of each image, shown in its place while it loads. Each content pack lists its own in colours.cfg, all run
// by config/colours.cfg, with a checksum of the file to tell when it has changed since

VAR(0, imagecolourwarn, 0, 0, 1); // prints the line to list for each image loaded that isn't listed, or has changed since it was

extern char *datapackage;
extern size_t fixdir(char *dir);

// never list the images in maps/, and never run a list there: it would have the path of the script of a map named colours, which
// would then be run as the game starts, outside the Sandbox. They are only pictures of the maps, which don't need a colour
static bool mapimage(const char *file)
{
    return !strncmp(file, "maps", 4) && (!file[4] || file[4] == '/' || file[4] == '\\');
}

static hashtable<const char *, imagecolour> imagecolours(1<<13); // by path, without any commands

static void setimagecolour(const char *file, const imagecolour &c)
{
    string name;
    copystring(name, file);
    path(name);
    imagecolour *old = imagecolours.access(name);
    if(old) *old = c;
    else imagecolours[newstring(name)] = c;
}

static imagecolour *getimagecolour(const char *file)
{
    string name;
    copystring(name, file);
    path(name);
    return imagecolours.access(name);
}

ICOMMANDN(0, imagecolour, imagecolour_, "siib", (char *file, int *colour, int *checksum, int *alpha),
{
    if(!*file) return;
    imagecolour c;
    c.colour = bvec4(bvec::fromcolor(*colour), uchar(*alpha == INT_MIN ? 255 : clamp(*alpha, 0, 255)));
    c.checksum = uint(*checksum);
    setimagecolour(file, c);
});

// the images listed in a folder and those in it, by the name they're usually asked for with, which leaves out the extension
void listedimages(const char *folder, vector<char *> &names)
{
    string prefix;
    copystring(prefix, folder);
    fixdir(prefix);
    size_t len = strlen(prefix);
    enumeratekt(imagecolours, const char *, file, imagecolour, c,
    {
        (void)c;
        if(strncmp(file, prefix, len)) continue;
        const char *dot = strrchr(file, '.');
        names.add(dot ? newstring(file, dot - file) : newstring(file));
    });
}

// averages the values as they are stored, as mipmaps do, so it's what the image looks like from far away; what can't be seen
// counts for less, and only an image with no transparency at all has an alpha of 255
bool averagecolour(const ImageData &d, bvec4 &colour)
{
    if(!d.data || d.bpp < 1 || d.bpp > 4) return false;
    bool hasalpha = d.bpp == 2 || d.bpp == 4;
    int channels = d.bpp < 3 ? 1 : 3;
    ullong plain[3] = { 0, 0, 0 }, seen[3] = { 0, 0, 0 }, alpha = 0, pixels = ullong(d.w)*d.h;
    if(!pixels) return false;
    loop(y, d.h)
    {
        const uchar *src = &d.data[size_t(y)*d.pitch];
        loop(x, d.w)
        {
            uint a = hasalpha ? src[d.bpp-1] : 255;
            loopk(channels)
            {
                plain[k] += src[k];
                seen[k] += src[k]*a;
            }
            alpha += a;
            src += d.bpp;
        }
    }
    loopk(3)
    {
        int c = k < channels ? k : 0;
        colour[k] = uchar(alpha ? (seen[c] + alpha/2)/alpha : (plain[c] + pixels/2)/pixels);
    }
    colour.a = uchar(alpha == pixels*255 ? 255 : min((alpha + pixels/2)/pixels, ullong(254)));
    return true;
}

static bool imagethere(const char *file)
{
    int prev = startredirectpass(0, 2); // the first of two passes doesn't follow redirects
    const char *found = findfile(file, "rb");
    bool there = found && fileexists(found, "r");
    endredirectpass(prev);
    return there;
}

// the colour of an image with its commands, looked for as loadsurface does, false if it isn't listed
bool findimagecolour(const char *name, bvec4 &colour)
{
    static const char * const exts[] = { "", ".png", ".tga", ".jpg", ".bmp" };
    const char *cmds = NULL, *file = name;
    if(name[0] == '<')
    {
        cmds = name;
        file = strrchr(name, '>');
        if(!file) return false;
        file++;
    }
    if(!*file) return false;
    imagecolour *c = NULL;
    loopj(3)
    {
        loopi(sizeof(exts)/sizeof(exts[0]))
        {
            defformatstring(full, "%s%s", file, exts[i]);
            string replacement;
            if(!j) c = getimagecolour(full);
            else if(j < 2) { if(imagethere(full)) return false; } // redirects are only for what's gone
            else if(findredirect(full, replacement)) c = getimagecolour(replacement);
            if(c) break;
        }
        if(c) break;
    }
    if(!c) return false;
    colour = c->colour;
    if(cmds) commandcolour(colour, cmds);
    return true;
}

ICOMMAND(0, findimagecolour, "s", (char *name),
{
    bvec4 colour;
    intret(findimagecolour(name, colour) ? (colour.r<<16)|(colour.g<<8)|colour.b : -1);
});

static void imagecolourline(const char *file, const imagecolour &c, string &line)
{
    string name;
    copystring(name, file);
    for(char *s = name; (s = strchr(s, '\\')); *s++ = '/');
    formatstring(line, "imagecolour %s 0x%.2X%.2X%.2X 0x%.8X", escapestring(name), c.colour.r, c.colour.g, c.colour.b, c.checksum);
    if(c.colour.a < 255) concformatstring(line, " %d", c.colour.a);
}

// prints the line for an image that was just loaded if its own is missing or old, once for each version of the file
void checkimagecolour(const char *file, const imagecolour &c)
{
    if(mapimage(file)) return;
    static hashtable<const char *, uint> said;
    imagecolour *old = getimagecolour(file);
    if(old && old->checksum == c.checksum) return;
    uint *last = said.access(file);
    if(last && *last == c.checksum) return;
    if(last) *last = c.checksum;
    else said[newstring(file)] = c.checksum;
    string line;
    imagecolourline(file, c, line);
    conoutf(colouryellow, "%s in colours.cfg: %s", old ? "Changed since it was listed" : "Not listed", line);
}

static bool imagechecksum(const char *file, uint &checksum)
{
    assetfile f;
    return f.find(file, 0, 2) && f.checksum(checksum); // without following redirects
}

static bool makeimagecolour(const char *file, imagecolour &c)
{
    int warn = imagecolourwarn;
    imagecolourwarn = 0; // the caller has its own use for the line
    ImageData d;
    bool made = imagechecksum(file, c.checksum) && loadimagedata(file, d) && averagecolour(d, c.colour);
    imagecolourwarn = warn;
    return made;
}

// where the game's own copy of an image is, as the home folder can have another in its place
static const char *contentfile(const char *file)
{
    static string s;
    formatstring(s, "%s/%s", datapackage, file);
    return s;
}

ICOMMANDN(0, imagecolourline, imagecolourline_, "s", (char *file),
{
    if(mapimage(file))
    {
        conoutf(colourred, "Images in maps/ aren't listed: %s", file);
        return;
    }
    imagecolour c;
    if(!makeimagecolour(contentfile(file), c) && !makeimagecolour(file, c))
    {
        conoutf(colourred, "Could not load texture: %s", file);
        return;
    }
    string line;
    imagecolourline(file, c, line);
    SDL_SetClipboardText(line);
    conoutf(colourwhite, "%s", line);
    result(line);
});

static bool sortnames(const char *a, const char *b) { return strcmp(a, b) < 0; }

// only looks in the game's own content, and not for what the home folder has in its place
static void listcontent(const char *folder, const char *ext, vector<char *> &files, int filter)
{
    bool relative = folder[0] != '/' && folder[0] != '\\' && !strchr(folder, ':');
    listdir(folder, relative, ext, files, filter);
}

// the images in a folder of the game's content and those in it, by their path from there
static void listimages(const char *dir, vector<char *> &images)
{
    static const char * const exts[] = { "png", "jpg", "jpeg", "tga", "bmp" };
    defformatstring(folder, "%s/%s", datapackage, dir);
    loopi(sizeof(exts)/sizeof(exts[0]))
    {
        vector<char *> files;
        listcontent(folder, exts[i], files, LIST_FILES);
        loopvj(files)
        {
            defformatstring(name, "%s/%s.%s", dir, files[j], exts[i]);
            images.add(newstring(name));
        }
        files.deletearrays();
    }
    vector<char *> dirs;
    listcontent(folder, NULL, dirs, LIST_DIRS);
    loopv(dirs) if(dirs[i][0] != '.')
    {
        defformatstring(name, "%s/%s", dir, dirs[i]);
        listimages(name, images);
    }
    dirs.deletearrays();
}

// one pack, or all of them
static void listpacks(const char *pack, vector<char *> &packs)
{
    if(*pack)
    {
        char *name = newstring(pack);
        for(size_t len = strlen(name); len && (name[len-1] == '/' || name[len-1] == '\\'); len--) name[len-1] = '\0';
        if(mapimage(name)) delete[] name;
        else packs.add(path(name));
        return;
    }
    listcontent(datapackage, NULL, packs, LIST_DIRS);
    loopvrev(packs) if(packs[i][0] == '.' || mapimage(packs[i])) delete[] packs.remove(i);
    packs.sort(sortnames);
}

// what in a pack's list is missing, old or for an image that's gone, returning how many, or -1 if it has no images or list
static int checkimagecolours(const char *pack, bool msg)
{
    vector<char *> images;
    listimages(pack, images);
    images.sort(sortnames);
    int count = 0, listed = 0;
    hashset<const char *> there;
    loopv(images)
    {
        path(images[i]);
        there.add(images[i]);
        imagecolour *c = getimagecolour(images[i]);
        uint checksum = 0;
        if(c && imagechecksum(contentfile(images[i]), checksum) && c->checksum == checksum) continue;
        count++;
        if(msg) conoutf(colouryellow, "%s: %s", c ? "Changed" : "Not listed", images[i]);
    }
    size_t len = strlen(pack);
    enumeratekt(imagecolours, const char *, name, imagecolour, c,
    {
        (void)c;
        if(strncmp(name, pack, len) || name[len] != PATHDIV) continue;
        listed++;
        if(there.access(name)) continue;
        count++;
        if(msg) conoutf(colouryellow, "Gone: %s", name);
    });
    bool found = listed || !images.empty();
    images.deletearrays();
    return found ? count : -1;
}

ICOMMAND(0, imagecolourcheck, "s", (char *pack),
{
    vector<char *> packs;
    listpacks(pack, packs);
    int count = 0;
    int found = 0;
    loopv(packs)
    {
        int n = checkimagecolours(packs[i], true);
        if(n < 0) continue;
        count += n;
        found++;
    }
    packs.deletearrays();
    if(!found) conoutf(colourred, "No images to list in %s", *pack ? pack : datapackage);
    else if(count) conoutf(colouryellow, "%d image colour%s to update", count, count != 1 ? "s" : "");
    else conoutf(colourgreen, "All image colours are up to date");
    intret(found ? count : -1);
});

// writes a pack's list to the home folder, away from where it would be used instead of the pack's own, keeping what is still right
static bool writeimagecolours(const char *pack)
{
    vector<char *> images;
    listimages(pack, images);
    if(images.empty())
    {
        conoutf(colourred, "No images to list in %s", pack);
        return false;
    }
    images.sort(sortnames);
    defformatstring(fname, "colours/%s.cfg", pack);
    stream *f = openutf8file(path(fname), "w");
    if(!f)
    {
        conoutf(colourred, "Could not write %s", fname);
        images.deletearrays();
        return false;
    }
    f->printf("// the average colour of each image here, shown while it loads; made by imagecolourwrite \"%s\", see config/colours.cfg\n\n", pack);
    int made = 0, wrote = 0;
    loopv(images)
    {
        progress(i/float(images.length()), "Averaging image colours: %s", pack);
        uint checksum = 0;
        imagecolour *old = getimagecolour(images[i]), c;
        if(old && imagechecksum(contentfile(images[i]), checksum) && old->checksum == checksum) c = *old;
        else if(makeimagecolour(contentfile(images[i]), c))
        {
            setimagecolour(images[i], c);
            made++;
        }
        else
        {
            conoutf(colourred, "Could not load texture: %s", images[i]);
            continue;
        }
        string line;
        imagecolourline(images[i], c, line);
        f->printf("%s\n", line);
        wrote++;
    }
    delete f;
    conoutf(colourgreen, "Wrote %d image colours to %s, %d of them new", wrote, fname, made);
    bool all = wrote == images.length();
    images.deletearrays();
    return all;
}

ICOMMAND(0, imagecolourwrite, "s", (char *pack),
{
    vector<char *> packs;
    listpacks(pack, packs);
    bool written = true;
    int count = 0;
    loopv(packs) if(*pack || checkimagecolours(packs[i], false) > 0)
    {
        if(!writeimagecolours(packs[i])) written = false;
        count++;
    }
    packs.deletearrays();
    if(!count && *pack)
    {
        conoutf(colourred, "No images to list in %s", pack);
        written = false;
    }
    else if(!count) conoutf(colourgreen, "All image colours are up to date");
    intret(written ? 1 : 0);
});
