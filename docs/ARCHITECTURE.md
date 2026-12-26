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
| Project | `core` component types, `doc` files, `command` every change there is, `host` the program that applies them, `wire` and `client` the connection to it, `plug` and `zip` plugins, `mirror` a live copy for readers |
| Doors to it | `editor` the window, `agent` the tools over MCP, `words` commands as people type them, `cli` the `engine` program |
| Picture | `render` the renderer, `stage` from a scene to what is drawn, `shade` shader and material files, `asset` models, `grow` plants, bark and stone, `relief` mountains out of rain and time, `bone` people, animals and movement |
| Game | `play` the running game, `physics`, `mind` creatures and path finding, `sound`, `face` the interface in a game, `keep` saved games, `pad` keyboard, mouse and gamepad, `film` films of a game, `game` and `code` your own code |
| A finished game | `pack` all its files in one, `ship` makes the app, `alone` the program that plays in it |

## Playing

The game runs in fixed steps, 60 a second, with one source of chance. The same orders give the same result on the same Mac. That is why an agent can play without a window and much faster than real time, and trust what it is told.

Your game code is built as a program of its own beside the engine, so an endless loop or a crash in it never takes the editor or unsaved work along. A project that somebody else wrote does not run its code until a person has allowed it.

## A finished game

`engine ship` makes an app that plays without the engine. The program in it, `alone`, is built once with the engine and only copied, so nobody needs a compiler. It uses the same `play`, `stage` and `render` as the editor, and none of `editor`, `host`, `agent` and `cli`. It draws straight into its window, in step with the screen.

`ship` follows the game from its first scene: passages, goals, spawners, prefabs, models, pictures, sounds, shader files, and names in the code. All of that goes into one file with a sum over each part, and what nothing leads to is named and left out. Models lie in it as the cache has them, ready to draw. A file that is damaged or cut is refused in words before the first scene opens. Settings and saved games of a player lie in their own folder, under the name of the game.

Code of the game goes along as the finished program that the editor built, and only if a person has allowed it there. How to make one and pass it on: [APPS.md](APPS.md).

## Drawing

`render` is the only part that talks to the graphics card. Its shaders are written in Metal.

1. **Choose.** Models are cut into clusters of triangles in several levels of detail. The graphics card itself picks what is seen, and at which level, and leaves out what is hidden behind other things.
2. **Which thing is where.** A first pass only writes down which triangle each pixel shows.
3. **Light.** Each visible pixel is lit once. Shadows, bounced light and mirrors come from rays.
4. **On top.** Water, glass, particles, fog, then the finished picture: brightness, motion blur, smooth edges.

Birds, crowds, grass and particles move on the graphics card, so 100,000 of them cost the processor almost nothing.

## What is ours and what is not

The physics, renderer, path finding, plants, people, animals, sounds and file readers were written for this engine. From outside come only [Blood](https://github.com/anomalyco/blood) with its packages `ui`, `mcp`, `math` and `image`, and [SDL3](https://github.com/libsdl-org/SDL) for the connection to Metal.

## More

[Writing game code](CODE.md) · [Shaders and materials](SHADERS.md) · [Particles](EFFECTS.md) · [The editor](EDITOR.md) · [What things cost](SPEED.md) · [What Blood taught us](BLOOD-NOTES.md) · [The project core in detail](M1-SPEC.md) · [The design from before the first line of code](DESIGN.md)
