#include "engine.h"
#include "texpack.h"

#define STB_DXT_IMPLEMENTATION
#define STB_DXT_STATIC
#include "../support/stb/stb_dxt.h"

void texchannels::find(const uchar *data, int w, int h, int bpp, int pitch)
{
    uchar any[4] = { 0, 0, 0, 0 }, all[4] = { 255, 255, 255, 255 }, diff[3][4];
    memset(diff, 0, sizeof(diff));
    loop(y, h)
    {
        const uchar *src = &data[size_t(y)*pitch];
        loop(x, w)
        {
            uchar p[4] = { 0, 0, 0, 255 };
            loopk(bpp) p[k] = src[k];
            loopk(4) { any[k] |= p[k]; all[k] &= p[k]; }
            loopj(3) loopk(4) diff[j][k] |= p[j]^p[k];
            src += bpp;
        }
    }
    numkept = 0;
    loopk(4)
    {
        if(!any[k]) { source[k] = TEXCHAN_ZERO; continue; }
        if(all[k] == 255) { source[k] = TEXCHAN_ONE; continue; }
        source[k] = -1;
        loopj(numkept) if(!diff[kept[j]][k]) { source[k] = j; break; }
        if(source[k] >= 0) continue;
        source[k] = numkept;
        kept[numkept++] = k;
    }
}

#define INWARDSHARE 30 // one pixel in this many, below which it's only steep edges, which lose nothing that shows

// whether part of a normal map points into the surface, as ones made for a mirrored or smoothed model can, which red and green
// alone don't say; unused parts are often black, which is too long for a normal
bool texinward(const uchar *data, int w, int h, int bpp, int pitch)
{
    int inward = 0;
    loop(y, h)
    {
        const uchar *src = &data[size_t(y)*pitch];
        loop(x, w)
        {
            if(src[2] < 120)
            {
                int dx = src[0]*2 - 255, dy = src[1]*2 - 255, dz = src[2]*2 - 255;
                if(dx*dx + dy*dy + dz*dz < 110000) inward++; // a length of 1.3
            }
            src += bpp;
        }
    }
    return inward > w*h/INWARDSHARE;
}

int texpackblock(int mode)
{
    switch(mode)
    {
        case TEXPACK_BC1: case TEXPACK_BC4: return 8;
        case TEXPACK_BC3: case TEXPACK_BC5: case TEXPACK_NORMAL: return 16;
        default: return 0;
    }
}

size_t texpacksize(int mode, int channels, int w, int h)
{
    int block = texpackblock(mode);
    return block ? size_t((w+3)/4)*((h+3)/4)*block : size_t(w)*h*channels;
}

// red and green of a normal, made a unit long first as the shader works out blue from that
static inline void packnormal(const uchar *src, uchar *dst)
{
    vec n(src[0]/127.5f - 1, src[1]/127.5f - 1, src[2]/127.5f - 1);
    float len = n.magnitude();
    if(len < 1e-3f) n = vec(0, 0, 1);
    else n.div(len);
    loopk(2) dst[k] = uchar(clamp((n[k] + 1)*127.5f + 0.5f, 0.0f, 255.0f));
}

void texpacklevel(int mode, const int *kept, int channels, const uchar *src, int w, int h, int bpp, int pitch, uchar *dst)
{
    int block = texpackblock(mode);
    if(!block)
    {
        loop(y, h)
        {
            const uchar *row = &src[size_t(y)*pitch];
            loop(x, w)
            {
                loopk(channels) *dst++ = row[kept[k]];
                row += bpp;
            }
        }
        return;
    }
    for(int y = 0; y < h; y += 4) for(int x = 0; x < w; x += 4)
    {
        uchar pixels[4*4*4];
        loopi(16)
        {
            // the last pixels are repeated to fill a block that goes past the edge
            const uchar *p = &src[size_t(min(y + i/4, h-1))*pitch + min(x + i%4, w-1)*bpp];
            switch(mode)
            {
                case TEXPACK_NORMAL: packnormal(p, &pixels[i*2]); break;
                case TEXPACK_BC4: case TEXPACK_BC5: loopk(channels) pixels[i*channels + k] = p[kept[k]]; break;
                default:
                    loopk(3) pixels[i*4 + k] = p[k];
                    pixels[i*4 + 3] = mode == TEXPACK_BC3 ? p[3] : 255;
                    break;
            }
        }
        switch(mode)
        {
            case TEXPACK_BC4: stb_compress_bc4_block(dst, pixels); break;
            case TEXPACK_BC5: case TEXPACK_NORMAL: stb_compress_bc5_block(dst, pixels); break;
            default: stb_compress_dxt_block(dst, pixels, mode == TEXPACK_BC3 ? 1 : 0, STB_DXT_HIGHQUAL); break;
        }
        dst += block;
    }
}
