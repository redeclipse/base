# To-do List

## General Stuff

- Pack versions as major*100000 + minor*1000 + patch instead of major*100 + minor*10 + patch (`CUR_VERSION`), before any patch reaches 10, as 2.1.100 would otherwise read as 3.1.0; it is in master registration, `mastermainver`/`masterminver`, the server list's `version` and the website's version column, and new numbers stay above every old one (all under 1000) so either can be told apart
- A sign-in page served by the master itself, so the remembered sign-in's cookie is set while play.redeclipse.net is the page; Safari caps cookies from a server whose address differs from the page's at 7 days, which cuts the website's remembered sign-ins short there
- Ability to stack shots to make them bigger, etc
- Fix triplanar shader activation method
- Proper detail texture support for all textures
- Rail grinding system
- Underwater bubbles
- Graph widget for UI
- Refactor sound mapping system to no longer need unmapped sounds
- Cleanup editmode helpers (partially done)
- Fix dropped items? (hotfix with virtual entities currently)
- Navmesh for AI based on octree?
- Minimap entity with selectable areas that gets switched between?
- Ability for UI to access internal engine textures (FBOs etc) (replace `debug*` stuff)
- Add more texture controls to modelstate
- Password prompt for the server list
- Support for wind on players, replace wavepush with it
- Documentation - start with textures/composites, models, and variables
- Team swapping from spectator does a request rather than choosing properly
- A way to programmatically cull/rehash unused mapmodels/sounds/decals
- Variant of noclip that works only on projectiles?
- Support for saving server passwords?
- Replace "on_*" aliases with proper event system
- Better bounding checker with more than just spheres and cubes
- Cubescript accessors for models
- Explore replacing `fogintensity` with map/volume specific settings.
- Reset the `playershadowdist` players saved from the graphics presets before it became a distance (16384, 65536 or 147456, which now mean practically no limit rather than 128 to 384), such as by renaming it so everyone starts from the default

## Actors

- Shooting range target?
- Ability to destroy mapmodels (break/explode/etc)
    - Allow linking actor to mapmodel to control it?
    - Passive actor?

## Modes / Mutators

- Lobby
- Campaign
- Sandbox
- "Gun game" mutator where you cycle through weapons until the winner gets a melee kill
- Attack bomber-ball switching mechanics (after each possession?)
- FFA defend and control?

## Rendering

- Particles: send one record per particle and expand it to a quad on the GPU with an instanced draw, instead of building four vertices per particle on the CPU (profile particle generation in a busy match first)
- Texture arrays for world texture slots, so batches with different slots can merge (slots differ in size and format, which reaches map loading and vslots)
- Conditional render in place of the same-frame occlusion query wait in `renderva.cpp` (`oqwait`); it breaks geometry batching across vertex arrays
- Pack model tangents and world normals as `GL_INT_2_10_10_10_REV` vertex attributes
- `glDrawElementsBaseVertex` to pack model meshes into shared vertex buffers, alongside instanced mapmodels
- `GL_TIMESTAMP` queries so GPU timers can nest
- Sort model and light draws to cut shader program switches; `Shader::bindprograms` was about 6% of the main thread on NVIDIA and 2% on Mesa radeonsi
- Draw the sun's world geometry into all its cascade splits at once, as its models are (`smonepass`); each vertex array is still drawn once for every split it reaches, and the sun is redrawn every frame. A vertex array that fits inside a nearer split already skips the farther ones, so only those that cross a split's edge would save draws: at the mapshot camera with 3 splits, conquest would go from 364 to 279 draws a frame, cargo from 538 to 347 and bloodlust from 262 to 152. Grass stays per split, and large world triangles crossing tile edges would cost GPU time where `smviewports` falls back to `gl_ClipDistance`
- Copying the held records of map models into the stream costs about 250 cycles each, mostly cache misses on the per-entity arrays, which was most of what's left of model shadow drawing with ten times conquest's or cargo's map models; keep them where the draw order reads them
- Draw each mesh of a cube shadow's models, and each vertex array or shadow mesh of its world geometry, in one draw rather than two, by mirroring the sides whose culling is flipped inside their tiles so all six cull alike, which changes `cubeshadowviewmatrix`, `getshadowtc`, the world's side culling, the shadow meshes' two side group lists and the border filtering; measure whether the second draw still matters first
- With `smonepass 0` a light's static shadow mesh draws the whole list of a side's group into each side, rather than a list for that side alone, which cost about 0.26 ms of GPU time on conquest with `smcache 0` against 0.24 ms before; keep per-side lists as well if the per-side path is to stay a fallback rather than only a comparison

## Fixed Items To Monitor Further

- One-pass shadows (`smonepass`: point lights' world and models, the sun's models) were only tested on NVIDIA; check both `smviewports` paths (`gl_ViewportIndex` and `gl_ClipDistance`) and the results on Mesa (radeonsi) and Windows
- Lights' static shadow meshes work again since they were cleared after every map load from April 2024; check that map models spinning by their entity settings, or on rails, still cast moving shadows (#1354)
- Server randomly picks same map from maphistory
- Texture unloading/reloading, etc during resetgl
- Get map from person who suggested a vote

## Other Ideas

- Refactor codebase to C++17 [refactor-plan.md].
- Proper struct method system for CubeScript?
- Minimum number of players threshold for entities?
- Can we fix models with transparent diffuse textures?

### Multi-channel Signed Distance Fields / Functions

- https://github.com/Chlumsky/msdfgen
- https://github.com/Chlumsky/msdf-atlas-gen
- https://alekongame.com/morph/
- https://iquilezles.org/articles/distfunctions/
