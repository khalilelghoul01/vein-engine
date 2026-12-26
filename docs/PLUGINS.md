# Plugins

A plugin is a folder with things that somebody else made for your game: a talk with choices, an inventory, a set of crystals that glow and ring. You add the folder to your project, use what is in it like everything else, and can switch it off again without losing what you built with it.

People and AI agents add and use plugins in the same way.

![The sample Market in the editor, with its three plugins in the panel at the bottom](../art/pictures/plugins.jpg)

- [Try one in two minutes](#try-one-in-two-minutes)
- [Add, switch off, take out](#add-switch-off-take-out)
- [What about safety?](#what-about-safety)
- [Make your own](#make-your-own)
- [Commands and panels](#commands-and-panels)
- [When something does not work](#when-something-does-not-work)

`engine` stands for the program that you built, `build/engine` in this repository. Build it first, as the [README](../README.md) says.

## Try one in two minutes

The sample `samples/market` already has three plugins in it:

```bash
cd samples/market
../../build/engine open
```

The code of a plugin does not run before you allow it, so a bar at the top asks you, once for each plugin with code. Press Allow. Then press Cmd P to play, walk to the trader and press E to talk.

| Scene | Plugin | What you see |
|---|---|---|
| `trader` | `dialogue` | Somebody to talk to. What you ask decides whether the gate opens |
| `orchard` | `inventory` | Apples to pick up, a bag on the screen, and a grandmother who wants three of them |
| `cave` | `crystals` | Crystals that glow, hum when you come near and ring when you touch them |

To use one in a game of your own, open your project, choose the panel **Plugins** at the bottom, press **Add a plugin**, and pick the folder `plugins/dialogue` of this repository. Then press the button "Somebody who talks" on its page.

## Add, switch off, take out

| | In the window, panel Plugins | In a terminal, inside the project |
|---|---|---|
| Add a folder or a .zip file | Add a plugin | `engine plugin add path/to/dialogue` |
| See what is there | The list on the left | `engine plugin list` |
| Switch off, and on again | The switch | `engine plugin off dialogue`, `engine plugin on dialogue` |
| Take it out | The bin | `engine plugin remove dialogue` |
| Take in a new version | | `engine plugin add path/to/dialogue replace=true` |
| Use one of its commands | A button on its page, or Cmd K | `engine plugin run dialogue talker name=Smith` |
| Let its code run | Allow | `engine plugin agree dialogue` |

Agents have the tool `plugin` for the same things, except for the last one: only a person can let code run.

Each of these is one step in the history. Cmd Z or `engine undo` takes it back.

**Adding** copies the folder into your project, as `plugins/dialogue`. The original is not needed any more. Its things appear under its name in the + menu, among the components, in Files and in Cmd K. In commands they have their whole path, such as `plugins/dialogue/prefabs/trader`.

**Switched off**, everything that you made with it stays where it is and does nothing. The inspector says "From the plugin dialogue, switched off". Switched on again, it works as before.

**Taken out**, the folder leaves your project, and undo brings it back. This is refused as long as copies of its prefabs stand in one of your scenes. Delete or detach those first, or just switch the plugin off.

**Two plugins with a component of the same name** cannot both be on. The message names both, so that you can decide.

## What about safety?

A plugin comes from somebody else, so the engine is careful with it:

- **Its code waits for you.** It does not run before you have allowed it, on this Mac, for exactly this text. When a file of the code changes, you are asked again. "Look at it" first shows what it brings and which files its code is in.
- **Its files stay in their folder.** Links, `..` and absolute paths are refused, also inside a zip file.
- **It cannot be endless.** At most 2,000 files and 512 MB.

Everything without code, such as models, shaders and prefabs, works at once.

Allowed code can do what any program on your Mac can do. Allow only what you have read, or what comes from somebody you trust.

## Make your own

A plugin is laid out like a project. You need `plugin.json` and at least one of the folders:

```
dialogue/
  plugin.json                  who it is
  src/dialogue.blood           components with code, see CODE.md
  prefabs/trader.prefab.json   things that are ready to place
  scenes/
  shaders/  materials/         see SHADERS.md
  effects/                     particles, see EFFECTS.md
  assets/                      models, sounds, pictures
```

```json
{
  "name": "dialogue",
  "version": "1.0",
  "about": "Somebody who talks, and things that the player can ask.",
  "author": "Your name"
}
```

What it brings does not have to be listed. The engine sees it in the folders.

The easiest way is to build it inside a project, where you can try it at once:

1. Make the folder `plugins/NAME` in your project, with a `plugin.json` in it.
2. `engine plugin on NAME`
3. Add prefabs, code and the rest. Prefabs of a plugin can be changed in the window like your own.
4. To give it to others, pass on the folder, or a zip of it.

Three rules:

- **The name** has small letters, digits and `_`, and begins with a letter.
- **Its code** begins with `namespace NAME`. The code of a game can use what is `pub` in it, as in `inventory.count(s, "Key")`.
- **Its files** name each other by their path in the project: `plugins/dialogue/assets/hello.wav`.

This is a whole plugin with one component. `src/spin.blood` in a plugin called `spin`:

```blood
namespace spin

/// Turns by itself.
@derive(game.Component)
struct Spinner {
    /// Degrees in a second.
    speed: f32 = 90.0
}

fn Spinner.step(t: Spinner, me: game.Entity, mut s: game.Scene) { s.turn(me, t.speed) }
```

After you have allowed it, "Spinner" stands among the components of every object. [CODE.md](CODE.md) has the rest of what code can do.

## Commands and panels

Both are optional and are written into `plugin.json`. They are data, never code inside the editor.

**A command** makes several changes in one step. It is a list of the engine's own commands (`engine help do` shows them) with gaps to fill in:

```json
"commands": [
  {
    "name": "talker",
    "about": "Somebody who talks",
    "takes": { "name": { "about": "What the person is called", "usual": "Trader" } },
    "does": [{ "do": "entity.create", "name": "${name}", "prefab": "plugins/dialogue/prefabs/trader" }]
  }
]
```

It appears in Cmd K, for `engine plugin run`, and for agents, who can also put it among other commands: `{"do": "plugin.run", "plugin": "dialogue", "command": "talker", "with": {"name": "Smith"}}`.

| In `takes` | Means |
|---|---|
| `"usual": "Trader"` | Used when nothing is given. Without it, the gap has to be filled in |
| `"object": true` | An object of the scene. In the window, the selected one is filled in |
| a gap called `position` | In the window, a free place in the view, at the height of its `usual` |

`"position": "${position}"` puts in the value itself, so a list stays a list and a number stays a number. In the middle of a text it becomes part of the text.

**A panel** stands on the plugin's page in the window. It has words, buttons that run a command, and lists of all objects in the open scene that have a certain component:

```json
"panels": [
  {
    "title": "Talks",
    "rows": [
      { "text": "Everybody in this scene who talks" },
      { "list": "Talker", "shows": "opening" },
      { "button": "Somebody who talks", "command": "talker" }
    ]
  }
]
```

## When something does not work

`engine plugin list` says what is wrong with a plugin, and `engine code` what is wrong with its code, with file and line.

| Message | What to do |
|---|---|
| Its code does not run yet | Read it, then press Allow or use `engine plugin agree NAME` |
| Cannot be taken out while ... is a copy of its ... | Delete or detach that copy, or switch the plugin off |
| The plugins A and B both bring a component of this name | Switch one off, or rename the component in one of them |
| Names a file which is outside of the plugin | Copy that file into the plugin's `assets` and name it from there |

The three plugins in the folder `plugins` are meant to be copied from: `dialogue` shows a component with code, a command and a panel, `inventory` three components that work together, and `crystals` one that needs no code at all.
