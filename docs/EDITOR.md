# The editor

Open `build/Vein Engine.app`, or type `engine open` in a project. Everything is saved at once, and every change can be undone.

## Keys

| To | Do |
|---|---|
| Look around | Right mouse button, with W A S D Q E to fly. Middle button, or Shift and scroll, to shift the view |
| Select, move, turn, scale | Q, W, E, R. Cmd-click or a box for several |
| Show the selection | F |
| Put a model in the scene | Import it, then drag it out of Files |
| Play, pause, one step | Cmd P, Shift Cmd P, Opt Cmd P. The loudspeaker beside them makes the game silent |
| Hide or lock something for yourself | The eye and the lock in the list on the left, or H and Cmd L. The game still shows it |
| Do anything else | Cmd K |

On keyboards with another order of letters, the keys for walking are at the same places: Z Q S D on a French one.

## Fill a scene

The + over the list has a group "Nature": hills, a mountain valley, forest, meadow, sea, mist and more, ready to walk into. Everything in it is made of components, which you also find under "Add component":

| Component | Makes | First thing to change |
|---|---|---|
| `Water` | A sea to the horizon, a pool to swim in, or a river | `waves`, `clear` |
| `Fog` | Fog, mist or haze with real shafts of light | `kind`, `thick` |
| `Plant`, `Scatter` | A tree, or a whole wood, meadow or field of rocks | `kind`, how many |
| `Terrain` | Hills one can walk on, or mountains: everywhere with `peaks`, or each at a place of its own with `mountains` | `height`, `hills`; for mountains a `size` of 3000 to 10000 |
| `Trail` | A path or a road over a Terrain, level from side to side, with a gap for a bridge where it meets water | `points`, `width` |
| `Swarm` | A flock of birds or a shoal of fish, up to a million | `model`, `count` |
| `Animated` | A person or an animal that walks, runs, sits and waves by what it really does. With `Rig` also for models without bones | `Mesh.model`: `man`, `woman` and hundreds of others by a number (`man-12`, `woman-7`), the doll `person`, `wolf`, `dog`, `deer`, `stag` |
| `Creature` | An enemy, a guard, a shy deer, a herd, a friend. It finds its way by itself | `mind`, or rules in words: `sees player: chase` |
| `Passage` | A door to another scene. Points, keys and lives go along | `scene` |
| `Minimap`, `Marker` | A small map, and signs on it. In open land with `look` set to `paper` it is ink on torn paper: hills, water and trails, drawn from the land itself | `reach`, `look`, `symbol` |
| `Panel`, `Text`, `Button`, `Bar` | Menus, words, buttons, and bars for health or time. A `Bar` with `look` set to `brush` is one stroke of a dry brush | `at`, `shows`, `look` |

`engine describe` lists every component, and `engine describe Water` explains one with all its fields.

## Light and camera

A low sun makes the best pictures and the most faults. What to do about each:

| What is wrong | What helps |
|---|---|
| What lies in the shade is black | `Sky.light` at 2 or 3: more soft light, and the sky itself stays as it is |
| The whole picture has one colour | A `Finish` with less of it. The box of a `Finish` counts for the camera, and the last one in the list wins, so keep the boxes of films small |
| A dark strip lies on the land or on a lake | It is the shadow of something far away that is cut off. `Mesh.shadow` off, for example for mountains at the horizon |
| The end of the land shows as a line from high up | A `Fog` with a `top` higher than the camera, or a wider `Terrain` |
| Everything is lit alike and flat | An HDR picture in `Sky.picture`: its light comes from where it is bright. Or a lower sun |
| Far mountains look near | `Sky.clear` lower: 25,000 m is a clear day, 8,000 a hazy one |
| Grass or flowers hide a small player | `Player.over` looks from higher up. High plants bend aside for the camera by themselves |
| Trees stand between the camera and the player | Nothing to do: their trunks fade there, and they never push the camera away. Walls and rocks do |

In a film low plants lie down before the lens, and signs, bars and prompts fade away until it is over. A `Panel` that has a `signal` stays: that is how words and credits come into a film. To see a film quickly, `engine play film=look.mp4 frames=2` records two pictures a second.

## Find faults

Cmd J opens the console. The game writes there what happens, with warnings for what cannot work, and you can type. `help` lists everything. The most useful:

| Type | To |
|---|---|
| `Door` or `Player.position` | See the values, also while the game runs |
| `Sun.intensity = 3` | Change one |
| `ray Player Door`, `ray Player down` | See what is between two things, drawn in the view |
| `show shapes`, `rays`, `numbers`, `names`, `ways`, `speeds` | See what things really bump into, pictures per second and so on. The ladybug at the top has the same as switches |
| `show costs` | What each part of the picture costs right now, on the graphics card and the processor, and the memory |
| `speed 0.25`, `step 10`, `pause` | Slow motion, single steps |
| `watch Player.position` | Keep a value in sight |

A `Ray` component does the same inside a game: a laser that hurts, a trip wire, a guard's eye, with mirrors.

## Keep a game for the next time

Put a `Save` on any object. The game is then kept at every checkpoint, every so many seconds, and when a button with `save` is pressed. After losing, "Last save" goes back to it. In the console: `save 1`, `load 1`, `saves`, `forget 1`.

Saved games are encrypted, and refused when somebody has changed them. The one before is kept as well. Without a password, whoever may read your files on this Mac could still find the key. With `password` switched on nobody can, but a forgotten password cannot be helped. Give it in the console with `password` and the words. It is not shown and not kept.
