// packs the levels of a texture smaller for the GPU, for workers so it only touches what it's given

enum { TEXPACK_NONE = 0, TEXPACK_CHANNELS, TEXPACK_BC1, TEXPACK_BC3, TEXPACK_BC4, TEXPACK_BC5, TEXPACK_NORMAL }; // TEXPACK_NORMAL is BC5 without blue

enum { TEXCHAN_ZERO = 4, TEXCHAN_ONE }; // where a channel of the texture comes from, besides one of those kept

// what the channels of an image hold
struct texchannels
{
    int kept[4], numkept; // the channels that differ from each other and aren't all 0 or all 255
    int source[4]; // for red, green, blue and alpha, which of those kept it's the same as, TEXCHAN_ZERO or TEXCHAN_ONE

    void find(const uchar *data, int w, int h, int bpp, int pitch);
};

extern bool texinward(const uchar *data, int w, int h, int bpp, int pitch);
extern int texpackblock(int mode); // bytes in a block of 4x4 pixels, 0 if it isn't made of them
extern size_t texpacksize(int mode, int channels, int w, int h);
extern void texpacklevel(int mode, const int *kept, int channels, const uchar *src, int w, int h, int bpp, int pitch, uchar *dst);
