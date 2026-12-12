# Tramway: Old Town

A city sandbox in the manner of GT 32 ([CitySandbox](../CitySandbox)), for the MaTouch ESP32-S3 7" (800x480), written as one ESPLiveScript2 script. The town is the old centre of a northern European city in autumn: rows of gabled houses with shop fronts, cobbled streets, trams on their rails, a market, and a belfry over the great square. Drive a hot hatch or walk, among city cars, vans, scooters, trams and people; the police and a wanted level, three kinds of missions, day and night, and a round minimap with the tramway, its trams and the belfry on it.

<img src="tramway.gif" width="400" alt="Tramway: a drive through the old town, from the afternoon into the night">

| | |
| --- | --- |
| <img src="tramway_title.png" width="400" alt="The title screen"> | <img src="tramway_drive.png" width="400" alt="Driving up a street of shops"> |
| The title: full screen or a 400x240 window. | A street of shops: awnings, gilt name boards, window boxes. |
| <img src="tramway_tram.png" width="400" alt="Behind a tram on the tramway"> | <img src="tramway_belfry.png" width="400" alt="The great square"> |
| Behind a two-car tram, on its rails under the span wires. | The great square: the cloth hall, its belfry, the market. |
| <img src="tramway_square.png" width="400" alt="On foot at the market"> | <img src="tramway_night.png" width="400" alt="Night"> |
| On foot among the market stalls. | Night: lit windows, lamps, the car's lights. |
| <img src="tramway_hatch.png" width="400" alt="The hot hatch"> | <img src="tramway_dusk.png" width="400" alt="Dusk"> |
| The car: 220 polygons, with rally lamps, stripes and mud flaps. | Dusk, the belfry in the haze over the roofs. |

*These frames come from the script compiled as C on a computer (`tools/check_ref.py`, `tools/shots.py`), not from a board.*

## Running it

As GT 32: the same board settings (*ESP32S3 Dev Module*, PSRAM *OPI PSRAM*, Flash Size *16MB*), the same libraries (FastLED, LovyanGFX with the modified `Bus_RGB`, ESP32_USB_Host_HID) and a USB keyboard. Open `Tramway.ino` and upload.

Keys: on the title screen up/down choose full screen or the window, Enter starts. Then the arrows (or Z Q S D) drive or walk, Space brakes, Enter (or E) gets in or out of the car, V changes the view (near, far, the bonnet), W adds a wanted star, T moves the clock three hours on, Escape goes back to the title.

## What is new against GT 32

The sketch's side is GT 32's, unchanged but for the names: the same seven bindings (`fb`, `frameOffset`, `present`, `millis`, `keyDown`, `wadLoad`, `setWindow`), keys and scripted tour. The script keeps GT 32's driving, traffic, traffic lights, police, missions, clock, HUD and minimap, and its way of drawing each pixel once, nearest first. What changed is what is drawn, and how:

- **Models are polygon meshes**, not boxes. The hatch has sloping glass, a lofted hull, round wheels, lamps, bumpers, mirrors (220 faces; GT 32's coupé is 34 boxes); a person has a tapered body, a coat, and for some a hat, a scarf and a bag (about 100 faces; GT 32's is 16 boxes). There are 18 models at up to three levels of detail: the hatch (also the city cars and the police car, by hiding and recolouring parts), a van, a tram car, a scooter and its rider, a man, a woman, a tree, a lamp, a traffic light, a market stall, a café table, a bench, a fountain, a tram stop, bunting, the tramway's poles, the cloth hall with its belfry, and the mission marker.
- **No sorting while the game runs.** `tools/mkwad.py` works out, for each model, the order to draw its faces in from 96 directions (32 round, 3 heights of the camera; 16 round for the plainest level of detail), and stores it in the art file; the script picks the order for where the camera is. A face turned away is skipped.
- **Streets are rows of houses.** Each house has its width, two or three floors over the ground floor (a few have four), a colour, windows with frames, a shop front or a door, and a stepped, neck or pointed gable or eaves to the street, with its roof behind. A block is drawn in three passes: what sticks out into the street (awnings, signs, lanterns, window boxes), the fronts, then the roofs.
- **Cobbles.** Near the camera the road is a small pattern cast on the ground, pixel by pixel; plain in the distance.
- **Order.** Each object of the street is drawn just after the last block of houses it is behind, found from which side of the houses' fronts it stands on.
- **Trams.** Four two-car trams run both ways round a ring of streets, stop at their shelters, and wait for what is on their rails.
- **The map.** GT 32's round map, turned with the camera, also shows the tramway's ring as a yellow line, each tram near enough as a pale square on it, the cloth hall as a dark block and its belfry as a bright dot; houses, yards and squares have their own colours.
- People and cars that fall far behind are put down again a few streets from the player, so the streets stay alive.

## Files

| | |
| --- | --- |
| `Tramway.ino` | The sketch, with the script inside it. |
| `tram_wad.h`, `data/tram.wad` | The art file: colours, sine table, font, cobbles, skyline, the models and their drawing orders (283 KB). |
| `Matouch7.h` | The screen's configuration, as in the other MaTouch examples. |
| `tools/tramway.sc` | The script on its own. After changing it, `tools/embed.py` puts it back into the sketch. |
| `tools/mkwad.py`, `meshes.py`, `meshlib.py` | Build the art file; `mkwad.py --sheet` also draws every model in its stored order (`models.png`). |
| `tools/check_ref.py` | Compiles the script as C and runs the scripted tour: checksums, pictures, a GIF. |
| `tools/shots.py` | Takes pictures from any place and time of day. |

## How it was checked, and what was not

Checked on a computer:

- **The real compiler accepts it.** The library's compiler, built on the computer, compiles `tramway.sc` into 54,800 bytes of code and 475,116 bytes of data (GT 32: 46,184 and 111,572; most of the data is the art file's copy). By the library's own count the compiler needs about 1.8 MB of heap for it (GT 32: about 1.6 MB), so it needs the board's PSRAM, like GT 32.
- **It plays.** Compiled as C, the script ran the 240-frame tour, and 5,000 more frames with random keys under the address and undefined-behaviour sanitizers: no index out of an array, no overflow, no division by zero.
- **Its cost is near GT 32's.** The tour draws 522 polygons a frame on average and 676 at most; GT 32 stops at 600.

**On the board** (MaTouch 7", ESP32-S3), built with `RUN_TOUR=1`: the 24 checksums below, the ones the C build gives, all printed by the board. It compiles there in 33 seconds (54,912 bytes of code) and runs at about 24 frames a second, the script taking 29 to 35 ms a frame and `present()` 8 to 11 ms. The checksums (frame, then checksum):

```
9 cbf68152    19 5ce0e444    29 162297dc    39 bdaa4526    49 d4bc139c    59 fcaf9e79
69 45e1d40b   79 04d3d21c    89 3b16f0ad    99 7ae0f3ad   109 0fa97db3   119 417af9b2
129 8a41e744  139 ad96c4ef  149 ecdb2b5f   159 ab4d1d8b   169 3a716212   179 1c1138a4
189 add8f7e8  199 0225c959  209 a09641e9   219 b1971d75   229 f15d503a   239 44489868
```

If the board is slow, these constants at the top of the script trade detail for speed: `COBBLE_Z` (0 turns the cobbles off: the costliest single thing), `DETAIL_BUDGET`, `WIN_BUDGET`, `PROP_BUDGET` and `MAX_POLY` (polygons a frame past which houses and furniture are drawn plainer or left out), and the `D2_` distances of the levels of detail.

Known limits: a stored order is the best one for its whole direction, not a sorted one for each frame: measured offline from random places round each model, under 0.4% of a car's or a person's pixels take the colour of a neighbouring face on average and 1% at worst (the fountain: 2%); rails cross the corners straight; a tram's second car jumps a lane's width when the tram turns; the lamps' light and the headlights' beam are flat patches on the ground.
