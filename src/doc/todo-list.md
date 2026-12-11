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
- Bots don't know where a jump pad or launcher sends them. On atop some miss the landing a pad aims for and fall past the death plane, and on deathtrap the floor traps fire them up into death material, which accounts for most of the bot deaths to the world there. Bots need to judge a pusher's destination before stepping on it, or avoid the ones that end somewhere deadly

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
- With ten times cargo's map models and the camera moving, finding and gathering map models for each light's shadow (`findshadowmms` and `batchshadowmapmodels`) costs about 2.9M cycles a frame, as much as drawing them, spread over each model's LOD, split and size tests and each node's split test; the next step would be keeping each light's gathering across frames, which must still let cached sides be checked every frame and redo it as the camera changes what each light takes
- Draw each mesh of a cube shadow's models, and each vertex array or shadow mesh of its world geometry, in one draw rather than two, by mirroring the sides whose culling is flipped inside their tiles so all six cull alike, which changes `cubeshadowviewmatrix`, `getshadowtc`, the world's side culling, the shadow meshes' two side group lists and the border filtering; measure whether the second draw still matters first

## Fixed Items To Monitor Further

- One-pass shadows (`smonepass`: point lights' and the sun's world and models) were tested on NVIDIA and Mesa (radeonsi); check both `smviewports` paths (`gl_ViewportIndex` and `gl_ClipDistance`) on Windows. Drawing the sun's world in one pass saved 4 to 7 µs of CPU a frame on NVIDIA but cost 1 µs of GPU time with viewports and 3 µs with clip distances on conquest. On a Radeon 610M (Mesa, which has the viewport extension), conquest's shadow pass with `smcache 0` took about 2.04 ms of GPU time in one pass with viewports, the same as drawing each side or split, and 0.55 ms less CPU; with clip distances it took 2.38 ms, 16% more than drawing each one. So where a weak GPU lacks the viewport extension (macOS, older drivers), drawing each side or split may be faster; decide whether to fall back to it there, for the world and models apart, as one-pass models saved most of the CPU time on maps with many map models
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
