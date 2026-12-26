# Milestone 0 results

2026-12-25, Blood 0.0.23, Apple M4, macOS 26.3, 100 Hz display.

## Decision: continue in Blood

All five experiments pass. The rule asked for at least four.

| # | Experiment | Result |
|---|---|---|
| 1 | Cube through SDL3, in a window and without one | **Pass.** Same picture; the only differing pixels are the window's rounded corners |
| 2 | 3D picture inside Blood's `ui`, with right and middle buttons | **Pass, with a newer `ui`.** Version 0.0.23 delivers only the left button |
| 3 | Generated storage, 10,000 entities | **Pass.** Every value matches after save and load, no unsafe code |
| 4 | Restart with state | **Pass.** Works after adding and after removing a field |
| 5 | Agent moves the cube and sees it | **Pass.** Claude Code did it alone in 10 seconds |

## Measurements

| What | Time |
|---|---|
| Draw the cube without a window and copy it back, 960x600 | 0.5 ms |
| Drawing plus copying inside the editor window, 1800x1200 | 2.9 ms of a 10 ms frame |
| Same at 2560x1440 | 3.4 ms |
| Save about 9,000 entities with five component types (885 KB) | 4 to 9 ms |
| Load them again | 2 to 4 ms |
| Edit a component to new picture on screen, world kept | 3.3 to 3.5 s |
| Edit code only to new picture | 1.6 s |
| Time with no game window during that restart | 0.5 s |
| Broken edit refused, old game still running | 0.6 s |
| Agent screenshot, 640x400 | 4 ms |

The editor window held the display's full 100 frames a second at all three sizes tried. These are
numbers for one cube on one machine. They show that the approach costs little, not how a full scene
will perform.

## Experiment 5, precisely

- Claude Code (command line, Opus 5.5) got only the goal: move the cube clearly to the left and check it.
- It took a picture, read the position, set x from 0 to -2, took a second picture and described it
  correctly. Four tool calls, 10 seconds in all, no help.
- Bad requests (unknown entity, unknown component, wrong type) are refused with a clear reason. This was
  checked separately with a script.

## What we learned

1. **`ui` must be pinned to commit `d04d1ba` until the next release.** That commit already contains the
   mouse button fix, so no private patch is needed. The mouse was tested with events placed in the app's
   own queue, not with a hand on a mouse.
2. **"No window" on macOS still needs a logged-in desktop session.** SDL finds a GPU only through its
   normal macOS video driver; its "offscreen" and "dummy" drivers find none.
3. **Set `BLOOD_CC=/usr/bin/clang` on this Mac.** The Swift toolchain's `clang` comes first on the path
   and Blood refuses its headers when building `ui`.
4. **SDL must be told to stop on internal errors.** Otherwise it opens a dialog and waits for a click,
   which would freeze an agent.
5. **The state file handles changed fields by itself.** A new field takes its default and a removed one is
   skipped. A renamed field would lose its value, so renames need a rule.

## Not proven here

- HLSL shaders: the experiments used Metal shaders directly, because the converter is not installed.
- Models, shadows, many objects, physics and sound.
- Linux and Windows.
- Adding or removing a whole component type during a restart. The code reports it, but it was not run.

## Run it again

The code is in `experiments/m0`. It is throwaway and not the start of the engine.

```bash
cd experiments/m0 && export PATH="$HOME/.blood/bin:$PATH" BLOOD_CC=/usr/bin/clang && blood test
```

```bash
blood build viewer.main --release -o viewer-app && ./viewer-app
```
