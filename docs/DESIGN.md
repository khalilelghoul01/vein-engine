# The design from before the first line of code

> [!NOTE]
> This is the plan that Vein Engine began with, kept because it explains why things are the way they are. How the engine is really built is in [ARCHITECTURE.md](ARCHITECTURE.md). The largest differences: physics and sound became our own instead of Jolt and miniaudio, model files are read by our own code, shaders are written in Metal instead of HLSL, and the game plays inside the editor.

## 1. What we are building

A game engine with an editor, in the spirit of Unity, where **agents and humans are equal users**.
Anything a person can do in the editor, an agent can do through tools. Anything an agent can do, a
person can do in the editor. Both can work on the same project at the same time.

Version 1 can make and ship a small 3D or 2D game on macOS:

- scenes, entities, components, prefabs
- a renderer with lights, shadows and materials, plus sprites and text
- physics, input, sound, animation
- game code written in Blood, reloaded while you work
- an editor for humans, tools for agents, one shared history

Not in version 1: consoles, asset store, multiplayer, visual scripting, terrain tools, mobile, browser.

## 2. The central idea

**There is one way to change a project: a command.** The editor, the agent tools, the command line
and tests all send the same commands to the same place.

```
  Human                Agent                Script / CI
    |                    |                      |
  Editor             MCP tools              Command line
    |                    |                      |
    +---------- commands and queries -----------+
                         |
                   Project host
       check -> apply -> record -> tell everyone
                         |
        +----------------+----------------+
        |                |                |
   Project files      History          Player
   (plain text)    (undo, who, why)  (the running game)
```

What follows from this:

- **No editor-only features.** The editor has no private route into the data.
- **No agent-only features.** Every agent action shows up in the editor as it happens.
- **Everything can be undone**, whoever did it.
- **Everything can be tested without a window**, since a test sends commands too.

### The parity rule

A feature is finished only when it works in three places: as a command, as an editor control and as
an agent tool. A single registry lists every command and its three entry points. An automated check
fails when one is missing. This rule is what keeps the promise true after a year of work.

## 3. Main decisions

| Area | Decision | Why |
|---|---|---|
| First platform | macOS on Apple Silicon | Blood's best supported desktop. Linux next, Windows when Blood support stops being experimental |
| Editing and playing | Two separate programs | A crash in game code never takes the editor or unsaved work with it |
| Editing data | Generic documents checked by schemas | The editor can open any game without loading its code |
| Running data | Typed storage generated from the game's components | Fast, and avoids unsafe memory code |
| Files | Plain text, stable ids, fixed ordering | Agents read them, Git merges them, and they survive a change of language |
| Graphics, windows, gamepads | SDL3 and its GPU layer | One C library covers Metal, Vulkan and Direct3D 12, and can render with no window (on macOS a logged-in desktop session is still needed) |
| Shaders | HLSL, converted by SDL_shadercross | Supported by the same project, not tied to Blood |
| Physics | Jolt through the `joltc` C interface | Mature, MIT licensed, deterministic. Can lock bodies to a plane for 2D |
| Sound | miniaudio for playback and 3D sound | Small C library. Blood's `audio` package can generate effects |
| Models | glTF through cgltf | The common open format, small C library |
| Editor interface | Blood's own `ui` package, pinned to a commit | Native, GPU drawn, testable without a window |
| Agent protocol | MCP through Blood's own `mcp` package | Works with Claude Code, Codex and others, and can return screenshots |
| Code reload | Save the game state, restart the player, restore | Survives changes to components. Faster in-place reload comes later |

### Why not Blood's own `gpu` package

It defines an interface and a simulator, with no real driver behind it. At v0.0.23 a render pass takes
one colour target and has no depth target, and the interface has no texture samplers. 3D needs both.
Our graphics layer is hidden behind one Blood service, so we can switch if `gpu` grows up.

## 4. The parts

| Part | Job |
|---|---|
| **Project host** | Owns the open project. Checks and applies commands, keeps history, notifies everyone |
| **Editor** | The human interface. Contains a host |
| **Player** | Runs the game, with or without a window |
| **Command line** | `engine <command>`, for terminals, scripts and CI |
| **MCP front** | `engine mcp`, started by the agent's app, connects to the host |

**Exactly one host per project.** The editor carries one. When no editor is open, the first agent or
script starts a host with no window. A lock file holds the claim. If the editor opens while a
windowless host is running, that host saves, hands over, and the agents reconnect to the editor's
host with the same session. Local connections use a Unix socket readable only by the current user.

### Code packages

```
vein-engine/
  core/       ids, math glue, schemas, diagnostics       (no dependencies on the rest)
  doc/        scenes, prefabs, project files, validation
  command/    command registry, transactions, history
  host/       project host, sessions, events, file watching
  runtime/    world storage, schedule, time, input, save states
  render/     graphics layer and renderer
  physics/    Jolt behind a Physics service
  sound/      miniaudio behind a Sound service
  asset/      importers and cache
  player/     the game program
  editor/     human interface
  agent/      MCP tools and observations
  cli/        command line
  native/     C libraries and small C shims, the only folder that touches C
  vendor/ui/  pinned copy of Blood's ui with our patch
```

Dependencies point one way: `editor`, `agent` and `cli` use `host`; `host` uses `command`; `command`
uses `doc`; `doc` uses `core`. `runtime` never depends on the editor, so shipped games contain none
of it. Only `native/` may use unsafe memory access.

## 5. Project data

```
my-game/
  project.json          name, engine version, Blood version, settings
  scenes/level-1.scene.json
  prefabs/enemy.prefab.json
  assets/robot.glb      original files, never modified
  assets/robot.glb.meta.json   id and import settings
  src/                  game code in Blood
  tests/                game tests
  .engine/              cache, history, logs (not in Git)
```

- **Entity:** a permanent random id, a name, a parent and a set of components.
- **Component:** plain data with a schema, such as `Transform`, `Mesh`, `Light` or your own `Health`.
- **Prefab:** a small scene you can place many times. Each copy stores only its differences.
- **Scene file:** one entity per block, sorted by id, keys in a fixed order. Moving one object changes
  a few lines, so Git merges cleanly when a human and an agent edit different objects.

Names are for people. Ids are for references, so renaming never breaks a link.

### How the editor learns about your components

You write a normal Blood struct. `@derive` generates its JSON reader and its schema. Every code build
writes `schema.json`, which the host loads. The inspector builds its fields from it, and agents read it
to learn what a component accepts. The editor therefore needs no game code in memory.

If a component is renamed or removed, its saved data is kept and marked as unknown. It is never dropped
silently.

## 6. Commands

A request holds one or more commands that succeed or fail together:

```json
{
  "session": "agent-7",
  "label": "Add a patrol enemy",
  "base_revision": 412,
  "dry_run": false,
  "commands": [
    { "do": "entity.create", "as": "$enemy", "name": "Guard", "prefab": "prefabs/enemy" },
    { "do": "component.set", "entity": "$enemy", "type": "Transform", "set": { "position": [4, 0, 2] } }
  ]
}
```

The answer holds the new revision, the created ids, what changed, and any problems. A problem names the
field, the reason and a suggested fix, because an agent acts on the text it gets back.

| Family | Commands |
|---|---|
| Project | create, open, settings, validate |
| Scene | create, open, save, delete |
| Entity | create, duplicate, delete, rename, reparent |
| Component | add, set, remove, reset |
| Prefab | create, place, apply differences, detach |
| Asset | import, reimport, move, delete, set options |
| Code | create file, edit, check, test, build |
| Play | start, pause, step, send input, save state, restore, stop |
| History | list, undo, redo, compare, restore |
| Selection and view | select, focus, move the editor camera |
| Notes | pin, answer, resolve |
| Ship | build a standalone game |

`dry_run` checks everything and reports the changes without making them.

### Working at the same time

- **Different fields never conflict.** A human can move an object while an agent changes its colour.
- **Same field:** if it changed after `base_revision`, the request is refused and returns the current
  value. Nobody overwrites work they have not seen.
- **Dragging:** while a human drags an object, that field is held for them. Agents get "held by human"
  and can retry. The drag becomes one history entry on release.
- **Undo** works per person or agent. Undoing your change never removes someone else's. If a later
  change touched the same field, undo stops and shows both.
- **Files edited outside the engine**, by a text editor or Git, are noticed, checked and recorded as an
  external change. A broken file keeps the last good version in use and shows the error.

### History and crash safety

Each change is written to an append-only journal before it is confirmed: who, when, why, what, and how
to reverse it. After a crash, the host replays the journal. Scene files are written to a temporary file
first and then swapped in.

## 7. The agent side

### Tools

About fifteen broad tools, not one per command. A long tool list costs the agent attention, so the
detail sits behind `describe`.

| Tool | Purpose |
|---|---|
| `project_overview` | Scenes, assets, components, current errors, who is working |
| `describe` | Exact fields and examples for any command, component or asset type |
| `query` | Find entities by name, component, value or area, with paging |
| `apply` | Send commands, or test them with `dry_run` |
| `history` | List, compare, undo, redo |
| `code_check`, `code_test`, `build` | Run Blood and return structured errors |
| `play` | Start, pause, step by frames, stop, save and restore state |
| `input` | Press keys, move the mouse, use a gamepad, replay a recording |
| `observe` | See the game, described below |
| `playtest` | Run a script of steps and checks, and report what passed or failed |
| `asset_import` | Bring in a file and report its size, materials and animations |
| `logs`, `profile` | Messages, crashes, frame time, memory |
| `notes` | Read and answer notes left by humans |

Agents can edit game code with their own file tools. The host watches the folder, so both routes work.

### How an agent sees the game

A screenshot alone is not enough to act on. `observe` returns up to three views of the same frame:

1. **Picture:** from the game camera or any viewpoint.
2. **Labelled list:** every visible entity with its id, screen position, distance and how many
   of its pixels show. It comes from a hidden render where each entity has its own colour, so it matches
   the picture exactly.
3. **State:** chosen component values, recent events, collisions.

### How an agent tests its own work

The game advances only when asked, in fixed steps, with a known random seed and scripted input. An
agent can therefore run a full check with no window, using `playtest`:

```
play start scene=level-1 seed=1
input hold=D frames=120
observe entity=Player fields=[position, health]
expect position.x > 5 and health == 100
```

The same script can be saved in `tests/` and run by a human or by CI.

### Rights

By default **agents have the same rights as humans**, including code, builds, deletion and undo. Safety
comes from history, crash isolation and visibility, not from locks. Each project can switch an agent to
one of two calmer modes:

| Mode | Behaviour |
|---|---|
| **Full** (default) | Changes apply immediately |
| **Propose** | Changes wait as a preview that a human accepts or rejects |
| **Read only** | Can look, run and test, cannot change |

Two honest limits. Game code runs as a normal program with the user's rights, so it is not a sandbox.
And the engine controls only its own commands: an agent that also has a terminal has whatever rights
that terminal has.

Text found in assets, logs and notes is returned to agents marked as project content, so it is not
mistaken for instructions.

## 8. The human side

A familiar layout, because people already know it from Unity:

- **Hierarchy** on the left, **viewport** in the centre, **inspector** on the right
- **Project files** and **console** at the bottom
- **Play, pause, step** at the top
- **Activity** panel: who is doing what, live, with one-click undo per change

Specific to working with agents:

- An object touched by an agent is briefly highlighted, with the agent's name in the hierarchy.
- "Follow" moves the viewport to where an agent is working.
- "Pause agents" holds all agent changes until released.
- A note can be pinned to an object or a place in the scene ("this door should open slowly"). Agents
  read it with the object's id and position, and answer in the same thread.
- The command palette lists every command from the registry, so everything is also reachable from the keyboard.

Agents run in their own app (Claude Code, Codex or another) and connect through MCP. The engine ships
with no AI provider, account or key inside.

### Known gap in Blood's `ui`

Version 0.0.23 delivers only the left mouse button on desktop. An editor needs right and middle buttons
for menus and camera movement. Commit `d04d1ba` already fixes this, and milestone 0 confirmed it on
macOS, so we pin `ui` to that commit until the next release. No private patch is needed.

### Showing 3D inside the editor

The renderer draws offscreen, and `ui` shows the picture in an image slot. The first version copies the
pixels each frame, which works through a public `ui` call. On macOS `ui` can also accept a Metal
texture or a shared surface directly, which removes the copy. Measured in milestone 0: drawing and copying cost about
3 ms a frame at 1800x1200, so we start with it.

In version 1, Play opens the game in its own window. Showing the running game inside the editor comes
later, because the two are separate programs.

## 9. The running game

### Loop

1. Read input for this step.
2. Run game systems at a fixed 60 steps per second.
3. Step physics.
4. Run systems that react to collisions.
5. Draw, blending between the last two steps so motion stays smooth on any screen.

### Storage

You declare the components your game uses. A generator creates the storage: one packed list per component
type, plus an index from entity to position. Loading, saving and lookup by name are generated too.

```blood
@derive(engine.World)
pub struct GameWorld {
    transforms: engine.Column<Transform>
    bodies: engine.Column<Body>
    health: engine.Column<Health>
}
```

This is a sketch, not tested code. Proving that Blood's generator can do it is part of milestone 0.

### Game code

Systems are plain functions. Blood makes a function list the outside services it uses, such as `Input`,
`Time`, `Random`, `Physics` or `Sound`. Tests swap in fake ones, so game logic runs without a window,
sound or a real clock.

### Repeatable results

Fixed steps, one seeded random source, recorded input and a fixed system order. Version 1 promises the
same result **for the same build on the same machine**. Matching results across different processors
is not promised, because small number differences are possible.

### Reloading code

1. Code changes. The host runs a check, and errors appear in the editor and to agents.
2. The build runs while the old game keeps playing.
3. The player saves its world by component and field name.
4. The new player starts, loads that state and continues.

New fields get their default value and removed fields are reported. If the new version crashes, the state
file is still there and the old version can be started again. Blood also has an in-place reload image
(`--emit dylib`), which may be added later for small changes.

## 10. Rendering

Version 1 is a straightforward renderer that looks good, not a research project:

- physically based materials with the standard glTF set of textures
- one sun with cascaded shadows, plus point and spot lights
- sky lighting, fog, tone mapping, anti-aliasing
- skinned animation
- sprites, text and a simple in-game interface
- drawing many copies of one mesh in a single call
- the hidden id picture used by both human clicking and agent observation

Frame work is described as a short list of passes, each naming what it reads and writes, so adding a
pass does not disturb the others.

**First target:** 60 frames per second at 1080p on the M4 with 2,000 visible objects, one shadowed sun
and 16 lights. This is a goal to measure against, not a measured result.

## 11. Assets

Import turns a source file into a fast engine format, stored in a cache named after the content and
settings. Unchanged files are never imported twice, and deleting the cache is always safe. Import runs
in a separate process, so a damaged file cannot crash the editor.

Version 1 reads glTF, PNG, JPEG, WAV, OGG and TTF.

## 12. Testing

Only what protects the promises above:

- **History:** random sequences of commands, then undo everything, must give back the same project.
- **Crash safety:** stop the host at random moments, and no confirmed change may be lost.
- **Parity:** every command has an editor control and an agent route.
- **Two at once:** a simulated human and agent edit together, and no change is lost silently.
- **Repeatability:** the same recording gives the same final state.
- **Pictures:** a few reference scenes compared with a tolerance.

Blood's property testing and simulated scheduling suit the first four well.

## 13. Risks

| Risk | What we do |
|---|---|
| **Blood changes often.** Five releases between 22 and 25 December | Pin one version. Upgrade on purpose, on a branch, with the tests above |
| **Its ownership checker has known gaps** | Separate player process, journal, no custom unsafe code outside `native/` |
| **Blood is abandoned or goes another way** | Files, shaders and C libraries do not depend on Blood. The code would need porting, the games' data would not |
| **Editor needs more from `ui` than it offers** | Tested in milestone 0: 3D picture and all three mouse buttons work |
| **Agents know little Blood**, since it is so new | Ship templates, worked examples and Blood's own agent skill with every project |
| **`joltc` is a small third-party project with no releases** | Pin a commit and keep it behind the Physics service. Box3D is a plain C alternative to watch, now at v0.1.0 |
| **Scope grows toward all of Unity** | Each milestone ends with a playable result, and the list in section 1 is the limit |

Milestone 0 exists to test the riskiest assumptions cheaply. If two of its checks fail, the right move is
to keep this design and build it in another language. The design does not depend on Blood.

## 14. Sources

Read directly in the Blood repository: `README.md`, `docs/targets.md`, `docs/guide/{ffi,ui,concurrency,perf}.md`,
`docs/compiler-workflow.md`, `.github/SECURITY.md`, `pkg/{gpu,ui,mcp,math,audio,shader,watch}`, `std/{hot,meta}`.

- Blood: https://github.com/anomalyco/blood
- SDL: https://github.com/libsdl-org/SDL and https://github.com/libsdl-org/SDL_shadercross
- Jolt: https://github.com/jrouwe/JoltPhysics and https://github.com/amerkoleci/joltc
- miniaudio: https://github.com/mackron/miniaudio
- cgltf: https://github.com/jkuhlmann/cgltf
- Box3D: https://github.com/erincatto/box3d

Milestone 0 compiled and ran the parts listed in [M0-RESULTS.md](M0-RESULTS.md).
