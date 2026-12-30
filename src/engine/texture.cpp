// texture.cpp: texture slot management

#include "engine.h"
#include "texpack.h"
#include "SDL_image.h"
#include "tools.h"

TVAR(IDF_PERSIST, notexturetex, "textures/notexture", 3);
TVAR(IDF_PERSIST, blanktex, "<comp:0,-2>blank", 3);
TVAR(IDF_PERSIST, logotex, "textures/logo", 3);
TVAR(IDF_PERSIST, logotexttex, "textures/logotext", 3); // without the eclipse, for over the menu scene
TVAR(IDF_PERSIST, logocroptex, "textures/logocrop", 3);
TVAR(IDF_PERSIST, icontex, "textures/icon", 3);

template<int BPP> static void halvetexture(uchar * RESTRICT src, uint sw, uint sh, uint stride, uchar * RESTRICT dst)
{
    for(uchar *yend = &src[sh*stride]; src < yend;)
    {
        for(uchar *xend = &src[sw*BPP], *xsrc = src; xsrc < xend; xsrc += 2*BPP, dst += BPP)
        {
            loopi(BPP) dst[i] = (uint(xsrc[i]) + uint(xsrc[i+BPP]) + uint(xsrc[stride+i]) + uint(xsrc[stride+i+BPP]) + 2)>>2;
        }
        src += 2*stride;
    }
}

template<int BPP> static void shifttexture(uchar * RESTRICT src, uint sw, uint sh, uint stride, uchar * RESTRICT dst, uint dw, uint dh)
{
    uint wfrac = sw/dw, hfrac = sh/dh, wshift = 0, hshift = 0;
    while(dw<<wshift < sw) wshift++;
    while(dh<<hshift < sh) hshift++;
    uint tshift = wshift + hshift, half = (1<<tshift)>>1;
    for(uchar *yend = &src[sh*stride]; src < yend;)
    {
        for(uchar *xend = &src[sw*BPP], *xsrc = src; xsrc < xend; xsrc += wfrac*BPP, dst += BPP)
        {
            uint t[BPP] = {0};
            for(uchar *ycur = xsrc, *xend = &ycur[wfrac*BPP], *yend = &src[hfrac*stride];
                ycur < yend;
                ycur += stride, xend += stride)
            {
                for(uchar *xcur = ycur; xcur < xend; xcur += BPP)
                    loopi(BPP) t[i] += xcur[i];
            }
            loopi(BPP) dst[i] = (t[i] + half) >> tshift;
        }
        src += hfrac*stride;
    }
}

template<int BPP> static void scaletexture(uchar * RESTRICT src, uint sw, uint sh, uint stride, uchar * RESTRICT dst, uint dw, uint dh)
{
    uint wfrac = (sw<<12)/dw, hfrac = (sh<<12)/dh, darea = dw*dh, sarea = sw*sh;
    int over, under;
    for(over = 0; (darea>>over) > sarea; over++);
    for(under = 0; (darea<<under) < sarea; under++);
    uint cscale = clamp(under, over - 12, 12),
         ascale = clamp(12 + under - over, 0, 24),
         dscale = ascale + 12 - cscale,
         area = ((ullong)darea<<ascale)/sarea,
         half = (1<<dscale)>>1;
    dw *= wfrac;
    dh *= hfrac;
    for(uint y = 0; y < dh; y += hfrac)
    {
        const uint yn = y + hfrac - 1, yi = y>>12, h = (yn>>12) - yi, ylow = ((yn|(-int(h)>>24))&0xFFFU) + 1 - (y&0xFFFU), yhigh = (yn&0xFFFU) + 1;
        const uchar *ysrc = &src[yi*stride];
        for(uint x = 0; x < dw; x += wfrac, dst += BPP)
        {
            const uint xn = x + wfrac - 1, xi = x>>12, w = (xn>>12) - xi, xlow = ((w+0xFFFU)&0x1000U) - (x&0xFFFU), xhigh = (xn&0xFFFU) + 1;
            const uchar *xsrc = &ysrc[xi*BPP], *xend = &xsrc[w*BPP];
            uint t[BPP] = {0};
            for(const uchar *xcur = &xsrc[BPP]; xcur < xend; xcur += BPP)
                loopi(BPP) t[i] += xcur[i];
            loopi(BPP) t[i] = (ylow*(t[i] + ((xsrc[i]*xlow + xend[i]*xhigh)>>12)))>>cscale;
            if(h)
            {
                xsrc += stride;
                xend += stride;
                for(uint hcur = h; --hcur; xsrc += stride, xend += stride)
                {
                    uint c[BPP] = {0};
                    for(const uchar *xcur = &xsrc[BPP]; xcur < xend; xcur += BPP)
                        loopi(BPP) c[i] += xcur[i];
                    loopi(BPP) t[i] += ((c[i]<<12) + xsrc[i]*xlow + xend[i]*xhigh)>>cscale;
                }
                uint c[BPP] = {0};
                for(const uchar *xcur = &xsrc[BPP]; xcur < xend; xcur += BPP)
                    loopi(BPP) c[i] += xcur[i];
                loopi(BPP) t[i] += (yhigh*(c[i] + ((xsrc[i]*xlow + xend[i]*xhigh)>>12)))>>cscale;
            }
            loopi(BPP) dst[i] = (t[i]*area + half)>>dscale;
        }
    }
}

static void scaletexture(uchar * RESTRICT src, uint sw, uint sh, uint bpp, uint pitch, uchar * RESTRICT dst, uint dw, uint dh)
{
    if(!sw || !sh || !dw || !dh) return;
    if(sw == dw*2 && sh == dh*2)
    {
        switch(bpp)
        {
            case 1: return halvetexture<1>(src, sw, sh, pitch, dst);
            case 2: return halvetexture<2>(src, sw, sh, pitch, dst);
            case 3: return halvetexture<3>(src, sw, sh, pitch, dst);
            case 4: return halvetexture<4>(src, sw, sh, pitch, dst);
        }
    }
    else if(sw < dw || sh < dh || sw&(sw-1) || sh&(sh-1) || dw&(dw-1) || dh&(dh-1))
    {
        switch(bpp)
        {
            case 1: return scaletexture<1>(src, sw, sh, pitch, dst, dw, dh);
            case 2: return scaletexture<2>(src, sw, sh, pitch, dst, dw, dh);
            case 3: return scaletexture<3>(src, sw, sh, pitch, dst, dw, dh);
            case 4: return scaletexture<4>(src, sw, sh, pitch, dst, dw, dh);
        }
    }
    else
    {
        switch(bpp)
        {
            case 1: return shifttexture<1>(src, sw, sh, pitch, dst, dw, dh);
            case 2: return shifttexture<2>(src, sw, sh, pitch, dst, dw, dh);
            case 3: return shifttexture<3>(src, sw, sh, pitch, dst, dw, dh);
            case 4: return shifttexture<4>(src, sw, sh, pitch, dst, dw, dh);
        }
    }
}

static void reorientnormals(uchar * RESTRICT src, int sw, int sh, int bpp, int stride, uchar * RESTRICT dst, bool flipx, bool flipy, bool swapxy)
{
    int stridex = bpp, stridey = bpp;
    if(swapxy) stridex *= sh; else stridey *= sw;
    if(flipx) { dst += (sw-1)*stridex; stridex = -stridex; }
    if(flipy) { dst += (sh-1)*stridey; stridey = -stridey; }
    uchar *srcrow = src;
    loopi(sh)
    {
        for(uchar *curdst = dst, *src = srcrow, *end = &srcrow[sw*bpp]; src < end;)
        {
            uchar nx = *src++, ny = *src++;
            if(flipx) nx = 255-nx;
            if(flipy) ny = 255-ny;
            if(swapxy) swap(nx, ny);
            curdst[0] = nx;
            curdst[1] = ny;
            curdst[2] = *src++;
            if(bpp > 3) curdst[3] = *src++;
            curdst += stridex;
        }
        srcrow += stride;
        dst += stridey;
    }
}

template<int BPP>
static inline void reorienttexture(uchar * RESTRICT src, int sw, int sh, int stride, uchar * RESTRICT dst, bool flipx, bool flipy, bool swapxy)
{
    int stridex = BPP, stridey = BPP;
    if(swapxy) stridex *= sh; else stridey *= sw;
    if(flipx) { dst += (sw-1)*stridex; stridex = -stridex; }
    if(flipy) { dst += (sh-1)*stridey; stridey = -stridey; }
    uchar *srcrow = src;
    loopi(sh)
    {
        for(uchar *curdst = dst, *src = srcrow, *end = &srcrow[sw*BPP]; src < end;)
        {
            loopk(BPP) curdst[k] = *src++;
            curdst += stridex;
        }
        srcrow += stride;
        dst += stridey;
    }
}

static void reorienttexture(uchar * RESTRICT src, int sw, int sh, int bpp, int stride, uchar * RESTRICT dst, bool flipx, bool flipy, bool swapxy)
{
    switch(bpp)
    {
        case 1: return reorienttexture<1>(src, sw, sh, stride, dst, flipx, flipy, swapxy);
        case 2: return reorienttexture<2>(src, sw, sh, stride, dst, flipx, flipy, swapxy);
        case 3: return reorienttexture<3>(src, sw, sh, stride, dst, flipx, flipy, swapxy);
        case 4: return reorienttexture<4>(src, sw, sh, stride, dst, flipx, flipy, swapxy);
    }
}

#define writetex(t, body) do \
    { \
        uchar *dstrow = t.data; \
        loop(y, t.h) \
        { \
            for(uchar *dst = dstrow, *end = &dstrow[t.w*t.bpp]; dst < end; dst += t.bpp) \
            { \
                body; \
            } \
            dstrow += t.pitch; \
        } \
    } while(0)

#define readwritetex(t, s, body) do \
    { \
        uchar *dstrow = t.data, *srcrow = s.data; \
        loop(y, t.h) \
        { \
            for(uchar *dst = dstrow, *src = srcrow, *end = &srcrow[s.w*s.bpp]; src < end; dst += t.bpp, src += s.bpp) \
            { \
                body; \
            } \
            dstrow += t.pitch; \
            srcrow += s.pitch; \
        } \
    } while(0)

#define read2writetex(t, s1, src1, s2, src2, body) do \
    { \
        uchar *dstrow = t.data, *src1row = s1.data, *src2row = s2.data; \
        loop(y, t.h) \
        { \
            for(uchar *dst = dstrow, *end = &dstrow[t.w*t.bpp], *src1 = src1row, *src2 = src2row; dst < end; dst += t.bpp, src1 += s1.bpp, src2 += s2.bpp) \
            { \
                body; \
            } \
            dstrow += t.pitch; \
            src1row += s1.pitch; \
            src2row += s2.pitch; \
        } \
    } while(0)

#define readwritergbtex(t, s, body) \
    { \
        if(t.bpp >= 3) readwritetex(t, s, body); \
        else \
        { \
            ImageData rgb(t.w, t.h, 3); \
            read2writetex(rgb, t, orig, s, src, { dst[0] = dst[1] = dst[2] = orig[0]; body; }); \
            t.replace(rgb); \
        } \
    }

void forcergbimage(ImageData &s)
{
    if(s.bpp >= 3) return;
    ImageData d(s.w, s.h, 3);
    readwritetex(d, s, { dst[0] = dst[1] = dst[2] = src[0]; });
    s.replace(d);
}

#define readwritergbatex(t, s, body) \
    { \
        if(t.bpp >= 4) { readwritetex(t, s, body); } \
        else \
        { \
            ImageData rgba(t.w, t.h, 4); \
            if(t.bpp==3) read2writetex(rgba, t, orig, s, src, { dst[0] = orig[0]; dst[1] = orig[1]; dst[2] = orig[2]; body; }); \
            else read2writetex(rgba, t, orig, s, src, { dst[0] = dst[1] = dst[2] = orig[0]; body; }); \
            t.replace(rgba); \
        } \
    }

void forcergbaimage(ImageData &s, uchar newalpha = 255)
{
    if(s.bpp >= 4) return;
    ImageData d(s.w, s.h, 4);
    if(s.bpp==3) readwritetex(d, s, { dst[0] = src[0]; dst[1] = src[1]; dst[2] = src[2]; dst[3] = newalpha; });
    else readwritetex(d, s, { dst[0] = dst[1] = dst[2] = src[0]; dst[3] = newalpha; });
    s.replace(d);
}

void removealpha(ImageData &s)
{
    if(s.bpp < 4) return;
    ImageData d(s.w, s.h, 3);
    readwritetex(d, s, { dst[0] = src[0]; dst[1] = src[1]; dst[2] = src[2]; });
    s.replace(d);
}

void swizzleimage(ImageData &s)
{
    if(s.bpp==2)
    {
        ImageData d(s.w, s.h, 4);
        readwritetex(d, s, { dst[0] = dst[1] = dst[2] = src[0]; dst[3] = src[1]; });
        s.replace(d);
    }
    else if(s.bpp==1)
    {
        ImageData d(s.w, s.h, 3);
        readwritetex(d, s, { dst[0] = dst[1] = dst[2] = src[0]; });
        s.replace(d);
    }
}

void scaleimage(ImageData &s, int w, int h)
{
    ImageData d(w, h, s.bpp);
    scaletexture(s.data, s.w, s.h, s.bpp, s.pitch, d.data, w, h);
    s.replace(d);
}

void texreorient(ImageData &s, bool flipx, bool flipy, bool swapxy, int type = TEX_DIFFUSE)
{
    ImageData d(swapxy ? s.h : s.w, swapxy ? s.w : s.h, s.bpp);
    if((type==TEX_NORMAL || type==TEX_DISPMAP) && s.bpp >= 3) reorientnormals(s.data, s.w, s.h, s.bpp, s.pitch, d.data, flipx, flipy, swapxy);
    else reorienttexture(s.data, s.w, s.h, s.bpp, s.pitch, d.data, flipx, flipy, swapxy);
    s.replace(d);
}

extern const texrotation texrotations[8] =
{
    { false, false, false }, // 0: default
    { false,  true,  true }, // 1: 90 degrees
    {  true,  true, false }, // 2: 180 degrees
    {  true, false,  true }, // 3: 270 degrees
    {  true, false, false }, // 4: flip X
    { false,  true, false }, // 5: flip Y
    { false, false,  true }, // 6: transpose
    {  true,  true,  true }, // 7: flipped transpose
};

void texrotate(ImageData &s, int numrots, int type = TEX_DIFFUSE)
{
    if(numrots >= 1 && numrots <= 7)
    {
        const texrotation &r = texrotations[numrots];
        texreorient(s, r.flipx, r.flipy, r.swapxy, type);
    }
}

void texoffset(ImageData &s, int xoffset, int yoffset)
{
    xoffset = max(xoffset, 0);
    xoffset %= s.w;
    yoffset = max(yoffset, 0);
    yoffset %= s.h;
    if(!xoffset && !yoffset) return;
    ImageData d(s.w, s.h, s.bpp);
    uchar *src = s.data;
    loop(y, s.h)
    {
        uchar *dst = (uchar *)d.data+((y+yoffset)%d.h)*d.pitch;
        memcpy(dst+xoffset*s.bpp, src, (s.w-xoffset)*s.bpp);
        memcpy(dst, src+(s.w-xoffset)*s.bpp, xoffset*s.bpp);
        src += s.pitch;
    }
    s.replace(d);
}

// keeps what is cropped within an image, false if that leaves nothing, which isn't cropped
static bool croparea(int sw, int sh, int &x, int &y, int &w, int &h)
{
    x = clamp(x, 0, sw);
    y = clamp(y, 0, sh);
    w = min(w < 0 ? sw : w, sw - x);
    h = min(h < 0 ? sh : h, sh - y);
    return w && h;
}

void texcrop(ImageData &s, ImageData &d, int x, int y, int w, int h)
{
    if(!croparea(s.w, s.h, x, y, w, h)) return;
    d.setdata(NULL, w, h, s.bpp);
    uchar *dst = d.data, *src = &s.data[y*s.pitch + x*s.bpp];
    loopi(h)
    {
        memcpy(dst, src, w*s.bpp);
        src += s.pitch;
        dst += d.pitch;
    }
}

void texcrop(ImageData &s, int x, int y, int w, int h)
{
    if(!croparea(s.w, s.h, x, y, w, h)) return;
    ImageData d;
    texcrop(s, d, x, y, w, h);
    s.replace(d);
}

void texmad(ImageData &s, const vec &mul, const vec &add)
{
    if(s.bpp < 3 && (mul.x != mul.y || mul.y != mul.z || add.x != add.y || add.y != add.z))
        swizzleimage(s);
    int maxk = min(int(s.bpp), 3);
    writetex(s,
        loopk(maxk) dst[k] = uchar(clamp(dst[k]*mul[k] + 255*add[k], 0.0f, 255.0f));
    );
}

void texcolorify(ImageData &s, const vec &color, vec weights)
{
    if(s.bpp < 3) return;
    if(weights.iszero()) weights = vec(0.21f, 0.72f, 0.07f);
    writetex(s,
        float lum = dst[0]*weights.x + dst[1]*weights.y + dst[2]*weights.z;
        loopk(3) dst[k] = uchar(clamp(lum*color[k], 0.0f, 255.0f));
    );
}

void texcolormask(ImageData &s, const vec &color1, const vec &color2)
{
    if(s.bpp < 4) return;
    ImageData d(s.w, s.h, 3);
    readwritetex(d, s,
        vec color;
        color.lerp(color2, color1, src[3]/255.0f);
        loopk(3) dst[k] = uchar(clamp(color[k]*src[k], 0.0f, 255.0f));
    );
    s.replace(d);
}

void texinvert(ImageData &d, int channelmask = 0xffffffff)
{
    writetex(d,
        if(d.bpp >= 3)
        {
            loopk(3)
                if(channelmask & (1 << k)) dst[k] = 255-dst[k];
        }
        else dst[0] = 255-dst[0];
    );
}

void texdup(ImageData &s, int srcchan, int dstchan)
{
    if(srcchan==dstchan || min(srcchan, dstchan) < 0 || max(srcchan, dstchan) >= s.bpp) return;
    writetex(s, dst[dstchan] = dst[srcchan]);
}

void texmix(ImageData &s, int c1, int c2, int c3, int c4)
{
    int numchans = c1 < 0 ? 0 : (c2 < 0 ? 1 : (c3 < 0 ? 2 : (c4 < 0 ? 3 : 4)));
    if(numchans <= 0) return;
    int *chans[4] = { &c1, &c2, &c3, &c4 };
    loopi(numchans) if(*chans[i] >= s.bpp) *chans[i] = 255; // channels the image lacks fill with 255
    ImageData d(s.w, s.h, numchans);
    readwritetex(d, s,
        switch(numchans)
        {
            case 4: dst[3] = c4 != 255 ? src[c4] : 255;
            case 3: dst[2] = c3 != 255 ? src[c3] : 255;
            case 2: dst[1] = c2 != 255 ? src[c2] : 255;
            case 1: dst[0] = c1 != 255 ? src[c1] : 255;
        }
    );
    s.replace(d);
}

void texgrey(ImageData &s)
{
    if(s.bpp <= 2) return;
    ImageData d(s.w, s.h, s.bpp >= 4 ? 2 : 1);
    if(s.bpp >= 4)
    {
        readwritetex(d, s,
            dst[0] = src[0];
            dst[1] = src[3];
        );
    }
    else
    {
        readwritetex(d, s, dst[0] = src[0]);
    }
    s.replace(d);
}

void texpremul(ImageData &s)
{
    switch(s.bpp)
    {
        case 2:
            writetex(s,
                dst[0] = uchar((uint(dst[0])*uint(dst[1]))/255);
            );
            break;
        case 4:
            writetex(s,
                uint alpha = dst[3];
                dst[0] = uchar((uint(dst[0])*alpha)/255);
                dst[1] = uchar((uint(dst[1])*alpha)/255);
                dst[2] = uchar((uint(dst[2])*alpha)/255);
            );
            break;
    }
}

void texagrad(ImageData &s, float x2, float y2, float x1, float y1)
{
    if(s.bpp != 2 && s.bpp != 4) return;
    y1 = 1 - y1;
    y2 = 1 - y2;
    float minx = 1, miny = 1, maxx = 1, maxy = 1;
    if(x1 != x2)
    {
        minx = (0 - x1) / (x2 - x1);
        maxx = (1 - x1) / (x2 - x1);
    }
    if(y1 != y2)
    {
        miny = (0 - y1) / (y2 - y1);
        maxy = (1 - y1) / (y2 - y1);
    }
    float dx = (maxx - minx)/max(s.w-1, 1),
          dy = (maxy - miny)/max(s.h-1, 1),
          cury = miny;
    for(uchar *dstrow = s.data + s.bpp - 1, *endrow = dstrow + s.h*s.pitch; dstrow < endrow; dstrow += s.pitch)
    {
        float curx = minx;
        for(uchar *dst = dstrow, *end = &dstrow[s.w*s.bpp]; dst < end; dst += s.bpp)
        {
            dst[0] = uchar(dst[0]*clamp(curx, 0.0f, 1.0f)*clamp(cury, 0.0f, 1.0f));
            curx += dx;
        }
        cury += dy;
    }
}

void texblend(ImageData &d, ImageData &s, ImageData &m)
{
    if(s.w != d.w || s.h != d.h) scaleimage(s, d.w, d.h);
    if(m.w != d.w || m.h != d.h) scaleimage(m, d.w, d.h);
    if(&s == &m)
    {
        if(s.bpp == 2)
        {
            if(d.bpp >= 3) swizzleimage(s);
        }
        else if(s.bpp == 4)
        {
            if(d.bpp < 3) swizzleimage(d);
        }
        else return;
        if(d.bpp < 3) readwritetex(d, s,
            int srcblend = src[1];
            int dstblend = 255 - srcblend;
            dst[0] = uchar((dst[0]*dstblend + src[0]*srcblend)/255);
        );
        else readwritetex(d, s,
            int srcblend = src[3];
            int dstblend = 255 - srcblend;
            dst[0] = uchar((dst[0]*dstblend + src[0]*srcblend)/255);
            dst[1] = uchar((dst[1]*dstblend + src[1]*srcblend)/255);
            dst[2] = uchar((dst[2]*dstblend + src[2]*srcblend)/255);
        );
    }
    else
    {
        if(s.bpp < 3)
        {
            if(d.bpp >= 3) swizzleimage(s);
        }
        else if(d.bpp < 3) swizzleimage(d);
        if(d.bpp < 3) read2writetex(d, s, src, m, mask,
            int srcblend = mask[0];
            int dstblend = 255 - srcblend;
            dst[0] = uchar((dst[0]*dstblend + src[0]*srcblend)/255);
        );
        else read2writetex(d, s, src, m, mask,
            int srcblend = mask[0];
            int dstblend = 255 - srcblend;
            dst[0] = uchar((dst[0]*dstblend + src[0]*srcblend)/255);
            dst[1] = uchar((dst[1]*dstblend + src[1]*srcblend)/255);
            dst[2] = uchar((dst[2]*dstblend + src[2]*srcblend)/255);
        );
    }
}

VAR(0, hwtexsize, 1, 0, 0);
VAR(0, hwcubetexsize, 1, 0, 0);
VAR(0, hwmaxaniso, 1, 0, 0);
VAR(0, hwtexunits, 1, 0, 0);
VAR(0, hwvtexunits, 1, 0, 0);
VAR(0, hwtexbuffersize, 1, 0, 0);
VARF(IDF_PERSIST, maxtexsize, 0, 0, 1<<12, initwarning("texture quality", INIT_LOAD));
VARF(IDF_PERSIST, reducefilter, 0, 1, 1, initwarning("texture quality", INIT_LOAD));
VARF(IDF_PERSIST, texreduce, 0, 0, 12, initwarning("texture quality", INIT_LOAD));
VARF(IDF_PERSIST, texcompress, 0, 1024, 1<<12, initwarning("texture quality", INIT_LOAD));
VARF(0, trilinear, 0, 1, 1, initwarning("texture filtering", INIT_LOAD));
VARF(0, bilinear, 0, 1, 1, initwarning("texture filtering", INIT_LOAD));
VARF(IDF_PERSIST, aniso, 0, 8, 16, initwarning("texture filtering", INIT_LOAD));

extern int usetexcompress;

void gettexfilesize(const char *path, int &w, int &h)
{
    SDL_Surface *s = loadsurface(path);
    if(!s) return;

    w = s->w;
    h = s->h;

    SDL_FreeSurface(s);
}

// only for what asks for it with <compress>, as everything else is compressed when it's loaded
static GLenum compressedformat(GLenum format, int compress)
{
    if(usetexcompress && texcompress && compress > 0) switch(format)
    {
        case GL_R3_G3_B2:
        case GL_RGB5:
        case GL_RGB565:
        case GL_RGB8:
        case GL_RGB: return usetexcompress > 1 ? GL_COMPRESSED_RGB_S3TC_DXT1_EXT : GL_COMPRESSED_RGB;
        case GL_RGB5_A1: return usetexcompress > 1 ? GL_COMPRESSED_RGBA_S3TC_DXT1_EXT : GL_COMPRESSED_RGBA;
        case GL_RGBA: return usetexcompress > 1 ? GL_COMPRESSED_RGBA_S3TC_DXT5_EXT : GL_COMPRESSED_RGBA;
        case GL_RED:
        case GL_R8: return usetexcompress > 1 ? GL_COMPRESSED_RED_RGTC1 : GL_COMPRESSED_RED;
        case GL_RG:
        case GL_RG8: return usetexcompress > 1 ? GL_COMPRESSED_RG_RGTC2 : GL_COMPRESSED_RG;
        case GL_LUMINANCE:
        case GL_LUMINANCE8: return hasLATC ? (usetexcompress > 1 ? GL_COMPRESSED_LUMINANCE_LATC1_EXT : GL_COMPRESSED_LUMINANCE) : (usetexcompress > 1 ? GL_COMPRESSED_RGB_S3TC_DXT1_EXT : GL_COMPRESSED_RGB);
        case GL_LUMINANCE_ALPHA:
        case GL_LUMINANCE8_ALPHA8: return hasLATC ? (usetexcompress > 1 ? GL_COMPRESSED_LUMINANCE_ALPHA_LATC2_EXT : GL_COMPRESSED_LUMINANCE_ALPHA) : (usetexcompress > 1 ? GL_COMPRESSED_RGBA_S3TC_DXT5_EXT : GL_COMPRESSED_RGBA);
    }
    return format;
}

GLenum uncompressedformat(GLenum format)
{
    switch(format)
    {
        case GL_COMPRESSED_ALPHA:
            return GL_ALPHA;
        case GL_COMPRESSED_LUMINANCE:
        case GL_COMPRESSED_LUMINANCE_LATC1_EXT:
            return GL_LUMINANCE;
        case GL_COMPRESSED_LUMINANCE_ALPHA:
        case GL_COMPRESSED_LUMINANCE_ALPHA_LATC2_EXT:
            return GL_LUMINANCE_ALPHA;
        case GL_COMPRESSED_RED:
        case GL_COMPRESSED_RED_RGTC1:
            return GL_RED;
        case GL_COMPRESSED_RG:
        case GL_COMPRESSED_RG_RGTC2:
            return GL_RG;
        case GL_COMPRESSED_RGB:
        case GL_COMPRESSED_RGB_S3TC_DXT1_EXT:
            return GL_RGB;
        case GL_COMPRESSED_RGBA:
        case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT:
        case GL_COMPRESSED_RGBA_S3TC_DXT3_EXT:
        case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:
            return GL_RGBA;
    }
    return GL_FALSE;
}

int formatsize(GLenum format)
{
    switch(format)
    {
        case GL_RED:
        case GL_LUMINANCE:
        case GL_ALPHA: return 1;
        case GL_RG:
        case GL_LUMINANCE_ALPHA: return 2;
        case GL_RGB: return 3;
        case GL_RGBA: return 4;
        default: return 4;
    }
}

GLenum sizedformat(GLenum format)
{
    switch(format)
    {
        case GL_RED: return GL_R8;
        case GL_RG: return GL_RG8;
        case GL_RGB: return GL_RGB8;
        case GL_RGBA: return GL_RGBA8;
    }
    return format;
}

VARF(IDF_PERSIST, usenp2, 0, 1, 1, initwarning("texture quality", INIT_LOAD));

// what decides a texture's size, copied for workers as the settings can change while they use it
struct texsizing
{
    int hwsize, hwcubesize, maxsize, reduce, compressmin;
    bool np2, compress, reducefilter; // compress is whether the GPU has BC1 and BC3, all of them having BC4 and BC5

    texsizing() : hwsize(hwtexsize), hwcubesize(hwcubetexsize), maxsize(maxtexsize), reduce(texreduce), compressmin(texcompress), np2(usenp2 != 0), compress(hasS3TC), reducefilter(::reducefilter != 0) {}
};

// capped is for what maxtexsize applies to: map textures, model skins and environment maps, but not images of the UI, HUD or particles
static void resizetexture(int w, int h, bool capped, bool canreduce, GLenum target, int compress, int &tw, int &th, const texsizing &sizing = texsizing())
{
    int hwlimit = target==GL_TEXTURE_CUBE_MAP ? sizing.hwcubesize : sizing.hwsize,
        sizelimit = capped && sizing.maxsize ? min(sizing.maxsize, hwlimit) : hwlimit;
    if(compress > 0 && !sizing.compress)
    {
        w = max(w/compress, 1);
        h = max(h/compress, 1);
    }
    if(canreduce && sizing.reduce)
    {
        w = max(w>>sizing.reduce, 1);
        h = max(h>>sizing.reduce, 1);
    }
    w = min(w, sizelimit);
    h = min(h, sizelimit);
    if(!sizing.np2 && target!=GL_TEXTURE_RECTANGLE && (w&(w-1) || h&(h-1)))
    {
        tw = th = 1;
        while(tw < w) tw *= 2;
        while(th < h) th *= 2;
        if(w < tw - tw/4) tw /= 2;
        if(h < th - th/4) th /= 2;
    }
    else
    {
        tw = w;
        th = h;
    }
}

static int miplevels(int n)
{
    int levels = 1;
    for(; n > 1; n /= 2) levels++;
    return levels;
}

static void uploadlevel(GLenum target, int level, GLenum internal, int w, int h, GLenum format, GLenum type, const uchar *pixels, int bpp, int pitch, bool prealloc, int y = 0)
{
    if(!pixels)
    {
        if(!prealloc) glTexImage2D(target, level, internal, w, h, 0, format, type, NULL);
        return;
    }
    int row = 0, align = texalign(pixels, pitch, 1);
    uchar *buf = NULL;
    if(w*bpp != pitch)
    {
        row = pitch/bpp;
        while(align > 0 && ((row*bpp + align - 1)/align)*align != pitch) align >>= 1;
        if(!align)
        {
            row = 0;
            buf = new uchar[w*h*bpp];
            loopi(h) memcpy(&buf[i*w*bpp], &pixels[i*pitch], w*bpp);
            pixels = buf;
            align = texalign(pixels, w, bpp);
        }
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, align);
    if(row > 0) glPixelStorei(GL_UNPACK_ROW_LENGTH, row);
    if(!prealloc) glTexImage2D(target, level, internal, w, h, 0, format, type, pixels);
    else glTexSubImage2D(target, level, 0, y, w, h, format, type, pixels);
    if(row > 0) glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    delete[] buf;
}

// how the levels of an image are kept for the GPU
struct texpacking
{
    int mode, channels, kept[4];
    bool swizzle;
    GLint sources[4]; // for the swizzle

    texpacking() : mode(TEXPACK_NONE), channels(0), swizzle(false) {}

    // the channels an image of one or two has are all kept, and its texture is already set up for them
    void keep(int num)
    {
        channels = num;
        loopk(num) kept[k] = k;
    }

    void keep(const texchannels &c)
    {
        static const GLint from[] = { GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA, GL_ZERO, GL_ONE };
        channels = max(c.numkept, 1); // one with nothing in it still has to have something
        kept[0] = 0;
        loopk(c.numkept) kept[k] = c.kept[k];
        loopk(4) sources[k] = from[c.source[k]];
        swizzle = true;
    }

    // the format of the texture and, if it isn't made of blocks, of the data for it
    GLenum component() const
    {
        switch(mode)
        {
            case TEXPACK_BC1: return GL_COMPRESSED_RGB_S3TC_DXT1_EXT;
            case TEXPACK_BC3: return GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
            case TEXPACK_BC4: return GL_COMPRESSED_RED_RGTC1;
            case TEXPACK_BC5: case TEXPACK_NORMAL: return GL_COMPRESSED_RG_RGTC2;
            default: return channels > 1 ? GL_RG : GL_RED;
        }
    }
};

// an image at each size it's drawn at, the first being the image itself unless it had to be scaled
struct texlevels
{
    const uchar *base;
    uchar *buf;
    int w, h, bpp, pitch, levels, mode;

    texlevels() : base(NULL), buf(NULL), w(0), h(0), bpp(0), pitch(0), levels(0), mode(TEXPACK_NONE) {}
    ~texlevels() { delete[] buf; }

    static int levelsize(int size, int level) { return max(size>>level, 1); }
    size_t levelbytes(int level) const { return texpacksize(mode, bpp, levelsize(w, level), levelsize(h, level)); }

    // the image has to stay for as long as this does
    void build(const uchar *pixels, int pw, int ph, int ppitch, int nbpp, int tw, int th, bool mipmap)
    {
        w = tw;
        h = th;
        bpp = nbpp;
        levels = mipmap ? miplevels(max(w, h)) : 1;
        bool scaled = pw != w || ph != h;
        size_t size = 0;
        for(int i = scaled ? 0 : 1; i < levels; i++) size += levelbytes(i);
        delete[] buf;
        buf = size ? new uchar[size] : NULL;
        uchar *dst = buf;
        base = pixels;
        pitch = ppitch;
        if(scaled)
        {
            scaletexture((uchar *)pixels, pw, ph, bpp, ppitch, buf, w, h);
            base = buf;
            pitch = w*bpp;
            dst += size_t(w)*h*bpp;
        }
        const uchar *src = base;
        int srcpitch = pitch;
        for(int i = 1; i < levels; i++)
        {
            int lw = levelsize(w, i), lh = levelsize(h, i);
            scaletexture((uchar *)src, levelsize(w, i-1), levelsize(h, i-1), bpp, srcpitch, dst, lw, lh);
            src = dst;
            srcpitch = lw*bpp;
            dst += size_t(lw)*lh*bpp;
        }
    }

    // leaves out the largest levels, after which it doesn't need the image
    void drop(int skip)
    {
        if(skip <= 0 || skip >= levels) return;
        size_t size = 0;
        for(int i = skip; i < levels; i++) size += levelbytes(i);
        int lpitch = 0;
        const uchar *src = level(skip, lpitch); // these follow each other without gaps
        uchar *kept = new uchar[size];
        memcpy(kept, src, size);
        delete[] buf;
        base = buf = kept;
        w = levelsize(w, skip);
        h = levelsize(h, skip);
        levels -= skip;
        pitch = w*bpp;
    }

    // from here on it doesn't need the image
    void pack(const texpacking &p)
    {
        size_t size = 0;
        loopi(levels) size += texpacksize(p.mode, p.channels, levelsize(w, i), levelsize(h, i));
        uchar *packed = new uchar[size], *dst = packed;
        loopi(levels)
        {
            int lpitch = 0, lw = levelsize(w, i), lh = levelsize(h, i);
            const uchar *src = level(i, lpitch);
            texpacklevel(p.mode, p.kept, p.channels, src, lw, lh, bpp, lpitch, dst);
            dst += texpacksize(p.mode, p.channels, lw, lh);
        }
        delete[] buf;
        base = buf = packed;
        mode = p.mode;
        bpp = p.channels;
        pitch = w*bpp;
    }

    // bytes of the levels it made
    size_t made() const
    {
        size_t size = 0;
        for(int i = base == buf ? 0 : 1; i < levels; i++) size += levelbytes(i);
        return size;
    }

    const uchar *level(int n, int &lpitch) const
    {
        lpitch = n ? levelsize(w, n)*bpp : pitch;
        if(!n) return base;
        const uchar *data = buf;
        for(int i = base == buf ? 0 : 1; i < n; i++) data += levelbytes(i);
        return data;
    }
};

static void uploadtexture(GLenum target, GLenum internal, int tw, int th, GLenum format, GLenum type, const void *pixels, int pw, int ph, int pitch, bool mipmap, bool prealloc)
{
    int bpp = formatsize(format);
    texlevels levels;
    if(pixels) levels.build((const uchar *)pixels, pw, ph, pitch ? pitch : pw*bpp, bpp, tw, th, mipmap);
    loopi(mipmap ? miplevels(max(tw, th)) : 1)
    {
        int lpitch = 0;
        const uchar *data = pixels ? levels.level(i, lpitch) : NULL;
        uploadlevel(target, i, internal, texlevels::levelsize(tw, i), texlevels::levelsize(th, i), format, type, data, bpp, lpitch, prealloc);
    }
}

GLenum textarget(GLenum subtarget)
{
    switch(subtarget)
    {
        case GL_TEXTURE_CUBE_MAP_POSITIVE_X:
        case GL_TEXTURE_CUBE_MAP_NEGATIVE_X:
        case GL_TEXTURE_CUBE_MAP_POSITIVE_Y:
        case GL_TEXTURE_CUBE_MAP_NEGATIVE_Y:
        case GL_TEXTURE_CUBE_MAP_POSITIVE_Z:
        case GL_TEXTURE_CUBE_MAP_NEGATIVE_Z:
            return GL_TEXTURE_CUBE_MAP;
    }
    return subtarget;
}

const GLint *swizzlemask(GLenum format)
{
    static const GLint luminance[4] = { GL_RED, GL_RED, GL_RED, GL_ONE };
    static const GLint luminancealpha[4] = { GL_RED, GL_RED, GL_RED, GL_GREEN };
    switch(format)
    {
        case GL_RED: return luminance;
        case GL_RG: return luminancealpha;
    }
    return NULL;
}

void setuptexparameters(int tnum, const void *pixels, int tclamp, int filter, GLenum format, GLenum target, bool swizzle)
{
    glBindTexture(target, tnum);
    glTexParameteri(target, GL_TEXTURE_WRAP_S, tclamp&0x001 ? GL_CLAMP_TO_EDGE : (tclamp&0x1000 ? GL_CLAMP_TO_BORDER : (tclamp&0x100 ? GL_MIRRORED_REPEAT : GL_REPEAT)));
    glTexParameteri(target, GL_TEXTURE_WRAP_T, tclamp&0x002 ? GL_CLAMP_TO_EDGE : (tclamp&0x2000 ? GL_CLAMP_TO_BORDER : (tclamp&0x200 ? GL_MIRRORED_REPEAT : GL_REPEAT)));
    if(target==GL_TEXTURE_3D) glTexParameteri(target, GL_TEXTURE_WRAP_R, tclamp&0x004 ? GL_CLAMP_TO_EDGE : (tclamp&0x4000 ? GL_CLAMP_TO_BORDER : (tclamp&0x400 ? GL_MIRRORED_REPEAT : GL_REPEAT)));
    if(target==GL_TEXTURE_2D && hasAF && min(aniso, hwmaxaniso) > 0 && filter > 1) glTexParameteri(target, GL_TEXTURE_MAX_ANISOTROPY_EXT, min(aniso, hwmaxaniso));
    glTexParameteri(target, GL_TEXTURE_MAG_FILTER, !(tclamp&0x8000) && filter && bilinear ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(target, GL_TEXTURE_MIN_FILTER,
        !(tclamp&0x8000) && filter > 1 ?
            (trilinear ?
                (bilinear ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR) :
                (bilinear ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST)) :
            (!(tclamp&0x8000) && filter && bilinear ? GL_LINEAR : GL_NEAREST));
    if(swizzle)
    {
        const GLint *mask = swizzlemask(format);
        if(mask) glTexParameteriv(target, GL_TEXTURE_SWIZZLE_RGBA, mask);
    }
}

static GLenum textype(GLenum &component, GLenum &format)
{
    GLenum type = GL_UNSIGNED_BYTE;
    switch(component)
    {
        case GL_R16F:
        case GL_R32F:
            if(!format) format = GL_RED;
            type = GL_FLOAT;
            break;

        case GL_RG16F:
        case GL_RG32F:
            if(!format) format = GL_RG;
            type = GL_FLOAT;
            break;

        case GL_RGB16F:
        case GL_RGB32F:
        case GL_R11F_G11F_B10F:
            if(!format) format = GL_RGB;
            type = GL_FLOAT;
            break;

        case GL_RGBA16F:
        case GL_RGBA32F:
            if(!format) format = GL_RGBA;
            type = GL_FLOAT;
            break;

        case GL_DEPTH_COMPONENT16:
        case GL_DEPTH_COMPONENT24:
        case GL_DEPTH_COMPONENT32:
            if(!format) format = GL_DEPTH_COMPONENT;
            break;

        case GL_DEPTH_STENCIL:
        case GL_DEPTH24_STENCIL8:
            if(!format) format = GL_DEPTH_STENCIL;
            type = GL_UNSIGNED_INT_24_8;
            break;

        case GL_R8:
        case GL_R16:
        case GL_COMPRESSED_RED:
        case GL_COMPRESSED_RED_RGTC1:
            if(!format) format = GL_RED;
            break;

        case GL_RG8:
        case GL_RG16:
        case GL_COMPRESSED_RG:
        case GL_COMPRESSED_RG_RGTC2:
            if(!format) format = GL_RG;
            break;

        case GL_R3_G3_B2:
        case GL_RGB5:
        case GL_RGB565:
        case GL_RGB8:
        case GL_RGB16:
        case GL_RGB10:
        case GL_COMPRESSED_RGB:
        case GL_COMPRESSED_RGB_S3TC_DXT1_EXT:
            if(!format) format = GL_RGB;
            break;

        case GL_RGBA4:
        case GL_RGB5_A1:
        case GL_RGBA8:
        case GL_RGBA16:
        case GL_RGB10_A2:
        case GL_COMPRESSED_RGBA:
        case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT:
        case GL_COMPRESSED_RGBA_S3TC_DXT3_EXT:
        case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:
            if(!format) format = GL_RGBA;
            break;

        case GL_LUMINANCE8:
        case GL_LUMINANCE16:
        case GL_COMPRESSED_LUMINANCE:
        case GL_COMPRESSED_LUMINANCE_LATC1_EXT:
            if(!format) format = GL_LUMINANCE;
            break;

        case GL_LUMINANCE8_ALPHA8:
        case GL_LUMINANCE16_ALPHA16:
        case GL_COMPRESSED_LUMINANCE_ALPHA:
        case GL_COMPRESSED_LUMINANCE_ALPHA_LATC2_EXT:
            if(!format) format = GL_LUMINANCE_ALPHA;
            break;

        case GL_ALPHA8:
        case GL_ALPHA16:
        case GL_COMPRESSED_ALPHA:
            if(!format) format = GL_ALPHA;
            break;

        case GL_RGB8UI:
        case GL_RGB16UI:
        case GL_RGB32UI:
        case GL_RGB8I:
        case GL_RGB16I:
        case GL_RGB32I:
            if(!format) format = GL_RGB_INTEGER;
            break;

        case GL_RGBA8UI:
        case GL_RGBA16UI:
        case GL_RGBA32UI:
        case GL_RGBA8I:
        case GL_RGBA16I:
        case GL_RGBA32I:
            if(!format) format = GL_RGBA_INTEGER;
            break;

        case GL_R8UI:
        case GL_R16UI:
        case GL_R32UI:
        case GL_R8I:
        case GL_R16I:
        case GL_R32I:
            if(!format) format = GL_RED_INTEGER;
            break;

        case GL_RG8UI:
        case GL_RG16UI:
        case GL_RG32UI:
        case GL_RG8I:
        case GL_RG16I:
        case GL_RG32I:
            if(!format) format = GL_RG_INTEGER;
            break;
    }
    if(!format) format = component;
    return type;
}

void createtexture(int tnum, int w, int h, const void *pixels, int tclamp, int filter, GLenum component, GLenum subtarget, int pw, int ph, int pitch, bool resize, GLenum format, bool swizzle)
{
    GLenum target = textarget(subtarget), type = textype(component, format);
    if(!pw) pw = w;
    if(!ph) ph = h;
    assetowner owner(!pixels && assetowner::current == ASSET_OTHER ? int(ASSET_TARGET) : assetowner::current);
    int tw = w, th = h;
    bool mipmap = filter > 1;
    if(resize && pixels) resizetexture(w, h, false, false, target, 0, tw, th);
    bool prealloc = !resize && hasTS && !uncompressedformat(component);
    if(filter >= 0 && tclamp >= 0)
    {
        setuptexparameters(tnum, pixels, tclamp, filter, format, target, swizzle);
        if(prealloc) glTexStorage2D_(target, mipmap ? miplevels(max(tw, th)) : 1, sizedformat(component), tw, th);
    }
    uploadtexture(subtarget, component, tw, th, format, type, pixels, pw, ph, pitch, mipmap, prealloc);
    if(filter > 2) glGenerateMipmap_(GL_TEXTURE_2D);
}

void create3dtexture(int tnum, int w, int h, int d, const void *pixels, int tclamp, int filter, GLenum component, GLenum target, bool swizzle)
{
    GLenum format = GL_FALSE, type = textype(component, format);
    if(filter >= 0 && tclamp >= 0) setuptexparameters(tnum, pixels, tclamp, filter, format, target, swizzle);
    glTexImage3D_(target, 0, component, w, h, d, 0, format, type, pixels);
}

hashnameset<Texture> textures;
static vector<Texture *> animtextures; // textures with more than one frame, pruned when frames are dropped
Texture *notexture = NULL, *blanktexture = NULL; // used as default, ensured to be loaded

VAR(IDF_PERSIST, texturepause, 0, 10000, VAR_MAX);

void updatetextures()
{
    int ticks = getclockticks();
    loopvrev(animtextures)
    {
        Texture &t = *animtextures[i];
        if(t.loading) continue; // only some of its frames may be there
        if(t.type&Texture::COMPOSITE || t.frames.length() <= 1)
        {
            animtextures.remove(i);
            continue;
        }

        int delay = 0;
        int elapsed = t.update(delay, ticks);
        if(elapsed < 0) continue;

        int animlen = t.throb ? (t.frames.length() - 1) * 2 : t.frames.length();
        t.frame += elapsed / t.delay;
        t.frame %= animlen;

        int frame = t.throb && t.frame >= t.frames.length() ? animlen - t.frame : t.frame;
        t.id = t.frames.inrange(frame) ? t.frames[frame] : 0;
        t.last = delay > 1 ? ticks - (elapsed % delay) : ticks;
    }

    UI::updatetextures();
}

static GLenum texformat(int bpp, bool swizzle = false)
{
    switch(bpp)
    {
        case 1: return GL_RED;
        case 2: return GL_RG;
        case 3: return GL_RGB;
        case 4: return GL_RGBA;
        default: return 0;
    }
}

static bool alphaformat(GLenum format)
{
    switch(format)
    {
        case GL_ALPHA:
        case GL_LUMINANCE_ALPHA:
        case GL_RG:
        case GL_RGBA:
            return true;
        default:
            return false;
    }
}

int texalign(const void *data, int w, int bpp)
{
    int stride = w*bpp;
    if(stride&1) return 1;
    if(stride&2) return 2;
    return 4;
}

bool floatformat(GLenum format)
{
    switch(format)
    {
        case GL_R16F:
        case GL_R32F:
        case GL_RG16F:
        case GL_RG32F:
        case GL_RGB16F:
        case GL_RGB32F:
        case GL_R11F_G11F_B10F:
        case GL_RGBA16F:
        case GL_RGBA32F:
            return true;
        default:
            return false;
    }
}

// an image ready to make a texture of, all of which can be done on a worker but the upload
struct teximage
{
    ImageData s;
    TextureAnim anim;
    int tclamp, compress, kind;
    bool mipit, canreduce;
    texsizing sizing;
    int w, h, frames;
    int limit, detail; // the size it can have at most, and what that made it if it's less than its own, or 0
    texlevels *levels; // for each frame
    texpacking packing;

    teximage(int tclamp = 0, bool mipit = true, bool canreduce = false) : tclamp(tclamp), compress(0), kind(TEXKIND_OTHER), mipit(mipit), canreduce(canreduce), w(0), h(0), frames(0), limit(0), detail(0), levels(NULL) {}
    ~teximage() { delete[] levels; }

    bool animated() const { return anim.count > 0; }

    void build()
    {
        if(!s.data || levels) return;
        if(kind == TEXKIND_NORMAL && s.bpp > 2) keepblue();
        int fw = animated() ? anim.w : s.w, fh = animated() ? anim.h : s.h;
        resizetexture(fw, fh, mipit && (canreduce || kind), canreduce, GL_TEXTURE_2D, compress, w, h, sizing);
        frames = animated() ? anim.count : 1;
        levels = new texlevels[frames];
        loopi(frames)
        {
            const uchar *data = s.data;
            if(animated())
            {
                int n = i + anim.skip;
                data += (n/anim.x%anim.y)*anim.h*s.pitch + (n%anim.x)*anim.w*s.bpp;
            }
            levels[i].build(data, fw, fh, s.pitch, s.bpp, w, h, mipit && (!canreduce || sizing.reducefilter));
        }
        choosepacking(); // by its own size, so it's the same whatever the limit
        if(limit > 0 && frames == 1)
        {
            int skip = 0;
            while(skip < levels[0].levels-1 && max(w>>skip, h>>skip) > limit) skip++;
            if(skip)
            {
                levels[0].drop(skip);
                detail = max(levels[0].w, levels[0].h);
            }
        }
        if(packing.mode) loopi(frames) levels[i].pack(packing);
    }

    // shaders take a blue of 0 to mean the normal map doesn't have it, so one that does can't have any
    void keepblue()
    {
        loop(y, s.h)
        {
            uchar *blue = &s.data[size_t(y)*s.pitch + 2];
            loop(x, s.w)
            {
                if(!*blue) *blue = 1;
                blue += s.bpp;
            }
        }
    }

    void choosepacking()
    {
        packing = texpacking();
        bool blocks = sizing.compressmin && compress >= 0 && (compress > 0 || (kind && max(w, h) >= sizing.compressmin));
        if(!blocks && kind != TEXKIND_DATA) return;
        if(s.bpp <= 2)
        {
            if(!blocks || kind == TEXKIND_NORMAL) return;
            packing.keep(s.bpp);
            packing.mode = s.bpp > 1 ? TEXPACK_BC5 : TEXPACK_BC4;
            return;
        }
        texchannels c;
        if(s.bpp > 3 || kind == TEXKIND_DATA) c.find(s.data, s.w, s.h, s.bpp, s.pitch);
        bool opaque = s.bpp == 3 || c.source[3] == TEXCHAN_ONE;
        switch(kind)
        {
            case TEXKIND_NORMAL: // there's no room for the height or shininess that can be in its alpha
                if(!opaque || texinward(s.data, s.w, s.h, s.bpp, s.pitch)) break;
                packing.keep(2);
                packing.mode = TEXPACK_NORMAL;
                break;
            case TEXKIND_DATA: // more would have to share blocks, which spoils them
                if(c.numkept > 2) break;
                packing.keep(c);
                packing.mode = !blocks ? TEXPACK_CHANNELS : (packing.channels > 1 ? TEXPACK_BC5 : TEXPACK_BC4);
                break;
            default:
                if(sizing.compress) packing.mode = opaque ? TEXPACK_BC1 : TEXPACK_BC3;
                break;
        }
    }

    size_t size() const
    {
        size_t total = !s.data ? 0 : size_t(s.pitch)*s.h;
        loopi(frames) total += levels[i].made();
        return total;
    }

private:
    teximage(const teximage &);
    teximage &operator=(const teximage &);
};

static Texture *addtexture(const char *name)
{
    char *key = newstring(name);
    Texture *t = &textures[key];
    t->owner = assetowner::current;
    t->phase = assetphase::current;
    t->name = key;
    t->bpp = 0;
    t->frames.shrink(0);
    t->frame = 0;
    return t;
}

// what a texture is before its image is known
static void setuptexture(Texture *t, int tclamp, bool mipit, bool canreduce, bool transient, bool gc, int kind)
{
    t->kind = kind;
    t->wanted = assetworld;
    t->freed = false;
    t->tclamp = tclamp;
    t->mipmap = mipit;
    t->canreduce = canreduce;
    t->type = Texture::IMAGE;
    if(gc) t->type |= Texture::GC;
    if(transient) t->type |= Texture::TRANSIENT;
    if(tclamp&0x300) t->type |= Texture::MIRROR;
}

#define TEXUPLOADSTEP (size_t(1)<<20) // most bytes uploaded at once, so that frames of play can stop near their limit

// how far an image's upload has got
struct texupload
{
    int frame, level, row; // rows of pixels, or of blocks
    bool made; // the frame's texture

    texupload() : frame(0), level(0), row(0), made(false) {}
};

// uploads the next part of an image to its texture, true once it has all of it
static bool uploadteximage(Texture *t, teximage &i, texupload &u, size_t maxbytes)
{
    int filter = !i.canreduce || i.sizing.reducefilter ? (i.mipit ? 2 : 1) : 0;
    const texpacking &p = i.packing;
    int block = texpackblock(p.mode);
    GLenum component = p.mode ? p.component() : t->format, format = p.mode == TEXPACK_CHANNELS ? component : t->format, type = textype(component, format);
    bool prealloc = hasTS;
    size_t bytes = 0;
    int &frame = u.frame, &level = u.level, &row = u.row;
    while(frame < i.frames)
    {
        texlevels &l = i.levels[frame];
        if(bytes && bytes + min(l.levelbytes(level), maxbytes) > maxbytes) return false; // before making its texture, which is only done once
        while(!t->frames.inrange(frame)) t->frames.add(0);
        if(!u.made)
        {
            u.made = true;
            glGenTextures(1, &t->frames[frame]);
            setuptexparameters(t->frames[frame], l.base, i.tclamp, filter, t->format, GL_TEXTURE_2D, !(i.tclamp&0x10000));
            if(p.swizzle) glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, p.sources);
            if(prealloc) glTexStorage2D_(GL_TEXTURE_2D, l.levels, sizedformat(component), l.w, l.h);
            if(verbose >= 3) conoutf(colourgrey, "Adding frame: %s (%d) [%d,%d:%d,%d]", t->name, frame+1, t->w, t->h, t->xs, t->ys);
            if(prealloc && l.levelbytes(0) >= maxbytes) return false; // this alone can take milliseconds, and can't be split
        }
        else glBindTexture(GL_TEXTURE_2D, t->frames[frame]);
        for(; level < l.levels; level++, row = 0)
        {
            int pitch = 0, w = texlevels::levelsize(l.w, level), h = texlevels::levelsize(l.h, level);
            const uchar *data = l.level(level, pitch);
            size_t size = l.levelbytes(level);
            if(!prealloc) // has to be given the whole level
            {
                if(bytes && bytes + size > maxbytes) return false;
                if(!block) uploadlevel(GL_TEXTURE_2D, level, component, w, h, format, type, data, l.bpp, pitch, false);
                else glCompressedTexImage2D_(GL_TEXTURE_2D, level, component, w, h, 0, size, data);
                bytes += size;
                continue;
            }
            int rowheight = block ? 4 : 1, rows = (h + rowheight-1)/rowheight;
            size_t rowsize = size/rows;
            while(row < rows)
            {
                int num = clamp(int(maxbytes/max(rowsize, size_t(1))), 1, rows - row), y = row*rowheight, height = min(num*rowheight, h - y);
                if(bytes && bytes + num*rowsize > maxbytes) return false;
                if(!block) uploadlevel(GL_TEXTURE_2D, level, component, w, height, format, type, &data[size_t(row)*pitch], l.bpp, pitch, true, y);
                else glCompressedTexSubImage2D_(GL_TEXTURE_2D, level, 0, y, w, height, component, num*rowsize, &data[row*rowsize]);
                bytes += num*rowsize;
                row += num;
            }
        }
        level = 0;
        u.made = false;
        frame++;
    }
    return true;
}

static void finishteximage(Texture *t, int detail)
{
    t->id = t->frames.length() ? t->frames[0] : 0;
    if(t->blurry)
    {
        glDeleteTextures(1, &t->blurry);
        t->blurry = 0;
    }
    t->detail = detail;
    t->evicted = false;
    t->used = t->last = getclockticks();
    t->rendered = 1;
    if(t->frames.length() > 1 && animtextures.find(t) < 0) animtextures.add(t);
}

// what a texture takes from its image, before the upload
static void startteximage(Texture *t, teximage &i)
{
    ImageData &s = i.s;
    bool swizzle = !(i.tclamp&0x10000);
    t->format = texformat(s.bpp, swizzle);
    bool known = t->bpp > 0, alpha = (t->type&Texture::ALPHA) != 0;
    t->bpp = s.bpp;
    if(texpackblock(i.packing.mode)) t->type |= Texture::COMPRESSED;
    else t->type &= ~Texture::COMPRESSED;
    if(i.packing.mode == TEXPACK_NORMAL) t->type |= Texture::NOBLUE;
    else t->type &= ~Texture::NOBLUE;
    if(alphaformat(t->format)) t->type |= Texture::ALPHA;
    else t->type &= ~Texture::ALPHA;
    if(known && t->owner == ASSET_SKIN && alpha != ((t->type&Texture::ALPHA) != 0)) // chosen by what its header said
    {
        forgetskinshaders();
        if(t->mapped) remakeshadowmeshes(); // which leave out what can be seen through
    }

    t->delay = i.animated() ? i.anim.delay : 0;
    t->throb = i.animated() ? i.anim.throb : false;
    t->xs = i.animated() ? i.anim.w : s.w;
    t->ys = i.animated() ? i.anim.h : s.h;
    t->w = i.w;
    t->h = i.h;
}

static Texture *newtexture(Texture *t, const char *rname, teximage &i, bool transient = false, bool gc = false)
{
    i.build();
    loadtimer timer(LOADTIME_UPLOAD, t ? t->name : rname);
    if(!t) t = addtexture(rname);
    int alpha = t->bpp ? t->type&Texture::ALPHA : 0; // what a skin's shaders were chosen by, compared with what it has
    setuptexture(t, i.tclamp, i.mipit, i.canreduce, transient, gc, i.kind);
    t->type |= alpha;
    ImageData &s = i.s;
    if(!s.data)
    {
        t->type |= Texture::STUB;
        t->w = t->h = t->xs = t->ys = t->bpp = 0;
        return t;
    }
    startteximage(t, i);
    texupload upload;
    while(!uploadteximage(t, i, upload, TEXUPLOADSTEP));
    finishteximage(t, i.detail);
    return t;
}

#if SDL_BYTEORDER == SDL_BIG_ENDIAN
#define RGBAMASKS 0xff000000, 0x00ff0000, 0x0000ff00, 0x000000ff
#define RGBMASKS  0xff0000, 0x00ff00, 0x0000ff, 0
#else
#define RGBAMASKS 0x000000ff, 0x0000ff00, 0x00ff0000, 0xff000000
#define RGBMASKS  0x0000ff, 0x00ff00, 0xff0000, 0
#endif

SDL_Surface *wrapsurface(void *data, int width, int height, int bpp)
{
    switch(bpp)
    {
        case 3: return SDL_CreateRGBSurfaceFrom(data, width, height, 8*bpp, bpp*width, RGBMASKS);
        case 4: return SDL_CreateRGBSurfaceFrom(data, width, height, 8*bpp, bpp*width, RGBAMASKS);
    }
    return NULL;
}

SDL_Surface *creatergbsurface(SDL_Surface *os)
{
    SDL_Surface *ns = SDL_CreateRGBSurface(SDL_SWSURFACE, os->w, os->h, 24, RGBMASKS);
    if(ns) SDL_BlitSurface(os, NULL, ns, NULL);
    SDL_FreeSurface(os);
    return ns;
}

SDL_Surface *creatergbasurface(SDL_Surface *os)
{
    SDL_Surface *ns = SDL_CreateRGBSurface(SDL_SWSURFACE, os->w, os->h, 32, RGBAMASKS);
    if(ns)
    {
        SDL_SetSurfaceBlendMode(os, SDL_BLENDMODE_NONE);
        SDL_BlitSurface(os, NULL, ns, NULL);
    }
    SDL_FreeSurface(os);
    return ns;
}

bool checkgrayscale(SDL_Surface *s)
{
    // gray scale images have 256 levels, no colorkey, and the palette is a ramp
    if(s->format->palette)
    {
        if(s->format->palette->ncolors != 256 || SDL_GetColorKey(s, NULL) >= 0) return false;
        const SDL_Color *colors = s->format->palette->colors;
        loopi(256) if(colors[i].r != i || colors[i].g != i || colors[i].b != i) return false;
    }
    return true;
}

SDL_Surface *fixsurfaceformat(SDL_Surface *s)
{
    if(!s) return NULL;
    if(!s->pixels || min(s->w, s->h) <= 0 || s->format->BytesPerPixel <= 0)
    {
        SDL_FreeSurface(s);
        return NULL;
    }
    static const uint rgbmasks[] = { RGBMASKS }, rgbamasks[] = { RGBAMASKS };
    switch(s->format->BytesPerPixel)
    {
        case 1:
            if(!checkgrayscale(s)) return SDL_GetColorKey(s, NULL) >= 0 ? creatergbasurface(s) : creatergbsurface(s);
            break;
        case 3:
            if(SDL_GetColorKey(s, NULL) >= 0) return creatergbasurface(s); // some decoders only note a PNG's transparent colour, and others make it alpha
            if(s->format->Rmask != rgbmasks[0] || s->format->Gmask != rgbmasks[1] || s->format->Bmask != rgbmasks[2])
                return creatergbsurface(s);
            break;
        case 4:
            if(s->format->Rmask != rgbamasks[0] || s->format->Gmask != rgbamasks[1] || s->format->Bmask != rgbamasks[2] || s->format->Amask != rgbamasks[3])
                return s->format->Amask ? creatergbasurface(s) : creatergbsurface(s);
            break;
    }
    return s;
}

void texflip(ImageData &s)
{
    ImageData d(s.w, s.h, s.bpp);
    uchar *dst = d.data, *src = &s.data[s.pitch*s.h];
    loopi(s.h)
    {
        src -= s.pitch;
        memcpy(dst, src, s.bpp*s.w);
        dst += d.pitch;
    }
    s.replace(d);
}

void texnormal(ImageData &s, int emphasis)
{
    ImageData d(s.w, s.h, 3);
    uchar *src = s.data, *dst = d.data;
    loop(y, s.h) loop(x, s.w)
    {
        vec normal(0.0f, 0.0f, 255.0f/emphasis);
        normal.x += src[y*s.pitch + ((x+s.w-1)%s.w)*s.bpp];
        normal.x -= src[y*s.pitch + ((x+1)%s.w)*s.bpp];
        normal.y += src[((y+s.h-1)%s.h)*s.pitch + x*s.bpp];
        normal.y -= src[((y+1)%s.h)*s.pitch + x*s.bpp];
        normal.normalize();
        *dst++ = uchar(127.5f + normal.x*127.5f);
        *dst++ = uchar(127.5f + normal.y*127.5f);
        *dst++ = uchar(127.5f + normal.z*127.5f);
    }
    s.replace(d);
}

template<int n, int bpp, bool normals>
static void blurtexture(int w, int h, uchar *dst, const uchar *src, int margin)
{
    static const int weights3x3[9] =
    {
        0x10, 0x20, 0x10,
        0x20, 0x40, 0x20,
        0x10, 0x20, 0x10
    };
    static const int weights5x5[25] =
    {
        0x05, 0x05, 0x09, 0x05, 0x05,
        0x05, 0x0A, 0x14, 0x0A, 0x05,
        0x09, 0x14, 0x28, 0x14, 0x09,
        0x05, 0x0A, 0x14, 0x0A, 0x05,
        0x05, 0x05, 0x09, 0x05, 0x05
    };
    const int *mat = n > 1 ? weights5x5 : weights3x3;
    int mstride = 2*n + 1,
        mstartoffset = n*(mstride + 1),
        stride = bpp*w,
        startoffset = n*bpp,
        nextoffset1 = stride + mstride*bpp,
        nextoffset2 = stride - mstride*bpp;
    src += margin*(stride + bpp);
    for(int y = margin; y < h-margin; y++)
    {
        for(int x = margin; x < w-margin; x++)
        {
            int dr = 0, dg = 0, db = 0;
            const uchar *p = src - startoffset;
            const int *m = mat + mstartoffset;
            for(int t = y; t >= y-n; t--, p -= nextoffset1, m -= mstride)
            {
                if(t < 0) p += stride;
                int a = 0;
                if(n > 1) { a += m[-2]; if(x >= 2) { dr += p[0] * a; dg += p[1] * a; db += p[2] * a; a = 0; } p += bpp; }
                a += m[-1]; if(x >= 1) { dr += p[0] * a; dg += p[1] * a; db += p[2] * a; a = 0; } p += bpp;
                int cr = p[0], cg = p[1], cb = p[2]; a += m[0]; dr += cr * a; dg += cg * a; db += cb * a; p += bpp;
                if(x+1 < w) { cr = p[0]; cg = p[1]; cb = p[2]; } dr += cr * m[1]; dg += cg * m[1]; db += cb * m[1]; p += bpp;
                if(n > 1) { if(x+2 < w) { cr = p[0]; cg = p[1]; cb = p[2]; } dr += cr * m[2]; dg += cg * m[2]; db += cb * m[2]; p += bpp; }
            }
            p = src - startoffset + stride;
            m = mat + mstartoffset + mstride;
            for(int t = y+1; t <= y+n; t++, p += nextoffset2, m += mstride)
            {
                if(t >= h) p -= stride;
                int a = 0;
                if(n > 1) { a += m[-2]; if(x >= 2) { dr += p[0] * a; dg += p[1] * a; db += p[2] * a; a = 0; } p += bpp; }
                a += m[-1]; if(x >= 1) { dr += p[0] * a; dg += p[1] * a; db += p[2] * a; a = 0; } p += bpp;
                int cr = p[0], cg = p[1], cb = p[2]; a += m[0]; dr += cr * a; dg += cg * a; db += cb * a; p += bpp;
                if(x+1 < w) { cr = p[0]; cg = p[1]; cb = p[2]; } dr += cr * m[1]; dg += cg * m[1]; db += cb * m[1]; p += bpp;
                if(n > 1) { if(x+2 < w) { cr = p[0]; cg = p[1]; cb = p[2]; } dr += cr * m[2]; dg += cg * m[2]; db += cb * m[2]; p += bpp; }
            }
            if(normals)
            {
                vec v(dr-0x7F80, dg-0x7F80, db-0x7F80);
                float mag = 127.5f/v.magnitude();
                dst[0] = uchar(v.x*mag + 127.5f);
                dst[1] = uchar(v.y*mag + 127.5f);
                dst[2] = uchar(v.z*mag + 127.5f);
            }
            else
            {
                dst[0] = dr>>8;
                dst[1] = dg>>8;
                dst[2] = db>>8;
            }
            if(bpp > 3) dst[3] = src[3];
            dst += bpp;
            src += bpp;
        }
        src += 2*margin*bpp;
    }
}

void blurtexture(int n, int bpp, int w, int h, uchar *dst, const uchar *src, int margin)
{
    switch((clamp(n, 1, 2)<<4) | bpp)
    {
        case 0x13: blurtexture<1, 3, false>(w, h, dst, src, margin); break;
        case 0x23: blurtexture<2, 3, false>(w, h, dst, src, margin); break;
        case 0x14: blurtexture<1, 4, false>(w, h, dst, src, margin); break;
        case 0x24: blurtexture<2, 4, false>(w, h, dst, src, margin); break;
    }
}

void blurnormals(int n, int w, int h, bvec *dst, const bvec *src, int margin)
{
    switch(clamp(n, 1, 2))
    {
        case 1: blurtexture<1, 3, true>(w, h, dst->v, src->v, margin); break;
        case 2: blurtexture<2, 3, true>(w, h, dst->v, src->v, margin); break;
    }
}

void texblur(ImageData &s, int n, int r)
{
    if(s.bpp < 3) return;
    loopi(r)
    {
        ImageData d(s.w, s.h, s.bpp);
        blurtexture(n, s.bpp, s.w, s.h, d.data, s.data);
        s.replace(d);
    }
}

void texoutline(ImageData &s, int n, int r)
{
    loopk(n)
    {
        ImageData d(s.w, s.h, 1);
        ivec2 p(0, 0);
        for(p.x = 0; p.x < s.w; p.x++) for(p.y = 0; p.y < s.h; p.y++)
        {
            int start = int(s.data[p.x*s.bpp + p.y*s.pitch]), total = 0, count = 0;
            for(int w = -r; w < r; w++) for(int h = -r; h < r; h++, count++)
            {
                ivec2 q(p.x + w, p.y + h);
                if(q.x < 0 || q.x >= s.w || q.y < 0 || q.y >= s.h) continue;
                int cur = s.data[q.x*s.bpp + q.y*s.pitch];
                if(s.bpp == 2 || s.bpp == 4) cur = int((cur*s.data[q.x*s.bpp + q.y*s.pitch + s.bpp-1])/255.f);
                float amt = clamp(p.dist(q), 0.f, float(r))/float(r);
                total += clamp(int(cur*amt), int(start*amt), 255);
            }
            d.data[p.x + p.y*d.pitch] = uchar(clamp(int(total/float(count)), start, 255));
        }
        s.replace(d);
    }
}

bool canloadsurface(const char *name)
{
    stream *f = openfile(name, "rb");
    if(!f) return false;
    delete f;
    return true;
}

#if 0
SDL_Surface *loadsurface(const char *name)
{
    SDL_Surface *s = NULL;
    stream *z = openzipfile(name, "rb");
    if(z)
    {
        SDL_RWops *rw = z->rwops();
        if(rw)
        {
            const char *ext = strrchr(name, '.');
            if(ext) ++ext;
            s = IMG_LoadTyped_RW(rw, 0, ext);
            SDL_FreeRW(rw);
        }
        delete z;
    }
    if(!s) s = IMG_Load(findfile(name, "rb"));
    return fixsurfaceformat(s);
}
#endif

static vec parsevec(const char *arg)
{
    vec v(0, 0, 0);
    int i = 0;
    for(; arg[0] && (!i || arg[0]=='/') && i<3; arg += strcspn(arg, "/,><"), i++)
    {
        if(i) arg++;
        v[i] = atof(arg);
    }
    if(i==1) v.y = v.z = v.x;
    return v;
}

VAR(0, compressscale, 0, 2, 4); // how much smaller <compress> makes a texture that can't be compressed

static bool redirectcomposite(const char *name, void *data) { return compositename(name); }

// whether a texture file that couldn't load says so: not when it's missing but redirected to a composite, which
// textureredirect loads in its place; one missing with no redirect at all is also noted for fileredirectmissing
static bool texturefailed(const char *file, bool msg)
{
    if(!msg && !fileredirectmissing) return false;
    string replacement;
    bool composite = findredirect(file, replacement, redirectcomposite); // cached, so ahead of looking for the file again
    if(!composite && !fileredirectmissing) return msg;
    if(loadsurface(file, true)) return msg;
    if(composite) return false;
    filemissing(file);
    return msg;
}

#define TEXCMD_MAXBLUR 32 // most passes <blur> makes
#define TEXCMD_MAXOUTLINE 32 // widest radius <outline> samples
#define TEXCMD_MAXFRAMES 256 // most frames and cells across or down <anim> makes

// a texture coordinate argument within [0, maxval], where one that isn't a number is 0
static float texcoordarg(const char *arg, float maxval)
{
    float v = atof(arg);
    return v > 0 ? min(v, maxval) : 0.0f;
}

#define PARSETEXCOMMANDS(cmds) \
    const char *cmd = NULL, *end = NULL, *arg[6] = { NULL, NULL, NULL, NULL, NULL, NULL }; \
    cmd = &cmds[1]; \
    end = strchr(cmd, '>'); \
    if(!end) break; \
    cmds = strchr(cmd, '<'); \
    size_t len = strcspn(cmd, ":,><"); \
    loopi(6) \
    { \
        arg[i] = strchr(i ? arg[i-1] : cmd, i ? ',' : ':'); \
        if(!arg[i] || arg[i] >= end) arg[i] = ""; \
        else arg[i]++; \
    }
#define COPYTEXARG(dst, src) copystring(dst, stringslice(src, strcspn(src, ":,><")))

static bool texturedata(ImageData &d, const char *tname, int textype, bool msg = true, int *compress = NULL, int *tclamp = NULL, TextureAnim *anim = NULL);

// an image file found by the main thread, for a worker to read
struct imagefile : assetfile
{
    char *name, *ext; // name is what it was asked for as, and ext the kind an image in a zip archive should be
    char *listed; // what it would be listed as with its colour, only while imagecolourwarn wants to know
    imagecolour made; // its colour now

    imagefile(const char *name) : name(newstring(name)), ext(NULL), listed(NULL) {}
    ~imagefile() { delete[] name; delete[] ext; delete[] listed; }

    bool find();
    bool load(ImageData &d, string &error);
    void average(const ImageData &d) { if(listed && (!checksum(made.checksum) || !averagecolour(d, made.colour))) DELETEA(listed); }
    void checkcolour() { if(listed) checkimagecolour(listed, made); }
    bool getsize(int &w, int &h, int &bpp) const;
};

// takes over a surface, false if it can't be a texture
static bool wrapimage(ImageData &d, SDL_Surface *s, const char *file, string &error)
{
    int bpp = s->format->BitsPerPixel;
    if(bpp%8 || !texformat(bpp/8)) formatstring(error, "Texture must be 8, 16, 24, or 32 bpp: %s", file);
    else if(max(s->w, s->h) > (1<<12)) formatstring(error, "Texture size exceeded %dx%d pixels: %s", 1<<12, 1<<12, file);
    else
    {
        d.wrap(s);
        return true;
    }
    SDL_FreeSurface(s);
    return false;
}

// an image blended into another, which a worker has had found for it
static bool blendimage(ImageData &d, const char *name, const vector<imagefile *> *blends)
{
    if(!blends) return texturedata(d, name, TEX_DIFFUSE, false);
    string error;
    loopv(*blends) if(!strcmp((*blends)[i]->name, name)) return (*blends)[i]->load(d, error);
    return false;
}

// the sizes that commands leave an image with, for when it isn't loaded yet as well as when it is

static void regionarea(const char * const *arg, int sw, int sh, int &x, int &y, int &w, int &h)
{
    float rx = texcoordarg(arg[0], 1.0f), ry = texcoordarg(arg[1], 1.0f);
    float rw = *arg[2] ? texcoordarg(arg[2], 1.0f - rx) : 1.0f - rx, rh = *arg[3] ? texcoordarg(arg[3], 1.0f - ry) : 1.0f - ry;
    x = int(rx*sw + 0.5f);
    y = int(ry*sh + 0.5f);
    w = max(int(rw*sw + 0.5f), 1);
    h = max(int(rh*sh + 0.5f), 1);
}

// only ever down, to at most w by h, a missing or negative h keeps the aspect ratio; false if it stays as it is
static bool scalearea(const char * const *arg, int sw, int sh, int &w, int &h)
{
    w = min(atoi(arg[0]), sw); // only ever down, so no wider than the image
    h = *arg[1] ? atoi(arg[1]) : -1;
    if(w <= 0) return false;
    if(h <= 0) h = max(int(sh * w / float(sw) + 0.5f), 1);
    if(sw <= w && sh <= h) return false;
    w = min(sw, w);
    h = min(sh, h);
    return true;
}

static bool thumbnailarea(const char * const *arg, int sw, int sh, int &w, int &h)
{
    w = atoi(arg[0]);
    h = atoi(arg[1]);
    if(w <= 0 || w > (1<<12)) w = 64;

    if(h < 0) h = max(int(((float)sh / sw) * w), 1); // keep aspect ratio when supplied h < 0
    else if(h == 0 || h > (1<<12)) h = w;

    return sw > w || sh > h;
}

static void animarea(const char * const *arg, int sw, int sh, TextureAnim &anim)
{
    anim.delay = *arg[0] ? max(atoi(arg[0]), 0) : 50; // negative delays are only for composites
    anim.x = clamp(*arg[1] ? atoi(arg[1]) : 1, 1, min(sw, TEXCMD_MAXFRAMES)); // every cell at least a pixel
    anim.y = clamp(*arg[2] ? atoi(arg[2]) : 2, 1, min(sh, TEXCMD_MAXFRAMES));
    anim.w = sw/anim.x;
    anim.h = sh/anim.y;
    anim.throb = *arg[3] && atoi(arg[3]);
    anim.skip = max(*arg[4] ? atoi(arg[4]) : 0, 0);
    int maxcount = anim.x*anim.y;
    if(anim.skip >= maxcount) anim.skip = 0;
    else maxcount -= anim.skip;
    anim.count = *arg[5] ? atoi(arg[5]) : 0;
    if(anim.count <= 0 || anim.count > maxcount) anim.count = maxcount;
    anim.count = min(anim.count, TEXCMD_MAXFRAMES);
}

// works out the size commands make an image of the given one, or of each of its frames
static void commandsize(const char *cmds, int &w, int &h, int &bpp)
{
    TextureAnim anim;
    while(cmds)
    {
        PARSETEXCOMMANDS(cmds);
        int cx = 0, cy = 0, cw = 0, ch = 0;
        if(matchstring(cmd, len, "rotate"))
        {
            int numrots = atoi(arg[0]);
            if(numrots >= 1 && numrots <= 7 && texrotations[numrots].swapxy) swap(w, h);
        }
        else if(matchstring(cmd, len, "reorient")) { if(atoi(arg[2]) > 0) swap(w, h); }
        else if(matchstring(cmd, len, "crop") || matchstring(cmd, len, "region"))
        {
            if(len == 6) regionarea(arg, w, h, cx, cy, cw, ch);
            else
            {
                cx = atoi(arg[0]);
                cy = atoi(arg[1]);
                cw = *arg[2] ? atoi(arg[2]) : -1;
                ch = *arg[3] ? atoi(arg[3]) : -1;
            }
            if(croparea(w, h, cx, cy, cw, ch)) { w = cw; h = ch; }
        }
        else if(matchstring(cmd, len, "scale")) { if(scalearea(arg, w, h, cw, ch)) { w = cw; h = ch; } }
        else if(matchstring(cmd, len, "thumbnail")) { if(thumbnailarea(arg, w, h, cw, ch)) { w = cw; h = ch; } }
        else if(matchstring(cmd, len, "anim")) animarea(arg, w, h, anim);
        else if(matchstring(cmd, len, "normal")) bpp = 3;
        else if(matchstring(cmd, len, "outline")) bpp = 1;
        else if(matchstring(cmd, len, "rgba")) bpp = 4;
        else if(matchstring(cmd, len, "blend")) bpp = 0; // it depends on the other image too
        else if(matchstring(cmd, len, "grey") || matchstring(cmd, len, "gray")) { if(bpp > 2) bpp = bpp > 3 ? 2 : 1; }
        else if(matchstring(cmd, len, "remalpha") || matchstring(cmd, len, "colormask") || matchstring(cmd, len, "colourmask")) { if(bpp > 3) bpp = 3; }
        else if(matchstring(cmd, len, "mix"))
        {
            int channels = 0;
            while(channels < 4 && *arg[channels] && atoi(arg[channels]) >= 0) channels++;
            if(channels) bpp = channels;
        }
    }
    if(anim.count) { w = anim.w; h = anim.h; }
}

// what the image commands look at besides the image
struct texcmdvars
{
    int compressscale;

    texcmdvars() : compressscale(::compressscale) {}
};

// runs the commands in front of an image's name on it, passing over any it doesn't know, such as <dds> in older content; this is used by workers, so it only has what it's given
static bool imagecommands(ImageData &d, const char *cmds, const char *file, int textype, const texcmdvars &vars, const vector<imagefile *> *blends, string &error, int *compress, int *tclamp, TextureAnim *anim)
{
    while(cmds)
    {
        PARSETEXCOMMANDS(cmds);
        if(matchstring(cmd, len, "mad")) texmad(d, parsevec(arg[0]), parsevec(arg[1]));
        else if(matchstring(cmd, len, "colorify") || matchstring(cmd, len, "colourify")) texcolorify(d, parsevec(arg[0]), parsevec(arg[1]));
        else if(matchstring(cmd, len, "colormask") || matchstring(cmd, len, "colourmask")) texcolormask(d, parsevec(arg[0]), *arg[1] ? parsevec(arg[1]) : vec(1, 1, 1));
        else if(matchstring(cmd, len, "invert")) texinvert(d);
        else if(matchstring(cmd, len, "invertchan")) texinvert(d, atoi(arg[0]));
        else if(matchstring(cmd, len, "normal"))
        {
            int emphasis = atoi(arg[0]);
            texnormal(d, emphasis > 0 ? emphasis : 3);
        }
        else if(matchstring(cmd, len, "dup")) texdup(d, atoi(arg[0]), atoi(arg[1]));
        else if(matchstring(cmd, len, "offset")) texoffset(d, atoi(arg[0]), atoi(arg[1]));
        else if(matchstring(cmd, len, "rotate")) texrotate(d, atoi(arg[0]), textype);
        else if(matchstring(cmd, len, "reorient")) texreorient(d, atoi(arg[0])>0, atoi(arg[1])>0, atoi(arg[2])>0, textype);
        else if(matchstring(cmd, len, "crop")) texcrop(d, atoi(arg[0]), atoi(arg[1]), *arg[2] ? atoi(arg[2]) : -1, *arg[3] ? atoi(arg[3]) : -1);
        else if(matchstring(cmd, len, "region")) // crop given in texture coordinates, for when the size isn't known up front
        {
            int x, y, w, h;
            regionarea(arg, d.w, d.h, x, y, w, h);
            texcrop(d, x, y, w, h);
        }
        else if(matchstring(cmd, len, "scale"))
        {
            int w, h;
            if(scalearea(arg, d.w, d.h, w, h)) scaleimage(d, w, h);
        }
        else if(matchstring(cmd, len, "mix")) texmix(d, *arg[0] ? atoi(arg[0]) : -1, *arg[1] ? atoi(arg[1]) : -1, *arg[2] ? atoi(arg[2]) : -1, *arg[3] ? atoi(arg[3]) : -1);
        else if(matchstring(cmd, len, "grey") || matchstring(cmd, len, "gray")) texgrey(d);
        else if(matchstring(cmd, len, "blur"))
        {
            int emphasis = atoi(arg[0]), repeat = atoi(arg[1]);
            texblur(d, emphasis > 0 ? clamp(emphasis, 1, 2) : 1, repeat > 0 ? min(repeat, TEXCMD_MAXBLUR) : 1);
        }
        else if(matchstring(cmd, len, "outline"))
        {
            int supersample = atoi(arg[0]), radius = atoi(arg[1]);
            texoutline(d, supersample > 0 ? clamp(supersample, 1, 32) : 1, radius > 0 ? min(radius, TEXCMD_MAXOUTLINE) : 1);
        }
        else if(matchstring(cmd, len, "premul")) texpremul(d);
        else if(matchstring(cmd, len, "agrad")) texagrad(d, atof(arg[0]), atof(arg[1]), atof(arg[2]), atof(arg[3]));
        else if(matchstring(cmd, len, "blend"))
        {
            ImageData src, mask;
            string srcname, maskname;
            COPYTEXARG(srcname, arg[0]);
            COPYTEXARG(maskname, arg[1]);
            if(srcname[0] && blendimage(src, srcname, blends) && (!maskname[0] || blendimage(mask, maskname, blends)))
                texblend(d, src, maskname[0] ? mask : src);
        }
        else if(matchstring(cmd, len, "thumbnail"))
        {
            int w, h;
            if(thumbnailarea(arg, d.w, d.h, w, h)) scaleimage(d, w, h);
        }
        else if(matchstring(cmd, len, "compress"))
        {
            int scale = atoi(arg[0]);
            if(scale <= 0) scale = vars.compressscale;
            if(compress) *compress = scale;
        }
        else if(matchstring(cmd, len, "nocompress"))
        {
            if(compress) *compress = -1;
        }
        else if(matchstring(cmd, len, "anim"))
        {
            if(anim) animarea(arg, d.w, d.h, *anim);
        }
        else if(matchstring(cmd, len, "rgba")) forcergbaimage(d);
        else if(matchstring(cmd, len, "remalpha")) removealpha(d);
        else if(matchstring(cmd, len, "mirror"))
        {
            if(tclamp) *tclamp |= 0x300;
        }
        else if(matchstring(cmd, len, "noswizzle"))
        {
            if(tclamp) *tclamp |= 0x10000;
        }
        else if(matchstring(cmd, len, "nofilter"))
        {
            if(tclamp) *tclamp |= 0x8000;
        }
    }

    if((anim && anim->count ? max(anim->w, anim->h) : max(d.w, d.h)) > (1<<12))
    {
        d.cleanup();
        formatstring(error, "Texture size exceeded %dx%d: %s", 1<<12, 1<<12, file);
        return false;
    }

    return true;
}

// what the commands in front of an image's name make of its average colour, leaving out those that only move, resize or blend it
void commandcolour(bvec4 &colour, const char *cmds)
{
    static const char * const colouring[] = { "mad", "colorify", "colourify", "colormask", "colourmask", "invert", "invertchan", "dup", "mix", "grey", "gray", "premul", "rgba", "remalpha" };
    ImageData d(1, 1, colour.a < 255 ? 4 : 3);
    loopk(d.bpp) d.data[k] = colour[k];
    stringz(error);
    while(cmds)
    {
        const char *start = cmds;
        PARSETEXCOMMANDS(cmds);
        if(matchstring(cmd, len, "normal")) // made from the image's shape, so flat on average
        {
            colour = bvec4(128, 128, 255, 255);
            ImageData flat(1, 1, 3);
            loopk(3) flat.data[k] = colour[k];
            d.replace(flat);
            continue;
        }
        loopi(sizeof(colouring)/sizeof(colouring[0])) if(strlen(colouring[i]) == len && !strncmp(cmd, colouring[i], len))
        {
            string one;
            copystring(one, start, min(size_t(end - start) + 2, sizeof(one)));
            imagecommands(d, one, "", TEX_DIFFUSE, texcmdvars(), NULL, error, NULL, NULL, NULL);
            break;
        }
    }
    averagecolour(d, colour);
}

// whether an image is a DDS file, which only texturedata loads
static bool ddsname(const char *file)
{
    int len = strlen(file);
    return len >= 4 && !strcasecmp(file + len - 4, ".dds");
}

static bool texturedata(ImageData &d, const char *tname, int textype, bool msg, int *compress, int *tclamp, TextureAnim *anim)
{
    const char *cmds = NULL, *file = tname;
    if(tname && tname[0]=='<')
    {
        cmds = tname;
        file = strrchr(tname, '>');
        if(!file) file = NULL;
        else file++;
    }

    if(!file && !cmds) { if(msg) conoutf(colourred, "Could not load null texture"); return false; }

    for(const char *pcmds = cmds; pcmds;)
    {
        PARSETEXCOMMANDS(pcmds);
        if(matchstring(cmd, len, "stub")) return canloadsurface(file);
    }

    if(!file) { if(msg) conoutf(colourred, "Could not load texture: %s", tname); return false; }

    loadtimer timer(LOADTIME_IMAGE, file);
    if(msg && assetsloading.scopes) progress(loadprogress, "Loading texture: %s", file);

    // one that's gone can be redirected to another kind of image, which loadsurface follows
    if(ddsname(file) && loaddds(file, d)) { if(compress) *compress = compressscale; }
    else
    {
        SDL_Surface *s = loadsurface(file);
        if(!s) { if(texturefailed(file, msg)) conoutf(colourred, "Could not load texture: %s", file); return false; }
        stringz(error);
        if(!wrapimage(d, s, file, error)) { conoutf(colourred, "%s", error); return false; }
        if(imagecolourwarn)
        {
            imagefile f(file);
            if(f.find())
            {
                f.average(d);
                f.checkcolour();
            }
        }
    }

    stringz(error);
    if(!imagecommands(d, cmds, file, textype, texcmdvars(), NULL, error, compress, tclamp, anim))
    {
        conoutf(colourred, "%s", error);
        return false;
    }
    return true;
}

// loads an image through the texture commands into memory, without making a texture of it
bool loadimagedata(const char *name, ImageData &d)
{
    return texturedata(d, name, TEX_DIFFUSE, false) && d.data && texformat(d.bpp);
}

// uploads image data to a texture, making one if there isn't one yet
void uploadimagedata(GLuint &id, ImageData &d, int tclamp)
{
    if(!d.data) return;
    if(!id) glGenTextures(1, &id);
    GLenum format = texformat(d.bpp);
    createtexture(id, d.w, d.h, d.data, tclamp, 1, format, GL_TEXTURE_2D, d.w, d.h, d.pitch, false, format);
}

static const char *const textureexts[] = { "", ".png", ".tga", ".jpg", ".bmp" }; // as loadsurface probes them

#define IMAGEHEADERMAX 1024 // most parts of a JPEG looked through for its size, as a damaged one can seem to have millions

// where images were found and what their headers said. Both read from the disk, which can take tens of milliseconds to wake if
// it saves power, so what a match can ask for is found while loading and asking for it again never waits for the disk
struct imageplace
{
    char *path;
    int w, h, bpp;
    bool read, sized; // whether the header has been, and gave a size
};

static struct imageplaces
{
    hashtable<const char *, imageplace> places;
    int sources, listed; // filesources when these were found, and when those the packs list were
    int gen; // changes when what a worker finds may be out of date

    imageplaces() : sources(-1), listed(-1), gen(0) {}

    void clear()
    {
        enumeratekt(places, const char *, name, imageplace, p, { delete[] name; delete[] p.path; });
        places.clear();
        gen++;
        sources = filesources;
        listed = -1;
    }

    imageplace *find(const char *name)
    {
        if(sources != filesources) clear();
        return places.access(copypath(name));
    }

    imageplace *add(const char *name, const char *path)
    {
        if(find(name)) return NULL;
        imageplace &p = places[newstring(copypath(name))];
        p.path = newstring(path);
        p.w = p.h = p.bpp = 0;
        p.read = p.sized = false;
        return &p;
    }

    // for one that turned out not to be there or may have changed, which the next to ask for it looks for again
    void forget(const char *name)
    {
        gen++;
        imageplace *p = find(name);
        if(!p) return;
        DELETEA(p->path);
        p->read = false;
    }

    // for one that's about to be written, which can be asked for with its extension or without
    void forgetfile(const char *file)
    {
        forget(file);
        const char *dot = strrchr(file, '.');
        if(!dot) return;
        string name;
        copystring(name, file, min(int(dot - file) + 1, int(MAXSTRLEN)));
        forget(name);
    }
} imageplaces;

// finds the images any menu or match can show, so that none are looked for in the middle of one
void findimages()
{
    if(imageplaces.sources == filesources && imageplaces.listed == filesources) return;
    vector<char *> names;
    listedimages("textures", names);
    listedimages("mixers", names);
    listedimages("skyboxes", names);
    vector<char *> maps; // which have no list, and menus show the pictures of
    listfiles("maps", "png", maps, LIST_FILES);
    loopv(maps) names.add(newstring(tempformatstring("maps/%s", maps[i])));
    maps.deletearrays();
    loopv(names)
    {
        imagefile f(names[i]);
        int w, h, bpp;
        if(f.find()) f.getsize(w, h, bpp);
    }
    names.deletearrays();
    imageplaces.listed = filesources;
}

// looks where loadsurface does, for the first one that's there
bool imagefile::find()
{
    imageplace *known = imagecolourwarn ? NULL : imageplaces.find(name);
    if(known && known->path)
    {
        path = newstring(known->path);
        return true;
    }
    int passes = redirectpasses();
    loopj(passes) loopi(sizeof(textureexts)/sizeof(textureexts[0]))
    {
        defformatstring(file, "%s%s", name, textureexts[i]);
        if(!assetfile::find(file, j, passes)) continue;
        if(zipped)
        {
            const char *dot = strrchr(strcmp(zipped, file) ? zipped : name, '.');
            if(dot) ext = newstring(dot+1);
        }
        if(imagecolourwarn && !j) listed = newstring(::path(file));
        if(known) known->path = path ? newstring(path) : NULL;
        else if(path) imageplaces.add(name, path); // those in a zip archive have been read whole by now
        return true;
    }
    return false;
}

bool imagefile::load(ImageData &d, string &error)
{
    SDL_Surface *s = NULL;
    if(path) s = IMG_Load(path);
    else if(buf)
    {
        SDL_RWops *f = open();
        if(f) s = IMG_LoadTyped_RW(f, 1, ext);
    }
    s = fixsurfaceformat(s);
    if(!s)
    {
        formatstring(error, "Could not load texture: %s", name);
        return false;
    }
    if(!wrapimage(d, s, name, error)) return false;
    average(d);
    return true;
}

// whether a PNG has transparency besides an alpha channel, which is listed before its pixels
static bool pngtransparent(SDL_RWops *f)
{
    Sint64 pos = 8;
    loopi(IMAGEHEADERMAX)
    {
        uchar b[8];
        if(SDL_RWseek(f, pos, RW_SEEK_SET) < 0 || SDL_RWread(f, b, 1, sizeof(b)) != sizeof(b) || !memcmp(&b[4], "IDAT", 4)) return false;
        if(!memcmp(&b[4], "tRNS", 4)) return true;
        pos += 12 + ((Sint64(b[0])<<24)|(b[1]<<16)|(b[2]<<8)|b[3]);
    }
    return false;
}

// the size in an image's header, which a worker can read too, false if it isn't a kind this knows, and the channels it will load with, or 0 if it doesn't say
static bool readsize(const imagefile &image, int &w, int &h, int &bpp)
{
    SDL_RWops *f = image.open();
    if(!f) return false;
    static const uchar png[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    uchar b[26];
    w = h = bpp = 0;
    if(SDL_RWread(f, b, 1, sizeof(b)) == sizeof(b))
    {
        const char *file = image.path ? image.path : image.zipped, *dot = strrchr(file, '.');
        if(!memcmp(b, png, sizeof(png)))
        {
            w = (b[16]<<24)|(b[17]<<16)|(b[18]<<8)|b[19];
            h = (b[20]<<24)|(b[21]<<16)|(b[22]<<8)|b[23];
            int depth = b[24], type = b[25];
            if(type == 4 || type == 6) bpp = 4;
            else
            {
                bool transparent = pngtransparent(f);
                if(type == 3 || type == 2) bpp = transparent ? 4 : 3;
                else if(!type) bpp = transparent ? 4 : (depth >= 8 ? 1 : 0);
            }
        }
        else if(b[0] == 0xFF && b[1] == 0xD8)
        {
            // a list of segments, one of which starts the frame
            Sint64 pos = 2;
            loopi(IMAGEHEADERMAX)
            {
                if(SDL_RWseek(f, pos, RW_SEEK_SET) < 0 || SDL_RWread(f, b, 1, 10) != 10 || b[0] != 0xFF) break;
                if(b[1] == 0xFF) { pos++; continue; } // padding
                if(b[1] >= 0xC0 && b[1] <= 0xCF && b[1] != 0xC4 && b[1] != 0xC8 && b[1] != 0xCC)
                {
                    h = (b[5]<<8)|b[6];
                    w = (b[7]<<8)|b[8];
                    if(b[9] == 3) bpp = 3;
                    break;
                }
                int size = (b[2]<<8)|b[3];
                if(size < 2 || b[1] == 0xD9 || b[1] == 0xDA) break;
                pos += 2 + size;
            }
        }
        else if(b[0] == 'B' && b[1] == 'M')
        {
            if(b[14] == 12) // the oldest kind
            {
                w = b[18]|(b[19]<<8);
                h = b[20]|(b[21]<<8);
            }
            else
            {
                w = b[18]|(b[19]<<8)|(b[20]<<16)|(b[21]<<24);
                h = b[22]|(b[23]<<8)|(b[24]<<16)|(b[25]<<24);
                if(h < 0 && h > INT_MIN) h = -h; // stored from the top down
            }
        }
        else if(dot && !strcasecmp(dot, ".tga")) // has nothing to know it by
        {
            w = b[12]|(b[13]<<8);
            h = b[14]|(b[15]<<8);
        }
    }
    SDL_RWclose(f);
    return w > 0 && h > 0 && max(w, h) <= (1<<12);
}

bool imagefile::getsize(int &w, int &h, int &bpp) const
{
    calltimer timer("reading the header");
    imageplace *known = path ? imageplaces.find(name) : NULL;
    if(!known || !known->path || strcmp(known->path, path)) return readsize(*this, w, h, bpp);
    if(!known->read)
    {
        known->sized = readsize(*this, known->w, known->h, known->bpp);
        known->read = true;
    }
    w = known->w;
    h = known->h;
    bpp = known->bpp;
    return known->sized;
}

// has a worker find images, and read their headers, as the disk can hold up whoever does

static hashset<char *> imagelooks; // the names being looked for

struct imagelook : assetjob
{
    struct image
    {
        char *name, *path;
        vector<char *> paths; // where it can be, in the order imagefile::find() looks
        int w, h, bpp;
        bool sized;

        image(const char *name) : name(newstring(name)), path(NULL), w(0), h(0), bpp(0), sized(false) {}
        ~image() { delete[] name; delete[] path; paths.deletearrays(); }
    };

    vector<image *> images;
    int gen;

    imagelook() : gen(imageplaces.gen) {}
    ~imagelook() { images.deletecontents(); }

    void run()
    {
        loopv(images)
        {
            image &m = *images[i];
            loopvj(m.paths)
            {
                if(cancelled()) return;
                SDL_RWops *f = SDL_RWFromFile(m.paths[j], "rb");
                if(!f) continue;
                uchar first; // a folder can be opened, but not read
                bool readable = SDL_RWread(f, &first, 1, 1) == 1;
                SDL_RWclose(f);
                if(!readable) continue;
                m.path = newstring(m.paths[j]);
                imagefile file(m.name);
                file.path = newstring(m.path);
                m.sized = readsize(file, m.w, m.h, m.bpp);
                break;
            }
        }
    }

    void ended()
    {
        assetsloading.ended(JOB_MODEL);
        loopv(images) if(char **key = imagelooks.access(images[i]->name))
        {
            char *old = *key;
            imagelooks.remove(images[i]->name);
            delete[] old;
        }
    }

    void dropped() { ended(); }

    bool apply()
    {
        ended();
        if(gen != imageplaces.gen || imageplaces.sources != filesources) return true; // whoever needs them looks for them then
        loopv(images)
        {
            image &m = *images[i];
            if(!m.path) continue;
            imageplace *p = imageplaces.add(m.name, m.path);
            if(!p) continue;
            p->w = m.w;
            p->h = m.h;
            p->bpp = m.bpp;
            p->sized = m.sized;
            p->read = true;
        }
        return true;
    }
};

bool lookingforimage(const char *name) { return imagelooks.access(name) != NULL; }

// has them looked for if they aren't known yet, and lists those to wait for by their file
void lookforimages(const vector<char *> &names, vector<char *> &waiting)
{
    if(assetsync || imagecolourwarn) return;
    imagelook *job = NULL;
    loopv(names)
    {
        const char *name = names[i], *cmds = strrchr(name, '>');
        if(compositename(name)) continue;
        string file;
        copystring(file, copypath(cmds ? cmds+1 : name));
        if(!file[0] || ddsname(file) || !sandboxpath(file) || imageplaces.find(file)) continue;
        if(!imagelooks.access(file))
        {
            bool zipped = false; // which only the main thread can read
            loopj(sizeof(textureexts)/sizeof(textureexts[0])) if(findzipfile(tempformatstring("%s%s", file, textureexts[j]))) zipped = true;
            if(zipped) continue;
            if(!job) job = new imagelook;
            imagelook::image *m = job->images.add(new imagelook::image(file));
            loopj(sizeof(textureexts)/sizeof(textureexts[0])) filepaths(tempformatstring("%s%s", file, textureexts[j]), m->paths);
            imagelooks.add(newstring(file));
        }
        waiting.add(newstring(file));
    }
    if(!job) return;
    assetsloading.started(JOB_MODEL);
    assetjobs.submit(job, JOB_MODEL, REQUEST_NEEDED);
}

static void collapsespec(ImageData &s);
static void mergespec(ImageData &c, ImageData &s);
static void mergedepth(ImageData &c, ImageData &z);
static void mergealpha(ImageData &c, ImageData &s);

// everything needed to load the image of a texture, which can be two combined for a slot
struct texload
{
    char *name, *combine; // with their commands
    int type, combinetype;
    bool slot, premul, wantmask, hidden; // hidden shows nothing until it's there, rather than its colour
    bvec4 colours[2]; // the average of each image
    bool coloured[2];
    imagefile *file, *combinefile;
    vector<imagefile *> blends;
    texcmdvars vars;
    teximage image;
    uchar *alphamask;

    texload(const char *name, int tclamp, bool mipit, bool canreduce, int kind = TEXKIND_OTHER) : name(newstring(name)), combine(NULL), type(TEX_DIFFUSE), combinetype(-1), slot(false), premul(false), wantmask(false), hidden(false),
        file(NULL), combinefile(NULL), image(tclamp, mipit, canreduce), alphamask(NULL) { image.kind = kind; loopi(2) { colours[i] = bvec4(128, 128, 128, 255); coloured[i] = false; } }
    ~texload()
    {
        delete[] name;
        delete[] combine;
        delete file;
        delete combinefile;
        blends.deletecontents();
        delete[] alphamask;
    }

    void setslot(int ntype, bool npremul, const char *ncombine, int ncombinetype)
    {
        slot = true;
        type = ntype;
        premul = npremul;
        // others ignore what was combined with them
        if(ncombine && (type == TEX_GLOW || type == TEX_DIFFUSE || type == TEX_NORMAL)) combine = newstring(ncombine);
        combinetype = ncombinetype;
    }

    bool find();
    bool decode(string &error);
    bool loadnow(bool msg);
    bool getsize(int &w, int &h, int &bpp, size_t &pixels) const;
    void findcolours();
    void forget() const;
    bvec4 colour() const;
    void checkcolours()
    {
        if(file) file->checkcolour();
        if(combinefile) combinefile->checkcolour();
        loopv(blends) blends[i]->checkcolour();
    }

private:
    texload(const texload &);
    texload &operator=(const texload &);

    static const char *splitname(const char *name, const char *&cmds);
    imagefile *findimage(const char *name);
    void process(ImageData &cs);
};

const char *texload::splitname(const char *name, const char *&cmds)
{
    cmds = NULL;
    if(name[0] != '<') return name;
    cmds = name;
    const char *file = strrchr(name, '>');
    return file ? file+1 : NULL;
}

// the file of an image, or NULL if it's missing or has to be loaded by texturedata
imagefile *texload::findimage(const char *name)
{
    const char *cmds, *file = splitname(name, cmds);
    if(!file || !*file) return NULL;
    if(ddsname(file)) return NULL;
    while(cmds)
    {
        PARSETEXCOMMANDS(cmds);
        if(matchstring(cmd, len, "stub")) return NULL;
        if(!matchstring(cmd, len, "blend")) continue;
        loopi(2)
        {
            string bname;
            COPYTEXARG(bname, arg[i]);
            if(!bname[0]) continue;
            if(ddsname(bname)) return NULL;
            imagefile *b = new imagefile(bname);
            if(b->find()) blends.add(b);
            else delete b; // not blended then, as when it's loaded here
        }
    }
    imagefile *f = new imagefile(file);
    if(f->find()) return f;
    delete f;
    return NULL;
}

// finds the files for a worker, false if this can't be left to one
bool texload::find()
{
    file = findimage(name);
    if(!file) return false;
    if(combine && !(combinefile = findimage(combine))) return false;
    return true;
}

// has the files looked for again by the next that needs them
void texload::forget() const
{
    if(file) imageplaces.forget(file->name);
    if(combinefile) imageplaces.forget(combinefile->name);
    loopv(blends) imageplaces.forget(blends[i]->name);
}

// the size the image will be, and how many pixels it's made from, false if that isn't known without loading it
bool texload::getsize(int &w, int &h, int &bpp, size_t &pixels) const
{
    if(!file || !file->getsize(w, h, bpp)) return false;
    pixels = size_t(w)*h;
    const char *cmds;
    splitname(name, cmds);
    commandsize(cmds, w, h, bpp);
    return true;
}

static uchar *makealphamask(ImageData &s)
{
    uchar *mask = new uchar[s.h * ((s.w+7)/8)], *srcrow = s.data, *dst = mask-1;
    loop(y, s.h)
    {
        uchar *src = srcrow+s.bpp-1;
        loop(x, s.w)
        {
            int offset = x%8;
            if(!offset) *++dst = 0;
            if(*src) *dst |= 1<<offset;
            src += s.bpp;
        }
        srcrow += s.pitch;
    }
    return mask;
}

// a stand-in for the image while it loads: its listed colour, or something neutral
void texload::findcolours()
{
    if(coloured[0] || compositename(name)) return;
    coloured[0] = findimagecolour(name, colours[0]);
    if(!coloured[0])
    {
        if(image.kind == TEXKIND_NORMAL) colours[0] = bvec4(128, 128, 255, 255);
        else if(image.kind == TEXKIND_DATA) colours[0] = bvec4(0, 0, 0, 0); // no shine, no glow and nothing mixed in
        else if(type == TEX_GLOW) colours[0] = bvec4(0, 0, 0, 255);
        else colours[0] = bvec4(128, 128, 128, 255);
    }
    if(!combine) return;
    coloured[1] = findimagecolour(combine, colours[1]);
    if(!coloured[1])
    {
        uchar c = combinetype == TEX_SPEC ? 0 : (combinetype == TEX_ALPHA ? 255 : 128);
        colours[1] = bvec4(c, c, c, 255);
    }
}

// what process() makes of the colours
bvec4 texload::colour() const
{
    bvec4 c = colours[0];
    if(!slot) return c;
    int grey = (int(c.r) + int(c.g) + int(c.b))/3;
    if(type == TEX_SPEC) return bvec4(grey, grey, grey, 255);
    if(combine)
    {
        const bvec4 &o = colours[1];
        if(combinetype == TEX_DEPTH) c.a = o.r;
        else if(combinetype == TEX_ALPHA && o.a < 255) c.a = o.a;
        else c.a = (int(o.r) + int(o.g) + int(o.b))/3;
    }
    if(premul) loopk(3) c[k] = (int(c[k])*int(c.a))/255;
    return c;
}

void texload::process(ImageData &cs)
{
    ImageData &ts = image.s;
    if(slot) // for blankgeom, which shows it after it has loaded too
    {
        if(!coloured[0]) coloured[0] = averagecolour(ts, colours[0]);
        if(!coloured[1] && cs.data) coloured[1] = averagecolour(cs, colours[1]);
    }
    if(slot && ts.data)
    {
        switch(type)
        {
            case TEX_SPEC:
                if(ts.bpp > 1) collapsespec(ts);
                break;
            case TEX_GLOW:
            case TEX_DIFFUSE:
            case TEX_NORMAL:
                if(cs.data)
                {
                    if(cs.w!=ts.w || cs.h!=ts.h) scaleimage(cs, ts.w, ts.h);
                    switch(combinetype)
                    {
                        case TEX_SPEC: mergespec(ts, cs); break;
                        case TEX_DEPTH: mergedepth(ts, cs); break;
                        case TEX_ALPHA: mergealpha(ts, cs); break;
                    }
                }
                if(ts.bpp < 3) swizzleimage(ts);
                break;
        }
        if(premul) texpremul(ts);
    }
    if(wantmask && !image.animated() && ts.data && alphaformat(texformat(ts.bpp))) alphamask = makealphamask(ts);
    image.build();
}

// the worker's half, once the files are found
bool texload::decode(string &error)
{
    const char *cmds;
    splitname(name, cmds);
    if(!file->load(image.s, error) || !imagecommands(image.s, cmds, file->name, type, vars, &blends, error, &image.compress, &image.tclamp, &image.anim)) return false;
    ImageData cs;
    if(combinefile)
    {
        splitname(combine, cmds);
        if(!combinefile->load(cs, error) || !imagecommands(cs, cmds, combinefile->name, combinetype, vars, &blends, error, NULL, NULL, NULL)) return false;
    }
    process(cs);
    if(image.packing.mode) image.s.cleanup(); // its levels were made from it and are all that's left to use
    return true;
}

// all of it on the main thread
bool texload::loadnow(bool msg)
{
    image.s.cleanup();
    image.compress = 0;
    image.anim = TextureAnim();
    if(!texturedata(image.s, name, type, msg, &image.compress, &image.tclamp, &image.anim)) return false;
    ImageData cs;
    if(combine && image.s.data) texturedata(cs, combine, combinetype);
    loadtimer timer(LOADTIME_IMAGE, name);
    process(cs);
    return true;
}

// textures loading in the background

bool texturequeue::on = false;
int texturequeue::denied = 0;

uint pendingtexture = 0; // the job of the last texture that was wanted before it was there

// goes back to the lowered version of a texture when the whole of it can't be had after all, false if it had none
static bool keepblurry(Texture *t)
{
    if(!t->blurry) return false;
    loopv(t->frames) if(t->frames[i]) glDeleteTextures(1, &t->frames[i]);
    t->frames.setsize(0);
    t->frames.add(t->blurry);
    t->id = t->blurry;
    t->blurry = 0;
    return true;
}

struct texjob : assetjob
{
    Texture *t;
    texload *load;
    texupload upload;
    bool msg, started;

    texjob(Texture *t, texload *load, bool msg) : t(t), load(load), msg(msg), started(false) {}
    ~texjob() { delete load; }

    void run()
    {
        if(!load->decode(error) && !error[0]) copystring(error, "failed");
        if(!error[0]) bytes = load->image.size();
    }

    void ended()
    {
        t->loading = 0;
        if(t->needed) assetsloading.needed--;
        if(t->mapped) assetsloading.map--;
        t->needed = t->mapped = false;
        assetsloading.ended(JOB_TEXTURE);
    }

    void dropped()
    {
        ended();
        if(keepblurry(t)) return;
        t->id = 0; // it was showing its placeholder's
        if(started) t->cleanup();
        t->freed = true; // so it's loaded if anything still wants it
    }

    bool apply()
    {
        assetowner owner(t->owner);
        assetphase phase(t->phase, false);
        if(!started)
        {
            load->checkcolours();
            // there may be another file it can come from, which also says what's wrong
            bool play = !assetsloading.scopes; // which has no loading screen to say it on
            if(error[0]) load->forget();
            if(error[0] && !load->loadnow(msg && !play))
            {
                if(msg && play) conoutf(colourred, "%s", error);
                ended();
                t->failed = assetworld;
                if(keepblurry(t)) return true;
                t->id = 0;
                t->freed = true;
                return true;
            }
            started = true;
            if(load->slot)
            {
                t->colour = load->colour();
                t->coloured = load->coloured[0];
            }
            t->tclamp = load->image.tclamp;
            if(t->tclamp&0x300) t->type |= Texture::MIRROR;
            startteximage(t, load->image);
            if(!t->alphamask) swap(t->alphamask, load->alphamask);
        }
        loadtimer timer(LOADTIME_UPLOAD, t->name);
        if(!uploadteximage(t, load->image, upload, TEXUPLOADSTEP)) return false;
        bool sharpening = t->blurry != 0;
        finishteximage(t, load->image.detail); // only now that it has everything does it stop showing its placeholder
        t->shown = assetsloading.scopes || sharpening ? 0 : max(int(getclockticks()), 1);
        const char *cmds = strrchr(load->name, '>');
        assetsloading.loaded("texture", cmds ? cmds+1 : load->name);
        ended();
        return true;
    }
};

#define TEXJOBSIZE (size_t(1)<<24) // of an image whose size isn't known yet
#define SKINBPP 3 // taken for a skin whose header doesn't say, as few have alpha then; its shader is chosen again if it does

// textures of one pixel shown in place of those still loading, by their colour
static hashtable<GLuint, GLuint> colourtextures;

static GLuint colourtexture(const bvec4 &colour)
{
    GLuint *found = colourtextures.access(colour.mask);
    if(found) return *found;
    texturestate state;
    assetowner owner(ASSET_OTHER);
    GLuint id = 0;
    glGenTextures(1, &id);
    createtexture(id, 1, 1, colour.v, 0, 0, GL_RGBA, GL_TEXTURE_2D, 1, 1, 4);
    return colourtextures[colour.mask] = id;
}

// only while no texture is loading
void clearcolourtextures()
{
    enumerate(colourtextures, GLuint, id, glDeleteTextures(1, &id));
    colourtextures.clear();
}

// for one that isn't listed and that a slot didn't load, or a composite, from its smallest level
static void readcolour(Texture *t)
{
    t->coloured = true; // even if it can't be, as this is asked for every frame
    texturestate state;
    glBindTexture(GL_TEXTURE_2D, t->id);
    for(int level = 0, size = max(t->w, t->h); size > 0; level++, size /= 2)
    {
        GLint w = 0, h = 0;
        glGetTexLevelParameteriv(GL_TEXTURE_2D, level, GL_TEXTURE_WIDTH, &w);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, level, GL_TEXTURE_HEIGHT, &h);
        if(w != 1 || h != 1) continue;
        uchar c[4];
        glGetTexImage(GL_TEXTURE_2D, level, GL_RGBA, GL_UNSIGNED_BYTE, c);
        // reading doesn't follow the swizzle of one with fewer channels
        if(t->bpp < 3) t->colour = bvec4(c[0], c[0], c[0], t->bpp == 2 ? c[1] : 255);
        else t->colour = bvec4(c[0], c[1], c[2], c[3]);
        return;
    }
}

// the average colour of a slot's texture, whether it has loaded or not
GLuint slotcolour(Texture *t)
{
    if(t && t != notexture && !t->coloured && !t->loading && !t->freed && t->id && t->rendered) readcolour(t);
    return colourtexture(t && t != notexture ? t->colour : bvec4(128, 128, 128, 255));
}

// what's known of a model's skin from its header, which its shader is chosen by, so that doesn't have to wait for it
static void sizetexture(Texture *t, int w, int h, int bpp)
{
    t->w = t->xs = w;
    t->h = t->ys = h;
    if(t->owner != ASSET_SKIN || t->bpp || !bpp) return;
    t->bpp = bpp;
    if(alphaformat(texformat(bpp))) t->type |= Texture::ALPHA;
    else t->type &= ~Texture::ALPHA;
}

// leaves loading a texture to the workers, which takes over load; until it's there it shows its placeholder, at its own size so
// that what's laid out from it doesn't have to wait
static void queuetexture(Texture *t, texload *load, bool msg)
{
    t->wanted = assetworld;
    t->freed = false;
    t->failed = 0;
    int w = 0, h = 0, bpp = 0;
    size_t pixels = 0;
    bool sized = load->getsize(w, h, bpp, pixels);
    if(sized && !bpp && t->owner == ASSET_SKIN) bpp = SKINBPP;
    texjob *job = new texjob(t, load, msg);
    job->bytes = sized ? pixels*4*7/3 : TEXJOBSIZE; // as it's decoded, and its levels
    if(sized && !t->blurry) sizetexture(t, w, h, bpp);
    load->findcolours();
    if(!t->coloured) t->colour = load->colour();
    t->guessed = load->hidden || !load->coloured[0];
    bvec4 colour = load->hidden ? bvec4(0, 0, 0, 0) : t->colour;
    if(t->owner == ASSET_SKIN && t->kind != TEXKIND_DATA && t->kind != TEXKIND_NORMAL) colour.a = 255; // an alpha test would leave out all of the model
    t->id = t->blurry ? t->blurry : colourtexture(colour);
    t->shown = 0;
    t->priority = load->hidden && t->owner != ASSET_SLOT ? (assetsloading.scopes ? REQUEST_HUD : REQUEST_ICON) : REQUEST_MAP; // icons are empty until then
    assetsloading.started(JOB_TEXTURE);
    t->loading = assetjobs.submit(job, JOB_TEXTURE, t->priority);
    if(!sized) finishtexture(t);
}

// leaves a model's skin until something draws or asks for it, false if its header doesn't give its size
static bool deferskin(const char *name, texload *load, int tclamp, bool mipit, bool gc, int kind, Texture *&t)
{
    int w = 0, h = 0, bpp = 0;
    size_t pixels = 0;
    if(!load->getsize(w, h, bpp, pixels)) return false;
    if(!bpp) bpp = SKINBPP;
    t = addtexture(name);
    setuptexture(t, tclamp, mipit, false, false, gc, kind);
    sizetexture(t, w, h, bpp);
    t->freed = true;
    return true;
}

void prioritizetexture(Texture *t, int priority)
{
    if(!t->loading || t->needed || t->priority == priority) return;
    t->priority = priority;
    assetjobs.setpriority(t->loading, priority);
}

VAR(IDF_PERSIST, texturerequesttime, 1, 1, 100); // time each frame may spend finding the files of textures that aren't on screen yet

// what of this frame's budget has gone, and whether something was left for a later one
static struct requestbudget
{
    Uint64 ticks;
    bool spent;
} budget = { 0, false };

// true if some of what was asked for since the last frame was put off
bool resetrequests()
{
    bool spent = budget.spent;
    budget.ticks = 0;
    budget.spent = false;
    return spent;
}

// asks for a texture before it's drawn, true once there's nothing more to wait for
bool requesttexture(Texture *t, int priority)
{
    if(!t || t == notexture) return true;
    if(priority > REQUEST_MAP && priority < REQUEST_SEEN) t->asked = getclockticks();
    if(!texturequeue::allowed()) return true;
    if(t->freed)
    {
        bool limited = priority < REQUEST_SEEN && !assetsloading.scopes;
        if(limited && budget.ticks*1000 >= SDL_GetPerformanceFrequency()*texturerequesttime)
        {
            budget.spent = true;
            return false;
        }
        Uint64 start = SDL_GetPerformanceCounter();
        bool wanted = wanttexture(t);
        if(limited) budget.ticks += SDL_GetPerformanceCounter() - start;
        if(!wanted) return true;
    }
    if(!t->loading) return true;
    if(t->priority < priority) prioritizetexture(t, priority);
    return false;
}

// has the load under way wait for a texture, where a placeholder won't do
void needtexture(Texture *t)
{
    if(!assetsloading.scopes || !t || t == notexture) return;
    texturequeue queue;
    if((t->freed && !wanttexture(t)) || !t->loading || t->needed) return;
    prioritizetexture(t, REQUEST_NEEDED);
    t->needed = true;
    assetsloading.needed++;
}

// notes that a texture is the map's, so the pictures kept of the map are drawn again once it's there
void requestmaptexture(Texture *t)
{
    if(!t || !t->loading || t->mapped) return;
    t->mapped = true;
    assetsloading.map++;
    queuemapviews(t);
}

// for what can't use the placeholder meanwhile, such as choosing a shader by whether there's alpha
void finishtexture(Texture *t)
{
    if(!t->loading) return;
    texturestate state;
    loadtimer timer(LOADTIME_WAIT, t->name);
    assetjobs.finish(t->loading);
}

void canceltexture(Texture *t)
{
    if(t->loading) assetjobs.cancel(t->loading);
    if(t->masking) assetjobs.cancel(t->masking);
}

texturequeue::texturequeue(bool allow) : old(on), deny(!allow)
{
    if(deny) denied++;
    on = !denied && assetsloading.background();
}

texturewhole::texturewhole(bool want) : play(want && !assetsloading.scopes)
{
    if(!play) return; // a load already waits for what's drawn
    texturequeue::denied++;
    finishtextures();
}

texturewhole::~texturewhole()
{
    if(play) texturequeue::denied--;
}

bool texturequeue::allowed()
{
    if(on) return true;
    return !denied && !assetsync && !assetsloading.scopes && assetphase::current == ASSETPHASE_PLAY;
}


// asks for a texture that's about to be drawn, true if it isn't there yet and can be left out for now
bool texturepending(Texture *t)
{
    if(!t || (t->freed && !wanttexture(t)) || !t->loading) return false;
    if(!texturequeue::allowed())
    {
        finishtexture(t);
        return false;
    }
    if(drawtex != DRAWTEX_ENVMAP && drawtex != DRAWTEX_MINIMAP) // it's on screen, or as good as
    {
        int priority = t->owner == ASSET_SLOT || t->owner == ASSET_SKIN ? REQUEST_SEEN : REQUEST_ICON;
        if(t->priority < priority) prioritizetexture(t, priority);
    }
    if(t->blurry) return false; // which will do until then
    pendingtexture = t->loading;
    return true;
}

VAR(IDF_PERSIST, texturefadetime, 0, 150, 10000); // how long textures that arrive during play take to fade in

float arrivefade(int &arrived)
{
    if(arrived <= 0) return 1;
    int elapsed = int(getclockticks()) - arrived;
    if(elapsed >= 0 && elapsed < texturefadetime) return elapsed/float(texturefadetime);
    arrived = 0;
    return 1;
}

float texturefade(Texture *t) { return t ? arrivefade(t->shown) : 1.f; }

// whether a texture couldn't be loaded for this world, though the texture itself is there
bool texturebroken(Texture *t)
{
    return t->freed && t->failed == assetworld;
}

// has a worker load an image again for the alpha mask it was loaded without
struct maskjob : assetjob
{
    Texture *t;
    texload load;

    maskjob(Texture *t) : t(t), load(t->name, 0, false, false) {}

    void run()
    {
        const char *cmds = load.name[0] == '<' ? load.name : NULL;
        ImageData &s = load.image.s;
        if(load.file->load(s, error) && imagecommands(s, cmds, load.file->name, TEX_DIFFUSE, load.vars, &load.blends, error, NULL, NULL, &load.image.anim) &&
            !load.image.animated() && s.data && alphaformat(texformat(s.bpp))) load.alphamask = makealphamask(s);
        bytes = load.alphamask ? size_t(s.h)*((s.w+7)/8) : 0;
        if(s.w != t->xs || s.h != t->ys) DELETEA(load.alphamask);
        s.cleanup();
    }

    bool apply()
    {
        t->masking = 0;
        if(!t->alphamask) swap(t->alphamask, load.alphamask);
        if(!t->alphamask) t->maskless = true;
        return true;
    }

    void dropped() { t->masking = 0; }
};

static bool queuemask(Texture *t)
{
    maskjob *job = new maskjob(t);
    if(t->type&Texture::COMPOSITE || !job->load.find()) { delete job; return false; }
    job->bytes = size_t(t->xs)*t->ys*4;
    t->masking = assetjobs.submit(job, JOB_TEXTURE, REQUEST_SEEN);
    return true;
}

// which parts of an image can be seen through, or NULL if none can or it isn't known yet, when all of it counts as solid
uchar *loadalphamask(Texture *t)
{
    t->maskused = true;
    if(t->alphamask) return t->alphamask;
    if(t->maskless || (t->freed && !wanttexture(t))) return NULL;
    bool queue = texturequeue::allowed();
    if(queue && (t->loading || t->masking)) return NULL;
    finishtexture(t);
    if(t->masking) assetjobs.finish(t->masking);
    if(t->alphamask || t->maskless) return t->alphamask;
    if(!(t->type&Texture::ALPHA) || (queue && queuemask(t))) return NULL;
    ImageData s;
    if(texturedata(s, t->name, TEX_DIFFUSE, false) && s.data && s.w == t->xs && s.h == t->ys && alphaformat(texformat(s.bpp))) t->alphamask = makealphamask(s);
    else t->maskless = true;
    return t->alphamask;
}

// masks are made with any model skin that could need one, as loading the image again for it is slow, but few do
void freealphamasks()
{
    enumerate(textures, Texture, t, if(!t.maskused) DELETEA(t.alphamask));
}

Texture *textureloaded(const char *name)
{
    string tname;
    copystring(tname, name);
    path(tname);
    return textures.access(tname);
}

// the outline copy of an image, textures/<folders>/outline/<name>, a distance field with room around it for an outline, or NULL
Texture *outlinetexture(Texture *t)
{
    if(!t || t == notexture || !t->name) return NULL;
    const char *base = strrchr(t->name, '>'), *file = strrchr(base ? base : t->name, '/');
    if(!file) return NULL;
    string name;
    copystring(name, t->name, file + 2 - t->name);
    concatstring(name, "outline/");
    concatstring(name, file + 1);
    // most images have none, and looking for a file every frame would be slow, so each is only looked for once
    static hashtable<const char *, bool> found;
    bool *has = found.access(name);
    if(!has) has = &found.access(newstring(name), textureload(name, 3, true, false) != notexture);
    Texture *o = *has ? textureload(name, 3, true, false) : NULL;
    return o != notexture ? o : NULL;
}

// a normal map can be without its blue, so for anything else that wants it, it's loaded again whole and stays that way
static void unpacktexture(Texture *t, int kind)
{
    if(t->kind != TEXKIND_NORMAL || kind == TEXKIND_NORMAL) return;
    t->kind = kind;
    if(!t->loading && !(t->type&Texture::NOBLUE)) return;
    t->cleanup();
    t->freed = true;
}

Texture *textureload(const char *name, int tclamp, bool mipit, bool msg, bool gc, int kind)
{
    if(name && compositename(name)) return UI::composite(name, tclamp, mipit, msg, gc);

    string tname;
    copystring(tname, name);
    path(tname);

    Texture *t = textures.access(tname);
    if(t)
    {
        // Strip GC flag with gc=false
        if(!gc && t->type&Texture::GC) t->type &= ~Texture::GC;
        t->type &= ~Texture::TRANSIENT; // resetgl deletes a slot's texture, which whatever asks for it here can hold on to
        unpacktexture(t, kind);
        if(assetowner::current == ASSET_SKIN && t->bpp && (t->freed || t->loading)) // left until it's drawn
        {
            t->wanted = assetworld;
            return texturebroken(t) ? notexture : t;
        }
        if(!wanttexture(t)) return notexture;
        if(t->loading && !texturequeue::allowed())
        {
            finishtexture(t);
            if(texturebroken(t)) return notexture;
        }
        if(t->loading) pendingtexture = t->loading;
        return t;
    }

    // anything that doesn't say what it's loading an image for is the UI, the HUD or something like them
    assetowner owner(assetowner::current == ASSET_OTHER ? int(ASSET_IMAGE) : assetowner::current);
    texload *load = new texload(tname, tclamp, mipit, false, kind);
    bool skin = assetowner::current == ASSET_SKIN, queue = texturequeue::allowed();
    if(skin || queue)
    {
        loadtimer timer(LOADTIME_IMAGE, tname);
        load->wantmask = skin;
        load->hidden = kind == TEXKIND_OTHER && assetowner::current != ASSET_SLOT && assetowner::current != ASSET_SKY;
        bool found = load->find();
        if(found && skin && deferskin(tname, load, tclamp, mipit, gc, kind, t))
        {
            delete load;
            return t;
        }
        if(found && queue)
        {
            t = addtexture(tname);
            setuptexture(t, tclamp, mipit, false, false, gc, kind);
            queuetexture(t, load, msg);
            if(texturebroken(t)) return notexture; // one with no size to go by was finished there and then
            if(t->loading) pendingtexture = t->loading;
            if(msg && assetsloading.scopes) progress(loadprogress, "Loading texture: %s", tname);
            return t;
        }
    }
    t = load->loadnow(msg) ? newtexture(NULL, tname, load->image, false, gc) : NULL;
    delete load;
    if(t) return t;

    Texture *r = textureredirect(tname, tclamp, mipit, msg, gc, false, kind);
    return r ? r : notexture;
}

// a texture that couldn't load: a composite whose UI is gone, or a file whose redirects lead to a composite
// (redirects to other files are already followed when the file is opened)
Texture *textureredirect(const char *name, int tclamp, bool mipit, bool msg, bool gc, bool composite, int kind)
{
    static int depth = 0; // composites and files can redirect to each other, so a loop has to stop here too
    if(depth >= REDIRECT_DEPTH) return NULL;
    string replacement;
    if(composite)
    {
        if(!findredirect(name, replacement)) return NULL;
    }
    else
    {
        const char *file = name; // only the file name is matched, a composite can't take the commands in front of it
        if(file[0] == '<')
        {
            file = strrchr(file, '>');
            if(!file) return NULL;
            file++;
        }
        if(!findredirect(file, replacement, redirectcomposite)) return NULL;
        if(loadsurface(file, true)) return NULL; // there, just not loadable, and a redirect only fills in for what's gone
        if(msg && file != name) scriptconoutf(colouryellow, "Redirect to %s drops the texture commands of %s", replacement, name);
    }
    depth++;
    Texture *t = redirectcomposite(replacement, NULL) ? UI::composite(replacement, tclamp, mipit, msg, gc) : textureload(replacement, tclamp, mipit, msg, gc, kind);
    depth--;
    return t != notexture ? t : NULL;
}

// says the world being loaded or played uses a texture, bringing it back if a map change freed it, or returning false if it can't
bool wanttexture(Texture *t)
{
    t->wanted = assetworld;
    if(!t->freed) return true;
    if(t->failed == assetworld) return false;
    bool play = assetphase::current == ASSETPHASE_PLAY;

    // it can be wanted in the middle of drawing something, which has other textures bound and its own viewport
    texturestate state;
    bool evicted = t->evicted; // which one that's loaded at once no longer is
    if(reloadtexture(t, !play) && (t->id || t->loading)) // a message is shown on the loading screen, which play has none of
    {
        if(evicted) assetreloaded();
        else if(t->owner != ASSET_SKIN) assetrestored(t->name);
        t->evicted = false;
    }
    else
    {   // what it needs may turn up later in a load, but looking for it every frame of play would be slow
        t->freed = true;
        if(play) t->failed = assetworld;
    }
    return !t->freed;
}

// what loads a texture again, which for a slot's isn't only by its name
static texload *newtexload(Texture *t)
{
    texsource *s = t->source;
    texload *load = new texload(s ? s->name : t->name, t->tclamp, t->mipmap, t->canreduce, t->kind);
    if(!s) return load;
    load->setslot(s->type, s->premul, s->combine, s->combinetype);
    load->hidden = s->hidden;
    return load;
}

static int freedticks = 0; // when a load last freed textures

// whether only an earlier world used a texture
static bool unwantedtexture(Texture &t)
{
    if(t.freed || t.wanted == assetworld || (t.frames.empty() && !t.id)) return false;
    if(&t == notexture || &t == blanktexture || t.phase == ASSETPHASE_STARTUP || t.owner == ASSET_PARTICLE) return false;
    // the UI and HUD only ask for an image as they need it, so what they've used since the last world was loaded stays
    return t.owner == ASSET_SLOT || t.owner == ASSET_SKIN || t.owner == ASSET_SKY || (t.wanted != assetworld-1 && t.used - freedticks < 0);
}

static void freetexture(Texture &t)
{
    if(verbose >= 2) conoutf(colourgrey, "Freeing texture: %s", t.name);
    if(t.type&Texture::COMPOSITE) UI::removecomposite(&t);
    t.cleanup();
    t.freed = true;
}

// frees the pixels of every texture the world just loaded didn't ask for, returning how many; the texture itself stays, as
// models, the UI and others hold on to it
int freetextures()
{
    int freed = 0;
    enumerate(textures, Texture, t,
    {
        t.evictions = 0;
        if(!unwantedtexture(t)) continue;
        freetexture(t);
        freed++;
    });
    freedticks = getclockticks();
    return freed;
}

static inline bool texturecmp(Texture *x, Texture *y) { return x->used - y->used < 0; }

// frees textures only an earlier world used while another is loading, those used longest ago first, until it's within the memory budget
int freeoldtextures()
{
    static vector<Texture *> old;
    old.setsize(0);
    enumerate(textures, Texture, t, if(unwantedtexture(t)) old.add(&t));
    old.sort(texturecmp);
    int freed = 0;
    loopv(old)
    {
        if(budgetroom(0)) break;
        freetexture(*old[i]);
        freed++;
    }
    return freed;
}

// keeps only the levels of a texture no larger than the given size, false if it has none
static bool lowertexture(Texture *t, int size)
{
    if(t->frames.length() != 1 || !t->mipmap) return false;
    GLuint from = t->frames[0], to = 0;
    glBindTexture(GL_TEXTURE_2D, from);
    GLint w = 0, h = 0, format = 0, params[5], swizzle[4], af = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &format);
    int skip = 0;
    while(max(w>>skip, h>>skip) > size) skip++;
    GLint sw = 0, sh = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, skip, GL_TEXTURE_WIDTH, &sw);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, skip, GL_TEXTURE_HEIGHT, &sh);
    if(!skip || sw <= 0 || sh <= 0) return false; // it was loaded without them
    static const GLenum names[5] = { GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_MAG_FILTER, GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAX_LEVEL };
    loopi(5) glGetTexParameteriv(GL_TEXTURE_2D, names[i], &params[i]);
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, swizzle);
    if(hasAF) glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, &af);

    int levels = miplevels(max(sw, sh));
    bool blocks = (t->type&Texture::COMPRESSED) != 0, copy = hasTS && hasCI;
    assetowner owner(t->owner);
    assetphase phase(t->phase, false);
    glGenTextures(1, &to);
    glBindTexture(GL_TEXTURE_2D, to);
    loopi(4) glTexParameteri(GL_TEXTURE_2D, names[i], params[i]);
    glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, swizzle);
    if(af > 1) glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, af);
    if(copy)
    {
        glTexStorage2D_(GL_TEXTURE_2D, levels, format, sw, sh);
        loopi(levels) glCopyImageSubData_(from, GL_TEXTURE_2D, skip+i, 0, 0, 0, to, GL_TEXTURE_2D, i, 0, 0, 0, texlevels::levelsize(sw, i), texlevels::levelsize(sh, i), 1);
    }
    else
    {
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        vector<uchar> buf;
        loopi(levels)
        {
            int lw = texlevels::levelsize(sw, i), lh = texlevels::levelsize(sh, i);
            GLint bytes = lw*lh*4;
            glBindTexture(GL_TEXTURE_2D, from);
            if(blocks) glGetTexLevelParameteriv(GL_TEXTURE_2D, skip+i, GL_TEXTURE_COMPRESSED_IMAGE_SIZE, &bytes);
            buf.setsize(0);
            uchar *data = buf.reserve(bytes).buf;
            if(blocks) glGetCompressedTexImage_(GL_TEXTURE_2D, skip+i, data);
            else glGetTexImage(GL_TEXTURE_2D, skip+i, GL_RGBA, GL_UNSIGNED_BYTE, data);
            glBindTexture(GL_TEXTURE_2D, to);
            if(blocks) glCompressedTexImage2D_(GL_TEXTURE_2D, i, format, lw, lh, 0, bytes, data);
            else glTexImage2D(GL_TEXTURE_2D, i, format, lw, lh, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
        }
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    }
    glDeleteTextures(1, &from);
    t->frames[0] = t->id = to;
    t->detail = max(max(sw, sh), 1);
    return true;
}

VAR(IDF_PERSIST, textureevictsize, 1, 64, 4096); // the size textures are lowered to when they haven't been drawn for a while and memory is short
VAR(IDF_PERSIST, textureevictmatchsize, 1, 256, 4096); // the size textures of bodies, weapons and whatever else the match can show at any moment are lowered to when memory is short
VAR(IDF_PERSIST, textureevictidle, 100, 2000, 3600000); // how long a texture must go without being drawn before it can be lowered, doubling each time it is
VAR(IDF_PERSIST, textureevictimageidle, 1000, 10000, 3600000); // how long an image of the UI or HUD must go without being drawn before it can be freed, doubling each time it is
VAR(IDF_PERSIST, textureevicttime, 1, 1, 100); // time each frame may spend lowering textures

// the size a texture could be lowered to now, 0 for freeing it whole, or -1 if it has to stay as it is
static int evictsize(Texture &t, int ticks)
{
    if(t.freed || t.loading || !t.id || t.frames.length() != 1 || t.type&(Texture::TYPE|Texture::COMPOSITE) || &t == notexture || &t == blanktexture || t.phase == ASSETPHASE_STARTUP) return -1;
    int idle = ticks - t.used, backoff = min(t.evictions, 5);
    bool asked = t.asked && ticks - t.asked < textureevictidle;
    switch(t.owner)
    {
        case ASSET_SLOT: case ASSET_SKIN:
        {
            if(!t.mipmap || t.whole || idle < textureevictidle<<backoff) return -1;
            if(t.owner == ASSET_SKIN && t.maskused) return -1; // thin bars and leaves would be gone until it's back, letting players see through
            int size = asked ? textureevictmatchsize : textureevictsize;
            return (t.detail ? t.detail : max(t.w, t.h)) > size ? size : -1;
        }
        case ASSET_IMAGE:
            return !asked && idle >= textureevictimageidle<<backoff ? 0 : -1;
    }
    return -1;
}

struct evictable
{
    Texture *t;
    int size;

    // what the match needs goes last, and the rest by when it was last drawn
    static bool cmp(const evictable &x, const evictable &y)
    {
        bool xmatch = x.size == textureevictmatchsize, ymatch = y.size == textureevictmatchsize;
        return xmatch != ymatch ? ymatch : x.t->used - y.t->used < 0;
    }
};

// lowers or frees textures that haven't been drawn for a while until the game is within its memory budget, returning how many;
// done is false if there was no time for all of it; with extra it makes room for that much more, unless there isn't enough to free
int evicttextures(bool &done, size_t extra)
{
    static vector<evictable> evict;
    evict.setsize(0);
    int ticks = getclockticks(), evicted = 0;
    done = true;
    enumerate(textures, Texture, t,
    {
        int size = evictsize(t, ticks);
        if(size < 0) continue;
        evictable &e = evict.add();
        e.t = &t;
        e.size = size;
    });
    if(extra)
    {
        size_t spare = 0;
        loopv(evict)
        {
            Texture &t = *evict[i].t;
            float keep = evict[i].size/float(max(t.detail ? t.detail : max(t.w, t.h), 1));
            spare += size_t(texturememory(t.id)*(1 - keep*keep));
        }
        if(!budgetroom(extra, spare)) return 0;
    }
    evict.sort(evictable::cmp);
    Uint64 start = SDL_GetPerformanceCounter(), limit = SDL_GetPerformanceFrequency()*textureevicttime/1000;
    loopv(evict)
    {
        if(extra ? budgetroom(extra) : !budgetexcess()) break;
        if(SDL_GetPerformanceCounter() - start >= limit) { done = false; break; }
        Texture &t = *evict[i].t;
        loadtimer timer(LOADTIME_UPLOAD, t.name);
        if(!evict[i].size)
        {
            freetexture(t);
            t.evicted = true;
        }
        else if(!lowertexture(&t, evict[i].size))
        {
            t.whole = true;
            continue;
        }
        t.viewlowered = false;
        t.evictions++;
        evicted++;
    }
    return evicted;
}

static Uint64 sharpenticks = 0; // spent this frame on the files of textures being brought back

void resetsharpening() { sharpenticks = 0; }

// brings back the detail of a texture that was lowered, now that it's drawn, up to the given size or all of it with 0
static void sharpentexture(Texture *t, int limit = 0)
{
    if(assetsloading.scopes || t->failed == assetworld) return;
    bool queue = texturequeue::allowed();
    if(queue && !limit)
    {
        // a shadow, a reflection or the minimap doesn't show the difference, and is often drawn from where the player isn't
        if(shadowmapping || drawtex == DRAWTEX_ENVMAP || drawtex == DRAWTEX_MINIMAP) return;
        if(sharpenticks*1000 >= SDL_GetPerformanceFrequency()*texturerequesttime) return; // it's asked for again next frame
    }
    Uint64 start = SDL_GetPerformanceCounter();
    loadtimer timer(LOADTIME_IMAGE, t->name);
    texturestate state;
    assetowner owner(t->owner);
    assetphase phase(t->phase, false);
    texload *load = newtexload(t);
    load->wantmask = t->maskused && !t->alphamask;
    load->image.limit = limit;
    bool viewlowered = t->viewlowered;
    t->blurry = t->frames[0];
    t->frames.setsize(0);
    if(queue && load->find())
    {
        queuetexture(t, load, false);
        if(t->loading) prioritizetexture(t, REQUEST_SEEN);
    }
    else
    {
        if(load->loadnow(false)) newtexture(t, NULL, load->image, (t->type&Texture::TRANSIENT) != 0, (t->type&Texture::GC) != 0);
        else
        {
            t->failed = assetworld;
            keepblurry(t);
        }
        delete load;
    }
    t->viewlowered = limit > 0; // what it still lacks is for what's in view, whatever lowered it first
    if(viewlowered) detailraised();
    else assetreloaded();
    sharpenticks += SDL_GetPerformanceCounter() - start;
}

// lowering the detail of what's in view, when all that's out of view being lowered isn't enough

VAR(IDF_PERSIST, texturedetailscenerysize, 1, 128, 4096); // the least the textures of scenery in view are lowered to when memory is short; what the match needs uses textureevictmatchsize
#define DETAILSCENERYSTEPS 6 // halvings that take the largest scenery there
#define DETAILMATCHSTEPS 4 // and then what the match needs
#define DETAILSTAGES (1 + DETAILSCENERYSTEPS + DETAILMATCHSTEPS)
FVAR(IDF_PERSIST, texturedetailspare, 1, 2.0f, 16); // pixels of a texture kept for each it needs on screen when memory is short
FVAR(IDF_PERSIST, texturedetailmargin, 1, 1.25f, 16); // how many times more than texturedetailspare a texture can have before it's lowered, so it doesn't go back and forth
VAR(IDF_PERSIST, texturedetailneedtime, 0, 3000, 60000); // how long the most detail a texture needed counts for
VAR(IDF_PERSIST, texturedetailseen, 0, 300, 60000); // how long after it was last drawn a texture still counts as in view
VAR(IDF_PERSIST, texturedetailwait, 0, 300, 60000); // time between each stage of lowering textures in view, so what they need and take is known
VAR(IDF_PERSIST, texturedetailhold, 0, 5000, 3600000); // how long after a stage of lowering textures was needed before any is undone, as what's in view keeps changing

// 0 leaves what's in view alone, 1 takes only the detail the screen can't show, and each after that halves what's left,
// scenery first and what the match needs only once that's at its least
static int detailstage = 0;
static int detailtime = 0, detailhold = 0; // when the stage last changed, and until when it can't go down
bool measureneeds = false; // whether this frame finds how many pixels textures cover

void resetdetail()
{
    detailstage = 0;
    measureneeds = false;
}

int getdetailstage() { return detailstage; }

// notes how many pixels one repeat of a texture covers on screen
void needtexels(Texture *t, float pixels)
{
    if(!t) return;
    int ticks = getclockticks();
    if(t->needtime && pixels < t->need && ticks - t->needtime < texturedetailneedtime) return;
    t->need = pixels;
    t->needtime = ticks ? ticks : 1;
}

static inline bool inview(const Texture &t, int ticks) { return t.seen && ticks - t.seen < texturedetailseen; }

// what isn't measured, like water and decals, counts as needing all of it
static inline bool needknown(const Texture &t, int ticks) { return t.needtime && ticks - t.needtime < texturedetailneedtime + texturedetailseen; }

static bool canlowerdetail(const Texture &t)
{
    if(t.freed || t.loading || !t.id || t.frames.length() != 1 || !t.mipmap || t.whole || t.type&(Texture::TYPE|Texture::COMPOSITE) || t.phase == ASSETPHASE_STARTUP) return false;
    // the ones that can be seen through would show or hide players
    return t.owner == ASSET_SLOT || (t.owner == ASSET_SKIN && !t.maskused);
}

// the size a texture can have at a stage
static int detailsize(const Texture &t, int stage, int ticks, float margin = 1)
{
    int full = max(t.w, t.h);
    if(stage <= 0) return full;
    bool match = t.asked && ticks - t.asked < textureevictidle;
    int least = match ? textureevictmatchsize : texturedetailscenerysize,
        steps = match ? max(stage - 1 - DETAILSCENERYSTEPS, 0) : min(stage - 1, DETAILSCENERYSTEPS),
        size = full;
    if(needknown(t, ticks))
    {
        float wanted = t.need*texturedetailspare*margin;
        while(size/2 >= least && size/2 >= wanted) size /= 2;
    }
    loopi(steps) if(size/2 >= least) size /= 2;
    return size;
}

struct lowerable
{
    Texture *t;
    int size, from;

    // those with the most to spare first, then those not seen for longest
    static bool cmp(const lowerable &x, const lowerable &y)
    {
        int xover = x.from/x.size, yover = y.from/y.size;
        return xover != yover ? xover > yover : x.t->seen - y.t->seen < 0;
    }
};

// lowers what's in view for the current stage until the game is within its memory budget, going on to the next stage if that wasn't
// enough; stuck is set if there are no more
int lowerdetail(bool &done, bool &stuck)
{
    int ticks = getclockticks(), lowered = 0;
    stuck = false;
    if(!detailstage)
    {
        detailstage = 1;
        detailtime = ticks;
        detailhold = ticks + texturedetailhold;
        return 0;
    }
    if(ticks - detailtime < texturedetailwait) return 0;
    static vector<lowerable> lower;
    lower.setsize(0);
    bool loading = false, evictsoon = false;
    enumerate(textures, Texture, t,
    {
        if(t.blurry) loading = true;
        if(!canlowerdetail(t)) continue;
        if(!inview(t, ticks) && ticks - t.used < textureevictidle) evictsoon = true;
        if(inview(t, ticks) && !needknown(t, ticks) && ticks - t.seenstart < texturedetailwait) continue; // it hasn't been measured yet
        int from = t.detail ? t.detail : max(t.w, t.h);
        int size = detailsize(t, detailstage, ticks, texturedetailmargin);
        if(size >= from) continue;
        lowerable &l = lower.add();
        l.t = &t;
        l.size = size;
        l.from = from;
    });
    lower.sort(lowerable::cmp);
    Uint64 start = SDL_GetPerformanceCounter(), limit = SDL_GetPerformanceFrequency()*textureevicttime/1000;
    loopv(lower)
    {
        if(!budgetexcess()) return lowered;
        if(SDL_GetPerformanceCounter() - start >= limit) { done = false; return lowered; }
        Texture &t = *lower[i].t;
        loadtimer timer(LOADTIME_UPLOAD, t.name);
        if(!lowertexture(&t, lower[i].size))
        {
            t.whole = true;
            continue;
        }
        t.viewlowered = true;
        lowered++;
    }
    if(lowered || loading || !budgetexcess()) return lowered; // those that are loading are counted twice until they're done
    if(detailstage == 1 && evictsoon && ticks - detailtime < textureevictidle + texturedetailwait) return lowered; // before anything that shows, as after a load when it was all just used
    if(detailstage >= DETAILSTAGES) stuck = true;
    else
    {
        detailstage++;
        detailtime = ticks;
        detailhold = ticks + texturedetailhold;
    }
    return lowered;
}

// goes back a stage if what's in view would fit with room to spare, once what's out of view has made way for it; returns how many did
int raisedetail(bool &done)
{
    int ticks = getclockticks();
    if(!detailstage || ticks - detailtime < texturedetailwait || ticks - detailhold < 0) return 0;
    size_t extra = 0;
    enumerate(textures, Texture, t,
    {
        if(t.blurry) return 0; // wait for what the last one brought back
        if(!t.detail || !t.seen || ticks - t.seen >= texturedetailneedtime) continue;
        float grow = detailsize(t, detailstage-1, ticks)/float(t.detail);
        if(grow > 1) extra += size_t(texturememory(t.id)*(grow*grow - 1));
    });
    int evicted = 0;
    if(extra && !budgetroom(extra)) // one that nothing in view has less for is only in the way of what comes into it
    {
        if(detailstage == 1) return 0; // all it lacks is what the screen can't show, and what's out of view may be turned back to
        evicted = evicttextures(done, extra);
        if(!budgetroom(extra)) return evicted;
    }
    detailstage--;
    detailtime = ticks;
    return evicted;
}

// brings back what's in view and has less than the stage gives it, which with none is left to settexture()
void sharpendetail()
{
    if(!detailstage) return;
    int ticks = getclockticks();
    enumerate(textures, Texture, t,
    {
        if(!t.detail || t.loading || !inview(t, ticks)) continue;
        if(!needknown(t, ticks) && ticks - t.seenstart < texturedetailwait) continue;
        if(sharpenticks*1000 >= SDL_GetPerformanceFrequency()*texturerequesttime) return;
        int size = detailsize(t, detailstage, ticks);
        if(size > t.detail) sharpentexture(&t, size);
    });
}

// for assetreport: how many textures in view have less detail than they could, and how many there are
void countdetail(int &lowered, int &total)
{
    lowered = total = 0;
    int ticks = getclockticks();
    enumerate(textures, Texture, t,
    {
        if(!inview(t, ticks) || (t.owner != ASSET_SLOT && t.owner != ASSET_SKIN)) continue;
        total++;
        if(t.detail) lowered++;
    });
}

bool settexture(Texture *t)
{
    if(!t) t = notexture;
    texturepending(t); // a loading screen can draw what the load it's for has only asked for, and waits for it here
    if(t->freed) t = notexture;
    int ticks = getclockticks();
    if(t->used != ticks) t->used = ticks;
    if(!shadowmapping && drawtex != DRAWTEX_ENVMAP && drawtex != DRAWTEX_MINIMAP && t->seen != ticks)
    {
        if(!t->seen || ticks - t->seen >= texturedetailseen) t->seenstart = ticks;
        t->seen = ticks;
    }
    // while what's in view has to be lowered, how much of it comes back is up to sharpendetail(), except for a picture that has to have everything
    if(t->detail && !t->loading && (!detailstage || texturequeue::denied || recorder::isrecording())) sharpentexture(t);
    glBindTexture((t->type&Texture::TYPE) == Texture::CUBEMAP ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D, t->id);
    return t != notexture;
}

bool settexture(const char *name, int tclamp)
{
    return settexture(textureload(name, tclamp, true, false));
}

const VSlotGrass VSlotGrass::usual;
vector<VSlot *> vslots;
vector<Slot *> slots;
MatSlot materialslots[(MATF_VOLUME|MATF_INDEX)+1];
Slot dummyslot;
VSlot dummyvslot(&dummyslot);
vector<DecalSlot *> decalslots;
DecalSlot dummydecalslot;
Slot *defslot = NULL;
bool slotedit = false;

static char *curtexgroup;

const char *Slot::name() const { return tempformatstring("slot %d", index); }

MatSlot::MatSlot() : Slot(int(this - materialslots)), VSlot(this) {}
const char *MatSlot::name() const { return tempformatstring("material slot %s", findmaterialname(Slot::index)); }

const char *DecalSlot::name() const { return tempformatstring("decal slot %d", Slot::index); }

static int findstidx(Slot &s, int tnum)
{
    loopv(s.sts) if(s.sts[i].type == tnum) return i;
    return -1;
}

void editslot(int *idx, uint *code, int *rescale, int *type)
{
    if(!editmode) return;

    VSlot *vslot = NULL;

    vslot = &universallookup(*idx, *type);

    if(!vslot || vslot == &dummyvslot) return;

    Slot *olddefslot = defslot;

    defslot = vslot->slot;
    slotedit = *type != TEXSLOT_MATERIAL;

    bool loaded = defslot->loaded;
    int slotdiffuse = findstidx(*defslot, TEX_DIFFUSE);
    int oldw = 0, oldh = 0, neww = 0, newh = 0, xscale = 1, yscale = 1;

    if(slotdiffuse >= 0 && *rescale)
    {
        if(loaded)
        {
            oldw = defslot->sts[slotdiffuse].t->w;
            oldh = defslot->sts[slotdiffuse].t->h;
        }
        else gettexfilesize(defslot->sts[slotdiffuse].name, oldw, oldh);
    }

    execute(code);

    if(loaded)
    {
        defslot->cleanup();
        defslot->load();
    }

    if(slotdiffuse >= 0 && *rescale)
    {
        if(loaded)
        {
            neww = defslot->sts[slotdiffuse].t->w;
            newh = defslot->sts[slotdiffuse].t->h;
        }
        else gettexfilesize(defslot->sts[slotdiffuse].name, neww, newh);

        xscale = neww/float(oldw);
        yscale = newh/float(oldh);

        for(VSlot *vs = defslot->variants; vs; vs = vs->next)
        {
            vs->cleanup();

            // Compensate for texture size changes
            vs->scale    *= 1.0f/xscale;
            vs->offset.x *= xscale;
            vs->offset.y *= yscale;
        }
    }

    defslot = olddefslot;
    slotedit = false;

    allchanged();
}
COMMAND(0, editslot, "ieii");

void resettextures(int n)
{
    resetslotshader();
    int limit = clamp(n, 0, slots.length());
    for(int i = limit; i < slots.length(); i++)
    {
        Slot *s = slots[i];
        for(VSlot *vs = s->variants; vs; vs = vs->next) vs->slot = &dummyslot;
        delete s;
    }
    slots.setsize(limit);
    while(vslots.length())
    {
        VSlot *vs = vslots.last();
        if(vs->slot != &dummyslot || vs->changed) break;
        delete vslots.pop();
    }
}
// a map's config cuts the list back as it loads, while in the editor no geometry may still use a slot it cuts
static void texturereset(int *n)
{
    if(identflags&IDF_MAP) resettextures(*n);
    else if(!noslotedit())
    {
        bool world = false, history = false, copied = false;
        textureslotuse(max(*n, 0), world, history, copied);
        if(world || history || copied)
        {
            const char *parts[3];
            int num = 0;
            if(world) parts[num++] = "geometry";
            if(history) parts[num++] = "undo history";
            if(copied) parts[num++] = "copied geometry";
            string desc = "";
            loopi(num)
            {
                if(i) concatstring(desc, i == num-1 ? " and " : ", ");
                concatstring(desc, parts[i]);
            }
            conoutf(colourred, "Can't cut the textures back to %d: slots from there on are used by %s", *n, desc);
            return;
        }
        resettextures(*n);
        allchanged();
    }
}
COMMAND(IDF_SAFE, texturereset, "i");

void resetmaterials()
{
    defslot = NULL;
    loopi((MATF_VOLUME|MATF_INDEX)+1) materialslots[i].reset();
}
ICOMMAND(IDF_SAFE, materialreset, "", (void), if(editmode || identflags&IDF_MAP) resetmaterials(););

bool materialcheck = false;
void checkmaterials(const char *name)
{
    defslot = NULL;
    loopi((MATF_VOLUME|MATF_INDEX)+1)
    {
        if(!materialslots[i].sts.empty()) continue;
        materialcheck = true;
        execfile(name);
        materialcheck = false;
        return;
    }
}

void resetdecals(int n)
{
    defslot = NULL;
    resetslotshader();
    decalslots.deletecontents(n);
}
// a map's config cuts the list back as it loads, while in the editor nothing may still use a slot it cuts
ICOMMAND(IDF_SAFE, decalreset, "i", (int *n),
{
    if(identflags&IDF_MAP) resetdecals(*n);
    else if(!noslotedit())
    {
        if(*n < decalslots.length() && !entslotfree(ET_DECAL, "decal slot", max(*n, 0), decalslots.length()-1)) return;
        resetdecals(*n);
        allchanged();
    }
});

static int compactedvslots = 0, compactvslotsprogress = 0, clonedvslots = 0;
static bool markingvslots = false;

void clearslots()
{
    defslot = NULL;
    resetslotshader();
    slots.deletecontents();
    vslots.deletecontents();
    loopi((MATF_VOLUME|MATF_INDEX)+1) materialslots[i].reset();
    decalslots.deletecontents();
    clonedvslots = 0;

    if(curtexgroup)
    {
        delete[] curtexgroup;
        curtexgroup = NULL;
    }
}

// drops the decal slots remap marks -1, the rest keeping their order, and moves decal entities to where their slot went
static void dropdecalslots(const vector<int> &remap)
{
    defslot = NULL;
    loopvrev(decalslots) if(remap.inrange(i) && remap[i] < 0) delete decalslots.remove(i);
    loopv(decalslots) decalslots[i]->Slot::index = i;
    remapentslots(ET_DECAL, remap);
    allchanged();
}

// removes the decal slots from to to, -1 reaching the last, unless something uses one of them
static bool removedecalrange(int from, int to)
{
    from = max(from, 0);
    to = to < 0 ? decalslots.length()-1 : min(to, decalslots.length()-1);
    if(from > to || noslotedit() || !entslotfree(ET_DECAL, "decal slot", from, to)) return false;
    static vector<int> remap;
    remap.setsize(0);
    int num = to - from + 1;
    loopv(decalslots) remap.add(i < from ? i : (i > to ? i - num : -1));
    dropdecalslots(remap);
    return true;
}

ICOMMAND(0, remdecal, "i", (int *index), intret(decalslots.inrange(*index) && removedecalrange(*index, *index) ? 1 : 0));
ICOMMAND(0, removedecalslots, "ii", (int *from, int *to), intret(removedecalrange(*from, *to) ? 1 : 0));

ICOMMAND(0, cleardecals, "", (),
{
    intret(0);
    if(noslotedit() || !entslotfree(ET_DECAL, "decal slot")) return;
    static vector<int> remap;
    remap.setsize(0);
    loopv(decalslots) remap.add(-1);
    dropdecalslots(remap);
    intret(1);
});

// removes the decal slots from to to that nothing uses, all of them without a range
static void decalcull(int *from, int *to, int *numargs)
{
    if(noslotedit()) return;
    static vector<int> remap;
    int held = 0, removed = cullentslots(ET_DECAL, *numargs > 0 ? *from : 0, *numargs > 1 ? *to : -1, remap, held);
    if(removed) dropdecalslots(remap);
    cullentslotsmsg("decal slot", removed, held);
}
COMMAND(0, decalcull, "iiN");

static void assignvslot(VSlot &vs);

static inline void assignvslotlayer(VSlot &vs)
{
    if(vs.layer && vslots.inrange(vs.layer) && vslots[vs.layer]->index < 0) assignvslot(*vslots[vs.layer]);
    if(vs.detail && vslots.inrange(vs.detail) && vslots[vs.detail]->index < 0) assignvslot(*vslots[vs.detail]);
    if(vs.touchtex && vslots.inrange(vs.touchtex) && vslots[vs.touchtex]->index < 0) assignvslot(*vslots[vs.touchtex]);
}

static void assignvslot(VSlot &vs)
{
    vs.index = compactedvslots++;
    assignvslotlayer(vs);
}

void compactvslot(int &index)
{
    if(vslots.inrange(index))
    {
        VSlot &vs = *vslots[index];
        if(vs.index < 0) assignvslot(vs);
        if(!markingvslots) index = vs.index;
    }
}

void compactvslot(VSlot &vs)
{
    if(vs.index < 0) assignvslot(vs);
}

void compactvslots(cube *c, int n)
{
    if((compactvslotsprogress++&0xFFF)==0) progress(min(float(compactvslotsprogress)/allocnodes, 1.0f), markingvslots ? "Marking slots.." : "Compacting slots..");
    loopi(n)
    {
        if(c[i].children) compactvslots(c[i].children);
        else loopj(6) if(vslots.inrange(c[i].texture[j]))
        {
            VSlot &vs = *vslots[c[i].texture[j]];
            if(vs.index < 0) assignvslot(vs);
            if(!markingvslots) c[i].texture[j] = vs.index;
        }
    }
}

int compactvslots(bool cull, int from, int to)
{
    defslot = NULL;
    clonedvslots = 0;
    markingvslots = cull;
    compactedvslots = 0;
    compactvslotsprogress = 0;

    if(!vslots.inrange(from)) from = 0;
    if(!vslots.inrange(to)) to = vslots.length() - 1;
    if(from > to) swap(from, to);
    // every vslot is renumbered, so none can share an index or be freed while still linked; a partial range keeps those outside it
    loopv(vslots) vslots[i]->index = -1;

    if(cull)
    {
        int numdefaults = min(int(NUMDEFAULTSLOTS), slots.length());
        loopi(numdefaults) slots[i]->variants->index = compactedvslots++;
        loopi(numdefaults) assignvslotlayer(*slots[i]->variants);
    }
    else
    {
        loopv(slots) slots[i]->variants->index = compactedvslots++;
        loopv(slots) assignvslotlayer(*slots[i]->variants);
    }
    loopv(vslots) if(i < from || i > to)
    {
        VSlot &vs = *vslots[i];
        if(vs.changed || vs.index >= 0) continue;
        if(vs.slot && vs.slot->variants && vs.slot->variants->index < 0) assignvslot(*vs.slot->variants);
        if(vs.index < 0) assignvslot(vs);
    }
    if(!cull)
    {
        loopv(vslots)
        {
            VSlot &vs = *vslots[i];
            if(!vs.changed && vs.index < 0) { markingvslots = true; break; }
        }
    }
    compactvslots(worldroot);
    int total = compactedvslots;
    compacteditvslots();
    loopv(vslots)
    {
        VSlot *vs = vslots[i];
        if(vs->changed) continue;
        while(vs->next)
        {
            if(vs->next->index < 0) vs->next = vs->next->next;
            else vs = vs->next;
        }
    }
    if(markingvslots)
    {
        markingvslots = false;
        compactedvslots = 0;
        compactvslotsprogress = 0;
        int lastdiscard = 0;
        loopv(vslots)
        {
            VSlot &vs = *vslots[i];
            if(vs.changed || (vs.index < 0 && !vs.next)) vs.index = -1;
            else
            {
                if(!cull) while(lastdiscard < i)
                {
                    VSlot &ds = *vslots[lastdiscard++];
                    if(!ds.changed && ds.index < 0) ds.index = compactedvslots++;
                }
                vs.index = compactedvslots++;
            }
        }
        compactvslots(worldroot);
        total = compactedvslots;
        compacteditvslots();
    }
    compactmruvslots();
    loopv(vslots)
    {
        VSlot &vs = *vslots[i];
        if(vs.index >= 0)
        {
            if(vs.layer && vslots.inrange(vs.layer)) vs.layer = vslots[vs.layer]->index;
            if(vs.detail && vslots.inrange(vs.detail)) vs.detail = vslots[vs.detail]->index;
            if(vs.touchtex && vslots.inrange(vs.touchtex)) vs.touchtex = vslots[vs.touchtex]->index;
        }
    }
    if(cull)
    {
        loopvrev(slots) if(slots[i]->variants->index < 0) delete slots.remove(i);
        loopv(slots) slots[i]->index = i;
    }
    loopv(vslots)
    {
        while(vslots[i]->index >= 0 && vslots[i]->index != i)
            swap(vslots[i], vslots[vslots[i]->index]);
    }
    for(int i = compactedvslots; i < vslots.length(); i++) delete vslots[i];
    vslots.setsize(compactedvslots);
    cleartouchtex(); // lit tiles are kept by the index of their touch texture, which may have changed
    return total;
}

// every player's texture slots are the same, so other players compact theirs the same way
void mpcompactvslots(int cull, int from, int to, bool local)
{
    // a partial range is only for editing alone, the others always compact everything
    if(!local || connected(false, false)) { from = 0; to = -1; }
    if(local) client::edittrigger(sel, EDIT_COMPACTVSLOTS, cull);
    compactvslots(cull!=0, from, to);
    // the undo history holds texture slots by their old numbers
    extern void clearundos();
    clearundos();
    allchanged();
}

ICOMMAND(0, compactvslots, "iiiN", (int *cull, int *from, int *to, int *numargs),
{
    // only an editor's changes reach other players
    if(multiplayer(false) && noedit(true)) return;
    mpcompactvslots(*cull, *from, *numargs > 2 ? *to : -1, true);
});

static void clampvslotoffset(VSlot &dst, Slot *slot = NULL)
{
    if(!slot) slot = dst.slot;
    if(slot && slot->sts.inrange(0))
    {
        if(!slot->loaded) slot->load();
        Texture *t = slot->sts[0].t;
        int xs = t->xs, ys = t->ys;
        if(t->type & Texture::MIRROR) { xs *= 2; ys *= 2; }
        if(texrotations[dst.rotation].swapxy) swap(xs, ys);
        dst.offset.x %= xs; if(dst.offset.x < 0) dst.offset.x += xs;
        dst.offset.y %= ys; if(dst.offset.y < 0) dst.offset.y += ys;
    }
    else dst.offset.max(0);
}

// copies the grass settings in diff, leaving a slot without grass settings when neither has any
static void copygrass(VSlot &dst, const VSlot &src, vslotmask diff)
{
    if(!(diff & VSLOTGRASS) || (!src.grass && !dst.grass)) return;
    VSlotGrass &d = dst.editgrass();
    const VSlotGrass &s = src.getgrass();
    if(diff & VSLOTBIT(VSLOT_GRASSCOLOURROOT)) d.colours[0] = s.colours[0];
    if(diff & VSLOTBIT(VSLOT_GRASSCOLOURMIDDLE)) d.colours[1] = s.colours[1];
    if(diff & VSLOTBIT(VSLOT_GRASSCOLOURTIP)) d.colours[2] = s.colours[2];
    if(diff & VSLOTBIT(VSLOT_GRASSBLEND)) d.blend = s.blend;
    if(diff & VSLOTBIT(VSLOT_GRASSDENSITY)) d.density = s.density;
    if(diff & VSLOTBIT(VSLOT_GRASSWIDTH)) d.width = s.width;
    if(diff & VSLOTBIT(VSLOT_GRASSHEIGHT)) d.height = s.height;
    if(diff & VSLOTBIT(VSLOT_GRASSSPEC)) d.spec = s.spec;
    if(diff & VSLOTBIT(VSLOT_GRASSNORMALBLEND)) d.normalblend = s.normalblend;
    if(diff & VSLOTBIT(VSLOT_GRASSRECOVER)) d.recover = s.recover;
    if(diff & VSLOTBIT(VSLOT_GRASSTRAMPLEHOLD)) d.tramplehold = s.tramplehold;
    if(diff & VSLOTBIT(VSLOT_GRASSCASTSHADOW)) d.castshadow = s.castshadow;
    if(diff & VSLOTBIT(VSLOT_GRASSSTIFFNESS)) d.stiffness = s.stiffness;
    if(diff & VSLOTBIT(VSLOT_GRASSANIMMILLIS)) d.animmillis = s.animmillis;
    if(diff & VSLOTBIT(VSLOT_GRASSANIMSCALE)) d.animscale = s.animscale;
    if(diff & VSLOTBIT(VSLOT_GRASSVARIATION)) d.variation = s.variation;
    if(diff & VSLOTBIT(VSLOT_GRASSMOTTLE)) d.mottle = s.mottle;
    if(diff & VSLOTBIT(VSLOT_GRASSMOTTLESIZE)) d.mottlesize = s.mottlesize;
    if(diff & VSLOTBIT(VSLOT_GRASSBLADETAPER)) d.bladetaper = s.bladetaper;
    if(diff & VSLOTBIT(VSLOT_GRASSFRONDRIBBONS)) d.frondribbons = s.frondribbons;
    if(diff & VSLOTBIT(VSLOT_GRASSFRONDWAVES)) d.frondwaves = s.frondwaves;
    if(diff & VSLOTBIT(VSLOT_GRASSFRONDSWING)) d.frondswing = s.frondswing;
    if(diff & VSLOTBIT(VSLOT_GRASSFRONDRUFFLE)) d.frondruffle = s.frondruffle;
    if(diff & VSLOTBIT(VSLOT_GRASSFRONDRIPPLE)) d.frondripple = s.frondripple;
    if(diff & VSLOTBIT(VSLOT_GRASSELEMENTS)) d.elements = s.elements;
    if(diff & VSLOTBIT(VSLOT_GRASSSCORCHHOLD)) d.scorchhold = s.scorchhold;
    if(diff & VSLOTBIT(VSLOT_GRASSSCORCHREGROW)) d.scorchregrow = s.scorchregrow;
    if(diff & VSLOTBIT(VSLOT_GRASSBLADESHAPE)) d.bladeshape = s.bladeshape;
    loopi(GRASSHEADS)
    {
        VSlotGrassHead &dh = d.heads[i];
        const VSlotGrassHead &sh = s.heads[i];
        if(diff & VSLOTBIT(VSLOT_GRASSHEADSHAPE + i)) dh.shape = sh.shape;
        if(diff & VSLOTBIT(VSLOT_GRASSHEADCOLOUR + i)) dh.colour = sh.colour;
        if(diff & VSLOTBIT(VSLOT_GRASSHEADSHARE + i)) dh.share = sh.share;
        if(diff & VSLOTBIT(VSLOT_GRASSHEADSIZE + i)) dh.size = sh.size;
        if(diff & VSLOTBIT(VSLOT_GRASSHEADVARIANCE + i)) dh.variance = sh.variance;
        if(diff & VSLOTBIT(VSLOT_GRASSHEADSTIFFNESS + i)) dh.stiffness = sh.stiffness;
        if(diff & VSLOTBIT(VSLOT_GRASSHEADSTALKHEIGHT + i)) dh.stalkheight = sh.stalkheight;
        if(diff & VSLOTBIT(VSLOT_GRASSHEADSTALKWIDTH + i)) dh.stalkwidth = sh.stalkwidth;
        if(diff & VSLOTBIT(VSLOT_GRASSHEADSTALKTAPER + i)) dh.stalktaper = sh.stalktaper;
        if(diff & VSLOTBIT(VSLOT_GRASSHEADACCENT + i)) dh.accent = sh.accent;
        if(diff & VSLOTBIT(VSLOT_GRASSHEADSTALKSHAPE + i)) dh.stalkshape = sh.stalkshape;
    }
}

static bool comparegrass(const VSlot &dst, const VSlot &src, vslotmask diff)
{
    if(!(diff & VSLOTGRASS) || dst.grass == src.grass) return true;
    const VSlotGrass &d = dst.getgrass(), &s = src.getgrass();
    if(diff & VSLOTBIT(VSLOT_GRASSCOLOURROOT) && d.colours[0] != s.colours[0]) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSCOLOURMIDDLE) && d.colours[1] != s.colours[1]) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSCOLOURTIP) && d.colours[2] != s.colours[2]) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSBLEND) && d.blend != s.blend) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSDENSITY) && d.density != s.density) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSWIDTH) && d.width != s.width) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSHEIGHT) && d.height != s.height) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSSPEC) && d.spec != s.spec) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSNORMALBLEND) && d.normalblend != s.normalblend) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSRECOVER) && d.recover != s.recover) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSTRAMPLEHOLD) && d.tramplehold != s.tramplehold) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSCASTSHADOW) && d.castshadow != s.castshadow) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSSTIFFNESS) && d.stiffness != s.stiffness) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSANIMMILLIS) && d.animmillis != s.animmillis) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSANIMSCALE) && d.animscale != s.animscale) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSVARIATION) && d.variation != s.variation) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSMOTTLE) && d.mottle != s.mottle) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSMOTTLESIZE) && d.mottlesize != s.mottlesize) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSBLADETAPER) && d.bladetaper != s.bladetaper) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSFRONDRIBBONS) && d.frondribbons != s.frondribbons) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSFRONDWAVES) && d.frondwaves != s.frondwaves) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSFRONDSWING) && d.frondswing != s.frondswing) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSFRONDRUFFLE) && d.frondruffle != s.frondruffle) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSFRONDRIPPLE) && d.frondripple != s.frondripple) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSELEMENTS) && d.elements != s.elements) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSSCORCHHOLD) && d.scorchhold != s.scorchhold) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSSCORCHREGROW) && d.scorchregrow != s.scorchregrow) return false;
    if(diff & VSLOTBIT(VSLOT_GRASSBLADESHAPE) && d.bladeshape != s.bladeshape) return false;
    loopi(GRASSHEADS)
    {
        const VSlotGrassHead &dh = d.heads[i], &sh = s.heads[i];
        if(diff & VSLOTBIT(VSLOT_GRASSHEADSHAPE + i) && dh.shape != sh.shape) return false;
        if(diff & VSLOTBIT(VSLOT_GRASSHEADCOLOUR + i) && dh.colour != sh.colour) return false;
        if(diff & VSLOTBIT(VSLOT_GRASSHEADSHARE + i) && dh.share != sh.share) return false;
        if(diff & VSLOTBIT(VSLOT_GRASSHEADSIZE + i) && dh.size != sh.size) return false;
        if(diff & VSLOTBIT(VSLOT_GRASSHEADVARIANCE + i) && dh.variance != sh.variance) return false;
        if(diff & VSLOTBIT(VSLOT_GRASSHEADSTIFFNESS + i) && dh.stiffness != sh.stiffness) return false;
        if(diff & VSLOTBIT(VSLOT_GRASSHEADSTALKHEIGHT + i) && dh.stalkheight != sh.stalkheight) return false;
        if(diff & VSLOTBIT(VSLOT_GRASSHEADSTALKWIDTH + i) && dh.stalkwidth != sh.stalkwidth) return false;
        if(diff & VSLOTBIT(VSLOT_GRASSHEADSTALKTAPER + i) && dh.stalktaper != sh.stalktaper) return false;
        if(diff & VSLOTBIT(VSLOT_GRASSHEADACCENT + i) && dh.accent != sh.accent) return false;
        if(diff & VSLOTBIT(VSLOT_GRASSHEADSTALKSHAPE + i) && dh.stalkshape != sh.stalkshape) return false;
    }
    return true;
}

static void propagatevslot(VSlot &dst, const VSlot &src, vslotmask diff, bool edit = false)
{
    if(diff & VSLOTBIT(VSLOT_SHPARAM)) loopv(src.params) dst.params.add(src.params[i]);
    if(diff & VSLOTBIT(VSLOT_SCALE)) dst.scale = src.scale;
    if(diff & VSLOTBIT(VSLOT_ROTATION))
    {
        dst.rotation = src.rotation;
        if(edit && !dst.offset.iszero()) clampvslotoffset(dst);
    }
    if(diff & VSLOTBIT(VSLOT_ANGLE)) dst.angle = src.angle;
    if(diff & VSLOTBIT(VSLOT_OFFSET))
    {
        dst.offset = src.offset;
        if(edit) clampvslotoffset(dst);
    }
    if(diff & VSLOTBIT(VSLOT_SCROLL)) dst.scroll = src.scroll;
    if(diff & VSLOTBIT(VSLOT_LAYER)) dst.layer = src.layer;
    if(diff & VSLOTBIT(VSLOT_ALPHA))
    {
        dst.alphafront = src.alphafront;
        dst.alphaback = src.alphaback;
    }
    if(diff & VSLOTBIT(VSLOT_COLOR)) dst.colorscale = src.colorscale;
    if(diff & VSLOTBIT(VSLOT_PALETTE))
    {
        dst.palette = src.palette;
        dst.palindex = src.palindex;
    }
    if(diff & VSLOTBIT(VSLOT_COAST)) dst.coastscale = src.coastscale;
    if(diff & VSLOTBIT(VSLOT_REFRACT))
    {
        dst.refractscale = src.refractscale;
        dst.refractcolor = src.refractcolor;
    }
    if(diff & VSLOTBIT(VSLOT_DETAIL)) dst.detail = src.detail;
    if(diff & VSLOTBIT(VSLOT_SHADOW)) dst.shadow = src.shadow;
    copygrass(dst, src, diff);
    if(diff & VSLOTBIT(VSLOT_TOUCHTEXFADE)) dst.touchtexfade = src.touchtexfade;
    if(diff & VSLOTBIT(VSLOT_TOUCHTEXBY)) dst.touchtexby = src.touchtexby;
    if(diff & VSLOTBIT(VSLOT_TOUCHTEX)) dst.touchtex = src.touchtex;
}

static void propagatevslot(VSlot *root, vslotmask changed)
{
    for(VSlot *vs = root->next; vs; vs = vs->next)
    {
        vslotmask diff = changed & ~vs->changed;
        if(diff) propagatevslot(*vs, *root, diff);
    }
}

static void mergevslot(VSlot &dst, const VSlot &src, vslotmask diff, Slot *slot = NULL)
{
    if(diff & VSLOTBIT(VSLOT_SHPARAM)) loopv(src.params)
    {
        const SlotShaderParam &sp = src.params[i];
        loopvj(dst.params)
        {
            SlotShaderParam &dp = dst.params[j];
            if(sp.name == dp.name)
            {
                dp.palette = sp.palette;
                dp.palindex = sp.palindex;
                memcpy(dp.val, sp.val, sizeof(dp.val));
                goto nextparam;
            }
        }
        dst.params.add(sp);
    nextparam:;
    }
    if(diff & VSLOTBIT(VSLOT_SCALE))
    {
        dst.scale = clamp(dst.scale*src.scale, 1/8.0f, 8.0f);
    }
    if(diff & VSLOTBIT(VSLOT_ROTATION))
    {
        dst.rotation = clamp(dst.rotation + src.rotation, 0, 7);
        if(!dst.offset.iszero()) clampvslotoffset(dst, slot);
    }
    if(diff & VSLOTBIT(VSLOT_ANGLE)) dst.angle.add(src.angle);
    if(diff & VSLOTBIT(VSLOT_OFFSET))
    {
        dst.offset.add(src.offset);
        clampvslotoffset(dst, slot);
    }
    if(diff & VSLOTBIT(VSLOT_SCROLL)) dst.scroll.add(src.scroll);
    if(diff & VSLOTBIT(VSLOT_LAYER)) dst.layer = src.layer;
    if(diff & VSLOTBIT(VSLOT_ALPHA))
    {
        dst.alphafront = src.alphafront;
        dst.alphaback = src.alphaback;
    }
    if(diff & VSLOTBIT(VSLOT_COLOR)) dst.colorscale.mul(src.colorscale);
    if(diff & VSLOTBIT(VSLOT_PALETTE))
    {
        dst.palette = src.palette;
        dst.palindex = src.palindex;
    }
    if(diff & VSLOTBIT(VSLOT_COAST)) dst.coastscale = src.coastscale;
    if(diff & VSLOTBIT(VSLOT_REFRACT))
    {
        dst.refractscale *= src.refractscale;
        dst.refractcolor.mul(src.refractcolor);
    }
    if(diff & VSLOTBIT(VSLOT_DETAIL)) dst.detail = src.detail;
    if(diff & VSLOTBIT(VSLOT_SHADOW)) dst.shadow = src.shadow;
    copygrass(dst, src, diff);
    if(diff & VSLOTBIT(VSLOT_TOUCHTEXFADE)) dst.touchtexfade = src.touchtexfade;
    if(diff & VSLOTBIT(VSLOT_TOUCHTEXBY)) dst.touchtexby = src.touchtexby;
    if(diff & VSLOTBIT(VSLOT_TOUCHTEX)) dst.touchtex = src.touchtex;
}

void mergevslot(VSlot &dst, const VSlot &src, const VSlot &delta)
{
    dst.changed = src.changed | delta.changed;
    propagatevslot(dst, src, VSLOTALL);
    mergevslot(dst, delta, delta.changed, src.slot);
}

static VSlot *reassignvslot(Slot &owner, VSlot *vs)
{
    vs->reset();
    owner.variants = vs;
    while(vs)
    {
        vs->slot = &owner;
        vs->linked = false;
        vs = vs->next;
    }
    return owner.variants;
}

static VSlot *emptyvslot(Slot &owner)
{
    int offset = 0;
    loopvrev(slots) if(slots[i]->variants) { offset = slots[i]->variants->index + 1; break; }
    for(int i = offset; i < vslots.length(); i++) if(!vslots[i]->changed) return reassignvslot(owner, vslots[i]);
    return vslots.add(new VSlot(&owner, vslots.length()));
}

VSlot &Slot::emptyvslot()
{
    return *::emptyvslot(*this);
}

static bool comparevslot(const VSlot &dst, const VSlot &src, vslotmask diff)
{
    if(diff & VSLOTBIT(VSLOT_SHPARAM))
    {
        if(src.params.length() != dst.params.length()) return false;
        loopv(src.params)
        {
            const SlotShaderParam &sp = src.params[i], &dp = dst.params[i];
            if(sp.name != dp.name || sp.palette != dp.palette || sp.palindex != dp.palindex || memcmp(sp.val, dp.val, sizeof(sp.val))) return false;
        }
    }
    if(diff & VSLOTBIT(VSLOT_SCALE) && dst.scale != src.scale) return false;
    if(diff & VSLOTBIT(VSLOT_ROTATION) && dst.rotation != src.rotation) return false;
    if(diff & VSLOTBIT(VSLOT_ANGLE) && dst.angle != src.angle) return false;
    if(diff & VSLOTBIT(VSLOT_OFFSET) && dst.offset != src.offset) return false;
    if(diff & VSLOTBIT(VSLOT_SCROLL) && dst.scroll != src.scroll) return false;
    if(diff & VSLOTBIT(VSLOT_LAYER) && dst.layer != src.layer) return false;
    if(diff & VSLOTBIT(VSLOT_ALPHA) && (dst.alphafront != src.alphafront || dst.alphaback != src.alphaback)) return false;
    if(diff & VSLOTBIT(VSLOT_COLOR) && dst.colorscale != src.colorscale) return false;
    if(diff & VSLOTBIT(VSLOT_PALETTE) && (dst.palette != src.palette || dst.palindex != src.palindex)) return false;
    if(diff & VSLOTBIT(VSLOT_COAST) && dst.coastscale != src.coastscale) return false;
    if(diff & VSLOTBIT(VSLOT_REFRACT) && (dst.refractscale != src.refractscale || dst.refractcolor != src.refractcolor)) return false;
    if(diff & VSLOTBIT(VSLOT_DETAIL) && dst.detail != src.detail) return false;
    if(diff & VSLOTBIT(VSLOT_SHADOW) && dst.shadow != src.shadow) return false;
    if(!comparegrass(dst, src, diff)) return false;
    if(diff & VSLOTBIT(VSLOT_TOUCHTEXFADE) && dst.touchtexfade != src.touchtexfade) return false;
    if(diff & VSLOTBIT(VSLOT_TOUCHTEXBY) && dst.touchtexby != src.touchtexby) return false;
    if(diff & VSLOTBIT(VSLOT_TOUCHTEX) && dst.touchtex != src.touchtex) return false;
    return true;
}

#define MAXVSLOTREFDEPTH 4

static void packvslot(vector<uchar> &buf, const VSlot &src, int depth);

// a layer or detail that is itself changed is sent as its slot and changes, as only an unchanged slot's index is the same for everyone
static void packvslotref(vector<uchar> &buf, int index, int depth)
{
    if(vslots.inrange(index) && vslots[index]->changed && vslots[index]->slot && depth < MAXVSLOTREFDEPTH)
    {
        putint(buf, -1 - vslots[index]->slot->index);
        packvslot(buf, *vslots[index], depth + 1);
    }
    else putint(buf, vslots.inrange(index) && !vslots[index]->changed ? index : 0);
}

static void packvslot(vector<uchar> &buf, const VSlot &src, int depth)
{
    const VSlotGrass &g = src.getgrass();
    if(src.changed & VSLOTBIT(VSLOT_SHPARAM))
    {
        loopv(src.params)
        {
            const SlotShaderParam &p = src.params[i];
            buf.put(VSLOT_SHPARAM);
            sendstring(p.name, buf);
            loopj(4) putfloat(buf, p.val[j]);
            putint(buf, p.palette);
            putint(buf, p.palindex);
        }
    }
    if(src.changed & VSLOTBIT(VSLOT_SCALE))
    {
        buf.put(VSLOT_SCALE);
        putfloat(buf, src.scale);
    }
    if(src.changed & VSLOTBIT(VSLOT_ROTATION))
    {
        buf.put(VSLOT_ROTATION);
        putint(buf, src.rotation);
    }
    if(src.changed & VSLOTBIT(VSLOT_ANGLE))
    {
        buf.put(VSLOT_ANGLE);
        putfloat(buf, src.angle.x);
        putfloat(buf, src.angle.y);
        putfloat(buf, src.angle.z);
    }
    if(src.changed & VSLOTBIT(VSLOT_OFFSET))
    {
        buf.put(VSLOT_OFFSET);
        putint(buf, src.offset.x);
        putint(buf, src.offset.y);
    }
    if(src.changed & VSLOTBIT(VSLOT_SCROLL))
    {
        buf.put(VSLOT_SCROLL);
        putfloat(buf, src.scroll.x);
        putfloat(buf, src.scroll.y);
    }
    if(src.changed & VSLOTBIT(VSLOT_LAYER))
    {
        buf.put(VSLOT_LAYER);
        packvslotref(buf, src.layer, depth);
    }
    if(src.changed & VSLOTBIT(VSLOT_ALPHA))
    {
        buf.put(VSLOT_ALPHA);
        putfloat(buf, src.alphafront);
        putfloat(buf, src.alphaback);
    }
    if(src.changed & VSLOTBIT(VSLOT_COLOR))
    {
        buf.put(VSLOT_COLOR);
        putfloat(buf, src.colorscale.r);
        putfloat(buf, src.colorscale.g);
        putfloat(buf, src.colorscale.b);
    }
    if(src.changed & VSLOTBIT(VSLOT_PALETTE))
    {
        buf.put(VSLOT_PALETTE);
        putint(buf, src.palette);
        putint(buf, src.palindex);
    }
    if(src.changed & VSLOTBIT(VSLOT_COAST))
    {
        buf.put(VSLOT_COAST);
        putfloat(buf, src.coastscale);
    }
    if(src.changed & VSLOTBIT(VSLOT_REFRACT))
    {
        buf.put(VSLOT_REFRACT);
        putfloat(buf, src.refractscale);
        putfloat(buf, src.refractcolor.r);
        putfloat(buf, src.refractcolor.g);
        putfloat(buf, src.refractcolor.b);
    }
    if(src.changed & VSLOTBIT(VSLOT_DETAIL))
    {
        buf.put(VSLOT_DETAIL);
        packvslotref(buf, src.detail, depth);
    }
    if(src.changed & VSLOTBIT(VSLOT_SHADOW))
    {
        buf.put(VSLOT_SHADOW);
        putfloat(buf, src.shadow);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSCOLOURROOT))
    {
        buf.put(VSLOT_GRASSCOLOURROOT);
        putint(buf, g.colours[0]);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSCOLOURMIDDLE))
    {
        buf.put(VSLOT_GRASSCOLOURMIDDLE);
        putint(buf, g.colours[1]);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSCOLOURTIP))
    {
        buf.put(VSLOT_GRASSCOLOURTIP);
        putint(buf, g.colours[2]);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSBLEND))
    {
        buf.put(VSLOT_GRASSBLEND);
        putfloat(buf, g.blend);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSDENSITY))
    {
        buf.put(VSLOT_GRASSDENSITY);
        putfloat(buf, g.density);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSWIDTH))
    {
        buf.put(VSLOT_GRASSWIDTH);
        putfloat(buf, g.width);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSHEIGHT))
    {
        buf.put(VSLOT_GRASSHEIGHT);
        putint(buf, g.height);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSSPEC))
    {
        buf.put(VSLOT_GRASSSPEC);
        putfloat(buf, g.spec);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSNORMALBLEND))
    {
        buf.put(VSLOT_GRASSNORMALBLEND);
        putfloat(buf, g.normalblend);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSRECOVER))
    {
        buf.put(VSLOT_GRASSRECOVER);
        putint(buf, g.recover);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSTRAMPLEHOLD))
    {
        buf.put(VSLOT_GRASSTRAMPLEHOLD);
        putfloat(buf, g.tramplehold);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSCASTSHADOW))
    {
        buf.put(VSLOT_GRASSCASTSHADOW);
        putint(buf, g.castshadow);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSSTIFFNESS))
    {
        buf.put(VSLOT_GRASSSTIFFNESS);
        putfloat(buf, g.stiffness);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSANIMMILLIS))
    {
        buf.put(VSLOT_GRASSANIMMILLIS);
        putint(buf, g.animmillis);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSANIMSCALE))
    {
        buf.put(VSLOT_GRASSANIMSCALE);
        putfloat(buf, g.animscale);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSVARIATION))
    {
        buf.put(VSLOT_GRASSVARIATION);
        putfloat(buf, g.variation);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSMOTTLE))
    {
        buf.put(VSLOT_GRASSMOTTLE);
        putfloat(buf, g.mottle);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSMOTTLESIZE))
    {
        buf.put(VSLOT_GRASSMOTTLESIZE);
        putint(buf, g.mottlesize);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSBLADETAPER))
    {
        buf.put(VSLOT_GRASSBLADETAPER);
        putfloat(buf, g.bladetaper);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSFRONDRIBBONS))
    {
        buf.put(VSLOT_GRASSFRONDRIBBONS);
        putint(buf, g.frondribbons);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSFRONDWAVES))
    {
        buf.put(VSLOT_GRASSFRONDWAVES);
        putfloat(buf, g.frondwaves);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSFRONDSWING))
    {
        buf.put(VSLOT_GRASSFRONDSWING);
        putfloat(buf, g.frondswing);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSFRONDRUFFLE))
    {
        buf.put(VSLOT_GRASSFRONDRUFFLE);
        putfloat(buf, g.frondruffle);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSFRONDRIPPLE))
    {
        buf.put(VSLOT_GRASSFRONDRIPPLE);
        putfloat(buf, g.frondripple);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSELEMENTS))
    {
        buf.put(VSLOT_GRASSELEMENTS);
        putint(buf, g.elements);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSSCORCHHOLD))
    {
        buf.put(VSLOT_GRASSSCORCHHOLD);
        putint(buf, g.scorchhold);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSSCORCHREGROW))
    {
        buf.put(VSLOT_GRASSSCORCHREGROW);
        putint(buf, g.scorchregrow);
    }
    if(src.changed & VSLOTBIT(VSLOT_TOUCHTEXFADE))
    {
        buf.put(VSLOT_TOUCHTEXFADE);
        putint(buf, src.touchtexfade);
    }
    if(src.changed & VSLOTBIT(VSLOT_TOUCHTEXBY))
    {
        buf.put(VSLOT_TOUCHTEXBY);
        putint(buf, src.touchtexby);
    }
    if(src.changed & VSLOTBIT(VSLOT_TOUCHTEX))
    {
        buf.put(VSLOT_TOUCHTEX);
        packvslotref(buf, src.touchtex, depth);
    }
    if(src.changed & VSLOTBIT(VSLOT_GRASSBLADESHAPE))
    {
        buf.put(VSLOT_GRASSBLADESHAPE);
        putint(buf, g.bladeshape);
    }
    loopi(GRASSHEADS)
    {
        if(src.changed & VSLOTBIT(VSLOT_GRASSHEADSHAPE + i))
        {
            buf.put(VSLOT_GRASSHEADSHAPE + i);
            putint(buf, g.heads[i].shape);
        }
        if(src.changed & VSLOTBIT(VSLOT_GRASSHEADCOLOUR + i))
        {
            buf.put(VSLOT_GRASSHEADCOLOUR + i);
            putint(buf, g.heads[i].colour);
        }
        if(src.changed & VSLOTBIT(VSLOT_GRASSHEADSHARE + i))
        {
            buf.put(VSLOT_GRASSHEADSHARE + i);
            putfloat(buf, g.heads[i].share);
        }
        if(src.changed & VSLOTBIT(VSLOT_GRASSHEADSIZE + i))
        {
            buf.put(VSLOT_GRASSHEADSIZE + i);
            putfloat(buf, g.heads[i].size);
        }
        if(src.changed & VSLOTBIT(VSLOT_GRASSHEADVARIANCE + i))
        {
            buf.put(VSLOT_GRASSHEADVARIANCE + i);
            putfloat(buf, g.heads[i].variance);
        }
        if(src.changed & VSLOTBIT(VSLOT_GRASSHEADSTIFFNESS + i))
        {
            buf.put(VSLOT_GRASSHEADSTIFFNESS + i);
            putfloat(buf, g.heads[i].stiffness);
        }
        if(src.changed & VSLOTBIT(VSLOT_GRASSHEADSTALKHEIGHT + i))
        {
            buf.put(VSLOT_GRASSHEADSTALKHEIGHT + i);
            putfloat(buf, g.heads[i].stalkheight);
        }
        if(src.changed & VSLOTBIT(VSLOT_GRASSHEADSTALKWIDTH + i))
        {
            buf.put(VSLOT_GRASSHEADSTALKWIDTH + i);
            putfloat(buf, g.heads[i].stalkwidth);
        }
        if(src.changed & VSLOTBIT(VSLOT_GRASSHEADSTALKTAPER + i))
        {
            buf.put(VSLOT_GRASSHEADSTALKTAPER + i);
            putfloat(buf, g.heads[i].stalktaper);
        }
        if(src.changed & VSLOTBIT(VSLOT_GRASSHEADACCENT + i))
        {
            buf.put(VSLOT_GRASSHEADACCENT + i);
            putint(buf, g.heads[i].accent);
        }
        if(src.changed & VSLOTBIT(VSLOT_GRASSHEADSTALKSHAPE + i))
        {
            buf.put(VSLOT_GRASSHEADSTALKSHAPE + i);
            putint(buf, g.heads[i].stalkshape);
        }
    }
    buf.put(0xFF);
}

void packvslot(vector<uchar> &buf, const VSlot &src) { packvslot(buf, src, 0); }

void packvslot(vector<uchar> &buf, int index)
{
    if(vslots.inrange(index)) packvslot(buf, *vslots[index]);
    else buf.put(0xFF);
}

void packvslot(vector<uchar> &buf, const VSlot *vs)
{
    if(vs) packvslot(buf, *vs);
    else buf.put(0xFF);
}

static int noautocompact = 0;

static bool unpackvslot(ucharbuf &buf, VSlot &dst, bool delta, bool insert, int depth);

// a float from someone else's edit that isn't a number, or is infinite, counts as none, as rendering and the clamps after can't use it
static float getfinite(ucharbuf &buf)
{
    float f = getfloat(buf);
    return isfinite(f) ? f : 0.0f;
}

static bool unpackvslotref(ucharbuf &buf, int &index, bool insert, int depth)
{
    int tex = getint(buf);
    if(tex >= 0)
    {
        index = vslots.inrange(tex) ? tex : 0;
        return true;
    }
    VSlot ds;
    if(depth >= MAXVSLOTREFDEPTH || !unpackvslot(buf, ds, false, insert, depth + 1)) return false;
    index = 0;
    int slot = -1 - tex;
    if(!slots.inrange(slot)) return true;
    VSlot &vs = *lookupslot(slot, false).variants;
    if(vs.index < 0 || vs.index == DEFAULT_SKY) return true;
    // compacting now would drop the slots already found for this one
    noautocompact++;
    VSlot *edit = insert ? editvslot(vs, ds) : findvslot(*vs.slot, vs, ds);
    noautocompact--;
    if(edit) index = edit->index;
    return true;
}

bool unpackvslot(ucharbuf &buf, VSlot &dst, bool delta, bool insert) { return unpackvslot(buf, dst, delta, insert, 0); }

static bool unpackvslot(ucharbuf &buf, VSlot &dst, bool delta, bool insert, int depth)
{
    while(buf.remaining())
    {
        int changed = buf.get();
        if(changed >= 0x80) break;
        switch(changed)
        {
            case VSLOT_SHPARAM:
            {
                string name;
                getstring(name, buf);
                SlotShaderParam p = { name[0] ? getshaderparamname(name) : NULL, -1, 0, 0, 0, { 0, 0, 0, 0 } };
                loopi(4) p.val[i] = getfinite(buf);
                p.palette = getint(buf);
                p.palindex = getint(buf);
                if(p.name) dst.params.add(p);
                break;
            }
            case VSLOT_SCALE:
                dst.scale = getfinite(buf);
                if(dst.scale <= 0) dst.scale = 1;
                else if(!delta) dst.scale = clamp(dst.scale, 1/8.0f, 8.0f);
                break;
            case VSLOT_ROTATION:
                dst.rotation = getint(buf);
                if(!delta) dst.rotation = clamp(dst.rotation, 0, 7);
                break;
            case VSLOT_ANGLE:
                dst.angle.x = getfinite(buf);
                dst.angle.y = getfinite(buf);
                dst.angle.z = getfinite(buf);
                break;
            case VSLOT_OFFSET:
                dst.offset.x = getint(buf);
                dst.offset.y = getint(buf);
                if(!delta) dst.offset.max(0);
                break;
            case VSLOT_SCROLL:
                dst.scroll.x = getfinite(buf);
                dst.scroll.y = getfinite(buf);
                break;
            case VSLOT_LAYER:
                if(!unpackvslotref(buf, dst.layer, insert, depth)) return false;
                break;
            case VSLOT_ALPHA:
                dst.alphafront = clamp(getfinite(buf), 0.0f, 1.0f);
                dst.alphaback = clamp(getfinite(buf), 0.0f, 1.0f);
                break;
            case VSLOT_COLOR:
                dst.colorscale.r = clamp(getfinite(buf), 0.0f, 2.0f);
                dst.colorscale.g = clamp(getfinite(buf), 0.0f, 2.0f);
                dst.colorscale.b = clamp(getfinite(buf), 0.0f, 2.0f);
                break;
            case VSLOT_PALETTE:
                dst.palette = max(getint(buf), 0);
                dst.palindex = max(getint(buf), 0);
                break;
            case VSLOT_COAST:
                dst.coastscale = clamp(getfinite(buf), 0.0f, 1000.0f);
                break;
            case VSLOT_REFRACT:
                dst.refractscale = clamp(getfinite(buf), 0.0f, 1.0f);
                dst.refractcolor.r = clamp(getfinite(buf), 0.0f, 1.0f);
                dst.refractcolor.g = clamp(getfinite(buf), 0.0f, 1.0f);
                dst.refractcolor.b = clamp(getfinite(buf), 0.0f, 1.0f);
                break;
            case VSLOT_DETAIL:
                if(!unpackvslotref(buf, dst.detail, insert, depth)) return false;
                break;
            case VSLOT_SHADOW:
                dst.shadow = getfinite(buf);
                break;
            case VSLOT_GRASSCOLOURROOT:
                dst.editgrass().colours[0] = clampgrasscolour(getint(buf));
                break;
            case VSLOT_GRASSCOLOURMIDDLE:
                dst.editgrass().colours[1] = clampgrasscolour(getint(buf));
                break;
            case VSLOT_GRASSCOLOURTIP:
                dst.editgrass().colours[2] = clampgrasscolour(getint(buf));
                break;
            case VSLOT_GRASSBLEND:
                dst.editgrass().blend = clamp(getfinite(buf), 0.0f, 1.0f);
                break;
            case VSLOT_GRASSDENSITY:
                dst.editgrass().density = clamp(getfinite(buf), 0.0f, 16.0f);
                break;
            case VSLOT_GRASSWIDTH:
                dst.editgrass().width = clamp(getfinite(buf), 0.0f, 8.0f);
                break;
            case VSLOT_GRASSHEIGHT:
                dst.editgrass().height = clamp(getint(buf), 0, 64);
                break;
            case VSLOT_GRASSSPEC:
                dst.editgrass().spec = clampgrassmap(getfinite(buf));
                break;
            case VSLOT_GRASSNORMALBLEND:
                dst.editgrass().normalblend = clampgrassmap(getfinite(buf));
                break;
            case VSLOT_GRASSRECOVER:
                dst.editgrass().recover = clamp(getint(buf), 0, 60000);
                break;
            case VSLOT_GRASSTRAMPLEHOLD:
                dst.editgrass().tramplehold = clampgrassmap(getfinite(buf));
                break;
            case VSLOT_GRASSCASTSHADOW:
                dst.editgrass().castshadow = clamp(getint(buf), 0, 2);
                break;
            case VSLOT_GRASSSTIFFNESS:
                dst.editgrass().stiffness = clampgrassmap(getfinite(buf));
                break;
            case VSLOT_GRASSANIMMILLIS:
                dst.editgrass().animmillis = clamp(getint(buf), 0, 60000);
                break;
            case VSLOT_GRASSANIMSCALE:
                dst.editgrass().animscale = clampgrassmap(getfinite(buf));
                break;
            case VSLOT_GRASSVARIATION:
                dst.editgrass().variation = clampgrassmap(getfinite(buf));
                break;
            case VSLOT_GRASSMOTTLE:
                dst.editgrass().mottle = clampgrassmap(getfinite(buf));
                break;
            case VSLOT_GRASSMOTTLESIZE:
                dst.editgrass().mottlesize = clampgrassmottlesize(getint(buf));
                break;
            case VSLOT_GRASSBLADETAPER:
                dst.editgrass().bladetaper = clampgrassmap(getfinite(buf));
                break;
            case VSLOT_GRASSFRONDRIBBONS:
                dst.editgrass().frondribbons = clampgrassfrondribbons(getint(buf));
                break;
            case VSLOT_GRASSFRONDWAVES:
                dst.editgrass().frondwaves = clampgrassfrondrate(getfinite(buf));
                break;
            case VSLOT_GRASSFRONDSWING:
                dst.editgrass().frondswing = clampgrassfrondswing(getfinite(buf));
                break;
            case VSLOT_GRASSFRONDRUFFLE:
                dst.editgrass().frondruffle = clampgrassmap(getfinite(buf));
                break;
            case VSLOT_GRASSFRONDRIPPLE:
                dst.editgrass().frondripple = clampgrassfrondrate(getfinite(buf));
                break;
            case VSLOT_GRASSELEMENTS:
                dst.editgrass().elements = clampgrasselements(getint(buf));
                break;
            case VSLOT_GRASSSCORCHHOLD:
                dst.editgrass().scorchhold = clampgrassscorchhold(getint(buf));
                break;
            case VSLOT_GRASSSCORCHREGROW:
                dst.editgrass().scorchregrow = clampgrassscorchregrow(getint(buf));
                break;
            case VSLOT_TOUCHTEXFADE:
                dst.touchtexfade = clamptouchtexfade(getint(buf));
                break;
            case VSLOT_TOUCHTEXBY:
                dst.touchtexby = clamptouchtexby(getint(buf));
                break;
            case VSLOT_TOUCHTEX:
                if(!unpackvslotref(buf, dst.touchtex, insert, depth)) return false;
                break;
            case VSLOT_GRASSBLADESHAPE:
                dst.editgrass().bladeshape = clampgrassbladeshape(getint(buf));
                break;
            default:
                if(changed >= VSLOT_GRASSHEADSHAPE && changed < VSLOT_GRASSHEADSHAPE + GRASSHEADS)
                    dst.editgrass().heads[changed - VSLOT_GRASSHEADSHAPE].shape = clampgrassheadshape(getint(buf));
                else if(changed >= VSLOT_GRASSHEADCOLOUR && changed < VSLOT_GRASSHEADCOLOUR + GRASSHEADS)
                    dst.editgrass().heads[changed - VSLOT_GRASSHEADCOLOUR].colour = clampgrasscolour(getint(buf));
                else if(changed >= VSLOT_GRASSHEADSHARE && changed < VSLOT_GRASSHEADSHARE + GRASSHEADS)
                    dst.editgrass().heads[changed - VSLOT_GRASSHEADSHARE].share = clamp(getfinite(buf), 0.0f, 1.0f);
                else if(changed >= VSLOT_GRASSHEADSIZE && changed < VSLOT_GRASSHEADSIZE + GRASSHEADS)
                    dst.editgrass().heads[changed - VSLOT_GRASSHEADSIZE].size = clamp(getfinite(buf), 0.1f, 3.0f);
                else if(changed >= VSLOT_GRASSHEADVARIANCE && changed < VSLOT_GRASSHEADVARIANCE + GRASSHEADS)
                    dst.editgrass().heads[changed - VSLOT_GRASSHEADVARIANCE].variance = clamp(getfinite(buf), 0.0f, 1.0f);
                else if(changed >= VSLOT_GRASSHEADSTIFFNESS && changed < VSLOT_GRASSHEADSTIFFNESS + GRASSHEADS)
                    dst.editgrass().heads[changed - VSLOT_GRASSHEADSTIFFNESS].stiffness = clampgrassmap(getfinite(buf));
                else if(changed >= VSLOT_GRASSHEADSTALKHEIGHT && changed < VSLOT_GRASSHEADSTALKHEIGHT + GRASSHEADS)
                    dst.editgrass().heads[changed - VSLOT_GRASSHEADSTALKHEIGHT].stalkheight = clampgrassstalk(getfinite(buf));
                else if(changed >= VSLOT_GRASSHEADSTALKWIDTH && changed < VSLOT_GRASSHEADSTALKWIDTH + GRASSHEADS)
                    dst.editgrass().heads[changed - VSLOT_GRASSHEADSTALKWIDTH].stalkwidth = clampgrassstalk(getfinite(buf));
                else if(changed >= VSLOT_GRASSHEADSTALKTAPER && changed < VSLOT_GRASSHEADSTALKTAPER + GRASSHEADS)
                    dst.editgrass().heads[changed - VSLOT_GRASSHEADSTALKTAPER].stalktaper = clampgrassmap(getfinite(buf));
                else if(changed >= VSLOT_GRASSHEADACCENT && changed < VSLOT_GRASSHEADACCENT + GRASSHEADS)
                    dst.editgrass().heads[changed - VSLOT_GRASSHEADACCENT].accent = clampgrasscolour(getint(buf));
                else if(changed >= VSLOT_GRASSHEADSTALKSHAPE && changed < VSLOT_GRASSHEADSTALKSHAPE + GRASSHEADS)
                    dst.editgrass().heads[changed - VSLOT_GRASSHEADSTALKSHAPE].stalkshape = clampgrassstalkshape(getint(buf));
                else return false;
                break;
        }
        dst.changed |= VSLOTBIT(changed);
    }
    if(buf.overread()) return false;
    return true;
}

VSlot *findvslot(Slot &slot, const VSlot &src, const VSlot &delta)
{
    for(VSlot *dst = slot.variants; dst; dst = dst->next)
    {
        if((!dst->changed || dst->changed == (src.changed | delta.changed)) &&
           comparevslot(*dst, src, src.changed & ~delta.changed) &&
           comparevslot(*dst, delta, delta.changed))
            return dst;
    }
    return NULL;
}

static VSlot *clonevslot(const VSlot &src, const VSlot &delta)
{
    VSlot *dst = vslots.add(new VSlot(src.slot, vslots.length()));
    dst->changed = src.changed | delta.changed;
    propagatevslot(*dst, src, VSLOTALL & ~delta.changed);
    propagatevslot(*dst, delta, delta.changed, true);
    return dst;
}

static Slot *cloneslot(const Slot &src)
{
    Slot *dst = slots.add(new Slot(slots.length()));

    dst->smooth      = src.smooth;
    dst->shader      = src.shader;
    dst->loaded      = false;
    dst->texmask     = src.texmask;
    dst->tags        = src.tags ? newstring(src.tags) : NULL;
    dst->group       = src.group ? newstring(src.group) : NULL;

    loopv(src.sts)
    {
        Slot::Tex &t = dst->sts.add();
        t.type = src.sts[i].type;
        t.setname(src.sts[i].name);
    }

    loopv(src.params)
    {
        SlotShaderParam &p = dst->params.add();
        p.name     = newstring(src.params[i].name);
        p.loc      = src.params[i].loc;
        p.flags    = src.params[i].flags;
        p.palette  = src.params[i].palette;
        p.palindex = src.params[i].palindex;
        memcpy(p.val, src.params[i].val, sizeof(p.val));
    }

    VSlot &vs  = dst->emptyvslot();
    VSlot &vs2 = src.variants[0];
    propagatevslot(vs, vs2, VSLOTALL);

    return dst;
}

ICOMMAND(0, cloneslot, "i", (int *n),
{
    if(!slots.inrange(*n)) return;
    intret(cloneslot(*slots[*n])->index);
});

VAR(IDF_PERSIST, autocompactvslots, 0, 256, 0x10000);

VSlot *editvslot(const VSlot &src, const VSlot &delta)
{
    VSlot *exists = findvslot(*src.slot, src, delta);
    if(exists) return exists;
    if(vslots.length()>=0x10000)
    {
        if(!noautocompact)
        {
            compactvslots();
            allchanged();
        }
        if(vslots.length()>=0x10000) return NULL;
    }
    if(autocompactvslots && ++clonedvslots >= autocompactvslots && !noautocompact)
    {
        compactvslots();
        allchanged();
    }
    return clonevslot(src, delta);
}

static void fixinsidefaces(cube *c, const ivec &o, int size, int tex)
{
    loopi(8)
    {
        ivec co(i, o, size);
        if(c[i].children) fixinsidefaces(c[i].children, co, size>>1, tex);
        else loopj(6) if(!visibletris(c[i], j, co, size))
            c[i].texture[j] = tex;
    }
}

// other players run it on the same map, with the texture sent as its slot and changes when it is a changed one
void mpfixinsidefaces(int tex, bool local)
{
    if(!tex || !vslots.inrange(tex)) tex = DEFAULT_GEOM;
    if(local) client::edittrigger(sel, EDIT_FIXINSIDEFACES, tex);
    fixinsidefaces(worldroot, ivec(0, 0, 0), worldsize>>1, tex);
    allchanged();
}

ICOMMAND(0, fixinsidefaces, "i", (int *tex), if(!noedit(true)) mpfixinsidefaces(*tex, true));

extern const namemap slottexs[] =
{
    {"0", TEX_DIFFUSE},
    {"1", TEX_UNKNOWN},

    {"c", TEX_DIFFUSE},
    {"u", TEX_UNKNOWN},
    {"n", TEX_NORMAL},
    {"g", TEX_GLOW},
    {"s", TEX_SPEC},
    {"z", TEX_DEPTH},
    {"a", TEX_ALPHA},
    {"e", TEX_ENVMAP},
    {"v", TEX_DISPMAP}
};

int findslottex(char *name, bool tryint)
{
    loopi(sizeof(slottexs)/sizeof(slottexs[0])) if(!strcmp(slottexs[i].name, name)) { return slottexs[i].id; }
    return tryint && isnumeric(*name) ? atoi(name) : -1;
}

const char *findtexturetypename(int type)
{
    loopi(sizeof(slottexs)/sizeof(slottexs[0])) if(slottexs[i].id == type) { return slottexs[i].name; }
    return NULL;
}

void remtexture(char *type)
{
    if(!slotedit || !defslot) return;

    Slot &s = *defslot;
    int tnum = findslottex(type);
    int stidx = findstidx(s, tnum);

    s.loaded = false;
    s.texmask &= ~(1<<tnum);

    if(stidx >= 0) s.removetex(stidx);
}
COMMAND(0, remtexture, "s");

void texture(char *type, char *name, int *rot, int *xoffset, int *yoffset, float *scale)
{
    int tnum = findslottex(type), matslot = -1;

    if(!slotedit)
    {
        if(tnum == TEX_DIFFUSE)
        {
            if(slots.length() >= 0x10000) return;
            defslot = slots.add(new Slot(slots.length()));
            defslot->group = curtexgroup && curtexgroup[0] ? newstring(curtexgroup) : NULL;
        }
        else if(!strcmp(type, "decal"))
        {
            if(decalslots.length() >= 0x10000) return;
            tnum = TEX_DIFFUSE;
            defslot = decalslots.add(new DecalSlot(decalslots.length()));
            defslot->group = curtexgroup && curtexgroup[0] ? newstring(curtexgroup) : NULL;
        }
        else if((matslot = findmaterial(type)) >= 0)
        {
            if(materialcheck && !materialslots[matslot].sts.empty())
            {
                defslot = NULL;
                return;
            }
            tnum = TEX_DIFFUSE;
            defslot = &materialslots[matslot];
            defslot->reset();
        }
    }

    if(!defslot)
    {
        if(!materialcheck) conoutf(colourred, "No default slot set for texture (%s)", name);
        return;
    }
    else if(tnum < 0) tnum = TEX_UNKNOWN;
    if(materialcheck && matslot < 0) return;
    Slot &s = *defslot;
    s.loaded = false;
    s.texmask |= 1<<tnum;

    int stidx = -1;
    if(slotedit) stidx = findstidx(s, tnum);

    if(s.sts.length() >= TEX_MAX && stidx < 0) conoutf(colourred, "Warning: too many textures, [%d] %s (%d)", slots.length()-1, name, matslot);
    Slot::Tex &st = stidx < 0 ? s.sts.add() : s.sts[stidx];
    st.type = tnum;
    string stname;
    copystring(stname, name);
    path(stname);
    st.setname(stname);

    if(tnum == TEX_DIFFUSE && !slotedit)
    {
        setslotshader(s);
        VSlot &vs = s.emptyvslot();
        vs.rotation = clamp(*rot, 0, 7);
        vs.offset = ivec2(*xoffset, *yoffset).max(0);
        vs.scale = *scale <= 0 ? 1 : *scale;
        propagatevslot(&vs, VSLOTALL);
    }
}
COMMAND(IDF_SAFE, texture, "ssiiif");

ICOMMAND(IDF_SAFE, texgroup, "s", (char *group), group[0] ? curtexgroup = newstring(group) : NULL);
ICOMMAND(IDF_SAFE, gettexgroup, "ii", (int *index, int *decal),
{
    VSlot &vs = universallookup(*index, *decal);
    result(vs.slot->group ? vs.slot->group : "");
});

int clampgrasscolour(int colour) { return clamp(colour, int(PC(LAST)), 0xFFFFFF); }
int clampgrassbladeshape(int shape) { return clamp(shape, 0, 255); }
int clampgrassstalkshape(int shape) { return clamp(shape, -1, 255); }
int clampgrassheadshape(int shape) { return clamp(shape, 0, 255); }

// the colour of grass from its root up, which turns grass on, or 0 for none
void texgrasscolourroot(int *colour)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().colours[0] = clampgrasscolour(*colour);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSCOLOURROOT));
}
COMMAND(IDF_SAFE, texgrasscolourroot, "i");

// the colours grass blends to at its middle and tip, or 0 to keep the one below
void texgrasscolourmiddle(int *colour)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().colours[1] = clampgrasscolour(*colour);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSCOLOURMIDDLE));
}
COMMAND(IDF_SAFE, texgrasscolourmiddle, "i");

void texgrasscolourtip(int *colour)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().colours[2] = clampgrasscolour(*colour);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSCOLOURTIP));
}
COMMAND(IDF_SAFE, texgrasscolourtip, "i");

void texgrassblend(float *blend)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().blend = clamp(*blend, 0.0f, 1.0f);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSBLEND));
}
COMMAND(IDF_SAFE, texgrassblend, "f");

void texgrassdensity(float *density)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().density = clamp(*density, 0.0f, 16.0f);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSDENSITY));
}
COMMAND(IDF_SAFE, texgrassdensity, "f");

void texgrasswidth(float *width)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().width = clamp(*width, 0.0f, 8.0f);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSWIDTH));
}
COMMAND(IDF_SAFE, texgrasswidth, "f");

void texgrassheight(int *height)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().height = clamp(*height, 0, 64);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSHEIGHT));
}
COMMAND(IDF_SAFE, texgrassheight, "i");

// spec and normal blend take -1 to use the map's value, as 0 is a value of its own
void texgrassspec(float *spec)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().spec = clampgrassmap(*spec);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSSPEC));
}
COMMAND(IDF_SAFE, texgrassspec, "f");

void texgrassnormalblend(float *blend)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().normalblend = clampgrassmap(*blend);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSNORMALBLEND));
}
COMMAND(IDF_SAFE, texgrassnormalblend, "f");

// takes 0 to use the map's recovery time
void texgrassrecover(int *millis)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().recover = clamp(*millis, 0, 60000);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSRECOVER));
}
COMMAND(IDF_SAFE, texgrassrecover, "i");

// the share of the recovery time trampled grass stays flat, or -1 to use the map's
void texgrasstramplehold(float *hold)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().tramplehold = clampgrassmap(*hold);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSTRAMPLEHOLD));
}
COMMAND(IDF_SAFE, texgrasstramplehold, "f");

// the shadows the blades cast where grassshadow allows them, 0 = none, 1 = static, 2 = animated
void texgrasscastshadow(int *cast)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().castshadow = clamp(*cast, 0, 2);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSCASTSHADOW));
}
COMMAND(IDF_SAFE, texgrasscastshadow, "i");

// how far the blades resist leaning, the wind and trampling, 0 to 1, or -1 to use the map's
void texgrassstiffness(float *stiffness)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().stiffness = clampgrassmap(*stiffness);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSSTIFFNESS));
}
COMMAND(IDF_SAFE, texgrassstiffness, "f");

// the period of the wind's gusts through the blades, or 0 to use the map's
void texgrassanimmillis(int *millis)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().animmillis = clamp(*millis, 0, 60000);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSANIMMILLIS));
}
COMMAND(IDF_SAFE, texgrassanimmillis, "i");

// how far the wind bends the blades, or -1 to use the map's
void texgrassanimscale(float *scale)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().animscale = clampgrassmap(*scale);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSANIMSCALE));
}
COMMAND(IDF_SAFE, texgrassanimscale, "f");

// how far clumps and blades stray from the grass colours, or -1 to use the map's
void texgrassvariation(float *variation)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().variation = clampgrassmap(*variation);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSVARIATION));
}
COMMAND(IDF_SAFE, texgrassvariation, "f");

// how much the grass changes across the ground in broad patches, or -1 to use the map's
void texgrassmottle(float *mottle)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().mottle = clampgrassmap(*mottle);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSMOTTLE));
}
COMMAND(IDF_SAFE, texgrassmottle, "f");

// how wide the patches of grass are, or 0 to use the map's
void texgrassmottlesize(int *size)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().mottlesize = clampgrassmottlesize(*size);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSMOTTLESIZE));
}
COMMAND(IDF_SAFE, texgrassmottlesize, "i");

// how far blades narrow to their tips, from 0 not at all to 1 to a point, or -1 for the usual point
void texgrassbladetaper(float *taper)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().bladetaper = clampgrassmap(*taper);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSBLADETAPER));
}
COMMAND(IDF_SAFE, texgrassbladetaper, "f");

// how many ribbons each blade is drawn as, from 0 for a plain blade to 3
void texgrassfrondribbons(int *val)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().frondribbons = clampgrassfrondribbons(*val);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSFRONDRIBBONS));
}
COMMAND(IDF_SAFE, texgrassfrondribbons, "i");

// how many waves run up each ribbon, or -1 for the usual
void texgrassfrondwaves(float *val)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().frondwaves = clampgrassfrondrate(*val);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSFRONDWAVES));
}
COMMAND(IDF_SAFE, texgrassfrondwaves, "f");

// how far a frond's ribbons swing to each side, in ribbon widths, or -1 for the usual
void texgrassfrondswing(float *val)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().frondswing = clampgrassfrondswing(*val);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSFRONDSWING));
}
COMMAND(IDF_SAFE, texgrassfrondswing, "f");

// how much the width of a frond's ribbons ruffles, or -1 for the usual
void texgrassfrondruffle(float *val)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().frondruffle = clampgrassmap(*val);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSFRONDRUFFLE));
}
COMMAND(IDF_SAFE, texgrassfrondruffle, "f");

// how fast the waves ripple up a frond's ribbons, or -1 for the usual
void texgrassfrondripple(float *val)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().frondripple = clampgrassfrondrate(*val);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSFRONDRIPPLE));
}
COMMAND(IDF_SAFE, texgrassfrondripple, "f");

// which elements affect the grass of a slot, as bits: 1 = fire, 2 = energy, 4 = acid, or -1 for all
void texgrasselements(int *val)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().elements = clampgrasselements(*val);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSELEMENTS));
}
COMMAND(IDF_SAFE, texgrasselements, "i");

// how long scorched or wilted grass stays that way in milliseconds, or 0 for the usual
void texgrassscorchhold(int *val)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().scorchhold = clampgrassscorchhold(*val);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSSCORCHHOLD));
}
COMMAND(IDF_SAFE, texgrassscorchhold, "i");

// how long scorched or wilted grass takes to recover in milliseconds, or 0 for the usual
void texgrassscorchregrow(int *val)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().scorchregrow = clampgrassscorchregrow(*val);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSSCORCHREGROW));
}
COMMAND(IDF_SAFE, texgrassscorchregrow, "i");

// how long a touched tile of a slot's touch texture takes to fade back in milliseconds, 0 for never lit
void textouchtexfade(int *val)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->touchtexfade = clamptouchtexfade(*val);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_TOUCHTEXFADE));
}
COMMAND(IDF_SAFE, textouchtexfade, "i");

// what can light a slot's touch texture, as bits: 1 = live actors, 2 = dead ones, 4 = dropped items, 8 = shots, or -1 for all
void textouchtexby(int *val)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->touchtexby = clamptouchtexby(*val);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_TOUCHTEXBY));
}
COMMAND(IDF_SAFE, textouchtexby, "i");

// the texture shown where a slot's texture is touched, by its index like texlayer's, or 0 for none
void textouchtex(int *tex)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->touchtex = *tex < 0 ? max(slots.length()-1+*tex, 0) : *tex;
    propagatevslot(s.variants, VSLOTBIT(VSLOT_TOUCHTEX));
}
COMMAND(IDF_SAFE, textouchtex, "i");

// the shape around blades, by its place in the list of grassbladeshapedef
void texgrassbladeshape(int *shape)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->editgrass().bladeshape = clampgrassbladeshape(*shape);
    checkgrassbladeshape(s.variants->getgrass().bladeshape);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSBLADESHAPE));
}
COMMAND(IDF_SAFE, texgrassbladeshape, "i");

// the shape of the heads grown in a slot, by its place in the list of grassheadshapedef
void texgrassheadshape(int *slot, int *shape)
{
    if(!defslot || *slot < 0 || *slot >= GRASSHEADS) return;
    Slot &s = *defslot;
    s.variants->editgrass().heads[*slot].shape = clampgrassheadshape(*shape);
    checkgrassheadshape(s.variants->getgrass().heads[*slot].shape);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSHEADSHAPE + *slot));
}
COMMAND(IDF_SAFE, texgrassheadshape, "ii");

// grows the heads of a slot in this colour, negative for a pulse colour, or 0 for none
void texgrassheadcolour(int *slot, int *colour)
{
    if(!defslot || *slot < 0 || *slot >= GRASSHEADS) return;
    Slot &s = *defslot;
    s.variants->editgrass().heads[*slot].colour = clampgrasscolour(*colour);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSHEADCOLOUR + *slot));
}
COMMAND(IDF_SAFE, texgrassheadcolour, "ii");

// the share of the blades that grow the heads of a slot instead of grass, or 0 for the usual share
void texgrassheadshare(int *slot, float *share)
{
    if(!defslot || *slot < 0 || *slot >= GRASSHEADS) return;
    Slot &s = *defslot;
    s.variants->editgrass().heads[*slot].share = clamp(*share, 0.0f, 1.0f);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSHEADSHARE + *slot));
}
COMMAND(IDF_SAFE, texgrassheadshare, "if");

// how big the heads of a slot are against their usual size
void texgrassheadsize(int *slot, float *size)
{
    if(!defslot || *slot < 0 || *slot >= GRASSHEADS) return;
    Slot &s = *defslot;
    s.variants->editgrass().heads[*slot].size = clamp(*size, 0.1f, 3.0f);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSHEADSIZE + *slot));
}
COMMAND(IDF_SAFE, texgrassheadsize, "if");

// how much bigger or smaller than their size the heads of a slot may be, as a share of it
void texgrassheadvariance(int *slot, float *variance)
{
    if(!defslot || *slot < 0 || *slot >= GRASSHEADS) return;
    Slot &s = *defslot;
    s.variants->editgrass().heads[*slot].variance = clamp(*variance, 0.0f, 1.0f);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSHEADVARIANCE + *slot));
}
COMMAND(IDF_SAFE, texgrassheadvariance, "if");

// how far the heads of a slot resist the wind and trampling, or -1 for their shape's usual stiffness
void texgrassheadstiffness(int *slot, float *stiffness)
{
    if(!defslot || *slot < 0 || *slot >= GRASSHEADS) return;
    Slot &s = *defslot;
    s.variants->editgrass().heads[*slot].stiffness = clampgrassmap(*stiffness);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSHEADSTIFFNESS + *slot));
}
COMMAND(IDF_SAFE, texgrassheadstiffness, "if");

// how tall the stalks of the heads of a slot grow against their shape's usual stalk, or 0 for the usual
void texgrassheadstalkheight(int *slot, float *val)
{
    if(!defslot || *slot < 0 || *slot >= GRASSHEADS) return;
    Slot &s = *defslot;
    s.variants->editgrass().heads[*slot].stalkheight = clampgrassstalk(*val);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSHEADSTALKHEIGHT + *slot));
}
COMMAND(IDF_SAFE, texgrassheadstalkheight, "if");

// how wide the stalks of the heads of a slot are against their shape's usual stalk, or 0 for the usual
void texgrassheadstalkwidth(int *slot, float *val)
{
    if(!defslot || *slot < 0 || *slot >= GRASSHEADS) return;
    Slot &s = *defslot;
    s.variants->editgrass().heads[*slot].stalkwidth = clampgrassstalk(*val);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSHEADSTALKWIDTH + *slot));
}
COMMAND(IDF_SAFE, texgrassheadstalkwidth, "if");

// how far the stalks of the heads of a slot narrow to their tops, 0 not at all and 1 to a point, or -1 for the usual
void texgrassheadstalktaper(int *slot, float *val)
{
    if(!defslot || *slot < 0 || *slot >= GRASSHEADS) return;
    Slot &s = *defslot;
    s.variants->editgrass().heads[*slot].stalktaper = clampgrassmap(*val);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSHEADSTALKTAPER + *slot));
}
COMMAND(IDF_SAFE, texgrassheadstalktaper, "if");

// the accent of the secondary part of the heads of a slot, such as a flower's centre, or 0 for the shape's
void texgrassheadaccent(int *slot, int *colour)
{
    if(!defslot || *slot < 0 || *slot >= GRASSHEADS) return;
    Slot &s = *defslot;
    s.variants->editgrass().heads[*slot].accent = clampgrasscolour(*colour);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSHEADACCENT + *slot));
}
COMMAND(IDF_SAFE, texgrassheadaccent, "ii");

// the blade shape around the stalks of the heads of a slot, by its place in the list of grassbladeshapedef, or -1 for the head shape's
void texgrassheadstalkshape(int *slot, int *shape)
{
    if(!defslot || *slot < 0 || *slot >= GRASSHEADS) return;
    Slot &s = *defslot;
    s.variants->editgrass().heads[*slot].stalkshape = clampgrassstalkshape(*shape);
    if(s.variants->getgrass().heads[*slot].stalkshape >= 0) checkgrassbladeshape(s.variants->getgrass().heads[*slot].stalkshape);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_GRASSHEADSTALKSHAPE + *slot));
}
COMMAND(IDF_SAFE, texgrassheadstalkshape, "ii");

// the colours of the textures maps before version 58 drew grass with, from root to tip, listed in config/grass.cfg
struct grassimportcolours
{
    char *name;
    int colours[3];
};
static vector<grassimportcolours> grassimports;

ICOMMAND(0, grassimport, "siii", (char *name, int *root, int *middle, int *tip),
{
    if(!name[0]) return;
    grassimportcolours *g = NULL;
    loopv(grassimports) if(!strcasecmp(grassimports[i].name, name)) { g = &grassimports[i]; break; }
    if(!g)
    {
        g = &grassimports.add();
        g->name = newstring(name);
    }
    g->colours[0] = *root&0xFFFFFF;
    g->colours[1] = *middle&0xFFFFFF;
    g->colours[2] = *tip&0xFFFFFF;
});

// the grass settings maps before version 60 had of their own, each with its texture setting, which is unset at the value given, and its usual value
struct grassmapvar
{
    const char *name;
    int bit;
    int VSlotGrass::*intfield;
    float VSlotGrass::*floatfield;
    float unset, usual;
};
static const grassmapvar grassmapvars[] = {
    { "grassheight", VSLOT_GRASSHEIGHT, &VSlotGrass::height, NULL, 0, GRASSHEIGHT },
    { "grassdensity", VSLOT_GRASSDENSITY, NULL, &VSlotGrass::density, 0, GRASSDENSITY },
    { "grasswidth", VSLOT_GRASSWIDTH, NULL, &VSlotGrass::width, 0, GRASSWIDTH },
    { "grassblend", VSLOT_GRASSBLEND, NULL, &VSlotGrass::blend, 0, 1 },
    { "grassspec", VSLOT_GRASSSPEC, NULL, &VSlotGrass::spec, -1, 0 },
    { "grassnormalblend", VSLOT_GRASSNORMALBLEND, NULL, &VSlotGrass::normalblend, -1, GRASSNORMALBLEND },
    { "grassstiffness", VSLOT_GRASSSTIFFNESS, NULL, &VSlotGrass::stiffness, -1, 0 },
    { "grassvariation", VSLOT_GRASSVARIATION, NULL, &VSlotGrass::variation, -1, GRASSVARIATION },
    { "grassmottle", VSLOT_GRASSMOTTLE, NULL, &VSlotGrass::mottle, -1, GRASSMOTTLE },
    { "grassmottlesize", VSLOT_GRASSMOTTLESIZE, &VSlotGrass::mottlesize, NULL, 0, GRASSMOTTLESIZE },
    { "grasstramplerecover", VSLOT_GRASSRECOVER, &VSlotGrass::recover, NULL, 0, GRASSRECOVER },
    { "grasstramplehold", VSLOT_GRASSTRAMPLEHOLD, NULL, &VSlotGrass::tramplehold, -1, GRASSTRAMPLEHOLD },
    { "grasscastshadow", VSLOT_GRASSCASTSHADOW, &VSlotGrass::castshadow, NULL, 0, 0 }
};
#define NUMGRASSMAPVARS int(sizeof(grassmapvars)/sizeof(grassmapvars[0]))

// while a map from before version 59 loads, the tints its grass was multiplied by, which are folded into the colours once its
// textures are all set up: the map's own, which tints the textures without a tint of their own, then each texture's and variant's
struct grassimporter
{
    struct slottint { Slot *slot; int tint; };
    struct vslottint { VSlot *vslot; int tint; };

    int tint;
    vector<slottint> slots;
    vector<vslottint> vslots;
    float mapvars[NUMGRASSMAPVARS];

    grassimporter() { reset(); }

    void reset()
    {
        tint = 0;
        slots.setsize(0);
        vslots.setsize(0);
        loopi(NUMGRASSMAPVARS) mapvars[i] = grassmapvars[i].usual;
    }

    void setslot(Slot *slot, int colour)
    {
        loopv(slots) if(slots[i].slot == slot) { slots[i].tint = colour; return; }
        slottint &t = slots.add();
        t.slot = slot;
        t.tint = colour;
    }

    int getslot(Slot *slot) const { loopv(slots) if(slots[i].slot == slot) return slots[i].tint; return 0; }

    void setvslot(VSlot *vslot, int colour)
    {
        loopv(vslots) if(vslots[i].vslot == vslot) { vslots[i].tint = colour; return; }
        vslottint &t = vslots.add();
        t.vslot = vslot;
        t.tint = colour;
    }

    bool getvslot(VSlot *vslot, int &colour) const { loopv(vslots) if(vslots[i].vslot == vslot) { colour = vslots[i].tint; return true; } return false; }
};
static grassimporter grassimporting;

// white was no tint, and black is kept apart from none
static int grassimporttint(int colour) { return colour == 0xFFFFFF ? 0 : (colour ? clampgrasscolour(colour) : 1); }

void resetgrassimport() { grassimporting.reset(); }

bool isgrassmapvar(const char *name)
{
    loopi(NUMGRASSMAPVARS) if(!strcmp(grassmapvars[i].name, name)) return true;
    return false;
}

bool importgrassmapvar(const char *name, float val)
{
    loopi(NUMGRASSMAPVARS) if(!strcmp(grassmapvars[i].name, name))
    {
        grassimporting.mapvars[i] = val;
        return true;
    }
    return false;
}

// gives a map's grass textures the settings it had of its own, where they don't set them themselves, which their variants then inherit
static void bakegrassmapvars()
{
    loopv(slots)
    {
        Slot &s = *slots[i];
        if(!s.variants) continue;
        bool hasgrass = false;
        for(VSlot *vs = s.variants; vs && !hasgrass; vs = vs->next) hasgrass = vs->hasgrass();
        if(!hasgrass) continue;
        VSlot &vs = *s.variants;
        loopj(NUMGRASSMAPVARS)
        {
            const grassmapvar &m = grassmapvars[j];
            float val = grassimporting.mapvars[j];
            if(val == m.usual) continue;
            // a map's 0 drew no grass, where a texture's 0 means the usual
            if(m.unset == 0) val = max(val, 0.001f);
            if(m.intfield)
            {
                if(vs.getgrass().*m.intfield != int(m.unset)) continue;
                vs.editgrass().*m.intfield = m.unset == 0 ? max(int(val), 1) : int(val);
            }
            else
            {
                if(vs.getgrass().*m.floatfield != m.unset) continue;
                vs.editgrass().*m.floatfield = val;
            }
            propagatevslot(&vs, VSLOTBIT(m.bit));
        }
    }
}
void importgrasscolour(int colour) { grassimporting.tint = grassimporttint(colour); }
void importgrasstint(VSlot &vs, int colour) { grassimporting.setvslot(&vs, clampgrasscolour(colour)); }

// imports the tint a texture's grass had before map version 59
void texgrasscolour(int *colour)
{
    if(!defslot || hdr.version >= 59) return;
    grassimporting.setslot(defslot, clampgrasscolour(*colour));
}
COMMAND(IDF_SAFE, texgrasscolour, "i");

// a colour multiplied by a tint, a channel at a time, or 0 where either is a pulse colour and can't be
static int grasstinted(int colour, int tint, bool &failed)
{
    if(!colour) return 0;
    if(colour < 0 || tint < 0) { failed = true; return colour; }
    int result = 0;
    loopk(3)
    {
        int shift = 16 - k*8, c = (colour>>shift)&0xFF, t = (tint>>shift)&0xFF;
        result |= ((c*t + 127)/255)<<shift;
    }
    return result ? result : 1; // black is kept apart from none
}

// folds an old map's tints into its grass colours, the tint of a variant before its texture's, which they may inherit,
// and leaves the colours alone where a tint or colour is a pulse, which no single colour can be
void bakegrassimport()
{
    if(hdr.version < 59) loopv(slots)
    {
        Slot &s = *slots[i];
        if(!s.variants) continue;
        int slottint = grassimporting.getslot(&s);
        bool warned = false;
        for(VSlot *vs = s.variants->next; vs; vs = vs->next)
        {
            int tint = slottint;
            bool own = grassimporting.getvslot(vs, tint);
            if(own) vs->changed &= ~VSLOTBIT(VSLOT_GRASSBLADESHAPE); // where the tint was
            if(!tint)
            { // a variant without a tint keeps the colours it inherited untinted
                if(own && slottint) loopk(3) vs->changed |= VSLOTBIT(VSLOT_GRASSCOLOURROOT + k);
                continue;
            }
            int colours[3];
            bool failed = false;
            loopk(3) colours[k] = grasstinted(vs->getgrass().colours[k], tint, failed);
            if(failed)
            {
                if(!warned) scriptconoutf(colouryellow, "Warning: the grass tint of texture %d can't be folded into its pulse colours, so it is dropped", i);
                warned = true;
                continue;
            }
            // a variant's own tint covered the colours it inherited, which become its own
            loopk(3) if(own || vs->changed & VSLOTBIT(VSLOT_GRASSCOLOURROOT + k))
            {
                vs->editgrass().colours[k] = colours[k];
                vs->changed |= VSLOTBIT(VSLOT_GRASSCOLOURROOT + k);
            }
        }
        if(!slottint) continue;
        VSlot &vs = *s.variants;
        int colours[3];
        bool failed = false;
        loopk(3) colours[k] = grasstinted(vs.getgrass().colours[k], slottint, failed);
        if(failed)
        {
            if(!warned) scriptconoutf(colouryellow, "Warning: the grass tint of texture %d can't be folded into its pulse colours, so it is dropped", i);
            continue;
        }
        loopk(3) vs.editgrass().colours[k] = colours[k];
        propagatevslot(&vs, VSLOTBIT(VSLOT_GRASSCOLOURROOT) | VSLOTBIT(VSLOT_GRASSCOLOURMIDDLE) | VSLOTBIT(VSLOT_GRASSCOLOURTIP));
    }
    if(hdr.version < 60) bakegrassmapvars();
    grassimporting.reset();
}

// imports an old map's grass texture as the colours it was drawn with
void texgrass(char *name)
{
    if(!defslot || hdr.version >= 58) return;
    if(!name[0])
    {
        int none = 0;
        texgrasscolourroot(&none);
        return;
    }
    string file;
    const char *base = name;
    while(*base == '<') { const char *end = strchr(base, '>'); if(!end) break; base = end + 1; }
    copystring(file, base);
    for(char *c = file; *c; c++) if(*c == '\\') *c = '/';
    char *ext = strrchr(file, '.');
    if(ext && !strchr(ext, '/')) *ext = '\0';
    static const int defaults[3] = { GRASSCOLOUR, GRASSCOLOUR, GRASSCOLOUR };
    const int *colours = defaults;
    loopv(grassimports) if(!strcasecmp(file, grassimports[i].name)) { colours = grassimports[i].colours; break; }
    if(colours == defaults) scriptconoutf(colouryellow, "Warning: no colours known for the grass texture %s, add it to config/grass.cfg", name);
    VSlot &vs = *defslot->variants;
    grassimporting.setslot(defslot, grassimporting.tint);
    loopi(3) vs.editgrass().colours[i] = colours[i];
    propagatevslot(&vs, VSLOTBIT(VSLOT_GRASSCOLOURROOT) | VSLOTBIT(VSLOT_GRASSCOLOURMIDDLE) | VSLOTBIT(VSLOT_GRASSCOLOURTIP));
}
ICOMMAND(IDF_SAFE, texgrass, "s", (char *name), texgrass(name));
ICOMMAND(IDF_SAFE, autograss, "s", (char *name), texgrass(name));

// imports an old map's tint of its grass texture, which replaced the map's
void texgrasscolor(float r, float g, float b)
{
    if(!defslot || hdr.version >= 58 || (r <= 0 && g <= 0 && b <= 0)) return;
    grassimporting.setslot(defslot, grassimporttint((clamp(int(r*255 + 0.5f), 0, 255)<<16) | (clamp(int(g*255 + 0.5f), 0, 255)<<8) | clamp(int(b*255 + 0.5f), 0, 255)));
}
ICOMMAND(IDF_SAFE, texgrasscolor, "fff", (float *r, float *g, float *b), texgrasscolor(*r, *g, *b));

// imports the old texture repeat, where a higher scale drew more and thinner blades
void texgrassscale(int scale)
{
    if(!defslot || hdr.version >= 58 || scale <= 0) return;
    scale = min(scale, 64);
    float density = GRASSDENSITY*scale/2, width = GRASSWIDTH*2/scale;
    texgrassdensity(&density);
    texgrasswidth(&width);
}
ICOMMAND(IDF_SAFE, texgrassscale, "i", (int *scale), texgrassscale(*scale));

void texscroll(float *scrollS, float *scrollT)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->scroll = vec2(*scrollS/1000.0f, *scrollT/1000.0f);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_SCROLL));
}
COMMAND(IDF_SAFE, texscroll, "ff");

void texoffset_(int *xoffset, int *yoffset)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->offset = ivec2(*xoffset, *yoffset).max(0);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_OFFSET));
}
COMMANDN(IDF_SAFE, texoffset, texoffset_, "ii");

void texrotate_(int *rot)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->rotation = clamp(*rot, 0, 7);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_ROTATION));
}
COMMANDN(IDF_SAFE, texrotate, texrotate_, "i");

void texangle_(float *a)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->angle = vec(*a, sinf(RAD**a), cosf(RAD**a));
    propagatevslot(s.variants, VSLOTBIT(VSLOT_ANGLE));
}
COMMANDN(IDF_SAFE, texangle, texangle_, "f");

void texscale(float *scale)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->scale = *scale <= 0 ? 1 : *scale;
    propagatevslot(s.variants, VSLOTBIT(VSLOT_SCALE));
}
COMMAND(IDF_SAFE, texscale, "f");

void texlayer(int *layer)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->layer = *layer < 0 ? max(slots.length()-1+*layer, 0) : *layer;
    propagatevslot(s.variants, VSLOTBIT(VSLOT_LAYER));
}
COMMAND(IDF_SAFE, texlayer, "i");

void texdetail(int *detail)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->detail = *detail < 0 ? max(slots.length()-1+*detail, 0) : *detail;
    propagatevslot(s.variants, VSLOTBIT(VSLOT_DETAIL));
}
COMMAND(IDF_SAFE, texdetail, "i");

void texalpha(float *front, float *back)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->alphafront = clamp(*front, 0.0f, 1.0f);
    s.variants->alphaback = clamp(*back, 0.0f, 1.0f);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_ALPHA));
}
COMMAND(IDF_SAFE, texalpha, "ff");

void texcolour(float *r, float *g, float *b)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->colorscale = vec(clamp(*r, 0.0f, 2.0f), clamp(*g, 0.0f, 2.0f), clamp(*b, 0.0f, 2.0f));
    propagatevslot(s.variants, VSLOTBIT(VSLOT_COLOR));
}
COMMAND(IDF_SAFE, texcolour, "fff");

void texcoastscale(float *value)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->coastscale = clamp(*value, 0.f, 1000.f);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_COAST));
}
COMMAND(IDF_SAFE, texcoastscale, "f");

void texpalette(int *p, int *x)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->palette = max(*p, 0);
    s.variants->palindex = max(*x, 0);
    if(maploading) game::fixpalette(s.variants->palette, s.variants->palindex, hdr.gamever);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_PALETTE));
}
COMMAND(IDF_SAFE, texpalette, "ii");

void texshadow(float *shadow)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->shadow = *shadow;
    propagatevslot(s.variants, VSLOTBIT(VSLOT_SHADOW));
}
COMMAND(IDF_SAFE, texshadow, "f");

void texrefract(float *k, float *r, float *g, float *b)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.variants->refractscale = clamp(*k, 0.0f, 1.0f);
    if(s.variants->refractscale > 0 && (*r > 0 || *g > 0 || *b > 0))
        s.variants->refractcolor = vec(clamp(*r, 0.0f, 1.0f), clamp(*g, 0.0f, 1.0f), clamp(*b, 0.0f, 1.0f));
    else
        s.variants->refractcolor = vec(1, 1, 1);
    propagatevslot(s.variants, VSLOTBIT(VSLOT_REFRACT));
}
COMMAND(IDF_SAFE, texrefract, "ffff");

void texsmooth(int *id, int *angle)
{
    if(!defslot) return;
    Slot &s = *defslot;
    s.smooth = smoothangle(*id, *angle);
}
COMMAND(IDF_SAFE, texsmooth, "ib");

void textags(char *tags)
{
    if(!defslot) return;
    Slot &s = *defslot;
    DELETEA(s.tags);
    s.tags = tags[0] ? newstring(tags) : NULL;
}
ICOMMAND(IDF_SAFE, textags, "s", (char *tags), textags(tags));

void decaldepth(float *depth, float *fade)
{
    if(!defslot || defslot->type() != Slot::DECAL) return;
    DecalSlot &s = *(DecalSlot *)defslot;
    s.depth = clamp(*depth, 1e-3f, 1e3f);
    s.fade = clamp(*fade, 0.0f, s.depth);
}
COMMAND(IDF_SAFE, decaldepth, "ff");

static void addglow(ImageData &c, ImageData &g, const vec &glowcolor)
{
    if(g.bpp < 3)
    {
        readwritergbtex(c, g,
            loopk(3) dst[k] = clamp(int(dst[k]) + int(src[0]*glowcolor[k]), 0, 255);
        );
    }
    else
    {
        readwritergbtex(c, g,
            loopk(3) dst[k] = clamp(int(dst[k]) + int(src[k]*glowcolor[k]), 0, 255);
        );
    }
}

static void mergespec(ImageData &c, ImageData &s)
{
    if(s.bpp < 3)
    {
        readwritergbatex(c, s,
            dst[3] = src[0];
        );
    }
    else
    {
        readwritergbatex(c, s,
            dst[3] = (int(src[0]) + int(src[1]) + int(src[2]))/3;
        );
    }
}

static void mergedepth(ImageData &c, ImageData &z)
{
    readwritergbatex(c, z,
        dst[3] = src[0];
    );
}

static void mergealpha(ImageData &c, ImageData &s)
{
    if(s.bpp < 3)
    {
        readwritergbatex(c, s,
            dst[3] = src[0];
        );
    }
    else if(s.bpp == 3)
    {
        readwritergbatex(c, s,
            dst[3] = (int(src[0]) + int(src[1]) + int(src[2]))/3;
        );
    }
    else
    {
        readwritergbatex(c, s,
            dst[3] = src[3];
        );
    }
}

static void collapsespec(ImageData &s)
{
    ImageData d(s.w, s.h, 1);
    if(s.bpp >= 3) readwritetex(d, s, { dst[0] = (int(src[0]) + int(src[1]) + int(src[2]))/3; });
    else readwritetex(d, s, { dst[0] = src[0]; });
    s.replace(d);
}

int Slot::findtextype(int type, int last) const
{
    for(int i = last+1; i<sts.length(); i++) if((type&(1<<sts[i].type)) && sts[i].combined<0) return i;
    return -1;
}

int Slot::cancombine(int type) const
{
    switch(type)
    {
        case TEX_DIFFUSE: return texmask&((1<<TEX_SPEC)|(1<<TEX_NORMAL)) ? TEX_SPEC : TEX_ALPHA;
        case TEX_NORMAL: return texmask&(1<<TEX_DEPTH) ? TEX_DEPTH : TEX_ALPHA;
        default: return -1;
    }
}

int DecalSlot::cancombine(int type) const
{
    switch(type)
    {
        case TEX_GLOW: return TEX_SPEC;
        case TEX_NORMAL: return texmask&(1<<TEX_DEPTH) ? TEX_DEPTH : (texmask&(1<<TEX_GLOW) ? -1 : TEX_SPEC);
        default: return -1;
    }
}

bool DecalSlot::shouldpremul(int type) const
{
    switch(type)
    {
        case TEX_DIFFUSE: return true;
        default: return false;
    }
}

static void addname(vector<char> &key, Slot &slot, Slot::Tex &t, bool combined = false, const char *prefix = NULL)
{
    if(combined) key.add('&');
    if(prefix) { while(*prefix) key.add(*prefix++); }
    defformatstring(tname, "%s", t.name);
    for(const char *s = path(tname); *s; key.add(*s++));
}

static const char *const noprefix[] = { "" };

// the name a texture that's gone is saved as instead, its replacement found the way loadsurface finds the file, keeping
// any commands in front of the file name unless the replacement is a composite; colour is the redirect's tint
bool porttexture(const char *name, string &out, int *colour)
{
    if(compositename(name)) return false; // whether a composite's UI is gone is only known when it's built
    const char *file = name;
    if(file[0] == '<')
    {
        file = strrchr(file, '>');
        if(!file) return false;
        file++;
    }
    redirectprobed found;
    if(redirectprobe(file, noprefix, 1, textureexts, sizeof(textureexts)/sizeof(textureexts[0]), found) != REDIRECT_REPLACED) return false;
    if(file == name || compositename(found.replacement))
    {
        if(file != name) scriptconoutf(colouryellow, "Redirect to %s drops the texture commands of %s", found.replacement, name);
        copystring(out, found.replacement);
    }
    else formatstring(out, "%.*s%s", int(file - name), name, found.replacement);
    if(colour) *colour = found.colour;
    return true;
}

// whether a texture that's gone is one a redirect drops, with an empty replacement, rather than one it replaces
static bool texturedropped(const char *name)
{
    if(compositename(name)) return false;
    const char *file = name;
    if(file[0] == '<')
    {
        file = strrchr(file, '>');
        if(!file) return false;
        file++;
    }
    redirectprobed found;
    return redirectprobe(file, noprefix, 1, textureexts, sizeof(textureexts)/sizeof(textureexts[0]), found) == REDIRECT_DROPPED;
}

static bool texturepresent(const char *name)
{
    redirectprobed found;
    return redirectprobe(name, noprefix, 1, textureexts, sizeof(textureexts)/sizeof(textureexts[0]), found) == REDIRECT_PRESENT;
}

static void skyside(const char *base, int side, string &name) // as loadsky names each side
{
    copystring(name, base);
    char *wildcard = strchr(name, '*');
    if(wildcard)
    {
        *wildcard = '\0';
        concatstring(name, cubemapsides[side].name);
        concatstring(name, strchr(base, '*') + 1);
    }
    else
    {
        concatstring(name, "_");
        concatstring(name, cubemapsides[side].name);
    }
}

static bool skypresent(const char *base)
{
    string name;
    loopi(6)
    {
        skyside(base, i, name);
        if(!texturepresent(name)) return false;
    }
    return true;
}

// the name a sky box whose sides are gone is saved as instead: the plain base name of the first side's replacement
// when every side is there under it, otherwise that replacement with its side name made the wildcard
bool portsky(const char *base, string &out)
{
    string side, replacement;
    skyside(base, 0, side);
    if(!porttexture(side, replacement, NULL) || replacement[0] == '<') return false;
    const char *sidename = cubemapsides[0].name;
    char *pos = NULL;
    for(char *s = replacement; (s = strstr(s, sidename)); s++) pos = s;
    if(!pos) return false;
    if(pos > replacement && pos[-1] == '_')
    {
        const char *rest = pos + strlen(sidename);
        bool ext = !*rest;
        loopi(sizeof(textureexts)/sizeof(textureexts[0])) if(textureexts[i][0] && !strcmp(rest, textureexts[i])) ext = true;
        if(ext)
        {
            copystring(out, replacement, pos - replacement);
            if(skypresent(out)) return true;
        }
    }
    formatstring(out, "%.*s*%s", int(pos - replacement), replacement, pos + strlen(sidename));
    return skypresent(out);
}

// the shader a slot uses once a texture type is dropped from it, named for what the shader no longer has: a specmap
// shader becomes a spec one, and a parallax, bump, glow or alpha one loses that part of its name
static bool dropshadername(const char *name, int type, string &out)
{
    static const struct { int type; const char *find, *replace; } rules[] = {
        { TEX_SPEC, "specmap", "spec" }, { TEX_DEPTH, "parallax", "" }, { TEX_NORMAL, "bump", "" }, { TEX_NORMAL, "parallax", "" },
        { TEX_GLOW, "pulseglow", "" }, { TEX_GLOW, "glow", "" }, { TEX_ALPHA, "alpha", "" }
    };
    copystring(out, name);
    bool changed = false;
    loopi(sizeof(rules)/sizeof(rules[0])) if(rules[i].type == type)
    {
        char *pos = strstr(out, rules[i].find);
        if(!pos) continue;
        string rest;
        copystring(rest, pos + strlen(rules[i].find));
        *pos = '\0';
        concatstring(out, rules[i].replace);
        concatstring(out, rest);
        changed = true;
        if(type == TEX_GLOW) break; // pulseglow already took the glow with it
    }
    if(changed && (!strcmp(out, "world") || !strcmp(out, "decal"))) // the plain shaders are stdworld and stddecal
    {
        string plain;
        formatstring(plain, "std%s", out);
        copystring(out, plain);
    }
    return changed;
}

// takes a dropped texture type out of a slot and moves the slot to the shader without it, keeping the shader when
// there's no such shader; a normal map takes the height map with it, since the height is kept in the normal's alpha
static void dropslottexture(Slot &s, int type, const char *name)
{
    loopvrev(s.sts) if(s.sts[i].type == type) s.removetex(i);
    s.texmask &= ~(1<<type);
    string shadername;
    if(type != TEX_ENVMAP && s.shader)
    {
        if(!dropshadername(s.shader->name, type, shadername))
            scriptconoutf(colouryellow, "Dropped slot texture %s, but shader %s has nothing to drop for it", name, s.shader->name);
        else
        {
            Shader *sh = findshaderbyname(shadername);
            if(!sh) scriptconoutf(colouryellow, "Dropped slot texture %s, but there's no shader %s to replace %s", name, shadername, s.shader->name);
            else
            {
                conoutf(colourwhite, "Dropped slot texture %s, shader %s to %s", name, s.shader->name, sh->name);
                s.shader = sh;
            }
        }
    }
    else conoutf(colourwhite, "Dropped slot texture %s", name);
    if(type == TEX_NORMAL) loopvrev(s.sts) if(s.sts[i].type == TEX_DEPTH)
    {
        conoutf(colourwhite, "Dropped slot texture %s with its normal map", s.sts[i].name);
        s.removetex(i);
        s.texmask &= ~(1<<TEX_DEPTH);
    }
}

// a slot texture that's gone is saved as its replacement, and the redirect's colour tints every variant of a diffuse
// texture, which is saved with it too; one a redirect drops is left out, except the diffuse, which is the slot
static void portslot(Slot &s)
{
    for(int i = 0; i < s.sts.length();)
    {
        Slot::Tex &t = s.sts[i];
        if(t.type == TEX_DIFFUSE || !texturedropped(t.name)) { i++; continue; }
        string name;
        copystring(name, t.name);
        dropslottexture(s, t.type, name);
        i = 0; // the textures after it moved, and a normal map takes the height map too
    }
    loopv(s.sts)
    {
        Slot::Tex &t = s.sts[i];
        if(t.type == TEX_DIFFUSE && texturedropped(t.name))
        {
            scriptconoutf(colouryellow, "Redirect drops %s, but it's a slot's diffuse texture", t.name);
            continue;
        }
        string name;
        int colour = 0xFFFFFF;
        if(!porttexture(t.name, name, &colour)) continue;
        conoutf(colourwhite, "Ported slot texture %s to %s", t.name, name);
        t.setname(name);
        if(t.type == TEX_DIFFUSE && colour != 0xFFFFFF)
        {
            vec tint = bvec::hexcolor(colour).tocolor();
            for(VSlot *vs = s.variants; vs; vs = vs->next) vs->colorscale.mul(tint);
        }
    }
}

void portslots()
{
    loopv(slots) portslot(*slots[i]);
    loopv(decalslots) portslot(*decalslots[i]);
    loopi((MATF_VOLUME|MATF_INDEX)+1) portslot(materialslots[i]);
}

// water, lava and glass are left alone, as some of theirs are normal maps that don't say so
int Slot::texkind(int textype) const
{
    if(type() == MATERIAL) return TEXKIND_OTHER;
    switch(textype)
    {
        case TEX_NORMAL: return TEXKIND_NORMAL;
        case TEX_DIFFUSE: case TEX_GLOW: case TEX_SPEC: case TEX_DEPTH: case TEX_ALPHA: return TEXKIND_COLOUR;
        default: return TEXKIND_OTHER;
    }
}

void Slot::load(int index, Slot::Tex &t)
{
    assetowner owner(ASSET_SLOT);
    if(compositename(t.name))
    {
        t.t = UI::composite(t.name, 0, true, true, false);
        if(t.t != notexture) t.t->mapdef = true; // slots belong to the map, so their composite arguments are Map script
        return;
    }
    vector<char> key;
    addname(key, *this, t, false, shouldpremul(t.type) ? "<premul>" : NULL);
    Slot::Tex *combine = NULL;
    loopv(sts)
    {
        Slot::Tex &c = sts[i];
        if(c.combined == index)
        {
            combine = &c;
            addname(key, *this, c, true);
            break;
        }
    }
    key.add('\0');
    int kind = texkind(t.type);
    Texture *old = textures.access(key.getbuf());
    if(old) unpacktexture(old, kind);
    if(old && !old->freed)
    {
        t.t = old;
        if(t.t->type&Texture::GC) t.t->type &= ~Texture::GC;
        t.t->wanted = assetworld;
        if(old->coloured) return;
    }
    texload *load = new texload(t.name, 0, true, true, kind);
    load->setslot(t.type, shouldpremul(t.type), combine ? combine->name : NULL, combine ? combine->type : -1);
    load->hidden = type() == DECAL;
    load->findcolours();
    if(old && !old->freed) // something else asked for it first, and had no use for its colour
    {
        old->colour = load->colour();
        old->coloured = load->coloured[0];
        delete load;
        return;
    }
    // one that something else asked for by name first isn't the slot's to have deleted by resetgl
    bool transient = !old || old->type&Texture::TRANSIENT;
    texsource *source = new texsource(t.name, combine ? combine->name : NULL, t.type, combine ? combine->type : -1, shouldpremul(t.type), load->hidden);
    if(texturequeue::allowed() && load->find())
    {
        if(old) assetrestored(old->name);
        t.t = old ? old : addtexture(key.getbuf());
        DELETEP(t.t->source);
        t.t->source = source;
        setuptexture(t.t, 0, true, true, transient, false, kind);
        queuetexture(t.t, load, true);
        if(texturebroken(t.t)) t.t = notexture; // one with no size to go by was finished there and then
        if(assetsloading.scopes) progress(loadprogress, "Loading texture: %s", t.name);
        return;
    }
    if(load->loadnow(true))
    {
        if(old) assetrestored(old->name); // loaded here rather than by its name, which can't combine two images
        t.t = newtexture(old, key.getbuf(), load->image, transient);
        t.t->colour = load->colour();
        t.t->coloured = load->coloured[0];
        DELETEP(t.t->source);
        t.t->source = source;
    }
    else
    {
        delete source;
        t.t = textureredirect(t.name, 0, true, true, false, false, kind);
        if(t.t) t.t->mapdef = true; // as above, the slot belongs to the map
        else t.t = notexture;
    }
    delete load;
}

void Slot::load()
{
    loadstep step("Map textures");
    texturequeue queue;
    linkslotshader(*this);

    loopv(sts)
    {
        Slot::Tex &t = sts[i];
        if(t.combined >= 0) continue;
        int combine = cancombine(t.type);
        if(combine >= 0 && (combine = findtextype(1<<combine)) >= 0)
        {
            Slot::Tex &c = sts[combine];
            c.combined = i;
        }
    }
    loopv(sts)
    {
        Slot::Tex &t = sts[i];
        if(t.combined >= 0) continue;
        switch(t.type)
        {
            case TEX_ENVMAP:
                t.t = cubemapload(t.name);
                break;

            default:
                load(i, t);
                requestmaptexture(t.t);
                break;
        }
    }
    loaded = true;
}

MatSlot &lookupmaterialslot(int index, bool load)
{
    if(materialslots[index].sts.empty() && index&MATF_INDEX) index &= ~MATF_INDEX;
    MatSlot &s = materialslots[index];
    if(load && !s.linked)
    {
        if(!s.loaded) s.load();
        linkvslotshader(s);
        s.linked = true;
    }
    return s;
}

Slot &lookupslot(int index, bool load)
{
    Slot &s = slots.inrange(index) ? *slots[index] : (slots.inrange(DEFAULT_GEOM) ? *slots[DEFAULT_GEOM] : dummyslot);
    if(!s.loaded && load) s.load();
    return s;
}

VSlot &lookupvslot(int index, bool load)
{
    VSlot &s = vslots.inrange(index) && vslots[index]->slot ? *vslots[index] : (slots.inrange(DEFAULT_GEOM) && slots[DEFAULT_GEOM]->variants ? *slots[DEFAULT_GEOM]->variants : dummyvslot);
    if(load && !s.linked)
    {
        if(!s.slot->loaded) s.slot->load();
        linkvslotshader(s);
        s.linked = true;
    }
    return s;
}

DecalSlot &lookupdecalslot(int index, bool load)
{
    DecalSlot &s = decalslots.inrange(index) ? *decalslots[index] : dummydecalslot;
    if(load && !s.linked)
    {
        if(!s.loaded) s.load();
        linkvslotshader(s);
        s.linked = true;
    }
    return s;
}

VSlot &universallookup(int index, int type)
{
    switch(type)
    {
        case TEXSLOT_NORMAL:   return lookupvslot(index, false);
        case TEXSLOT_DECAL:    return lookupdecalslot(index, false);
        case TEXSLOT_MATERIAL: return lookupmaterialslot(index, false);
    }

    return dummyvslot;
}

void linkslotshaders()
{
    loopv(slots) if(slots[i]->loaded) linkslotshader(*slots[i]);
    loopv(vslots) if(vslots[i]->linked) linkvslotshader(*vslots[i]);
    loopi((MATF_VOLUME|MATF_INDEX)+1) if(materialslots[i].loaded)
    {
        linkslotshader(materialslots[i]);
        linkvslotshader(materialslots[i]);
    }
    loopv(decalslots) if(decalslots[i]->loaded)
    {
        linkslotshader(*decalslots[i]);
        linkvslotshader(*decalslots[i]);
    }
}

static void blitthumbnail(ImageData &d, ImageData &s, int x, int y)
{
    forcergbimage(d);
    forcergbimage(s);
    uchar *dstrow = &d.data[d.pitch*y + d.bpp*x], *srcrow = s.data;
    loop(y, s.h)
    {
        for(uchar *dst = dstrow, *src = srcrow, *end = &srcrow[s.w*s.bpp]; src < end; dst += d.bpp, src += s.bpp)
        loopk(3) dst[k] = src[k];
        dstrow += d.pitch;
        srcrow += s.pitch;
    }
}

Texture *Slot::loadthumbnail()
{
    if(thumbnail) return thumbnail;
    if(sts.inrange(0) && compositename(sts[0].name))
    {
        if(!sts[0].t) load();
        thumbnail = sts[0].t;
        return thumbnail;
    }
    if(!variants || sts.empty())
    {
        thumbnail = notexture;
        return thumbnail;
    }
    VSlot &vslot = *variants;
    linkslotshader(*this, false);
    linkvslotshader(vslot, false);
    vector<char> name;
    vec colorscale = vslot.getcolorscale();
    if(colorscale == vec(1, 1, 1)) addname(name, *this, sts[0], false, "<thumbnail>");
    else
    {
        defformatstring(prefix, "<thumbnail:%.2f/%.2f/%.2f>", colorscale.x, colorscale.y, colorscale.z);
        addname(name, *this, sts[0], false, prefix);
    }
    int glow = -1;
    vec glowcolor = vslot.getglowcolor();
    if(texmask&(1<<TEX_GLOW))
    {
        loopvj(sts) if(sts[j].type==TEX_GLOW) { glow = j; break; }
        if(glow >= 0)
        {
            defformatstring(prefix, "<glow:%.2f/%.2f/%.2f>", glowcolor.x, glowcolor.y, glowcolor.z);
            addname(name, *this, sts[glow], true, prefix);
        }
    }
    VSlot *layer = vslot.layer ? &lookupvslot(vslot.layer, false) : NULL;
    if(layer && (!layer->slot || layer->slot->sts.empty())) layer = NULL;
    vec layerscale = layer ? layer->getcolorscale() : vec(1, 1, 1);
    if(layer)
    {
        if(layerscale == vec(1, 1, 1)) addname(name, *layer->slot, layer->slot->sts[0], true, "<layer>");
        else
        {
            defformatstring(prefix, "<layer:%.2f/%.2f/%.2f>", layerscale.x, layerscale.y, layerscale.z);
            addname(name, *layer->slot, layer->slot->sts[0], true, prefix);
        }
    }
    VSlot *detail = vslot.detail ? &lookupvslot(vslot.detail, false) : NULL;
    if(detail && (!detail->slot || detail->slot->sts.empty())) detail = NULL;
    if(detail) addname(name, *detail->slot, detail->slot->sts[0], true, "<detail>");
    name.add('\0');
    Texture *t = textures.access(path(name.getbuf()));
    if(t && !t->freed)
    {
        t->wanted = assetworld;
        thumbnail = t;
    }
    else
    {
        ImageData s, g, l, d;
        texturedata(s, sts[0].name, sts[0].type, false);
        if(glow >= 0) texturedata(g, sts[glow].name, sts[glow].type, false);
        if(layer) texturedata(l, layer->slot->sts[0].name, layer->slot->sts[0].type, false);
        if(detail) texturedata(d, detail->slot->sts[0].name, detail->slot->sts[0].type, false);
        Texture *old = t;
        if(!s.data) t = thumbnail = notexture;
        else
        {
            if(colorscale != vec(1, 1, 1)) texmad(s, colorscale, vec(0, 0, 0));
            int xs = s.w, ys = s.h;
            if(s.w > 128 || s.h > 128) scaleimage(s, min(s.w, 128), min(s.h, 128));
            if(g.data)
            {
                if(g.w != s.w || g.h != s.h) scaleimage(g, s.w, s.h);
                addglow(s, g, glowcolor);
            }
            if(l.data)
            {
                if(layerscale != vec(1, 1, 1)) texmad(l, layerscale, vec(0, 0, 0));
                if(l.w != s.w/2 || l.h != s.h/2) scaleimage(l, s.w/2, s.h/2);
                blitthumbnail(s, l, s.w-l.w, s.h-l.h);
            }
            if(d.data)
            {
                if(colorscale != vec(1, 1, 1)) texmad(d, colorscale, vec(0, 0, 0));
                if(d.w != s.w/2 || d.h != s.h/2) scaleimage(d, s.w/2, s.h/2);
                blitthumbnail(s, d, 0, 0);
            }
            if(s.bpp < 3) forcergbimage(s);
            teximage image(0, false);
            image.s.replace(s);
            t = newtexture(old, name.getbuf(), image, true);
            t->xs = xs;
            t->ys = ys;
            thumbnail = t;
        }
    }
    return t;
}

// environment mapped reflections
const cubemapside cubemapsides[6] =
{
    { GL_TEXTURE_CUBE_MAP_NEGATIVE_X, "lf", false, true,  true  },
    { GL_TEXTURE_CUBE_MAP_POSITIVE_X, "rt", true,  false, true  },
    { GL_TEXTURE_CUBE_MAP_NEGATIVE_Y, "bk", false, false, false },
    { GL_TEXTURE_CUBE_MAP_POSITIVE_Y, "ft", true,  true,  false },
    { GL_TEXTURE_CUBE_MAP_NEGATIVE_Z, "dn", true,  false, true  },
    { GL_TEXTURE_CUBE_MAP_POSITIVE_Z, "up", true,  false, true  },
};

VARF(IDF_PERSIST, envmapsize, 0, 7, 10, setupmaterials());
VAR(IDF_MAP, envmapradius, 0, 128, 10000);
VAR(IDF_MAP, envmapbb, 0, 0, 1);
VAR(IDF_PERSIST, aaenvmap, 0, 1, 1);

static void cubesidename(string &dst, const char *name, const char *wildcard, int side)
{
    if(!wildcard) { copystring(dst, name); return; }
    copystring(dst, stringslice(name, wildcard));
    concatstring(dst, cubemapsides[side].name);
    concatstring(dst, wildcard+1);
}

// has a worker decode a side of a cubemap, which is then waited for as it's only of use with the others
struct cubesideload
{
    struct sidejob : assetjob
    {
        texload load;
        ImageData &d; // only for the main thread once the job has ended
        int &compress;

        sidejob(const char *name, ImageData &d, int &compress) : load(name, 3, false, false), d(d), compress(compress) {}

        void run()
        {
            const char *cmds = load.name[0] == '<' ? load.name : NULL;
            if(!load.file->load(load.image.s, error) || !imagecommands(load.image.s, cmds, load.file->name, TEX_DIFFUSE, load.vars, &load.blends, error, &load.image.compress, NULL, NULL))
                load.image.s.cleanup();
        }

        bool apply()
        {
            load.checkcolours();
            d.replace(load.image.s);
            compress = load.image.compress;
            return true;
        }
    };

    ImageData d;
    int compress;
    uint id;

    cubesideload() : compress(0), id(0) {}
    ~cubesideload() { if(id) assetjobs.cancel(id); }

    void start(const char *name)
    {
        if(!texturequeue::on) return;
        sidejob *job = new sidejob(name, d, compress);
        int w = 0, h = 0, bpp = 0;
        size_t pixels = 0;
        if(!job->load.find()) { delete job; return; }
        job->bytes = job->load.getsize(w, h, bpp, pixels) ? pixels*4 : TEXJOBSIZE;
        id = assetjobs.submit(job, JOB_TEXTURE, REQUEST_NEEDED);
    }

    // false if it has to be loaded here
    bool finish(ImageData &s, int &scale)
    {
        if(!id) return false;
        loadtimer timer(LOADTIME_WAIT);
        assetjobs.finish(id);
        id = 0;
        if(!d.data) return false;
        s.replace(d);
        if(compress) scale = compress;
        return true;
    }
};

// what a cubemap takes from its sides, before their upload
static void startcubemap(Texture *t, const ImageData *surface, int tsize, bool mipit, bool transient)
{
    t->wanted = assetworld;
    t->type = Texture::CUBEMAP;
    if(transient) t->type |= Texture::TRANSIENT;
    t->format = texformat(surface[0].bpp, true);
    t->bpp = surface[0].bpp;
    if(alphaformat(t->format)) t->type |= Texture::ALPHA;
    t->mipmap = mipit;
    t->tclamp = 3;
    t->xs = t->ys = tsize;
    t->w = t->h = min(1<<envmapsize, tsize);
}

static void uploadcubeside(Texture *t, GLuint id, ImageData &s, int i, int compress)
{
    int w = min(1<<envmapsize, t->xs), h = w;
    texsizing sizing;
    sizing.compress = usetexcompress != 0; // the driver compresses these
    resizetexture(w, h, t->mipmap, false, GL_TEXTURE_CUBE_MAP, compress, w, h, sizing);
    t->w = w;
    t->h = h;
    GLenum component = compressedformat(t->format, compress);
    if(component == GL_RGB) component = hasES2 ? GL_RGB565 : GL_RGB5;
    const cubemapside &side = cubemapsides[i];
    texreorient(s, side.flipx, side.flipy, side.swapxy);
    glBindTexture(GL_TEXTURE_CUBE_MAP, id); // only the first binds it, and others can be bound before the next
    createtexture(id, w, h, s.data, i ? -1 : 3, t->mipmap ? 2 : 1, component, side.target, s.w, s.h, s.pitch, false, t->format, true);
}

// checks a side against the first, giving what's wrong with it
static bool checkcubeside(const ImageData &s, const ImageData &first, const char *name, string &error)
{
    if(s.w != s.h) formatstring(error, "Cubemap texture %s does not have square size", name);
    else if(s.bpp != first.bpp) formatstring(error, "Cubemap texture %s doesn't match other sides' format", name);
    else return true;
    return false;
}

// a cubemap a model or slot asks for during play, which has the closest environment map in its place until then
struct cubejob : assetjob
{
    Texture *t;
    texload *sides[6];
    ImageData surface[6];
    int compress, side;
    GLuint id;

    cubejob(Texture *t) : assetjob(TEXJOBSIZE), t(t), compress(0), side(0), id(0) { loopi(6) sides[i] = NULL; }
    ~cubejob() { loopi(6) delete sides[i]; }

    bool find(const char *name, const char *wildcard)
    {
        loopi(6)
        {
            string sname;
            cubesidename(sname, name, wildcard, i);
            sides[i] = new texload(sname, 3, false, false);
            if(!sides[i]->find()) return false;
        }
        return true;
    }

    void run()
    {
        bytes = 0;
        loopi(6)
        {
            if(cancelled()) return;
            texload &l = *sides[i];
            const char *cmds = l.name[0] == '<' ? l.name : NULL;
            if(!l.file->load(l.image.s, error) || !imagecommands(l.image.s, cmds, l.file->name, TEX_DIFFUSE, l.vars, &l.blends, error, &l.image.compress, NULL, NULL) || !l.image.s.data)
            {
                if(!error[0]) formatstring(error, "Could not load envmap side %s", l.name);
                return;
            }
            surface[i].replace(l.image.s);
            if(l.image.compress) compress = l.image.compress;
            if(!checkcubeside(surface[i], surface[0], l.name, error)) return;
            bytes += size_t(surface[i].w)*surface[i].h*surface[i].bpp;
        }
    }

    void ended()
    {
        t->loading = 0;
        if(t->needed) assetsloading.needed--;
        if(t->mapped) assetsloading.map--;
        t->needed = t->mapped = false;
        assetsloading.ended(JOB_TEXTURE);
    }

    void dropped()
    {
        if(id) glDeleteTextures(1, &id);
        ended();
        t->freed = true; // so it's loaded if anything still wants it
    }

    bool apply()
    {
        assetowner owner(t->owner);
        assetphase phase(t->phase, false);
        if(error[0])
        {
            conoutf(colourred, "%s", error);
            ended();
            t->failed = assetworld;
            t->freed = true;
            return true;
        }
        if(!side)
        {
            loopi(6) sides[i]->checkcolours();
            int tsize = 0;
            loopi(6) tsize = max(tsize, surface[i].w);
            startcubemap(t, surface, tsize, t->mipmap, false);
            glGenTextures(1, &id);
        }
        loadtimer timer(LOADTIME_UPLOAD, t->name);
        uploadcubeside(t, id, surface[side], side, compress);
        surface[side].cleanup();
        if(++side < 6) return false; // each is enough for one step
        if(t->frames.empty()) t->frames.add(0);
        t->id = t->frames[0] = id;
        id = 0;
        t->rendered = 1;
        ended();
        return true;
    }
};

// false if it has to be loaded here
static bool queuecubemap(Texture *t, const char *name, const char *wildcard, bool mipit)
{
    cubejob *job = new cubejob(t);
    if(!job->find(name, wildcard)) { delete job; return false; }
    t->type = Texture::CUBEMAP;
    t->mipmap = mipit;
    t->tclamp = 3;
    t->id = 0;
    t->wanted = assetworld;
    t->freed = false;
    t->failed = 0;
    t->priority = REQUEST_MAP;
    assetsloading.started(JOB_TEXTURE);
    t->loading = assetjobs.submit(job, JOB_TEXTURE, t->priority);
    return true;
}

Texture *cubemaploadwildcard(Texture *t, const char *name, bool mipit, bool msg, bool transient = false)
{
    string tname;
    if(!name) copystring(tname, t->name);
    else
    {
        copystring(tname, name);
        t = textures.access(path(tname));
        if(t)
        {
            if(t->type&Texture::GC) t->type &= ~Texture::GC;
            if(!transient && t->type&Texture::TRANSIENT) t->type &= ~Texture::TRANSIENT;
            return wanttexture(t) ? t : NULL;
        }
    }
    bool later = !assetsloading.scopes && !transient && texturequeue::allowed() && (!name || assetowner::current == ASSET_SKIN || assetowner::current == ASSET_SLOT);
    assetowner owner(ASSET_SKY);
    char *wildcard = strchr(tname, '*');
    if(later)
    {
        Texture *q = t;
        if(name)
        {
            char *key = newstring(tname);
            q = &textures[key];
            q->owner = assetowner::current;
            q->phase = assetphase::current;
            q->name = key;
        }
        if(queuecubemap(q, tname, wildcard, mipit)) return q;
        if(name)
        {
            char *key = q->name;
            textures.remove(key);
            delete[] key;
        }
    }
    ImageData surface[6];
    string sname;
    int tsize = 0, compress = 0;
    cubesideload sides[6];
    loopi(6)
    {
        cubesidename(sname, tname, wildcard, i);
        sides[i].start(sname);
    }
    loopi(6)
    {
        cubesidename(sname, tname, wildcard, i);
        ImageData &s = surface[i];
        if(!sides[i].finish(s, compress)) texturedata(s, sname, TEX_DIFFUSE, msg, &compress);
        if(!s.data) return NULL;
        string error;
        if(!checkcubeside(s, surface[0], sname, error))
        {
            if(msg) conoutf(colourred, "%s", error);
            return NULL;
        }
        tsize = max(tsize, max(s.w, s.h));
    }
    if(name)
    {
        char *key = newstring(tname);
        t = &textures[key];
        t->owner = assetowner::current;
        t->phase = assetphase::current;
        t->name = key;
    }
    startcubemap(t, surface, tsize, mipit, transient);
    loadtimer timer(LOADTIME_UPLOAD, t->name);
    if(t->frames.empty()) t->frames.add(0);
    glGenTextures(1, &t->frames[0]);
    loopi(6) uploadcubeside(t, t->frames[0], surface[i], i, compress);
    t->id = t->frames[0];
    t->rendered = 1;
    return t;
}

Texture *cubemapload(const char *name, bool mipit, bool msg, bool transient)
{
    Texture *t = NULL;
    if(!strchr(name, '*'))
    {
        defformatstring(pname, "%s_*", name);
        t = cubemaploadwildcard(NULL, pname, mipit, msg, transient);
    }
    else t = cubemaploadwildcard(NULL, name, mipit, msg, transient);

    if(!t && msg) conoutf(colourred, "Could not load envmap %s", name);

    return t;
}

struct envmap
{
    int id, radius, size, blur;
    vec o;
    GLuint tex;

    envmap() : radius(-1), size(0), blur(0), o(0, 0, 0), tex(0) {}

    void clear()
    {
        if(tex) { glDeleteTextures(1, &tex); tex = 0; }
    }
};

static vector<envmap> envmaps;

static void restartmapviews();

void clearenvmaps()
{
    restartmapviews();
    loopv(envmaps) envmaps[i].clear();
    envmaps.shrink(0);
}

static GLuint emfbo[3] = { 0, 0, 0 }, emtex[2] = { 0, 0 };
static int emtexsize = -1;

void cleanenvbufs()
{
    if(emfbo[0]) { glDeleteFramebuffers_(3, emfbo); memset(emfbo, 0, sizeof(emfbo)); }
    if(emtex[0]) { glDeleteTextures(2, emtex); memset(emtex, 0, sizeof(emtex)); }
    emtexsize = -1;
}

// an environment map being drawn, a side at a time
struct envmapview
{
    GLuint tex;
    int rendersize, texsize;

    envmapview() : tex(0), rendersize(0), texsize(0) {}

    void clear()
    {
        if(tex) { glDeleteTextures(1, &tex); tex = 0; }
    }

    void start(const envmap &em);
    void draw(const envmap &em, int n);
    GLuint finish() { GLuint id = tex; tex = 0; return id; }
};

void envmapview::start(const envmap &em)
{
    clear();
    int esize = em.size ? min(em.size, envmapsize) : envmapsize, sizelimit = min(hwcubetexsize, max(maxviewsize(), min(gw, gh)));
    rendersize = 1<<(esize+aaenvmap);
    if(maxtexsize) sizelimit = min(sizelimit, maxtexsize);
    while(rendersize > sizelimit) rendersize /= 2;
    texsize = min(rendersize, 1<<esize);
    if(!aaenvmap) rendersize = texsize;
    assetowner owner(ASSET_SKY);
    glGenTextures(1, &tex);
    // workaround for Catalyst bug:
    // all texture levels must be specified before glCopyTexSubImage2D is called, otherwise it crashes
    loopi(6) createtexture(tex, texsize, texsize, NULL, i ? -1 : 3, 2, hasES2 ? GL_RGB565 : GL_RGB5, cubemapsides[i].target);
}

void envmapview::draw(const envmap &em, int n)
{
    assetowner owner(ASSET_SKY);
    if(!emtex[0]) glGenTextures(2, emtex);
    if(!emfbo[0]) glGenFramebuffers_(3, emfbo);
    if(emtexsize != texsize)
    {
        emtexsize = texsize;
        loopi(2)
        {
            createtexture(emtex[i], emtexsize, emtexsize, NULL, 3, 1, GL_RGB, GL_TEXTURE_RECTANGLE);
            glBindFramebuffer_(GL_FRAMEBUFFER, emfbo[i]);
            glFramebufferTexture2D_(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_RECTANGLE, emtex[i], 0);
            if(glCheckFramebufferStatus_(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
                fatal("Failed allocating envmap buffer!");
        }
    }
    float yaw = 0, pitch = 0;
    const cubemapside &side = cubemapsides[n];
    switch(side.target)
    {
        case GL_TEXTURE_CUBE_MAP_NEGATIVE_X: // lf
            yaw = 90; pitch = 0; break;
        case GL_TEXTURE_CUBE_MAP_POSITIVE_X: // rt
            yaw = 270; pitch = 0; break;
        case GL_TEXTURE_CUBE_MAP_NEGATIVE_Y: // bk
            yaw = 180; pitch = 0; break;
        case GL_TEXTURE_CUBE_MAP_POSITIVE_Y: // ft
            yaw = 0; pitch = 0; break;
        case GL_TEXTURE_CUBE_MAP_NEGATIVE_Z: // dn
            yaw = 270; pitch = -90; break;
        case GL_TEXTURE_CUBE_MAP_POSITIVE_Z: // up
            yaw = 270; pitch = 90; break;
    }
    bool large = startlargeview(rendersize, rendersize);
    drawcubemap(rendersize, em.o, yaw, pitch, em.radius < 0);
    copyhdr(rendersize, rendersize, emfbo[0], texsize, texsize, side.flipx, !side.flipy, side.swapxy);
    if(large) endlargeview();
    if(em.blur > 0)
    {
        float blurweights[MAXBLURRADIUS+1], bluroffsets[MAXBLURRADIUS+1];
        setupblurkernel(em.blur, blurweights, bluroffsets);
        loopj(2)
        {
            glBindFramebuffer_(GL_FRAMEBUFFER, emfbo[1]);
            glViewport(0, 0, texsize, texsize);
            setblurshader(j, 1, em.blur, blurweights, bluroffsets, GL_TEXTURE_RECTANGLE);
            glBindTexture(GL_TEXTURE_RECTANGLE, emtex[0]);
            screenquad(texsize, texsize);
            swap(emfbo[0], emfbo[1]);
            swap(emtex[0], emtex[1]);
        }
    }
    for(int level = 0, lsize = texsize;; level++)
    {
        glBindFramebuffer_(GL_READ_FRAMEBUFFER, emfbo[0]);
        glBindFramebuffer_(GL_DRAW_FRAMEBUFFER, emfbo[2]);
        glFramebufferTexture2D_(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, side.target, tex, level);
        glBlitFramebuffer_(0, 0, lsize, lsize, 0, 0, lsize, lsize, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        if(lsize <= 1) break;
        int dsize = lsize/2;
        glBindFramebuffer_(GL_READ_FRAMEBUFFER, emfbo[0]);
        glBindFramebuffer_(GL_DRAW_FRAMEBUFFER, emfbo[1]);
        glBlitFramebuffer_(0, 0, lsize, lsize, 0, 0, dsize, dsize, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        lsize = dsize;
        swap(emfbo[0], emfbo[1]);
        swap(emtex[0], emtex[1]);
    }
    glBindFramebuffer_(GL_FRAMEBUFFER, renderfbo);
    glViewport(0, 0, hudw, hudh);
}

VAR(IDF_PERSIST, envmapviewframes, 1, 4, 60); // frames of play for each side of an environment map drawn again; higher costs less

// what's kept of the map drawn while some of its textures were placeholders, to draw again once it has them all
static struct mapviews
{
    bool shadows, minimap, envmaps, guessed, late;
    int index, side, frame;
    envmapview view;

    mapviews() : shadows(false), minimap(false), envmaps(false), guessed(false), late(false), index(0), side(0), frame(0) {}

    void restart()
    {
        view.clear();
        index = side = frame = 0;
    }

    void clear()
    {
        restart();
        shadows = minimap = envmaps = guessed = late = false;
    }
} mapviews;

static void restartmapviews() { mapviews.restart(); }
void clearmapviews() { mapviews.clear(); }

// a texture of the map is loading
void queuemapviews(Texture *t)
{
    mapviews.shadows = true;
    if(t->guessed) mapviews.guessed = true;
}

// the minimap was just drawn, which has only the colours of what's still loading; those that are listed do for something so small
void drewminimap()
{
    mapviews.minimap = (assetsloading.map > 0 && mapviews.guessed) || mapmodelsasked();
    mapviews.late = false;
}

// has a load leave the environment maps and the minimap until the map's models are there, as without them whole buildings can be missing
bool waitmapviews()
{
    if(!assetsloading.scopes || !mapmodelsasked()) return false;
    mapviews.minimap = mapviews.envmaps = mapviews.late = true;
    return true;
}

// draws those the load left, now that it has waited for them, and has them drawn again once the map's textures are there too, as environment maps also reflect each other
void finishmapviews()
{
    if(!mapviews.late) return;
    genenvtexs();
    drawminimap();
    mapviews.minimap = mapviews.envmaps = true;
}

// draws the minimap again during play, without the loading screen drawminimap shows
ICOMMAND(0, redrawminimap, "", (), mapviews.minimap = true);

void initenvmaps()
{
    clearenvmaps();
    envmaps.add().size = hasskybox() ? 0 : 1;
    const vector<extentity *> &ents = entities::getents();
    loopv(ents)
    {
        const extentity &ent = *ents[i];
        if(ent.type != ET_ENVMAP || ent.flags&EF_VIRTUAL) continue;
        envmap &em = envmaps.add();
        em.id = i;
        em.radius = clamp(int(ent.attrs[0]), 0, 10000);
        em.size = ent.attrs[1] ? clamp(int(ent.attrs[1]), 0, 12) : 0;
        em.blur = ent.attrs[2] ? clamp(int(ent.attrs[2]), 0, 2) : 0;
        em.o = ent.o;
    }
}

void genenvmaps()
{
    if(envmaps.empty()) return;
    texturewhole whole;
    texturequeue queue(!recorder::isrecording());
    mapviews.restart();
    mapviews.envmaps = assetsloading.map > 0 || mapmodelsasked();
    progress(0, "Generating environment maps..");
    loopv(envmaps)
    {
        envmap &em = envmaps[i];
        mapviews.view.start(em);
        loopj(6) mapviews.view.draw(em, j);
        clientkeepalive();
        em.tex = mapviews.view.finish();
        progress(float(i+1)/envmaps.length(), "Generating environment maps..");
    }
}

// draws what was drawn with placeholders or without some models again, a little each frame, once the last of the map's models and textures is there
void updatemapviews()
{
    if(assetsloading.map > 0 || mapmodelsasked() || assetsloading.scopes || hasnoview()) return;
    if(mapviews.shadows)
    {
        mapviews.shadows = mapviews.guessed = false;
        clearshadowmapcache(); // light through a texture, and off one, takes its colour
        return; // each of these is enough for one frame
    }
    if(minimapdue()) mapviews.minimap = true;
    if(!mapviews.minimap && !mapviews.envmaps) return;
    if(!mapviews.minimap)
    {
        while(envmaps.inrange(mapviews.index) && envmaps[mapviews.index].radius < 0) mapviews.index++; // only the sky, which the load waited for
        if(!envmaps.inrange(mapviews.index))
        {
            mapviews.envmaps = false;
            cleanenvbufs();
            return;
        }
        if(playstarted() && ++mapviews.frame%envmapviewframes) return;
    }

    matrix4 oldprojmatrix = projmatrix;
    saveocclusion();
    if(mapviews.minimap)
    {
        redrawtimer timer(REDRAW_MINIMAP);
        mapviews.minimap = mapviews.late = false;
        drawminimap(true);
    }
    else
    {
        redrawtimer timer(REDRAW_ENVMAP);
        envmap &em = envmaps[mapviews.index];
        gl_setupframe(true);
        if(!mapviews.side) mapviews.view.start(em);
        mapviews.view.draw(em, mapviews.side);
        if(++mapviews.side >= 6)
        {
            em.clear();
            em.tex = mapviews.view.finish();
            mapviews.side = 0;
            mapviews.index++;
        }
    }
    restoreocclusion();
    projmatrix = oldprojmatrix;
    setcamprojmatrix();
    setviewcell(camera1->o);
}

int lookupenvmappos(const vec &o)
{
    int closest = -1;
    float mindist = 1e16f;
    const vector<extentity *> &ents = entities::getents();
    loopv(envmaps)
    {
        envmap &em = envmaps[i];
        if(ents.inrange(em.id) && !ents[em.id]->links.empty()) continue;
        float dist, radius = em.radius ? em.radius : envmapradius;
        if(envmapbb)
        {
            if(!o.insidebb(vec(em.o).sub(radius), vec(em.o).add(radius))) continue;
            dist = em.o.dist(o);
        }
        else
        {
            dist = em.o.dist(o);
            if(dist > radius) continue;
        }
        if(dist < mindist)
        {
            closest = i;
            mindist = dist;
        }
    }
    return closest;
}

template<class T> int lookupenvmapbb(const vec &center, const T &bbmin, const T &bbmax)
{
    int closest = -1;
    float mindist = 1e16f;
    const vector<extentity *> &ents = entities::getents();

    loopv(envmaps)
    {
        envmap &em = envmaps[i];
        if(ents.inrange(em.id) && !ents[em.id]->links.empty()) continue;
        float dist, radius = em.radius ? em.radius : envmapradius;
        if(envmapbb)
        {
            T ebbmin = T(em.o).sub(radius), ebbmax = T(em.o).add(radius);
            if(overlapsbb(bbmin, bbmax, ebbmin, ebbmax)) continue;
            dist = em.o.dist(center);
        }
        else
        {
            dist = em.o.dist(center);
            if(dist > radius) continue;
        }
        if(dist < mindist)
        {
            closest = i;
            mindist = dist;
        }
    }
    return closest;
}

static inline GLuint lookupskyenvmap()
{
    return envmaps.length() && envmaps[0].radius < 0 ? envmaps[0].tex : 0;
}

GLuint lookupenvmapindex(int index)
{
    if(index < 0) return lookupskyenvmap();
    return envmaps[index].tex;
}

ushort closestenvmap(const vec &o)
{
    int index = lookupenvmappos(o);
    if(index < 0) return EMID_SKY;
    return EMID_RESERVED + index;
}

GLuint closestenvmaptex(const vec &o)
{
    return lookupenvmapindex(lookupenvmappos(o));
}

GLuint closestenvmapbb(const vec &center, const ivec &bbmin, const ivec &bbmax)
{
    return lookupenvmapindex(lookupenvmapbb(center, bbmin, bbmax));
}

int closestenvmapindex(const vec &center, const ivec &bbmin, const ivec &bbmax)
{
    int index = lookupenvmapbb(center, bbmin, bbmax);
    if(envmaps.inrange(index)) return index;
    return envmaps.length() ? 0 : -1;
}

ushort closestenvmap(int orient, const ivec &co, int size)
{
    vec loc(co);
    int dim = dimension(orient);
    if(dimcoord(orient)) loc[dim] += size;
    loc[R[dim]] += size/2;
    loc[C[dim]] += size/2;
    return closestenvmap(loc);
}

GLuint lookupenvmap(Slot &slot)
{
    loopv(slot.sts) if(slot.sts[i].type==TEX_ENVMAP && slot.sts[i].t)
    {
        if(slot.sts[i].t->freed) wanttexture(slot.sts[i].t);
        return slot.sts[i].t->id ? slot.sts[i].t->id : lookupskyenvmap();
    }
    return lookupskyenvmap();
}

GLuint lookupenvmap(ushort emid)
{
    if(emid==EMID_SKY || emid==EMID_CUSTOM || !(DRAWTEX_VIEW&(1<<drawtex))) return lookupskyenvmap();
    if(emid==EMID_NONE || !envmaps.inrange(emid-EMID_RESERVED)) return 0;
    GLuint tex = envmaps[emid-EMID_RESERVED].tex;
    return tex ? tex : lookupskyenvmap();
}

GLuint entityenvmap(int id)
{
    loopv(envmaps)
    {
        envmap &em = envmaps[i];
        if(em.id != id) continue;
        return em.tex;
    }
    return 0;
}

void clearenvtexs()
{
    clearenvmaps();
    cleanenvbufs(); // still there if resetgl comes while they are drawn again a little each frame, and no good to the next context
}

void initenvtexs()
{
    initenvmaps();
}

void genenvtexs()
{
    loadstep step("Environment maps");
    gl_setupframe(true);
    genenvmaps();
    cleanenvbufs();
}

void cleanuptexture(Texture *t)
{
    t->cleanup();

    if(t->type&Texture::TRANSIENT || t->type&Texture::GC)
    {
        if(verbose) conoutf(colourwhite, "Removing texture: %s", t->name);
        if(t->type&Texture::COMPOSITE) UI::removecomposite(t);
        animtextures.removeobj(t);
        textures.remove(t->name);
    }
}

void cleanuptextures()
{
    clearenvtexs();
    loopv(slots) slots[i]->cleanup();
    loopv(vslots) vslots[i]->cleanup();
    loopi((MATF_VOLUME|MATF_INDEX)+1) materialslots[i].cleanup();
    loopv(decalslots) decalslots[i]->cleanup();
    enumerate(textures, Texture, tex, cleanuptexture(&tex));
    clearcolourtextures();
}

void gctextures()
{
    vector<Texture *> gctexs;
    enumerate(textures, Texture, tex, if(tex.type&Texture::GC) gctexs.add(&tex));
    loopv(gctexs) cleanuptexture(gctexs[i]);
}
COMMAND(0, gctextures, "");

bool reloadtexture(const char *name)
{
    string tname;
    copystring(tname, name);
    path(tname);
    Texture *t = textures.access(tname);
    if(t) return reloadtexture(t);
    return true;
}

bool reloadtexture(Texture *t, bool msg)
{
    if(t->loading) return true;
    t->freed = false;
    loopv(t->frames) if(t->frames[i]) return true;
    bool queue = texturequeue::allowed(); // which goes by the phase
    assetowner owner(t->owner);
    assetphase phase(t->phase, false);
    switch(t->type&Texture::TYPE)
    {
        case Texture::IMAGE:
        {
            if(t->type&Texture::COMPOSITE)
            {
                if(UI::composite(t->name, t->tclamp, t->mipmap, msg, t->type&Texture::GC, t, true) != t) return false; // it gives notexture when it fails
                t->rendered = 0;
                break;
            }
            texload *load = newtexload(t);
            if(queue)
            {
                load->wantmask = t->maskused || (t->owner == ASSET_SKIN && !t->bpp);
                if(!t->source) load->hidden = t->kind == TEXKIND_OTHER && t->owner != ASSET_SLOT && t->owner != ASSET_SKY;
                if(load->find())
                {
                    queuetexture(t, load, msg);
                    if(msg && assetsloading.scopes) progress(loadprogress, "Loading texture: %s", t->name);
                    break;
                }
            }
            bool loaded = load->loadnow(msg);
            if(loaded) newtexture(t, NULL, load->image, (t->type&Texture::TRANSIENT) != 0, (t->type&Texture::GC) != 0);
            delete load;
            if(!loaded) return false;
            break;
        }

        case Texture::CUBEMAP:
            if(!cubemaploadwildcard(t, NULL, t->mipmap, msg, (t->type&Texture::TRANSIENT) != 0)) return false;
            break;
    }
    return true;
}

void reloadtex(char *name)
{
    Texture *t = textures.access(copypath(name));
    if(!t) { conoutf(colourred, "Texture %s is not loaded", name); return; }
    if(t->type&Texture::TRANSIENT) { conoutf(colourred, "Can't reload transient texture %s", name); return; }
    texturequeue queue(false); // the old one is kept if this fails
    finishtexture(t);
    canceltexture(t);
    DELETEA(t->alphamask);
    t->maskless = false;
    imageplaces.clear(); // whichever files it's made from may have changed
    findimages();
    Texture oldtex = *t;
    t->coloured = false;
    t->frames.shrink(0);
    t->id = t->fbo = 0;
    if(!reloadtexture(t))
    {
        loopv(t->frames) if(t->frames[i]) glDeleteTextures(1, &t->frames[i]);
        *t = oldtex;
        conoutf(colourred, "Failed to reload texture %s", name);
    }
    else if(oldtex.frames.empty()) { if(oldtex.id) glDeleteTextures(1, &oldtex.id); }
    else loopv(oldtex.frames) if(oldtex.frames[i]) glDeleteTextures(1, &oldtex.frames[i]);
    if(oldtex.fbo && t->fbo != oldtex.fbo) glDeleteFramebuffers_(1, &oldtex.fbo);

    // the copy shares its names and GL objects with the texture, so its destructor must not free them
    oldtex.comp = oldtex.args = NULL;
    oldtex.source = NULL;
    oldtex.frames.shrink(0);
    oldtex.id = oldtex.fbo = 0;
}
COMMAND(0, reloadtex, "s");

void reloadtextures()
{
    imageplaces.clear(); // any of the files may have changed
    findimages();
    texturequeue queue;
    int reloaded = 0;
    enumerate(textures, Texture, tex,
    {
        loadprogress = float(++reloaded)/textures.numelems;
        if(tex.freed) continue;
        if(tex.owner == ASSET_SKIN && tex.bpp && !(tex.type&(Texture::TYPE|Texture::COMPOSITE)))
        {
            tex.freed = true; // comes back as it's drawn
            continue;
        }
        if(!reloadtexture(&tex) && tex.type&Texture::COMPOSITE) tex.freed = true; // tried again when it's next wanted
        if(tex.owner != ASSET_SLOT) needtexture(&tex);
    });
    loadprogress = 0;
}

enum
{
    DDSD_CAPS                  = 0x00000001,
    DDSD_HEIGHT                = 0x00000002,
    DDSD_WIDTH                 = 0x00000004,
    DDSD_PITCH                 = 0x00000008,
    DDSD_PIXELFORMAT           = 0x00001000,
    DDSD_MIPMAPCOUNT           = 0x00020000,
    DDSD_LINEARSIZE            = 0x00080000,
    DDSD_BACKBUFFERCOUNT       = 0x00800000,
    DDPF_ALPHAPIXELS           = 0x00000001,
    DDPF_FOURCC                = 0x00000004,
    DDPF_INDEXED               = 0x00000020,
    DDPF_ALPHA                 = 0x00000002,
    DDPF_RGB                   = 0x00000040,
    DDPF_COMPRESSED            = 0x00000080,
    DDPF_LUMINANCE             = 0x00020000,
    DDSCAPS_COMPLEX            = 0x00000008,
    DDSCAPS_TEXTURE            = 0x00001000,
    DDSCAPS_MIPMAP             = 0x00400000,
    DDSCAPS2_CUBEMAP           = 0x00000200,
    DDSCAPS2_CUBEMAP_POSITIVEX = 0x00000400,
    DDSCAPS2_CUBEMAP_NEGATIVEX = 0x00000800,
    DDSCAPS2_CUBEMAP_POSITIVEY = 0x00001000,
    DDSCAPS2_CUBEMAP_NEGATIVEY = 0x00002000,
    DDSCAPS2_CUBEMAP_POSITIVEZ = 0x00004000,
    DDSCAPS2_CUBEMAP_NEGATIVEZ = 0x00008000,
    DDSCAPS2_VOLUME            = 0x00200000,
    FOURCC_DXT1                = 0x31545844,
    FOURCC_DXT2                = 0x32545844,
    FOURCC_DXT3                = 0x33545844,
    FOURCC_DXT4                = 0x34545844,
    FOURCC_DXT5                = 0x35545844,
    FOURCC_ATI1                = 0x31495441,
    FOURCC_ATI2                = 0x32495441,
    FOURCC_RXGB                = 0x42475852 // DXT5 with red in its alpha, for normal maps
};

struct DDCOLORKEY { uint dwColorSpaceLowValue, dwColorSpaceHighValue; };
struct DDPIXELFORMAT
{
    uint dwSize, dwFlags, dwFourCC;
    union { uint dwRGBBitCount, dwYUVBitCount, dwZBufferBitDepth, dwAlphaBitDepth, dwLuminanceBitCount, dwBumpBitCount, dwPrivateFormatBitCount; };
    union { uint dwRBitMask, dwYBitMask, dwStencilBitDepth, dwLuminanceBitMask, dwBumpDuBitMask, dwOperations; };
    union { uint dwGBitMask, dwUBitMask, dwZBitMask, dwBumpDvBitMask; struct { ushort wFlipMSTypes, wBltMSTypes; } MultiSampleCaps; };
    union { uint dwBBitMask, dwVBitMask, dwStencilBitMask, dwBumpLuminanceBitMask; };
    union { uint dwRGBAlphaBitMask, dwYUVAlphaBitMask, dwLuminanceAlphaBitMask, dwRGBZBitMask, dwYUVZBitMask; };

};
struct DDSCAPS2 { uint dwCaps, dwCaps2, dwCaps3, dwCaps4; };
struct DDSURFACEDESC2
{
    uint dwSize, dwFlags, dwHeight, dwWidth;
    union { int lPitch; uint dwLinearSize; };
    uint dwBackBufferCount;
    union { uint dwMipMapCount, dwRefreshRate, dwSrcVBHandle; };
    uint dwAlphaBitDepth, dwReserved, lpSurface;
    union { DDCOLORKEY ddckCKDestOverlay; uint dwEmptyFaceColor; };
    DDCOLORKEY ddckCKDestBlt, ddckCKSrcOverlay, ddckCKSrcBlt;
    union { DDPIXELFORMAT ddpfPixelFormat; uint dwFVF; };
    DDSCAPS2 ddsCaps;
    uint dwTextureStage;
};

#define DECODEDDS(name, initblock, writeval, nextval) \
static void name(ImageData &d, const uchar *src, int blocksize) \
{ \
    uchar *dst = d.data; \
    for(int by = 0; by < d.h; by += 4) \
    { \
        for(int bx = 0; bx < d.w; bx += 4, src += blocksize) \
        { \
            int maxy = min(d.h - by, 4), maxx = min(d.w - bx, 4); \
            initblock; \
            loop(y, maxy) \
            { \
                int x; \
                for(x = 0; x < maxx; ++x) \
                { \
                    writeval; \
                    nextval; \
                    dst += d.bpp; \
                }  \
                for(; x < 4; ++x) { nextval; } \
                dst += d.pitch - maxx*d.bpp; \
            } \
            dst += maxx*d.bpp - maxy*d.pitch; \
        } \
        dst += 3*d.pitch; \
    } \
}

DECODEDDS(decodedxt1,
    ushort color0 = lilswap(*(const ushort *)src);
    ushort color1 = lilswap(*(const ushort *)&src[2]);
    uint bits = lilswap(*(const uint *)&src[4]);
    bvec4 rgba[4];
    rgba[0] = bvec4(bvec::from565(color0), 0xFF);
    rgba[1] = bvec4(bvec::from565(color1), 0xFF);
    if(color0 > color1)
    {
        rgba[2].lerp(rgba[0], rgba[1], 2, 1, 3);
        rgba[3].lerp(rgba[0], rgba[1], 1, 2, 3);
    }
    else
    {
        rgba[2].lerp(rgba[0], rgba[1], 1, 1, 2);
        rgba[3] = bvec4(0, 0, 0, 0);
    }
,
    memcpy(dst, rgba[bits&3].v, d.bpp);
,
    bits >>= 2;
);

DECODEDDS(decodedxt3,
    ullong alpha = lilswap(*(const ullong *)src);
    ushort color0 = lilswap(*(const ushort *)&src[8]);
    ushort color1 = lilswap(*(const ushort *)&src[10]);
    uint bits = lilswap(*(const uint *)&src[12]);
    bvec rgb[4];
    rgb[0] = bvec::from565(color0);
    rgb[1] = bvec::from565(color1);
    rgb[2].lerp(rgb[0], rgb[1], 2, 1, 3);
    rgb[3].lerp(rgb[0], rgb[1], 1, 2, 3);
,
    memcpy(dst, rgb[bits&3].v, 3);
    dst[3] = ((alpha&0xF)*1088 + 32) >> 6;
,
    bits >>= 2;
    alpha >>= 4;
);

static inline void decodealpha(uchar alpha0, uchar alpha1, uchar alpha[8])
{
    alpha[0] = alpha0;
    alpha[1] = alpha1;
    if(alpha0 > alpha1)
    {
        alpha[2] = (6*alpha0 + alpha1)/7;
        alpha[3] = (5*alpha0 + 2*alpha1)/7;
        alpha[4] = (4*alpha0 + 3*alpha1)/7;
        alpha[5] = (3*alpha0 + 4*alpha1)/7;
        alpha[6] = (2*alpha0 + 5*alpha1)/7;
        alpha[7] = (alpha0 + 6*alpha1)/7;
    }
    else
    {
        alpha[2] = (4*alpha0 + alpha1)/5;
        alpha[3] = (3*alpha0 + 2*alpha1)/5;
        alpha[4] = (2*alpha0 + 3*alpha1)/5;
        alpha[5] = (alpha0 + 4*alpha1)/5;
        alpha[6] = 0;
        alpha[7] = 0xFF;
    }
}

DECODEDDS(decodedxt5,
    uchar alpha[8];
    decodealpha(src[0], src[1], alpha);
    ullong alphabits = lilswap(*(const ushort *)&src[2]) + ((ullong)lilswap(*(const uint *)&src[4]) << 16);
    ushort color0 = lilswap(*(const ushort *)&src[8]);
    ushort color1 = lilswap(*(const ushort *)&src[10]);
    uint bits = lilswap(*(const uint *)&src[12]);
    bvec rgb[4];
    rgb[0] = bvec::from565(color0);
    rgb[1] = bvec::from565(color1);
    rgb[2].lerp(rgb[0], rgb[1], 2, 1, 3);
    rgb[3].lerp(rgb[0], rgb[1], 1, 2, 3);
,
    memcpy(dst, rgb[bits&3].v, 3);
    dst[3] = alpha[alphabits&7];
,
    bits >>= 2;
    alphabits >>= 3;
);

DECODEDDS(decodergtc1,
    uchar red[8];
    decodealpha(src[0], src[1], red);
    ullong redbits = lilswap(*(const ushort *)&src[2]) + ((ullong)lilswap(*(const uint *)&src[4]) << 16);
,
    dst[0] = red[redbits&7];
,
    redbits >>= 3;
);

DECODEDDS(decodergtc2,
    uchar red[8];
    decodealpha(src[0], src[1], red);
    ullong redbits = lilswap(*(const ushort *)&src[2]) + ((ullong)lilswap(*(const uint *)&src[4]) << 16);
    uchar green[8];
    decodealpha(src[8], src[9], green);
    ullong greenbits = lilswap(*(const ushort *)&src[10]) + ((ullong)lilswap(*(const uint *)&src[12]) << 16);
,
    dst[0] = red[redbits&7];
    dst[1] = green[greenbits&7];
,
    redbits >>= 3;
    greenbits >>= 3;
);

// which byte of a pixel a mask covers, or -1 if it isn't exactly one
static int ddsmaskbyte(uint mask, int bpp)
{
    loopi(bpp) if(mask == 0xFFU<<(8*i)) return i;
    return -1;
}

// unpacks the first level of a DDS file, which is then loaded like any other image
bool loaddds(const char *filename, ImageData &image)
{
    stream *f = openfile(filename, "rb");
    if(!f) return false;
    uchar magic[4];
    if(f->read(magic, 4) != 4 || memcmp(magic, "DDS ", 4)) { delete f; return false; }
    DDSURFACEDESC2 d;
    if(f->read(&d, sizeof(d)) != sizeof(d)) { delete f; return false; }
    lilswap((uint *)&d, sizeof(d)/sizeof(uint));
    if(d.dwSize != sizeof(DDSURFACEDESC2) || d.ddpfPixelFormat.dwSize != sizeof(DDPIXELFORMAT)) { delete f; return false; }
    // nothing bigger could be used, and its size in memory might not fit an int
    if(!d.dwWidth || !d.dwHeight || max(d.dwWidth, d.dwHeight) > (1<<12))
    {
        conoutf(colourred, "Texture size must be from 1x1 to %dx%d pixels: %s", 1<<12, 1<<12, filename);
        delete f;
        return false;
    }
    const DDPIXELFORMAT &pf = d.ddpfPixelFormat;
    int bpp = 0, blocksize = 16, srcbpp = 0, channels[4] = { -1, -1, -1, -1 };
    void (*decode)(ImageData &, const uchar *, int) = NULL;
    if(pf.dwFlags & DDPF_FOURCC) switch(pf.dwFourCC)
    {
        case FOURCC_DXT1: decode = decodedxt1; bpp = pf.dwFlags & DDPF_ALPHAPIXELS ? 4 : 3; blocksize = 8; break;
        case FOURCC_DXT2:
        case FOURCC_DXT3: decode = decodedxt3; bpp = 4; break;
        case FOURCC_DXT4:
        case FOURCC_DXT5:
        case FOURCC_RXGB: decode = decodedxt5; bpp = 4; break;
        case FOURCC_ATI1: decode = decodergtc1; bpp = 1; blocksize = 8; break;
        case FOURCC_ATI2: decode = decodergtc2; bpp = 2; break;
    }
    else if(pf.dwFlags & DDPF_RGB && (pf.dwRGBBitCount == 24 || pf.dwRGBBitCount == 32))
    {
        srcbpp = pf.dwRGBBitCount/8;
        bpp = pf.dwFlags & DDPF_ALPHAPIXELS && pf.dwRGBAlphaBitMask ? 4 : 3;
        const uint masks[4] = { pf.dwRBitMask, pf.dwGBitMask, pf.dwBBitMask, pf.dwRGBAlphaBitMask };
        loopi(bpp) if((channels[i] = ddsmaskbyte(masks[i], srcbpp)) < 0) { srcbpp = 0; break; }
    }
    if(!decode && !srcbpp)
    {
        conoutf(colourred, "Unsupported DDS format: %s", filename);
        delete f;
        return false;
    }
    size_t size = srcbpp ? size_t(d.dwWidth)*d.dwHeight*srcbpp : size_t((d.dwWidth+3)/4)*((d.dwHeight+3)/4)*blocksize;
    uchar *buf = new uchar[size];
    bool loaded = f->read(buf, size) == size;
    delete f;
    if(loaded)
    {
        ImageData s(d.dwWidth, d.dwHeight, bpp);
        if(srcbpp)
        {
            const uchar *src = buf;
            writetex(s, { loopk(s.bpp) dst[k] = src[channels[k]]; src += srcbpp; });
        }
        else decode(s, buf, blocksize);
        if(pf.dwFlags & DDPF_FOURCC && pf.dwFourCC == FOURCC_RXGB)
        {
            ImageData rgb(s.w, s.h, 3);
            readwritetex(rgb, s, { dst[0] = src[3]; dst[1] = src[1]; dst[2] = src[2]; });
            s.replace(rgb);
        }
        image.replace(s);
    }
    delete[] buf;
    return loaded;
}

void writepngchunk(stream *f, const char *type, uchar *data = NULL, uint len = 0)
{
    f->putbig<uint>(len);
    f->write(type, 4);
    f->write(data, len);

    uint crc = crc32(0, Z_NULL, 0);
    crc = crc32(crc, (const Bytef *)type, 4);
    if(data) crc = crc32(crc, data, len);
    f->putbig<uint>(crc);
}

void savepng(const char *filename, ImageData &image, int compress, bool flip)
{
    uchar ctype = 0;
    switch(image.bpp)
    {
        case 1: ctype = 0; break;
        case 2: ctype = 4; break;
        case 3: ctype = 2; break;
        case 4: ctype = 6; break;
        default: conoutf(colourred, "Failed saving png to %s", filename); return;
    }
    imageplaces.forgetfile(filename);
    stream *f = openfile(filename, "wb");
    if(!f) { conoutf(colourred, "Could not write to %s", filename); return; }

    uchar signature[] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    f->write(signature, sizeof(signature));

    struct pngihdr
    {
        uint width, height;
        uchar bitdepth, colortype, compress, filter, interlace;
    } ihdr = { bigswap<uint>(image.w), bigswap<uint>(image.h), 8, ctype, 0, 0, 0 };
    writepngchunk(f, "IHDR", (uchar *)&ihdr, 13);

    stream::offset idat = f->tell();
    uint len = 0;
    f->write("\0\0\0\0IDAT", 8);
    uint crc = crc32(0, Z_NULL, 0);
    crc = crc32(crc, (const Bytef *)"IDAT", 4);

    z_stream z;
    z.zalloc = NULL;
    z.zfree = NULL;
    z.opaque = NULL;

    if(deflateInit(&z, compress) != Z_OK)
        goto error;

    uchar buf[1<<12];
    z.next_out = (Bytef *)buf;
    z.avail_out = sizeof(buf);

    loopi(image.h)
    {
        uchar filter = 0;
        loopj(2)
        {
            z.next_in = j ? (Bytef *)image.data + (flip ? image.h-i-1 : i)*image.pitch : (Bytef *)&filter;
            z.avail_in = j ? image.w*image.bpp : 1;
            while(z.avail_in > 0)
            {
                if(deflate(&z, Z_NO_FLUSH) != Z_OK) goto cleanuperror;
                #define FLUSHZ do { \
                    int flush = sizeof(buf) - z.avail_out; \
                    crc = crc32(crc, buf, flush); \
                    len += flush; \
                    f->write(buf, flush); \
                    z.next_out = (Bytef *)buf; \
                    z.avail_out = sizeof(buf); \
                } while(0)
                FLUSHZ;
            }
        }
    }

    for(;;)
    {
        int err = deflate(&z, Z_FINISH);
        if(err != Z_OK && err != Z_STREAM_END) goto cleanuperror;
        FLUSHZ;
        if(err == Z_STREAM_END) break;
    }

    deflateEnd(&z);

    f->seek(idat, SEEK_SET);
    f->putbig<uint>(len);
    f->seek(0, SEEK_END);
    f->putbig<uint>(crc);

    writepngchunk(f, "IEND");

    delete f;
    return;

cleanuperror:
    deflateEnd(&z);

error:
    delete f;

    conoutf(colourred, "Failed saving png to %s", filename);
}

struct tgaheader
{
    uchar  identsize;
    uchar  cmaptype;
    uchar  imagetype;
    uchar  cmaporigin[2];
    uchar  cmapsize[2];
    uchar  cmapentrysize;
    uchar  xorigin[2];
    uchar  yorigin[2];
    uchar  width[2];
    uchar  height[2];
    uchar  pixelsize;
    uchar  descbyte;
};

void savetga(const char *filename, ImageData &image, int compress, bool flip)
{
    switch(image.bpp)
    {
        case 3: case 4: break;
        default: conoutf(colourred, "Failed saving tga to %s", filename); return;
    }
    imageplaces.forgetfile(filename);

    stream *f = openfile(filename, "wb");
    if(!f) { conoutf(colourred, "Could not write to %s", filename); return; }

    tgaheader hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.pixelsize = image.bpp*8;
    hdr.width[0] = image.w&0xFF;
    hdr.width[1] = (image.w>>8)&0xFF;
    hdr.height[0] = image.h&0xFF;
    hdr.height[1] = (image.h>>8)&0xFF;
    hdr.imagetype = compress ? 10 : 2;
    f->write(&hdr, sizeof(hdr));

    uchar buf[128*4];
    loopi(image.h)
    {
        uchar *src = image.data + (flip ? i : image.h - i - 1)*image.pitch;
        for(int remaining = image.w; remaining > 0;)
        {
            int raw = 1;
            if(compress)
            {
                int run = 1;
                for(uchar *scan = src; run < min(remaining, 128); run++)
                {
                    scan += image.bpp;
                    if(src[0]!=scan[0] || src[1]!=scan[1] || src[2]!=scan[2] || (image.bpp==4 && src[3]!=scan[3])) break;
                }
                if(run > 1)
                {
                    f->putchar(0x80 | (run-1));
                    f->putchar(src[2]); f->putchar(src[1]); f->putchar(src[0]);
                    if(image.bpp==4) f->putchar(src[3]);
                    src += run*image.bpp;
                    remaining -= run;
                    if(remaining <= 0) break;
                }
                for(uchar *scan = src; raw < min(remaining, 128); raw++)
                {
                    scan += image.bpp;
                    if(src[0]==scan[0] && src[1]==scan[1] && src[2]==scan[2] && (image.bpp!=4 || src[3]==scan[3])) break;
                }
                f->putchar(raw - 1);
            }
            else raw = min(remaining, 128);
            uchar *dst = buf;
            loopj(raw)
            {
                dst[0] = src[2];
                dst[1] = src[1];
                dst[2] = src[0];
                if(image.bpp==4) dst[3] = src[3];
                dst += image.bpp;
                src += image.bpp;
            }
            f->write(buf, raw*image.bpp);
            remaining -= raw;
        }
    }

    delete f;
}

const char *ifmtexts[IFMT_MAX] = { "", ".bmp", ".png", ".tga" };
int guessimageformat(const char *filename, int format = IFMT_BMP)
{
    int len = strlen(filename);
    loopi(IFMT_MAX-1)
    {
        int extlen = strlen(ifmtexts[i+1]);
        if(len >= extlen && !strcasecmp(&filename[len-extlen], ifmtexts[i+1])) return i+1;
    }
    return format;
}

void saveimage(const char *fname, ImageData &image, int format, int compress, bool flip, bool skip)
{
    int f = format > IFMT_NONE && format < IFMT_MAX ? format : IFMT_PNG;
    const char *filename = makefile(fname, ifmtexts[f], 0, 1, false, skip);
    switch(f)
    {
        case IFMT_PNG: savepng(filename, image, compress, flip); break;
        case IFMT_TGA: savetga(filename, image, compress, flip); break;
        case IFMT_BMP:
        {
            ImageData flipped(image.w, image.h, image.bpp, image.data);
            if(flip) texflip(flipped);
            SDL_Surface *s = wrapsurface(flipped.data, flipped.w, flipped.h, flipped.bpp);
            if(!s) break;
            imageplaces.forgetfile(filename);
            stream *f = openfile(filename, "wb");
            if(f)
            {
                SDL_SaveBMP_RW(s, f->rwops(), 1);
                delete f;
            }
            SDL_FreeSurface(s);
            break;
        }
        default: break;
    }
}

bool loadimage(const char *filename, ImageData &image)
{
    SDL_Surface *s = loadsurface(copypath(filename));
    if(!s) return false;
    image.wrap(s);
    return true;
}

static SDL_Surface *loadzipsurface(const char *file, const char *name)
{
    stream *z = openzipfile(file, "rb");
    if(!z) return NULL;
    SDL_Surface *s = NULL;
    SDL_RWops *rw = z->rwops();
    if(rw)
    {
        char *ext = (char *)strrchr(name, '.');
        if(ext) ++ext;
        s = IMG_LoadTyped_RW(rw, 0, ext);
        SDL_FreeRW(rw);
    }
    delete z;
    return s;
}

SDL_Surface *loadsurface(const char *name, bool noload)
{
    const char *exts[] = { "", ".png", ".tga", ".jpg", ".bmp" }; // bmp is a last resort!
    int passes = redirectpasses();
    loopj(passes) loopi(sizeof(exts)/sizeof(exts[0]))
    {
        defformatstring(buf, "%s%s", name, exts[i]);
        if(noload)
        {
            int prevpass = startredirectpass(j, passes);
            stream *f = openfile(buf, "rb");
            endredirectpass(prevpass);
            if(f) { delete f; return (SDL_Surface *)-1; }
            continue;
        }
        SDL_Surface *s = j ? NULL : loadzipsurface(buf, name);
        if(!s)
        {
            int prevpass = startredirectpass(j, passes);
            const char *fname = findfile(buf, "rb");
            endredirectpass(prevpass);
            if(fname && *fname)
            {
                s = IMG_Load(fname);
                if(!s && strcmp(fname, buf)) s = loadzipsurface(fname, fname); // a redirect's replacement can be in a zip
            }
        }
        if(s) return fixsurfaceformat(s);
    }
    return NULL;
}

void flipnormalmapy(char *destfile, char *normalfile) // jpg/png/tga -> tga
{
    ImageData ns;
    if(!loadimage(normalfile, ns)) return;
    ImageData d(ns.w, ns.h, 3);
    readwritetex(d, ns,
        dst[0] = src[0];
        dst[1] = 255 - src[1];
        dst[2] = src[2];
    );
    saveimage(destfile, d, guessimageformat(destfile, IFMT_TGA));
}

void mergenormalmaps(char *heightfile, char *normalfile) // jpg/png/tga + tga -> tga
{
    ImageData hs, ns;
    if(!loadimage(heightfile, hs) || !loadimage(normalfile, ns) || hs.w != ns.w || hs.h != ns.h) return;
    ImageData d(ns.w, ns.h, 3);
    read2writetex(d, hs, srch, ns, srcn,
        *(bvec *)dst = bvec(((bvec *)srcn)->tonormal().mul(2).add(((bvec *)srch)->tonormal()).normalize());
    );
    saveimage(normalfile, d, guessimageformat(normalfile, IFMT_TGA));
}

void normalizenormalmap(char *destfile, char *normalfile) // jpg/png/tga-> tga
{
    ImageData ns;
    if(!loadimage(normalfile, ns)) return;
    ImageData d(ns.w, ns.h, 3);
    readwritetex(d, ns,
        *(bvec *)dst = bvec(src[0], src[1], src[2]).normalize();
    );
    saveimage(destfile, d, guessimageformat(destfile, IFMT_TGA));
}

void removealphachannel(char *destfile, char *rgbafile)
{
    ImageData ns;
    if(!loadimage(rgbafile, ns)) return;
    ImageData d(ns.w, ns.h, 3);
    readwritetex(d, ns,
        dst[0] = src[0];
        dst[1] = src[1];
        dst[2] = src[2];
    );
    saveimage(destfile, d, guessimageformat(destfile, IFMT_TGA));
}

COMMAND(0, flipnormalmapy, "ss");
COMMAND(0, mergenormalmaps, "ss");
COMMAND(0, normalizenormalmap, "ss");
COMMAND(0, removealphachannel, "ss");

ICOMMAND(0, gettexaspect, "sii", (char *tex, int *load, int *tclamp),
{
    Texture *t = *load ? textureload(tex, *tclamp, true, false) : textureloaded(tex);
    if(!t) return;
    floatret((float)t->w / (float)t->h);
});

ICOMMAND(0, gettexsize, "sii", (char *tex, int *load, int *tclamp),
{
    Texture *t = *load ? textureload(tex, *tclamp, true, false) : textureloaded(tex);
    if(!t) return;
    defformatstring(str, "%d %d", t->w, t->h);
    result(str);
});

ICOMMAND(0, gettexbpp, "sii", (char *tex, int *load, int *tclamp),
{
    Texture *t = *load ? textureload(tex, *tclamp, true, false) : textureloaded(tex);
    if(!t) return;
    finishtexture(t);
    intret(t->bpp);
});
