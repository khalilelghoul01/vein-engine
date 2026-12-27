# How Vein Engine is built

## One way to change a project

The editor window, the agent tools and the terminal send the same commands to the same program, the **host**. There is one host per project. It checks a command, writes it to a journal, applies it, writes the files and tells everyone who is connected.

What follows from that:

- Nothing exists for people only or for agents only.
- Everything has a name on it and can be undone, whoever did it.
- Everything can be tested without a window.
- A power cut loses nothing that was confirmed: the journal is played back.

When two change the same field, the second one is refused and told the present value. Different fields never get in each other's way.

## A project is a folder of plain text

```
my-game/
  project.json
  scenes/level-1.scene.json      one entry per object, in a fixed order
  prefabs/enemy.prefab.json      an object that can be placed many times
  assets/robot.glb               models, pictures, sounds
  materials/ shaders/ effects/   looks that several things share
  src/                           game code in Blood
  plugins/dialogue/              what somebody else made, laid out like a project
  .engine/                       journal and caches, never in Git
```

An object is a permanent id, a name, a parent and components. A component is a struct with a comment above every field. The parser, the inspector, `describe` for agents and the help text are all generated from it, so they cannot disagree.

## The packages

Every folder is a Blood package. Arrows go one way only: `core` knows nobody.

| Layer | Packages |
|---|---|
| Memory | `ecs` columns, entities, nets and beats: how everything that there are many of lies in memory |
| Project | `core` component types, `doc` files, `command` every change there is, `host` the program that applies them, `wire` and `client` the connection to it, `plug` and `zip` plugins, `mirror` a live copy for readers |
| Doors to it | `editor` the window, `agent` the tools over MCP, `words` commands as people type them, `cli` the `engine` program |
| Picture | `render` the renderer, `stage` from a scene to what is drawn, `shade` shader and material files, `asset` models, `grow` plants, bark and stone, `relief` mountains out of rain and time, `bone` people, animals and movement |
| Game | `play` the running game, `physics`, `mind` creatures and path finding, `sound`, `face` the interface in a game, `keep` saved games, `pad` keyboard, mouse and gamepad, `film` films of a game, `game` and `code` your own code |
| A finished game | `pack` all its files in one, `ship` makes the app, `alone` the program that plays in it |

## Entities, components, systems

A scene is kept in columns: one for each kind of component, with the values side by side and nothing between them. A bit for each entity says whether it has one. A system is a plain function that walks through the columns it needs, so the processor reads forward through memory and never looks anything up by a name.

- `ecs/column.blood` is one column, `stage/columns.blood` all those of a scene. The second is written by `tools/columns.py` from the component types: a new component needs no line of its own.
- A game has worlds of the same kind for what it has thousands of: people, sheep, bullets, trees. `@derive(ecs.World)` on a struct of columns is enough, and `s.show(who, spots)` puts a model at every place of it. The chapter "Thousands of things" in [CODE.md](CODE.md) shows it.
- `Cells` answers who is near, and is filled anew in every step. `Beat` lets a system run twice a second instead of in every step.

What an entity shows by code stands only at those places: its own is empty then, nobody bumps into it there. `samples/village` is a whole village on this: 420 people with homes, work and the tavern, 44 houses, 2,600 trees that can be felled. Its code takes 0.1 ms a picture.

## Playing

The game runs in fixed steps, 60 a second, with one source of chance. The same orders give the same result on the same Mac. That is why an agent can play without a window and much faster than real time, and trust what it is told.

Your game code is built as a program of its own beside the engine, so an endless loop or a crash in it never takes the editor or unsaved work along. A project that somebody else wrote does not run its code until a person has allowed it.

## A finished game

`engine ship` makes an app that plays without the engine. The program in it, `alone`, is built once with the engine and only copied, so nobody needs a compiler. It uses the same `play`, `stage` and `render` as the editor, and none of `editor`, `host`, `agent` and `cli`. It draws straight into its window, in step with the screen.

`ship` follows the game from its first scene: passages, goals, spawners, prefabs, models, pictures, sounds, shader files, and names in the code. All of that goes into one file with a sum over each part, and what nothing leads to is named and left out. Models lie in it as the cache has them, ready to draw. A file that is damaged or cut is refused in words before the first scene opens. Settings and saved games of a player lie in their own folder, under the name of the game.

Code of the game goes along as the finished program that the editor built, and only if a person has allowed it there. How to make one and pass it on: [APPS.md](APPS.md).

## Drawing

`render` is the only part that talks to the graphics card. Its shaders are written in Metal.

1. **Choose.** Models are cut into clusters of triangles in several levels of detail. The graphics card itself picks what is seen, and at which level, and leaves out what is hidden behind other things. More on this [below](#triangles-that-follow-the-eye).
2. **Which thing is where.** A first pass only writes down which triangle each pixel shows.
3. **Light.** Each visible pixel is lit once. Shadows, bounced light and mirrors come from rays.
4. **On top.** Water, glass, particles, fog, then the finished picture: brightness, glow, motion blur, smooth edges, the curve of film.

### Triangles that follow the eye

The idea is that of Nanite in Unreal ([talk by its makers, 2021](https://advances.realtimerendering.com/s2021/Karis_Nanite_SIGGRAPH_Advances_2021_final.pdf)): a picture costs what its pixels show, whatever the scene has in it.

- **Every solid model is cut**, ground and houses too, as soon as it arrives (`asset/detail.c`, beside the picture by `render/forms.c`). A cluster has up to 128 triangles. Groups of clusters are made coarser together, their edges stay, so that no gaps open between fine and coarse.
- **Each cluster decides for itself** (`render/detail.metal`): it is drawn when its own error is under one pixel and that of the coarser one is not. For shadows two pixels are enough.
- **What is not seen is not drawn**: outside of the view, turned away, or behind something. What was hidden in the last picture is looked at again after the first half is drawn, so nothing is missing when the view turns quickly.
- **People and animals** move, so clusters do not fit them. They have up to eight forms with a measured error (`render/thin.c`), and every view and every shadow takes its own. Skin under clothes is left out, and only the corners that a form needs are moved.
- **Shadows** draw all solid models in one go. What stands still in them is kept, and only what moves is drawn again, as soon as more than a million triangles stand still.
- **A scene of few triangles** (under 400,000) is drawn directly: to look for clusters would take longer than to draw them.

Not as in Nanite: corners are read from memory for each triangle, there is no drawing of tiny triangles by a program of our own, and leaves are not clusters but swarms (`render/many.metal`).

### Fewer pixels, the same picture

While something moves, fewer pixels are drawn than the window has, each time from a place that is a part of a pixel further. The full picture is made of them and of the pictures before.

- **Who makes it.** MetalFX, Apple's own upscaling, on a Mac with a chip of Apple and macOS 14 or later (`render/upscale.m`). Everywhere else, and where MetalFX does not know enough, the engine's own way (`settle` in `render/film.c`, `fs_settle` in `render/film.metal`): with a `Lens`, which must know what is sharp, for pixel games, and for what stands still, which gets better with every picture there.
- **The choice** is `Camera.upscaling`: `auto`, `full` (100 of 100 pixels each way), `quality` (67), `balanced` (59), `performance` (50) or `off`. Players of a finished game have the same choice in its settings. For a scene with a Player the Camera on the player counts.
- **`auto`** draws as many pixels as there is time for at 120 pictures a second (`steer` in `render/gpu.c`). Above 2.5 million pixels MetalFX takes longer than our own way. When a picture that large is late, our own way does it.
- **Leaves, cards and dots** are chosen for the finished picture and not for the pixels that are drawn, or a wood would get coarser whenever fewer are.
- **The size changes, or it begins.** MetalFX has to be made for each size, which takes a tenth of a second up to two. It is made beside the picture, runs unseen for eight pictures and takes over then.
- **SDL does not say** which objects of Metal are behind its textures. `behind` in `render/upscale.m` finds them. When a later SDL keeps them elsewhere, the test "an upscaled picture is the one that every pixel makes" says so, and the engine's own way does the work.

There are no invented pictures in between (frame generation), and no DLSS: that needs a graphics card of Nvidia and a version for Windows.

What makes it look real, and where it is:

| | |
|---|---|
| Light of the sky | A picture of the whole sky, an HDR file or the engine's own, lights and is mirrored at every roughness. Its sun is taken out and shines as a lamp, with a shadow (`render/sky_map.metal`) |
| Surfaces | Colour, relief, roughness, metal, corners and height from pictures, or the engine's own grain for bark, stone, plaster and wood (`stage/grain.blood`). Leaves and cloth let light through. Skin, car paint, cloth, wax and ice are ready shaders in `shade/ready` |
| Ground | Worked out for each pixel of a `Terrain` from height, slope and wet (`land` in `render/soft.metal`). Earth, sand and turf do not shine at a flat angle as a floor does |
| Contact shadows | Short ways through the depth of the picture, where a shadow picture is too coarse (`render/soft.metal`) |
| Air | Takes blue out of what is far and throws light in, thinner higher up. Fog is a grid of cells with shafts of light. At the horizon nothing is seen through it, so land and sky never meet in a line |
| Mirrors | Rays in the picture first, then rays through the scene, then the light around |
| Smooth edges, motion blur | Both use how far each pixel has moved since the last picture |

Each part has a clock on the graphics card. `engine speed` prints the table, the editor shows it live under the beetle, Costs. A view in which nothing moves is finished within some seconds and then rests: no picture is drawn again until something changes.


Birds, crowds, grass and particles move on the graphics card, so 100,000 of them cost the processor almost nothing.

## What is ours and what is not

The physics, renderer, path finding, plants, people, animals, sounds and file readers were written for this engine. From outside come only [Blood](https://github.com/anomalyco/blood) with its packages `ui`, `mcp`, `math` and `image`, and [SDL3](https://github.com/libsdl-org/SDL) for the connection to Metal.

## More

[Writing game code](CODE.md) · [Shaders and materials](SHADERS.md) · [Particles](EFFECTS.md) · [The editor](EDITOR.md) · [What things cost](SPEED.md) · [What Blood taught us](BLOOD-NOTES.md) · [The project core in detail](M1-SPEC.md) · [The design from before the first line of code](DESIGN.md)
