# Writing code for a game

Most of a game needs no code: put Player, Pickup, Mover and the other components on things. Write code when you want something they do not do.
Code is written in Blood, in files under `src`. You need the Blood compiler, and nothing else.

    engine code new guard     writes src/guard.blood, with a component that works
    engine code               says what is wrong, with file and line

Save the file while the game plays, and the change is in it about a second later. The game goes on from where it is.

## A component of your own

A struct, and a function that runs 60 times a second for everything that has it.

```blood
namespace code

/// Walks to and fro. When it sees the player it runs after them.
@derive(game.Component)
struct Guard {
    /// Metres per second. It runs twice as fast.
    speed: f32 = 2.0
    /// How far it sees, in metres.
    sees: f32 = 8.0
    priv back: bool = false
}

fn Guard.step(mut g: Guard, me: game.Entity, mut s: game.Scene) {
    if s.far(me, s.player) < g.sees && s.sees(me, s.player) {
        s.walk(me, s.at(s.player), g.speed * 2.0)
        if s.far(me, s.player) < 1.0 { s.lose("The guard got you") }
    } else {
        let end = if g.back { s.home(me) } else { s.home(me).plus(6.0, 0.0, 0.0) }
        if s.walk(me, end, g.speed) { g.back = !g.back }
    }
}
```

- Every field has a value to begin with and a comment above it. That is what the window and agents show beside it.
- A `priv` field is the component's memory. It is not shown.
- `g` is the component, `me` the thing that has it, `s` the scene. Leave out what you do not need: `fn Guard.step(mut s: game.Scene)`.
- `fn Guard.start(..)` runs once, before the first step of each.
- Numbers with a point are `f32`: write `2.0`, not `2`. What a function changes has `mut` in front.

This one keeps what was typed. The plates are things called 1, 2 and 3, each with a Body.

```blood
namespace code

/// A door that opens when the player steps on the numbered plates in the right order.
@derive(game.Component)
struct CodeDoor {
    /// The names of the plates, one digit each.
    code: str = "231"
    priv typed: str = ""
}

fn CodeDoor.step(mut door: CodeDoor, me: game.Entity, mut s: game.Scene) {
    if door.typed == door.code { s.go(me, s.home(me).plus(0.0, 3.0, 0.0), 2.0); return }
    for plate in s.touched(s.player) {
        if s.name(plate.who).len() != 1 { continue }
        door.typed.push(s.name(plate.who))
        s.sound("click")
        if !door.code.starts_with(door.typed) { door.typed = ""; s.say("Wrong. Begin again") }
    }
}
```

## The whole game

`start` and `step` without a name in front run for the scene itself. A whole small 2D game: the Player is seen from the side,
and `prefabs/star` has the component Star and a Body of the kind `ghost`, so that a star pushes nobody.

```blood
/// Stars fall from the sky. Catch twenty of them within a minute.
namespace code

@derive(game.Component)
struct Star {
    /// Metres per second.
    speed: f32 = 3.0
}

fn step(mut s: game.Scene) {
    if s.every(0.5) { s.make("prefabs/star", game.at(s.between(-8.0, 8.0), 10.0, 0.0)) }
    if s.points >= 20.0 { s.win("You caught twenty stars") }
    if s.time > 60.0 { s.lose("The time is up") }
}

fn Star.step(star: Star, me: game.Entity, mut s: game.Scene) {
    s.drift(me, game.at(0.0, -star.speed, 0.0))
    if s.far(me, s.player) < 1.0 { s.score(1.0); s.sound("coin"); s.remove(me) }
    if s.at(me).y < 0.0 { s.remove(me) }
}
```

## What a scene can do

Lengths are metres, times are seconds, `y` is up. A place is `game.at(x, y, z)`, with `add`, `sub`, `times`, `plus(x, y, z)`, `long`, `unit`,
`flat`, `mix`, `dot` and `cross`.

| | |
|---|---|
| Find | `s.player`, `s.find("Door")`, `s.all("Coin")`, `s.with<Guard>()`, `s.near(place, 5.0)`, `s.parent(who)`, `s.children(who)` |
| Know | `s.at(who)`, `s.home(who)` where it began, `s.far(a, b)`, `s.front(who)`, `s.name(who)`, `s.there(who)` |
| Move | `s.walk(who, to, speed)`, `s.go(who, to, speed)`, `s.drift(who, speed)`, `s.put(who, place)`, `s.face(who, place)`, `s.turn(who, degrees_per_second)` |
| Creatures | `s.go_to(who, place)` sends a Creature there on its own way, around walls and over bridges. `s.notices(who, whom)` whether it sees somebody now. `s.scare(place, 6.0)` makes all within 6 m run away. `s.path(from, to)` is a way as a list of places. In `s.news`: `noticed`, `arrived`, `lost_way` |
| Flocks | `s.scare(place, 20.0)` startles birds and fish too, and it runs through the whole flock. `s.flock(birds)` tells where the flock of a Swarm is: `at`, `count`, `near` the player, `nearest`, `startled`. A Creature with the name of a Swarm among its `foes` hunts it. In `s.news`: `caught`, with how many in `strength` |
| Push what falls | `s.push(who, faster_by)`, `s.speed(who, speed)` |
| Touch | `s.touched(who)` what began to touch it now: `who`, `at`, `way`, `hard`. `s.touches(who)`, `s.touch(a, b)` |
| Look | `s.sees(a, b)`, `s.ray(from, way, far)`, `s.ray_in("wall enemy", from, way, far)` for groups of a Body, `s.ray_all(from, way, far)` |
| Components | `s.get<game.Light>(who)`, `s.change<game.Light>(who) { mut l => l.intensity = 0.0 }`, `s.set(who, Star {})`, `s.has<Star>(who)`, `s.take<Star>(who)` |
| Make | `s.make("prefabs/star", place)`, `s.remove(who)` |
| Keep | `s.keep("best", s.time)`, `s.kept<f32>("best")`, `s.forget("best")`, `s.save()`, `s.save_as("1")`, `s.load("1")`, `s.saved_games()` |
| Keys on things | `s.ask(door, "Open", "e")`, `s.answered(door)`, `s.clicked(door)`; `s.take<game.Prompt>(door)` takes the key away |
| Signals | `s.send("gate")`, `s.heard("gate")`: the same words as in a Switch or a Mover |
| Keys | `s.keys` held now, `s.pressed` in this step: `right`, `forward`, `jump`, `run`, `use`, `shoot` |
| Time and chance | `s.time`, `s.step`, `s.every(0.5)`, `s.random()`, `s.between(1.0, 6.0)`. The same game gets the same numbers |
| The game | `s.points`, `s.health`, `s.lives`, `s.score(1.0)`, `s.hurt(who, 10.0)`, `s.win("why")`, `s.lose("why")`, `s.enter("scenes/cellar")`, `s.say("Hello")`, `s.says("Smith", "Good evening")` with the name above it, `s.sound("coin")`, `s.burst(me, "explosion")` particles, `s.news` |

Something that is not there does no harm: `s.find` of a wrong name gives `game.NOBODY`, says so once in the console, and all you do with it does nothing.

Places change at once for the code that comes after. What the engine has to do, such as bumping, falling and points, happens in the next step.

**Keeping something for the next time.** The values of your own components, also those with `priv`, are saved with the game and come back with it. What belongs
to no entity goes under a name: `s.keep("best", s.time)`, and later `let best = s.kept<f32>("best") ?? 0.0`. It can be text, a number, `bool`, a place or a list of
them, 64 KB in all. A plain number needs its type: `s.keep("level", 2i32)`. All of it is encrypted on the disk.

The game is saved by a Save in the scene, by a person, or by your code:

```
if s.kept<i32>("doors") == .Some(3) { s.save_as("1") }
for g in s.saved_games() { s.log("${g.slot}: ${g.title}") }
if s.pressed.use { s.load("1") }
```

`s.save()` takes the slot of the scene's own Save. It takes a few pictures, and then `s.news` has `saved`. `s.load("")` goes back to the newest. After loading,
`start` does not run again for what was there already.

**Rays.** Write `if s.ray(from, way, 20.0) is .Some(hit) { .. }` and go on with `hit.who`, `hit.at`, `hit.side` and `hit.far`. The answer is there at once. Behind
it the engine asks for the rays of all things together: a function that asks is stopped, everything it did in this step is undone, and it
runs again with the answer. So nothing happens twice, but ten rays that each depend on the one before take ten rounds. Ask for many at once with
`s.ray_all`. A thing does not hit itself.

## Looking for mistakes

Only whoever makes the game sees these. They stand in the console, and agents get them from `play`.

- `s.log("speed ${speed}")`, `s.warn(..)`, `s.error(..)` take any value, and show the file, the line and whose code it was.
- `s.watch("speed", speed)` shows the newest value instead of 60 lines a second.
- `s.line(a, b)`, `s.arrow(a, b)`, `s.ball(at, radius)`, `s.text(at, "here")` draw into the scene for one step. `s.pen.seconds = 2.0` before them keeps them longer,
  `s.pen.color = game.at(1.0, 0.0, 0.0)` makes them red.
- In the window, the menu under the beetle draws every ray that the code asks for. `code` in the console lists the files and how they are, and
  `code guard` shows what one of them said last. A double click on a file, or on its line in the console, opens it in your own editor.
- A test stands beside the code: `test "two and two" { assert add(2, 2) == 4 }`. `engine code test` runs them all.

A mistake in the code does not end the game: the last version that was in order plays on. When code falls over, or does not come back within two
seconds, the game holds still, says where, and goes on when you have changed it.

## Good to know

- Your code runs in a program of its own. It can neither open files nor use the network, and `extern`, `provide`, `layer` and `unsafe` are not allowed in it.
- Several files are one program. Each begins with `namespace code`.
- A new field gets its value to begin with, everything else stays. A field with another name is a new field.
- Code that somebody else wrote does not run before you agreed once: look through `src`, then `engine code agree`, or Allow in the window.
- After `s.enter` the code of the other scene begins, with the values that stand there. What has to come along is kept with `s.keep`.
- `engine describe` says which components do nothing yet.

## For whoever builds the engine: one more word for `s`

Neither the terminal nor agents show this part. A word is a wish, which the engine fulfils at the beginning of the next step, or a question, whose
answer is there at once. Say first in one sentence what a person would write, such as `s.scare(place, 6.0)`.

**A wish** takes one line in each of five places:

1. `play/outside.blood`: a kind of `Ask`, and in `Game.answer` what it does. This works and is tested without any code of a game.
2. `game/wire.blood`: the next number, and `WISHES` one higher. Raise `LINES` too.
3. `game/NAME.blood`, a file of your own that begins with `namespace game`: the word itself. Its comment is what people read.

   ```
   /// Frightens every Creature within `far` metres of a place.
   pub fn Scene.scare(mut s: Scene, place: Vec3, far: f32) { s.out.push(SCARE); put_spot(mut s.out, place); put_number(mut s.out, far) }

   /// Bursts into particles where the entity is.
   pub fn Scene.burst(mut s: Scene, who: Entity, kind: str) { if s.wish(BURST, who) { put_text(mut s.scratch, kind); s.wished(who) } }
   ```

   With an entity it is always `s.wish(..)`, `s.scratch` and `s.wished(who)`: then it also works for what `s.make` made in the same step.
4. `code/wishes.blood`, in `wish_of`: read it in the same order as it was written, and give back the `Ask`.

   ```
   game.SCARE => { let at = vec(m.spot()); .Scare { at, far: m.number() } }
   game.BURST => { let of = m.word(); .Burst { of, kind: m.text() } }
   ```
5. The table above, in this file.

**A question** has its number under Questions in `game/wire.blood`, and its answer in `answer_to` in `code/questions.blood`: a list of `play.Struck`, which arrives in
the word as a list of `Hit`. A way is a list of places:

```
/// The way from one place to another around everything solid, or nothing when there is none.
pub fn Scene.path(mut s: Scene, from: Vec3, to: Vec3) -> Vec<Vec3> {
    let q: Vec<u8> = [WAY]
    put_spot(mut q, from); put_spot(mut q, to)
    s.learnt(q).map { h => h.at }
}
```

```
game.WAY => { let from = vec(m.spot()); g.path(from, vec(m.spot())).map { p => play.Struck { of: NONE, at: p, normal: math.Vec3.ZERO, far: 0.0 } } }
```

Then `VEIN_WRITE=1 blood test code` writes the package into the engine, and `blood test code` says what is missing. Both want `VEIN_RUN` to name a
folder for tests. Do not copy `game/parts.blood` and `code/carried.blood` from an older copy of the engine: bring `core/` and `game/` up to date first, and
write the two again. An engine with an old copy says so, and runs no code at all. A component of the engine needs none of this: `s.get`, `s.change` and `s.set` know every one that stands in `core/`.
