# Shaders: a function for every pixel, in the ESP32-S3's vector unit

A shader is a function that ESPLiveScript runs for every pixel of a picture. You write what one pixel is worth from where it is; the compiler turns it into the ESP32-S3's **PIE vector instructions**, which compute **8 pixels at a time**. To make that possible, a shader is written in an adapted form of the language: the same syntax and operators, with types that say what is computed once per row and what is computed for 8 pixels at a time, and without what the vector unit can't do (pixel `if`s, loops, divisions, floats).

Shaders exist only on the ESP32-S3: the other chips have no PIE. The same `vint16` objects work on arrays of numbers instead of pictures in a **vector function**: see [Vector functions](details.md#vector-functions-arrays-8-numbers-at-a-time).

### The video: without and with PIE

[<img src="https://img.youtube.com/vi/2XiSdN4xgLg/maxresdefault.jpg" width="480" alt="The video on YouTube: on top one pixel at a time, below the shader, 8 pixels at a time">](https://www.youtube.com/shorts/2XiSdN4xgLg)

**[Watch it on YouTube](https://www.youtube.com/shorts/2XiSdN4xgLg)** (1 min 11 s; also in the repository: [shaders/pie_vs_no_pie.mp4](shaders/pie_vs_no_pie.mp4)). The same picture written two ways, as an ordinary script that computes one pixel at a time and as a shader, then three animations with the two stacked: on top without PIE, below with PIE. Each runs at the speed measured on the ESP32-S3 (the time to compute a frame), and both give the same pixels:

| | Without PIE | With PIE | Faster |
|---|---:|---:|---:|
| Chrome ball | 73.2 ms a frame | 20.7 ms | 3.5 times |
| Neon kaleidoscope | 251.2 ms | 31.5 ms | 8 times |
| Mandelbrot zoom (the first 15 s) | 350 to 470 ms | 52.6 ms | 7 to 9 times |

![The eight examples of this page, from one colour to a plasma](shaders/examples.png)

- [How fast, on a board](#how-fast-on-a-board)
- [The idea](#the-idea)
- [From one colour to a plasma: eight examples](#from-one-colour-to-a-plasma-eight-examples)
- [Three larger shaders](#three-larger-shaders)
- [The language of a shader](#the-language-of-a-shader)
- [What the compiler writes](#what-the-compiler-writes)
- [Errors](#errors)
- [Tests and limits](#tests-and-limits)

---

## How fast, on a board

The same animations written twice, as an ordinary script that computes one pixel at a time and as a shader, both compiled on the board by ESPLiveScript. Measured on an ESP32-S3 with PSRAM (MaTouch 7"), 400 x 240 pixels, the time to compute a frame (sending it to the screen is not counted). Both versions give exactly the same pixels: a checksum of whole frames printed on the board is the same, and the same as the script compiled as C on a computer.

| Animation | One pixel at a time | Shader (PIE) | Faster |
|---|---:|---:|---:|
| [ShaderBall](../examples/matouch/ShaderBall): a chrome ball, ray traced | 73.2 ms | **20.7 ms** | 3.5 times |
| [ShaderNeon](../examples/matouch/ShaderNeon): a neon kaleidoscope | 251.2 ms | **31.5 ms** | 8 times |
| [ShaderMandelbrot](../examples/matouch/ShaderMandelbrot): a Mandelbrot zoom | 518 to 729 ms | **52.6 ms** | 10 to 14 times |

The one-pixel-at-a-time versions are written as a person would write them, with every shortcut ordinary code allows: the ball's script skips the ray tracing outside the ball, the Mandelbrot's loop stops as soon as a point escapes. The shader can't (all 8 pixels do the same work) and is still faster. The more a pixel computes, the more the shader gains: 8 pixels per instruction, no branch, no call.

---

## The idea

The vector unit has 8 registers of 128 bits. A shader uses each as 8 numbers of 16 bits: one per pixel, for 8 pixels side by side. One instruction, `ee.vadds.s16` for instance, adds the 8 at once.

```c
shader uint16_t name(vint16 x, int y)
{
   ...
   return rgb565(colour);
}
```

- `x` holds the 8 columns `{x0, x0+1, ... x0+7}`; `y` is the row, the same for the 8.
- `shade(picture, width, height, name)` computes every pixel of a `uint16_t` picture; `shadeRows(picture, width, y0, y1, name)` only rows `y0` to `y1` - 1, the first into `picture[0]`.

Three types of values, and the type says how often a value is computed:

| Type | Computed | Becomes |
|---|---|---|
| `int` | **once per row** | ordinary code: anything a script does, divisions, arrays, calls of your functions, `if` |
| `vint16` | for 8 pixels at a time | PIE instructions |
| `vrgb` | the same | three `vint16`: red, green, blue |

An `int` used with a `vint16` is put in the 8 numbers. So anything that does not depend on `x` belongs in an `int`: it costs once for the 400 pixels of the row.

---

## From one colour to a plasma: eight examples

Each example is a whole script, compiled by ESPLiveScript and run in QEMU's ESP32-S3; the pictures are what it computed, pixel for pixel the same as the script in C. They all start with these lines (`glow` is only for example 7, `t` for the moving ones: the script changes it at each frame, `t = frame * 8;`):

```c
#define W 400
#define H 240
uint16_t screen[W * H];
s_int glow[256];          // filled once: glow[i] = 255 * 300 / (300 + i * i)
int t;                    // the time
```

and draw with `shade(screen, W, H, name);`. The cost is what the compiler gives for 8 pixels (see [What the compiler writes](#what-the-compiler-writes)).

### 1. One colour

![One colour](shaders/1_solid.png)

```c
shader uint16_t solid(vint16 x, int y)
{
   return rgb565(rgb(0x2060FF));
}
```

`rgb(0xRRGGBB)` is a colour, `rgb565()` makes the 16-bit pixel of it. 30 instructions for 8 pixels: most of them pack the colour, which the compiler does not compute in advance.

### 2. A gradient

![A gradient](shaders/2_gradient.png)

```c
shader uint16_t gradient(vint16 x, int y)
{
   vint16 level = x * 164 >> 8;              // 0 to 255 across the 400 pixels
   return rgb565(rgb(level, level, level));
}
```

There are no fractions: `x * 164 >> 8` is x times 164/256, so 0.64. The multiplication keeps its 32 bits before the shift: one `ee.vmul.s16`. 30 instructions.

### 3. Two directions

![Red across, blue down](shaders/3_twoaxes.png)

```c
shader uint16_t twoaxes(vint16 x, int y)
{
   int blue = y * 255 / (H - 1);              // an int: once per row, a division is fine
   vint16 red = x * 164 >> 8;                 // a vint16: 8 pixels at a time
   return rgb565(rgb(red, 64, blue));
}
```

`blue` depends only on the row: an `int`, ordinary code, a division is allowed. The vector unit has no division: a division by `x` would be refused. 34 instructions.

### 4. A rainbow

![A rainbow](shaders/4_rainbow.png)

```c
shader uint16_t rainbow(vint16 x, int y)
{
   vint16 hue = x * 5 >> 1;                   // a turn (1024) across the picture
   vrgb c = rgb(128 + vsin(hue), 128 + vsin(hue + 341), 128 + vsin(hue + 683));
   return rgb565(c);
}
```

`vsin(a)` is a wave from -127 to 127, a turn is 1024. Three waves a third of a turn apart give red, green and blue. `vsin` has no table: two parabolas, a few instructions. 78 instructions.

### 5. Moving waves

![Moving waves](shaders/5_waves.png)

```c
shader uint16_t waves(vint16 x, int y)
{
   int row = y * 6 - t * 4;                   // the time t comes from the script
   vint16 hue = x * 3 + row;
   vrgb c = rgb(128 + vsin(hue), 128 + vsin(hue + 341), 128 + vsin(hue + 683));
   vint16 light = 192 + (vsin(x * 8 - t * 6) >> 1);    // 128 to 255
   return rgb565(c * light >> 8);
}
```

The shader reads the script's global `t`: changed before each `shade()`, it makes the picture move. `c * light >> 8` works on the three values of the colour at once. 111 instructions.

### 6. A disc with a soft edge

![A disc](shaders/6_disc.png)

```c
shader uint16_t disc(vint16 x, int y)
{
   int dy = y - 120;
   int dy2 = dy * dy;
   vrgb sky = rgb(20, 30, 60 + y / 2);
   vint16 dx = clamp(x - 200, -127, 127);     // dx * dx must fit 16 bits
   vint16 d2 = dx * dx + dy2;                 // distance² to the centre
   vint16 inside = clamp((6400 - d2) >> 2, 0, 256);   // radius 80: 256 inside, 0 outside
   return rgb565(lerp(sky, rgb(0xFFC040), inside));
}
```

The shader's `if`: a number from 0 to 256 that says how much of each, then `lerp(a, b, k)`, from `a` (0) to `b` (256). The edge is soft because `inside` goes from 0 to 256 over a few pixels. A vint16 holds -32768 to 32767: `dx` is kept within ±127 so that `dx * dx` fits. 59 instructions.

### 7. Glowing rings

![Glowing rings](shaders/7_rings.png)

```c
shader uint16_t rings(vint16 x, int y)
{
   int dy = y - 120;
   int dy2 = dy * dy >> 5;
   vint16 dx = x - 200;
   vint16 d = (dx * dx >> 5) + dy2;           // distance² / 32: the product keeps 32 bits before the shift
   vint16 e = vabs(((d - t) & 127) - 64);     // how far from the nearest ring
   vint16 g = lut(glow, clamp(e * 3, 0, 255));          // the light: a table
   vint16 hue = d + t * 2;
   vrgb c = rgb(128 + vsin(hue), 128 + vsin(hue + 341), 128 + vsin(hue + 683));
   vint16 core = g * g >> 10;                 // the white heart of the line
   return rgb565((c * g >> 8) + core);
}
```

`lut(table, index)` reads a global `s_int` array at 8 places, here the light of a line as a function of the distance to it: a bright core, then a halo. The vector unit can't read at 8 places, so a `lut()` is 34 ordinary instructions: the one slow operation. Additions stop at the top instead of wrapping: where `core` is added, the colour goes to white. 147 instructions.

### 8. A plasma

![A plasma](shaders/8_plasma.png)

```c
shader uint16_t plasma(vint16 x, int y)
{
   int dy = y - 120;
   int rowWave = y * 13 - t * 2;
   int ring = dy * dy >> 3;
   vint16 dx = x - 200;
   vint16 v = vsin(x * 9 + t) + vsin(rowWave) + vsin((x + y) * 6 + t * 3) + vsin((dx * dx >> 4) + ring - t * 4);
   vrgb c = rgb(128 + vsin(v * 2 + t), 128 + vsin(v * 2 + 341 + t), 128 + vsin(v * 2 + 683));
   return rgb565(c);
}
```

Four waves added, then turned into a colour by three more. `vsin(rowWave)` depends only on the row: computed once per row. 149 instructions.

---

## Three larger shaders

Each is an example sketch for the MaTouch 7" (800 x 480 RGB panel, the picture shown at 400 x 240), run on the board; the times are measured there.

### ShaderNeon: a neon kaleidoscope, 31.5 ms a frame

![ShaderNeon](shaders/9_neon.png)

[examples/matouch/ShaderNeon](../examples/matouch/ShaderNeon). Large rings, rings inside them and diamonds, mirrored four ways around the centre, that breathe while the colours run outward. The techniques of examples 6 and 7, plus two:

- the mirror is an absolute value: `vint16 ax = vabs(x - (W / 2));`, and the same for the row in an `int`;
- a pattern that repeats is a mask: `((ax + 32) & 63) - 32` is the place in a cell of 64 pixels, centred.

404 instructions for 8 pixels.

### ShaderBall: a chrome ball, ray traced, 20.7 ms a frame

![ShaderBall](../examples/matouch/ShaderBall/ball.png)

[examples/matouch/ShaderBall](../examples/matouch/ShaderBall). A ball bouncing over a checkerboard, the floor and the sky seen in it. A square root and a division per pixel, read from two tables with `lut()`; the floor's perspective and haze in `int`s, once per row; and a row the ball does not cross leaves early (`if (room <= 0) return ...;`, see [the language](#a-row-that-takes-a-shorter-way)): 76 instructions for 8 pixels there, 315 where the ball is.

### ShaderMandelbrot: a zoom over 500 frames, 52.6 ms a frame

![ShaderMandelbrot](shaders/11_mandelbrot.png)

[examples/matouch/ShaderMandelbrot](../examples/matouch/ShaderMandelbrot). The Mandelbrot set, zooming 20 times closer over 500 frames. A shader has no loop: the 32 steps of `z = z * z + c` are written one after the other, each the same 6 lines:

```c
   zr2 = zr * zr >> 12;                       // 4096 is 1
   zi2 = zi * zi >> 12;
   live = live & ((zr2 + zi2) < 16000);       // a mask: still inside the circle
   count = count - live;                      // + 1 while live (all ones is -1)
   zi = clamp((zr * zi >> 11) + ci, -8191, 8191);
   zr = clamp(zr2 - zi2 + cr, -8191, 8191);
```

It is also where 16 bits show their limit: with 4096 for 1, a point is known to 1/4096, and past 20 times neighbouring pixels would fall on the same point. A deeper zoom needs 32 bits, which the vector unit has no multiplication for. 793 instructions for 8 pixels.

[ShaderBalls](../examples/matouch/ShaderBalls) (ten bouncing balls, shaded spheres, up to 8 on a row) is a fourth example; it has not been timed on a board.

---

## The language of a shader

### What it computes with

Every `vint16` is a 16-bit number, from -32768 to 32767. There are no fractions: choose a power of two for 1 (256, 4096...) and multiply with `a * b >> n`. Each operation is one or a few PIE instructions:

| You write | PIE | |
|---|---|---|
| `a + b`, `a - b` | `ee.vadds.s16`, `ee.vsubs.s16` | stop at 32767 and -32768 instead of wrapping |
| `a * b` | `ee.vmul.s16` | the low 16 bits of the product |
| `a * b >> n` | `ssai n` + `ee.vmul.s16` | the whole product, then the shift: `x * 205 >> 8` is x times 0.8, without overflow |
| `a >> n`, `a << n` | `ee.vmul.s16` | `n` a constant; PIE has no 16-bit shift, a multiplication does it |
| `a & b`, `a \| b`, `~a` | `ee.andq`, `ee.orq`, `ee.notq` | |
| `a < b`, `a > b`, `a == b` (and `<=`, `>=`, `!=`) | `ee.vcmp.lt/gt/eq.s16` | a mask: all ones where it is true, 0 where it is not |
| `sel(mask, a, b)` | `ee.xorq`, `ee.andq` | `a` where the mask is set, `b` elsewhere: the `if` of a shader. A condition on ints alone (`sel(y == 5, a, b)`) works too |
| `vmin(a, b)`, `vmax(a, b)`, `clamp(a, low, high)`, `vabs(a)` | `ee.vmin.s16`, `ee.vmax.s16` | |
| `lerp(a, b, k)` | | from `a` (`k` = 0) to `b` (`k` = 256) |
| `vsin(a)` | | a wave from -127 to 127; a turn is 1024 |
| `lut(table, index)` | 8 ordinary loads | `table[index]` for each pixel; `table` a global `s_int` array, the index inside it (`& 255`, `clamp()`); 2 tables per shader at most |
| `rgb(r, g, b)`, `rgb(0xRRGGBB)` | | a colour. `+`, `-`, `*`, `>>`, `sel()`, `lerp()`, `vmin()`, `vmax()` work on its three values at once |
| `rgb565(colour)` | | the pixel, each value first brought between 0 and 255 |
| `rgb565swap(colour)` | | the same with its two bytes swapped, for a picture kept the way LovyanGFX keeps them |
| `rgb888(colour)`, `bgr888(colour)` | | the pixel as 3 bytes, red first (`bgr888`: blue first), each value brought between 0 and 255: only in a `shader CRGB` (below) |
| an `int` with a `vint16` | `ee.vldbc.16.ip` | the int in the 8 numbers |

The priorities are LiveScript's, as everywhere in a script: `&` and `|` bind like `*`, `>>` and `<<` like `+`. Put parentheses when in doubt.

### What a shader does not have

Because the vector unit has no instruction for it:

- no `if`, `for` or `while` on a `vint16`: every statement runs for the 8 pixels; `sel()` chooses per pixel;
- no division and no `float`: a division or a square root per pixel is a table read with `lut()`; one per row is plain `int` code;
- no `^` (the power, in LiveScript);
- no loop at all in a shader; its plain variables are `int`, one per line. An ordinary function called with ints does the rest (it can't take a `vint16`).

### A row that takes a shorter way

`if (condition on ints) return ...;`, alone on its lines, ends the shader for the whole row. The compiler writes one more loop for it, with only what comes before:

```c
   vrgb back = sel((fx & 256) == odd, rgb(tileA), rgb(tileB));   // the floor
   if (room <= 0)
   {
      return rgb565(back);                    // this row misses the ball: a much shorter loop
   }
   // ... the ball, for the rows that cross it
```

### shade() and shadeRows()

| | |
|---|---|
| `shade(picture, w, h, name)` | the `w` x `h` pixels of `picture`, a `uint16_t` array or pointer, rows one after the other |
| `shadeRows(picture, w, y0, y1, name)` | only rows `y0` to `y1` - 1: the first pixel of row `y0` goes to `picture[0]` |

The width can be anything, the picture can start anywhere. A display whose rows are further apart than the picture's width takes one row at a time:

```c
for (int y = 0; y < H; y++)
{
   shadeRows(&led16[y * 800], W, y, y + 1, name);   // a row every 800 pixels
}
```

Like any function, a shader is written above the functions that use it. A shader has a work space of its own: don't run the same shader from two tasks at once.

---

### Pictures of 3 bytes a pixel: CRGB and RGB888

A shader of type `CRGB` gives 3 bytes a pixel, red, green and blue: LED strips and matrices (`CRGB leds[]`), or a buffer in RGB888 (or BGR888). It returns `rgb888(colour)` or `bgr888(colour)`, and its picture is a `CRGB` array or pointer, or a `uint8_t` one of `3 * w * h` bytes:

```c
CRGB picture[400 * 240];

shader CRGB plasma(vint16 x, int y)
{
   int ty = y * 3 + t;
   vint16 a = vsin(x * 3 + t) + vsin(x * 2 + ty);
   vint16 b = vsin(x + ty * 2);
   return rgb888(rgb(a + 128, b + 128, 255 - a));   // bytes: red, green, blue
}
...
shade(picture, 400, 240, plasma);
```

Everything else is the same: `int`, `vint16`, `vrgb`, a row that leaves early (each `return` is an `rgb888()` or a `bgr888()`), `shade()` and `shadeRows()` with the width in pixels (`shadeRows()` writes the first pixel of row `y0` to `picture[0..2]`). The value of `rgb888()` is returned as it is: nothing is computed from it.

For 8 pixels the vector code stores two values each, red and green in one, blue in the other (two `ee.vst.128.ip`), and a short loop in ordinary instructions writes the 3 bytes of each pixel to the picture: on a picture whose bytes start on a multiple of 4 (a `CRGB leds[]` array, rows of a width that is a multiple of 4), 8 pixels at a time put together in registers and stored as 6 words, about 6.5 instructions a pixel; elsewhere one byte at a time, about 13. In QEMU the rainbow of 128 x 96 LEDs takes 20 instructions an LED as a shader, 40 as a plain loop reading the same tables, 59 calling FastLED's `hsv()` for each LED. On a MaTouch 7", with the copy one byte at a time (before the words), the 400x240 plasma above took 13.9 ms a frame in RGB888, 11.1 ms in RGB565.

[examples/matouch/ShaderRainbow888](../examples/matouch/ShaderRainbow888) is ShaderRainbow's rainbow in RGB888: each row of 800 pixels is shaded into a line of 2400 bytes, checked byte by byte against FastLED's `CHSV` (0 bytes differ), then turned into the panel's RGB565 by the sketch, as the driver of an RGB888 display would take it. The shader took 51.8 ms for the 384000 pixels, with the copy one byte at a time.

## What the compiler writes

The shader is translated before the parser reads it (`src/shader.cpp`), into plain LiveScript that the rest of the compiler compiles as usual:

- the `int` statements become an ordinary function, called once per row. It also writes, in an array, the ints the vector code needs, in the order it reads them;
- the `vint16` and `vrgb` part becomes an `__ASM__` function in PIE instructions, a loop over the row 8 pixels at a time. Each int it needs costs one instruction, `ee.vldbc.16.ip`, which reads the next one of the array and puts it in the 8 numbers;
- a row is computed 128 pixels at a time into a line in internal RAM, then copied to the picture by a loop that is itself [vectorized](details.md#loops-the-compiler-vectorizes) (RGB888: by `sh_copy888()`, an `__ASM__` function that writes the 3 bytes of each pixel).

For example 3, the row's function:

```c
int sh_twoaxes_row(int y)
{
   int blue = ((y * 255) / (H - 1));
   sh_twoaxes_tape0[7] = blue;
   sh_twoaxes_tape0[1] = 164;
   ...
}
```

and the 8 pixels, in PIE (beginning):

```
"ee.vld.128.ip q0,a6,0"      // q0 = x of the 8 pixels
"ee.vldbc.16.ip q1,a7,2"     // q1 = 164 in the 8 numbers
"ssai 8"
"ee.vmul.s16 q1,q0,q1"       // red = x * 164 >> 8
"ee.vmax.s16 q1,q1,q7"       // rgb565: between 0 (q7)
"ee.vmin.s16 q1,q6,q1"       //   and 255 (q6)
...
"ee.vst.128.ip q2,a2,16"     // 8 pixels stored
```

The vector unit has 8 registers. The values used most (0 and 255 here) keep one of their own for the whole loop; a shader that keeps more values than there are registers still works, some wait in memory. The compiler tries two orders of the operations and several choices of kept values, and keeps the shortest.

To see it all: `shaderKeepGenerated(true)` (in `shader.h`) before compiling, then `shaderGenerated()`. It starts with the cost, for each loop:

```
// shader twoaxes: 34 instructions for 8 pixels (17 PIE, 11 loads, 0 to and from slots, 6 ordinary; 10 ints read)
```

On the board the translation runs on a stack of its own (a task of a moment, 16 KB): a sketch's `loop()` stack is enough to compile a shader.

---

## Errors

A mistake in a shader is reported as any other, at its line (here by `showCompileError()`):

```
error   : Shader: if is for plain ints: use sel(mask, a, b) for vectors
line 13 :    if (v > 3)
             ^
```

Among the others: `/ is for plain ints: the vector unit has no division (use lut() with a table)`, `^ is the power in LiveScript, a shader has none`, `an array is indexed by a plain int: for 8 pixels, lut(table, index)`, `no loop in a shader`, `the shader must end with return rgb565(colour);`, `a shader CRGB returns rgb888(colour) or bgr888(colour)`.

---

## Tests and limits

- In QEMU's ESP32-S3 (`test/qemu_s3`, `./run.py shader`): `shader_ops` runs every operation, on pictures 1 to 150 pixels wide that start anywhere in memory, and checks that nothing is written around them; `shader_scene` is the ball; `shader_rgb888` the 3-byte pictures (`rgb888()`, `bgr888()`, a row that leaves early, widths 1 to 150). All are compared with the same script in C, written by `shader_c.py`, which computes one pixel at a time and shares no code with the compiler.
- On a computer (`test/host`): the errors and their lines, and that the lines after a shader keep their numbers.
- On the board: ShaderBall, ShaderNeon and ShaderMandelbrot, with a checksum of whole frames equal to the C version's; `shader_rgb888` run on the chip gives the same 9469 values as the C version.
- `uint16_t` pictures (RGB565) and 3-byte pictures (RGB888, BGR888). Not written yet: 8-bit pictures, LED strips in other orders (GRB), reading the pixels around (blur, fire), the two cores.
