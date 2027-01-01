#define CPP_ENGINE_SOUND 1
#include "engine.h"

ALCdevice *snddev = NULL;
ALCcontext *sndctx = NULL;

bool nosound = true, canmusic = false;
bool al_ext_efx = false, al_soft_spatialize = false, al_ext_float32 = false;
ALCint al_sample_rate = ALC_INVALID;
const char *al_errfunc = NULL, *al_errfile = NULL;
uint al_errline = 0;
static int mapsoundmillis;
static bool mapsoundsynced = false;

LPALGENAUXILIARYEFFECTSLOTS    alGenAuxiliaryEffectSlots    = NULL;
LPALDELETEAUXILIARYEFFECTSLOTS alDeleteAuxiliaryEffectSlots = NULL;
LPALAUXILIARYEFFECTSLOTI       alAuxiliaryEffectSloti       = NULL;
LPALGENEFFECTS                 alGenEffects                 = NULL;
LPALDELETEEFFECTS              alDeleteEffects              = NULL;
LPALISEFFECT                   alIsEffect                   = NULL;
LPALEFFECTI                    alEffecti                    = NULL;
LPALEFFECTF                    alEffectf                    = NULL;
LPALEFFECTFV                   alEffectfv                   = NULL;
LPALGENFILTERS                 alGenFilters                 = NULL;
LPALDELETEFILTERS              alDeleteFilters              = NULL;
LPALISFILTER                   alIsFilter                   = NULL;
LPALFILTERI                    alFilteri                    = NULL;
LPALFILTERF                    alFilterf                    = NULL;

static void getextsoundprocs()
{
    if(!al_ext_efx) return;

    alGenAuxiliaryEffectSlots    = (LPALGENAUXILIARYEFFECTSLOTS)   alGetProcAddress("alGenAuxiliaryEffectSlots");
    alDeleteAuxiliaryEffectSlots = (LPALDELETEAUXILIARYEFFECTSLOTS)alGetProcAddress("alDeleteAuxiliaryEffectSlots");
    alAuxiliaryEffectSloti       = (LPALAUXILIARYEFFECTSLOTI)      alGetProcAddress("alAuxiliaryEffectSloti");
    alGenEffects                 = (LPALGENEFFECTS)                alGetProcAddress("alGenEffects");
    alDeleteEffects              = (LPALDELETEEFFECTS)             alGetProcAddress("alDeleteEffects");
    alIsEffect                   = (LPALISEFFECT)                  alGetProcAddress("alIsEffect");
    alEffecti                    = (LPALEFFECTI)                   alGetProcAddress("alEffecti");
    alEffectf                    = (LPALEFFECTF)                   alGetProcAddress("alEffectf");
    alEffectfv                   = (LPALEFFECTFV)                  alGetProcAddress("alEffectfv");
    alGenFilters                 = (LPALGENFILTERS)                alGetProcAddress("alGenFilters");
    alDeleteFilters              = (LPALDELETEFILTERS)             alGetProcAddress("alDeleteFilters");
    alIsFilter                   = (LPALISFILTER)                  alGetProcAddress("alIsFilter");
    alFilteri                    = (LPALFILTERI)                   alGetProcAddress("alFilteri");
    alFilterf                    = (LPALFILTERF)                   alGetProcAddress("alFilterf");
}

soundslot previewslot;
hashnameset<soundsample> soundsamples;
Slotmanager<soundslot> gamesounds;
vector<soundslot> mapsounds;
vector<SoundHandle> soundmap;
vector<soundsource> soundsources;
SDL_Thread *music_thread = NULL;
SDL_mutex *music_mutex = NULL;
musicstream *music = NULL;
vector<soundstream *> soundstreams; // only touched with the music mutex held

vector<Sharedptr<soundenv>> soundenvs;
vector<soundenvzone> envzones;
vector<soundenvzone *> sortedenvzones;
soundenvzone *insideenvzone = NULL;

Sharedptr<soundenv> newsoundenv;
vector<soundefxslot> soundefxslots;

static int duckers = 0;

FVAR(IDF_READONLY, soundduckstate,   0.0f,   0.0f, 1.0f);
FVAR(IDF_PERSIST,  musicduckfactor,  0.0f,  0.33f, 1.0f);
FVAR(IDF_PERSIST,  soundduckfactor,  0.0f,  0.67f, 1.0f);
FVAR(IDF_PERSIST,  soundduckattack,  0.0f, 0.005f, 1.0f);
FVAR(IDF_PERSIST,  soundduckrelease, 0.0f, 0.001f, 1.0f);

// music in a match gives way to the loudest map sound heard that asks for it, down to silence at that sound's full volume
static float musicyieldpeak = 0;
FVAR(IDF_READONLY, musicyieldstate, 0.0f,   0.0f, 1.0f);
FVAR(IDF_PERSIST,  musicyield,      0.0f,   1.0f, 1.0f); // how far it gives way, 0 = never
FVAR(IDF_PERSIST,  musicyieldspeed, 0.0f, 0.002f, 1.0f);

static Sharedptr<soundenv> soundenvfroment(entity *ent)
{
    ASSERT(ent);

    int index = ent->attrs[0] - 1;
    if(soundenvs.inrange(index)) return soundenvs[index];

    return Sharedptr<soundenv>();
}

void allocsoundefxslots();
VARF(IDF_PERSIST, maxsoundefxslots, 1, 3, 10, allocsoundefxslots());
VAR(0, soundefxslotdebug, 0, 0, 1);

static void putsoundefxslots() { loopv(soundefxslots) soundefxslots[i].put(); }

// these point into envzones, so have to go whenever it changes, until the next update sorts them again
static void dropsortedenvzones()
{
    sortedenvzones.setsize(0);
    insideenvzone = NULL;
}

static void delsoundfxslots()
{
    dropsortedenvzones();
    putsoundefxslots();
    loopv(soundefxslots) soundefxslots[i].del();
    soundefxslots.shrink(0);
}

void allocsoundefxslots()
{
    delsoundfxslots();

    loopi(maxsoundefxslots)
    {
        soundefxslot &slot = soundefxslots.add();
        slot.gen();
    }
}

static void getsoundefxslot(soundefxslot **hook, bool priority = false)
{
    if(soundefxslots.empty()) return;

    loopv(soundefxslots) if(!soundefxslots[i].hook)
    {
        soundefxslots[i].hook = hook;
        *hook = &soundefxslots[i];

        if(soundefxslotdebug) conoutf(colourwhite, "getsoundefxslot: free slot found: %u", soundefxslots[i].id);

        return;
    }

    // Free slot not found, find one that hasn't been used recently
    soundefxslot *oldest = &soundefxslots[0];
    for(int i = 1; i < soundefxslots.length(); ++i)
    {
        if(soundefxslots[i].lastused < oldest->lastused)
            oldest = &soundefxslots[i];
    }
    oldest->put();
    oldest->hook = hook;
    *hook = oldest;

    if(soundefxslotdebug) conoutf(colourwhite, "getsoundefxslot: oldest slot found: %u, last used %u ms ago",
        oldest->id, lastmillis - oldest->lastused);
}

FVAR(IDF_PERSIST, soundefxgain, 0.0f, 1.0f, 10.0f);

void soundenv::setparams(ALuint effect)
{
    float gain = props[SOUNDENV_PROP_GAIN].get<float>() * soundefxgain;
    gain = clamp(gain, AL_EAXREVERB_MIN_GAIN, AL_EAXREVERB_MAX_GAIN);

    alEffecti (effect, AL_EFFECT_TYPE,                     AL_EFFECT_EAXREVERB);
    alEffectf (effect, AL_EAXREVERB_DENSITY,               props[SOUNDENV_PROP_DENSITY]);
    alEffectf (effect, AL_EAXREVERB_DIFFUSION,             props[SOUNDENV_PROP_DIFFUSION]);
    alEffectf (effect, AL_EAXREVERB_GAIN,                  gain);
    alEffectf (effect, AL_EAXREVERB_GAINHF,                props[SOUNDENV_PROP_GAINHF]);
    alEffectf (effect, AL_EAXREVERB_GAINLF,                props[SOUNDENV_PROP_GAINLF]);
    alEffectf (effect, AL_EAXREVERB_DECAY_TIME,            props[SOUNDENV_PROP_DECAY_TIME]);
    alEffectf (effect, AL_EAXREVERB_DECAY_HFRATIO,         props[SOUNDENV_PROP_DECAY_HFRATIO]);
    alEffectf (effect, AL_EAXREVERB_DECAY_LFRATIO,         props[SOUNDENV_PROP_DECAY_LFRATIO]);
    alEffectf (effect, AL_EAXREVERB_REFLECTIONS_GAIN,      props[SOUNDENV_PROP_REFL_GAIN]);
    alEffectf (effect, AL_EAXREVERB_REFLECTIONS_DELAY,     props[SOUNDENV_PROP_REFL_DELAY]);
    alEffectf (effect, AL_EAXREVERB_LATE_REVERB_GAIN,      props[SOUNDENV_PROP_LATE_GAIN]);
    alEffectf (effect, AL_EAXREVERB_LATE_REVERB_DELAY,     props[SOUNDENV_PROP_LATE_DELAY]);
    alEffectf (effect, AL_EAXREVERB_ECHO_TIME,             props[SOUNDENV_PROP_ECHO_TIME]);
    alEffectf (effect, AL_EAXREVERB_ECHO_DEPTH,            props[SOUNDENV_PROP_ECHO_DELAY]);
    alEffectf (effect, AL_EAXREVERB_MODULATION_TIME,       props[SOUNDENV_PROP_MOD_TIME]);
    alEffectf (effect, AL_EAXREVERB_MODULATION_DEPTH,      props[SOUNDENV_PROP_MOD_DELAY]);
    alEffectf (effect, AL_EAXREVERB_AIR_ABSORPTION_GAINHF, props[SOUNDENV_PROP_ABSORBTION_GAINHF]);
    alEffectf (effect, AL_EAXREVERB_HFREFERENCE,           props[SOUNDENV_PROP_HFREFERENCE]);
    alEffectf (effect, AL_EAXREVERB_LFREFERENCE,           props[SOUNDENV_PROP_LFREFERENCE]);
    alEffectf (effect, AL_EAXREVERB_ROOM_ROLLOFF_FACTOR,   props[SOUNDENV_PROP_ROOM_ROLLOFF]);
    alEffecti (effect, AL_EAXREVERB_DECAY_HFLIMIT,         props[SOUNDENV_PROP_DECAY_HFLIMIT]);

    ASSERT(alGetError() == AL_NO_ERROR);
}

void soundenv::updatezoneparams(int envindex)
{
    loopv(envzones)
    {
        soundenvzone &zone = envzones[i];
        if(zone.ent && (zone.ent->attrs[0] - 1) == envindex) zone.refreshfroment();
        if(zone.env.get() == this && zone.efxslot) zone.attachparams();
    }
}

void soundenvzone::attachparams()
{
    ASSERT(efxslot && env);

    if(!alIsEffect(effect))
    {
        alGenEffects(1, &effect);
        ASSERT(alGetError() == AL_NO_ERROR);
    }

    env->setparams(effect);

    alAuxiliaryEffectSloti(efxslot->id, AL_EFFECTSLOT_EFFECT, effect);
    alAuxiliaryEffectSloti(efxslot->id, AL_EFFECTSLOT_AUXILIARY_SEND_AUTO, AL_TRUE);

    ALenum err = alGetError();

    if(err != AL_NO_ERROR)
    {
        conoutf(colourred, "ERROR %d", err);
        ASSERT(err == AL_NO_ERROR);
    }

    ASSERT(alGetError() == AL_NO_ERROR);
}

ALuint soundenvzone::getefxslot()
{
    if(!efxslot)
    {
        getsoundefxslot(&efxslot);

        if(!efxslot) return AL_INVALID;

        attachparams();
    }

    efxslot->lastused = lastmillis;

    return efxslot->id;
}

void soundenvzone::froment(entity *newent)
{
    ent = newent;
    env = soundenvfroment(ent);
    bbmin = vec(ent->o).sub(vec(ent->attrs[1], ent->attrs[2], ent->attrs[3]));
    bbmax = vec(ent->o).add(vec(ent->attrs[1], ent->attrs[2], ent->attrs[3]));
    loopi(16)
    {
        uint val = ent->attrs[4 + (i / 4)];
        val = (val >> ((i % 4) * 8)) & 0xFF;
        fadevals[i] = clamp(val, 0, 100);
    }
    if(efxslot) efxslot->put();
}

void soundenvzone::refreshfroment()
{
    ASSERT(ent);
    froment(ent);
}

float soundenvzone::getvolume()
{
    if(!ent) return 0.0f;
    return (float)ent->attrs[1] * (float)ent->attrs[2] * (float)ent->attrs[3];
}

void soundenvzone::updatepan()
{
    if(!efxslot) return;

    if(this == insideenvzone)
    {
        alEffectfv(effect, AL_EAXREVERB_REFLECTIONS_PAN, vec(0, 0, 0).v);
        alEffectfv(effect, AL_EAXREVERB_LATE_REVERB_PAN, vec(0, 0, 0).v);
    }
    else
    {
        ASSERT(ent);

        static constexpr float PANFACTOR_DIST = 1.0f/128.0f;

        float dist = camera1->o.dist_to_bb(bbmin, bbmax);
        float panfactor = clamp(dist * PANFACTOR_DIST, 0.0f, 1.0f);

        vec pan = vec(ent->o).sub(camera1->o);
        pan.rotate_around_z(-camera1->yaw*RAD).normalize().mul(panfactor);
        pan.x *= -1.0f;

        alEffectfv(effect, AL_EAXREVERB_REFLECTIONS_PAN, pan.v);
        alEffectfv(effect, AL_EAXREVERB_LATE_REVERB_PAN, pan.v);
    }

    alAuxiliaryEffectSloti(efxslot->id, AL_EFFECTSLOT_EFFECT, effect);
}

bool soundenvzone::isvalid() { return ent && env; }

static void sortenvzones()
{
    dropsortedenvzones();

    if(envzones.empty()) return;

    sortedenvzones.reserve(envzones.length());
    sortedenvzones.add(&envzones[0]);

    for(int i = 0; i < envzones.length(); ++i)
    {
        soundenvzone &zone = envzones[i];
        float dist = camera1->o.dist_to_bb(zone.bbmin, zone.bbmax);

        if(camera1->o.insidebb(zone.bbmin, zone.bbmax))
        {
            // smaller zones take priority over larger ones in case of overlap
            float curvolume = !insideenvzone ? 0.0f : insideenvzone->getvolume();
            float newvolume = zone.getvolume();

            if(!insideenvzone || newvolume < curvolume) insideenvzone = &zone;
        }

        for(int j = 0; i && j <= sortedenvzones.length(); ++j)
        {
            if(zone.isvalid() && (j >= sortedenvzones.length() ||
                dist <= camera1->o.dist_to_bb(sortedenvzones[j]->bbmin, sortedenvzones[j]->bbmax)))
            {
                sortedenvzones.insert(j, &zone);
                break;
            }
        }
    }
}

static inline int maxactivezones() { return min(sortedenvzones.length(), maxsoundefxslots); }

static void panenvzones()
{
    loopi(maxactivezones()) sortedenvzones[i]->updatepan();
    if(insideenvzone) insideenvzone->updatepan();
}

static soundenvzone *getactiveenvzone(const vec &pos)
{
    soundenvzone *bestzone = NULL;

    loopi(maxactivezones())
    {
        soundenvzone *zone = sortedenvzones[i];

        if(!pos.insidebb(zone->bbmin, zone->bbmax)) continue;

        float curvolume = !bestzone ? 0.0f : bestzone->getvolume();
        float newvolume = zone->getvolume();

        if(!bestzone || newvolume < curvolume) bestzone = zone;
    }

    return bestzone;
}

static soundenvzone *buildenvzone(entity *ent)
{
    dropsortedenvzones();
    putsoundefxslots(); // they point into envzones too, and are taken again as sounds need them
    soundenvzone &newzone = envzones.add();
    newzone.froment(ent);

    return &newzone;
}

static void buildenvzones()
{
    dropsortedenvzones();
    envzones.shrink(0);
    vector<extentity *> &ents = entities::getents();
    loopv(ents)
    {
        extentity *ent = ents[i];
        if(ent->flags&EF_VIRTUAL) continue; // skip virtual entities
        if(ent->type == ET_SOUNDENV) buildenvzone(ent);
    }
}

void updateenvzone(entity *ent)
{
    int index = -1;

    loopv(envzones) if(envzones[i].ent == ent)
    {
        index = i;
        break;
    }

    if(ent->type != ET_SOUNDENV && index >= 0)
    {
        dropsortedenvzones();
        putsoundefxslots();
        envzones.remove(index);
    }
    else if(ent->type == ET_SOUNDENV)
    {
        if(index >= 0) envzones[index].froment(ent);
        else buildenvzone(ent); // zone hasn't been created for this ent
    }
}

static void getcamerasoundzone()
{
    soundenvzone *zone = getactiveenvzone(camera1->o);
    if(!zone) return;

    vector<extentity *> &ents = entities::getents();
    int entindex = -1;

    // Find matching entity
    loopv(ents) if(zone->ent && zone->ent == ents[i])
    {
        entindex = i;
        break;
    }

    intret(entindex);
}
COMMAND(0, getcamerasoundzone, "");

void initmapsound()
{
    buildenvzones();
    mapsoundmillis = lastmillis;
    mapsoundsynced = false;
}

// looping map sounds play from the match clock so every player hears the same part, or from the map load when it isn't running
static int mapsoundclock()
{
    int sync = game::gettimesync();
    return sync > 0 ? sync : lastmillis - mapsoundmillis;
}

// when the match clock starts they move to its position once, or those there from the start never match those who join later
static void syncmapsounds()
{
    bool synced = game::gettimesync() > 0;
    if(synced && !mapsoundsynced) loopv(soundsources)
    {
        soundsource &s = soundsources[i];
        if(s.valid() && s.flags&SND_MAP && s.flags&SND_LOOP) s.resync();
    }
    mapsoundsynced = synced;
}

SVARF(IDF_INIT, sounddevice, "", initwarning("sound configuration", INIT_RESET, CHANGE_SOUND));
VARF(IDF_INIT, soundmaxsources, 1, 200, 1000, initwarning("sound configuration", INIT_RESET, CHANGE_SOUND));
VAR(IDF_PERSIST, soundmaxstreams, 1, 4, 16); // streamed sounds read at once, the loudest first
FVAR(IDF_PERSIST, soundstreamswap, 1, 1.25f, 100); // how much louder a streamed sound must be to take a playing one's place
FVAR(IDF_PERSIST, soundmapfloor, 0, 0.02f, 0.5f); // map sounds fade to nothing where their distance falloff reaches this, 0 = they carry on forever
VARF(IDF_INIT, soundlimiter, 0, 1, 1, initwarning("sound configuration", INIT_RESET, CHANGE_SOUND)); // keeps a loud mix from clipping

#define SOUNDVOL(oldname, newname, def) \
    FVAR(IDF_PERSIST, sound##newname##vol, 0, def, 1.0f); \
    ICOMMAND(0, oldname##vol, "iN$", (int *n, int *numargs, ident *id), \
        if(*numargs > 0) sound##newname##vol = clamp(*n, 0, 255) / 255.f; \
        else if(*numargs < 0) intret(int(sound##newname##vol * 255)); \
        else printvar(id, int(sound##newname##vol * 255)); \
    );

SOUNDVOL(master, master, 1.0f);
SOUNDVOL(sound, effect, 1.0f);
SOUNDVOL(musicmenu, musicmenu, 0.75f);
SOUNDVOL(musicprogress, musicprogress, 0.5f);
SOUNDVOL(musicintermission, musicintermission, 0.5f);
SOUNDVOL(musicgame, musicgame, 0.25f);
SOUNDVOL(musicedit, musicedit, 0.25f);

int musiccontext = MUSIC_MENU; // set by the game as it changes

// whether sounds held whole are 16 bits a sample rather than 32
VARF(IDF_INIT, soundcompact, 0, 0, 1, initwarning("sound configuration", INIT_RESET, CHANGE_SOUND));
static inline int sampletype() { return al_ext_float32 && !soundcompact ? soundfile::FLOAT : soundfile::SHORT; }

float soundmusicvolume()
{
    switch(musiccontext)
    {
        case MUSIC_PROGRESS: return soundmusicprogressvol;
        case MUSIC_INTERMISSION: return soundmusicintermissionvol;
        case MUSIC_GAME: return soundmusicgamevol;
        case MUSIC_EDIT: return soundmusiceditvol;
        case MUSIC_MENU: default: return soundmusicmenuvol;
    }
}

int musicfademillis = 0, muiscfadetime = 0;
bool musicstopping = false, musicfadeout = false;
VAR(IDF_PERSIST, soundmusicfadein, 0, 1000, VAR_MAX);
VAR(IDF_PERSIST, soundmusicfadeinfast, 0, 400, VAR_MAX);
VAR(IDF_PERSIST, soundmusicfadeout, 0, 3000, VAR_MAX);
VAR(IDF_PERSIST, soundmusicfadeoutfast, 0, 600, VAR_MAX);

FVAR(IDF_PERSIST, soundeffectevent, 0, 1, 100);
FVAR(IDF_PERSIST, soundeffectenv, 0, 1, 100);
FVAR(IDF_PERSIST, sounddistfilter, 0.0f, 0.5f, 1.0f);

FVAR(IDF_PERSIST, soundoccluded, 0.0f, 0.6f, 1.0f);
FVAR(IDF_PERSIST, soundoccludedhf, 0.0f, 0.1f, 1.0f);

FVAR(IDF_MAP, mapsoundfadespeed, 0.0001f, 0.001f, 1.0f);

SF_VIRTUAL_IO soundvfio;

static sf_count_t soundvfsize(void *data)
{
    stream *f = (stream *)data;
    if(f) return (sf_count_t)f->size();
    return -1;
}

static sf_count_t soundvfseek(sf_count_t pos, int whence, void *data)
{
    stream *f = (stream *)data;
    if(f && ((!pos && whence==SEEK_CUR) || f->seek(pos, whence))) return (sf_count_t)f->tell();
    return -1;
}

static sf_count_t soundvfread(void *buf, sf_count_t len, void *data)
{
    stream *f = (stream *)data;
    if(f) return (sf_count_t)f->read(buf, len);
    return 0;
}

static sf_count_t soundvfwrite(const void *buf, sf_count_t len, void *data)
{
    stream *f = (stream *)data;
    if(f) return (sf_count_t)f->write(buf, len);
    return 0;
}

static sf_count_t soundvftell(void *data)
{
    stream *f = (stream *)data;
    if(f) return (sf_count_t)f->tell();
    return -1;
}

static void soundvfsetup()
{
    soundvfio.get_filelen = soundvfsize;
    soundvfio.seek = soundvfseek;
    soundvfio.read = soundvfread;
    soundvfio.write = soundvfwrite;
    soundvfio.tell = soundvftell;
}

// and the same for a file a worker opened itself
static sf_count_t soundrwsize(void *data) { return (sf_count_t)SDL_RWsize((SDL_RWops *)data); }
static sf_count_t soundrwseek(sf_count_t pos, int whence, void *data)
{
    return (sf_count_t)SDL_RWseek((SDL_RWops *)data, pos, whence == SEEK_SET ? RW_SEEK_SET : (whence == SEEK_CUR ? RW_SEEK_CUR : RW_SEEK_END));
}
static sf_count_t soundrwread(void *buf, sf_count_t len, void *data) { return (sf_count_t)SDL_RWread((SDL_RWops *)data, buf, 1, len); }
static sf_count_t soundrwwrite(const void *buf, sf_count_t len, void *data) { return 0; }
static sf_count_t soundrwtell(void *data) { return (sf_count_t)SDL_RWtell((SDL_RWops *)data); }

const char *sounderror(bool msg)
{
    ALenum err = alGetError();
    if(!msg && err == AL_NO_ERROR) return NULL;
    return alGetString(err);
}

void soundsetdoppler(float v)
{
    if(nosound) return;
    alGetError();
    alDopplerFactor(v);
    const char *err = sounderror(false);
    if(err) conoutf(colourred, "Failed to set doppler factor: %s", err);
}
FVARF(IDF_PERSIST, sounddoppler, 0, 0.1f, FVAR_MAX, soundsetdoppler(sounddoppler));

void soundsetspeed(float v)
{
    if(nosound) return;
    alGetError();
    alSpeedOfSound(v * 8.f);
    const char *err = sounderror(false);
    if(err) conoutf(colourred, "Failed to set speed of sound: %s", err);
}
FVARF(IDF_PERSIST, soundspeed, FVAR_NONZERO, 343.3f, FVAR_MAX, soundsetspeed(sounddoppler));

FVARF(IDF_INIT, soundrefdist, FVAR_NONZERO, 16, FVAR_MAX, initwarning("sound configuration", INIT_RESET, CHANGE_SOUND));
FVARF(IDF_INIT, soundrolloff, FVAR_NONZERO, 256, FVAR_MAX, initwarning("sound configuration", INIT_RESET, CHANGE_SOUND));

void mapsoundslot(int index, const char *name)
{
    while(index >= soundmap.length()) soundmap.add();
    soundmap[index] = gamesounds[name];
}

int getsoundslot(int index)
{
    if(!soundmap.inrange(index) || !soundmap[index].isvalid()) return -1;
    return soundmap[index].getindex();
}

void mapsoundslots()
{
    static const char *names[S_NUM_GENERIC] = { "S_PRESS", "S_BACK", "S_ACTION" };
    loopi(S_NUM_GENERIC) mapsoundslot(i, names[i]);

    game::mapgamesounds();
}

// a stream with buffers to read into, music first
static soundstream *emptystream()
{
    if(music && music->stream.wantsdata()) return &music->stream;
    loopv(soundstreams) if(soundstreams[i]->wantsdata()) return soundstreams[i];
    return NULL;
}

int musicloop(void *data)
{
    SDL_LockMutex(music_mutex);
    if(!music_thread || SDL_GetThreadID(music_thread) != SDL_ThreadID())
    {
        SDL_UnlockMutex(music_mutex);
        return 0;

    }
    SDL_UnlockMutex(music_mutex);

    while(true)
    {
        SDL_LockMutex(music_mutex);

        if(!music_thread || SDL_GetThreadID(music_thread) != SDL_ThreadID() || (!music && soundstreams.empty()))
        {
            SDL_UnlockMutex(music_mutex);
            break;
        }

        if(music && music->update() != AL_NO_ERROR) musicstopping = true;
        loopv(soundstreams) soundstreams[i]->update();
        while(soundstream *s = emptystream()) s->refill();

        SDL_UnlockMutex(music_mutex);
        SDL_Delay(10);
    }

    return 0;
}

// movies render the sound themselves through a loopback device, a frame's worth at a time, rather than playing it
int soundloopback = 0; // the rate to open the loopback device at instead of the real device, 0 = off
bool soundcapturing = false;
static LPALCRENDERSAMPLESSOFT alcRenderSamplesSOFT_ = NULL;

bool soundcapture(void *buf, int samples)
{
    if(nosound || !soundcapturing || !alcRenderSamplesSOFT_ || samples <= 0) return false;

    // keep the music queued here, as frames can come faster than the music thread wakes up to refill it
    SDL_LockMutex(music_mutex);
    if(music && music->update() != AL_NO_ERROR) musicstopping = true;
    loopv(soundstreams) soundstreams[i]->update();
    SDL_UnlockMutex(music_mutex);

    alcRenderSamplesSOFT_(snddev, buf, samples);
    return true;
}

static ALCdevice *openloopback()
{
    if(!alcIsExtensionPresent(NULL, "ALC_SOFT_loopback")) return NULL;

    LPALCLOOPBACKOPENDEVICESOFT alcLoopbackOpenDeviceSOFT_ = (LPALCLOOPBACKOPENDEVICESOFT)alcGetProcAddress(NULL, "alcLoopbackOpenDeviceSOFT");
    LPALCISRENDERFORMATSUPPORTEDSOFT alcIsRenderFormatSupportedSOFT_ = (LPALCISRENDERFORMATSUPPORTEDSOFT)alcGetProcAddress(NULL, "alcIsRenderFormatSupportedSOFT");
    alcRenderSamplesSOFT_ = (LPALCRENDERSAMPLESSOFT)alcGetProcAddress(NULL, "alcRenderSamplesSOFT");
    if(!alcLoopbackOpenDeviceSOFT_ || !alcIsRenderFormatSupportedSOFT_ || !alcRenderSamplesSOFT_) return NULL;

    alGetError();
    ALCdevice *dev = alcLoopbackOpenDeviceSOFT_(NULL);
    if(!dev) return NULL;
    if(!alcIsRenderFormatSupportedSOFT_(dev, soundloopback, ALC_STEREO_SOFT, ALC_SHORT_SOFT))
    {
        alcCloseDevice(dev);
        return NULL;
    }
    return dev;
}

static ALCdevice *opendevice()
{
    ALCdevice *dev = NULL;
    if(*sounddevice)
    {
        alGetError();
        dev = alcOpenDevice(sounddevice);
        if(!dev) conoutf(colourred, "Sound device initialisation failed: %s (with '%s', retrying default device)", sounderror(), sounddevice);
    }
    if(!dev)
    {
        alGetError();
        dev = alcOpenDevice(NULL); // fallback to default device
    }
    return dev;
}

// the loopback device replaces the speakers while recording, so its sound is passed on to the same device the game would use,
// through a thread context so the music thread stays on the game's context
#define MONITORBUFS 32
static ALCdevice *monitordev = NULL;
static ALCcontext *monitorctx = NULL;
static ALuint monitorsrc = 0, monitorbufs[MONITORBUFS];
static int monitorrate = 0, monitorfree = 0, monitorqueued = 0;
static PFNALCSETTHREADCONTEXTPROC alcSetThreadContext_ = NULL;

// hand back the buffers it has finished with
static void monitorunqueue()
{
    ALint processed = 0;
    alGetSourcei(monitorsrc, AL_BUFFERS_PROCESSED, &processed);
    if(processed <= 0) return;
    alSourceUnqueueBuffers(monitorsrc, processed, &monitorbufs[monitorfree]);
    loopi(processed)
    {
        ALint bytes = 0;
        alGetBufferi(monitorbufs[monitorfree+i], AL_SIZE, &bytes);
        monitorqueued -= bytes/4;
    }
    monitorfree += processed;
}

void soundmonitorstop()
{
    if(!monitordev) return;
    if(monitorctx)
    {
        alcSetThreadContext_(monitorctx);
        if(monitorsrc)
        {
            alSourceStop(monitorsrc);
            monitorunqueue();
            alDeleteSources(1, &monitorsrc);
            alDeleteBuffers(MONITORBUFS, monitorbufs);
        }
        alcSetThreadContext_(NULL);
        alcDestroyContext(monitorctx);
    }
    alcCloseDevice(monitordev);
    monitordev = NULL;
    monitorctx = NULL;
    monitorsrc = 0;
    monitorrate = monitorfree = monitorqueued = 0;
}

bool soundmonitorstart(int rate)
{
    soundmonitorstop();
    if(!alcIsExtensionPresent(NULL, "ALC_EXT_thread_local_context")) return false;
    alcSetThreadContext_ = (PFNALCSETTHREADCONTEXTPROC)alcGetProcAddress(NULL, "alcSetThreadContext");
    if(!alcSetThreadContext_) return false;

    monitordev = opendevice();
    if(!monitordev) return false;
    alGetError();
    monitorctx = alcCreateContext(monitordev, NULL);
    if(!monitorctx || !alcSetThreadContext_(monitorctx))
    {
        soundmonitorstop();
        return false;
    }

    alGetError();
    alGenSources(1, &monitorsrc);
    if(alGetError() == AL_NO_ERROR) alGenBuffers(MONITORBUFS, monitorbufs);
    else monitorsrc = 0;
    if(!monitorsrc || alGetError() != AL_NO_ERROR)
    {
        if(monitorsrc) alDeleteSources(1, &monitorsrc);
        monitorsrc = 0;
        alcSetThreadContext_(NULL);
        soundmonitorstop();
        return false;
    }
    alSourcei(monitorsrc, AL_SOURCE_RELATIVE, AL_TRUE);
    // the recording is already mixed for stereo, so keep HRTF or surround from mixing it again
    if(alIsExtensionPresent("AL_SOFT_direct_channels")) alSourcei(monitorsrc, AL_DIRECT_CHANNELS_SOFT, AL_TRUE);
    alcSetThreadContext_(NULL);

    monitorrate = rate;
    monitorfree = MONITORBUFS;
    monitorqueued = 0;
    return true;
}

// takes 16 bit stereo at the rate it was started with
void soundmonitor(const void *buf, int samples)
{
    if(!monitorsrc || samples <= 0) return;
    alcSetThreadContext_(monitorctx);
    monitorunqueue();

    // only keep a quarter second queued, so it doesn't lag behind when recording runs faster than real time
    ALint offset = 0;
    alGetSourcei(monitorsrc, AL_SAMPLE_OFFSET, &offset);
    if(monitorfree > 0 && monitorqueued - offset < monitorrate/4)
    {
        ALuint b = monitorbufs[--monitorfree];
        alBufferData(b, AL_FORMAT_STEREO16, buf, samples*4, monitorrate);
        alSourceQueueBuffers(monitorsrc, 1, &b);
        monitorqueued += samples;

        ALint srcstate = AL_STOPPED;
        alGetSourcei(monitorsrc, AL_SOURCE_STATE, &srcstate);
        if(srcstate != AL_PLAYING) alSourcePlay(monitorsrc); // starts it, or restarts it after running dry
    }

    alcSetThreadContext_(NULL);
}

// the thread runs for as long as there's music or a streamed sound to keep filled
void musicloopinit()
{
    SDL_LockMutex(music_mutex);
    if(!music_thread) music_thread = SDL_CreateThread(musicloop, "music", NULL);
    SDL_UnlockMutex(music_mutex);
}

void musicloopstop()
{
    SDL_LockMutex(music_mutex);

    if(music_thread && !music && soundstreams.empty())
    {
        SDL_DetachThread(music_thread);
        music_thread = NULL;
    }

    SDL_UnlockMutex(music_mutex);
}

void initsound()
{
    if(nosound)
    {
        soundvfsetup(); // create virtual io interface

        soundcapturing = false;
        if(soundloopback)
        {
            snddev = openloopback();
            if(snddev) soundcapturing = true;
            else conoutf(colourred, "Sound loopback initialisation failed at %dHz, using the sound device instead", soundloopback);
        }

        if(!snddev) snddev = opendevice();

        if(!snddev)
        {
            conoutf(colourred, "Sound device initialisation failed: %s", sounderror());
            return;
        }

        alGetError();
        const ALCint limiter = soundlimiter ? ALC_TRUE : ALC_FALSE;
        const ALCint deviceattrs[] = { ALC_OUTPUT_LIMITER_SOFT, limiter, 0 };
        const ALCint loopbackattrs[] = { ALC_FORMAT_CHANNELS_SOFT, ALC_STEREO_SOFT, ALC_FORMAT_TYPE_SOFT, ALC_SHORT_SOFT,
            ALC_FREQUENCY, soundloopback, ALC_OUTPUT_LIMITER_SOFT, limiter, 0 };
        sndctx = alcCreateContext(snddev, soundcapturing ? loopbackattrs : deviceattrs);
        if(!sndctx)
        {
            conoutf(colourred, "Sound context initialisation failed: %s", sounderror());
            alcCloseDevice(snddev);
            snddev = NULL;
            soundcapturing = false;
            return;
        }

        alcMakeContextCurrent(sndctx);
        conoutf(colourwhite, "Sound: %s (%s) %s", alGetString(AL_RENDERER), alGetString(AL_VENDOR), alGetString(AL_VERSION));
        al_ext_efx = alcIsExtensionPresent(snddev, "ALC_EXT_EFX") ? true : false;
        al_ext_float32 = alIsExtensionPresent("AL_EXT_FLOAT32") ? true : false;
        al_soft_spatialize = alIsExtensionPresent("AL_SOFT_source_spatialize") ? true : false;
        alcGetIntegerv(snddev, ALC_FREQUENCY, 1, &al_sample_rate);

        if(alcIsExtensionPresent(NULL, "ALC_ENUMERATE_ALL_EXT") != AL_FALSE)
        {
            const ALCchar *d = alcGetString(NULL, ALC_DEFAULT_ALL_DEVICES_SPECIFIER),
                          *s = alcGetString(NULL, ALC_ALL_DEVICES_SPECIFIER);
            if(s)
            {
                conoutf(colourwhite, "Audio device list:");
                for(const ALchar *c = s; *c; c += strlen(c)+1)
                    conoutf(colourwhite, "- %s%s", c, !strcmp(c, d) ? " [default]" : "");
            }
            conoutf(colourwhite, "Audio device: %s [%d]", alcGetString(snddev, ALC_ALL_DEVICES_SPECIFIER), al_sample_rate);
        }
        else conoutf(colourwhite, "Audio device: %s [%d]", alcGetString(snddev, ALC_DEVICE_SPECIFIER), al_sample_rate);

        getextsoundprocs();
        allocsoundefxslots();

        nosound = false;

        alDistanceModel(AL_INVERSE_DISTANCE_CLAMPED);
        soundsetdoppler(sounddoppler);
        soundsetspeed(soundspeed);

        if(!music_mutex) music_mutex = SDL_CreateMutex();
    }
    initmumble();
}

static int musicchoices = 0; // which of the music choices is playing, 1<<type as smartmusic has it, with the theme's too where it stands in for another

void stopmusic()
{
    musicchoices = 0;
    SDL_LockMutex(music_mutex);

    musicstopping = false;
    if(musicfademillis && musicfadeout) musicfademillis = muiscfadetime = 0;

    if(!music)
    {
        SDL_UnlockMutex(music_mutex);
        return;
    }

    delete music;
    music = NULL;
    SDL_UnlockMutex(music_mutex);

    musicloopstop();
}

void stopsound()
{
    if(nosound) return;
    delsoundfxslots();
    stopmusic();
    clearsound();
    enumerate(soundsamples, soundsample, s, s.clear());
    soundsamples.clear();
    gamesounds.clear();
    closemumble();
    alcMakeContextCurrent(NULL);
    alcDestroyContext(sndctx);
    alcCloseDevice(snddev);
    nosound = true;
}

void clearsound()
{
    loopv(soundsources) soundsources[i].clear();
    mapsounds.shrink(0);
    soundenvs.shrink(0);
    dropsortedenvzones();
    envzones.shrink(0);
}

soundfile *loadsoundfile(const char *name, int mixtype, bool streamed = false)
{
    soundfile *w = new soundfile;
    bool whole = !streamed && mixtype != soundfile::MUSIC;
    if(!w->setup(name, whole ? sampletype() : (al_ext_float32 ? soundfile::FLOAT : soundfile::SHORT), mixtype, streamed))
    {
        delete w;
        return NULL;
    }
    return w;
}

int fademusic(int dir, bool fast)
{
    switch(dir)
    {
        case -1: // fadeout with check
            if(musicfademillis && musicfadeout) break;
        case -2: // fadeout
            musicfademillis = getclockticks();
            musicfadeout = true;
            break;
        case 1: // fadein with check
            if(musicfademillis && !musicfadeout) break;
        case 2: // fadein
            musicfademillis = getclockticks();
            musicfadeout = false;
            break;
        case 0: default: // cancel
            musicfademillis = 0;
            musicfadeout = false;
            break;
    }

    if(musicfademillis)
    {
        if(musicfadeout) muiscfadetime = fast ? soundmusicfadeoutfast : soundmusicfadeout;
        else muiscfadetime = fast ? soundmusicfadeinfast : soundmusicfadein;
    }
    else muiscfadetime = 0;

    if(!muiscfadetime)
    {
        if(musicfademillis && musicfadeout) stopmusic();
        musicfademillis = 0;
        musicfadeout = false;
    }
    else if(musicfademillis && musicfadeout)
    {
        SDL_LockMutex(music_mutex);
        if(music && music->playing())
        {
            music->fademillis = musicfademillis;
            music->fadetime = muiscfadetime;
            music->fadeout = musicfadeout;
            SDL_UnlockMutex(music_mutex);
        }
        else
        {
            SDL_UnlockMutex(music_mutex);
            stopmusic();
            musicfademillis = muiscfadetime = 0;
            musicfadeout = false;
        }
    }

    return musicfademillis;
}

ICOMMAND(0, fademusic, "ii", (int *n, int *f), fademusic(*n, *f != 0));

static float musiclevel = 1; // the volume for the music thread, only used with its mutex held

// call with music_mutex held
static void updatemusiclevel()
{
    musiclevel = soundmusicvolume() * lerp(1.0f, musicduckfactor, soundduckstate);
    if(musiccontext == MUSIC_GAME || musiccontext == MUSIC_EDIT) musiclevel *= 1.0f - musicyield * musicyieldstate;
}

bool playmusic(const char *name, bool looping)
{
    if(nosound) return false;
    stopmusic();
    if(!name || !*name) return false;

    SDL_LockMutex(music_mutex);
    updatemusiclevel();
    string buf;
    int passes = redirectpasses();
    loopj(passes) loopi(SOUND_MDRS) loopk(SOUND_EXTS)
    {
        formatstring(buf, "%s%s%s", musicdirs[i], name, soundexts[k]);
        int prevpass = startredirectpass(j, passes);
        soundfile *w = loadsoundfile(buf, soundfile::MUSIC);
        endredirectpass(prevpass);
        if(!w) continue;

        music = new musicstream;
        SOUNDCHECK(music->setup(name, w, looping, musicfademillis, muiscfadetime),
        {
            SDL_UnlockMutex(music_mutex);
            musicloopinit();
            return true;
        },{
            delete music;
            music = NULL;
            conoutf(colourred, "Error loading %s: %s [%s@%s:%d]", buf, alGetString(err), al_errfunc, al_errfile, al_errline);
        });
    }

    conoutf(colourred, "Could not play music: %s", name);
    SDL_UnlockMutex(music_mutex);

    return false;
}

ICOMMAND(0, music, "sb", (char *s, int *n), playmusic(s, *n != 0));

bool playingmusic(bool active)
{
    bool result = false;

    SDL_LockMutex(music_mutex);

    if(music && (active ? music->active() : music->playing())) result = true;

    SDL_UnlockMutex(music_mutex);

    return result;
}

bool musicinfo(char *title, char *artist, char *album, size_t len)
{
    bool result = false;

    SDL_LockMutex(music_mutex);

    if(music)
    {
        if(music->title) copystring(title, music->title, len);
        else *title = 0;

        if(music->artist) copystring(artist, music->artist, len);
        else *artist = 0;

        if(music->album) copystring(album, music->album, len);
        else *album = 0;

        result = true;
    }
    else *title = *artist = *album = 0;

    SDL_UnlockMutex(music_mutex);

    return result;
}

// stops a music choice that's playing when it changes, for the game to start the new one
static void changemusic(int type)
{
    if(musicchoices&(1<<type)) stopmusic();
}

SVARF(IDF_PERSIST, musictheme, "sounds/music/wearetheglitch", changemusic(0));
SVARF(IDF_PERSIST, musicprogress, "sounds/music/progress", changemusic(1)); // empty = same as musictheme
SVARF(IDF_PERSIST, musicintermission, "sounds/egmusic/antumbra", changemusic(2)); // same as above

// the title a music file has in its tags, or nothing
ICOMMAND(0, musictitle, "s", (char *name),
{
    if(nosound || !*name) return;
    loopk(SOUND_EXTS)
    {
        defformatstring(buf, "%s%s", name, soundexts[k]);
        soundfile *w = loadsoundfile(buf, soundfile::MUSIC);
        if(!w) continue;
        const char *title = sf_get_string(w->sndfile, SF_STR_TITLE);
        if(title) result(title);
        delete w;
        break;
    }
});

bool canplaymusic()
{
    return !nosound && soundmastervol && soundmusicvolume() > 0 && canmusic;
}

void smartmusic(int type, bool init)
{
    if(init) canmusic = true;
    else if(!canplaymusic()) return;

    bool delstr = false;
    char *name = NULL;

    switch(type)
    {
        case 0: default: name = musictheme; type = 0; break;
        case 1: name = musicprogress; break;
        case 2: name = musicintermission; break;
    }

    int choices = 1<<type;
    if(!name || !*name)
    {
        name = musictheme;
        choices |= 1<<0;
    }

    if(*name == '[')
    {
        vector<char *> list;
        explodelist(name, list);
        while(!list.empty())
        {
            int r = rnd(list.length());
            char *v = list[r];
            if(!v || !*v)
            {
                list.remove(r);
                continue;
            }

            name = newstring(v);
            delstr = true;

            break;
        }

        list.deletearrays();
    }

    if(!name || !*name) return;

    if(playmusic(name, true)) musicchoices = choices;

    if(delstr && name) delete[] name;
}
ICOMMAND(0, smartmusic, "i", (int *a), smartmusic(*a));

// streamed sounds are read as they play, so they hold next to nothing
size_t soundmemory()
{
    size_t total = 0;
    enumerate(soundsamples, soundsample, s,
    {
        ALint size = 0;
        if(s.valid()) alGetBufferi(s.buffer, AL_SIZE, &size);
        total += size;
    });
    return total;
}

static soundsample *loadsoundsample(const char *name, bool streamed = false, bool background = true);
static bool gamesample(soundsample *sample);

static void samplefailed(const char *name, soundsample *sample)
{
    if(!sample) filemissing(name);
    conoutf(colourred, "Failed to load sample: %s (%s)", name, sample ? "Invalid sample" : "Not found");
}

// decodes a sound on a worker
struct soundjob : assetjob
{
    soundsample *sample;
    assetfile file;
    soundfile sound;
    int type, mixtype;

    soundjob(soundsample *sample) : sample(sample), type(sampletype()), mixtype(al_soft_spatialize ? soundfile::SPATIAL : soundfile::MONO) {}

    bool find()
    {
        int passes = redirectpasses();
        loopj(passes) loopi(SOUND_FDRS) loopk(SOUND_EXTS)
        {
            defformatstring(name, "%s%s%s", sounddirs[i], sample->name, soundexts[k]);
            if(file.find(name, j, passes)) return true;
        }
        return false;
    }

    // the sample may be gone by now if this was cancelled
    void run()
    {
        if(!sound.decode(file, file.path ? file.path : file.zipped, type, mixtype, error) && !error[0]) copystring(error, "failed");
        bytes = max(sound.len, 0);
    }

    void ended()
    {
        sample->loading = 0;
        assetsloading.ended(JOB_SOUND);
    }

    void dropped()
    {
        ended();
        sample->asked = false;
    }

    bool apply()
    {
        ended();
        if(!error[0])
        {
            loadtimer timer(LOADTIME_SOUND, sample->name);
            SOUNDCHECK(sample->setup(&sound), { assetsloading.loaded("sound", sample->name); return true; }, );
        }
        // there may be another file it can come from, which also says what's wrong
        soundsample *s = loadsoundsample(sample->name, false, false);
        if(!s || !s->valid()) samplefailed(sample->name, s);
        return true;
    }
};

#define SOUNDJOBSCALE 9 // roughly how many times larger a sound is once it's decoded, as floats

static bool queuesound(soundsample *sample)
{
    soundjob *job = new soundjob(sample);
    if(!job->find())
    {
        delete job;
        return false;
    }
    SDL_RWops *f = job->file.open();
    if(f)
    {
        job->bytes = size_t(max(SDL_RWsize(f), Sint64(0)))*SOUNDJOBSCALE/(job->type == soundfile::SHORT ? 2 : 1);
        SDL_RWclose(f);
    }
    assetsloading.started(JOB_SOUND);
    sample->loading = assetjobs.submit(job, JOB_SOUND, REQUEST_SOUND);
    return true;
}

static soundsample &addsample(const char *name)
{
    if(soundsample *sample = soundsamples.access(name)) return *sample;
    char *n = newstring(name);
    soundsample &sample = soundsamples[n];
    sample.name = n;
    sample.reset();
    return sample;
}

static soundsample *loadsoundsample(const char *name, bool streamed, bool background)
{
    soundsample *sample = &addsample(name);
    sample->wanted = assetworld;
    if(sample->valid(streamed) || (!streamed && sample->loading)) return sample;
    if(!streamed) sample->asked = true;

    loadtimer timer(LOADTIME_SOUND, name);
    if(!streamed && background && !assetsync && queuesound(sample)) return sample;
    string buf;
    int passes = redirectpasses();
    loopj(passes) loopi(SOUND_FDRS) loopk(SOUND_EXTS)
    {
        formatstring(buf, "%s%s%s", sounddirs[i], sample->name, soundexts[k]);
        int prevpass = startredirectpass(j, passes);
        soundfile *w = loadsoundfile(buf, al_soft_spatialize ? soundfile::SPATIAL : soundfile::MONO, streamed);
        endredirectpass(prevpass);
        if(!w) continue;
        if(streamed)
        { // only note where it is and how long it runs, each source playing it opens the file for itself
            DELETEA(sample->file);
            sample->file = newstring(buf);
            sample->filepass = j;
            sample->time = w->time();
            delete w;
            return sample;
        }
        SOUNDCHECK(sample->setup(w), {
            delete w;
            return sample;
        }, {
            delete w;
            conoutf(colourred, "Error loading %s: %s [%s@%s:%d]", buf, alGetString(err), al_errfunc, al_errfile, al_errline);
        });
    }
    return NULL;
}

// has a sample load unless it has been already, whether or not that worked
static void asksample(soundsample *sample, bool streamed)
{
    sample->wanted = assetworld;
    if(sample->valid(streamed) || (!streamed && (sample->loading || sample->asked)) || (streamed && sample->nofile)) return;
    soundsample *s = loadsoundsample(sample->name, streamed);
    if(s && (s->valid(streamed) || (!streamed && s->loading))) return;
    if(streamed) sample->nofile = true;
    samplefailed(sample->name, s);
}

static void asksamples(soundslot &slot) { loopv(slot.samples) asksample(slot.samples[i], slot.streamed); }

// a slot that isn't asked for only lists its samples, which load once something plays them
static void loadsamples(soundslot &slot, bool ask = true)
{
    if(!slot.name) return; // looking up an unknown slot by name creates an empty one

    string sam;
    loopi(slot.variants)
    {
        copystring(sam, slot.name);
        if(i) concatstring(sam, intstr(i + 1));
        slot.samples.add(&addsample(sam));
    }
    if(ask) asksamples(slot);
}

// loads those of the map's sounds its entities play, as most maps list nearly every ambient sound there is
void requestmapsounds()
{
    if(nosound) return;
    vector<extentity *> &ents = entities::getents();
    loopv(ents)
    {
        extentity &e = *ents[i];
        if(e.type == ET_SOUND && !e.attrs.empty() && mapsounds.inrange(e.attrs[0])) asksamples(mapsounds[e.attrs[0]]);
    }
}

// what the last map was still loading isn't wanted by the next
void cancelmapsounds()
{
    if(nosound) return;
    enumerate(soundsamples, soundsample, s, if(s.loading && !gamesample(&s)) assetjobs.cancel(s.loading));
}

// the name a sound that's gone is saved as instead, found the way it's loaded from each folder with each extension,
// without the replacement's extension; each of its variants has to be there under the new name too
bool portsound(const char *name, bool music, int variants, string &out)
{
    const char *const *dirs = music ? musicdirs : sounddirs;
    int numdirs = music ? SOUND_MDRS : SOUND_FDRS;
    redirectprobed found;
    if(redirectprobe(name, dirs, numdirs, soundexts, SOUND_EXTS, found) != REDIRECT_REPLACED) return false;
    copystring(out, found.replacement);
    loopi(SOUND_EXTS) if(soundexts[i][0])
    {
        int len = strlen(out) - strlen(soundexts[i]);
        if(len > 0 && !strcmp(&out[len], soundexts[i])) { out[len] = '\0'; break; }
    }
    for(int i = 2; i <= variants; i++)
    {
        defformatstring(variant, "%s%d", out, i);
        if(redirectprobe(variant, dirs, numdirs, soundexts, SOUND_EXTS, found) != REDIRECT_PRESENT)
        {
            scriptconoutf(colouryellow, "Sound %s is redirected to %s, which has no variant %d", name, out, i);
            return false;
        }
    }
    return true;
}

void portmapsounds()
{
    loopv(mapsounds)
    {
        soundslot &slot = mapsounds[i];
        string name;
        if(!slot.name || !portsound(slot.name, false, slot.variants, name)) continue;
        conoutf(colourwhite, "Ported map sound %s to %s", slot.name, name);
        DELETEA(slot.name);
        slot.name = newstring(name);
    }
}

soundslot &addsoundslot(const char *id, int &index, Slotmanager<soundslot> &soundset)
{
    SoundHandle handle = soundset[id];
    index = handle.getindex();
    return handle.get();
}

soundslot &addsoundslot(const char *id, int &index, vector<soundslot> &soundset)
{
    index = soundset.length();
    return soundset.add();
}

static inline bool isondemand(const vector<soundslot> &) { return true; }
static inline bool isondemand(const Slotmanager<soundslot> &) { return false; }

template<class SetType>
int addsound(const char *id, const char *name, float gain, float pitch, float rolloff, float refdist, float maxdist, int variants, SetType &soundset, bool streamed = false)
{
    if(nosound || !strcmp(name, "<none>")) return -1;

    int index = -1;
    soundslot &slot = addsoundslot(id, index, soundset);

    slot.reset();
    slot.name = newstring(name);
    slot.gain = gain > 0 ? clamp(gain, 0.f, 100.f) : 1.f;
    slot.pitch = pitch >= 0 ? clamp(pitch, FVAR_NONZERO, 100.f) : 1.f;
    slot.rolloff = rolloff >= 0 ? rolloff : 1.f;
    slot.refdist = refdist >= 0 ? refdist : -1.f;
    slot.maxdist = maxdist >= 0 ? maxdist : -1.f;
    slot.variants = clamp(variants, 1, 32); // keep things sane please
    slot.streamed = streamed;

    loadsamples(slot, !isondemand(soundset));

    return index;
}

ICOMMAND(0, loadsound, "ssgggggi", (char *id, char *name, float *gain, float *pitch, float *rolloff, float *refdist, float *maxdist, int *variants),
    intret(addsound(id, name, *gain, *pitch, *rolloff, *refdist, *maxdist, *variants, gamesounds));
);

template<class SetType>
int addsoundcompat(char *id, char *name, int vol, int maxrad, int minrad, int variants, SetType &soundset)
{
    float gain = vol > 0 ? vol / 255.f : 1.f, rolloff = maxrad > soundrolloff ? soundrolloff / float(maxrad) : 1.f, refdist = minrad > soundrefdist ? float(minrad) : -1.f;
    return addsound(id, name, gain, 1.f, rolloff, refdist, -1.f, variants, soundset);
}

ICOMMAND(0, registersound, "ssissi", (char *id, char *name, int *vol, char *maxrad, char *minrad, int *variants),
    intret(addsoundcompat(id, name, *vol, *maxrad ? parseint(maxrad) : -1, *minrad ? parseint(minrad) : -1, *variants, gamesounds))
);

ICOMMAND(IDF_SAFE, mapsound, "sgggggii", (char *name, float *gain, float *pitch, float *rolloff, float *refdist, float *maxdist, int *variants, int *streamed),
    if(maploading && hdr.version <= 51)
    {
        intret(addsoundcompat(NULL, name, *gain, *pitch, *rolloff, int(*refdist), mapsounds));
        return;
    }
    intret(addsound(NULL, name, *gain, *pitch, *rolloff, *refdist, *maxdist, *variants, mapsounds, *streamed != 0));
);

static void clearmapsoundslots()
{
    loopv(soundsources) if(soundsources[i].flags&SND_MAP) soundsources[i].clear();
    mapsounds.shrink(0);
}

void clearmapsounds()
{
    intret(0);
    if(noslotedit() || !entslotfree(ET_SOUND, "map sound slot")) return;
    clearmapsoundslots();
    intret(1);
}
COMMAND(0, clearmapsounds, "");

// what loadmapsounds keeps of a slot it replaces
struct mapsoundold
{
    char *name;
    int variants;
    float gain, pitch, rolloff, refdist, maxdist;
    bool streamed;
};

// a map's config saves a slot's settings through floatstr, which needn't read back as exactly the float hand-written text gives
#define MAPSOUNDPARAMEPS 1e-3f
static inline bool mapsoundparamsame(float a, float b) { return fabsf(a - b) <= MAPSOUNDPARAMEPS*max(1.f, max(fabsf(a), fabsf(b))); }

static bool mapsoundsame(const soundslot &a, const mapsoundold &b)
{
    return a.variants == b.variants && a.streamed == b.streamed && mapsoundparamsame(a.gain, b.gain) && mapsoundparamsame(a.pitch, b.pitch) &&
        mapsoundparamsame(a.rolloff, b.rolloff) && mapsoundparamsame(a.refdist, b.refdist) && mapsoundparamsame(a.maxdist, b.maxdist);
}

// replaces the map sound slots with those a file adds, everything on a slot moving to the new slot for its file, preferring one with the same settings
// over the first with that file; a slot in use whose file the new list lacks is kept after them, so nothing changes what it plays
void loadmapsounds(char *file)
{
    if(noslotedit()) return;
    vector<entslotuse> use;
    findentslotuse(ET_SOUND, use);
    vector<mapsoundold> old;
    loopv(mapsounds)
    {
        const soundslot &slot = mapsounds[i];
        mapsoundold &o = old.add();
        o.name = newstring(slot.name ? slot.name : "");
        o.variants = slot.variants;
        o.gain = slot.gain;
        o.pitch = slot.pitch;
        o.rolloff = slot.rolloff;
        o.refdist = slot.refdist;
        o.maxdist = slot.maxdist;
        o.streamed = slot.streamed;
    }
    clearmapsoundslots();
    assetloads loads;
    execfile(file);

    static vector<int> remap;
    remap.setsize(0);
    int kept = 0;
    loopv(old)
    {
        int slot = -1;
        loopvj(mapsounds)
        {
            if(!mapsounds[j].name || strcmp(mapsounds[j].name, old[i].name)) continue;
            if(slot < 0) slot = j;
            if(mapsoundsame(mapsounds[j], old[i]))
            {
                slot = j;
                break;
            }
        }
        if(slot < 0 && use.inrange(i) && use[i].used())
        {
            const mapsoundold &o = old[i];
            slot = addsound(NULL, o.name, o.gain, o.pitch, o.rolloff, o.refdist, o.maxdist, o.variants, mapsounds, o.streamed);
            kept++;
        }
        remap.add(slot);
        DELETEA(old[i].name);
    }
    remapentslots(ET_SOUND, remap);
    requestmapsounds();
    finishsounds();
    if(kept) conoutf(colourwhite, "Kept %d map sound slot%s in use that %s doesn't have", kept, kept == 1 ? "" : "s", file);
}
COMMAND(0, loadmapsounds, "s");

void remmapsound(int *index)
{
    intret(0);
    if(!mapsounds.inrange(*index) || noslotedit() || !entslotfree(ET_SOUND, "map sound slot", *index)) return;

    loopv(soundsources) if(soundsources[i].flags&SND_MAP) soundsources[i].clear();
    static vector<int> remap;
    remap.setsize(0);
    loopv(mapsounds) remap.add(i == *index ? -1 : (i > *index ? i-1 : i));
    mapsounds.remove(*index);
    remapentslots(ET_SOUND, remap);
    intret(1);
}
COMMAND(0, remmapsound, "i");

// removes the map sound slots from to to that nothing refers to, all of them without a range
void mapsoundcull(int *from, int *to, int *numargs)
{
    if(noslotedit()) return;
    static vector<int> remap;
    int held = 0, removed = cullentslots(ET_SOUND, *numargs > 0 ? *from : 0, *numargs > 1 ? *to : -1, remap, held);
    if(removed)
    {
        loopv(soundsources) if(soundsources[i].flags&SND_MAP) soundsources[i].clear();
        loopvrev(mapsounds) if(remap[i] < 0) mapsounds.remove(i);
        remapentslots(ET_SOUND, remap);
    }
    cullentslotsmsg("map sound slot", removed, held);
}
COMMAND(0, mapsoundcull, "iiN");

static bool gamesample(soundsample *sample)
{
    loopv(gamesounds) if(!gamesounds[i].streamed && gamesounds[i].samples.find(sample) >= 0) return true;
    return !previewslot.streamed && previewslot.samples.find(sample) >= 0;
}

// a sample's whole buffer is only worth keeping while a slot that isn't streamed plays it
static bool samplewhole(soundsample *sample)
{
    loopv(mapsounds) if(!mapsounds[i].streamed && mapsounds[i].samples.find(sample) >= 0) return true;
    return gamesample(sample);
}

// frees the sounds only the last map used
void freesounds()
{
    if(nosound) return;
    enumerate(soundsamples, soundsample, s, if(s.valid() && !gamesample(&s) && (s.wanted != assetworld || !samplewhole(&s))) s.cleanup());
}

void mapsoundstream(int *index, int *streamed, int *numargs)
{
    if(!mapsounds.inrange(*index)) return;
    soundslot &slot = mapsounds[*index];
    if(*numargs < 2)
    {
        intret(slot.streamed ? 1 : 0);
        return;
    }
    if(slot.streamed == (*streamed != 0)) return;

    loopv(soundsources) if(soundsources[i].flags&SND_MAP) soundsources[i].clear();
    vector<soundsample *> old;
    loopv(slot.samples) old.add(slot.samples[i]);
    slot.streamed = *streamed != 0;
    slot.samples.shrink(0);
    loadsamples(slot);
    loopv(old) if(old[i] && !samplewhole(old[i])) old[i]->cleanup();
}
COMMAND(0, mapsoundstream, "iiN");


// whether a sample is there or on its way, asking for it if it hasn't been
static bool sampleplayable(soundsample *sample, bool streamed)
{
    asksample(sample, streamed);
    return sample->valid(streamed) || (!streamed && sample->loading);
}

static inline bool sourcecmp(const soundsource *x, const soundsource *y) // sort with most likely to be culled first!
{
    bool xprio = x->flags&SND_PRIORITY, yprio = y->flags&SND_PRIORITY;
    if(!xprio && yprio) return true;
    if(xprio && !yprio) return false;

    bool xmap = x->flags&SND_MAP, ymap = y->flags&SND_MAP;
    if(!xmap && ymap) return true;
    if(xmap && !ymap) return false;

    bool xnoatt = (x->flags&(SND_NOATTEN|SND_NODIST)) != 0, ynoatt = (y->flags&(SND_NOATTEN|SND_NODIST)) != 0;
    if(!xnoatt && ynoatt) return true;
    if(xnoatt && !ynoatt) return false;

    float xdist = x->pos.dist(camera1->o), ydist = y->pos.dist(camera1->o);
    if(xdist > ydist) return true;
    if(xdist < ydist) return false;

    return true;
}

int soundindex(soundslot *slot, int slotnum, const vec &pos, int flags, int *hook)
{
    if(hook && soundsources.inrange(*hook))
    { // hooks can just take over their original index
        soundsources[*hook].clear(false); // don't clear a hook we're about to re-use
        return *hook;
    }

    static vector<soundsource *> sources;
    sources.setsize(0);

    static soundsource indexsource;
    indexsource.clear();
    indexsource.index = -1;
    indexsource.pos = pos;
    indexsource.flags = flags;
    sources.add(&indexsource);

    loopv(soundsources)
    {
        soundsource &s = soundsources[i];
        if(s.valid()) sources.add(&s);
        else return s.index; // unused index
    }

    if(soundsources.length() < soundmaxsources)
    { // if we get here, can't re-use an old index, try a new one first
        soundsource &s = soundsources.add();
        s.index = soundsources.length() - 1;
        return s.index;
    }

    sources.sort(sourcecmp); // sort as a last resort
    if(!sources.empty() && sources[0]->index >= 0)
    { // as long as the top isn't our dummy we can clear it
        sources[0]->clear();
        return sources[0]->index;
    }

    return -1;
}

static void updateducking()
{
    if(duckers > 0) soundduckstate = lerpstep(soundduckstate, 1.0f, soundduckattack * curtime);
    else soundduckstate = lerpstep(soundduckstate, 0.0f, soundduckrelease * curtime);
}

void updatesounds()
{
    updateducking();
    updatemumble();

    if(nosound) return;
    alcSuspendContext(sndctx);

    sortenvzones();
    panenvzones();
    syncmapsounds();
    musicyieldpeak = 0;

    loopv(soundsources) if(soundsources[i].valid())
    {
        soundsource &s = soundsources[i];

        if(s.index < 0)
        {
            s.clear();
            s.index = i;
            continue;
        }

        if((!s.ends || lastmillis < s.ends) && s.active())
        {
            s.update();
            if(s.slot && (s.waiting || alIsSource(s.source))) continue;
            // it gave up waiting for its sample, so on to what comes after it
        }
        s.cleanup();

        vector<soundslot> &soundset = s.flags&SND_MAP ? mapsounds : gamesounds.vec();
        while(!s.buffer.empty())
        {
            int n = s.buffer[0];
            s.buffer.remove(0);

            if((!soundset.inrange(n) || soundset[n].samples.empty() || !soundset[n].gain)) continue;

            soundslot *slot = &soundset[n];
            int variant = slot->variants > 1 ? rnd(slot->variants) : 0;
            soundsample *sample = slot->samples.inrange(variant) ? slot->samples[variant] : slot->samples[0];
            if(!sample || !sampleplayable(sample, slot->streamed)) continue;

            s.slot = slot;
            s.slotnum = n;
            SOUNDCHECK(s.start(sample), break, conoutf(colourred, "Error playing buffered sample [%d] %s (%d): %s [%s@%s:%d]", n, sample->name, s.index, alGetString(err), al_errfunc, al_errfile, al_errline));
        }
        //conoutf(colourgrey, "Clearing sound source %d [%d] %d [%d] %s", s.source, s.index, s.ends, lastmillis, soundsources[i].playing() ? "playing" : "not playing");
        if(!s.active()) s.clear();
    }

    musicyieldstate = lerpstep(musicyieldstate, clamp(musicyieldpeak, 0.f, 1.f), musicyieldspeed * curtime);

    SDL_LockMutex(music_mutex);
    bool hasmusic = music != NULL;
    bool musicvalid = music && music->valid(), stopping = musicstopping;
    updatemusiclevel();
    SDL_UnlockMutex(music_mutex);

    if(!musicvalid || (hasmusic && (stopping || nosound || !soundmastervol || soundmusicvolume() <= 0 || !playingmusic())))
        stopmusic();

    game::updatemusic();

    vec vel = game::listenervel();
    ALfloat orient[6] = { camdir.x, camdir.y, camdir.z, -camup.x, -camup.y, -camup.z },
            position[3] = { camera1->o.x, camera1->o.y, camera1->o.z }, velocity[3] = { vel.x, vel.y, vel.z };
    alListenerf(AL_GAIN, soundmastervol);
    alListenerfv(AL_ORIENTATION, (ALfloat *) &orient);
    alListenerfv(AL_POSITION, (ALfloat *) &position);
    alListenerfv(AL_VELOCITY, (ALfloat *) &velocity);
    if(al_ext_efx) alListenerf(AL_METERS_PER_UNIT, 0.125f); // 8 units = 1 meter

    alcProcessContext(sndctx);
}

// how much of a sound's gain is left at a distance, as OpenAL's clamped inverse distance model works it out
static float soundatten(float dist, float rolloff, float refdist, float maxdist)
{
    if(refdist <= 0) return 1.f;
    float d = max(dist, refdist);
    if(maxdist >= refdist) d = min(d, maxdist);
    float denom = refdist + rolloff * (d - refdist);
    return denom > 0 ? refdist / denom : 1.f;
}

// a map sound's falloff taken down to nothing at the floor, as its distance model alone only ever gets quieter
static float soundfloored(float atten)
{
    return max(atten - soundmapfloor, 0.f) / (1.f - soundmapfloor);
}

float soundsource::loudness()
{
    float atten = 1.f;
    if(!(flags&(SND_NOATTEN|SND_NODIST))) atten = soundatten(camera1->o.dist(pos), finalrolloff, finalrefdist, maxdist >= 0 ? maxdist : slot->maxdist);
    return atten * gain * slot->gain;
}

// how much of its full volume a sound is heard at, for music to give way by: its distance falloff taken from full at refdist
// to nothing at maxdist where it has one, less what walls and sound environment zones take off it
float soundsource::yield()
{
    float level = fade;
    if(occluded && soundoccluded < 1.0f) level *= soundoccluded;
    if(flags&(SND_NOATTEN|SND_NODIST)) return level;

    float limit = maxdist >= 0 ? maxdist : slot->maxdist, atten = soundatten(camera1->o.dist(pos), finalrolloff, finalrefdist, limit),
          low = flags&SND_MAP ? soundmapfloor : 0.f;
    if(limit > finalrefdist) low = max(low, soundatten(limit, finalrolloff, finalrefdist, limit));
    if(low < 1.f) atten = max(atten - low, 0.f) / (1.f - low);
    return level * atten;
}

// streamed sounds each hold a decoder and an open file, so only the loudest few play and the rest stay silent until there's room
static bool streamroom(soundslot *slot, const vec &pos, int flags, float gain, float rolloff, float refdist, float maxdist, int *hook)
{
    soundsource *quietest = NULL;
    float quiet = 0;
    int count = 0;
    loopv(soundsources)
    {
        soundsource &s = soundsources[i];
        if(!s.stream || !s.valid() || (hook && *hook == i)) continue;
        float loud = s.loudness();
        if(!quietest || loud < quiet) { quietest = &s; quiet = loud; }
        count++;
    }

    float loud = (gain > 0 ? clamp(gain, 0.f, 100.f) : 1.f) * slot->gain;
    if(!(flags&(SND_NOATTEN|SND_NODIST)))
    {
        float atten = soundatten(camera1->o.dist(pos), rolloff >= 0 ? rolloff : (slot->rolloff >= 0 ? slot->rolloff : 1.f),
            refdist >= 0 ? refdist : (slot->refdist >= 0 ? slot->refdist : soundrefdist), maxdist >= 0 ? maxdist : slot->maxdist);
        if(flags&SND_MAP && flags&SND_LOOP && atten <= soundmapfloor * SOUNDFLOORSTART) return false; // too far off to be heard
        loud *= atten;
    }
    if(count < soundmaxstreams) return true;
    if(loud <= quiet * soundstreamswap) return false;

    quietest->clear();
    return true;
}

bool soundready(int n, float gain, int flags)
{
    if(!engineready || nosound || gain <= 0 || !soundmastervol || !soundeffectvol || (flags&SND_MAP ? !soundeffectenv : !soundeffectevent)) return false;
    if((flags&SND_MAP || (!(flags&SND_UNMAPPED) && n >= S_GAMESPECIFIC)) && client::waiting(true)) return false;
    return true;
}

int emitsound(int n, vec *pos, physent *d, int *hook, int flags, float gain, float pitch, float rolloff, float refdist, float maxdist, int ends, float offset, int groupid, int since)
{
    if(!soundready(n, gain, flags) || !pos) return -1;

    soundslot *slot = NULL;

    if(n < 0) slot = &previewslot;
    else
    {
        vector<soundslot> &soundset = flags&SND_MAP ? mapsounds : gamesounds.vec();
        if(!(flags&SND_UNMAPPED) && !(flags&SND_MAP)) n = getsoundslot(n);

        if(!soundset.inrange(n) && n > 0) conoutf(colourred, "Unregistered sound: %d", n);
        else if(soundset.inrange(n)) slot = &soundset[n];
    }

    if(slot)
    {
        if(slot->samples.empty() || !slot->gain) return -1;
        if(hook && issound(*hook) && flags&SND_BUFFER)
        {
            soundsources[*hook].buffer.add(n);
            return *hook;
        }

        int variant = slot->variants > 1 ? rnd(slot->variants) : 0;
        soundsample *sample = slot->samples.inrange(variant) ? slot->samples[variant] : slot->samples[0];
        if(!sample || !sampleplayable(sample, slot->streamed)) return -1;
        if(slot->streamed && !streamroom(slot, *pos, flags, gain, rolloff, refdist, maxdist, hook)) return -1;

        int index = soundindex(slot, n, *pos, flags, hook);
        if(index < 0) return -1;

        soundsource &s = soundsources[index];
        if(s.hook && s.hook != hook) *s.hook = -1;

        s.slot = slot;
        s.slotnum = n;
        s.millis = lastmillis;
        s.flags = flags;
        if(d || s.flags&SND_TRACKED)
        {
            s.vpos = pos;
            if(d) s.vel = d->vel;
            else s.vel = vec(0, 0, 0);
            s.flags |= SND_TRACKED;
        }
        else s.vpos = NULL;
        s.pos = *pos;

        s.gain = gain > 0 ? clamp(gain, 0.f, 100.f) : 1.f;
        s.pitch = pitch >= 0 ? clamp(pitch, FVAR_NONZERO, 100.f) : 1.f;
        s.rolloff = rolloff >= 0 ? rolloff : -1.f;
        s.refdist = refdist >= 0 ? refdist : -1.f;
        s.maxdist = maxdist >= 0 ? maxdist : -1.f;
        s.owner = d;
        s.ends = ends;
        s.offset = clamp(offset, 0.0f, FLT_MAX);
        s.groupid = clamp(groupid, 0, 16);
        s.since = since;

        if(hook) *hook = s.index;
        s.hook = hook;

        // conoutf(colouryellow, "SND: %d / %.6g %.6g %.6g [%d] (%d)", index, s.pos.x, s.pos.y, s.pos.z, s.owner ? s.owner->type : -1, s.hook ? *s.hook : -1);

        SOUNDCHECK(s.start(sample), return index, conoutf(colourred, "Error playing sample [%d] %s (%d): %s [%s@%s:%d]", n, sample->name, index, alGetString(err), al_errfunc, al_errfile, al_errline));
    }

    return -1;
}

// Call CubeScript alias on sound end
void soundcshook(int *index, ident *id)
{
    if(!soundsources.inrange(*index) || !soundsources[*index].valid()) return;
    if(!id || id->type != ID_ALIAS) return;

    soundsources[*index].setcshook(id);
}

COMMAND(0, soundcshook, "ir");

int emitsoundpos(int n, const vec &pos, int *hook, int flags, float gain, float pitch, float rolloff, float refdist, float maxdist, int ends, float offset, int groupid)
{
    if(!soundready(n, gain, flags)) return -1;

    vec curpos = pos;
    flags &= ~SND_TRACKED; // can't do that here

    return emitsound(n, &curpos, NULL, hook, flags, gain, pitch, rolloff, refdist, maxdist, ends, offset);
}

VAR(IDF_PERSIST, soundpreviewlength, 1000, 4000, 10000);

void previewsound(const char *s, float *gain)
{
    loopv(soundsources) if(soundsources[i].slot == &previewslot) soundsources[i].clear();

    previewslot.reset();
    previewslot.name     = newstring(s);
    previewslot.gain     = *gain > 0 ? clamp(*gain, 0.f, 100.f) : 1.f;
    previewslot.pitch    = 1.0;
    previewslot.rolloff  = 1.0f;
    previewslot.refdist  = -1.0f;
    previewslot.maxdist  = -1.0f;
    previewslot.variants = 1;

    loadsamples(previewslot);

    emitsound(-1, &camera1->o, camera1, NULL, SND_PREVIEW);
}
COMMAND(0, previewsound, "sf");

int playsound(int n, const vec &pos, physent *d, int flags, int vol, int maxrad, int minrad, int *hook, int ends, float offset, int groupid)
{
    float gain = vol > 0 ? vol / 255.f : 1.f;
    if(!soundready(n, gain, flags)) return -1;

    float rolloff = maxrad > soundrolloff ? soundrolloff / float(maxrad) : 1.f,
          refdist = minrad > soundrefdist ? float(minrad) : -1.f;
    vec o = d ? d->o : pos;

    return emitsound(n, &o, d, hook, flags, gain, 1.f, rolloff, refdist, -1.f, ends, offset);
}

ICOMMAND(0, sound, "iib", (int *n, int *vol, int *flags),
{
    intret(playsound(*n, camera1->o, camera1, (*flags >= 0 ? *flags : SND_PRIORITY|SND_NOENV|SND_NOATTEN)|SND_UNMAPPED, *vol ? *vol : -1));
});

ICOMMAND(0, soundbyname, "sibf", (char *i, int *vol, int *flags, float *pitch),
{
    int chan = playsound(gamesounds[i].getindex(), camera1->o, camera1, (*flags >= 0 ? *flags : SND_PRIORITY|SND_NOENV|SND_NOATTEN)|SND_UNMAPPED, *vol ? *vol : -1);

    if (chan >= 0 && *pitch > 0)
        soundsources[chan].pitch = clamp(*pitch, FVAR_NONZERO, 100.f);

    intret(chan);
});

ICOMMAND(0, soundslot, "s", (char *i), intret(gamesounds[i].getindex()));

void removemapsounds()
{
    loopv(soundsources) if(soundsources[i].index >= 0 && soundsources[i].flags&SND_MAP) soundsources[i].clear();
}

void removetrackedsounds(physent *d)
{
    if(!d) return;

    vec *pos = game::getplayersoundpos(d);
    loopv(soundsources) if(soundsources[i].owner == d || (soundsources[i].flags&SND_TRACKED && soundsources[i].vpos && soundsources[i].vpos == pos))
        soundsources[i].clear();
}

void resetsound()
{
    clearchanges(CHANGE_SOUND);
    if(!nosound)
    {
        delsoundfxslots();
        loopv(soundsources) soundsources[i].clear();
        envzones.shrink(0);
        // keep sample names as they are the hash keys, only release the buffers
        enumerate(soundsamples, soundsample, s, s.cleanup());
        stopmusic();
        alcMakeContextCurrent(NULL);
        alcDestroyContext(sndctx);
        alcCloseDevice(snddev);
        sndctx = NULL;
        snddev = NULL;
        nosound = true;
        soundcapturing = false;
    }
    initsound();
    if(nosound)
    {
        gamesounds.clear();
        mapsounds.shrink(0);
        soundenvs.shrink(0);
        soundsamples.clear();
        return;
    }
    assetloads loads;
    loopv(gamesounds)
    {
        gamesounds[i].samples.shrink(0);
        loadsamples(gamesounds[i]);
    }
    loopv(mapsounds)
    {
        mapsounds[i].samples.shrink(0);
        loadsamples(mapsounds[i], false);
    }
    requestmapsounds();
    finishsounds();
    buildenvzones();
}

COMMAND(0, resetsound, "");

bool soundfile::setup(const char *name, int t, int m, bool streamed)
{
    viofile = openfile(name, "rb");
    if(!viofile)
    {
        clear(); // don't print as we scan directories
        //conoutf(colourred, "Failed to open sound file: %s", name);
        return false;
    }

    string error = "";
    if(start(name, t, m, streamed, error)) return true;
    if(error[0]) conoutf(colourred, "%s", error);
    return false;
}

// all of a sound held whole, for a worker
bool soundfile::decode(const assetfile &file, const char *name, int t, int m, string &error)
{
    rwfile = file.open();
    if(!rwfile || !start(name, t, m, false, error)) return false;
    closefile();
    return true;
}

bool soundfile::start(const char *name, int t, int m, bool streamed, string &error)
{
    static SF_VIRTUAL_IO rwio = { soundrwsize, soundrwseek, soundrwread, soundrwwrite, soundrwtell };
    sndfile = rwfile ? sf_open_virtual(&rwio, SFM_READ, &info, rwfile) : sf_open_virtual(&soundvfio, SFM_READ, &info, viofile);
    if(!sndfile)
    {
        formatstring(error, "Failed to create libsndfile context: %s (%s)", name, sf_strerror(NULL));
        clear();
        return false;
    }
    if(info.frames <= 0 || info.frames >= SF_COUNT_MAX)
    {
        formatstring(error, "Invalid sound file frame count: %s (%li)", name, long(info.frames));
        clear();
        return false;
    }

    switch(t)
    {
        case FLOAT:
        {
            type = FLOAT;
            size = sizeof(float);
            data_f = NULL;
            break;
        }
        case SHORT:
        {
            type = SHORT;
            size = sizeof(short);
            data_s = NULL;
            break;
        }
        default:
        {
            clear();
            return false;
        }
    }
    mixtype = clamp(m, 0, int(MAXMIX-1));

    if(info.channels == 1) format = type == soundfile::FLOAT ? AL_FORMAT_MONO_FLOAT32 : AL_FORMAT_MONO16;
    else if(info.channels == 2) format = type == soundfile::FLOAT ? AL_FORMAT_STEREO_FLOAT32 : AL_FORMAT_STEREO16;
#if 0
    else if(info.channels == 3)
    {
        if(sf_command(sndfile, SFC_WAVEX_GET_AMBISONIC, NULL, 0) == SF_AMBISONIC_B_FORMAT)
            format = AL_FORMAT_BFORMAT2D_16;
    }
    else if(info.channels == 4)
    {
        if(sf_command(sndfile, SFC_WAVEX_GET_AMBISONIC, NULL, 0) == SF_AMBISONIC_B_FORMAT)
            format = AL_FORMAT_BFORMAT3D_16;
    }
#endif

    if(!format)
    {
        formatstring(error, "Unsupported channel count in: %s (%d)", name, info.channels);
        clear();
        return false;
    }

    if(type == soundfile::SHORT) sf_command(sndfile, SFC_SET_CLIPPING, NULL, SF_TRUE); // or a peak over full volume wraps around
    return mixtype == soundfile::MUSIC || streamed ? setupmus() : setupsnd(error);
}

bool soundfile::setupmus()
{
    switch(type)
    {
        case soundfile::FLOAT:
            data_f = new float[size_t((MUSICSAMP * info.channels) * sizeof(size))];
            break;
        case soundfile::SHORT:
            data_s = new short[size_t((MUSICSAMP * info.channels) * sizeof(size))];
            break;
        default: return false;
    }
    if(mixtype == soundfile::MONO && info.channels > 1)
    { // sources need to be downmixed to mono if soft spatialize extension isn't found
        downmix = true;
        format = type == soundfile::FLOAT ? AL_FORMAT_MONO_FLOAT32 : AL_FORMAT_MONO16;
    }
    return true;
}

void soundfile::seek(float secs)
{
    if(!sndfile || info.frames <= 0) return;
    position = max(sf_seek(sndfile, sf_count_t(max(secs, 0.f) * info.samplerate) % info.frames, SF_SEEK_SET), sf_count_t(0));
}

bool soundfile::fillmus(bool retry)
{
    len = 0;
    switch(type)
    {
        case soundfile::FLOAT:
            frames = sf_readf_float(sndfile, data_f, MUSICSAMP);
            break;
        case soundfile::SHORT:
            frames = sf_readf_short(sndfile, data_s, MUSICSAMP);
            break;
        default: return false;
    }

    if(frames <= 0)
    {
        if(!retry)
        {
            sf_seek(sndfile, 0, SF_SEEK_SET);
            position = 0;
            return fillmus(true);
        }
        return false;
    }
    position += frames;
    if(downmix) switch(type)
    {
        case soundfile::FLOAT:
            loopi(frames)
            {
                float avg = 0;
                loopj(info.channels) avg += data_f[i*info.channels + j];
                data_f[i] = avg/info.channels;
            }
            break;
        case soundfile::SHORT:
            loopi(frames)
            {
                int avg = 0;
                loopj(info.channels) avg += data_s[i*info.channels + j];
                data_s[i] = short(avg/info.channels);
            }
            break;
        default: break;
    }
    len = (ALsizei)(frames * (downmix ? 1 : info.channels)) * (ALsizei)size;
    return true;
}

#define SHORTREADSAMPLES 4096

// reads all of it as 16 bits by way of floats, as a peak over full volume could wrap around otherwise
sf_count_t soundfile::readshorts()
{
    float buf[SHORTREADSAMPLES];
    sf_count_t total = 0, step = max(SHORTREADSAMPLES/info.channels, 1);
    if(info.channels > SHORTREADSAMPLES) return 0;
    while(total < info.frames)
    {
        sf_count_t got = sf_readf_float(sndfile, buf, min(step, info.frames - total));
        if(got <= 0) break;
        short *dst = &data_s[total*info.channels];
        loopi(int(got)*info.channels) dst[i] = short(floorf(clamp(buf[i]*32768.f + 0.5f, -32768.f, 32767.f)));
        total += got;
    }
    return total;
}

bool soundfile::setupsnd(string &error)
{
    // a sound held whole is counted in samples, and one longer than this is for streaming, as its header's count could be anything
    if(info.channels <= 0 || info.frames > SOUND_MAXSAMPLES / info.channels)
    {
        formatstring(error, "Sound is too long to hold whole (%li frames), stream it instead", long(info.frames));
        return false;
    }
    size_t samples = size_t(info.frames) * size_t(info.channels);
    switch(type)
    {
        case soundfile::FLOAT:
            data_f = new (false) float[samples];
            if(!data_f) return false;
            frames = sf_readf_float(sndfile, data_f, info.frames);
            break;
        case soundfile::SHORT:
            data_s = new (false) short[samples];
            if(!data_s) return false;
            frames = readshorts();
            break;
        default: return false;
    }

    if(frames <= 0) return false;

    if(mixtype == soundfile::MONO && info.channels > 1)
    { // sources need to be downmixed to mono if soft spatialize extension isn't found
        switch(type)
        {
            case soundfile::SHORT:
            {
                short *data = data_s;
                data_s = new short[(size_t)frames * size];
                loopi(frames)
                {
                    int avg = 0;
                    loopj(info.channels) avg += data[i*info.channels + j];
                    data_s[i] = short(avg/info.channels);
                }
                format = AL_FORMAT_MONO16;
                info.channels = 1;
                delete[] data;
                break;
            }
            case soundfile::FLOAT:
            {
                float *data = data_f;
                data_f = new float[(size_t)frames * size];
                loopi(frames)
                {
                    float avg = 0;
                    loopj(info.channels) avg += data[i*info.channels + j];
                    data_f[i] = avg/info.channels;
                }
                format = AL_FORMAT_MONO_FLOAT32;
                info.channels = 1;
                delete[] data;
                break;
            }
            default: break;
        }
    }
    len = (ALsizei)(frames * info.channels) * (ALsizei)size;
    return true;
}

void soundfile::reset()
{
    type = INVALID;
    mixtype = MAXMIX;
    len = 0;
    frames = 0;
    size = 0;
    format = AL_NONE;
    data_s = NULL;
    sndfile = NULL;
    viofile = NULL;
    rwfile = NULL;
    downmix = reading = dropped = false;
    position = 0;
    memset(&info, 0, sizeof (info));
}

void soundfile::clear()
{
    switch(type)
    {
        case SHORT: if(data_s) delete[] data_s; break;
        case FLOAT: if(data_f) delete[] data_f; break;
        default: break;
    }
    closefile();
    reset();
}

void soundfile::closefile()
{
    if(sndfile) sf_close(sndfile);
    delete viofile;
    if(rwfile) SDL_RWclose(rwfile);
    sndfile = NULL;
    viofile = NULL;
    rwfile = NULL;
}

ALenum soundsample::setup(soundfile *s)
{
    SOUNDERROR();
    if(alIsBuffer(buffer))
    {
        alDeleteBuffers(1, &buffer);
        SOUNDERRORTRACK(cleanup(); return err);
    }
    alGenBuffers(1, &buffer);
    SOUNDERRORTRACK(cleanup(); return err);

    time = s->frames / (float)s->info.samplerate;

    switch(s->type)
    {
        case soundfile::SHORT: alBufferData(buffer, s->format, s->data_s, s->len, s->info.samplerate); break;
        case soundfile::FLOAT: alBufferData(buffer, s->format, s->data_f, s->len, s->info.samplerate); break;
        default: return AL_INVALID_OPERATION;
    }
    SOUNDERRORTRACK(cleanup(); return err);
    return AL_NO_ERROR;
}

void soundsample::reset()
{
    buffer = AL_INVALID;
}

void soundsample::cleanup()
{
    if(loading) assetjobs.cancel(loading);
    asked = false;
    if(valid()) alDeleteBuffers(1, &buffer);
    buffer = AL_INVALID;
}

void soundsample::clear()
{
    DELETEA(name);
    DELETEA(file);
    cleanup();
    reset();
}

bool soundsample::valid(bool streamed)
{
    if(nosound) return false;
    return streamed ? file != NULL : alIsBuffer(buffer) != AL_FALSE;
}

ALenum soundstream::setup(ALuint src, soundfile *s, bool looped, float offset)
{
    source = src;
    data = s;
    looping = looped;
    ended = false;

    SOUNDERROR();
    alGenBuffers(MUSICBUFS, buffer);
    SOUNDERRORTRACK(loopi(MUSICBUFS) buffer[i] = 0; return err);

    if(offset > 0) data->seek(offset);
    return queue();
}

// frames queued on the source are counted, so how far playback is into the file can be told from where reading has got to
void soundstream::track(ALuint bufid, sf_count_t frames)
{
    loopi(MUSICBUFS) if(buffer[i] == bufid)
    {
        queuedframes += frames - bufframes[i];
        bufframes[i] = frames;
        if(frames) readframes = data->position;
        break;
    }
}

ALenum soundstream::fill(ALuint bufid)
{
    SOUNDERROR();
    switch(data->type)
    {
        case soundfile::SHORT: alBufferData(bufid, data->format, data->data_s, (ALsizei)data->len, data->info.samplerate); break;
        case soundfile::FLOAT: alBufferData(bufid, data->format, data->data_f, (ALsizei)data->len, data->info.samplerate); break;
        default: return AL_INVALID_OPERATION;
    }
    SOUNDERRORTRACK(return err);
    return AL_NO_ERROR;
}

// fills every buffer from where the file is and queues them on a source with nothing queued
ALenum soundstream::queue()
{
    int r = 0;
    for(; r < MUSICBUFS; r++)
    {
        if(!data->fillmus(!looping))
        {
            drained = true;
            break;
        }
        SOUNDCHECKTRACK(fill(buffer[r]), , return err);
        track(buffer[r], data->frames);
    }
    if(!r)
    {
        ended = true;
        return AL_NO_ERROR;
    }

    SOUNDERROR();
    alSourceQueueBuffers(source, r, buffer);
    SOUNDERRORTRACK(return err);
    return AL_NO_ERROR;
}

// runs on the music thread: takes back the buffers the source has played and restarts it if it ran dry waiting for them
ALenum soundstream::update()
{
    if(ended || !data || !alIsSource(source)) return AL_NO_ERROR;

    SOUNDERROR();
    ALint state, processed, queued;
    alGetSourcei(source, AL_SOURCE_STATE, &state);
    if(state == AL_INITIAL) return AL_NO_ERROR; // not started yet
    alGetSourcei(source, AL_BUFFERS_PROCESSED, &processed);
    SOUNDERRORTRACK(ended = true; return err);

    while(processed-- > 0)
    {
        ALuint bufid;
        alSourceUnqueueBuffers(source, 1, &bufid);
        SOUNDERRORTRACK(ended = true; return err);
        track(bufid, 0);
        if(empty.length() < MUSICBUFS) empty.add(bufid);
    }

    alGetSourcei(source, AL_SOURCE_STATE, &state);
    if(state == AL_STOPPED)
    {
        alGetSourcei(source, AL_BUFFERS_QUEUED, &queued);
        if(queued > 0) alSourcePlay(source);
        else if(drained || empty.empty()) ended = true;
        SOUNDERRORTRACK(ended = true; return err);
    }

    return AL_NO_ERROR;
}

// runs on the music thread with its lock, which it lets go of while it reads, as the disk can take a while to answer;
// what was reading may be gone by the time it has it back
void soundstream::refill()
{
    soundfile *file = data;
    bool retry = !looping;
    file->reading = true;
    SDL_UnlockMutex(music_mutex);
    bool filled = file->fillmus(retry);
    SDL_LockMutex(music_mutex);
    file->reading = false;
    if(file->dropped)
    {
        delete file;
        return;
    }
    if(seekto >= 0)
    {
        float offset = seekto;
        seekto = -1;
        seek(offset);
        return;
    }
    if(!filled)
    {
        drained = true;
        return;
    }
    ALuint bufid = empty.remove(0);
    SOUNDCHECKTRACK(fill(bufid), , { ended = true; return; });
    track(bufid, file->frames);
    alSourceQueueBuffers(source, 1, &bufid);
    SOUNDERRORTRACK(ended = true; return);
}

// restarts the source from another place in the file
ALenum soundstream::seek(float offset)
{
    if(!data || !alIsSource(source)) return AL_INVALID_OPERATION;
    if(data->reading)
    { // the music thread does it once it's done with the file
        seekto = max(offset, 0.f);
        return AL_NO_ERROR;
    }

    SOUNDERROR();
    alSourceStop(source);
    alSourcei(source, AL_BUFFER, 0);
    SOUNDERRORTRACK(ended = true; return err);

    ended = drained = false;
    empty.setsize(0);
    loopi(MUSICBUFS) bufframes[i] = 0;
    queuedframes = 0;
    data->seek(offset);
    SOUNDCHECK(queue(), , { ended = true; return err; });
    if(!ended) alSourcePlay(source);
    SOUNDERRORTRACK(ended = true; return err);
    return AL_NO_ERROR;
}

void soundstream::clear()
{
    loopi(MUSICBUFS) if(buffer[i] && alIsBuffer(buffer[i]))
    {
        alDeleteBuffers(1, &buffer[i]);
        buffer[i] = 0;
    }
    alGetError();
    if(data && data->reading)
    { // the music thread deletes it once it's done with it
        data->dropped = true;
        data = NULL;
    }
    DELETEP(data);
    source = AL_INVALID;
    empty.setsize(0);
    loopi(MUSICBUFS) bufframes[i] = 0;
    queuedframes = 0;
    seekto = -1;
    looping = true;
    ended = drained = false;
}

void soundslot::reset()
{
    DELETEA(name);
    samples.shrink(0);
}

ALenum soundsource::setup(soundsample *s)
{
    if(!s->valid(slot->streamed)) return AL_NO_ERROR;

    loadtimer timer(LOADTIME_SOUND, slot->streamed ? s->name : NULL);
    SOUNDERROR();
    if(alIsSource(source))
    {
        alDeleteSources(1, &source);
        SOUNDERRORTRACK(clear(); return err);
    }
    alGenSources(1, &source);
    SOUNDERRORTRACK(clear(); return err);

    finalrolloff = rolloff >= 0 ? rolloff : (slot->rolloff >= 0 ? slot->rolloff : 1.f);
    finalrefdist = refdist >= 0 ? refdist : (slot->refdist >= 0 ? slot->refdist : soundrefdist);

    length = s->time;
    if(slot->streamed)
    {
        int prevpass = startredirectpass(s->filepass, redirectpasses());
        soundfile *w = loadsoundfile(s->file, al_soft_spatialize ? soundfile::SPATIAL : soundfile::MONO, true);
        endredirectpass(prevpass);
        if(!w)
        {
            clear();
            return AL_INVALID_NAME;
        }

        SDL_LockMutex(music_mutex);
        stream = new soundstream;
        ALenum streamerr = stream->setup(source, w, (flags&SND_LOOP) != 0, flags&SND_MAP && flags&SND_LOOP ? startoffset() : 0.f);
        if(streamerr == AL_NO_ERROR) soundstreams.add(stream);
        SDL_UnlockMutex(music_mutex);
        if(streamerr != AL_NO_ERROR)
        {
            al_errfunc = __FUNCTION__; al_errfile = __FILE__; al_errline = __LINE__;
            clear();
            return streamerr;
        }
        musicloopinit();
    }
    else
    {
        alSourcei(source, AL_BUFFER, s->buffer);
        SOUNDERRORTRACK(clear(); return err);
    }

    if(flags&SND_NOPAN && flags&SND_NODIST) flags |= SND_NOATTEN; // superfluous
    if(flags&SND_NOATTEN) flags &= ~(SND_NOPAN|SND_NODIST); // unnecessary

    if(al_soft_spatialize)
    {
        alSourcei(source, AL_SOURCE_SPATIALIZE_SOFT, AL_TRUE);
        SOUNDERRORTRACK(clear(); return err);
    }

    alSourcei(source, AL_SOURCE_RELATIVE, AL_FALSE);
    SOUNDERRORTRACK(clear(); return err);

    if(al_ext_efx)
    {
        if(!(flags&SND_NOFILTER) && !(flags&SND_NOATTEN))
        {
            if(alIsFilter(dirfilter))
            {
                alDeleteFilters(1, &dirfilter);
                SOUNDERRORTRACK(clear(); return err);
            }
            alGenFilters(1, &dirfilter);
            SOUNDERRORTRACK(clear(); return err);

            alFilteri(dirfilter, AL_FILTER_TYPE, AL_FILTER_BANDPASS);
            SOUNDERRORTRACK(clear(); return err);

            alSourcei(source, AL_DIRECT_FILTER, dirfilter);
            SOUNDERRORTRACK(clear(); return err);
        }

        if(!(flags&SND_NOENV))
        {
            if(alIsFilter(efxfilter))
            {
                alDeleteFilters(1, &efxfilter);
                SOUNDERRORTRACK(clear(); return err);
            }
            alGenFilters(1, &efxfilter);
            SOUNDERRORTRACK(clear(); return err);

            // Reduce effect gain for sounds with high attenuation
            float effectgain = 1.0f - clamp(finalrolloff / finalrefdist, 0.0f, 1.0f);
            effectgain = powf(effectgain, 4.0f);

            alFilteri(efxfilter, AL_FILTER_TYPE, AL_FILTER_HIGHPASS);
            alFilterf(efxfilter, AL_HIGHPASS_GAIN, effectgain);
            alFilterf(efxfilter, AL_HIGHPASS_GAINLF, effectgain * effectgain);
            SOUNDERRORTRACK(clear(); return err);
        }
    }

    alSourcei(source, AL_LOOPING, flags&SND_LOOP && !stream ? AL_TRUE : AL_FALSE); // a stream loops by reading its file again
    SOUNDERRORTRACK(clear(); return err);

    alSourcef(source, AL_ROLLOFF_FACTOR, finalrolloff);
    SOUNDERRORTRACK(clear(); return err);

    alSourcef(source, AL_REFERENCE_DISTANCE, finalrefdist);
    SOUNDERRORTRACK(clear(); return err);

    float dist = maxdist >= 0 ? maxdist : slot->maxdist;
    if(dist >= 0)
    {
        alSourcef(source, AL_MAX_DISTANCE, dist);
        SOUNDERRORTRACK(clear(); return err);
    }

    if(flags&SND_MAP && flags&SND_LOOP && !stream)
    {
        alSourcef(source, AL_SEC_OFFSET, startoffset());
        SOUNDERRORTRACK(clear(); return err);
    }

    if(flags&SND_DUCKING)
    {
        ducking = true;
        duckers++;
    }

    return AL_NO_ERROR;
}

float soundsource::startoffset()
{
    if(length <= 0) return 0;
    return fmodf(((since > 0 ? max(lastmillis - since, 0) : mapsoundclock()) / 1000.0f) + offset, length);
}

void soundsource::resync()
{
    if(!valid() || waiting || length <= 0) return;
    if(stream)
    {
        SDL_LockMutex(music_mutex);
        stream->seek(startoffset());
        SDL_UnlockMutex(music_mutex);
        return;
    }
    alSourcef(source, AL_SEC_OFFSET, startoffset());
    alGetError();
}

void soundsource::cleanup()
{
    if(ducking)
    {
        ducking = false;
        duckers--;
    }

    if(cshook)
    {
        execute(cshook, NULL, 0);
        cshook = NULL;
    }

    // the music thread feeds a streamed source, so it's kept out until both the source and its stream are gone
    bool streamed = stream != NULL;
    if(streamed) SDL_LockMutex(music_mutex);

    waiting = NULL;
    if(valid())
    {
        if(al_ext_efx)
        {
            if(alIsFilter(dirfilter)) alDeleteFilters(1, &dirfilter);
            dirfilter = AL_INVALID;
            if(alIsFilter(efxfilter)) alDeleteFilters(1, &efxfilter);
            efxfilter = AL_INVALID;
        }

        alSourceStop(source);
        alDeleteSources(1, &source);
    }

    source = AL_INVALID;

    if(streamed)
    {
        soundstreams.removeobj(stream);
        DELETEP(stream);
        SDL_UnlockMutex(music_mutex);
        musicloopstop();
    }
}

void soundsource::reset(bool dohook)
{
    source = dirfilter = efxfilter = AL_INVALID;
    waiting = NULL;
    asked = since = 0;
    pos = curpos = vel = vec(0, 0, 0);
    vpos = NULL;
    slot = NULL;
    owner = NULL;
    gain = curgain = pitch = curpitch = 1;
    material = MAT_AIR;
    flags = millis = ends = 0;
    rolloff = refdist = maxdist = -1;
    slotnum = lastupdate = -1;
    offset = length = 0;
    if(dohook)
    {
        if(hook) *hook = -1;
        hook = NULL;
    }
    buffer.shrink(0);
    mute = false;
    ducking = occluded = false;
    fade = 1.0f;
    cshook = NULL;
}

void soundsource::clear(bool dohook)
{
    cleanup();
    reset(dohook);
}

void soundsource::unhook()
{
    if(hook) *hook = -1;
    hook = NULL;
    vpos = NULL;
    vel = vec(0, 0, 0);
    owner = NULL;
    flags &= ~(SND_TRACKED|SND_LOOP);
}

ALenum soundsource::updatefilter()
{
    if(!al_ext_efx || !alIsFilter(dirfilter)) return AL_NO_ERROR;

    float gainhf = 1.0f, gainlf = 1.0f;
    
    if(sounddistfilter > 0.0f)
        gainhf = gainlf = clamp(1.0f - (((camera1->o.dist(pos) * log10f(finalrolloff + 1.0f)) / finalrefdist) * sounddistfilter), 1.0f - sounddistfilter, 1.0f);

    if(occluded && soundoccludedhf < 1.0f)
        gainhf *= soundoccludedhf;


    alFilteri(dirfilter, AL_FILTER_TYPE, AL_FILTER_BANDPASS);
    alFilterf(dirfilter, AL_BANDPASS_GAINHF, gainhf);
    alFilterf(dirfilter, AL_BANDPASS_GAINLF, gainlf);
    alSourcei(source, AL_DIRECT_FILTER, dirfilter);

    return alGetError();
}

ALenum soundsource::update()
{
    if(flags&SND_TRACKED)
    {
        if(owner)
        {
            vpos = game::getplayersoundpos(owner);
            if(flags&SND_PLACED && vpos == &owner->o) vpos = NULL; // one heard from the camera still is
        }
        if(vpos) pos = *vpos;
    }
    if(waiting) return wait();
    material = lookupmaterial(pos);

    if(mute) curgain = 0.0f;
    else curgain = clamp(soundeffectvol * slot->gain * (flags&SND_MAP ? soundeffectenv : soundeffectevent), 0.f, 100.f);


    if(!ducking) curgain *= lerp(1.0f, soundduckfactor, soundduckstate);

    if(flags&SND_MAP)
    {
        float fadeval = groupid && insideenvzone ?
            (1.0f - (insideenvzone->fadevals[groupid - 1] / 100.0f)) :
            1.0f;

        fade = lerpstep(fade, fadeval, mapsoundfadespeed*curtime);

        curgain *= fade;
    }

    SOUNDERROR();
    if(flags&SND_CLAMPED)
    {
        alSourcef(source, AL_MIN_GAIN, gain);
        SOUNDERRORTRACK(clear(); return err);
    }
    else curgain *= gain;

    if(!(flags&SND_NOFILTER) && !(flags&SND_NOATTEN) && (soundoccluded < 1.0f || soundoccludedhf < 1.0f))
    {
        occluded = rayoccluded(camera1->o, owner && flags&SND_PLACED ? owner->o : curpos); // the floor shouldn't muffle what's made at their feet
        if(occluded && soundoccluded < 1.0f) curgain *= soundoccluded;
    }
    else occluded = false;

    if(flags&SND_MAP && soundmapfloor > 0 && !(flags&(SND_NOATTEN|SND_NODIST)))
    {
        float atten = soundatten(camera1->o.dist(pos), finalrolloff, finalrefdist, maxdist >= 0 ? maxdist : slot->maxdist), floored = soundfloored(atten);
        if(floored <= 0 && stream && flags&SND_LOOP)
        { // nothing to hear, so stop reading it and leave its place to another until it's back in earshot
            clear();
            return AL_NO_ERROR;
        }
        curgain *= atten > 0 ? floored / atten : 0.f;
    }

    if(flags&SND_YIELD && curgain > 0) musicyieldpeak = max(musicyieldpeak, yield());

    alSourcef(source, AL_GAIN, curgain);
    SOUNDERRORTRACK(clear(); return err);

    curpitch = clamp(pitch * slot->pitch, FVAR_NONZERO, 100.f);

    alSourcef(source, AL_PITCH, curpitch);
    SOUNDERRORTRACK(clear(); return err);

    if(stream) stream->looping = (flags&SND_LOOP) != 0;
    alSourcei(source, AL_LOOPING, flags&SND_LOOP && !stream ? AL_TRUE : AL_FALSE);
    SOUNDERRORTRACK(clear(); return err);

    vec rpos = pos;
    if(flags&SND_NOATTEN) rpos = camera1->o;
    else if(flags&SND_NOPAN)
        rpos = vec(camera1->yaw * RAD, camera1->pitch * RAD).mul(vec(rpos).sub(camera1->o).magnitude()).add(camera1->o);
    else if(flags&SND_NODIST) rpos.sub(camera1->o).safenormalize().add(camera1->o);

    alSourcefv(source, AL_POSITION, (ALfloat *) &rpos);
    SOUNDERRORTRACK(clear(); return err);

    if(totalmillis != lastupdate)
    {
        if(flags&(SND_NOATTEN|SND_NODIST|SND_NOPAN)) vel = vec(0, 0, 0);
        else if(owner) vel = owner->vel;
        else if(flags&SND_VELEST && (lastupdate < 0 || totalmillis - lastupdate > physics::physframetime))
        {
            int n = physics::physframetime;
            while(lastupdate + n < totalmillis) n += physics::physframetime;
            vel = vec(pos).sub(curpos).mul(1000).div(n);
        }

        lastupdate = totalmillis;
        curpos = pos;
    }

    alSourcefv(source, AL_VELOCITY, (ALfloat *) &vel);
    SOUNDERRORTRACK(clear(); return err);

    updatefilter();

    if(!(flags&SND_NOENV))
    {
        soundenvzone *zone = getactiveenvzone(pos);

        ALuint zoneslot = zone && zone->isvalid() ?
            zone->getefxslot() : AL_EFFECTSLOT_NULL;

        ALuint insideslot = insideenvzone && insideenvzone->isvalid() && zone != insideenvzone ?
            insideenvzone->getefxslot() : AL_EFFECTSLOT_NULL;

        ALuint filter = alIsFilter(efxfilter) ? efxfilter : AL_FILTER_NULL;

        alSourcei(source, AL_AUXILIARY_SEND_FILTER_GAIN_AUTO, AL_TRUE);
        alSource3i(source, AL_AUXILIARY_SEND_FILTER, zoneslot, 0, filter);
        alSource3i(source, AL_AUXILIARY_SEND_FILTER, insideslot, 1, filter);

        SOUNDERRORTRACK(clear(); return err);
    }

    if(flags&SND_PREVIEW && lastmillis - millis > soundpreviewlength) clear();

    return AL_NO_ERROR;
}

bool soundsource::valid()
{
    if(nosound || (!waiting && !alIsSource(source))) return false;
    return true;
}

bool soundsource::active()
{
    if(!valid()) return false;
    if(waiting) return true;
    if(stream) return !stream->ended; // it may run dry for a moment, which the music thread recovers from
    ALint value;
    alGetSourcei(source, AL_SOURCE_STATE, &value);
    if(value != AL_PLAYING && value != AL_PAUSED) return false;
    return true;
}

bool soundsource::playing()
{
    if(!valid() || waiting) return false;
    ALint value;
    alGetSourcei(source, AL_SOURCE_STATE, &value);
    if(value != AL_PLAYING) return false;
    return true;
}

ALenum soundsource::play()
{
    if(playing()) return AL_NO_ERROR;
    SOUNDERROR();
    alSourcePlay(source);
    SOUNDERRORTRACK(clear(); return err);
    return AL_NO_ERROR;
}

ALenum soundsource::pause()
{
    if(playing()) return AL_NO_ERROR;
    SOUNDERROR();
    alSourcePause(source);
    SOUNDERRORTRACK(clear(); return err);
    return AL_NO_ERROR;
}

ALenum soundsource::stop()
{
    if(playing()) return AL_NO_ERROR;
    SOUNDERROR();
    alSourceStop(source);
    SOUNDERRORTRACK(clear(); return err);
    return AL_NO_ERROR;
}

VAR(IDF_PERSIST, soundlate, 0, 100, 10000); // how late a sound that hadn't loaded can be and still be played
VAR(IDF_PERSIST, soundlateannounce, 0, 1000, 10000); // how late an announcement that hadn't loaded can be and still be played

// plays a sample, or waits for it with nothing to hear if it's still loading
ALenum soundsource::start(soundsample *s)
{
    if(slot->streamed || !s->loading) return push(s);
    waiting = s;
    asked = totalmillis;
    assetjobs.setpriority(s->loading, REQUEST_HEARD);
    return AL_NO_ERROR;
}

// while there's still nothing to hear; stops waiting if it's too late for it
ALenum soundsource::wait()
{
    int late = totalmillis - asked;
    bool resumes = (flags&(SND_LOOP|SND_MAP)) != 0; // goes on from where it would have got to, however late it is
    if(!resumes && !(flags&SND_PREVIEW) && late > (flags&SND_DUCKING ? soundlateannounce : soundlate))
    {
        waiting = NULL;
        return AL_NO_ERROR;
    }
    if(waiting->loading) return AL_NO_ERROR;
    soundsample *s = waiting;
    waiting = NULL;
    float skip = resumes && (flags&(SND_LOOP|SND_MAP)) != (SND_LOOP|SND_MAP) ? late/1000.f*clamp(pitch*slot->pitch, FVAR_NONZERO, 100.f) : 0.f; // looping map sounds follow the match
    if(!s->valid() || (!(flags&SND_LOOP) && skip >= s->time)) return AL_NO_ERROR;
    if(flags&SND_PREVIEW) millis = lastmillis;
    SOUNDCHECK(push(s), , return err);
    if(skip > 0 && s->time > 0 && alIsSource(source))
    {
        alSourcef(source, AL_SEC_OFFSET, fmodf(skip, s->time));
        alGetError();
    }
    return AL_NO_ERROR;
}

ALenum soundsource::push(soundsample *s)
{
    SOUNDCHECK(setup(s), , return err);
    SOUNDCHECK(update(), , return err);
    SOUNDCHECK(play(), , return err);
    return AL_NO_ERROR;
}

void soundsource::setcshook(ident *id)
{
    if(!id || id->type != ID_ALIAS) return;
    cshook = id;
}

#define MUSICTAG(x,y) \
    do { \
        const char *tag##x = sf_get_string(s->sndfile, y); \
        if(tag##x != NULL) x = newstring(tag##x); \
    } while(false);

ALenum musicstream::setup(const char *n, soundfile *s, bool looped, int fadems, int fadet)
{
    if(!s) return AL_NO_ERROR;

    name = newstring(n);
    MUSICTAG(artist, SF_STR_ARTIST);
    MUSICTAG(title, SF_STR_TITLE);
    MUSICTAG(album, SF_STR_ALBUM);

    SOUNDERROR();
    if(alIsSource(source))
    {
        alDeleteSources(1, &source);
        SOUNDERRORTRACK(delete s; clear(); return err);
    }
    alGenSources(1, &source);
    SOUNDERRORTRACK(delete s; clear(); return err);

    alSourcei(source, AL_SOURCE_RELATIVE, AL_TRUE);
    SOUNDERRORTRACK(delete s; clear(); return err);

    alSourcef(source, AL_ROLLOFF_FACTOR, 0.f);
    SOUNDERRORTRACK(delete s; clear(); return err);

    alSource3f(source, AL_POSITION, 0.f, 0.f, 0.f);
    SOUNDERRORTRACK(delete s; clear(); return err);

    // music is fed the way a streamed sound is, and the stream owns the file from here
    SOUNDCHECKTRACK(stream.setup(source, s, looped, 0.f), , { clear(); return err; });

    fadeout = false;
    fademillis = fadems;
    fadetime = fadet;

    updategain();

    return AL_NO_ERROR;
}

void musicstream::cleanup()
{
    if(alIsSource(source))
    {
        alSourceStop(source);
        alDeleteSources(1, &source);
    }
    stream.clear();

    if(name) delete[] name;
    if(artist) delete[] artist;
    if(title) delete[] title;
    if(album) delete[] album;

    source = AL_INVALID;
}

void musicstream::reset()
{
    name = artist = title = album = NULL;
    source = AL_INVALID;
    gain = 1;
    fadeout = false;
    fademillis = fadetime = 0;
}

void musicstream::clear()
{
    cleanup();
    reset();
}

bool musicstream::updategain()
{
    if(musicstopping)
    {
        gain = 0;
        return false;
    }

    gain = musiclevel;

    if(fademillis)
    {
        if(fadetime)
        {
            int ms = getclockticks() - fademillis;
            if(ms >= 0 && ms <= fadetime)
            {
                float amt = ms / float(fadetime);
                if(fadeout) amt = 1.0f - amt;
                gain *= amt;
            }
            else fademillis = 0;
        }
        else fademillis = 0;

        if(!fademillis && fadeout)
        {
            gain = 0;
            return false;
        }
    }

    return true;
}

ALenum musicstream::update()
{
    if(!valid()) return AL_INVALID_OPERATION;

    if(!updategain()) return -1; // not an error code, but an error

    SOUNDCHECKTRACK(stream.update(), , { clear(); return err; });

    SOUNDERROR();
    alSourcef(source, AL_GAIN, gain);
    SOUNDERRORTRACK(clear(); return err);

    if(stream.ended) clear(); // the track is over
    else if(!playing())
    { // the stream leaves starting a source to whoever owns it
        alSourcePlay(source);
        SOUNDERRORTRACK(clear(); return err);
    }

    return AL_NO_ERROR;
}

bool musicstream::valid()
{
    if(nosound || !alIsSource(source) || !stream.data) return false;
    return true;
}

bool musicstream::active()
{
    if(!valid()) return false;
    ALint value;
    alGetSourcei(source, AL_SOURCE_STATE, &value);
    if(value != AL_PLAYING && value != AL_PAUSED) return false;
    return true;
}

bool musicstream::playing()
{
    if(!valid()) return false;
    ALint value;
    alGetSourcei(source, AL_SOURCE_STATE, &value);
    if(value != AL_PLAYING) return false;
    return true;
}

ALenum musicstream::play()
{
    if(playing()) return AL_NO_ERROR;
    SOUNDERROR();
    alSourcePlay(source);
    SOUNDERRORTRACK(clear(); return err);
    return AL_NO_ERROR;
}

ALenum musicstream::pause()
{
    if(playing()) return AL_NO_ERROR;
    SOUNDERROR();
    alSourcePause(source);
    SOUNDERRORTRACK(clear(); return err);
    return AL_NO_ERROR;
}

ALenum musicstream::stop()
{
    if(playing()) return AL_NO_ERROR;
    SOUNDERROR();
    alSourceStop(source);
    SOUNDERRORTRACK(clear(); return err);
    return AL_NO_ERROR;
}

ALenum musicstream::push(const char *n, soundfile *s)
{
    SOUNDCHECK(setup(n, s), , return err);
    SOUNDCHECK(update(), , return err);
    SOUNDCHECK(play(), , return err);
    return AL_NO_ERROR;
}

// how far into the track playback is, in millis: what has been read from the file, less what is queued but not played yet
int musicstream::millis()
{
    soundfile *data = stream.data;
    if(!playing() || !data || !data->sndfile || data->info.samplerate <= 0) return -1;
    ALint offset = 0;
    alGetSourcei(source, AL_SAMPLE_OFFSET, &offset);
    if(alGetError() != AL_NO_ERROR) return -1;
    sf_count_t pos = stream.readframes + offset - stream.queuedframes; // the music thread may be reading the file
    if(data->info.frames > 0)
    {
        pos %= data->info.frames;
        if(pos < 0) pos += data->info.frames;
    }
    return int(pos*1000/data->info.samplerate);
}

// how long the track is, in millis, or -1 if that isn't known
int musicstream::length()
{
    soundfile *data = stream.data;
    if(!data || !data->sndfile || data->info.samplerate <= 0 || data->info.frames <= 0) return -1;
    return int(data->info.frames*1000/data->info.samplerate);
}

int musicmillis(const char *name)
{
    int result = -1;
    SDL_LockMutex(music_mutex);
    if(music && music->name && (!name || !*name || !strcmp(music->name, name))) result = music->millis();
    SDL_UnlockMutex(music_mutex);
    return result;
}
ICOMMAND(0, musicmillis, "s", (char *s), intret(musicmillis(s)));

ICOMMAND(0, mapsoundinfo, "i", (int *index), {
    if(*index < 0) intret(mapsounds.length());
    else if(*index < mapsounds.length()) result(mapsounds[*index].name);
});

void getsounds(bool mapsnd, int idx, int prop)
{
    vector<soundslot> &soundset = mapsnd ? mapsounds : gamesounds.vec();
    if(idx < 0) intret(soundset.length());
    else if(soundset.inrange(idx))
    {
        if(prop < 0) intret(8);
        else switch(prop)
        {
            case 0: result(soundset[idx].name); break;
            case 1: floatret(soundset[idx].gain); break;
            case 2: floatret(soundset[idx].pitch); break;
            case 3: floatret(soundset[idx].rolloff); break;
            case 4: floatret(soundset[idx].refdist); break;
            case 5: floatret(soundset[idx].maxdist); break;
            case 6: intret(soundset[idx].variants); break;
            case 7: intret(soundset[idx].streamed ? 1 : 0); break;
            default: break;
        }
    }
}
ICOMMAND(0, getsound, "ibb", (int *n, int *v, int *p), getsounds(*n!=0, *v, *p));

void getcursounds(int idx, int prop, int buf)
{
    if(idx < 0) intret(soundsources.length());
    else if(soundsources.inrange(idx))
    {
        soundsource &s = soundsources[idx];
        if(prop < 0) intret(22);
        else switch(prop)
        {
            case 0: intret(s.index); break;
            case 1: intret(s.flags); break;
            case 2: intret(s.material); break;
            case 3: intret(s.millis); break;
            case 4: intret(s.ends); break;
            case 5: intret(s.slotnum); break;
            case 6: floatret(s.gain); break;
            case 7: floatret(s.curgain); break;
            case 8: floatret(s.pitch); break;
            case 9: floatret(s.curpitch); break;
            case 10: floatret(s.rolloff); break;
            case 11: floatret(s.refdist); break;
            case 12: floatret(s.maxdist); break;
            case 13: defformatstring(pos, "%.f %.f %.f", s.pos.x, s.pos.y, s.pos.z); result(pos); break;
            case 14: defformatstring(vel, "%.f %.f %.f", s.vel.x, s.vel.y, s.vel.z); result(vel); break;
            case 15:
            {
                if(!s.buffer.inrange(buf))
                {
                    intret(s.buffer.length());
                    break;
                }
                intret(s.buffer[buf]);
                break;
            }
            case 16: intret(s.valid() ? 1 : 0); break;
            case 17: intret(s.playing() ? 1 : 0); break;
            case 18: intret(s.active() ? 1 : 0); break;
            case 19: intret(client::getcn(s.owner)); break;
            case 20: intret(s.owner == camera1 ? 1 : 0); break;
            case 21: intret(s.stream ? 1 : 0); break;
            default: break;
        }
    }
}
ICOMMAND(0, getcursound, "bbb", (int *n, int *p, int *b), getcursounds(*n, *p, *b));

void getmusics(int prop)
{
    if(prop < 0)
    {
        intret(10);
        return;
    }
    SDL_LockMutex(music_mutex);
    if(music) switch(prop)
    {
        case 0: result(music->name); break;
        case 1: result(music->artist); break;
        case 2: result(music->title); break;
        case 3: result(music->album); break;
        case 4: intret(music->stream.looping ? 1 : 0); break;
        case 5: floatret(music->gain); break;
        case 6: intret(music->valid() ? 1 : 0); break;
        case 7: intret(music->active() ? 1 : 0); break;
        case 8: intret(music->playing() ? 1 : 0); break;
        case 9: intret(music->length()); break;
        default: break;
    }
    SDL_UnlockMutex(music_mutex);
}
ICOMMAND(0, getmusic, "b", (int *p), getmusics(*p));

static void initsoundenv() { initprops(newsoundenv->props, soundenvprops, SOUNDENV_PROPS); }

static int findsoundenv(const char *name)
{
    loopv(soundenvs) if(!strcmp(soundenvs[i]->name, name))
        return i;

    return -1;
}

static int makesoundenv(const char *name, bool noinit)
{
    int index = findsoundenv(name);

    if(index < 0)
    {
        newsoundenv = Sharedptr<soundenv>::make();
        newsoundenv->name = newstring(name);

        index = soundenvs.length();
        soundenvs.add(newsoundenv);
    }
    else newsoundenv = soundenvs[index];

    if(!noinit) initsoundenv();

    return index;
}

static void defsoundenv(const char *name, uint *code, bool noinit)
{
    int index = makesoundenv(name, noinit);

    execute(code);

    newsoundenv->updatezoneparams(index);
}
ICOMMAND(IDF_SAFE, defsoundenv, "seiN", (char *name, uint *code, int *noinit, int *numargs),
    defsoundenv(name, code, *numargs > 2 && *noinit));

static void dupsoundenv(const char *name, const char *srcname)
{
    int srcindex = findsoundenv(srcname);
    if(srcindex < 0) return;

    int newindex = makesoundenv(name, false);
    Sharedptr<soundenv> srcenv = soundenvs[srcindex],
                        newenv = soundenvs[newindex];

    vector<uchar> props;
    packprops(props, srcenv.get()->props, SOUNDENV_PROPS);
    unpackprops(props, newenv.get()->props, SOUNDENV_PROPS);
}
ICOMMAND(IDF_SAFE, dupsoundenv, "ss", (char *name, char *srcname), dupsoundenv(name, srcname));

// zones hold the environment their entity named, so they look again once entities follow their environment to a new place
static void remapsoundenvs(const vector<int> &remap)
{
    remapentslots(ET_SOUNDENV, remap);
    loopv(envzones) if(envzones[i].ent) envzones[i].refreshfroment();
}

static void remsoundenv(char *name)
{
    intret(0);
    int index = findsoundenv(name);
    if(index < 0 || noslotedit() || !entslotfree(ET_SOUNDENV, "sound environment", index)) return;
    static vector<int> remap;
    remap.setsize(0);
    loopv(soundenvs) remap.add(i == index ? -1 : (i > index ? i-1 : i));
    soundenvs.remove(index);
    remapsoundenvs(remap);
    intret(1);
}
COMMAND(0, remsoundenv, "s");

static void clearsoundenvs()
{
    intret(0);
    if(noslotedit() || !entslotfree(ET_SOUNDENV, "sound environment")) return;
    soundenvs.shrink(0);
    intret(1);
}
COMMAND(0, clearsoundenvs, "");

// removes the sound environments from to to that nothing uses, all of them without a range
static void soundenvcull(int *from, int *to, int *numargs)
{
    if(noslotedit()) return;
    static vector<int> remap;
    int held = 0, removed = cullentslots(ET_SOUNDENV, *numargs > 0 ? *from : 0, *numargs > 1 ? *to : -1, remap, held);
    if(removed)
    {
        loopvrev(soundenvs) if(remap[i] < 0) soundenvs.remove(i);
        remapsoundenvs(remap);
    }
    cullentslotsmsg("sound environment", removed, held);
}
COMMAND(0, soundenvcull, "iiN");

ICOMMAND(0, renamesoundenv, "ss", (char *oldname, char *newname),
{
    bool result = false;
    int index = findsoundenv(oldname);

    if(index >=0 && findsoundenv(newname) < 0)
    {
        Sharedptr<soundenv> env = soundenvs[index];
        DELETEA(env->name);
        env->name = newstring(newname);
        result = true;
    }

    intret(result);
});

template<class T>
static void setsoundenvprop(const char *name, const T &val)
{
    if(!newsoundenv)
    {
        conoutf(colourred, "Error: cannot assign property %s, not loading soundenvs", name);
        return;
    }

    property *p = findprop(name, newsoundenv->props, SOUNDENV_PROPS);

    if(!p)
    {
        conoutf(colourred, "Error: %s, soundenv property %s not found", newsoundenv->getname(), name);
        return;
    }

    p->set(val);
}

ICOMMAND(IDF_SAFE, soundenvpropi, "si", (char *name, int *ival),
    setsoundenvprop(name, *ival));
ICOMMAND(IDF_SAFE, soundenvpropf, "sf", (char *name, float *fval),
    setsoundenvprop(name, *fval));

ICOMMAND(0, getsoundenvprop, "ss", (char *envname, char *propname),
{
    int index = findsoundenv(envname);
    if(index >= 0)
    {
        property *p = findprop(propname, soundenvs[index]->props, SOUNDENV_PROPS);
        if(p) p->commandret();
    }
});

ICOMMAND(0, getsoundenvpropmin, "ss", (char *envname, char *propname),
{
    int index = findsoundenv(envname);
    if(index >= 0)
    {
        property *p = findprop(propname, soundenvs[index]->props, SOUNDENV_PROPS);
        if(p) p->commandretmin();
    }
});

ICOMMAND(0, getsoundenvpropmax, "ss", (char *envname, char *propname),
{
    int index = findsoundenv(envname);
    if(index >= 0)
    {
        property *p = findprop(propname, soundenvs[index]->props, SOUNDENV_PROPS);
        if(p) p->commandretmax();
    }
});

ICOMMAND(0, getsoundenvpropdef, "ss", (char *envname, char *propname),
{
    int index = findsoundenv(envname);
    if(index >= 0)
    {
        property *p = findprop(propname, soundenvs[index]->props, SOUNDENV_PROPS);
        if(p) p->commandretdefault();
    }
});

static void dumpsoundenv(soundenv &env, stream *s)
{
    s->printf("defsoundenv %s [\n", escapestring(env.name));

    loopi(SOUNDENV_PROPS)
    {
        property &prop = env.props[i];
        switch(prop.type)
        {
            case PROP_INT:
                s->printf("    soundenvpropi %s %d\n", prop.def->name, prop.get<int>());
                break;

            case PROP_FLOAT:
                s->printf("    soundenvpropf %s %f\n", prop.def->name, prop.get<float>());
                break;
        }
    }

    s->printf("]\n");
}

void dumpsoundenvs(stream *s) { loopv(soundenvs) dumpsoundenv(*soundenvs[i], s); }

ICOMMAND(0, soundenvinfo, "i", (int *index), {
    if(*index < 0) intret(soundenvs.length());
    else if(*index < soundenvs.length()) result(soundenvs[*index]->name);
});

#ifdef WIN32

#include <wchar.h>

#else

#include <unistd.h>

#if _POSIX_SHARED_MEMORY_OBJECTS > 0
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <wchar.h>
#endif

#endif

#if defined(WIN32) || _POSIX_SHARED_MEMORY_OBJECTS > 0
struct MumbleInfo
{
    int version, timestamp;
    vec pos, front, top;
    wchar_t name[256];
};
#endif

#ifdef WIN32
static HANDLE mumblelink = NULL;
static MumbleInfo *mumbleinfo = NULL;
#define VALID_MUMBLELINK (mumblelink && mumbleinfo)
#elif _POSIX_SHARED_MEMORY_OBJECTS > 0
static int mumblelink = -1;
static MumbleInfo *mumbleinfo = (MumbleInfo *)-1;
#define VALID_MUMBLELINK (mumblelink >= 0 && mumbleinfo != (MumbleInfo *)-1)
#endif

#ifdef VALID_MUMBLELINK
VARF(IDF_PERSIST, mumble, 0, 1, 1, { if(mumble) initmumble(); else closemumble(); });
#else
VARF(IDF_PERSIST, mumble, 0, 0, 1, { if(mumble) initmumble(); else closemumble(); });
#endif

void initmumble()
{
    if(!mumble) return;
#ifdef VALID_MUMBLELINK
    if(VALID_MUMBLELINK) return;

    #ifdef WIN32
        mumblelink = OpenFileMapping(FILE_MAP_ALL_ACCESS, FALSE, "MumbleLink");
        if(mumblelink)
        {
            mumbleinfo = (MumbleInfo *)MapViewOfFile(mumblelink, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(MumbleInfo));
            if(mumbleinfo) wcsncpy(mumbleinfo->name, (const wchar_t *)versionuname, 256);
        }
    #elif _POSIX_SHARED_MEMORY_OBJECTS > 0
        defformatstring(shmname, "/MumbleLink.%d", getuid());
        mumblelink = shm_open(shmname, O_RDWR, 0);
        if(mumblelink >= 0)
        {
            mumbleinfo = (MumbleInfo *)mmap(NULL, sizeof(MumbleInfo), PROT_READ|PROT_WRITE, MAP_SHARED, mumblelink, 0);
            if(mumbleinfo != (MumbleInfo *)-1) wcsncpy(mumbleinfo->name, (const wchar_t *)versionuname, 256);
        }
    #endif
    if(!VALID_MUMBLELINK) closemumble();
#else
    conoutf(colourred, "Mumble positional audio is not available on this platform.");
#endif
}

void closemumble()
{
#ifdef WIN32
    if(mumbleinfo) { UnmapViewOfFile(mumbleinfo); mumbleinfo = NULL; }
    if(mumblelink) { CloseHandle(mumblelink); mumblelink = NULL; }
#elif _POSIX_SHARED_MEMORY_OBJECTS > 0
    if(mumbleinfo != (MumbleInfo *)-1) { munmap(mumbleinfo, sizeof(MumbleInfo)); mumbleinfo = (MumbleInfo *)-1; }
    if(mumblelink >= 0) { close(mumblelink); mumblelink = -1; }
#endif
}

static inline vec mumblevec(const vec &v, bool pos = false)
{
    // change from X left, Z up, Y forward to X right, Y up, Z forward
    // 8 cube units = 1 meter
    vec m(-v.x, v.z, v.y);
    if(pos) m.div(8);
    return m;
}

void updatemumble()
{
#ifdef VALID_MUMBLELINK
    if(!VALID_MUMBLELINK) return;

    static int timestamp = 0;

    mumbleinfo->version = 1;
    mumbleinfo->timestamp = ++timestamp;

    mumbleinfo->pos = mumblevec(camera1->o, true);
    mumbleinfo->front = mumblevec(vec(RAD*camera1->yaw, RAD*camera1->pitch));
    mumbleinfo->top = mumblevec(vec(RAD*camera1->yaw, RAD*(camera1->pitch+90)));
#endif
}
