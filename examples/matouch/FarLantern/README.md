# Far Lantern

A space trader for the MaTouch ESP32-S3 7" (800x480), written as one ESPLiveScript2 script, in the manner of the MaTouch games ([CitySandbox](../CitySandbox) for the sketch's side). Fly a small ship between the stations of forty systems: buy where a thing is cheap, sell where it is dear, carry parcels, hunt a pirate for a bounty or run from three of them, and fit a bigger hold, a better laser and stronger shields with what is left.

<img src="farlantern.gif" width="400" alt="Far Lantern: the title, the flight in to the home station, the chart, the dock, the market">

| | |
| --- | --- |
| <img src="farlantern_title.png" width="400" alt="The title screen"> | <img src="farlantern_dock.png" width="400" alt="Coming in to dock, from the cockpit"> |
| <img src="farlantern_behind.png" width="400" alt="The view from behind the ship"> | <img src="farlantern_ring.png" width="400" alt="A station over a ringed world"> |
| <img src="farlantern_fight.png" width="400" alt="A pirate in the sights, by a rock"> | <img src="farlantern_blast.png" width="400" alt="The pirate goes up"> |
| <img src="farlantern_market.png" width="400" alt="The market"> | <img src="farlantern_chart.png" width="400" alt="The chart"> |
| <img src="farlantern_jump.png" width="400" alt="Between two systems"> | <img src="tools/models.png" width="400" alt="The models, as the game draws them"> |

## Running it

Open `FarLantern.ino` in the Arduino IDE with the ESPLiveScript library, as for the other MaTouch games (ESP32-S3, PSRAM on, a USB keyboard). The art file is compiled in (`lantern_wad.h`), so there is nothing to upload to the board's file system.

| Where | Keys |
| --- | --- |
| Title | Up/Down: full screen or a 400x240 window. Enter: start. |
| Flight | Arrows (or Z Q S D): turn the ship. A / W: faster / slower. Space: the laser. C held: the cruise drive. J: jump to the system chosen on the chart. M: the chart. V: the view (cockpit, or from behind). Escape: the title screen. |
| Station, chart | Arrows, Enter, Escape. In the market Right buys a tonne and Left sells one. |

## Playing it

- **Docking.** The game starts 600 m out from the home station. Fly straight into the lit slot in the middle of the wheel: the station takes the ship in. From the side, first fly to the amber mark the HUD shows, 380 m out from the dock. The ring and the hub are solid.
- **Trading.** Each world is a farm world, industry, mining or high tech, and each kind makes ten goods cheap or dear. In the market an arrow up means dear here (sell), an arrow down cheap here (buy). The chart says what the chosen system pays well for and what it sells cheap. Prices move a few percent every other day.
- **Travelling.** Choose a system on the chart (M, arrows, Enter), fly 600 m clear of the station and press J. A jump burns fuel by the light year (a tank is 7) and takes days. On arrival the station is 3 km ahead: hold C for the cruise drive, which cuts out within 1200 m of the station or when someone is firing on the ship.
- **Pirates and the law.** Systems are safe, patrolled or lawless; pirates turn up away from the station, more often where the law is thin. A pirate shot down pays a bounty, and sometimes leaves a drum of cargo to fly into. Firing on a trader or a patrol sets the patrols on the ship and costs a fine at the dock.
- **Jobs.** The bulletin board of a station has three: a parcel for another system, a named pirate to find, a cargo wanted here. One job at a time.
- **Losing the ship.** The last station fetches it back: the cargo is gone, a tenth of the cash with it.
- **The aim.** The status screen rates the pilot by what ship, cargo and cash are worth: a magnate at 25,000 credits.

## What is in it

The sketch's side is GT 32's, with more keys: the same seven bindings (`fb`, `frameOffset`, `present`, `millis`, `keyDown`, `wadLoad`, `setWindow`). The script is new, built on what Tramway's and GT 32's do: every pixel is written once, nearest first, under a mask of the pixels already drawn.

- **Models with stored orders.** The ships, the station, the rocks and the drums are meshes of flat polygons made of convex parts (`tools/models.py`). For each one `tools/mkwad.py` works out the order to draw its faces in from 54 directions (6 sides of a cube round it, 3 x 3 on each), and the script picks the order for where the camera is, so nothing inside a model is sorted while the game runs. The models themselves are drawn nearest first.
- **Free in three dimensions.** A ship has a heading, a pitch and a roll; the station turns on its axis. One model serves several ships by swapping colours (traders, patrols, the bounty's pirate) and a rock is one of two models at any size.
- **The sky.** The planet is a picture from the art file (five of them, one ringed), scaled into the pixels nothing else has drawn and mirrored toward the sun; then the sun, 110 stars, and specks of dust near the ship that show its speed.
- **Words in the art file.** Every string of the game is a line of `tools/texts.txt`, read from the art file by number, not written in the script.
- **The reach.** Forty systems with made-up names, the same every game; each system's station, planet, sun and rocks are laid out from its number, the same every visit.

## Files

| | |
| --- | --- |
| `FarLantern.ino` | The sketch, with the script inside it. |
| `Matouch7.h` | The board's display set-up, as in the other MaTouch games. |
| `lantern_wad.h`, `data/lantern.wad` | The art file: colours, the sine table, the font, the words, 11 models, 5 planets (152 KB). |
| `tools/farlantern.sc` | The script on its own (4,496 lines). |
| `tools/mkwad.py`, `tools/models.py`, `tools/texts.txt` | Build the art file and `tools/ids.txt`; `mkwad.py --sheet` also draws every model in its stored order (`models.png`). |
| `tools/check_ref.py` | Compiles the script as C and runs the scripted tour: checksums, pictures, a GIF. |
| `tools/shots.py` | Pictures of any scene: a few statements of C set it up. |
| `tools/embed.py` | Puts `farlantern.sc` back into the sketch after a change. |

After changing the script run `tools/embed.py`. After changing the art run `tools/mkwad.py`; if the colours, the models or the words changed, the `#define` lines near the top of the script (`C_`, `M_`, `P_` from `tools/ids.txt`; `TX_`, the line numbers of `tools/texts.txt` counted from 0) must follow.

## How it was checked, and what was not

Checked on a computer:

- **The real compiler accepts it.** The library's compiler, built on the computer, compiles `farlantern.sc` into 52,296 bytes of code and 249,772 bytes of data (GT 32: 46,184 and 111,572). By the library's own count the compiler needs about 1.7 MB of heap for it (GT 32: about 1.6 MB), so it needs the board's PSRAM, like GT 32.
- **It plays.** Compiled as C, the script ran the 300-frame tour, and 110,000 more frames with random keys under the address and undefined-behaviour sanitizers, the test docking the ship, setting pirates on it, starting jumps and wearing its hull thin along the way (50 dockings, 75 jumps, 18 ships lost): no index out of an array, no overflow, no division by zero.
- **The stored orders are right.** Measured from random places round each model, drawing in the stored order gets 0.06% of a model's pixels wrong on average at worst (the station), and 1.6% from the worst place found (the Kestrel).
- **It is light on polygons.** A frame of flight in the tour draws about 100 polygons, 149 at most; the busiest frame of the random runs drew 151. GT 32 stops at 600.

Not checked: **nothing here has run on a board.** The sketch was not compiled for the ESP32 either. The frame rate, the memory on the board and the time to compile there are unknown. What is likeliest to cost time is not the polygons but the planet when it fills the view (`drawPic`, a pixel at a time). The same check as GT 32's is ready: build with `RUN_TOUR=1` and compare the board's output with these checksums (frame, then checksum):

```
  9 62b779e4    19 1428dd0d    29 caf973c1    39 89dabd6f    49 49e27c45    59 801f5007
 69 b8940bea    79 dba3d44f    89 dd0d6a06    99 e612a454   109 74c20392   119 2469fc77
129 a2c47d26   139 3160e9a2   149 b905114a   159 a0940bfe   169 fd90f0e7   179 f7f39110
189 7be665d0   199 299850a5   209 d945ab51   219 504922fb   229 70052cc7   239 80e99137
249 5fe30d45   259 87972ce7   269 837c4c6b   279 c2aa473a   289 a6c58394   299 7eec3986
```

Known limits: nothing is saved, so switching the board off ends the game; there is no sound; the ship turns and pitches but does not roll freely, and its nose stops 81 degrees up or down; ships are put in order by their middles, so one flying through the station's ring can show on the wrong side of it; the planet is a flat picture, mirrored toward the sun, not turned; a blast is three ragged patches of colour.
