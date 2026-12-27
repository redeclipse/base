#include "cube.h"
#include "tools.h"

///////////////////////// character conversion ///////////////

#define CUBECTYPE(s, p, d, a, A, u, U) \
    0, U, U, U, U, U, U, U, U, s, s, s, s, s, U, U, \
    U, U, U, U, U, U, U, U, U, U, U, U, U, U, U, U, \
    s, p, p, p, p, p, p, p, p, p, p, p, p, p, p, p, \
    d, d, d, d, d, d, d, d, d, d, p, p, p, p, p, p, \
    p, A, A, A, A, A, A, A, A, A, A, A, A, A, A, A, \
    A, A, A, A, A, A, A, A, A, A, A, p, p, p, p, p, \
    p, a, a, a, a, a, a, a, a, a, a, a, a, a, a, a, \
    a, a, a, a, a, a, a, a, a, a, a, p, p, p, p, U, \
    U, u, u, u, u, u, u, u, u, u, u, u, u, u, u, u, \
    u, u, u, u, u, u, u, u, u, u, u, u, u, u, u, U, \
    u, U, u, U, u, U, u, U, u, U, u, U, u, U, u, U, \
    u, U, u, U, u, U, u, U, u, U, u, U, u, U, u, U, \
    u, U, u, U, u, U, u, U, U, u, U, u, U, u, U, U, \
    U, U, U, U, U, U, U, U, U, U, U, U, U, U, U, U, \
    U, U, U, U, u, u, u, u, u, u, u, u, u, u, u, u, \
    u, u, u, u, u, u, u, u, u, u, u, u, u, u, U, u

extern const uchar cubectype[256] =
{
    CUBECTYPE(CT_SPACE,
              CT_PRINT,
              CT_PRINT|CT_DIGIT,
              CT_PRINT|CT_ALPHA|CT_LOWER,
              CT_PRINT|CT_ALPHA|CT_UPPER,
              CT_PRINT|CT_UNICODE|CT_ALPHA|CT_LOWER,
              CT_PRINT|CT_UNICODE|CT_ALPHA|CT_UPPER)
};
extern const int cube2unichars[256] =
{
    0, 192, 193, 194, 195, 196, 197, 198, 199, 9, 10, 11, 12, 13, 200, 201,
    202, 203, 204, 205, 206, 207, 209, 210, 211, 212, 213, 214, 216, 217, 218, 219,
    32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47,
    48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63,
    64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79,
    80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95,
    96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111,
    112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 220,
    221, 223, 224, 225, 226, 227, 228, 229, 230, 231, 232, 233, 234, 235, 236, 237,
    238, 239, 241, 242, 243, 244, 245, 246, 248, 249, 250, 251, 252, 253, 255, 0x104,
    0x105, 0x106, 0x107, 0x10C, 0x10D, 0x10E, 0x10F, 0x118, 0x119, 0x11A, 0x11B, 0x11E, 0x11F, 0x130, 0x131, 0x141,
    0x142, 0x143, 0x144, 0x147, 0x148, 0x150, 0x151, 0x152, 0x153, 0x158, 0x159, 0x15A, 0x15B, 0x15E, 0x15F, 0x160,
    0x161, 0x164, 0x165, 0x16E, 0x16F, 0x170, 0x171, 0x178, 0x179, 0x17A, 0x17B, 0x17C, 0x17D, 0x17E, 0x404, 0x411,
    0x413, 0x414, 0x416, 0x417, 0x418, 0x419, 0x41B, 0x41F, 0x423, 0x424, 0x426, 0x427, 0x428, 0x429, 0x42A, 0x42B,
    0x42C, 0x42D, 0x42E, 0x42F, 0x431, 0x432, 0x433, 0x434, 0x436, 0x437, 0x438, 0x439, 0x43A, 0x43B, 0x43C, 0x43D,
    0x43F, 0x442, 0x444, 0x446, 0x447, 0x448, 0x449, 0x44A, 0x44B, 0x44C, 0x44D, 0x44E, 0x44F, 0x454, 0x490, 0x491
};
extern const int uni2cubeoffsets[8] =
{
    0, 256, 658, 658, 512, 658, 658, 658
};
extern const uchar uni2cubechars[878] =
{
    0, 0, 0, 0, 0, 0, 0, 0, 0, 9, 10, 11, 12, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63,
    64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95,
    96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    1, 2, 3, 4, 5, 6, 7, 8, 14, 15, 16, 17, 18, 19, 20, 21, 0, 22, 23, 24, 25, 26, 27, 0, 28, 29, 30, 31, 127, 128, 0, 129,
    130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 0, 146, 147, 148, 149, 150, 151, 0, 152, 153, 154, 155, 156, 157, 0, 158,
    0, 0, 0, 0, 159, 160, 161, 162, 0, 0, 0, 0, 163, 164, 165, 166, 0, 0, 0, 0, 0, 0, 0, 0, 167, 168, 169, 170, 0, 0, 171, 172,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 173, 174, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 175, 176, 177, 178, 0, 0, 179, 180, 0, 0, 0, 0, 0, 0, 0, 181, 182, 183, 184, 0, 0, 0, 0, 185, 186, 187, 188, 0, 0, 189, 190,
    191, 192, 0, 0, 193, 194, 0, 0, 0, 0, 0, 0, 0, 0, 195, 196, 197, 198, 0, 0, 0, 0, 0, 0, 199, 200, 201, 202, 203, 204, 205, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 17, 0, 0, 206, 83, 73, 21, 74, 0, 0, 0, 0, 0, 0, 0, 65, 207, 66, 208, 209, 69, 210, 211, 212, 213, 75, 214, 77, 72, 79, 215,
    80, 67, 84, 216, 217, 88, 218, 219, 220, 221, 222, 223, 224, 225, 226, 227, 97, 228, 229, 230, 231, 101, 232, 233, 234, 235, 236, 237, 238, 239, 111, 240,
    112, 99, 241, 121, 242, 120, 243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 0, 141, 0, 0, 253, 115, 105, 145, 106, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 254, 255, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
extern const uchar cubelowerchars[256] =
{
    0, 130, 131, 132, 133, 134, 135, 136, 137, 9, 10, 11, 12, 13, 138, 139,
    140, 141, 142, 143, 144, 145, 146, 147, 148, 149, 150, 151, 152, 153, 154, 155,
    32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47,
    48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63,
    64, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111,
    112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 91, 92, 93, 94, 95,
    96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111,
    112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 156,
    157, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143,
    144, 145, 146, 147, 148, 149, 150, 151, 152, 153, 154, 155, 156, 157, 158, 160,
    160, 162, 162, 164, 164, 166, 166, 168, 168, 170, 170, 172, 172, 105, 174, 176,
    176, 178, 178, 180, 180, 182, 182, 184, 184, 186, 186, 188, 188, 190, 190, 192,
    192, 194, 194, 196, 196, 198, 198, 158, 201, 201, 203, 203, 205, 205, 206, 207,
    208, 209, 210, 211, 212, 213, 214, 215, 216, 217, 218, 219, 220, 221, 222, 223,
    224, 225, 226, 227, 228, 229, 230, 231, 232, 233, 234, 235, 236, 237, 238, 239,
    240, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255
};
extern const uchar cubeupperchars[256] =
{
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
    16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31,
    32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47,
    48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63,
    64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79,
    80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95,
    96, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79,
    80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 123, 124, 125, 126, 127,
    128, 129, 1, 2, 3, 4, 5, 6, 7, 8, 14, 15, 16, 17, 18, 19,
    20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 127, 128, 199, 159,
    159, 161, 161, 163, 163, 165, 165, 167, 167, 169, 169, 171, 171, 173, 73, 175,
    175, 177, 177, 179, 179, 181, 181, 183, 183, 185, 185, 187, 187, 189, 189, 191,
    191, 193, 193, 195, 195, 197, 197, 199, 200, 200, 202, 202, 204, 204, 206, 207,
    208, 209, 210, 211, 212, 213, 214, 215, 216, 217, 218, 219, 220, 221, 222, 223,
    224, 225, 226, 227, 228, 229, 230, 231, 232, 233, 234, 235, 236, 237, 238, 239,
    240, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255
};

size_t decodeutf8(uchar *dstbuf, size_t dstlen, const uchar *srcbuf, size_t srclen, size_t *carry)
{
    uchar *dst = dstbuf, *dstend = &dstbuf[dstlen];
    const uchar *src = srcbuf, *srcend = &srcbuf[srclen];
    if(dstbuf == srcbuf)
    {
        int len = min(dstlen, srclen);
        for(const uchar *end4 = &srcbuf[len&~3]; src < end4; src += 4) if(*(const int *)src & 0x80808080) goto decode;
        for(const uchar *end = &srcbuf[len]; src < end; src++) if(*src & 0x80) goto decode;
        if(carry) *carry += len;
        return len;
    }

decode:
    dst += src - srcbuf;
    while(src < srcend && dst < dstend)
    {
        int c = *src++;
        if(c < 0x80) *dst++ = c;
        else if(c >= 0xC0)
        {
            int uni;
            if(c >= 0xE0)
            {
                if(c >= 0xF0)
                {
                    if(c >= 0xF8)
                    {
                        if(c >= 0xFC)
                        {
                            if(c >= 0xFE) continue;
                            uni = c&1; if(srcend - src < 5) break;
                            c = *src; if((c&0xC0) != 0x80) continue; src++; uni = (uni<<6) | (c&0x3F);
                        }
                        else { uni = c&3; if(srcend - src < 4) break; }
                        c = *src; if((c&0xC0) != 0x80) continue; src++; uni = (uni<<6) | (c&0x3F);
                    }
                    else { uni = c&7; if(srcend - src < 3) break; }
                    c = *src; if((c&0xC0) != 0x80) continue; src++; uni = (uni<<6) | (c&0x3F);
                }
                else { uni = c&0xF; if(srcend - src < 2) break; }
                c = *src; if((c&0xC0) != 0x80) continue; src++; uni = (uni<<6) | (c&0x3F);
            }
            else { uni = c&0x1F; if(srcend - src < 1) break; }
            c = *src; if((c&0xC0) != 0x80) continue; src++; uni = (uni<<6) | (c&0x3F);
            c = uni2cube(uni);
            if(!c) continue;
            *dst++ = c;
        }
    }
    if(carry) *carry += src - srcbuf;
    return dst - dstbuf;
}

size_t encodeutf8(uchar *dstbuf, size_t dstlen, const uchar *srcbuf, size_t srclen, size_t *carry)
{
    uchar *dst = dstbuf, *dstend = &dstbuf[dstlen];
    const uchar *src = srcbuf, *srcend = &srcbuf[srclen];
    if(src < srcend && dst < dstend) do
    {
        int uni = cube2uni(*src);
        if(uni <= 0x7F)
        {
            if(dst >= dstend) goto done;
            const uchar *end = min(srcend, &src[dstend-dst]);
            do
            {
                if(uni == '\f')
                {
                    if(++src >= srcend) goto done;
                    goto uni1;
                }
                *dst++ = uni;
                if(++src >= end) goto done;
                uni = cube2uni(*src);
            }
            while(uni <= 0x7F);
        }
        if(uni <= 0x7FF) { if(dst + 2 > dstend) goto done; *dst++ = 0xC0 | (uni>>6); goto uni2; }
        else if(uni <= 0xFFFF) { if(dst + 3 > dstend) goto done; *dst++ = 0xE0 | (uni>>12); goto uni3; }
        else if(uni <= 0x1FFFFF) { if(dst + 4 > dstend) goto done; *dst++ = 0xF0 | (uni>>18); goto uni4; }
        else if(uni <= 0x3FFFFFF) { if(dst + 5 > dstend) goto done; *dst++ = 0xF8 | (uni>>24); goto uni5; }
        else if(uni <= 0x7FFFFFFF) { if(dst + 6 > dstend) goto done; *dst++ = 0xFC | (uni>>30); goto uni6; }
        else goto uni1;
    uni6: *dst++ = 0x80 | ((uni>>24)&0x3F);
    uni5: *dst++ = 0x80 | ((uni>>18)&0x3F);
    uni4: *dst++ = 0x80 | ((uni>>12)&0x3F);
    uni3: *dst++ = 0x80 | ((uni>>6)&0x3F);
    uni2: *dst++ = 0x80 | (uni&0x3F);
    uni1:;
    }
    while(++src < srcend);

done:
    if(carry) *carry += src - srcbuf;
    return dst - dstbuf;
}

int cubecasecmp(const char *s1, const char *s2, int n)
{
    if(!s1 || !s2) return !s2 - !s1;
    while(n-- > 0)
    {
        int c1 = cubelower(*s1++), c2 = cubelower(*s2++);
        if(c1 != c2) return c1 - c2;
        if(!c1) break;
    }
    return 0;
}

char *cubecasefind(const char *haystack, const char *needle)
{
    if(haystack && needle) for(const char *h = haystack, *n = needle;;)
    {
        int hc = cubelower(*h++), nc = cubelower(*n++);
        if(!nc) return (char*)h - (n - needle);
        if(hc != nc)
        {
            if(!hc) break;
            n = needle;
            h = ++haystack;
        }
    }
    return NULL;
}

///////////////////////// file system ///////////////////////

#ifndef WIN32
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <dirent.h>
#include <utime.h>
#else
#include <sys/utime.h>
#endif

string homedir = "";
struct packagedir
{
    string name;
    int flags;
};
vector<packagedir> packagedirs;
int packagedirmask = ~0;

int crcstream(stream *f)
{
    size_t len = 0;
    char *buf = loadstream(f, &len, false);
    if(!buf) return 0;
    int crc = abs(int(crc32(0, (const Bytef *)buf, len)));
    delete[] buf;
    return crc;
}

int crcfile(const char *s)
{
    if(!s || !*s) return 0;
    stream *f = openfile(s, "rb");
    if(!f) return 0;
    int crc = crcstream(f);
    delete f;
    return crc;
}

char *makefile(const char *s, const char *e, int revision, int start, bool store, bool skip)
{
    static string o;
    copystring(o, s);

    int d = start;
    const char *t = strpbrk(s, ".");
    if(t) // try to detect extension and revision
    {
        copystring(o, s, t-s+1);
        const char *q = t+1;
        if(isnumeric(*q)) d = min(atoi(q), 1);
    }
    string f, m;
    copystring(f, o);
    copystring(m, o);

    for(bool tryrev = false;; skip = false)
    {
        formatstring(m, "%s%s", f, *e ? e : "");
        if(skip || fileexists(findfile(m, "w"), "r"))
        {
            if(revision)
            {
                if(!tryrev)
                {
                    formatstring(f, "%s%s.r%.4d", store ? "backups/" : "", o, revision);
                    tryrev = true;
                }
                else formatstring(f, "%s%s.r%.4d.%.4d", store ? "backups/" : "", o, revision, d++);
            }
            else formatstring(f, "%s%s.%.4d", store ? "backups/" : "", o, d++);
        }
        else break;
    }

    copystring(o, m);
    return o;
}

void backup(const char *fname, const char *ext, int revision, int start, bool store, bool full)
{
    defformatstring(tname, "%s%s", fname, ext);
    defformatstring(aname, "%s", findfile(tname, "w"));
    if(fileexists(aname, "r"))
    {
        const char *bname = aname;
        if(full) bname = findfile(makefile(fname, ext, revision, start, store), "w");
        else
        {
            formatstring(tname, "%s%s.bak%s", store ? "backups/" : "", fname, ext);
            bname = findfile(tname, "w");
        }
        remove(bname);
        rename(aname, bname);
    }
}

char *makerelpath(const char *dir, const char *file, const char *prefix, const char *cmd)
{
    static string tmp;
    if(file && compositename(file))
    {
        copystring(tmp, file);
        return tmp;
    }
    if(prefix) copystring(tmp, prefix);
    else tmp[0] = '\0';
    if(file[0]=='<')
    {
        const char *end = strrchr(file, '>');
        if(end)
        {
            size_t len = strlen(tmp);
            copystring(&tmp[len], file, min(sizeof(tmp)-len, size_t(end+2-file)));
            file = end+1;
        }
    }
    if(cmd) concatstring(tmp, cmd);
    if(file[0] == '/') concatstring(tmp, file+1);
    else if(dir)
    {
        defformatstring(pname, "%s/%s", dir, file);
        concatstring(tmp, pname);
    }
    else concatstring(tmp, file);
    return tmp;
}

char *path(char *s, bool simple)
{
    for(char *curpart = s;;)
    {
        char *endpart = strchr(curpart, '&');
        if(endpart) *endpart = '\0';
        if(curpart[0]=='<')
        {
            char *file = strrchr(curpart, '>');
            if(!file) return s;
            curpart = file+1;
        }
        for(char *t = curpart; (t = strpbrk(t, "/\\")); *t++ = PATHDIV);
        if(!simple) for(char *prevdir = NULL, *curdir = curpart;;)
        {
            prevdir = curdir[0]==PATHDIV ? curdir+1 : curdir;
            curdir = strchr(prevdir, PATHDIV);
            if(!curdir) break;
            if(prevdir+1==curdir && prevdir[0]=='.')
            {
                memmove(prevdir, curdir+1, strlen(curdir+1)+1);
                curdir = prevdir;
            }
            else if(curdir[1]=='.' && curdir[2]=='.' && curdir[3]==PATHDIV)
            {
                if(prevdir+2==curdir && prevdir[0]=='.' && prevdir[1]=='.') continue;
                memmove(prevdir, curdir+4, strlen(curdir+4)+1);
                if(prevdir-2 >= curpart && prevdir[-1]==PATHDIV)
                {
                    prevdir -= 2;
                    while(prevdir-1 >= curpart && prevdir[-1] != PATHDIV) --prevdir;
                }
                curdir = prevdir;
            }
        }
        if(endpart)
        {
            *endpart = '&';
            curpart = endpart+1;
        }
        else break;
    }
    return s;
}

// a path as saved to share between platforms: every separator path() would make PATHDIV is written as /
char *savepath(const char *s)
{
    static string tmp;
    copystring(tmp, s);
    for(char *curpart = tmp; curpart;)
    {
        char *endpart = strchr(curpart, '&');
        if(curpart[0] == '<')
        {
            char *file = NULL; // the last > in this part, where path() starts
            for(char *t = curpart; *t && t != endpart; t++) if(*t == '>') file = t;
            if(!file) break; // as path() leaves the rest alone
            curpart = file + 1;
        }
        for(char *t = curpart; *t && t != endpart; t++) if(*t == '\\') *t = '/';
        curpart = endpart ? endpart + 1 : NULL;
    }
    return tmp;
}

char *copypath(const char *s, bool simple)
{
    static string tmp;
    copystring(tmp, s);
    path(tmp, simple);
    return tmp;
}

const char *parentdir(const char *directory)
{
    const char *p = directory + strlen(directory);
    while(p > directory && *p != '/' && *p != '\\') p--;
    static string parent;
    size_t len = p-directory+1;
    copystring(parent, directory, len);
    return parent;
}

bool fileexists(const char *path, const char *mode)
{
    bool exists = true;
    if(mode[0]=='w' || mode[0]=='a') path = parentdir(path);
    else if(findzipfile(path)) return true;
#ifdef WIN32
    if(GetFileAttributes(path[0] ? path : ".\\") == INVALID_FILE_ATTRIBUTES) exists = false;
#else
    if(access(path[0] ? path : ".", mode[0]=='w' || mode[0]=='a' ? W_OK : (mode[0]=='d' ? X_OK : R_OK)) == -1) exists = false;
#endif
    return exists;
}

int filemodifystamp(const char *path)
{
    const char *filepath = findfile(path, "r");
    if(!filepath) return -1;

#ifdef WIN32
    struct _stat buf;
    if(_stat(filepath, &buf) < 0) return -1;
#else
    struct stat buf;
    if(stat(filepath, &buf) < 0) return -1;
#endif

    return buf.st_mtime;
}

// where a file of ours is kept in the home directory, without making its folders as findfile() does when writing
const char *homefile(const char *name)
{
    static string s;
    formatstring(s, "%s%s", homedir, name);
    path(s);
    return s;
}

// the size and modified time of the file at path itself, false when it isn't an ordinary file
bool filedetails(const char *path, llong &size, llong &modified)
{
#ifdef WIN32
    struct _stat64 buf;
    if(_stat64(path, &buf) < 0 || !(buf.st_mode&_S_IFREG)) return false;
#else
    struct stat buf;
    if(stat(path, &buf) < 0 || !S_ISREG(buf.st_mode)) return false;
#endif
    size = buf.st_size;
    modified = buf.st_mtime;
    return true;
}

// sets the modified time of the file at path to now
bool touchfile(const char *path)
{
#ifdef WIN32
    return _utime(path, NULL) == 0;
#else
    return utime(path, NULL) == 0;
#endif
}

bool createdir(const char *path)
{
    size_t len = strlen(path);
    if(path[len-1]==PATHDIV)
    {
        static string strip;
        path = copystring(strip, path, len);
    }
#ifdef WIN32
    return CreateDirectory(path, NULL)!=0;
#else
    return mkdir(path, 0777)==0;
#endif
}

size_t fixdir(char *dir)
{
    path(dir);
    size_t len = strlen(dir);
    if(len > 0 && dir[len-1] != PATHDIV)
    {
        dir[len] = PATHDIV;
        dir[len+1] = '\0';
    }
    return len;
}

int filesources = 0; // goes up whenever a name can come to mean another file, for what remembers where files are

void sethomedir(const char *dir)
{
    filesources++;
    fixdir(copystring(homedir, dir));
}

void printhomedir()
{
    conoutf(colourwhite, "Home directory: %s", homedir);
}

void appendhomedir(const char *dir)
{
    concformatstring(homedir, "%c%s", PATHDIV, dir);
    fixdir(homedir);
    filesources++;
}

int maskpackagedirs(int flags)
{
    int oldmask = packagedirmask;
    packagedirmask = flags;
    return oldmask;
}

// whether a folder is one that files are found in without its name
bool ispackagedir(const char *dir)
{
    string s;
    formatstring(s, "%s%c", dir, PATHDIV);
    path(s);
    loopv(packagedirs) if(!strcmp(packagedirs[i].name, s)) return true;
    return false;
}

void addpackagedir(const char *dir, int flags)
{
    packagedir &pdir = packagedirs.add();
    fixdir(copystring(pdir.name, dir));
    pdir.flags = flags;
    filesources++;
    conoutf(colourwhite, "Added package: %s", pdir.name);
}

// a redirect stands in for a removed file once it can't be found anywhere, see src/doc/engine-systems.md
VAR(0, fileredirectverbose, 0, 1, 1);
VAR(0, fileredirectmissing, 0, 0, 1); // logs content that's missing with no redirect, to find what needs one

struct redirectdef
{
    char *removed, *replacement;
    int colour; // a slot whose diffuse texture is redirected is tinted by this, 0xFFFFFF is none
};

struct redirectentry // the result of matching one path against the redirects
{
    char *name, *replacement; // replacement is NULL when no redirect matches
    int colour;
    bool logged, warned, missing;
};

struct redirectcaptures
{
    const char *start[REDIRECT_CAPTURES];
    int len[REDIRECT_CAPTURES];
};

static struct redirectstate
{
    vector<redirectdef> defs;
    hashtable<const char *, int> exact; // the index in defs of each redirect without wildcards, by its removed path
    vector<int> patterns; // and of each with them, matched in the order they were added
    hashnameset<redirectentry> cache;
    int pass = REDIRECT_PASS_ALL; // which a loader probing several names is making, see startredirectpass

    void clearcache()
    {
        enumerate(cache, redirectentry, e, { DELETEA(e.name); DELETEA(e.replacement); });
        cache.clear();
    }

    void clear()
    {
        if(defs.length()) filesources++;
        loopv(defs)
        {
            DELETEA(defs[i].removed);
            DELETEA(defs[i].replacement);
        }
        defs.setsize(0);
        exact.clear();
        patterns.setsize(0);
        clearcache();
    }
} redirects;

static void redirectkey(const char *name, string &key)
{
    copystring(key, name);
    if(key[0] == '<') return; // composites aren't paths
    path(key); // as the file is searched for, so a/b/../c.png matches a redirect for a/c.png
    for(char *s = key; (s = strchr(s, '\\')); *s++ = '/');
}

// cubepattern's matching, recording what each wildcard took; each * takes as little as it can
static bool redirectmatch(const char *str, const char *match, const char *end, redirectcaptures &c, int n)
{
    for(; match < end; str++, match++)
    {
        if(*match == '?')
        {
            if(!*str) return false;
            if(n < REDIRECT_CAPTURES) { c.start[n] = str; c.len[n] = 1; }
            n++;
        }
        else if(*match == '*')
        {
            for(const char *s = str;; s++)
            {
                if(n < REDIRECT_CAPTURES) { c.start[n] = str; c.len[n] = int(s-str); }
                if(redirectmatch(s, match+1, end, c, n+1)) return true;
                if(!*s) return false;
            }
        }
        else if(*str != *match) return false;
    }
    return !*str;
}

static bool redirectpattern(const char *str, const char *pattern, redirectcaptures &c)
{
    for(const char *alt = pattern;;)
    {
        const char *end = strchr(alt, '|');
        if(!end) end = alt + strlen(alt);
        if(redirectmatch(str, alt, end, c, 0)) return true;
        if(!*end) return false;
        alt = end + 1;
    }
}

static void redirectreplace(const char *replacement, const redirectcaptures &c, string &out)
{
    int len = 0;
    for(const char *r = replacement; *r && len < MAXSTRLEN-1; r++)
    {
        if(*r != '$') { out[len++] = *r; continue; }
        r++; // fileredirect only lets $$ and $1 to $9 through
        if(*r == '$') { out[len++] = '$'; continue; }
        int n = *r - '1';
        for(int i = 0; i < c.len[n] && len < MAXSTRLEN-1; i++) out[len++] = c.start[n][i];
    }
    out[len] = '\0';
}

static redirectentry &redirectlookup(const char *name)
{
    string key;
    redirectkey(name, key);
    redirectentry *e = redirects.cache.access(key);
    if(e) return *e;

    redirectentry n;
    n.name = newstring(key);
    n.replacement = NULL;
    n.colour = 0xFFFFFF;
    n.logged = n.warned = n.missing = false;
    redirectcaptures c;
    redirectdef *d = NULL;
    int *index = redirects.exact.access(key);
    if(index) d = &redirects.defs[*index];
    else loopv(redirects.patterns) if(redirectpattern(key, redirects.defs[redirects.patterns[i]].removed, c))
    {
        d = &redirects.defs[redirects.patterns[i]];
        break;
    }
    if(d)
    {
        string out;
        redirectreplace(d->replacement, c, out); // an exact path has no captures, but $$ still needs filling
        n.replacement = newstring(out);
        n.colour = d->colour;
    }
    return redirects.cache.add(n);
}

static int redirecttint(int colour, int tint) // each redirect followed tints what the one before it gave
{
    int out = 0;
    loopi(3) out |= (((colour>>(i*8))&0xFF) * ((tint>>(i*8))&0xFF) / 0xFF) << (i*8);
    return out;
}

bool findredirect(const char *name, string &out, bool (*accept)(const char *replacement, void *data), void *data, int *colour)
{
    if(redirects.defs.empty() || redirects.pass == REDIRECT_PASS_NONE) return false;
    redirectentry &e = redirectlookup(name);
    const char *cur = e.replacement;
    if(!cur || !*cur) return false; // an empty replacement drops the file, so there's nothing to read
    int tint = e.colour;
    loopi(REDIRECT_DEPTH)
    {
        if(!accept || accept(cur, data))
        {
            copystring(out, cur);
            if(colour) *colour = tint;
            if(!e.logged)
            {
                if(fileredirectverbose) conoutf(colourgrey, "Redirected %s to %s", e.name, cur);
                e.logged = true;
            }
            return true;
        }
        redirectentry &next = redirectlookup(cur);
        cur = next.replacement;
        if(!cur || !*cur) return false;
        tint = redirecttint(tint, next.colour);
    }
    if(!e.warned)
    {
        scriptconoutf(colouryellow, "Redirects from %s go round in a loop or more than %d deep", e.name, REDIRECT_DEPTH);
        e.warned = true;
    }
    return false;
}

int optionalprobe::depth = 0;

// content that couldn't be found anywhere, logged once when fileredirectmissing is on and no redirect matches it
void filemissing(const char *name)
{
    if(!fileredirectmissing || optionalprobe::depth || !name || !*name) return;
    redirectentry &e = redirectlookup(name);
    if(e.replacement || e.missing) return;
    scriptconoutf(colouryellow, "Missing with no redirect: %s", e.name);
    e.missing = true;
}

static bool redirectvalid(const char *removed, const char *replacement)
{
    int captures = REDIRECT_CAPTURES;
    for(const char *alt = removed;;) // a placeholder has to be filled whichever alternative matched
    {
        int count = 0;
        const char *s = alt;
        for(; *s && *s != '|'; s++) if(*s == '*' || *s == '?') count++;
        captures = min(captures, count);
        if(!*s) break;
        alt = s + 1;
    }
    for(const char *r = replacement; *r; r++) if(*r == '$')
    {
        r++;
        if(*r == '$') continue;
        if(*r < '1' || *r > '9')
        {
            conoutf(colourred, "Redirect from %s has a $ that isn't $1 to $9 or $$: %s", removed, replacement);
            return false;
        }
        if(*r - '0' > captures)
        {
            conoutf(colourred, "Redirect from %s uses $%c, but has only %d wildcards to fill it: %s", removed, *r, captures, replacement);
            return false;
        }
    }
    return true;
}

static void fileredirect(const char *removed, const char *replacement, int *colour)
{
    int tint = *colour == INT_MIN ? 0xFFFFFF : clamp(*colour, 0, 0xFFFFFF);
    if(!*removed)
    {
        conoutf(colourred, "A redirect needs a removed path");
        return;
    }
    string key;
    redirectkey(removed, key);
    if(!redirectvalid(key, replacement)) return;
    redirects.clearcache();
    filesources++;
    bool pattern = strpbrk(key, "*?|") != NULL;
    int *index = pattern ? NULL : redirects.exact.access(key);
    if(pattern) loopv(redirects.patterns) if(!strcmp(redirects.defs[redirects.patterns[i]].removed, key))
    {
        index = &redirects.patterns[i];
        break;
    }
    if(index)
    {
        redirectdef &d = redirects.defs[*index];
        DELETEA(d.replacement);
        d.replacement = newstring(replacement);
        d.colour = tint;
        return;
    }
    int n = redirects.defs.length();
    redirectdef &d = redirects.defs.add();
    d.removed = newstring(key);
    d.replacement = newstring(replacement);
    d.colour = tint;
    if(pattern) redirects.patterns.add(n);
    else redirects.exact[d.removed] = n;
}
COMMAND(0, fileredirect, "ssb");

ICOMMAND(0, fileredirectclear, "", (), redirects.clear());

bool hasredirects() { return !redirects.defs.empty(); }

// a loader that probes several names finds the file itself under any of them before taking a redirect for one, so
// it makes two passes over them when there are redirects: the first without them, and the second with only them, as
// the files themselves have already been looked for
int redirectpasses() { return redirects.defs.empty() ? 1 : 2; }
// returns the pass it replaces for endredirectpass to restore, so a load inside another's pass leaves it as it was
int startredirectpass(int pass, int passes)
{
    int prev = redirects.pass;
    redirects.pass = passes < 2 ? REDIRECT_PASS_ALL : (pass ? REDIRECT_PASS_ONLY : REDIRECT_PASS_NONE);
    return prev;
}
void endredirectpass(int prev) { redirects.pass = prev; }

ICOMMAND(0, fileredirectlist, "", (),
{
    vector<char> buf;
    loopv(redirects.defs)
    {
        if(i) buf.add(' ');
        const char *s = escapestring(redirects.defs[i].removed);
        buf.put(s, strlen(s));
        buf.add(' ');
        s = escapestring(redirects.defs[i].replacement);
        buf.put(s, strlen(s));
        defformatstring(c, " 0x%.6X", redirects.defs[i].colour);
        buf.put(c, strlen(c));
    }
    buf.add('\0');
    result(buf.getbuf());
});

ICOMMAND(0, fileredirectmatch, "s", (char *name), // the replacement one step from name, whether or not it exists
{
    const char *r = redirects.defs.empty() ? NULL : redirectlookup(name).replacement;
    result(r ? r : "");
});

static bool readmode(const char *mode) { return mode[0]=='r' || mode[0]=='e'; }

// home, then our own packages, then the package dirs, without following redirects; NULL when a read finds nothing
static const char *searchfile(const char *filename, const char *mode, char *s)
{
    if(homedir[0])
    {
        nformatstring(s, MAXSTRLEN, "%s%s", homedir, filename);
        path(s);
        if(fileexists(s, mode)) return s;
        if(mode[0]=='w' || mode[0]=='a')
        {
            string dirs;
            copystring(dirs, s);
            path(dirs);
            char *dir = strchr(dirs[0]==PATHDIV ? dirs+1 : dirs, PATHDIV);
            while(dir)
            {
                *dir = '\0';
                if(!fileexists(dirs, "d") && !createdir(dirs)) return s;
                *dir = PATHDIV;
                dir = strchr(dir+1, PATHDIV);
            }
            return s;
        }
    }
    copystring(s, filename, MAXSTRLEN);
    path(s); // our own packages take priority
    if(mode[0]=='w' || mode[0]=='a' || fileexists(s, mode)) return s;
    loopvrev(packagedirs) if((packagedirs[i].flags & packagedirmask) == packagedirs[i].flags)
    {
        nformatstring(s, MAXSTRLEN, "%s%s", packagedirs[i].name, filename);
        path(s);
        if(fileexists(s, mode)) return s;
    }
    return NULL;
}

struct redirectsearch
{
    const char *mode;
    char *buf;
};

static bool redirectfound(const char *name, void *data)
{
    redirectsearch &r = *(redirectsearch *)data;
    return searchfile(name, r.mode, r.buf) != NULL;
}

static bool redirectresolved(const char *name, void *data)
{
    return compositename(name) || redirectfound(name, data);
}

// whether the redirects from name, followed while each step is gone, end in a drop (an empty replacement)
static bool redirectdropped(const char *name)
{
    if(redirects.pass == REDIRECT_PASS_NONE) return false;
    const char *cur = redirectlookup(name).replacement;
    loopi(REDIRECT_DEPTH)
    {
        if(!cur) return false;
        if(!*cur) return true;
        string buf;
        if(compositename(cur) || findzipfile(cur) || searchfile(cur, "r", buf)) return false;
        cur = redirectlookup(cur).replacement;
    }
    return false;
}

// whether name is there itself, gone with a replacement that is (out and its colour), dropped by a redirect, or gone
// with nothing for it
int redirectresolve(const char *name, string &out, int &colour)
{
    string buf;
    colour = 0xFFFFFF;
    if(findzipfile(name) || searchfile(name, "r", buf)) return REDIRECT_PRESENT;
    if(redirects.defs.empty()) return REDIRECT_MISSING;
    redirectsearch r = { "r", buf };
    if(findredirect(name, out, redirectresolved, &r, &colour)) return REDIRECT_REPLACED;
    colour = 0xFFFFFF;
    return redirectdropped(name) ? REDIRECT_DROPPED : REDIRECT_MISSING;
}

// how a name a loader probes for with each prefix and suffix resolves: present when any probe finds the file itself,
// replaced with the first probe a redirect fills in (its prefix and suffix, replacement and colour), dropped when a
// redirect leaves one out and none is filled in, or missing
int redirectprobe(const char *name, const char *const *prefixes, int numprefixes, const char *const *suffixes, int numsuffixes, redirectprobed &found)
{
    string buf, replacement;
    int colour, result = REDIRECT_MISSING;
    loopi(numprefixes) loopj(numsuffixes)
    {
        formatstring(buf, "%s%s%s", prefixes[i], name, suffixes[j]);
        switch(redirectresolve(buf, replacement, colour))
        {
            case REDIRECT_PRESENT: return REDIRECT_PRESENT;
            case REDIRECT_REPLACED:
                if(result == REDIRECT_REPLACED) break;
                result = REDIRECT_REPLACED;
                found.prefix = i;
                found.suffix = j;
                found.colour = colour;
                copystring(found.replacement, replacement);
                break;
            case REDIRECT_DROPPED:
                if(result == REDIRECT_MISSING) result = REDIRECT_DROPPED;
                break;
        }
    }
    return result;
}

const char *findfile(const char *filename, const char *mode)
{
    static string s;
    bool only = redirects.pass == REDIRECT_PASS_ONLY && readmode(mode);
    if(!only && searchfile(filename, mode, s)) return s;
    if(readmode(mode))
    {
        string replacement;
        redirectsearch r = { mode, s };
        if(findredirect(filename, replacement, redirectfound, &r)) return s;
    }
    if(only || mode[0]=='e') return NULL;
    copystring(s, filename);
    path(s);
    return s;
}

bool listdir(const char *dirname, bool rel, const char *ext, vector<char *> &files, int filter)
{
    size_t extsize = ext ? strlen(ext)+1 : 0;
#ifdef WIN32
    defformatstring(pathname, rel ? ".\\%s\\*.%s" : "%s\\*.%s", dirname, ext ? ext : "*");
    WIN32_FIND_DATA FindFileData;
    HANDLE Find = FindFirstFile(pathname, &FindFileData);
    if(Find != INVALID_HANDLE_VALUE)
    {
        do {
            bool isdir = FindFileData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;

            if(!(filter & LIST_FILES) && !isdir)
                continue;

            if(!(filter & LIST_DIRS) && isdir)
                continue;

            if(!ext) files.add(newstring(FindFileData.cFileName));
            else
            {
                size_t namelen = strlen(FindFileData.cFileName);
                if(namelen > extsize)
                {
                    namelen -= extsize;
                    if(FindFileData.cFileName[namelen] == '.' && strncmp(FindFileData.cFileName+namelen+1, ext, extsize-1)==0)
                        files.add(newstring(FindFileData.cFileName, namelen));
                }
            }
        } while(FindNextFile(Find, &FindFileData));
        FindClose(Find);
        return true;
    }
#else
    defformatstring(pathname, rel ? "./%s" : "%s", dirname);
    DIR *d = opendir(pathname);
    if(d)
    {
        struct dirent *de;
        while((de = readdir(d)) != NULL)
        {
            bool isdir = de->d_type == DT_DIR;

            if(de->d_type == DT_UNKNOWN && filter != LIST_ALL)
            {
                struct stat filestat;
                defformatstring(filepath, "%s/%s", pathname, de->d_name);

                lstat(filepath, &filestat);

                isdir = S_ISDIR(filestat.st_mode);
            }

            if(!(filter & LIST_FILES) && !isdir)
                continue;

            if(!(filter & LIST_DIRS) && isdir)
                continue;

            if(!ext) files.add(newstring(de->d_name));
            else
            {
                size_t namelen = strlen(de->d_name);
                if(namelen > extsize)
                {
                    namelen -= extsize;
                    if(de->d_name[namelen] == '.' && strncmp(de->d_name+namelen+1, ext, extsize-1)==0)
                        files.add(newstring(de->d_name, namelen));
                }
            }
        }
        closedir(d);
        return true;
    }
#endif
    else return false;
}

int listfiles(const char *dir, const char *ext, vector<char *> &files, int filter)
{
    string dirname;
    copystring(dirname, dir);
    path(dirname);
    size_t dirlen = strlen(dirname);
    while(dirlen > 1 && dirname[dirlen-1] == PATHDIV) dirname[--dirlen] = '\0';
    int dirs = 0;
    if(listdir(dirname, true, ext, files, filter)) dirs++;
    string s;
    if(homedir[0])
    {
        formatstring(s, "%s%s", homedir, dirname);
        if(listdir(s, false, ext, files, filter)) dirs++;
    }
    loopvrev(packagedirs) if((packagedirs[i].flags & packagedirmask) == packagedirs[i].flags)
    {
        formatstring(s, "%s%s", packagedirs[i].name, dirname);
        if(listdir(s, false, ext, files, filter)) dirs++;
    }

    // filtering not supported for zip files for now
    if(filter == LIST_ALL) dirs += listzipfiles(dirname, ext, files);

    return dirs;
}

#ifndef STANDALONE
static Sint64 rwopsseek(SDL_RWops *rw, Sint64 pos, int whence)
{
    stream *f = (stream *)rw->hidden.unknown.data1;
    if((!pos && whence==SEEK_CUR) || f->seek(pos, whence)) return (int)f->tell();
    return -1;
}

static size_t rwopsread(SDL_RWops *rw, void *buf, size_t size, size_t nmemb)
{
    stream *f = (stream *)rw->hidden.unknown.data1;
    return f->read(buf, size*nmemb)/size;
}

static size_t rwopswrite(SDL_RWops *rw, const void *buf, size_t size, size_t nmemb)
{
    stream *f = (stream *)rw->hidden.unknown.data1;
    return f->write(buf, size*nmemb)/size;
}

static int rwopsclose(SDL_RWops *rw)
{
    return 0;
}

SDL_RWops *stream::rwops()
{
    SDL_RWops *rw = SDL_AllocRW();
    if(!rw) return NULL;
    rw->hidden.unknown.data1 = this;
    rw->seek = rwopsseek;
    rw->read = rwopsread;
    rw->write = rwopswrite;
    rw->close = rwopsclose;
    return rw;
}
#endif

stream::offset stream::size()
{
    offset pos = tell(), endpos;
    if(pos < 0 || !seek(0, SEEK_END)) return -1;
    endpos = tell();
    return pos == endpos || seek(pos, SEEK_SET) ? endpos : -1;
}

bool stream::getline(char *str, size_t len)
{
    loopi(len-1)
    {
        if(read(&str[i], 1) != 1) { str[i] = '\0'; return i > 0; }
        else if(str[i] == '\n') { str[i+1] = '\0'; return true; }
    }
    if(len > 0) str[len-1] = '\0';
    return true;
}

size_t stream::printf(const char *fmt, ...)
{
    char buf[512];
    char *str = buf;
    va_list args;
#if defined(WIN32) && !defined(__GNUC__)
    va_start(args, fmt);
    int len = _vscprintf(fmt, args);
    if(len <= 0) { va_end(args); return 0; }
    if(len >= (int)sizeof(buf)) str = new char[len+1];
    _vsnprintf(str, len+1, fmt, args);
    va_end(args);
#else
    va_start(args, fmt);
    int len = vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    if(len <= 0) return 0;
    if(len >= (int)sizeof(buf))
    {
        str = new char[len+1];
        va_start(args, fmt);
        vsnprintf(str, len+1, fmt, args);
        va_end(args);
    }
#endif
    size_t n = write(str, len);
    if(str != buf) delete[] str;
    return n;
}

struct filestream : stream
{
    FILE *file;

    filestream() : file(NULL) {}
    ~filestream() { close(); }

    bool open(const char *name, const char *mode)
    {
        if(file) return false;
        file = fopen(name, mode);
        return file!=NULL;
    }

    bool opentemp(const char *name, const char *mode)
    {
        if(file) return false;
#ifdef WIN32
        file = fopen(name, mode);
#else
        file = tmpfile();
#endif
        return file!=NULL;
    }

    void close()
    {
        if(file) { fclose(file); file = NULL; }
    }

    bool end() { return feof(file)!=0; }
    offset tell()
    {
#ifdef WIN32
#ifdef __GNUC__
        offset off = ftello64(file);
#else
        offset off = _ftelli64(file);
#endif
#else
        offset off = ftello(file);
#endif
        // ftello returns LONG_MAX for directories on some platforms
        return off + 1 >= 0 ? off : -1;
    }
    bool seek(offset pos, int whence)
    {
#ifdef WIN32
#ifdef __GNUC__
        return fseeko64(file, pos, whence) >= 0;
#else
        return _fseeki64(file, pos, whence) >= 0;
#endif
#else
        return fseeko(file, pos, whence) >= 0;
#endif
    }

    size_t read(void *buf, size_t len) { return fread(buf, 1, len, file); }
    size_t write(const void *buf, size_t len) { return fwrite(buf, 1, len, file); }
    bool flush() { return !fflush(file); }
    int getchar() { return fgetc(file); }
    bool putchar(int c) { return fputc(c, file)!=EOF; }
    bool getline(char *str, size_t len) { return fgets(str, len, file)!=NULL; }
    bool putstring(const char *str) { return fputs(str, file)!=EOF; }

    size_t printf(const char *fmt, ...)
    {
        va_list v;
        va_start(v, fmt);
        int result = vfprintf(file, fmt, v);
        va_end(v);
        return max(result, 0);
    }
};

#ifndef STANDALONE
VAR(0, dbggz, 0, 0, 1);
#endif

struct gzstream : stream
{
    enum
    {
        MAGIC1   = 0x1F,
        MAGIC2   = 0x8B,
        BUFSIZE  = 16384,
        OS_UNIX  = 0x03
    };

    enum
    {
        F_ASCII    = 0x01,
        F_CRC      = 0x02,
        F_EXTRA    = 0x04,
        F_NAME     = 0x08,
        F_COMMENT  = 0x10,
        F_RESERVED = 0xE0
    };

    stream *file;
    z_stream zfile;
    uchar *buf;
    bool reading, writing, autoclose;
    uint crc;
    size_t headersize;

    gzstream() : file(NULL), buf(NULL), reading(false), writing(false), autoclose(false), crc(0), headersize(0)
    {
        zfile.zalloc = NULL;
        zfile.zfree = NULL;
        zfile.opaque = NULL;
        zfile.next_in = zfile.next_out = NULL;
        zfile.avail_in = zfile.avail_out = 0;
    }

    ~gzstream()
    {
        close();
    }

    void writeheader()
    {
        uchar header[] = { MAGIC1, MAGIC2, Z_DEFLATED, 0, 0, 0, 0, 0, 0, OS_UNIX };
        file->write(header, sizeof(header));
    }

    void readbuf(size_t size = BUFSIZE)
    {
        if(!zfile.avail_in) zfile.next_in = (Bytef *)buf;
        size = min(size, size_t(&buf[BUFSIZE] - &zfile.next_in[zfile.avail_in]));
        size_t n = file->read(zfile.next_in + zfile.avail_in, size);
        if(n > 0) zfile.avail_in += n;
    }

    uchar readbyte(size_t size = BUFSIZE)
    {
        if(!zfile.avail_in) readbuf(size);
        if(!zfile.avail_in) return 0;
        zfile.avail_in--;
        return *(uchar *)zfile.next_in++;
    }

    void skipbytes(size_t n)
    {
        while(n > 0 && zfile.avail_in > 0)
        {
            size_t skipped = min(n, size_t(zfile.avail_in));
            zfile.avail_in -= skipped;
            zfile.next_in += skipped;
            n -= skipped;
        }
        if(n <= 0) return;
        file->seek(n, SEEK_CUR);
    }

    bool checkheader()
    {
        readbuf(10);
        if(readbyte() != MAGIC1 || readbyte() != MAGIC2 || readbyte() != Z_DEFLATED) return false;
        uchar flags = readbyte();
        if(flags & F_RESERVED) return false;
        skipbytes(6);
        if(flags & F_EXTRA)
        {
            size_t len = readbyte(512);
            len |= size_t(readbyte(512))<<8;
            skipbytes(len);
        }
        if(flags & F_NAME) while(readbyte(512));
        if(flags & F_COMMENT) while(readbyte(512));
        if(flags & F_CRC) skipbytes(2);
        headersize = size_t(file->tell() - zfile.avail_in);
        return zfile.avail_in > 0 || !file->end();
    }

    bool open(stream *f, const char *mode, bool needclose, int level)
    {
        if(file) return false;
        for(; *mode; mode++)
        {
            if(*mode=='r') { reading = true; break; }
            else if(*mode=='w') { writing = true; break; }
        }
        if(reading)
        {
            if(inflateInit2(&zfile, -MAX_WBITS) != Z_OK) reading = false;
        }
        else if(writing && deflateInit2(&zfile, level, Z_DEFLATED, -MAX_WBITS, min(MAX_MEM_LEVEL, 8), Z_DEFAULT_STRATEGY) != Z_OK) writing = false;
        if(!reading && !writing) return false;

        file = f;
        crc = crc32(0, NULL, 0);
        buf = new uchar[BUFSIZE];

        if(reading)
        {
            if(!checkheader()) { stopreading(); return false; }
        }
        else if(writing) writeheader();

        autoclose = needclose;
        return true;
    }

    uint getcrc() { return crc; }

    void finishreading()
    {
        if(!reading) return;
#ifndef STANDALONE
        if(dbggz)
        {
            uint checkcrc = 0, checksize = 0;
            loopi(4) checkcrc |= uint(readbyte()) << (i*8);
            loopi(4) checksize |= uint(readbyte()) << (i*8);
            if(checkcrc != crc)
                conoutf(colourred, "Gzip crc check failed: read %X, calculated %X", checkcrc, crc);
            if(checksize != zfile.total_out)
                conoutf(colourred, "Gzip size check failed: read %u, calculated %u", checksize, uint(zfile.total_out));
        }
#endif
    }

    void stopreading()
    {
        if(!reading) return;
        inflateEnd(&zfile);
        reading = false;
    }

    void finishwriting()
    {
        if(!writing) return;
        for(;;)
        {
            int err = zfile.avail_out > 0 ? deflate(&zfile, Z_FINISH) : Z_OK;
            if(err != Z_OK && err != Z_STREAM_END) break;
            flushbuf();
            if(err == Z_STREAM_END) break;
        }
        uchar trailer[8] =
        {
            uchar(crc&0xFF), uchar((crc>>8)&0xFF), uchar((crc>>16)&0xFF), uchar((crc>>24)&0xFF),
            uchar(zfile.total_in&0xFF), uchar((zfile.total_in>>8)&0xFF), uchar((zfile.total_in>>16)&0xFF), uchar((zfile.total_in>>24)&0xFF)
        };
        file->write(trailer, sizeof(trailer));
    }

    void stopwriting()
    {
        if(!writing) return;
        deflateEnd(&zfile);
        writing = false;
    }

    void close()
    {
        if(reading) finishreading();
        stopreading();
        if(writing) finishwriting();
        stopwriting();
        DELETEA(buf);
        if(autoclose) DELETEP(file);
    }

    bool end() { return !reading && !writing; }
    offset tell() { return reading ? zfile.total_out : (writing ? zfile.total_in : offset(-1)); }
    offset rawtell() { return file ? file->tell() : offset(-1); }

    offset size()
    {
        if(!file) return -1;
        offset pos = file->tell();
        if(!file->seek(-4, SEEK_END)) return -1;
        uint isize = file->getlil<uint>();
        return file->seek(pos, SEEK_SET) ? isize : offset(-1);
    }

    offset rawsize() { return file ? file->size() : offset(-1); }

    bool seek(offset pos, int whence)
    {
        if(writing || !reading) return false;

        if(whence == SEEK_END)
        {
            uchar skip[512];
            while(read(skip, sizeof(skip)) == sizeof(skip));
            return !pos;
        }
        else if(whence == SEEK_CUR) pos += zfile.total_out;

        if(pos >= (offset)zfile.total_out) pos -= zfile.total_out;
        else if(pos < 0 || !file->seek(headersize, SEEK_SET)) return false;
        else
        {
            if(zfile.next_in && zfile.total_in <= uint(zfile.next_in - buf))
            {
                zfile.avail_in += zfile.total_in;
                zfile.next_in -= zfile.total_in;
            }
            else
            {
                zfile.avail_in = 0;
                zfile.next_in = NULL;
            }
            inflateReset(&zfile);
            crc = crc32(0, NULL, 0);
        }

        uchar skip[512];
        while(pos > 0)
        {
            size_t skipped = (size_t)min(pos, (offset)sizeof(skip));
            if(read(skip, skipped) != skipped) { stopreading(); return false; }
            pos -= skipped;
        }

        return true;
    }

    size_t read(void *buf, size_t len)
    {
        if(!reading || !buf || !len) return 0;
        zfile.next_out = (Bytef *)buf;
        zfile.avail_out = len;
        while(zfile.avail_out > 0)
        {
            if(!zfile.avail_in)
            {
                readbuf(BUFSIZE);
                if(!zfile.avail_in) { stopreading(); break; }
            }
            int err = inflate(&zfile, Z_NO_FLUSH);
            if(err == Z_STREAM_END) { crc = crc32(crc, (Bytef *)buf, len - zfile.avail_out); finishreading(); stopreading(); return len - zfile.avail_out; }
            else if(err != Z_OK) { stopreading(); break; }
        }
        crc = crc32(crc, (Bytef *)buf, len - zfile.avail_out);
        return len - zfile.avail_out;
    }

    bool flushbuf(bool full = false)
    {
        if(full) deflate(&zfile, Z_SYNC_FLUSH);
        if(zfile.next_out && zfile.avail_out < BUFSIZE)
        {
            if(file->write(buf, BUFSIZE - zfile.avail_out) != BUFSIZE - zfile.avail_out || (full && !file->flush()))
                return false;
        }
        zfile.next_out = buf;
        zfile.avail_out = BUFSIZE;
        return true;
    }

    bool flush() { return flushbuf(true); }

    size_t write(const void *buf, size_t len)
    {
        if(!writing || !buf || !len) return 0;
        zfile.next_in = (Bytef *)buf;
        zfile.avail_in = len;
        while(zfile.avail_in > 0)
        {
            if(!zfile.avail_out && !flushbuf()) { stopwriting(); break; }
            int err = deflate(&zfile, Z_NO_FLUSH);
            if(err != Z_OK) { stopwriting(); break; }
        }
        crc = crc32(crc, (Bytef *)buf, len - zfile.avail_in);
        return len - zfile.avail_in;
    }
};

struct utf8stream : stream
{
    enum
    {
        BUFSIZE = 4096
    };
    stream *file;
    offset pos;
    size_t bufread, bufcarry, buflen;
    bool reading, writing, autoclose;
    uchar buf[BUFSIZE];

    utf8stream() : file(NULL), pos(0), bufread(0), bufcarry(0), buflen(0), reading(false), writing(false), autoclose(false)
    {
    }

    ~utf8stream()
    {
        close();
    }

    bool readbuf(size_t size = BUFSIZE)
    {
        if(bufread >= bufcarry) { if(bufcarry > 0 && bufcarry < buflen) memmove(buf, &buf[bufcarry], buflen - bufcarry); buflen -= bufcarry; bufread = bufcarry = 0; }
        size_t n = file->read(&buf[buflen], min(size, BUFSIZE - buflen));
        if(n <= 0) return false;
        buflen += n;
        size_t carry = bufcarry;
        bufcarry += decodeutf8(&buf[bufcarry], BUFSIZE-bufcarry, &buf[bufcarry], buflen-bufcarry, &carry);
        if(carry > bufcarry && carry < buflen) { memmove(&buf[bufcarry], &buf[carry], buflen - carry); buflen -= carry - bufcarry; }
        return true;
    }

    bool checkheader()
    {
        size_t n = file->read(buf, 3);
        if(n == 3 && buf[0] == 0xEF && buf[1] == 0xBB && buf[2] == 0xBF) return true;
        buflen = n;
        return false;
    }

    bool open(stream *f, const char *mode, bool needclose)
    {
        if(file) return false;
        for(; *mode; mode++)
        {
            if(*mode=='r') { reading = true; break; }
            else if(*mode=='w') { writing = true; break; }
        }
        if(!reading && !writing) return false;

        file = f;

        if(reading) checkheader();

        autoclose = needclose;
        return true;
    }

    void finishreading()
    {
        if(!reading) return;
    }

    void stopreading()
    {
        if(!reading) return;
        reading = false;
    }

    void stopwriting()
    {
        if(!writing) return;
        writing = false;
    }

    void close()
    {
        stopreading();
        stopwriting();
        if(autoclose) DELETEP(file);
    }

    bool end() { return !reading && !writing; }
    offset tell() { return reading || writing ? pos : offset(-1); }

    bool seek(offset off, int whence)
    {
        if(writing || !reading) return false;

        if(whence == SEEK_END)
        {
            uchar skip[512];
            while(read(skip, sizeof(skip)) == sizeof(skip));
            return !off;
        }
        else if(whence == SEEK_CUR) off += pos;

        if(off >= pos) off -= pos;
        else if(off < 0 || !file->seek(0, SEEK_SET)) return false;
        else
        {
            bufread = bufcarry = buflen = 0;
            pos = 0;
            checkheader();
        }

        uchar skip[512];
        while(off > 0)
        {
            size_t skipped = (size_t)min(off, (offset)sizeof(skip));
            if(read(skip, skipped) != skipped) { stopreading(); return false; }
            off -= skipped;
        }

        return true;
    }

    size_t read(void *dst, size_t len)
    {
        if(!reading || !dst || !len) return 0;
        size_t next = 0;
        while(next < len)
        {
            if(bufread >= bufcarry) { if(readbuf(BUFSIZE)) continue; stopreading(); break; }
            size_t n = min(len - next, bufcarry - bufread);
            memcpy(&((uchar *)dst)[next], &buf[bufread], n);
            next += n;
            bufread += n;
        }
        pos += next;
        return next;
    }

    bool getline(char *dst, size_t len)
    {
        if(!reading || !dst || !len) return false;
        --len;
        size_t next = 0;
        while(next < len)
        {
            if(bufread >= bufcarry) { if(readbuf(BUFSIZE)) continue; stopreading(); if(!next) return false; break; }
            size_t n = min(len - next, bufcarry - bufread);
            uchar *endline = (uchar *)memchr(&buf[bufread], '\n', n);
            if(endline) { n = endline+1 - &buf[bufread]; len = next + n; }
            memcpy(&((uchar *)dst)[next], &buf[bufread], n);
            next += n;
            bufread += n;
        }
        dst[next] = '\0';
        pos += next;
        return true;
    }

    size_t write(const void *src, size_t len)
    {
        if(!writing || !src || !len) return 0;
        uchar dst[512];
        size_t next = 0;
        while(next < len)
        {
            size_t carry = 0, n = encodeutf8(dst, sizeof(dst), &((uchar *)src)[next], len - next, &carry);
            if(n > 0 && file->write(dst, n) != n) { stopwriting(); break; }
            next += carry;
        }
        pos += next;
        return next;
    }

    bool flush() { return file->flush(); }
};

stream *openrawfile(const char *filename, const char *mode)
{
    const char *found = findfile(filename, mode);
    if(!found) return NULL;
    filestream *file = new filestream;
    if(!file->open(found, mode)) { delete file; return NULL; }
    return file;
}

// everywhere findfile() looks for a file to read, in the same order, for something else to try as that needs the main thread
void filepaths(const char *filename, vector<char *> &paths)
{
    string s;
    if(homedir[0])
    {
        formatstring(s, "%s%s", homedir, filename);
        paths.add(newstring(path(s)));
    }
    copystring(s, filename);
    paths.add(newstring(path(s)));
    loopvrev(packagedirs) if((packagedirs[i].flags & packagedirmask) == packagedirs[i].flags)
    {
        formatstring(s, "%s%s", packagedirs[i].name, filename);
        paths.add(newstring(path(s)));
    }
}

// opens exactly this file, which any thread can do
stream *openpath(const char *path, const char *mode)
{
    filestream *file = new filestream;
    if(!file->open(path, mode)) { delete file; return NULL; }
    return file;
}

static stream *openunredirected(const char *filename, const char *mode)
{
    stream *s = openzipfile(filename, mode);
    if(s) return s;
    string buf;
    const char *found = searchfile(filename, mode, buf);
    if(!found) return NULL;
    filestream *file = new filestream;
    if(!file->open(found, mode)) { delete file; return NULL; }
    return file;
}

struct redirectopen
{
    const char *mode;
    stream *s;
};

static bool redirectopened(const char *name, void *data)
{
    redirectopen &o = *(redirectopen *)data;
    o.s = openunredirected(name, o.mode);
    return o.s != NULL;
}

stream *openfile(const char *filename, const char *mode)
{
    stream *s = redirects.pass == REDIRECT_PASS_ONLY && readmode(mode) ? NULL : openunredirected(filename, mode);
    if(s || !readmode(mode)) return s;
    string replacement;
    redirectopen o = { mode, NULL };
    findredirect(filename, replacement, redirectopened, &o);
    return o.s;
}

stream *opentempfile(const char *name, const char *mode)
{
    const char *found = findfile(name, mode);
    filestream *file = new filestream;
    if(!file->opentemp(found ? found : name, mode)) { delete file; return NULL; }
    return file;
}

stream *opengzfile(const char *filename, const char *mode, stream *file, int level)
{
    stream *source = file ? file : openfile(filename, mode);
    if(!source) return NULL;
    gzstream *gz = new gzstream;
    if(!gz->open(source, mode, !file, level)) { if(!file) delete source; delete gz; return NULL; }
    return gz;
}

stream *openutf8file(const char *filename, const char *mode, stream *file)
{
    stream *source = file ? file : openfile(filename, mode);
    if(!source) return NULL;
    utf8stream *utf8 = new utf8stream;
    if(!utf8->open(source, mode, !file)) { if(!file) delete source; delete utf8; return NULL; }
    return utf8;
}

char *loadstream(stream *f, size_t *size, bool utf8)
{
    if(!f->seek(0, SEEK_SET)) return NULL;
    stream::offset flen = f->size();
    if(flen <= 0) return NULL;
    size_t len = (size_t)flen;
    char *buf = new (false) char[len+1];
    if(!buf) return NULL;
    size_t offset = 0;
    if(utf8 && len >= 3)
    {
        if(f->read(buf, 3) != 3) { delete[] buf; return NULL; }
        if(((uchar *)buf)[0] == 0xEF && ((uchar *)buf)[1] == 0xBB && ((uchar *)buf)[2] == 0xBF) len -= 3;
        else offset += 3;
    }
    size_t rlen = f->read(&buf[offset], len-offset);
    if(rlen != len-offset) { delete[] buf; return NULL; }
    if(utf8) len = decodeutf8((uchar *)buf, len, (uchar *)buf, len);
    buf[len] = '\0';
    if(size!=NULL) *size = len;
    return buf;
}

char *loadfile(const char *fn, size_t *size, bool utf8)
{
    stream *f = openfile(fn, "rb");
    if(!f) return NULL;
    char *buf = loadstream(f, size, utf8);
    delete f;
    return buf;
}
