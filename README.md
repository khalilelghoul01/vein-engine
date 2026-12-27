<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="art/logo/logo-dark.svg">
    <img src="art/logo/logo-light.svg" alt="Vein Engine" width="560">
  </picture>
</p>

<p align="center">
  <b>The game engine that AI agents and people use together.</b><br>
  An editor, a renderer, physics and game code in the spirit of Unity, written in <a href="https://github.com/anomalyco/blood">Blood</a>.<br>
  As far as we know, the first of its kind in that language. Free and open source, MIT.
</p>

<p align="center">
  <a href="#start-in-five-minutes">Start</a> ·
  <a href="#made-for-agents">Made for agents</a> ·
  <a href="#what-is-in-it">What is in it</a> ·
  <a href="#how-fast-it-is">Speed</a> ·
  <a href="ROADMAP.md">Roadmap</a> ·
  <a href="CONTRIBUTING.md">Contribute</a>
</p>

![A stag and two deer in a forest at dawn, the sun breaks through the leaves](art/pictures/dawn.jpg)
<p align="center"><sub>Not a photo. Straight out of the engine: the scene <code>dawn</code> in <code>samples/forest</code>. Every leaf, fern and hair is grown from numbers.</sub></p>

## What it is

Vein Engine makes 3D and 2D games on a Mac. You build a scene, press Play, and walk around in it.

What makes it different: **an AI agent can do everything that you can do, and you can do everything that an agent can do.** Both work in the same project at the same time. You see each change as it happens, with the name of who made it, and can take back any single one.

- **For people:** a window with a list of objects, a view, an inspector and a Play button, as you know it from Unity.
- **For agents:** twelve tools over [MCP](https://modelcontextprotocol.io). An agent builds a scene, looks at it, plays the game, reads what happened and corrects itself. No window needed.
- **For both:** one history, one set of files in plain text, one set of commands.

> [!NOTE]
> Vein is young (version 0.3) and changes daily. Today it runs on Macs with Apple silicon. **Versions for Windows and Linux will come later**, see the [roadmap](ROADMAP.md). What does not work yet is listed [below](#what-does-not-work-yet).

![The editor with the sample Wolf Wood open and the dog selected](art/pictures/editor.jpg)

## See it

Nothing here was painted over. Every picture comes straight out of the engine.

![321,500 starlings over a lake at sunset, a falcon has split the flock into two arms](art/pictures/starlings.jpg)
<p align="center"><sub>321,500 starlings, each one simulated on the graphics card, flee from two falcons. Straight out of the engine: this is second 13.9 of the scene <code>lake</code> in <code>samples/starlings</code>.</sub></p>

| | |
|---|---|
| ![](art/pictures/wolf-wood.jpg) | ![](art/pictures/forest.jpg) |
| **Wolf Wood.** A shy herd, wolves, guards, and a dog that helps you. Sample `wolf-wood` | **Forest.** Every tree has real leaves, all grown from numbers. Sample `forest` |
| ![](art/pictures/bay.jpg) | ![](art/pictures/shoal.jpg) |
| **Bay.** Waves, floating crates, a boat, swimming and diving. Sample `bay` | **Shoal.** Thousands of fish and a shark. Sample `shoal` |
| ![](art/pictures/room.jpg) | ![](art/pictures/street.jpg) |
| **The Letter.** Find the letter in this room and bring it to the post box. Sample `the-letter` | **Its second scene.** Get into the car and drive |
| ![](art/pictures/sky-garden.jpg) | ![](art/pictures/paper-hills.jpg) |
| **Sky Garden.** A finished small game without any code. Sample `sky-garden` | **Paper Hills.** 2D, made of pictures with depth. Sample `paper-hills` |
| ![](art/pictures/people.jpg) | ![](art/pictures/crowd.jpg) |
| **People.** `man-12`, `woman-7`: each number is another person, with face, hair and clothes | **Crowd.** 1,000 people cost 0.2 to 0.6 milliseconds of the graphics card |

## Start in five minutes

You need a Mac with Apple silicon (Windows and Linux will come later), [Homebrew](https://brew.sh), and Apple's command line tools (`xcode-select --install`).

**1. Install the Blood compiler and SDL**

```bash
curl -fsSLO https://github.com/anomalyco/blood/raw/HEAD/tools/install/install.sh && sh install.sh
brew install sdl3
```

**2. Get and build the engine** (the first build takes a few minutes)

```bash
git clone https://github.com/khalilelghoul01/vein-engine.git
cd vein-engine
tools/make_app.sh
```

**3. Open a sample**

```bash
cd samples/sky-garden
../../build/engine open
```

Press Cmd P to play. W A S D to walk, the mouse to look, Space to jump. Everything you change is saved at once and can be undone with Cmd Z.

`build/Vein Engine.app` is the same as an app with a window to choose a project in.

## Made for agents

### Connect one

With Claude Code:

```bash
claude mcp add vein -- /path/to/vein-engine/build/engine mcp --project /path/to/my-game
```

With any other app that speaks MCP:

```json
{
  "mcpServers": {
    "vein": {
      "command": "/path/to/vein-engine/build/engine",
      "args": ["mcp", "--project", "/path/to/my-game"]
    }
  }
}
```

An empty folder is fine. The agent creates the project. Then ask for something:

> Make a small island with a wooden bridge, two guards who walk along it, and a chest behind them. Play it, and make sure that it can be won.

### The twelve tools

| Tool | What an agent does with it |
|---|---|
| `project_overview` | Sees what is in the project, who changed what, and what is wrong |
| `describe` | Looks up any command, component or shader: fields, defaults, an example |
| `query` | Finds objects by name, component, value or distance |
| `apply` | Changes the project. Several commands succeed or fail as one, and `dry_run` only shows what would happen |
| `observe` | Gets a picture of the scene **and** a list of what is on it: which object, where, how far, how much of it is hidden |
| `play` | Plays the game with orders such as `go_to`, `jump`, `wait`, and gets told what happened, step by step |
| `ray` | Asks what is between two things |
| `history` | Lists, compares and takes back changes, its own or one it names |
| `asset_import` | Brings in a 3D model and says how large it is and what is wrong with it |
| `code` | Checks, builds and tests the game code, and returns faults with file and line |
| `plugin` | Adds, switches and uses plugins, and says what each one brings. Only a person can allow its code |
| `ship` | Makes a finished app of the game, and says how large it is and what was left out |

### What an agent sees

A picture alone is hard to act on, so every look also says what is where. This is the room from above, exactly as an agent gets it:

```
Rug            at 182,252  304 x 108    3.67 m away  72 % visible
Sofa           at 313,180  208 x 132    4.38 m away  97 % visible
Armchair       at 401,262  216 x 98     2.41 m away
Coffee Table   at 267,239  121 x 88     3.63 m away  96 % visible
Floor Lamp     at 297,127  34 x 112     5.54 m away  96 % visible
Envelope       at 318,255  33 x 11      3.34 m away
and 14 outside the picture
```

When it plays, it is told what happened, not only how it looked:

```
> play go_to="Coin 1" then forward=1 seconds=2

Still playing. 3.08 s, 1 of 6 points
The player is at 0.05, -2.01, -9.08, in the air
What happened
  1.08 s  collected  Coin 1
Moved
  Lift     from 0, 0.75, -25  to 0, 3.54, -25   still moving
```

And when it is wrong, it is told how to be right:

```
Player.sped: no such field
  Did you mean `speed`?
```

### Why this works well for agents

- **An agent can check its own work.** The game runs in fixed steps without a window, so the same orders give the same result, much faster than real time.
- **Nobody overwrites anybody.** If you changed the same field first, the agent is told your value and decides again.
- **You stay in control.** Every change has a name on it and one click takes it back. Game code that somebody else wrote runs only after a person has allowed it.

### The same from a terminal

```bash
engine new "Night Garden" ~/night-garden && cd ~/night-garden
engine do scene.create scene=yard
engine do entity.create name=Lamp components.Light.intensity=3
engine look          # a picture, and a list of what is on it
engine undo
engine ship          # the finished game as an app of its own
engine help
```

(`alias engine=/path/to/vein-engine/build/engine` makes this shorter.)

## What is in it

You build a game by putting components on objects. Most games need no code.

| Area | What works today |
|---|---|
| **Picture** | Physically based materials, sun with soft shadows, many lamps, light that bounces, mirrors, fog with shafts of light, sky with clouds and hours of the day, light from an HDR sky, relief and roughness from pictures, contact shadows, motion blur, smooth edges, HDR brightness |
| **Upscaling** | Fewer pixels are drawn and MetalFX makes the full picture of them: full, quality, balanced, performance, off, or chosen by the engine. Players of a finished game can choose too |
| **Very many things** | Every solid model is cut into clusters of triangles, as in Nanite. Each picks its own detail, and only what is seen is drawn. 100,000 birds, 1,000 people, a million copies |
| **Nature** | Trees, grass, ferns, flowers, rocks and hills grown from a number, sea, pools, rivers and liquid |
| **People and animals** | Bodies with bones that walk, run, sit and jump by what they really do. `man-12` and `woman-7` are two of hundreds. Wolf, dog, deer, stag. Models without bones get them |
| **Creatures** | They find their way, see, hear, chase, flee, guard and follow. Rules in plain words: `sees player: chase` |
| **Physics** | Rigid bodies, joints, ropes, cloth, jelly, vehicles, floating, things that break, blasts |
| **Particles** | 16 kinds, from fire and smoke to rain and confetti, several together in one file |
| **2D** | Flat pictures, layers that move with depth, maps of tiles, a side camera |
| **Game parts** | Player, coins, doors, lifts, portals, ladders, switches, checkpoints, health, shooting, saving, small and large map, key prompts, screens in the world, cut scenes with a time line |
| **Code** | Components of your own in Blood. Save the file while the game plays, and it is in the game about a second later. An ECS for what a game has thousands of: `@derive(ecs.World)`, columns, systems, on all cores |
| **Sound** | Sound in space, and steps, splashes and hits by themselves |
| **Plugins** | A folder with components, prefabs, shaders, sounds and commands that somebody else made. Added by you or by an agent, switched off without losing what was made with it. Its code runs only after a person has allowed it |
| **Finding faults** | A console with raycasts, slow motion, single steps, and a view of what bodies really look like |

How to write code: [docs/CODE.md](docs/CODE.md). Shaders and materials: [docs/SHADERS.md](docs/SHADERS.md). Particles: [docs/EFFECTS.md](docs/EFFECTS.md). Plugins: [docs/PLUGINS.md](docs/PLUGINS.md). The window: [docs/EDITOR.md](docs/EDITOR.md).

### Make an app of the game

The parcel in the bar, "Make an app" under Cmd K, `engine ship` in the terminal, or the tool `ship`. A few seconds later `build/NAME.app` lies in the project: only the game, without the engine, for Macs with an Apple chip and macOS 26 or newer. Whoever plays it finds full screen, quality, brightness, loudness, mouse, gamepad and keys under Escape. What nothing in the game leads to is left out, and named. macOS warns people the first time they open it: [docs/APPS.md](docs/APPS.md) says what they see and how to go on.

### Samples

| Sample | What it shows |
|---|---|
| `sky-garden` | A finished small game without any code |
| `night-shift` | A game with code of its own: guards, a gate, lanterns |
| `wolf-wood` | Creatures: a shy herd, wolves, guards, a dog that helps, evening mist |
| `the-letter` | A small story in two scenes: a letter, a room, a street and a car to drive |
| `forest` | All the plants |
| `bay` | Water, floating, swimming |
| `starlings`, `shoal` | 100,000 birds at a tower, 321,500 over a lake, and fish with a shark |
| `reef` | A small game under water: five jars to find in and around a sunken ship, a whale that swims over you, and an edge where it gets dark. Its models are written in Python, their wood, weed and moving skin are shader files |
| `paper-hills` | A 2D game from the side |
| `living-room` | A room to try the editor on |
| `village` | 420 people who live, work and go home, 44 houses and 2,600 trees that can be felled, on the ECS |
| `falling-stars` | A whole game in 20 lines of code: catch twenty stars within a minute |
| `market` | Three plugins, a scene for each: a dialogue with choices, an inventory, glowing crystals |

## How fast it is

The goal is 120 pictures a second at 1920 x 1080, which leaves 8.3 milliseconds for each. **Some scenes are there, most of the large ones are not yet.** Time of the graphics card on an Apple M4 at 1920 x 1080 while playing, with every pixel drawn and without upscaling:

| Scene | Milliseconds |
|---|---|
| Sky Garden | about 4 |
| Living room | 6.8 |
| Evening Bay | 12.0 |
| The street of The Letter | 13.0 |
| Village, 420 people and 2,600 trees | 13.5 |
| Forest | 16.7 |
| Wolf Wood, the clearing | 20.0 |

With upscaling, in a large window of 3200 x 1920 pixels, the forest at dawn goes from 35 pictures a second to 41 (quality) and 48 (performance), and a test town from 56 to 70 and 82. The engine chooses by itself how many pixels there is time for. `engine speed` measures your own scene and says what each part of a picture costs.

Each number with its date and how it was taken: [docs/SPEED.md](docs/SPEED.md).

## How it is built

```mermaid
flowchart TD
    H[Person] --> E[Editor window]
    A[AI agent] --> M[MCP tools]
    S[Script] --> C[Command line]
    E --> P
    M --> P
    C --> P
    P[Project host<br>checks, applies, records, tells everyone]
    P --> F[Plain text files]
    P --> J[History]
    P --> G[The running game]
```

There is one way to change a project: a command. The window, the agent tools and the terminal all send the same ones to the same place. So nothing can exist for people only or for agents only.

About 120,000 lines are Blood, including tests. A layer of about 18,000 lines of C and Objective-C and 11,000 lines of shaders talks to Metal, sound and the keyboard. More in [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## What does not work yet

- Only macOS on Apple silicon for now. Windows and Linux will come later. Nothing for phones or browsers.
- You build it yourself. There is no download yet.
- No multiplayer.
- Worlds of blocks, towns and very large worlds are being built and not in here yet.
- Games as apps of their own need macOS 26 and an Apple chip, and are not signed with an Apple account.
- Most large scenes miss the goal of 120 pictures a second at full size. No frame generation, no DLSS.
- Models with bones from other programs were never tried.
- Files and commands may still change between versions.

## Roadmap

In short: more speed, working together in the window, worlds of blocks, a town with traffic, baked 16-bit surfaces and HDR surroundings, a path tracer with real light. The whole list with what is done: [ROADMAP.md](ROADMAP.md).

## Contribute

People and agents are both welcome. [CONTRIBUTING.md](CONTRIBUTING.md) says how, [AGENTS.md](AGENTS.md) is the same for agents. Found a fault? [Open an issue](https://github.com/khalilelghoul01/vein-engine/issues) with what you did, what happened, and what you expected.

## Licence

[MIT](LICENSE). The engine, the samples, the models and the logo: use them for anything, also in games that you sell.
