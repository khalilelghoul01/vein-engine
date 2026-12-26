# Contribute

Thank you. People and agents are both welcome, and are held to the same rules.

## The quickest way to help

- **Make a small game** and tell us where you got stuck. Problems of beginners are worth the most now.
- **Report a fault.** Say what you did, what happened, what you expected, your Mac and your macOS. `engine look` gives you a picture for it, and the console (Cmd J) says what it knows.
- **Pick something** from the [roadmap](ROADMAP.md). For anything larger than a day, open an issue first, so that nobody builds the same thing.

## Set up

```bash
curl -fsSLO https://github.com/anomalyco/blood/raw/HEAD/tools/install/install.sh && sh install.sh
brew install sdl3
git clone https://github.com/khalilelghoul01/vein-engine.git && cd vein-engine
export PATH="$HOME/.blood/bin:$PATH" BLOOD_CC=/usr/bin/clang
blood check          # is everything right, in seconds
tools/make_app.sh    # the engine and the app, in minutes
```

Blood 0.0.23 is pinned in `workspace.blood`, and Blood fetches that version by itself. New to Blood? [docs/BLOOD-NOTES.md](docs/BLOOD-NOTES.md) lists what cost us time.

## Test

```bash
blood test physics        # one package
blood test                # all of them
tests/run_all.sh          # the whole program: crashes, two at once, abuse
```

We test what would hurt: lost work, wrong numbers, broken saved games. A test that only repeats the code is not needed.

## What a change needs

1. **It works for both.** A new ability is a component or a command, so the window, the terminal and agents have it at once.
2. **It says what it is.** Every field has a comment that somebody who has never seen the engine understands. It is shown in the inspector and to agents.
3. **It refuses well.** A wrong value gets a message that names the field, the reason and the way out.
4. **It is fast.** If it draws or runs every step, say what it costs, measured, in [docs/SPEED.md](docs/SPEED.md).
5. **It was tried in a real scene.** For anything one can see, add a picture to the pull request.

After changing a component in `core/`, anything in `game/`, or `docs/CODE.md`, write the generated files again:

```bash
VEIN_WRITE=1 blood test code
```

## Style

- Short words. `far`, `sees`, `walk`, rather than `computeDistanceTo`.
- Comments say why, or what a thing means. Not what the next line does.
- One thing per file, and files that can be read in one go.

## Licence

What you contribute is under the [MIT licence](LICENSE), as everything here. Only send work that you may give away, models and pictures included.
