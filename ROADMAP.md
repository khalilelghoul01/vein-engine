# Roadmap

Where Vein Engine stands and what comes next. A box is ticked when the thing works in the window, in the terminal and for agents, and was tried in a real scene.

Two rules hold for everything:

- **Equal rights.** What a person can do, an agent can do, and the other way round.
- **8.3 milliseconds.** A picture at 1920 x 1080 has to be ready in that time on an Apple M4, which is 120 a second.

## Works today

**Project and tools**
- [x] Projects in plain text, one history, undo for each single change, whoever made it
- [x] People and agents at the same time in one project, with the last word for nobody by accident
- [x] Editor window: list, view, inspector, files, activity, problems, console, command palette
- [x] Tools for agents over MCP, and everything in the terminal
- [x] Game code in Blood, checked and reloaded while the game plays
- [x] An ECS for games with thousands of things: worlds, columns, systems on all cores
- [x] `engine speed`: what each part of a picture costs, on the graphics card and the processor
- [x] Pictures and a list of what is on them, raycasts, and a game that agents play step by step
- [x] Plugins: components, prefabs, models, shaders and sounds that somebody else made, added with one command

**Picture**
- [x] Physically based materials, sun with soft shadows, lamps, bounced light, mirrors
- [x] Every solid model in clusters of triangles that pick their own detail on the graphics card, what is hidden left out
- [x] Light from an HDR sky, relief, roughness and metal from pictures, contact shadows, mirrors, film curve, glow, motion blur
- [x] Upscaling with MetalFX, and a way of our own where it does not fit
- [x] Skies with clouds and hours of the day, fog with shafts of light
- [x] Shader files with settings, 15 ready ones, materials that many things share
- [x] Several cameras, camera pictures on screens and mirrors
- [x] Glass, pictures and words on things in the world

**Nature**
- [x] Trees, grass, ferns, flowers and rocks grown from a number, hills
- [x] Sea, pools, rivers that dig their bed, liquid, wakes behind boats, rings of rain
- [x] 16 kinds of particles, and effect files that put several together
- [x] 100,000 birds or fish that react to each other and to the player

**People, animals, creatures**
- [x] Bodies with bones that walk, run, sit, jump and wave by what they do
- [x] People with faces, hands, hair and clothes, hundreds of them, each by a number
- [x] Wolf, dog, deer, stag
- [x] Bones for models that have none
- [x] Path finding, senses, characters, rules in plain words, orders
- [x] Crowds of 1,000

**Games**
- [x] Rigid bodies, joints, ropes, cloth, jelly, things that break, blasts, vehicles
- [x] Player, coins, doors, lifts, portals, ladders, switches, checkpoints, health, shooting
- [x] Interface: panels, buttons, bars, small and large map, key prompts at things, screens one can use
- [x] 2D and 2.5D: flat pictures, layers with depth, maps of tiles, side camera
- [x] Animations and cut scenes with a time line
- [x] Doors from one scene to another
- [x] Saved games, encrypted, with an optional password
- [x] Sound in space
- [x] Games as apps of their own, with icon, menu and settings, for people without the engine ([how](docs/APPS.md))

## Being built now

- [ ] **Camera lens.** Focal length, aperture, shutter, ISO and focus as on a real camera, motion blur in 0.4 ms
- [ ] **Worlds of blocks** that one can dig and build in, with light, caves and trees
- [ ] **A town** with houses, streets, traffic, people and lamps at night
- [ ] **Working together in the window**: see where an agent is looking, pause agents, pin notes to a place
- [ ] **Speed.** Every sample in 4 milliseconds, water scenes in 6 (12 now), forests in 8 (17 to 20 now), no single slow picture, no waiting when a large wood opens
- [ ] **Baking.** Surfaces described in a small file (brick, marble, leather, wet sand) and baked on the graphics card: colour, normal, height, roughness, metal, 16 bits per channel. The same for HDR surroundings, out of any sky or place in a scene
- [ ] **Path tracing.** Pictures with real light: Metal ray tracing on Apple silicon, OpenPBR materials, dispersion, light under the skin, wetness, hair as fibres, a real camera with depth of field and an open shutter. The same on Linux without a screen, on the processor or through WGSL
- [ ] Flocks that fear and hunt, bats, bees, butterflies, geese
- [ ] 100,000 particles in one millisecond

## Next

- [ ] Very large worlds that load while one walks through them
- [ ] A download that needs no building
- [ ] Models with bones and movements from Blender and other programs
- [ ] More animals, birds and snakes with bones
- [ ] Hands that reach, bodies that fall limp
- [ ] Darkness and crouching that hide the player from creatures
- [ ] 500 broken pieces at full speed, and broken things in saved games
- [ ] HDR output on the screen in finished games
- [ ] Prefabs in prefabs
- [ ] Templates to begin with: a shooter, a jumping game, a race, a game of blocks

## Later

- [ ] **Windows and Linux.** The editor, the renderer through Vulkan, and finished games for both
- [ ] Several players over a network
- [ ] iPhone and iPad
- [ ] Virtual reality

What should come first? [Open an issue](https://github.com/khalilelghoul01/vein-engine/issues) and say what you want to make.
