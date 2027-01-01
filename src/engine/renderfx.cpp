#include "engine.h"

static void gscaledims(int &w, int &h, float scale = 1.0f)
{
    w = max(int(ceilf(w * scale)), 1);
    h = max(int(ceilf(h * scale)), 1);

    if(gscale != 100)
    {
        w = max((w * gscale + 99) / 100, 1);
        h = max((h * gscale + 99) / 100, 1);
    }
}

bool RenderSurface::cleanup()
{
    buffers.deletecontents();
    return true;
}

void RenderSurface::checkformat(int &w, int &h, GLenum &f, GLenum &t, int &n)
{
    w = max(int(w > 0 ? w : vieww), 1);
    h = max(int(h > 0 ? h : viewh), 1);
}

int RenderSurface::setup(int w, int h, GLenum f, GLenum t, int count)
{
    GLuint curfbo = renderfbo;
    bool restore = false;

    loopi(count)
    {
        if(buffers.inrange(i))
        {
            if(buffers[i]->check(w, h, f, t))
                restore = true;
            continue;
        }

        buffers.add(new RenderBuffer(w, h, f, t));
        restore = true;
    }

    if(restore) glBindFramebuffer_(GL_FRAMEBUFFER, curfbo);

    return buffers.length();
}

bool RenderSurface::bindtex(int index, int tmu)
{
    if(!buffers.inrange(index)) return false;

    if(tmu >= 0) glActiveTexture_(GL_TEXTURE0 + tmu);
    glBindTexture(buffers[index]->target, buffers[index]->tex);

    return true;
}

void RenderSurface::savefbo()
{
    origfbo = renderfbo;
    origvieww = vieww;
    origviewh = viewh;
}

bool RenderSurface::bindfbo(int index, int w, int h)
{
    if(!buffers.inrange(index)) return false;
    if(renderfbo == buffers[index]->fbo) return true;

    renderfbo = buffers[index]->fbo;
    vieww = w > 0 && w < buffers[index]->width ? w : buffers[index]->width;
    viewh = h > 0 && h < buffers[index]->height ? h : buffers[index]->height;

    GLERROR;
    glBindFramebuffer_(GL_FRAMEBUFFER, renderfbo);
    glViewport(0, 0, vieww, viewh);

    return true;
}

int RenderSurface::create(int w, int h, GLenum f, GLenum t, int count)
{
    checkformat(w, h, f, t, count);
    return setup(w, h, f, t, count);
}

bool RenderSurface::destroy() { return cleanup(); }

bool RenderSurface::render(int w, int h, GLenum f, GLenum t, int count) { return false; }

bool RenderSurface::swap(int index) { return bindfbo(index); }

bool RenderSurface::draw(int x, int y, int w, int h) { return false; }

void RenderSurface::debug(int w, int h, int index, bool large)
{
    if(hasnoview() || buffers.empty()) return;

    index = max(index > 0 ? clamp(index, 0, buffers.length()) : buffers.length(), 1);

    int sw = w / (large ? index : index * 2), sx = 0, sh = (sw * h) / w;

    loopi(index)
    {
        bool hastex = buffers.inrange(i);
        GLuint tex = hastex ? buffers[i]->tex : notexture->id;
        GLenum targ = hastex ? buffers[i]->target : GL_TEXTURE_2D;

        switch(targ)
        {
            case GL_TEXTURE_RECTANGLE:
            {
                SETSHADER(hudrectrgb);
                break;
            }
            case GL_TEXTURE_2D:
            {
                SETSHADER(hudrgb);
                break;
            }
            default: continue;
        }

        gle::colorf(1, 1, 1);
        glBindTexture(targ, tex);
        if(targ == GL_TEXTURE_2D) debugquad(sx, 0, sw, sh, 0, 0, 1, 1);
        else debugquad(sx, 0, sw, sh, 0, 0, buffers[i]->width, buffers[i]->height);
        sx += sw;
    }
}

bool RenderSurface::save(const char *name, int w, int h, int index)
{
    savefbo();
    if(!bindfbo(index)) return false;

    GLuint tex;
    glGenTextures(1, &tex);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);

    ImageData image(vieww, viewh, 3);
    memset(image.data, 0, 3*vieww*viewh);

    glReadPixels(0, 0, vieww, viewh, GL_RGB, GL_UNSIGNED_BYTE, image.data);

    if(w != vieww || h != viewh) scaleimage(image, w, h);
    saveimage(name, image, imageformat, compresslevel, true);
    glDeleteTextures(1, &tex);

    restorefbo();

    return true;
}

void RenderSurface::restorefbo()
{
    renderfbo = origfbo;
    vieww = origvieww;
    viewh = origviewh;

    GLERROR;
    glBindFramebuffer_(GL_FRAMEBUFFER, renderfbo);
    glViewport(0, 0, vieww, viewh);
}

bool RenderSurface::copy(int index, GLuint fbo, int w, int h, bool linear, bool restore)
{
    if(!buffers.inrange(index)) return false;
    GLuint curfbo = renderfbo;

    GLERROR;
    glBindFramebuffer_(GL_READ_FRAMEBUFFER, fbo);
    glBindFramebuffer_(GL_DRAW_FRAMEBUFFER, buffers[index]->fbo);
    glBlitFramebuffer_(0, 0, w, h, 0, 0, buffers[index]->width, buffers[index]->height, GL_COLOR_BUFFER_BIT, linear ? GL_LINEAR : GL_NEAREST);

    GLERROR;
    if(restore) glBindFramebuffer_(GL_FRAMEBUFFER, curfbo);

    return true;
}


static void setcompositedblend(bool precomposited)
{
    if(precomposited) glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    else glBlendFuncSeparate_(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE_MINUS_DST_ALPHA, GL_ONE);
}

VAR(0, debugaura, 0, 0, 2);
VAR(IDF_PERSIST, auras, 0, 1, 1);
VAR(IDF_PERSIST, auradist, 32, 2048, VAR_MAX);
FVAR(IDF_PERSIST, aurablend, 0, 1, 1);
FVAR(IDF_PERSIST, aurabright, FVAR_NONZERO, 1.5f, 16); // gain applied to the halation so it saturates near the model
FVAR(IDF_PERSIST, aurasize, FVAR_NONZERO, 0.008f, 0.1f); // halation width as a fraction of the view height
FVAR(IDF_PERSIST, auramasktolerance, 0, 2, FVAR_MAX);
FVAR(IDF_PERSIST, aurahidden, 0, 0, 1); // 0 = hole where an on-top model is hidden, otherwise colourise it

VAR(IDF_PERSIST, rimlights, 0, 1, 1);

AuraSurface aurasurf;

void AuraSurface::checkformat(int &w, int &h, GLenum &f, GLenum &t, int &n)
{
    w = renderw;
    h = renderh;
    gscaledims(w, h);
    t = GL_TEXTURE_2D;
    n = 1;
}

int AuraSurface::create(int w, int h, GLenum f, GLenum t, int count)
{
    useshaderbyname("hudaura");

    checkformat(w, h, f, t, count);

    int n = setup(w, h, f, t, count);
    if(buffers.inrange(0))
    {   // the halation is read from the mipmaps of the mask
        glBindTexture(GL_TEXTURE_2D, buffers[0]->tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    }

    return n;
}

bool AuraSurface::check()
{
    return auras != 0;
}

void AuraSurface::reset()
{
    clearauramodels();
    numauras = 0;
    boundsmin = vec2(1, 1);
    boundsmax = vec2(0, 0);
}

void AuraSurface::add(const vec &center, float radius)
{
    if(!auras) return;

    vec eye;
    cammatrix.transform(center, eye);
    float depth = -eye.z;
    if(depth <= -radius) return;

    vec2 lo(0, 0), hi(1, 1);
    if(depth > radius + nearplane)
    {   // screen bounds of the model as fractions of the view
        vec4 pos;
        camprojmatrix.transform(center, pos);
        vec2 ndc = vec2(pos.x, pos.y).div(pos.w), size = vec2(fabs(projmatrix.a.x), fabs(projmatrix.b.y)).mul(radius / depth);
        lo = vec2(ndc).sub(size).mul(0.5f).add(0.5f);
        hi = vec2(ndc).add(size).mul(0.5f).add(0.5f);
        if(hi.x < 0 || hi.y < 0 || lo.x > 1 || lo.y > 1) return;
    }

    boundsmin.min(lo);
    boundsmax.max(hi);
    numauras++;
}

// mipmap level whose texels match the halation width, so it is the same at any resolution
static float aurahalationlod(int height)
{
    return log2f(max(aurasize * height, 1.0f)) - 1;
}

static void bindearlydepth()
{
    glActiveTexture_(GL_TEXTURE0 + TEX_EARLY_DEPTH);
    if(msaalight) glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, msearlydepthtex);
    else glBindTexture(GL_TEXTURE_RECTANGLE, earlydepthtex);
    glActiveTexture_(GL_TEXTURE0);
}

bool AuraSurface::render(int w, int h, GLenum f, GLenum t, int count)
{
    if(!auras || hasnoview() || !numauras || !create(w, h, f, t, count)) return false;

    timer *auratimer = begintimer("Aura Mask");

    savefbo();
    bindfbo(0);

    // the projection the g-buffer used, including any jitter, so the mask lines up with its depth
    matrix4 oldprojmatrix = projmatrix, oldnojittermatrix = nojittermatrix, oldcamprojmatrix = camprojmatrix;
    projmatrix.perspective(fovy, aspect, nearplane, farplane);
    setcamprojmatrix(false);

    int olddrawtex = drawtex;
    drawtex = DRAWTEX_AURA;

    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);

    bindearlydepth();
    vec2 depthscale = renderdepthscale(vieww, viewh);
    GLOBALPARAMF(auramask, depthscale.x, depthscale.y, auramasktolerance);

    // models are drawn in no particular order, so visible pixels take priority over hidden ones
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glBlendEquation_(GL_MAX);
    glEnable(GL_CULL_FACE);

    renderauramaskbatches();

    glDisable(GL_CULL_FACE);
    glBlendEquation_(GL_FUNC_ADD);
    glDisable(GL_BLEND);

    drawtex = olddrawtex;

    projmatrix = oldprojmatrix;
    nojittermatrix = oldnojittermatrix;
    camprojmatrix = oldcamprojmatrix;
    GLOBALPARAM(camprojmatrix, camprojmatrix);
    GLOBALPARAM(lineardepthscale, projmatrix.lineardepthscale());

    restorefbo();

    // the halation never reads past two levels above its own, so skip generating the rest
    glBindTexture(GL_TEXTURE_2D, buffers[0]->tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, max(int(ceilf(aurahalationlod(buffers[0]->height))) + 2, 0));
    glGenerateMipmap_(GL_TEXTURE_2D);

    endtimer(auratimer);

    return true;
}

bool AuraSurface::draw(int x, int y, int w, int h)
{
    if(!auras || hasnoview() || !numauras || buffers.empty()) return false;

    // one quad over every aura so overlapping halations are not added twice
    float halation = aurasize * viewh;
    vec2 viewsize(vieww, viewh),
         lo = vec2(boundsmin).mul(viewsize).sub(halation).max(vec2(0, 0)),
         hi = vec2(boundsmax).mul(viewsize).add(halation).min(viewsize);
    if(lo.x >= hi.x || lo.y >= hi.y) return false;

    hudmatrix.ortho(0, vieww, 0, viewh, -1, 1);
    flushhudmatrix();

    SETSHADER(hudaura);
    bindtex(0, 0);

    LOCALPARAMF(auraparams, 1.0f / vieww, 1.0f / viewh, aurahalationlod(buffers[0]->height), aurabright);
    LOCALPARAMF(auracolour, aurablend, aurahidden);

    // auras only ever brighten what is behind them
    glEnable(GL_BLEND);
    glBlendFuncSeparate_(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);

    hudquad(lo.x, lo.y, hi.x - lo.x, hi.y - lo.y);

    setcompositedblend(false);

    hudmatrix.ortho(0, vieww, viewh, 0, -1, 1);
    flushhudmatrix();

    return true;
}

MPVDECL(VARF, IDF_MAP, haze, 0, 0, 1, hazesurf.create());
MPVDECL(CVAR, IDF_MAP, hazecolour, 0);
MPVDECL(FVAR, IDF_MAP, hazecolourmix, 0, 0.5f, 1);
MPVDECL(FVAR, IDF_MAP, hazeblend, 0, 1, 1);
MPVDECL(SVARF, IDF_MAP, hazetex, "textures/watern", hazesurf.create());
MPVDECL(FVAR, IDF_MAP, hazemindist, 0, 256, FVAR_MAX);
MPVDECL(FVAR, IDF_MAP, hazemaxdist, 0, 1024, FVAR_MAX);
MPVDECL(FVAR, IDF_MAP, hazemargin, FVAR_NONZERO, 32, FVAR_MAX);
MPVDECL(FVAR, IDF_MAP, hazescalex, FVAR_NONZERO, 1, FVAR_MAX);
MPVDECL(FVAR, IDF_MAP, hazescaley, FVAR_NONZERO, 2, FVAR_MAX);
MPVDECL(FVAR, IDF_MAP, hazerefract, FVAR_NONZERO, 2, 10);
MPVDECL(FVAR, IDF_MAP, hazerefract2, FVAR_NONZERO, 4, 10);
MPVDECL(FVAR, IDF_MAP, hazerefract3, FVAR_NONZERO, 8, 10);
MPVDECL(FVAR, IDF_MAP, hazescrollx, FVAR_MIN, 0, FVAR_MAX);
MPVDECL(FVAR, IDF_MAP, hazescrolly, FVAR_MIN, -0.5f, FVAR_MAX);

GETMPV(haze, int);
GETMPV(hazetex, const char *);
GETMPV(hazecolour, const bvec &);
GETMPV(hazecolourmix, float);
GETMPV(hazeblend, float);
GETMPV(hazemindist, float);
GETMPV(hazemaxdist, float);
GETMPV(hazemargin, float);
GETMPV(hazescalex, float);
GETMPV(hazescaley, float);
GETMPV(hazerefract, float);
GETMPV(hazerefract2, float);
GETMPV(hazerefract3, float);
GETMPV(hazescrollx, float);
GETMPV(hazescrolly, float);

VAR(0, debughaze, 0, 0, 2);

#define HAZE_REF_TANX 1.0f // the reference view the world haze ripples are sized by: a 90 degree field of view across a 16:9 screen
#define HAZE_REF_TANY 0.5625f
#define HAZE_REF_DIST_MIN 64.0f // nearest the ripples are sized at, where the haze starts at or near the camera

HazeSurface hazesurf;

VAR(IDF_PERSIST, hazereduce, 0, 1, 2); // how many times the haze bend buffers halve the view's size: 0 full, 1 half, 2 quarter

void HazeSurface::checkformat(int &w, int &h, GLenum &f, GLenum &t, int &n)
{
    w = max(int((w > 0 ? w : vieww)), 1);
    h = max(int((h > 0 ? h : viewh)), 1);
    f = hdrformat;
}

bool HazeSurface::check()
{
    return (gethaze() != 0 && tex) || hashazeparticles();
}

int HazeSurface::create(int w, int h, GLenum f, GLenum t, int count)
{
    tex = NULL;
    if(gethaze() != 0)
    {
        const char *hazename = gethazetex();
        if(hazename[0]) tex = textureload(hazename, 0, true, false);
        if(tex == notexture) tex = NULL;
        useshaderbyname("hazetint");
    }
    if(!check()) return -1;

    useshaderbyname("hazebend");
    useshaderbyname("hazeapply");

    checkformat(w, h, f, t, count);

    GLuint curfbo = renderfbo;
    bool restore = false;
    loopi(MAX)
    {
        GLenum format = i == COPY ? f : (i == WEIGHT ? GL_RG16F : GL_RGBA16F);
        int bw = i == COPY ? w : max(w>>hazereduce, 1), bh = i == COPY ? h : max(h>>hazereduce, 1);
        if(buffers.inrange(i))
        {
            if(buffers[i]->check(bw, bh, format, t)) restore = true;
            continue;
        }
        buffers.add(new RenderBuffer(bw, bh, format, t));
        restore = true;
    }
    if(restore)
    {
        // the layers and their weights are drawn together, through the UNDER buffer's framebuffer
        glBindFramebuffer_(GL_FRAMEBUFFER, buffers[UNDER]->fbo);
        glFramebufferTexture2D_(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, t, buffers[OVER]->tex, 0);
        glFramebufferTexture2D_(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT2, t, buffers[WEIGHT]->tex, 0);
        static const GLenum drawbufs[3] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2 };
        glDrawBuffers_(3, drawbufs);
        glBindFramebuffer_(GL_FRAMEBUFFER, curfbo);
    }

    return buffers.length();
}

bool HazeSurface::prepare(bool layered)
{
    bending = under = false;
    if(!(DRAWTEX_HAZE&(1<<drawtex)) || create() <= 0) return false;
    bool world = gethaze() != 0 && tex, parts = hashazeparticles();
    if(!world && !parts) return false;

    glBindFramebuffer_(GL_FRAMEBUFFER, buffers[UNDER]->fbo);
    glViewport(0, 0, buffers[UNDER]->width, buffers[UNDER]->height);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);

    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);

    glActiveTexture_(GL_TEXTURE0 + TEX_EARLY_DEPTH);
    if(msaalight) glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, msearlydepthtex);
    else glBindTexture(GL_TEXTURE_RECTANGLE, earlydepthtex);
    glActiveTexture_(GL_TEXTURE0 + TEX_CURRENT_DEPTH);
    if(msaalight) glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, msdepthtex);
    else glBindTexture(GL_TEXTURE_RECTANGLE, gdepthtex);
    glActiveTexture_(GL_TEXTURE0);
    GLOBALPARAM(linearworldmatrix, linearworldmatrix);
    GLOBALPARAMF(hazefragscale, float(buffers[COPY]->width)/buffers[UNDER]->width);

    if(world)
    {
        float refract = gethazerefract(), refract2 = gethazerefract2(), refract3 = gethazerefract3();
        GLOBALPARAMF(hazerefract, refract, refract2, refract3);
        float margin = gethazemargin(), mindist = gethazemindist(), maxdist = max(max(mindist, gethazemaxdist())-mindist, margin), blend = gethazeblend();
        GLOBALPARAMF(hazeparams, mindist, 1.0f/maxdist, 1.0f/margin, blend);
        float xscale = gethazescalex(), yscale = gethazescaley(), scroll = lastmillis/1000.0f, xscroll = gethazescrollx()*scroll, yscroll = gethazescrolly()*scroll;
        GLOBALPARAMF(hazetexgen, xscale, yscale, xscroll, yscroll);
        // the ripples are sized in the world so that where the haze starts they look as they would spread over the screen
        // at the reference view, and the far ones keep the size they have where the haze is full
        float refdist = max(mindist, HAZE_REF_DIST_MIN);
        GLOBALPARAMF(hazeworld, 1.0f/(refdist*HAZE_REF_TANX), 1.0f/(refdist*HAZE_REF_TANY), refdist, mindist + maxdist);
        settexture(tex);
        SETSHADER(hazebend);
        screenquad();
    }

    if(parts) renderhazeparticles();

    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glBindFramebuffer_(GL_FRAMEBUFFER, msaalight ? mshdrfbo : hdrfbo);
    glViewport(0, 0, vieww, viewh);

    bending = true;
    under = layered;
    return true;
}

void HazeSurface::apply(bool over)
{
    if(!bending || (!over && !under)) return;

    if(msaalight)
    {
        glBindFramebuffer_(GL_READ_FRAMEBUFFER, mshdrfbo);
        glBindFramebuffer_(GL_DRAW_FRAMEBUFFER, buffers[COPY]->fbo);
        glBlitFramebuffer_(0, 0, buffers[COPY]->width, buffers[COPY]->height, 0, 0, buffers[COPY]->width, buffers[COPY]->height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer_(GL_FRAMEBUFFER, mshdrfbo);
    }
    else
    {
        bindtex(COPY, 0);
        glCopyTexSubImage2D(GL_TEXTURE_RECTANGLE, 0, 0, 0, 0, 0, buffers[COPY]->width, buffers[COPY]->height);
    }

    GLboolean depthtest = glIsEnabled(GL_DEPTH_TEST), blend = glIsEnabled(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);

    bindtex(WEIGHT, 2);
    bindtex(over ? OVER : UNDER, 1);
    bindtex(COPY, 0);
    SETSHADER(hazeapply);
    LOCALPARAMF(hazeapplysel, over ? 0 : 1, over ? 1 : 0, buffers[COPY]->height/HAZE_REF_HEIGHT, float(buffers[UNDER]->width)/buffers[COPY]->width);
    screenquad();

    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    if(blend) glEnable(GL_BLEND);
    if(depthtest) glEnable(GL_DEPTH_TEST);

    if(over) bending = under = false;
}

bool HazeSurface::render(int w, int h, GLenum f, GLenum t, int count)
{
    apply(true);
    return true;
}

// the world haze tint, which each surface takes at its own distance as it's drawn; the opaque scene is tinted in one pass, and
// until then the tint stays off, as what is drawn before it is tinted by that pass
static vec4 curhazetint(0, 0, 0, 0);

void resethazetint()
{
    GLOBALPARAM(hazetint, curhazetint);
}

void zerohazetint()
{
    GLOBALPARAMF(hazetint, 0, 0, 0, curhazetint.w);
}

void clearhazetint()
{
    curhazetint = vec4(0, 0, 0, 0);
    resethazetint();
}

bool renderhazetint()
{
    clearhazetint();
    if(!(DRAWTEX_HAZE&(1<<drawtex)) || gethaze() == 0) return false;

    // as the bend used to carry the tint, a haze texture with no colour tints nothing, and with one the bend's blend scales it
    const bvec &color = getworldcol(WORLDCOL_S_HAZE);
    float amount = gethazecolourmix();
    if(hazesurf.tex) amount = color.iszero() ? 0.0f : amount*gethazeblend();
    if(amount <= 0) return false;

    curhazetint = vec4(color.tocolor().mul(ldrscale), amount);
    resethazetint();
    float margin = gethazemargin(), mindist = gethazemindist(), maxdist = max(max(mindist, gethazemaxdist())-mindist, margin);
    GLOBALPARAMF(hazetintparams, mindist, 1.0f/maxdist, 1.0f/margin);
    GLOBALPARAM(linearworldmatrix, linearworldmatrix); // otherwise only set once the transparent layers are drawn

    GLboolean depthtest = glIsEnabled(GL_DEPTH_TEST);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glActiveTexture_(GL_TEXTURE0 + TEX_EARLY_DEPTH);
    if(msaalight) glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, msearlydepthtex);
    else glBindTexture(GL_TEXTURE_RECTANGLE, earlydepthtex);
    glActiveTexture_(GL_TEXTURE0);

    SETSHADER(hazetint);
    screenquad();

    glDisable(GL_BLEND);
    if(depthtest) glEnable(GL_DEPTH_TEST);
    return true;
}

VAR(0, debugvisor, 0, 0, 2);

VAR(IDF_PERSIST, visorglassallow, 0, 2, 2);
bool hasglass() { return visorglassallow && (visorglassallow >= 2 || hud::hasinput(true)); }

FVAR(IDF_PERSIST, visorglasssize, 0, 0.016f, 0.1f); // blur width as a fraction of the view height
FVAR(IDF_PERSIST, visorglasssizeload, 0, 0.008f, 0.1f);
FVAR(IDF_PERSIST, visorglassmix, FVAR_NONZERO, 4, FVAR_MAX);
FVAR(IDF_PERSIST, visorglassmin, 0, 0, 1);
FVAR(IDF_PERSIST, visorglassmax, 0, 1, 1);

VAR(IDF_PERSIST, visormode, 0, 1, 7); // bitwise: 1 = in-game, 2 = loading screen, 4 = while editing
FVAR(IDF_PERSIST, visorcurve, 0, 0.08f, 0.2f); // pincushion warp, how much the centre shrinks while the corners stay put

FVAR(IDF_PERSIST, hudglow, 0, 0.5f, 1); // how much light spreads around everything drawn over the world
FVAR(IDF_PERSIST, hudglowsize, 0, 0.016f, 0.1f); // how far the glow spreads, as a fraction of the view height
FVAR(IDF_PERSIST, hudglowfade, 0, 0, 1); // how much the glow fades where the HUD is dense up close, like between and inside letters

ICOMMANDV(0, visorenabled, visorsurf.check() ? 1 : 0);

VAR(IDF_PERSIST, showloadingaspect, 0, 1, 1);
VAR(IDF_PERSIST, showloadingmapbg, 0, 1, 1);
VAR(IDF_PERSIST, showloadinglogos, 0, 1, 1);

CVAR(IDF_PERSIST, backgroundcolour, 0x200000);
TVAR(IDF_PERSIST, backgroundtex, "<nocompress>textures/menubg", 3); // static fallback, baked by backgroundsnapshot

// scene layout in screen heights from the centre of the screen, y down; the baked still is made from it, so it needs backgroundsnapshot
// again after a change or the scene jumps as it fades in
FVAR(IDF_PERSIST, backgroundeclipsey, -1, -0.26f, 1); // height of the eclipse in the menu background, in screen heights down from the middle
FVAR(IDF_PERSIST, backgroundeclipsesize, 0.01f, 0.085f, 1); // radius of the eclipsing planet in the menu background, in screen heights
FVAR(IDF_PERSIST, backgroundeclipseoffset, 0, 0.37f, 2); // how far the sun peeks over the planet in the menu background, in planet radii
FVAR(IDF_PERSIST, backgroundeclipsesun, 0.1f, 0.9f, 2); // size of the sun in the menu background, relative to the planet
FVAR(IDF_PERSIST, backgroundhorizonglow, 0, 0.09f, 1); // brightness of the glow along the horizon in the menu background
FVAR(IDF_PERSIST, backgroundlift, -1, 0.05f, 1); // how far the menu background is raised to leave room for the lyrics under the figures, in screen heights
FVAR(IDF_PERSIST, backgroundeclipseaway, 0, 0.35f, 2); // how far above the top of the screen the eclipse is kept when it's left out, still lighting the menu background, in screen heights

// the lettering beside the eclipse, in planet radii, two radii tall and centred on the eclipse as a whole
FVAR(IDF_PERSIST, backgroundlogogap, 0, 1.2f, 10); // gap between the eclipse and the lettering in the menu background, in planet radii
FVAR(IDF_PERSIST, backgroundlogowidth, 1, 5.3f, 20); // width of the lettering in the menu background, in planet radii
FVAR(IDF_PERSIST, backgroundlogomiddle, -2, -0.135f, 2); // height of the lettering against the eclipse in the menu background, in planet radii down from its middle
#define BACKGROUNDLOGORIGHT     (backgroundeclipsesize*(backgroundlogogap + backgroundlogowidth)) // eclipse to the lettering's right edge
#define BACKGROUNDLOGOCENTRE    (backgroundeclipsesize*(backgroundlogogap + backgroundlogowidth*0.5f)) // eclipse to the lettering's middle
#define BACKGROUNDLOGOWHOLE     ((BACKGROUNDLOGORIGHT - backgroundeclipsesize)*0.5f) // eclipse to the middle of it and the lettering together

// where the lettering is within the 1292x560 logotext image
#define BACKGROUNDLOGOIMGASPECT (1292/560.0f)
#define BACKGROUNDLOGOIMGLEFT   (94/1292.0f)
#define BACKGROUNDLOGOIMGTALL   (422/560.0f)
#define BACKGROUNDLOGOIMGMIDDLE (261/560.0f)

// the figures either side of the eclipse, see menubg_figures
#define MAXBACKGROUNDFIGURES    6
FVAR(IDF_PERSIST, backgroundfigurereach, 0.1f, 0.47f, 2); // how far out the outermost figures stand in the menu background, in screen heights
FVAR(IDF_PERSIST, backgroundfigurearms, 0, 0.2f, 1); // how far the arms of the outermost figures reach past where they stand in the menu background, in screen heights
FVAR(IDF_PERSIST, backgroundfigurespread, 0.1f, 0.6f, 1); // figures in the menu background are squeezed no tighter than this share of their spread before the scene is zoomed out instead
FVAR(IDF_PERSIST, backgroundedgemargin, 0, 0.02f, 0.5f); // how far inside the left edge the menu background's figures are kept, in screen heights
FVAR(IDF_PERSIST, backgroundmenugap, 0, 0.08f, 0.5f); // how far clear of the menu the background's figures and lettering are kept, in screen heights
FVAR(IDF_PERSIST, backgroundmenuleft, 0, 0.65f, 1); // how far across the menu is taken to start until it says where it is, as a share of the screen's width
FVAR(IDF_PERSIST, backgroundmenushift, -1, 0.1f, 1); // how much further across than backgroundmenuleft the menu is taken to start, in screen heights
FVAR(IDF_PERSIST, backgroundmenuwidth, 0, 0.4f, 2); // how wide the menu is taken to be until it says so, in screen heights
#define BACKGROUNDMISTREACH     2.45f // in figure heights, where the mist fades out in layer 2 of hudbackground

// the baked still holds this much of the scene in screen heights, centred on the middle of the screen: wide enough to slide the
// eclipse to wherever the menu puts it, tall enough for the scene zoomed out on a square screen, with the lettering in its middle
#define BACKGROUNDSTILLWIDTH    3.2f
#define BACKGROUNDSTILLSPAN     2.5f
#define BACKGROUNDSTILLASPECT   (BACKGROUNDSTILLWIDTH/BACKGROUNDSTILLSPAN)
#define BACKGROUNDSTILLECLIPSE  (BACKGROUNDSTILLWIDTH*0.5f - BACKGROUNDLOGOCENTRE) // eclipse from the still's left edge

VAR(IDF_PERSIST, backgroundfadein, 1, 250, 10000); // how long the live menu background takes to fade in over the still shown while loading
VAR(IDF_PERSIST, backgroundfadestep, 1, 33, 1000); // the most the menu background's fade moves in a frame, so slow first frames can't skip it

// noise the scene samples, precomputed in composites; the sky and veil drift slowly so update at fixed rates compositemindelay can't step
#define BACKGROUNDNOISE         "<comp:0,-256,2>noiselut"
#define BACKGROUNDSKY           "<comp:-16,-512,4>menusky" // three channels, but drivers needn't draw to a texture without alpha
#define BACKGROUNDVEIL          "<comp:-50,-256,1>fbmpolar [params2 = 3.6; drift1 = 0.05; drift2 = -0.03]"
#define BACKGROUNDMIST          "<comp:-16,-512,2>menumist"

FVARR(backgroundhorizoncurve, 0.3f); // how far the horizon rises towards the sides, a var for the menumist composite
FVARR(backgroundhorizony, 0.1f);
FVARR(backgroundaspect, 1.0f); // of the view the menusky and menumist composites are drawn for
FVAR(0, backgroundbeat, 0, 0, 1); // horizon glow pulse with the music, set by the menu UI each frame

// set by calcbackgroundlayout: eclipse offset from the centre, zoom, figure spread and the scene's middle down the screen
FVAR(0, backgroundx, -2, -0.38f, 2);
FVAR(0, backgroundzoom, 0.1f, 1, 1);
FVAR(0, backgroundspread, 0, 1, 1);
FVAR(0, backgroundmiddle, 0, 0.5f, 1);
// where the horizon dips lowest and the figures stand, which centring moves apart from the eclipse, and how far down the figures are
// kept as centring raises the rest of the scene
FVAR(0, backgroundhorizonx, -2, -0.38f, 2);
FVAR(0, backgroundfiguredrop, 0, 0, 1);

// the live scene, fed by the menu UI each frame
static struct BackgroundScene
{
    bool placed; // backgroundlayout has said where the main menu sits
    float menuleft, menushift, menuwidth; // where that is
    float centre, centrezoom, centrelift; // how far the scene is centred on the screen, the most it's zoomed then and how far it's raised
    int centreframe; // the frame the centring was last given in, as the menu stops giving it when it's hidden
    vec4 figures[MAXBACKGROUNDFIGURES]; // x, y, height, fade
    bool drawn, live; // drawn by drawnoview this frame, and fading in or faded in over the baked still
    int fadelast;
    float fade; // how far the live scene has faded in

    BackgroundScene() : placed(false), menuleft(0), menushift(0), menuwidth(0), centre(0), centrezoom(1), centrelift(0), centreframe(-1), drawn(false), live(false), fadelast(0), fade(0)
    {
        clearfigures();
    }

    void clearfigures() { loopi(MAXBACKGROUNDFIGURES) figures[i] = vec4(0, 0, 0, 0); }

    // how much of the baked still is left showing over the live scene
    float intro() const { return live ? 1.0f - fade : 0.0f; }

    // starts or advances the fade from the baked still into the live scene
    void fadein()
    {
        if(!live)
        {
            live = true;
            fade = 0;
        }
        else fade = min(fade + clamp(totalmillis - fadelast, 0, backgroundfadestep)/float(backgroundfadein), 1.0f);
        fadelast = totalmillis;
    }
} backgroundscene;

// the eclipse on a screen of the given aspect as x, y, radius, in screen heights from the top left
static vec calcbackgroundeclipse(float aspect)
{
    return vec(aspect*0.5f + backgroundx, backgroundmiddle + backgroundeclipsey*backgroundzoom, backgroundeclipsesize*backgroundzoom);
}

// the logotext image beside an eclipse as x, y, w, h
static vec4 calcbackgroundlogo(const vec &e)
{
    float h = e.z*2/BACKGROUNDLOGOIMGTALL, w = h*BACKGROUNDLOGOIMGASPECT;
    return vec4(e.x + e.z*backgroundlogogap - w*BACKGROUNDLOGOIMGLEFT, e.y + e.z*backgroundlogomiddle - h*BACKGROUNDLOGOIMGMIDDLE, w, h);
}

static float backgroundfigureside(float spread) { return backgroundfigurereach*spread + backgroundfigurearms; }
static float backgroundscenewidth(float spread) { return backgroundfigureside(spread) + max(backgroundfigureside(spread), BACKGROUNDLOGORIGHT); }

// fits the figures and lettering left of the menu, squeezing the figures first and zooming out only once they can't squeeze further,
// then moves the eclipse so the lettering is centred on the screen, squeezing the figures again to make room
static void calcbackgroundlayout(float aspect)
{
    if(!backgroundscene.placed)
    {
        backgroundscene.menuleft = backgroundmenuleft;
        backgroundscene.menushift = backgroundmenushift;
        backgroundscene.menuwidth = backgroundmenuwidth;
    }
    float right = min(backgroundscene.menuleft*aspect + backgroundscene.menushift, aspect - backgroundscene.menuwidth) - backgroundmenugap,
          room = right - backgroundedgemargin;
    backgroundzoom = backgroundspread = 1;
    if(room < backgroundscenewidth(backgroundfigurespread))
    {
        backgroundspread = backgroundfigurespread;
        backgroundzoom = clamp(room/backgroundscenewidth(backgroundfigurespread), 0.1f, 1.0f);
    }
    else if(room < backgroundscenewidth(1))
    {
        float side = room >= BACKGROUNDLOGORIGHT*2 ? room*0.5f : room - BACKGROUNDLOGORIGHT; // widest side where side + max(side, logo) fits
        backgroundspread = clamp((side - backgroundfigurearms)/backgroundfigurereach, backgroundfigurespread, 1.0f);
    }
    float middle = min(aspect*0.5f - backgroundzoom*BACKGROUNDLOGOCENTRE, right - backgroundzoom*max(backgroundfigureside(backgroundspread), BACKGROUNDLOGORIGHT)),
          squeeze = ((middle - backgroundedgemargin)/backgroundzoom - backgroundfigurearms)/backgroundfigurereach;
    backgroundspread = clamp(squeeze, backgroundfigurespread, backgroundspread);
    backgroundx = max(middle, backgroundedgemargin + backgroundzoom*backgroundfigureside(backgroundspread)) - aspect*0.5f;
    backgroundhorizonx = backgroundx;
    backgroundfiguredrop = 0;
    if(backgroundscene.centre > 0)
    {   // blends to the horizon and figures in the middle of the screen, the eclipse and lettering centred together over them, raised to
        // leave room for a heading
        float b = backgroundscene.centre;
        backgroundzoom = lerp(backgroundzoom, min(backgroundzoom, backgroundscene.centrezoom), b);
        backgroundhorizonx = lerp(backgroundx, 0.0f, b);
        backgroundx = lerp(backgroundx, -BACKGROUNDLOGOWHOLE*backgroundzoom, b);
        backgroundfiguredrop = backgroundscene.centrelift*b;
        float side = (aspect*0.5f - backgroundedgemargin)/backgroundzoom;
        backgroundspread = lerp(backgroundspread, clamp((side - backgroundfigurearms)/backgroundfigurereach, backgroundfigurespread, 1.0f), b);
    }
    backgroundmiddle = 0.5f - backgroundlift*backgroundzoom - backgroundfiguredrop;
}

ICOMMAND(0, backgroundlayout, "ffffff", (float *left, float *width, float *shift, float *centre, float *centrezoom, float *centrelift),
{
    backgroundscene.placed = true;
    backgroundscene.menuleft = clamp(*left, 0.0f, 1.0f);
    backgroundscene.menuwidth = clamp(*width, 0.0f, 10.0f);
    backgroundscene.menushift = clamp(*shift, -10.0f, 10.0f);
    backgroundscene.centre = clamp(*centre, 0.0f, 1.0f);
    backgroundscene.centrezoom = *centrezoom > 0 ? clamp(*centrezoom, 0.1f, 1.0f) : 1.0f;
    backgroundscene.centrelift = clamp(*centrelift, 0.0f, 0.5f);
    backgroundscene.centreframe = frameloops;
    calcbackgroundlayout(hudw/float(hudh));
});

// whether the live scene has finished dissolving in from the baked still, which only holds the scene as it's laid out beside the menu
ICOMMAND(0, backgroundlive, "", (), intret(backgroundscene.live && backgroundscene.intro() <= 0 ? 1 : 0));

ICOMMAND(0, backgroundeclipse, "", (),
{
    vec e = calcbackgroundeclipse(hudw/float(hudh));
    defformatstring(str, "%f %f %f", e.x, e.y, e.z);
    result(str);
});

ICOMMAND(0, backgroundlogo, "", (),
{
    vec4 l = calcbackgroundlogo(calcbackgroundeclipse(hudw/float(hudh)));
    defformatstring(str, "%f %f %f %f", l.x, l.y, l.z, l.w);
    result(str);
});

// maps a scene position to UI coordinates, which are one unit high and uiaspect wide
ICOMMAND(0, backgroundpos, "ff", (float *x, float *y),
{
    defformatstring(str, "%f %f", hudw/float(hudh)*0.5f + *x, backgroundmiddle + *y);
    result(str);
});

ICOMMAND(0, backgroundfigure, "iffff", (int *n, float *x, float *y, float *h, float *fade),
    if(*n >= 0 && *n < MAXBACKGROUNDFIGURES) backgroundscene.figures[*n] = vec4(*x, *y, max(*h, 0.0f), clamp(*fade, 0.0f, 1.0f)));

// the precomputed sky, veil and mist, true once all of them are drawn
static bool loadbackgroundcomposites(Texture *&sky, Texture *&veil, Texture *&mist)
{
    sky = textureload(BACKGROUNDSKY, 3, true, false);
    veil = textureload(BACKGROUNDVEIL, 2, true, false);
    mist = textureload(BACKGROUNDMIST, 3, true, false);
    return sky->rendered && veil->rendered && mist->rendered;
}

// whether the composites the live scene samples are drawn, starting them off if they haven't been asked for yet
static bool backgroundcompositesready()
{
    Texture *sky, *veil, *mist;
    return textureload(BACKGROUNDNOISE, 0, true, false)->rendered && loadbackgroundcomposites(sky, veil, mist);
}

// binds the noise, and the composites if they're used and ready, returning whether they are
static bool bindbackgroundnoise(bool precomputed)
{
    Texture *noise = textureload(BACKGROUNDNOISE, 0, true, false), *sky = NULL, *veil = NULL, *mist = NULL;
    bool usecomp = precomputed && loadbackgroundcomposites(sky, veil, mist);
    glActiveTexture_(GL_TEXTURE1);
    settexture(noise);
    if(usecomp)
    {
        glActiveTexture_(GL_TEXTURE2);
        settexture(sky);
        glActiveTexture_(GL_TEXTURE3);
        settexture(veil);
        glActiveTexture_(GL_TEXTURE5);
        settexture(mist);
    }
    glActiveTexture_(GL_TEXTURE0);
    return usecomp;
}

// layer 0 is the scene, 1 the fog over anything standing in it, 2 the mist around a figure; area is the part of the screen drawn over
// the snapshot isn't precomputed, as the composites are only drawn for the view's aspect
// a loading screen leaves the eclipse out, as its own logo is already on the screen
static void drawbackgroundscene(float aspect, float time, float level, int layer = 0, bool precomputed = true, int figure = 0, const vec4 &area = vec4(0, 0, 1, 1), bool eclipse = true)
{
    bool usecomp = bindbackgroundnoise(precomputed);
    float ey = eclipse ? backgroundeclipsey : -backgroundmiddle/backgroundzoom - backgroundeclipseaway;
    vec4 letters = calcbackgroundlogo(vec(backgroundx, ey, backgroundeclipsesize)); // for the corona's flames to wisp off
    hudbackgroundshader->set();
    LOCALPARAMF(scenefade, 1.0f - backgroundscene.intro());
    LOCALPARAMF(usecomp, usecomp ? 1 : 0);
    LOCALPARAMF(time, time);
    LOCALPARAMF(aspect, aspect);
    LOCALPARAMF(level, level);
    LOCALPARAMF(layer, layer);
    LOCALPARAMF(eclipse, backgroundx, ey, backgroundeclipsesize, backgroundeclipseoffset);
    LOCALPARAMF(sunsize, backgroundeclipsesun);
    LOCALPARAMF(lettering, backgroundlogogap + backgroundlogowidth*0.5f + 0.3f, backgroundlogomiddle);
    LOCALPARAMF(horizon, backgroundhorizonx, backgroundhorizony, backgroundhorizoncurve, backgroundhorizonglow);
    LOCALPARAMF(beat, backgroundbeat);
    LOCALPARAMF(zoom, backgroundzoom);
    LOCALPARAMF(middle, backgroundmiddle);
    LOCALPARAMV(figures, backgroundscene.figures, MAXBACKGROUNDFIGURES);
    LOCALPARAMF(mistfigure, figure);
    LOCALPARAM(letters, letters);
    glActiveTexture_(GL_TEXTURE4);
    settexture(textureload(logotexttex, 3, true, false));
    glActiveTexture_(GL_TEXTURE0);
    hudquad(area.x, area.y, area.z, area.w);
}

// blends a layer of the live scene over what the UI has drawn
static void drawbackgroundoverlay(int layer, int figure = 0, const vec4 &area = vec4(0, 0, 1, 1))
{
    pushhudmatrix();
    hudmatrix.ortho(0, 1, 1, 0, -1, 1);
    flushhudmatrix();
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    drawbackgroundscene(viewh/float(vieww), lastmillis/1000.0f, game::darkness(DARK_UI), layer, true, figure, area);
    pophudmatrix();
    resethudshader();
}

// called by the menu UI just after each figure, so its mist is covered by those drawn in front of it
void drawbackgroundmist(int n)
{
    if(!backgroundscene.drawn || n < 0 || n >= MAXBACKGROUNDFIGURES || backgroundscene.figures[n].z <= 0) return;

    const vec4 &f = backgroundscene.figures[n];
    float aspect = viewh/float(vieww), reach = f.z*BACKGROUNDMISTREACH, base = f.y - f.z*0.1f + backgroundmiddle,
          x1 = max((f.x - reach*0.95f)*aspect + 0.5f, 0.0f), x2 = min((f.x + reach*0.95f)*aspect + 0.5f, 1.0f),
          y1 = max(base - reach*0.17f, 0.0f), y2 = min(base + reach*0.28f, 1.0f);
    if(x2 > x1 && y2 > y1) drawbackgroundoverlay(2, n, vec4(x1, y1, x2 - x1, y2 - y1));
}

static void drawbackgroundfog()
{
    if(!backgroundscene.drawn) return;
    drawbackgroundoverlay(1);
    backgroundscene.clearfigures(); // registered again by the next frame's UI
}

// the height follows from BACKGROUNDSTILLASPECT
static void backgroundsnapshot(const char *name, int w)
{
    if(!engineready || !hudbackgroundshader || !*name || w <= 0) return;

    int sw = min(w, hwtexsize), sh = max(int(sw/BACKGROUNDSTILLASPECT + 0.5f), 1);
    GLuint tex, fbo;
    glGenTextures(1, &tex);
    glGenFramebuffers_(1, &fbo);
    glBindFramebuffer_(GL_FRAMEBUFFER, fbo);
    createtexture(tex, sw, sh, NULL, 3, 1, GL_RGB8, GL_TEXTURE_2D);
    glFramebufferTexture2D_(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    if(glCheckFramebufferStatus_(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE)
    {
        glViewport(0, 0, sw, sh);
        pushhudmatrix();
        hudmatrix.ortho(0, 1, 0, 1, -1, 1); // flipped so the rows read back top down
        flushhudmatrix();

        // zoomed out to the still's span, caught between beats
        float oldx = backgroundx, oldzoom = backgroundzoom, oldmiddle = backgroundmiddle, oldbeat = backgroundbeat;
        backgroundbeat = 0;
        backgroundzoom = 1/BACKGROUNDSTILLSPAN;
        backgroundmiddle = 0.5f;
        backgroundx = BACKGROUNDSTILLECLIPSE*backgroundzoom - sw/float(sh)*0.5f;
        glDisable(GL_BLEND);
        drawbackgroundscene(sh/float(sw), 0, 1, 0, false);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        drawbackgroundscene(sh/float(sw), 0, 1, 1, false);
        backgroundx = oldx;
        backgroundzoom = oldzoom;
        backgroundmiddle = oldmiddle;
        backgroundbeat = oldbeat;

        pophudmatrix();
        resethudshader();

        ImageData image(sw, sh, 3);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, sw, sh, GL_RGB, GL_UNSIGNED_BYTE, image.data);
        saveimage(name, image, imageformat, compresslevel, false);
        conoutf(colourwhite, "Saved background snapshot: %s (%dx%d)", name, sw, sh);
    }
    else conoutf(colourred, "Error: Failed allocating background snapshot buffer");

    glBindFramebuffer_(GL_FRAMEBUFFER, renderfbo);
    glViewport(0, 0, hudw, hudh);
    glDeleteFramebuffers_(1, &fbo);
    glDeleteTextures(1, &tex);
}
ICOMMAND(0, backgroundsnapshot, "si", (char *name, int *w), backgroundsnapshot(name, *w));

// the baked still, loaded as only the part the view shows at the size it's shown and freed once the live scene replaces it;
// the image is kept while in use so a GL reset only has to upload it again
static struct BackgroundStill
{
    string name;
    bool failed;
    ImageData image;
    GLuint tex;
    vec4 texarea, viewarea; // the part of the still shown, and the part of the view it covers, short of all of it only where the
                            // view shows more of the scene than the still holds

    BackgroundStill() : failed(false), tex(0) { name[0] = '\0'; }

    void cleanup()
    {
        if(tex)
        {
            glDeleteTextures(1, &tex);
            tex = 0;
        }
    }

    void reset()
    {
        cleanup();
        image.cleanup();
        name[0] = '\0';
        failed = false;
    }

    // lines the still up with the live scene, false if none of it is in view
    bool calcarea()
    {
        float aspect = vieww/float(viewh), ex = aspect*0.5f + backgroundx, span = backgroundzoom*BACKGROUNDSTILLSPAN,
              u0 = (BACKGROUNDSTILLECLIPSE - ex/backgroundzoom)/BACKGROUNDSTILLWIDTH, u1 = (BACKGROUNDSTILLECLIPSE + (aspect - ex)/backgroundzoom)/BACKGROUNDSTILLWIDTH,
              v0 = 0.5f - backgroundmiddle/span, v1 = 0.5f + (1 - backgroundmiddle)/span;
        texarea.x = max(u0, 0.0f);
        texarea.y = max(v0, 0.0f);
        texarea.z = min(u1, 1.0f) - texarea.x;
        texarea.w = min(v1, 1.0f) - texarea.y;
        if(texarea.z <= 0 || texarea.w <= 0) return false;
        viewarea = vec4((texarea.x - u0)/(u1 - u0), (texarea.y - v0)/(v1 - v0), texarea.z/(u1 - u0), texarea.w/(v1 - v0));
        return true;
    }

    // the texture, or 0 when there isn't one to show
    GLuint load()
    {
        calcbackgroundlayout(vieww/float(viewh)); // the menu may not have laid the scene out for this screen yet
        if(!calcarea()) return 0;
        defformatstring(region, "<region:%.4f,%.4f,%.4f,%.4f><scale:%d,%d>%s", texarea.x, texarea.y, texarea.z, texarea.w,
            max(int(viewarea.z*vieww + 0.5f), 1), max(int(viewarea.w*viewh + 0.5f), 1), backgroundtex);
        if(strcmp(region, name))
        {
            reset();
            copystring(name, region);
            if(!loadimagedata(name, image)) failed = true; // not tried again until the region changes
        }
        if(failed) return 0;
        if(!tex) uploadimagedata(tex, image, 3);
        return tex;
    }
} backgroundstill;

void cleanupbackground()
{
    backgroundstill.cleanup();
}

VisorSurface visorsurf;
VARR(rendervisor, -1);

bool VisorSurface::drawnoview()
{
    float level = game::darkness(DARK_UI);

    gle::colorf(level, level, level, 1);

    Texture *t = NULL;
    if(engineready && showloadingmapbg && *mapname && strcmp(mapname, "maps/untitled"))
        t = textureload(mapname, 3, true, false);

    config.reset();
    backgroundscene.drawn = false;

    // the menu is built before this each frame, so centring it didn't give this frame was left by a menu that's since been hidden
    if(backgroundscene.centre > 0 && backgroundscene.centreframe != frameloops)
    {
        backgroundscene.centre = 0;
        calcbackgroundlayout(vieww/float(viewh));
    }

    if(!engineready || !t || t == notexture)
    {
        pushhudmatrix();
        hudmatrix.ortho(0, 1, 1, 0, -1, 1);
        flushhudmatrix();

        // the live scene once the composites it samples are ready, the baked still is held until then
        backgroundaspect = vieww / float(viewh);
        if(engineready && hudbackgroundshader && (backgroundscene.live || backgroundcompositesready()))
        {
            backgroundscene.fadein();
            drawbackgroundscene(viewh / float(vieww), lastmillis / 1000.0f, level, 0, true, 0, vec4(0, 0, 1, 1), !progressing);
            backgroundscene.drawn = true;

            // dissolve from the baked still into the live scene, so nothing pops in
            float intro = backgroundscene.intro();
            if(intro <= 0) backgroundstill.reset();
            else if(GLuint still = backgroundstill.load())
            {
                const vec4 &c = backgroundstill.viewarea;
                hudshader->set();
                gle::colorf(level, level, level, intro);
                glBindTexture(GL_TEXTURE_2D, still);
                hudquad(c.x, c.y, c.z, c.w);
            }

            pophudmatrix();
            resethudshader();

            return false;
        }
        backgroundscene.live = false;

        // the background colour shows around the still where the view takes in more of the scene than it holds
        GLuint still = backgroundstill.load();
        const vec4 &c = backgroundstill.viewarea;
        if(hudnotextureshader && (!still || c.x > 0 || c.y > 0 || c.z < 1 || c.w < 1))
        {
            hudnotextureshader->set();
            gle::color(backgroundcolour.tocolor().mul(level), 1.f);
            hudquad(0, 0, 1, 1);
        }
        if(still)
        {
            hudshader->set();
            gle::colorf(level, level, level, 1);
            glActiveTexture_(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, still);
            hudquad(c.x, c.y, c.z, c.w);
        }

        pophudmatrix();
        resethudshader();

        return false;
    }

    settexture(t);

    if(showloadingaspect)
    {
        if(vieww > viewh) config.offsety = ((vieww - viewh) / float(vieww)) * 0.5f;
        else if(viewh > vieww) config.offsetx = ((viewh - vieww) / float(viewh)) * 0.5f;
    }

    hudquad(0, 0, vieww, viewh, config.offsetx, config.offsety, 1.0f - config.offsetx, 1.0f - config.offsety);

    return true;
}

void VisorSurface::drawprogress()
{
    if(!progressing || engineready) return;

    if(showloadinglogos)
    {
        gle::colorf(1, 1, 1, 1);

        // the lettering beside the eclipse in the baked still, as the menu lays it out over the live scene
        Texture *t = textureload(logotexttex, 3, true, false);
        if(backgroundstill.load())
        {
            vec4 l = calcbackgroundlogo(calcbackgroundeclipse(vieww/float(viewh))).mul(viewh);
            settexture(t);
            hudquad(l.x, l.y, l.z, l.w);
        }
        else
        {
            settexture(t);
            float w = vieww/3.0f, h = t && t->w ? w*t->h/float(t->w) : w/2;
            hudquad(vieww*2/3.0f - w/2, viewh/2 - vieww/24.0f - h/2, w, h);
        }
    }

    float oldtextscale = curtextscale;
    pushfont(textfontlogo);
    curtextscale = 0.75f;
    draw_textf("%s", FONTH/2, viewh - FONTH * 5 / 4, 0, 0, 255, 255, 255, 255, TEXT_LEFT_JUSTIFY, -1, -1, 1, game::getprogresstitle());
    if(progressamt > 0) draw_textf("[ %.1f%% ]", vieww - FONTH/2, viewh - FONTH * 5/4, 0, 0, 255, 255, 255, 255, TEXT_RIGHT_JUSTIFY, -1, -1, 1, progressamt*100);
    curtextscale = oldtextscale;
    popfont();
    resethudshader();
}

void VisorSurface::checkformat(int &w, int &h, GLenum &f, GLenum &t, int &n)
{
    w = max(int((w > 0 ? w : vieww)), 1);
    h = max(int((h > 0 ? h : viewh)), 1);
}

int VisorSurface::create(int w, int h, GLenum f, GLenum t, int count)
{
    checkformat(w, h, f, t, count);

    GLuint curfbo = renderfbo;
    bool restore = false;

    loopi(count)
    {
        int cw = w, ch = h;
        GLenum format = f, target = t;

        switch(i)
        {
            case GLASS:
            {   // quarter size, the downsample averages each 4x4 block and the mipmaps do the rest
                cw = max(w / 4, 1);
                ch = max(h / 4, 1);
                target = GL_TEXTURE_2D;
                break;
            }
            default: break;
        }

        if(buffers.inrange(i))
        {
            if(!buffers[i]->check(cw, ch, format, target)) continue;
        }
        else buffers.add(new RenderBuffer(cw, ch, format, target));

        if(i == GLASS)
        {   // the blur is read from the mipmaps
            glBindTexture(GL_TEXTURE_2D, buffers[i]->tex);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        }
        restore = true;
    }

    if(restore) glBindFramebuffer_(GL_FRAMEBUFFER, curfbo);

    return buffers.length();
}

static int visorcurmode()
{
    if(progressing || !connected() || game::getprogresswait() != PROGRESS_NONE) return 2; // loading or waiting for the match
    if(game::broadcastview()) return 0; // SpecTV's broadcast graphics are flat, with no helmet visor
    return game::focusedent()->isediting() ? 4 : 1;
}

static bool hashudglow()
{   // mappers judge the world by eye and SpecTV's broadcast graphics are flat, so neither has any
    return hudglow > 0 && hudglowsize > 0 && !game::broadcastview() && !game::focusedent()->isediting();
}

bool VisorSurface::check()
{
    return engineready && visormode&visorcurmode();
}

void VisorSurface::coords(float cx, float cy, float &vx, float &vy, bool back)
{
    // WARNING: This function MUST produce the same
    // results as the 'hudvisor' shader for cursor projection.

    vec2 from(cx, cy), to = from;

    to.sub(vec2(0.5f));

    float aspect = vieww / float(viewh);
    vec2 pos = vec2(to).mul(vec2(aspect, 1.0f)); // isotropic, measured in view heights
    to.mul(1.0f + visorcurve - visorcurve * pos.squaredlen() / (0.25f * (aspect * aspect + 1.0f)));

    to.add(vec2(0.5f));
    if(!back) to.sub(from);

    vx = back ? to.x : from.x - to.x; // what we get is an offset from requested position
    vy = back ? to.y : from.y - to.y; // that is then returned or subtracted from it
}

float VisorSurface::getcursorx(int type)
{
    switch(type)
    {
        case -1: return cursorx; // force cursor
        case 1: return config.cursorx; // force visor
        default: break;
    }
    return rendervisor == VISOR ? config.cursorx : cursorx;
}

float VisorSurface::getcursory(int type)
{
    switch(type)
    {
        case -1: return ::cursory; // force cursor
        case 1: return cursory; // force visor
        default: break;
    }
    return rendervisor == VISOR ? cursory : ::cursory;
}

bool VisorSurface::render(int w, int h, GLenum f, GLenum t, int count)
{
    bool noview = hasnoview(), wantvisor = visorsurf.check();

    if(engineready && create(w, h, f, t, count))
    {
        // setup our coordinate system for the visor if we're ok to proceed
        config.reset();

        hud::visorinfo(config, noview);

        // the sway comes in view heights, made a fraction of each axis so the cursor finds what is under it once the visor moved
        if(noview || hud::hasinput(true)) config.offsetx = config.offsety = 0.0f;
        config.offsetx *= viewh / float(vieww);

        if(wantvisor) visorsurf.coords(cursorx - config.offsetx, cursory - config.offsety, config.cursorx, config.cursory, true);
        else
        {
            config.cursorx = cursorx - config.offsetx;
            config.cursory = cursory - config.offsety;
        }

        config.enabled = true;
    }
    else config.clear();

    glEnable(GL_BLEND);

    if(config.enabled)
    {
        // initialise some stuff we use at different stages below
      
        bool wantblur = false; // force the blur for things like the progress screen
        savefbo();

        setcompositedblend(false);

        // render out the various layers so we can composite them together later
        loopi(BUFFERS)
        {
            if((i == WORLD && noview) || !bindfbo(i)) continue;

            glClearColor(0, 0, 0, 0);
            glClear(GL_COLOR_BUFFER_BIT);

            hudmatrix.ortho(0, vieww, viewh, 0, -1, 1);
            flushhudmatrix();
            resethudshader();

            rendervisor = wantvisor ? i : -1;
            switch(i)
            {
                case WORLD:
                {
                    // world UI's have their own depth for depth testing

                    binduidepth();
                    glClear(GL_STENCIL_BUFFER_BIT);

                    glEnable(GL_DEPTH_TEST);
                    glDepthMask(GL_FALSE);

                    UI::render(SURFACE_WORLD);

                    glDepthMask(GL_TRUE);
                    glDisable(GL_DEPTH_TEST);

                    break;
                }
                case VISOR:
                {
                    // main visor rendering

                    UI::render(progressing ? SURFACE_PROGRESS : SURFACE_VISOR);
                    hud::visorrender(vieww, viewh, wantvisor, noview);

                    break;
                }
                case HUD:
                {
                    if(noview) drawprogress();
                    else
                    {
                        UI::render(SURFACE_BACKGROUND);
                        hud::startrender(vieww, viewh, wantvisor, noview);

                        hudmatrix.ortho(0, vieww, viewh, 0, -1, 1);
                        flushhudmatrix();
                        resethudshader();

                        hudrectshader->set();
                        setcompositedblend(true); // WORLD buffer contains composited content
                        bindtex(WORLD, 0);
                        hudquad(0, 0, vieww, viewh, 0, buffers[WORLD]->height, buffers[WORLD]->width, -buffers[WORLD]->height);
                        setcompositedblend(false);
                    }

                    if(wantvisor)
                    {
                        GLOBALPARAMF(visorsize, vieww, viewh, 1.0f / vieww, 1.0f / viewh); // a global, as the shaders after it read, set before the shader takes it
                        SETSHADER(hudvisor);
                        LOCALPARAMF(visorparams, visorcurve, 4.0f * visorcurve * viewh * viewh / float(vieww * vieww + viewh * viewh));
                    }
                    else hudrectshader->set();

                    setcompositedblend(true); // VISOR buffer contains composited content
                    bindtex(VISOR, 0);
                    hudquad(config.offsetx * vieww, config.offsety * viewh, vieww, viewh, 0, buffers[VISOR]->height, buffers[VISOR]->width, -buffers[VISOR]->height);
                    
                    setcompositedblend(false);

                    if(!progressing) UI::render(SURFACE_FOREGROUND);

                    hud::endrender(vieww, viewh, wantvisor, noview);

                    break;
                }
                case BLIT:
                {
                    // this contains our final image of the viewport
                    if(noview)
                    {
                        wantblur = drawnoview();
                        if(engineready && !wantblur && !progressing)
                        {   // menu scene UI's stand in the background, behind its fog
                            UI::render(SURFACE_BACKGROUND);
                            drawbackgroundfog();
                        }
                    }
                    else
                    {
                        doscale(renderfbo, vieww, viewh);
                        aurasurf.draw(); // part of the world image, so it sits under the visor and glass
                    }

                    break;
                }
            }

            rendervisor = -1;
        }

        glBlendFunc(GL_ONE, GL_ZERO);

        // create a blurred copy of the BLIT buffer, the map reveal blurs the world even without glass
        bool wantglass = hasglass(), revealblur = !wantblur && config.bluramt > 0.0f;
        float glasslod = 0;
        if(wantblur || wantglass || revealblur)
        {
            if(bindfbo(GLASS))
            {
                SETSHADER(hudglassdown);
                LOCALPARAMF(glassscale, buffers[BLIT]->width / float(buffers[GLASS]->width), buffers[BLIT]->height / float(buffers[GLASS]->height));
                bindtex(BLIT, 0);
                screenquad();
            }

            // mipmap level whose texels match the blur width, the copy is already quarter size
            glasslod = max(log2f(max((wantblur ? visorglasssizeload : visorglasssize) * buffers[BLIT]->height, 1.0f)) - 2, 0.0f);
            glBindTexture(GL_TEXTURE_2D, buffers[GLASS]->tex);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, int(glasslod) + 1);
            glGenerateMipmap_(GL_TEXTURE_2D);

            if(wantblur && bindfbo(BLIT))
            {
                SETSHADER(hudglass);
                LOCALPARAMF(glassparams, 1.0f / buffers[BLIT]->width, 1.0f / buffers[BLIT]->height, buffers[GLASS]->width, buffers[GLASS]->height);
                LOCALPARAMF(glasslod, glasslod);
                bindtex(GLASS, 0);
                screenquad();
            }
        }

        restorefbo();

        hudmatrix.ortho(0, vieww, viewh, 0, -1, 1);
        flushhudmatrix();
        resethudshader();

        GLOBALPARAMF(visorsize, vieww, viewh, 1.0f / vieww, 1.0f / viewh);
        GLOBALPARAMF(visornarrow, config.narrow > 0.0f ? 1.0f / config.narrow : (config.narrow < 0.0f ? 0.0f : 1e16f));

        // final operations on the viewport before overlaying the UI/visor elements
        if(!engineready)
        {
            hudrectshader->set();
            bindtex(BLIT, 0);
        }
        else if(wantblur || (!wantglass && !revealblur))
        {
            // want blur or don't have glass turned on
            SETSHADER(hudblit);
            bindtex(BLIT, 0);
        }
        else
        {
            // glass does alpha blurring and other visor effects, without glass only the reveal blur is left
            SETSHADER(hudblitglass);

            if(wantglass) LOCALPARAMF(blitglass, visorglassmin, visorglassmax, visorglassmix, config.bluramt);
            else LOCALPARAMF(blitglass, 0.0f, 0.0f, visorglassmix, config.bluramt);
            LOCALPARAMF(glassparams, 1.0f / buffers[BLIT]->width, 1.0f / buffers[BLIT]->height, buffers[GLASS]->width, buffers[GLASS]->height);
            LOCALPARAMF(glasslod, glasslod);
            
            loopi(COUNT) bindtex(START + i, i);
        }
        
        hudquad(0, 0, vieww, viewh, 0, buffers[BLIT]->height, buffers[BLIT]->width, -buffers[BLIT]->height);

        // the HUD's light goes on the world before the HUD covers it, the glass copy is free again to blur it in
        if(engineready && hashudglow() && bindfbo(GLASS))
        {
            int glowlevel = clamp(int(roundf(log2f(max(hudglowsize * buffers[HUD]->height, 1.0f)))) - 2, 0, 8); // nearest mipmap, the glass copy is already quarter size

            SETSHADER(hudglassdown);
            LOCALPARAMF(glassscale, buffers[HUD]->width / float(buffers[GLASS]->width), buffers[HUD]->height / float(buffers[GLASS]->height));
            bindtex(HUD, 0);
            screenquad();

            glBindTexture(GL_TEXTURE_2D, buffers[GLASS]->tex);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, glowlevel);
            glGenerateMipmap_(GL_TEXTURE_2D);

            restorefbo();

            glBlendFunc(GL_ONE, GL_ONE);
            SETSHADER(hudglow);
            LOCALPARAMF(glowparams, hudglow, glowlevel, max(buffers[GLASS]->width >> glowlevel, 1), max(buffers[GLASS]->height >> glowlevel, 1));
            LOCALPARAMF(glowfade, hudglowfade, max(glowlevel - 2, 0)); // coverage a quarter of the glow's width away
            bindtex(GLASS, 0);
            hudquad(0, 0, vieww, viewh, 0, 1, 1, -1);
        }

        setcompositedblend(true); // HUD buffer contains composited content

        if(visormode&visorcurmode() && !hud::hasinput(true))
            SETSHADER(hudrender);
        else hudrectshader->set();

        bindtex(HUD, 0);
        hudquad(0, 0, vieww, viewh, 0, buffers[HUD]->height, buffers[HUD]->width, -buffers[HUD]->height);
    }
    else
    {
        // failsafe for when we can't render the visor
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

        hudmatrix.ortho(0, vieww, viewh, 0, -1, 1);
        flushhudmatrix();
        resethudshader();

        if(noview)
        {
            drawnoview();
            drawprogress();
        }

        hud::startrender(vieww, viewh, false, noview);
        hud::visorrender(vieww, viewh, false, noview);
        hud::endrender(vieww, viewh, false, noview);
    }

    glDisable(GL_BLEND);

    return true;
}

void ViewSurface::checkformat(int &w, int &h, GLenum &f, GLenum &t, int &n)
{
    w = max(int(w > 0 ? w : vieww), 1);
    h = max(int(h > 0 ? h : viewh), 1);
    if(texmode != DRAWTEX_MAP) gscaledims(w, h); // a map's picture is kept, so it doesn't depend on settings for speed

    int size = maxviewsize();
    if(gw > 0 && gh > 0 && (w > gw || h > gh) && (w > size || h > size))
    {   // it has to fit the main view's buffers or a large view's
        float scale = max(min(gw / float(w), gh / float(h)), size / float(max(w, h)));
        w = max(int(w * scale), 1);
        h = max(int(h * scale), 1);
    }
}

bool ViewSurface::destroy()
{
    if(oqstate)
    {
        delete oqstate;
        oqstate = NULL;
    }
    return cleanup();
}

bool ViewSurface::render(int w, int h, GLenum f, GLenum t, int count)
{
    if(!create(w, h, f, t, count)) return false;

    bool large = startlargeview(buffers[0]->width, buffers[0]->height);
    savefbo();
    if(!bindfbo())
    {
        if(large) endlargeview();
        return false;
    }

    //if(!oqstate) oqstate = new OQState();
    //pushoqstate(oqstate);

    float oldaspect = aspect, oldfovy = fovy, oldfov = curfov, oldnear = nearplane, oldfar = farplane, oldldrscale = ldrscale, oldldrscaleb = ldrscaleb;
    int olddrawtex = drawtex;
    drawtex = texmode;

    physent *oldcamera = camera1;
    static physent cmcamera;
    cmcamera = *camera1;
    cmcamera.reset();
    cmcamera.type = ENT_CAMERA;
    cmcamera.o = worldpos;
    cmcamera.yaw = yaw;
    cmcamera.pitch = pitch;
    cmcamera.roll = roll;
    camera1 = &cmcamera;
    fixfullrange(camera1->yaw, camera1->pitch, camera1->roll);

    aspect = ratio > 0.0f ? ratio : buffers[0]->width / float(buffers[0]->height);
    curfov = fov;
    fovy = 2.0f * atan2(tan(curfov * 0.5f * RAD), aspect) / RAD;

    nearplane = nearpoint;
    farplane = worldsize * farscale;

    projmatrix.perspective(fovy, aspect, nearplane, farplane);
    setcamprojmatrix();
    setviewcell(camera1->o);

    gl_setupframe(true);

    vieww = buffers[0]->width;
    viewh = buffers[0]->height;

    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    saveocclusion();
    gl_drawview();
    restoreocclusion();
    copyhdr(buffers[0]->width, buffers[0]->height, buffers[0]->fbo);
    if(large) endlargeview();

    drawtex = olddrawtex;
    ldrscale = oldldrscale;
    ldrscaleb = oldldrscaleb;
    farplane = oldfar;
    nearplane = oldnear;
    aspect = oldaspect;
    fovy = oldfovy;
    curfov = oldfov;
    camera1 = oldcamera;

    projmatrix.perspective(fovy, aspect, nearplane, farplane);
    setcamprojmatrix();
    restorefbo();
    //popoqstate();

    return true;
}
