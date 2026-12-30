#include "engine.h"
#include "textbuffer.h"

namespace UI
{
    static bool texgc = false;
    static int lastthumbnail = 0;
    vector<ident *> uiargs;

    FVAR(0, uitextscale, 1, 0, 0);

    SVAR(0, uiopencmd, "showui");
    SVAR(0, uiclosecmd, "hideui");

    TVAR(IDF_PERSIST, uiloadtex, "<comp:1,1,2>loading", 3);

    VAR(0, uihidden, 0, 0, 1);
    FVAR(IDF_PERSIST, uiscale, FVAR_NONZERO, 1, 100);
    FVAR(IDF_PERSIST, uiworldscale, FVAR_NONZERO, 50, FVAR_MAX);

    FVAR(IDF_PERSIST, uimaxdist, 0, 2048, FVAR_MAX);
    FVAR(IDF_PERSIST, uimapmaxdist, 0, 2048, FVAR_MAX);
    FVAR(IDF_PERSIST, uiviewcullpad, 0, 0.25f, FVAR_MAX); // how much a World UI may grow each way while it is culled before it pops in late
    VAR(IDF_PERSIST, uidynevicttime, 0, 10000, VAR_MAX); // how long a closed Dyn UI instance is kept before it is freed, 0 = never
    VAR(IDF_PERSIST, uidynevictcheck, 1, 1000, VAR_MAX); // how often closed Dyn UI instances are checked

    VAR(IDF_PERSIST, uitextrows, 1, 48, VAR_MAX);
    void calctextscale() { uitextscale = 1.0f/uitextrows; }

    VAR(IDF_PERSIST, uiscrollsteptime, 0, 50, VAR_MAX);
    VAR(IDF_PERSIST, uislidersteptime, 0, 50, VAR_MAX);
    VAR(IDF_PERSIST, uislotviewtime, 0, 25, VAR_MAX);

    FVAR(IDF_PERSIST, uitipoffset, -1, 0.001f, 1);

    VAR(IDF_PERSIST, uihintintime, 0, 100, VAR_MAX);
    VAR(IDF_PERSIST, uihintholdtime, 0, 1000, VAR_MAX);
    VAR(IDF_PERSIST, uihintouttime, 0, 3000, VAR_MAX);
    FVAR(IDF_PERSIST, uihintoffset2d, -0.5f, 0.125f, 0.5f);
    FVAR(IDF_PERSIST, uihintoffset3d, -0.5f, 0.0625f, 0.5f);
    FVAR(IDF_PERSIST, uihintdist, 0.f, 56.f, FVAR_MAX);
    ICOMMANDV(IDF_SAFE, uihinttime, uihintintime + uihintholdtime + uihintouttime);

    VARR(uilastmillis, 0);
    VARR(uitotalmillis, 0);
    VARR(uiclockmillis, 0);
    VARR(uiclockticks, 0);
    VARR(uicurtime, 0);

    static Texture *loadthumbnail(const char *name, int tclamp)
    {
        Texture *t = textureloaded(name);

        if(!t || t->freed)
        {
            if(uiclockticks - lastthumbnail < uislotviewtime) t = textureload(uiloadtex, 0, true, false);
            else
            {
                t = textureload(name, tclamp, true, false, texgc);
                lastthumbnail = uiclockticks;
            }
        }
        if(t->loading) t = textureload(uiloadtex, 0, true, false);

        return t;
    }

    #define SETSTR(dst, src) do { \
        if(dst) { if(dst != src && strcmp(dst, src)) { delete[] dst; dst = newstring(src); } } \
        else dst = newstring(src); \
    } while(0)

    static void quads(float x, float y, float w, float h, float tx = 0, float ty = 0, float tw = 1, float th = 1)
    {
        gle::attribf(x,   y);   gle::attribf(tx,    ty);
        gle::attribf(x+w, y);   gle::attribf(tx+tw, ty);
        gle::attribf(x+w, y+h); gle::attribf(tx+tw, ty+th);
        gle::attribf(x,   y+h); gle::attribf(tx,    ty+th);
    }

#if 0
    static void quad(float x, float y, float w, float h, float tx = 0, float ty = 0, float tw = 1, float th = 1)
    {
        gle::defvertex(2);
        gle::deftexcoord0();
        gle::begin(GL_TRIANGLE_STRIP);
        gle::attribf(x+w, y);   gle::attribf(tx+tw, ty);
        gle::attribf(x,   y);   gle::attribf(tx,    ty);
        gle::attribf(x+w, y+h); gle::attribf(tx+tw, ty+th);
        gle::attribf(x,   y+h); gle::attribf(tx,    ty+th);
        gle::end();
    }
#endif

    static void quad(float x, float y, float w, float h, const vec2 tc[4])
    {
        gle::defvertex(2);
        gle::deftexcoord0();
        gle::begin(GL_TRIANGLE_STRIP);
        gle::attribf(x+w, y);   gle::attrib(tc[1]);
        gle::attribf(x,   y);   gle::attrib(tc[0]);
        gle::attribf(x+w, y+h); gle::attrib(tc[2]);
        gle::attribf(x,   y+h); gle::attrib(tc[3]);
        gle::end();
    }

    enum
    {
        ALIGN_MASK    = 0xF,

        ALIGN_HMASK   = 0x3,
        ALIGN_HSHIFT  = 0,
        ALIGN_HNONE   = 0,
        ALIGN_LEFT    = 1,
        ALIGN_HCENTER = 2,
        ALIGN_RIGHT   = 3,

        ALIGN_VMASK   = 0xC,
        ALIGN_VSHIFT  = 2,
        ALIGN_VNONE   = 0<<2,
        ALIGN_TOP     = 1<<2,
        ALIGN_VCENTER = 2<<2,
        ALIGN_BOTTOM  = 3<<2,

        CLAMP_MASK    = 0xF0,
        CLAMP_LEFT    = 0x10,
        CLAMP_RIGHT   = 0x20,
        CLAMP_TOP     = 0x40,
        CLAMP_BOTTOM  = 0x80,

        NO_ADJUST     = ALIGN_HNONE | ALIGN_VNONE,
        ALIGN_DEFAULT = ALIGN_HCENTER | ALIGN_VCENTER,
        ALIGN_WORLD   = ALIGN_HCENTER | ALIGN_TOP
    };

    enum
    {
        STATE_HOVER       = 1<<0,
        STATE_PRESS       = 1<<1,
        STATE_HOLD        = 1<<2,
        STATE_RELEASE     = 1<<3,
        STATE_ALT_PRESS   = 1<<4,
        STATE_ALT_HOLD    = 1<<5,
        STATE_ALT_RELEASE = 1<<6,
        STATE_ESC_PRESS   = 1<<7,
        STATE_ESC_HOLD    = 1<<8,
        STATE_ESC_RELEASE = 1<<9,
        STATE_SCROLL_UP   = 1<<10,
        STATE_SCROLL_DOWN = 1<<11,
        STATE_HIDDEN      = 1<<12,

        STATE_PRESS_MASK = STATE_PRESS | STATE_ALT_PRESS | STATE_ESC_PRESS,
        STATE_HOLD_MASK = STATE_HOLD | STATE_ALT_HOLD | STATE_ESC_HOLD,

        STATE_ALL = STATE_HOVER|STATE_PRESS|STATE_HOLD|STATE_RELEASE|STATE_ALT_PRESS|STATE_ALT_HOLD|STATE_ALT_RELEASE|STATE_ESC_PRESS|STATE_ESC_HOLD|STATE_ESC_RELEASE|STATE_SCROLL_UP|STATE_SCROLL_DOWN|STATE_HIDDEN
    };

    enum
    {
        SETSTATE_ANY = 0,
        SETSTATE_INSIDE,
        SETSTATE_FOCUSED
    };

    struct Object;
    struct Window;
    static bool buildingmap();
    static bool compmapdef = false; // building a composite texture whose arguments are Map script
    struct Surface;

    static Object *buildparent = NULL, *inputsteal = NULL;
    struct TextField;
    static TextField *textfocus = NULL; // the text field holding the keyboard
    static int textfocussurface();

    #define BUILD(type, o, setup, contents) do { \
        if(buildparent) \
        { \
            type *o = buildparent->buildtype<type>(); \
            if(o) \
            { \
                setup; \
                o->buildchildren(contents); \
            } \
        } \
    } while(0)

    enum
    {
        CHANGE_SHADER = 1<<0,
        CHANGE_COLOR  = 1<<1,
        CHANGE_BLEND  = 1<<2
    };
    static Object *drawing = NULL;
    static bool propagating = false;

    enum { BLEND_ALPHA, BLEND_MOD, BLEND_SRC, BLEND_BUFFER, BLEND_GLOW, BLEND_MAX };
    static int changed = 0, surfacetype = -1, surfaceinput = SURFACE_FOREGROUND, surfaceformat = 0, blendtype = BLEND_ALPHA, blendtypedef = BLEND_ALPHA;
    static bool blendsep = false, blendsepdef = false;
    static float *surfacehint2d = NULL, *surfacehint3d = NULL;

    void setblend(int type, bool sep, bool force = false)
    {
        if(type < 0 || type >= BLEND_MAX) type = BLEND_ALPHA;

        const GLenum mappings[BLEND_MAX][4] {
            { GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE_MINUS_DST_ALPHA, GL_ONE },
            { GL_ZERO, GL_SRC_COLOR, GL_ONE_MINUS_DST_ALPHA, GL_ONE },
            { GL_ONE, GL_ZERO, GL_ONE, GL_ZERO },
            { GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA },
            { GL_SRC_ALPHA, GL_ONE, GL_ONE, GL_ONE_MINUS_SRC_ALPHA }
        };

        if(force || blendtype != type || blendsep != sep)
        {
            blendtype = type;
            blendsep = sep;
            if(sep) glBlendFuncSeparate_(mappings[type][0], mappings[type][1], mappings[type][2], mappings[type][3]);
            else glBlendFunc(mappings[type][0], mappings[type][1]);
        }
    }

    void resetblend(bool force = false)
    {
        if(force)
        {
            blendtypedef = BLEND_ALPHA;
            blendsepdef = true; // all roads lead to visor now
        }
        setblend(blendtypedef, blendsepdef, force);
    }

    #define UIREVCMDC(func, types, argtypes, body) \
        ICOMMAND(IDF_SAFE, ui##func, types, argtypes, \
        { \
            for(Object *o = buildparent; o != NULL; o = o->parent) \
            { \
                body; \
                if(o->istype<Window>()) break; \
            } \
        });

    #define UIREVCMDW(func, types, argtypes, body) \
        ICOMMAND(IDF_SAFE, ui##func, types, argtypes, \
        { \
            for(Object *o = buildparent; o != NULL; o = o->parent) \
            { \
                if(o->istype<Window>()) break; \
                body; \
            } \
        });

    #define UICMD(utype, uname, vname, valtype, args, body) \
        ICOMMAND(IDF_SAFE, ui##uname##vname, valtype, args, { \
            if(buildparent && buildparent->istype<utype>()) \
            { \
                utype *o = (utype *)buildparent; \
                body; \
            } \
            else if(!propagating) scriptconoutf(colourorange, "Warning: parent %s not a %s class for ui%s%s", buildparent ? buildparent->gettype() : "<null>", #utype, #uname, #vname); \
        });

    #define UIARGB(utype, uname, vname) \
        UICMD(utype, uname, vname, "iN$", (int *val, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = *val!=0; \
            else if(*numargs < 0) intret(o->vname ? 1 : 0); \
            else printvar(id, o->vname ? 1 : 0); \
        });

    #define UIARGK(utype, uname, vname, valtype, type, cmin, cmax, valdef) \
        UICMD(utype, uname, vname, valtype "N$", (type *val, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = type(clamp((valdef), cmin, cmax)); \
            else if(*numargs < 0) type##ret(o->vname); \
            else print##type##var(id, o->vname); \
        });

    #define UIARGSCALED(utype, uname, vname, valtype, type, cmin, cmax) \
        UICMD(utype, uname, vname, valtype "N$", (type *val, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = type(clamp(*val, cmin, cmax) * uiscale); \
            else if(*numargs < 0) type##ret(o->vname * uiscale); \
            else print##type##var(id, o->vname * uiscale); \
        });

    #define UIARG(utype, uname, vname, valtype, type, cmin, cmax) \
        UICMD(utype, uname, vname, valtype "N$", (type *val, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = type(clamp(*val, cmin, cmax)); \
            else if(*numargs < 0) type##ret(o->vname); \
            else print##type##var(id, o->vname); \
        });

    #define UICMDT(utype, uname, vname, valtype, args, body) \
        ICOMMAND(IDF_SAFE, ui##uname##vname, valtype, args, { \
            if(buildparent && buildparent->is##uname()) \
            { \
                utype *o = (utype *)buildparent; \
                body; \
            } \
            else if(!propagating) scriptconoutf(colourorange, "Warning: parent %s not a %s type for ui%s%s", buildparent ? buildparent->gettype() : "<null>", #uname, #uname, #vname); \
        });

    #define UIARGTB(utype, uname, vname) \
        UICMDT(utype, uname, vname, "iN$", (int *val, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = *val!=0; \
            else if(*numargs < 0) intret(o->vname ? 1 : 0); \
            else printvar(id, o->vname ? 1 : 0); \
        });

    #define UIARGTK(utype, uname, vname, valtype, type, cmin, cmax, valdef) \
        UICMDT(utype, uname, vname, valtype "N$", (type *val, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = type(clamp((valdef), cmin, cmax)); \
            else if(*numargs < 0) type##ret(o->vname); \
            else print##type##var(id, o->vname); \
        });

    #define UIARGSCALEDT(utype, uname, vname, valtype, type, cmin, cmax) \
        UICMDT(utype, uname, vname, valtype "N$", (type *val, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = type(clamp(*val, cmin, cmax) * uiscale); \
            else if(*numargs < 0) type##ret(o->vname * uiscale); \
            else print##type##var(id, o->vname * uiscale); \
        });

    #define UIARGT(utype, uname, vname, valtype, type, cmin, cmax) \
        UICMDT(utype, uname, vname, valtype "N$", (type *val, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = type(clamp(*val, cmin, cmax)); \
            else if(*numargs < 0) type##ret(o->vname); \
            else print##type##var(id, o->vname); \
        });

    struct ClipArea
    {
        float x1, y1, x2, y2;

        ClipArea(float x, float y, float w, float h) : x1(x), y1(y), x2(x+w), y2(y+h) {}

        void intersect(const ClipArea &c)
        {
            x1 = max(x1, c.x1);
            y1 = max(y1, c.y1);
            x2 = max(x1, min(x2, c.x2));
            y2 = max(y1, min(y2, c.y2));

        }

        bool isfullyclipped(float x, float y, float w, float h)
        {
            return x1 == x2 || y1 == y2 || x >= x2 || y >= y2 || x+w <= x1 || y+h <= y1;
        }

        void scissor();
        void stencil(int ref);
    };

    static vector<ClipArea> clipstack;

    static inline bool isfullyclipped(float x, float y, float w, float h)
    {
        if(clipstack.empty()) return false;
        return clipstack.last().isfullyclipped(x, y, w, h);
    }

    static Object *textfieldkept = NULL; // what was clicked that keeps the text field inside it, only good during the click

    struct Object
    {
        static const char *curtag;
        static int buildlevel, taglevel;

        Object *parent;
        int buildchild;
        float x, y, w, h, ox, oy;
        float lastx, lasty, lastsx, lastsy, lastw, lasth;
        bool overridepos, drawn, textfieldkeep;
        uchar adjust;
        ushort state, childstate, allowstate;
        vector<Object *> children, orphans;
        char *tag;

        Object() : buildchild(-1), ox(0), oy(0), lastx(0), lasty(0), lastsx(0), lastsy(0), lastw(0), lasth(0),
            overridepos(false), drawn(false), textfieldkeep(false), adjust(0), state(0), childstate(0), allowstate(STATE_ALL), tag(NULL) {}

        virtual ~Object()
        {
            if(inputsteal == this)
                inputsteal = NULL;
            clearchildren();
            DELETEA(tag);
        }

        void resetlayout()
        {
            x = y = w = h = 0;
            if(overridepos)
            {
                x = ox;
                y = oy;
            }
        }

        void reset()
        {
            resetlayout();
            parent = NULL;
            adjust = ALIGN_DEFAULT;
        }

        virtual uchar childalign() const { return ALIGN_DEFAULT; }

        void reset(Object *parent_)
        {
            resetlayout();
            parent = parent_;
            adjust = parent ? parent->childalign() : ALIGN_DEFAULT;
            textfieldkeep = false;
        }

        void setup()
        {
        }

        void clearchildren()
        {
            children.deletecontents();
            orphans.deletecontents();
        }

        #define loopchildren(o, body) do { \
            loopv(children) \
            { \
                Object *o = children[i]; \
                body; \
            } \
        } while(0)

        #define loopchildrenrev(o, body) do { \
            loopvrev(children) \
            { \
                Object *o = children[i]; \
                body; \
            } \
        } while(0)

        #define loopchildrange(start, end, o, body) do { \
            for(int i = start; i < end; i++) \
            { \
                Object *o = children[i]; \
                body; \
            } \
        } while(0)

        #define loopinchildren(o, cx, cy, inbody, outbody) \
            loopchildren(o, \
            { \
                float o##x = cx - o->x; \
                float o##y = cy - o->y; \
                if(o##x >= 0 && o##x < o->w && o##y >= 0 && o##y < o->h) \
                { \
                    inbody; \
                } \
                outbody; \
            })

        #define loopinchildrenrev(o, cx, cy, inbody, outbody) \
            loopchildrenrev(o, \
            { \
                float o##x = cx - o->x; \
                float o##y = cy - o->y; \
                if(o##x >= 0 && o##x < o->w && o##y >= 0 && o##y < o->h) \
                { \
                    inbody; \
                } \
                outbody; \
            })

        virtual void prepare()
        {
            loopchildren(o, o->prepare());
        }

        virtual void layout()
        {
            w = h = 0;
            loopchildren(o,
            {
                o->x = o->y = 0;
                o->layout();
                w = max(w, o->x + o->w);
                h = max(h, o->y + o->h);
            });
        }

        void adjustchildrento(float px, float py, float pw, float ph)
        {
            loopchildren(o, o->adjustlayout(px, py, pw, ph));
        }

        virtual void adjustchildren()
        {
            adjustchildrento(0, 0, w, h);
        }

        void adjustlayout(float px, float py, float pw, float ph)
        {
            if(overridepos)
            {
                x = ox;
                y = oy;
            }
            else
            {
                switch(adjust&ALIGN_HMASK)
                {
                    case ALIGN_LEFT:    x = px; break;
                    case ALIGN_HCENTER: x = px + (pw - w) / 2; break;
                    case ALIGN_RIGHT:   x = px + pw - w; break;
                }

                switch(adjust&ALIGN_VMASK)
                {
                    case ALIGN_TOP:     y = py; break;
                    case ALIGN_VCENTER: y = py + (ph - h) / 2; break;
                    case ALIGN_BOTTOM:  y = py + ph - h; break;
                }
            }

            if(adjust&CLAMP_MASK)
            {
                if(adjust&CLAMP_LEFT)   { w += x - px; x = px; }
                if(adjust&CLAMP_RIGHT)    w = px + pw - x;
                if(adjust&CLAMP_TOP)    { h += y - py; y = py; }
                if(adjust&CLAMP_BOTTOM)   h = py + ph - y;
            }

            adjustchildren();
            lastx = x; lasty = y;
            lastw = w; lasth = h;
        }

        virtual void setalign(int xalign, int yalign)
        {
            adjust &= ~ALIGN_MASK;
            adjust |= (clamp(xalign, -2, 1)+2)<<ALIGN_HSHIFT;
            adjust |= (clamp(yalign, -2, 1)+2)<<ALIGN_VSHIFT;
        }

        virtual void setclamp(int left, int right, int top, int bottom)
        {
            adjust &= ~CLAMP_MASK;
            if(left) adjust |= CLAMP_LEFT;
            if(right) adjust |= CLAMP_RIGHT;
            if(top) adjust |= CLAMP_TOP;
            if(bottom) adjust |= CLAMP_BOTTOM;
        }

        void setpos(float xpos, float ypos)
        {
            x = ox = xpos;
            y = oy = ypos;
            overridepos = true;
        }

        void resetpos()
        {
            x = ox = y = oy = 0;
            overridepos = false;
        }

        virtual bool isfocus() const
        {
            return false;
        }

        virtual bool target(float cx, float cy)
        {
            return false;
        }

        virtual bool rawkey(int code, bool isdown)
        {
            loopchildrenrev(o,
            {
                if(o->rawkey(code, isdown)) return true;
            });
            return false;
        }

        virtual bool key(int code, bool isdown)
        {
            loopchildrenrev(o,
            {
                if(o->key(code, isdown)) return true;
            });
            return false;
        }

        virtual bool textinput(const char *str, int len)
        {
            loopchildrenrev(o,
            {
                if(o->textinput(str, len)) return true;
            });
            return false;
        }

        virtual void init() {}

        virtual void startdraw() {}
        virtual void enddraw() {}

        void enddraw(int change)
        {
            enddraw();

            changed &= ~change;
            if(changed)
            {
                if(changed&CHANGE_SHADER) hudshader->set();
                if(changed&CHANGE_COLOR) gle::colorf(1, 1, 1);
                if(changed&CHANGE_BLEND) resetblend();
            }
        }

        void changedraw(int change = 0)
        {
            if(!drawing)
            {
                startdraw();
                changed = change;
            }
            else if(drawing->gettype() != gettype())
            {
                drawing->enddraw(change);
                startdraw();
                changed = change;
            }
            drawing = this;
        }

        virtual void draw(float sx, float sy)
        {
            lastsx = sx;
            lastsy = sy;
            drawn = true;

            loopchildren(o,
            {
                if(!isfullyclipped(sx + o->x, sy + o->y, o->w, o->h))
                    o->draw(sx + o->x, sy + o->y);
            });
        }

        void resetstate()
        {
            drawn = false;
            state &= STATE_HOLD_MASK;
            childstate &= STATE_HOLD_MASK;
        }
        void resetchildstate()
        {
            resetstate();
            loopchildren(o, o->resetchildstate());
        }

        bool hasstate(int chkflags) const { return allowstate&chkflags && (state & ~childstate)&chkflags; }
        bool haschildstate(int chkflags) const
        {
            bool cs = allowstate&chkflags && (state | childstate)&chkflags;
            bool steal = (this == inputsteal || !inputsteal) || (state & (STATE_SCROLL_UP|STATE_SCROLL_DOWN));
            return cs && steal;
        }

        #define DOSTATES \
            DOSTATE(STATE_HOVER, hover) \
            DOSTATE(STATE_PRESS, press) \
            DOSTATE(STATE_HOLD, hold) \
            DOSTATE(STATE_RELEASE, release) \
            DOSTATE(STATE_ALT_HOLD, althold) \
            DOSTATE(STATE_ALT_PRESS, altpress) \
            DOSTATE(STATE_ALT_RELEASE, altrelease) \
            DOSTATE(STATE_ESC_HOLD, eschold) \
            DOSTATE(STATE_ESC_PRESS, escpress) \
            DOSTATE(STATE_ESC_RELEASE, escrelease) \
            DOSTATE(STATE_SCROLL_UP, scrollup) \
            DOSTATE(STATE_SCROLL_DOWN, scrolldown)

        bool setstate(int state, float cx, float cy, int mask = 0, int mode = SETSTATE_INSIDE, int setflags = 0)
        {
            switch(state)
            {
            #define DOSTATE(chkflags, func) case chkflags: if(allowstate&chkflags) { func##children(cx, cy, true, mask, mode, setflags | chkflags); return haschildstate(chkflags); } break;
            DOSTATES
            #undef DOSTATE
            }
            return false;
        }

        void clearstate(int chkflags)
        {
            state &= ~chkflags;
            if(childstate & chkflags)
            {
                loopchildren(o, { if((o->state | o->childstate) & chkflags) o->clearstate(chkflags); });
                childstate &= ~chkflags;
            }
        }

        #define propagatestate(o, cx, cy, mask, mode, body) \
            loopchildrenrev(o, \
            { \
                if(((o->state | o->childstate) & mask) != mask) continue; \
                float o##x = cx - o->x; \
                float o##y = cy - o->y; \
                bool oinside = true; \
                if(mode != SETSTATE_INSIDE) \
                { \
                    if(o##x < 0.0f || o##x >= o->w || \
                       o##y < 0.0f || o##y >= o->h) \
                        oinside = false; \
                    \
                    o##x = clamp(o##x, 0.0f, o->w); \
                    o##y = clamp(o##y, 0.0f, o->h); \
                    body; \
                } \
                else if(o##x >= 0 && o##x < o->w && o##y >= 0 && o##y < o->h) \
                { \
                    body; \
                } \
            })

        #define DOSTATE(chkflags, func) \
            virtual void func##children(float cx, float cy, bool cinside, int mask, int mode, int setflags) \
            { \
                if(!(allowstate&chkflags)) return; \
                propagatestate(o, cx, cy, mask, mode, \
                { \
                    o->func##children(ox, oy, oinside, mask, mode, setflags); \
                    childstate |= (o->state | o->childstate) & (setflags); \
                }); \
                if(mode != SETSTATE_FOCUSED || isfocus()) \
                { \
                    if(target(cx, cy)) state |= (setflags); \
                    func(cx, cy, cinside); \
                } \
                if(textfieldkeep && cinside && (chkflags)&STATE_PRESS_MASK) textfieldkept = this; \
            } \
            virtual void func(float cx, float cy, bool inside) {}
        DOSTATES
        #undef DOSTATE

        static const char *typestr() { return "#Object"; }
        virtual const char *gettype() const { return typestr(); }
        virtual const char *getname() const { return gettype(); }
        virtual const char *gettypename() const { return gettype(); }

        template<class T> bool istype() const { return T::typestr() == gettype(); }
        bool isnamed(const char *name) const { return name[0] == '#' ? name == gettypename() : !strcmp(name, getname()); }

        virtual bool iswindow() const { return true; }
        virtual bool isfill() const { return false; }
        virtual bool iscolour() const { return false; }
        virtual bool istext() const { return false; }
        virtual bool isrender() const { return false; }
        virtual bool isviewport() const { return false; }
        virtual bool isimage() const { return false; }
        virtual bool istextfield() const { return false; }
        virtual bool isclip() const { return false; }
        virtual bool isradar() const { return false; }
        virtual bool ispreview() const { return false; }
        virtual bool ismodelpreview() const { return false; }
        virtual bool iskeycatcher() const { return false; }

        Object *find(const char *name, bool recurse = true, const Object *exclude = NULL) const
        {
            loopchildren(o,
            {
                if(o != exclude && o->isnamed(name)) return o;
            });
            if(recurse) loopchildren(o,
            {
                if(o != exclude)
                {
                    Object *found = o->find(name);
                    if(found) return found;
                }
            });
            return NULL;
        }

        Object *findsibling(const char *name) const
        {
            for(const Object *prev = this, *cur = parent; cur; prev = cur, cur = cur->parent)
            {
                Object *o = cur->find(name, true, prev);
                if(o) return o;
            }
            return NULL;
        }

        template<class T> T *buildtype()
        {
            T *t = NULL;

            if(curtag)
            { // tag items so we can move through the list in case something was removed
                for(int i = buildchild; i < children.length(); i++)
                { // search the siblings in case an item before it has moved
                    Object *o = children[i];
                    if(!o->istype<T>() || !o->tag || strcmp(o->tag, curtag)) continue;
                    t = (T *)o;
                    if(i > buildchild) for(int j = i - 1; j >= buildchild; j--)
                    { // orphan siblings up to this point so we can bring the object forward
                        orphans.add(children[j]);
                        children.remove(j);
                    }
                    break;
                }
                if(!t) loopv(orphans)
                { // search the orphans in case it moved
                    Object *o = orphans[i];
                    if(!o->istype<T>() || !o->tag || strcmp(o->tag, curtag)) continue;
                    children.insert(buildchild, o);
                    orphans.remove(i);
                    t = (T *)o;
                    i--;
                }
            }

            if(!t)
            {
                if(children.inrange(buildchild))
                {
                    Object *o = children[buildchild];
                    if(o->istype<T>() && !o->tag) t = (T *)o;
                    else
                    {
                        if(o->tag) orphans.add(o);
                        else delete o;
                        t = new T;
                        children[buildchild] = t;
                    }
                }
                else
                {
                    t = new T;
                    children.add(t);
                }
            }

            t->reset(this);

            if(t->tag && (!curtag || strcmp(t->tag, curtag)))
            {
                delete[] t->tag;
                t->tag = NULL;
            }
            if(!t->tag && curtag) t->tag = newstring(curtag);

            buildchild++;
            return t;
        }

        void buildchildren(uint *contents)
        {
            if((*contents&CODE_OP_MASK) == CODE_EXIT) clearchildren();
            else
            {
                Object *oldparent = buildparent;
                buildparent = this;
                buildchild = 0;

                const char *oldttag = curtag;
                if(buildlevel != taglevel) curtag = NULL;
                buildlevel++;

                DOMAP(buildingmap(), executeret(contents));
                while(children.length() > buildchild)
                    delete children.pop();
                orphans.deletecontents();

                curtag = oldttag;
                buildlevel--;

                buildparent = oldparent;
            }
            resetstate();
        }

        virtual int childcolumns() const { return children.length(); }
    };

    const char *Object::curtag = NULL;
    int Object::buildlevel = -1, Object::taglevel = -1;

    ICOMMAND(IDF_SAFE, uigroup, "e", (uint *children),
        BUILD(Object, o, o->setup(), children));

    #define UIOBJCMD(vname, valtype, args, body) \
        ICOMMAND(IDF_SAFE, ui##vname, valtype, args, { \
            if(buildparent) \
            { \
                Object *o = buildparent; \
                body; \
            } \
            else if(!propagating) scriptconoutf(colourorange, "Warning: No object available for ui%s", #vname); \
        });

    #define UIOBJARGB(vname) \
        UIOBJCMD(vname, "iN$", (int *val, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = *val!=0; \
            else if(*numargs < 0) intret(o->vname ? 1 : 0); \
            else printvar(id, o->vname ? 1 : 0); \
        });

    #define UIOBJARGK(vname, valtype, type, cmin, cmax, valdef) \
        UIOBJCMD(vname, valtype "N$", (type *val, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = type(clamp((valdef), cmin, cmax)); \
            else if(*numargs < 0) type##ret(o->vname); \
            else print##type##var(id, o->vname); \
        });

    #define UIOBJARGSCALED(vname, valtype, type, cmin, cmax) \
        UIOBJCMD(vname, valtype "N$", (type *val, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = type(clamp(*val, cmin, cmax) * uiscale); \
            else if(*numargs < 0) type##ret(o->vname * uiscale); \
            else print##type##var(id, o->vname * uiscale); \
        });

    #define UIOBJARG(vname, valtype, type, cmin, cmax) \
        UIOBJCMD(vname, valtype "N$", (type *val, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = type(clamp(*val, cmin, cmax)); \
            else if(*numargs < 0) type##ret(o->vname); \
            else print##type##var(id, o->vname); \
        });

    UIOBJARGB(overridepos);
    UIOBJCMD(setpos, "ff", (float *xpos, float *ypos), o->setpos(*xpos, *ypos));
    UIOBJCMD(resetpos, "", (), o->resetpos());
    UIOBJARG(allowstate, "b", int, 0, int(STATE_ALL));
    UIOBJARGB(textfieldkeep); // a click anywhere on this leaves the text field inside it with the keyboard

    ICOMMANDVS(IDF_SAFE, uitype, buildparent ? buildparent->gettype() : "");
    ICOMMANDV(IDF_SAFE, uidrawn, buildparent && buildparent->drawn ? 1 : 0);
    ICOMMANDVS(IDF_SAFE, uitagid, buildparent ? buildparent->tag : "");
    ICOMMANDVS(IDF_SAFE, uicurtag, Object::curtag ? Object::curtag : "");
    ICOMMANDV(IDF_SAFE, uibuildlevel, Object::buildlevel);
    ICOMMANDV(IDF_SAFE, uitaglevel, Object::taglevel);

    static inline void stopdrawing()
    {
        if(drawing)
        {
            drawing->enddraw(0);
            drawing = NULL;
        }
    }

    Surface *surface = NULL, *surfaces[SURFACE_MAX] = { NULL, NULL, NULL, NULL, NULL };
    vector<Surface *> surfacestack;
    Window *window = NULL;

    struct Code
    {   // shared between a Dyn UI and its instances, freed when the last of them lets go
        char *body;
        uint *code;
        int refs;

        Code(const char *str) : body(newstring(str)), code(compilecode(str)), refs(1) {}
        ~Code()
        {
            DELETEA(body);
            freecode(code);
        }

        static Code *create(const char *str, bool mapdef)
        {   // map scripts compile as map scripts, however they were defined
            if(!str || !*str) return NULL;
            Code *c = NULL;
            DOMAP(mapdef, c = new Code(str));
            return c;
        }
        static Code *share(Code *c) { if(c) c->refs++; return c; }
        static void release(Code *&c)
        {
            if(c && --c->refs <= 0) delete c;
            c = NULL;
        }
    };

    #define WINSTYLE_ENUM(en, um) en(um, Normal, NORMAL) en(um, Tool Tip, TOOLTIP) en(um, Popup, POPUP) en(um, Crosshair, CROSSHAIR) en(um, Cursor, CURSOR) en(um, Max, MAX)
    ENUM_DLN(WINSTYLE);

    struct WindowKey
    {   // a key the window takes while it's showing, given again each time it's built
        int code;
        Code *action;
        bool given;
    };

    struct Window : Object
    {
        vector<WindowKey> keys;
        char *name, *dyn;
        Code *contents, *onshow, *onhide, *vistest, *forcetest;
        bool exclusive, mapdef, spent, saved, menu, passthrough, persist, ontop, attached, visible, shown, discarded, culled, drawcalc;
        int allowinput, proxinput, winstyle, lasthit, lastshow, lasthide, lastpoke, lastvistest, zindex, numargs, initargs, hint;
        float px, py, pw, ph,
              maxdist, yaw, pitch, curyaw, curpitch, detentyaw, detentpitch,
              scale, dist, hitx, hity;
        vec2 sscale, soffset;
        vec origin, hintshift, pos, wright, wdown, wnormal;
        tagval args[MAXARGS];

        Window(const char *name_, Code *contents_, Code *onshow_, Code *onhide_, Code *vistest_, Code *forcetest_, bool mapdef_, const char *dyn_ = NULL, tagval *args_ = NULL, int numargs_ = 0) :
            name(newstring(name_)), dyn(dyn_ && *dyn_ ? newstring(dyn_) : NULL),
            contents(Code::share(contents_)), onshow(Code::share(onshow_)), onhide(Code::share(onhide_)), vistest(Code::share(vistest_)), forcetest(Code::share(forcetest_)),
            exclusive(false), mapdef(mapdef_), spent(false),
            menu(false), passthrough(false), persist(false), ontop(false), attached(false), visible(false), shown(false), discarded(false), culled(false), drawcalc(false),
            allowinput(0), proxinput(0), winstyle(WINSTYLE_NORMAL), lasthit(0), lastshow(0), lasthide(0), lastpoke(0), lastvistest(0), zindex(0), numargs(0), initargs(0), hint(0),
            px(0), py(0), pw(0), ph(0),
            maxdist(0), yaw(-1), pitch(0), curyaw(0), curpitch(0), detentyaw(0), detentpitch(0),
            scale(1), dist(0), hitx(-1), hity(-1),
            sscale(1, 1), soffset(0, 0),
            origin(0, 0, 0), hintshift(0, 0, 0), pos(0, 0, 0), wright(1, 0, 0), wdown(0, 0, -1), wnormal(0, 1, 0)
        {
            numargs = initargs = 0;
            loopi(MAXARGS) args[i].setnull();
            if(args_ && numargs_ > 0)
            {
                numargs = initargs = min(numargs_, int(MAXARGS));
                memcpy(args, args_, numargs*sizeof(tagval));
            }
        }
        ~Window()
        {
            delete[] name;
            DELETEA(dyn);
            Code::release(contents);
            Code::release(onshow);
            Code::release(onhide);
            Code::release(vistest);
            Code::release(forcetest);
            loopv(keys) Code::release(keys[i].action);
            resetargs(true);
        }

        void setkey(int code, const char *action)
        {
            loopv(keys) if(keys[i].code == code)
            {
                WindowKey &k = keys[i];
                if(!k.action || strcmp(k.action->body, action))
                {   // compiled again only when the action changes, as it's given each time the window is built
                    Code::release(k.action);
                    k.action = Code::create(action, mapdef);
                }
                k.given = true;
                return;
            }
            WindowKey &k = keys.add();
            k.code = code;
            k.action = Code::create(action, mapdef);
            k.given = true;
        }

        WindowKey *getkey(int code)
        {
            loopv(keys) if(keys[i].code == code) return &keys[i];
            return NULL;
        }

        static const char *typestr() { return "#Window"; }
        const char *gettype() const { return typestr(); }
        const char *getname() const { return name; }

        bool iswindow() const { return true; }

        void build();

        void resetargs(bool full = false)
        {
            if(full) initargs = 0;
            numargs = initargs;
            int n = MAXARGS - initargs;
            loopi(n) args[i + initargs].reset();
        }

        int allocarg(int n)
        {
            if(n > 0) // > 0 is uiarg1, uiarg2, ... uiargN
            {
                if(n > MAXARGS) return -1; // not zero-indexed!
                while(n > numargs) args[++numargs].reset(); // n at least equal numargs
                return n - 1; // return zero indexed
            }
            else if(n < 0) resetargs(n < -1); // < 0 is reset
            else if(numargs >= MAXARGS) return -1; // 0 is next arg
            numargs++;
            return numargs - 1;
        }

        void setarg(int val, int n = 0)
        {
            int arg = allocarg(n);
            if(arg < 0) return;
            args[arg].setint(val);
        }

        void setarg(bool val, int n = 0)
        {
            int arg = allocarg(n);
            if(arg < 0) return;
            args[arg].setint(val ? 1 : 0);
        }

        void setarg(float val, int n = 0)
        {
            int arg = allocarg(n);
            if(arg < 0) return;
            args[arg].setfloat(val);
        }

        void setarg(const char *val, int n = 0)
        {
            int arg = allocarg(n);
            if(arg < 0) return;
            args[arg].setstr(newstring(val));
        }

        void setarg(char *val, int n = 0)
        {
            int arg = allocarg(n);
            if(arg < 0) return;
            args[arg].setstr(newstring(val));
        }

        void setargs()
        {
            loopi(MAXARGS)
            {
                if(i >= numargs) uiargs[i]->reset();
                else uiargs[i]->copyval(args[i]);
                // the window runs as itself, but executing an argument that is Map script runs it as Map script
                if(compmapdef) uiargs[i]->flags |= IDF_MAP;
                else uiargs[i]->flags &= ~IDF_MAP;
            }
        }

        // a map window that used up its steps is shut until the map loads again, as it would use them up every frame
        void spend()
        {
            if(spent) return;
            spent = true;
            conoutf(colourorange, "Sandbox: map UI %s used up its steps and won't show again until the map loads", name);
        }

        bool runtest(Code *test)
        {   // map windows run their tests as map scripts, and the tests can ask about their own window
            if(spent) return false;
            Window *oldwindow = window;
            window = this;
            setargs();
            bool ret = false;
            scriptscope scope(SCRIPT_UI, name, test == forcetest ? "force test" : "visible test");
            if(mapdef)
            {
                sandboxscope budget(SANDBOX_STEPS);
                DOMAP(mapdef, ret = executebool(test->code));
                if(budget.spent()) { spend(); ret = false; }
            }
            else DOMAP(mapdef, ret = executebool(test->code));
            window = oldwindow;
            return ret;
        }

        void resetworld(const vec &o = nullvec, float m = 0, float s = 1)
        {
            maxdist = m;
            yaw = -1;
            pitch = curyaw = curpitch = 0;
            scale = s;
            origin = pos = o;
            hintshift = vec(0, 0, 0);
        }

        void hide()
        {
            overridepos = false;
            if(onhide)
            {
                setargs();
                scriptscope scope(SCRIPT_UI, name, "on-hide");
                DOMAP(mapdef, executeret(onhide->code));
            }
            resetworld();
            lasthide = uitotalmillis;
        }

        float getscale()
        {
            if(surfacetype == SURFACE_WORLD) return scale >= 0 ? scale * uiworldscale : -scale;
            return scale >= 0 ? scale : (0 - scale) / uiworldscale;
        }

        void show(const vec &o = nullvec, float m = 0, float y = 0, float p = 0, float s = 1, float dy = 0, float dp = 0)
        {
            overridepos = false;
            state |= STATE_HIDDEN;
            clearstate(STATE_HOLD_MASK);

            resetworld(o, m, s);

            if(surfacetype == SURFACE_WORLD)
            {
                yaw = y;
                pitch = p;
                detentyaw = dy > 0 ? clamp(dy, 0.f, 180.f) : 0.f;
                detentpitch = dp > 0 ? clamp(dp, 0.f, 90.f) : 0.f;
            }

            if(onshow)
            {
                setargs();
                scriptscope scope(SCRIPT_UI, name, "on-show");
                DOMAP(mapdef, executeret(onshow->code));
            }

            lastshow = uitotalmillis;
            lastpoke = 0; // pokeui sets it again after showing
        }

        void setup()
        {
            Object::setup();

            exclusive = passthrough = persist = ontop = attached = menu = false;
            winstyle = WINSTYLE_NORMAL;
            allowinput = zindex = hint = 0;
            px = py = pw = ph = 0;

            if(surfacetype != SURFACE_WORLD) pos = origin;
        }

        void vposition()
        {
            float cx = 0.5f, cy = 0.5f, cz = 1;

            if(vectocursor(pos, cx, cy, cz))
            {
                if(rendervisor == VisorSurface::VISOR) visorsurf.coords(cx, cy, cx, cy, true);

                float aspect = hudw/float(hudh);
                cx *= aspect; // convert to UI coordinate system

                switch(adjust&ALIGN_HMASK)
                {
                    case ALIGN_LEFT:    cx -= w; break;
                    case ALIGN_HCENTER: cx -= w * 0.5f; break;
                    case ALIGN_RIGHT:   break;
                }

                switch(adjust&ALIGN_VMASK)
                {
                    case ALIGN_TOP:     cy -= h; break;
                    case ALIGN_VCENTER: cy -= h * 0.5f; break;
                    case ALIGN_BOTTOM:  break;
                }

                if(rendervisor != VisorSurface::VISOR || (cx > 0 && cx + w < aspect && cy > 0 && cy + h < 1))
                { // keep away from the edges of the visor to avoid smearing
                    setpos(cx, cy);
                    return;
                }
            }
            visible = false;
            state = STATE_HIDDEN;
        }

        void layout()
        {
            if(!visible || state&STATE_HIDDEN) { w = h = 0; return; }

            Window *oldwindow = window;
            window = this;

            Object::layout();

            bool haspos = pos != nullvec;
            hintshift = vec(0, 0, 0);
            if(hint > 0)
            {
                int offset = uilastmillis - hint;
                if(offset <= uihintintime + uihintholdtime + uihintouttime)
                {
                    float amt = smoothinterp(offset > (uihintholdtime + uihintintime) ?
                                    1.f - ((offset - uihintintime - uihintholdtime) / float(uihintouttime))
                                : (offset < uihintintime ? offset / float(uihintintime) : 1.f));

                    if(haspos)
                    {
                        // kept apart from the origin, which a window opened with showui only gets once
                        vec campos = vec(camera1->o).add(vec(camera1->yaw * RAD, (camera1->pitch + fovy * (*surfacehint3d)) * RAD).mul(uihintdist));
                        hintshift = vec(campos).sub(origin).mul(amt);
                    }
                    else
                    {
                        vec2 campos(aspect * 0.5f, 0.5f - *surfacehint2d), curpos(x, y);

                        switch(adjust&ALIGN_HMASK)
                        {
                            case ALIGN_LEFT:    campos.x -= w; break;
                            case ALIGN_HCENTER: campos.x -= w * 0.5f; break;
                            case ALIGN_RIGHT:   break;
                        }

                        switch(adjust&ALIGN_VMASK)
                        {
                            case ALIGN_TOP:     campos.y -= h; break;
                            case ALIGN_VCENTER: campos.y -= h * 0.5f; break;
                            case ALIGN_BOTTOM:  break;
                        }

                        campos = vec2(curpos).add(vec2(campos).sub(curpos).mul(amt));
                        setpos(campos.x, campos.y);

                        *surfacehint2d = 0.5f - (campos.y < 0.5f ? campos.y + h : campos.y);
                    }
                }
            }

            if(surfacetype != SURFACE_WORLD && haspos) vposition();

            window = oldwindow;
        }

        void draw(float sx, float sy)
        {
            if(!visible || state&STATE_HIDDEN) return;

            Window *oldwindow = window;
            window = this;

            projection();
            resetblend(true);

            hudshader->set();
            gle::colorf(1, 1, 1);

            changed = 0;
            drawing = NULL;

            if(surfacetype == SURFACE_WORLD && ontop) glDisable(GL_DEPTH_TEST);

            Object::draw(sx, sy);
            stopdrawing();

            if(surfacetype == SURFACE_WORLD && ontop) glEnable(GL_DEPTH_TEST);

            window = oldwindow;
        }

        void draw()
        {
            draw(x, y);
        }

        void adjustchildren()
        {
            if(!visible || state&STATE_HIDDEN) return;
            Window *oldwindow = window;
            window = this;
            Object::adjustchildren();
            window = oldwindow;
        }

        void adjustlayout()
        {
            if(surfacetype == SURFACE_COMPOSITE) pw = ph = 1;
            else if(surfacetype == SURFACE_WORLD)
            {
                if(visible)
                {   // a culled window keeps the size from its last build for testing whether it can be seen
                    pw = w;
                    ph = h;
                }
            }
            else
            {
                float aspect = hudw/float(hudh);
                ph = max(max(h, w/aspect), 1.0f);
                pw = aspect*ph;
            }
            Object::adjustlayout(0, 0, pw, ph);
        }

        bool planeintersect(const vec &o, const vec &d, const vec &p, const vec &n, vec &v)
        {
            float denom = d.dot(n);
            if(fabs(denom) < FVAR_NONZERO) return false;
            float t = vec(p).sub(o).dot(n) / denom;
            if(t < 0) return false;
            v = vec(o).add(vec(d).mul(t));
            return true;
        }

        vec rotatedir(const vec &from, const vec &to, float angle)
        {
            // Calculate the axis of rotation
            vec axis, faxis;
            axis.cross(from, to);
            axis.normalize();
            faxis.cross(from, axis);
            faxis.normalize();

            return vec(from).mul(cosf(angle)).add(vec(axis).mul(axis.dot(from)).mul(1 - cosf(angle))).add(vec(faxis).mul(sinf(angle)));
        }

        float worldcalc()
        {
            pos = vec(origin).add(hintshift);
            curyaw = yaw;
            curpitch = pitch;

            vec ray = vec(camera1->o).sub(pos), dir = vec(ray).normalize();
            float offyaw, offpitch;
            vectoyawpitch(dir, offyaw, offpitch);

            if(curyaw < 0) curyaw = offyaw;
            if(curpitch < -180 || curpitch > 180) curpitch = offpitch;
            if(detentyaw > 0) curyaw = round(curyaw / detentyaw) * detentyaw;
            if(detentpitch > 0) curpitch = round(curpitch / detentpitch) * detentpitch;
            float curscale = getscale();

            // the panel's x and y axes and its normal, the same rotation projection() draws with
            vec fwd(curyaw * RAD, 0.f);
            float cp = cosf(curpitch * RAD), sp = sinf(curpitch * RAD);
            wright = vec(cosf(curyaw * RAD), sinf(curyaw * RAD), 0);
            wdown = vec(fwd).mul(sp).sub(vec(0, 0, cp));
            wnormal = vec(fwd).mul(cp).add(vec(0, 0, sp));

            switch(adjust&ALIGN_HMASK)
            {
                case ALIGN_LEFT:    break;
                case ALIGN_RIGHT:   pos.sub(vec(wright).mul(pw * curscale)); break;
                default:            pos.sub(vec(wright).mul(pw * curscale * 0.5f)); break;
            }
            switch(adjust&ALIGN_VMASK)
            {
                case ALIGN_BOTTOM:  break;
                case ALIGN_TOP:     pos.sub(vec(wdown).mul(ph * curscale)); break;
                default:            pos.sub(vec(wdown).mul(ph * curscale * 0.5f)); break;
            }

            return ray.magnitude();
        }

        void calchit()
        {   // where the cursor meets a World UI, as a fraction of its size
            hitx = hity = -1;
            float mag = worldcalc(), curscale = getscale();
            if(mag < FVAR_NONZERO || pw <= 0 || ph <= 0 || curscale <= 0) return;

            vec v;
            if(!planeintersect(camera1->o, cursordir, pos, wnormal, v)) return;

            vec rel = vec(v).sub(pos);
            float qx = rel.dot(wright) / (pw * curscale), qy = rel.dot(wdown) / (ph * curscale);
            if(qx >= 0 && qx <= 1 && qy >= 0 && qy <= 1 && !ontop)
            {   // the cursor can't reach a World UI through a wall in front of it, unless it is drawn on top
                float hitdist = camera1->o.dist(v);
                if(raycube(camera1->o, cursordir, hitdist, 0) < hitdist - 0.5f) return;
            }
            hitx = qx;
            hity = qy;
        }

        bool hinting()
        {
            return hint > 0 && uilastmillis - hint <= uihintintime + uihintholdtime + uihintouttime;
        }

        bool onscreen()
        {   // a window placed at a position on a flat surface is hidden when that is behind the camera
            float cx, cy, cz;
            return vectocursor(origin, cx, cy, cz);
        }

        bool inview(bool padded)
        {   // padded before building, when only the size from the last build is known and it may have grown since
            if(pw <= 0 || ph <= 0) return true; // never built

            if(padded) worldcalc(); // otherwise drawing has already worked it out
            float curscale = getscale(), cw = pw * curscale, ch = ph * curscale;
            vec corner = pos;
            if(padded)
            {
                corner.sub(vec(wright).mul(cw * uiviewcullpad)).sub(vec(wdown).mul(ch * uiviewcullpad));
                cw *= 1 + uiviewcullpad * 2;
                ch *= 1 + uiviewcullpad * 2;
            }
            vec across = vec(wright).mul(cw), down = vec(wdown).mul(ch),
                corners[4] = { corner, vec(corner).add(across), vec(corner).add(down), vec(corner).add(across).add(down) };

            loopi(5)
            {   // outside when every corner is behind the same plane of the view
                int behind = 0;
                loopj(4) if(vfcP[i].dist(corners[j]) < 0) behind++;
                if(behind == 4) return false;
            }

            // windows on top are drawn through walls
            return ontop || !pvsoccludedsphere(vec(corner).add(vec(across).add(down).mul(0.5f)), sqrtf(cw * cw + ch * ch) * 0.5f);
        }

        void getcursor(float &cx, float &cy)
        {
            if(uitotalmillis == lasthit)
            {
                cx = hitx * pw + px - x;
                cy = hity * ph + py - y;
                return;
            }

            if(surfacetype != SURFACE_WORLD)
            {   // the cursor stops right on the far edges of the screen, which count as its last pixels rather than outside it
                hitx = min(cx, 1.0f - 0.5f/max(hudw, 1));
                hity = min(cy, 1.0f - 0.5f/max(hudh, 1));
            }
            else calchit();
            cx = hitx * pw + px - x;
            cy = hity * ph + py - y;
            lasthit = uitotalmillis;
        }

        #define DOSTATE(chkflags, func) \
            void func##children(float cx, float cy, bool cinside, int mask, int mode, int setflags) \
            { \
                if(!visible || !allowinput || !(allowstate&chkflags) || state&STATE_HIDDEN || pw <= 0 || ph <= 0 || winstyle >= WINSTYLE_CROSSHAIR) return; \
                getcursor(cx, cy); \
                bool inside = (cx >= 0 && cy >= 0 && cx < w && cy < h); \
                if(mode != SETSTATE_INSIDE || inside) \
                    Object::func##children(cx, cy, inside, mask, mode, setflags); \
            }
        DOSTATES
        #undef DOSTATE

        void projection()
        {
            if(surfacetype == SURFACE_COMPOSITE) // composites have flipped Y axis
                hudmatrix.ortho(px, px + pw, py, py + ph, -1, 1);
            else if(surfacetype == SURFACE_WORLD)
            {
                if(!drawcalc) worldcalc();
                drawcalc = false;

                float curscale = getscale();
                hudmatrix.muld(nojittermatrix, cammatrix);
                hudmatrix.muld(matrix4(vec4(vec(wright).mul(curscale), 0), vec4(vec(wdown).mul(curscale), 0), vec4(vec(wnormal).mul(curscale), 0), vec4(pos, 1)));
            }
            else hudmatrix.ortho(px, px + pw, py + ph, py, -1, 1);

            resethudmatrix();
            sscale = vec2(hudmatrix.a.x, hudmatrix.b.y).mul(0.5f);
            soffset = vec2(hudmatrix.d.x, hudmatrix.d.y).mul(0.5f).add(0.5f);
        }

        void calcscissor(float x1, float y1, float x2, float y2, int &sx1, int &sy1, int &sx2, int &sy2, bool clip = true)
        {
            vec2 s1 = vec2(x1, y2).mul(sscale).add(soffset),
                 s2 = vec2(x2, y1).mul(sscale).add(soffset);
            sx1 = int(floor(s1.x*hudw + 0.5f));
            sy1 = int(floor(s1.y*hudh + 0.5f));
            sx2 = int(floor(s2.x*hudw + 0.5f));
            sy2 = int(floor(s2.y*hudh + 0.5f));
            if(clip)
            {
                sx1 = clamp(sx1, 0, hudw);
                sy1 = clamp(sy1, 0, hudh);
                sx2 = clamp(sx2, 0, hudw);
                sy2 = clamp(sy2, 0, hudh);
            }
            if(surfacetype == SURFACE_COMPOSITE) swap(sy1, sy2);
        }

        static bool compare(const Object *a, const Object *b)
        {
            Window *aa = (Window *)a, *bb = (Window *)b;

            // winstyle sort higher to last
            if(aa->winstyle < bb->winstyle) return true;
            if(aa->winstyle > bb->winstyle) return false;

            // newest hint windows last
            if(aa->hint < bb->hint) return true;
            if(aa->hint > bb->hint) return false;

            // visible windows last
            if(!aa->visible && bb->visible) return true;
            if(aa->visible && !bb->visible) return false;

            // ontop windows last
            if(!aa->ontop && bb->ontop) return true;
            if(aa->ontop && !bb->ontop) return false;

            // zindex sort higher to last
            if(aa->zindex < bb->zindex) return true;
            if(aa->zindex > bb->zindex) return false;

            // reverse order so further gets drawn first
            if(aa->dist > bb->dist) return true;
            if(aa->dist < bb->dist) return false;

            if(aa->pos != nullvec && bb->pos != nullvec)
            {   // draw bottom-up
                if(aa->pos.z < bb->pos.z) return true;
                if(aa->pos.z > bb->pos.z) return false;
            }

            // newest last
            return aa->lastshow > bb->lastshow;
        }
    };

    // UI code runs as Map script while it builds a map window, however deep in that window it is
    static bool buildingmap() { return window && window->mapdef; }

    void uitag(const char *tag, uint *contents)
    {
        if(!window) return;

        const char *oldtag = Object::curtag;
        int oldlevel = Object::taglevel;

        Object::curtag = tag;
        Object::taglevel = Object::buildlevel;

        DOMAP(buildingmap(), executeret(contents));

        Object::taglevel = oldlevel;
        Object::curtag = oldtag;
    }
    ICOMMAND(IDF_SAFE, uitag, "se", (const char *tag, uint *contents), uitag(tag, contents));

    struct Blend : Object
    {
        int setting, sep;

        void setup(int type_, int sep_)
        {
            Object::setup();
            setting = type_;
            sep = sep_;
        }

        static const char *typestr() { return "#Blend"; }
        const char *gettype() const { return typestr(); }

        void draw(float sx, float sy)
        {
            int oldblend = blendtypedef;
            bool oldsep = blendsepdef;
            if(setting >= 0) blendtypedef = setting;
            if(sep >= 0) blendsepdef = sep != 0;
            resetblend();
            Object::draw(sx, sy);
            blendtypedef = oldblend;
            blendsepdef = oldsep;
            resetblend();
        }
    };

    ICOMMAND(IDF_SAFE, uiblend, "iie", (int *type, int *sep, uint *children), BUILD(Blend, o, o->setup(clamp(*type, -1, BLEND_MAX-1), *sep), children));

    struct Font : Object
    {
        char *name;

        Font() : name(NULL) {}
        ~Font() { delete[] name; }

        void setup(const char *name_)
        {
            Object::setup();
            SETSTR(name, name_);
        }

        static const char *typestr() { return "#Font"; }
        const char *gettype() const { return typestr(); }

        void layout()
        {
            pushfont(name);
            Object::layout();
            popfont();
        }

        void draw(float sx, float sy)
        {
            pushfont(name);
            Object::draw(sx, sy);
            popfont();
        }

        void buildchildren(uint *contents)
        {
            pushfont(name);
            Object::buildchildren(contents);
            popfont();
        }

        #define DOSTATE(chkflags, func) \
            void func##children(float cx, float cy, bool cinside, int mask, int mode, int setflags) \
            { \
                if(!(allowstate&chkflags)) return; \
                pushfont(name); \
                Object::func##children(cx, cy, cinside, mask, mode, setflags); \
                popfont(); \
            }
        DOSTATES
        #undef DOSTATE

        bool rawkey(int code, bool isdown)
        {
            pushfont(name);
            bool result = Object::rawkey(code, isdown);
            popfont();
            return result;
        }

        bool key(int code, bool isdown)
        {
            pushfont(name);
            bool result = Object::key(code, isdown);
            popfont();
            return result;
        }

        bool textinput(const char *str, int len)
        {
            pushfont(name);
            bool result = Object::textinput(str, len);
            popfont();
            return result;
        }
    };

    ICOMMAND(IDF_SAFE, uifont, "se", (char *name, uint *children), BUILD(Font, o, o->setup(name), children));

    #define UIWINCMD(vname, valtype, args, body) \
        ICOMMAND(IDF_SAFE, ui##vname, valtype, args, { \
            if(window) \
            { \
                Window *o = window; \
                body; \
            } \
            else if(!propagating) scriptconoutf(colourorange, "Warning: No window available for ui%s", #vname); \
        });

    #define UIWINARGB(vname) \
        UIWINCMD(vname, "iN$", (int *val, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = *val!=0; \
            else if(*numargs < 0) intret(o->vname ? 1 : 0); \
            else printvar(id, o->vname ? 1 : 0); \
        });

    #define UIWINARGK(vname, valtype, type, cmin, cmax, valdef) \
        UIWINCMD(vname, valtype "N$", (type *val, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = type(clamp((valdef), cmin, cmax)); \
            else if(*numargs < 0) type##ret(o->vname); \
            else print##type##var(id, o->vname); \
        });

    #define UIWINARGSCALED(vname, valtype, type, cmin, cmax) \
        UIWINCMD(vname, valtype "N$", (type *val, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = type(clamp(*val, cmin, cmax) * uiscale); \
            else if(*numargs < 0) type##ret(o->vname * uiscale); \
            else print##type##var(id, o->vname * uiscale); \
        });

    #define UIWINARG(vname, valtype, type, cmin, cmax) \
        UIWINCMD(vname, valtype "N$", (type *val, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = type(clamp(*val, cmin, cmax)); \
            else if(*numargs < 0) type##ret(o->vname); \
            else print##type##var(id, o->vname); \
        });

    #define UIWINARGV(vname) \
        UIWINCMD(vname, "fffN$", (float *x, float *y, float *z, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = vec(*x, *y, *z); \
            else \
            { \
                if(*numargs < 0) result(o->vname); \
                else printsvar(id, o->vname); \
            } \
        }); \
        UIWINCMD(vname##x, "fN$", (float *v, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname.x = *v; \
            else if(*numargs < 0) floatret(o->vname.x); \
            else printfvar(id, o->vname.x); \
        }); \
        UIWINCMD(vname##y, "fN$", (float *v, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname.y = *v; \
            else if(*numargs < 0) floatret(o->vname.y); \
            else printfvar(id, o->vname.y); \
        }); \
        UIWINCMD(vname##z, "fN$", (float *v, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname.z = *v; \
            else if(*numargs < 0) floatret(o->vname.z); \
            else printfvar(id, o->vname.z); \
        });

    ICOMMANDVS(IDF_SAFE, uiname, window ? window->name : "")

    // a key the window being built takes while it's showing and taking input, before the key's bind and after a focused text
    // field: the action runs on its press and the release is kept from the bind too; given each time the window is built, the
    // keys it stops giving go back to their binds; not escape, which closes UIs, or the mouse buttons
    // 1:<keys, as named in keymap.cfg> 2:<action>
    ICOMMAND(0, uikeypress, "ss", (char *names, char *action),
    {
        if(!window || window->mapdef) return;
        vector<char *> list;
        explodelist(names, list);
        loopv(list)
        {
            int code = findkeycode(list[i]);
            if(code <= 0 || code == SDLK_ESCAPE) conoutf(colourred, "UI %s cannot take key: %s", window->name, list[i]);
            else window->setkey(code, action);
        }
        list.deletearrays();
    });

    UIWINARG(allowinput, "b", int, 0, 2);
    UIWINARGB(exclusive);
    UIWINARGB(menu);
    UIWINARGB(passthrough);
    UIWINARGB(persist);
    UIWINARGB(ontop);
    UIWINARGB(attached);
    UIWINARGB(visible);

    UIWINARGV(origin);
    UIWINARGV(pos);
    UIWINCMD(distrange, "ffi", (float *at, float *cut, float *idx), floatret(camera1->o.distrange(*idx <= 0 ? o->pos : o->origin, *at, *cut)));

    UIWINARG(winstyle, "i", int, 0, WINSTYLE_MAX - 1);
    UIWINARG(yaw, "f", float, -1, 360);
    UIWINARG(pitch, "f", float, -181, 181);
    UIWINARG(zindex, "i", int, VAR_MIN, VAR_MAX);
    UIWINARG(hint, "i", int, 0, VAR_MAX);

    float getuicursorx(bool aspect = true) { return visorsurf.getcursorx(surfacetype == SURFACE_VISOR ? 1 : -1) * (aspect ? hudw / float(hudh) : 1.0f); }
    float getuicursory() { return visorsurf.getcursory(surfacetype == SURFACE_VISOR ? 1 : -1); }

    ICOMMANDV(IDF_SAFE, uihinting, window && window->hinting() ? 1 : 0);
    ICOMMANDVF(IDF_SAFE, uicuryaw, window ? window->curyaw : -1.f);
    ICOMMANDVF(IDF_SAFE, uicurpitch, window ? window->curpitch : -1.f);
    ICOMMANDVF(IDF_SAFE, uihitx, window ? window->hitx : -1.f);
    ICOMMANDVF(IDF_SAFE, uihity, window ? window->hity : -1.f);
    ICOMMANDV(IDF_SAFE, uiworld, surfacetype == SURFACE_WORLD ? 1 : 0);
    ICOMMANDVF(IDF_SAFE, uicursorx, getuicursorx());
    ICOMMANDVF(IDF_SAFE, uicursory, getuicursory());
    ICOMMANDVF(IDF_SAFE, uiaspect, hudw / float(hudh));

    static void pushclip(float x, float y, float w, float h)
    {
        if(clipstack.empty())
        {
            if(surfacetype != SURFACE_WORLD) glEnable(GL_SCISSOR_TEST);
            else glEnable(GL_STENCIL_TEST);
        }

        ClipArea &c = clipstack.add(ClipArea(x, y, w, h));
        if(clipstack.length() >= 2) c.intersect(clipstack[clipstack.length()-2]);
        c.scissor();
    }

    static void popclip()
    {
        ClipArea c = clipstack.pop();
        if(clipstack.empty())
        {
            if(surfacetype == SURFACE_WORLD) c.stencil(0); // leave the stencil clear for the next clip
            if(surfacetype != SURFACE_WORLD) glDisable(GL_SCISSOR_TEST);
            else glDisable(GL_STENCIL_TEST);
        }
        else clipstack.last().scissor();
    }

    static void enableclip()
    {
        if(clipstack.empty()) return;

        if(surfacetype != SURFACE_WORLD) glEnable(GL_SCISSOR_TEST);
        else glEnable(GL_STENCIL_TEST);
    }

    static void disableclip()
    {
        if(clipstack.empty()) return;

        if(surfacetype != SURFACE_WORLD) glDisable(GL_SCISSOR_TEST);
        else glDisable(GL_STENCIL_TEST);
    }

    void ClipArea::scissor()
    {
        if(surfacetype == SURFACE_WORLD)
        {   // each clip marks its area with its depth in the stack, so a clip inside another passes only where both overlap
            stencil(clipstack.length());
            return;
        }
        int sx1, sy1, sx2, sy2;
        window->calcscissor(x1, y1, x2, y2, sx1, sy1, sx2, sy2);
        glScissor(sx1, sy1, sx2-sx1, sy2-sy1);
    }

    void ClipArea::stencil(int ref)
    {
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glStencilFunc(GL_ALWAYS, ref, ~0);
        glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);

        Shader *oldshader = Shader::lastshader;
        hudnotextureshader->set();
        gle::defvertex(2);
        gle::colorf(1, 1, 1, 1);
        gle::begin(GL_TRIANGLE_STRIP);
        gle::attribf(x2, y1);
        gle::attribf(x1, y1);
        gle::attribf(x2, y2);
        gle::attribf(x1, y2);
        gle::end();
        if(oldshader) oldshader->set();

        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glStencilFunc(GL_EQUAL, ref, ~0);
        glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    }

    static void releasedynuiref(const char *name, int param);

    struct Surface : Object
    {
        int type, exclcheck, lastevict;
        bool lockcursor, mousetracking, lockscroll, hasexclusive, interactive;
        vec2 mousetrackvec;
        float hintoffset2d, hintoffset3d;

        hashnameset<Window *> windows;
        vector<Window *> discards;
        vector<Texture *> texs;

        Surface(int _type) : type(_type),
            exclcheck(0), lastevict(0), lockcursor(false), mousetracking(false), lockscroll(false), hasexclusive(false), interactive(false), mousetrackvec(0, 0), hintoffset2d(0), hintoffset3d(0) {}
        ~Surface() { discards.deletecontents(); }

        static const char *typestr() { return "#Surface"; }
        const char *gettype() const { return typestr(); }

        #define loopwindows(o, body) do { \
            loopv(children) \
            { \
                Window *o = (Window *)children[i]; \
                body; \
            } \
        } while(0)

        #define loopwindowsrev(o, body) do { \
            loopvrev(children) \
            { \
                Window *o = (Window *)children[i]; \
                body; \
            } \
        } while(0)

        bool checkexclusive(Window *w)
        {
            if(exclcheck != uitotalmillis)
            {
                hasexclusive = false;
                exclcheck = uitotalmillis;
                loopwindows(w,
                {
                    if(type != SURFACE_WORLD && w->exclusive)
                    {
                        hasexclusive = true;
                        break;
                    }
                });
            }
            return !hasexclusive || (type != SURFACE_WORLD && w->exclusive);
        }

        void adjustchildren()
        {
            loopwindows(w, w->adjustlayout());
        }

        // the topmost window taking input that takes the key, see uikeypress
        Window *findkey(int code)
        {
            loopwindowsrev(w,
            {
                if(w->mapdef || !w->allowinput || w->state&STATE_HIDDEN || !checkexclusive(w)) continue;
                if(w->getkey(code)) return w;
            });
            return NULL;
        }

        #define DOSTATE(chkflags, func) \
            void func##children(float cx, float cy, bool cinside, int mask, int mode, int setflags) \
            { \
                if(!(allowstate&chkflags)) return; \
                loopwindowsrev(w, \
                { \
                    if(((w->state | w->childstate) & mask) != mask || !checkexclusive(w)) continue; \
                    w->func##children(cx, cy, cinside, mask, mode, setflags); \
                    int wflags = (w->state | w->childstate) & (setflags); \
                    if(wflags) { childstate |= wflags; break; } \
                }); \
            }
        DOSTATES
        #undef DOSTATE

        void checkinputsteal()
        {
            if(surfaceinput != type) return;

            if(inputsteal && !inputsteal->isfocus())
                inputsteal = NULL;
        }

        void build()
        {
            float oldtextscale = curtextscale, olduiscale = uiscale;
            curtextscale = 1;
            uiscale = 1;
            pushfont();

            lockcursor = mousetracking = lockscroll = interactive = false;
            hintoffset2d = uihintoffset2d;
            hintoffset3d = uihintoffset3d;

            checkinputsteal();
            prepare();

            if(surfaceinput == type)
            {
                setstate(STATE_HOVER, getuicursorx(false), getuicursory(), childstate&STATE_HOLD_MASK);
                if(childstate&STATE_HOLD) setstate(STATE_HOLD, getuicursorx(false), getuicursory(), STATE_HOLD, SETSTATE_ANY);
                if(childstate&STATE_ALT_HOLD) setstate(STATE_ALT_HOLD, getuicursorx(false), getuicursory(), STATE_ALT_HOLD, SETSTATE_ANY);
                if(childstate&STATE_ESC_HOLD) setstate(STATE_ESC_HOLD, getuicursorx(false), getuicursory(), STATE_ESC_HOLD, SETSTATE_ANY);
            }

            calctextscale();

            reset();
            setup();
            loopwindows(w,
            {   // try to get rid of any windows that aren't visible early to avoid processing
                w->culled = false;
                if(w->lastpoke && w->lastpoke != uitotalmillis)
                {   // poke windows are updated every frame or disregarded
                    w->visible = false;
                    continue;
                }

                w->dist = 0.0f;
                w->visible = true;

                if(w->vistest && w->lastvistest != uitotalmillis)
                {   // visibility test script provided, unless poking already ran it this frame
                    if(!w->runtest(w->vistest))
                    {
                        w->visible = false;
                        continue;
                    }
                }

                if(w->origin != nullvec)
                {   // can only be used for things with an actual 3d position, measured from where it was placed this frame
                    w->dist = w->origin.dist(camera1->o);
                    float maxdist = w->maxdist > 0 && uimaxdist > 0 ? min(w->maxdist, uimaxdist) : max(w->maxdist, uimaxdist); // either being 0 means no limit from it
                    bool inrange = maxdist <= 0 || w->dist <= maxdist;

                    if(!(inrange && (type == SURFACE_WORLD ? w->inview(true) : w->onscreen())) && !w->hinting())
                    {   // a Hint that has started can finish, otherwise only the force test script brings it back
                        if(!w->forcetest || !w->runtest(w->forcetest))
                        {   // culled, it stays open but isn't built or drawn, though a window opened with showui closes when out of range
                            w->visible = false;
                            w->culled = w->lastpoke != 0 || inrange;
                            continue;
                        }
                    }
                }

                uiscale = 1;
                w->build();

                if(!children.inrange(i)) break;
                if(children[i] != w) i--;
            });

            loopwindowsrev(w, if((!w->visible && !w->persist && !w->culled) || w->spent) hide(w, i));
            evictdynuis();
            discards.deletecontents();

            children.sort(Window::compare);
            resetstate(); // IMPORTED

            if(surfaceinput == type) checkinputsteal();
            if(!mousetracking) mousetrackvec = vec2(0, 0);

            popfont();
            curtextscale = oldtextscale;
            uiscale = olduiscale;
        }

        void initchildren(Object *o)
        {
            if(!o) return;
            o->init();
            loopv(o->children) initchildren(o->children[i]);
        }

        void init()
        {
            loopwindows(w, if(w->visible) initchildren(w));
        }

        void render()
        {
            float oldtextscale = curtextscale, olduiscale = uiscale;
            curtextscale = 1;
            uiscale = 1;
            hintoffset2d = uihintoffset2d;
            hintoffset3d = uihintoffset3d;

            pushfont();
            layout();
            adjustchildren();
            draw();
            popfont();

            curtextscale = oldtextscale;
            uiscale = olduiscale;
        }

        bool show(Window *w, const vec &pos = nullvec, float m = 0, float y = 0, float p = 0, float s = 1, float dy = 0, float dp = 0)
        {
            if(w->shown) return false; // tracked rather than searched for, surfaces can hold a window per entity
            w->resetchildstate();
            children.add(w);
            w->shown = true;
            w->show(pos, m, y, p, s, dy, dp);
            return true;
        }

        void hide(Window *w, int index)
        {
            children.remove(index);
            w->shown = false;
            childstate = 0;
            loopchildren(o, childstate |= o->state | o->childstate);
            w->hide();
        }

        bool hide(Window *w)
        {
            if(!w->shown) return false;
            int index = children.find(w);
            if(index < 0) return false;
            hide(w, index);
            return true;
        }

        void discard(Window *w)
        {   // deleted at the end of the next build, it may be building or running a script right now
            if(w->discarded) return;
            w->discarded = true;
            windows.remove(w->name); // first, so its onhide can't find and show it again
            discards.add(w);
            hide(w);
        }

        void evictdynuis()
        {   // closed Dyn UI instances are freed after a while, one is made per player, flag, entity and dropped item
            if(!uidynevicttime || uitotalmillis - lastevict < uidynevictcheck) return;
            lastevict = uitotalmillis;

            vector<Window *> list;
            enumerate(windows, Window *, w, if(w->dyn && !w->mapdef && !w->shown && uitotalmillis - w->lasthide >= uidynevicttime) list.add(w));
            loopv(list)
            {
                discard(list[i]);
                releasedynuiref(list[i]->dyn, list[i]->args[0].getint()); // instances are made with their param as uiarg1
            }
        }

        bool hidetop()
        {
            loopwindowsrev(w,
            {
                if(!w->visible || !checkexclusive(w) || w->winstyle >= WINSTYLE_CROSSHAIR) continue;
                if(type == SURFACE_WORLD || w->state&STATE_HIDDEN || w->persist) continue;
                if(w->allowinput || w->passthrough) { hide(w, i); return true; }
            });
            return false;
        }

        int hideall(bool force = false)
        {
            int hidden = 0;
            loopwindowsrev(w,
            {
                if(!force && w->persist) continue;
                hide(w, i);
                hidden++;
            });
            return hidden;
        }

        int allowinput(bool cursor, bool force = false)
        {
            int ret = textfocussurface() == type && (force || surfaceinput == type) ? 1 : 0; // a text field holds the keyboard wherever the cursor is
            if(force || surfaceinput == type) loopwindows(w,
            {
                if(!w->visible || !checkexclusive(w) || w->winstyle >= WINSTYLE_CROSSHAIR) continue;
                if(type == SURFACE_WORLD && !w->attached && (!cursor || w->hitx < 0 || w->hitx > 1 || w->hity < 0 || w->hity > 1)) continue;
                if(w->allowinput && !(w->state&STATE_HIDDEN) && ret != 1) ret = max(w->allowinput, ret);
            });
            return ret;
        }

        bool hasmenu(bool pass = true)
        {
            if(surfaceinput == type) loopwindows(w,
            {
                if(!w->visible || !checkexclusive(w) || w->winstyle >= WINSTYLE_CROSSHAIR) continue;
                if(type != SURFACE_WORLD && w->menu && !(w->state&STATE_HIDDEN)) return !pass || !w->passthrough;
            });
            return false;
        }

        const char *topname()
        {
            loopwindowsrev(w,
            {
                if(!w->visible || !checkexclusive(w) || w->winstyle >= WINSTYLE_CROSSHAIR) continue;
                if(type != SURFACE_WORLD && (w->allowinput || w->passthrough) && !(w->state&STATE_HIDDEN)) { return w->name; }
            });
            return NULL;
        }

        void draw(float sx, float sy) {}

        void draw()
        {
            if(children.empty()) return;
            loopwindows(w,
            {
                if(!w->visible || !checkexclusive(w)) continue;
                if(type == SURFACE_WORLD)
                {   // worked out once for both testing whether it can be seen and drawing it
                    w->worldcalc();
                    w->drawcalc = true;
                    if(w->origin != nullvec && !w->hinting() && !w->inview(false)) continue;
                }
                uiscale = 1;
                switch(w->winstyle)
                {
                    case WINSTYLE_NORMAL: default: break;
                    case WINSTYLE_TOOLTIP:
                    {
                        w->setpos(getuicursorx() - w->w * getuicursorx(false), getuicursory() >= 0.5f ? getuicursory() - w->h - uitipoffset : getuicursory() + hud::cursorsize + uitipoffset);
                        break;
                    }
                    case WINSTYLE_POPUP:
                    {
                        if(w->overridepos) break;
                        w->setpos(getuicursorx() - w->w * getuicursorx(false), getuicursory() - w->h * 0.5f);
                        break;
                    }
                    case WINSTYLE_CURSOR:
                    {
                        w->setpos(getuicursorx(), getuicursory());
                        break;
                    }
                    case WINSTYLE_CROSSHAIR:
                    {
                        w->setpos(getuicursorx() - w->w * 0.5f, getuicursory() - w->h * 0.5f);
                        break;
                    }
                }
                w->draw();
            });
        }
    };

    #define UISURFCMD(vname, valtype, args, body) \
        ICOMMAND(IDF_SAFE, ui##vname, valtype, args, { \
            if(surface) \
            { \
                Surface *o = surface; \
                body; \
            } \
            else if(!propagating) scriptconoutf(colourorange, "Warning: No surface available for ui%s", #vname); \
        });

    #define UISURFARGB(vname) \
        UISURFCMD(vname, "iN$", (int *val, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = *val!=0; \
            else if(*numargs < 0) intret(o->vname ? 1 : 0); \
            else printvar(id, o->vname ? 1 : 0); \
        });

    #define UISURFARGK(vname, valtype, type, cmin, cmax, valdef) \
        UISURFCMD(vname, valtype "N$", (type *val, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = type(clamp((valdef), cmin, cmax)); \
            else if(*numargs < 0) type##ret(o->vname); \
            else print##type##var(id, o->vname); \
        });

    #define UISURFARGSCALED(vname, valtype, type, cmin, cmax) \
        UISURFCMD(vname, valtype "N$", (type *val, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = type(clamp(*val, cmin, cmax) * uiscale); \
            else if(*numargs < 0) type##ret(o->vname * uiscale); \
            else print##type##var(id, o->vname * uiscale); \
        });

    #define UISURFARG(vname, valtype, type, cmin, cmax) \
        UISURFCMD(vname, valtype "N$", (type *val, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = type(clamp(*val, cmin, cmax)); \
            else if(*numargs < 0) type##ret(o->vname); \
            else print##type##var(id, o->vname); \
        });

    #define UISURFARGV(vname) \
        UISURFCMD(vname, "fffN$", (float *x, float *y, float *z, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname = vec(*x, *y, *z); \
            else \
            { \
                if(*numargs < 0) result(o->vname); \
                else printsvar(id, o->vname); \
            } \
        }); \
        UISURFCMD(vname##x, "fN$", (float *v, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname.x = *v; \
            else if(*numargs < 0) floatret(o->vname.x); \
            else printfvar(id, o->vname.x); \
        }); \
        UISURFCMD(vname##y, "fN$", (float *v, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname.y = *v; \
            else if(*numargs < 0) floatret(o->vname.y); \
            else printfvar(id, o->vname.y); \
        }); \
        UISURFCMD(vname##z, "fN$", (float *v, int *numargs, ident *id), { \
            if(*numargs > 0) o->vname.z = *v; \
            else if(*numargs < 0) floatret(o->vname.z); \
            else printfvar(id, o->vname.z); \
        });

    UISURFARGB(lockcursor);
    UISURFARGB(lockscroll);
    UISURFARGB(interactive);
    ICOMMANDV(IDF_SAFE, uisurfacetype, surfacetype);
    ICOMMANDV(IDF_SAFE, uisurfaceformat, surfaceformat);
    ICOMMANDV(IDF_SAFE, uisurfaceinput, surfaceinput);

    ICOMMAND(IDF_SAFE, uimousetrackx, "", (), {
        if(surface)
        {
            surface->mousetracking = true;
            floatret(surface->mousetrackvec.x);
        }
    });
    ICOMMAND(IDF_SAFE, uimousetracky, "", (), {
        if(surface)
        {
            surface->mousetracking = true;
            floatret(surface->mousetrackvec.y);
        }
    });

    bool pushsurface(int surf)
    {
        if(surf < 0 || surf >= SURFACE_MAX || !surfaces[surf]) return false;
        surfacestack.add(surface);
        surface = surfaces[surf];
        surfacetype = surface->type;
        surfacehint2d = &surface->hintoffset2d;
        surfacehint3d = &surface->hintoffset3d;
        return true;
    }

    void popsurface()
    {
        surface = surfacestack.empty() ? NULL : surfacestack.pop();
        surfacetype = surface ? surface->type : -1;
        surfacehint2d = surface ? &surface->hintoffset2d : NULL;
        surfacehint3d = surface ? &surface->hintoffset3d : NULL;
    }

    #define DOSURFACE(surf, body) \
    { \
        if(pushsurface(surf))\
        { \
            body; \
            popsurface(); \
        } \
    }

    #define SWSURFACE(surf, body) \
    { \
        if(surf >= 0) DOSURFACE(surf, body) \
        else loopk(SURFACE_MAX) if(surfaces[k]) DOSURFACE(k, body) \
    }

    void Window::build()
    {
        if(!surface) return;
        reset(surface);
        setup();

        Window *oldwindow = window;
        window = this;
        scriptscope scope(SCRIPT_UI, name);
        setargs();
        buildlevel = taglevel = -1;
        loopv(keys) keys[i].given = false;
        if(contents && mapdef)
        {
            sandboxscope budget(SANDBOX_STEPS);
            buildchildren(contents->code);
            if(budget.spent()) spend();
        }
        else if(contents) buildchildren(contents->code);
        loopvrev(keys) if(!keys[i].given)
        {   // keys no longer given this build go back to their binds
            Code::release(keys[i].action);
            keys.remove(i);
        }
        allowinput = max(allowinput, proxinput); // map UIs take input while the player is close enough
        window = oldwindow;
    }

    bool newui(const char *name, int stype, Code *contents, Code *onshow, Code *onhide, Code *vistest, Code *forcetest, bool mapdef = false, const char *dyn = NULL, tagval *args = NULL, int numargs = 0)
    {
        if(!name || !*name || !contents || stype < 0 || stype >= SURFACE_MAX) return false;

        if(mapdef && !(identflags&IDF_MAP) && !editmode)
        {
            conoutf(colourred, "Map %s UI %s is only directly modifiable in editmode", SURFACE_STR[stype], name);
            return false;
        }

        if(!pushsurface(stype))
        {
            conoutf(colourred, "Cannot create %s on Surface %s", name, SURFACE_STR[stype]);
            return false;
        }

        Window *w = surface->windows.find(name, NULL);
        if(w)
        {
            if(w == window)
            {
                conoutf(colourred, "Cannot redefine %s UI %s while it is currently active", SURFACE_STR[stype], w->name);
                popsurface();
                return false;
            }

            if(!w->mapdef && mapdef)
            {
                conoutf(colourred, "Cannot override builtin %s UI %s with a one from the map", SURFACE_STR[stype], w->name);
                popsurface();
                return false;
            }

            surface->hide(w);
            surface->windows.remove(name);
            delete w;
            loopv(surface->texs)
            {
                Texture *t = surface->texs[i];
                if(strcmp(name, t->comp)) continue;
                t->rendered = 0; // redraw
            }
        }

        surface->windows[name] = new Window(name, contents, onshow, onhide, vistest, forcetest, mapdef, dyn, args, numargs);
        popsurface();

        return true;
    }

    bool newui(const char *name, int stype, const char *contents, const char *onshow, const char *onhide, const char *vistest, const char *forcetest, bool mapdef)
    {
        Code *code[5] = { Code::create(contents, mapdef), Code::create(onshow, mapdef), Code::create(onhide, mapdef), Code::create(vistest, mapdef), Code::create(forcetest, mapdef) };
        bool ret = newui(name, stype, code[0], code[1], code[2], code[3], code[4], mapdef);
        loopi(5) Code::release(code[i]);
        return ret;
    }

    ICOMMAND(0, newui, "sisssss", (char *name, int *stype, char *contents, char *onshow, char *onhide, char *vistest, char *forcetest), newui(name, *stype, contents, onshow, onhide, vistest, forcetest, false));
    ICOMMAND(IDF_SAFE, mapui, "sisssss", (char *name, int *stype, char *contents, char *onshow, char *onhide, char *vistest, char *forcetest), newui(name, *stype, contents, onshow, onhide, vistest, forcetest, true));

    static void finddynwindows(vector<Window *> &list, const char *name, bool mapdef)
    {   // collected first, as closing a window runs its onhide, which may change the table
        enumerate(surface->windows, Window *, w,
        {
            if(!w->dyn || !*w->dyn || w->mapdef != mapdef || (name && *name && strcmp(w->dyn, name))) continue;
            list.add(w);
        });
    }

    void closedynui(const char *name, int stype, bool mapdef)
    {
        vector<Window *> list;
        SWSURFACE(stype,
        {
            list.setsize(0);
            finddynwindows(list, name, mapdef);
            loopv(list) if(!list[i]->discarded) surface->hide(list[i]);
        });
    }

    ICOMMAND(0, closedynui, "sb", (char *name, int *stype), closedynui(name, *stype, false));

    void cleardynui(const char *name, int stype, bool mapdef)
    {
        vector<Window *> list;
        SWSURFACE(stype,
        {
            list.setsize(0);
            finddynwindows(list, name, mapdef);
            loopv(list) surface->discard(list[i]);
        });
    }

    ICOMMAND(0, cleardynui, "sb", (char *name, int *stype), cleardynui(name, *stype, false));
    ICOMMAND(IDF_SAFE, clearmapdynui, "sb", (char *name, int *stype), cleardynui(name, *stype, true));

    struct DynUI
    {
        char *name;
        Code *contents, *onshow, *onhide, *vistest, *forcetest; // compiled once, shared by every instance
        bool mapdef;

        DynUI(const char *s) : name(newstring(s)), contents(NULL), onshow(NULL), onhide(NULL), vistest(NULL), forcetest(NULL), mapdef(false) {}
        ~DynUI()
        {
            DELETEA(name);
            cleanup();
        }

        void cleanup()
        {
            Code::release(contents);
            Code::release(onshow);
            Code::release(onhide);
            Code::release(vistest);
            Code::release(forcetest);
        }
    };
    vector<DynUI *> dynuis;

    DynUI *finddynui(const char *name)
    {
        if(!name || !*name) return NULL;
        loopv(dynuis) if(!strcmp(dynuis[i]->name, name)) return dynuis[i];
        return NULL;
    }

    struct DynUIRef
    {
        char *name;
        int param;
        string ref;

        DynUIRef(const char *s, int n) : name(newstring(s)), param(n)
        {
            formatstring(ref, "%s_%d", name, param);
        }

        ~DynUIRef()
        {
            DELETEA(name);
        }

    };
    typedef hashtable<int, DynUIRef *> dynuiparams;
    hashtable<const char *, dynuiparams *> dynuirefmap; // keyed by template then param, there can be one per entity

    DynUIRef *finddynuiref(const char *name, int param = -1)
    {
        if(!name || !*name || param < 0) return NULL; // not dynui
        dynuiparams **p = dynuirefmap.access(name);
        if(!p) return NULL;
        DynUIRef **d = (*p)->access(param);
        return d ? *d : NULL;
    }

    static void releasedynuiref(const char *name, int param)
    {   // instances on every surface share the ref
        DynUIRef *d = finddynuiref(name, param);
        if(!d) return;
        loopi(SURFACE_MAX) if(surfaces[i] && surfaces[i]->windows.find(d->ref, NULL)) return;
        (*dynuirefmap.access(name))->remove(param);
        delete d;
    }

    const char *dynuiref(const char *name, int param = -1, bool create = false)
    {
        if(!name || !*name || param < 0) return name; // not dynui

        DynUIRef *d = finddynuiref(name, param);
        if(!d)
        {
            if(!create) return NULL;
            d = new DynUIRef(name, param);
            dynuiparams *p = NULL, **found = dynuirefmap.access(name);
            if(found) p = *found;
            else dynuirefmap[newstring(name)] = p = new dynuiparams; // one per template, kept for good
            (*p)[param] = d;
        }

        return d ? d->ref : NULL;
    }

    Window *dynuirefwin(const char *name, int param = -1, bool create = false)
    {
        if(!name || !*name) return NULL;
        const char *ref = dynuiref(name, param, create);
        return ref && *ref ? surface->windows.find(ref, NULL) : NULL;
    }

    void dynui(const char *name, const char *contents, const char *onshow, const char *onhide, const char *vistest, const char *forcetest, bool mapdef)
    {
        if(!name || !*name || !contents || !*contents) return;

        DynUI *m = NULL;
        loopv(dynuis) if(!strcmp(dynuis[i]->name, name))
        {
            m = dynuis[i];
            break;
        }

        if(m && !m->mapdef && mapdef)
        {
            conoutf(colourred, "Cannot override builtin DynUI %s with one from the map", name);
            return;
        }
        if(mapdef && !(identflags&IDF_MAP) && !editmode)
        {
            conoutf(colourred, "Map DynUI %s is only directly modifiable in editmode", name);
            return;
        }

        if(!m) dynuis.add(m = new DynUI(name));
        else
        {   // instances rebuild from the new definition the next time they are shown
            cleardynui(name, -1, m->mapdef);
            m->cleanup();
        }

        m->contents = Code::create(contents, mapdef);
        m->onshow = Code::create(onshow, mapdef);
        m->onhide = Code::create(onhide, mapdef);
        m->vistest = Code::create(vistest, mapdef);
        m->forcetest = Code::create(forcetest, mapdef);
        m->mapdef = mapdef;
    }

    ICOMMAND(IDF_SAFE, dynui, "ssssss", (char *name, char *contents, char *onshow, char *onhide, char *vistest, char *forcetest), dynui(name, contents, onshow, onhide, vistest, forcetest, (identflags&IDF_MAP) != 0));
    ICOMMAND(IDF_SAFE, mapdynui, "ssssss", (char *name, char *contents, char *onshow, char *onhide, char *vistest, char *forcetest), dynui(name, contents, onshow, onhide, vistest, forcetest, true));

    const char *dynuiexec(const char *name, int param)
    {
        if(!name || !*name || param < 0) return NULL;

        DynUI *d = finddynui(name);
        if(d)
        {
            tagval t; t.setint(param);
            const char *refname = dynuiref(name, param, true); // should be the only one creating refs
            if(newui(refname, surfacetype, d->contents, d->onshow, d->onhide, d->vistest, d->forcetest, d->mapdef, d->name, &t, 1))
                return refname;
        }

        return NULL;
    }

    Window *dynuicreate(const char *name, int param)
    {
        if(!name || !*name || param < 0) return NULL;

        const char *refname = dynuiexec(name, param);
        if(refname) return surface->windows.find(refname, NULL);

        return NULL;
    }

    bool windowvisible(Window *w)
    {   // run before opening, so a window that fails it is never opened and closed again
        if(w->spent) return false;
        if(!w->vistest) return true;
        if(!w->runtest(w->vistest)) return false;
        w->lastvistest = uitotalmillis;
        return true;
    }

    bool showui(const char *name, int stype, int param, const vec &origin, float maxdist, float yaw, float pitch, float scale, float detentyaw, float detentpitch)
    {
        if(!pushsurface(stype)) return false;

        Window *w = dynuirefwin(name, param);
        if(!w) w = dynuicreate(name, param);

        bool ret = w && windowvisible(w) && surface->show(w, origin, maxdist, yaw, pitch, scale, detentyaw, detentpitch);

        popsurface();

        return ret;
    }

    // poke UI's don't display unless they are poked every frame, returns the window when it is open
    static Window *pokewindow(const char *name, int stype, int param, const vec &origin, float maxdist, float yaw, float pitch, float scale, float detentyaw, float detentpitch)
    {
        if(!engineready || !pushsurface(stype)) return NULL;

        Window *w = dynuirefwin(name, param);

        if(w && w->shown) // tracked rather than searched for, a surface can hold a window per entity
        {
            if(!windowvisible(w))
            {
                surface->hide(w);
                popsurface();
                return NULL;
            }

            w->origin = origin;
            w->maxdist = maxdist;
            w->yaw = yaw;
            w->pitch = pitch;
            w->scale = scale;
            w->detentyaw = detentyaw;
            w->detentpitch = detentpitch;
            w->lastpoke = uitotalmillis;

            popsurface();
            return w;
        }

        if(!w) w = dynuicreate(name, param);

        Window *ret = NULL;
        if(w && windowvisible(w) && surface->show(w, origin, maxdist, yaw, pitch, scale, detentyaw, detentpitch))
        {
            w->lastpoke = uitotalmillis;
            ret = w;
        }

        popsurface();

        return ret;
    }

    bool pokeui(const char *name, int stype, int param, const vec &origin, float maxdist, float yaw, float pitch, float scale, float detentyaw, float detentpitch)
    {
        return pokewindow(name, stype, param, origin, maxdist, yaw, pitch, scale, detentyaw, detentpitch) != NULL;
    }

    bool hideui(const char *name, int stype, int param)
    {
        if(!pushsurface(stype)) return false;

        if(!name || !*name)
        {
            bool ret = surface->hideall(false) > 0;
            popsurface();
            return ret;
        }

        Window *w = dynuirefwin(name, param);
        bool ret = w && surface->hide(w);

        popsurface();

        return ret;
    }

    bool toggleui(const char *name, int stype, int param, const vec &origin, float maxdist, float yaw, float pitch, float scale, float detentyaw, float detentpitch)
    {
        if(showui(name, stype, param, origin, maxdist, yaw, pitch, scale, detentyaw, detentpitch)) return true;
        hideui(name, stype, param);
        return false;
    }

    int openui(const char *name, int stype)
    {
        if(uitest(name, stype) || !pushsurface(stype)) return 0;

        defformatstring(cmd, "%s \"%s\" %d", uiopencmd, name ? name : "",  stype);
        int ret = execute(cmd);

        popsurface();

        return ret;
    }

    int closeui(const char *name, int stype)
    {
        if(!uitest(name, stype) || !pushsurface(stype)) return 0;

        defformatstring(cmd, "%s \"%s\" %d", uiclosecmd, name ? name : "", stype);
        int ret = execute(cmd);

        popsurface();

        return ret;
    }

    void hideall()
    {
        loopi(SURFACE_MAX) hideui(NULL, i);
    }

    void holdui(const char *name, bool on, int stype, int param, const vec &origin, float maxdist, float yaw, float pitch, float scale, float detentyaw, float detentpitch)
    {
        if(on) showui(name, stype, param, origin, maxdist, yaw, pitch, scale, detentyaw, detentpitch);
        else hideui(name, stype, param);
    }

    void pressui(const char *name, bool on, int stype, int param, const vec &origin, float maxdist, float yaw, float pitch, float scale, float detentyaw, float detentpitch)
    {
        if(on) { if(!uitest(name, stype, param)) showui(name, stype, param, origin, maxdist, yaw, pitch, scale, detentyaw, detentpitch); }
        else if(uitest(name, stype, param)) hideui(name, stype, param);
    }

    bool uitest(const char *name, int stype, int param)
    {
        if(!pushsurface(stype)) return false;

        if(!name || !*name)
        {
            bool ret = surface->children.length() > 0;
            popsurface();
            return ret;
        }

        Window *w = dynuirefwin(name, param);
        bool ret = w && w->shown;

        popsurface();

        return ret;
    }

    // Map script may only show, hide or poke the map's own windows
    static bool mapwindow(const char *name, int stype, int param)
    {
        if((identflags&(IDF_MAP|IDF_LIFTED)) != IDF_MAP) return true;
        bool mapdef = false;
        if(name && *name && pushsurface(stype))
        {
            Window *w = dynuirefwin(name, param);
            if(w) mapdef = w->mapdef;
            else if(param >= 0)
            {
                DynUI *d = finddynui(name);
                mapdef = d && d->mapdef;
            }
            popsurface();
        }
        if(!mapdef) sandboxdeny(name && *name ? name : "every window", "show or hide");
        return mapdef;
    }

    ICOMMAND(IDF_NOECHO|IDF_SAFE, showui, "sbbgggfgffff", (char *name, int *sf, int *param, float *x, float *y, float *z, float *maxdist, float *yaw, float *pitch, float *scale, float *detentyaw, float *detentpitch), intret(mapwindow(name, *sf >= 0 && *sf < SURFACE_MAX ? *sf : int(SURFACE_FOREGROUND), *param) && showui(name, *sf >= 0 && *sf < SURFACE_MAX ? *sf : int(SURFACE_FOREGROUND), *param, vec(*x, *y, *z), *maxdist, *yaw, *pitch, *scale, *detentyaw, *detentpitch) ? 1 : 0));
    ICOMMAND(IDF_NOECHO|IDF_SAFE, pokeui, "sbbgggfgffff", (char *name, int *sf, int *param, float *x, float *y, float *z, float *maxdist, float *yaw, float *pitch, float *scale, float *detentyaw, float *detentpitch), intret(mapwindow(name, *sf >= 0 && *sf < SURFACE_MAX ? *sf : int(SURFACE_FOREGROUND), *param) && pokeui(name, *sf >= 0 && *sf < SURFACE_MAX ? *sf : int(SURFACE_FOREGROUND), *param, vec(*x, *y, *z), *maxdist, *yaw, *pitch, *scale, *detentyaw, *detentpitch) ? 1 : 0));
    ICOMMAND(IDF_NOECHO|IDF_SAFE, hideui, "sbb", (char *name, int *sf, int *param), intret(mapwindow(name, *sf >= 0 && *sf < SURFACE_MAX ? *sf : int(SURFACE_FOREGROUND), *param) && hideui(name, *sf >= 0 && *sf < SURFACE_MAX ? *sf : int(SURFACE_FOREGROUND), *param) ? 1 : 0));
    ICOMMAND(IDF_NOECHO|IDF_SAFE, toggleui, "sbbgggfgffff", (char *name, int *sf, int *param, float *x, float *y, float *z, float *maxdist, float *yaw, float *pitch, float *scale, float *detentyaw, float *detentpitch), intret(mapwindow(name, *sf >= 0 && *sf < SURFACE_MAX ? *sf : int(SURFACE_FOREGROUND), *param) && toggleui(name, *sf >= 0 && *sf < SURFACE_MAX ? *sf : int(SURFACE_FOREGROUND), *param, vec(*x, *y, *z), *maxdist, *yaw, *pitch, *scale, *detentyaw, *detentpitch) ? 1 : 0));
    ICOMMAND(IDF_NOECHO|IDF_SAFE, holdui, "sbbgggfgffffD", (char *name, int *sf, int *param, float *x, float *y, float *z, float *maxdist, float *yaw, float *pitch, float *scale, float *detentyaw, float *detentpitch, int *down), if(mapwindow(name, *sf >= 0 && *sf < SURFACE_MAX ? *sf : int(SURFACE_FOREGROUND), *param)) holdui(name, *down!=0, *sf >= 0 && *sf < SURFACE_MAX ? *sf : int(SURFACE_FOREGROUND), *param, vec(*x, *y, *z), *maxdist, *yaw, *pitch, *scale, *detentyaw, *detentpitch));
    ICOMMAND(IDF_NOECHO|IDF_SAFE, pressui, "sbbgggfgffffD", (char *name, int *sf, int *param, float *x, float *y, float *z, float *maxdist, float *yaw, float *pitch, float *scale, float *detentyaw, float *detentpitch, int *down), if(mapwindow(name, *sf >= 0 && *sf < SURFACE_MAX ? *sf : int(SURFACE_FOREGROUND), *param)) pressui(name, *down!=0, *sf >= 0 && *sf < SURFACE_MAX ? *sf : int(SURFACE_FOREGROUND), *param, vec(*x, *y, *z), *maxdist, *yaw, *pitch, *scale, *detentyaw, *detentpitch));
    ICOMMAND(IDF_NOECHO|IDF_SAFE, uitest, "sbb", (char *name, int *sf, int *param), intret(uitest(name, *sf >= 0 && *sf < SURFACE_MAX ? *sf : int(SURFACE_FOREGROUND), *param) ? 1 : 0));

    #define SURFACEOP(idx)  Surface *s = (idx) >= 0 && (idx) < SURFACE_MAX ? surfaces[(idx)] : (surface ? surface : surfaces[SURFACE_FOREGROUND]);

    ICOMMAND(IDF_NOECHO, hidetopui, "b", (int *sf), SURFACEOP(*sf); intret(s && s->hidetop() ? 1 : 0));
    ICOMMAND(IDF_NOECHO, hideallui, "bii", (int *sf, int *n), SURFACEOP(*sf); intret(s ? s->hideall(*n != 0) : 0));
    ICOMMAND(IDF_NOECHO|IDF_SAFE, uitopwindow, "b", (int *sf), SURFACEOP(*sf); result(s ? s->topname() : ""));
    ICOMMANDVS(IDF_SAFE, uitopname, surface ? surface->topname() : (surfaces[SURFACE_FOREGROUND] ? surfaces[SURFACE_FOREGROUND]->topname() : ""));

    struct HorizontalList : Object
    {
        float space, subw;

        static const char *typestr() { return "#HorizontalList"; }
        const char *gettype() const { return typestr(); }

        void setup(float space_ = 0)
        {
            Object::setup();
            space = space_;
        }

        uchar childalign() const { return ALIGN_VCENTER; }

        void layout()
        {
            subw = h = 0;
            loopchildren(o,
            {
                o->x = subw;
                o->y = 0;
                o->layout();
                subw += o->w;
                h = max(h, o->y + o->h);
            });
            w = subw + space*max(children.length() - 1, 0);
        }

        void adjustchildren()
        {
            if(children.empty()) return;

            float offset = 0, sx = 0, cspace = (w - subw) / max(children.length() - 1, 1), cstep = (w - subw) / children.length();
            loopv(children)
            {
                Object *o = children[i];
                o->x = offset;
                offset += o->w + cspace;
                float sw = o->w + cstep;
                o->adjustlayout(sx, 0, sw, h);
                sx += sw;
            }
        }
    };

    ICOMMAND(IDF_SAFE, uihlist, "fe", (float *space, uint *children),
        BUILD(HorizontalList, o, o->setup(*space*uiscale), children));

    UIARGSCALED(HorizontalList, hlist, space, "f", float, 0.f, FVAR_MAX);

    struct VerticalList : Object
    {
        float space, subh;

        static const char *typestr() { return "#VerticalList"; }
        const char *gettype() const { return typestr(); }

        void setup(float space_ = 0)
        {
            Object::setup();
            space = space_;
        }

        uchar childalign() const { return ALIGN_HCENTER; }

        void layout()
        {
            w = subh = 0;
            loopchildren(o,
            {
                o->x = 0;
                o->y = subh;
                o->layout();
                subh += o->h;
                w = max(w, o->x + o->w);
            });
            h = subh + space*max(children.length() - 1, 0);
        }

        void adjustchildren()
        {
            if(children.empty()) return;

            float offset = 0, sy = 0, rspace = (h - subh) / max(children.length() - 1, 1), rstep = (h - subh) / children.length();
            loopchildren(o,
            {
                o->y = offset;
                offset += o->h + rspace;
                float sh = o->h + rstep;
                o->adjustlayout(0, sy, w, sh);
                sy += sh;
            });
        }
    };

    ICOMMAND(IDF_SAFE, uivlist, "fe", (float *space, uint *children),
        BUILD(VerticalList, o, o->setup(*space*uiscale), children));

    UIARGSCALED(VerticalList, vlist, space, "f", float, 0.f, FVAR_MAX);

    ICOMMAND(IDF_SAFE, uilist, "fe", (float *space, uint *children),
    {
        for(Object *parent = buildparent; parent && !parent->istype<VerticalList>(); parent = parent->parent)
        {
            if(parent->istype<HorizontalList>())
            {
                BUILD(VerticalList, o, o->setup(*space*uiscale), children);
                return;
            }
        }
        BUILD(HorizontalList, o, o->setup(*space*uiscale), children);
    });

    struct Grid : Object
    {
        int columns, alignx, aligny; // where the row that isn't full goes, when there is one
        float spacew, spaceh, subw, subh;
        vector<float> widths, heights;

        static const char *typestr() { return "#Grid"; }
        const char *gettype() const { return typestr(); }

        void setup(int columns_, float spacew_ = 0, float spaceh_ = 0)
        {
            Object::setup();
            columns = columns_;
            spacew = spacew_;
            spaceh = spaceh_;
            alignx = aligny = -1;
        }

        uchar childalign() const { return 0; }

        int usedcolumns() const { return clamp(columns, 1, max(children.length(), 1)); }

        // the cell the child at an index goes in, and whether its row is the one that isn't full
        bool getcell(int index, int &column, int &row) const
        {
            int cols = usedcolumns(), part = children.length() % cols, skip = part && aligny > 0 ? cols - part : 0;
            bool partrow = part && (skip ? index < part : index >= children.length() - part);
            if(skip && !partrow) index += skip;
            column = index % cols;
            row = index / cols;
            if(partrow && alignx > 0) column += cols - part;
            return partrow;
        }

        void layout()
        {
            widths.setsize(0);
            heights.setsize(0);

            int cols = usedcolumns();
            if(!children.empty())
            {
                loopi(cols) widths.add(0);
                loopi((children.length() + cols - 1) / cols) heights.add(0);
            }
            loopv(children)
            {
                Object *o = children[i];
                int column = 0, row = 0;
                getcell(i, column, row);
                o->layout();
                widths[column] = max(widths[column], o->w);
                heights[row] = max(heights[row], o->h);
            }

            subw = subh = 0;
            loopv(widths) subw += widths[i];
            loopv(heights) subh += heights[i];
            w = subw + spacew*max(widths.length() - 1, 0);
            h = subh + spaceh*max(heights.length() - 1, 0);
        }

        void adjustchildren()
        {
            if(children.empty()) return;

            float cspace = (w - subw) / max(widths.length() - 1, 1),
                  cstep = (w - subw) / widths.length(),
                  rspace = (h - subh) / max(heights.length() - 1, 1),
                  rstep = (h - subh) / heights.length(), partw = 0, basey = 0;
            int part = children.length() % widths.length(), lastrow = 0;
            loopi(part) partw += widths[i] + (i ? cspace : 0);
            loopv(children)
            {
                Object *o = children[i];
                int column = 0, row = 0;
                float shift = getcell(i, column, row) && !alignx ? (w - partw)*0.5f : 0, basex = 0;
                loopj(column) basex += widths[j];
                while(lastrow < row) basey += heights[lastrow++];
                o->x = basex + cspace*column + shift;
                o->y = basey + rspace*row;
                o->adjustlayout(basex + cstep*column + shift, basey + rstep*row, widths[column] + cstep, heights[row] + rstep);
            }
        }
    };

    ICOMMAND(IDF_SAFE, uigrid, "iffe", (int *columns, float *spacew, float *spaceh, uint *children),
        BUILD(Grid, o, o->setup(*columns, *spacew*uiscale, *spaceh*uiscale), children));

    UIARGSCALED(Grid, grid, spacew, "f", float, 0.f, FVAR_MAX);
    UIARGSCALED(Grid, grid, spaceh, "f", float, 0.f, FVAR_MAX);
    UIARG(Grid, grid, columns, "i", int, 0, VAR_MAX);
    // where a row that isn't full goes, with uialign's values, 1:left, centre or right 2:1 = first, with the full rows at the bottom, otherwise last
    UICMD(Grid, grid, align, "ii", (int *x, int *y), { o->alignx = clamp(*x, -1, 1); o->aligny = clamp(*y, -1, 1); });

    struct TableHeader : Object
    {
        int columns;

        TableHeader() : columns(-1) {}

        static const char *typestr() { return "#TableHeader"; }
        const char *gettype() const { return typestr(); }

        uchar childalign() const { return columns < 0 ? ALIGN_VCENTER : ALIGN_DEFAULT; }

        int childcolumns() const { return columns; }

        void buildchildren(uint *columndata, uint *contents)
        {
            Object *oldparent = buildparent;
            buildparent = this;
            buildchild = 0;

            const char *oldttag = curtag;
            if(buildlevel != taglevel) curtag = NULL;
            buildlevel++;

            executeret(columndata);
            if(columns != buildchild) while(children.length() > buildchild) delete children.pop();
            columns = buildchild;
            if((*contents&CODE_OP_MASK) != CODE_EXIT) executeret(contents);
            while(children.length() > buildchild) delete children.pop();

            curtag = oldttag;
            buildlevel--;

            buildparent = oldparent;
            resetstate();
        }

        void adjustchildren()
        {
            loopchildrange(columns, children.length(), o, o->adjustlayout(0, 0, w, h));
        }

        void draw(float sx, float sy)
        {
            drawn = true;
            lastsx = sx;
            lastsy = sy;

            loopchildrange(columns, children.length(), o,
            {
                if(!isfullyclipped(sx + o->x, sy + o->y, o->w, o->h))
                    o->draw(sx + o->x, sy + o->y);
            });
            loopchildrange(0, columns, o,
            {
                if(!isfullyclipped(sx + o->x, sy + o->y, o->w, o->h))
                    o->draw(sx + o->x, sy + o->y);
            });
        }
    };
    #define BUILDCOLUMNS(type, o, setup, columndata, contents) do { \
        if(buildparent) \
        { \
            type *o = buildparent->buildtype<type>(); \
            if(o) \
            { \
                setup; \
                o->buildchildren(columndata, contents); \
            } \
        } \
    } while(0)

    ICOMMAND(IDF_SAFE, uitableheader, "ee", (uint *columndata, uint *children),
        BUILDCOLUMNS(TableHeader, o, o->setup(), columndata, children));

    struct TableRow : TableHeader
    {
        static const char *typestr() { return "#TableRow"; }
        const char *gettype() const { return typestr(); }

        bool target(float cx, float cy)
        {
            return true;
        }
    };

    ICOMMAND(IDF_SAFE, uitablerow, "ee", (uint *columndata, uint *children),
        BUILDCOLUMNS(TableRow, o, o->setup(), columndata, children));

    struct Table : Object
    {
        float spacew, spaceh, subw, subh;
        int column;
        vector<float> widths;

        static const char *typestr() { return "#Table"; }
        const char *gettype() const { return typestr(); }

        void setup(float spacew_ = 0, float spaceh_ = 0, int column_ = 0)
        {
            Object::setup();
            spacew = spacew_;
            spaceh = spaceh_;
            column = column_;
        }

        uchar childalign() const { return 0; }

        void layout()
        {
            widths.setsize(0);

            w = subh = 0;
            loopchildren(o,
            {
                o->layout();
                int cols = o->childcolumns();
                while(widths.length() < cols) widths.add(0);
                loopj(cols)
                {
                    Object *c = o->children[j];
                    if(c->w > widths[j]) widths[j] = c->w;
                }
                w = max(w, o->w);
                subh += o->h;
            });

            subw = 0;
            if(column > 0)
            {
                float wadjust = spacew * max(widths.length() - 1, 0) / max(widths.length(), 1);
                loopv(widths)
                {
                    widths[i] += wadjust;
                    subw += widths[i];
                }
                w = max(w, subw);
            }
            else
            {
                loopv(widths) subw += widths[i];
                w = max(w, subw + spacew * max(widths.length() - 1, 0));
            }
            h = subh + spaceh * max(children.length() - 1, 0);
        }

        void adjustrow(Object *o, float &offsety, float &sy, float rspace, float rstep)
        {
            o->x = 0;
            o->y = offsety;
            o->w = w;
            offsety += o->h + rspace;
            float sh = o->h + rstep;
            o->adjustlayout(0, sy, w, sh);
            sy += sh;
        }

        void adjustchildren()
        {
            if(children.empty()) return;

            float offsety = 0, sy = 0,
                  rspace = (h - subh) / max(children.length() - 1, 1),
                  rstep = (h - subh) / children.length(),
                  cspace = column > 0 ? 0.f : (w - subw) / max(widths.length() - 1, 1),
                  cstep = column > 0 ? 0.f : (w - subw) / widths.length(),
                  cwidth = w - subw;

            loopchildren(o,
            {
                o->x = 0;
                o->y = offsety;
                o->w = w;
                offsety += o->h + rspace;
                float sh = o->h + rstep;
                o->adjustlayout(0, sy, w, sh);
                sy += sh;

                float offsetx = 0;
                float sx = 0;
                int cols = o->childcolumns();
                loopj(cols)
                {
                    Object *c = o->children[j];

                    c->x = offsetx;
                    offsetx += widths[j];
                    if(column <= 0) offsetx += cspace;

                    float sw = widths[j];
                    if(column > 0)
                        sw += j + 1 == column ? cwidth : 0.f;
                    else sw += cstep;

                    c->adjustlayout(sx, 0, sw, o->h);

                    sx += sw;
                }
            });
        }
    };

    ICOMMAND(IDF_SAFE, uitable, "ffe", (float *spacew, float *spaceh, uint *children),
        BUILD(Table, o, o->setup(*spacew*uiscale, *spaceh*uiscale), children));

    UIARGSCALED(Table, table, spacew, "f", float, 0.f, FVAR_MAX);
    UIARGSCALED(Table, table, spaceh, "f", float, 0.f, FVAR_MAX);
    UIARG(Table, table, column, "i", int, 0, VAR_MAX);

    struct Padder : Object
    {
        float left, right, top, bottom;

        void setup(float left_, float right_, float top_, float bottom_)
        {
            Object::setup();
            left = left_;
            right = right_;
            top = top_;
            bottom = bottom_;
        }

        static const char *typestr() { return "#Padder"; }
        const char *gettype() const { return typestr(); }

        void layout()
        {
            w = left;
            h = top;
            loopchildren(o,
            {
                o->x = left;
                o->y = top;
                o->layout();
                w = max(w, o->x + o->w);
                h = max(h, o->y + o->h);
            });
            w += right;
            h += bottom;
        }

        void adjustchildren()
        {
            adjustchildrento(left, top, w - (left+right), h - (top+bottom));
        }
    };

    ICOMMAND(IDF_SAFE, uipad, "ffffe", (float *left, float *right, float *top, float *bottom, uint *children),
        BUILD(Padder, o, o->setup(*left*uiscale, *right*uiscale, *top*uiscale, *bottom*uiscale), children));

    ICOMMAND(IDF_SAFE, uispace, "ffe", (float *spacew, float *spaceh, uint *children),
        BUILD(Padder, o, o->setup(*spacew*uiscale, *spacew*uiscale, *spaceh*uiscale, *spaceh*uiscale), children));

    UIARGSCALED(Padder, pad, left, "f", float, 0.f, FVAR_MAX);
    UIARGSCALED(Padder, pad, right, "f", float, 0.f, FVAR_MAX);
    UIARGSCALED(Padder, pad, top, "f", float, 0.f, FVAR_MAX);
    UIARGSCALED(Padder, pad, bottom, "f", float, 0.f, FVAR_MAX);

    struct Offsetter : Object
    {
        float offsetx, offsety;

        void setup(float offsetx_, float offsety_)
        {
            Object::setup();
            offsetx = offsetx_;
            offsety = offsety_;
        }

        static const char *typestr() { return "#Offsetter"; }
        const char *gettype() const { return typestr(); }

        void layout()
        {
            Object::layout();

            loopchildren(o,
            {
                o->x += offsetx;
                o->y += offsety;
            });

            w += offsetx;
            h += offsety;
        }

        void adjustchildren()
        {
            adjustchildrento(offsetx, offsety, w - offsetx, h - offsety);
        }
    };

    ICOMMAND(IDF_SAFE, uioffset, "ffe", (float *offsetx, float *offsety, uint *children),
        BUILD(Offsetter, o, o->setup(*offsetx*uiscale, *offsety*uiscale), children));

    UIARGSCALED(Offsetter, offset, x, "f", float, FVAR_MIN, FVAR_MAX);
    UIARGSCALED(Offsetter, offset, y, "f", float, FVAR_MIN, FVAR_MAX);

    struct Color
    {
        bvec4 val;

        Color() { val.mask = 0xFFFFFFFFU; }
        Color(int c, bool force = false) { fillvalue(c, force); }
        Color(uint c, bool force = false) { fillvalue(c, force); }
        Color(uint c, uchar a) { fillvalue(c, a); }
        Color(uchar r, uchar g, uchar b, uchar a = 255) : val(r, g, b, a) {}
        Color(const Color &c) : val(c.val) {}

        void fillvalue(int c, bool force = false)
        {
            val.r = (uint(c)>>16)&0xFF;
            val.g = (uint(c)>>8)&0xFF;
            val.b = uint(c)&0xFF;
            val.a = uint(c)>>24 || force ? uint(c)>>24 : 0xFF;
        }

        void fillvalue(uint c, bool force = false)
        {
            val.r = (c>>16)&0xFF;
            val.g = (c>>8)&0xFF;
            val.b = c&0xFF;
            val.a = c>>24 || force ? uint(c)>>24 : 0xFF;
        }

        void fillvalue(uint c, uchar a)
        {
            val.r = (c>>16)&0xFF;
            val.g = (c>>8)&0xFF;
            val.b = c&0xFF;
            val.a = a;
        }

        void init(float scale = 1, float alpha = 1) { gle::colorub(val.r*scale, val.g*scale, val.b*scale, val.a*alpha); }
        void attrib(float scale = 1, float alpha = 1) { gle::attribub(val.r*scale, val.g*scale, val.b*scale, val.a*alpha); }
        void init(const Color &c) { gle::colorub(val.r*c.val.r, val.g*c.val.g, val.b*c.val.b, val.a*c.val.a); }
        void attrib(const Color &c) { gle::attribub(val.r*c.val.r, val.g*c.val.g, val.b*c.val.b, val.a*c.val.a); }

        static void def() { gle::defcolor(4, GL_UNSIGNED_BYTE); }

        Color &scale(const Color &c)
        {
            val.scale(c.val);
            return *this;
        }

        Color &combine(const Color &c)
        {
            val.combine(c.val);
            return *this;
        }

        bool operator==(const Color &o) const { return val.mask == o.val.mask; }
        bool operator!=(const Color &o) const { return val.mask != o.val.mask; }
    };

    struct Colored : Object
    {
        enum { SOLID = 0, MODULATE, OUTLINED, OVERWRITE, BUFFER, GLOW };
        enum { VERTICAL, HORIZONTAL };

        int type, dir, sep;
        vector<Color> colors;

        static const char *typestr() { return "#Colored"; }
        const char *gettype() const { return typestr(); }
        bool iscolour() const { return true; }

        void setupdraw(int drawflags = 0)
        {
            int outtype = -1;
            bool outsep = sep >= 0 ? sep != 0 : blendsepdef;
            switch(type)
            {
                case SOLID: outtype = BLEND_ALPHA; break;
                case MODULATE: outtype = BLEND_MOD; break;
                case OVERWRITE: outtype = BLEND_SRC; break;
                case BUFFER: outtype = BLEND_BUFFER; break;
                case GLOW: outtype = BLEND_GLOW; break;
                default: outtype = blendtypedef; break;
            }

            bool wantblend = outtype != blendtype || outsep != blendsep;
            if(wantblend) drawflags |= CHANGE_BLEND;
            drawflags |= CHANGE_COLOR;

            changedraw(drawflags);
            if(wantblend) setblend(outtype, outsep);
        }

        void setup(const Color &color_, int type_ = -1, int dir_ = -1, int sep_ = -1)
        {
            Object::setup();
            colors.setsize(0);
            colors.add(color_);
            type = type_ >= 0 ? type_ : -1;
            dir = dir_ >= 0 ? dir_ : VERTICAL;
            sep = sep_;
        }

        void rotatecolors(float amt, int colstart = 0, int colcount = 0)
        {
            if(amt == 0) return;
            int cols = clamp(colcount ? colcount : colors.length()-colstart, min(colstart, colors.length()-1), colors.length());
            if(cols <= 1) return;
            int pieces = 0;
            float progress = clamp(fabs(amt), 0.f, 1.f), part = 1.f/cols;
            while(progress >= part)
            {
                progress -= part;
                pieces++;
            }
            float iter = progress/part;
            static vector<Color> colorstack;
            colorstack.setsize(0);
            loopi(colstart) colorstack.add(colors[i]);
            loopirev(colstart) colors.remove(i);
            bool rev = amt < 0;
            int over = colors.length()-cols, index = rev ? 0 : colorstack.length();
            loopi(over) colorstack.add(colors[cols+i]);
            loopirev(over) colors.remove(cols+i);
            loopv(colors)
            {
                int p = rev ? i-pieces : (i+pieces)%cols, m = p >= 0 ? p : cols+p, q = rev ? m-1 : (m+1)%cols, n = q >= 0 ? q : cols+q;
                colorstack.insert(index,
                    Color(colors[m].val.r-int((colors[m].val.r-colors[n].val.r)*iter),
                          colors[m].val.g-int((colors[m].val.g-colors[n].val.g)*iter),
                          colors[m].val.b-int((colors[m].val.b-colors[n].val.b)*iter),
                          colors[m].val.a-int((colors[m].val.a-colors[n].val.a)*iter)
                         )
                    );
                if(!rev) index++;
            }
            colors.setsize(0);
            loopv(colorstack) colors.add(colorstack[i]);
        }
    };

    UIARGT(Colored, colour, type, "i", int, int(Colored::SOLID), int(Colored::OVERWRITE));
    UIARGT(Colored, colour, dir, "i", int, int(Colored::VERTICAL), int(Colored::HORIZONTAL));
    UIARGT(Colored, colour, sep, "i", int, -1, 1);

    UICMDT(Colored, colour, set, "iii", (int *c, int *pos, int *force),
    {
        if(o->colors.inrange(*pos)) o->colors[*pos] = Color(*c, *force != 0);
    });
    UICMDT(Colored, colour, get, "i", (int *pos), intret(o->colors[clamp(*pos, 0, o->colors.length()-1)].val.mask));
    UICMDT(Colored, colour, add, "ii", (int *c, int *force), o->colors.add(Color(*c, *force != 0)));
    UICMDT(Colored, colour, del, "i", (int *c),
    {
        loopvrev(o->colors) if(o->colors[i] == Color(*c)) o->colors.remove(i);
        if(o->colors.empty()) o->colors.add(Color(colourwhite));
    });
    UICMDT(Colored, colour, scale, "ibi", (int *c, int *pos, int *force),
    {
        if(*pos < 0) loopv(o->colors) o->colors[i].scale(Color(*c, *force != 0));
        else if(o->colors.inrange(*pos)) o->colors[*pos].scale(Color(*c, *force != 0));
    });
    UICMDT(Colored, colour, combine, "ibi", (int *c, int *pos, int *force),
    {
        if(*pos < 0) loopv(o->colors) o->colors[i].combine(Color(*c, *force != 0));
        else if(o->colors.inrange(*pos)) o->colors[*pos].combine(Color(*c, *force != 0));
    });
    UICMDT(Colored, colour, rotate, "fii", (float *amt, int *start, int *count), o->rotatecolors(*amt, *start, *count));
    UICMDT(Colored, colour, blend, "f", (float *blend), loopvk(o->colors) o->colors[k].val.a = clamp(uchar(*blend * o->colors[k].val.a), 0, 255));

    static const float defcoords[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    struct Filler : Colored
    {
        enum { FC_TL = 0, FC_TR, FC_BR, FC_BL, FC_MAX };

        float minw, minh;
        vec2 coords[FC_MAX];

        void setup(float minw_, float minh_, const Color &color_ = Color(colourwhite), int type_ = -1, int dir_ = -1)
        {
            Colored::setup(color_, type_, dir_);
            minw = minw_;
            minh = minh_;
            loopi(FC_MAX) loopj(2) coords[i][j] = defcoords[i][j];
        }

        void setup(const Color &color_, int type_ = -1, int dir_ = -1)
        {
            Colored::setup(color_, type_, dir_);
            minw = minh = 0;
            loopi(FC_MAX) loopj(2) coords[i][j] = defcoords[i][j];
        }

        static const char *typestr() { return "#Filler"; }
        const char *gettype() const { return typestr(); }
        bool isfill() const { return true; }

        void layout()
        {
            Object::layout();

            w = max(w, minw);
            h = max(h, minh);
        }

        float getcoord(int num, int axis)
        {
            if(num < 0 || num >= FC_MAX || axis < 0 || axis > 1) return 0.f;
            if(coords[num][axis] < 0)
            {
                float len = axis ? h : w;
                if(len == 0) return 0.f;
                float ret = clamp((0-coords[num][axis])/len, 0.f, 1.f);
                coords[num][axis] = (defcoords[num][axis] == 1 ? 1.f-ret : ret);
            }
            return coords[num][axis];
        }
    };

    ICOMMAND(IDF_SAFE, uifill, "ffe", (float *minw, float *minh, uint *children),
        BUILD(Filler, o, o->setup(*minw*uiscale, *minh*uiscale), children));

    UIARGSCALEDT(Filler, fill, minw, "f", float, 0.f, FVAR_MAX);
    UIARGSCALEDT(Filler, fill, minh, "f", float, 0.f, FVAR_MAX);

    UICMDT(Filler, fill, coord, "iff", (int *pos, float *x, float *y),
    {
        if(*pos < 0 || *pos >= Filler::FC_MAX) return;
        o->coords[*pos][0] = min(*x, 1.f);
        o->coords[*pos][1] = min(*y, 1.f);
    });

    struct Target : Filler
    {
        void setup(float minw_, float minh_, const Color &color_ = Color(colourwhite), int type_ = -1, int dir_ = -1)
        {
            Filler::setup(minw_, minh_, color_, type_, dir_);
        }

        static const char *typestr() { return "#Target"; }
        const char *gettype() const { return typestr(); }

        bool target(float cx, float cy)
        {
            return true;
        }
    };

    ICOMMAND(IDF_SAFE, uitarget, "ffe", (float *minw, float *minh, uint *children),
        BUILD(Target, o, o->setup(*minw*uiscale, *minh*uiscale), children));

    struct FillColor : Target
    {
        void setup(const Color &color_, float minw_ = 0, float minh_ = 0, int type_ = -1, int dir_ = -1)
        {
            Target::setup(minw_, minh_, color_, type_, dir_);
        }

        static const char *typestr() { return "#FillColor"; }
        const char *gettype() const { return typestr(); }

        void startdraw()
        {
            hudnotextureshader->set();
            gle::defvertex(2);
            Color::def();
        }

        void draw(float sx, float sy)
        {
            setupdraw(CHANGE_SHADER);

            int cols = colors.length();
            gle::begin(GL_TRIANGLE_STRIP);
            if(cols >= 2)
            {
                float vr = 1/float(cols-1), vcx1 = 0, vcx2 = 0, vcy1 = 0, vcy2 = 0,
                      vw1 = w*(getcoord(FC_TR, 0)-getcoord(FC_TL, 0)), vx1 = w*getcoord(FC_TL, 0),
                      vw2 = w*(getcoord(FC_BR, 0)-getcoord(FC_BL, 0)), vx2 = w*getcoord(FC_BL, 0),
                      vdw1 = w*(getcoord(FC_BL, 0)-getcoord(FC_TL, 0)), vdw2 = w*(getcoord(FC_BR, 0)-getcoord(FC_TR, 0)),
                      vh1 = h*(getcoord(FC_BL, 1)-getcoord(FC_TL, 1)), vy1 = h*getcoord(FC_TL, 1),
                      vh2 = h*(getcoord(FC_BR, 1)-getcoord(FC_TR, 1)), vy2 = h*getcoord(FC_TR, 1),
                      vdh1 = h*(getcoord(FC_TR, 1)-getcoord(FC_TL, 1)), vdh2 = h*(getcoord(FC_BR, 1)-getcoord(FC_BL, 1));
                loopi(cols-1)
                {
                    switch(dir)
                    {
                        case HORIZONTAL:
                        {
                            gle::attribf(sx+vx1+vcx1, sy+vy1+vcy1); colors[i].attrib(); // 0
                            gle::attribf(sx+vx1+vcx1+(vw1*vr), sy+vy1+vcy1+(vdh1*vr)); colors[i+1].attrib(); // 1
                            gle::attribf(sx+vx2+vcx2, sy+vy1+vcy2+vh1); colors[i].attrib(); // 3
                            gle::attribf(sx+vx2+vcx2+(vw2*vr), sy+vy1+vcy2+vh1+(vdh2*vr)); colors[i+1].attrib(); // 2
                            vcx1 += vw1*vr;
                            vcx2 += vw2*vr;
                            vcy1 += vdh1*vr;
                            vcy2 += vdh2*vr;
                            break;
                        }
                        case VERTICAL:
                        {
                            gle::attribf(sx+vx1+vcx2+vw1, sy+vy2+vcy2); colors[i].attrib(); // 1
                            gle::attribf(sx+vx1+vcx2+vw1+(vdw2*vr), sy+vy2+vcy2+(vh2*vr)); colors[i+1].attrib(); // 2
                            gle::attribf(sx+vx1+vcx1, sy+vy1+vcy1); colors[i].attrib(); // 0
                            gle::attribf(sx+vx1+vcx1+(vdw1*vr), sy+vy1+vcy1+(vh1*vr)); colors[i+1].attrib(); // 3
                            vcy1 += vh1*vr;
                            vcy2 += vh2*vr;
                            vcx1 += vdw1*vr;
                            vcx2 += vdw2*vr;
                            break;
                        }
                    }
                }
            }
            else
            {
                gle::attribf(sx+(w*getcoord(FC_TR, 0)), sy+(h*getcoord(FC_TR, 1))); colors[0].attrib(); // 1
                gle::attribf(sx+(w*getcoord(FC_TL, 0)), sy+(h*getcoord(FC_TL, 1))); colors[0].attrib(); // 0
                gle::attribf(sx+(w*getcoord(FC_BR, 0)), sy+(h*getcoord(FC_BR, 1))); colors[0].attrib(); // 2
                gle::attribf(sx+(w*getcoord(FC_BL, 0)), sy+(h*getcoord(FC_BL, 1))); colors[0].attrib(); // 3
            }
            gle::end();

            Object::draw(sx, sy);
        }
    };

    ICOMMAND(IDF_SAFE, uicolour, "iffe", (int *c, float *minw, float *minh, uint *children),
        BUILD(FillColor, o, o->setup(Color(*c), *minw*uiscale, *minh*uiscale), children));

    ICOMMAND(IDF_SAFE, uimodcolour, "iffe", (int *c, float *minw, float *minh, uint *children),
        BUILD(FillColor, o, o->setup(Color(*c), *minw*uiscale, *minh*uiscale, Colored::MODULATE), children));

    struct Gradient : FillColor
    {
        void setup(const Color &color_, const Color &color2_, float minw_ = 0, float minh_ = 0, int type_ = -1, int dir_ = -1)
        {
            FillColor::setup(color_, minw_, minh_, type_, dir_);
            colors.add(color2_);
        }

        static const char *typestr() { return "#Gradient"; }
        const char *gettype() const { return typestr(); }
    };

    ICOMMAND(IDF_SAFE, uivgradient, "iiffe", (int *c, int *c2, float *minw, float *minh, uint *children),
        BUILD(Gradient, o, o->setup(Color(*c), Color(*c2), *minw*uiscale, *minh*uiscale), children));

    ICOMMAND(IDF_SAFE, uimodvgradient, "iiffe", (int *c, int *c2, float *minw, float *minh, uint *children),
        BUILD(Gradient, o, o->setup(Color(*c), Color(*c2), *minw*uiscale, *minh*uiscale, Gradient::MODULATE), children));

    ICOMMAND(IDF_SAFE, uihgradient, "iiffe", (int *c, int *c2, float *minw, float *minh, uint *children),
        BUILD(Gradient, o, o->setup(Color(*c), Color(*c2), *minw*uiscale, *minh*uiscale, -1, Gradient::HORIZONTAL), children));

    ICOMMAND(IDF_SAFE, uimodhgradient, "iiffe", (int *c, int *c2, float *minw, float *minh, uint *children),
        BUILD(Gradient, o, o->setup(Color(*c), Color(*c2), *minw*uiscale, *minh*uiscale, Gradient::MODULATE, Gradient::HORIZONTAL), children));

    struct Line : Target
    {
        float width;

        void setup(float minw_ = 0, float minh_ = 0, const Color &color_ = Color(colourwhite), float width_ = 1)
        {
            Target::setup(minw_, minh_, color_);
            width = width_;
        }

        static const char *typestr() { return "#Line"; }
        const char *gettype() const { return typestr(); }

        void startdraw()
        {
            hudnotextureshader->set();
            gle::defvertex(2);
        }

        void draw(float sx, float sy)
        {
            setupdraw(CHANGE_SHADER);

            if(width != 1) glLineWidth(width);
            colors[0].init();
            gle::begin(GL_LINES);
            gle::attribf(sx,   sy);
            gle::attribf(sx+w, sy+h);
            gle::end();
            if(width != 1) glLineWidth(1);

            Object::draw(sx, sy);
        }
    };

    ICOMMAND(IDF_SAFE, uiline, "iffe", (int *c, float *minw, float *minh, uint *children),
        BUILD(Line, o, o->setup(*minw*uiscale, *minh*uiscale, Color(*c)), children));

    UIARG(Line, line, width, "f", float, FVAR_NONZERO, FVAR_MAX);

    // the outline of a grass blade shape, as seen cut across the blade with its front up
    struct GrassBladeShape : Target
    {
        int shape;

        void setup(int shape_, float size, const Color &color_)
        {
            Target::setup(size, size, color_);
            shape = shape_;
        }

        static const char *typestr() { return "#GrassBladeShape"; }
        const char *gettype() const { return typestr(); }

        void startdraw()
        {
            hudnotextureshader->set();
            gle::defvertex(2);
        }

        void draw(float sx, float sy)
        {
            setupdraw(CHANGE_SHADER);

            colors[0].init();
            loopi(getgrassbladeshapeparts(shape))
            {
                const vec2 *points = NULL;
                int num = 0;
                bool open = false;
                if(!getgrassbladeshapepart(shape, i, points, num, open)) continue;
                gle::begin(open ? GL_LINE_STRIP : GL_LINE_LOOP);
                loopj(num) gle::attribf(sx + (points[j].x*0.5f + 0.5f)*w, sy + (0.5f - points[j].y*0.5f)*h);
                gle::end();
            }

            Object::draw(sx, sy);
        }
    };

    ICOMMAND(IDF_SAFE, uigrassbladeshape, "iife", (int *shape, int *c, float *size, uint *children),
        BUILD(GrassBladeShape, o, o->setup(*shape, *size*uiscale, Color(*c)), children));

    struct Outline : Target
    {
        float width;

        void setup(float minw_ = 0, float minh_ = 0, const Color &color_ = Color(colourwhite), float width_ = 1)
        {
            Target::setup(minw_, minh_, color_);
            width = width_;
        }

        static const char *typestr() { return "#Outline"; }
        const char *gettype() const { return typestr(); }

        void startdraw()
        {
            hudnotextureshader->set();
            gle::defvertex(2);
        }

        void draw(float sx, float sy)
        {
            setupdraw(CHANGE_SHADER);

            if(width != 1) glLineWidth(width);
            colors[0].init();
            gle::begin(GL_LINE_LOOP);
            gle::attribf(sx+(w*getcoord(FC_TL, 0)), sy+(h*getcoord(FC_TL, 1))); // 0
            gle::attribf(sx+(w*getcoord(FC_TR, 0)), sy+(h*getcoord(FC_TR, 1))); // 1
            gle::attribf(sx+(w*getcoord(FC_BR, 0)), sy+(h*getcoord(FC_BR, 1))); // 2
            gle::attribf(sx+(w*getcoord(FC_BL, 0)), sy+(h*getcoord(FC_BL, 1))); // 3
            gle::end();
            if(width != 1) glLineWidth(1);

            Object::draw(sx, sy);
        }
    };
    UIARG(Outline, outline, width, "f", float, FVAR_NONZERO, FVAR_MAX);

    ICOMMAND(IDF_SAFE, uioutline, "iffe", (int *c, float *minw, float *minh, uint *children),
        BUILD(Outline, o, o->setup(*minw*uiscale, *minh*uiscale, Color(*c)), children));

    static inline bool checkalphamask(Texture *tex, float x, float y)
    {
        if(!tex->alphamask)
        {
            loadalphamask(tex);
            if(!tex->alphamask) return true;
        }
        int tx = clamp(int(x*tex->xs), 0, tex->xs-1),
            ty = clamp(int(y*tex->ys), 0, tex->ys-1);
        if(tex->alphamask[ty*((tex->xs+7)/8) + tx/8] & (1<<(tx%8))) return true;
        return false;
    }

    struct Render : Target
    {
        Shader *shdr;
        struct param
        {
            char *name;
            vec4 value;

            param() : name(NULL), value(0, 0, 0, 0) {}
            ~param() { DELETEA(name); }
        };

        vector<param> params;
        vector<Texture *> texs;

        void setup(char *name_, float minw_ = 0, float minh_ = 0, const Color &color_ = Color(colourwhite))
        {
            Target::setup(minw_, minh_, color_);
            shdr = lookupshaderbyname(name_);
            if(!shdr) conoutf(colourred, "Cannot locate UI render shader: %s", name_);
            params.shrink(0); // which frees their names
            texs.setsize(0);
        }

        static const char *typestr() { return "#Render"; }
        const char *gettype() const { return typestr(); }
        bool isrender() const { return true; }

        void startdraw()
        {
            if(shdr) shdr->set();
            else
            {
                hudshader->set();
                params.shrink(0);
                texs.setsize(0);
                texs.add(notexture);
            }
            gle::defvertex(2);
            gle::deftexcoord0();
        }

        void draw(float sx, float sy)
        {
            bool pending = false;
            loopv(texs) if(texturepending(texs[i])) pending = true; // asks for all of them
            if(pending) { Object::draw(sx, sy); return; }
            setupdraw(CHANGE_SHADER);

            LOCALPARAMF(curmillis, uilastmillis / 1000.0f, uitotalmillis / 1000.0f, lastmillis / 1000.0f, totalmillis / 1000.0f);
            LOCALPARAMF(curticks, uiclockticks / 1000.0f, uiclockmillis / 1000.0f, getclockticks() / 1000.0f, getclockmillis() / 1000.0f);
            LOCALPARAMF(renderpixels, hudw * w, hudh * h, 1.0f / (hudw * w), 1.0f / (hudh * h));
            
            LOCALPARAMF(rendersize, sx, sy, w, h);

            float waspect = w > h ? w / h : 1.0f, haspect = h > w ? h / w : 1.0f;
            LOCALPARAMF(renderaspect, waspect, haspect, 1.0f / waspect, 1.0f / haspect);

            vector<LocalShaderParam> list;
            loopv(params)
            {
                LocalShaderParam param = list.add(LocalShaderParam(params[i].name));
                param.set(params[i].value); // automatically converts to correct type
            }
            loopv(colors)
            {
                if(!i) continue; // becomes vcolor
                defformatstring(texparam, "objcolor%d", i);
                LocalShaderParam param = list.add(LocalShaderParam(texparam));
                param.set(colors[i].val.tocolor4()); // automatically converts to correct type
            }
            loopv(texs)
            {
                glActiveTexture_(GL_TEXTURE0 + i);
                settexture(texs[i]);
                defformatstring(texparam, "texsize%d", i);
                LocalShaderParam param = list.add(LocalShaderParam(texparam));
                param.setf(texs[i]->w, texs[i]->h, texs[i]->xs, texs[i]->ys);
            }
            glActiveTexture_(GL_TEXTURE0);

            colors[0].init();
            gle::begin(GL_TRIANGLE_STRIP);
            gle::attribf(sx+(w*getcoord(FC_TL, 0)), sy+(h*getcoord(FC_TL, 1))); gle::attribf(0, 0);
            gle::attribf(sx+(w*getcoord(FC_TR, 0)), sy+(h*getcoord(FC_TR, 1))); gle::attribf(1, 0);
            gle::attribf(sx+(w*getcoord(FC_BL, 0)), sy+(h*getcoord(FC_BL, 1))); gle::attribf(0, 1);
            gle::attribf(sx+(w*getcoord(FC_BR, 0)), sy+(h*getcoord(FC_BR, 1))); gle::attribf(1, 1);
            gle::end();

            Object::draw(sx, sy);
            stopdrawing();
        }
    };

    ICOMMAND(IDF_SAFE, uirender, "sffe", (char *name, float *minw, float *minh, uint *children), \
        BUILD(Render, o, o->setup(name, *minw*uiscale, *minh*uiscale), children));

    UICMD(Render, render, param, "sffff", (char *name, float *x, float *y, float *z, float *w),
    {
        if(!name || !*name) return;
        Render::param *p = NULL;
        loopv(o->params) if(!strcmp(o->params[i].name, name))
        {
            p = &o->params[i];
            break;
        }
        if(!p)
        {
            p = &o->params.add();
            p->name = newstring(name);
        }
        p->value = vec4(*x, *y, *z, *w);
    });

    UICMD(Render, render, pmcol, "sig", (char *name, int *c, float *a),
    {
        if(!name || !*name) return;
        Render::param *p = NULL;
        loopv(o->params) if(!strcmp(o->params[i].name, name))
        {
            p = &o->params[i];
            break;
        }
        if(!p)
        {
            p = &o->params.add();
            p->name = newstring(name);
        }
        p->value = vec4::fromcolor(*c, *a >= 0.0f ? *a : 1.0f);
    });

    UICMD(Render, render, tex, "sbbb", (char *name, int *tclamp, int *mipit, int *tgc),
    {
        if(!name || !*name || o->texs.length() >= 10) return;
        o->texs.add(textureload(name, *tclamp >= 0 ? *tclamp : 3, *mipit != 0, false, *tgc >= 0 ? *tgc != 0 : texgc));
    });

    VAR(IDF_PERSIST, viewportsize, 2, 256, VAR_MAX); // limit size to this much
    VAR(IDF_PERSIST, viewportuprate, 0, 50, VAR_MAX); // limit updates to this ms
    VAR(IDF_PERSIST, viewportlimit, 0, 1, VAR_MAX); // limit updates to this count per cycle

    struct ViewPortEntry
    {
        char *refname = NULL;
        ViewSurface surf = ViewSurface(DRAWTEX_SCENE);
        int lastupdate = 0, lastrender = 0, width = 0, height = 0, uprate = 0;
        bool ready = false;

        ViewPortEntry(const char *n) : refname(newstring(n)) {}
        ~ViewPortEntry() { surf.destroy(); DELETEA(refname); }
    };

    vector<ViewPortEntry *> viewports;

    ViewPortEntry *findviewport(const char *refname)
    {
        loopv(viewports) if(!strcmp(viewports[i]->refname, refname)) return viewports[i];
        return NULL;
    }

    ViewPortEntry *getviewport(const char *refname)
    {
        ViewPortEntry *vp = findviewport(refname);
        if(vp) return vp;
        vp = new ViewPortEntry(refname);
        viewports.add(vp);
        return vp;
    }

    static inline bool vpsort(ViewPortEntry *a, ViewPortEntry *b)
    {
        if(a->lastrender < b->lastrender) return true;
        if(a->lastrender > b->lastrender) return false;
        return false;
    }

    int processviewports()
    {
        if(viewports.empty() || hasnoview()) return 0;

        if(viewportlimit) viewports.sort(vpsort);

        static int lastframe = 0;
        int rendered = 0, processed = 0;

        loopv(viewports)
        {
            ViewPortEntry *vp = viewports[i];

            if(lastframe && vp->lastupdate < lastframe)
            {
                viewports.removeobj(vp);
                delete vp;
                i--;
                continue;
            }

            if(vp->ready)
            {
                if(!vp->uprate)
                {   // zero uprate signals not to render more than once
                    vp->lastrender = uiclockticks;
                    continue;
                }
                if(uiclockticks - vp->lastrender < max(vp->uprate, viewportuprate)) continue;
            }

            int w = vp->width, h = vp->height;
            if(w > viewportsize || h > viewportsize)
            {   // keep the aspect when limiting the size, the image is stretched over the element
                float scale = viewportsize / float(max(w, h));
                w = max(int(w * scale), 1);
                h = max(int(h * scale), 1);
            }

            vp->ready = vp->surf.render(w, h);
            processed++;

            if(vp->ready)
            {
                vp->lastrender = uiclockticks;
                if(++rendered >= viewportlimit) break;
            }
        }

        lastframe = uiclockticks;

        return processed;
    }

    struct ViewPort : Target
    {
        char *refname = NULL;
        int uprate = 0, width = 0, height = 0;
        vec worldpos = vec(0, 0, 0);
        float yaw = 0.0f, pitch = 0.0f, roll = 0.0f, fov = 90.0f, ratio = 0.0f, nearpoint = 0.54f, farscale = 1.0f;
        ViewPortEntry *vp = NULL;

        ViewPort() : refname(NULL) {}
        ~ViewPort() { DELETEA(refname); }

        void setup(const char *_refname, float _x, float _y, float _z, float _yaw, float _pitch, float minw_ = 0, float minh_ = 0, const Color &color_ = Color(colourwhite))
        {
            Target::setup(minw_, minh_, color_);
            SETSTR(refname, _refname);
            worldpos = vec(_x, _y, _z);
            yaw = _yaw;
            pitch = _pitch;
            vp = NULL;
        }

        static const char *typestr() { return "#ViewPort"; }
        const char *gettype() const { return typestr(); }
        bool isviewport() const { return true; }

        void init()
        {
            if(!refname || !*refname)
            {
                vp = NULL;
                return;
            }

            vp = getviewport(refname);
            if(!vp) return;

            vp->uprate = uprate;
            vp->width = width > 0 ? width : viewportsize;
            vp->height = height > 0 ? height : viewportsize;
            vp->lastupdate = uiclockticks;
            vp->surf.worldpos = worldpos;
            vp->surf.yaw = yaw;
            vp->surf.pitch = pitch;
            vp->surf.roll = roll;
            vp->surf.fov = fov;
            vp->surf.ratio = ratio;
            vp->surf.nearpoint = nearpoint;
            vp->surf.farscale = farscale;
        }

        void startdraw()
        {
            (!vp || !vp->ready ? hudshader : hudrectshader)->set();
            gle::defvertex(2);
            gle::deftexcoord0();
        }

        void draw(float sx, float sy)
        {
            setupdraw(CHANGE_SHADER);

            colors[0].init();
            if(!vp || !vp->ready)
            {
                settexture(notexture);

                gle::begin(GL_TRIANGLE_STRIP);
                gle::attribf(sx+(w*getcoord(FC_TL, 0)), sy+(h*getcoord(FC_TL, 1))); gle::attribf(0, 0);
                gle::attribf(sx+(w*getcoord(FC_TR, 0)), sy+(h*getcoord(FC_TR, 1))); gle::attribf(1, 0);
                gle::attribf(sx+(w*getcoord(FC_BL, 0)), sy+(h*getcoord(FC_BL, 1))); gle::attribf(0, 1);
                gle::attribf(sx+(w*getcoord(FC_BR, 0)), sy+(h*getcoord(FC_BR, 1))); gle::attribf(1, 1);
                gle::end();
            }
            else
            {
                vp->surf.bindtex();

                gle::begin(GL_TRIANGLE_STRIP);
                gle::attribf(sx+(w*getcoord(FC_TL, 0)), sy+(h*getcoord(FC_TL, 1))); gle::attribf(0, vp->surf.buffers[0]->height);
                gle::attribf(sx+(w*getcoord(FC_TR, 0)), sy+(h*getcoord(FC_TR, 1))); gle::attribf(vp->surf.buffers[0]->width, vp->surf.buffers[0]->height);
                gle::attribf(sx+(w*getcoord(FC_BL, 0)), sy+(h*getcoord(FC_BL, 1))); gle::attribf(0, 0);
                gle::attribf(sx+(w*getcoord(FC_BR, 0)), sy+(h*getcoord(FC_BR, 1))); gle::attribf(vp->surf.buffers[0]->width, 0);
                gle::end();
            }

            Object::draw(sx, sy);
        }
    };

    ICOMMAND(IDF_SAFE, uiviewport, "sfffffffe", (char *s, float *x, float *y, float *z, float *yaw, float *pitch, float *minw, float *minh, uint *children), \
        BUILD(ViewPort, o, o->setup(s, *x, *y, *z, *yaw, *pitch, *minw*uiscale, *minh*uiscale), children));

    UICMD(ViewPort, viewport, pos, "fff", (float *x, float *y, float *z), o->worldpos = vec(*x, *y, *z));
    UIARGT(ViewPort, viewport, yaw, "f", float, 0.0f, 360.0f);
    UIARGT(ViewPort, viewport, pitch, "f", float, -89.9f, 89.9f);
    UIARGT(ViewPort, viewport, roll, "f", float, -180.0f, 180.0f);
    UIARGT(ViewPort, viewport, fov, "f", float, 10.0f, 180.0f);
    UIARGT(ViewPort, viewport, ratio, "f", float, FVAR_NONZERO, FVAR_MAX);
    UIARGT(ViewPort, viewport, nearpoint, "f", float, 0.0f, 1.0f);
    UIARGT(ViewPort, viewport, farscale, "f", float, FVAR_NONZERO, FVAR_MAX);
    UIARGT(ViewPort, viewport, uprate, "i", int, 0, VAR_MAX);
    UIARGT(ViewPort, viewport, width, "i", int, 2, VAR_MAX);
    UIARGT(ViewPort, viewport, height, "i", int, 2, VAR_MAX);

    #define IMAGE_OUTLINESOFT 0.03f // half the blend across an outline's edges, in a distance field's units

    struct Image : Target
    {
        static Texture *lasttex;
        static Color lastcolor;
        static GLenum lastmode;
        static float lastoutline; // -3 = unknown, -2 = no outline, -1 = the soft default, otherwise the band's width
        static Color lastoutlinecolour;
        static bool laststreak;

        enum { CO_TL = 0, CO_TR, CO_TC, CO_BL, CO_BR, CO_BC, CO_ML, CO_MR, CO_MC, CO_MAX };

        Texture *tex;
        bool alphatarget, outline, aspect;
        int shadowtype;
        float shadowsize, outlinesize;
        Color shadowcolor, outlinecolour;
        // a line of light sweeping across an outlined image from left to right on screen, as a streak sweeps across a model
        Color streakcolour;
        float streakprogress, streakbright, streaksharp, streakglow, streakx, streakw;
        float outlinepad; // drawn this much bigger, when it's an outline copy with room around the image it stands for

        void setup(Texture *tex_, const Color &color_, bool alphatarget_ = false, float minw_ = 0, float minh_ = 0, bool outline_ = false, float shadowsize_ = 0.f, bool aspect_ = false)
        {
            Target::setup(minw_, minh_, color_);
            tex = tex_;
            alphatarget = alphatarget_;
            outline = outline_;
            outlinesize = -1;
            outlinecolour = Color(0, 0, 0, 255);
            streakcolour = Color(255, 255, 255, 255);
            streakprogress = streakbright = streakx = streakw = 0;
            streaksharp = 4;
            streakglow = 0.5f;
            outlinepad = 1;
            shadowsize = shadowsize_;
            shadowcolor = Color(0, 0, 0, 255);
            shadowtype = 0;
            aspect = aspect_;
        }

        void setup(Texture *tex_, const Color &color_, const Color &color2_, bool alphatarget_ = false, float minw_ = 0, float minh_ = 0, int dir_ = -1, bool outline_ = false, float shadowsize_ = 0.f, bool aspect_ = false)
        {
            Target::setup(minw_, minh_, color_, -1, dir_);
            colors.add(color2_); // gradient version
            tex = tex_;
            alphatarget = alphatarget_;
            outline = outline_;
            outlinesize = -1;
            outlinecolour = Color(0, 0, 0, 255);
            streakcolour = Color(255, 255, 255, 255);
            streakprogress = streakbright = streakx = streakw = 0;
            streaksharp = 4;
            streakglow = 0.5f;
            outlinepad = 1;
            shadowsize = shadowsize_;
            shadowcolor = Color(0, 0, 0, 255);
            shadowtype = 0;
            aspect = aspect_;
        }

        static const char *typestr() { return "#Image"; }
        const char *gettype() const { return typestr(); }
        bool isimage() const { return true; }

        void layout()
        {
            Object::layout();

            float mw = minw, mh = minh;
            if(aspect && tex && (mw > 0 || mh > 0))
            {
                if(mw <= 0) mw = mh * (tex->w / float(tex->h));
                else if(mh <= 0) mh = mw * (tex->h / float(tex->w));
            }

            w = max(w, mw);
            h = max(h, mh);
        }

        bool target(float cx, float cy)
        {
            return !alphatarget || !(tex->type&Texture::ALPHA) || checkalphamask(tex, cx/w, cy/h);
        }

        void startdraw()
        {
            lasttex = NULL;
            lastcolor = Color(0, 0, 0, 0);
            lastmode = GL_POINTS; // force mode change in bindtex
            lastoutline = -3; // force shader change in bindtex
            laststreak = false;
        }

        void enddraw()
        {
            gle::end();
        }

        // a composite is drawn once, so it's the composite that fades in and not what's in it
        float fadein() const { return surfacetype == SURFACE_COMPOSITE ? 1.f : texturefade(tex); }

        void bindtex(GLenum mode = GL_QUADS, int colstart = 0, bool forced = false, bool oline = false)
        {
            setupdraw(CHANGE_SHADER);

            // images with and without outlines, and with different widths, can follow each other, so each change flushes
            float wantoutline = oline ? outlinesize : -2;
            bool wantstreak = oline && streakbright > 0 && streakw > 0;
            if(wantoutline != lastoutline || (wantoutline >= -1 && outlinecolour != lastoutlinecolour) || wantstreak || (oline && laststreak))
            {
                if(lastmode != GL_POINTS)
                {
                    gle::end();
                    lastmode = GL_POINTS;
                }
                if(wantoutline < -1) hudshader->set();
                else
                {
                    hudoutlineshader->set();
                    LOCALPARAMF(hudoutlinecolour, outlinecolour.val.r/255.f, outlinecolour.val.g/255.f, outlinecolour.val.b/255.f);
                    // a set width draws a crisp dark band that wide outside the distance field's edge
                    if(wantoutline >= 0) LOCALPARAMF(textparams, 0.5f - wantoutline - IMAGE_OUTLINESOFT, 0.5f - wantoutline + IMAGE_OUTLINESOFT, 0.5f - IMAGE_OUTLINESOFT, 0.5f + IMAGE_OUTLINESOFT);
                    else LOCALPARAMF(textparams, 0.15f, 0.35f, 0.35f, 0.55f);
                    // each streaking image sets its own, which the next one without clears
                    float bright = wantstreak ? streakbright : 0.f;
                    LOCALPARAMF(hudstreakcolour, streakcolour.val.r/255.f*bright, streakcolour.val.g/255.f*bright, streakcolour.val.b/255.f*bright, streakprogress);
                    LOCALPARAMF(hudstreakshape, streaksharp, streakglow, streakx, wantstreak ? 1.f/streakw : 0.f);
                }
                lastoutline = wantoutline;
                lastoutlinecolour = outlinecolour;
                laststreak = wantstreak;
            }

            int col = clamp(colstart, -1, colors.length()-1);
            Color c = colors.inrange(col) ? colors[col] : colors[0];
            if(col < 0) switch(shadowtype)
            {
                case 1: c.combine(shadowcolor); break;
                case 2: c.scale(shadowcolor); break;
                case 0: default: c = shadowcolor; break;
            }
            c.val.a = uchar(c.val.a*fadein());
            if(forced || lastmode != mode)
            {
                if(lastmode != GL_POINTS) gle::end();
                gle::defvertex(2);
                gle::deftexcoord0();
                if(mode == GL_TRIANGLE_STRIP) Color::def(); // gradient
                gle::begin(mode);
                lastmode = mode;
                goto changetex;
            }
            if(lasttex != tex)
            {
                gle::end();
            changetex:
                lasttex = tex;
                settexture(tex);
                goto changecolor;
            }
            if(lastcolor != c)
            {
                gle::end();
            changecolor:
                switch(mode)
                {
                    case GL_TRIANGLE_STRIP:
                        lastcolor = Color(0, 0, 0, 0);
                    case GL_QUADS:
                        lastcolor = c;
                        c.init();
                        break;
                }
            }
        }

        bool drawmapped(float sx, float sy, vec2 coordmap[FC_MAX], vec2 tcoordmap[FC_MAX], int colstart = 0, int colcount = 0, bool forced = false, bool shading = false)
        {
            int cols = clamp(colcount ? colcount : colors.length()-colstart, 0, colors.length());
            if(!shading && cols >= 2)
            {
                bindtex(GL_TRIANGLE_STRIP, colstart, forced, !shading && outline);
                float fade = fadein();
                float vr = 1/float(cols-1), vcx1 = 0, vcx2 = 0, vcy1 = 0, vcy2 = 0,
                    vw1 = coordmap[FC_TR][0]-coordmap[FC_TL][0], vx1 = coordmap[FC_TL][0],
                    vw2 = coordmap[FC_BR][0]-coordmap[FC_BL][0], vx2 = coordmap[FC_BL][0],
                    vdw1 = coordmap[FC_BL][0]-coordmap[FC_TL][0], vdw2 = coordmap[FC_BR][0]-coordmap[FC_TR][0],
                    vh1 = coordmap[FC_BL][1]-coordmap[FC_TL][1], vy1 = coordmap[FC_TL][1],
                    vh2 = coordmap[FC_BR][1]-coordmap[FC_TR][1], vy2 = coordmap[FC_TR][1],
                    vdh1 = coordmap[FC_TR][1]-coordmap[FC_TL][1], vdh2 = coordmap[FC_BR][1]-coordmap[FC_BL][1],
                    tcx1 = 0, tcx2 = 0, tcy1 = 0, tcy2 = 0,
                    tw1 = tcoordmap[FC_TR][0]-tcoordmap[FC_TL][0], tx1 = tcoordmap[FC_TL][0],
                    tw2 = tcoordmap[FC_BR][0]-tcoordmap[FC_BL][0], tx2 = tcoordmap[FC_BL][0],
                    tdw1 = tcoordmap[FC_BL][0]-tcoordmap[FC_TL][0], tdw2 = tcoordmap[FC_BR][0]-tcoordmap[FC_TR][0],
                    th1 = tcoordmap[FC_BL][1]-tcoordmap[FC_TL][1], ty1 = tcoordmap[FC_TL][1],
                    th2 = tcoordmap[FC_BR][1]-tcoordmap[FC_TR][1], ty2 = tcoordmap[FC_TR][1],
                    tdh1 = tcoordmap[FC_TR][1]-tcoordmap[FC_TL][1], tdh2 = tcoordmap[FC_BR][1]-tcoordmap[FC_BL][1];
                loopi(cols-1)
                {
                    int color1 = i + colstart, color2 = (color1 + 1) % cols; // wrap around
                    switch(dir)
                    {
                        case HORIZONTAL:
                        {
                            gle::attribf(sx+vx1+vcx1, sy+vy1+vcy1); gle::attribf(tx1+tcx1, ty1+tcy1); colors[color1].attrib(1, fade); // 0
                            gle::attribf(sx+vx1+vcx1+(vw1*vr), sy+vy1+vcy1+(vdh1*vr)); gle::attribf(tx1+tcx1+(tw1*vr), ty1+tcy1+(tdh1*vr)); colors[color2].attrib(1, fade); // 1
                            gle::attribf(sx+vx2+vcx2, sy+vy1+vcy2+vh1); gle::attribf(tx2+tcx2, ty1+tcy2+th1); colors[color1].attrib(1, fade); // 3
                            gle::attribf(sx+vx2+vcx2+(vw2*vr), sy+vy1+vcy2+vh1+(vdh2*vr)); gle::attribf(tx2+tcx2+(tw2*vr), ty1+tcy2+th1+(tdh2*vr)); colors[color2].attrib(1, fade); // 2
                            vcx1 += vw1*vr;
                            vcx2 += vw2*vr;
                            vcy1 += vdh1*vr;
                            vcy2 += vdh2*vr;
                            tcx1 += tw1*vr;
                            tcx2 += tw2*vr;
                            tcy1 += tdh1*vr;
                            tcy2 += tdh2*vr;
                            break;
                        }
                        case VERTICAL:
                        {
                            gle::attribf(sx+vx1+vcx2+vw1, sy+vy2+vcy2); gle::attribf(tx1+tcx2+tw1, ty2+tcy2); colors[color1].attrib(1, fade); // 1
                            gle::attribf(sx+vx1+vcx2+vw1+(vdw2*vr), sy+vy2+vcy2+(vh2*vr)); gle::attribf(tx1+tcx2+tw1+(tdw2*vr), ty2+tcy2+(th2*vr)); colors[color2].attrib(1, fade); // 2
                            gle::attribf(sx+vx1+vcx1, sy+vy1+vcy1); gle::attribf(tx1+tcx1, ty1+tcy1); colors[color1].attrib(1, fade); // 0
                            gle::attribf(sx+vx1+vcx1+(vdw1*vr), sy+vy1+vcy1+(vh1*vr)); gle::attribf(tx1+tcx1+(tdw1*vr), ty1+tcy1+(th1*vr)); colors[color2].attrib(1, fade); // 3
                            vcy1 += vh1*vr;
                            vcy2 += vh2*vr;
                            vcx1 += vdw1*vr;
                            vcx2 += vdw2*vr;
                            tcy1 += th1*vr;
                            tcy2 += th2*vr;
                            tcx1 += tdw1*vr;
                            tcx2 += tdw2*vr;
                            break;
                        }
                    }
                    lastcolor = colors[color2];
                }
            }
            else
            {
                bindtex(GL_QUADS, colstart, forced, !shading && outline);
                gle::attribf(sx+coordmap[FC_TL][0], sy+coordmap[FC_TL][1]); gle::attribf(tcoordmap[FC_TL][0], tcoordmap[FC_TL][1]); // 0
                gle::attribf(sx+coordmap[FC_TR][0], sy+coordmap[FC_TR][1]); gle::attribf(tcoordmap[FC_TR][0], tcoordmap[FC_TR][1]); // 1
                gle::attribf(sx+coordmap[FC_BR][0], sy+coordmap[FC_BR][1]); gle::attribf(tcoordmap[FC_BR][0], tcoordmap[FC_BR][1]); // 2
                gle::attribf(sx+coordmap[FC_BL][0], sy+coordmap[FC_BL][1]); gle::attribf(tcoordmap[FC_BL][0], tcoordmap[FC_BL][1]); // 3
            }
            return false;
        }

        void draw(float sx, float sy)
        {
            if(tex == notexture || texturepending(tex)) { Object::draw(sx, sy); return; }

            streakx = sx + w*0.5f*(1 - outlinepad);
            streakw = w*outlinepad;
            float gs = fabs(shadowsize), gw = max(w-(shadowsize != 0 ? float(gs) : 0.f), 0.f), gh = max(h-(shadowsize != 0 ? float(gs) : 0.f), 0.f);
            loopk(shadowsize != 0 ? 2 : 1)
            {
                bool shading = shadowsize != 0 && !k;
                float gx = sx, gy = sy;
                if((shadowsize > 0 && !k) || (shadowsize < 0 && k))
                {
                    gx += gs;
                    gy += gs;
                }
                vec2 coordmap[FC_MAX], tcoordmap[FC_MAX];
                loopi(FC_MAX) loopj(2)
                {
                    float size = j ? gh : gw;
                    // an outline copy spreads out around the middle, so the image inside it keeps its place and size
                    coordmap[i][j] = (getcoord(i, j) - 0.5f)*size*outlinepad + size*0.5f;
                    tcoordmap[i][j] = defcoords[i][j];
                }
                drawmapped(gx, gy, coordmap, tcoordmap, shading ? -1 : 0, 0, false, shading);
            }

            Object::draw(sx, sy);
        }
    };

    Texture *Image::lasttex = NULL;
    float Image::lastoutline = -3;
    Color Image::lastoutlinecolour(0, 0, 0);
    bool Image::laststreak = false;
    Color Image::lastcolor(255, 255, 255);
    GLenum Image::lastmode = GL_POINTS; // something we don't use

    #define UIIMGCMDS(name, value) \
        ICOMMAND(IDF_SAFE, uiimage##name, "siiffe", (char *texname, int *c, int *a, float *minw, float *minh, uint *children), \
            BUILD(Image, o, o->setup(textureload(texname, value, true, false, texgc), Color(*c), *a!=0, *minw*uiscale, *minh*uiscale), children)); \
        ICOMMAND(IDF_SAFE, uiimagevgradient##name, "siiiffe", (char *texname, int *c, int *c2, int *a, float *minw, float *minh, uint *children), \
            BUILD(Image, o, o->setup(textureload(texname, value, true, false, texgc), Color(*c), Color(*c2), *a!=0, *minw*uiscale, *minh*uiscale), children)); \
        ICOMMAND(IDF_SAFE, uiimagehgradient##name, "siiiffe", (char *texname, int *c, int *c2, int *a, float *minw, float *minh, uint *children), \
            BUILD(Image, o, o->setup(textureload(texname, value, true, false, texgc), Color(*c), Color(*c2), *a!=0, *minw*uiscale, *minh*uiscale, Image::HORIZONTAL), children)); \
        UICMDT(Image, image, tex##name, "s", (char *texname), if(texname && *texname) o->tex = textureload(texname, value, true, false, texgc)); \
        UICMDT(Image, image, alttex##name, "s", (char *texname), if(texname && *texname && o->tex == notexture) o->tex = textureload(texname, value, true, false, texgc));

    UIIMGCMDS(, 3);
    UIIMGCMDS(clamped, 0x7000);
    UIARGTB(Image, image, alphatarget);
    UIARGTB(Image, image, outline);
    UIARGT(Image, image, outlinesize, "f", float, -1.0f, 0.45f); // the dark band's width in a distance field's units, crisp from 0 = no band, -1 = the soft default
    UICMDT(Image, image, outlinecolour, "i", (int *c), o->outlinecolour = Color(*c)); // the outline's colour, black by default
    // a plain image or radar blip with an outline copy swaps to it and is outlined, 1:the outline's width, as uiimageoutlinesize;
    // run on everything in a panel with uipropagate, leaving alone images with no copy and any already outlined
    UICMDT(Image, image, outlineauto, "f", (float *size),
    {
        // RadarBlip is defined further on, so it is matched by its name
        if(o->outline || (o->gettype() != Image::typestr() && strcmp(o->gettype(), "#RadarBlip"))) return;
        Texture *t = outlinetexture(o->tex);
        if(!t) return;
        o->tex = t;
        o->outline = true;
        o->outlinesize = clamp(*size, -1.0f, 0.45f);
        o->outlinepad = OUTLINECOPY_PAD;
        o->shadowsize = 0; // the outline stands in for the shadow
    });
    // a streak across an outlined image, 1:colour 2:how far across it has swept, from 0 to 1 3:strength, 0 = none 4:how thin it is 5:how far it brightens to white
    UICMDT(Image, image, streak, "iffff", (int *c, float *progress, float *bright, float *sharp, float *glow),
    {
        o->streakcolour = Color(*c);
        o->streakprogress = clamp(*progress, 0.f, 1.f);
        o->streakbright = clamp(*bright, 0.f, 4.f);
        o->streaksharp = clamp(*sharp, 0.5f, 64.f);
        o->streakglow = clamp(*glow, 0.f, 1.f);
    });
    UIARGTB(Image, image, aspect);
    UICMDT(Image, image, shadow, "fii", (float *s, int *c, int *t),
    {
        o->shadowsize = clamp(*s, FVAR_MIN, FVAR_MAX);
        o->shadowcolor = Color(*c);
        o->shadowtype = *t;
    });
    UIARGT(Image, image, shadowsize, "f", float, FVAR_MIN, FVAR_MAX);
    UICMDT(Image, image, shadowcolour, "i", (int *c), o->shadowcolor = Color(*c));
    UICMDT(Image, image, shadowtype, "i", (int *t), o->shadowtype = *t);

    struct CroppedImage : Image
    {
        float cropx, cropy, cropw, croph;

        void setup(Texture *tex_, const Color &color_, bool alphatarget_ = false, float minw_ = 0, float minh_ = 0, float cropx_ = 0, float cropy_ = 0, float cropw_ = 1, float croph_ = 1, bool outline_ = false, float shadowsize_ = 0.f)
        {
            Image::setup(tex_, color_, alphatarget_, minw_, minh_, outline_, shadowsize_);
            cropx = cropx_;
            cropy = cropy_;
            cropw = cropw_;
            croph = croph_;
        }

        static const char *typestr() { return "#CroppedImage"; }
        const char *gettype() const { return typestr(); }

        bool target(float cx, float cy)
        {
            return !alphatarget || !(tex->type&Texture::ALPHA) || checkalphamask(tex, cropx + cx/w*cropw, cropy + cy/h*croph);
        }

        void draw(float sx, float sy)
        {
            if(tex == notexture || texturepending(tex)) { Object::draw(sx, sy); return; }

            streakx = sx;
            streakw = w;
            float gs = fabs(shadowsize), gw = max(w-(shadowsize != 0 ? float(gs) : 0.f), 0.f), gh = max(h-(shadowsize != 0 ? float(gs) : 0.f), 0.f);
            loopk(shadowsize != 0 ? 2 : 1)
            {
                bool shading = shadowsize != 0 && !k;
                float gx = sx, gy = sy;
                if((shadowsize > 0 && !k) || (shadowsize < 0 && k))
                {
                    gx += gs;
                    gy += gs;
                }
                float texmap[FC_MAX][2] = { { cropx, cropy }, { cropx+cropw, cropy }, { cropx+cropw, cropy+croph }, { cropx, cropy+croph } };
                vec2 coordmap[FC_MAX], tcoordmap[FC_MAX];
                loopi(FC_MAX) loopj(2)
                {
                    coordmap[i][j] = getcoord(i, j)*(j ? gh : gw);
                    tcoordmap[i][j] = texmap[i][j];
                }
                drawmapped(gx, gy, coordmap, tcoordmap, shading ? -1 : 0, 0, false, shading);
            }

            Object::draw(sx, sy);
        }
    };

    static inline float parsepixeloffset(const tagval *t, int size)
    {
        switch(t->type)
        {
            case VAL_INT: return t->i;
            case VAL_FLOAT: return t->f;
            case VAL_NULL: return 0;
            default:
            {
                const char *s = t->getstr();
                char *end;
                float val = strtod(s, &end);
                return *end == 'p' ? val/size : val;
            }
        }
    }

    #define UICIMGCMDS(name, value) \
        ICOMMAND(IDF_SAFE, uicroppedimage##name, "siifftttte", (char *texname, int *c, int *a, float *minw, float *minh, tagval *cropx, tagval *cropy, tagval *cropw, tagval *croph, uint *children), \
            BUILD(CroppedImage, o, { \
                Texture *tex = textureload(texname, value, true, false, texgc); \
                o->setup(tex, Color(*c), *a!=0, *minw*uiscale, *minh*uiscale, \
                    parsepixeloffset(cropx, tex->xs), parsepixeloffset(cropy, tex->ys), \
                    parsepixeloffset(cropw, tex->xs), parsepixeloffset(croph, tex->ys)); \
            }, children));

    UICIMGCMDS(, 3);
    UICIMGCMDS(clamped, 0x7000);
    UIARG(CroppedImage, image, cropx, "f", float, 0.f, 1.f);
    UIARG(CroppedImage, image, cropy, "f", float, 0.f, 1.f);
    UIARG(CroppedImage, image, cropw, "f", float, 0.f, 1.f);
    UIARG(CroppedImage, image, croph, "f", float, 0.f, 1.f);

    struct StretchedImage : Image
    {
        static const char *typestr() { return "#StretchedImage"; }
        const char *gettype() const { return typestr(); }

        bool target(float cx, float cy)
        {
            if(!alphatarget || !(tex->type&Texture::ALPHA)) return true;

            float mx, my;
            if(w <= minw) mx = cx/w;
            else if(cx < minw/2) mx = cx/minw;
            else if(cx >= w - minw/2) mx = 1 - (w - cx) / minw;
            else mx = 0.5f;
            if(h <= minh) my = cy/h;
            else if(cy < minh/2) my = cy/minh;
            else if(cy >= h - minh/2) my = 1 - (h - cy) / minh;
            else my = 0.5f;

            return checkalphamask(tex, mx, my);
        }

        void draw(float sx, float sy)
        {
            if(tex == notexture || texturepending(tex)) { Object::draw(sx, sy); return; }

            streakx = sx;
            streakw = w;
            float gs = fabs(shadowsize), gw = max(w-(shadowsize != 0 ? float(gs) : 0.f), 0.f), gh = max(h-(shadowsize != 0 ? float(gs) : 0.f), 0.f);
            loopk(shadowsize != 0 ? 2 : 1)
            {
                bool shading = shadowsize != 0 && !k;
                float gx = sx, gy = sy;
                if((shadowsize > 0 && !k) || (shadowsize < 0 && k))
                {
                    gx += gs;
                    gy += gs;
                }
                bindtex(GL_QUADS, shading ? -1 : 0, false, !shading && outline);

                float splitw = (minw ? min(minw, gw) : gw) / 2,
                    splith = (minh ? min(minh, gh) : gh) / 2,
                    vy = gy, ty = 0;
                loopi(3)
                {
                    float vh = 0, th = 0;
                    switch(i)
                    {
                        case 0: if(splith < gh - splith) { vh = splith; th = 0.5f; } else { vh = gh; th = 1; } break;
                        case 1: vh = gh - 2*splith; th = 0; break;
                        case 2: vh = splith; th = 0.5f; break;
                    }
                    float vx = gx, tx = 0;
                    loopj(3)
                    {
                        float vw = 0, tw = 0;
                        switch(j)
                        {
                            case 0: if(splitw < gw - splitw) { vw = splitw; tw = 0.5f; } else { vw = gw; tw = 1; } break;
                            case 1: vw = gw - 2*splitw; tw = 0; break;
                            case 2: vw = splitw; tw = 0.5f; break;
                        }
                        quads(vx, vy, vw, vh, tx, ty, tw, th);
                        vx += vw;
                        tx += tw;
                        if(tx >= 1) break;
                    }
                    vy += vh;
                    ty += th;
                    if(ty >= 1) break;
                }
            }

            Object::draw(sx, sy);
        }
    };

    #define UISIMGCMDS(name, value) \
        ICOMMAND(IDF_SAFE, uistretchedimage##name, "siiffe", (char *texname, int *c, int *a, float *minw, float *minh, uint *children), \
            BUILD(StretchedImage, o, o->setup(textureload(texname, value, true, false, texgc), Color(*c), *a!=0, *minw*uiscale, *minh*uiscale), children));

    UISIMGCMDS(, 3);
    UISIMGCMDS(clamped, 0x7000);

    struct BorderedImage : Image
    {
        float texborder, screenborder;

        void setup(Texture *tex_, const Color &color_, bool alphatarget_ = false, float texborder_ = 0, float screenborder_ = 0, float minw_ = 0, float minh_ = 0, bool outline_ = false, float shadowsize_ = 0.f)
        {
            Image::setup(tex_, color_, alphatarget_, minw_, minh_, outline_, shadowsize_);
            texborder = texborder_;
            screenborder = screenborder_;
        }

        static const char *typestr() { return "#BorderedImage"; }
        const char *gettype() const { return typestr(); }

        bool target(float cx, float cy)
        {
            if(!alphatarget || !(tex->type&Texture::ALPHA)) return true;

            float mx, my;
            if(cx < screenborder) mx = cx/screenborder*texborder;
            else if(cx >= w - screenborder) mx = 1-texborder + (cx - (w - screenborder))/screenborder*texborder;
            else mx = texborder + (cx - screenborder)/(w - 2*screenborder)*(1 - 2*texborder);
            if(cy < screenborder) my = cy/screenborder*texborder;
            else if(cy >= h - screenborder) my = 1-texborder + (cy - (h - screenborder))/screenborder*texborder;
            else my = texborder + (cy - screenborder)/(h - 2*screenborder)*(1 - 2*texborder);

            return checkalphamask(tex, mx, my);
        }

        void draw(float sx, float sy)
        {
            if(tex == notexture || texturepending(tex)) { Object::draw(sx, sy); return; }

            streakx = sx;
            streakw = w;
            float gs = fabs(shadowsize), gw = max(w-(shadowsize != 0 ? float(gs) : 0.f), 0.f), gh = max(h-(shadowsize != 0 ? float(gs) : 0.f), 0.f);
            loopk(shadowsize != 0 ? 2 : 1)
            {
                bool shading = shadowsize != 0 && !k;
                float gx = sx, gy = sy;
                if((shadowsize > 0 && !k) || (shadowsize < 0 && k))
                {
                    gx += gs;
                    gy += gs;
                }
                vec2 outline[FC_MAX], projdir[2], coordmap[CO_MAX][FC_MAX], tcoordmap[CO_MAX][FC_MAX];
                loopi(FC_MAX) loopj(2) outline[i][j] = getcoord(i, j)*(j ? gh : gw);

                // top left
                projdir[0] = vec2(outline[1]).sub(outline[0]).normalize();
                projdir[1] = vec2(outline[3]).sub(outline[0]).normalize();
                coordmap[CO_TL][FC_TL] = outline[0];
                coordmap[CO_TL][FC_TR] = vec2(coordmap[CO_TL][FC_TL]).add(vec2(projdir[0]).mul(screenborder));
                coordmap[CO_TL][FC_BL] = vec2(coordmap[CO_TL][FC_TL]).add(vec2(projdir[1]).mul(screenborder));
                coordmap[CO_TL][FC_BR] = vec2(coordmap[CO_TL][FC_BL]).add(vec2(projdir[0]).mul(screenborder));
                tcoordmap[CO_TL][FC_TL] = vec2(0, 0);
                tcoordmap[CO_TL][FC_TR] = vec2(texborder, 0);
                tcoordmap[CO_TL][FC_BR] = vec2(texborder, texborder);
                tcoordmap[CO_TL][FC_BL] = vec2(0, texborder);

                // top right
                projdir[0] = vec2(outline[0]).sub(outline[1]).normalize();
                projdir[1] = vec2(outline[2]).sub(outline[1]).normalize();
                coordmap[CO_TR][FC_TR] = outline[1];
                coordmap[CO_TR][FC_TL] = vec2(coordmap[CO_TR][FC_TR]).add(vec2(projdir[0]).mul(screenborder));
                coordmap[CO_TR][FC_BR] = vec2(coordmap[CO_TR][FC_TR]).add(vec2(projdir[1]).mul(screenborder));
                coordmap[CO_TR][FC_BL] = vec2(coordmap[CO_TR][FC_BR]).add(vec2(projdir[0]).mul(screenborder));
                tcoordmap[CO_TR][FC_TL] = vec2(1-texborder, 0);
                tcoordmap[CO_TR][FC_TR] = vec2(1, 0);
                tcoordmap[CO_TR][FC_BR] = vec2(1, texborder);
                tcoordmap[CO_TR][FC_BL] = vec2(1-texborder, texborder);

                // top center
                coordmap[CO_TC][FC_TL] = coordmap[CO_TL][FC_TR];
                coordmap[CO_TC][FC_TR] = coordmap[CO_TR][FC_TL];
                coordmap[CO_TC][FC_BR] = coordmap[CO_TR][FC_BL];
                coordmap[CO_TC][FC_BL] = coordmap[CO_TL][FC_BR];
                tcoordmap[CO_TC][FC_TL] = vec2(texborder, 0);
                tcoordmap[CO_TC][FC_TR] = vec2(1-texborder, 0);
                tcoordmap[CO_TC][FC_BR] = vec2(1-texborder, texborder);
                tcoordmap[CO_TC][FC_BL] = vec2(texborder, texborder);

                // bottom left
                projdir[0] = vec2(outline[2]).sub(outline[3]).normalize();
                projdir[1] = vec2(outline[0]).sub(outline[3]).normalize();
                coordmap[CO_BL][FC_BL] = outline[3];
                coordmap[CO_BL][FC_TL] = vec2(coordmap[CO_BL][FC_BL]).add(vec2(projdir[1]).mul(screenborder));
                coordmap[CO_BL][FC_BR] = vec2(coordmap[CO_BL][FC_BL]).add(vec2(projdir[0]).mul(screenborder));
                coordmap[CO_BL][FC_TR] = vec2(coordmap[CO_BL][FC_BR]).add(vec2(projdir[1]).mul(screenborder));
                tcoordmap[CO_BL][FC_TL] = vec2(0, 1-texborder);
                tcoordmap[CO_BL][FC_TR] = vec2(texborder, 1-texborder);
                tcoordmap[CO_BL][FC_BR] = vec2(texborder, 1);
                tcoordmap[CO_BL][FC_BL] = vec2(0, 1);

                // bottom right
                projdir[0] = vec2(outline[3]).sub(outline[2]).normalize();
                projdir[1] = vec2(outline[1]).sub(outline[2]).normalize();
                coordmap[CO_BR][FC_BR] = outline[2];
                coordmap[CO_BR][FC_TR] = vec2(coordmap[CO_BR][FC_BR]).add(vec2(projdir[1]).mul(screenborder));
                coordmap[CO_BR][FC_BL] = vec2(coordmap[CO_BR][FC_BR]).add(vec2(projdir[0]).mul(screenborder));
                coordmap[CO_BR][FC_TL] = vec2(coordmap[CO_BR][FC_BL]).add(vec2(projdir[1]).mul(screenborder));
                tcoordmap[CO_BR][FC_TL] = vec2(1-texborder, 1-texborder);
                tcoordmap[CO_BR][FC_TR] = vec2(1, 1-texborder);
                tcoordmap[CO_BR][FC_BR] = vec2(1, 1);
                tcoordmap[CO_BR][FC_BL] = vec2(1-texborder, 1);

                // bottom center
                coordmap[CO_BC][FC_TL] = coordmap[CO_BL][FC_TR];
                coordmap[CO_BC][FC_TR] = coordmap[CO_BR][FC_TL];
                coordmap[CO_BC][FC_BR] = coordmap[CO_BR][FC_BL];
                coordmap[CO_BC][FC_BL] = coordmap[CO_BL][FC_BR];
                tcoordmap[CO_BC][FC_TL] = vec2(texborder, 1-texborder);
                tcoordmap[CO_BC][FC_TR] = vec2(1-texborder, 1-texborder);
                tcoordmap[CO_BC][FC_BR] = vec2(1-texborder, 1);
                tcoordmap[CO_BC][FC_BL] = vec2(texborder, 1);

                // middle left
                coordmap[CO_ML][FC_TL] = coordmap[CO_TL][FC_BL];
                coordmap[CO_ML][FC_TR] = coordmap[CO_TL][FC_BR];
                coordmap[CO_ML][FC_BR] = coordmap[CO_BL][FC_TR];
                coordmap[CO_ML][FC_BL] = coordmap[CO_BL][FC_TL];
                tcoordmap[CO_ML][FC_TL] = vec2(0, texborder);
                tcoordmap[CO_ML][FC_TR] = vec2(texborder, texborder);
                tcoordmap[CO_ML][FC_BR] = vec2(texborder, 1-texborder);
                tcoordmap[CO_ML][FC_BL] = vec2(0, 1-texborder);

                // middle right
                coordmap[CO_MR][FC_TL] = coordmap[CO_TR][FC_BL];
                coordmap[CO_MR][FC_TR] = coordmap[CO_TR][FC_BR];
                coordmap[CO_MR][FC_BR] = coordmap[CO_BR][FC_TR];
                coordmap[CO_MR][FC_BL] = coordmap[CO_BR][FC_TL];
                tcoordmap[CO_MR][FC_TL] = vec2(1-texborder, texborder);
                tcoordmap[CO_MR][FC_TR] = vec2(1, texborder);
                tcoordmap[CO_MR][FC_BR] = vec2(1, 1-texborder);
                tcoordmap[CO_MR][FC_BL] = vec2(1-texborder, 1-texborder);

                // middle center
                coordmap[CO_MC][FC_TL] = coordmap[CO_TL][FC_BR];
                coordmap[CO_MC][FC_TR] = coordmap[CO_TR][FC_BL];
                coordmap[CO_MC][FC_BR] = coordmap[CO_BR][FC_TL];
                coordmap[CO_MC][FC_BL] = coordmap[CO_BL][FC_TR];
                tcoordmap[CO_MC][FC_TL] = vec2(texborder, texborder);
                tcoordmap[CO_MC][FC_TR] = vec2(1-texborder, texborder);
                tcoordmap[CO_MC][FC_BR] = vec2(1-texborder, 1-texborder);
                tcoordmap[CO_MC][FC_BL] = vec2(1-texborder, texborder);

                if(!shading && colors.length() >= 2)
                {
                    static const int drawmap[2][CO_MAX] = {
                        { CO_TL, CO_ML, CO_BL, CO_TC, CO_MC, CO_BC, CO_TR, CO_MR, CO_BR }, // VERTICAL
                        { CO_TL, CO_TC, CO_TR, CO_ML, CO_MC, CO_MR, CO_BL, CO_BC, CO_BR }  // HORIZONTAL
                    };
                    loopi(3) loopj(3)
                    {
                        int index = (i*3)+j, target = drawmap[dir][index], colstart = 0, colcount = 0;
                        switch(j)
                        {
                            case 0: colstart = 0; colcount = 1; break;
                            case 1: colstart = 0; colcount = colors.length(); break;
                            case 2: colstart = colors.length()-1; colcount = 1; break;
                        }
                        drawmapped(gx, gy, coordmap[target], tcoordmap[target], colstart, colcount, j == 0);
                    }
                }
                else loopi(CO_MAX) drawmapped(gx, gy, coordmap[i], tcoordmap[i], shading ? -1 : 0, 0, false, shading);
            }
            Object::draw(sx, sy);
        }
    };

    #define UIBIMGCMDS(name, value) \
        ICOMMAND(IDF_SAFE, uiborderedimage##name, "siitfffe", (char *texname, int *c, int *a, tagval *texborder, float *screenborder, float *minw, float *minh, uint *children), \
            BUILD(BorderedImage, o, { \
                Texture *tex = textureload(texname, value, true, false, texgc); \
                o->setup(tex, Color(*c), *a!=0, \
                    parsepixeloffset(texborder, tex->xs), \
                    *screenborder*uiscale, *minw*uiscale, *minh*uiscale); \
            }, children));

    UIBIMGCMDS(, 3);
    UIBIMGCMDS(clamped, 0x7000);
    UIARG(BorderedImage, image, texborder, "f", float, 0.f, 1.f);
    UIARGSCALED(BorderedImage, image, screenborder, "f", float, 0.f, FVAR_MAX);

    struct TiledImage : Image
    {
        float tilew, tileh;

        void setup(Texture *tex_, const Color &color_, bool alphatarget_ = false, float minw_ = 0, float minh_ = 0, float tilew_ = 0, float tileh_ = 0, bool outline_ = false, float shadowsize_ = 0.f)
        {
            Image::setup(tex_, color_, alphatarget_, minw_, minh_, outline_, shadowsize_);
            tilew = tilew_;
            tileh = tileh_;
        }

        static const char *typestr() { return "#TiledImage"; }
        const char *gettype() const { return typestr(); }

        bool target(float cx, float cy)
        {
            if(!alphatarget || !(tex->type&Texture::ALPHA)) return true;
            return checkalphamask(tex, fmod(cx/tilew, 1), fmod(cy/tileh, 1));
        }

        void draw(float sx, float sy)
        {
            if(tex == notexture || texturepending(tex)) { Object::draw(sx, sy); return; }

            streakx = sx;
            streakw = w;
            float gs = fabs(shadowsize), gw = max(w-(shadowsize != 0 ? float(gs) : 0.f), 0.f), gh = max(h-(shadowsize != 0 ? float(gs) : 0.f), 0.f);
            loopk(shadowsize != 0 ? 2 : 1)
            {
                bool shading = shadowsize != 0 && !k;
                float gx = sx, gy = sy;
                if((shadowsize > 0 && !k) || (shadowsize < 0 && k))
                {
                    gx += gs;
                    gy += gs;
                }
                bindtex(GL_QUADS, shading ? -1 : 0, false, !shading && outline);
                if(tex->tclamp)
                {
                    for(float dy = 0; dy < gh; dy += tileh)
                    {
                        float dh = min(tileh, gh - dy);
                        for(float dx = 0; dx < gw; dx += tilew)
                        {
                            float dw = min(tilew, gw - dx);
                            quads(gx + dx, gy + dy, dw, dh, 0, 0, dw / tilew, dh / tileh);
                        }
                    }
                }
                else quads(gx, gy, gw, gh, 0, 0, w/tilew, h/tileh);
            }

            Object::draw(sx, sy);
        }
    };

    #define UITIMGCMDS(name, value) \
        ICOMMAND(IDF_SAFE, uitiledimage##name, "siiffffe", (char *texname, int *c, int *a, float *tilew, float *tileh, float *minw, float *minh, uint *children), \
            BUILD(TiledImage, o, o->setup(textureload(texname, value, true, false, texgc), Color(*c), *a!=0, *minw*uiscale, *minh*uiscale, *tilew <= 0 ? 1 : *tilew, *tileh <= 0 ? 1 : *tileh), children));

    UITIMGCMDS(, 3);
    UITIMGCMDS(clamped, 0x7000);
    UIARG(TiledImage, image, tilew, "f", float, FVAR_NONZERO, FVAR_MAX);
    UIARG(TiledImage, image, tileh, "f", float, FVAR_NONZERO, FVAR_MAX);

    struct Thumbnail : Target
    {
        static Color lastcolor;
        Texture *t;

        Thumbnail() : t(NULL) {}

        void setup(Texture *_t, float minw_ = 0, float minh_ = 0)
        {
            Target::setup(minw_, minh_, Color(colourwhite));
            t = _t;
        }

        static const char *typestr() { return "#Thumbnail"; }
        const char *gettype() const { return typestr(); }

        void startdraw()
        {
            lastcolor = Color(0, 0, 0, 0);
        }

        void draw(float sx, float sy)
        {
            if(!t || t == notexture)
            {
                Object::draw(sx, sy);
                return;
            }

            setupdraw();

            Color c = colors[0];
            if(lastcolor != c)
            {
                lastcolor = c;
                c.init();
            }

            vec2 tc[4] = { vec2(0, 0), vec2(1, 0), vec2(1, 1), vec2(0, 1) };
            float xt = min(1.0f, t->xs/float(t->ys)), yt = min(1.0f, t->ys/float(t->xs));
            float xoff = (1.0f - xt) * 0.5f, yoff = (1.0f - yt) * 0.5f;
            loopk(4) { tc[k].x = (tc[k].x - xoff)/xt; tc[k].y = (tc[k].y - yoff)/yt; }

            settexture(t);
            quad(sx, sy, w, h, tc);

            Object::draw(sx, sy);
        }
    };

    Color Thumbnail::lastcolor(255, 255, 255);

    ICOMMAND(IDF_SAFE, uithumbnailunclamped, "sffe", (char *texname, float *minw, float *minh, uint *children),
    {
        Texture *t = loadthumbnail(texname, 0);
        BUILD(Thumbnail, o, o->setup(t, *minw*uiscale, *minh*uiscale), children);
    });

    ICOMMAND(IDF_SAFE, uithumbnail, "sffe", (char *texname, float *minw, float *minh, uint *children),
    {
        Texture *t = loadthumbnail(texname, 3);
        BUILD(Thumbnail, o, o->setup(t, *minw*uiscale, *minh*uiscale), children);
    });

    ICOMMAND(IDF_SAFE, uithumbnailclamped, "sffe", (char *texname, float *minw, float *minh, uint *children),
    {
        Texture *t = loadthumbnail(texname, 0x7000);
        BUILD(Thumbnail, o, o->setup(t, *minw*uiscale, *minh*uiscale), children);
    });

    struct Shape : Target
    {
        void setup(const Color &color_, int type_ = -1, float minw_ = 0, float minh_ = 0)
        {
            Target::setup(minw_, minh_, color_, type_);
        }

        void startdraw()
        {
            hudnotextureshader->set();
            gle::defvertex(2);
        }
    };

    struct Triangle : Shape
    {
        vec2 a, b, c;

        void setup(const Color &color_, float w = 0, float h = 0, int angle = 0, int type_ = -1)
        {
            a = vec2(0, -h*2.0f/3);
            b = vec2(-w/2, h/3);
            c = vec2(w/2, h/3);
            if(angle)
            {
                vec2 rot = sincosmod360(-angle);
                a.rotate_around_z(rot);
                b.rotate_around_z(rot);
                c.rotate_around_z(rot);
            }
            vec2 bbmin = vec2(a).min(b).min(c);
            a.sub(bbmin);
            b.sub(bbmin);
            c.sub(bbmin);
            vec2 bbmax = vec2(a).max(b).max(c);

            Shape::setup(color_, type_, bbmax.x, bbmax.y);
        }

        static const char *typestr() { return "#Triangle"; }
        const char *gettype() const { return typestr(); }

        bool target(float cx, float cy)
        {
            if(type == OUTLINED) return false;
            bool side = vec2(cx, cy).sub(b).cross(vec2(a).sub(b)) < 0;
            return (vec2(cx, cy).sub(c).cross(vec2(b).sub(c)) < 0) == side &&
                   (vec2(cx, cy).sub(a).cross(vec2(c).sub(a)) < 0) == side;
        }

        void draw(float sx, float sy)
        {
            Object::draw(sx, sy);

            setupdraw(CHANGE_SHADER);

            colors[0].init();
            gle::begin(type == OUTLINED ? GL_LINE_LOOP : GL_TRIANGLES);
            gle::attrib(vec2(sx, sy).add(a));
            gle::attrib(vec2(sx, sy).add(b));
            gle::attrib(vec2(sx, sy).add(c));
            gle::end();
        }
    };

    ICOMMAND(IDF_SAFE, uitriangle, "iffie", (int *c, float *minw, float *minh, int *angle, uint *children),
        BUILD(Triangle, o, o->setup(Color(*c), *minw*uiscale, *minh*uiscale, *angle), children));

    ICOMMAND(IDF_SAFE, uitriangleoutline, "iffie", (int *c, float *minw, float *minh, int *angle, uint *children),
        BUILD(Triangle, o, o->setup(Color(*c), *minw*uiscale, *minh*uiscale, *angle, Triangle::OUTLINED), children));

    ICOMMAND(IDF_SAFE, uimodtriangle, "iffie", (int *c, float *minw, float *minh, int *angle, uint *children),
        BUILD(Triangle, o, o->setup(Color(*c), *minw*uiscale, *minh*uiscale, *angle, Triangle::MODULATE), children));

    struct Circle : Shape
    {
        float radius;

        void setup(const Color &color_, float size, int type_ = -1)
        {
            Shape::setup(color_, type_, size, size);

            radius = size/2;
        }

        static const char *typestr() { return "#Circle"; }
        const char *gettype() const { return typestr(); }

        bool target(float cx, float cy)
        {
            if(type == OUTLINED) return false;
            float r = radius <= 0 ? min(w, h)/2 : radius;
            return vec2(cx, cy).sub(r).squaredlen() <= r*r;
        }

        void draw(float sx, float sy)
        {
            Object::draw(sx, sy);

            setupdraw(CHANGE_SHADER);

            float r = radius <= 0 ? min(w, h)/2 : radius;
            colors[0].init();
            vec2 center(sx + r, sy + r);
            if(type == OUTLINED)
            {
                gle::begin(GL_LINE_LOOP);
                for(int angle = 0; angle < 360; angle += 360/15)
                    gle::attrib(vec2(sincos360[angle]).mul(r).add(center));
                gle::end();
            }
            else
            {
                gle::begin(GL_TRIANGLE_FAN);
                gle::attrib(center);
                gle::attribf(center.x + r, center.y);
                for(int angle = 360/15; angle < 360; angle += 360/15)
                {
                    vec2 p = vec2(sincos360[angle]).mul(r).add(center);
                    gle::attrib(p);
                    gle::attrib(p);
                }
                gle::attribf(center.x + r, center.y);
                gle::end();
            }
        }
    };

    ICOMMAND(IDF_SAFE, uicircle, "ife", (int *c, float *size, uint *children),
        BUILD(Circle, o, o->setup(Color(*c), *size*uiscale), children));

    ICOMMAND(IDF_SAFE, uicircleoutline, "ife", (int *c, float *size, uint *children),
        BUILD(Circle, o, o->setup(Color(*c), *size*uiscale, Circle::OUTLINED), children));

    ICOMMAND(IDF_SAFE, uimodcircle, "ife", (int *c, float *size, uint *children),
        BUILD(Circle, o, o->setup(Color(*c), *size*uiscale, Circle::MODULATE), children));

    #define TEXT_FITSTEP 0.95f // how much text that wraps to fit its lines shrinks each try

    struct Text : Colored
    {
        float scale, wrap, tw, th, wlen, limit, rescale, growth;
        int align, pos, rotate, lines;
        bool modcol, bold, italic, mono, noparse, strike, underline, fitted;

        void setup(float scale_ = 1, const Color &color_ = Color(colourwhite), float wrap_ = 0, float limit_ = 0, int align_ = 0, int pos_ = -1, float growth_ = 1, int rotate_ = 0, bool modcol_ = false, bool bold_ = false, bool italic_ = false, bool mono_ = false, bool noparse_ = false, bool strike_ = false, bool underline_ = false)
        {
            Colored::setup(color_);
            tw = th = wlen = 0;
            rescale = 1;
            scale = scale_;
            wrap = wrap_;
            limit = limit_;
            align = align_;
            pos = pos_;
            growth = growth_;
            rotate = rotate_;
            lines = 0;
            fitted = false;
            modcol = modcol_;
            bold = bold_;
            italic = italic_;
            mono = mono_;
            noparse = noparse_;
            strike = strike_;
            underline = underline_;
        }

        int textflags() const
        {
            int flags = (modcol ? TEXT_MODCOL : 0)
                | (bold ? TEXT_BOLD : 0)
                | (italic ? TEXT_ITALIC : 0)
                | (mono ? TEXT_MONO : 0)
                | (noparse ? TEXT_NO_PARSE : 0)
                | (strike ? TEXT_STRIKE : 0)
                | (underline ? TEXT_UNDERLINE : 0)
                | (lines > 0 ? TEXT_NO_INDENT : 0); // lines fitted to a limit read as one block
            return flags;
        }

        static const char *typestr() { return "#Text"; }
        const char *gettype() const { return typestr(); }
        bool istext() const { return true; }

        float drawscale(float ss = 1) const { return scale / FONTH * ss; }

        virtual const char *getstr() const { return ""; }

        void draw(float sx, float sy)
        {
            setupdraw(CHANGE_SHADER);

            float k = drawscale(rescale), left = sx/k, top = sy/k;
            int flags = textflags();
            switch(align)
            {
                case -2:    flags |= TEXT_NO_INDENT|TEXT_LEFT_JUSTIFY; break;
                case -1:    flags |= TEXT_LEFT_JUSTIFY; break;
                case 0:     flags |= TEXT_CENTERED; left += tw*k*0.5f; break;
                case 1:     flags |= TEXT_RIGHT_JUSTIFY; left += tw*k; break;
                case 2:     flags |= TEXT_NO_INDENT|TEXT_RIGHT_JUSTIFY; left += tw*k; break;
            }
            if(rescale != 1 && !fitted) top += (((th*drawscale())-(th*k))*0.5f)/k;
            //if(rescale != 1) top += (th-(th*rescale))*0.5f;
            if(growth < 0) top += th-(th/(0-growth));
            if(rotate == 1 || rotate == 2) left += tw;
            if(rotate == 2 || rotate == 3) top += th;

            pushhudmatrix();
            hudmatrix.scale(k, k, 1);
            hudmatrix.translate(left, top, 0);
            if(rotate) hudmatrix.rotate_around_z(rotate*90*RAD);
            flushhudmatrix();
            textshader = hudtextshader;
            draw_text(getstr(), 0, 0, colors[0].val.r, colors[0].val.g, colors[0].val.b, colors[0].val.a, flags, pos, wlen, 1);
            textshader = NULL;
            pophudmatrix();

            Object::draw(sx, sy);
        }

        void layout()
        {
            Object::layout();

            float k = drawscale();
            if(wrap > 0) wlen = wrap/k;
            else if(wrap < 0)
            {
                float wp = 0.f;
                wlen = 0 - wrap;
                for(Object *o = this->parent; o != NULL; o = o->parent)
                {
                    if(o->istype<Padder>())
                    {
                        wp += ((Padder *)o)->left + ((Padder *)o)->right;
                        continue;
                    }
                    float ww = o->w;
                    if(o->isfill()) ww = max(ww, ((Filler *)o)->minw);
                    else if(o->istype<HorizontalList>())
                    {
                        HorizontalList *h = (HorizontalList *)o;
                        loopv(o->children)
                        {
                            Object *p = o->children[i];
                            if(p == this) break;
                            ww -= p->w + h->space;
                        }
                    }
                    if(ww > 0)
                    {
                        wlen *= (ww - wp)/k;
                        break;
                    }
                    if(o->istype<Window>()) break;
                }
            }
            else wlen = 0;
            int flags = textflags();
            switch(align)
            {
                case -2:    flags |= TEXT_NO_INDENT|TEXT_LEFT_JUSTIFY; break;
                case -1:    flags |= TEXT_LEFT_JUSTIFY; break;
                case 0:     flags |= TEXT_CENTERED; break;
                case 1:     flags |= TEXT_RIGHT_JUSTIFY; break;
                case 2:     flags |= TEXT_NO_INDENT|TEXT_RIGHT_JUSTIFY; break;
            }
            text_boundsf(getstr(), tw, th, 0, 0, wlen, flags);
            if(rotate%2) { int rw = tw; tw = th; th = rw; }
            rescale = 1;
            if(limit < 0)
            {
                float lw = tw*k, lm = 0-limit;
                if(lw > lm) rescale = lm/lw;
            }
            else if(limit > 0)
            {
                float lw = tw*k, lm = limit, lp = 0;
                if(lw > 0) for(Object *o = this->parent; o != NULL; o = o->parent)
                {
                    if(o->istype<Padder>())
                    {
                        lp += ((Padder *)o)->left+((Padder *)o)->right;
                        continue;
                    }
                    float ls = o->w;
                    if(o->isfill()) ls = max(ls, ((Filler *)o)->minw);
                    if(ls > 0)
                    {
                        float lo = (ls-lp)*lm;
                        if(lw > lo) rescale = lo/lw;
                        break;
                    }
                    if(o->istype<Window>()) break;
                }
            }
            fitted = false;
            if(lines > 0 && rescale < 1 && !rotate && wrap == 0) fit(k, tw*k*rescale, flags);
            if(growth != 1) th *= growth > 0 ? growth : 0-growth;
            w = max(w, tw*k*min(rescale, 1.f));
            h = max(h, fitted ? th*k*rescale : th*k);
        }

        // text too wide for its limit wraps there to no more than its lines, shrinking only as far as it must, as tall as its fill allows
        void fit(float k, float limitw, int flags)
        {
            float maxh = FONTH*k*lines, pad = 0;
            for(Object *o = this->parent; o != NULL; o = o->parent)
            {
                if(o->istype<Padder>())
                {
                    pad += ((Padder *)o)->top + ((Padder *)o)->bottom;
                    continue;
                }
                if(o->isfill() && ((Filler *)o)->minh > 0)
                {
                    maxh = ((Filler *)o)->minh - pad;
                    break;
                }
                if(o->istype<Window>()) break;
            }
            float best = rescale, bw = 0, bh = 0, bl = 0;
            for(float s = 1; s > rescale; s *= TEXT_FITSTEP)
            {
                float ww = limitw/(k*s), fw = 0, fh = 0;
                text_boundsf(getstr(), fw, fh, 0, 0, ww, flags);
                if(fh > FONTH*lines + FONTH*0.5f || fh*k*s > maxh) continue;
                best = s; bw = fw; bh = fh; bl = ww;
                break;
            }
            if(best <= rescale) return;
            rescale = best;
            tw = bw;
            th = bh;
            wlen = bl;
            fitted = true;
        }
    };

    UIARGTK(Text, text, wrap, "f", float, FVAR_MIN, FVAR_MAX, *val >= 0 ? *val*uiscale : *val);
    UIARGTK(Text, text, limit, "f", float, FVAR_MIN, FVAR_MAX, *val >= 0 ? *val : *val*uiscale);
    UIARGT(Text, text, growth, "f", float, FVAR_MIN, FVAR_MAX);
    UIARGT(Text, text, align, "i", int, -2, 2);
    UIARGT(Text, text, pos, "i", int, -1, VAR_MAX);
    UIARGT(Text, text, rotate, "i", int, 0, 3);
    UIARGT(Text, text, lines, "i", int, 0, VAR_MAX);
    UIARGTB(Text, text, modcol);
    UIARGTB(Text, text, bold);
    UIARGTB(Text, text, italic);
    UIARGTB(Text, text, mono);
    UIARGTB(Text, text, noparse);
    UIARGTB(Text, text, strike);
    UIARGTB(Text, text, underline);

    struct TextString : Text
    {
        char *str;

        TextString() : str(NULL) {}
        ~TextString() { delete[] str; }

        void setup(const char *str_, float scale_ = 1, const Color &color_ = Color(colourwhite), float wrap_ = 0, float limit_ = 0, int align_ = 0, int pos_ = -1, float growth_ = 1)
        {
            Text::setup(scale_, color_, wrap_, limit_, align_, pos_, growth_);

            SETSTR(str, str_);
        }

        static const char *typestr() { return "#TextString"; }
        const char *gettype() const { return typestr(); }
        bool istext() const { return true; }

        const char *getstr() const { return str; }
    };

    struct TextInt : Text
    {
        int val;
        char str[20];

        TextInt() : val(0) { str[0] = '0'; str[1] = '\0'; }

        void setup(int val_, float scale_ = 1, const Color &color_ = Color(colourwhite), float wrap_ = 0, float limit_ = 0, int align_ = 0, int pos_ = -1, float growth_ = 1)
        {
            Text::setup(scale_, color_, wrap_, limit_, align_, pos_, growth_);

            if(val != val_) { val = val_; intformat(str, val, sizeof(str)); }
        }

        static const char *typestr() { return "#TextInt"; }
        const char *gettype() const { return typestr(); }
        bool istext() const { return true; }

        const char *getstr() const { return str; }
    };

    struct TextFloat : Text
    {
        float val;
        char str[20];

        TextFloat() : val(0) { memcpy(str, "0.0", 4); }

        void setup(float val_, float scale_ = 1, const Color &color_ = Color(colourwhite), float wrap_ = 0, float limit_ = 0, int align_ = 0, int pos_ = -1, float growth_ = 1)
        {
            Text::setup(scale_, color_, wrap_, limit_, align_, pos_, growth_);

            if(val != val_) { val = val_; floatformat(str, val, sizeof(str)); }
        }

        static const char *typestr() { return "#TextFloat"; }
        const char *gettype() const { return typestr(); }
        bool istext() const { return true; }

        const char *getstr() const { return str; }
    };

    static inline void buildtext(tagval &t, float scale, float scalemod, const Color &color, uint *children)
    {
        if(scale <= 0) scale = 1;
        scale *= scalemod;
        switch(t.type)
        {
            case VAL_INT:
                BUILD(TextInt, o, o->setup(t.i, scale*uiscale, color), children);
                break;
            case VAL_FLOAT:
                BUILD(TextFloat, o, o->setup(t.f, scale*uiscale, color), children);
                break;
            case VAL_CSTR:
            case VAL_MACRO:
            case VAL_STR:
                if(t.s[0])
                {
                    BUILD(TextString, o, o->setup(t.s, scale*uiscale, color), children);
                    break;
                }
                // fall-through
            default:
                BUILD(TextString, o, o->setup("", scale*uiscale, color), children);
                break;
        }
    }

    ICOMMAND(IDF_SAFE, uitext, "tfe", (tagval *text, float *scale, uint *children),
        buildtext(*text, *scale, uitextscale, Color(colourwhite), children));

    ICOMMAND(IDF_SAFE, uicolourtext, "tife", (tagval *text, int *c, float *scale, uint *children),
        buildtext(*text, *scale, uitextscale, Color(*c), children));

    struct TexGC : Object
    {
        void layout()
        {
            bool oldtexgx = texgc;
            texgc = true;

            Object::layout();

            texgc = oldtexgx;
        }

        void draw(float sx, float sy)
        {
            bool oldtexgx = texgc;
            texgc = true;

            Object::draw(sx, sy);

            texgc = oldtexgx;
        }

        void buildchildren(uint *contents)
        {
            bool oldtexgx = texgc;
            texgc = true;

            Object::buildchildren(contents);

            texgc = oldtexgx;
        }

        #define DOSTATE(chkflags, func) \
            void func##children(float cx, float cy, bool cinside, int mask, int mode, int setflags) \
            { \
                if(!(allowstate&chkflags)) return; \
                bool oldtexgx = texgc; \
                texgc = true; \
                Object::func##children(cx, cy, cinside, mask, mode, setflags); \
                texgc = oldtexgx; \
            }
        DOSTATES
        #undef DOSTATE

        bool rawkey(int code, bool isdown)
        {
            bool oldtexgx = texgc;
            texgc = true;

            bool result = Object::rawkey(code, isdown);

            texgc = oldtexgx;

            return result;
        }

        bool key(int code, bool isdown)
        {
            bool oldtexgx = texgc;
            texgc = true;

            bool result = Object::key(code, isdown);

            texgc = oldtexgx;

            return result;
        }

        bool textinput(const char *str, int len)
        {
            bool oldtexgx = texgc;
            texgc = true;

            bool result = Object::textinput(str, len);

            texgc = oldtexgx;

            return result;
        }
    };

    ICOMMAND(IDF_SAFE, uitexgc, "e", (uint *children),
        BUILD(TexGC, o, o->setup(), children));

    struct Clipper : Object
    {
        float sizew, sizeh, virtw, virth, offsetx, offsety;
        bool inverted, invscroll, forced;

        Clipper() : offsetx(0), offsety(0), inverted(false), invscroll(false) {}

        void setup(float sizew_ = 0, float sizeh_ = 0, float offsetx_ = 0, float offsety_ = 0, bool offset_ = false)
        {
            Object::setup();
            sizew = sizew_;
            sizeh = sizeh_;
            //if(offsetx_ >= 0) offsetx = offsetx_;
            //if(offsety_ >= 0) offsety = offsety_;
            if(offset_)
            {
                offsetx = offsetx_;
                offsety = offsety_;
            }
            forced = false;
            //virtw = virth = 0;
        }

        static const char *typestr() { return "#Clipper"; }
        const char *gettype() const { return typestr(); }
        bool isclip() const { return true; }

        void layout()
        {
            Object::layout();
            virtw = w;
            virth = h;
            if(sizew || forced) w = min(w, sizew);
            if(sizeh || forced) h = min(h, sizeh);
            offsetx = min(offsetx, hlimit());
            offsety = min(offsety, vlimit());
        }

        void adjustchildren()
        {
            // stretched wider than its content, by not clipping across or by clamping, so the content gets the width
            if((!sizew && !forced) || adjust&(CLAMP_LEFT|CLAMP_RIGHT)) virtw = max(virtw, w);
            adjustchildrento(0, 0, virtw, virth);
        }

        #define DOSTATE(chkflags, func) \
            void func##children(float cx, float cy, bool cinside, int mask, int mode, int setflags) \
            { \
                if(!(allowstate&chkflags)) return; \
                cx += offsetx; \
                cy += offsety; \
                if(cx < virtw && cy < virth) Object::func##children(cx, cy, true, mask, mode, setflags); \
            }
        DOSTATES
        #undef DOSTATE

        void draw(float sx, float sy)
        {
            bool isdraw = (sizew && virtw > sizew) || (sizeh && virth > sizeh);
            if(forced || isdraw)
            {
                float drawx = sx, drawy = sy;

                if(isdraw)
                {
                    if(inverted)
                    {
                        drawx = sx - (hlimit() - offsetx);
                        drawy = sy - (vlimit() - offsety);
                    }
                    else
                    {
                        drawx = sx - offsetx;
                        drawy = sy - offsety;
                    }
                }
                stopdrawing();
                pushclip(sx, sy, w, h);
                Object::draw(drawx, drawy);
                stopdrawing();
                popclip();
            }
            else Object::draw(sx, sy);
        }

        float hlimit() const { return max(virtw - w, 0.0f); }
        float vlimit() const { return max(virth - h, 0.0f); }
        float hoffset() const { return offsetx / max(virtw, w); }
        float voffset() const { return offsety / max(virth, h); }
        float hscale() const { return w / max(virtw, w); }
        float vscale() const { return h / max(virth, h); }

        void addhscroll(float hscroll) { sethscroll(offsetx + (hscroll * (invscroll ? 1 : -1))); }
        void addvscroll(float vscroll) { setvscroll(offsety + (vscroll * (invscroll ? -1 : 1))); }
        void sethscroll(float hscroll) { offsetx = clamp(hscroll, 0.0f, hlimit()); }
        void setvscroll(float vscroll) { offsety = clamp(vscroll, 0.0f, vlimit()); }
    };

    ICOMMAND(IDF_SAFE, uiclip, "ffffe", (float *sizew, float *sizeh, float *offsetx, float *offsety, uint *children),
        BUILD(Clipper, o, o->setup(*sizew*uiscale, *sizeh*uiscale, *offsetx*uiscale, *offsety*uiscale, true), children));

    UIARGSCALEDT(Clipper, clip, sizew, "f", float, 0.f, FVAR_MAX);
    UIARGSCALEDT(Clipper, clip, sizeh, "f", float, 0.f, FVAR_MAX);
    UIARGSCALEDT(Clipper, clip, virtw, "f", float, 0.f, FVAR_MAX);
    UIARGSCALEDT(Clipper, clip, virth, "f", float, 0.f, FVAR_MAX);
    UIARGSCALEDT(Clipper, clip, offsetx, "f", float, FVAR_MIN, FVAR_MAX);
    UIARGSCALEDT(Clipper, clip, offsety, "f", float, FVAR_MIN, FVAR_MAX);
    UIARGTB(Clipper, clip, inverted);
    UIARGTB(Clipper, clip, invscroll);
    UIARGTB(Clipper, clip, forced);

    struct Scroller : Clipper
    {
        bool disabled;

        void setup(float sizew_ = 0, float sizeh_ = 0)
        {
            Clipper::setup(sizew_, sizeh_);
            disabled = false;
        }

        static const char *typestr() { return "#Scroller"; }
        const char *gettype() const { return typestr(); }

        void scrollup(float cx, float cy, bool inside);
        void scrolldown(float cx, float cy, bool inside);
        bool canscroll() const { return !disabled && !surface->lockscroll; }
    };

    ICOMMAND(IDF_SAFE, uiscroll, "ffe", (float *sizew, float *sizeh, uint *children),
        BUILD(Scroller, o, o->setup(*sizew*uiscale, *sizeh*uiscale), children));
    UIARGB(Scroller, scroll, disabled);

    // a page of the player docs, laid out once per width and drawn only where it's visible
    struct Document : Target
    {
        docs::layout *doc;
        char *path, *pendinganchor;
        float width, scale, pendingscroll;
        int hoverlink, drawhover, navkey;

        Document() : doc(docs::newlayout()), path(NULL), pendinganchor(NULL), width(0), scale(0), pendingscroll(-1), hoverlink(-1), drawhover(-1), navkey(0) {}
        ~Document()
        {
            docs::freelayout(doc);
            delete[] path;
            delete[] pendinganchor;
        }

        void setup(const char *path_, float width_, float scale_)
        {
            Target::setup(0, 0);
            SETSTR(path, path_);
            width = width_;
            scale = scale_;
        }

        static const char *typestr() { return "#Document"; }
        const char *gettype() const { return typestr(); }

        Clipper *getclipper() const
        {
            for(Object *o = parent; o; o = o->parent)
            {
                if(o->isclip()) return (Clipper *)o;
                if(o->istype<Window>()) break;
            }
            return NULL;
        }

        void layout()
        {
            Object::layout();
            float dh = docs::update(doc, path, width, scale);
            w = max(w, width);
            h = max(h, dh);
            if(pendinganchor || pendingscroll >= 0)
            {
                float y = pendingscroll;
                if(pendinganchor) y = docs::anchory(doc, pendinganchor);
                Clipper *c = getclipper();
                if(c && y >= 0) c->offsety = y;
                DELETEA(pendinganchor);
                pendingscroll = -1;
            }
        }

        void buildchildren(uint *contents)
        {
            Object::buildchildren(contents);
            drawhover = hoverlink;
            hoverlink = -1;
        }

        void draw(float sx, float sy)
        {
            setupdraw(CHANGE_SHADER);
            float y1 = 0, y2 = h;
            if(!clipstack.empty())
            {
                ClipArea &c = clipstack.last();
                y1 = max(c.y1 - sy, 0.f);
                y2 = min(c.y2 - sy, h);
            }
            docs::draw(doc, sx, sy, y1, y2, drawhover);
            Object::draw(sx, sy);
        }

        void hover(float cx, float cy, bool inside)
        {
            hoverlink = docs::hittest(doc, cx, cy);
        }

        // back and forward: the mouse's side buttons, Alt with the arrows, and Backspace when nothing is being typed
        bool key(int code, bool isdown)
        {
            if(Object::key(code, isdown)) return true;
            static bool altheld = false; // scripted input doesn't reach SDL's modifier state
            if(code == SDLK_LALT || code == SDLK_RALT) { altheld = isdown; return false; }
            int dir = 0;
            if(code == -6) dir = -1;
            else if(code == -7) dir = 1;
            else if((code == SDLK_LEFT || code == SDLK_RIGHT) && (altheld || getmodstate()&KMOD_ALT)) dir = code == SDLK_LEFT ? -1 : 1;
            else if(code == SDLK_BACKSPACE && !inputsteal && !textfocus) dir = -1;
            if(!dir) return false;
            if(isdown) navkey = dir;
            return true;
        }
    };

    // the docs aren't for map scripts, so these aren't IDF_SAFE
    ICOMMAND(0, uidocument, "sffe", (char *path, float *width, float *scale, uint *children),
        BUILD(Document, o, o->setup(path, *width*uiscale, (*scale > 0 ? *scale : 1)*uiscale*uitextscale), children));

    #define UIDOCCMD(vname, valtype, args, body) \
        ICOMMAND(0, uidocument##vname, valtype, args, { \
            if(buildparent && buildparent->istype<Document>()) \
            { \
                Document *o = (Document *)buildparent; \
                body; \
            } \
        });

    UIDOCCMD(link, "", (), result(o->hoverlink >= 0 ? docs::linkhref(o->doc, o->hoverlink) : ""));
    UIDOCCMD(found, "", (), intret(docs::found(o->doc) ? 1 : 0));
    UIDOCCMD(nav, "", (), { intret(o->navkey); o->navkey = 0; });
    UIDOCCMD(anchor, "s", (char *name), { DELETEA(o->pendinganchor); o->pendinganchor = newstring(name); });
    UIDOCCMD(scroll, "f", (float *y), o->pendingscroll = max(*y, 0.f)*uiscale);
    UIDOCCMD(offset, "", (), { Clipper *c = o->getclipper(); floatret(c ? c->offsety/uiscale : 0.f); });

    struct ScrollButton : Object
    {
        static const char *typestr() { return "#ScrollButton"; }
        const char *gettype() const { return typestr(); }
    };

    ICOMMAND(IDF_SAFE, uiscrollbutton, "e", (uint *children),
        BUILD(ScrollButton, o, o->setup(), children));

    struct ScrollBar : Object
    {
        float offsetx, offsety;

        ScrollBar() : offsetx(0), offsety(0) {}

        static const char *typestr() { return "#ScrollBar"; }
        const char *gettype() const { return typestr(); }
        const char *gettypename() const { return typestr(); }

        bool target(float cx, float cy)
        {
            return true;
        }

        virtual void scrollto(float cx, float cy, bool closest = false) {}

        void hold(float cx, float cy, bool inside)
        {
            ScrollButton *button = (ScrollButton *)find(ScrollButton::typestr(), false);
            if(button && button->haschildstate(STATE_HOLD)) movebutton(button, offsetx, offsety, cx - button->x, cy - button->y);
        }

        void press(float cx, float cy, bool inside)
        {
            ScrollButton *button = (ScrollButton *)find(ScrollButton::typestr(), false);
            if(button && button->haschildstate(STATE_PRESS)) { offsetx = cx - button->x; offsety = cy - button->y; }
            else scrollto(cx, cy, true);
        }

        virtual void addscroll(Scroller *scroller, float dir) = 0;

        Scroller *getscroller() const { return (Scroller *)findsibling(Scroller::typestr()); }

        void addscroll(float dir)
        {
            Scroller *scroller = getscroller();
            if(scroller && scroller->canscroll()) addscroll(scroller, dir);
        }

        void arrowscroll(float dir) { addscroll(dir*uicurtime/1000.0f); }
        void wheelscroll(float step);
        virtual int wheelscrolldirection() const { return 1; }

        void scrollup(float cx, float cy, bool inside) { wheelscroll(-wheelscrolldirection()); }
        void scrolldown(float cx, float cy, bool inside) { wheelscroll(wheelscrolldirection()); }

        virtual void movebutton(Object *o, float fromx, float fromy, float tox, float toy) = 0;
    };

    void Scroller::scrollup(float cx, float cy, bool inside)
    {
        if(!canscroll()) return;
        ScrollBar *scrollbar = (ScrollBar *)findsibling(ScrollBar::typestr());
        if(scrollbar && scrollbar->getscroller() == this) scrollbar->wheelscroll(-scrollbar->wheelscrolldirection()); // not another list's bar
    }

    void Scroller::scrolldown(float cx, float cy, bool inside)
    {
        if(!canscroll()) return;
        ScrollBar *scrollbar = (ScrollBar *)findsibling(ScrollBar::typestr());
        if(scrollbar && scrollbar->getscroller() == this) scrollbar->wheelscroll(scrollbar->wheelscrolldirection()); // not another list's bar
    }

    struct ScrollArrow : Object
    {
        float speed;

        void setup(float speed_ = 0)
        {
            Object::setup();
            speed = speed_;
        }

        static const char *typestr() { return "#ScrollArrow"; }
        const char *gettype() const { return typestr(); }

        void hold(float cx, float cy, bool inside)
        {
            ScrollBar *scrollbar = (ScrollBar *)findsibling(ScrollBar::typestr());
            if(scrollbar) scrollbar->arrowscroll(speed);
        }
    };

    ICOMMAND(IDF_SAFE, uiscrollarrow, "fe", (float *dir, uint *children),
        BUILD(ScrollArrow, o, o->setup(*dir), children));

    UIARG(ScrollArrow, scrollarrow, speed, "f", float, FVAR_MIN, FVAR_MAX);

    void ScrollBar::wheelscroll(float step)
    {
        ScrollArrow *arrow = (ScrollArrow *)findsibling(ScrollArrow::typestr());
        if(arrow) addscroll(arrow->speed*step*uiscrollsteptime/1000.0f);
    }

    struct HorizontalScrollBar : ScrollBar
    {
        static const char *typestr() { return "#HorizontalScrollBar"; }
        const char *gettype() const { return typestr(); }

        void addscroll(Scroller *scroller, float dir)
        {
            scroller->addhscroll(dir);
        }

        void scrollto(float cx, float cy, bool closest = false)
        {
            Scroller *scroller = (Scroller *)findsibling(Scroller::typestr());
            if(!scroller) return;
            ScrollButton *button = (ScrollButton *)find(ScrollButton::typestr(), false);
            if(!button) return;
            float bscale = (w - button->w) / (1 - scroller->hscale()),
                  offset = bscale > 1e-3f ? (closest && cx >= button->x + button->w ? cx - button->w : cx)/bscale : 0;

            if(scroller->inverted) scroller->sethscroll(scroller->hlimit() - (offset*scroller->virtw));
            else scroller->sethscroll(offset*scroller->virtw);
        }

        void adjustchildren()
        {
            Scroller *scroller = (Scroller *)findsibling(Scroller::typestr());
            if(!scroller) return;
            ScrollButton *button = (ScrollButton *)find(ScrollButton::typestr(), false);
            if(!button) return;
            float bw = w*scroller->hscale();
            button->w = max(button->w, bw);
            float bscale = scroller->hscale() < 1 ? (w - button->w) / (1 - scroller->hscale()) : 1;

            if(scroller->inverted) button->x = ((1 - scroller->hoffset())*bscale) - button->w;
            else button->x = scroller->hoffset()*bscale;

            button->adjust &= ~ALIGN_HMASK;

            ScrollBar::adjustchildren();
        }

        void movebutton(Object *o, float fromx, float fromy, float tox, float toy)
        {
            scrollto(o->x + tox - fromx, o->y + toy);
        }
    };

    ICOMMAND(IDF_SAFE, uihscrollbar, "e", (uint *children),
        BUILD(HorizontalScrollBar, o, o->setup(), children));

    struct VerticalScrollBar : ScrollBar
    {
        static const char *typestr() { return "#VerticalScrollBar"; }
        const char *gettype() const { return typestr(); }

        void addscroll(Scroller *scroller, float dir)
        {
            scroller->addvscroll(dir);
        }

        void scrollto(float cx, float cy, bool closest = false)
        {
            Scroller *scroller = (Scroller *)findsibling(Scroller::typestr());
            if(!scroller) return;
            ScrollButton *button = (ScrollButton *)find(ScrollButton::typestr(), false);
            if(!button) return;
            float bscale = (h - button->h) / (1 - scroller->vscale()),
                  offset = bscale > 1e-3f ? (closest && cy >= button->y + button->h ? cy - button->h : cy)/bscale : 0;

            if(scroller->inverted) scroller->setvscroll(scroller->vlimit() - (offset*scroller->virth));
            else scroller->setvscroll(offset*scroller->virth);
        }

        void adjustchildren()
        {
            Scroller *scroller = (Scroller *)findsibling(Scroller::typestr());
            if(!scroller) return;
            ScrollButton *button = (ScrollButton *)find(ScrollButton::typestr(), false);
            if(!button) return;
            float bh = h*scroller->vscale();
            button->h = max(button->h, bh);
            float bscale = scroller->vscale() < 1 ? (h - button->h) / (1 - scroller->vscale()) : 1;

            if(scroller->inverted) button->y = ((1 - scroller->voffset())*bscale) - button->h;
            else button->y = scroller->voffset()*bscale;

            button->adjust &= ~ALIGN_VMASK;

            ScrollBar::adjustchildren();
        }

        void movebutton(Object *o, float fromx, float fromy, float tox, float toy)
        {
            scrollto(o->x + tox, o->y + toy - fromy);
        }

        int wheelscrolldirection() const { return -1; }
    };

    ICOMMAND(IDF_SAFE, uivscrollbar, "e", (uint *children),
        BUILD(VerticalScrollBar, o, o->setup(), children));

    struct SliderButton : Object
    {
        static const char *typestr() { return "#SliderButton"; }
        const char *gettype() const { return typestr(); }
    };

    ICOMMAND(IDF_SAFE, uisliderbutton, "e", (uint *children),
        BUILD(SliderButton, o, o->setup(), children));

    static double getfval(ident *id, double val = 0)
    {
        switch(id->type)
        {
            case ID_VAR: val = *id->storage.i; break;
            case ID_FVAR: val = *id->storage.f; break;
            case ID_SVAR: val = parsenumber(*id->storage.s); break;
            case ID_ALIAS: val = id->getnumber(); break;
            case ID_COMMAND:
            {
                tagval t;
                executeret(id, NULL, 0, true, t);
                val = t.getnumber();
                t.cleanup();
                break;
            }
        }
        return val;
    }

    static void setfval(ident *id, double val, uint *onchange = NULL)
    {
        scriptscope scope(SCRIPT_UI, window ? window->name : NULL, "on-change");
        switch(id->type)
        {
            case ID_VAR: setvarchecked(id, int(clamp(val, double(INT_MIN), double(INT_MAX)))); break;
            case ID_FVAR: setfvarchecked(id, val); break;
            case ID_SVAR: setsvarchecked(id, numberstr(val)); break;
            case ID_ALIAS: alias(id->name, numberstr(val), (identflags&IDF_MAP) != 0); break;
            case ID_COMMAND:
            {
                tagval t;
                t.setnumber(val);
                execute(id, &t, 1);
                break;
            }
        }
        if(onchange && (*onchange&CODE_OP_MASK) != CODE_EXIT) execute(onchange);
    }

    struct Slider : Object
    {
        ident *id;
        double val, vmin, vmax, vstep;
        bool changed;

        Slider() : id(NULL), val(0), vmin(0), vmax(0), vstep(0), changed(false) {}

        void setup(ident *id_, double vmin_ = 0, double vmax_ = 0, double vstep_ = 1, uint *onchange = NULL)
        {
            Object::setup();
            if(!vmin_ && !vmax_) switch(id_->type)
            {
                case ID_VAR:
                {
                    if(id->flags&IDF_HEX && uint(id_->maxval) == 0xFFFFFFFFU)
                    {
                        vmin_ = uint(id_->minval);
                        vmax_ = uint(id_->maxval);
                    }
                    else
                    {
                        vmin_ = id_->minval;
                        vmax_ = id_->maxval;
                    }
                    break;
                }
                case ID_FVAR: vmin_ = id_->minvalf; vmax_ = id_->maxvalf; break;
            }
            if(id != id_) changed = false;
            id = id_;
            vmin = vmin_;
            vmax = vmax_;
            vstep = vstep_ > 0 ? vstep_ : 1;
            if(changed)
            {
                setfval(id, val, onchange);
                changed = false;
            }
            else val = getfval(id, vmin);
        }

        static const char *typestr() { return "#Slider"; }
        const char *gettype() const { return typestr(); }
        const char *gettypename() const { return typestr(); }

        bool target(float cx, float cy)
        {
            return true;
        }

        void arrowscroll(double dir)
        {
            double newval = val + dir*vstep;
            newval += vstep * (newval < 0 ? -0.5 : 0.5);
            newval -= fmod(newval, vstep);
            newval = clamp(newval, min(vmin, vmax), max(vmin, vmax));
            if(val != newval) changeval(newval);
        }

        void wheelscroll(float step);
        virtual int wheelscrolldirection() const { return 1; }

        void scrollup(float cx, float cy, bool inside) { wheelscroll(-wheelscrolldirection()); }
        void scrolldown(float cx, float cy, bool inside) { wheelscroll(wheelscrolldirection()); }

        virtual void scrollto(float cx, float cy) {}

        void hold(float cx, float cy, bool inside)
        {
            scrollto(cx, cy);
        }

        void changeval(double newval)
        {
            val = newval;
            changed = true;
        }
    };

    struct SliderArrow : Object
    {
        double stepdir;
        int laststep;

        SliderArrow() : laststep(0) {}

        void setup(double dir_ = 0)
        {
            Object::setup();
            stepdir = dir_;
        }

        static const char *typestr() { return "#SliderArrow"; }
        const char *gettype() const { return typestr(); }

        void press(float cx, float cy, bool inside)
        {
            laststep = uitotalmillis + 2*uislidersteptime;

            Slider *slider = (Slider *)findsibling(Slider::typestr());
            if(slider) slider->arrowscroll(stepdir);
        }

        void hold(float cx, float cy, bool inside)
        {
            if(uitotalmillis < laststep + uislidersteptime)
                return;
            laststep = uitotalmillis;

            Slider *slider = (Slider *)findsibling(Slider::typestr());
            if(slider) slider->arrowscroll(stepdir);
        }
    };

    ICOMMAND(IDF_SAFE, uisliderarrow, "fe", (float *dir, uint *children),
        BUILD(SliderArrow, o, o->setup(*dir), children));

    void Slider::wheelscroll(float step)
    {
        SliderArrow *arrow = (SliderArrow *)findsibling(SliderArrow::typestr());
        if(arrow) step *= arrow->stepdir;
        arrowscroll(step);
    }

    struct HorizontalSlider : Slider
    {
        static const char *typestr() { return "#HorizontalSlider"; }
        const char *gettype() const { return typestr(); }

        void scrollto(float cx, float cy)
        {
            SliderButton *button = (SliderButton *)find(SliderButton::typestr(), false);
            if(!button) return;
            float offset = w > button->w ? clamp((cx - button->w/2)/(w - button->w), 0.0f, 1.0f) : 0.0f;
            int step = int((val - vmin) / vstep),
                bstep = int(offset * (vmax - vmin) / vstep);
            if(step != bstep) changeval(bstep * vstep + vmin);
        }

        void adjustchildren()
        {
            SliderButton *button = (SliderButton *)find(SliderButton::typestr(), false);
            if(!button) return;
            int step = int((val - vmin) / vstep),
                bstep = int(button->x / (w - button->w) * (vmax - vmin) / vstep);
            if(step != bstep) button->x = (w - button->w) * step * vstep / (vmax - vmin);
            button->adjust &= ~ALIGN_HMASK;

            Slider::adjustchildren();
        }
    };

    ICOMMAND(IDF_SAFE, uihslider, "rfffee", (ident *var, float *vmin, float *vmax, float *vstep, uint *onchange, uint *children),
        BUILD(HorizontalSlider, o, o->setup(var, *vmin, *vmax, *vstep, onchange), children));

    struct VerticalSlider : Slider
    {
        static const char *typestr() { return "#VerticalSlider"; }
        const char *gettype() const { return typestr(); }

        void scrollto(float cx, float cy)
        {
            SliderButton *button = (SliderButton *)find(SliderButton::typestr(), false);
            if(!button) return;
            float offset = h > button->h ? clamp((cy - button->h/2)/(h - button->h), 0.0f, 1.0f) : 0.0f;
            int step = int((val - vmin) / vstep),
                bstep = int(offset * (vmax - vmin) / vstep);
            if(step != bstep) changeval(bstep * vstep + vmin);
        }

        void adjustchildren()
        {
            SliderButton *button = (SliderButton *)find(SliderButton::typestr(), false);
            if(!button) return;
            int step = int((val - vmin) / vstep),
                bstep = int(button->y / (h - button->h) * (vmax - vmin) / vstep);
            if(step != bstep) button->y = (h - button->h) * step * vstep / (vmax - vmin);
            button->adjust &= ~ALIGN_VMASK;

            Slider::adjustchildren();
        }

        int wheelscrolldirection() const { return -1; }
    };

    ICOMMAND(IDF_SAFE, uivslider, "rfffee", (ident *var, float *vmin, float *vmax, float *vstep, uint *onchange, uint *children),
        BUILD(VerticalSlider, o, o->setup(var, *vmin, *vmax, *vstep, onchange), children));

    static const char *getsval(ident *id, bool &shouldfree, const char *val = "")
    {
        switch(id->type)
        {
            case ID_VAR: val = intstr(*id->storage.i); break;
            case ID_FVAR: val = floatstr(*id->storage.f); break;
            case ID_SVAR: val = *id->storage.s; break;
            case ID_ALIAS: val = id->getstr(); break;
            case ID_COMMAND: val = executestr(id, NULL, 0, true); shouldfree = true; break;
        }
        return val;
    }

    static void setsval(ident *id, const char *val, uint *onchange = NULL)
    {
        scriptscope scope(SCRIPT_UI, window ? window->name : NULL, "on-change");
        switch(id->type)
        {
            case ID_VAR: setvarchecked(id, parseint(val)); break;
            case ID_FVAR: setfvarchecked(id, parsefloat(val)); break;
            case ID_SVAR: setsvarchecked(id, val); break;
            case ID_ALIAS: alias(id->name, val, (identflags&IDF_MAP) != 0); break;
            case ID_COMMAND:
            {
                tagval t;
                t.setstr(newstring(val));
                execute(id, &t, 1);
                break;
            }
        }
        if(onchange && (*onchange&CODE_OP_MASK) != CODE_EXIT) execute(onchange);
    }

    static bool validsval(ident *id, const char *val)
    {   // a number variable only takes a whole number, anything else is put back
        if(id->type != ID_VAR && id->type != ID_FVAR) return true;
        while(iscubespace(*val)) val++;
        if(!*val) return false;
        char *end = NULL;
        if(id->type == ID_VAR) strtol(val, &end, 0);
        else strtod(val, &end);
        if(end == val) return false;
        while(iscubespace(*end)) end++;
        return !*end;
    }

    #define TEXTFIELD_FLAGS (TEXT_NO_INDENT|TEXT_NO_PARSE)
    VAR(IDF_PERSIST, textdoubleclick, 50, 400, 5000); // the longest time between the clicks of a double or triple click in a text field

    VAR(IDF_PERSIST, uitextcaretblink, 0, 500, VAR_MAX); // how long the text caret stays on and off, 0 = solid

    static bool textfieldpressed = false;
    static int textbuildframe = 0;
    static vector<TextField *> textpending;

    // where the caret was in a field that went while it had the keyboard, for another of the same variable to resume from
    static struct textlostfocus
    {
        ident *id = NULL;
        int caret = 0, anchor = 0;
    } textlost;

    // a box the player types text into, bound to a variable: it holds the keyboard once clicked until the text is
    // confirmed or cancelled, whatever the mouse does, and an enclosing uiclip or uiscroll follows its caret
    struct TextField : Colored
    {
        enum { FLAG_MASKED = 1<<0, FLAG_TABS = 1<<1, FLAG_NOWRAP = 1<<2, FLAG_NOLINES = 1<<3 };
        enum { ENDED_NONE = 0, ENDED_RETURN, ENDED_ESCAPE, ENDED_AWAY }; // how the field last let go of the keyboard

        TextBuffer ownbuf, &buf; // the console's field edits the console's buffer, every other its own
        ident *id;
        uint *onchange;
        char *origval;
        font *fieldfont;
        float fieldtextscale, scale, minw, minh, k, pad, wrapw, textw, texth, goalx;
        float rectx, recty, recth;
        int flags, stype, lastbuild, clicks, lastclick, lastclickpos, caretmillis, revision, followed, pendingrows, endingby, ended, endedframe;
        bool area, multiline, immediate, canfocus, edited, pending, dragging, mapdef, pendingextend;
        Color selcolour, caretcolour;
        vector<char> display;

        TextField(TextBuffer *external = NULL) : buf(external ? *external : ownbuf), id(NULL), onchange(NULL), origval(NULL), fieldfont(NULL), fieldtextscale(1), scale(1), minw(0), minh(0), k(1), pad(0), wrapw(0), textw(0), texth(0), goalx(-1),
            rectx(-1), recty(-1), recth(-1), flags(0), stype(-1), lastbuild(-1), clicks(0), lastclick(0), lastclickpos(-1), caretmillis(0), revision(0), followed(0), pendingrows(0), endingby(ENDED_NONE), ended(ENDED_NONE), endedframe(-1),
            area(false), multiline(false), immediate(false), canfocus(true), edited(false), pending(false), dragging(false), mapdef(false), pendingextend(false),
            selcolour(0x4040C0), caretcolour(colourwhite) {}

        ~TextField()
        {
            if(isfocus())
            {
                keepcaret();
                clearfocus();
            }
            if(pending && immediate && id && id->type == ID_ALIAS) DOMAP(mapdef, setsval(id, buf.str())); // the last of what was typed, only ever stored as this can be mid-build
            textpending.removeobj(this);
            freecode(onchange);
            DELETEA(origval);
        }

        static const char *typestr() { return "#TextField"; }
        const char *gettype() const { return typestr(); }
        bool istextfield() const { return true; }
        bool isfocus() const { return textfocus == this; }
        virtual bool holdsfocus() const { return false; } // keeps the keyboard however it is asked to let go

        void setup(ident *id_, float minw_, float minh_, uint *onchange_, float scale_, bool immediate_, const char *filter, int limit, int flags_, bool area_)
        {
            Colored::setup(Color(colourwhite));
            if(id && id != id_)
            {   // the same element bound to another variable, as happens when a list is rebuilt
                if(isfocus()) clearfocus();
                pending = false;
                textpending.removeobj(this);
            }
            id = id_;
            keepcode(onchange_);
            freecode(onchange);
            onchange = onchange_;
            minw = minw_;
            minh = minh_;
            scale = scale_;
            immediate = immediate_;
            flags = flags_;
            area = area_;
            multiline = area && !(flags&FLAG_NOLINES); // a text area can also be one line wrapped across rows
            stype = surfacetype;
            mapdef = buildingmap();
            lastbuild = textbuildframe;
            buf.setup(multiline, limit, filter);
            if(pending) writeback();
            if(!isfocus() || !edited) sync();
        }

        void sync()
        {
            if(!id) return;
            bool shouldfree = false;
            const char *val = getsval(id, shouldfree);
            if(!buf.equals(val))
            {
                buf.set(val);
                if(!isfocus()) buf.setcaret(buf.length());
                bump();
            }
            if(shouldfree) delete[] val;
        }

        void writeback()
        {
            pending = false;
            textpending.removeobj(this);
            if(!id) return;
            if(!validsval(id, buf.str()))
            {
                if(!isfocus()) sync();
                return;
            }
            bool shouldfree = false;
            const char *val = getsval(id, shouldfree);
            bool same = buf.equals(val);
            if(shouldfree) delete[] val;
            if(same) return;
            DOMAP(mapdef, setsval(id, buf.str(), onchange));
        }

        void queuewrite()
        {
            if(pending) return;
            pending = true;
            textpending.add(this);
        }

        void bump()
        {
            revision++;
            caretmillis = uitotalmillis;
        }

        void changed()
        {
            edited = true;
            goalx = -1;
            bump();
            if(immediate) queuewrite();
        }

        void moved()
        {
            goalx = -1;
            bump();
        }

        void setfocus()
        {
            if(isfocus() || (textfocus && textfocus->holdsfocus())) return;
            if(textfocus) textfocus->commit();
            textfocus = this;
            edited = dragging = false;
            pendingrows = 0;
            buf.clearhistory();
            SETSTR(origval, buf.str());
            rectx = recty = recth = -1;
            ::textinput(true, TI_UI);
            ::keyrepeat(true, KR_UI);
            moved();
        }

        void clearfocus()
        {
            if(!isfocus()) return;
            textfocus = NULL;
            dragging = false;
            ended = endingby != ENDED_NONE ? endingby : ENDED_AWAY;
            endingby = ENDED_NONE;
            endedframe = textbuildframe;
            buf.setcaret(buf.caret);
            if(!area)
            {   // show a line from its start again once it's done with
                Clipper *c = getclipper();
                if(c && c->sizew) c->offsetx = 0;
            }
            ::textinput(false, TI_UI);
            ::keyrepeat(false, KR_UI);
        }

        void keepcaret()
        {
            textlost.id = id;
            textlost.caret = buf.caret;
            textlost.anchor = buf.anchor;
        }

        // takes the keyboard, carrying on from a field of the same variable that has it or went while it did
        void resume()
        {
            if(!id || isfocus() || (textfocus && textfocus->holdsfocus())) return;
            if(textfocus && textfocus->id == id)
            {
                textfocus->keepcaret();
                if(textfocus->pending) textfocus->writeback();
            }
            sync();
            setfocus();
            if(textlost.id != id) return;
            textlost.id = NULL;
            buf.setcaret(textlost.anchor);
            buf.setcaret(textlost.caret, true);
            moved();
        }

        void setfocusable(bool focusable) { canfocus = focusable; }

        virtual void commit()
        {
            if(!isfocus()) return;
            clearfocus();
            if(!immediate) queuewrite(); // an immediate field has written as it went, and the variable may have been changed since
        }

        virtual void cancel()
        {
            if(!isfocus()) return;
            clearfocus();
            if(origval) buf.set(origval);
            queuewrite(); // an immediate field has written as it went
        }

        const char *shown()
        {
            int len = buf.length();
            bool masked = (flags&FLAG_MASKED) != 0, trailing = multiline && len > 0 && buf.str()[len-1] == '\n';
            if(!masked && !trailing) return buf.str();
            display.setsize(0);
            if(masked) loopi(len) display.add('*');
            else display.put(buf.str(), len);
            if(trailing) display.add(' '); // the text renderer only starts the last line once something is on it
            display.add('\0');
            return display.getbuf();
        }

        struct fontscope
        {
            float oldscale;
            bool pushed;

            fontscope(TextField *f) : oldscale(curtextscale), pushed(f->fieldfont && pushfont(f->fieldfont)) { if(f->fieldfont) curtextscale = f->fieldtextscale; }
            ~fontscope()
            {
                if(pushed) popfont();
                curtextscale = oldscale;
            }
        };

        int indexat(float fx, float fy)
        {   // the caret position nearest a point, in font units
            const char *str = shown();
            int len = buf.length(), pos = text_visible(str, fx, fy, wrapw, TEXTFIELD_FLAGS, 1);
            if(pos < len)
            {
                float x1, y1, x2, y2;
                text_posf(str, pos, x1, y1, wrapw, TEXTFIELD_FLAGS, 1);
                text_posf(str, pos+1, x2, y2, wrapw, TEXTFIELD_FLAGS, 1);
                if(y1 == y2 && fx > (x1 + x2)*0.5f) pos++;
            }
            return clamp(pos, 0, len);
        }

        int hit(float cx, float cy)
        {
            fontscope fs(this);
            return indexat(cx/k - pad, cy/k);
        }

        void caretpos(float &cx, float &cy)
        {
            text_posf(shown(), buf.caret, cx, cy, wrapw, TEXTFIELD_FLAGS, 1);
        }

        Clipper *getclipper() const
        {
            for(Object *o = parent; o; o = o->parent)
            {
                if(o->isclip()) return (Clipper *)o;
                if(o->istype<Window>()) break;
            }
            return NULL;
        }

        void verticalmove()
        {   // up and down go by the rows as they are drawn, so wrapped lines are stepped through
            int rows = pendingrows;
            pendingrows = 0;
            float cx, cy;
            caretpos(cx, cy);
            if(goalx < 0) goalx = cx;
            float ty = cy + rows*FONTH;
            int pos;
            if(ty < 0) pos = 0;
            else if(ty >= texth) pos = buf.length();
            else pos = indexat(goalx, ty + FONTH*0.5f);
            buf.setcaret(pos, pendingextend);
            bump();
        }

        void followcaret()
        {   // nudge the enclosing clipper just enough to keep the caret in view
            Clipper *c = getclipper();
            if(!c || c->inverted) return;
            float ox = 0, oy = 0;
            for(Object *o = this; o && o != c; o = o->parent)
            {
                ox += o->lastx;
                oy += o->lasty;
            }
            float cx, cy;
            caretpos(cx, cy);
            cx = ox + (cx + pad)*k;
            cy = oy + cy*k;
            float rowh = FONTH*k, margin = min(FONTW*2*k, c->lastw*0.25f);
            if(c->sizeh || c->forced)
            {
                if(cy < c->offsety) c->offsety = max(cy, 0.f);
                else if(cy + rowh > c->offsety + c->lasth) c->offsety = cy + rowh - c->lasth;
            }
            if(c->sizew || c->forced)
            {
                if(cx - margin < c->offsetx) c->offsetx = max(cx - margin, 0.f);
                else if(cx + margin > c->offsetx + c->lastw) c->offsetx = cx + margin - c->lastw;
            }
        }

        int visiblerows()
        {
            Clipper *c = getclipper();
            float rowh = FONTH*k;
            return c && rowh > 0 ? max(int(c->lasth/rowh) - 1, 1) : 1;
        }

        void layout()
        {
            Object::layout();

            fieldfont = curfont;
            fieldtextscale = curtextscale;
            k = scale/FONTH;
            pad = FONTW/2;
            wrapw = area && !(flags&FLAG_NOWRAP) ? max(max(minw, lastw)/k - pad*2, FONTW) : 0;
            text_boundsf(shown(), textw, texth, 0, 0, wrapw, TEXTFIELD_FLAGS, 1);
            texth = max(texth, FONTH);

            if(isfocus())
            {
                if(pendingrows) verticalmove();
                if(followed != revision)
                {
                    followed = revision;
                    followcaret();
                }
            }

            w = max(w, max(minw, wrapw > 0 ? 0.f : (textw + pad*2)*k));
            h = max(h, max(minh, texth*k));
        }

        void drawrect(float x1, float y1, float x2, float y2)
        {
            gle::attribf(x1, y1);
            gle::attribf(x2, y1);
            gle::attribf(x2, y2);
            gle::attribf(x1, y2);
        }

        void drawselection(const char *str)
        {
            float x1, y1, x2, y2;
            text_posf(str, buf.selstart(), x1, y1, wrapw, TEXTFIELD_FLAGS, 1);
            text_posf(str, buf.selend(), x2, y2, wrapw, TEXTFIELD_FLAGS, 1);
            float right = max(textw, wrapw), rowh = FONTH;
            Shader *oldshader = Shader::lastshader;
            hudnotextureshader->set();
            gle::colorf(selcolour.val.r/255.f, selcolour.val.g/255.f, selcolour.val.b/255.f, selcolour.val.a/255.f * colors[0].val.a/255.f);
            gle::defvertex(2);
            gle::begin(GL_QUADS);
            if(y1 == y2) drawrect(pad + x1, y1, pad + x2, y1 + rowh);
            else
            {
                drawrect(pad + x1, y1, pad + max(right, x1), y1 + rowh);
                if(y2 > y1 + rowh) drawrect(pad, y1 + rowh, pad + right, y2);
                drawrect(pad, y2, pad + x2, y2 + rowh);
            }
            gle::end();
            (oldshader ? oldshader : hudshader)->set();
        }

        void drawcaret(const char *str)
        {
            if(uitextcaretblink && ((uitotalmillis - caretmillis)/uitextcaretblink)%2) return;
            float cx, cy;
            text_posf(str, buf.caret, cx, cy, wrapw, TEXTFIELD_FLAGS, 1);
            float cw = max(FONTH/16, 1/(k*hudh));
            Shader *oldshader = Shader::lastshader;
            hudnotextureshader->set();
            gle::colorf(caretcolour.val.r/255.f, caretcolour.val.g/255.f, caretcolour.val.b/255.f, caretcolour.val.a/255.f * colors[0].val.a/255.f);
            gle::defvertex(2);
            gle::begin(GL_QUADS);
            drawrect(pad + cx - cw*0.5f, cy, pad + cx + cw*0.5f, cy + FONTH);
            gle::end();
            (oldshader ? oldshader : hudshader)->set();
        }

        void settextrect(float sx, float sy)
        {   // where the OS puts its input window, such as an on-screen keyboard
            if(stype != SURFACE_FOREGROUND && stype != SURFACE_BACKGROUND) return;
            float cx, cy;
            caretpos(cx, cy);
            float aspect = hudw/float(hudh), x = (sx + (pad + cx)*k)/aspect*screenw, y = (sy + cy*k)*screenh, ch = FONTH*k*screenh;
            if(x == rectx && y == recty && ch == recth) return;
            rectx = x;
            recty = y;
            recth = ch;
            SDL_Rect r = { int(x), int(y), 1, max(int(ch), 1) };
            SDL_SetTextInputRect(&r);
        }

        void draw(float sx, float sy)
        {
            setupdraw(CHANGE_SHADER);

            pushhudtranslate(sx, sy, k);

            const char *str = shown();
            bool focus = isfocus();
            if(focus && buf.hasselection()) drawselection(str);

            textshader = hudtextshader;
            draw_text(str, pad, 0, colors[0].val.r, colors[0].val.g, colors[0].val.b, colors[0].val.a, TEXTFIELD_FLAGS, -1, wrapw, 1);
            textshader = NULL;

            if(focus) drawcaret(str);

            pophudmatrix();

            if(focus) settextrect(sx, sy);

            Object::draw(sx, sy);
        }

        bool target(float cx, float cy) { return true; }

        void press(float cx, float cy, bool inside)
        {
            if(!canfocus && !isfocus()) return;
            textfieldpressed = true;
            if(textfocus && textfocus != this && textfocus->holdsfocus()) return;
            int pos = hit(cx, cy);
            if(uitotalmillis - lastclick <= textdoubleclick && abs(pos - lastclickpos) <= 1) clicks = clicks%3 + 1;
            else clicks = 1;
            lastclick = uitotalmillis;
            lastclickpos = pos;
            bool wasfocus = isfocus();
            setfocus();
            if(wasfocus && clicks == 1 && getmodstate()&MOD_SHIFTS) buf.setcaret(pos, true);
            else switch(clicks)
            {
                case 2: buf.selectword(pos); break;
                case 3: buf.selectline(pos); break;
                default: buf.setcaret(pos); break;
            }
            dragging = clicks == 1;
            moved();
        }

        void hold(float cx, float cy, bool inside)
        {
            if(!dragging || !isfocus()) return;
            int pos = hit(cx, cy);
            if(pos == buf.caret) return;
            buf.setcaret(pos, true);
            moved();
        }

        void release(float cx, float cy, bool inside)
        {
            dragging = false;
        }

        void copy(bool cut)
        {
            if(!buf.hasselection() || flags&FLAG_MASKED) return;
            vector<char> sel;
            buf.getselection(sel);
            uchar *utf = new uchar[sel.length()*4 + 1];
            size_t len = encodeutf8(utf, sel.length()*4, (const uchar *)sel.getbuf(), sel.length());
            utf[len] = '\0';
            SDL_SetClipboardText((const char *)utf);
            delete[] utf;
            if(cut && buf.erase(TextBuffer::EDIT_BACK, false, uitotalmillis)) changed();
        }

        void paste()
        {
            char *str = pastetext();
            if(!str) return;
            if(buf.insert(str, -1, TextBuffer::EDIT_OTHER, uitotalmillis)) changed();
            delete[] str;
        }

        void tabto(int dir)
        {   // Tab confirms and moves to the next text field in the window
            Object *win = parent;
            while(win && !win->istype<Window>()) win = win->parent;
            static vector<TextField *> fields;
            fields.setsize(0);
            if(win) collectfields(win, fields);
            int idx = fields.find(this);
            commit();
            if(fields.length() < 2 || idx < 0) return;
            TextField *next = fields[(idx + dir + fields.length())%fields.length()];
            next->setfocus();
            next->buf.selectall();
        }

        static void collectfields(Object *o, vector<TextField *> &fields)
        {
            loopv(o->children)
            {
                Object *c = o->children[i];
                if(c->istype<TextField>())
                {
                    TextField *f = (TextField *)c;
                    if(f->canfocus && f->lastbuild == textbuildframe) fields.add(f);
                }
                collectfields(c, fields);
            }
        }

        virtual bool handlekey(int code, bool isdown)
        {
            if(code < 0) return false; // mouse buttons go through the usual state handling
            if(!isdown) return true;
            int mods = getmodstate(), millis = uitotalmillis;
            bool shift = (mods&MOD_SHIFTS) != 0, cmd = (mods&MOD_KEYS) != 0, skip = (mods&SKIP_KEYS) != 0;
            switch(code)
            {
                case SDLK_ESCAPE:
                    endingby = ENDED_ESCAPE;
                    if(multiline) commit();
                    else cancel();
                    endingby = ENDED_NONE;
                    break;
                case SDLK_KP_ENTER: endingby = ENDED_RETURN; commit(); endingby = ENDED_NONE; break;
                case SDLK_RETURN:
                    if(multiline && !cmd) { if(buf.insert("\n", 1, TextBuffer::EDIT_OTHER, millis)) changed(); }
                    else { endingby = ENDED_RETURN; commit(); endingby = ENDED_NONE; }
                    break;
                case SDLK_TAB:
                    if(multiline && flags&FLAG_TABS) { if(shift ? buf.unindent(millis) : buf.indent(millis)) changed(); }
                    else tabto(shift ? -1 : 1);
                    break;
                case SDLK_LEFT: case SDLK_RIGHT:
                    buf.move(skip ? TextBuffer::MOVE_WORD : TextBuffer::MOVE_CHAR, code == SDLK_LEFT ? -1 : 1, shift);
                    moved();
                    break;
                case SDLK_UP: case SDLK_DOWN: case SDLK_PAGEUP: case SDLK_PAGEDOWN:
                {
                    int dir = code == SDLK_UP || code == SDLK_PAGEUP ? -1 : 1;
                    if(!area)
                    {
                        buf.move(TextBuffer::MOVE_ALL, dir, shift);
                        moved();
                        break;
                    }
                    if(code == SDLK_PAGEUP || code == SDLK_PAGEDOWN) { fontscope fs(this); dir *= visiblerows(); }
                    pendingrows += dir;
                    pendingextend = shift;
                    break;
                }
                case SDLK_HOME: case SDLK_END:
                    buf.move(cmd ? TextBuffer::MOVE_ALL : TextBuffer::MOVE_LINE, code == SDLK_HOME ? -1 : 1, shift);
                    moved();
                    break;
                case SDLK_BACKSPACE: case SDLK_DELETE:
                    if(buf.erase(code == SDLK_BACKSPACE ? TextBuffer::EDIT_BACK : TextBuffer::EDIT_DELETE, skip, millis)) changed();
                    break;
                case SDLK_a: if(cmd) { buf.selectall(); moved(); } break;
                case SDLK_c: if(cmd) copy(false); break;
                case SDLK_x: if(cmd) copy(true); break;
                case SDLK_v: if(cmd) paste(); break;
                case SDLK_z: if(cmd && (shift ? buf.redo() : buf.undo())) changed(); break;
                case SDLK_y: if(cmd && buf.redo()) changed(); break;
            }
            return true;
        }

        virtual bool handletext(const char *str, int len)
        {
            if(buf.insert(str, len, TextBuffer::EDIT_TYPE, uitotalmillis)) changed();
            return true;
        }

        int count() const { return isfocus() ? buf.length() : -1; }

        // whether an object the field is somewhere inside was clicked and keeps it
        bool keptby(const Object *kept) const
        {
            if(kept) for(const Object *o = parent; o; o = o->parent) if(o == kept) return true;
            return false;
        }

        bool haskeeper() const
        {
            for(const Object *o = parent; o; o = o->parent) if(o->textfieldkeep) return true;
            return false;
        }

        // how the field let go of the keyboard, given only in the build after it did
        int endedhow() const { return endedframe >= 0 && endedframe == textbuildframe - 1 ? ended : ENDED_NONE; }
    };

    ICOMMAND(IDF_SAFE, uitextfield, "rfefiesii", (ident *var, float *minw, uint *onchange, float *scale, int *immediate, uint *children, char *keyfilter, int *limit, int *flags),
        BUILD(TextField, o, o->setup(var, *minw*uiscale, 0, onchange, (*scale <= 0 ? 1 : *scale)*uiscale*uitextscale, *immediate != 0, keyfilter, *limit, *flags, false), children));

    ICOMMAND(IDF_SAFE, uitextarea, "rffiefiesi", (ident *var, float *minw, float *minh, int *limit, uint *onchange, float *scale, int *immediate, uint *children, char *keyfilter, int *flags),
        BUILD(TextField, o, o->setup(var, *minw*uiscale, *minh*uiscale, onchange, (*scale <= 0 ? 1 : *scale)*uiscale*uitextscale, *immediate != 0, keyfilter, *limit, *flags, true), children));

    // the Console's line: a text field over the console's own buffer, which holds the keyboard while the console is open
    struct ConsoleField : TextField
    {
        int seenrevision;

        ConsoleField() : TextField(&consoleline), seenrevision(-1) {}

        static const char *typestr() { return "#ConsoleField"; }
        const char *gettype() const { return typestr(); }

        void setup(float minw_, float scale_)
        {
            TextField::setup(NULL, minw_, 0, NULL, scale_, false, NULL, 0, FLAG_NOLINES, true);
            canfocus = consolemillis > 0; // not while it's closing, or the keyboard would go to a line nobody runs
            if(!canfocus && isfocus()) clearfocus();
            if(seenrevision != consolerevision)
            {   // the console replaced the line, such as from the history
                seenrevision = consolerevision;
                moved();
            }
            if(consolemillis > 0 && !isfocus()) setfocus();
        }

        bool holdsfocus() const { return consolemillis > 0; }
        void commit() { if(!holdsfocus()) clearfocus(); }
        void cancel() { if(!holdsfocus()) clearfocus(); }
    };

    ICOMMAND(0, uiconsolefield, "ffe", (float *minw, float *scale, uint *children),
        BUILD(ConsoleField, o, o->setup(*minw*uiscale, (*scale <= 0 ? 1 : *scale)*uiscale*uitextscale), children));

    static inline bool consolefocused() { return textfocus && textfocus->istype<ConsoleField>(); }

    // opening the console confirms any other text field, closing it lets the keyboard go
    void consolefocus(bool on)
    {
        if(on) { if(textfocus && !consolefocused()) textfocus->commit(); }
        else if(consolefocused()) textfocus->clearfocus();
    }

    void consolekey(int code, bool isdown)
    {
        if(consolefocused()) textfocus->handlekey(code, isdown);
    }

    UICMDT(TextField, textfield, isfocus, "", (), intret(o->isfocus()));
    UICMDT(TextField, textfield, setfocus, "", (), o->setfocus());
    UICMDT(TextField, textfield, resume, "", (), o->resume());
    UICMDT(TextField, textfield, setfocusable, "i", (int *focusable), o->setfocusable(*focusable != 0));
    UICMDT(TextField, textfield, getcount, "", (), intret(o->count()));
    UICMDT(TextField, textfield, ended, "", (), intret(o->endedhow()));
    UICMDT(TextField, textfield, selectall, "", (), { if(o->isfocus()) { o->buf.selectall(); o->moved(); } });
    UICMDT(TextField, textfield, selcolour, "i", (int *c), o->selcolour = Color(*c));
    UICMDT(TextField, textfield, caretcolour, "i", (int *c), o->caretcolour = Color(*c));

    static int textfocussurface() { return textfocus ? textfocus->stype : -1; }

    // after building: a focused field that wasn't built this time has lost its window, and writes are flushed for fields not built
    static void checktextfields()
    {
        if(textfocus && textfocus->lastbuild != textbuildframe)
        {
            textfocus->keepcaret();
            textfocus->commit();
        }
        loopvrev(textpending)
        {
            if(!textpending.inrange(i)) continue;
            TextField *f = textpending[i];
            if(f->lastbuild != textbuildframe) f->writeback();
        }
    }

    struct KeyCatcher : Target
    {
        static KeyCatcher *focus;

        ident *id;
        int pressedkey;

        // Workaround to prevent the focusing event from being treated as a keypress
        int focusmillis, keymillis;

        KeyCatcher() : id(NULL), pressedkey(0) {}
        ~KeyCatcher() { if(inputsteal == this) inputsteal = NULL; }

        bool iskeycatcher() const { return true; }

        static const char *typestr() { return "#KeyCatcher"; }
        const char *gettype() const { return typestr(); }

        bool target(float cx, float cy) { return true; }

        void setup(ident *id_, float minw, float minh, uint *onkey)
        {
            Target::setup(minw, minh);

            id = id_;
            if(isfocus() && pressedkey && keymillis > focusmillis)
            {
                setsval(id, getkeyname(pressedkey), onkey);
                pressedkey = 0;
                clearfocus();
            }
        }

        void prepare()
        {
            if(!inputsteal && isfocus()) inputsteal = this;

            Object::prepare();
        }

        static void setfocus(KeyCatcher *kc)
        {
            if(focus == kc) return;
            focus = kc;
            if(kc)
            {
                inputsteal = kc;
                kc->focusmillis = uitotalmillis;
            }
        }
        void setfocus() { setfocus(this); }
        void clearfocus() { if(focus == this) setfocus(NULL); }
        bool isfocus() const { return focus == this; }

        void press(float cx, float cy, bool inside)
        {
            setfocus();
        }

        bool key(int code, bool isdown)
        {
            if(Object::key(code, isdown)) return true;
            if(!isfocus()) return false;
            switch(code)
            {
                case SDLK_ESCAPE:
                    return true;
            }
            return true;
        }

        bool rawkey(int code, bool isdown)
        {
            if(Object::rawkey(code, isdown)) return true;
            if(!isfocus() || !isdown) return false;
            if(code == SDLK_ESCAPE) clearfocus();
            else
            {
                pressedkey = code;
                keymillis = uitotalmillis;
            }
            return true;
        }
    };

    KeyCatcher *KeyCatcher::focus = NULL;
    ICOMMAND(IDF_SAFE, uikeycatcher, "rffee", (ident *var, float *minw, float *minh, uint *onkey,
        uint *children),
        BUILD(KeyCatcher, o, o->setup(var, *minw, *minh, onkey), children));

    UICMDT(KeyCatcher, keycatcher, isfocus, "", (), intret(o->isfocus()));
    UICMDT(KeyCatcher, keycatcher, setfocus, "", (), o->setfocus());

    // a text field that takes the names of the keys pressed instead of typing
    struct KeyField : TextField
    {
        enum { MODE_MULTI = 0, MODE_COMBO };

        static const char *typestr() { return "#KeyField"; }
        const char *gettype() const { return typestr(); }

        int fieldmode;

        KeyField() : fieldmode(MODE_MULTI) {}

        void setup(ident *id_, float minw_, uint *onchange_, float scale_, int mode)
        {
            TextField::setup(id_, minw_, 0, onchange_, scale_, false, NULL, 0, 0, false);
            fieldmode = mode;
        }

        void press(float cx, float cy, bool inside)
        {
            if(!canfocus && !isfocus()) return;
            textfieldpressed = true;
            if(isfocus()) return;
            setfocus();
            buf.set("");
            changed();
        }

        void hold(float cx, float cy, bool inside) {}

        void insertkey(int code)
        {
            int mods = getmodstate();
            bool modifier = code == SDLK_LCTRL || code == SDLK_RCTRL || code == SDLK_LALT || code == SDLK_RALT || code == SDLK_LSHIFT || code == SDLK_RSHIFT;
            if(fieldmode == MODE_COMBO && modifier) return; // a combination waits for the key the modifiers go with

            const char *keyname = getkeyname(code);
            if(!keyname) return;

            if(!buf.empty())
            {
                if(fieldmode == MODE_MULTI) buf.move(TextBuffer::MOVE_ALL, 1);
                else buf.selectall();
                if(fieldmode == MODE_MULTI) buf.insert(" ");
            }
            else buf.selectall();

            if(fieldmode == MODE_COMBO)
            {
                if(mods&MOD_KEYS) buf.insert("CTRL+");
                if(mods&MOD_ALTS) buf.insert("ALT+");
                if(mods&MOD_SHIFTS) buf.insert("SHIFT+");
            }
            buf.insert(keyname);
            changed();

            if(fieldmode == MODE_COMBO) commit();
        }

        bool handlekey(int code, bool isdown)
        {
            if(!isdown) return true;
            if(code == SDLK_ESCAPE) commit();
            else insertkey(code);
            return true;
        }

        bool handletext(const char *str, int len) { return true; }
    };

    ICOMMAND(IDF_SAFE, uikeyfield, "rfefe", (ident *var, float *minw, uint *onchange, float *scale, uint *children),
        BUILD(KeyField, o, o->setup(var, *minw*uiscale, onchange, (*scale <= 0 ? 1 : *scale)*uiscale*uitextscale, KeyField::MODE_MULTI), children));

    ICOMMAND(IDF_SAFE, uicombokeyfield, "rfefe", (ident *var, float *minw, uint *onchange, float *scale, uint *children),
        BUILD(KeyField, o, o->setup(var, *minw*uiscale, onchange, (*scale <= 0 ? 1 : *scale)*uiscale*uitextscale, KeyField::MODE_COMBO), children));

    struct AxisView : Filler
    {
        void startdraw()
        {
            hudnotextureshader->set();

            gle::defvertex();
            gle::defcolor();
        }

        void draw(float sx, float sy)
        {
            setupdraw(CHANGE_SHADER);

            pushhudmatrix();
            matrix4 axismatrix, axisprojmatrix;
            axismatrix.identity();

            axismatrix.translate(0, 0, -0.5f);
            axismatrix.rotate_around_y(camera1->roll*RAD);
            axismatrix.rotate_around_x((camera1->pitch+90)*-RAD);
            axismatrix.rotate_around_z(camera1->yaw*RAD);

            axisprojmatrix.perspective(25, w/h, 0.1f, 10.0f);
            hudmatrix.muld(axisprojmatrix, axismatrix);
            flushhudmatrix();

            float hudaspect = hudw/float(hudh);
            glViewport(hudw*sx*(1/hudaspect), hudh*(1.0f-(sy+h)), hudw*w*(1/hudaspect), hudh*h);

            glLineWidth(4);

            const float offset = 0.08;

            const vec vbo[12][2] = {
                { vec(0,       0,       0),       vec(0.25f, 0.25f, 0.5f ) }, // -Z
                { vec(0,       0,       -offset), vec(0.25f, 0.25f, 0.5f ) },

                { vec(0,       0,       0),       vec(0.5f,  0.25f, 0.25f) }, // -X
                { vec(offset,  0,       0),       vec(0.5f,  0.25f, 0.25f) },
                { vec(0,       0,       0),       vec(1,     0,     0    ) }, // X
                { vec(-offset, 0,       0),       vec(1,     0,     0    ) },

                { vec(0,       0,       0),       vec(0.25f, 0.5f,  0.25f) }, // -Y
                { vec(0,       -offset, 0),       vec(0.25f, 0.5f,  0.25f) },
                { vec(0,       0,       0),       vec(0,     1,     0    ) }, // Y
                { vec(0,       offset,  0),       vec(0,     1,     0    ) },

                { vec(0,       0,       0),       vec(0,     0,     1    ) }, // Z
                { vec(0,       0,       offset),  vec(0,     0,     1    ) }
            };

            gle::begin(GL_LINES);

            if(camera1->pitch > 0) loopirev(12) loopj(2) gle::attrib(vbo[i][j]);
            else loopi(12) loopj(2) gle::attrib(vbo[i][j]);

            gle::end();

            glLineWidth(1);
            glViewport(0, 0, hudw, hudh);

            pophudmatrix();

            Object::draw(sx, sy);
        }
    };

    ICOMMAND(IDF_SAFE, uiaxisview, "ffe", (float *minw, float *minh, uint *children),
        BUILD(AxisView, o, o->setup(*minw*uiscale, *minh*uiscale), children));

    struct Preview : Target
    {
        float yaw, pitch, roll, fov;
        vec skycol, suncol, sundir, excol, exdir, translate, rimcol;
        float offsetx, offsety, offsetyaw, offsetpitch, rimsharp, glow, viewlightpitch;
        bool dragging, interact, viewlight, empty;
        int arrived;

        Preview() : empty(false), arrived(0) { resetoffset(); }

        // how much of the picture shows, which fades in once there's something in it, having been drawn with nothing
        float fadein(bool there)
        {
            if(!there) { empty = true; return 1; }
            if(empty) { empty = false; arrived = max(int(getclockticks()), 1); }
            return arrivefade(arrived);
        }

        void resetoffset() { offsetx = offsety = offsetyaw = offsetpitch = 0; dragging = false; }

        void setup(float minw_ = 0, float minh_ = 0, float yaw_ = -1, float pitch_ = -15, float roll_ = 0, float fov_ = 0, const vec &skycol_ = vec(0.1f, 0.1f, 0.1f), const vec &suncol_ = vec(0.6f, 0.6f, 0.6f), const vec &sundir_ = vec(0, -1, 2), const vec &excol_ = vec(0.f, 0.f, 0.f), const vec &exdir_ = vec(0, 0, 0), const Color &color_ = Color(colourwhite))
        {
            Target::setup(minw_, minh_, color_);
            yaw = yaw_;
            pitch = pitch_;
            roll = roll_;
            fov = fov_;
            skycol = skycol_;
            suncol = suncol_;
            sundir = sundir_;
            excol = excol_;
            exdir = exdir_;
            interact = viewlight = false;
            viewlightpitch = 0;
            translate = vec(0, 0, 0);
            rimcol = vec(0, 0, 0);
            rimsharp = 3;
            glow = 0;
        }

        bool ispreview() const { return true; }

        // a world light direction, or with viewlight, the direction a camera at viewlightpitch sees it from, kept as the preview's camera turns
        // called between modelpreview::start and end, while cammatrix is the preview camera's
        vec lightdir(const vec &dir) const
        {
            if(!viewlight || dir.iszero()) return dir;
            matrix4 anchor = viewmatrix;
            anchor.rotate_around_x(viewlightpitch*-RAD);
            vec view, world;
            anchor.transformnormal(dir, view);
            cammatrix.transposedtransformnormal(view, world);
            return world;
        }

        void startdraw()
        {
            glDisable(GL_BLEND);
            disableclip();
        }

        void enddraw()
        {
            glEnable(GL_BLEND);
            enableclip();
        }

        void hold(float cx, float cy, bool inside)
        {
            if(!interact) return;
            float rx = (cx - x) / w, ry = (cy - y) / h;
            if(rx < 0 || rx > 1 || ry < 0 || ry > 1) return;
            if(!dragging || rx != offsetx || ry != offsety)
            {
                if(dragging)
                {
                    float qx = offsetx - rx, qy = offsety - ry;
                    offsetyaw += qx * 360.f;
                    offsetpitch += qy * 180.f;
                }
                offsetx = rx;
                offsety = ry;
                dragging = true;
            }
        }

        void release(float cx, float cy, bool inside)
        {
            offsetx = 0;
            offsety = 0;
            dragging = false;
        }
    };

    UICMDT(Preview, preview, skycol, "i", (int *c), o->skycol = vec::fromcolor(*c));
    UICMDT(Preview, preview, suncol, "i", (int *c), o->suncol = vec::fromcolor(*c));
    UICMDT(Preview, preview, sundir, "fff", (float *x, float *y, float *z), o->sundir = vec(*x, *y, *z));
    UICMDT(Preview, preview, excol, "i", (int *c), o->excol = vec::fromcolor(*c));
    UICMDT(Preview, preview, exdir, "fff", (float *x, float *y, float *z), o->exdir = vec(*x, *y, *z));
    UICMDT(Preview, preview, rim, "if", (int *c, float *n), { o->rimcol = vec::fromcolor(*c); o->rimsharp = *n > 0 ? *n : 3; });
    UICMDT(Preview, preview, glow, "f", (float *n), o->glow = max(*n, 0.0f));
    UICMDT(Preview, preview, yaw, "f", (float *n), o->yaw = *n);
    UICMDT(Preview, preview, pitch, "f", (float *n), o->pitch = *n);
    UICMDT(Preview, preview, roll, "f", (float *n), o->roll = *n);
    UICMDT(Preview, preview, fov, "f", (float *n), o->fov = *n);
    UICMDT(Preview, preview, interact, "i", (int *c), o->interact = *c != 0);
    UICMDT(Preview, preview, viewlight, "f", (float *n), { o->viewlight = true; o->viewlightpitch = *n; });
    UICMDT(Preview, preview, resetoffset, "", (void), o->resetoffset());
    UICMDT(Preview, preview, translate, "fff", (float *x, float *y, float *z), o->translate = vec(*x, *y, *z));

    #define MAXPREVIEWATTACH 16

    struct ModelPreview : Preview
    {
        struct attachment
        {
            char *tag, *name;

            attachment() : tag(NULL), name(NULL) {}
            ~attachment() { DELETEA(tag); DELETEA(name); }
        };

        char *name;
        modelstate mdl;
        vector<attachment> attached; // given again each time the UI is built
        float zoom, panx, panz, hudfov;
        float panfromx, panfromy;
        bool panning;
        int animtime;

        ModelPreview() : name(NULL) { resetoffset(); }
        ~ModelPreview() { delete[] name; }

        void resetoffset()
        {
            Preview::resetoffset();
            zoom = 1;
            panx = panz = 0;
            panning = false;
        }

        void setup(const char *name_, const char *animspec, float scale_, float blend_, float minw_, float minh_, float yaw_ = -1, float pitch_ = -15, float roll_ = 0, float fov_ = 20, const vec &skycol_ = vec(0.1f, 0.1f, 0.1f), const vec &suncol_ = vec(0.6f, 0.6f, 0.6f), const vec &sundir_ = vec(0, -1, 2), const vec &excol_ = vec(0.f, 0.f, 0.f), const vec &exdir_ = vec(0, 0, 0))
        {
            mdl.reset();

            Preview::setup(minw_, minh_, yaw_, pitch_, roll_, fov_, skycol_, suncol_, sundir_, excol_, exdir_);
            SETSTR(name, name_);

            setanim(animspec);
            mdl.size = scale_;
            mdl.color = vec4(1, 1, 1, blend_);
            attached.shrink(0); // which frees their names
            hudfov = 0;
            animtime = -1;
        }

        void attach(const char *tag, const char *name_)
        {
            if(!*tag || !*name_ || attached.length() >= MAXPREVIEWATTACH) return;
            attachment &a = attached.add();
            a.tag = newstring(tag);
            a.name = newstring(name_);
        }

        void scrollup(float cx, float cy, bool inside) { if(interact) zoom = max(zoom/1.1f, 0.05f); }
        void scrolldown(float cx, float cy, bool inside) { if(interact) zoom = min(zoom*1.1f, 20.0f); }

        // dragging with the other button slides the model across the view
        void althold(float cx, float cy, bool inside)
        {
            if(!interact) return;
            float rx = (cx - x) / w, ry = (cy - y) / h;
            if(rx < 0 || rx > 1 || ry < 0 || ry > 1) return;
            if(panning)
            {   // the camera looks along y, so moving right on screen is towards -x
                panx -= rx - panfromx;
                panz -= ry - panfromy;
            }
            panfromx = rx;
            panfromy = ry;
            panning = true;
        }

        void altrelease(float cx, float cy, bool inside) { panning = false; }

        static const char *typestr() { return "#ModelPreview"; }
        const char *gettype() const { return typestr(); }
        bool ismodelpreview() const { return true; }

        void setanim(const char *animspec)
        {
            mdl.anim = ANIM_ALL;
            if(animspec[0])
            {
                if(isdigit(animspec[0]))
                {
                    mdl.anim = parseint(animspec);
                    if(mdl.anim >= 0) mdl.anim %= ANIM_INDEX;
                    else mdl.anim = ANIM_ALL;
                }
                else
                {
                    vector<int> anims;
                    game::findanims(animspec, anims);
                    if(anims.length()) mdl.anim = anims[0];
                }
            }
            mdl.anim |= ANIM_LOOP;
        }

        void draw(float sx, float sy)
        {
            if(!loadedshaders) { Object::draw(sx, sy); return; }

            setupdraw(CHANGE_SHADER);

            int sx1, sy1, sx2, sy2;
            bool hasclipstack = clipstack.length() > 0;
            window->calcscissor(sx, sy, sx+w, sy+h, sx1, sy1, sx2, sy2, false);
            // seen as the first person camera sees it, from where the model is drawn and through its horizontal field of view
            float viewfov = hudfov > 0 ? 2*atan2f(tanf(hudfov/2*RAD), (sx2-sx1)/float(max(sy2-sy1, 1)))/RAD : fov,
                  viewpitch = hudfov > 0 ? pitch : pitch+offsetpitch;
            modelpreview::start(sx1, sy1, sx2-sx1, sy2-sy1, viewpitch, roll, viewfov, false, hasclipstack, translate);
            model *m = loadmodel(name);
            if(m)
            {
                vec center, radius;
                m->boundbox(center, radius);
                float span = max(radius.magnitude(), 1.0f)*2*zoom;
                vec pan = vec(panx*span, 0, panz*span).rotate_around_x(viewpitch*RAD);
                if(hudfov > 0)
                {
                    mdl.o = pan;
                    mdl.yaw = 0;
                    mdl.pitch = viewpitch;
                }
                else
                {
                    if(yaw >= 0) mdl.yaw = yaw;
                    mdl.o = calcmodelpreviewpos(radius, mdl.yaw).mul(zoom).sub(center).add(pan);
                    mdl.yaw += offsetyaw;
                }
                if(animtime >= 0)
                {   // held at a time into the animation
                    mdl.anim = (mdl.anim&~ANIM_LOOP)|ANIM_SETTIME;
                    mdl.basetime = animtime;
                }
                modelattach a[MAXPREVIEWATTACH+1];
                loopv(attached) a[i] = modelattach(attached[i].tag, attached[i].name, mdl.anim, mdl.basetime);
                mdl.attached = attached.length() ? a : NULL;
                rendermodel(name, mdl);
                mdl.attached = NULL;
            }
            if(hasclipstack) clipstack.last().scissor();
            modelpreview::end(renderfbo, skycol, suncol, lightdir(sundir), excol, lightdir(exdir), fadein(m != NULL), vec4(rimcol, rimsharp), glow);

            Object::draw(sx, sy);
        }
    };

    ICOMMAND(IDF_SAFE, uimodelpreview, "ssffffe", (char *model, char *animspec, float *scale, float *blend, float *minw, float *minh, uint *children),
        BUILD(ModelPreview, o, o->setup(model, animspec, *scale, *blend, *minw*uiscale, *minh*uiscale), children));

    UICMDT(ModelPreview, modelpreview, file, "s", (const char *s), SETSTR(o->name, s));
    UICMDT(ModelPreview, modelpreview, attach, "ss", (const char *tag, const char *s), o->attach(tag, s));
    UICMDT(ModelPreview, modelpreview, hudview, "f", (float *n), o->hudfov = clamp(*n, 0.0f, 150.0f));
    UICMDT(ModelPreview, modelpreview, animtime, "i", (int *n), o->animtime = *n);
    UICMDT(ModelPreview, modelpreview, anim, "s", (const char *s), o->setanim(s));
    UICMDT(ModelPreview, modelpreview, scale, "f", (float *n), o->mdl.size = *n);
    UICMDT(ModelPreview, modelpreview, skycol, "i", (int *c), o->skycol = vec::fromcolor(*c));
    UICMDT(ModelPreview, modelpreview, suncol, "i", (int *c), o->suncol = vec::fromcolor(*c));
    UICMDT(ModelPreview, modelpreview, sundir, "fff", (float *x, float *y, float *z), o->sundir = vec(*x, *y, *z));
    UICMDT(ModelPreview, modelpreview, excol, "i", (int *c), o->excol = vec::fromcolor(*c));
    UICMDT(ModelPreview, modelpreview, exdir, "fff", (float *x, float *y, float *z), o->exdir = vec(*x, *y, *z));
    UICMDT(ModelPreview, modelpreview, yaw, "f", (float *n), o->yaw = *n);
    UICMDT(ModelPreview, modelpreview, pitch, "f", (float *n), o->pitch = *n);
    UICMDT(ModelPreview, modelpreview, roll, "f", (float *n), o->roll = *n);
    UICMDT(ModelPreview, modelpreview, fov, "f", (float *n), o->fov = *n);
    UICMDT(ModelPreview, modelpreview, interact, "i", (int *c), o->interact = *c != 0);
    UICMDT(ModelPreview, modelpreview, resetoffset, "", (void), o->resetoffset());
    UICMDT(ModelPreview, modelpreview, colour, "fffg", (float *r, float *g, float *b, float *a), o->mdl.color = vec4(*r, *g, *b, *a >= 0 ? *a : 1.f));
    UICMDT(ModelPreview, modelpreview, basetime, "bb", (int *b, int *c), o->mdl.basetime = *b >= 0 ? *b : uilastmillis; o->mdl.basetime2 = *c >= 0 ? *c : 0);
    UICMDT(ModelPreview, modelpreview, material, "iiii", (int *mat, int *r, int *g, int *b), if(*mat >= 0 && *mat < MAXMDLMATERIALS) o->mdl.material[*mat] = bvec(*r, *g, *b));
    UICMDT(ModelPreview, modelpreview, materialcol, "ii", (int *mat, int *c), if(*mat >= 0 && *mat < MAXMDLMATERIALS) o->mdl.material[*mat] = bvec::fromcolor(*c));
    UICMDT(ModelPreview, modelpreview, streak, "fffffff", (float *r, float *g, float *b, float *progress, float *bright, float *sharp, float *glow), o->mdl.streak = vec4(*r, *g, *b, *bright); o->mdl.streakprogress = *progress; o->mdl.streakshape = vec2(*sharp, *glow));
    UICMDT(ModelPreview, modelpreview, matbright, "ffff", (float *x, float *y, float *z, float *w), o->mdl.matbright = vec4(*x, *y, *z, *w));
    UICMDT(ModelPreview, modelpreview, mixer, "s", (const char *texname), o->mdl.mixer = textureload(texname, 3, true, false, false, TEXKIND_DATA));

    struct PlayerPreview : Preview
    {
        float scale, blend;
        char *actions;
        matrix4 lastmatrix;
        animinterpinfo animinterp[MAXANIMPARTS];
        playerlook look;
        vector<vec> tags;
        vec origin;

        PlayerPreview() : actions(NULL), origin(0, 0, 0) { resetoffset(); }
        ~PlayerPreview() { delete[] actions; }

        void setup(float scale_, float blend_, float minw_, float minh_, const char *actions_, float yaw_ = -1, float pitch_ = -15, float roll_ = 0, float fov_ = 20, const vec &skycol_ = vec(0.1f, 0.1f, 0.1f), const vec &suncol_ = vec(0.6f, 0.6f, 0.6f), const vec &sundir_ = vec(0, -1, 2), const vec &excol_ = vec(0.f, 0.f, 0.f), const vec &exdir_ = vec(0, 0, 0))
        {
            Preview::setup(minw_, minh_, yaw_, pitch_, roll_,fov_, skycol_, suncol_, sundir_, excol_, exdir_);
            scale = scale_;
            blend = blend_;
            SETSTR(actions, actions_);
        }

        static const char *typestr() { return "#PlayerPreview"; }
        const char *gettype() const { return typestr(); }

        void draw(float sx, float sy)
        {
            if(!loadedshaders) { Object::draw(sx, sy); return; }

            setupdraw(CHANGE_SHADER);

            int sx1, sy1, sx2, sy2;
            bool hasclipstack = clipstack.length() > 0;
            window->calcscissor(sx, sy, sx+w, sy+h, sx1, sy1, sx2, sy2, false);

            // load everything up front even while invisible, so it doesn't stall the frame it appears
            game::prepareplayerpreview(actions, &look);

            // previews can't draw transparent models, so the blend fades the composited result instead
            float opacity = colors[0].val.a/255.0f*blend;
            if(opacity <= 0) { Object::draw(sx, sy); return; }

            modelpreview::start(sx1, sy1, sx2-sx1, sy2-sy1, pitch+offsetpitch, roll, fov, false, hasclipstack, translate);
            vec4 color = colors[0].val.tocolor4();
            color.a = 1;
            bool there = game::renderplayerpreview(scale, color, actions, yaw, offsetyaw, animinterp, &look);
            if(hasclipstack) clipstack.last().scissor();
            // Steal the matrix for calculating positions on the model
            lastmatrix = camprojmatrix;

            modelpreview::end(renderfbo, skycol, suncol, lightdir(sundir), excol, lightdir(exdir), opacity*fadein(there), vec4(rimcol, rimsharp), glow);
            game::endplayerpreview(animinterp, tags, origin, &look);

            Object::draw(sx, sy);
        }

        vec tagpos(int tag, bool relative = false)
        {
            if(!tags.inrange(tag)) return vec(0, 0, 0);
            return relative ? vec(origin).sub(tags[tag]) : tags[tag];
        }

        vec2 vanityscreenpos(int vanity)
        {
            vec pos2d;
            lastmatrix.transform(tagpos(vanity), pos2d);
            if(pos2d.z <= 0) return vec2(0, 0);

            pos2d.div(pos2d.z);

            int sx1, sy1, sx2, sy2;
            window->calcscissor(lastsx, lastsy, lastsx+lastw, lastsy+lasth, sx1, sy1, sx2, sy2, false);

            pos2d.add(vec(1.0f, 1.0f, 0.0f)).mul(vec(0.5f, 0.5f, 0.0f));
            pos2d.y = 1.0f - pos2d.y;
            pos2d.mul(vec((sx2-sx1)/(float)hudw, (sy2-sy1)/(float)hudh, 0.0f));

            // Correct for uiaspect
            pos2d.x *= hudw/(float)hudh;

            return vec2(pos2d.x, pos2d.y);
        }

        vec vanitypos(int vanity) { return tagpos(vanity, true); }
    };

    ICOMMAND(IDF_SAFE, uiplayerpreview, "ffffse", (float *scale, float *blend, float *minw, float *minh, char *actions, uint *children),
        BUILD(PlayerPreview, o, o->setup(*scale, *blend, *minw*uiscale, *minh*uiscale, actions), children));

    UICMD(PlayerPreview, playerpreview, vanityscreenpos, "i", (int *vanity),
    {
        vec2 pos = o->vanityscreenpos(*vanity);
        defformatbigstring(str, "%f %f", pos.x, pos.y);
        result(str);
    });

    UICMD(PlayerPreview, playerpreview, vanitypos, "i", (int *vanity),
    {
        vec pos = o->vanitypos(*vanity);
        defformatbigstring(str, "%f %f %f", pos.x, pos.y, pos.z);
        result(str);
    });

    // draws the mist around one of the menu background's figures at this point in the draw order, just after that figure
    struct BackgroundMist : Object
    {
        int figure;

        void setup(int figure_)
        {
            Object::setup();
            figure = figure_;
        }

        static const char *typestr() { return "#BackgroundMist"; }
        const char *gettype() const { return typestr(); }

        void startdraw() { disableclip(); }
        void enddraw() { enableclip(); setblend(blendtype, blendsep, true); }

        void draw(float sx, float sy)
        {
            changedraw(CHANGE_SHADER);
            drawbackgroundmist(figure);
            Object::draw(sx, sy);
        }
    };

    ICOMMAND(IDF_SAFE, uibackgroundmist, "ie", (int *figure, uint *children), BUILD(BackgroundMist, o, o->setup(*figure), children));

    struct PrefabPreview : Preview
    {
        char *name;
        float blend;

        PrefabPreview() : name(NULL) { resetoffset(); }
        ~PrefabPreview() { delete[] name; }

        void setup(const char *name_, const Color &color_, float blend, float minw_, float minh_, float yaw_ = -1, float pitch_ = -15, float roll_ = 0, float fov_ = 20, const vec &skycol_ = vec(0.1f, 0.1f, 0.1f), const vec &suncol_ = vec(0.6f, 0.6f, 0.6f), const vec &sundir_ = vec(0, -1, 2), const vec &excol_ = vec(0.f, 0.f, 0.f), const vec &exdir_ = vec(0, 0, 0))
        {
            Preview::setup(minw_, minh_, yaw_, pitch_, roll_, fov_, skycol_, suncol_, sundir_, excol_, exdir_, color_);
            SETSTR(name, name_);
        }

        static const char *typestr() { return "#PrefabPreview"; }
        const char *gettype() const { return typestr(); }

        void draw(float sx, float sy)
        {
            Object::draw(sx, sy);

            if(!loadedshaders) return;

            setupdraw(CHANGE_SHADER);

            int sx1, sy1, sx2, sy2;
            bool hasclipstack = clipstack.length() > 0;
            window->calcscissor(sx, sy, sx+w, sy+h, sx1, sy1, sx2, sy2, false);
            modelpreview::start(sx1, sy1, sx2-sx1, sy2-sy1, pitch, roll, fov, false, hasclipstack);
            previewprefab(name, colors[0].val.tocolor(), blend*(colors[0].val.a/255.f), yaw, offsetyaw);
            if(hasclipstack) clipstack.last().scissor();
            modelpreview::end(renderfbo, skycol, suncol, lightdir(sundir), excol, lightdir(exdir), 1, vec4(rimcol, rimsharp), glow);
        }
    };

    ICOMMAND(0, uiprefabpreview, "sifffe", (char *prefab, int *colour, float *blend, float *minw, float *minh, uint *children),
        BUILD(PrefabPreview, o, o->setup(prefab, Color(*colour), *blend, *minw*uiscale, *minh*uiscale), children));

    struct SlotViewer : Target
    {
        int index;

        void setup(int index_, float minw_ = 0, float minh_ = 0)
        {
            Target::setup(minw_, minh_, Color(colourwhite));
            index = index_;
        }

        static const char *typestr() { return "#SlotViewer"; }
        const char *gettype() const { return typestr(); }

        void previewslot(Slot &slot, VSlot &vslot, float x, float y)
        {
            if(!loadedshaders || slot.sts.empty()) return;
            VSlot *layer = NULL;
            Texture *t = NULL, *glowtex = NULL, *layertex = NULL, *detailtex = NULL;
            if(slot.loaded)
            {
                t = slot.sts[0].t;
                if(t == notexture) return;
                Slot &slot = *vslot.slot;
                if(slot.texmask&(1<<TEX_GLOW)) { loopvj(slot.sts) if(slot.sts[j].type==TEX_GLOW) { glowtex = slot.sts[j].t; break; } }
                if(vslot.layer)
                {
                    layer = &lookupvslot(vslot.layer);
                    if(!layer->slot->sts.empty()) layertex = layer->slot->sts[0].t;
                }
            }
            else
            {
                if(!slot.thumbnail)
                {
                    if(uiclockticks - lastthumbnail < uislotviewtime) t = textureload(uiloadtex);
                    else
                    {
                        slot.loadthumbnail();
                        lastthumbnail = uiclockticks;
                    }
                }
                if(slot.thumbnail && slot.thumbnail != notexture) t = slot.thumbnail;
            }

            if(!t || t == notexture) return;

            setupdraw(CHANGE_SHADER|(glowtex ? CHANGE_BLEND : 0));

            SETSHADER(hudrgb);
            vec2 tc[4] = { vec2(0, 0), vec2(1, 0), vec2(1, 1), vec2(0, 1) };
            int xoff = vslot.offset.x, yoff = vslot.offset.y;
            if(vslot.rotation)
            {
                const texrotation &r = texrotations[vslot.rotation];
                if(r.swapxy) { swap(xoff, yoff); loopk(4) swap(tc[k].x, tc[k].y); }
                if(r.flipx) { xoff *= -1; loopk(4) tc[k].x *= -1; }
                if(r.flipy) { yoff *= -1; loopk(4) tc[k].y *= -1; }
            }
            float xt = min(1.0f, t->xs/float(t->ys)), yt = min(1.0f, t->ys/float(t->xs));
            loopk(4) { tc[k].x = tc[k].x/xt - float(xoff)/t->xs; tc[k].y = tc[k].y/yt - float(yoff)/t->ys; }
            settexture(t);
            vec colorscale = vslot.getcolorscale();
            if(slot.loaded) gle::colorf(colorscale.x*colors[0].val.r/255.f, colorscale.y*colors[0].val.g/255.f, colorscale.z*colors[0].val.b/255.f, colors[0].val.a/255.f);
            else gle::colorf(1, 1, 1);
            quad(x, y, w, h, tc);
            if(detailtex)
            {
                settexture(detailtex);
                quad(x + w/2, y + h/2, w/2, h/2, tc);
            }
            if(glowtex)
            {
                int oldblendtype = blendtype;
                setblend(BLEND_GLOW, blendsep);
                settexture(glowtex);
                vec glowcolor = vslot.getglowcolor();
                gle::colorf(glowcolor.x*colors[0].val.r/255.f, glowcolor.y*colors[0].val.g/255.f, glowcolor.z*colors[0].val.b/255.f, colors[0].val.a/255.f);
                quad(x, y, w, h, tc);
                setblend(oldblendtype, blendsep);
            }
            if(layertex)
            {
                vec layerscale = layer->getcolorscale();
                settexture(layertex);
                gle::colorf(layerscale.x*colors[0].val.r/255.f, layerscale.y*colors[0].val.g/255.f, layerscale.z*colors[0].val.g/255.f, colors[0].val.a/255.f);
                quad(x, y, w/2, h/2, tc);
            }
        }

        void draw(float sx, float sy)
        {
            if(slots.inrange(index))
            {
                Slot &slot = lookupslot(index, false);
                previewslot(slot, *slot.variants, sx, sy);
            }

            Object::draw(sx, sy);
        }
    };

    ICOMMAND(IDF_SAFE, uislotview, "iffe", (int *index, float *minw, float *minh, uint *children),
        BUILD(SlotViewer, o, o->setup(*index, *minw*uiscale, *minh*uiscale), children));

    struct VSlotViewer : SlotViewer
    {
        static const char *typestr() { return "#VSlotViewer"; }
        const char *gettype() const { return typestr(); }

        void draw(float sx, float sy)
        {
            if(vslots.inrange(index))
            {
                VSlot &vslot = lookupvslot(index, false);
                previewslot(*vslot.slot, vslot, sx, sy);
            }

            Object::draw(sx, sy);
        }
    };

    ICOMMAND(IDF_SAFE, uivslotview, "iffe", (int *index, float *minw, float *minh, uint *children),
        BUILD(VSlotViewer, o, o->setup(*index, *minw*uiscale, *minh*uiscale), children));

    struct DecalSlotViewer : SlotViewer
    {
        static const char *typestr() { return "#DecalSlotViewer"; }
        const char *gettype() const { return typestr(); }

        void previewslot(Slot &slot, VSlot &vslot, float x, float y)
        {
            if(!loadedshaders || slot.sts.empty()) return;
            Texture *t = NULL, *glowtex = NULL;
            if(slot.loaded)
            {
                t = slot.sts[0].t;
                if(t == notexture) return;
                Slot &slot = *vslot.slot;
                if(slot.texmask&(1<<TEX_GLOW)) { loopvj(slot.sts) if(slot.sts[j].type==TEX_GLOW) { glowtex = slot.sts[j].t; break; } }
            }
            else
            {
                if(!slot.thumbnail)
                {
                    if(uiclockticks - lastthumbnail < uislotviewtime) t = textureload(uiloadtex);
                    else
                    {
                        slot.loadthumbnail();
                        lastthumbnail = uiclockticks;
                    }
                }
                if(slot.thumbnail && slot.thumbnail != notexture) t = slot.thumbnail;
            }

            if(!t || t == notexture) return;

            setupdraw(CHANGE_SHADER|(glowtex ? CHANGE_BLEND : 0));

            SETSHADER(hudrgb);
            vec2 tc[4] = { vec2(0, 0), vec2(1, 0), vec2(1, 1), vec2(0, 1) };
            float xoff = float(vslot.offset.x)/t->xs, yoff = float(vslot.offset.y)/t->ys;
            float xt = min(1.0f, t->xs/float(t->ys)), yt = min(1.0f, t->ys/float(t->xs));

            xoff += (1.0f - xt) * 0.5f; yoff += (1.0f - yt) * 0.5f;

            if(vslot.rotation)
            {
                const texrotation &r = texrotations[vslot.rotation];
                if(r.swapxy) { swap(xoff, yoff); loopk(4) swap(tc[k].x, tc[k].y); }
                if(r.flipx) { xoff *= -1; loopk(4) tc[k].x *= -1; }
                if(r.flipy) { yoff *= -1; loopk(4) tc[k].y *= -1; }
            }
            loopk(4) { tc[k].x = (tc[k].x - xoff)/xt; tc[k].y = (tc[k].y - yoff)/yt; }
            settexture(t);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
            vec colorscale = vslot.getcolorscale();
            if(slot.loaded) gle::colorf(colorscale.x*colors[0].val.r/255.f, colorscale.y*colors[0].val.g/255.f, colorscale.z*colors[0].val.b/255.f, colors[0].val.a/255.f);
            else gle::colorf(1, 1, 1, 1);
            quad(x, y, w, h, tc);
            if(glowtex)
            {
                setblend(BLEND_GLOW, blendsep);
                settexture(glowtex);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
                vec glowcolor = vslot.getglowcolor();
                gle::colorf(glowcolor.x*colors[0].val.r/255.f, glowcolor.y*colors[0].val.g/255.f, glowcolor.z*colors[0].val.b/255.f, colors[0].val.a/255.f);
                quad(x, y, w, h, tc);
            }
        }

        void draw(float sx, float sy)
        {
            if(decalslots.inrange(index))
            {
                DecalSlot &slot = lookupdecalslot(index, false);
                previewslot(slot, *slot.variants, sx, sy);
            }

            Object::draw(sx, sy);
        }
    };

    ICOMMAND(IDF_SAFE, uidecalslotview, "iffe", (int *index, float *minw, float *minh, uint *children),
        BUILD(DecalSlotViewer, o, o->setup(*index, *minw*uiscale, *minh*uiscale), children));

    struct MiniMap : Target
    {
        enum { ELLIPSE = 0, SQUARE };

        Texture *tex;
        float dist, border;
        int shape;

        void setup(Texture *tex_, const Color &color_, float dist_ = 0, float border_ = 0.05f, float minw_ = 0, float minh_ = 0, int shape_ = ELLIPSE)
        {
            Target::setup(minw_, minh_, color_);
            colors.add(Color(colourwhite));
            tex = tex_;
            dist = dist_;
            border = border_;
            shape = shape_;
        }

        void setup(Texture *tex_, const Color &color_, const Color &color2_, float dist_ = 0, float border_ = 0.05f, float minw_ = 0, float minh_ = 0, int shape_ = ELLIPSE)
        {
            Target::setup(minw_, minh_, color_);
            colors.add(color2_); // minimap version
            tex = tex_;
            dist = dist_;
            border = border_;
            shape = shape_;
        }

        static const char *typestr() { return "#MiniMap"; }
        const char *gettype() const { return typestr(); }

        bool target(float cx, float cy)
        {
            return true;
        }

        void draw(float sx, float sy)
        {
            setupdraw();
            while(colors.length() < 2) colors.add(Color(colourwhite));

            if(hud::needminimap())
            {
                Shader *oldshader = Shader::lastshader;
                SETSHADER(hudminimap);

                LOCALPARAMF(minimapparam, 1.0f / (2<<(minimapsize-1)));

                vec pos = vec(camera1->o).sub(minimapcenter).mul(minimapscale).add(0.5f), dir(camera1->yaw * RAD, 0.f);
                int limit = hud::radarlimit();
                float scale = min(dist > 0 ? dist : float(worldsize), limit > 0 ? limit : float(worldsize)),
                      qw = w * 0.25f * border, qh = h * 0.25f * border, rw = w * 0.5f - qw, rh = h * 0.5f - qh;

                colors[1].init(game::darkness(DARK_UI));
                gle::defvertex(2);
                gle::deftexcoord0();

                if(shape == SQUARE)
                {
                    gle::begin(GL_QUADS);
                    bindminimap();

                    const int corners[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
                    loopi(4)
                    {
                        float angle = fmod(camera1->yaw + 180, 360) * RAD,
                              rx = corners[i][0] * cos(angle) - corners[i][1] * sin(angle),
                              ry = corners[i][0] * sin(angle) + corners[i][1] * cos(angle);

                        gle::attribf(sx + qw + rw * (1.0f + corners[i][0]), sy + qh + rh * (1.0f + corners[i][1]));
                        gle::attribf(1.0f - (pos.x + rx * scale * minimapscale.x), pos.y + ry * scale * minimapscale.y);
                    }

                    gle::end();
                }
                else
                {
                    gle::begin(GL_TRIANGLE_FAN);
                    bindminimap();

                    loopi(32)
                    {
                        vec v = vec(0, -1, 0).rotate_around_z(i / 32.0f * 2 * M_PI);
                        gle::attribf(sx + qw + rw * (1.0f + v.x), sy + qh + rh * (1.0f + v.y));
                        vec tc = vec(dir).rotate_around_z(i / 32.0f * 2 * M_PI);
                        gle::attribf(1.0f - (pos.x + tc.x * scale * minimapscale.x), pos.y + tc.y * scale * minimapscale.y);
                    }

                    gle::end();
                }

                if(oldshader) oldshader->set();
            }

            if(tex != notexture)
            {
                colors[0].init();
                gle::defvertex(2);
                gle::deftexcoord0();
                gle::begin(GL_QUADS);
                settexture(tex);
                quads(sx, sy, w, h);
                gle::end();
            }

            Object::draw(sx, sy);
        }
    };

    ICOMMAND(IDF_SAFE, uiminimap, "siffffe", (char *texname, int *c, float *dist, float *border, float *minw, float *minh, uint *children),
        BUILD(MiniMap, o, o->setup(textureload(texname, 0x7000, true, false, texgc), Color(*c), *dist, *border, *minw*uiscale, *minh*uiscale), children));
    ICOMMAND(IDF_SAFE, uiminimapcolour, "siiffffe", (char *texname, int *c, int *c2, float *dist, float *border, float *minw, float *minh, uint *children),
        BUILD(MiniMap, o, o->setup(textureload(texname, 0x7000, true, false, texgc), Color(*c), Color(*c2), *dist, *border, *minw*uiscale, *minh*uiscale), children));

    UIARG(MiniMap, minimap, dist, "f", float, 0.0f, FVAR_MAX);
    UIARG(MiniMap, minimap, border, "f", float, 0.0f, 1.0f);
    UIARG(MiniMap, minimap, shape, "i", int, MiniMap::ELLIPSE, MiniMap::SQUARE);

    VAR(IDF_PERSIST, editminimap, 0, 1, 1);
    VAR(IDF_PERSIST, editminimapicons, 0, 32, 1024); // selected entities shown as icons, any more than this are all dots
    FVAR(IDF_PERSIST, editminimapzoommax, 1, 32, 256);
    FVAR(IDF_PERSIST, editminimapzoomstep, 1.01f, 1.41421356f, 4);
    FVAR(IDF_PERSIST, editminimapheightstep, 0, 0.03f, 1); // how far the wheel moves the camera up or down, as a share of the width shown
    FVAR(IDF_PERSIST, editminimapdotsize, 0, 0.012f, 0.2f); // these sizes are shares of the minimap's width
    FVAR(IDF_PERSIST, editminimapiconsize, 0, 0.08f, 0.5f);
    FVAR(IDF_PERSIST, editminimapmarkersize, 0, 0.1f, 0.5f);
    FVAR(IDF_PERSIST, editminimapconesize, 0, 0.22f, 1);
    CVAR(IDF_PERSIST, editminimapentcolour, 0xA0A0A0);
    CVAR(IDF_PERSIST, editminimapselcolour, 0xFF88FF);
    CVAR(IDF_PERSIST, editminimaphovercolour, 0xFFFF88);
    CVAR(IDF_PERSIST, editminimapcubecolour, 0x5AA0E6);
    CVAR(IDF_PERSIST, editminimapcameracolour, 0xFFFFFF);

    static struct editminimapstate
    {
        float zoom;
        vec2 centre;
        bool dragging, moving; // putting the camera where the cursor is, or moving it as the mouse moves
        int pointed; // the entity whose mark the cursor is on

        editminimapstate() : centre(0, 0) { reset(); }

        void reset()
        {
            zoom = 1;
            dragging = moving = false;
            pointed = -1;
        }
    } editminimapview;

    ICOMMANDV(0, editminimappointed, editminimapview.pointed);

    // the map from above with +Y always up, marking what the editor has selected; +X is to the left, as when facing +Y
    struct EditMiniMap : Target
    {
        enum { EDGES = 64, MARKSEGS = 12 };

        float hitx, hity;
        bool hovering;

        EditMiniMap() : hitx(0), hity(0), hovering(false) {}

        static const char *typestr() { return "#EditMiniMap"; }
        const char *gettype() const { return typestr(); }

        float fullradius() const { return minimapradius.x > 0 ? minimapradius.x : worldsize*0.5f; }
        float viewradius() const { return fullradius() / clamp(editminimapview.zoom, 1.f, editminimapzoommax); }

        // zoomed in it follows the camera, stopping at the edges of the map, except that it holds still while the camera is dragged
        void follow()
        {
            if(editminimapview.dragging) return;
            float room = fullradius() - viewradius();
            vec mid = minimapradius.x > 0 ? minimapcenter : vec(worldsize*0.5f);
            loopk(2) editminimapview.centre[k] = clamp(camera1->o[k], mid[k] - room, mid[k] + room);
        }

        vec2 place(const vec &o) const
        {
            float scale = 0.5f / viewradius();
            return vec2((0.5f - (o.x - editminimapview.centre.x) * scale) * w, (0.5f - (o.y - editminimapview.centre.y) * scale) * h);
        }

        bool within(const vec2 &p) const { return p.x >= 0 && p.x <= w && p.y >= 0 && p.y <= h; }

        void movecamera(float cx, float cy)
        {
            float scale = 2 * viewradius();
            client::moveeditor(editminimapview.centre.x - (cx/w - 0.5f) * scale, editminimapview.centre.y - (cy/h - 0.5f) * scale);
        }

        void hover(float cx, float cy, bool inside)
        {
            hitx = cx;
            hity = cy;
            hovering = !(childstate&STATE_HOVER); // not when on something over it, such as a button
        }

        void press(float cx, float cy, bool inside)
        {
            if(childstate&STATE_PRESS) return; // on something over it, such as a button
            follow();
            editminimapview.dragging = true;
            movecamera(cx, cy);
        }

        void hold(float cx, float cy, bool inside)
        {
            if(editminimapview.dragging) movecamera(cx, cy);
        }

        void release(float cx, float cy, bool inside) { editminimapview.dragging = false; }

        // dragging with the other button moves the camera from where it is, the cursor staying put so the edge of the screen doesn't stop it
        void altpress(float cx, float cy, bool inside)
        {
            if(childstate&STATE_ALT_PRESS || editminimapview.dragging) return;
            editminimapview.moving = true;
            surface->mousetrackvec = vec2(0, 0);
        }

        void althold(float cx, float cy, bool inside)
        {
            if(!editminimapview.moving) return;
            surface->lockcursor = surface->mousetracking = true;
            vec2 moved = surface->mousetrackvec;
            surface->mousetrackvec = vec2(0, 0);
            if(editminimapview.dragging || (!moved.x && !moved.y)) return;
            float scale = 2 * viewradius(); // the camera's mark keeps pace with how far the cursor would have gone
            client::moveeditor(camera1->o.x - moved.x*hudw/hudh/w * scale, camera1->o.y - moved.y/h * scale);
        }

        void altrelease(float cx, float cy, bool inside) { editminimapview.moving = false; }

        void zoomby(float amt) { if(!editminimapview.dragging) editminimapview.zoom = clamp(editminimapview.zoom * amt, 1.f, editminimapzoommax); }
        // while the other button moves the camera, the wheel moves it up and down
        void wheel(int dir)
        {
            if(editminimapview.moving) client::moveeditor(camera1->o.x, camera1->o.y, dir * editminimapheightstep * 2 * viewradius());
            else zoomby(dir > 0 ? editminimapzoomstep : 1 / editminimapzoomstep);
        }

        void scrollup(float cx, float cy, bool inside) { wheel(1); }
        void scrolldown(float cx, float cy, bool inside) { wheel(-1); }

        static void vert(float x, float y, const bvec &c, float alpha)
        {
            gle::attribf(x, y);
            gle::attribub(c.r, c.g, c.b, uchar(clamp(alpha, 0.f, 1.f)*255));
        }

        static void quad(float x1, float y1, float x2, float y2, const bvec &c, float alpha)
        {
            vert(x1, y1, c, alpha);
            vert(x2, y1, c, alpha);
            vert(x2, y2, c, alpha);
            vert(x1, y2, c, alpha);
        }

        void dot(const vec2 &p, float size, const bvec &c, float alpha, float dark) const
        {
            float r = size*0.5f, edge = r + pixel();
            quad(p.x - edge, p.y - edge, p.x + edge, p.y + edge, bvec(0, 0, 0), dark);
            quad(p.x - r, p.y - r, p.x + r, p.y + r, c, alpha);
        }

        // a line as a quad, so its width is the same on every driver
        void line(const vec2 &a, const vec2 &b, float width, const bvec &c, float alpha) const
        {
            vec2 dir = vec2(b).sub(a);
            float len = dir.magnitude();
            if(len <= 0) return;
            dir.mul(width*0.5f/len);
            vert(a.x - dir.y, a.y + dir.x, c, alpha);
            vert(a.x + dir.y, a.y - dir.x, c, alpha);
            vert(b.x + dir.y, b.y - dir.x, c, alpha);
            vert(b.x - dir.y, b.y + dir.x, c, alpha);
        }

        // an arrowhead around p, pointing along dir
        void arrow(const vec2 &p, const vec2 &dir, float size, const bvec &c, float alpha) const
        {
            loopj(2)
            {
                float r = size*0.5f + (j ? 0 : 2*pixel());
                const bvec &col = j ? c : bvec(0, 0, 0);
                vec2 tip = vec2(dir).mul(r).add(p), back = vec2(dir).mul(-r*0.7f).add(p),
                     side = vec2(-dir.y, dir.x).mul(r*0.75f), tail = vec2(dir).mul(-r).add(p);
                loopk(2)
                {
                    vec2 corner = k ? vec2(tail).sub(side) : vec2(tail).add(side);
                    vert(tip.x, tip.y, col, alpha);
                    vert(corner.x, corner.y, col, alpha);
                    vert(back.x, back.y, col, alpha);
                    vert(back.x, back.y, col, alpha);
                }
            }
        }

        static vec2 facing(float yaw) { return vec2(sinf(yaw*RAD), -cosf(yaw*RAD)); }

        float pixel() const { return 1.0f / hudh; }

        // something out of view gets an arrow at the edge towards it, only one for all that lie the same way
        void edgearrow(const vec2 &p, bool *used, const bvec &c, float size) const
        {
            vec2 mid(w*0.5f, h*0.5f), dir = vec2(p).sub(mid);
            float len = dir.magnitude();
            if(len <= 0) return;
            dir.div(len);
            int slot = clamp(int((atan2f(dir.y, dir.x)/(2*M_PI) + 0.5f)*EDGES), 0, EDGES-1);
            if(used[slot]) return;
            used[slot] = true;
            float reach = min((mid.x - size*0.5f) / max(fabsf(dir.x), 1e-3f), (mid.y - size*0.5f) / max(fabsf(dir.y), 1e-3f));
            arrow(vec2(dir).mul(reach).add(mid), dir, size, c, 1);
        }

        void drawmap()
        {
            SETSHADER(hudeditminimap);
            gle::colorf(1, 1, 1);
            bindminimap();
            gle::defvertex(2);
            gle::deftexcoord0();
            gle::begin(GL_TRIANGLE_STRIP);
            float scale = 0.5f / viewradius();
            loopi(4)
            {
                float fx = i&1 ? 1 : 0, fy = i&2 ? 1 : 0;
                vec at(editminimapview.centre.x - (fx - 0.5f)/scale, editminimapview.centre.y - (fy - 0.5f)/scale, 0);
                gle::attribf(fx*w, fy*h);
                gle::attribf(0.5f - (at.x - minimapcenter.x)*minimapscale.x, (at.y - minimapcenter.y)*minimapscale.y + 0.5f); // drawn with +X to the left too
            }
            gle::end();
        }

        // the mark the cursor is on, preferring the selection's
        int findpointed(const vector<extentity *> &ents, const vector<uchar> &picked, float iconsize, float dotsize) const
        {
            int found = -1;
            float best = 0;
            bool foundsel = false;
            loopv(ents)
            {
                if(ents[i]->type == ET_EMPTY) continue;
                bool sel = picked[i]&1;
                if(foundsel && !sel) continue;
                float reach = max((sel ? iconsize : dotsize)*0.5f, 4*pixel()), dist = place(ents[i]->o).dist(vec2(hitx, hity));
                if(dist > reach || (sel == foundsel && found >= 0 && dist >= best)) continue;
                found = i;
                best = dist;
                foundsel = sel;
            }
            return found;
        }

        void drawmarks()
        {
            const vector<extentity *> &ents = entities::getents();
            static vector<uchar> picked; // 1 = selected, 2 = hovered in the world or here
            picked.setsize(0);
            memset(picked.pad(ents.length()), 0, ents.length());
            loopv(entgroup) if(picked.inrange(entgroup[i])) picked[entgroup[i]] |= 1;
            loopv(enthover) if(picked.inrange(enthover[i])) picked[enthover[i]] |= 2;

            bool icons = entgroup.length() <= editminimapicons, used[EDGES] = { false }, cubeused[EDGES] = { false };
            float dotsize = max(editminimapdotsize*w, 2*pixel()), brightsize = dotsize*2, iconsize = editminimapiconsize*w,
                  marksize = editminimapmarkersize*w, linewidth = max(0.006f*w, 1.5f*pixel());

            editminimapview.pointed = hovering && !editminimapview.dragging && !editminimapview.moving ? findpointed(ents, picked, icons ? iconsize : brightsize, dotsize) : -1;
            if(picked.inrange(editminimapview.pointed)) picked[editminimapview.pointed] |= 2;

            hudnotextureshader->set();
            gle::defvertex(2);
            gle::defcolor(4, GL_UNSIGNED_BYTE);
            gle::begin(GL_QUADS);

            loopv(ents) if(ents[i]->type != ET_EMPTY && !picked[i])
            {
                vec2 p = place(ents[i]->o);
                if(within(p)) dot(p, dotsize, editminimapentcolour, 0.6f, 0.2f);
            }

            loopv(ents) if(ents[i]->type != ET_EMPTY) loopvj(ents[i]->links)
            {
                int to = ents[i]->links[j];
                if(!ents.inrange(to) || ents[to]->type == ET_EMPTY || !((picked[i]|picked[to])&1)) continue;
                line(place(ents[i]->o), place(ents[to]->o), linewidth*0.75f, editminimapselcolour, 0.6f);
            }

            if(havesel)
            {   // to scale, but never too small to see
                vec2 a = place(vec(sel.o)), b = place(vec(sel.o).add(vec(sel.s).mul(sel.grid))), mid = vec2(a).add(b).mul(0.5f),
                     half(max(fabsf(a.x - b.x)*0.5f, dotsize), max(fabsf(a.y - b.y)*0.5f, dotsize));
                if(mid.x + half.x < 0 || mid.x - half.x > w || mid.y + half.y < 0 || mid.y - half.y > h) edgearrow(mid, cubeused, editminimapcubecolour, marksize*0.7f);
                else loopk(2)
                {
                    float lw = k ? linewidth : linewidth + 2*pixel(), in = lw*0.5f;
                    const bvec &c = k ? editminimapcubecolour : bvec(0, 0, 0);
                    float alpha = k ? 1.f : 0.7f, x1 = mid.x - half.x, x2 = mid.x + half.x, y1 = mid.y - half.y, y2 = mid.y + half.y;
                    quad(x1 - in, y1 - in, x2 + in, y1 + in, c, alpha);
                    quad(x1 - in, y2 - in, x2 + in, y2 + in, c, alpha);
                    quad(x1 - in, y1 + in, x1 + in, y2 - in, c, alpha);
                    quad(x2 - in, y1 + in, x2 + in, y2 - in, c, alpha);
                }
            }

            loopv(ents) if(ents[i]->type != ET_EMPTY && picked[i])
            {
                vec2 p = place(ents[i]->o);
                const bvec &c = picked[i]&2 ? editminimaphovercolour : editminimapselcolour;
                if(!within(p)) { if(picked[i]&1) edgearrow(p, used, c, marksize*0.55f); }
                else if(!icons || !(picked[i]&1)) dot(p, brightsize, c, 1, 0.7f);
            }
            gle::end();

            if(icons) loopv(entgroup) if(ents.inrange(entgroup[i]) && ents[entgroup[i]]->type != ET_EMPTY)
            {
                vec2 p = place(ents[entgroup[i]]->o);
                if(within(p)) icon(entities::getenttex(entgroup[i]), p, iconsize, picked[entgroup[i]]&2 ? editminimaphovercolour : editminimapselcolour);
            }

            hudnotextureshader->set();
            gle::defvertex(2);
            gle::defcolor(4, GL_UNSIGNED_BYTE);

            vec2 self = place(camera1->o), dir = facing(camera1->yaw);
            loopk(2) self[k] = clamp(self[k], marksize*0.5f, max((k ? h : w) - marksize*0.5f, marksize*0.5f)); // all of it shows when it's past the edge
            if(editminimapconesize > 0)
            {
                float reach = editminimapconesize*w;
                gle::begin(GL_TRIANGLE_FAN);
                vert(self.x, self.y, editminimapcameracolour, 0.55f);
                loopi(MARKSEGS+1)
                {
                    vec2 out = facing(camera1->yaw + curfov*(i/float(MARKSEGS) - 0.5f)).mul(reach).add(self);
                    vert(out.x, out.y, editminimapcameracolour, 0.05f);
                }
                gle::end();
            }

            gle::begin(GL_QUADS);
            vec o;
            float yaw = 0;
            int colour = 0;
            loopi(game::numdynents()) if(game::editormark(i, o, yaw, colour))
            {
                vec2 p = place(o);
                if(within(p)) arrow(p, facing(yaw), marksize, bvec::hexcolor(colour), 1);
            }
            arrow(self, dir, marksize, editminimapcameracolour, 1);
            gle::end();
        }

        void icon(const char *name, const vec2 &p, float size, const bvec &c) const
        {
            Texture *t = textureload(name, 3, true, false), *o = outlinetexture(t);
            float r = size*0.5f;
            if(o)
            {   // an outline copy has room around it
                t = o;
                r *= OUTLINECOPY_PAD;
                hudoutlineshader->set();
                LOCALPARAMF(hudoutlinecolour, 0, 0, 0);
                LOCALPARAMF(textparams, 0.15f, 0.35f, 0.35f, 0.55f);
                LOCALPARAMF(hudstreakcolour, 0, 0, 0, 0);
                LOCALPARAMF(hudstreakshape, 1, 0, 0, 0);
            }
            else hudshader->set();
            settexture(t);
            gle::color(c);
            gle::defvertex(2);
            gle::deftexcoord0();
            gle::begin(GL_TRIANGLE_STRIP);
            loopi(4)
            {
                gle::attribf(p.x + (i&1 ? r : -r), p.y + (i&2 ? r : -r));
                gle::attribf(i&1 ? 1 : 0, i&2 ? 1 : 0);
            }
            gle::end();
        }

        void draw(float sx, float sy)
        {
            if(!(state&STATE_HOLD)) editminimapview.dragging = false;
            if(!(state&STATE_ALT_HOLD)) editminimapview.moving = false;
            follow();

            setupdraw(CHANGE_SHADER);
            pushclip(sx, sy, w, h);
            pushhudmatrix();
            hudmatrix.translate(sx, sy, 0);
            flushhudmatrix();
            drawmap();
            drawmarks();
            pophudmatrix();
            popclip();
            hovering = false;

            Object::draw(sx, sy);
        }
    };

    ICOMMAND(0, uieditminimap, "ffe", (float *minw, float *minh, uint *children),
        BUILD(EditMiniMap, o, o->setup(*minw*uiscale, *minh*uiscale), children));

    struct Radar : Target
    {
        enum { ELLIPSE = 0, SQUARE, BEARING };

        float dist, offset, border, maxdist, band;
        int shape;

        void setup(float dist_ = 1, float offset_ = 0, float border_ = 0, float minw_ = 0, float minh_ = 0)
        {
            Target::setup(minw_, minh_);
            dist = dist_;
            offset = max(offset_, 0.f); // past 1 when the blips have to clear something in the middle
            border = clamp(border_, 0.f, 1.f);
            maxdist = 0.0f;
            band = 0.0f; // the width of the ring at the outer edge kept for blips placed by direction alone
            shape = ELLIPSE;
        }
        bool isradar() const { return true; }

        void layout()
        {
            Target::layout();
            // blips are placed by the radar, so however big they grow they never make it bigger than it's given
            if(minw > 0) w = minw;
            if(minh > 0) h = minh;
        }

        static const char *typestr() { return "#Radar"; }
        const char *gettype() const { return typestr(); }

        bool target(float cx, float cy)
        {
            return true;
        }

        void draw(float sx, float sy)
        {
            Object::draw(sx, sy);
        }
    };

    ICOMMAND(IDF_SAFE, uiradar, "fffffe", (float *dist, float *offset, float *border, float *minw, float *minh, uint *children),
        BUILD(Radar, o, o->setup(*dist, *offset, *border, *minw*uiscale, *minh*uiscale), children));

    UIARG(Radar, radar, dist, "f", float, 0.0f, FVAR_MAX);
    UIARG(Radar, radar, maxdist, "f", float, 0.0f, FVAR_MAX);
    UIARG(Radar, radar, border, "f", float, 0.0f, 1.0f);
    UIARG(Radar, radar, offset, "f", float, 0.0f, FVAR_MAX);
    UIARG(Radar, radar, shape, "i", int, Radar::ELLIPSE, Radar::BEARING);
    UICMD(Radar, radar, band, "f", (float *b), o->band = max(*b, 0.f)*uiscale);

    void radarfade(Object *o, float alpha)
    {
        if(o->iscolour())
        {
            Colored *c = (Colored *)o;
            loopv(c->colors) c->colors[i].val.a = uchar(c->colors[i].val.a * alpha);
        }
        loopv(o->children) radarfade(o->children[i], alpha);
    }

    // a blip's priority bits: 1 = no fading past the radar's range, 2 and 4 = the bearing's handling of what's behind, 8 = ignore the border, 16 = in the radar's band
    struct RadarBlip : Image
    {
        float yaw, blipx, blipy, texx, texy, dist, heading, maxdist;
        uchar blipadjust;
        int priority;

        void setup(Texture *tex_, const Color &color_, float yaw_ = 0, float heading_ = 0, float dist_ = 0, float minw_ = 0, float minh_ = 0)
        {
            Image::setup(tex_, color_, true, minw_, minh_);
            yaw = yaw_; // direction in which the blip is
            heading = heading_; // rotation of the blip itself
            dist = dist_; // how far away the blip is
            blipx = blipy = texx = texy = maxdist = 0;
            blipadjust = ALIGN_DEFAULT;
            priority = 0;
        }

        static const char *typestr() { return "#RadarBlip"; }
        const char *gettype() const { return typestr(); }

        Radar *getradar()
        {
            for(Object *o = parent; o != NULL; o = o->parent)
            {
                if(o->isradar()) return (Radar *)o;
                if(o->istype<Window>()) break;
            }
            return NULL;
        }

        void layout()
        {
            blipx = sinf(RAD*yaw);
            blipy = -cosf(RAD*yaw);

            texx = sinf(RAD*heading);
            texy = -cosf(RAD*heading);

            Image::layout();

            // children don't increase the dimensions of a blip if specified
            if(minw > 0 && w > minw) w = minw;
            if(minh > 0 && h > minh) h = minh;
        }

        void setalign(int xalign, int yalign)
        {
            adjust = ALIGN_DEFAULT; // always align center and use our own adjustment

            blipadjust &= ~ALIGN_MASK;
            blipadjust |= (clamp(xalign, -2, 1)+2)<<ALIGN_HSHIFT;
            blipadjust |= (clamp(yalign, -2, 1)+2)<<ALIGN_VSHIFT;
        }

        void setclamp(int left, int right, int top, int bottom)
        {
            adjust &= ~CLAMP_MASK; // clamping to the parent radar would be silly
        }

        bool target(float cx, float cy)
        {
            return true;
        }

        void draw(float sx, float sy)
        {
            Radar *r = getradar();
            if(r)
            {
                bool inband = priority&16 && r->band > 0 && r->shape != Radar::BEARING;
                if(dist > r->dist && !(priority&1) && !inband)
                {
                    float md = max(r->maxdist, maxdist);

                    if(md > r->dist)
                    {
                        if(dist < md)
                            radarfade(this, 1.0f - clamp((dist - r->dist) / (md - r->dist), 0.0f, 1.0f));
                        else return;
                    }
                    else if(md > 0.0f) return;
                }

                float bb = priority&8 ? 0.0f : r->border,
                      bw = w * 0.5f, bh = h * 0.5f, rw = r->w * 0.5f, rh = r->h * 0.5f, rd = max(r->dist, 1.f),
                      rx = 0, ry = 0, fw = rw * bb, fh = rh * bb, gw = rw - fw, gh = rh - fh;

                switch(r->shape)
                {
                    case Radar::BEARING:
                    {
                        if(blipy > 0.0f)
                        {
                            if(!(priority&2)) return;
                            if(!(priority&4)) radarfade(this, 0.5f);
                            rx = blipx > 0.0f ? gw : -gw;
                        }
                        else
                        {
                            if(!(priority&4))
                            {
                                float fade = fabs(blipx);
                                if(priority&2) fade *= 0.5f;
                                radarfade(this, 1.0f - fade);
                            }
                            rx = clamp(blipx * gw, -gw, gw);
                        }
                        break;
                    }

                    case Radar::SQUARE:
                    {   // the band keeps the outer edge, so everything else spans what's left inside it, all of each blip clear of it
                        float sw = max(gw - r->band, 0.f), sh = max(gh - r->band, 0.f),
                              iw = r->band > 0 ? max(sw - bw, 0.f) : sw, ih = r->band > 0 ? max(sh - bh, 0.f) : sh;
                        if(inband)
                        {   // out along its direction to the middle of the band
                            float edge = 1.f / max(max(fabsf(blipx), fabsf(blipy)), 1e-3f);
                            rx = blipx * edge * (sw + r->band * 0.5f);
                            ry = blipy * edge * (sh + r->band * 0.5f);
                        }
                        else
                        {
                            rx = clamp(blipx * iw * dist / rd, -iw, iw);
                            ry = clamp(blipy * ih * dist / rd, -ih, ih);
                        }
                        break;
                    }

                    default:
                    {
                        float sw = max(gw - r->band, 0.f), sh = max(gh - r->band, 0.f),
                              iw = r->band > 0 ? max(sw - bw, 0.f) : sw, ih = r->band > 0 ? max(sh - bh, 0.f) : sh;
                        if(inband)
                        {
                            rx = blipx * (sw + r->band * 0.5f);
                            ry = blipy * (sh + r->band * 0.5f);
                        }
                        else
                        {
                            rx = blipx * iw * clamp(dist / rd, 0.f, 1.f);
                            ry = blipy * ih * clamp(dist / rd, 0.f, 1.f);
                        }
                        break;
                    }
                }

                if(r->shape != Radar::BEARING)
                {
                    float mx = rx, my = ry;
                    if(mx != 0 || my != 0)
                    {
                        float ds = sqrtf(mx*mx + my*my);
                        if(ds > 0)
                        {
                            mx /= ds;
                            my /= ds;
                        }
                    }

                    mx *= r->offset * gw;
                    my *= r->offset * gh;

                    rx += sx + mx;
                    ry += sy + my;
                }
                else
                {
                    rx += sx;
                    ry += sy;
                }

                vec2 anrm(0, 0);
                switch(blipadjust&ALIGN_HMASK)
                {
                    case ALIGN_LEFT:    anrm.x = -1; break;
                    case ALIGN_RIGHT:   anrm.x = 1; break;
                }

                switch(blipadjust&ALIGN_VMASK)
                {
                    case ALIGN_TOP:     anrm.y = 1; break;
                    case ALIGN_BOTTOM:  anrm.y = -1; break;
                }

                if(!anrm.iszero())
                { // adjust the alignment of the blip taking into account its rotation
                    anrm.normalize().mul(vec2(bw, r->shape != Radar::BEARING ? bh : gh - bh));

                    if(r->shape != Radar::BEARING) anrm.rotate_around_z(yaw * RAD);
                    else anrm.mul(-1);

                    rx += anrm.x;
                    ry += anrm.y;
                }

                float bbx = blipx, bby = blipy;
                if(tex != notexture && !texturepending(tex))
                {
                    bbx = texx;
                    bby = texy;

                    vec2 corners[4];
                    float minx = FLT_MAX, maxx = -FLT_MAX;
                    loopk(4)
                    {
                        switch(k)
                        {
                            case 0: vecfromyaw(heading, -1, -1, corners[k]); break;
                            case 1: vecfromyaw(heading, -1, 1, corners[k]); break;
                            case 2: vecfromyaw(heading, 1, 1, corners[k]); break;
                            case 3: vecfromyaw(heading, 1, -1, corners[k]); break;
                        }
                        corners[k].mul(vec2(bw, bh).mul(outlinepad)).add(vec2(rx + bw, ry + bh)); // an outline copy has room around it
                        minx = min(minx, corners[k].x);
                        maxx = max(maxx, corners[k].x);
                    }

                    // the streak sweeps across the blip as it lies on screen, however it's turned
                    streakx = minx;
                    streakw = maxx - minx;
                    bindtex(GL_QUADS, 0, false, outline);

                    static const float tcoords[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
                    loopk(4)
                    {
                        gle::attrib(corners[k]);
                        gle::attribf(tcoords[k][0], tcoords[k][1]);
                    }
                }
                Object::draw(rx + bbx * w * RAD, ry + bby * h * RAD); // don't descend unless we process the blip
            }
        }
    };

    ICOMMAND(IDF_SAFE, uiradarblip, "sifffffe", (char *texname, int *c, float *yaw, float *heading, float *dist, float *minw, float *minh, uint *children),
        BUILD(RadarBlip, o, o->setup(texname && texname[0] ? textureload(texname, 3, true, false, texgc) : NULL, Color(*c), *yaw, *heading, *dist, *minw*uiscale, *minh*uiscale), children));

    UIARG(RadarBlip, radarblip, priority, "i", int, 0, 31);
    UIARG(RadarBlip, radarblip, yaw, "f", float, FVAR_MIN, FVAR_MAX);
    UIARG(RadarBlip, radarblip, dist, "f", float, 0.0f, FVAR_MAX);
    UIARG(RadarBlip, radarblip, heading, "f", float, FVAR_MIN, FVAR_MAX);
    UIARG(RadarBlip, radarblip, maxdist, "f", float, 0.0f, FVAR_MAX);

    // code a held state runs is labelled with the command that ran it, for the script trace
    static void runstate(bool state, uint *t, uint *f, const char *action)
    {
        if(!state) { executeret(f); return; }
        scriptscope scope(SCRIPT_UI, window ? window->name : NULL, action);
        executeret(t);
    }

    #define IFSTATEVAL(state,t,f) { if(state) { if(t->type == VAL_NULL) intret(1); else result(*t); } else if(f->type == VAL_NULL) intret(0); else result(*f); }
    #define DOSTATE(chkflags, func) \
        ICOMMANDNS(IDF_SAFE, "ui!" #func, uinot##func##_, "ee", (uint *t, uint *f), \
            runstate(buildparent && buildparent->hasstate(chkflags), t, f, "ui!" #func)); \
        ICOMMANDNS(IDF_SAFE, "ui" #func, ui##func##_, "ee", (uint *t, uint *f), \
            runstate(buildparent && buildparent->haschildstate(chkflags), t, f, "ui" #func)); \
        ICOMMANDNS(IDF_SAFE, "ui!" #func "?", uinot##func##__, "tt", (tagval *t, tagval *f), \
            IFSTATEVAL(buildparent && buildparent->hasstate(chkflags), t, f)); \
        ICOMMANDNS(IDF_SAFE, "ui" #func "?", ui##func##__, "tt", (tagval *t, tagval *f), \
            IFSTATEVAL(buildparent && buildparent->haschildstate(chkflags), t, f)); \
        ICOMMANDNS(IDF_SAFE, "ui!" #func "+", uinextnot##func##_, "ee", (uint *t, uint *f), \
            runstate(buildparent && buildparent->children.inrange(buildparent->buildchild) && buildparent->children[buildparent->buildchild]->hasstate(chkflags), t, f, "ui!" #func "+")); \
        ICOMMANDNS(IDF_SAFE, "ui" #func "+", uinext##func##_, "ee", (uint *t, uint *f), \
            runstate(buildparent && buildparent->children.inrange(buildparent->buildchild) && buildparent->children[buildparent->buildchild]->haschildstate(chkflags), t, f, "ui" #func "+")); \
        ICOMMANDNS(IDF_SAFE, "ui!" #func "+?", uinextnot##func##__, "tt", (tagval *t, tagval *f), \
            IFSTATEVAL(buildparent && buildparent->children.inrange(buildparent->buildchild) && buildparent->children[buildparent->buildchild]->hasstate(chkflags), t, f)); \
        ICOMMANDNS(IDF_SAFE, "ui" #func "+?", uinext##func##__, "tt", (tagval *t, tagval *f), \
            IFSTATEVAL(buildparent && buildparent->children.inrange(buildparent->buildchild) && buildparent->children[buildparent->buildchild]->haschildstate(chkflags), t, f));
    DOSTATES
    #undef DOSTATE

    ICOMMANDNS(IDF_SAFE, "uianyfocus", uifocus_, "", (), intret(textfocus != NULL));

    #define TEXTEDITOR(chk, obj) Object *e = chk && obj->istextfield() ? obj : NULL
    #define TEXTEDITTF e && (Object *)textfocus == e

    ICOMMANDNS(IDF_SAFE, "uifocus", uifocus_, "ee", (uint *t, uint *f),
    {
        TEXTEDITOR(buildparent, buildparent);
        executeret(TEXTEDITTF ? t : f);
    });
    ICOMMANDNS(IDF_SAFE, "uifocus?", uifocus__, "tt", (tagval *t, tagval *f),
    {
        TEXTEDITOR(buildparent, buildparent);
        IFSTATEVAL(TEXTEDITTF, t, f)
    });
    ICOMMANDNS(IDF_SAFE, "uifocus+", uinextfocus_, "ee", (uint *t, uint *f),
    {
        TEXTEDITOR(buildparent && buildparent->children.inrange(buildparent->buildchild), buildparent->children[buildparent->buildchild]);
        executeret(TEXTEDITTF ? t : f);
    });
    ICOMMANDNS(IDF_SAFE, "uifocus+?", uinextfocus__, "tt", (tagval *t, tagval *f),
    {
        TEXTEDITOR(buildparent && buildparent->children.inrange(buildparent->buildchild), buildparent->children[buildparent->buildchild]);
        IFSTATEVAL(TEXTEDITTF, t, f)
    });
    ICOMMANDNS(IDF_SAFE, "uifocus-", uinextfocus_, "ee", (uint *t, uint *f),
    {
        TEXTEDITOR(buildparent && buildparent->buildchild > 0 && buildparent->children.inrange(buildparent->buildchild-1), buildparent->children[buildparent->buildchild-1]);
        executeret(TEXTEDITTF ? t : f);
    });
    ICOMMANDNS(IDF_SAFE, "uifocus-?", uinextfocus__, "tt", (tagval *t, tagval *f),
    {
        TEXTEDITOR(buildparent && buildparent->buildchild > 0 && buildparent->children.inrange(buildparent->buildchild-1), buildparent->children[buildparent->buildchild-1]);
        IFSTATEVAL(TEXTEDITTF, t, f);
    });

    ICOMMAND(IDF_SAFE, uiprev, "e", (uint *code),
    {
        if(!buildparent || buildparent->buildchild <= 0) return;
        Object *oldparent = buildparent;
        buildparent = oldparent->children[oldparent->buildchild-1];
        executeret(code);
        buildparent = oldparent;
    });

    ICOMMAND(IDF_SAFE, uipropchild, "e", (uint *code),
    {
        if(!buildparent) return;
        bool oldprop = propagating;
        propagating = true;
        Object *oldparent = buildparent;
        loopv(oldparent->children)
        {
            buildparent = oldparent->children[i];
            executeret(code);
        }
        propagating = oldprop;
        buildparent = oldparent;
    });

    void uichildren(uint *code)
    {
        if(!buildparent) return;
        bool oldprop = propagating;
        propagating = true;
        executeret(code);
        Object *oldparent = buildparent;
        loopv(oldparent->children)
        {
            buildparent = oldparent->children[i];
            uichildren(code);
        }
        propagating = oldprop;
        buildparent = oldparent;
    }
    ICOMMAND(IDF_SAFE, uipropagate, "e", (uint *code), uichildren(code));

    ICOMMAND(IDF_SAFE, uiproproot, "e", (uint *code),
    {
        if(!buildparent) return;
        Object *oldparent = buildparent;
        buildparent = window;
        uichildren(code);
        buildparent = oldparent;
    });

    ICOMMAND(IDF_SAFE, uialign, "ii", (int *xalign, int *yalign), if(buildparent) buildparent->setalign(*xalign, *yalign));
    ICOMMAND(IDF_SAFE, uiclamp, "iiii", (int *left, int *right, int *top, int *bottom), if(buildparent) buildparent->setclamp(*left, *right, *top, *bottom));
    ICOMMAND(IDF_SAFE, uiposition, "ff", (float *x, float *y), if(buildparent) buildparent->setpos(*x, *y));

    #define UIGETFVAL(vname) \
        ICOMMAND(IDF_SAFE, ui##vname, "N$", (int *numargs, ident *id), { \
            if(*numargs != 0) floatret(buildparent ? buildparent->vname : 0.f); \
            else printvar(id, buildparent ? buildparent->vname : 0.f); \
        }); \
        ICOMMAND(IDF_SAFE, ui##vname##prev, "N$", (int *numargs, ident *id), { \
            if(*numargs != 0) floatret(buildparent && buildparent->buildchild > 0 ? buildparent->children[buildparent->buildchild-1]->vname : 0.f); \
            else printvar(id, buildparent && buildparent->buildchild > 0 ? buildparent->children[buildparent->buildchild-1]->vname : 0.f); \
        });

    UIGETFVAL(lastx);
    UIGETFVAL(lasty);
    UIGETFVAL(lastsx);
    UIGETFVAL(lastsy);
    UIGETFVAL(lastw);
    UIGETFVAL(lasth);

    int hasinput(bool cursor, int stype)
    {
        int ret = 0;
        SWSURFACE(stype,
        {
            int val = surface->allowinput(cursor);
            ret = max(val, ret);
        });
        return ret;
    }

    ICOMMANDV(IDF_SAFE, uihasinput, hasinput());
    ICOMMAND(IDF_SAFE, uigetinput, "ib", (int *cursor, int *stype), intret(hasinput(*cursor != 0, *stype >= 0 ? *stype : -1)));

    bool hasmenu(bool pass, int stype)
    {
        bool ret = false;
        SWSURFACE(stype, if(surface->hasmenu(pass)) ret = true);
        return ret;
    }

    ICOMMANDV(IDF_SAFE, uihasmenu, hasmenu());
    ICOMMAND(IDF_SAFE, uigetmenu, "ib", (int *pass, int *stype), intret(hasmenu(*pass != 0, *stype >= 0 ? *stype : -1)));

    bool keypress(int code, bool isdown)
    {
        static vector<int> keystaken; // keys whose press a window took, see uikeypress, so their release doesn't reach the bind
        if(!isdown && keystaken.find(code) >= 0)
        {
            keystaken.removeobj(code);
            return true;
        }

        if(textfocus && textfocus->handlekey(code, isdown)) return true;

        if(!pushsurface(surfaceinput)) return false;

        if(surface->rawkey(code, isdown))
        {
            popsurface();
            return true;
        }

        if(isdown && code > 0)
        {
            Window *w = surface->findkey(code);
            if(w)
            {
                Code *action = Code::share(w->getkey(code)->action);
                string name;
                copystring(name, w->name);
                popsurface();
                if(keystaken.find(code) < 0) keystaken.add(code);
                if(action)
                {   // held on to, as the action may close the window or build it again
                    scriptscope scope(SCRIPT_UI, name, "keypress");
                    execute(action->code);
                    Code::release(action);
                }
                return true;
            }
        }

        int action = 0, hold = 0;
        switch(code)
        {
            case SDLK_ESCAPE: action = isdown ? STATE_ESC_PRESS : STATE_ESC_RELEASE; hold = STATE_ESC_HOLD; break;
            case -1: action = isdown ? STATE_PRESS : STATE_RELEASE; hold = STATE_HOLD; break;
            case -2: action = isdown ? STATE_ESC_PRESS : STATE_ESC_RELEASE; hold = STATE_ESC_HOLD; break;
            case -3: action = isdown ? STATE_ALT_PRESS : STATE_ALT_RELEASE; hold = STATE_ALT_HOLD; break;
            case -4: action = STATE_SCROLL_UP; break;
            case -5: action = STATE_SCROLL_DOWN; break;
        }

        int setmode = inputsteal && action != STATE_SCROLL_UP && action != STATE_SCROLL_DOWN ? SETSTATE_FOCUSED : SETSTATE_INSIDE;

        if(action)
        {
            if(isdown)
            {
                bool clicking = code < 0 && code >= -3;
                if(clicking)
                {
                    textfieldpressed = false;
                    textfieldkept = NULL;
                }
                if(hold) surface->clearstate(hold);
                bool handled = surface->setstate(action, getuicursorx(false), getuicursory(), 0, setmode, action|hold);
                if(clicking && textfocus && !textfieldpressed && !textfocus->keptby(textfieldkept))
                {   // a click anywhere else confirms the text, and does nothing more in the game when the field's panel keeps it
                    if(textfocus->haskeeper()) handled = true;
                    textfocus->commit();
                }
                if(action&(STATE_SCROLL_UP|STATE_SCROLL_DOWN) && textfocus && textfocus->haskeeper()) handled = true; // nor does the wheel meanwhile
                if(handled)
                {
                    popsurface();
                    return true;
                }
            }
            else if(hold)
            {
                if(surface->setstate(action, getuicursorx(false), getuicursory(), hold, setmode, action))
                {
                    surface->clearstate(hold);
                    popsurface();
                    return true;
                }
                else surface->clearstate(hold);
            }
        }

        bool ret = surface->key(code, isdown);
        popsurface();

        return ret;
    }

    bool textinput(const char *str, int len)
    {
        if(textfocus) return textfocus->handletext(str, len);

        if(!pushsurface(surfaceinput)) return false;

        bool ret = surface->textinput(str, len);

        popsurface();

        return ret;
    }

    void closemapuis(int n, int stype)
    {
        if(n < 0) return;

        loopi(SURFACE_LOOP)
        {
            if(i == stype || !pushsurface(i)) continue;

            enumerate(surface->windows, Window *, w,
            {
                if(w->args[0].getint() != n || strncmp(w->name, "entity_", 7)) continue;
                surface->hide(w);
            });

            popsurface();
        }
    }

    void checkmapuis()
    {
        int oldflags = identflags;
        identflags |= IDF_MAP;

        physent *player = (physent *)game::focusedent(true);
        if(!player) player = camera1;

        vector<extentity *> &ents = entities::getents();
        loopenti(ET_MAPUI)
        {
            extentity &e = *ents[i];
            if(e.type != ET_MAPUI || !entities::isallowed(e)) continue;

            bool inside = e.attrs[4] > 0 && e.attrs[1]&MAPUI_PROXIMITY ? player->o.dist(e.o) <= e.attrs[4] : true;

            if(!inside && e.attrs[1]&MAPUI_SHOWPROX) continue;

            int stype = SURFACE_WORLD;
            if(e.attrs[1]&MAPUI_VISOR) stype = SURFACE_VISOR;
            else if(e.attrs[1]&MAPUI_BACKGROUND) stype = SURFACE_BACKGROUND;
            else if(e.attrs[1]&MAPUI_FOREGROUND) stype = SURFACE_FOREGROUND;

            vec pos = e.o;
            float yaw = 0, pitch = 0;
            if(entities::getdynamic(e, pos, &yaw, &pitch))
            {
                if(e.attrs[2] >= 0)
                {
                    yaw += e.attrs[2];
                    if(yaw < 0.0f) yaw = 360.0f - fmodf(-yaw, 360.0f);
                    else if(yaw >= 360.0f) yaw = fmodf(yaw, 360.0f);
                }
                else yaw = -1; // faces the player

                if(e.attrs[3] <= 180 && e.attrs[3] >= -180)
                {
                    pitch += e.attrs[3];
                    if(pitch < -180.0f) pitch = 180.0f - fmodf(-180.0f - pitch, 360.0f);
                    else if(pitch >= 180.0f) pitch = fmodf(pitch + 180.0f, 360.0f) - 180.0f;
                }
                else pitch = e.attrs[3]; // faces the player
            }
            else
            {   // a negative yaw or a pitch past 180 faces the player
                yaw = e.attrs[2] >= 0 ? e.attrs[2] : -1;
                pitch = e.attrs[3];
            }

            defformatstring(name, "entity_%s%d", e.attrs[0] < 0 ? "builtin_" : "", abs(e.attrs[0]));
            Window *w = pokewindow(name, stype, i, pos, uimapmaxdist, yaw, pitch, e.attrs[5] != 0 ? e.attrs[5]/100.f : 1.f, e.attrs[6] > 0 ? e.attrs[6] : 0.f, e.attrs[7] > 0 ? e.attrs[7] : 0.f);
            if(w) w->proxinput = inside && (e.attrs[1]&MAPUI_INPUTPROX) != 0 ? 1 : 0;
        }

        identflags = oldflags;
    }

    void mousetrack(float dx, float dy)
    {
        loopi(SURFACE_MAX) if(surfaces[i]) surfaces[i]->mousetrackvec.add(vec2(dx, dy));
    }

    bool cursorlock()
    {
        if(surfaces[surfaceinput]) return surfaces[surfaceinput]->lockcursor;
        return false;
    }
    ICOMMANDV(IDF_SAFE, uigetcursorlock, cursorlock() ? 1 : 0);

    bool interactive()
    {
        if(surfaces[surfaceinput]) return surfaces[surfaceinput]->interactive;
        return false;
    }
    ICOMMANDV(IDF_SAFE, uigetinteractive, interactive() ? 1 : 0);

    int savemap(stream *h)
    {
        int mapmenus = 0;
        loopj(SURFACE_MAX)
        {
            if(j == SURFACE_PROGRESS || !pushsurface(j)) continue;

            enumerate(surface->windows, Window *, w,
            {
                if(!w->mapdef || !w->contents || w->dyn) continue;

                h->printf("mapui %s %d [%s]", w->name, surfacetype, w->contents->body);

                if(w->onshow)
                    h->printf(" [%s]", w->onshow->body);
                else if(w->onhide || w->vistest || w->forcetest) h->printf(" []");

                if(w->onhide)
                    h->printf(" [%s]", w->onhide->body);
                else if(w->vistest || w->forcetest) h->printf(" []");

                if(w->vistest)
                    h->printf(" [%s]", w->vistest->body);
                else if(w->forcetest) h->printf(" []");

                if(w->forcetest)
                    h->printf(" [%s]", w->forcetest->body);

                h->printf("\n\n");

                mapmenus++;
            });

            popsurface();
        }

        loopv(dynuis)
        {
            DynUI *d = dynuis[i];
            if(!d->mapdef || !d->contents) continue;

            h->printf("mapdynui %s [%s]", d->name, d->contents->body);

            if(d->onshow)
                h->printf(" [%s]", d->onshow->body);
            else if(d->onhide || d->vistest || d->forcetest) h->printf(" []");

            if(d->onhide)
                h->printf(" [%s]", d->onhide->body);
            else if(d->vistest || d->forcetest) h->printf(" []");

            if(d->vistest)
                h->printf(" [%s]", d->vistest->body);
            else if(d->forcetest) h->printf(" []");

            if(d->forcetest)
                h->printf(" [%s]", d->forcetest->body);

            h->printf("\n\n");

            mapmenus++;
        }

        return mapmenus;
    }

    void resetmap()
    {
        editminimapview.reset();

        loopj(SURFACE_MAX)
        {
            if(j == SURFACE_PROGRESS || !pushsurface(j)) continue;
            if(j == SURFACE_COMPOSITE) loopvrev(surface->texs)
            {
                Texture *t = surface->texs[i];
                Window *w = surface->windows.find(t->comp, NULL);
                if(!w || !w->mapdef) continue;

                surface->texs.remove(i);
                t->type |= Texture::GC;
                cleanuptexture(t);
            }
            vector<Window *> list;
            enumerate(surface->windows, Window *, w, if(w->mapdef) list.add(w));
            loopv(list) surface->discard(list[i]);
            popsurface();
        }

        loopvrev(dynuis)
        {
            DynUI *d = dynuis[i];
            if(!d->mapdef) continue;
            dynuis.remove(i);
            delete d;
        }
    }

    void setup()
    {
        loopi(MAXARGS)
        {
            defformatstring(argname, "uiarg%d", i+1);
            ident *id = newident(argname, IDF_ARG);
            id->forcenull();
            uiargs.add(id);
        }

        surfacestack.setsize(0);
        loopi(SURFACE_MAX) surfaces[i] = new Surface(i);

        surface = NULL;
        inputsteal = NULL;
        viewports.deletecontents();
    }

    void cleanup()
    {
        loopvrev(dynuis)
        {
            DynUI *d = dynuis[i];
            dynuis.remove(i);
            delete d;
        }

        loopj(SURFACE_MAX)
        {
            if(!pushsurface(j)) continue;
            surface->hideall(true);
            surface->children.setsize(0);
            enumerate(surface->windows, Window *, w, delete w);
            surface->windows.clear();
            popsurface();
        }

        surface = NULL;
        inputsteal = NULL;
        surfacestack.setsize(0);
        loopi(SURFACE_MAX) DELETEP(surfaces[i]);
        viewports.deletecontents();
    }

    #define COMPOSITESIZE (1<<9)
    #define COMPOSITEMAXCURTIME 100
    extern void reloadcomp();
    VARF(IDF_PERSIST, compositesize, 1<<1, 1<<8, 1<<12, reloadcomp());
    VAR(IDF_PERSIST, compositemindelay, 0, 16, VAR_MAX); // minimum ms between animated composite updates
    VAR(IDF_PERSIST, compositemaxtime, 0, 3, VAR_MAX);
    VAR(IDF_PERSIST, compositepause, 0, 1000, VAR_MAX); // stop animating composites not drawn for this long

    VAR(0, compositedebug, 0, 0, 1);

    struct compentry
    {
        Texture *t;
        int wait, elapsed;
    };
    static vector<compentry> compositequeue;

    static void schedulecomposite(vector<Texture *> &textures, uint ticks)
    {
        compositequeue.setsize(0);

        loopv(textures)
        {
            Texture *t = textures[i];
            if(!t || !(t->type & Texture::COMPOSITE)) continue;

            if(t->waiting)
            {
                if(texturequeue::allowed() && assetjobs.pending(t->waiting)) continue;
                t->waiting = 0;
            }

            int wait = 0, elapsed = -1;
            if(!t->delay)
            { // one-time textures get priority
                if(t->rendered >= 2) continue;
                elapsed = ticks - t->last;
            }
            else
            {
                if(t->used < t->last && compositepause && int(ticks - t->used) >= compositepause) continue;
                if((elapsed = t->update(wait, ticks, compositemindelay)) < 0) continue;
            }

            compentry &e = compositequeue.add();
            e.t = t;
            e.wait = wait;
            e.elapsed = elapsed;
        }

        // one-time textures first, then those on a fixed schedule, then oldest first so budget-skipped textures catch up;
        // of the one-time ones, those never drawn go before any that has been, which may have one in it and is finished after this
        compositequeue.sort([](const compentry &a, const compentry &b) {
            bool aonce = !a.t->delay, bonce = !b.t->delay;
            if(aonce != bonce) return aonce > bonce;
            if(aonce && !a.t->rendered != !b.t->rendered) return !a.t->rendered;
            bool afixed = a.t->delay < 0, bfixed = b.t->delay < 0;
            if(afixed != bfixed) return afixed > bfixed;
            return a.t->last < b.t->last;
        });
    }

    GLenum compformat(int format = -1)
    {
        switch(format)
        {
            case 1: return GL_RED;
            case 2: return GL_RG;
            case 3: return GL_RGB;
            case 4: return GL_RGBA;
            default: break;
        }

        return GL_RGBA;
    }

    int formatcomp(GLenum format)
    {
        switch(format)
        {
            case GL_RED: return 1;
            case GL_RG: return 2;
            case GL_RGB: return 3;
            case GL_RGBA: return 4;
        }

        return 4;
    }

    Texture *composite(const char *name, int tclamp, bool mipit, bool msg, bool gc, Texture *tex, bool reload)
    {
        texturequeue queue(false); // it's drawn with its images now, and may never be again
        if(!name || !*name || !pushsurface(SURFACE_COMPOSITE))
        {
            if(msg || compositedebug) conoutf(colourred, "Cannot create null composite texture: %s", name ? name : "<null>");
            return notexture; // need a name
        }

        Texture *t = tex ? tex : textures.access(name);
        if(t && !reload)
        {
            // Strip GC flag with gc=false
            if(!gc && t->type&Texture::GC) t->type &= ~Texture::GC;
            if(identflags&IDF_MAP) t->mapdef = true;
            popsurface();
            if(!wanttexture(t)) return notexture;
            if(t->waiting && !t->rendered) pendingtexture = t->waiting; // so one drawn with this one in it waits too
            return t;
        }

        const char *cmds = NULL, *file = name;
        if(name && name[0] == '<')
        {
            cmds = name;
            file = strchr(name, '>');
            if(file) file++;
            if(!file || !*file)
            {
                if(msg || compositedebug) conoutf(colourred, "Cannot create null composite texture: %s", name);
                popsurface();
                return notexture; // need a name
            }
        }

        bool iscomposite = false;
        float ssize = 0;
        int delay = 0, bpp = -1;
        if(cmds && *cmds == '<')
        {
            #define COMPNUMARGS 3
            const char *cmd = NULL, *end = NULL, *arg[COMPNUMARGS] = { NULL, NULL, NULL };
            cmd = &cmds[1];
            end = strchr(cmd, '>');
            if(end)
            {
                size_t len = strcspn(cmd, ":,><");
                loopi(COMPNUMARGS)
                {
                    arg[i] = strchr(i ? arg[i-1] : cmd, i ? ',' : ':');
                    if(!arg[i] || arg[i] >= end) arg[i] = "";
                    else arg[i]++;
                }
                if(matchstring(cmd, len, "comp"))
                {
                    if(*arg[0]) delay = atoi(arg[0]); // negative is a fixed rate that ignores compositemindelay
                    if(*arg[1]) ssize = atof(arg[1]);
                    if(*arg[2]) bpp = clamp(atoi(arg[2]), 0, 4);
                    iscomposite = true;
                }
            }
            #undef COMPNUMARGS
        }

        if(!iscomposite)
        {
            if(msg || compositedebug) conoutf(colourred, "Not a composite texture: %s", name);
            popsurface();
            return notexture;
        }

        vector<char *> list;
        explodelist(file, list, 5); // name [delay] args [size] [bpp]

        if(list.empty()) // need at least the name
        {
            list.deletearrays();
            if(msg || compositedebug) conoutf(colourred, "Could not composite texture: %s", name);
            popsurface();
            return notexture;
        }

        int argidx = 1;
        if(list.length() >= 2 && isdigit(list[1][0]))
        { // Import from old style
            argidx = 2;
            delay = max(atoi(list[1]), 0);
            if(list.length() >= 4) ssize = atof(list[3]);
            if(list.length() >= 5) bpp = clamp(atoi(list[4]), 0, 4);
        }

        char *cname = list[0], *args = list.length() >= (argidx + 1) ? list[argidx] : NULL;
        int tsize = ssize >= 0 ? int(ssize * compositesize) : abs(int(ssize));
        if(tsize <= 0) tsize = compositesize;
        else if(tsize < 1<<1) tsize = 1<<1;

        if(msg && assetsloading.scopes) progress(0, "Compositing texture: %s (%s)", cname, args && *args ? args : "-");
        if(compositedebug) conoutf(colourwhite, "Compositing texture: %s (%s)", cname, args && *args ? args : "-");
        assetowner owner(assetowner::current == ASSET_OTHER ? int(ASSET_IMAGE) : assetowner::current);
        loadtimer timer(LOADTIME_UPLOAD, name);

        Window *w = surface->windows.find(cname, NULL);
        if(!w)
        {
            list.deletearrays();
            popsurface();
            Texture *r = t ? NULL : textureredirect(name, tclamp, mipit, msg, gc, true); // a reload keeps what it had
            if(r) return r;
            if(!t) filemissing(name);
            if(msg || compositedebug) conoutf(colourred, "Failed to locate composite UI: %s", name);
            return notexture;
        }

        GLint oldfbo = renderfbo; // necessary as a texture can load at pretty much any point in the frame

        GLERROR;
        GLuint fbo = 0;
        glGenFramebuffers_(1, &fbo);
        glBindFramebuffer_(GL_FRAMEBUFFER, fbo);
        renderfbo = fbo;

        GLenum format = compformat(bpp);
        GLuint id = 0;
        glGenTextures(1, &id);
        createtexture(id, tsize, tsize, NULL, tclamp, mipit ? 3 : 0, format, GL_TEXTURE_2D, 0, 0, 0, true, format, true);

        glFramebufferTexture2D_(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, id, 0);

        GLERROR;
        if(glCheckFramebufferStatus_(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            if(msg || compositedebug) conoutf(colourred, "Failed allocating composite texture framebuffer: %s [%u / %u]", name, id, fbo);
            if(id) glDeleteTextures(1, &id);
            if(fbo) glDeleteFramebuffers_(1, &fbo);
            glBindFramebuffer_(GL_FRAMEBUFFER, oldfbo);
            renderfbo = oldfbo;

            list.deletearrays();
            popsurface();

            return notexture;
        }

        glViewport(0, 0, tsize, tsize);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);

        bool kept = false;
        if(t)
        { // reloading, the old one goes only now that there is another to take its place
            if(t->id && (t->rendered || t->kept))
            { // which shows what that had until it is drawn
                GLuint readfbo = 0;
                glGenFramebuffers_(1, &readfbo);
                glBindFramebuffer_(GL_READ_FRAMEBUFFER, readfbo);
                glFramebufferTexture2D_(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->id, 0);
                if(glCheckFramebufferStatus_(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE)
                {
                    glBlitFramebuffer_(0, 0, t->w, t->h, 0, 0, tsize, tsize, GL_COLOR_BUFFER_BIT, GL_LINEAR);
                    kept = true;
                }
                glBindFramebuffer_(GL_READ_FRAMEBUFFER, fbo);
                glDeleteFramebuffers_(1, &readfbo);
            }
            if(t->fbo) glDeleteFramebuffers_(1, &t->fbo);
            if(t->id) glDeleteTextures(1, &t->id);
        }
        else
        {
            char *key = newstring(name);
            t = &textures[key];
            t->owner = assetowner::current;
            t->phase = assetphase::current;
            t->name = key;
            t->comp = newstring(cname);
            t->args = args ? newstring(args) : NULL;
        }
        t->wanted = assetworld;
        t->type = Texture::IMAGE | Texture::COMPOSITE | Texture::ALPHA;
        if(identflags&IDF_MAP) t->mapdef = true; // stays set, a texture Map script shares with the user keeps its arguments
        t->tclamp = tclamp;
        t->mipmap = mipit;
        if(gc) t->type |= Texture::GC;
        if(t->tclamp&0x300) t->type |= Texture::MIRROR;
        t->w = t->h = tsize;
        t->xs = t->ys = ssize >= 0 ? int(t->w * (COMPOSITESIZE / float(t->w))) : t->w;
        t->bpp = formatsize(format);
        t->format = format;
        t->delay = delay;
        t->id = id;
        t->fbo = fbo;
        t->kept = kept;
        t->used = t->last = getclockticks();

        bool hastex = false;
        loopv(surface->texs)
        {
            if(surface->texs[i] != t) continue;
            hastex = true;
            break;
        }
        if(!hastex) surface->texs.add(t);

        if(t->mipmap)
        {
            glActiveTexture_(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, t->id);
            glGenerateMipmap_(GL_TEXTURE_2D);
        }

        glBindFramebuffer_(GL_FRAMEBUFFER, oldfbo);
        renderfbo = oldfbo;
        glViewport(0, 0, hudw, hudh);

        if(msg && assetsloading.scopes) progress(1, "Compositing texture: %s (%s)", cname, args && *args ? args : "-");

        list.deletearrays();
        popsurface();

        return t;
    }

    void removecomposite(Texture *t)
    {
        Surface *s = surfaces[SURFACE_COMPOSITE];
        if(s) s->texs.removeobj(t);
    }

    void reloadcomp()
    {
        enumerate(textures, Texture, t,
        {
            if(!(t.type&Texture::COMPOSITE) || t.freed) continue;
            if(composite(t.name, t.tclamp, t.mipmap, true, t.type&Texture::GC, &t, true) == &t) t.rendered = 0; // or it stays as it was
        });
    }

    void cleangl()
    {
        Image::lasttex = NULL;

        loopj(SURFACE_MAX)
        {
            if(!pushsurface(j)) continue;
            surface->hideall(true);
            loopv(surface->texs) surface->texs[i]->cleanup();
            surface->texs.setsize(0);
            popsurface();
        }
        viewports.deletecontents();
    }

    void updatetextures()
    {
        static bool updating = false;
        if(updating || !pushsurface(SURFACE_COMPOSITE)) return; // progress() can call back in while compositing
        updating = true;

        bool found = false;
        int oldhudw = hudw, oldhudh = hudh, oldsf = surfaceformat;
        GLuint oldfbo = renderfbo;

        poke(true);

        schedulecomposite(surface->texs, uiclockticks);
        CSPERFADD(compqueued, compositequeue.length());
        Uint64 starttime = SDL_GetPerformanceCounter(), budget = Uint64(compositemaxtime) * SDL_GetPerformanceFrequency() / 1000;

        loopv(compositequeue)
        {   // always render at least one, skipped textures are older and go first next frame
            if(i && budget && SDL_GetPerformanceCounter() - starttime >= budget) break;

            Texture *t = compositequeue[i].t;
            int wait = compositequeue[i].wait, elapsed = compositequeue[i].elapsed;

            found = true;
            CSPERFINC(compdone);
            // time since this texture last rendered, bounded after pauses or skips
            uicurtime = t->rendered ? clamp(elapsed, 0, COMPOSITEMAXCURTIME) : curtime;

            GLERROR;
            bool created = false;
            if(!t->fbo)
            {
                glGenFramebuffers_(1, &t->fbo);
                created = true;
            }
            glBindFramebuffer_(GL_FRAMEBUFFER, t->fbo);
            renderfbo = t->fbo;

            if(!t->id)
            {
                if(!t->format) t->format = compformat();
                glGenTextures(1, &t->id);
                assetowner owner(ASSET_IMAGE);
                createtexture(t->id, t->w, t->w, NULL, t->tclamp, t->mipmap ? 3 : 0, t->format, GL_TEXTURE_2D, 0, 0, 0, true, t->format, true);
                created = true;
            }

            GLERROR;
            if(created) glFramebufferTexture2D_(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->id, 0);
            if(created && glCheckFramebufferStatus_(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            {
                if(!t->rendered || compositedebug) conoutf(colourred, "Failed rendering composite texture framebuffer: %s [%u / %u]", t->name, t->id, t->fbo);
                glDeleteFramebuffers_(1, &t->fbo); // recreated and checked again on retry
                t->fbo = 0;
                t->rendered = 2; // one-time textures give up, animated ones retry at their own rate
                t->last = uiclockticks;
                continue;
            }

            hudw = hudh = t->w;
            glViewport(0, 0, hudw, hudh);
            surfaceformat = formatcomp(t->format);

            pendingtexture = 0;
            Window *w = surface->windows.find(t->comp, NULL);
            if(w)
            {
                w->setarg(t->args ? t->args : "", -1);
                compmapdef = t->mapdef;

                surface->show(w);
                surface->build(); // which asks for its images
                bool keep = pendingtexture && (t->rendered || t->kept) && !created; // what it has stays until they're there
                if(!keep)
                {
                    glClearColor(0, 0, 0, 0);
                    glClear(GL_COLOR_BUFFER_BIT);
                    surface->render();
                    if(pendingtexture && !t->rendered)
                    { // empty until it's whole
                        glClearColor(0, 0, 0, 0);
                        glClear(GL_COLOR_BUFFER_BIT);
                    }
                }

                if(t->mipmap && !keep)
                {
                    glActiveTexture_(GL_TEXTURE0);
                    glBindTexture(GL_TEXTURE_2D, t->id);
                    glGenerateMipmap_(GL_TEXTURE_2D);
                }

                surface->hide(w);
                compmapdef = false;
                loopvj(uiargs) uiargs[j]->flags &= ~IDF_MAP;
            }
            else
            {
                glClearColor(0, 0, 0, 0);
                glClear(GL_COLOR_BUFFER_BIT);
            }

            // keep the cadence by carrying over how late this update was
            t->last = wait > 1 && elapsed >= 0 ? uiclockticks - (elapsed % wait) : uiclockticks;

            if(pendingtexture)
            { // drawn again once there may be more to draw it with
                t->waiting = pendingtexture;
                if(!t->rendered && !t->kept) t->shown = -1; // to fade in once it is
                continue;
            }
            t->kept = false;
            if(t->shown < 0) t->shown = max(int(uiclockticks), 1);

            if(t->rendered < 2) t->rendered++;
            if(!t->delay && t->rendered >= 2 && t->fbo)
            { // one-time textures are finished, recreated on demand when reloaded
                glDeleteFramebuffers_(1, &t->fbo);
                t->fbo = 0;
            }
        }

        popsurface();
        uicurtime = curtime;
        updating = false;

        if(found)
        {
            hudw = oldhudw;
            hudh = oldhudh;
            surfaceformat = oldsf;
            glBindFramebuffer_(GL_FRAMEBUFFER, oldfbo);
            renderfbo = oldfbo;
            glViewport(0, 0, hudw, hudh);
        }
    }
    ICOMMANDV(IDF_SAFE, compositecount, surfaces[SURFACE_COMPOSITE] ? surfaces[SURFACE_COMPOSITE]->texs.length() : 0);

    static const int surforder[SURFACE_ALL] = { SURFACE_FOREGROUND, SURFACE_VISOR, SURFACE_BACKGROUND, SURFACE_WORLD };

    void poke(bool ticks)
    {
        uilastmillis = lastmillis;
        uitotalmillis = totalmillis;
        if(ticks)
        {
            uiclockmillis = getclockmillis();
            uiclockticks = getclockticks();
        }
        uicurtime = curtime;

        if(pushsurface(SURFACE_WORLD))
        {   // the World surface only takes input with the cursor over one of its windows, so find where it is first
            loopv(surface->children)
            {
                Window *w = (Window *)surface->children[i];
                if(w->visible && w->allowinput && !w->attached) w->calchit();
            }
            popsurface();
        }

        int oldinput = surfaceinput;
        int textsurface = textfocussurface();
        if(textsurface >= 0 && surfaces[textsurface]) surfaceinput = textsurface;
        else loopi(SURFACE_ALL)
        {
            Surface *s = surfaces[surforder[i]];
            if(!s || !s->allowinput(true, true)) continue;
            surfaceinput = s->type;
            break;
        }
        if(oldinput != surfaceinput) inputsteal = NULL;
    }

    void update()
    {
        checkmapuis();
    }

    void build(bool noview)
    {
        textbuildframe++;
        if(uihidden)
        {
            checktextfields();
            return;
        }

        loopi(SURFACE_ALL)
        {
            if((i == SURFACE_WORLD && noview) || !pushsurface(i))
                continue; // skip world UI's when in noview

            surface->build();
            surface->init();

            popsurface();
        }

        checktextfields();
    }

    void render(int stype)
    {
        if(uihidden || !pushsurface(stype)) return;

        if(surfacetype == SURFACE_PROGRESS)
        {
            if(!pokeui("default", SURFACE_PROGRESS))
            {
                popsurface();
                return;
            }
            surface->build();
        }
        surface->render();

        popsurface();
    }
}
