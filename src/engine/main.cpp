// main.cpp: initialisation & main loop

#include "engine.h"
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include <signal.h>
#ifndef WIN32
#include <unistd.h>
#endif

void getsdlversion_compiled()
{
    SDL_version compiled;
    SDL_VERSION(&compiled);
    defformatstring(str, "%u.%u.%u", compiled.major, compiled.minor, compiled.patch);
    result(str);
}
COMMAND(0, getsdlversion_compiled, "");

void getsdlversion_linked()
{
    SDL_version linked;
    SDL_GetVersion(&linked);
    defformatstring(str, "%u.%u.%u", linked.major, linked.minor, linked.patch);
    result(str);
}
COMMAND(0, getsdlversion_linked, "");

#ifndef STANDALONE
#include "SDL_image.h"

void getsdlimgversion_compiled()
{
    SDL_version compiled;
    SDL_IMAGE_VERSION(&compiled);
    defformatstring(str, "%u.%u.%u", compiled.major, compiled.minor, compiled.patch);
    result(str);
}
COMMAND(0, getsdlimgversion_compiled, "");

void getsdlimgversion_linked()
{
    SDL_version linked;
    const SDL_version *version = IMG_Linked_Version();
    SDL_VERSION(&linked);
    defformatstring(str, "%u.%u.%u", version->major, version->minor, version->patch);
    result(str);
}
COMMAND(0, getsdlimgversion_linked, "");

#endif // STANDALONE

string caption = "";

void setcaption(const char *text, const char *text2)
{
    static string prevtext = "", prevtext2 = "";
    if(strcmp(text, prevtext) || strcmp(text2, prevtext2))
    {
        copystring(prevtext, text);
        copystring(prevtext2, text2);
        formatstring(caption, "%s%s%s%s%s", getverstr(), text[0] ? ": " : "", text, text2[0] ? " - " : "", text2);
        if(screen) SDL_SetWindowTitle(screen, caption);
    }
}

#ifdef DEBUG_UTILS
void writetofile(const char *filename, const char *buf)
{
    stream *f = openutf8file(filename, "w");
    if(!f)
    {
        intret(0);
        return;
    }
    f->write(buf, strlen(buf));
    delete f;
    intret(1);
}
COMMAND(0, writetofile, "ss");
#endif

int keyrepeatmask = 0, textinputmask = 0;
Uint32 textinputtime = 0;
VAR(0, textinputfilter, 0, 5, 1000);

void keyrepeat(bool on, int mask)
{
    if(on) keyrepeatmask |= mask;
    else keyrepeatmask &= ~mask;
}

void textinput(bool on, int mask)
{
    if(on)
    {
        if(!textinputmask)
        {
            SDL_StartTextInput();
            textinputtime = getclockticks();
        }
        textinputmask |= mask;
    }
    else if(textinputmask)
    {
        textinputmask &= ~mask;
        if(!textinputmask) SDL_StopTextInput();
    }
}

#ifdef WIN32
// SDL_WarpMouseInWindow behaves erratically on Windows, so force relative mouse instead.
VARN(IDF_READONLY, relativemouse, userelativemouse, 1, 1, 0);
#else
VARN(IDF_PERSIST, relativemouse, userelativemouse, 0, 1, 1);
#endif

bool windowfocus = true, shouldgrab = false, grabinput = false, canrelativemouse = true, relativemouse = false;

void inputgrab(bool on, bool delay = false)
{
    if(on)
    {
        SDL_ShowCursor(SDL_FALSE);
        if(canrelativemouse && userelativemouse)
        {
            if(SDL_SetRelativeMouseMode(SDL_TRUE) >= 0)
            {
                SDL_SetWindowGrab(screen, SDL_TRUE);
                relativemouse = true;
            }
            else
            {
                SDL_SetWindowGrab(screen, SDL_FALSE);
                canrelativemouse = false;
                relativemouse = false;
            }
        }
    }
    else
    {
        SDL_ShowCursor(SDL_TRUE);
        if(relativemouse)
        {
            SDL_SetWindowGrab(screen, SDL_FALSE);
            SDL_SetRelativeMouseMode(SDL_FALSE);
            relativemouse = false;
        }
    }
    shouldgrab = false;
}

extern void cleargamma();
bool engineready = false, inbetweenframes = false, renderedframe = false;

void cleanup()
{
    engineready = false;
    recorder::stop(false);
    assetjobs.shutdown(1000); // one stuck reading a file isn't worth waiting for any longer
    cleanupserver();
    SDL_ShowCursor(SDL_TRUE);
    SDL_SetRelativeMouseMode(SDL_FALSE);
    if(screen) SDL_SetWindowGrab(screen, SDL_FALSE);
    cleargamma();

    freeocta(worldroot);
    UI::cleanup();
    fx::cleanup();
    cleanupwind();
    extern void clear_command(); clear_command();
    extern void clear_binds(); clear_binds();
    extern void clear_models(); clear_models();

    stopsound();
    #ifdef __APPLE__
        if(screen) SDL_SetWindowFullscreen(screen, 0);
    #endif
    SDL_Quit();
}

// exit() waits for any file a worker is stuck reading, and unloads SDL while they use it, so with workers left it's skipped
static void leave(int status)
{
    if(assetjobs.stopped()) exit(status);
    closelogfile();
    fflush(stdout);
    _exit(status);
}

void quit()                  // normal exit
{
    inbetweenframes = engineready = false;
    initing = INIT_QUIT;
    writecfg("init.cfg", IDF_INIT);
    writeservercfg();
    if(!noconfigfile) writecfg("config.cfg", IDF_PERSIST);
    writehistory();
    client::writecfg();
    abortconnect();
    disconnect(true);
    cleanup();
    leave(EXIT_SUCCESS);
}

volatile int errors = 0;
void fatal(const char *s, ...)    // failure exit
{
    engineready = false;
    if(!errors) initing = INIT_QUIT;
    if(++errors <= 2) // print up to one extra recursive error
    {
        defvformatbigstring(msg, s, s);
        if(logfile) logoutf("%s", msg);
#ifndef WIN32
        fprintf(stderr, "Fatal error: %s\n", msg);
#endif
        if(errors <= 1) // avoid recursion
        {
            if(SDL_WasInit(SDL_INIT_VIDEO))
            {
                SDL_ShowCursor(SDL_TRUE);
                SDL_SetRelativeMouseMode(SDL_FALSE);
                if(screen) SDL_SetWindowGrab(screen, SDL_FALSE);
                cleargamma();
#ifdef __APPLE__
                if(screen) SDL_SetWindowFullscreen(screen, 0);
#endif
            }
            SDL_Quit();
            defformatstring(cap, "%s: Fatal error", versionfname);
#ifdef WIN32 // bug: https://github.com/libsdl-org/SDL/issues/1380
            MessageBox(NULL, msg, cap, MB_OK|MB_SYSTEMMODAL);
#else
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, cap, msg, screen);
#endif
        }
    }
    leave(EXIT_FAILURE);
}

int screenw = 0, screenh = 0;
VARR(desktopw, 0);
VARR(desktoph, 0);
VARR(refreshrate, 0);

SDL_Window *screen = NULL;
SDL_GLContext glcontext = NULL;
SDL_DisplayMode display;

int initing = NOT_INITING;
bool initwarning(const char *desc, int level, int type)
{
    if(initing < level)
    {
        addchange(desc, type);
        return true;
    }
    return false;
}

VAR(IDF_PERSIST, compresslevel, 0, 9, 9);
VAR(IDF_PERSIST, imageformat, IFMT_NONE+1, IFMT_PNG, IFMT_MAX-1);

struct screenshotinfo
{
    char *name, *after;
};

// shots wait for the frame being drawn and are read just before it is swapped, as the back buffer's contents are undefined after a swap (black on Mesa)
struct screenshotstate
{
    vector<screenshotinfo> pending;
    bool quitting;

    screenshotstate() : quitting(false) {}
} screenshots;

void screenshot(char *sname, char *after)
{
    string fname;
    if(sname && *sname) copystring(fname, sname);
    else formatstring(fname, "screenshots/%s", *filetimeformat ? gettime(filetimelocal ? currenttime : clocktime, filetimeformat) : (*mapname ? mapname : "screen"));
    screenshotinfo &s = screenshots.pending.add();
    s.name = newstring(fname);
    s.after = after && *after ? newstring(after) : NULL;
}

static void takescreenshots()
{
    if(screenshots.pending.empty()) return;
    glBindFramebuffer_(GL_FRAMEBUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    loopv(screenshots.pending)
    {
        ImageData image(renderw, renderh, 3);
        glReadPixels(0, 0, renderw, renderh, GL_RGB, GL_UNSIGNED_BYTE, image.data);
        saveimage(screenshots.pending[i].name, image, imageformat, compresslevel, true);
    }
}

static void finishscreenshots()
{
    if(screenshots.pending.empty()) return;
    vector<screenshotinfo> done;
    done.move(screenshots.pending); // an after body may queue another shot
    loopv(done)
    {
        if(done[i].after) execute(done[i].after);
        DELETEA(done[i].name);
        DELETEA(done[i].after);
    }
    if(screenshots.quitting && screenshots.pending.empty()) quit();
}

ICOMMAND(0, screenshot, "ss", (char *s, char *a), screenshot(s, a));

static void quitcmd()
{
    // a script's "screenshot; quit" waits for the shot, unless no frame will be drawn to take it from
    if(screenshots.pending.length() && (!minimized || renderunfocused)) screenshots.quitting = true;
    else quit();
}
COMMANDN(IDF_NOECHO, quit, quitcmd, "");

#define SCR_MINW 320
#define SCR_MINH 200
#define SCR_MAXW 10000
#define SCR_MAXH 10000
#define SCR_DEFAULTW 1024
#define SCR_DEFAULTH 768

VARFN(IDF_INIT, screenw, scr_w, SCR_MINW, -1, SCR_MAXW, initwarning("screen resolution"));
VARFN(IDF_INIT, screenh, scr_h, SCR_MINH, -1, SCR_MAXH, initwarning("screen resolution"));
bool wantdisplaysetup = false;

void resetfullscreen();

int getdisplaymode()
{
    int index = SDL_GetWindowDisplayIndex(screen);
    if(SDL_GetCurrentDisplayMode(index, &display) < 0) fatal("Failed querying monitor %d display mode: %s", index, SDL_GetError());
    desktopw = display.w;
    desktoph = display.h;
    refreshrate = display.refresh_rate;
    return index;
}

void setupdisplay(bool dogl = true, bool msg = true)
{
    SDL_GetWindowSize(screen, &screenw, &screenh);
    SDL_GL_GetDrawableSize(screen, &renderw, &renderh);

    int index = getdisplaymode();
    int winflags = SDL_GetWindowFlags(screen);
    // macOS puts desktop fullscreen windows below the notch, so they can come up shorter than the display, resetting would just loop
    bool deskfull = (winflags&SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP;
    if(windowfocus && winflags&SDL_WINDOW_FULLSCREEN && (display.w != screenw || (deskfull ? display.h < screenh : display.h != screenh)))
    {
        scr_w = clamp(display.w, SCR_MINW, SCR_MAXW);
        scr_h = clamp(display.h, SCR_MINH, SCR_MAXH);
        resetfullscreen();
        SDL_GetWindowSize(screen, &screenw, &screenh);
        SDL_GL_GetDrawableSize(screen, &renderw, &renderh);
    }
    scr_w = screenw;
    scr_h = screenh;
    hudw = renderw;
    hudh = renderh;
    if(dogl) gl_resize();

    if(msg) conoutf(colourwhite, "Display [%d]: %dx%d [%d Hz] %s: %dx%d [%dx%d]", index, display.w, display.h, display.refresh_rate, SDL_GetWindowFlags(screen)&SDL_WINDOW_FULLSCREEN ? (fullscreendesktop ? "Fullscreen" : "Exclusive") : "Windowed", screenw, screenh, renderw, renderh);

    wantdisplaysetup = false;

    triggereventcallbacks(CMD_EVENT_SETUPDISPLAY);
}

void setfullscreen(bool enable)
{
    if(!screen) return;
    SDL_SetWindowFullscreen(screen, enable ? (fullscreendesktop ? SDL_WINDOW_FULLSCREEN_DESKTOP : SDL_WINDOW_FULLSCREEN) : 0);
    if(!enable)
    {
        SDL_SetWindowSize(screen, scr_w, scr_h);
        SDL_SetWindowPosition(screen, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    }
    wantdisplaysetup = true;
}

VARF(IDF_INIT, fullscreen, 0, 1, 1, setfullscreen(fullscreen!=0));

void resetfullscreen()
{
    setfullscreen(false);
    setfullscreen(true);
}

VARF(IDF_INIT, fullscreendesktop, 0, 1, 1, if(fullscreen) resetfullscreen());

void screenres(int w, int h)
{
    scr_w = clamp(w, SCR_MINW, SCR_MAXW);
    scr_h = clamp(h, SCR_MINH, SCR_MAXH);
    if(screen)
    {
        if(fullscreendesktop)
        {
            getdisplaymode();
            scr_w = min(scr_w, desktopw);
            scr_h = min(scr_h, desktoph);
        }
        if(SDL_GetWindowFlags(screen)&SDL_WINDOW_FULLSCREEN) resetfullscreen();
        else
        {
            SDL_SetWindowSize(screen, scr_w, scr_h);
            SDL_SetWindowPosition(screen, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        }
        wantdisplaysetup = true;
    }
    else initwarning("screen resolution");
}

ICOMMAND(0, screenres, "ii", (int *w, int *h), screenres(*w, *h));

static void setgamma(int val)
{
    if(screen && SDL_SetWindowBrightness(screen, val/100.0f) < 0) conoutf(colourred, "Could not set gamma: %s", SDL_GetError());
}

ICOMMAND(0, enumresolutions, "", (),
{
    if(!screen) return;
    int index = SDL_GetWindowDisplayIndex(screen);
    int modes = SDL_GetNumDisplayModes(index);
    if(modes <= 0) return;

    vector<int> resolutions;

    // Fill list with unique resolutions
    loopi(modes)
    {
        SDL_DisplayMode mode;
        if(SDL_GetDisplayMode(index, i, &mode)) continue;

        // Pack resolution into a single int
        int res = mode.w | (mode.h << 16);

        // Add to list if not already present
        if(resolutions.find(res) < 0) resolutions.add(res);
    }

    // Make a list of resolutions
    string reslist;
    reslist[0] = 0;

    loopvrev(resolutions)
    {
        int res = resolutions[i];
        int w = res & 0xFFFF;
        int h = res >> 16;

        if(reslist[0]) concatstring(reslist, " ");
        concatstring(reslist, intstr(w));
        concatstring(reslist, "x");
        concatstring(reslist, intstr(h));
    }

    result(reslist);
});

static int curgamma = 100;
VARFN(IDF_PERSIST, gamma, reqgamma, 30, 100, 300,
{
    if(initing || reqgamma == curgamma) return;
    curgamma = reqgamma;
    setgamma(curgamma);
});

void restoregamma()
{
    if(initing || reqgamma == 100) return;
    curgamma = reqgamma;
    setgamma(curgamma);
}

void cleargamma()
{
    if(curgamma != 100 && screen) SDL_SetWindowBrightness(screen, 1.0f);
}

VARR(hasvsynctear, -1);

int curvsync = -1;
void restorevsync()
{
    if(initing || !glcontext) return;
    extern int vsync, vsynctear;
    int err = 0;

    if(hasvsynctear < 0 || (vsync && vsynctear))
    {
        err = SDL_GL_SetSwapInterval(-1);
        hasvsynctear = err ? 0 : 1;
    }

    if(err || !vsynctear || !vsync)
    {
        err = SDL_GL_SetSwapInterval(vsync);
    }

    if(!err) curvsync = vsync;
}

VARF(IDF_PERSIST, vsync, 0, 0, 1, restorevsync());
VARF(IDF_PERSIST, vsynctear, 0, 1, 1, { if(vsync) restorevsync(); });

void setupscreen(bool dogl = true)
{
    if(glcontext)
    {
        SDL_GL_DeleteContext(glcontext);
        glmemclear();
        glcontext = NULL;
    }
    if(screen)
    {
        SDL_DestroyWindow(screen);
        screen = NULL;
    }
    curvsync = -1;

    SDL_Rect desktop;
    if(SDL_GetDisplayBounds(0, &desktop) < 0) fatal("Failed querying desktop bounds: %s", SDL_GetError());
    desktopw = desktop.w;
    desktoph = desktop.h;

    if(scr_h < 0) scr_h = fullscreen ? desktoph : SCR_DEFAULTH;
    if(scr_w < 0) scr_w = (scr_h*desktopw)/desktoph;
    scr_w = clamp(scr_w, SCR_MINW, SCR_MAXW);
    scr_h = clamp(scr_h, SCR_MINH, SCR_MAXH);
    if(fullscreendesktop)
    {
        scr_w = min(scr_w, desktopw);
        scr_h = min(scr_h, desktoph);
    }

    int winx = SDL_WINDOWPOS_UNDEFINED, winy = SDL_WINDOWPOS_UNDEFINED, winw = scr_w, winh = scr_h,
        flags = SDL_WINDOW_OPENGL|SDL_WINDOW_SHOWN|SDL_WINDOW_INPUT_FOCUS|SDL_WINDOW_MOUSE_FOCUS|SDL_WINDOW_RESIZABLE;//|SDL_WINDOW_ALLOW_HIGHDPI;
    if(fullscreen)
    {
        if(fullscreendesktop)
        {
            winw = desktopw;
            winh = desktoph;
            flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
        }
        else flags |= SDL_WINDOW_FULLSCREEN;
    }

    SDL_GL_ResetAttributes();
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
#if !defined(WIN32) && !defined(__APPLE__)
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
#endif
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
    screen = SDL_CreateWindow(caption, winx, winy, winw, winh, flags);
    if(!screen) fatal("Failed to create OpenGL window: %s", SDL_GetError());
    SDL_Surface *s = loadsurface("textures/icon");
    if(s)
    {
        SDL_SetWindowIcon(screen, s);
        SDL_FreeSurface(s);
    }

    SDL_SetWindowMinimumSize(screen, SCR_MINW, SCR_MINH);
    SDL_SetWindowMaximumSize(screen, SCR_MAXW, SCR_MAXH);

#ifdef __APPLE__
    static const int glversions[] = { 32 };
#else
    static const int glversions[] = { 40, 33 };
#endif
    loopi(sizeof(glversions)/sizeof(glversions[0]))
    {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, glversions[i] / 10);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, glversions[i] % 10);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        glcontext = SDL_GL_CreateContext(screen);
        if(glcontext) break;
    }
    if(!glcontext) fatal("Failed to create an OpenGL 3.3 or greater context: %s", SDL_GetError());
    setupdisplay(dogl, engineready);
}

void resetgl()
{
    assetphase phase(assetphase::current);
    clearchanges(CHANGE_GFX|CHANGE_SHADERS);
    loopi(JOB_KINDS) if(i != JOB_SOUND) assetjobs.cancelall(i); // sounds have nothing to do with it
    assetloads loads;
    progress(0, "Resetting OpenGL..");

    bool oldengineready = engineready;
    engineready = false;

    UI::cleangl();
    game::cleangl();
    cleanupva();
    cleanupparticles();
    cleanupstains();
    cleanupsky();
    cleanupmodels();
    cleanupprefabs();
    cleanuptextures();
    cleanupblendmap();
    cleanuplights();
    aurasurf.destroy();
    hazesurf.destroy();
    cleanupbackground();
    cleanupshaders();
    cleanupgl();

    setupscreen(false);
    inputgrab(grabinput);
    gl_init();

    inbetweenframes = false;
    if(!reloadtexture(notexturetex) || !reloadtexture(blanktex) || !reloadtexture(logotexttex)) // the loading screen draws the last while the rest are still to come
        fatal("Failed to reload core textures");
    reloadfonts();
    inbetweenframes = true;
    progress(0, "Initializing..");
    restoregamma();
    restorevsync();
    initgbuffer();
    reloadshaders();
    reloadtextures();
    needmapskins();
    allchanged(true);

    engineready = oldengineready;
    if(engineready) game::askmatch();

    finishscene();
    finishloads();
    startburst();
    freealphamasks();
    trimmemory();
}

ICOMMAND(IDF_NOECHO, resetgl, "", (void), resetgl());

bool warping = false, minimized = false;
VAR(IDF_PERSIST, renderunfocused, 0, 0, 1);

static queue<SDL_Event, 32> events;

static inline bool filterevent(const SDL_Event &event)
{
    switch(event.type)
    {
        case SDL_MOUSEMOTION:
            if(grabinput && !relativemouse && !(SDL_GetWindowFlags(screen) & SDL_WINDOW_FULLSCREEN))
            {
                if(warping && event.motion.x == screenw / 2 && event.motion.y == screenh / 2)
                    return false;  // ignore any motion events generated by SDL_WarpMouse
                #ifdef __APPLE__
                if(event.motion.y == 0)
                    return false;  // let mac users drag windows via the title bar
                #endif
            }
            break;
    }
    return true;
}

template <int SIZE> static inline bool pumpevents(queue<SDL_Event, SIZE> &events)
{
    while(events.empty())
    {
        SDL_PumpEvents();
        databuf<SDL_Event> buf = events.reserve(events.capacity());
        int n = SDL_PeepEvents(buf.getbuf(), buf.remaining(), SDL_GETEVENT, SDL_FIRSTEVENT, SDL_LASTEVENT);
        if(n <= 0) return false;
        loopi(n) if(filterevent(buf.buf[i])) buf.put(buf.buf[i]);
        events.addbuf(buf);
    }
    return true;
}

static int interceptkeysym = 0;

static int interceptevents(void *data, SDL_Event *event)
{
    switch(event->type)
    {
        case SDL_KEYDOWN:
            if(event->key.keysym.sym == interceptkeysym)
            {
                interceptkeysym = -interceptkeysym;
                return 0;
            }
            break;
    }
    return 1;
}

static void clearinterceptkey()
{
    SDL_DelEventWatch(interceptevents, NULL);
    interceptkeysym = 0;
}

bool interceptkey(int sym)
{
    if(!interceptkeysym)
    {
        interceptkeysym = sym;
        SDL_FilterEvents(interceptevents, NULL);
        if(interceptkeysym < 0)
        {
            interceptkeysym = 0;
            return true;
        }
        SDL_AddEventWatch(interceptevents, NULL);
    }
    else if(abs(interceptkeysym) != sym) interceptkeysym = sym;
    SDL_PumpEvents();
    if(interceptkeysym < 0)
    {
        clearinterceptkey();
        interceptkeysym = sym;
        SDL_FilterEvents(interceptevents, NULL);
        interceptkeysym = 0;
        return true;
    }
    return false;
}

static void ignoremousemotion()
{
    SDL_PumpEvents();
    SDL_FlushEvent(SDL_MOUSEMOTION);
}

void resetcursor(bool warp, bool reset)
{
    if(warp && grabinput && !relativemouse && !(SDL_GetWindowFlags(screen) & SDL_WINDOW_FULLSCREEN))
    {
        SDL_WarpMouseInWindow(screen, screenw/2, screenh/2);
        warping = true;
    }
    if(reset) cursorx = cursory = 0.5f;
}

static void checkmousemotion(int &dx, int &dy)
{
    while(pumpevents(events))
    {
        SDL_Event &event = events.removing();
        if(event.type != SDL_MOUSEMOTION) return;
        dx += event.motion.xrel;
        dy += event.motion.yrel;
        events.remove();
    }
}

#define MOUSESPEEDEVENTS 1024 // most pending motion events examined when measuring mouse speed
float mousespeed = 0; // mouse motion since the last input poll in counts per real millisecond, unaffected by pausing or timescale

// measured over all pending motion before any is handled, as other events can split it into several game::mousemove() calls
static void checkmousespeed()
{
    static Uint64 lastcounter = 0;
    static SDL_Event motion[MOUSESPEEDEVENTS];
    Uint64 counter = SDL_GetPerformanceCounter();
    double elapsed = lastcounter ? double(counter - lastcounter)*1000/SDL_GetPerformanceFrequency() : 0;
    lastcounter = counter;
    mousespeed = 0;
    if(elapsed <= 0 || !grabinput) return;

    SDL_PumpEvents();
    int dx = 0, dy = 0, n = SDL_PeepEvents(motion, MOUSESPEEDEVENTS, SDL_PEEKEVENT, SDL_MOUSEMOTION, SDL_MOUSEMOTION);
    loopi(n) if(filterevent(motion[i]))
    {
        dx += motion[i].motion.xrel;
        dy += motion[i].motion.yrel;
    }
    mousespeed = float(sqrt(double(dx)*dx + double(dy)*dy)/elapsed);
}

// synthetic input for scripted testing, fed through the same paths as real events whatever the window focus or grab
struct inputinjector
{
    struct release { int code, millis; };
    vector<int> held;
    vector<release> releases;
    int movex = 0, movey = 0, movelast = 0, moveend = 0;

    void key(int code, bool isdown)
    {
        loopvrev(releases) if(releases[i].code == code) releases.remove(i);
        if(isdown) { if(held.find(code) < 0) held.add(code); }
        else
        {
            int n = held.find(code);
            if(n < 0) return;
            held.remove(n);
        }
        processkey(code, isdown);
    }

    void press(int code, int ms)
    {
        key(code, true);
        release &r = releases.add();
        r.code = code;
        r.millis = totalmillis + max(ms, 1); // held for at least a frame so binds see it
    }

    void releaseall()
    {
        releases.setsize(0);
        while(held.length()) key(held.last(), false);
    }

    void move(int dx, int dy, int ms)
    {
        movex += dx;
        movey += dy;
        movelast = totalmillis;
        moveend = max(moveend, totalmillis + max(ms, 0));
    }

    void update()
    {
        loopvrev(releases) if(totalmillis >= releases[i].millis) key(releases[i].code, false);
        if(!movex && !movey) return;
        int dx = movex, dy = movey;
        if(totalmillis < moveend)
        {
            float step = (totalmillis - movelast) / float(moveend - movelast);
            dx = int(roundf(movex * step));
            dy = int(roundf(movey * step));
        }
        movelast = totalmillis;
        if(!dx && !dy) return;
        movex -= dx;
        movey -= dy;
        game::mousemove(dx, dy, int(cursorx * screenw), int(cursory * screenh), screenw, screenh);
    }
} inputinject;

// the modifiers held, from the keyboard and from scripted input, which SDL's own state doesn't see
int getmodstate()
{
    int mods = SDL_GetModState();
    loopv(inputinject.held) switch(inputinject.held[i])
    {
        case SDLK_LCTRL: mods |= KMOD_LCTRL; break;
        case SDLK_RCTRL: mods |= KMOD_RCTRL; break;
        case SDLK_LSHIFT: mods |= KMOD_LSHIFT; break;
        case SDLK_RSHIFT: mods |= KMOD_RSHIFT; break;
        case SDLK_LALT: mods |= KMOD_LALT; break;
        case SDLK_RALT: mods |= KMOD_RALT; break;
        case SDLK_LGUI: mods |= KMOD_LGUI; break;
        case SDLK_RGUI: mods |= KMOD_RGUI; break;
    }
    return mods;
}

static int injectkeycode(char *name)
{
    int code = findkeycode(name);
    if(!code) conoutf(colourred, "Error: unknown key: %s", name);
    return code;
}

ICOMMAND(0, inputkey, "si", (char *name, int *isdown), { int code = injectkeycode(name); if(code) inputinject.key(code, *isdown != 0); });
ICOMMAND(0, inputpress, "si", (char *name, int *ms), { int code = injectkeycode(name); if(code) inputinject.press(code, *ms); });
ICOMMAND(0, inputrelease, "", (), inputinject.releaseall());
ICOMMAND(0, inputmouse, "iii", (int *dx, int *dy, int *ms), inputinject.move(*dx, *dy, *ms));
ICOMMAND(0, inputcursor, "ff", (float *x, float *y), { cursorx = clamp(*x, 0.f, 1.f); cursory = clamp(*y, 0.f, 1.f); });
ICOMMAND(0, inputtext, "s", (char *str), { int len = strlen(str); if(len > 0) processtextinput(str, len); });
ICOMMAND(0, inputheld, "", (), {
    vector<char> buf;
    loopv(inputinject.held)
    {
        const char *name = getkeyname(inputinject.held[i]);
        if(!name) continue;
        if(buf.length()) buf.add(' ');
        buf.put(name, strlen(name));
    }
    buf.add('\0');
    result(buf.getbuf());
});

void checkinput()
{
    checkmousespeed();
    inputinject.update();
    if(interceptkeysym) clearinterceptkey();
    //int lasttype = 0, lastbut = 0;
    bool mousemoved = false, shouldwarp = false;
    int focused = 0;
    while(pumpevents(events))
    {
        SDL_Event &event = events.remove();

        if(focused && event.type!=SDL_WINDOWEVENT) { if(grabinput != (focused>0)) inputgrab(grabinput = focused>0, shouldgrab); focused = 0; }

        switch(event.type)
        {
            case SDL_QUIT:
                quit();
                return;

#ifdef __APPLE__
            case SDL_DROPFILE:
            {
                // macOS gives a clicked link to the running game as an AppleEvent, which SDL passes on as a dropped file
                string host;
                int port = 0;
                if(event.drop.file && joinlink::parse(event.drop.file, host, port)) joinlink::queue(host, port);
                SDL_free(event.drop.file);
                break;
            }
#endif

            case SDL_TEXTINPUT:
                if(textinputmask && int(event.text.timestamp-textinputtime) >= textinputfilter)
                {
                    uchar buf[SDL_TEXTINPUTEVENT_TEXT_SIZE+1];
                    size_t len = decodeutf8(buf, sizeof(buf)-1, (const uchar *)event.text.text, strlen(event.text.text));
                    if(len > 0) { buf[len] = '\0'; processtextinput((const char *)buf, len); }
                }
                break;

            case SDL_KEYDOWN:
            case SDL_KEYUP:
                if(keyrepeatmask || !event.key.repeat)
                    processkey(event.key.keysym.sym, event.key.state==SDL_PRESSED);
                break;

            case SDL_WINDOWEVENT:
                switch(event.window.event)
                {
                    case SDL_WINDOWEVENT_CLOSE:
                        quit();
                        break;

                    case SDL_WINDOWEVENT_FOCUS_GAINED:
                        windowfocus = shouldgrab = true;
                        break;
                    case SDL_WINDOWEVENT_ENTER:
                        shouldgrab = false;
                        focused = 1;
                        break;

                    case SDL_WINDOWEVENT_FOCUS_LOST: windowfocus = false; // fall through
                    case SDL_WINDOWEVENT_LEAVE:
                        shouldgrab = false;
                        focused = -1;
                        break;

                    case SDL_WINDOWEVENT_MINIMIZED:
                        minimized = true;
                        break;

                    case SDL_WINDOWEVENT_MAXIMIZED:
                    case SDL_WINDOWEVENT_RESTORED:
                        minimized = false;
                        break;

                    case SDL_WINDOWEVENT_RESIZED:
                        break;

                    case SDL_WINDOWEVENT_SIZE_CHANGED:
                        wantdisplaysetup = true;
                        break;
                }
                break;

            case SDL_MOUSEMOTION:
                if(grabinput)
                {
                    int dx = event.motion.xrel, dy = event.motion.yrel;
                    checkmousemotion(dx, dy);
                    shouldwarp = game::mousemove(dx, dy, event.motion.x, event.motion.y, screenw, screenh); // whether game controls engine cursor
                    mousemoved = true;
                }
                else if(shouldgrab) inputgrab(grabinput = true);
                break;

            case SDL_MOUSEBUTTONDOWN:
            case SDL_MOUSEBUTTONUP:
            {
                //if(lasttype==event.type && lastbut==event.button.button) break; // why?? get event twice without it
                //switch(event.button.button)
                //{
                //    case SDL_BUTTON_LEFT: processkey(-1, event.button.state==SDL_PRESSED); break;
                //    case SDL_BUTTON_MIDDLE: processkey(-2, event.button.state==SDL_PRESSED); break;
                //    case SDL_BUTTON_RIGHT: processkey(-3, event.button.state==SDL_PRESSED); break;
                //    case SDL_BUTTON_X1: processkey(-6, event.button.state==SDL_PRESSED); break;
                //    case SDL_BUTTON_X2: processkey(-7, event.button.state==SDL_PRESSED); break;
                //}
                //lasttype = event.type;
                //lastbut = event.button.button;
                int button = event.button.button;
                if(button >= 6) button += 4; // skip mousewheel X (-4,-5) & Y (-8, 9)
                else if(button >= 4) button += 2; // skip mousewheel X (-4,-5)
                processkey(-button, event.button.state==SDL_PRESSED);
                break;
            }
            case SDL_MOUSEWHEEL:
                if(event.wheel.y > 0) { processkey(-4, true); processkey(-4, false); }
                else if(event.wheel.y < 0) { processkey(-5, true); processkey(-5, false); }
                else if(event.wheel.x > 0) { processkey(-8, true); processkey(-8, false); }
                else if(event.wheel.x < 0) { processkey(-9, true); processkey(-9, false); }
                break;
        }
    }
    if(focused) { if(grabinput != (focused>0)) inputgrab(grabinput = focused>0, shouldgrab); focused = 0; }
    if(mousemoved)
    {
        warping = false;
        if(grabinput && shouldwarp) resetcursor(true, false);
    }
}

bool pixeling = false;
int pixelingx, pixelingy;
bvec pixel(0, 0, 0);
char *pixelact = NULL;

void swapbuffers(bool overlay)
{
    recorder::capture(overlay);
    if(overlay) takescreenshots();
    if(overlay && pixeling && editmode) // before the swap, as the back buffer's contents are undefined after it
    {
        glBindFramebuffer_(GL_FRAMEBUFFER, 0);
        glReadPixels(pixelingx, pixelingy, 1, 1, GL_RGB, GL_UNSIGNED_BYTE, &pixel.v[0]);
    }
    gle::disable();
    SDL_GL_SwapWindow(screen);
    if(overlay) finishscreenshots();
}

int frameloops = 0;

VAR(IDF_PERSIST, menufps, -1, -1, VAR_MAX);
FVAR(IDF_PERSIST, menufpsrefresh, 0.1f, 1, 100);
VAR(IDF_PERSIST, menufpsrefreshoffset, 0, 1, VAR_MAX);
VAR(IDF_PERSIST, maxfps, -1, -1, VAR_MAX);
FVAR(IDF_PERSIST, maxfpsrefresh, 0.1f, 1, 100);
VAR(IDF_PERSIST, maxfpsrefreshoffset, 0, 1, VAR_MAX);

#define GETFPS(a) (a >= 0 ? a : int((refreshrate*a##refresh)+a##refreshoffset))

void limitfps(int &millis, int curmillis)
{
    int curmax = GETFPS(maxfps), curmenu = GETFPS(menufps),
        limit = (hasnoview() || (minimized && !renderunfocused)) && curmenu ? (curmax > 0 ? min(curmax, curmenu) : curmenu) : curmax;
    if(!limit || (limit >= refreshrate && vsync)) return;
    static int fpserror = 0;
    int delay = 1000/limit - (millis-curmillis);
    if(delay < 0) fpserror = 0;
    else
    {
        fpserror += 1000%limit;
        if(fpserror >= limit)
        {
            ++delay;
            fpserror -= limit;
        }
        if(delay > 0)
        {
            SDL_Delay(delay);
            millis += delay;
        }
    }
}

#ifdef WIN32
// Force Optimus setups to use the NVIDIA GPU
extern "C"
{
#ifdef __GNUC__
__attribute__((dllexport))
#else
__declspec(dllexport)
#endif
    DWORD NvOptimusEnablement = 1;

#ifdef __GNUC__
__attribute__((dllexport))
#else
__declspec(dllexport)
#endif
    DWORD AmdPowerXpressRequestHighPerformance = 1;
}
#endif

#if defined(WIN32) && !defined(_DEBUG) && !defined(__GNUC__)
void stackdumper(unsigned int type, EXCEPTION_POINTERS *ep)
{
    if(!ep) fatal("Unknown type");
    EXCEPTION_RECORD *er = ep->ExceptionRecord;
    CONTEXT *context = ep->ContextRecord;
    bigstring out;
    formatstring(out, "%s Win32 Exception: 0x%x [0x%x]\n\n", versionfname, er->ExceptionCode, er->ExceptionCode==EXCEPTION_ACCESS_VIOLATION ? er->ExceptionInformation[1] : -1);
    SymInitialize(GetCurrentProcess(), NULL, TRUE);
#ifdef _AMD64_
    STACKFRAME64 sf = {{context->Rip, 0, AddrModeFlat}, {}, {context->Rbp, 0, AddrModeFlat}, {context->Rsp, 0, AddrModeFlat}, 0};
    while(::StackWalk64(IMAGE_FILE_MACHINE_AMD64, GetCurrentProcess(), GetCurrentThread(), &sf, context, NULL, ::SymFunctionTableAccess, ::SymGetModuleBase, NULL))
    {
        union { IMAGEHLP_SYMBOL64 sym; char symext[sizeof(IMAGEHLP_SYMBOL64) + sizeof(bigstring)]; };
        sym.SizeOfStruct = sizeof(sym);
        sym.MaxNameLength = sizeof(symext) - sizeof(sym);
        IMAGEHLP_LINE64 line;
        line.SizeOfStruct = sizeof(line);
        DWORD64 symoff;
        DWORD lineoff;
        if(SymGetSymFromAddr64(GetCurrentProcess(), sf.AddrPC.Offset, &symoff, &sym) && SymGetLineFromAddr64(GetCurrentProcess(), sf.AddrPC.Offset, &lineoff, &line))
#else
    STACKFRAME sf = {{context->Eip, 0, AddrModeFlat}, {}, {context->Ebp, 0, AddrModeFlat}, {context->Esp, 0, AddrModeFlat}, 0};
    while(::StackWalk(IMAGE_FILE_MACHINE_I386, GetCurrentProcess(), GetCurrentThread(), &sf, context, NULL, ::SymFunctionTableAccess, ::SymGetModuleBase, NULL))
    {
        union { IMAGEHLP_SYMBOL sym; char symext[sizeof(IMAGEHLP_SYMBOL) + sizeof(bigstring)]; };
        sym.SizeOfStruct = sizeof(sym);
        sym.MaxNameLength = sizeof(symext) - sizeof(sym);
        IMAGEHLP_LINE line;
        line.SizeOfStruct = sizeof(line);
        DWORD symoff, lineoff;
        if(SymGetSymFromAddr(GetCurrentProcess(), sf.AddrPC.Offset, &symoff, &sym) && SymGetLineFromAddr(GetCurrentProcess(), sf.AddrPC.Offset, &lineoff, &line))
#endif
        {
            char *del = strrchr(line.FileName, '\\');
            concformatstring(out, "%s - %s [%d]\n", sym.Name, del ? del + 1 : line.FileName, line.LineNumber);
        }
    }
    fatal(out);
}
#endif

#define MAXFPSHISTORY 60

int fpspos = 0, fpshistory[MAXFPSHISTORY];

void getfps(int &fps, int &bestdiff, int &worstdiff)
{
    int total = fpshistory[MAXFPSHISTORY-1], best = total, worst = total;
    loopi(MAXFPSHISTORY-1)
    {
        int millis = fpshistory[i];
        total += millis;
        if(millis < best) best = millis;
        if(millis > worst) worst = millis;
    }

    fps = (1000*MAXFPSHISTORY)/total;
    bestdiff = 1000/best-fps;
    worstdiff = fps-1000/worst;
}

void getfps_(int *raw)
{
    int fps, bestdiff, worstdiff;
    if(*raw) fps = 1000/fpshistory[(fpspos+MAXFPSHISTORY-1)%MAXFPSHISTORY];
    else getfps(fps, bestdiff, worstdiff);
    intret(fps);
}

COMMANDN(0, getfps, getfps_, "i");

VARR(curfps, 0);
VARR(bestfps, 0);
VARR(bestfpsdiff, 0);
VARR(worstfps, 0);
VARR(worstfpsdiff, 0);

void resetfps()
{
    loopi(MAXFPSHISTORY) fpshistory[i] = 1;
    fpspos = 0;
}

void updatefps(int frames, int millis)
{
    fpshistory[fpspos++] = max(1, min(1000, millis));
    if(fpspos >= MAXFPSHISTORY) fpspos = 0;

    int fps, bestdiff, worstdiff;
    getfps(fps, bestdiff, worstdiff);

    curfps = fps;
    bestfps = fps+bestdiff;
    bestfpsdiff = bestdiff;
    worstfps = fps-worstdiff;
    worstfpsdiff = worstdiff;
}

ICOMMANDV(0, engineready, engineready ? 1 : 0);
ICOMMANDV(0, inbetweenframes, inbetweenframes ? 1 : 0);
ICOMMANDV(0, renderedframe, renderedframe ? 1 : 0);

static bool findarg(int argc, char **argv, const char *str)
{
    for(int i = 1; i<argc; i++) if(strstr(argv[i], str)==argv[i]) return true;
    return false;
}

bool progressing = false;
ICOMMANDV(0, progresswait, client::waiting());
ICOMMANDV(0, progressing, progressing ? 1 : 0);
ICOMMANDV(0, progresstype, game::getprogresswait());

FVAR(0, loadprogress, 0, 0, 1);
SVAR(0, progresstitle, "");
FVAR(0, progressamt, -1, 0, 1);
VAR(IDF_PERSIST, progressfps, -1, 30, VAR_MAX); // -1 is the monitor's refresh rate, 0 is no limit
int lastprogress = 0;

VAR(IDF_PERSIST, progressapplytime, 1, 5, 1000); // time given to finished textures each time the loading screen is drawn, so they don't pile up

void progress(float amt, const char *s, ...)
{
    bool oldconvars = consolevars;
    int oldflags = identflags;
    if(consolevars == 1 && consolerun) consolevars = 0;

    string sf;
    if(s != NULL)
    {
        va_list args;
        va_start(args, s);
        vformatstring(sf, s, args);
        va_end(args);
    }
    else copystring(sf, "Loading..");

    setsvar("progresstitle", sf);
    setfvar("progressamt", amt);

    if(progressing || !inbetweenframes || drawtex) goto progresskip;
    applyloads(progressapplytime);

    if(progressfps && lastprogress)
    {
        int curprog = progressfps >= 0 ? progressfps : refreshrate, diff = getclockticks() - lastprogress;
        if(curprog > 0 && diff >= 0 && diff < (1000 + curprog-1)/curprog) goto progresskip;
    }

    clientkeepalive();
    SDL_PumpEvents(); // keep the event queue awake to avoid appearing unresponsive

    if(verbose >= 4) conoutf(colourwhite, "%s [%.2f%%]", sf, amt*100.f);

    identflags &= ~IDF_MAP;
    progressing = true;

    {
        // what the loading screen loads for itself isn't what it's shown for
        assetowner owner(ASSET_OTHER);
        texturequeue queue(false); // nor can it do without its size
        loadtimer timer(LOADTIME_SCREEN);
        updatetextures();
        gl_drawnoview();
        swapbuffers(false);
    }

    lastprogress = getclockticks();

    updatesounds();

    progressing = false;
    identflags = oldflags;
progresskip:
    consolevars = oldconvars;
}

void progresssteps::start(int numsteps, const char *name)
{
    total = max(numsteps, 1);
    copystring(title, name);
    progress(0, "%s", title);
}

void progresssteps::step(int n)
{
    progress(min((n + 1)/float(total), 1.0f), "%s", title);
}


ICOMMAND(0, printpixel, "", (void), conoutf(colourwhite, "Pixel = 0x%.6X (%d, %d, %d)", pixel.tohexcolor(), pixel.r, pixel.g, pixel.b));
ICOMMAND(0, getpixel, "i", (int *n),
{
    switch(*n)
    {
        case 1: intret(pixel.r); break;
        case 2: intret(pixel.g); break;
        case 3: intret(pixel.b); break;
        case 0: default: intret(pixel.tohexcolor()); break;
    }
});

void readpixel(char *act, int x, int y, int numargs)
{
    if(pixeling) return;
    if(!editmode) { conoutf(colourred, "Operation only allowed in edit mode"); return; }
    if(pixelact) delete[] pixelact;
    pixelact = act && *act ? newstring(act) : NULL;
    pixeling = true;

    if(numargs > 1)
    {
        pixelingx = x;
        pixelingy = y;
    }
    else
    {
        pixelingx = screenw/2;
        pixelingy = screenh/2;
    }
}
ICOMMAND(0, readpixel, "siiN", (char *act, int *x, int *y, int *numargs), readpixel(act, *x, *y, *numargs));

static void mapslots()
{
    mapsoundslots();
    game::mapslots();
}

VAR(0, numcpus, 1, 1, 16);

int main(int argc, char **argv)
{
    #ifdef WIN32
    //atexit((void (__cdecl *)(void))_CrtDumpMemoryLeaks);
    #ifndef _DEBUG
    #ifndef __GNUC__
    __try {
    #endif
    #endif
    #endif

    #ifdef _DEBUG
        // Run unit tests
        extern void testslotmanager();
        testslotmanager();
        extern void testblendslice();
        testblendslice();
        extern void testjobs(int rounds);
        testjobs(100);
    #endif

#ifdef __GLIBC__
    mallopt(M_ARENA_MAX, 1); // one heap for all threads, as each worker would keep what its own had grown to
#endif

    currenttime = time(NULL); // initialise
    clocktime = mktime(gmtime(&currenttime));
    clockoffset = currenttime-clocktime;

    joinlink::init(argv[0]);

    // a Join link goes to a game already open before anything else, so this process neither empties the log it shares
    // with that game nor spends time loading
    for(int i = 1; i < argc; i++) if(joinlink::islink(argv[i]))
    {
        string host;
        int port = 0;
        if(joinlink::parse(argv[i], host, port) && joinlink::handoff(host, port)) return EXIT_SUCCESS;
        break;
    }

    setlogfile(NULL);
    setlocations(argv[0]);

    char *initscript = NULL;
    initing = INIT_RESET;

    // a Join link, redeclipse://host:port, given by the desktop when one is clicked
    string joinhost = "";
    int joinport = 0;
    bool joinarg = false;

    // started for a link, only the home directory counts beside it, as the desktop's handler may have been given a link
    // with quotes in it that split into options of its own, such as a script to run
    int firstlink = 0;
    for(int i = 1; i < argc; i++) if(joinlink::islink(argv[i])) { firstlink = i; break; }
    bool linked = firstlink > 0;

    // try to parse home directory argument
    // (has to be parsed first to be able to set the logfile path correctly)
    // beside a link that's only the one the handler was registered with, which comes before the link, as anything after it
    // could be part of the link split apart
    for(int i = 1; i < (linked ? firstlink : argc); i++)
    {
        if(argv[i][0] == '-') switch(argv[i][1])
        {
            case 'h': serveroption(argv[i]); break;
        }
        if(linked && argv[i][0] == '-' && argv[i][1] == 'h') break;
    }
    setlogfile(LOG_FILE);
    execfile("init.cfg", false);

    for(int i = 1; i < argc; i++)
    { // parse the rest of the arguments
        if(linked && !joinlink::islink(argv[i]))
        {
            if(argv[i][0] != '-' || argv[i][1] != 'h' || i > firstlink) conoutf(colouryellow, "Ignoring %s beside a link", argv[i]);
            continue;
        }
        if(argv[i][0] == '-') switch(argv[i][1])
        { // switches that can modify both server and client behavior
            case 'h': /* parsed first */ break;
            case 'r': /* compat, ignore */ break;
            case 'd':
            {
                switch(argv[i][2])
                {
                    case 'w': scr_w = clamp(atoi(&argv[i][3]), SCR_MINW, SCR_MAXW); if(!findarg(argc, argv, "-dh")) scr_h = -1; break;
                    case 'h': scr_h = clamp(atoi(&argv[i][3]), SCR_MINH, SCR_MAXH); if(!findarg(argc, argv, "-dw")) scr_w = -1; break;
                    case 'd': /* compat, ignore */ break;
                    case 'c': /* compat, ignore */ break;
                    case 'a': /* compat, ignore */ break;
                    case 'v': /* compat, ignore */ break;
                    case 'f': fullscreen = atoi(&argv[i][3]); break;
                    case 'F': fullscreendesktop = atoi(&argv[i][3]); break;
                    case 's': /* compat, ignore */ break;
                    case 'u': /* compat, ignore */ break;
                    default: conoutf(colourred, "Unknown display option: '%c'", argv[i][2]); break;
                }
                break;
            }
            case 'x': initscript = &argv[i][2]; break;
            default:
                if(!serveroption(argv[i])) gameargs.add(argv[i]);
                break;
        }
        else if(joinlink::islink(argv[i]))
        { // only the first link counts
            if(joinarg) continue;
            joinarg = true;
            if(!joinlink::parse(argv[i], joinhost, joinport)) conoutf(colourred, "Malformed link: %s", argv[i]);
        }
        else gameargs.add(argv[i]);
    }

    initing = NOT_INITING;

    if(joinport) joinlink::queue(joinhost, joinport);

    numcpus = clamp(SDL_GetCPUCount(), 1, 16);
    updateassetworkers();

    conoutf(colourwhite, "Loading SDL..");
    int sdlflags = SDL_INIT_TIMER|SDL_INIT_VIDEO;
    if(SDL_Init(sdlflags) < 0)
        fatal("Unable to initialize SDL: %s", SDL_GetError());
    IMG_Init(IMG_INIT_PNG|IMG_INIT_JPG); // otherwise done by the first image, which the workers would race to

    setcaption("Loading, please wait..");

    conoutf(colourwhite, "Loading eNet..");
    if(enet_initialize()<0) fatal("Unable to initialise network module");
    atexit(enet_deinitialize);
    enet_time_set(0);

    conoutf(colourwhite, "Loading game..");
    bool shouldload = initgame();

    //#ifdef WIN32
    //SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
    //#endif

    conoutf(colourwhite, "Loading video..");
    SDL_SetHint(SDL_HINT_GRAB_KEYBOARD, "0");
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "0");
    #if !defined(WIN32) && !defined(__APPLE__)
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
    #endif

    setupscreen();
    SDL_ShowCursor(SDL_FALSE);
    SDL_StopTextInput(); // workaround for spurious text-input events getting sent on first text input toggle?

#if !defined(_DEBUG)
    signal(SIGILL, fatalsignal);
    signal(SIGSEGV, fatalsignal);
    signal(SIGFPE, fatalsignal);
    signal(SIGINT, fatalsignal);
    signal(SIGABRT, fatalsignal);
    signal(SIGTERM, shutdownsignal);
#if !defined(WIN32) && !defined(__APPLE__)
    signal(SIGHUP, reloadsignal);
    signal(SIGQUIT, fatalsignal);
    signal(SIGKILL, fatalsignal);
    signal(SIGPIPE, fatalsignal);
    signal(SIGALRM, fatalsignal);
#endif
#endif

    loadbegin(false);
    conoutf(colourwhite, "Loading GL..");
    gl_checkextensions();
    gl_init();

    conoutf(colourwhite, "Loading sound..");
    initsound();

    game::start();

    conoutf(colourwhite, "Loading defaults..");
    if(!execfile("config/stdlib.cfg", false)) fatal("Cannot find data files");
    execfile("config/colours.cfg", false);
    if(!setfont()) fatal("No default font specified");
    UI::setup();

    if(!(notexture = textureload(notexturetex)))
        fatal("Could not find core textures");

    inbetweenframes = true;
    progress(0, "Please wait..");

    conoutf(colourwhite, "Loading world..");
    progress(0, "Loading world..");
    setupwind();
    fx::setup();
    emptymap(0, true, NULL, false);

    conoutf(colourwhite, "Loading config..");
    progress(0, "Loading config..");
    initing = INIT_LOAD;
    { loadstep step("Config and sounds"); rehash(false); }
    // apply the first run's settings, like the graphics preset, while still loading so they take effect as everything loads
    // rather than queueing changes that would reset and reload it all once it has
    if(shouldload && (firstrun || noconfigfile))
    {
        conoutf(colourwhite, "First run!");
        firstrun = 0;
        initing = INIT_LOAD; // rehash is done with it, but nothing these settings affect has been loaded yet
        triggereventcallbacks(CMD_EVENT_FIRSTRUN);
    }
    if(shouldload) smartmusic(0, true);
    mapslots();

    initing = NOT_INITING;

    joinlink::start(); // after the config, so joinlinks 0 keeps a test client from taking the scheme

    if(shouldload)
    {
        conoutf(colourwhite, "Loading required data..");
        progress(0, "Loading required data..");

        restoregamma();
        restorevsync();
        initgbuffer();
        { loadstep step("Shaders"); loadshaders(); }
        { loadstep step("Model configs"); findmodelscripts(); }
        { loadstep step("Images"); blanktexture = textureload(blanktex, 3); preloadstylefonts(); findimages(); }
        { loadstep step("Particles and stains"); initparticles(); initstains(); }
        finishtextures(); // the start of a world cancels what's left
        finishloads();

        conoutf(colourwhite, "Loading main..");
        progress(0, "Loading main..");

        ignoremousemotion();
        engineready = true;

        localconnect(false);
        resetfps();

        if(initscript)
        {
            scriptscope scope(SCRIPT_STARTUP);
            execute(initscript, true);
        }

        loadend();
        assetphase::current = ASSETPHASE_PLAY;

        for(frameloops = 0; ; frameloops = frameloops >= INT_MAX-1 ? MAXFPSHISTORY+1 : frameloops+1)
        {
            fx::startframe();
            if(wantdisplaysetup) setupdisplay();
            curtextscale = textscale;

            int elapsed = updatetimer(true);
            updatefps(frameloops, elapsed);

            cdpi::runframe();
            UI::poke();
            checkinput();
            joinlink::update();
            tryedit();

            checksleep();
            serverslice();
            checkserverlist();
            ircslice();

            if(frameloops)
            {
                updateassetjobs();
                RUNMAP("on_update");
                updateworldcols();
                game::updateworld();

                game::recomputecamera();
                setviewcell(camera1->o);
                aurasurf.reset();
                if(!hasnoview()) rendertags(); // tags need to be up to date before anything else uses them

                cleardynlights();

                fx::update();
                updatewind();
                UI::update();
                modeledit::update();
                updatetextures();
                updateparticles();
                updatesounds();

                if(!minimized || renderunfocused)
                {
                    inbetweenframes = renderedframe = false;

                    if(UI::processviewports())
                    {   // .. and the camera needs to be restored for the rest of the rendering
                        game::recomputecamera();
                        setviewcell(camera1->o);
                        cleardynlights();
                    }

                    gl_drawframe();
                    renderedframe = true;
                    swapbuffers();
                    inbetweenframes = true;

                    if(pixeling)
                    {
                        if(editmode && pixelact) execute(pixelact);
                        if(pixelact) delete[] pixelact;
                        pixelact = NULL;
                        pixeling = false;
                    }
                }

                if(*progresstitle || progressamt >= 0)
                {
                    setsvar("progresstitle", "");
                    setfvar("progressamt", -1.f);
                }

                setcaption(game::gametitle(), game::gametext());
                assetframe();
            }
        }
    }

    ASSERT(0);
    return EXIT_FAILURE;

#if defined(WIN32) && !defined(_DEBUG) && !defined(__GNUC__)
    } __except(stackdumper(0, GetExceptionInformation()), EXCEPTION_CONTINUE_SEARCH) { return 0; }
#endif
}
