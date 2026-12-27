# Shaders and materials

A shader file changes how a surface looks: `shaders/lava.shader` is lava. A material file keeps a finished look for many things: `materials/gold.material.json` is gold, and when it changes, everything made of it changes.

## Use one

In the window: choose a thing, then Shader in its Mesh. Its settings appear below, each with a line that says what it does.

In the terminal, and for agents:

    engine describe shaders                                 all of them
    engine describe shaders/lava.shader                     the settings of one
    engine do component.set entity=Rock type=Mesh set.shader=shaders/lava.shader 'set.settings={"heat": 8}'

A setting that nobody set has the value from the file. `null` for a setting takes it out again.

These come with the engine, so they work without a file in the project:

| File | What it is |
| --- | --- |
| `lava` | glowing rock under a crust that breaks open |
| `glass` | bends what is behind it, clear or milky |
| `ice` | cracks, bubbles and frost, and one sees into it |
| `force_field` | six-sided cells that light up where something touches them |
| `hologram` | a picture made of light, with lines and flicker |
| `burning` | the thing burns away, with embers at the holes. `gone` goes from 0 to 1 |
| `cloth` | threads and a fine sheen, from linen to velvet |
| `skin` | light under the surface, pores, a soft shine |
| `wax` | wax, soap, and marble with `veins` |
| `car_paint` | flakes under a clear coat |
| `drawn` | two flat tones and a black line, as in a drawn film |
| `snow` | snow on whatever looks upwards, over the look that the thing has |
| `wet_ground` | puddles, a dark wet edge, and rings while it rains |
| `rock` | layers, cracks and moss on any form, without seams |
| `portal` | a round whirl of light for a plane |
| `land` | the ground of a Terrain with mountains: crowns, layers of rock, grass and snow, each where it belongs. Such a Terrain has it by itself |

A file of the same name in the project is used instead of the engine's.

## Write one

    /// Stripes that run up the thing.

    /// The colour of the stripes.
    color: #ff8800
    /// How fast they run, in metres per second. From 0 to 5.
    speed: 0.5

    Look surface(Look s, Place p, Settings my) {
        float stripe = step(0.5, fract(p.at.y * 4 - p.time * my.speed * 4));
        s.color = mix(s.color, my.color, stripe);
        s.glow = my.color * stripe * 0.3;
        return s;
    }

At the top are the settings: a line with `///` that explains it, then the name and its value. A value is a number, `true` or `false`, a colour such as `#ff8800`, or three numbers such as `[0, 1, 0]`. "From 0 to 5." in the explanation gives the slider its ends. Up to 31 settings. Do not call one `color`: the thing has a Colour of its own already, and two of them stand under each other.

Below is one function in Metal's language. `s` is the surface as it would be without the shader, with the colour and picture of the thing. Change what you want and give it back.

What you can change in `s`:

| | |
| --- | --- |
| `color` | what it gives back of the light: red, green, blue |
| `metallic`, `roughness` | 0 to 1, as in a Mesh |
| `glow` | light of its own. More than 1 shines over its edges |
| `normal` | which way the surface looks |
| `opacity` | 0 is a hole, 1 is there |
| `open` | 0 is deep in a crease, 1 is free |
| `through` | sunlight that comes out on the other side of something thin, as with leaves |
| `inside`, `reach` | light that went into something thick and comes out again beside the shadow, as with wax and skin: its colour, and how many metres it goes. Lamps with shadows do it exactly, others roughly |
| `drawn`, `shade`, `ink` | `drawn = true` paints two tones: `color` in the light and `shade` away from it, with a line of `ink` pixels |
| `clear`, `bend`, `blur` | in a file with the line `see-through`: which colours come through, how many metres of glass bend what is behind, and 0 clear to 1 milky |

What glows also lights what is around it, with its light on the whole: lava makes the wall behind it orange. That follows its settings, but not the time: a light that flickers does not make the room flicker. Give it a Light of its own when it should throw a clear shadow.

What you know from `p`: `at` (the place on the thing, in metres, it moves with the thing), `world` (the place in the scene), `normal`, `uv`, `eye` (the way to the eye), `facing` (1 where one looks straight at it, 0 at its edge), `far` (metres to the eye), `time` (seconds), `chance` (0 to 1, another one for each thing), `pixel` (how many metres one pixel covers), `back` (the side turned away), and in a see-through file `behind` (metres to the next thing behind it).

`Particles` wear a shader too, one square for each of them: `p.uv` is the place on it, `p.age` goes from 0 when it is born to 1 when it is gone, and `p.chance` is another number for each. `shape` does nothing there. docs/EFFECTS.md has an example.

Words that help:

| | |
| --- | --- |
| `noise(p)` | soft chance from -1 to 1, about one hill on every metre |
| `hills(p)`, `mountains(p, layers, p.pixel)` | the same, `.w` is how high, `.xyz` is the slope. `mountains` adds finer hills on top and leaves out what is too small to see |
| `cells(p)` | cells as in dried mud: how far to the middle, how far to the border, a chance for each cell. On a plane, with a `float2`, it costs a third |
| `hexes(p)` | cells with six equal sides, on a plane |
| `leaned(normal, p, slope, high)` | leans the normal along a slope from `hills(p.at)`. Without `p` for a slope from `hills(p.world)` |
| `ramp(a, b, x)` | from 0 to 1 while `x` goes from `a` to `b`, soft at both ends |
| `hot_color(heat)` | 0 is dark, 0.5 is red, 1 is yellow |
| `chance(p)`, `chances(p)` | one or three numbers from 0 to 1, always the same for the same cell |
| `turned(p, angle)` | turns a `float2` |
| `in_scene(p, way)`, `on_thing(p, way)` | a direction on the thing as one in the scene, and back |

A second function moves the corners, for flags, jelly and snow. Shadows follow it. The built-in forms get many corners and slightly round edges for it by themselves, so nothing tears open. A model of your own needs enough corners.

    float3 shape(float3 at, Place p, Settings my) {
        return at + p.normal * 0.05 * sin(p.time * 3 + at.y * 10);
    }

`see-through` on a line of its own, above the settings, makes it glass: it is drawn after everything else, and throws no shadow of its own colour.

## What happens when you save

The file is compiled in the background, in a third of a second to a second, and until then everything looks as before. The first time, that is the usual surface. macOS keeps what was compiled, so the next start is quick, and nothing is put into `.engine`.

With a mistake, the usual surface is drawn. The mistake stands in the window under Problems and in the console, with its line. `engine code check` finds mistakes in all shaders and materials without drawing anything, and `engine look` tells about those in the scene.

Time stands still while nothing plays, so that two pictures of the same scene are the same.

## Materials

    {
      "about": "Old gold.",
      "color": [1.0, 0.71, 0.29],
      "metallic": 1,
      "roughness": 0.25
    }

The fields are those of a Mesh from `color` to `settings`, with the same meaning. A thing uses it with `material` in its Mesh, and then its own fields from `color` to `settings` do not count.

In the window: right click a thing, then "Make a material". It writes the file and the thing uses it. In Files each material is a ball that wears it. Drag the ball onto another thing, and that one uses it too. Choose any thing that is made of it and change its colour, roughness or settings on the right: that changes the material, so everything made of it changes too. Undo and redo go through scenes and materials in the order you changed them. When somebody else changed the file since, it stays as they left it.

### Pictures of a surface

A thing with a `picture` takes the finer pictures of the same surface along by their names, as every library of textures has them: beside `bricks.png` those are `bricks_normal.png`, `bricks_rough.png`, `bricks_ao.png`, `bricks_metal.png`, `bricks_height.png`, or three in one, `bricks_arm.png`. `maps` names others, `none` leaves them out. `relief` says how strongly they show. With a picture of the height one sees down into the joints.

Without pictures, `wear` and the names of models still give bark, stone, plaster, wood and thatch a grain of their own.

## What it costs

A shader costs what its function costs, for each pixel that it covers. `cells` in space is the dearest word: use it once or twice. `mountains` costs by its layers. What light does with the surface costs the same as always, except for see-through ones, which are lit once more for each layer of glass. Numbers are in SPEED.md.
