# Particles and effect files

`Particles` makes fire, smoke, steam, sparks, embers, dust, rain, snow, splash, leaves, confetti, bubbles, magic, electric, explosion and burst. Each kind looks right as it is:

    engine do component.add entity=Torch type=Particles set.kind=fire set.size=0.3

## Changing one

These numbers are 1 as usual, so 2 is twice as much and 0 is none.

| Field | What it changes |
| --- | --- |
| `amount` | how many there are |
| `speed` | how fast they fly |
| `life` | how long each one lives. Twice the life is twice as many at a time |
| `scale` | how large each one is |
| `grows` | how much smoke, steam and dust swell |
| `spread` | how far apart they fly |
| `gravity` | how strongly they are pulled down. 0 floats, below 0 falls up, smoke sinks above 2 |
| `swirl` | how much the air whirls them about |
| `bounce` | how high sparks jump off what they hit |
| `light` | how strongly fire, flashes, sparks and magic light up what stands around. Sparks and embers also light each place that they fly past |

`trail` is how many seconds of their way sparks and embers leave behind them as a glowing line: 0.3 for a comet, 1 for fireworks. `drifts` is wind in metres per second, such as `[1.5, 0, 0]`: smoke leans, flames bend, rain falls aslant. `size` is how wide the place is where they begin, in metres. `from` is its form: `point`, `ball`, `box`, `disc`, `ring`, `line`, `cone`, `surface`, or `usual`. With `surface` they begin all over the model of the entity itself, and its upper sides more than what hangs below: a burning log, a glowing sword, dust on a statue. It goes along with somebody who walks, and with cloth in the wind. Then `size` is how large the flames are, not how wide the fire is. They fly along the y of the entity, so turn the entity to aim them.

## Your own picture or model

`picture` names an image of the project, such as `assets/heart.png` (PNG, JPEG or WebP, see-through where it is empty). Each of them shows it and flies as the kind does: hearts with `bubbles` rise and sway, with `leaves` or `confetti` they tumble and stay on the ground, with `fire` or `magic` they glow. A project can have 31 such pictures.

`model` names a model as `Mesh` does, such as `cube` or `assets/coin.glb`. Each of them is such a piece in the light and shadow of the scene, bounces off what it hits and comes to rest: stones with `burst`, coins with `splash`, hail with `rain`. There are at most 2000 of them for each Particles.

    engine do component.add entity=Chest type=Particles set.kind=splash set.model=assets/coin.glb set.life=2 set.signal=opened

`shader` names a file in `shaders/` as `Mesh` does, and `settings` changes its values: its function then says for every point of a small square what is there. It gets the picture and the colour in `s`, `p.uv` on the square, `p.age` from 0 at its birth to 1 at its end, and `p.chance`, another number for each one. `s.opacity` is what one sees of it, `s.glow` its own light. Up to four in one picture, and not together with `model`. [SHADERS.md](SHADERS.md) says how to write one.

    /// A ring of light that opens and fades.

    /// The light of the ring.
    light: #66ccff

    Look surface(Look s, Place p, Settings my) {
        float far = length(p.uv - 0.5) * 2;
        float ring = ramp(0.12, 0.0, abs(far - p.age * 0.85));
        s.glow = my.light * ring * 6;
        s.opacity = ring * (1 - p.age);
        return s;
    }

`scale` 1 is 10 cm wide for all three, `color` colours them, `bounce` is how high pieces jump. Fire, flash and smoke are left out then: put them beside it as another layer of an effect file, see below.

Rain and snow are everywhere around the camera, so of these only `amount`, `size`, `speed`, `scale`, `swirl` and `drifts` change them.

## When it begins

Without a `signal` it goes on all the time. An explosion or a burst then repeats itself. With a `signal` it waits for that word: `burst`, `explosion`, `splash`, `confetti` and `electric` happen once each time, the others begin and go on.

Some come by themselves in a game: dust under hard landings, under things that fall over and under what breaks, sparks from metal, drops where somebody falls into water, a blast for every `Blast`, a flash where a `Shooter` shoots and where the shot hits, a puff from an enemy that is hurt by something else.

In code: `s.burst(me, "explosion")`, or with a file `s.burst(me, "effects/blast.effect.json")`.

## Several together

An effect file puts layers together, each with its own time and place. It is `effects/NAME.effect.json`, and `Particles.effect` names it:

```json
{
  "about": "A barrel that blows up and leaves a fire behind",
  "again": 7,
  "layers": [
    {"name": "boom", "kind": "explosion", "size": 0.8},
    {"name": "second", "kind": "explosion", "size": 0.35, "at": [0.9, 0.2, 0.4], "after": 0.35},
    {"name": "fire", "kind": "fire", "size": 0.9, "after": 0.5},
    {"name": "smoke", "kind": "smoke", "color": [0.25, 0.24, 0.23], "at": [0, 1.3, 0], "after": 0.9}
  ]
}
```

A layer takes every field of `Particles` except `signal` and `effect`, and these:

| Field | What it is |
| --- | --- |
| `name` | for you, and for messages about mistakes |
| `at`, `turn` | where it is, seen from the entity, in metres and degrees |
| `after` | seconds after the effect begins |
| `lasts` | seconds in which new ones are born. 0 goes on for ever |

- An effect has 1 to 16 layers. The size of the entity makes the whole effect larger or smaller.
- `again`: without a signal, layers that end begin again after so many seconds, 5 as usual. Layers that go on for ever always burn then.
- With a signal, layers that end begin anew each time, and those that go on for ever begin with the first one. In a saved game only those are still there.
- Begun with `s.burst`, layers that go on for ever end after 3 seconds.

## Effects that come with the engine

`effects/blast.effect.json`, `bonfire`, `cauldron`, `chimney`, `diver`, `fireflies`, `fireworks`, `gas`, `geyser`, `heal`, `leaves-red`, `petals`, `portal`, `sandstorm`, `sea-snow`, `torch`, `volcano` and `waterfall` need no file:

    engine do component.add entity=Torch type=Particles set.effect=effects/torch.effect.json

To change one, put a file with the same name into `effects/`. It goes first.

`petals` and `leaves-red` fly with the wind that moves the grass, up to about 35 m around the entity. Put it where the camera is, or under the player when they walk far.

`diver` belongs at the mouth of a diver and `sea-snow` at the camera. Under water, `bubbles` are air and no soap: they mirror the light at their rim and are gone at the surface.

In the window, the effect files of the project stand in Files with a picture. Drag one into the view, or choose any of them in the row `Effect` of a Particles.

## Changes and mistakes

Files are read again as soon as they are saved, also while the game plays. With a mistake in it, an effect stays as it was, and the window says what is wrong. `engine code check` looks at all of them.
