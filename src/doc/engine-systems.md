# Red Eclipse Engine Systems Reference

This document provides detailed technical information about Red Eclipse's engine systems and APIs.

## Variables and Commands System

### Variable Definitions (`src/shared/command.h`)
```cpp
VAR/FVAR/SVAR(flags, name, min, def, max)        // Integer/Float/String variables
VARF/FVARF/SVARF(flags, name, min, def, max, body) // Variables with callbacks
COMMAND/ICOMMAND(flags, name, args, code)        // Basic/Inline commands

// Common flags
IDF_PERSIST    // Save to config file
IDF_READONLY   // Cannot be modified at runtime
IDF_CLIENT     // Client-side variable
IDF_SERVER     // Server-side variable
IDF_GAMEMOD    // Game modification variable
IDF_MAP        // Map-specific variable
IDF_HEX        // Display as hexadecimal

// Examples
VARF(IDF_PERSIST, playerhealth, 1, 100, 1000, setplayerhealth(playerhealth));
FVAR(IDF_PERSIST, footstepsoundmin, 0, 0, FVAR_MAX);
SVAR(IDF_PERSIST, textfontdef, "titillium/clear");
```

Variables and commands share one namespace, which includes the names macros build, such as the UI property commands (`ui` + object + property, so `UIARGTK(Text, text, scale, ...)` makes `uitextscale`) and `CLCOMMAND(name, ...)` making `getclient<name>`. Registering a name twice is a fatal error at startup, naming it, so a new command or variable must not take a name another already has in the same binary (a client and a dedicated server build are checked separately, so `#ifdef STANDALONE` pairs are fine). Setting a variable by name from C++ (`setvar`, `setfvar`, `setsvar`) prints an error when no variable of that type has the name; to set one of the engine's own globals, assign it directly.

### Weapon Definition Patterns (`src/game/weapdef.h`, `src/game/weapons.h`)
```cpp
// Macros are defined in weapdef.h, the weapon variables themselves in weapons.h
// WPVAR: one value per weapon (claw, pistol, sword, shotgun, smg, flamer, plasma, zapper,
//        rifle, corroder, trident, grenade, mine, rocket, minigun, jetsaw, eclipse, melee)
WPVAR(IDF_GAMEMOD, 0, ammoclip, 1, VAR_MAX,
    1, 10, 1, 8, 40, 100, 30, 48, 6, 200, 1, 2, 2, 1, 500, 5, 99, 1
);
// WPVARM: two rows (primary, secondary fire)
// WPVARK: four rows (primary, secondary, then flak primary, flak secondary as flak<name>), e.g. damage

// Access weapon stats with the accessor macros rather than the raw weap_stat_ arrays
int clip = W(weap, ammoclip);                // single value
int damage = W2(weap, damage, secondary);    // primary/secondary value
int dmg = WF(WK(flags), weap, damage, WS(flags)); // primary/secondary, or flak when HIT_FLAK is set
```

### Game Variables (`src/game/vars.h`)
```cpp
// Game modification variables using GVAR/GFVAR macros
GVAR(IDF_GAMEMOD, 0, itemspawnstyle, 0, 0, 3);
GFVAR(IDF_GAMEMOD, 0, movespeed, FVAR_NONZERO, 1.0f, FVAR_MAX);
GSVAR(0, PRIV_MODERATOR, janitorvanities, "");
```

### Enums and Entities
```cpp
// CubeScript-accessible enums using ENUM_DLN macro (weapons are in src/game/weapons.h)
#define W_ENUM(en, um) en(um, claw, CLAW) en(um, pistol, PISTOL) en(um, sword, SWORD) /* ... */ en(um, maximum, MAX)
ENUM_DLN(W);  // Creates W_CLAW, W_PISTOL, W_SWORD, ... W_MAX, plus W_LIST/W_NAMES lists for CubeScript

// Entity type definitions with full metadata
extern const enttypes enttype[];
// Access: enttype[WEAPON].name, enttype[WEAPON].attrs[0]

// Entity/physics patterns
gameent *d = game::getclient(clientnum);
if(d && d->isalive()) physics::move(d, 10, true); // physent, move resolution, local
```

## Network Protocol System

### Basic Network Communication
```cpp
// Always validate network input, use bounds checking
packetbuf p(MAXTRANS, ENET_PACKET_FLAG_RELIABLE);
putint(p, N_SERVMSG);
sendstring(text, p);
sendpacket(ci->clientnum, 1, p.finalize()); // client, channel, packet

// Network message handling
void parsemessages(int cn, gameent *d, ucharbuf &p)
{
    while(p.remaining())
    {
        int type = getint(p);
        switch(type)
        {
            case N_SERVMSG:
            {
                string text;
                getstring(text, p);
                // Handle server message
                break;
            }
        }
    }
}
```

## Map Variant Variables (MPV)

A map is played in one of two map variants, Default (`MPV_DEFAULT`) and Alternate (`MPV_ALTERNATE`), which the server picks for each match. A variant variable is a map setting with a value for each: declare it once with `MPVDECL` (or `MPVGDECL` for game variables), which makes `name` and `name##alt` with the same limits and flags them `IDF_VARIANT` and `IDF_VARIANTALT`, so the engine can find every pair without a list.

```cpp
// any variable macro taking (flags, name, ...) works
MPVDECL(FVAR, IDF_MAP, hazecolourmix, 0, 0.5f, 1);
MPVDECL(CVAR, IDF_MAP, hazecolour, 0);
// a change callback gets its ident, so checkmapvariant(id) says whether it is the active variant's
MPVDECL(SVARF, IDF_MAP, skybox, "", { if(**id->storage.s && checkmapvariant(id)) loadsky(*id->storage.s, sky); });
MPVGDECL(GFVAR, IDF_MAP, 0, waterbuoyancy, FVAR_MIN, 50.f, FVAR_MAX);

// MPV(name) is the active variant's value; GETMPV makes a getter of it
GETMPV(hazecolourmix, float);
float speed = MPV(windspeed);
```

- `variantsibling(id)` returns the other ident of a pair.
- When a map loads, any `alt` value the file doesn't store is given the map's Default value, so a newly added variant variable starts out the same in both variants on existing maps.
- `copyvariantvars <reverse> [fill]` copies every pair one way, or with `fill` only into values still at their default.
- A description set with `setdesc` on the Default name is shared with the Alternate one, as is `listcomplete`.
- The server reads game variables for its own variant (`servermapvariant`), not the client's. Settings operators set (`IDF_GAMEMOD`) are never variant variables.

## Namespace Organization Patterns

### HUD System (`src/game/hud.cpp`)
```cpp
namespace hud
{
    FVAR(IDF_PERSIST, visorfxnarrow, 0, 1, 2);
    
    void drawpointer(int w, int h, int s, int index, float x, float y, float blend)
    {
        // HUD rendering logic
    }
    
    void drawindicator(int weap, int x, int y, float s, bool secondary, float blend)
    {
        // Indicator drawing
    }
}
```

### Entity Management (`src/game/entities.cpp`)
```cpp
namespace entities
{
    DEFUIVARS(entityitem, SURFACE_WORLD, -1.f, 0.f, 1.f, 4.f, 512.f, 0.f, 0.f);
    FVAR(IDF_PERSIST, entitymaxdist, 0, 1024, FVAR_MAX);
    VAR(IDF_PERSIST, entityicons, 0, 1, 1);
    
    void renderentities()
    {
        // Entity rendering logic
    }
}
```

### Game State Management (`src/game/game.cpp`)
```cpp
namespace game
{
    ICOMMAND(0, needname, "b", (int *cn), intret(needname(*cn >= 0 ? getclient(*cn) : player1) ? 1 : 0));
    
    bool allowmove(physent *d)
    {
        if(gameent::is(d))
        {
            if((d == player1 && tvmode()) || d->state == CS_DEAD || d->state >= CS_SPECTATOR || !gs_playing(gamestate))
                return false;
        }
        return true;
    }
}

// Connection handling lives in the client namespace (src/game/client.cpp)
namespace client
{
    void gameconnect(bool _remote)
    {
        remote = _remote;
        if(editmode) toggleedit(true);
        loopi(SURFACE_ALL) UI::hideui(NULL, i);
        game::updatemusic(10, true);
    }
}
```

### AI Behavior (`src/game/ai.cpp`)
```cpp
namespace ai
{
    bool wantsweap(gameent *d, int weap, bool noitems = true)
    {
        if(!isweap(weap) || !m_maxcarry(d->actortype, game::gamemode, game::mutators)) return false;
        // checks item weapons and the actor's loadout against how many weapons it may carry
    }
    
    void think(gameent *d, bool run)
    {
        // AI decision making
    }
}
```

## Blendmap (`src/engine/blend.cpp`)

The blendmap paints each texture's blend layer (`texlayer`, `vlayer`) over its top texture. It is kept per axis in
4-unit slices along that axis, each a sparse quadtree over the other two axes (`R[axis]`, `C[axis]`) with a sample
every 2 units; 0xFF is the top texture and 0 the layer. A face reads the slice just in front of it on its own axis,
chosen by `blendslice` in `octa.h`; the shader's `blendlookup` (`config/glsl/shared.cfg`) applies the same rule, so
keep the two identical.

- Stamps (`paintblendmap`) project the brush from the camera like a projector. Its image lies on the aimed surface, in
  the plane through the aim point with its normal, `blendbrushscale` times 2 units per brush pixel, and every blend
  layer sample the camera can see through it is painted, in its own face's axis, so strokes wrap over bumps, corners
  and walls; only samples more than `blendbrushreach` units behind that plane are left, so paint never falls past a ledge.
  What the camera can see through the brush comes from a small depth render of the world geometry
  (`renderblendstampdepth`), so it matches what is drawn, concave terrain included; without one each line of sight is cast.
- Parallel surfaces that read the same slice share paint: same-facing surfaces less than 4 units apart, or a floor and
  a ceiling less than 8 units apart.
- Paint no face reads is pruned on save and by `pruneblendmap`, both only with no other players (they would keep it);
  samples just past a face's edge, diagonals included, are filled from it so filtering doesn't fade the edge, and where a
  slope carries on into the next slice they take the slope's value there, so a slope's slices meet without banding.
- The GPU copy is a sparse hierarchy per axis (a root over 4096-unit regions, then chunk, page and slice tables) in
  one index texture plus a tile atlas, made only where paint is, so it grows with the paint rather than the map. Pages
  with identical tiles share one, reference counted. It is updated by `updateblendtextures` for a box; blended faces
  pass their orientation in the vertex texcoord's z.
- Maps before version 57 have a top-down blendmap, converted at load by `convertblendmap`.
- Paint travels with geometry as a blend region (`copyblendregion`/`pasteblendregion`): the slices around a box, moved
  through a `BlendXform` (translate, flip, quarter turn). Cube undo records, the clipboard and prefabs (version 1)
  carry one, and stamps and selection edits record paint-only undo records (an empty block plus a region). A paste at
  another grid size scales its cubes, which slices can't follow, so each face sample in the pasted box instead takes
  the value the copy read at the matching point.
- Other clients get a stamp as the samples it changed (`BlendDelta`, `N_EDITPAINT`, `applyblenddelta`), since brushes
  are local and can be added or rotated, and so two players painting nearby keep each other's strokes; other blendmap
  edits are `N_EDITBLEND` (`BLENDEDIT_ARGS` ints, `mpeditblend`).

## World Colours (`src/engine/rendergl.cpp`)

World colours are the colours the world is drawn with, resolved once a frame by `updateworldcols` and read with
`getworldcol(slot)`. The slots are `WORLDCOL_S_*` (`src/shared/ents.h`): the 15 sky, fog and light colours, 16 palette
colours that start white, then each of the 14 material colours for materials 1 to 4. Palette 3 indexes the same list,
so textures, lights, models, decals and particles can take any world colour, and script reads them with `getworldcol`.

- A slot's base is its map var, read raw through its getter (`getfogcolour`, `getwatercolourbase` and so on). The
  material getters (`getwatercolour(mat)` and the rest) return the resolved world colour, and a volfog colour left black
  falls back to the fog's.
- Darkness (`game::darkness`) is applied when a colour is read, for the pass drawing it (`worldcoldark` picks env, sun
  or none; ambient, sky light and atmo light are dimmed through their scales). Never darken a base or a stored world colour.
- Worldcol entities (`ET_WORLDCOL`: type, flags, value, select, modes, muts, variant) then change them: copies first,
  then the other blends, each in entity order, so a colour is set and then adjusted.
  Each combines its linked lights (`getlightfx` with `mapcheck`, so lightfx glow and triggers apply, and a light counts
  wherever the map has it, in dark modes and at any map effects level) into one colour, each weighted by how far pulse
  and flicker have shrunk it: summed for add and subtract, otherwise averaged with the strength scaled by the least
  shrunk light. It blends that in once by its type (`worldcolmix`) at its strength, `value` percent with 0 as full. Lights read palette 3 against the base colours
  during this, so no light sees an entity's result. A lit light that reads palette 3 still draws with the resolved
  colour, so one reading a slot its own entity changes shows the new colour while the entity mixed in the old one.
- Flags (`WORLDCOL_F_*`) bits 0-14 pick world colours, bit 15 the palettes named in select bits 0-15, and bits 16-29 the
  material colours for the materials named in select bits 16-19 (`WORLDCOL_SEL_*`). Bits 30-31 are free.
- A light with `L_COLOURONLY` only supplies its colour to worldcol entities: it lights nothing, casts no shadow and has
  no flare. Without the flag a linked light lights the world as well.
- Envmaps, the minimap and the deferred light shaders are made from world colours when a map loads, so `updateworldcols`
  runs before them in `load_world` and `allchanged`. Envmaps and the minimap keep the colours they were made with, and
  as triggers aren't known yet then, a worldcol whose lights a trigger switches is baked as untriggered.
- A change of the sunlight world colour clears the radiance hints and shadow cache, and the deferred light shaders when
  the sun turns on or off, as the `sunlight` var does. An animated sun therefore redoes these every frame.
- Decals batch by their palette and index rather than its colour, since the batch draws with its first decal's palette.
- Maps before version 61 kept the palettes in flags bits 15-30; `load_world` moves them to select as it reads the entities.

## Redirects (`src/shared/stream.cpp`)

A redirect names what to read in place of a file that has been removed, so maps, models and configs that still name
it keep working. It only fills in for a missing file, so it can never hide a copy someone actually has, and it builds
the replacement by plain text substitution rather than CubeScript, so a file lookup never runs script.

```cubescript
fileredirect "textures/old/*" "textures/new/$1"         // a renamed directory
fileredirect "sounds/gone*.ogg" "sounds/placeholder.ogg" // many removed files to one
fileredirect "<comp*>oldui *" "<comp$1>newui $2"         // a composite whose UI was removed
fileredirect "textures/gone.png" "<comp>placeholder"     // a texture file to a composite
fileredirect "textures/red.png" "textures/grey.png" 0xC04040 // a desaturated stand-in, tinted on map slots
fileredirect "textures/red_s.png" ""                       // a slot texture with no stand-in, dropped from the slot
```

- Redirects are defined in `config/redirect.cfg`, run by `setlocations` on the client and the server right after the
  package directories are added, before any other config, so every load sees them. The commands are not `IDF_SAFE`,
  so map script can't add or clear them.
- A redirect only applies to reads (`r`, `rb`, and `e` for `findfile`), and only once the file can't be found in the
  home directory, our own packages, the package directories or a zip. A copy that still exists always wins. Writes and
  directory listings (`listfiles`) never see redirects. Images, sounds and music try several names for one file (with
  each extension, in each sound folder), so when there are redirects they look for the original under all of them
  before taking a redirect for any (`redirectpasses`, `startredirectpass`, the second pass only following redirects);
  models load their textures as they go, so they don't, and a redirect for an earlier model file can win over a later
  one that's there.
- The removed path is a `cubepattern`: `*`, `?`, and `|` between alternatives, matched case-sensitively, with `\` read
  as `/`. Each wildcard is a capture, numbered from the left within the alternative that matched, and each `*` takes
  as little as it can. Paths are matched after `path` tidies them, so `a/b/../c.png` matches a redirect for
  `a/c.png`. The replacement fills in `$1` to `$9` as plain text, and `$$` is a `$`; a `$` for a capture every
  alternative doesn't have, or any other `$`, is rejected when the redirect is defined.
- Exact removed paths are checked before patterns, then patterns in the order they were defined; the first match
  wins. Defining the same removed path again replaces its replacement.
- An empty replacement drops the removed path: nothing is read in its place, and `fileredirectmissing` doesn't list
  it. A map slot loses the texture when the map loads, and moves to the shader without it, named by taking that part
  out of its shader's name: a specular map turns `specmap` into `spec` (keeping uniform specular at the slot's
  `specscale`), a height map takes out `parallax`, a normal map `bump` and `parallax` (and takes the height map with
  it, as the height is kept in the normal's alpha), a glow map `pulseglow` or `glow`, and an alpha mask `alpha`, and a
  shader left with no other part, such as `glowworld` without its glow, becomes `stdworld` (or `stddecal`). When no
  shader has the new name, the texture is still dropped and the shader kept, with a warning. A diffuse texture is the
  slot itself, so a drop that matches one is ignored with a warning. Saving the map saves the slot without the texture
  and with its new shader.
- A replacement that doesn't exist either is redirected again, up to `REDIRECT_DEPTH` (8) steps; a chain longer than
  that is reported once as a loop.
- Composites aren't files. A composite request matches its whole `<comp...>name args` string, and is redirected when
  its UI isn't defined (`UI::composite`). A texture file that can't be loaded is redirected to a composite when its
  redirects lead to one (`textureredirect`); only the file name is matched, so commands in front of it are dropped.
- What a map loads is ported when it loads (`portmap` in `worldio.cpp`, after the map config and materials run):
  anything that's gone but redirected takes its replacement's name, so saving the map saves the replacement and a
  resaved map no longer needs the redirect. Each is found the way its loader probes for it (`redirectprobe`), and is
  left alone if any probe finds the original, so a broad pattern can't port something that's still there:
  - slot textures (world, decal and material) and the map variables naming a texture (`cloudlayer`, `envlayer`, the
    cylinder layers, `hazetex`), with `loadsurface`'s extensions; commands in front of the file name are kept unless
    the replacement is a composite, and composite slot textures aren't ported, as whether their UI is gone is only
    known when they're built;
  - sky boxes (`skybox`, `cloudbox`), from the first side's replacement: the plain base name when every side is there
    under it, otherwise that replacement with its side name as the `*` wildcard `loadsky` takes;
  - map models, from the files each model type loads first (`md2.cfg` through `iqm.cfg`, then `tris.*`), so a folder
    needs a `name/*` redirect whose replacement ends with the same file;
  - map sounds and `mapmusic`, from each sound or music folder with each sound extension, saved without the
    replacement's extension; every variant of a map sound has to be there under the new name, or it isn't ported.
- The optional colour (`0xRRGGBB`, default white) is for desaturated stand-ins: when a slot's diffuse texture is
  ported, every variant of the slot has its colour multiplied by it, so it's saved as `texcolour` and in the variants.
  The colours along a chain of redirects multiply. Other texture types, and anything that isn't a slot, ignore it.
- What a path matched (or that nothing did) is cached per step and cleared whenever a redirect is defined or cleared.
  Whether the original exists is checked on every request, so a file that comes back takes over at once.
- `fileredirectverbose` (default 1) logs each removed path the first time it's redirected.
- `fileredirectmissing` (default 0) logs `Missing with no redirect: name` once for each piece of content that can't be
  found and has no redirect, even where loading is otherwise quiet, to list what needs one. It covers texture files,
  composites, sound samples (named without an extension, which a redirect can match as is), and models that are
  required (map models, collide models and what a match asks for) whose folder is gone; a model folder needs a
  `name/*` redirect. Content that exists but fails to load isn't listed, and neither are optional probes, such as the
  texture an `.md5mesh` names for each mesh, which is the exporter's own path and which the model's config replaces.
- `fileredirectlist` returns the redirects as a list of removed path, replacement and colour triples, `fileredirectmatch path`
  returns the replacement one step from `path` whether or not it exists, and `fileredirectclear` removes them all.
- The table and its cache are main-thread state, like `findfile`'s result buffer.

## Image Colours (`src/engine/imagecolour.cpp`)

The average colour of each shipped image, for showing in its place while it loads.

```
imagecolour "philipk/pk02/example.png" 0x6B5A48 0x1C2D3E4F     // colour and the file's CRC-32
imagecolour "misc/example/leaf.png" 0x4A6B2F 0x5F6E7D8C 97     // with the average alpha, for an image with transparency
```

- Each content pack in `data/` lists its own images in `colours.cfg`, and `config/colours.cfg` runs them all on the
  client. A new pack with images needs a line there.
- `maps/` must never have a list. `maps/colours.cfg` is also the script of a map named `colours`, which anyone can install in
  their home folder, and would be run at startup outside the Sandbox. Its images are only pictures of the maps.
- The stored values are averaged, as mipmaps do, so the colour is what the image looks like from far away. Transparent
  pixels count for less.
- `findimagecolour` (C++ and command) takes a name as `textureload` does: extensions are optional, redirects are followed,
  and commands in front that change colours (`<grey>`, `<mad>`, `<mix>`) are run on the colour. Those that move, resize or
  blend images are left out, so a crop has the colour of the whole image.
- Update an image's line in the same commit as the image. One missing from the list, or changed since, still loads as normal.
  `imagecolourcheck [pack]` lists what is out of date, `imagecolourline file` prints and copies one line, and
  `imagecolourwrite [pack]` writes whole lists to `colours/` in the home folder, to copy into the packs.
  `imagecolourwarn 1` prints the line for each image loaded that needs one.
- Sizes aren't listed: `texload::getsize` reads an image's header and works out what its commands make of it.

## Model Detail Levels

A model's config names simpler versions of it, each in a folder of its own, and when to use them by how wide the model is on
screen (`src/engine/modellod.cpp`, `animmodel::bestlod`).

- `mdlloderror lod1` is for most models. Write the line with only the folder, run `modellodwrite <model or folder>`, and copy
  what it writes to `lods/` in the home folder over the originals. It adds how far the version's surface is from the model's, as
  a fraction of the model's width, and a checksum of both meshes. The version is used once that comes to `lodmodelerror` pixels
  or less, and never above 500 pixels wide at the default of 1. One that hasn't been measured isn't used, and says so.
  List them from the most detailed to the simplest, as where two come to the same size the last is used.
- `mdllodpixels lod1 64` gives the width in pixels by hand, and is used even where there is a `mdlloderror`. It's needed where
  the shape says too little, which `modellodwrite` refuses to measure: skins with holes such as leaves, versions that cover over
  10% more or less of the view, and those without a shadow where the model has one. It doesn't notice different shading.
- `modellodcheck` lists what needs measuring again after a mesh changes. Do it in the same commit as the mesh.
- `modellodreport` measures every version and changes nothing, to compare with the sizes written by hand.
- Skinned models are measured at rest, so look at them moving too.

Scenery narrower than `mdlcullpixels` isn't drawn, and dissolves as it gets near. Only what has `MDL_CULL_SIZE` is left out:
never give it to players, enemies, weapons, items, projectiles or objectives, as it would hide them from some players and not
others. A map model's `lodscale` above 100 keeps it for longer and its `no-lod` flag keeps it always. Shadows go by `smcullsize`.

## Memory Management Patterns

### Safe String Operations
```cpp
// Use engine string utilities for safety
string result;
copystring(result, source);                    // Safe string copy
formatstring(result, "format %d", value);      // Safe string formatting
concatstring(result, " suffix");               // Safe concatenation

// Buffer management
bigstring longtext;
formatstring(longtext, "long format string %s %d", str, num);
```

### Container Usage
```cpp
// Engine containers (NOT std::)
vector<gameent*> players;
hashtable<const char*, int> lookup;
string filename;

// Preferred iteration patterns
loopi(players.length()) { /* use players[i] */ }
loopv(players) { /* use players[i] */ }
loopirev(players.length()) { /* reverse iteration */ }
```

## Common Development Patterns

### Validation and Error Checking
```cpp
// Always validate inputs
bool checkweapon(int w)
{
    return isweap(w) && w >= 0 && w < W_MAX;
}

// Bounds checking with clamp
int health = clamp(newhealth, 1, maxhealth);
float speed = clamp(movespeed, 0.1f, 10.0f);

// Network input validation
void processmessage(ucharbuf &p)
{
    int msgtype = getint(p);
    if(msgtype < 0 || msgtype >= N_MAX) return; // Invalid message type
    
    string text;
    getstring(text, p);                         // Bounded string read (size taken from the buffer)
}
```

### Performance Optimization
```cpp
// Prefer stack allocation
void renderframe()
{
    static vector<entity*> visible;
    visible.setsize(0);
    
    // Use static buffers to avoid allocation
    static string tempbuf;
    formatstring(tempbuf, "temp %d", framecount);
}

// Efficient loops
loopv(entities)
{
    entity &e = entities[i];
    if(!e.visible) continue;
    render(e);
}
```
