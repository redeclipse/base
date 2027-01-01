# Red Eclipse Shader System Reference

This document provides comprehensive information about Red Eclipse's shader system, including shader types, CubeScript integration, and C++ usage patterns.

## Shader Type System

Red Eclipse uses a bitfield system for shader types, defined with `SHADER_ENUM` and `ENUM_ALN(SHADER)` in `src/engine/texture.h` (so the `$SHADER_*` values are also available to CubeScript):

### Shader Type Definitions
```cpp
#define SHADER_ENUM(en, um) \
    en(um, Default, DEFAULT, 0) en(um, World, WORLD, 1<<0) en(um, Environment Map, ENVMAP, 1<<1) en(um, Refract, REFRACT, 1<<2) \
    en(um, Option, OPTION, 1<<3) en(um, Dynamic, DYNAMIC, 1<<4) en(um, Triplanar, TRIPLANAR, 1<<5) \
    en(um, Invlaid, INVALID, 1<<6) en(um, Deferred, DEFERRED, 1<<7)
ENUM_ALN(SHADER);

// SHADER_DEFAULT    basic shader without special features
// SHADER_WORLD      world geometry rendering shaders
// SHADER_ENVMAP     environment mapping/reflections
// SHADER_REFRACT    refractive materials (glass, water)
// SHADER_OPTION     optional shader features
// SHADER_DYNAMIC    dynamic/animated shaders (pulse glow)
// SHADER_TRIPLANAR  triplanar texture mapping
// SHADER_INVALID    shader compilation failed
// SHADER_DEFERRED   deferred loading shader
```

### Shader Type Combinations
Types combine with bitwise OR for multi-feature shaders:

```cubescript
// Basic world shader with environment mapping
stype = (| $SHADER_WORLD $SHADER_ENVMAP)

// Dynamic world shader with triplanar mapping
stype = (| $SHADER_WORLD $SHADER_DYNAMIC $SHADER_TRIPLANAR)

// Conditional shader type building
stype = $SHADER_WORLD
if (wtopt "e") [ stype = (| $stype $SHADER_ENVMAP) ]      // Add environment mapping
if (wtopt "G") [ stype = (| $stype $SHADER_DYNAMIC) ]     // Add dynamic features  
if (wtopt "T") [ stype = (| $stype $SHADER_TRIPLANAR) ]   // Add triplanar mapping
if (wtopt "A") [ stype = (| $stype $SHADER_REFRACT) ]     // Add refraction
```

## CubeScript Shader Definition

### Basic Shader Definition Patterns
```cubescript
// Basic shader definition
shader $SHADER_DEFAULT "basicshader" [
    // Vertex shader code
    attribute vec4 vvertex;
    uniform mat4 camprojmatrix;
    void main(void) {
        gl_Position = camprojmatrix * vvertex;
    }
] [
    // Fragment shader code
    uniform vec3 color;
    void main(void) {
        gl_FragColor = vec4(color, 1.0);
    }
]

// Deferred loading shader
defershader $SHADER_WORLD "worldshader" [
    // Vertex shader will be loaded when needed
    @(ginterpvert)
] [
    // Fragment shader will be loaded when needed
    @(ginterpfrag)
]

// Lazy shader (loaded on first use); lazyshader is a CubeScript alias in config/glsl/shared.cfg
// that wraps defershader and shader
lazyshader $SHADER_ENVMAP "envmapshader" [
    @(ginterpvert)
    varying vec3 reflect;
    void main(void) {
        gl_Position = camprojmatrix * vvertex;
        reflect = reflect(normalize(vvertex.xyz), vnormal);
    }
] [
    @(ginterpfrag)
    uniform samplerCube envmap;
    varying vec3 reflect;
    void main(void) {
        gl_FragColor = textureCube(envmap, reflect);
    }
]

// Variant shader with multiple configurations
variantshader $stype "materialshader" $srow [
    @(ginterpvert)
    // Vertex code for material shader
] [
    @(ginterpfrag)
    // Fragment code varies based on srow configuration
]
```

### Shader Utilities and Includes
```cubescript
// Common shader includes
@(ginterpvert)     // Standard vertex interpolation setup
@(ginterpfrag)     // Standard fragment interpolation setup
@(gdepthpackvert)  // Depth packing vertex shader
@(gdepthpackfrag)  // Depth packing fragment shader

// World shader option checking
wtopt = [ >= (strstr $worldtype $arg1) 0 ]  // Check if option exists in worldtype

// Usage examples
if (wtopt "e") [ echo "Environment mapping enabled" ]
if (wtopt "G") [ echo "Glow/dynamic effects enabled" ]
if (wtopt "T") [ echo "Triplanar mapping enabled" ]
```

### Shader Parameter Binding
```cubescript
// Select the shader for the following texture slots and set its parameters
setshader "materialshader"
setshaderparam specscale 0.5 0.5 0.5     // name x y z w
setshaderparam glowcolor 1.0 0.5 0.0
setshaderparam envscale 0.2 0.2 0.2
// setuniformparam and defuniformparam take the same arguments for uniform parameters

// Texture slots: texture <type> <file> [rot xoffset yoffset scale]
// Type 0 or c (diffuse) starts a new slot, other types add layers to it:
// n normal, s specular, g glow, z depth, a alpha, e environment, v displacement, decal
texture 0 "textures/diffuse.png"
texture n "textures/normal.png"
texture s "textures/specular.png"
```

### Compressed Normal Maps
A compressed normal map only has red and green, and its blue samples as 0. Fragment shaders that read one pass what they
sampled through `unpackbump()`, which every fragment shader has. It works out blue from the other two if it's 0, and
returns any other normal map untouched, as those never have a blue of 0: loading raises it to 1. The result is
still in the 0 to 1 range.
```cubescript
vec3 bump = unpackbump(texture2D(normalmap, texcoord0).rgb)*2.0 - 1.0;
```

## C++ Shader Usage

### Basic Shader Operations
```cpp
// Look up (once, cached in a static) and set a shader; extra arguments go to Shader::set()
SETSHADER(materialshader);
SETSHADER(materialshader, slot, vslot);

// Set a shader variant by column and row; extra arguments go to Shader::setvariant()
SETVARIANT(materialshader, col, row);
SETVARIANT(materialshader, col, row, slot, vslot);

// Direct shader binding
Shader *s = lookupshaderbyname("materialshader");
if(s) s->set(slot, vslot);

// Variant binding with row/column selection
slot.shader->setvariant(col, row, slot, vslot);
```

### Shader Parameter Definitions
```cpp
// Global parameters (shared across all shader instances)
GLOBALPARAM(name, vals);              // Vector parameter
GLOBALPARAMF(name, x, y, z, w);      // Float parameter
GLOBALPARAMI(name, x, y, z, w);      // Integer parameter

// Local parameters (per-shader instance)
LOCALPARAM(name, vals);               // Vector parameter
LOCALPARAMF(name, x, y, z, w);       // Float parameter
LOCALPARAMI(name, x, y, z, w);       // Integer parameter

// Example usage
GLOBALPARAMF(lightdir, lightdir.x, lightdir.y, lightdir.z, 0);
LOCALPARAM(diffuse, slot.color);
```

### Shader Type Checking and Conditional Logic
```cpp
// Check shader capabilities
if(shader->type & SHADER_ENVMAP)
{
    // Handle environment mapping
    bindcubemap(envmap);
}

if(shader->type & SHADER_DYNAMIC)
{
    // Handle dynamic features like pulse glow
    GLOBALPARAMF(pulse, pulsetime, pulseamp, 0, 0);
}

if(shader->type & SHADER_TRIPLANAR)
{
    // Setup triplanar mapping parameters
    GLOBALPARAM(triplanarscale, vec3(triplanarscale));
}

if(shader->type & SHADER_REFRACT)
{
    // Setup refraction parameters
    GLOBALPARAMF(refractindex, 1.33f, 0, 0, 0);  // Water refraction index
}
```

### Advanced Shader Management
```cpp
// Shaders are normally created from CubeScript (shader, defershader, variantshader), which call
// newshader() in src/engine/shader.cpp:
Shader *newshader(int type, const char *name, const char *vs, const char *ps, bool mapdef = false, Shader *variant = NULL, int row = 0);

// Look up and check shaders by name
Shader *s = lookupshaderbyname("materialshader"); // NULL if not defined
Shader *u = useshaderbyname("materialshader");    // also forces a deferred shader to load
if(s && s->invalid()) conoutf(colourred, "Shader failed to compile: %s", s->name);
if(s && s->loaded()) s->set();                   // not deferred and not invalid
```

## Model Instance Records

Model shaders don't get a model's transform, colours or other per-instance state as uniforms. Every model draw reads them from an instance record. Draws of the same model that differ only in their records share one `glDrawElementsInstanced` call, so a map with many copies of a prop draws them in a few instanced runs per pass.

### Where a Record Comes From
A record is `mdlrecordtexels` RGBA32UI texels, laid out as `struct mdlrecord` in `src/engine/engine.h`. The `ivec2 mdlrecord` uniform says where the vertex shader finds it:

```cpp
// mdlrecord.y > 0: an instanced run. mdlrecord.x is the texel of a list of where each instance's record starts,
//                  four indices to a texel, read with gl_InstanceID, with a point light shadow side in the top 3 bits
// mdlrecord.y == 0: mdlrecord.x is the texel the record starts at, which every instance of the draw uses
//                  (in a point light's shadow, each instance is one of its sides, from shadowsides)
// mdlrecord.y < 0: the record is in the uvec4 mdlrecordu[mdlrecordtexels] uniform instead,
//                  as models drawn on their own have theirs
GLOBALPARAMI(mdlrecord, list, count > 1 ? 1 : 0);   // a batched run (src/engine/rendermodel.cpp)
GLOBALPARAMV(mdlrecordu, &record, 1);               // a model drawn on its own (src/engine/animmodel.h)
GLOBALPARAMI(mdlrecord, 0, -1);
```

The batched records live in one streamed texture buffer, bound as `usamplerBuffer mdlrecords` on texture unit `TEX_MDLRECORDS`. Each pass stages its records and run lists and uploads them with a single `glBufferSubData`. When the buffer is full it is orphaned and restarted; it grows when one view's records don't fit. Never upload a record into the stream for each draw: writing into the buffer while queued draws read it makes the GPU wait, which is why models drawn on their own use the uniform.

### Record Layout
Each line is one texel. Halves are 16-bit floats; the shader helpers below unpack them.

```cpp
// 0: position (vec3), size (float)
// 1: rotation as a quaternion of four snorm16, wind phase (float), fullbright and wind distance as halves
// 2: wind (vec3), the side the wind can't push it past as snorm 10:10:10
// 3: colour and material brightness, four halves each
// 4: four RGB8 material colours (the fourth spread over the top bytes), rimlight colour as RGB8 with its strength over mdlrimbrightmax
// 5: the streak's RGB8 colour and in its top byte how much of the model is dissolved in 7 bits and whether it materialises, how far it has swept and its strength, its sharpness and glow, then the rimlight's sharpness and glow, as halves
```

The rotation's quaternion and the size together replace a model-to-world matrix. The rimlight and the streak take their strength, sharpness and glow from each instance's record, as first person, third person, other players, items and objectives each have their own. The streak swings the rim light's angle around the camera's right vector, the `streakright` uniform, to sweep a line of light across the model. Every model shader draws both, so neither adds a shader variant or splits a batch.

Models that appear or go away dissolve, with `discard` in the solid pass, rather than turning transparent, which would move them to the transparent pass and take their shadow away. `modelstate`'s `vanish` says how much is missing, from 0 to 1, and the shadow goes at half. Most dissolve in the order of a 4x4 dither. With `materialise` set in the `modelstate`, as for players, items and objectives, they dissolve in patches of noise fixed to the model's rest pose, with an edge that glows in the third material colour, and go back to the dither when the patches get too small on screen. Use `color.a` only for what stays see-through.

### CubeScript Helpers
`config/glsl/model.cfg` builds every model shader from these:

```cubescript
// vertex shader declarations: the record sampler, mdlrecord, mdlrecordu, the view-projection uniform named by
// the argument, and mdlrecordtexel(rec, texel), which reads a texel from the stream or from mdlrecordu
@(mdlrecordvertdefs "camprojmatrix")

// in main(): finds the record (int mdlrec), reads texels 0 and 1 (vec4 mdlorigin, uvec4 mdlparams),
// builds mat3 modelworld from the quaternion and sets gl_Position
@(mdlrecordvert "camprojmatrix")

// after mdlrecordvert: vec3 modelcamera, the camera in the instance's own space (needs the camera uniform)
@(mdlrecordworld)

// unpacking, from mdlrecorddefs (included by mdlrecordvertdefs):
//   mdlrecordhalf(uint) -> vec2, mdlrecordhalf4(uvec2) -> vec4
//   mdlrecordsnorm16(uvec2) -> vec4, mdlrecordsnorm10(uint) -> vec3
//   mdlrecordmaterials(uvec4) -> uvec4 of four RGB8 colours
// and from mdlrecordcolourdefs, for fragment shaders too: mdlrecordcolour(uint) -> vec3
```

Shadow shaders pass `"shadowmatrix"` and RSM shaders `"rsmmatrix"` instead of `"camprojmatrix"`. Wind (`windanim`) reads texel 2 only when the wind distance in texel 1 is above 0.

### One-Pass Shadows
A point light's world geometry and models are drawn into all the sides of its cube shadow it redraws at once, and the sun's world geometry and models into all its cascade splits, not once per side or split. Grass is still drawn per split. Both `smworld` and the shadow model vertex shaders do it through `shadowsidedefs` and `shadowsidevert` in `config/glsl/shared.cfg`. The model shaders first place a vertex in the world with `mdlrecordvert "mat4(1.0)"`, then `shadowsidevert` projects it:

- With `shadowcube.w` above 0 (a point light's origin and 1/radius), it applies the side's view from `cubeshadowviewmatrix` and the projection in `shadowcubeproj`.
- With `shadowcube.w` of -1, `shadowmatrix` projects only the depth the sun's splits share, and `shadowsplits` scales and offsets it across into the split's tile.
- With `shadowcube.w` of 0, it projects by `shadowmatrix`, as spot lights, the sun's world and every other shadow pass do.

A model takes its side or split from the top 3 bits of the instance's list entry. A run of one model, a model drawn on its own and the world have no list, and take it from `shadowsides` (three bits per instance, picked with `gl_InstanceID`). Where vertex shaders can pick their viewport (`glvertexviewport`, from `GL_ARB_shader_viewport_layer_array` or `GL_AMD_vertex_shader_viewport_index`, with viewport arrays), each side or split has a viewport and scissor of its own tile, and the shader writes `gl_ViewportIndex`. Otherwise one viewport covers the light's 3x2 block or the whole atlas, the shader moves the vertex into its tile (`shadowsplittiles` for the splits), and four `gl_ClipDistance` values keep it inside. Clipping the world's large triangles at the tiles' edges costs more GPU time than the draws save, so `smviewports 0` is only for comparisons and drivers without the extension.

A point light's sides' views don't all have the same handedness, so `SHADOWSIDEGROUP` splits them into the sides that keep the culling of +X and those that flip it, drawn apart with their own `glCullFace`. `rendershadowmodelbatches` draws each mesh once per group, uploading both groups' lists at once, as every upload into the stream makes the GPU wait for the draws reading it. A light's static shadow mesh keeps one list per group, each draw knowing the sides its triangles are in. The record offset in a list entry has the other 29 bits, so the stream never grows past 2^29 texels. Keep `cubeshadowviewmatrix` in `src/engine/renderlights.cpp` and the views in `shadowsidevert` in step. `smonepass 0` draws each side or split on its own through the same shaders, for comparisons.

Fragment shaders never read the record. The vertex shader fetches the texels it needs and passes them on as flat varyings (`mdlcolorv`, `mdlbrightv`, `mdlmaterialsv`, `mdlrimlightv`, `mdlrimglowv`, `mdlfullbrightv`, `mdlstreakv` and `mdlstreakshapev`). Fetching them for every pixel cost far more GPU time than once per vertex.

```cubescript
// in a vertex shader, after mdlrecordvert
uvec4 mdlcolors = mdlrecordtexel(mdlrec, 3);
mdlcolorv = mdlrecordhalf4(mdlcolors.xy);
mdlbrightv = mdlrecordhalf4(mdlcolors.zw);
```

### Writing Records in C++
`animmodel::part::fillrecord` in `src/engine/animmodel.h` fills a record from the model's matrix and its `modelstate`. The instancer (`mdlinstancer` in `src/engine/rendermodel.cpp`) gathers each pass's models, sorts them into runs, stages the records it doesn't already have this frame, uploads once and draws the runs. Models with a pose of their own (animated, with attachments, or under `MDL_CULL_QUERY`) are drawn one at a time with their record in `mdlrecordu`. `instancemodels 0` draws every record on its own, for comparing against instanced runs.

Map models that can't change during play keep a copy of their record across frames, which is copied into the stream rather than worked out again; only the wind and how much of it shows are refreshed for those with wind (`patchwind`). Anything that changes what a held record depends on has to invalidate it with `changedmapmodels()`, for one entity or for all of them.

### Changing the Record
- Keep `struct mdlrecord` in `engine.h`, `fillrecord` and the unpacking in `model.cfg` in step. `mdlrecordtexels` follows the struct's size, and the struct must stay whole texels and fit in `mdlrecordu` (both are checked by `static_assert`).
- Keep the record small. Every texel a vertex shader fetches costs GPU time for every vertex of every model, so pack values (halves, snorm, RGB8) and fetch only the texels a shader uses.
- A value that's the same for every instance belongs in a uniform, as with `streakright`, not in the record.
- If the new value can change during play, make sure held records are refreshed or invalidated when it does.

### Mirrored Models
`MDL_FLIPH` and `MDL_FLIPV` on a draw's `modelstate` swap a model's left and right or its top and bottom, before its roll, pitch and yaw. Left and right swap about the model's origin, top and bottom about the middle of its bounds (`flipz`, from the full model whichever LOD is drawn), so it stays in its place. Both at once are a half turn, so only one of them makes a mirror image (`mdlmirrored`). Map models get these from `mapmodelflips`, and what isn't drawing (collision, rays, bullet marks, bounds and baked shadows) goes through `mapmodelplace`, which has to put every point where the drawing does.
- The record's rotation can't mirror, so a mirror image has a negative `size`. `mdlrecordvert` turns that into a positive size and a mirrored `modelworld`, so anything worked out from those afterwards needs nothing more. Cross products do: take them in the model's space and then transform them, as `wbitangent` does.
- A mirror image's triangles wind the other way, so `skin::bind` reverses `glFrontFace` for it, and `endrender` puts it back. `gl_FrontFacing` stays right for two-sided skins. Never swap `glCullFace` instead.
- The front face can't change inside an instanced draw, so the instancer gives mirror images runs of their own, sharing every buffer with the rest.

## Deferred Rendering Integration

### Deferred Shader Patterns
```cubescript
// G-buffer generation shader
defershader $SHADER_DEFERRED "gbuffer" [
    @(ginterpvert)
    varying vec3 normal;
    varying vec2 texcoord;
    void main(void) {
        gl_Position = camprojmatrix * vvertex;
        normal = vnormal;
        texcoord = vtexcoord0.xy;
    }
] [
    @(ginterpfrag)
    uniform sampler2D diffusemap;
    uniform sampler2D normalmap;
    varying vec3 normal;
    varying vec2 texcoord;
    void main(void) {
        vec3 albedo = texture2D(diffusemap, texcoord).rgb;
        vec3 n = normalize(normal);
        gl_FragData[0] = vec4(albedo, 1.0);      // Albedo buffer
        gl_FragData[1] = vec4(n * 0.5 + 0.5, 1.0); // Normal buffer
    }
]
```

### Lighting Pass Shaders
```cpp
// Setup lighting pass
void setuplightingpass()
{
    SETSHADER(deferredlight);
    GLOBALPARAM(lightpos, lightpos);
    GLOBALPARAM(lightcolor, lightcolor);
    GLOBALPARAMF(lightradius, lightradius, 1.0f/lightradius, 0, 0);
    
    // Bind G-buffers
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, galbedo);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, gnormal);
}
```

### Reading Depth
The G-buffer's depth is stored in one of several ways, set by `glineardepth`, or `msaalineardepth` with MSAA. `$gdepthformat` tells a shader which while it is being built:

- `0`: raw depth, straight from the depth buffer. This is the default, which Intel and Mesa drivers normally get.
- `1`: linear depth packed into RGB. The engine forces this at startup on NVIDIA and AMD's own driver.
- `2` and `3`: linear depth as a 16 or 32 bit float.

Linear depth is the eye space Z, so it is negative in front of the camera. `gdepthunpack` reads any of them:

```cubescript
// Just the linear depth, whatever the format
@(gdepthunpack depth [gfetch(currentdepth, gl_FragCoord.xy)])

// The world position: the first block is used for linear depth, the second for raw depth
@(gdepthunpack depth [gfetch(currentdepth, gl_FragCoord.xy)] [
    vec3 pos = (worldmatrix * vec4(depth*gl_FragCoord.xy, depth, 1.0)).xyz;
] [
    vec4 pos = worldmatrix * vec4(gl_FragCoord.xy, depth, 1.0);
    pos.xyz /= pos.w;
])
```

- With a second block, `depth` is the raw value in format `0`. Without one it is converted to linear depth, but then the first block is left out in that format, so put code that uses it after the `gdepthunpack`.
- `worldmatrix` suits the format in use. `linearworldmatrix` only works with linear depth, in every format: `linearworldmatrix * vec4(depth*gl_FragCoord.xy, depth, 1.0)`, with no divide. Never give it raw depth.
- `earlydepth`, the copy of the depth taken before transparent surfaces are drawn, is always packed linear depth, even in format `0`. Read it with `dot(gfetch(earlydepth, gl_FragCoord.xy).rgb, gdepthunpackparams)`, never with a plain `gdepthunpack`.
- The first person weapon is drawn with its raw depth squashed towards the camera. In format `0` anything read from the G-buffer or `earlydepth` has it nearer than it is, while the linear formats have its real distance. To compare a model with either of them in format `0`, work out its depth from `gl_FragCoord.z` with `gdepthscale`, not from a `lineardepth` varying, as the aura mask does in `config/glsl/model.cfg`.
- The minimap is drawn without perspective, so use `gdepthunpackortho` with `worldmatrix * vec4(gl_FragCoord.xy, depth, 1.0)` there.

As raw depth never shows on NVIDIA or AMD's own driver, test shaders that read depth in both. Once the game has started, `glineardepth 0; msaalineardepth 0; resetgl` switches to raw depth. Both settings are saved, and their defaults are `0` and `-1`.

## Performance Optimization

### Shader Optimization Guidelines
```cpp
// Prefer uniform buffer objects for large parameter sets
struct materialuniforms
{
    vec3 diffuse;
    vec3 specular;
    float shininess;
    float alpha;
};

// Batch shader state changes
void rendermaterials(const vector<Material*> &materials)
{
    Shader *lastshader = NULL;
    loopv(materials)
    {
        Material *m = materials[i];
        if(m->shader != lastshader)
        {
            m->shader->set();
            lastshader = m->shader;
        }
        m->bind();
        m->render();
    }
}

// Use shader variants efficiently
void selectshadervariant(const Material &mat)
{
    int variant = 0;
    if(mat.hasnormalmap()) variant |= 1;
    if(mat.hasspecularmap()) variant |= 2;
    if(mat.hasglowmap()) variant |= 4;
    
    SETVARIANT(materialshader, variant, 0, mat.slot, mat.vslot);
}
```
