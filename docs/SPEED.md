# What things cost

The goal: a picture at 1920 x 1080 is ready in **8.3 milliseconds** on an Apple M4. That is 120 a second.

| What | Milliseconds of the graphics card | When |
|---|---|---|
| Sky Garden, the whole picture | 3.9 | 26 December 2026 |
| Forest, the whole picture | 4.9 in the middle, 6.5 at most | 26 December 2026 |
| Wolf Wood, the whole picture | 5.7 | 26 December 2026 |
| Evening Bay, the whole picture | 16.9 (10.9 without its water) | 26 December 2026 |
| 100,000 starlings, moving and drawing | 1.0 to 1.8 more than one | 26 December 2026 |
| 1,000 people in a crowd | 0.2 to 0.6 | 26 December 2026 |

**Corrected on 26 December 2026, 09:40:** Sky Garden, Forest and Wolf Wood above were measured with `stage/speed`, a small program that only draws the scene. The real window in Play (`engine open`, version 0.3, 1920 x 1032, all pixels) needs more. Own time of the graphics card per picture, standing and walking: Wolf Wood 9.7 and 10.1, Evening Bay 6.3 and 6.5 (others used 19 to 24 % of the card), Sky Garden 4.0 and 3.9, Forest 8.9 and 9.0, Shoal 11.1 and 8.4 (beside many other programs, so upper limits). One cause in the Forest: the window puts itself together 1.67 times for each picture, which costs about 2 ms and is being changed. Wolf Wood is still being looked at.

**Clusters for everything, 27 December 2026, 01:20 to 01:35.** Version 26 against version 27, 1920 x 1080, every pixel, in turn, by a stopwatch of its own (begin and end of the card's jobs as Metal tells them, middle of 300 to 500 pictures). Other programs used the card as well, so compare the columns and not the days.

| Scene | Version 26 | Version 27 |
|---|---|---|
| Town, turning | 19.6 ms | 16.1 ms |
| Town, walking | 17.6 ms | 14.1 ms |
| Village, turning | 15.8 ms | 13.6 ms |
| Village, walking | 15.8 ms | 13.5 ms |
| Village green | 14.9 ms | 14.0 ms |
| Clearing in the wood | 20.1 ms | 20.0 ms |
| Forest | 16.6 ms | 16.7 ms |
| Street | 12.7 ms | 13.0 ms |
| Evening Bay | 12.0 ms | 12.0 ms |
| Living room | 6.9 ms | 6.8 ms |

Triangles per picture: town 2.0 million to 0.36 million, its shadows 4.0 to 1.3 million; village 4.6 to 1.0 million, its shadows 0.6 to 0.18 million. Memory: town 1363 to 1622 MB, because its models are there whole and as clusters; village 1170 to 1179, forest 1196 to 1210 MB.

What did not help: to let loose pieces go from afar (window sills, ledges). It halved the triangles of the farthest forms only, 0 to 3 % where a picture is, and took twice as long to cut.

**Upscaling, version 28, 27 December 2026, 12:40.** The finished app, hidden window of 3200 x 1920 pixels, middle of 150 pictures, one after the other. `Camera.upscaling` written into the scene:

| Upscaling | Pixels each way | Town | Forest at dawn |
|---|---|---|---|
| `off` | 100 % | 17.9 ms, 56 a second | 29.0 ms, 35 a second |
| `full` | 100 % | 20.1 ms, 50 a second | |
| `quality` | 67 % | 14.3 ms, 70 a second | 24.2 ms, 41 a second |
| `balanced` | 59 % | 13.3 ms, 75 a second | |
| `performance` | 50 % | 12.1 ms, 82 a second | 21.0 ms, 48 a second |
| `auto` | 50 % here, by our own way | 11.1 ms, 90 a second | 20.3 ms, 49 a second |

MetalFX itself takes longer the larger the finished picture is. At 1920 x 1080 it takes as long as our own way, at 3200 x 1920 about 1.5 ms longer. So it gives the better picture, and the fewer pixels give the speed. That is why `auto` leaves it out where a large picture is late.

How close to the exact picture, while walking, 1280 x 720 (dB, more is closer), 67 % each way, our own way and MetalFX: street 33.1 and 33.9, clearing 32.6 and 34.2, town 30.4 and 31.8. With 50 % in the town 30.4. Then fine stripes far away flicker (zebra crossings), at 67 % they do not.

`engine speed` puts a clock around every part. That slows down our own way more than MetalFX, so it shows a larger gain than there is. Compare upscaling in the window.

**The clock was wrong until version 26:** a pass with nothing to do got a beginning from long before, and up to 5 ms were counted that nobody needed, in scenes without mirrors under "reflections, smooth things". Tables from before are too high there, and too low for the steps next to it.

Below is the diary behind these numbers: each part when it was measured, on what, how busy the Mac was, how many, and how. It also keeps what did not help. Newest last within each part.

Measure yourself: `engine speed scene=NAME` plays a scene without a window and prints what each part of a picture costs, on the graphics card and the processor, with the memory. In the editor the same table is live under the beetle, Costs.

## Flocks, 26 December 2026, 01:05 to 01:12

Apple M4, 1600 x 1000, dusk scene of `render/flock_demo`. The Mac was very busy with other work: load 30 to 47 on 10 cores, and others used the graphics card too, so these are upper limits and must be measured again on a quiet Mac.

Milliseconds of each part on its own (`RENDER_TIMES=1`, the parts run one after another, about 0.15 to 0.3 ms of each is the waiting itself). First the best tenth, then the middle of 200 pictures:

| starlings | flocks (moving) | swarms (choosing what is seen) | things (drawing, with the land) |
| --- | --- | --- | --- |
| 1 | 0.30, 0.78 | 0.67, 1.37 | 1.21, 4.66 |
| 10,000 | 0.53, 1.12 | 0.90, 1.66 | 1.30, 5.04 |
| 100,000 | 0.83, 1.79 | 0.57, 1.25 | 0.77, 2.26 |
| 250,000 | 1.23, 1.88 | 0.69, 0.99 | 1.00, 1.31 |
| 1,000,000 | 3.88, 5.42 | 1.32, 1.97 | 2.57, 3.20 |

Again at 01:12, load 30, one starling against 100,000: flocks 0.23 against 0.77, swarms 0.36 against 0.58, things 0.51 against 0.77 (best tenth). So 100,000 cost about 1.0 ms more than one, or 1.8 ms more by the middle numbers.

Processor, a whole call for a picture, best tenth: 31 microseconds without a flock, 37 with 100,000. The middle, 164 against 424, is mostly waiting for the busy Mac and is not settled yet.

The first picture of a flock of 100,000 works out four seconds ahead of time, which took 296 ms once.

## Plants

Scene: 2,000 trees of 5 kinds, 6,000 plants under them, 100,000 tufts of grass, standing at eye height, 1600x1000, all pixels worked out. Program: `stage/speed`, with `RENDER_TIMES=1` for the parts. Goal: plants 3 ms, the whole picture 8.3 ms. None of these is a quiet measurement yet.

| Date | Step | Load | Leaves drawn, in batches of 16 | Shadows | Things | Choosing | Whole picture, middle |
|---|---|---|---|---|---|---|---|
| 2026-12-26 01:02 | real leaves, every tree | 34 | 445,911 | 9.1 (10th of 100) | 23.7 (10th of 100) | 2.6 (10th of 100) | 67 |
| 2026-12-26 01:09 | fewer twigs, coarser leaves in shadows | 26 to 34 | 190,649 | 9.4 (10th of 100) | 18.0 (10th of 100) | 2.2 (10th of 100) | 52 |
| 2026-12-26 01:18 | far trees as pictures from 115 pixels of height on | 34 | 125,555 | 3.2 least | 7.2 least | 0.8 least | 18.8 |
| 2026-12-26 01:18 | the same scene without plants | 34 | 0 | 0.04 | 0.7 | 0 | 10.6 (sum of the least of each part; with plants that sum is 22.8) |
| 2026-12-26 02:09 | `samples/forest` with its ground, 13 kinds, 9 Scatters, still camera | 15 to 18 | 205,976 | 2.7 | 8.2 | 0.8 | 23.3 (21.3, 23.3, 23.9) |
| 2026-12-26 02:09 | the same, crowns that stand behind others with fewer and larger leaves | 15 to 18 | 164,471 | 2.8 | 7.8 | 0.7 | 23.5 (22.7, 23.5, 28.6): no gain beyond the noise |
| 2026-12-26 02:09 | the same without the leaves that the camera sees; twigs, and leaves in shadows, are there | 19 to 21 | 92,946 | 2.0 | 2.1 | | without leaves for the eye 5 to 6 ms less, but why is open: the card was at 100 % with other programs when that was looked at more closely (02:50), so none of these rows can tell what a part really costs |

The card was much busier with other programs in the first two rows than in the last two, so only the number of leaves can be compared across all of them.

## Sea, 26 December 2026, 01:08 to 01:33

Apple M4, 1600 x 1000 at full size, scenes of `render/water_demo`. The Mac was very busy: load 25 to 41 on 10 cores, and others used the graphics card too.

What each part costs on its own, 01:08, load 35, from the difference between doing it once and 21 times in one picture:

| milliseconds | eye, 1.7 m above a sea of 0.8 m waves | lagoon, all shallow, with the net of light | storm |
| --- | --- | --- | --- |
| waves: four layers of 256 x 256, with foam | 0.16 | 0.33 | 0.10 |
| shape: which pixel shows which wave | 0.32 | 0.20 | 0.17 |
| mirror: one ray for every 2 x 2 pixels | 0.14 | 0.18 | 0.13 |
| light | 0.13 | 0.23 | 0.17 |
| together | 0.75 | 0.94 | 0.57 |

The whole picture as in a game, middle of 160 pictures, 01:17, load 35: 3.9 without water, 6.2 with the sea (eye), 6.5 in the storm and 6.5 against the sun, the last two with the checks of the graphics system switched on. So the sea costs about 2.3 there, more than its parts, and must be measured again on a quiet Mac. Between 01:32 and 01:36 the card was so full of other work that the same pictures took 6 to 90: those numbers say nothing.

Processor, a whole call for a picture, middle: 0.45 without water, 0.71 with it. Most of that is waiting for the busy Mac.

## Fog, mist and shafts of light, 26 December 2026, 01:21

Apple M4, 1600 x 1000, scenes of `render/air_demo`, nothing else in them that costs much. The Mac was very busy: load 27 on 10 cores, and others used the graphics card too.

Milliseconds of graphics time that the fog adds to a picture of a window. Measured in one run of 400 pictures, in which every fourth picture did one part six times instead of once; the difference divided by five is what that part costs, without the waiting. Best tenth, then best third:

| scene | cells | sun shafts | smoothing | over the picture | together |
| --- | --- | --- | --- | --- | --- |
| field, fog as far as one sees | 0.28, 0.31 | 0.39, 0.46 | 0.05, 0.06 | 0.20, 0.22 | 0.92, 1.05 |
| room with two windows | 0.28, 0.32 | 0.27, 0.30 | 0.05, 0.05 | 0.11, 0.12 | 0.72, 0.80 |
| night with eight lamps, four of them beams | 0.42, 0.45 | none | none | 0.21, 0.23 | 0.63, 0.68 |

Limit: 1.0. A scene without Fog pays nothing. The banks with uneven tops came after these numbers and are not measured yet.

## Creatures, 26 December 2026, 01:10 to 01:33

Apple M4, processor time, release build. The Mac was very busy: load 19 to 46 on 10 cores, so the best tenth of the steps says more about the work than the middle does.

| what | how much | load | milliseconds |
| --- | --- | --- | --- |
| 200 creatures of all characters among 80 walls on 90 x 90 m, 900 steps, creatures alone | test of `play` | 29 to 31 | 0.087 best tenth, 0.238 middle |
| the same, the whole game step | | 29 to 31 | 0.144 best tenth, 0.343 middle, 18.1 for the first one, which makes the maps |
| the map of ways, 100 tiles of 12.8 m with hills and 300 walls | `mind/demo` | 19 to 22 | 41 in all, 0.41 for each tile, at most 1.36 in one step |
| a crate of 1 m comes or goes | in the map after 1 step | 19 to 22 | 0.158, worst 0.9 |
| a way of 70 m | 200 of them | 19 to 22 | 0.037 on average, dearest 0.27 |
| 200 walkers | on the map, against `World.walk` | 19 to 22 | 0.028 against 1.57 |

Limits: 1 ms a step for 200 creatures, 50 ms until a changed scene is in the map. Single steps took 58 to 77 ms on the busy Mac. Whether those are ours is not known: it has to be measured again on a quiet one.

## Flocks again, with rays, 26 December 2026, 02:08

Apple M4, 1600 x 1000, scenes of `render/flock_demo`. New since 01:12: every bird looks ahead at what is in its way with one ray per step, a second one keeps it out of walls, hunters, fish. Load 15 to 25 on 10 cores, and others used the graphics card too.

Milliseconds of each part on its own as above: best tenth, then the middle of 160 pictures.

| scene | flocks (moving) | swarms (choosing what is seen) | things (drawing, with all else in the scene) |
| --- | --- | --- | --- |
| 100,000 starlings | 0.59, 0.79 | 0.43, 0.58 | 0.55, 0.72 |
| 100,000 starlings among towers | 0.63, 1.05 | 0.42, 0.63 | 0.50, 0.81 |
| 250,000 starlings | 1.13, 1.61 | 0.61, 0.85 | 0.82, 1.15 |
| 1,000,000 starlings | 3.11, 4.89 | 1.15, 1.52 | 2.00, 2.50 |
| 30,000 fish, near the camera | 0.40, 0.59 | 0.47, 0.61 | 1.71, 2.04 |

The first picture of a flock of 100,000 now takes 9.8 ms instead of 296, measured at 01:24.

## Particles, sparks, embers and dust, 26 December 2026, 02:22

Apple M4, 1600 x 1000, release build, scenes of `render/dust_demo`, `RENDER_TIMES=1`. Load 15 to 16 on 10 cores, and others used the graphics card too. Milliseconds of each part on its own, waiting included: best tenth, then the middle of 120 pictures. So many are alive at once, worked out from births per second and how long they live, not counted.

| scene | alive | particles go (birth, movement, one ray each against everything) | particles found (choosing, light, fog) | particles drawn |
| --- | --- | --- | --- | --- |
| `many`, 20 effects | 10,000 | 0.26, 0.38 | 0.34, 0.53 | 0.45, 0.62 |
| `many`, 20 effects | 100,000 | 0.39, 0.49 | 0.56, 0.70 | 1.40, 2.14 |
| `many`, 20 effects | 1,000,000 | 0.96, 1.15 | 2.21, 2.55 | 11.40, 14.33 |
| `sparks`, one grinder | about 1,000 | 0.25 to 0.32, 0.55 to 0.73 | 0.44 to 0.65, 0.96 to 1.63 | 1.14 to 2.29, 4.57 to 10.35 |
| `embers`, one fire | about 390 | 0.26 to 0.33, 0.57 to 1.03 | 0.41 to 0.46, 0.95 to 1.55 | 0.44 to 1.56, 3.42 to 4.08 |

The single effects were measured two or three times and vary with what others did on the card: `settling`, which is always the same work, took 1.3 to 2.1 in the best tenth of those runs and 0.96 to 1.07 next to `many`, measured at 02:09. They have to be measured again on a quiet Mac. A scene without particles pays nothing.

Limit: 1.0 for one usual effect in all three parts together. 100,000 at once take 2.35 in the best tenth: most of it is drawing, many small bright streaks on top of each other.

### Fire, smoke and steam, 26 December 2026, 03:25 to 03:40

Same Mac, 1600 x 1000, release build, scenes of `render/dust_demo`. The card's own time of our commands (not the waiting), each scene on its own, with our other programs waiting. `others`: how much of the card everything else still used. Milliseconds, best tenth, then the middle of about 52 pictures. One run each, so a difference of 0.1 says nothing.

| scene | others | load | go | found, sorted, light | drawn | all three |
| --- | --- | --- | --- | --- | --- | --- |
| `fire`, camp fire from 6 m | 68 % | 20 | 0.01, 0.03 | 0.08, 0.09 | 0.28, 0.32 | 0.39, 0.55 |
| `near`, the same from 1.5 m | 15 % | 16 | 0.01, 0.02 | 0.08, 0.10 | 0.40, 0.56 | 0.50, 0.68 |
| `fires`, torch, bowl and a large fire | 70 % | 26 | 0.02, 0.02 | 0.11, 0.17 | 0.43, 0.73 | 0.57, 0.93 |
| `smoke`, a column in the sun | 15 % | 17 | 0.00, 0.02 | 0.12, 0.12 | 0.64, 0.66 | 0.77, 0.79 |
| `steam`, above a pot | 15 % | 24 | 0.00, 0.01 | 0.10, 0.12 | 0.36, 0.39 | 0.48, 0.53 |

All are below the limit of 1.0. Not in it: the lamp of each fire and its shadow, which belong to the lamps. Not comparable with the table above, which has the waiting in it. Not measured: a camera inside of smoke.

### Rain, snow, explosion and the others, 26 December 2026, 04:24 to 05:06

Measured in the same way, one run each of 38 to 45 pictures. All parts of the particles together, milliseconds, best tenth and middle.

| scene | others | alive | best tenth | middle |
| --- | --- | --- | --- | --- |
| `rain`, everywhere around the camera | 15 % | 25,000 drops, one ray each per fall | 0.52 | 0.54 |
| `snow`, the same | 15 % | 57,000 flakes | 0.58 | 0.60 |
| `explosion`, size 1 from 13 m | 15 % | about 300 | 0.43 | 0.48 |
| `magic` | 15 % | about 200 | 0.53 | 0.54 |
| `splash`, without an end | 18 % | about 1,000 | 0.35 | 0.39 |
| `electric` | 18 % | about 25 | 0.21 | 0.32 |
| `confetti`, without an end | 95 % | about 700 | 0.18 | 1.03 |
| `bubbles` | 18 % | about 40 | 0.08 | 0.11 |
| `leaves` | 15 % | about 190 | 0.06 | 0.08 |
| `burst` | 15 % | about 55 | 0.03 | 0.04 |

The middle of `confetti` says more about the other programs than about us. The numbers alive are worked out from the kinds, not counted.

In the window, with `rain` over the whole scene, a fire, a roof and 26 trunks at 1500 x 900 while playing: a picture every 7.2 ms, slowest 11.3, graphics card 6.4 (100 pictures, while other programs drew too).

Of more than 40,000 small things those that are thinner than a pixel stand for others, brighter for that. `many` with 100,000, old and new in turns, 27 pictures each, others 19 %, with 30,000 instead of 40,000: old 2.79 and 2.08, new 0.87 and 1.30 in the best tenth; old 4.68 and 2.87, new 0.99 and 1.66 in the middle. With 40,000: see the next table.

### Roofs, wind, trails and pieces, 26 December 2026, 05:40 to 06:45

Measured in the same way (1600 x 1000, one run each of about 27 pictures). All parts of the particles together, milliseconds, best tenth and middle.

| scene | others | load | best tenth | middle |
| --- | --- | --- | --- | --- |
| `many`, 100,000 alive, from 40,000 on those thinner than a pixel stand for others | 32 % | 17 | 1.27 | 2.08 |
| `roof`, smoke that spreads below a roof | 19 % | 20 | 0.53 | 0.86 |
| `wind`, fire and smoke in wind | 19 % | 21 | 0.47 | 0.76 |
| `near`, fire close to the camera | 19 % | 17 | 0.46 | 0.85 |
| `trails`, sparks that leave lines | 20 % | 15 | 0.28 | 0.41 |
| `pieces`, stones and coins that bounce | 20 % | 18 | 0.09 | 0.10 |

The drawing of pieces belongs to the swarms and is not in the last line. `many` is still above the limit of 1.0 and has twenty effects at once.

A camera in the middle of thick smoke took 9.93 and 11.70 (others 25 %, load 25), so smoke there was far over the limit. The next part mends that.

### Many small ones, thick smoke and shaders of a project, 26 December 2026, 08:50 to 10:50

Measured in the same way (1600 x 1000, all parts of the particles together, milliseconds, best tenth and middle). Before and after were measured in turns while the card was held, so that both had the same others beside them.

| scene | others | load | best tenth | middle | before |
| --- | --- | --- | --- | --- | --- |
| `many`, 100,000 alive | 19 % | 50 | 0.79 | 0.84 | 1.19, 1.35 |
| `many`, 1,000,000 alive: moved 0.72, found 2.19, drawn 3.04 | 17 to 22 % | 16 to 27 | 5.95 | 7.01 | 14.57, 18.03 |
| inside of thick smoke | 17 to 22 % | 16 to 27 | 1.50 | 1.55 | 9.93, 11.70 |
| `roof`, smoke that spreads below a roof | 17 to 22 % | 16 to 27 | 0.38 | 0.49 | 0.53, 0.86 |
| `sparks`, one grinder | 17 to 22 % | 16 to 27 | 0.62 | 0.93 | not comparable |
| `burning`, a ball on fire, a sparkling box and a steaming barrel | 17 to 22 % | 16 to 27 | 0.45 | 0.51 | new |

For 1,000,000 the three parts were added up here, their best tenths and their middles. Its numbers from before had the waiting in them, so that line flatters the new ones.

What made the difference: small round things and streaks have a shader of their own that knows nothing else, those thinner than a pixel stand for others, and smoke that fills the picture is drawn in fewer, larger dots. Fewer lights from sparks changed nothing.

Not below 1.0: a camera inside of thick smoke, and a million at once.

## Water: pool and sea, 26 December 2026, between 03:25 and 03:35

Apple M4, 1600 x 1000, release build, scenes of `render/water_demo`, each measured while no other program of ours drew (`card alone`, but other programs still used 18 to 64 % of the card). Milliseconds of one part, from the difference between doing it once and 21 times in the same picture, so without waiting.

| scene | waves | waves made in pools | surface | mirror | light | together |
| --- | --- | --- | --- | --- | --- | --- |
| `pool`, 512 x 512 waves, balls that float | 0.40 | 0.36 | 0.65 | 0.26 | 0.85 | 2.52 |
| `lagoon`, clear water over sand and stones | 0.18 | 0 | 0.74 | 0.29 | 1.21 | 2.41 |
| `storm`, waves of 5 m | 0.26 | 0 | 0.62 | 0.12 | 0.78 | 1.78 |
| `eye`, sea at eye level | 0.23 | 0 | 0.73 | 0.15 | 0.35 | 1.46 |

Limit: 2.0. The pool and the lagoon are above it.

The same after the light on water was made cheaper, measured the same way between 05:01 and 05:16. Other programs used 15 to 19 % of the card, and 79 % while the waves of `eye` were measured.

| scene | waves | waves made in pools | surface | mirror | light | together |
| --- | --- | --- | --- | --- | --- | --- |
| `pool` | 0.33 | 0.26 | 0.53 | 0.29 | 0.71 | 2.12 |
| `lagoon` | 0.32 | 0 | 0.63 | 0.25 | 0.85 | 2.05 |
| `eye` | 0.26 | 0 | 0.65 | 0.20 | 0.34 | 1.44 |
| `below`, the eye under water, with beams of sunlight | 0.24 | 0 | 0.52 | 1.14 | 2.06 | 3.96 |

From above, water is at the limit or just over it. From below it costs twice as much as it should.

On one core, earlier in the same night on the busy Mac: the waves of the sea for one step 0.098, 50 moving things in a pool 0.019, 1,600 heights in the sea 0.367 and in a pool 0.172. For 50 things that float with 8 points each that is about 0.19 in the sea and 0.06 in a pool. Limit: 0.3.

## Creatures, second part, 26 December 2026, 03:31

Apple M4, release build, `mind/speed`: 3,000 steps of a game without a window. It counts the time that the thread was at work itself, and beside it the clock on the wall. A yard with walls, 4 doors that open and close all the time, 12 crates that fall, and 200 creatures (hunters, guards, shy ones, herds, friends). Load 18 on 10 cores, with other builds beside it, so the times are higher than on a quiet Mac. Measured before creatures lost sight of somebody in thick fog; that is one more question for each look and is not in these numbers.

| milliseconds of work in one whole step | best tenth | middle | one in a hundred above | longest |
| --- | --- | --- | --- | --- |
| 200 creatures, first run | 0.154 | 0.298 | 0.900 | 1.283 |
| 200 creatures, second run | 0.139 | 0.205 | 0.766 | 1.178 |
| 200 creatures, at 03:06, load 16 | 0.118 | 0.163 | 0.635 | 1.203 |
| the same yard without creatures, at 02:24 | | 0.004 | | |
| `samples/wolf-wood`, 15 creatures on hills | 0.025 | 0.032 | 0.420 | 1.147 |

Limit: 1.0 for 200 creatures. More than 99 of 100 steps keep it, single ones do not: the first step, and steps in which many think, bite and look for a new way at once.

The first step took 8.4 ms before, because the map of ways was made all at once. Now it is made in slices, from the first step on and after every change, and the first step takes 1.2 to 1.3 ms.

The steps of 58 to 77 ms that were seen before are not work of the game: the longest step on the wall took 68.8 ms, and 0.75 ms of it was work. The rest of the time another program had the core.

## The ready shaders, 26 December 2026, 04:15 to 04:45

Apple M4, 1920 x 1080, release build, one thing that fills the whole picture: the worst case. Usual surface and shader in turns, 5 rounds with 16 pictures each. The camera stands still and the time runs, 120 pictures a second at most. `corners` and `soft shadows` are left out on both sides, because they are only worked out while nothing moves. Each pair alone among our programs (`card alone`), other programs still used 15 to 29 % of the card, load 14 to 18. `RENDER_TIMES=1`: every part is timed on its own with its waiting, so the sums are larger than a real picture and only the differences count. Milliseconds, best tenth. `more` holds the parts that a shader changes: things, see-through, behind glass, shadows, movement.

| shader | usual picture | more | times | more, in the middle |
| --- | --- | --- | --- | --- |
| `drawn` | 15.36 | -0.49 | 0.97 | -1.16 |
| `car_paint` | 17.57 | -0.29 | 0.98 | -0.48 |
| `cloth` | 14.12 | 0.04 | 1.00 | 0.56 |
| `snow` | 16.77 | 1.07 | 1.06 | 1.44 |
| `wax` | 18.57 | 1.72 | 1.09 | 2.00 |
| `hologram` | 20.48 | 2.55 | 1.12 | 2.74 |
| `glass`, four times | 11.83 to 13.92 | 2.38 to 2.90 | 1.18 to 1.21 | 2.98 to 5.00 |
| `skin` | 17.23 | 3.46 | 1.20 | 4.60 |
| `lava` | 18.57 | 3.83 | 1.21 | 4.98 |
| `burning` | 15.92 | 3.83 | 1.24 | 4.58 |
| `portal` | 13.01 | 3.27 | 1.25 | 4.05 |
| `wet_ground` | 15.57 | 3.82 | 1.25 | 4.22 |
| `force_field` | 13.70 | 3.56 | 1.26 | 4.50 |
| `rock` | 14.29 | 3.90 | 1.27 | 3.99 |
| `ice`, three times | 11.85 to 13.63 | 4.30 to 4.84 | 1.33 to 1.36 | 5.69 to 6.30 |

Limit: 1.30 times the usual surface. Ice is a little above it when it fills the picture. A thing that covers a tenth of the picture costs about a tenth of `more`.

The usual picture took between 11.8 and 20.5 for the same work, depending on what else ran, so a difference of about 0.5 says nothing. Not measured: one picture as a whole on a quiet Mac.

## Shaders of the first flock, 26 December 2026, 04:52

Apple M4, Darwin 25.3.0, load of the machine about 19, release build, `flock_demo first starlings`, 10,000 starlings at 1600 x 1000, alone among our programs (`card alone`), others used 15 % of the card. Three rounds; each time the text of all shaders was one that this Mac had never seen, then the same once more. Milliseconds, the middle of the three, with lowest and highest.

| what | never seen | seen before |
| --- | --- | --- |
| opening the renderer, without swarms | 2776 (2501 to 2895) | 213 (177 to 235) |
| calculations for swarms (`many_open`) | 526 (492 to 600) | 17 (17 to 33) |
| pictures of swarms (`many_pipelines`) | 330 (327 to 359) | 58 (41 to 78) |
| calculations for flocks (`flock_open`) | 168 (166 to 177) | 10 (10 to 16) |

So the first flock of all costs about one second, and only once on each Mac for each version of the engine, because the system keeps what it translated. After that it is about a tenth of a second for each start. Most of the wait of somebody who opens the engine for the first time is the renderer itself, not the flock.

Four threads instead of one for the calculations of flocks: 122 and 201 against 174, 210 and 163, so nothing that can be told from chance. It was taken out again.

## Flat pictures, 26 December 2026, 05:12

Apple M4, 1600 x 1000, release build, `render/flat_demo` with the card for itself (`card alone`; other programs used 19 % of it, load 17). Scene `many`: a Camera without perspective that sees 16 by 10 metres and moves along, a wide layer behind, and in front turning sprites of 34 centimetres from 16 images, each in a depth of its own, so that images take turns. The same scene with one sprite and with 2,000, measured twice in turns, best tenth / middle in milliseconds:

| sprites | graphics card | processor, a whole call |
| --- | --- | --- |
| 1 | 2.30 / 2.50 | 0.21 / 0.41 |
| 2,000 in the colours of their files | 2.93 / 3.13 | 0.52 / 0.97 |
| 2,000, every other one lit by a sun and a lamp | 3.11 / 3.34 | 0.56 / 1.09 |

So 2,000 sprites cost 0.6 to 0.8 ms of the card and 0.3 to 0.5 ms of the processor. A flat scene in the exact colours of its files is drawn with all pixels and without the settling of several pictures into one.

## Pictures on shapes, glass, words and maps, 26 December 2026, 06:09

Apple M4, 1600 x 1000, release build, the parts of a picture with `RENDER_TIMES=1 engine look view=camera`, with the card for itself (`card alone`; other programs used 19 % of it). Three times in turns, best tenth / middle in milliseconds. The parts run one after another there, so all together takes longer than in a game.

| scene | part of the picture | graphics card |
| --- | --- | --- |
| empty floor | things | 0.77 / 1.04 |
| 600 boxes in one colour | things | 0.73 / 2.63 |
| 600 boxes with bricks, one picture per metre | things | 0.58 / 0.71 |
| 200 boxes of glass | see-through | 3.47 / 4.38 |
| 200 Texts of two lines | see-through | 0.63 / 0.84 |
| Map of 100 by 100 fields, a third of them walls with bricks | things | 0.65 / 1.20 |

So a picture on a shape costs nothing that can be told from chance, and neither does a Map, because fields that are alike and beside each other become one box. Glass is the dear one: about 1.7 ms for each hundred boxes that are in view. Playing 20 seconds of the large Map without pictures took less than 0.1 s.

`samples/paper-hills` played in the hidden window, shortly before 7:00, the game's own part of it 1600 x 1040, `card alone` (others used 19 % of the card, load 19 to 24 on 10 cores): a new picture every 8.1 ms standing, 8.9 ms running, 9.3 ms standing after that, so 108 to 123 a second. That is at the target of 120 and not safely above it. The slowest single pictures took 30 to 57 ms; whether that is the game or the busy machine was not looked into. One round only.

## The wood again, with the card for itself, 26 December 2026, 06:00 to 06:25

`samples/forest`, standing still, 1600x1000, all pixels worked out, `card alone` (others used 16 to 26 % of the card all the same). Time of the card itself, best tenth / middle of the last 20 pictures of each round. Programs or variants in turns.

This corrects the rows of 02:09 above: "without the leaves that the camera sees" drew far less than it said, so its 2.1 ms was no proof that leaves cost 6 ms. The table below is.

What the part `things` spends its time on, with parts of it left out:

| left out | things, ms |
| --- | --- |
| nothing | 3.42 / 3.88 |
| leaves and twigs | 2.11 / 2.22 |
| trunks, ferns, moss, grass, litter, stones | 2.31 / 2.61 |
| both | 0.71 / 0.75 |
| both, and no pictures on the ground | 0.24 / 0.26 |
| nothing, but every corner of a leaf is thrown away | 3.16 / 3.55 |
| nothing, but no pictures and no relief on anything | 2.12 / 2.38 |

So leaves cost 1.3 ms, of which 1.0 is only their corners (609,000 triangles, most of them single ones with three corners each), and low plants with the trunks 1.1 ms, of which 0.7 is their pixels.

A program that draws nothing but 376,832 triangles of leaf size says the same, whatever the number of draws: three corners for each 1.10 ms, four corners for two 0.65 to 0.69, six corners for four 0.56. **On an M4 count corners and not triangles: about 1 ms for each million.** How many instances they are split into makes no difference from 16 to 376,832 leaves in one.

| change | part | before | after | whole picture before | after |
| --- | --- | --- | --- | --- | --- |
| rays of the probes meet clouds in place of trees (T) | probes | 10.3 | 0.42 / 0.48 | 21.4 / 23.5 | 11.2 / 12.4 |
| one slice of the sun in a picture for wind, not up to three | shadows | 1.60 / 2.50 | 0.98 / 1.11 | 11.5 / 14.1 | 11.1 / 12.3 |

A wood that arrives in an open window (13 kinds, 42 plants): the longest that handing plants to the card holds up one picture went from 98 ms to 5.5 ms with slices of 4 MB; since then they are 2 MB. `grow_demo beside`, own time of the main thread.

## Rivers, liquids and wakes, 26 December 2026, 06:43 to 07:02

**Corrected at 07:22: these numbers are not for 1600 x 1000 pixels.** The window was that large, but a window draws fewer pixels by itself when the card is slow (`steer` in render/gpu.c): it begins with three quarters each way. How many it drew here was not written down. And `measure` prints the time of the last picture only, not a middle. So the table can compare scenes roughly, but it says nothing about 8.3 ms at full size, and the true cost there is higher. New numbers with all pixels follow.

Apple M4, 1600 x 1000, debug build, a whole game playing in a hidden window, with the card for itself (`card alone`). Other programs still used 13 to 28 % of the card, load 18 to 25. Milliseconds of the graphics card for a whole picture, not for the water alone.

| scene | graphics card | other programs used |
| --- | --- | --- |
| bay with sea, jetty and floating crates, wakes on | 12.70 / 11.55 | 19 % / 19 % |
| the same bay without water | 8.40 / 8.20 | 17 % / 16 % |
| open sea with a boat and its wake | 7.14 | 16 % |
| brook with stones and trees | 13.62 | 13 % |
| basin, 57,000 drops | 7.36 | 19 % |
| basin, 200,000 drops | 17.46 | 28 % |
| fountain | 9.24 | 21 % |

The bay and the bay without water were measured in turn, twice. So the sea costs 3.4 to 4.3 ms there, which is above the aim of 2 ms, and the bay is above 8.3 ms even without any water. An engine of 06:40 had 9.80 ms for the bay at 06:43, measured once. The other scenes were measured once each. The processor's share is not given, because a debug build says nothing about it.

## Fur of animals close by, 26 December 2026, 07:50

`play/speed` with a herd of 12 animals near the camera (dogs, wolves, deer), 1600 x 1000, all pixels, the graphics card used by nobody else. The same scene with the tufts of hair and without them, by turns:

| | card, middle |
|---|---|
| with fur | 8.02, 8.97 and 8.82 ms (the last two while the processor was busy) |
| without | 6.27 and 6.35 ms |

So fur costs about 1.7 ms while a dozen animals fill the picture. The processor needs 0.03 ms to bend them and 0.33 ms to send the picture. Further away the tufts go first, and then the animal becomes a simpler form.

## Crowds of people with bones, 26 December 2026, 07:01

`render/crowd.*`. The doll in four parts, 21 holds, 91 baked poses (standing, walking, running), forms of 33,760, 10,068 and 2,603 triangles. 1600 x 1000, sun with shadows, a square with houses, the camera walks. With and without people by turns, 8 rounds of 30 pictures. The Mac was in use by others: load 19 to 27, up to 28 % of the card used by others while measuring.

| people | card, middle: without, with | card, best | processor for a picture, best tenth | processor, middle |
| --- | --- | --- | --- | --- |
| 1,000 (06:56) | 3.95 ms, 4.32 ms | 3.72, 4.28 | 0.36 ms, 0.43 ms | 0.62, 0.82 |
| 1,000 (07:01) | 4.13 ms, 4.71 ms | 3.98, 4.17 | 0.35 ms, 0.39 ms | 0.61, 0.79 |
| 2,000 (07:01) | 3.57 ms, 5.24 ms | 3.42, 5.04 | 0.32 ms, 0.44 ms | 0.62, 0.88 |

So 1,000 people cost 0.2 to 0.6 ms of the card and 0.04 to 0.07 ms of a quiet processor (0.2 ms while a dozen compilers run). To make the list of 1,000 in Blood takes 0.03 ms more. A new kind (all forms and 91 poses) is made in 4 to 9 ms, once.

The same eight figures in a crowd and through `Frame.bent`: of 201,315 pixels that they and their shadows change, 3,114 differ by more than 8 of 255 and 122 by more than 40, all on outlines, with the crowd in the forms the card chose.

## Water with all pixels, 26 December 2026, 07:28 to 07:39

Apple M4, debug build of 07:27, a whole game playing in a hidden window of 1600 x 1000, `measure 100 all`, so 100 % of the pixels each way, with the card for itself (`card alone`; other programs still used 16 to 22 % of it, load 11 to 19). Milliseconds of the graphics card for a whole picture. These take the place of the table "Rivers, liquids and wakes".

| scene | middle | best tenth | pictures |
| --- | --- | --- | --- |
| bay with sea, jetty and floating crates | 17.49 / 16.70 | 15.22 / 13.24 | 49 / 64 |
| the same, small waves looked up with eight steps instead of four | 17.28 / 17.97 | 14.14 / 15.05 | 54 / 47 |
| the bay without water | 11.42 | 8.46 | 75 |
| brook with stones and trees | 24.54 | 21.99 | 38 |
| basin, 57,000 drops | 18.72 | 13.00 | 47 |

So nothing here reaches 8.3 ms, not even the bay without water. The water of the bay costs 5 to 6 ms of a picture. Four steps instead of eight for the small waves save nothing that can be told from chance. The lines with one number were measured once.

## Fog, mist and shafts of light again, 26 December 2026, 07:37 to 08:14

Apple M4, 1600 x 1000 with all pixels (each run says how many it drew, and it was 1000 of 1000 each way), release build, scenes of `render/air_demo`, each with the card for itself. Other programs still used 13 to 23 % of the card. Load 10 to 31 on 10 cores.

**The numbers for fog of 01:21 above are too good.** They were taken beside other programs. Measured alone at about 04:00, the version of then took 1.19 to 1.61 ms for the field, but with rests between pictures, when the card runs slower, so that cannot be set against the table below number for number. The fog was made cheaper since; the table is the new version.

Milliseconds of the card for one part: the difference between doing it once and six times, divided by five. The card had no rests, and the time is from the end of one picture to the end of the next. Best quarter, then middle, of 161 to 273 pictures for each run:

| scene | cells | sun shafts | smoothing | over the picture | together |
| --- | --- | --- | --- | --- | --- |
| field, fog as far as one sees | 0.24, 0.25 | 0.19, 0.22 | -0.04, 0.00 | 0.16, 0.16 | 0.54, 0.64 |
| the same field with patches 0.8 | 0.33, 0.35 | 0.21, 0.23 | 0.03, 0.03 | 0.17, 0.18 | 0.73, 0.79 |
| room with two windows | 0.19, 0.20 | 0.12, 0.15 | 0.01, 0.04 | 0.08, 0.09 | 0.40, 0.46 |
| night with eight lamps, four of them beams | 0.35, 0.36 | -0.02, 0.01 | 0.00, 0.00 | 0.17, 0.18 | 0.50, 0.55 |
| trails through mist | 0.21, 0.21 | 0.18, 0.18 | 0.02, 0.02 | 0.10, 0.10 | 0.52, 0.52 |
| six zones | 0.25, 0.26 | 0.15, 0.14 | 0.05, 0.03 | 0.30, 0.28 | 0.76, 0.71 |
| lake with mist | 0.26, 0.26 | 0.27, 0.28 | 0.03, 0.04 | 0.17, 0.18 | 0.73, 0.76 |

A number below zero shows how far they are off by chance: about 0.05. The same series an hour earlier, on the build of 06:37, differed by up to 0.21 in "together".

**The forest path with 130 m of mist is just above the limit of 1.0.** With and without fog in turns: 11.44, 12.27 (485 pictures) against 10.43, 11.20 (506 pictures), so 1.01, 1.07 for the fog. From the parts: cells 0.51, 0.48, shafts 0.51, 0.52, over the picture 0.14, 0.12, smoothing -0.04, -0.04, together 1.12, 1.08. On the build of 06:37 the same two ways gave 1.70, 1.82 and 0.94, 0.95, and why they were so far apart is not known. The whole picture of this forest takes 12 ms, above the 8.3 for 120 pictures a second, with or without fog.

With fog, `many_lit` now also asks for the shadows of planted trees that fall only into the air. The whole forest picture with that and without, in turns: 12.17, 12.81 (513 pictures) against 12.36, 13.11 (448), and at about 07:28 12.02, 12.71 against 12.49, 13.29. So no extra cost can be seen in the whole picture. The shadow part by itself, and `wolf-wood`, were not measured.

How much there is to do: 96 x 60 x 56 = 322,560 cells, and 800 x 500 ways with 8 looks at the shadows of the sun each.

## The finished picture: settling, motion blur, lens, 26 December 2026, 07:38 to 07:42

Apple M4, 1600 x 1000, release build of `film_demo`, `move portrait pan` (a room with a person, the camera turns), 40 pictures each, with the card for itself (`card alone`). Other programs still used 27 % of the card, load 14 to 24. Before (the version handed in at 06:28:59) and after by turns, two rounds. Milliseconds of the graphics card, fastest tenth, then the middle of the first and the second round.

| part | before | after |
| --- | --- | --- |
| movement | 0.088 / 0.093 | 0.087 / 0.088 |
| settling | 0.919 / 0.978 (middle 1.22 / 1.16) | 0.927 / 0.937 (middle 0.98 / 0.99) |
| eye | 0.011 / 0.011 | 0.011 / 0.011 |
| glow | 0.281 / 0.281 | 0.275 / 0.284 |
| finish | 0.150 / 0.161 | 0.152 / 0.152 |
| together, lens and motion blur off | 1.45 / 1.52 | 1.45 / 1.47 |
| motion blur, more than that | 2.08 / 2.14 | 0.33 / 0.33 |
| lens, 50 mm, f/1.8, more than that | 1.47 / 1.50 | 0.85 / 0.85 |

"More than that" counts everything: the lens also makes settling dearer by 0.22 and the finish by 0.05. The aims are 1.5 for all together, 0.5 for motion blur and 0.5 for the lens, so the lens is still 0.35 too dear.

What made both dear was one kind of step: a few hundred pixels that read many others each, about 1,700 with the lens, to find the fastest movement or the largest disc in a tile. A graphics card is slow with few pixels that read much. The same in three small steps costs 0.09 ms for the movement; in one step it was 1.66 to 1.81 (measured at 06:55).

## The same game as an app of its own and in the editor's window, 26 December 2026, 10:16 to 10:26

Apple M4, 1920 x 1080 for the game itself, every pixel drawn, hidden windows, release build of 09:36 for both, `measure 150 all` a few seconds after the start, the player stands still. Each pair one after the other with the card for itself (`card alone`; other programs still used 20 to 67 % of it, load 19 to 29 on 10 cores). Milliseconds, middle of 57 to 150 pictures. "Card" is from handing a picture over until it is ready, with what still lies before it, so it is more than the card's own time for one picture.

| game | card: app, editor | a new picture every: app, editor | first of the pair |
| --- | --- | --- | --- |
| Wolf Wood | 13.45, 18.18 | 13.46, 21.52 | app |
| Wolf Wood | 14.15, 18.69 | 14.91, 19.38 | app |
| Wolf Wood | 14.78, 18.41 | 14.80, 22.71 | editor |
| The Letter, the street | 9.39, 10.34 | 9.53, 12.08 | editor |

So a picture takes less time in the app in every pair, 1 to 5 ms less of the card. Neither game reaches 8.3 ms with every pixel here. In play the app draws fewer pixels while things move, as the editor does.

Not measured: a window that somebody sees. A real window that is not put on the screen gave a new picture every 8.8 ms, in step with a screen of 120 pictures a second, while others used the card too.

## The sample reef in the window, 26 December 2026, 10:50 to 10:55

Apple M4, engine r24 of 10:15 (release), `samples/reef` in a hidden window of the editor in Play, 1920 x 1032, `measure 150 all`, so every pixel is drawn. Alone among our programs (`card alone`), others used 24 to 36 % of the card, so these are upper limits. 397 things, 4.6 million triangles before the engine leaves out what is not needed, 20,636 fish.

| | the card, middle | best tenth | a new picture every |
| --- | --- | --- | --- |
| standing, first try | 26.4 | 24.9 | 27.3 |
| swimming, first try | 26.7 | 24.8 | 26.7 |
| standing, handed in | 25.1 | 23.9 | 24.7 |
| swimming, handed in | 26.2 | 24.8 | 26.6 |

That is three times the goal of 8.3. Without `all` the window draws fewer pixels while things move. In a run with `RENDER_TIMES=1` the largest parts were water with its light 5.8 to 6.6, things 6.6, shadows 3.3 to 3.5, sun 1.8, probes 1.7, settling 1.6, quick shades 1.5, light 1.4, all fish 1.1.

What was tried in the sample: the view ends at 90 m instead of 220 (nobody sees that far in such water), and its shaders for stone and wood leave out what is finer than a pixel. Together that is about 1 ms standing and half a millisecond swimming, hardly more than the noise. Taking away all shaders of the sample, or all kelp, changed the sum of the parts by nothing that could be seen. So what is left to win here is in the water, the things and the shadows of the engine.

## The sample reef with the light in real units, 26 December 2026, 11:29

Same window and same way as at 10:50, engine r25 of 11:05 (release), the scene with its corrected light and without the drawn cone of the lamp; others used 24 % of the card. Standing: the card 25.6 ms in the middle, 23.1 the best tenth, a new picture every 25.6. Swimming: 26.3, 24.5, 26.6. No difference from r24 that is larger than the noise, and still three times the goal.

## The map on paper and the brush stroke, 26 December 2026, 11:06

Apple M4, 1920 x 1080, the drawing of the interface alone, without the picture under it: a map of paper as wide as 22 hundredths of the picture over a valley of 866,000 triangles, the stroke for health, the sword with its name. `card alone`, others used 24 % of the card. Medians of 41 pictures each, the middle of three runs, in milliseconds of the card.

| | |
| --- | --- |
| walking | 0.23 |
| the same without the map | 0.06 |
| one letter and nothing else | 0.02 |
| the one picture in which the land is drawn | 1.36 |

The land is drawn once onto a sheet that reaches farther than the map. In that valley the next sheet comes after about 130 m. The interface is drawn only when something on it is new, so standing still costs nothing.

## Water with a small light picture, 26 December 2026, 11:57 to 12:02

Apple M4, 1920 x 1080, drawn without a window, the eye stands still, 60 pictures (valley 50), with the card for itself (`card alone`; other programs still used 24 to 29 % of it). Load of the Mac about 12 to 18. Old and new in turn. Milliseconds of the card, the middle of three rounds in the reef and of two in the valley.

| part | reef before | reef after | valley before | valley after |
|---|---|---|---|---|
| light in and on the water | 3.23 | 1.42 | 0.36 | 0.37 |
| beams and dark lanes, at a quarter of the width and height | none | 0.27 | none | none |
| surface | 1.01 | 0.76 | 0.51 | 0.49 |
| mirror | 0.70 | 0.36 | 0.25 | 0.24 |
| movement of water | 0.22 | in the next row | 0.38 | in the next row |
| movement of everything | 0.35 | 0.40 | 0.26 | 0.70 |
| copies of pictures, all of the engine | 0.90 | 0.52 | 0.91 | 0.78 |

Under water this saves about 2.6 ms: water costs about 2.9 instead of 5.5. The goal is 1.8, so it is not reached. In the valley nothing is won: the two rounds of its movement row were 0.23 and 1.18, so that row says little. The goal there is 0.8.

The look was compared in still pictures of the reef, the valley and the bay (above, at the water line, below), and in five pictures in a row while the eye turns in the reef, enlarged. No bands in the beams. Nothing is set in a scene for this.

## The village, 26 December 2026, 21:45 to 23:55

`samples/village`: 420 people with bones who live, work and go home, 44 houses, 2,600 trees that can be felled, a meadow, mist. Apple M4, 1920 x 1080, every pixel, `engine speed seconds=2`, other programs drew as well.

| | before | now |
|---|---|---|
| Pictures a second, view from the green | 63 | 67 |
| Graphics card, milliseconds | 15.9 | 14.8 |
| Processor, milliseconds | | 0.94, of it the game's own code 0.10 |
| Memory, MB | 1350 | 1215, now 1170 |
| of it for the graphics card, MB | 943 to 953 | 827 |
| View from above, the first of its film | | 62 a second, 16.0 ms |

The aim, 4 ms and 360 MB on the card, is not reached on this Mac. The dearest parts from above: things 4.4 ms, choosing what is seen 2.2, settling 1.7, light 1.6.

A night with one lamp in a wood: 47 pictures a second before, 59 now (21.3 and 17.0 ms).

10,000 things with components of their own, all moving, one step: 9.9 ms before, 2.6 now. Sending them to be drawn: 2.4 before, 1.9 now.

A paused game drew 38 pictures a second for ever before. Now the last one is drawn about 4 seconds after the pause.
