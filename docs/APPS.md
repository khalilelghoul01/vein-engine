# A game as an app of its own

`engine ship` makes an app out of your project. Whoever plays it needs neither the engine nor Blood nor Homebrew: everything is inside the app.

- [Make one](#make-one)
- [Give it to others](#give-it-to-others)
- [What the player can set](#what-the-player-can-set)
- [What goes in](#what-goes-in)
- [When something does not work](#when-something-does-not-work)

## Make one

| Where | How |
|---|---|
| In the window | The parcel at the top, or "Make an app" under Cmd K |
| In a terminal, inside the project | `engine ship` |
| As an agent | The tool `ship` |

A few seconds later `build/NAME.app` lies in your project. By default it has the name of the project, begins with the main scene, and wears a picture of that scene as its icon. You can say it otherwise:

```bash
engine ship name="Wolf Wood" icon=art/icon.png scene=scenes/level-2
```

It runs on Macs with an Apple chip and macOS 26 or newer.

## Give it to others

Compress the app in the Finder (right click, Compress) and pass on the zip. The app can lie in any folder.

**What they see the first time.** macOS says that the app was not opened, because Apple could not check it for malware: it is not signed by a developer whom Apple knows. They click Done, open System Settings, Privacy & Security, scroll down to Security, click Open Anyway beside the name of the game and confirm it. After that it opens like every other app.

They should do this only if they trust the person they got the game from, so say in your message who you are and what they will see.

To spare them this, you need a paid account as an Apple developer. Put its name into `SIGNER` in `ship/bundle.blood`, where the two commands for Apple's check stand too. Nobody has tried this with Vein Engine yet.

## What the player can set

Under Escape: full screen or a window, the quality of the picture in three steps, upscaling, brightness, loudness of music and sounds, speed and direction of the mouse, a gamepad, and every key. Cmd F also switches between full screen and a window.

Settings and saved games lie in the player's own `Library/Application Support`, in a folder with the name of the game. A new version of your game with the same name finds them again.

## What goes in

Everything that can be reached from the first scene: other scenes, prefabs, models, pictures, sounds, materials, shaders, effects, your code and that of your plugins. What nothing leads to stays out, and `engine ship` lists it. If your code puts the name of a file together from parts, write the folder as one piece, as in `"prefabs/"`, and all of that folder goes along.

All files lie in one, with a sum over each part. If it was damaged on the way, the game says so instead of starting.

## When something does not work

| Message | What to do |
|---|---|
| This project brings code, and nobody on this Mac has agreed to run it yet | Look through `src`, then press Allow in the window or use `engine code agree`. Only a person does this |
| This plugin brings code, and nobody on this Mac has agreed to run it as it is now | The same with `engine plugin agree NAME`, or switch the plugin off |
| ... is named in ... and is not in the project | Put the file there or take the name out. The game plays without it |
| This engine was built without the program that plays finished games | Build it with `tools/make_app.sh` |
