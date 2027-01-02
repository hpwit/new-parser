<div align="center">

# ⚡ ESPLiveScript 2

**Write C-like scripts, compile them to real Xtensa machine code _on the ESP32 itself_, and run them. No IDE, no re-flash.**

**On the ESP32-S3, shaders: new types tell the compiler to compute 8 pixels at a time with the chip's PIE vector instructions.**

![ESP32](https://img.shields.io/badge/ESP32-S2%20%7C%20S3-E7352C?logo=espressif&logoColor=white)
![Arduino library](https://img.shields.io/badge/Arduino-library-00979D?logo=arduino&logoColor=white)
![Version](https://img.shields.io/badge/version-2.4.0-blue)
![Compiled](https://img.shields.io/badge/compiled%20to-Xtensa%20machine%20code-orange)
![Tested](https://img.shields.io/badge/tested-host%20%C2%B7%20QEMU%20%C2%B7%20fuzzer%20%C2%B7%20real%20board-brightgreen)
![Shaders](https://img.shields.io/badge/ESP32--S3-shaders%20in%20PIE%20vector%20code-blueviolet)

[Quick start](#first-light-) · [The language](#what-you-can-do-with-the-language) · [Shaders](shaders.md) · [More than leds](#more-than-a-led-language) · [Performance](#performance) · [Examples](#examples) · [Changes](../changes.md)

</div>

> This is the long page of ESPLiveScript: every feature in depth, what was measured on the boards, how the compiler works inside and how it is tested. To learn to write scripts and link them to a sketch, start with the [README](../README.md).


---

## 📖 The story

A while back I got tired of loading code onto the esp32 through an IDE every time I wanted to try a new led animation, so I wrote [ESPLiveScript](https://github.com/hpwit/asmparser): a small C-like language that compiles straight to Xtensa machine code on the esp32 itself. No interpreter, no re-flash.

It worked, people used it and [StarLight](https://github.com/MoonModules/StarLight) picked it up. This is v2: same idea, same language, rewritten from scratch, and this time checked by a test suite instead of "works on my board". I started the rewrite by hand, without any help from AI: [this commit](https://github.com/hpwit/new-parser/tree/162cedb50e240d6bd2b18e7f1c54c5674d9dde89) (May 2025) is the last version written that way. Then I used AI to complete the work: finishing the compiler, the tests, the examples and this documentation. The first version, v1, is still there: [hpwit/asmparser](https://github.com/hpwit/asmparser).

**If you know v1:** the language is very close, so most of what you know still applies. The C++ side you call from your sketch is new (`ScriptExecutable`, `parseScript()`, `bindFunction()`, `bindVariable()`), some v1 features are not there yet (see [Known limitations](#known-limitations)) and a few things changed on purpose. The differences are pointed out as we go.

---

## 🚀 Built for speed

Two goals drive this compiler. The code it makes must run as fast as code compiled by gcc, since a script is turned into Xtensa machine code on the chip, not interpreted. And the compiler itself must be fast and frugal enough to compile whole programs on the board, in seconds rather than minutes. Every change toward either goal is checked the same way: the examples, the games and the fuzzer's scripts must compile to the same bytes as before (or to code that is faster and gives the same results), on a computer, in QEMU and on the board.

Two programs show where this has got to, and on the ESP32-S3 shaders go further, with the chip's vector unit.

### A Game Boy emulator at full speed

[matouch/GameBoy](../examples/matouch/GameBoy) is an emulator of the first Game Boy written as one script of 1342 lines: its processor with every instruction timed to the clock cycle, the cartridge chips MBC1, MBC3 and MBC5, the timer, the interrupts, the picture drawn a line at a time (background, window, sprites) and the buttons. It lists the `.gb` cartridges on the SD card (or SolarOS's `/flash`) and plays the one you pick.

On the ESP32-S3 it runs **at the real Game Boy's speed: 59.7 frames a second**, measured on the board over a minute of Super Mario Land and of The Legend of Zelda: Link's Awakening (title, menus, play). Each second about 49 of those frames are drawn, as many as the 800x480 panel shows; the others are emulated without being drawn, so the game never slows down. It is exact as well as fast: it passes Blargg's `cpu_instrs` (all 11 tests) and `instr_timing`, its picture of `dmg-acid2` is identical to the reference pixel for pixel, and the emulated machine is in the same state on the board as on a computer, frame after frame (1098 frames compared). It compiles on the board in 6 seconds.

| | |
|:---:|:---:|
| <img src="../examples/matouch/GameBoy/gameboy_2048.gif" width="320" alt="2048-gb playing"> | <img src="../examples/matouch/GameBoy/gameboy_list.png" width="400" alt="The list of cartridges"> |
| *[2048-gb](https://github.com/Sanqui/2048-gb) by Sanqui (zlib licence), played by the emulator* | *The list of the cartridges found* |
| <img src="../examples/matouch/GameBoy/gameboy_cpu_instrs.png" width="320" alt="Blargg's cpu_instrs: passed all tests"> | <img src="../examples/matouch/GameBoy/gameboy_acid2.png" width="320" alt="dmg-acid2"> |
| *Blargg's `cpu_instrs`: the 11 tests of the processor pass* | *[dmg-acid2](https://github.com/mattcurrie/dmg-acid2) by Matt Currie (MIT): the reference picture, pixel for pixel* |

### GT 32: a city in 3D

[matouch/CitySandbox](../examples/matouch/CitySandbox) is GT 32, a city of 16 by 16 blocks to drive and walk through, in 3900 lines of script: traffic and traffic lights, people, shops, the police, missions, day and night. Everything is drawn by the script at 400x240: perspective projection in fixed point, polygons drawn nearest first with a coverage mask so that no pixel is drawn twice, straight into the panel's frame buffer. On the ESP32-S3 it runs at **24.4 frames a second** (27 by day). It compiles on the board in 28 seconds, or loads in a fraction of a second from a saved binary.

<img src="../examples/matouch/CitySandbox/citysandbox.gif" width="400" alt="GT 32: the title, then a drive through the city">

*The title, then a drive through the city (rendered by the script as C on a computer, frame for frame what the board draws).*

### Shaders: 8 pixels at a time with the PIE instructions

The ESP32-S3 has a vector unit, PIE: 8 registers of 128 bits and instructions that compute 8 numbers of 16 bits at once. A **shader** puts it to work without assembly. It is a function the compiler runs for every pixel of a picture, written in LiveScript with **new types** that say how often each value is computed:

| Type | Computed | Compiled to |
|---|---|---|
| `int` | once per row | ordinary Xtensa code |
| `vint16` | for 8 pixels at a time | PIE instructions (`ee.vadds.s16`, `ee.vmul.s16`, `ee.vcmp`...) |
| `vrgb` | the same, three of them | red, green and blue, each a `vint16` |

```c
shader uint16_t waves(vint16 x, int y)
{
   int row = y * 6 - t * 4;                    // an int: once per row
   vint16 hue = x * 3 + row;                   // a vint16: 8 pixels at a time
   vrgb c = rgb(128 + vsin(hue), 128 + vsin(hue + 341), 128 + vsin(hue + 683));
   return rgb565(c * (192 + (vsin(x * 8 - t * 6) >> 1)) >> 8);
}
...
shade(screen, 400, 240, waves);                // every pixel of the picture
```

Inside a shader the language is adapted to what the vector unit can do: `sel(mask, a, b)` instead of an `if` per pixel, fixed point instead of `float`, tables read with `lut()` instead of divisions. Measured on the board, the same animations written as ordinary scripts that compute one pixel at a time are **3.5 to 14 times slower**, for exactly the same pixels: a ray-traced ball takes 20.7 ms a frame instead of 73.2, a neon kaleidoscope 31.5 ms instead of 251.2, a Mandelbrot zoom 52.6 ms instead of 518 to 729.

<img src="shaders/examples.png" width="800" alt="Eight shaders, from one colour to a plasma">

*Eight shaders from [the guide](shaders.md), from one colour to a plasma. See also [Shaders: a function for every pixel](#shaders-a-function-for-every-pixel).*

### The largest programs compiled

The largest scripts compiled so far, on the ESP32-S3 (240 MHz, with the compiler's working memory in PSRAM). The binary is what `parseScriptToBinary()` saves and `createExecutableFromBuffer()` loads back, its code and the description of its functions and data:

|Script|Lines|Source|Machine code|Saved binary|Compiled on the board in|
|:----|----:|----:|----:|----:|----:|
|[Wickwire](../README_GAMES.md#wickwire-a-3d-platform-game-rendered-by-the-script) (3D platform game)|5164|127 KB|78.0 KB|104 KB|43.0 s|
|[Tramway: Old Town](../README_GAMES.md#tramway-old-town-a-city-of-trams-and-gabled-houses) (3D city of meshes)|4631|123 KB|54.9 KB|73 KB|33.3 s|
|[Far Lantern](../README_GAMES.md#far-lantern-a-space-trader) (space trader)|4496|107 KB|52.4 KB|65 KB|30.3 s|
|[GT 32](../README_GAMES.md#gt-32-a-city-to-drive-and-walk-through) (3D city)|3900|102 KB|46.3 KB|61 KB|27.7 s|
|[Lumenfall](../README_GAMES.md#lumenfall-a-platform-game-with-parallax-scrolling) (parallax platformer)|3441|80 KB|39.3 KB|48 KB|22.2 s|
|[Driftwing](../README_GAMES.md#driftwing-a-flying-game-over-a-voxel-world) (voxel flight)|2761|72 KB|31.3 KB|40 KB|17.9 s|
|[Game Boy](../examples/matouch/GameBoy) (emulator)|1342|30 KB|13.8 KB|19 KB|6.3 s|

The largest source is Wickwire's, 127 KB and 5164 lines, which gives the largest code, 78.0 KB, and the largest binary, 104 KB. The two newest games come next: Tramway (54.9 KB of code) and Far Lantern (52.4 KB); their saved binaries were measured with the compiler built on a computer, which gives GT 32's 61 KB too. The most data belongs to Driftwing: 2.2 MB of global arrays (a 1024x1024 height map and colour map), placed in PSRAM.

### How fast the compiler has become

The compiler runs on the chip, where memory is slow and scarce, so it is written for that. Its line store is a hash rather than lists it scanned for every line, which made it 2 to 3 times faster; and it no longer empties its lists one item at a time from the front, which in PSRAM moved gigabytes of memory for a large script and halved the compile time on the ESP32-S3 (GT 32 185 s to 82 s, Wickwire 332 s to 131 s). Then the optimizer stopped re-reading its text: each line is decoded once into numbers (which registers it reads and writes, whether it is a label or a call) and kept for the passes that ask again, labels are found through an index instead of a scan of the whole program per branch, and splitting a line no longer allocates every piece. The same machine code, 2.5 times sooner (GT 32 82 s to 34 s, Wickwire 131 s to 53 s). In 2.5.0 the optimizer stopped moving the rest of the program each time it removed a line from a function, and looks at a line's first word before splitting it: 18% sooner again (GT 32 34 s to 28 s, Wickwire 53 s to 43 s). The details and measurements are in [changes.md](../changes.md). A compile gives back all of its memory except the compiled script, so a board can compile one program after another.

For the speed of the code itself, see [Performance](#performance).

---

## ✨ At a glance

| | |
|:--|:--|
| 🚀 **Native speed** | No interpreter: the script becomes machine code on the chip. Loops and floats run at 0.9 to 1.2 times the time of the same code compiled by gcc, the Mandelbrot set at 25fps on 128x96 ([numbers](#performance)). |
| 🧱 **A real language** | Structs with methods and constructors, `switch`, pointers, strings, recursion, `float` and built-in fixed point (`ffloat`), multidimensional arrays ([more than leds](#more-than-a-led-language)). |
| 🔌 **Talks to your C++** | Call your own functions and use your variables (FastLED, WiFi, sensors...) with `bindFunction()` / `bindVariable()`, and share your structures. |
| 🧵 **Runs alongside your sketch** | Several scripts at once, each on its own FreeRTOS task, listed with their CPU use and paused, restarted or killed by name; GPIO interrupts calling back into the script; direct register access (a pin switched at 10MHz). |
| 📜 **Large programs too** | Whole programs of thousands of lines compile on the board, like [Valmora](../README_GAMES.md#valmora-an-adventure-in-the-style-of-the-early-role-playing-games), a top-down adventure, [Ironforge](../README_GAMES.md#ironforge-a-shooter-with-mid-90s-technology), a first-person shooter, or [Wickwire](../README_GAMES.md#wickwire-a-3d-platform-game-rendered-by-the-script), a 3D platform game of 5200 lines, and a [Game Boy emulator](#a-game-boy-emulator-at-full-speed) that runs at the real machine's speed ([games](../README_GAMES.md), [built for speed](#-built-for-speed)). |
| 💾 **Compile once, run anywhere** | Save the compiled binary to flash or SD and load it later, without the source, even from another sketch. |

---

## 🆕 What's new

2.5.0: a compiler 18% faster on the board for the same machine code (GT 32 in 28 s instead of 34), escapes in strings as in C, a `switch` of many cases found by halving, clear errors instead of wrong code for expressions too deep for the registers and for a 257th structure, and two new MaTouch games, Tramway and Far Lantern.

2.4.0: shaders on the ESP32-S3 (LiveScript compiled to PIE vector instructions, 8 pixels at a time: 3.5 to 14 times faster than the same pictures one pixel at a time), a compiler 2.5 times faster on the board for the same machine code, and CI on every push. The latest changes and their measurements are in **[changes.md](../changes.md)**.

---

## 🗺️ Contents

<!-- TOC start -->

- [Which language?](#which-language)
- [More than a led language](#more-than-a-led-language)
- [First light](#first-light-)
  * [Checking for errors](#checking-for-errors)
  * [Watching a long compile](#watching-a-long-compile)
  * [Freeing an executable](#freeing-an-executable)
  * [Where the code goes](#where-the-code-goes)
- [The function you call can have input parameters](#the-function-you-call-can-have-input-parameters)
  * [Fewer values than parameters: `argc`](#fewer-values-than-parameters-argc)
- [Filling variables from JSON](#filling-variables-from-json)
  * [Changing the settings of a running script](#changing-the-settings-of-a-running-script)
- [Interaction with pre-compiled functions](#interaction-with-pre-compiled-functions)
  * [Access to pre-compiled variables](#access-to-pre-compiled-variables)
  * [Binding an array or a pointer](#binding-an-array-or-a-pointer)
  * [Calling pre-compiled functions](#calling-pre-compiled-functions)
- [Arguments, JSON variables or bound variables?](#arguments-json-variables-or-bound-variables)
  * [Changing a bound variable from your C++ code](#changing-a-bound-variable-from-your-c-code)
- [CRGB and the hue function](#crgb-and-the-hue-function)
- [Safe mode and arrays](#safe-mode-and-arrays)
- [Variable types](#variable-types)
  * [Fixed point: ffloat](#fixed-point-ffloat)
  * [Arrays and multidimensional arrays](#arrays-and-multidimensional-arrays)
- [Structures](#structures)
- [A USB keyboard driving a script](#a-usb-keyboard-driving-a-script)
- [Saving executables](#saving-executables)
- [What you can do with the language](#what-you-can-do-with-the-language)
  * [#define, #if and the other # lines](#define-if-and-the-other--lines)
  * [sizeof](#sizeof)
  * [Assembly functions: `__ASM__`](#assembly-functions-__asm__)
- [ESP32-S3: vector code](#esp32-s3-vector-code)
  * [Loops the compiler vectorizes](#loops-the-compiler-vectorizes)
  * [When and how to write loops for the vector unit](#when-and-how-to-write-loops-for-the-vector-unit)
  * [Writing a loop so that it vectorizes: the game of life](#writing-a-loop-so-that-it-vectorizes-the-game-of-life)
  * [What happens inside](#what-happens-inside)
  * [Vector functions built in](#vector-functions-built-in)
  * [Shaders: a function for every pixel](#shaders-a-function-for-every-pixel)
  * [Vector functions: arrays, 8 numbers at a time](#vector-functions-arrays-8-numbers-at-a-time)
  * [Vector instructions in assembly](#vector-instructions-in-assembly)
- [Running scripts in the background](#running-scripts-in-the-background)
  * [RISC-V: the ESP32-S31](#risc-v-the-esp32-s31)
  * [Parameters for a task](#parameters-for-a-task)
  * [Tasks started by the script](#tasks-started-by-the-script)
  * [The script scheduler](#the-script-scheduler)
- [The network: TCP, TLS, UDP, ping](#the-network-tcp-tls-udp-ping)
- [Applications with buttons](#applications-with-buttons)
- [Interrupts](#interrupts)
- [Performance](#performance)
- [Examples](#examples)
- [Testing](#testing)
- [Known limitations](#known-limitations)
- [Conclusion](#conclusion)
- [API reference](#api-reference)

<!-- TOC end -->

---

# Which language?

A C like syntax, close to JavaScript with stronger typing. It is a loose adaptation of C, not a strict subset, but you can write programs like this:

```c
void main()
{
   int h = 1;
   while (h > 0)
   {
      for (int i = 0; i < width; i++)
      {
         for (int j = 0; j < height; j++)
         {
            render2D(i, j);
         }
      }
      show();
      h++;
   }
}
```

This library compiles and runs scripts; it doesn't give you a place to write them. SolarOS has a terminal with an editor and `asm run` / `asm save`; [LedOS](https://github.com/hpwit/LedOS) and [StarLight](https://github.com/MoonModules/StarLight) use v1.

---

# More than a led language

ESPLiveScript started as a way to try led animations without re-flashing, and the led side is still where it shines. But what you write is plain C-like code that has nothing to do with leds:

```c
struct Account
{
   int balance;
   int id;
   void deposit(int amount)
   {
      balance += amount;
   }
};

Account accounts[3];

char *level(int b)
{
   if (b >= 100)
      return "gold";
   return "standard";
}

int fact(int n)
{
   if (n <= 1)
      return 1;
   return n * fact(n - 1);
}

void main()
{
   for (int i = 0; i < 3; i++)
   {
      accounts[i].id = i;
      accounts[i].balance = 0;
      accounts[i].deposit(fact(i + 3));
   }
   for (int i = 0; i < 3; i++)
   {
      switch (accounts[i].id)
      {
      case 0:
         printfln("first account: %d (%s)", accounts[i].balance, level(accounts[i].balance));
         break;
      default:
         printfln("account %d: %d (%s)", accounts[i].id, accounts[i].balance, level(accounts[i].balance));
      }
   }
}
```

```
first account: 6 (standard)
account 1: 24 (standard)
account 2: 120 (gold)
```

What you get, led or no led:

| | |
|:--|:--|
| 🧮 **Numbers** | `int`, `int8_t`, `uint8_t`... `uint32_t`, `float`, `ffloat` fixed point, `^` power, `<<` `>>`, bitwise `&` / `\|` / `~`, `const` and `enum` |
| 🧱 **Data** | structs with methods and constructors, arrays of structs, structs by value and by pointer, 1D/2D/3D arrays, pointers, `char *` strings |
| 🔀 **Control flow** | `if`/`else`, `while`, `do`/`while`, `for`, `break`/`continue`, `switch`/`case`/`default`, the ternary operator, short-circuit `&&` / `\|\|`, recursion |
| 🧠 **Memory** | `alloc()` / `free()` with `writeInt()` / `readInt()`, `safe_mode` bounds checking |
| 🔌 **Your C++** | any function or variable of the sketch, bound by name; scripts calling them and them calling back into the script |
| 🧵 **System** | background FreeRTOS tasks, GPIO interrupts, direct register access, binaries saved and loaded |

Examples that have nothing to do with leds: [Factorial](../examples/Factorial), [SwitchCase](../examples/SwitchCase), [StringFunctions](../examples/StringFunctions), [MemoryAllocator](../examples/MemoryAllocator), [PinInterrupt](../examples/PinInterrupt), [DirectGPIO](../examples/DirectGPIO), [ExecuteAsTask](../examples/ExecuteAsTask), [SaveScriptBinary](../examples/SaveScriptBinary).

---

# First light :)

- Compile a script: `ScriptExecutable exec = parseScript(script);`
- Check that it compiled: `if (exec.isExeExists())`
- Call a function of the script by its name, for instance `main`: `exec.execute("main");`

If you run this program ([SimpleScript](../examples/SimpleScript)):

```cpp
#include "script_executable.h"

char script[] = R"EOF(
void main()
{
   for (int i = 0; i < 20; i++)
   {
      printfln("i:%2d  3*i:%2d", i, 3 * i);
   }
}
)EOF";

void setup()
{
   Serial.begin(115200);

   ScriptExecutable exec = parseScript(script);
   if (exec.isExeExists())
   {
      exec.execute("main");
   }
}

void loop()
{
}
```

the output will be:

```
i: 0 3*i: 0
i: 1 3*i: 3
i: 2 3*i: 6
...
i:19 3*i:57
```

> [!NOTE]
> `printf` and `printfln` are built in, there is nothing to bind. Same for `alloc`, `free`, `writeInt` and `readInt`, and the vector functions `vfill16`, `vcopy16`, `vadd16`... (see [Vector functions built in](#vector-functions-built-in)) (see [What you can do with the language](#what-you-can-do-with-the-language)). You can call any function of the script, not only `main`, and you get its return value back (see the next section).

## Checking for errors

`exec.isExeExists()` is `true` when the script compiled and loaded. When it is `false`, don't run it, and show why with `showCompileError()`:

```cpp
ScriptExecutable exec = parseScript(script);
if (exec.isExeExists())
{
   exec.execute("main");
}
else
{
   showCompileError();
}
```

`showCompileError()` prints the message, the line of the script, and a `^` under the place where the problem was found. Two broken scripts from [CompileErrors](../examples/CompileErrors), one using a variable that was never declared, the other missing a `;`:

```c
void main()
{
   int a = 3;
   b = a + 1;          // b was never declared
   printfln("b = %d", b);
}
```

```c
void main()
{
   int a = 3           // no ;
   a = a + 1;
   printfln("a = %d", a);
}
```

give:

```
error   : Impossible to find variable declaration
line 5  :    b = a + 1;
             ^
```

```
error   : Expecting ;
line 5  :    a = a + 1;
             ^
```

> [!NOTE]
> A missing `;` is noticed where the next statement starts, so the error points at the line after the one that lacks it. Lines count from the first line of the script text: with `R"EOF(` followed by a new line, the script's first line is an empty line 1.

`parseScript()` also prints the error by itself, in a shorter form, so you see it in the console even without calling anything.

### Calling a function the wrong way

When a call matches no function, the message says what the call asked for and which functions of that name exist:

```
error   : Function not found: setTag(P *, number); there is setTag(P *, char)
error   : Function not found: blink(number); no function has that name
error   : Function not found: make() can't give a structure: functions can't return one yet
```

`number` is any of `int`, `float`, `uint8_t`...; `char` and pointers must match.

### Showing the error your own way

To put the error on a display, a web page or a log, `lastCompileError()` gives you the same information after a failed `parseScript()` or `parseScriptToBinary()`:

```cpp
const CompileError &e = lastCompileError();
if (e.failed)
   myDisplay.printf("line %d: %s", e.line, e.message);   // "line 5: Expecting ;"
```

|`CompileError` field|What it holds|
|:----|:----|
|`failed`|`true` if the last compile failed|
|`message`|the error, e.g. `Expecting ;`|
|`line`, `position`|where it was noticed, both from 1|
|`sourceLine`|that line of the script, as written|

A failed compile leaves nothing behind: fix the script and compile it again.

## Watching a long compile

A short script compiles in a moment, but a long one takes a while on an esp32 (Wickwire's 5200 lines: five and a half minutes). `setCompileProgress()` lets your sketch show that it is working:

```cpp
void showProgress(int percent, const char *stage, void *ctx)
{
   Serial.printf("%3d%%  %s\n", percent, stage);      // " 40%  optimizing"
}

setCompileProgress(showProgress, NULL);    // before compiling
ScriptExecutable exec = parseScript(script);
setCompileProgress(NULL, NULL);            // optional: no more calls
```

|Parameter|What it holds|
|:----|:----|
|`percent`|0 to 100, never going back; 100 only once the compile succeeded|
|`stage`|`"reading"`, `"parsing"`, `"generating"`, `"optimizing"`, `"assembling"`, then `"done"` with 100|
|`ctx`|the second argument of `setCompileProgress()`, passed back unchanged: a display, a progress bar object... (`NULL` if nothing)|

- It is called for every compile (`parseScript()`, `parseScriptToBinary()`) until you call `setCompileProgress(NULL, NULL)`, about 70 to 100 times per compile, so printing a line or drawing a bar costs nothing noticeable.
- The percentage follows the clock: 50% is about half the time.
- A script with an error stops where the error is found: there is no `"done"`.
- Your function runs inside the compiler: it must not compile, load or free a script itself, and it should return quickly.

A bar on a screen, using `ctx` to reach it:

```cpp
void drawBar(int percent, const char *stage, void *ctx)
{
   LGFX *lcd = (LGFX *)ctx;
   lcd->fillRect(100, 200, percent * 6, 20, TFT_GREEN);    // 600 pixels at 100%
   lcd->setCursor(100, 230);
   lcd->printf("%-12s %3d%%", stage, percent);
}

setCompileProgress(drawBar, &lcd);
```

See [CompileProgress](../examples/CompileProgress).

## Freeing an executable

A `ScriptExecutable` frees its memory by itself when it goes out of scope. To get the memory back sooner, for instance before compiling a second script, use `exec.free()`:

```cpp
ScriptExecutable exec1 = parseScript(script1);
if (exec1.isExeExists())
{
   exec1.execute("main");
}
exec1.free(); // script1's memory is released now

ScriptExecutable exec2 = parseScript(script2);
if (exec2.isExeExists())
{
   exec2.execute("main");
}
```

> [!WARNING]
> A `ScriptExecutable` can't be copied or reassigned. For a second script, create a second `ScriptExecutable` as above.

`free()` can be called several times without harm. See [TwoScripts](../examples/TwoScripts).

## Where the code goes

By default a script's code goes into executable internal RAM and its global variables into the ordinary heap. A large script's code is tens of KB, and a firmware that has been running a while may have no free piece that big left. Two ways out:

**Hand the loader a block of your own**, set aside at start:

```cpp
#include "asm_execute.h"

static void *codeBlock;       // heap_caps_malloc(48 * 1024, MALLOC_CAP_EXEC) at start
static bool codeBlockUsed;

void *codeAlloc(size_t size)
{
   if (codeBlock && !codeBlockUsed && size <= 48 * 1024)
   {
      codeBlockUsed = true;
      return codeBlock;
   }
   return heap_caps_malloc(size, MALLOC_CAP_EXEC);   // too big, or already taken
}

void codeFree(void *code)
{
   if (code == codeBlock)
      codeBlockUsed = false;
   else
      heap_caps_free(code);
}

setExecutableAllocator(codeAlloc, codeFree);   // before loading a script
```

`setExecutableAllocator(NULL, NULL)` goes back to the default. When the code doesn't fit, the load error gives its size and the largest block there was.

**Run the code from PSRAM** (ESP32-S3 with PSRAM):

```cpp
#include "asm_execute.h"

if (!setScriptCodeMemory(SCRIPT_CODE_PSRAM))   // false on a chip that can't
   printf("no PSRAM code here\n");
ScriptExecutable exec = parseScript(script);    // this one's code is in PSRAM
setScriptCodeMemory(SCRIPT_CODE_IRAM);          // back to the default
```

`SCRIPT_CODE_AUTO` puts the code in internal RAM when a block that big is free and in PSRAM otherwise. A small script runs about as fast from PSRAM; a large one may be slower. `executableCodeMemory(&exe)` says where a loaded script went.

---

# The function you call can have input parameters

```cpp
Arguments args;
args.add(5);
int32_t result = 0;
exec.execute("fact", &args, &result);
```

> [!NOTE]
> Arguments can be `int` or `float` (and pointers, given as an `int`).

A factorial computed in the script and read back in the sketch ([Factorial](../examples/Factorial)):

```cpp
#include "script_executable.h"

char script[] = R"EOF(
int fact(int h)
{
   if (h == 1)
   {
      return 1;
   }
   return h * fact(h - 1);
}

void main()
{
}
)EOF";

void setup()
{
   Serial.begin(115200);

   ScriptExecutable exec = parseScript(script);
   if (exec.isExeExists())
   {
      Arguments args;
      for (int g = 5; g <= 7; g++)
      {
         args.clear();
         args.add(g);
         int32_t result = 0;
         if (exec.execute("fact", &args, &result))
         {
            printf("factorial of %d is %d\n", g, result);
         }
      }
   }
}

void loop()
{
}
```

```
factorial of 5 is 120
factorial of 6 is 720
factorial of 7 is 5040
```

`main()` is no exception: `exec.execute("main", &result)` gives its return value too.

## Fewer values than parameters: `argc`

A call carries up to 6 values, and they fill the parameters in order: a parameter with no value gets **0** (`0`, `0.0`, or `NULL` for a pointer), and values beyond the parameters are ignored. So a function can have optional parameters. When "0" and "nothing" must be told apart, bind a variable, conventionally `argc`, and set it before each call:

```cpp
int argc = 0;    // how many values the sketch gives main()

void setup()
{
   bindVariable((char *)"int", (char *)"argc", NULL, &argc);    // before compiling
   ScriptExecutable exec = parseScript(script);

   argc = 0;
   exec.execute("main");                    // main() with no value: the whole table

   int32_t values[1] = {40};
   argc = 1;
   exec.execute("main", values, 1);         // main(40): only fib(40)
}
```

```c
int fib(int n)
{
   if (n < 2)
      return n;
   return fib(n - 1) + fib(n - 2);
}

int main(int n)
{
   if (argc > 0)                            // a value was given: n is it
   {
      printfln("fib(%d) = %d", n, fib(n));
      return 0;
   }
   for (int i = 0; i <= 20; i++)            // none: n is 0, and means nothing
      printfln("fib(%d) = %d", i, fib(i));
   return 0;
}
```

A script then works like a command-line program: SolarOS's `asm run fib.sc 40` passes the `40` to `main` this way.

---

# Filling variables from JSON

A script can take its settings from a JSON document: a web page, an MQTT message or a file sends new values, and the script uses them without being recompiled. In the script, `json` says where each variable's value is in the document:

```c
json dp.value as int g2;              // the number at dp.value
json dp2 as float x;
json "name" as char label[16];        // a string, cut to fit if longer
json "steps" as int steps[3];         // a JSON array fills an array
json "speed" as int speed = 50;       // 50 unless the JSON has a "speed"

void main()
{
   printfln("%s: x = %f, g2 = %d, speed %d", label, x, g2, speed);
}
```

and the sketch gives the document when it runs a function:

```cpp
#include <ArduinoJson.h>               // switches the JSON support on
#include "script_executable.h"

static ScriptExecutable exec = parseScript(script);
exec.execute("main", "{\"dp\":{\"value\":6},\"dp2\":4.5,\"name\":\"first run\",\"steps\":[1,2,3]}");
```

| Call | What it does |
|---|---|
| `execute(name, json, result)` | Runs the script's initialization, then fills the `json` variables, then calls `name`. A JSON value wins over the variable's initial value. |
| `executeOnly(name, json, result)` | Fills the variables and calls `name`, without the initialization: the other globals keep their values. |
| `updateJson(json)` | Only fills the variables (v1's `updateParam()`), for a script that runs on its own task, say. |

Each returns `false` when the JSON can't be read, and says why on the console.

| In the script | Meaning |
|---|---|
| `json a.b.c as int v;` | The value at key `a`, then `b`, then `c`. |
| `json "a.b" as int v;` | The same, quoted: needed when a key isn't a plain name, or for an array index (`"list.1"`, the second element). |
| `json "p" as int v = 50;` | An initial value, used until a JSON sets it. |

> [!NOTE]
> - The types are `int`, `uint32_t`, `uint16_t`, `s_int`, `uint8_t`, `bool`, `char`, `float` and `ffloat`. A `char` array takes a string, cut to its size; any other array takes a JSON array.
> - A key the document doesn't have leaves its variable as it was, so a JSON can change only some of the settings.
> - The JSON support needs the [ArduinoJson](https://arduinojson.org) library (version 6 or 7) and comes on when the sketch includes `<ArduinoJson.h>`.
> - A script saved with [parseScriptToBinary()](#saving-executables) keeps its `json` variables.

See [JsonInput](../examples/JsonInput).

## Changing the settings of a running script

A script running on its own task (`executeAsTask()`) can get new settings while it runs: `updateJson()` writes the values into the script's variables, from any task, and the script sees them at its next read. A value the script copied into a local variable stays old, and the values change one after another, so a frame can mix old and new settings.

When the settings must change together, let the script pick them up at a point it chooses, through a function it calls at the top of its loop:

```cpp
static ScriptExecutable *script = NULL;
static const char *volatile pendingJson = NULL;   // set by your web or MQTT handler

void applySettings()                              // called by the script
{
   const char *json = __atomic_exchange_n(&pendingJson, (const char *)NULL, __ATOMIC_ACQ_REL);
   if (json != NULL && script != NULL)
      script->updateJson(json);
}
```

```c
void main()
{
   while (true)
   {
      applySettings();          // the settings change here, all at once
      ...                       // one frame with consistent settings
      wait(50);
   }
}
```

On a running script, use `updateJson()` only, not `execute()`/`executeOnly()` from another task. See [JsonLiveSettings](../examples/JsonLiveSettings).

---

# Interaction with pre-compiled functions

A script can't do everything the Espressif compiler can: no WiFi, no SPI or I2C, and you don't want to rewrite FastLED in a script. So a script can call your pre-compiled C++ functions and read/write your C++ variables, bound by name with `bindFunction()` and `bindVariable()` (`binding.h`), called **before** `parseScript()`.

## Access to pre-compiled variables

```cpp
bindVariable((char *)"type", (char *)"name_in_the_script", arraySizeOrNull, (void *)&variable);
```

The script declares the variable `external` and works on your variable itself, not a copy:

```cpp
#include "script_executable.h"
#include "binding.h"

int variable = 0;
uint16_t _array[10];

char script[] = R"EOF(
external int value;
external uint16_t array[10];

void fillArray()
{
   for (int i = 0; i < 10; i++)
   {
      array[i] = i * 3;
   }
}
void change()
{
   value = value + 2;
}
void main()
{
   printfln("value: %d", value);
}
)EOF";

void setup()
{
   Serial.begin(115200);

   bindVariable((char *)"int", (char *)"value", NULL, (void *)&variable);
   bindVariable((char *)"uint16_t", (char *)"array", (char *)"[10]", (void *)_array);

   ScriptExecutable exec = parseScript(script);
   if (exec.isExeExists())
   {
      variable = 5;
      exec.execute("main");
      variable = 240;
      exec.execute("main");

      variable = 15;
      printf("old value:%d ", variable);
      exec.execute("change");
      printf("new value:%d\n", variable);

      exec.execute("fillArray");
      for (int i = 0; i < 10; i++)
      {
         printf("%d:%d\n", i, _array[i]);
      }
   }
}

void loop()
{
}
```

```
value: 5
value: 240
old value:15 new value:17
0:0
1:3
2:6
...
9:27
```

## Binding an array or a pointer

An array and a pointer are bound differently, as in C:

- an **array**, `CRGB leds[64];`, *is* the pixels: give the array's address and its size (or `"[]"`);
- a **pointer**, `CRGB *frame;`, *holds* the address of the pixels: give the address of the pointer variable, and the script follows it each time, so you can point it elsewhere while the script runs (double buffering).

```cpp
#include "script_executable.h"
#include "binding.h"

CRGB leds[64];                 // an array
CRGB bufferA[64], bufferB[64];
CRGB *frame = bufferA;         // a pointer

char script[] = R"EOF(
void main()
{
   leds[3] = CRGB(255, 0, 0);     // into the array leds
   frame[3] = CRGB(0, 255, 0);    // where frame points
}
)EOF";

void setup()
{
   // the array: its own address; the size can be left out with "[]"
   bindVariable((char *)"CRGB", (char *)"leds", (char *)"[]", (void *)leds);
   // the pointer: the address of the pointer variable, no size
   bindVariable((char *)"CRGB *", (char *)"frame", NULL, (void *)&frame);

   static ScriptExecutable exec = parseScript(script);
   exec.execute("main");          // leds[3] is red, bufferA[3] green

   frame = bufferB;               // point elsewhere: the script follows
   exec.execute("main");          // bufferB[3] is green
}
```

| | Array | Pointer |
|---|---|---|
| Type | `"CRGB"` | `"CRGB *"` |
| Size | `"[64]"`, or `"[]"` | `NULL` |
| Address | `(void *)leds` | `(void *)&frame` |
| Use it for | a buffer that stays where it is | a buffer you change while the script runs |

> [!WARNING]
> Mixing them up crashes the board: `bindVariable("CRGB *", "leds", "", (void *)leds)` tells the script that a pointer is stored where the pixels are. Give the array type with `"[]"`, or bind a pointer variable with `&`.

A script can give a bound variable dimensions by declaring it: with `external CRGB leds[96, 128];`, both `leds[y, x]` and `leds[i]` work, for an array binding as for a pointer binding.

## Calling pre-compiled functions

```cpp
bindFunction((char *)"return_type", (char *)"name_in_the_script", (char *)"argument_types", (void *)function);
```

```cpp
#include "script_executable.h"
#include "binding.h"

void displayfloat(float nb)
{
   printf("from pre-compiled %f\n", nb);
}
float calcul(int pos)
{
   return (float)pos / 34.0;
}
void otherfunction()
{
   printf("from other function\n");
}

char script[] = R"EOF(
external float calc(int pos);
external void displayfloat(float nb);
external void otherfunction();

void main()
{
   float h = calc(52);
   displayfloat(h);
   otherfunction();
}
)EOF";

void setup()
{
   Serial.begin(115200);

   bindFunction((char *)"float", (char *)"calc", (char *)"int", (void *)calcul);
   bindFunction((char *)"void", (char *)"displayfloat", (char *)"float", (void *)displayfloat);
   bindFunction((char *)"void", (char *)"otherfunction", NULL, (void *)otherfunction);

   ScriptExecutable exec = parseScript(script);
   if (exec.isExeExists())
   {
      exec.execute("main");
   }
}

void loop()
{
}
```

```
from pre-compiled 1.529412
from other function
```

The argument types may also name the parameters, as in C: `"int x,int y"`, `"uint8_t *buf, int len"`, or only some of them (`"int ,int h"`). The names are only for the reader (an editor can show them as a hint); the types are what count, so `"int,int"` and `"int x,int y"` bind the same function.

For bigger sketches built the same way, see [StructsAndHostBindings](../examples/StructsAndHostBindings) and [BouncingBalls](../examples/BouncingBalls). A variable or a parameter can also have the type of one of your sketch's structures: see [Structures](#structures).

---

# Arguments, JSON variables or bound variables?

There are three ways to give values to a script:

```c
void run(int speed) { ... }                  // 1. an argument
json "speed" as int speed;                   // 2. a JSON variable
external int speed;                          // 3. a bound variable (bindVariable() in the sketch)
```

| | Argument | JSON variable | Bound variable |
|---|---|---|---|
| The sketch gives it with | `execute(name, args)`, at each call | a JSON text: `execute(name, json)` or `updateJson(json)` | nothing: the script uses the sketch's variable itself |
| A change reaches the script | at the next call | when `updateJson()` runs | at once |
| What the script writes | stays in the function | stays in the script | goes straight into the sketch's variable |
| Cost per call | 6.1 µs with 3 values (4.2 µs with none) | 112 µs with a 3-key JSON | nothing to pass |
| Types | numbers, `char *`, structures and pointers | numbers, `char` strings, arrays | any: arrays, structures, pointers |
| Best for | values that change at every call | settings that arrive as text (web page, MQTT, file) | data both sides use while the script runs (a sensor, a led buffer) |

Costs measured on an esp32 at 240MHz. Reading a JSON document takes about 100 µs: give JSON when settings change, not at every frame.

## Changing a bound variable from your C++ code

The script reads and writes a bound variable in your variable's own memory. When your code changes it, the script sees the new value at its next read, even while it runs on its own task on the other core:

```cpp
volatile int brightness = 100;                // shared with a running script
bindVariable((char *)"int", (char *)"brightness", NULL, (void *)&brightness);
...
exec.executeAsTask("main");                   // the script loops, reading brightness

void loop()
{
   brightness = analogRead(34) / 16;          // the script's next frame uses it
}
```

> [!NOTE]
> - Declare a variable `volatile` when your code and a running script both use it.
> - A copy stays old: `int b = brightness;` in the script keeps the value of that moment.
> - Each number changes in one go, but several variables change one after another. When several values must change together, let the script take them through a function it calls (as in [Changing the settings of a running script](#changing-the-settings-of-a-running-script)), or use a mutex in a function both call.

---

# CRGB and the hue function

If you are playing with leds, `CRGB` (and `CRGBW`) is part of the language, nothing to bind:
```c
CRGB color = CRGB(red, green, blue);
```

Its bytes are the members `red`, `green` and `blue` (and `white` for a `CRGBW`), as in FastLED, read and written anywhere: a variable, an array, the sketch's `leds`, through a pointer.
```c
leds[i].red = 255;                 // only the red of LED i
leds[i + 1].green += 16;
int level = leds[j].blue;
CRGB *p = &leds[8];
p->red = p[1].red / 2;
```
A structure of the script can't hold a `CRGB` (nor another structure) yet.

**Unlike v1 there is no built-in `hsv()` and no `USE_FASTLED` switch.** Bind `hsv()`, your `leds` array and your driver's `show()` like any other function or variable:

```cpp
#include "script_executable.h"
#include "binding.h"
#define NUM_LEDS 256

CRGB ledsBuffer[NUM_LEDS];
CRGB scriptHsv(int hue, int sat, int val) { return CHSV(hue, sat, val); } // with FastLED
void scriptShow() { FastLED.show(); }

char script[] = R"EOF(
external CRGB leds[256];
external CRGB hsv(int h, int s, int v);
external void show();

void main()
{
   int k = 0;
   while (true)
   {
      for (int i = 0; i < 16; i++)
         for (int j = 0; j < 16; j++)
            leds[j * 16 + i] = hsv(i + j + k, 255, 255);
      k++;
      show();
   }
}
)EOF";

void setup()
{
   Serial.begin(115200);
   FastLED.addLeds<NEOPIXEL, DATA_PIN>(ledsBuffer, NUM_LEDS);

   bindVariable((char *)"CRGB", (char *)"leds", (char *)"[256]", (void *)ledsBuffer);
   bindFunction((char *)"CRGB", (char *)"hsv", (char *)"int,int,int", (void *)scriptHsv);
   bindFunction((char *)"void", (char *)"show", NULL, (void *)scriptShow);

   ScriptExecutable exec = parseScript(script);
   if (exec.isExeExists())
   {
      exec.execute("main");
   }
}

void loop()
{
}
```

See [BouncingBalls](../examples/BouncingBalls) for a complete working version, and [DisplayIcon](../examples/DisplayIcon), v1's `dsiplayicon.sc`: a ghost, Mario and a cherry moving over a scrolling rainbow on a 128x96 matrix, with two lines of text scrolling in the Amstrad CPC 464's 8x8 letters.

![The first 216 frames of DisplayIcon](../examples/DisplayIcon/dsiplayicon.gif)

---

# Safe mode and arrays

This script writes past the end of its array, with unintended consequences:

```c
external uint16_t array[10];

void main()
{
   for (int i = 0; i < 200; i++)
   {
      array[i] = 200;
   }
}
```

Put `safe_mode` in the script (no `#`, same as v1):

```c
safe_mode
external uint16_t array[10];
...
```

and you get

```
Execution error: index 10 is out of bounds for array 'array' (size 10)
```

The write doesn't happen and the script stops: you are back in your sketch and `execute()` returns `false`. The details stay available until the next call:

```cpp
ScriptExecutable exec = parseScript(script);
if (!exec.execute("main") && exec.hasRuntimeError())
{
   const runtime_error_struct &e = exec.runtimeError();
   // e.array == "array", e.size == 10, e.index == 10
}
```

To report the error your own way, install a handler, called instead of the console message:

```cpp
#include "runtime_functions.h"

void onBoundsError(const runtime_error_struct *e)
{
   Serial.printf("%s[%d] out of range (size %u)\n", e->array, (int)e->index, (unsigned)e->size);
}

onScriptRuntimeError = onBoundsError;
```

Checked: writes to global and `external` arrays declared with a size, negative indexes included. Not checked: reads, plain pointers, and arrays declared without a size. `safe_mode` applies to the script it is written in. Its loops are not vectorized (on the ESP32-S3), so that every write is checked.

> [!TIP]
> Checked writes are slower: use `safe_mode` when you are hunting an indexing bug. See [SafeMode](../examples/SafeMode).

---

# Variable types

* `uint8_t`
* `char`
* `bool`: `true`, `false`
* `int`: 4 bytes
* `s_int`: 2 bytes
* `uint16_t`
* `uint32_t`
* `float`
* `ffloat`: fixed point written like a float (see below)
* `CRGB`
* `CRGBW`

## Fixed point: ffloat

`ffloat` is a 32-bit fixed-point number, about ±32768 in steps of 1/65536. You write it exactly like a float, and it is computed with integer instructions:

```c
ffloat m = 2.3 / 4 + 2;     // computed at compile time: 2.575
ffloat k = m * 0.5;
if (k > 1.25)
   k = k / 3;
int i = m;                  // 2 (toward zero, like a float)
```

What you need to know:
- an `int` meeting an `ffloat` is converted for you, and `int i = x;` truncates toward zero like a float;
- the type you assign to decides how the expression is computed: `ffloat r = 7 / 2;` is 3.5, `int k = m * 2;` converts `m` to an int first;
- dividing by zero gives the largest value with the result's sign; it doesn't crash;
- results outside ±32768 wrap around like an int. Watch squares and powers: [BouncingBallsFfloat](../examples/BouncingBallsFfloat) computes `(distance / r²)²` instead of `distance² / r⁴`;
- `printfln("%f", x)` prints it: in the `...` of a printf-like function an `ffloat` goes as the `float` it stands for. For `%d`, write `(int)(x)`.

> [!TIP]
> The esp32 has a hardware FPU, so `float` is already fast. `ffloat` wins where there are many conversions, divisions and integer mixing: the Mandelbrot runs 31% faster in `ffloat` (see [Performance](#performance)).

See [MandelbrotFfloat](../examples/MandelbrotFfloat), [MandelbrotFixedPoint](../examples/MandelbrotFixedPoint) (the same picture with the scaling done by hand) and [FloatVsFfloat](../examples/FloatVsFfloat).

## Arrays and multidimensional arrays

```c
//definitions
int array[23];
int array2D[height, width];
int array3D[depth, height, width];

//usage
int h = array3D[2, 12, 23];
```

An array given its values can leave its size out, and `for (x in array)` goes through its elements:

```c
int notes[] = {60, 62, 64, 65};   // 4 elements

void main()
{
   for (n in notes)               // n takes each element in turn
      printfln("%d", n);
   for (int n : notes) { }        // the C++ form, with a type
}
```

`break` and `continue` work as in any loop. The array needs one dimension and a known size. Without a type, a variable of that name that already exists receives the elements.

An array of structures takes one `{...}` per element, laid out as in C. In the loop, the variable *is* the element, so changing a field changes the array:

```c
struct voice { int note; float gain; };
voice voices[] = {{60, 0.5}, {64, 1.0}, {67, 0.25}};

for (v in voices)
   v.gain = v.gain * 2;
```

Strings work the same way: an array of `char *`, and a `char *` field in a structure, take their strings in the braces:

```c
char *colors[] = {"red", "green", "blue"};

struct item { char *name; int price; };
item shop[] = {{"apple", 3}, {"kiwi", 25}};

for (c in colors) printfln("%s", c);          // c is a char *
for (i in shop) printfln("%s costs %d", i.name, i.price);
shop[1].name = "golden kiwi";
```

Example: [ForInArrays](../examples/ForInArrays/ForInArrays.ino).

---

# Structures

A structure groups fields, and optionally methods and a constructor, into a type of its own. They behave like C's: same memory layout, passed to functions by value or by pointer, and shared with your sketch's C++ structures.

## Defining a structure

```c
struct ball
{
   float vx, vy, xc, yc, r;
   int color;

   ball()                      // constructor: runs for every ball declared
   {
      vx = rand(300) / 255.0;
      color = rand(255);
   }

   void move()                 // method: the fields are in scope
   {
      xc = xc + vx;
   }
};

ball balls[20];                // an array of structures

void main()
{
   balls[3].move();
   ball one = ball();          // same as `ball one;`
}
```

> [!NOTE]
> - A definition ends with `};` as in C.
> - A constructor can take arguments: `varname d2 = varname(23);`.
> - A function or method must be defined before it is called.

The fields are laid out as the ESP32's C compiler lays them out (each at a multiple of its own alignment), so a script and your sketch can read the same bytes:

| Type | Size | Aligned on |
|---|---|---|
| `char`, `uint8_t`, `bool` | 1 | 1 |
| `uint16_t`, `s_int` | 2 | 2 |
| `int`, `uint32_t`, `float`, `ffloat` | 4 | 4 |
| `CRGB` / `CRGBW` | 3 / 4 | 1 |

## Structures as function arguments

**By value**, the function works on its own copy; **by pointer**, on the caller's structure:

```c
struct ball
{
   int x;
   int y;
   int dx;
   int dy;
};

ball balls[3];

int distance2(ball b, int x, int y)   // by value: changes stay in the copy
{
   b.x = b.x - x;
   b.y = b.y - y;
   return b.x * b.x + b.y * b.y;
}

void step(ball *b)                    // by pointer: changes the caller's ball
{
   b->x = b->x + b->dx;
   b->y = b->y + b->dy;
}

void stepAll(ball *b, int n)          // a pointer to the first of n balls
{
   for (int i = 0; i < n; i++)
      step(&b[i]);
}

void main()
{
   ball one;
   one.x = 0;
   one.dx = 5;
   step(&one);                        // one.x is now 5
   stepAll(balls, 3);                 // an array name is a pointer to its first element
   int d = distance2(balls[1], 50, 50);
}
```

| You write | It means |
|---|---|
| `void f(ball b)` | `b` is a copy of the argument: `f(g)`, `f(arr[i])`, `f(p[i])` |
| `void f(ball *b)` | `b` points to the caller's structure: `f(&g)`, `f(arr)`, `f(&arr[i])`, `f(p)` |
| `b->x`, `b[i].x` | a field through the pointer (`b.x` is accepted too) |
| `&g`, `&arr[i]`, `&g.x`, `&b[i]` | the address of a variable, an element, a field |
| `*p` | the value `p` points to, the same as `p[0]` |

Pointers to numbers work the same way: `int *q = &arr[2]; *q = 9;`.

## Sharing a structure with the sketch

`bindStruct()` gives the script the definition of one of your sketch's structures, once for every script compiled afterwards. `SCRIPT_STRUCT(name, { fields })` declares the C++ struct and keeps its text in `name_definition`, so you write it only once:

```cpp
#include "script_executable.h"
#include "binding.h"

SCRIPT_STRUCT(sensor, {
   char id;
   int value;
   uint16_t count;
   float average;
})

sensor probe = {'A', 10, 0, 0};
sensor probes[3];

char script[] = R"EOF(
void main()
{
   probe.count = probe.count + 1;            // sensor is not defined in the script
   for (int i = 0; i < 3; i++)
      probes[i].average = probes[i].value / 8.0;
}
)EOF";

void setup()
{
   bindStruct(sensor_definition);
   bindVariable((char *)"sensor", (char *)"probe", NULL, (void *)&probe);
   bindVariable((char *)"sensor", (char *)"probes", (char *)"[3]", (void *)probes);
   static ScriptExecutable exec = parseScript(script);
   exec.execute("main");
   // probe and probes now hold what the script wrote
}
```

Call `bindStruct()` before `parseScript()`. Bound structures work everywhere a script structure does: by value, with `&probe`, through pointers. See [HostStructs](../examples/HostStructs).

## A structure from a library

When the structure comes from a library's header, like the USB keyboard library's `key_return`, use `BIND_STRUCT` with the type and every field in order:

```cpp
#include "binding.h"
#include "keyboard.h"          // struct key_return { unsigned char key_char; unsigned char key_code; };

key_return key_char;           // the library fills it

void setup()
{
   BIND_STRUCT(key_return, key_char, key_code);
   bindVariable((char *)"key_return", (char *)"key", NULL, (void *)&key_char);
   ...
}
```

```c
void keyboard()
{
   printfln("%d:%c", key.key_code, key.key_char);
}
```

`BIND_STRUCT` checks that the script would see every field where C has it; if not, nothing is bound and it says why (`BIND_STRUCT(LibMix): 20 bytes in C, 16 from the fields listed; a field is missing`). Fields can be numbers, `char` or `bool` of 1, 2 or 4 bytes, 16 at most. `struct tm` works too: `BIND_STRUCT(tm, tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst);`. See [LibraryStruct](../examples/LibraryStruct).

## The sketch calling a script with a structure

A structure goes as its address; the script function takes a pointer:

```cpp
SCRIPT_STRUCT(key_event, {
   char key;
   char code;
})

char script[] = R"EOF(
void keyboard(key_event *k)
{
   printfln("key '%c' code %d", k->key, k->code);
}
)EOF";

void onKey(char key, char code)          // your event handler
{
   key_event k = {key, code};
   Arguments args;
   args.add((int)(uintptr_t)&k);
   exec.execute("keyboard", &args);      // the script reads your k directly
}
```

Remember `bindStruct(key_event_definition);` before compiling.

## Limits and error messages

| Message | What to do |
|---|---|
| *A structure passed by value must be one of the first 6 arguments* | Move it earlier, or pass a pointer. |
| *This member can't be used through a pointer (only plain numbers and char)* | Read a `CRGB` field through the variable itself, or pass the structure by value. |
| *Can't take the address of this variable* | Use a global, or take the address of the whole local structure. |
| *\* needs a pointer variable* | Use `x` itself, or declare it `T *x`. |
| *Structure already defined differently (bindStruct)* | Remove the script's definition, or make it identical. |
| *Too many fields in the structure* | Split it into two structures. |
| *Too many structures: 256 at most, the host's included* | A structure's index is kept in a byte: merge some, or keep the host's to those the script uses. |
| *Expression too deep for the registers: put part of it in a variable first* | Each level nested on the right (`a - (b * (c + ...))`) takes a register: up to 13 levels fit (9 in a store to an array element, `t[k] = ...`). Compute the innermost part into a local first. |

The mistakes in a `#` line or a macro start with *In a # line or a macro:* and say which (an `#if` without its `#endif`, a wrong number of arguments...).

A function can't return a structure yet: return a field, or write into a structure passed by pointer.

The arguments of a call are computed from the last to the first. C leaves the order open, and a C compiler on a computer often goes the other way: with two calls that change something as arguments, `f(rand(), rand())`, the script and the same code compiled as C can get different values. Compute them into variables first when the order matters.

| Example | What it shows |
|---|---|
| [StructArguments](../examples/StructArguments) | By value, by pointer, `->`, `&b[i]`, and the sketch calling `keyboard(key_event *k)` with its own struct. |
| [HostStructs](../examples/HostStructs) | `SCRIPT_STRUCT` and `bindStruct()`: a struct and an array of structs shared with the sketch. |
| [LibraryStruct](../examples/LibraryStruct) | `BIND_STRUCT()`: the USB keyboard's `key_return` and `struct tm` used by a script. |
| [BouncingBalls](../examples/BouncingBalls) | Methods, a constructor and an array of structures. |

---

# A USB keyboard driving a script

[KeyboardTest](../examples/KeyboardTest) connects a USB keyboard to a script on an **ESP32-S3** (its USB port can be a host; the plain ESP32 has none): every key you press runs the script's `keyboard()` function, which echoes the key, keeps the line being typed and prints it on Enter. It needs the `ESP32_USB_Host_HID` library in the version with the `hid_keyboard_print_char` hook (the example's comments show the few lines to add to `keyboard.h` if yours doesn't have it; `hid_keyboard_release_char`, optional, reports releases for games that move while a key is held).

The sketch binds the library's key structure and lets the script register itself:

```cpp
key_return lastKey;                                   // the last key

BIND_STRUCT(key_return, key_char, key_code);
bindVariable((char *)"key_return", (char *)"key", NULL, (void *)&lastKey);   // `key` in the script
bindFunction((char *)"void", (char *)"setup_keyboard", (char *)"uint32_t", (void *)setup_keyboard);

void print_char(key_return k)                         // the library calls it on each key
{
   lastKey = k;
   if (keyboardScript != NULL)
      keyboardScript->executeOnly("keyboard");
}

static ScriptExecutable exec = parseScript(script);   // static: keys arrive after setup()
exec.execute("main");                                 // main() calls setup_keyboard(_handle_)
hid_keyboard_print_char = print_char;
app_main_keyboard();                                  // start the USB host last
```

`executeOnly()`, not `execute()`: `execute()` would run the script's initialization again on every key and reset its globals.

```c
char line[100];
int len = 0;

void keyboard()
{
   if (key.key_code == 40)            // Enter: show the line typed
   {
      printf("line (%d chars): ", len);
      for (int i = 0; i < len; i++)
         printf("%c", line[i]);
      printfln("");
      len = 0;
   }
   else if (key.key_code == 42)       // Backspace
   {
      if (len > 0)
         len--;
   }
   else if (key.key_char != 0 && len < 99)
   {
      line[len] = key.key_char;
      len++;
      printfln("key '%c' code %d", key.key_char, key.key_code);
   }
}

void main()
{
   setup_keyboard(_handle_);
   printfln("ready: type on the USB keyboard, Enter shows the line");
}
```

`key_code` is the USB HID code of the key (40 Enter, 42 Backspace, 41 Escape, 79 to 82 the arrows), and `key_char` the character it types, or 0. Keep `keyboard()` short: it runs on the keyboard library's task. The games of [README_GAMES.md](../README_GAMES.md) are driven this way.

---

# Saving executables

Compile a script once, save the binary to LittleFS or an SD card, and run it later without the source, even from another sketch.

To compile without loading or running: `parseScriptToBinary()`. It returns `NULL` (and has printed the error) if something went wrong:

```cpp
uint32_t size = 0;
uint8_t *serialized = parseScriptToBinary(script, &size);
if (serialized != NULL)
{
   // ... write serialized (size bytes) to LittleFS / SD ...
   free(serialized);
}
```

To load it back, `createExecutableFromBuffer()` gives you a normal `ScriptExecutable`:

```cpp
// another sketch, later: doesn't need the source
bindVariable(...);   // same external names as when it was compiled
bindFunction(...);
// ... read the saved bytes into buf ...
ScriptExecutable exec = createExecutableFromBuffer(buf, size);
if (exec.isExeExists())
{
   int32_t result = 0;
   exec.execute("someFunction", &result);
}
else
{
   printf("cannot load: %s\n", lastLoadError());
}
```

Or straight from a file, without reading it into memory first:

```cpp
File f = FFat.open("/game.bin");   // LittleFS, SD, ...
ScriptExecutable exec = createExecutableFromStream(
    [](void *ctx, uint8_t *buf, size_t len) -> size_t { return ((File *)ctx)->read(buf, len); }, &f);
f.close();
```

With a `FILE *` from `fopen()`, the reader is `fread(buf, 1, len, (FILE *)ctx)`.

| `lastLoadError()` | Means |
|---|---|
| `missing binding: led16, show16()` | the binary uses names this program has not bound (every one is listed): bind them before loading |
| `not a valid binary: ...` | the buffer is not what `parseScriptToBinary()` made, or it is cut short |
| `could not allocate N bytes of executable memory ...` | no free block of executable memory is that big: see [Where the code goes](#where-the-code-goes) |
| `could not allocate N bytes for this script's data ...` | no room for its global variables |

It is `""` after a load that worked. The bound functions and variables are not saved with the binary: they are matched by name when it loads, so the two sketches only need to agree on the names. See [SaveScriptBinary](../examples/SaveScriptBinary) and [LoadScriptBinary](../examples/LoadScriptBinary); the [GameLauncher](../README_GAMES.md#gamelauncher-games-from-the-ffat-partition) runs a dozen games this way.

---

# What you can do with the language

- loops (`while`, `do`/`while`, `for`), `break`, `continue`
- `if`, `else`, `(test) ? true_statement : false_statement`
- `switch`/`case`/`default`, as in C (see [SwitchCase](../examples/SwitchCase)):

  ```c
  switch (mode)
  {
  case MODE_FIRE:
     drawFire();
     break;
  case 1:
  case 2:            // either 1 or 2
     drawStars(mode);
     break;
  default:
  {
     int t = millis() / 100;   // a braced body can have its own variables
     drawPlasma(t);
  }
  }
  ```
  The case values are integer constants (a number, hex, negative, a character, a `#define`, a `const` or an `enum` value).
- blocks `{ ... }` with their own local variables
- `++`, `--` for integers and pointers; `+=`, `-=`, `/=`, `*=`, `%=`, `&=`, `|=`, `<<=`, `>>=`: on a variable, an array element (`score[i]++`, `grid[y, x] += 2`), a member (`p.x -= 1`, `p->lives--`), as statements (not inside an expression: `j = i++` is not possible). There is no `^=` (`^` is the power)
- arrays and structures with their values, in a function too:

  ```c
  int k[3] = {1, x, f(x)};       // any values
  int row[8] = {1};              // the others are 0
  float gain[] = {0.5, 1.0, 2.0};
  int m[2][3] = {{1, 2, 3}, {4, 5, 6}};
  pt p = {3, 4};
  ```
  A function's array is kept with the globals: it costs no stack, and a recursive call shares it.
- `const` numbers and `enum`:

  ```c
  const int W = 64, H = 32;
  const float GRAVITY = 0.25;
  enum State { IDLE, RUN = 10, JUMP };   // 0, 10, 11

  uint8_t grid[H][W];
  int cells[W * H];
  State s = JUMP;
  ```
  A global `const` number is replaced by its value, as a `#define` is: it takes no memory, and can be an array's size or a `case`. In front of anything else (a pointer, an array, a local) `const` is accepted and changes nothing: the compiler does not refuse a store.
- characters: `'a'` is its code, an `int` (`'\n'`, `'\t'`, `'\\'`, `'\''`, `'\0'`); numbers in hex `0x1F` and binary `0b101`
- `uint8_t`, `uint16_t`, `int8_t` and `s_int` wrap around when a value is stored in them, variables in registers and parameters included
- pointers
- strings as `char *`: functions returning one, `char *` parameters, `%s` in `printfln` (see [StringFunctions](../examples/StringFunctions)). In a string, `\"`, `\\`, `\t`, `\r` and `\e` (Escape, 27) are as in C; `\n` is a new line, carriage return and line feed (`\r\n`); any other backslash stays as it is written:

  ```c
  char *dayName(int d)
  {
     if (d == 0)
        return "Sunday";
     return "weekday";
  }

  void main()
  {
     char *s = dayName(1);
     printfln("%s / %s", dayName(0), s);   // Sunday / weekday
  }
  ```
  A string is read character by character with `s[i]`.
- `^` for power (`x^2` is x squared, not a xor). The power is a whole number, written in the script or computed by it (`x ^ n`: a routine added to the script, by squarings; a negative power is `1 / x^-n`, so 0 between ints, except for 1 and -1); a power with a fraction does not compile. It has the priority of `*`, read from the left: `2 * x^3` is `(2 * x)^3`, so write `2 * (x^3)`
- `>>` and `<<` (`>>` keeps the sign of an `int`, as in C)
- bitwise `&`, `|` (the words `and` and `or` too) and `~`. `&` and `|` bind like `*`, not as in C: `a + b & 4` is `a + (b & 4)`, and `<<` and `>>` like `+`: `1 << a + 1` is `(1 << a) + 1`. Put parentheses around them when mixing
- `&&`, `||`, 0 or 1 whatever their operands. They have the same priority, read from left to right: put parentheses when mixing them
- type conversion `(float)(expr)`, `(int)(expr)` (the parentheses around `expr` are needed). The conversion float <-> int is automatic, and in an expression whose result is a `float`, `/` between ints divides as floats, unlike C: `float f = 57 / 13;` is 4.38. `%` between ints stays the integer remainder.
- `#define`, `#if`...: [below](#define-if-and-the-other--lines); `sizeof`: [below](#sizeof)
- built in: `printf`, `printfln`, and `alloc(size)`, `free(p)`, `writeInt(p, offset, value)`, `readInt(p, offset)` for memory blocks (see [MemoryAllocator](../examples/MemoryAllocator))

## #define, #if and the other # lines

As in C. **Unlike v1, the `#` is needed:**

```c
#define TOKEN 25

if (i < TOKEN)    // compiled as if (i < 25)
{
  ...
}
```

**Macros with parameters.** The text of the macro takes the place of the call, with the arguments in it. Put parentheses around each parameter and around the whole, as in C:

```c
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define EACH(i, n) for (int i = 0; i < (n); i++)
#define LOG(...) printfln(__VA_ARGS__)
#define SWAP(type, a, b) \
   {                     \
      type kept = a;     \
      a = b;             \
      b = kept;          \
   }

EACH(k, 10)
   LOG("%d: %d", k, MAX(k * k, 20));
SWAP(int, x, y)
```

- A `\` at the end of a line goes on with the next one. A macro can use others, and itself as an argument (`MAX(a, MAX(b, c))`).
- `#x` is the argument as a text, `a##b` makes one word of two, `...` takes the arguments that remain (`__VA_ARGS__`).
- A macro costs nothing when the script runs, but an argument used twice is computed twice: `MAX(f(1), 2)` can call `f` twice.
- The `(` comes right after the name in the `#define`: `#define A (x)` is a value.
- `abs` and `fabs` are built in: a macro of these names is not used.

**Leaving lines out.** `#ifdef NAME`, `#ifndef NAME`, `#if`, `#elif`, `#else`, `#endif`. The lines left out are not read at all (they can hold anything), and the line numbers of the errors stay right.

```c
#define DEBUG 1
#define BOARD 7

#if BOARD == 5 || BOARD == 7
#define WIDTH 800
#elif defined(SMALL)
#define WIDTH 320
#else
#error choose a board
#endif

#ifdef DEBUG
   printfln("x is %d", x);
#endif
```

The condition is made of whole numbers, names given by `#define` (another name counts 0), `defined(NAME)`, `!`, `~`, `* / %`, `+ -`, `<< >>`, comparisons, `&`, `|`, `&&`, `||` and parentheses, **with C's priorities** (in the rest of a script `&&` and `||` have the same one). There is no `^` there, and a `const` or `enum` name is not known: these lines are read before the script is.

`#undef NAME` forgets a name; a `#define` given again replaces the first; `#error text` stops the compile with this text; `#pragma` and `#warning` are ignored. `#include "net.h"` (or `<net.h>`) gives the script [a header of the sketch's](#headers-functions-for-the-scripts-that-ask-for-them): a group of linked functions, the network's for `net.h`. No file is read, a script is one text (the program that gives it can put the files together before, as XtOs32 does), and a header the sketch does not have is an error. All this works in shaders and vector functions too.

## sizeof

`sizeof(...)` is a size in bytes, known when the script is compiled: an `int` that can be used wherever a number can, an array's size or a `case` included.

```c
struct point { uint8_t kind; int x, y; };
int values[] = {4, 8, 15, 16, 23, 42};
s_int grid[20][30];

sizeof(int)                           // 4
sizeof(point)                         // 12: the layout is C's
sizeof(point *)                       // 4
sizeof(values) / sizeof(values[0])    // 6, the number of elements
sizeof(grid)                          // 1200
sizeof(grid[0])                       // 60, one line
uint8_t copy[sizeof(values)];
#define COUNT(a) (sizeof(a) / sizeof(a[0]))
```

It takes a type (`int`, `char *`, `s_int[8]`, a structure, an `enum`) or a variable, an element, a member, `*p`; not a computation (`sizeof(a + b)`). An array that is a parameter is a pointer there, 4 bytes, as in C. An array the sketch gave without its size has none: *sizeof takes a type or a variable whose size is known*.

## Assembly functions: `__ASM__`

A function can be written in Xtensa assembly, as in v1: `__ASM__` before its type, and its body is one quoted instruction per line. The script calls it like any other function.

```c
int counter;

// two int arguments in, one int out
__ASM__ int addTwo(int a, int b)
{
"entry a1,32"
"add a2,a2,a3"
"retw.n"
}

// a script variable, a loop with a label
__ASM__ void addToCounter(int times)
{
"entry a1,32"
"l32r a4,@_counter"
"add_loop:"
"l32i a5,a4,0"
"addi a5,a5,1"
"s32i a5,a4,0"
"addi a2,a2,-1"
"bnez a2,add_loop"
"retw.n"
}

void main()
{
   addToCounter(addTwo(40, 2));
   printfln("%d", counter);   // 42
}
```

- The arguments arrive in `a2` to `a7`, an `int` result goes back in `a2`, a `float` result in `f2`. Start with `entry a1,32` and end with `retw.n`; an assembly function can't call another function.
- A script variable is reached with `l32r a4,@_name`, a bound one with `movExt a4,@_ext_name`.
- Labels end with `:` and must be unique in the script.
- Besides what the compiler itself uses, the assembler knows `min`, `max`, `minu`, `maxu`, `nsau`, `nsa`, `clamps`, `sext`, `mul16u`, `mul16s`, `memw`, `extw`, `isync`, `nop`, `loop`/`loopnez`/`loopgtz`, and `rsr`/`wsr` (`rsr a2,ccount` reads the cycle counter).
- An unknown instruction is reported with the line as written: `assembler error: "frobnicate a2,a2": Opcode frobnicate not found`.
- An assembly function is assembled exactly as written: the optimizer that rewrites the compiled code leaves it alone.
- On the ESP32-S3 it can also use the chip's vector instructions: see [Vector instructions in assembly](#vector-instructions-in-assembly).

See [AssemblyFunctions](../examples/AssemblyFunctions) (C against assembly, timed with the cycle counter) and [AssemblyGPIO](../examples/AssemblyGPIO) (a pin switched from assembly).

---

# ESP32-S3: vector code

The ESP32-S3 has a vector extension, PIE: eight 128-bit registers that each hold 16 bytes, and instructions that work on all of them at once. The compiler uses it in two ways:

- **by itself**, for loops over byte arrays written in the shape described below: nothing to change in the script, and the result is exactly the one of the ordinary loop;
- **in assembly functions**, which can use the vector instructions directly.

On an ESP32 (or any other chip) the same scripts run unchanged: the loops compile as ordinary loops.

## Loops the compiler vectorizes

Each of these loops runs 16 elements per pass on the S3:

```c
#define width 100
uint8_t heat[4, width];
uint8_t front[width], back[width];
uint8_t level[4, width], mask[4, width];
uint8_t trail[width];
uint8_t layerA[width], layerB[width], sum[width];

// clear a row
for (int x = 0; x < width; x++)
   heat[y, x] = 0;

// copy one array into another
for (int x = 0; x < width; x++)
   back[x] = front[x];

// a mask: 1 where the level is above 128, 0 elsewhere
for (int x = 0; x < width; x++)
   mask[y, x] = level[y, x] > 128;

// a trail fading by one step, never below 0
for (int x = 0; x < width; x++)
   trail[x] = trail[x] - (trail[x] > 0);

// two layers added (bytes wrap around at 256, as always)
for (int x = 0; x < width; x++)
   sum[x] = layerA[x] + layerB[x];
```

A loop is vectorized when:

- it is `for (int i = A; i < B; i++)`, the body in braces or not; `A` and `B` are numbers (a `#define` is a number; `width - 1` too) or variables, plus or minus a number (`x0 + 1`, `n - 1`);
- its arrays are `uint8_t`, one or two dimensions, read and written at `i` plus or minus a number (up to 64). A row (the first index of a two-dimensional array) is a variable, a number, or a variable plus or minus a number: `copy[j + 1, i - 1]`;
- its body is `uint8_t` temporaries, then one store: no `if`, no function call, no other variable written;
- the operators are `+`, `-`, `&`, `|` and the comparisons `==`, `!=`, `<`, `>`, `<=`, `>=`, which give 0 or 1 as everywhere else in the language;
- the array written is read only at the element written: `trail[x] = trail[x] - 1` is fine, `level[x] = level[x - 1] + 1` is not (each element would depend on the one before).

Anything else compiles as an ordinary loop, so trying costs nothing. These, for instance, are not vectorized:

| Loop body | Why |
|:----|:----|
| `level[x] = level[x - 1] + 1;` | each element depends on the previous one |
| `out[x] = (a[x] + b[x]) / 2;` | division (and multiplication: `a[x] * 2`) |
| `if (a[x] > 128) out[x] = 1;` | an `if`: write `out[x] = a[x] > 128;` when 0 is fine elsewhere |
| `big[x] = a[x] + 1;` with `int big[100]` | not a byte array |
| `for (int x = 0; x < n * 2; x++)` | the bound is computed: put `n * 2` in a variable first |

### Filling 16-bit arrays

A second shape fills a `uint16_t` (or `s_int`) array with one value, the span fill of a polygon or a rectangle, with variable bounds this time:

```c
uint16_t buf[16000];

// a span of pixels: o is the row's first pixel, x0 to x1 - 1 the columns
for (int x = x0; x < x1; x++)
   buf[o + x] = colour;
```

`x0`, `x1`, `o` and the value can each be a variable, a number, or a variable plus or minus a number; the index is `x`, `o + x` or `x + o`. The array can be the script's own or a bound one (`external uint16_t fb[96000];`), or a pointer: bound (SolarOS's `display`), global or local (`uint16_t *src = layer;`). The loop becomes a call that stores single pixels until the address is a multiple of 16, then 8 pixels per `ee.vst.128.ip`, then single pixels again; the value is the same as the ordinary loop's, truncated to 16 bits.

How much it gains depends on where the array is. On the matouch board, 592,000 pixels in spans of 37:

| | Ordinary loop | Vectorized |
|:----|----:|----:|
| A 32 KB array in internal RAM | 14.96 ms | **8.03 ms** |
| A 192 KB bound array in PSRAM | 55.0 ms | 55.0 ms |

PSRAM takes about 35 MB/s of writes however they are made, so a frame buffer there gains nothing: what helps then is writing fewer pixels.

### Copying 16-bit arrays

A third shape copies part of one `uint16_t` (or `s_int`) array into another, a sprite's row drawn into a picture, with the same freedom as a fill:

```c
uint16_t pic[96000];
uint16_t sprite[4096];

// row j of a 64x64 sprite at x, y
int o = (y + j) * 400 + x;
int p = j * 64;
for (int i = 0; i < 64; i++)
   pic[o + i] = sprite[p + i];
```

The two must have different names (a copy within one array, `a[x] = a[x + 1]`, is left alone), each an array or a pointer as for a fill; two pointers may still point into the same memory, so when the two ranges overlap the copy is done one pixel at a time, as the ordinary loop does it; the indexes are `x`, `E + x` or `x + E`, `E` and the bounds as for a fill. The loop stores single pixels until the destination is on 16 bytes, then copies 8 at a time, with `ee.vld.128.ip`, or `ee.ld.128.usar.ip` and `ee.src.q.qup` when the source is not on 16 bytes the same way, then single pixels again. On the matouch board (test/board_s3/VectorLoops):

| | Ordinary loop | Vectorized |
|:----|----:|----:|
| A 64x64 sprite drawn 100 times into a PSRAM picture, rows on 16 bytes | 18.1 ms | **11.8 ms** |
| The same at odd x (the source not on 16 bytes) | 20.9 ms | **16.4 ms** |
| A 400x240 PSRAM picture scrolled one line, 5 times | 27.0 ms | 27.1 ms |
| Byte loops with variable bounds (a blur and a threshold of 400 bytes, 1000 times) | 58.0 ms | **13.3 ms** |

From PSRAM to PSRAM the memory sets the pace, as for the fills.

What it means for a script depends on where its time goes. GameOfLifeVec, whose time goes into two byte loops over arrays in internal RAM, takes 17.9 ms a frame with vector code and 45.8 ms without (39 and 19.5 frames a second), measured on SolarOS with `asm run` and `asm run -n` (which compiles without vector code); its loops are of the first shape, which versions before 2.2.0 vectorize too. The fills and copies through pointers have not been timed in a game yet.

## When and how to write loops for the vector unit

### When it is worth it

The vector unit speeds up loops over arrays in **internal RAM**: the script's own arrays, unless they are very large. There, a vectorized byte loop runs 3 to 4 times faster (CyclicSpirals: 65.1 to 19.4 ms of computing a frame; a blur and a threshold of 400 bytes: 58.0 to 13.3 ms), the built-in functions up to 15 times (`vadd16`), and a whole script can double its frame rate (GameOfLifeVec: 19.5 to 39 frames a second). Look at the loops that run every frame, over hundreds of elements or more: a loop of 10 elements run once a level gains nothing you will see.

It gains little or nothing when the time goes elsewhere:

- **Into PSRAM**, where a large frame buffer lives (SolarOS's `display`, a bound 192 KB array): a fill is as fast either way, a copy 1.3 to 1.5 times faster. The memory sets the pace.
- **Into pixel-by-pixel drawing**: sprites with a transparent colour (`if (c != KEY)`), textures, 3D. No vector shape covers them.

To know, measure: on SolarOS, `asm run -n` compiles without vector code, and the frame times go to the serial port every 5 seconds; in a sketch, `setLoopVectorize(false)` before `parseScript()`.

### How to rewrite a loop

The compiler takes three shapes (see [Loops the compiler vectorizes](#loops-the-compiler-vectorizes)); anything else compiles as an ordinary loop. Most loops that are close to a shape can be brought to it:

| Instead of | Write | Why |
|:----|:----|:----|
| `if (a[x] > 128) out[x] = 1;` | `out[x] = a[x] > 128;` | no `if`; a comparison is 0 or 1 (`out[x]` gets 0 elsewhere) |
| `if (a[x] > 128) out[x] = 200;` | `out[x] = (0 - (a[x] > 128)) & 200;` | `0 - (comparison)` is 255 or 0 in a byte: a mask |
| `if (a[x] > 128) out[x] = b[x]; else out[x] = c[x];` | `uint8_t m = 0 - (a[x] > 128);`<br>`out[x] = (b[x] & m) \| (c[x] & (255 - m));` | the same mask chooses between two values |
| `int s = a[x] + b[x];` | `uint8_t s = a[x] + b[x];` | temporaries must be `uint8_t` (the store keeps the low byte anyway) |
| `for (int x = 0; x < n * 2; x++)` | `int m = n * 2;`<br>`for (int x = 0; x < m; x++)` | a bound is a number or a variable, plus or minus a number |
| `for (int x = x0; x <= x1; x++)` | `for (int x = x0; x < x1 + 1; x++)` | only `<` |
| `pix[y * 400 + x] = c;` | `int o = y * 400;`<br>`pix[o + x] = c;` | the index is `x`, `o + x` or `x + o` |
| `a[x] = 0; b[x] = 0;` in one loop | two loops, one store each | one store per loop |
| `for (...) c[x] = a[x] + b[x];` on `s_int` | `vadd16(c, a, b, n);` | 16-bit arithmetic has no loop shape; the [built-in functions](#vector-functions-built-in) do it (saturated: they stop at 32767 instead of wrapping) |

And what can't be rewritten:

| Loop | Why |
|:----|:----|
| `out[x] = (a[x] + b[x]) / 2;` | no `*`, `/` or shifts |
| `a[x] = a[x - 1] + 1;` | each element depends on the one before |
| `if (c != KEY) pix[o + x] = c;` | a transparent colour: every pixel is decided on its own |
| `pix[o + x] = pal[img[x]];` | a table lookup: the elements read are scattered |

When in doubt, compile the script twice and compare the code size (`exec.exe.binary_size`) with and without `setLoopVectorize(false)`: a vectorized loop adds a few hundred bytes.

## Writing a loop so that it vectorizes: the game of life

The usual game of life counts the eight neighbours of each cell, decides with an `if` and draws in the same loop ([matouch/GameOfLife](../examples/matouch/GameOfLife)):

```c
for (int i = 1; i < width - 1; i++)
{
   int res = linec[i - 1] + linec[i + 1];
   res = res + line1[i - 1] + line1[i + 1] + line1[i];
   res = res + copy[j+1,i-1] + copy[j+1,i+1] + copy[j+1,i];
   bool alive = false;
   int l = copy[j,i];
   if (res == 3)
      alive = true;
   else
      alive = (l == 1 && res == 2) ? true : false;
   if (alive)
   {
      led16[j*800+i] = color;
      copy[j,i] = 1;
   }
   else
   {
      led16[j*800+i] = 0;
      copy[j,i] = 0;
   }
}
```

None of it can be vectorized: `int` temporaries, `if`, two arrays written, 16-bit pixels. [GameOfLifeVec](../examples/matouch/GameOfLifeVec) computes the same generation in two loops that can, and draws in a third, ordinary one:

```c
uint8_t copy[height, width];
uint8_t hs[3, width];   // three line buffers, used in rotation

// hs[s] = the cell to the left + the cell + the cell to the right, for row j
void sumRow(int j, int s)
{
   for (int i = 1; i < width - 1; i++)
      hs[s, i] = copy[j, i - 1] + copy[j, i] + copy[j, i + 1];
}

// n is the sum of the 9 cells around and including the cell:
// it lives if n == 3, or if it is alive and n == 4
void ruleRow(int j, int a, int c, int b)
{
   for (int i = 1; i < width - 1; i++)
   {
      uint8_t n = hs[a, i] + hs[c, i] + hs[b, i];
      copy[j, i] = (n == 3) | ((n == 4) & copy[j, i]);
   }
}
```

The ideas that make a loop fit: a running sum kept in a line buffer instead of eight reads per cell, the `if` replaced by comparisons combined with `&` and `|`, and the drawing moved to a loop of its own. `step()` calls `sumRow()` for the row below and `ruleRow()` for each row, rotating the three buffers.

On the matouch board (ESP32-S3 at 240 MHz, 400x240 cells), per frame:

| | Generation | Drawing | Frame |
|:----|----:|----:|----:|
| GameOfLife, the usual script | | | 41.8 ms |
| GameOfLifeVec, compiled for an ESP32 (ordinary loops) | 34.5 ms | 11.3 ms | 46.0 ms |
| GameOfLifeVec on the S3 (vectorized) | **7.2 ms** | 11.6 ms | **18.9 ms** |

The generation is 4.8 times faster, the frame 2.2 times faster than the usual script, and the grid is the same at every generation (the example prints a checksum every 50).

## What happens inside

A vectorized loop becomes a call to a small assembly function the compiler writes for it, which takes the rows as arguments and runs in three parts:

1. element by element, until the address it stores to is a multiple of 16;
2. 16 elements per pass while 16 are left;
3. element by element for the rest.

The S3's vector additions saturate (200 + 100 gives 255, not 44), where a script's `uint8_t` wraps around. So the 16 bytes are widened to two registers of eight 16-bit values, computed there, where nothing a loop of this shape computes can reach the limits, then narrowed back to their low bytes: exactly what storing into a `uint8_t` does. The compiler checks, for every value of the expression, that 16 bits are enough; when they are not, the loop is not vectorized. One read of `copy[j, i - 1]`, abridged:

```
add a10,a3,a8                 // the address of copy[j, i - 1]
addi a10,a10,-1
ee.ld.128.usar.ip q0,a10,16   // 16 bytes at any address: the aligned block...
ee.vld.128.ip q1,a10,0        // ...the next one...
ee.src.q q2,q0,q1             // ...and the 16 bytes between
ee.zero.q q0
ee.vzip.8 q2,q0               // q2: elements 0 to 7 as 16-bit values, q0: 8 to 15
```

and, at the end of each half, `ee.vunzip.8` keeps the low byte of each value and `ee.vst.l.64.ip` stores 8 bytes.

The generated function costs a few hundred bytes of code per loop (GameOfLifeVec: 1656 bytes instead of 944). Vectorizing is on by default when compiling for an ESP32-S3; `setLoopVectorize(false)` (`vectorize.h`) turns it off before `parseScript()`.

## Vector functions built in

Six functions on arrays of 16-bit values (RGB565 pixels, `s_int` samples) are always available, nothing to bind, like `printf`:

| | |
|---|---|
| `vfill16(dst, value, n)` | `dst[i] = value` |
| `vcopy16(dst, src, n)` | `dst[i] = src[i]` (the two must not overlap) |
| `vadd16(dst, a, b, n)` | `dst[i] = a[i] + b[i]`, saturated: never above 32767 or below -32768 |
| `vsub16(dst, a, b, n)` | `dst[i] = a[i] - b[i]`, saturated |
| `vmax16(dst, a, b, n)` | `dst[i] = max(a[i], b[i])` |
| `vmin16(dst, a, b, n)` | `dst[i] = min(a[i], b[i])` |

`n` is the number of elements. `vfill16` and `vcopy16` take `uint16_t` arrays, the four others `s_int` arrays (signed). `dst` may be `a` or `b`. Any array or pointer will do, at any position (`&line[3]`):

```c
uint16_t line[400];
s_int wave[256], echo[256];

vfill16(line, 0xF800, 400);          // a red line
vcopy16(&display[y * 400], line, 400);
vadd16(wave, wave, echo, 256);       // mixed, clipped instead of wrapping
```

On the ESP32-S3 they use the vector unit, 8 values per instruction, whatever the alignment of the arrays: the first values one at a time until `dst` is on 16 bytes, then blocks of 8 (a source that is not on 16 bytes the same way is read with `ee.ld.128.usar` and `ee.src.q`), then the last ones. On the other chips they are plain C loops (`vcopy16` is `memcpy`). Measured on an ESP32-S3 (test/board_s3/VectorBuiltins), against the same loops in C compiled by GCC, one value at a time:

| 16384 values in internal RAM | built-in | one at a time |
|---|---:|---:|
| `vfill16` | 44 µs | 139 µs |
| `vcopy16` | 70 µs | 343 µs (`memcpy`: 86 µs) |
| `vadd16` | 96 µs | 1499 µs |
| `vadd16`, `a` off by 2 bytes | 160 µs | |
| `vmax16` | 96 µs | 1100 µs |

In PSRAM (96000 values, a 400x240 picture) the memory sets the pace: `vfill16` and `vcopy16` are as fast as `memcpy` there (5.5 and 8.8 ms), `vadd16` takes 11.7 ms instead of 18.1 and `vmax16` 11.7 instead of 16.1.

A sketch can bind its own function under one of these names before compiling: it replaces the built-in.

## Shaders: a function for every pixel

**A shader is LiveScript compiled to the ESP32-S3's PIE vector instructions: it computes 8 pixels at a time.** You write what one pixel is worth from where it is, and the compiler does the rest: no assembly, no vector instruction to know. For that, the language is adapted inside a shader: the same syntax and operators, with types that say what is computed once per row and what for 8 pixels at a time, and without what the vector unit can't do (an `if` per pixel, loops, divisions, floats).

**The full guide, with eight examples from one colour to a plasma and how it works inside: [docs/shaders.md](shaders.md).**

![Eight shaders, from one colour to a plasma](shaders/examples.png)

```c
#define W 400
#define H 240
uint16_t screen[W * H];
int t;                                         // the time, changed before each frame

shader uint16_t waves(vint16 x, int y)
{
   int row = y * 6 - t * 4;                    // an int: computed once per row
   vint16 hue = x * 3 + row;                   // a vint16: 8 pixels at a time
   vrgb c = rgb(128 + vsin(hue), 128 + vsin(hue + 341), 128 + vsin(hue + 683));   // a colour
   vint16 light = 192 + (vsin(x * 8 - t * 6) >> 1);
   return rgb565(c * light >> 8);              // the pixel
}

void main()
{
   while (true)
   {
      shade(screen, W, H, waves);              // every pixel of the picture
      show(screen);                            // a function of the sketch
      t = t + 8;
   }
}
```

| Type | Computed | Compiled to |
|---|---|---|
| `int` | once per row | ordinary code: divisions, arrays, calls, `if` |
| `vint16` | for 8 pixels at a time | PIE instructions: `ee.vadds.s16`, `ee.vmul.s16`, `ee.vcmp`... |
| `vrgb` | the same | three `vint16`: red, green, blue |

In a shader: `+ - * >> << & | ~`, comparisons (masks), `sel(mask, a, b)` (the `if` of a shader), `vmin`, `vmax`, `clamp`, `vabs`, `vsin`, `lerp`, `lut(table, index)`, `rgb`, `rgb565`, `rgb565swap`; `shade(picture, w, h, name)` or `shadeRows(picture, w, y0, y1, name)` draws. The numbers are 16-bit, without fractions (`a * b >> 8` multiplies by `b / 256`), and `+` and `-` stop at the top instead of wrapping. See [the language of a shader](shaders.md#the-language-of-a-shader).

**Measured on an ESP32-S3 with PSRAM** (MaTouch 7"), 400 x 240, the time to compute a frame; the same animations as ordinary scripts that compute one pixel at a time, compiled by the same compiler. Both give exactly the same pixels (a checksum of whole frames, printed on the board):

| | One pixel at a time | Shader (PIE) | Faster |
|---|---:|---:|---:|
| [ShaderBall](../examples/matouch/ShaderBall): a chrome ball, ray traced | 73.2 ms | **20.7 ms** | 3.5 times |
| [ShaderNeon](../examples/matouch/ShaderNeon): a neon kaleidoscope | 251.2 ms | **31.5 ms** | 8 times |
| [ShaderMandelbrot](../examples/matouch/ShaderMandelbrot): a zoom over 500 frames | 518 to 729 ms | **52.6 ms** | 10 to 14 times |

![Four frames of ShaderBall](../examples/matouch/ShaderBall/ball.png)

The shader is translated into an ordinary function for the rows and an `__ASM__` function in PIE instructions (`src/shader.cpp`); a mistake in it is reported at its own line. It is tested in QEMU's ESP32-S3 against the same shaders computed in C, and on the board. Only on the ESP32-S3, and only `uint16_t` pictures for now.

## Vector functions: arrays, 8 numbers at a time

**A vector function is LiveScript compiled to the ESP32-S3's PIE vector instructions, for arrays of numbers.** It uses the shaders' `vint16` objects: where a shader computes 8 pixels of a picture, a vector function computes 8 numbers of its arrays, what a vector register holds. `vloop()` runs it over as many numbers as you want.

```c
s_int x[1024];
s_int y[1024];
s_int total[1024];

vector void addSat(vint16 a, vint16 b, vint16 sum)
{
   sum = a + b;
}
...
addSat(x, y, total);                // as it is declared: 8 numbers, total[0..7] = x[0..7] + y[0..7]
vloop(1024, addSat, x, y, total);   // 1024 numbers, 8 at a time: the loop is in the vector code
```

### What it is made of

| | |
|---|---|
| `vector void name(...)`, `vector int name(...)`, `vector ffloat name(...)` | the function; `vector int` and `vector ffloat` return a plain number (below) |
| a `vint16` parameter | 8 numbers of an `s_int` array: the call gives the array, or a pointer into it. Reading it reads them; giving it a value writes them. 5 of them at most, among the first 6 parameters; 8 parameters at most |
| an `int` parameter | a plain int; with a `vint16` it is put in the 8 numbers |
| `vffloat`, `ffloat` | numbers with a point: 8 of them, and a plain one. See [below](#numbers-with-a-point-vffloat) |
| `int v = ...;` | ordinary code, run once per call or per `vloop`: anything a script does |
| `vint16 v = ...;` | 8 numbers; the operations of a [shader](#shaders-a-function-for-every-pixel): `+ -` (they stop at 32767 and -32768), `*`, `a * b >> n`, `>>`, `<<`, `& \| ~`, the comparisons (all ones where true), `sel(mask, a, b)`, `vmin`, `vmax`, `clamp`, `vabs`, `vsin`, `lerp` |
| `static vint16 v = start;` | 8 numbers kept from one group of 8 to the next: from one call to the next, as a `static` in C; a `vloop` starts it again from `start`, a plain int |
| `return ...;` | in a `vector int` or a `vector ffloat`, the last statement: a plain number made of `hmax(v)`, `hmin(v)`, `hsum(v)` (the largest, the smallest, the sum of the 8 numbers of a static) and plain numbers |
| `lanes(a, b, c, d, e, f, g, h)` | 8 plain ints, one for each of the 8 numbers: a mask (`lanes(-1, -1, -1, -1, 0, 0, 0, 0)`), a ramp |
| `swap(v, n)` | neighbouring groups of `n` numbers exchanged: `swap(v, 1)` gives numbers 1 0 3 2 5 4 7 6, `swap(v, 2)` 2 3 0 1 6 7 4 5, `swap(v, 4)` 4 5 6 7 0 1 2 3 |
| `complex(re, im)` | 4 complex numbers, re im re im re im re im: from two ints, the same complex number four times; from two `vint16`, their first four numbers |
| `cmul(a, b, n)`, `cmulc(a, b, n)` | the 4 complex products of `a` and `b`, shifted right by `n` (a constant, 0 to 31): `ee.cmul.s16`. `cmulc` multiplies `b` by the conjugate of `a` |

The statements are for 8 numbers: there is no `if`, loop or division on a `vint16`, as in a shader, and no `lut()`. Two ways to call it:

| | |
|---|---|
| `name(x, y, k)` | as it is declared, an array (or `&x[i]`) for each `vint16`: 8 numbers |
| `vloop(count, name, x, y, k)` | `count` numbers, 8 at a time, the loop inside the vector code. It gives what a `vector int` returns: `int m = vloop(1024, largest, x);` |

A loop of the script around 8-number calls gives the same numbers as a `vloop`, but pays a call for every 8: on an ESP32-S3, a sum of 1024 numbers takes about 50 µs that way, 5 µs with `vloop` (100 µs as a plain loop).

```c
// the largest and the smallest of an array, and how far apart they are
vector int spread(vint16 a)
{
   static vint16 high = -32768;
   static vint16 low = 32767;
   high = vmax(high, a);
   low = vmin(low, a);
   return hmax(high) - hmin(low);
}

// two arrays written, each from the other: b is given a's new value
vector void both(vint16 a, vint16 b)
{
   a = a + b;
   b = a - b;
}
```

### Numbers with a point: vffloat

`vffloat` is 8 numbers with a point, written like floats: the compiler does the scaling, as it does for the script's `ffloat`. Each is 16 bits, 256 for 1: **from -128 to 127.996, in steps of 1/256** (an `ffloat` is 32 bits: about ±32768 in steps of 1/65536; the vector unit multiplies 16-bit numbers only).

```c
vector void curve(vffloat v, vffloat result)
{
   result = v * v * 0.5 - v * 0.25 + 2;
}

vector void fade(vffloat p, vffloat q, vffloat result, ffloat k)
{
   result = p * k + q * (1 - k);
}
...
vloop(1024, fade, x, y, out, 0.375);
```

| | |
|---|---|
| a `vffloat` parameter | 8 numbers of an `s_int` array that holds 256 times each value |
| an `ffloat` parameter, `ffloat v = ...;` | a plain number with a point: the script's `ffloat`, computed as everywhere in a script (once per call or per `vloop`); with a `vffloat` it is put in the 8 numbers, cut to 1/256 |
| `vffloat v = ...;`, `static vffloat v = start;` | 8 numbers with a point |
| a number written with a point (`0.75`) | a constant, computed by the compiler |
| `a + b`, `a - b`, comparisons, `vmin`, `vmax`, `clamp`, `sel` | a whole number (an `int`, a `vint16`) meeting a number with a point is converted to it |
| `a * b` | two numbers with a point: the product is brought back to 256 for 1 (it keeps its 32 bits before); by a whole number: the product as it is |
| a `vffloat` given to a `vint16` | rounded down to the whole number; a `vint16` given to a `vffloat` is converted |
| `vector ffloat name(...)` | returns an `ffloat`: `hmax(v)` of a `static vffloat` is its value with its point |
| `lanes(0, 0.125, 0.25, ...)` | with a point: 8 constants |

The sums stop at the ends (127.996 and -128) instead of wrapping round, and a product whose result is outside them wraps: keep the values well inside. There is no division on 8 numbers: multiply by the inverse (`v * 0.25`).

To fill an array from the script and read it back:

```c
ffloat scaled = v * 256;      // v an ffloat
int held = scaled;
x[i] = held;                  // the s_int array holds 256 times the value
...
ffloat w = x[i];
w = w / 256;
```

[PieFfloat](../examples/PieFfloat) computes a curve, a fade and the highest of 1024 numbers this way, next to plain loops on `ffloat` arrays. On an ESP32-S3: 9, 8 and 6 µs against 87, 112 and 31 µs; the results differ by 0.007 at most, the precision of 16 bits. `test/qemu_s3/programs/vector_ffloat` checks each operation against C.

`vffloat` and `ffloat` are for vector functions; a shader's numbers are whole.

### The count, and where the arrays start

- The 128-bit loads and stores need addresses that are multiples of 16. **A script's global arrays of 16 bytes or more start on a multiple of 16**, so from the start of an array, or from a multiple of 8 numbers (`&x[64]`), with a count that is a multiple of 8, the function works on the arrays as they are.
- From anywhere else, or for another count, it gives the same numbers: it takes them 128 at a time through buffers of its own, which is slower. A `vloop` whose count is not a multiple of 8 writes nothing after its last number, and a static does not see the numbers after the last.
- `swap()`, `complex()`, `cmul()`, `cmulc()` and `lanes()` make the 8 numbers depend on one another: give a `vloop` of them a count that is a multiple of 8.
- What is stored is stored after the 8 numbers are computed, so the same array can be read and written, or given twice (`vloop(1024, addSat, x, y, x);`). Arrays that overlap without being the same give what the order of the loads and stores gives: don't.
- One call at a time for each function: it has a work space of its own (as a shader does).

### A Fourier transform

[PieFFT](../examples/PieFFT) is a transform of 256 numbers. A stage takes the numbers two by two, half an array apart, and leaves their sum and their difference, the second multiplied by a turn (a complex number):

```c
// lo and hi: the two halves of a group; (wr, wi): the group's turn
vector void butterfly(vint16 lo, vint16 hi, int wr, int wi)
{
   vint16 t = cmulc(complex(wr, wi), hi, 16);
   vint16 half = lo * 32767 >> 16;
   lo = half + t;
   hi = half - t;
}
```

The loops over the stages and the groups are plain script, which runs `vloop(2 * half, butterfly, &d[at], &d[at + 2 * half], w[2 * g], w[2 * g + 1]);` for each group. In the last two stages the two halves are in the same 8 numbers: `swap(v, 4)` (then `swap(v, 2)`) puts each number in front of the other, and `sel()` with a `lanes()` mask keeps the sum in one half and the difference in the other. On an ESP32-S3: 59 µs, against about 1 ms in plain script, for the same 512 values. (The same transform as one assembly function, all its loops inside, takes 18 µs: the script starts 65 `vloop`s here. It is `test/qemu_s3/programs/fft_pie.sc`.)

### What the compiler writes

The function is translated before the parser reads it (`src/shader.cpp`, with the shaders): an `__ASM__` function with the loop in PIE instructions; a function that computes the ints once, then runs the loop on the arrays or through the buffers, which is what a `vloop` becomes; and the function as it is declared, which runs that one for 8 numbers. `shaderKeepGenerated(true)` before compiling, then `shaderGenerated()`, shows it, with the cost first:

```
// vector butterfly: 12 instructions for 8 numbers (7 PIE, 2 loads, 0 to and from slots, 3 ordinary; 3 ints read)
```

The 8 vector registers hold the values; an int read in the loop keeps a register for the whole call when there is room, and `complex()` of two ints is made once, before the loop. A function that keeps more values at once than there are registers still works, some wait in memory.

A mistake is reported at its own line, under the name of the shaders' errors (`Shader: swap(v, n): n is 1, 2 or 4`).

Tests: on QEMU's ESP32-S3, `test/qemu_s3/programs/vector_ops` runs every operation against the same in C, on arrays that start on multiples of 16 bytes and on others, for counts that are multiples of 8 and for others, and checks that nothing is written around; `fft_vector` is the transform against a C version of its arithmetic. On a computer (`test/host`): the errors and their lines. On an ESP32-S3 board: [PieVectors](../examples/PieVectors) and [PieFFT](../examples/PieFFT)'s scripts, the same results as plain script. Only on the ESP32-S3, and only numbers of 16 bits (`s_int` arrays, whole or with a point) for now.

## Vector instructions in assembly

On the ESP32-S3, an assembly function can use the chip's vector extension: eight 128-bit registers `q0` to `q7`, each 16 bytes, 8 × 16-bit or 4 × 32-bit integers, and instructions starting with `ee.`. Saturating add of two `s_int` (signed 16-bit) arrays, 8 elements per pass:

```c
// d[i] = a[i] + b[i], n a multiple of 8, the arrays 16-byte aligned
__ASM__ void vadds16(s_int *d, s_int *a, s_int *b, int n)
{
"entry a1,32"
"srli a5,a5,3"
"beqz a5,vadds_end"
"vadds_loop:"
"ee.vld.128.ip q0,a3,16"
"ee.vld.128.ip q1,a4,16"
"ee.vadds.s16 q2,q0,q1"
"ee.vst.128.ip q2,a2,16"
"addi a5,a5,-1"
"bnez a5,vadds_loop"
"vadds_end:"
"retw.n"
}
```

- Loads and stores: `ee.vld.128.ip`/`ee.vst.128.ip` (address in the register, then advanced by the immediate, a multiple of 16 from -2048 to 2032), `ee.vld.128.xp`/`ee.vst.128.xp` (advanced by a register), the 64-bit halves `ee.vld.l.64.ip`, `ee.vld.h.64.ip`, `ee.vst.l.64.ip`, `ee.vst.h.64.ip`, and the broadcasts `ee.vldbc.8`/`.16`/`.32` (one value in every lane), also with `.ip`.
- Arithmetic, for `.s8`, `.s16` and `.s32` lanes: `ee.vadds`, `ee.vsubs` (saturating: they clamp where `+` in a script wraps), `ee.vmin`, `ee.vmax`, `ee.vcmp.eq`/`.lt`/`.gt` (all ones where true). `ee.vmul.s8`/`.s16`/`.u8`/`.u16` multiply and shift right by SAR (`ssai 8` first).
- Bits and lanes: `ee.andq`, `ee.orq`, `ee.xorq`, `ee.notq`, `ee.zero.q`, `ee.movi.32.a`/`ee.movi.32.q` (one 32-bit lane to or from an `a` register), `ee.vsl.32`/`ee.vsr.32`, `ee.src.q`, `ee.vzip`/`ee.vunzip` (`.8`, `.16`, `.32`).
- Addresses for the 128-bit loads and stores must be multiples of 16. A script's global arrays of 16 bytes or more start on one (so does every 8th `s_int` of such an array, every 16th byte); for any other address, round it up in assembly first (`addi a2,a2,15`, `movi a3,-16`, `and a2,a2,a3`).
- The stack is not always on a multiple of 16 either: to store a register there, ask `entry` for 16 bytes more than needed and round the address up (`addi a5,a1,15`, `movi a6,-16`, `and a5,a5,a6`, then `ee.vst.128.ip q0,a5,0`). A store at `a1` itself can land 8 bytes under it, on what the caller keeps there. `largest()` of `test/qemu_s3/programs/pie_asm.sc` does it.
- **The Fourier transform's instructions**, 13 of them, some of 4 bytes (those that compute and load or store at once):

  | | |
  |---|---|
  | `ee.cmul.s16 qz,qx,qy,sel` | the products of complex numbers (re, im, in 16 bits each), shifted right by SAR. `sel` 0: the two of the low half, qz = qx x qy; 1: the two of the high half; 2 and 3: the same halves with qx's conjugate (re = xr yr + xi yi, im = xr yi - xi yr). Each writes its half of qz only |
  | `ee.cmul.s16.ld.incp qu,as,qz,qx,qy,sel`, `ee.cmul.s16.st.incp qv,as,qz,qx,qy,sel` | the same, and 16 bytes loaded into qu from the address in `as`, or qv stored there; `as` moves on by 16 |
  | `ee.fft.r2bf.s16 qa0,qa1,qx,qy,sel` | the sums and the differences of a stage inside a register: qa0 from qx's two halves (`sel` 0) or its pairs (`sel` 1), qa1 from qy's |
  | `ee.fft.r2bf.s16.st.incp qa0,qx,qy,as,sar` | sums and differences between qx and qy, shifted, stored |
  | `ee.fft.cmul.s16.ld.xp qu,as,ad,qz,qx,qy,sel`, `ee.fft.cmul.s16.st.xp qx,qy,qv,as,ad,sel,upd,sar` | a product of complex numbers with a load or a store whose address moves by the register `ad` |
  | `ee.fft.ams.s16.ld.incp qu,as,qz,qz1,qx,qy,qm,sel`, `.ld.incp.uaup`, `.ld.r32.decp`, `ee.fft.ams.s16.st.incp qv,qz1,as0,as,qx,qy,qm,sel` | a whole step at once: add, multiply by qm, subtract, with a load or a store |
  | `ee.fft.vst.r32.decp qv,as,sar` | a store with its 32-bit numbers in the other order, the address moving back |
  | `ee.bitrev qa,as` | the bits of an index in the other order, for the transform's last pass |

  Their operands were checked against GNU as like the others'. `ee.cmul.s16` is the one Espressif's own transform uses (esp-dsp's `dsps_fft2r_sc16_aes3`), and the one the assembly transform of `test/qemu_s3/programs/fft_pie.sc` is written with ([PieFFT](../examples/PieFFT) has the same transform as vector functions): on a board it gives the same 512 values as the same transform in plain script, in 18 µs for 256 numbers on an ESP32-S3 (plain script: about 1 ms), and the same values as a C version of its arithmetic on QEMU's ESP32-S3 (`test/qemu_s3/programs/fft_pie`). The others were not run here: what is written above about them is what Espressif's QEMU does.
- Compiling a script with `ee.` instructions for another chip is an error: `ee.vadds.s16 needs an ESP32-S3 (PIE instructions)`.

---

# Running scripts in the background

A script function can run on its own FreeRTOS task (esp32 only): `executeAsTask()` returns at once, so your sketch carries on.

```cpp
bool executeAsTask(const char *name,
                   uint32_t stackSize = 8192,
                   UBaseType_t priority = 1,
                   BaseType_t core = tskNO_AFFINITY,
                   const char *taskName = NULL);
```

|Parameter|What it is|Default|
|:----|:----|:----|
|`name`|the script function to run, e.g. `"main"`. It must stay valid while the task runs: a string literal is fine|--|
|`stackSize`|the task's stack, in bytes. Raise it for deep recursion or big local variables|`8192`|
|`priority`|the FreeRTOS priority. Arduino's `loop()` runs at 1|`1`|
|`core`|`0` or `1` to pin the task to that core, `tskNO_AFFINITY` to let FreeRTOS choose|`tskNO_AFFINITY`|
|`taskName`|the name FreeRTOS shows for the task; `NULL` uses `name`|`NULL`|

```cpp
exec.executeAsTask("main");                          // main() on its own task, defaults
exec.executeAsTask("main", 16384, 2, 0, "fire");     // 16KB stack, priority 2, core 0, named "fire"
```

Then:

|Call|What it does|
|:----|:----|
|`exec.pause()`|stops the task where it is|
|`exec.restart()`|carries on from where it stopped (call `executeAsTask()` again for a fresh start)|
|`exec.kill()`|deletes the task|
|`exec.state()`|`ScriptState::notStarted`, `running`, `paused` or `stopped`|
|`exec.isRunning()`, `exec.isPaused()`|shortcuts for the two states|
|`exec.task()`|the FreeRTOS `TaskHandle_t`, for its statistics|

Each returns `false` when it doesn't apply (pausing a paused script...). Calling `executeAsTask()` again kills the previous task first, and `free()` kills it too. See [ExecuteAsTask](../examples/ExecuteAsTask).

> [!WARNING]
> A script running as a task must give the CPU back from time to time, by calling a host function that waits (a bound `delay()`...). Otherwise the watchdog resets the board after 5 seconds. You also can't choose where `kill()` stops the task: if that matters, give the script a host function to call in its loop that checks a flag.

## RISC-V: the ESP32-S31

On the ESP32-S31 the scripts become RISC-V machine code. Nothing changes in how they are written. What differs:

- **The build**: ESP-IDF v6.1 or later (`idf.py --preview set-target esp32s31`), the `src` folder as a component, with `CONFIG_ESP_SYSTEM_MEMPROT=n`: the code is written in the memory it runs from.
- **`__ASM__` functions** are written in Xtensa assembly there too: they are translated with the rest. An instruction the compiler never writes itself may be refused, with its name in the message.
- **Vector functions and shaders** use the S31's vector unit. The instructions of [vector instructions in assembly](#vector-instructions-in-assembly) are translated one for one, with the S3's rounding and overflow. The loops the compiler vectorizes by itself are plain ones on this chip.
- **A compiled script saved on one kind of chip** is for that kind only. Loading it on the other is not checked: it would crash.

How it works: the text of Xtensa instructions, after the optimizer, is translated function by function (`src/asm_riscv.cpp`; its header says which register holds what). Floats go to C functions in the floating point registers, as RISC-V's calling rules want: write `external` declarations with the parameters' true types. The tests are `test/fuzz/fuzz.py --riscv`.

## Parameters for a task

A function run as a task can take parameters: give `executeAsTask()` an `Arguments` list (or a raw `int32_t[]`) before the stack size.

```c
// in the script
void countTask(int times, float pause)
{
   int ms = pause * 1000;
   for (int i = 1; i <= times; i++)
   {
      printfln("count %d / %d", i, times);
      delay(ms);
   }
}
```

```cpp
// in the sketch
Arguments args;
args.add(5);       // times
args.add(0.5f);    // pause, a float
exec.executeAsTask("countTask", &args);   // returns at once, countTask(5, 0.5) runs on its task
```

|You pass|The script declares|
|:----|:----|
|`args.add(40)`|`int`, `uint32_t`, `uint16_t`, `uint8_t`, `bool`...|
|`args.add(1.5f)`|`float`|
|`args.add((int)(uintptr_t)text)`|`char *`|
|the address of a structure or an array, the same way|a pointer: `ball *b`, `uint16_t *buffer`...|

- **6 values at most**; more are dropped, and the function ignores values beyond its parameters.
- **Strings, structures and arrays go by address**: the data must stay valid as long as the task uses it (a string literal, a `static` or global buffer).
- The values are copied before `executeAsTask()` returns, so `args` can be a local variable.

```c
void helloTask(char *name)
{
   printfln("hello %s", name);
}
```

```cpp
static char name[32];                   // static: still there while the task runs
strlcpy(name, "Yves", sizeof(name));
Arguments args;
args.add((int)(uintptr_t)name);
exec.executeAsTask("helloTask", &args);
```

The raw form takes `int32_t` values, a `float` as its bit pattern:

```cpp
int32_t raw[2];
raw[0] = 40;
float speed = 1.5f;
memcpy(&raw[1], &speed, sizeof(raw[1]));
exec.executeAsTask("main", raw, 2);       // main(int n, float speed)
```

See [TaskPointerParameters](../examples/TaskPointerParameters), [TaskParameters](../examples/TaskParameters) (commands typed in the Serial Monitor start `fibTask(35)`, `countTask(5, 0.5)` or `helloTask("Yves")`) and [matouch/BouncingBalls](../examples/matouch/BouncingBalls).

## Tasks started by the script

A script can start its own functions as FreeRTOS tasks (esp32 only), to keep something going while `main()` goes on, or to share work between the two cores. A task function is `void f(int)`: it gets one `int`, and returns nothing. Globals are shared by all the script's tasks; each task has its own stack.

```c
int counter = 0;

void worker(int id)                   // a task function: void, one int
{
   for (int i = 0; i < 1000; i++)
   {
      lock(0);                        // one task at a time between lock(0) and unlock(0)
      counter = counter + 1;
      unlock(0);
   }
}

int main()
{
   int t1 = startTask(worker, 1);                // worker(1) on a task of its own
   int t2 = startTaskOn(worker, 2, 0, 2, 4096);  // worker(2) on core 0, priority 2, 4 KB of stack
   waitTask(t1);
   waitTask(t2);
   printfln("counter = %d", counter);            // 2000
   return 0;
}
```

|Call|What it does|
|:----|:----|
|`int startTask(f, arg)`|runs `f(arg)` on a new task: any core, priority 1, 8 KB of stack. Returns the task's number, or -1 (all 8 tasks taken, no memory)|
|`int startTaskOn(f, arg, core, priority, stack)`|the same, on core `0` or `1` (another value: any core), at that priority, with that stack in bytes (2048 to 65536)|
|`waitTask(t)`|waits until task `t` has returned or was stopped|
|`int taskRunning(t)`|1 while task `t` runs, else 0|
|`stopTask(t)`|stops task `t` at once, wherever it is|
|`lock(n)`, `unlock(n)`|8 locks, `n` from 0 to 7: one task at a time between `lock(n)` and `unlock(n)`. A task may take a lock it holds again, and gives it back as many times|

- **`f` is the function's name**, not a string. It must be a function of the script, `void f(int)`, defined before the call: anything else is a compile error, *A task or a callback is a function of the script: void f(int), defined before the call*.
- **8 tasks of a script at once.** A task's number names that task only: once it has ended, `waitTask()` and `taskRunning()` of it return at once.
- **No task outlives its script**: they all stop when `main()` returns (or is stopped), when `kill()` stops the script and before `free()` frees it. A lock a stopped task held is given back.
- **`safe_mode`**: an out-of-bounds write in a task ends that task only, and is reported as in `main()`.
- **Sharing the work between the cores**: the caller does half, a task on the other core the other half, then `waitTask()`. Arduino's `setup()` and `loop()` run on core 1, so start the task on core 0. On the MaTouch's ESP32-S3, a loop split in two this way took 23 ms instead of 35.
- If the script or the sketch has a function of one of these names itself, that one is called.
- As for any task: a loop that never waits (a bound `delay()`...) keeps its core, and the watchdog may reset the board.

For a sketch whose `waitTask()` should end when the user stops the script, `scriptTaskWaitHook` (in `script_tasks.h`) is called about every 10 ms while it waits. Tests: the `ScriptTasks` sketch in `test/qemu_full` (QEMU's ESP32, and the MaTouch's ESP32-S3).

## The script scheduler

To run several scripts at once and manage them by name, as v1's `scriptRuntime` did, use `scriptScheduler` (`script_scheduler.h`, esp32 only). Each script runs on its own task, and the scheduler tells you how much CPU each one uses:

```cpp
#include "script_scheduler.h"

scriptScheduler.add("busy", busyScript);         // compile and register
scriptScheduler.add("blink", blinkScript);
scriptScheduler.run("busy", "main", 8192, 1, 1); // its own task, pinned to core 1
scriptScheduler.run("blink");                    // default: main(), 8KB stack, any core

scriptScheduler.list();                          // the table below
scriptScheduler.pause("busy");
scriptScheduler.restart("busy");                 // carries on where it stopped
scriptScheduler.kill("blink");
scriptScheduler.remove("blink");                 // kill, free, forget
```

```
 #  name             state      CPU%   stack   code   data core prio  function
 1  busy             running    82.2    7328    176     32    1    1  main
 2  blink            running     0.0    7336     64     24  any    1  main
 3  countdown        stopped       -    6228    128     68  any    1  main
    core 0 load 0.0%   core 1 load 83.8%
```

|Column|Meaning|
|:----|:----|
|`state`|`ready` (added, never run), `running`, `paused`, `stopped`|
|`CPU%`|share of one core used since the previous `list()` or `sample()`|
|`stack`|bytes of its task's stack never used so far|
|`code`, `data`|bytes of machine code and of globals|
|`core`, `prio`|what `run()` asked for|

|Call|What it does|
|:----|:----|
|`add(name, source)`|compiles `source` and registers it as `name`; `false` if it doesn't compile|
|`run(name, function, stackSize, priority, core)`|runs `function` (default `"main"`) on a new task and returns at once|
|`execute(name, function)`|runs it on the calling task and waits|
|`pause(name)`, `restart(name)`, `kill(name)`|stop where it is, carry on, delete the task|
|`remove(name)`|kill, free the compiled script, forget the name|
|`killAll()`, `removeAll()`|the same for every script|
|`list()`, `sample()`, `coreLoad(core)`|the table, a CPU measurement, a core's load|
|`count()`, `info(index or name, &info)`|the same figures in a `ScriptInfo`|
|`find(name)`|the script's `ScriptExecutable`|

Up to 8 scripts (`#define SCRIPT_SCHEDULER_MAX` before including the header for more). See [SchedulerDemo](../examples/SchedulerDemo).

---

# The network: TCP, TLS, UDP, ping

Scripts can use the network (esp32): connect to a server, serve clients (a telnet chat...), send and receive UDP, resolve names, ping. Two lines switch it on, one in the sketch and one in the script:

```cpp
#include <WiFi.h>
#define USE_SCRIPT_NET                 // before the include: the network for scripts
#include "script_executable.h"
...
WiFi.begin(ssid, password);            // the sketch brings the network up
ScriptExecutable exec = parseScript(script);
```

```c
#include "net.h"                       // this script uses the network

uint8_t buf[257];

int main()
{
   printfln("address %s, ping %d ms", netLocalIP(), netPing("8.8.8.8", 1000));
   int s = netConnectTLS("example.com", 443);          // or netConnect(host, 80)
   netPrint(s, "GET / HTTP/1.1\nHost: example.com\nConnection: close\n\n");
   int n = netRecv(s, buf, 256, 5000);                 // up to 5 s
   while (n > 0)
   {
      buf[n] = 0;
      printf("%s", buf);
      n = netRecv(s, buf, 256, 5000);
   }
   netClose(s);
   return 0;
}
```

|Call|What it does|
|:----|:----|
|`int netConnect(char *host, int port)`|a TCP connection (a name or a dotted address); -1 if none within 5 s|
|`int netConnectTLS(char *host, int port)`|the same over TLS, the server's certificate checked against ESP-IDF's bundle of root certificates: -1 for one it does not trust or out of date|
|`int netConnectBegin(char *host, int port, int tls)`|the same (`tls` 1: over TLS) made while the script goes on: the socket's number at once, -1 if it cannot start|
|`int netConnectStep(int s, int timeoutMs)`|where that connection is, waiting up to `timeoutMs`: 1 made, 0 not yet, -1 it failed (the socket is closed)|
|`int netListen(int port)`|a TCP server|
|`int netAccept(int server, int timeoutMs)`|the next client, -1 if none came|
|`int netUdp(int localPort)`|a UDP socket on that port (0: any); broadcasts allowed|
|`int netSend(int s, char *data, int len)`, `int netPrint(int s, char *text)`|bytes sent (all), -1 on an error. `data` can be a `uint8_t` array|
|`int netRecv(int s, char *buf, int max, int timeoutMs)`|bytes received, 0 if none came in time, -1 when the connection is closed. On UDP, a datagram; its sender is then `netRemoteIP()`, `netRemotePort()`|
|`int netSendTo(int u, char *host, int port, char *data, int len)`|a UDP datagram|
|`char *netRemoteIP(int s)`, `int netRemotePort(int s)`|the peer: the TCP one, the last UDP sender|
|`netClose(int s)`|closes it|
|`int netPing(char *host, int timeoutMs)`|one echo request: the round trip in ms, -1 if no reply came|
|`int netReady()`, `char *netLocalIP()`|1 once the board has an address, and which|

- A timeout of 0 only looks: a loop can poll several sockets (the telnet chat does).
- **A TLS connection takes seconds** (the handshake is the chip's own computing). `netConnectTLS()` returns when it is made. To draw or read keys meanwhile: `int s = netConnectBegin(host, 443, 1); while (netConnectStep(s, 50) == 0) { ... }`, then use `s` if the last step gave 1. `netClose(s)` gives up one that is not made yet. On the ESP32 a task of its own makes the connection (8 KB of stack while it lasts, in the PSRAM where ESP-IDF allows it), one at a time; a host whose port has no such task (`connectBegin`, `connectStep`, `connectDrop` in `ScriptNetPort`) makes it whole in `netConnectBegin()`.
- **`\n` in a script's string is already a carriage return and a line feed**, the end of an HTTP or telnet line: write `"Host: x\n"`, not `"\r\n"`, which sends a carriage return too many (a server may answer *400 Bad Request*).
- **8 sockets of a script at once.** They are closed when `main()` returns, when the script is killed and before it is freed. A socket's number names that socket only: once closed, the functions refuse it (-1).
- The calls that take a socket find the script's own sockets through its `_handle_`, which the parser adds to each call (`addHandleFunction()` in `runtime_functions.h`; a sketch can use it for its own bound functions).
- **127.0.0.1** for a script talking to itself: lwIP does not bring the board's own Wi-Fi address back to it.
- A network whose DHCP gives a DNS server that does not answer leaves `netConnect("name", ...)` at -1 ("no such host"); give the board another (8.8.8.8, see the test).
- Wi-Fi and the compiler take more than the default 1.3 MB app partition: a 3 MB one (*Huge APP*...).

## Switching the network on

The network's code (lwIP's sockets, TLS, ping) is 321KB of the application's flash: see [what a sketch carries](#what-a-sketch-carries). So it is in a sketch only when the sketch asks for it, and in a script only when the script asks for it.

|The sketch has|A script with `#include "net.h"`|A script without that line|
|---|---|---|
|`#define USE_SCRIPT_NET` before the include|has the `net...` functions|does not have them: a call of `netConnect()` is an error that says which line to add. It may give the name to a function of its own|
|neither (the default)|does not compile: "the network is not in this program; its sketch needs the line #define USE_SCRIPT_NET before its #include"|compiles as before; none of the network is in the application|
|`registerNetworkBuiltins()` (`script_net.h`)|has them, the line changes nothing|has them too|

`#define USE_SCRIPT_NET` works like `#define USE_SCRIPT_UI`: it must come before `#include "script_executable.h"`, in the file that includes it. A host that builds the library's sources itself can call `registerNetworkHeader()` (`script_net.h`) instead, once, before the first compile. `registerNetworkBuiltins()` is the way from before: the network for every script of the sketch, without a line in the script; a host that has the network anyway (XtOs32, SolarOS's LiveScript) keeps it. A script written with `#include "net.h"` compiles in the three cases where the network is there.

## Headers: functions for the scripts that ask for them

`net.h` is not a file: it is the name of a group of linked functions. A sketch can make groups of its own, with `scriptHeaderBegin()` and `scriptHeaderEnd()` (`binding.h`) around what it links:

```cpp
scriptHeaderBegin("leds.h");
bindFunction("void", "show", NULL, (void *)show);
bindVariable("int", "brightness", NULL, &brightness);
scriptHeaderEnd();
```

```c
#include "leds.h"                      // or <leds.h>

void main()
{
   brightness = 40;
   show();
}
```

A script without the line does not see `show()` nor `brightness`, and can use the two names for its own; calling `show()` there stops the compile with "it is in "leds.h": add the line #include "leds.h"". What is linked outside a header is there for every script, as before. A header lasts one compile: the next script starts without any. Up to 32 headers; a name given twice is the same header, so a header can be filled in several places. `#include` of a name the sketch does not have is an error that lists the ones it has.

Examples: [NetHttpPing](../examples/NetHttpPing) (HTTP, HTTPS and ping), [NetTelnetChat](../examples/NetTelnetChat) (a telnet chat server for 4), [NetUdp](../examples/NetUdp) (UDP broadcasts). Test: `test/board_s3/NetTest`, which asks for the Wi-Fi network on the serial port.

# Applications with buttons

Buttons, labels, text boxes, checkboxes, sliders, dropdown lists, menus, message boxes and pictures to draw in, that the host draws and runs with the look of a classic Windows application, or a console look in the style of LCARS (`uiTheme(1)`), their actions functions of the script. **[The tutorial](ui_tutorial.md)** builds nine small applications step by step, up to a calculator, a paint application and a panel in the console look, each a script of its own in [docs/ui](ui). Optional: a sketch asks for it with a `#define` before the header, and gives its screen and input (`scriptSetUiPort()`):

```cpp
#define USE_SCRIPT_UI            // before the include: the ui... functions for scripts
#include "script_executable.h"
```

Without the `#define`, nothing of it is declared or registered and the linker leaves it out of the program (50 KB less on an ESP32-S3, the console look and its font included). A host that builds the library's sources itself can call `registerUiBuiltins()` instead.

The tutorial's eight applications, on a 480 x 320 screen (each picture is drawn by the library itself, on a computer):

| | |
|---|---|
| ![1. A button and a message](ui/1_hello_message.png)<br>**1. A button and a message** · [1_hello.sc](ui/1_hello.sc) | ![2. A question, and a key](ui/2_quit_question.png)<br>**2. A question, and a key** · [2_quit.sc](ui/2_quit.sc) |
| ![3. A text box](ui/3_textbox.png)<br>**3. A text box** · [3_textbox.sc](ui/3_textbox.sc) | ![4. A counter](ui/4_counter.png)<br>**4. A counter** · [4_counter.sc](ui/4_counter.sc) |
| ![5. A checkbox and a slider](ui/5_options.png)<br>**5. A checkbox and a slider** · [5_options.sc](ui/5_options.sc) | ![6. Colours and other properties](ui/6_colors.png)<br>**6. Colours and other properties** · [6_colors.sc](ui/6_colors.sc) |
| ![7. A calculator](ui/7_calculator.png)<br>**7. A calculator** · [7_calculator.sc](ui/7_calculator.sc) | ![8. A paint application](ui/8_paint_drawing.png)<br>**8. A paint application** · [8_paint.sc](ui/8_paint.sc) |
| ![Its File menu](ui/8_paint_menu.png)<br>**Its File menu** | ![Its list of shapes](ui/8_paint_list.png)<br>**Its list of shapes** |
| ![9. The console look](ui/c800_7_calculator.png)<br>**9. The console look** · every example again in [docs/ui/console](ui/console) | ![A panel in the console look](ui/c800_9_panel.png)<br>**A panel in it** · [9_panel.sc](ui/console/9_panel.sc) |
| ![A question in the console look](ui/c800_2_quit_question.png)<br>**Step 2 in the console look** · [2_quit.sc](ui/console/2_quit.sc) | ![The paint application in the console look](ui/c800_8_paint_menu.png)<br>**Step 8 in the console look** · [8_paint.sc](ui/console/8_paint.sc) |

A counter, for instance:

```c
int label;
int count = 0;

void onPlus(int id)  { count++; uiSetNumber(label, count); }
void onReset(int id) { count = 0; uiSetNumber(label, count); }
void onQuit(int id)  { uiQuit(); }

int main()
{
   uiBegin("Counter");                            // the screen, a title bar
   label = uiLabel(20, 50, 300, 50, "0");
   int plus = uiButton(20, 120, 130, 60, "+1");   // x, y, width, height, text
   int reset = uiButton(165, 120, 130, 60, "Reset");
   int quit = uiButton(310, 120, 150, 60, "Quit");
   uiOnPress(plus, onPlus);                       // a function of the script
   uiOnPress(reset, onReset);
   uiOnPress(quit, onQuit);
   uiKey(quit, 'q');                              // a key that presses it
   uiRun();                                       // until uiQuit()
   return 0;
}
```

|Function| |
|---|---|
|`void uiBegin(char *title)`|starts an application: the screen cleared, a title bar (none for `""`)|
|`void uiTheme(int theme)`|the look of the next `uiBegin()`: 0 classic, 1 console (a black panel in a frame of flat coloured bars joined by rounded elbows, pill buttons, tall capitals). A widget's `x` counts from the left of the room for the widgets|
|`int uiTop()`|the first row free for the widgets, under the title bar or the console's top bar|
|`int uiColor(int role)`, `void uiSetColor(int role, int colour)`|a colour of the look's scheme (0 background, 1 text, 2 button, 3 accent, 4 second, 5 third, 6 alert, 7 quiet, 8 highlight), to colour widgets without writing colours; `uiSetColor()` changes one for the whole application, which is drawn again|
|`int uiSideButton(char *text)`|a button in the console's side bar (up to 4), or in a row at the bottom in the classic look; create them first|
|`int uiButton(int x, int y, int w, int h, char *text)`|a button; the widget's number, -1 if there are 32 already|
|`int uiLabel(int x, int y, int w, int h, char *text)`|a text|
|`int uiCheckbox(int x, int y, int w, int h, char *text)`|a box to tick: `uiValue()` 0 or 1|
|`int uiSlider(int x, int y, int w, int h, int min, int max)`|a slider: `uiValue()` from min to max|
|`int uiTextBox(int x, int y, int w, int h, char *text)`|a line to type in (95 characters): `uiText()`, or its `text` property, is what was typed. The caret moves with the left and right arrows, Home, End, or a finger|
|`int uiDropdown(int x, int y, int w, int h, char *options)`|a list of options (`"Pen\|Line\|Box"`, 12 at most): `uiValue()` is the number of the one chosen, `uiText()` that option|
|`int uiMenu(char *title)`, `int uiMenuItem(int menu, char *text)`|a menu in the bar under the title, and a line of it: a widget like a button (`uiOnPress()`, `uiKey()`, the properties)|
|`int uiCanvas(int x, int y, int w, int h)`|a picture the script draws in (2 bytes a pixel; -1 without the memory). Its function is called while a finger moves on it, when it lifts, and when the host cancels the touch: `uiPointerX()`, `uiPointerY()`, `uiPointerDown()` (1 down, 0 lifted, -1 cancelled)|
|`void uiPen(int colour, int size)`, `void uiDraw(int canvas, int shape, int x0, int y0, int x1, int y1)`, `uiPreview(...)`|a shape in the picture: 1 line, 2 rectangle, 3 ellipse, 4 and 5 the filled ones; `uiPreview()` shows it over the picture while it is placed|
|`void uiCanvasClear(int canvas, int colour)`, `int uiCanvasSave(int canvas, char *name)`, `int uiCanvasLoad(int canvas, char *name)`|the picture erased, written to a file and read back (0, or -1)|
|`int uiDrawText(int canvas, int x, int y, char *text)`|a line of text in the picture, its top left corner at (x, y), in the pen's colour; the pen's size is the text's (1: the 5x7 font as it is, a character every 6 pixels, 8 high). UTF-8: the accented letters of Latin-1 are drawn, small ones with their accent. Returns the x after the text|
|`void uiDrawPixels(int canvas, int x, int y, uint16_t *pixels, int w, int h)`|a picture of w x h pixels (RGB565, what a host's picture loader gives) copied into the canvas's at (x, y); what falls outside is left out|
|`void uiTheme(int theme)`, `int uiRowHeight()`|the look of the next `uiBegin()`: 0 classic, 1 console, 2 compact (the classic look with texts at size 1 and thin bars, for 480 x 320); a comfortable row height in the look in use|
|`int uiImage(int x, int y, int w, int h, char *file)`|a picture from a BMP file (1, 4, 8 bits with a palette, 16, 24, 32 bits), read with the port's `loadFile()`, scaled to fit and centred; `image.text = "other.bmp"` shows another one; with a function, a touch calls it (up to 4). On a host whose port has `loadImage()`, a file of another kind too: `uiImage(x, y, w, h, "photo.jpg")`, a JPEG at the size chosen|
|`int uiList(int x, int y, int w, int h)`, `int uiListAdd(int list, char *text)`, `void uiListClear(int list)`, `int uiListCount(int list)`|lines to choose from (up to 32): `value` is the line chosen (-1: none; setting it scrolls the line into view), `uiText()` its text; its function is called when a line is touched or Enter pressed; a finger sliding scrolls it (up to 2)|
|`int uiIcon(int x, int y, int w, int h, char *name)`|a button that shows an icon in place of a text: `back`, `forward`, `up`, `down`, `home`, `close`, `menu`, `keyboard`, `reload`, `search`, `ok`, `plus`, `minus`. Each is drawn at the size the button has room for: 16 x 12 dots, 20 x 15 on a button of 32 x 24 pixels or more, 32 x 24 (the small one doubled) on one of 44 x 36 or more. A button in all the rest: its function, its key, its colours; `icon.text = "close"` shows another one|
|`int uiPopup(int widget, char *options, int current)`|a list that opens under a widget, a button's menu: the options of `"Small|Normal|Large"` (12 at most), `current` shown as the one in use (-1: none). The option chosen, from 0; -1 when it is closed without a choice. An option whose text ends with `>` (`"Size >"`) has a list of its own: an arrow is drawn at its right, the right arrow chooses it too, and the list stays on the screen for `uiPopupBeside()`|
|`int uiPopupBeside(int line, char *options, int current)`|a second list, beside the line `line` of the one `uiPopup()` just gave, which stays shown behind it: a menu's own list. The option chosen, from 0; -1 when it is closed without a choice (Escape, the left arrow, a touch elsewhere): `uiPopup()` again shows the first list|
|`void uiKeys(int on)`|0: `uiUpdate()` leaves the keyboard alone, for an application that reads its keys itself; windows and lists that are open still read it. 1, and each `uiBegin()`: the widgets have it again|
|`char *uiInput(char *title, char *label, char *initial)`|a window with a line to type in (255 characters), OK and Cancel; the text, empty when cancelled. On a screen that is touched and 480 pixels wide or more it has keys to tap: letters, digits, the signs of an address, Shift, Space, Del|
|`int uiMessage(char *title, char *text, char *buttons)`|a window over the application with up to three buttons (`"Yes\|No"`; `"OK"` for `""`); waits, and returns the number of the one pressed, from 0|
|`void uiOnPress(int widget, f)`|`f`, a function of the script, `void f(int widget)`: called when the button is pressed, the checkbox toggled, the slider moved, Enter typed in the text box|
|`void uiKey(int widget, int key)`|a key that presses it|
|`void uiSetText(int widget, char *text)`, `void uiSetNumber(int widget, int n)`, `char *uiText(int widget)`|its text|
|`void uiSetFloat(int widget, float value, int decimals)`|a number with decimals as its text: `decimals` of them, or for a negative number at most that many, the end zeros dropped|
|`int uiValue(int widget)`, `void uiSetValue(int widget, int value)`|a checkbox's or a slider's value (setting it does not call its function)|
|`void uiRun()`, `void uiQuit()`|draws, waits and calls the functions until `uiQuit()`|
|`int uiUpdate()`|one round of input and drawing, for a script with a loop of its own; the widget pressed in that round, or -1|
|`int uiWidth()`, `int uiHeight()`|how far the room for the widgets goes, right and down, to place them|

- **Touch and keyboard do the same.** A button is pressed by a touch released on it, by its key, or from the keyboard: the arrows (to the nearest widget that way) or Tab move a dotted frame from widget to widget, Enter or the space bar presses the one it is on. On a slider, left and right move it. A text box takes what is typed once it is touched or the frame is on it.
- **`f` is the function's name**, as for `startTask()`: checked at compile time, a compile error if the script has no `void f(int)` of that name. One function can serve several widgets: it gets the widget's number.
- **Only what changed is redrawn.** The text takes the largest of three sizes that fits its widget.
- **Without functions:** `if (uiUpdate() == plus) count++;` in the script's own loop does the same as `uiOnPress()`.
- One application at a time; `uiBegin()` starts anew. At most 48 widgets (a menu and each of its lines is one), texts of 95 characters, 2 pictures.

**Properties**, as in Visual Basic, on the `int` that holds a widget's number:

```c
plus.text = "Add";
plus.textColor = 0xFFFFFF;        // colours: 0xRRGGBB, -1 for the application's
plus.backColor = 0x2E7D32;
plus.borderColor = 0x81C784;
quit.enabled = 0;                 // greyed, cannot be pressed
hint.visible = 0;                 // hidden
if (box.value == 1)
   level.value = 50;
keys[i].backColor = 0x8A5A00;     // an element of an array of widgets
```

![Coloured buttons, a coloured label, a greyed button](ui/6_colors.png)

|Property| |
|---|---|
|`text`|the widget's text|
|`align`|where its text sits: 0 automatic, 1 left, 2 centre, 3 right (a console button's label at its bottom right)|
|`value`|a checkbox's 0 or 1, a slider's position|
|`textColor`, `backColor`, `borderColor`|its colours. A label with a `backColor` or a `borderColor` is a box around its text; a slider's `textColor` is the colour of its filled part|
|`enabled`|0: greyed, neither touch nor keyboard presses it|
|`visible`|0: not drawn, not pressed|
|`x`, `y`, `width`, `height`|where it is: a widget can be moved and resized|

A property is read (`plus.x + plus.width`) and assigned (`=`), on a variable or an array element of type `int`; a structure's own members keep their meaning. The parser turns `w.backColor = c;` into a call, so it costs what `uiSetText()` costs. A host adds properties of its own with `addProperty()` ([runtime_functions.h](../src/runtime_functions.h)).

**The sketch's side** is a `ScriptUiPort` ([script_ui.h](../src/script_ui.h)): `width()`, `height()`, `fill(x, y, w, h, rgb)`, `present()`, `pointer(&x, &y)` (1 while a finger is down), `key()` (the next key, 0 for none; 128 to 131 for up, down, left, right) and `wait(ms)`. Optional: `blit()` to show a picture's pixels at once, `saveFile()` and `loadFile()` for `uiCanvasSave()` and `uiCanvasLoad()` (`loadFile()` also for `uiImage()`), and `loadImage(name, fitW, fitH, &w, &h)` for the pictures the toolkit does not read itself: the host decodes the file (a JPEG, where it has a decoder) and gives RGB565 pixels it `malloc()`ed, no larger than `fitW` x `fitH` when it can; the toolkit fits them to the image, centres them and frees them. Every name that does not end in `.bmp` goes to it; NULL (the host says why) leaves the image empty. A host calls `scriptUiRelease()` when a script that used the toolkit has ended: the memory of its images and canvases, as large as their widgets, is given back then rather than at the next `uiBegin()`. Also optional: `feedback(theme)`, called when a widget is pressed, for a sound or a vibration; with it, the console look's top left block is its switch (SOUND ON / SOUND OFF). The texts are drawn with `fill()` in a built-in 5x7 font, unless the port has a `text()` of its own. The same calls exist in C++ (`scriptUiButton()`...), which `test/host/ui_preview.cpp` uses to draw the tutorial's applications into pictures on a computer (`make ui_preview`): the pictures here and in the tutorial.

# Interrupts

Every script has a variable `_handle_`, the address of the executable running it (v1's `_execaddr_`). Hand it to the sketch to call the script back, from an interrupt for instance:

```c
external void pinInterrupt(uint32_t exec, char *name, int pin);

int number = 0;
void increase()
{
   number++;
}

void main()
{
   pinInterrupt(_handle_, "increase", 23);
   while (true)
   {
      printfln("number:%d", number);
   }
}
```

`pinInterrupt` is a bound function of the sketch, which sets up the interrupt (`gpio_isr_handler_add()`...). See [PinInterrupt](../examples/PinInterrupt).

> [!WARNING]
> In the interrupt handler call the script with `exec.executeOnly(name)` (or `callFunction((executable *)handle, name, NULL, 0, NULL)`), not `execute()`, which would reset the script's globals on every interrupt.

---

# Performance

Measured on an esp32 (no PSRAM) at 240MHz, with `micros()` around the script's code only. "Native" is the same code written in C++ and compiled by the Arduino IDE; "v1" is ESPLiveScript 1.2.0. Where a test calls `hsv()`, it is FastLED's `CHSV` conversion, for the script and the native code alike. Every script result was checked against the native one: same frames, same checksums.

## Summary

|Test|Native|v1|v2|v2 / native||
|:----|----:|----:|----:|:----:|:----|
|`fib(40)`, recursive (331 million calls)|16.96s|22.41s|20.37s|1.20|`████████████`|
|Game of Life 128x128, per generation|5.95ms|14.67ms|6.20ms|1.04|`██████████`|
|Mandelbrot 128x96 `float`, per frame|33.5ms|94.5ms|39.1ms|1.17|`████████████`|
|Mandelbrot 128x96 `ffloat`, per frame|30.0ms (fixed point)|--|27.1ms|0.90|`█████████`|
|60 bouncing balls 128x96 `float`, per frame|6.49ms|--|7.50ms|1.16|`████████████`|
|60 bouncing balls 128x96 `ffloat`, per frame|7.02ms (fixed point)|--|6.89ms|0.98|`██████████`|
|Rainbow 128x96, one `hsv()` call per pixel, per frame|7.12ms|--|7.08ms|0.99|`██████████`|
|GPIO on/off through the registers|9.9MHz|--|9.9MHz|1.00|`██████████`|

<sub>Each █ is a tenth of the native time: ten blocks is exactly as fast as native code, fewer is faster.</sub>

A script takes 0.9 to 1.2 times as long as precompiled code, and the same time when calls to the host dominate; the `ffloat` Mandelbrot and balls are even faster than fixed point written by hand in C++. Against v1 it is 2.4 times faster on loops, arrays and floats, and 10% faster on function calls.

## Function calls: fib(40)

```C
int fib(int n)
{
   if (n < 2)
      return n;
   return fib(n - 1) + fib(n - 2);
}
```

`fib(40)` = 102334155 takes 20.4s on an esp32 and 16.6s on an ESP32-S3. See [FibonacciTiming](../examples/FibonacciTiming).

## Loops and arrays: Game of Life

[GameOfLife](../examples/GameOfLife)'s script on a 128x128 grid, 50 generations: 310ms in the script, 297ms native, the 51 frames identical. v1 takes 733ms. On the 800x480 screen of an ESP32-S3 ([matouch/GameOfLife](../examples/matouch/GameOfLife)), a generation takes 171ms.

## Floating point: Mandelbrot

The Mandelbrot set on a 128x96 matrix, 50 iterations, [MandelbrotCompare](../examples/MandelbrotCompare) (all four versions, timed, with checksums):

|Version|Time per frame|Checksum|
|:----|----:|:----:|
|Native `float`|33.5ms|0c584e72|
|Native fixed point|30.0ms|c026b3cf|
|Script `float`|39.1ms (25fps)|0c584e72|
|Script `ffloat`|27.1ms (37fps)|c026b3cf|
|v1 `float`|94.5ms|0c584e72|

## Structs and methods: bouncing balls

60 balls (a struct with a constructor and two methods) drawn on a 128x96 matrix, 100 frames, each calling `hsv()` for every pixel lit, [BouncingBallsCompare](../examples/BouncingBallsCompare):

|Version|Time per frame|Checksum|
|:----|----:|:----:|
|Native `float`|6.49ms|d82c6aa0|
|Native fixed point (16.16)|7.02ms|96c0e39f|
|Script `float`|7.50ms|d82c6aa0|
|Script `ffloat`|6.89ms|96c0e39f|

## Calling a host function per pixel: rainbow

[RainbowCompare](../examples/RainbowCompare) draws a scrolling rainbow, one call to the host's `hsv()` per pixel (12288 per frame):

```C
for (int i = 0; i < width; i++)
   for (int j = 0; j < height; j++)
      leds[j * width + i] = hsv(i + h + j, 255, 180);
```

|Version|Time per frame|
|:----|----:|
|Native|7.12ms (140fps)|
|Script|7.08ms (141fps)|

The 100 frames are identical: around the host's colour conversion, the script's loop and calls cost the same as native code.

## A real script: MultiEffectController

[MultiEffectController](../examples/MultiEffectController) is a 730-line script: a particle fountain, stars, ripples, comets and a plasma on a 128x96 matrix with a fading trail. Each effect function called on its own with `executeOnly()`, time per call:

|Effect|What it does|Time per call|
|:----|:----|----:|
|`fadeTrail()`|fades the 128x96 trail buffer|0.51ms|
|`renderParticles()`|160 particles (structs with methods): move, sort by life, draw, stamp the trail|1.55ms|
|`renderStars()`|twinkling stars: update, sort by brightness, draw|2.01ms|
|`renderRipples()`|expanding rings, restarted when they fade|1.07ms|
|`renderComets()`|move and draw the comets, stamp the trail|0.21ms|
|`renderPlasma()`|four `sin()`, one `hypot()` and six float divisions per pixel|28.1ms|
|`drawModeIndicator()`|the mode bar on the top row|0.06ms|

## Games

The games of [README_GAMES.md](../README_GAMES.md) on an ESP32-S3 with an 800x480 screen, their title screens running (the 3D scene of Wickwire and Driftwing, Lumenfall's parallax), script time per frame and frames shown, and the time to compile them on the board:

|Game|Lines|Compiled on the board in|Script time per frame|Frames shown|
|:----|----:|----:|----:|----:|
|Wickwire (3D platform game)|5200|43s|102.5ms|8.8fps|
|Driftwing (voxel flight)|2800|18s|95.7ms|9.4fps|
|Lumenfall (parallax platformer)|3400|22s|19.3ms|24.4fps (its own pace)|

Loaded from a saved binary instead, each starts in a fraction of a second.

## GPIO switching speed

[DirectGPIOSpeed](../examples/DirectGPIOSpeed) switches a pin on and off 10000 times through the GPIO registers: 1011us, against 1006us in C++, 9.9MHz on the pin. Both are limited by the peripheral bus, not by the code.

## Constant indexes and structure copies

A constant index costs nothing at run time: `arr[3]`, `parts[2].h` and `p[2].x` through a pointer are each a single load. Each function below called 20000 times on an esp32 at 240MHz, against the version before 2.0.0:

|Code|Before|Now|
|:----|----:|----:|
|`p[2].x = p[1].x + p[3].h; p->h = p[2].h + 1;` through `P *p`|6.20ms|**3.10ms**|
|`table[3] = table[1] + table[2]; table[7] = table[3] + table[5];`|8.29ms|**5.36ms**|
|`int byValue(P b) { return b.x + b.h; }` with a 16-byte `P`|2.52ms|**2.27ms**|

## Compiling

|Script|Lines|Compile time on an esp32|
|:----|----:|----:|
|`fib()`|12|48ms|
|Rainbow|16|0.15s|
|Game of Life|55|0.75s|
|`MultiEffectController`|730|6.9s|

On an ESP32-S3 with PSRAM, where the compiler keeps its working memory, a large script takes about half as long as it did before the compiler stopped shifting its lists (see [changes.md](../changes.md)):

|Script|Lines|Before|Now|
|:----|----:|----:|----:|
|Tetris|440|9.4s|7.1s|
|PrismBreak|1030|26.0s|15.4s|
|NeonRacer|1060|28.4s|18.1s|
|MazeChase|1160|30.2s|17.3s|
|XenoWing|1250|41.6s|32.4s|
|Driftwing|2800|94.3s|52.2s|
|Lumenfall|3400|124.0s|61.2s|
|GT 32 (CitySandbox)|3900|185.1s|81.7s|
|Wickwire|5200|331.9s|130.7s|

The compiler adds about 275KB of flash and 24KB of RAM to a sketch (170KB and 10KB in November 2026, before the vector functions, the shaders, the preprocessor and the applications with buttons; see [what a sketch carries](#what-a-sketch-carries)); the loader alone (to run a saved binary) was 10KB of flash and 1KB of RAM then. A short script needs 30-40KB of heap to compile, and compiling gives back everything except the compiled script, so compiling again and again keeps the free heap flat.

## What a sketch carries

The application of [RainbowCompare](../examples/RainbowCompare) (the compiler, one script, FastLED) built for an esp32 with the core 3.3.11, January 2027:

|Application|Size|
|:----|----:|
|RainbowCompare|571KB|
|the same with the network linked in|892KB|
|of which the library's own code and constants|275KB|

**The network is only in the sketches that ask for it.** It is lwIP's sockets (90KB), TLS (mbedTLS and esp-tls, 218KB) and ping, 321KB of the application in all. A sketch that has the line `#define USE_SCRIPT_NET` (or calls `registerNetworkBuiltins()` or `registerNetworkHeader()`) carries them; one that does not links none of it, and a script with `#include "net.h"` does not compile there. The library closes a script's sockets when `main()` returns, when the script is killed and when it is freed; it does so through two pointers, `scriptNetCloseAllHook` and `scriptNetFreeHook` (`script_net.h`), which are empty until a script asks for its first socket. (From 16 December 2026 to 2 January 2027 it called the two functions directly, and that alone linked the whole network into every sketch.) A host that stops scripts itself calls `scriptNetCloseAll()` and `scriptNetFree()` as before. The tasks a script starts (`startTask()`...) are 4KB and always there.

**Size can cost speed.** On the esp32 a direct call reaches 512KB. When the application grows, the linker can place a library's function further than that from the sketch's code, and the call becomes a load of the address and an indirect call: 3 cycles more. With the network linked in, `hsv()` was 559KB away from FastLED's `hsv2rgb_rainbow()`, which is 12.5ns more per pixel: the rainbow, the Mandelbrot and the bouncing balls were 1 to 2.6% slower than the figures above, the script and the native code alike (rainbow: 7.23ms and 7.28ms a frame for 7.08ms and 7.12ms). A script's own code is not concerned, it runs from RAM and calls the host through full addresses: `fib(40)` and the Game of Life kept their times to the millisecond. If a sketch of yours is a little slower after it grew, this is the first thing to look at.

Two checks keep it so: `test/qemu_full/run.sh` fails when a sketch that neither has `#define USE_SCRIPT_NET` nor includes `script_net.h` has TLS in its application (and when one that has the `#define` has none), [NetHeader](../test/qemu_full/NetHeader) checks that `#include "net.h"` gives the network to the scripts that have the line only, and [NetCleanup](../test/qemu_full/NetCleanup) checks on an emulated esp32, with a network of its own that only counts, that a script's sockets are closed in the three cases above.

---

# Examples

| Example | What it shows |
| --- | --- |
| `SimpleScript` | The first light example above. |
| `CompileErrors` | Scripts that don't compile: the printed error, `showCompileError()`, `lastCompileError()`. |
| `CompileProgress` | A progress bar while a script compiles, with `setCompileProgress()`. |
| `ScriptPrintf` | Printing from a script with `printf()`/`printfln()`. |
| `Factorial` | `Arguments`: calling a function several times with different values. |
| `CallScriptFunction` | Calling a function with a raw `int32_t[]` and using its return value. |
| `TwoScripts` | Two scripts one after the other, freeing the first with `exec.free()`. |
| `FibonacciTiming` | Timing a script with `micros()`. |
| `DisplayIcon` | v1's `dsiplayicon.sc`: pixel-art sprites over a scrolling rainbow, with scrolling text in the Amstrad CPC 464's letters. |
| `BouncingBalls` | Structs with methods and constructors, an array of structs, several bound functions. |
| `StructsAndHostBindings` | Structs with `bindFunction()`/`bindVariable()`, smaller. |
| `StructArguments` | Structures by value and by pointer, `->`, `&`, and the sketch calling a script function with its own struct. |
| `HostStructs` | A structure defined once in the sketch with `SCRIPT_STRUCT`, shared through `bindStruct()`. |
| `LibraryStruct` | `BIND_STRUCT()`: library structures (`key_return`, `struct tm`) bound to a script. |
| `KeyboardCallback` | An `external` variable, calling a loaded script again from an event handler. |
| `KeyboardTest` | A USB keyboard on an ESP32-S3 driving a script. Needs the `ESP32_USB_Host_HID` library. |
| `matouch/GameOfLifeVec` | The game of life written so that its loops are vectorized on the ESP32-S3 (800x480 panel), timed: see [ESP32-S3: vector code](#esp32-s3-vector-code). |
| `matouch/CyclicSpirals` | A cyclic cellular automaton (noise, crystals, then turning spirals that glow), five vectorized loops per frame; run without and with the vector code, timed: 65.1 ms -> 19.4 ms of computing per frame. |
| `matouch/ShaderBall` | A chrome ball over a checkerboard, ray traced in one [shader](#shaders-a-function-for-every-pixel): 20.7 ms a frame on the board, 3.5 times faster than one pixel at a time. |
| `matouch/ShaderBalls` | Ten bouncing balls drawn by a [shader](#shaders-a-function-for-every-pixel): shaded spheres redrawn at every frame, nothing to erase. Not run on a board yet. |
| `matouch/ShaderNeon` | A neon kaleidoscope in one [shader](#shaders-a-function-for-every-pixel): glowing rings and diamonds, mirrored, breathing and changing colour. 31.5 ms a frame, 8 times faster than one pixel at a time. |
| `matouch/ShaderMandelbrot` | The Mandelbrot set in one [shader](#shaders-a-function-for-every-pixel), zooming 20 times closer over 500 frames: 32 steps written out, 16-bit fixed point. 52.6 ms a frame, 10 to 14 times faster than one pixel at a time. |
| `matouch/Resolutions` | The six pixel sizes of the 800x480 panel, one after the other, with a rainbow and a bouncing picture: a SolarOS script run from a sketch, with SolarOS's names bound (`setResolution()`, `setCursor()`, on-screen `printf()`). |
| `JsonInput` | Script variables filled from a JSON document (needs ArduinoJson). |
| `JsonLiveSettings` | A script on its own task getting new JSON settings every 2 seconds. esp32 only. |
| `LanguageBasics` | Every compiling step one by one, printing the generated assembly. |
| `SaveScriptBinary` / `LoadScriptBinary` | Compile once, save to flash, load and run from another sketch. |
| `PrintBinaryHex` | Hex dump of a compiled script. |
| `PrintFibonacciAssembly` | The generated Xtensa assembly of a recursive `fib()`. |
| `MultiEffectController` | A real multi-effect script of several hundred lines. |
| `BasicInterpreter` | A BASIC interpreter written as one script, at the Serial Monitor: a compiler to bytecode and a stack machine, strings, arrays, `FOR`/`WHILE`/`GOSUB`, 8 demo programs. Needs PSRAM to compile. |
| `ForthInterpreter` | A Forth written as one script: threaded code, `IF`/`DO`/`BEGIN`/`CASE`, `CREATE ... DOES>`, 8 demo programs. Needs PSRAM to compile. |
| `GameOfLife` | Conway's Game of Life on a 2D `external CRGB leds[h, w]` matrix. |
| `ProceduralEffects` | Plasma, fire, Voronoi, mandala and spinning squares for a 128x96 matrix ([frames](../examples/ProceduralEffects/README.md)). |
| `FloatVsFfloat` | The same calculations in `float` and in `ffloat`, timed side by side. |
| `BouncingBallsFfloat` | The bouncing balls with `ffloat`. |
| `MandelbrotFfloat` | The float Mandelbrot with `float` replaced by `ffloat`. |
| `BouncingBallsCompare` | The bouncing balls four ways (native and script, float and fixed point), timed, with checksums. |
| `MandelbrotCompare` | The Mandelbrot set four ways, timed, with checksums. |
| `MandelbrotFixedPoint` | The Mandelbrot set with integers only. |
| `RainbowCompare` | A scrolling rainbow drawn by a script and natively, timed, with a hash. |
| `SchedulerDemo` | Three scripts managed by name with `scriptScheduler`: list with CPU %, pause, restart, kill, remove. esp32 only. |
| `ExecuteAsTask` | `main()` on its own FreeRTOS task, with `pause()`/`restart()`/`kill()`/`state()`. esp32 only. |
| `TaskParameters` | Script functions run as tasks with parameters, started from the Serial Monitor. esp32 only. |
| `TaskPointerParameters` | A string, an array and a structure passed by address to script tasks. esp32 only. |
| `PinInterrupt` | A GPIO interrupt calling back into the running script. esp32 only. |
| `DirectGPIO` | Driving pins from a script through the GPIO registers. |
| `DirectGPIOSpeed` | The fastest a script can switch a pin, timed against native code. |
| `AssemblyFunctions` | Functions written in Xtensa assembly (`__ASM__`) next to C ones, timed. |
| `AssemblyGPIO` | A pin switched from assembly, the BOOT button read, `rgb565(r, g, b)`. |
| `PieSpeed` | How much faster the ESP32-S3's vector instructions are: seven computations on 1024 numbers, each as a plain loop and as a [vector function](#vector-functions-arrays-8-numbers-at-a-time), timed in a table: 4 to 41 times faster, the same results. ESP32-S3 only. |
| `PieFfloat` | [`vffloat`](#numbers-with-a-point-vffloat): numbers with a point, 8 at a time, against plain loops on `ffloat` arrays: 6 to 9 µs against 31 to 112 µs. ESP32-S3 only. |
| `PieVectors` | A saturated sum, a product and the largest of an array of 1024 numbers with the ESP32-S3's PIE instructions, each as a [vector function](#vector-functions-arrays-8-numbers-at-a-time) and in plain script, compared and timed: 5 to 6 µs against 36 to 111 µs. ESP32-S3 only. |
| `PieFFT` | A Fourier transform of 256 numbers of 16 bits in PIE instructions, with [vector functions](#vector-functions-arrays-8-numbers-at-a-time) and in plain script: 59 µs against about 1 ms, the same values. ESP32-S3 only. |
| `ShaderArt` | A [shader](#shaders-a-function-for-every-pixel) that needs no screen: its picture printed as characters, and compared with plain script. ESP32-S3 only. |
| `SwitchCase` | `switch`/`case`/`default`: a state machine, shared cases, fall-through. |
| `StringFunctions` | `char *` in and out of functions, `%s`. |
| `MemoryAllocator` | `alloc()`/`free()`/`writeInt()`/`readInt()`. |
| `SafeMode` | `safe_mode`: an out-of-range write stops the script and reports the array and index. |

### Games

Whole games, from 400 to 5200 lines of script each, compiled on the board or loaded as saved binaries, have their own page: **[README_GAMES.md](../README_GAMES.md)**.

- [On the ESP32-S3-Touch-LCD-7](../README_GAMES.md#on-the-esp32-s3-touch-lcd-7) (800x480, a USB keyboard): Tetris, MazeChase, NeonRacer, PrismBreak, XenoWing, ChromaQuest, Vault13H, Ironforge, Valmora, Lumenfall, Wickwire and Driftwing, and the GameLauncher that runs them from the FFat partition; CitySandbox, a city to drive through, in progress.
- [On the Guition ESP32-4848S040](../README_GAMES.md#on-the-guition-esp32-4848s040-the-games-on-a-touch-screen) (480x480, a touch screen): the same games with their controls on the screen.

---

# Testing

Every change to the compiler goes through: the whole compiler built and tested as a program on a computer (`test/host/`), the compiled machine code run on Espressif's QEMU esp32 emulator (`test/qemu/`), the example effects compared frame by frame with the same code in C (`test/effects/`), and random programs run both through the compiler and as plain C, the results compared (`test/fuzz/`). The loops and the shaders compiled to the ESP32-S3's vector code run on QEMU's esp32s3 against the same programs in C (`test/qemu_s3/`). Benchmark kernels, each a script that is also C++, compare the two on QEMU (instructions counted) and on a board (`test/bench/`, `test/board_s3/BenchKernels`), and the regression programs are compiled and run on the board itself too (`test/board_s3/Regressions`). Then the examples run on real boards.

---

# Known limitations

- **No `sync()` and no pre/post kill** from v1's `scriptRuntime`. Running, listing, pausing, restarting and killing scripts by name is there: see [The script scheduler](#the-script-scheduler).
- **`import`** (v1's `import rand`...) **doesn't work yet.** Declare the function `external` and bind a host function instead.
- **No built-in `hsv()` or led support**: bind them yourself (see [CRGB and the hue function](#crgb-and-the-hue-function)).
- A function can't return a structure (give it a pointer to fill), and there are no arrays of pointers to structures.

---

# Conclusion

It all started with led animations. I wanted to try a new effect on my panel without going through the IDE and re-flashing the esp32 every time, and that is still what ESPLiveScript does best: the Mandelbrot, the plasma or the bouncing balls of this page run at the speed of precompiled code.

But along the way the language outgrew the leds. Once you have structs, arrays, recursion, `switch`, strings and interrupts, you are not writing an animation any more, you are writing a program. **Tetris** 🎮 is one script: the board, the seven tetrominoes, rotation, collisions, clearing the full lines, the falling speed and the buttons are all script code:

```c
#define WIDTH 10
#define HEIGHT 20
uint8_t board[HEIGHT, WIDTH];
uint8_t currentShape[4, 4];
int currentX = 0;
int currentY = 0;

bool checkCollision(int dx, int dy)
{
   for (int y = 0; y < 4; y++)
      for (int x = 0; x < 4; x++)
         if (currentShape[y, x] > 0)
         {
            int newX = currentX + x + dx;
            int newY = currentY + y + dy;
            if (newX < 0 || newX >= WIDTH || newY >= HEIGHT || board[newY, newX])
               return true;
         }
   return false;
}

void clearFullLines()
{
   for (int y = 0; y < HEIGHT; y++)
   {
      bool full = true;
      for (int x = 0; x < WIDTH; x++)
         if (board[y, x] == 0)
         {
            full = false;
            break;
         }
      if (full)
      {
         for (int ty = y; ty > 0; ty--)
            for (int x = 0; x < WIDTH; x++)
               board[ty, x] = board[ty - 1, x];
         for (int x = 0; x < WIDTH; x++)
            board[0, x] = 0;
      }
   }
}
```

and the controls are three buttons, each a GPIO interrupt calling back into the running script (see [Interrupts](#interrupts)):

```c
pinInterrupt(_handle_, "left", 23);
pinInterrupt(_handle_, "right", 2);
pinInterrupt(_handle_, "rotate", 15);
```

v1 was my first try at "can I build a language for this". v2 is the answer to "can I trust it", and more and more to "what else can I build with it". The goal hasn't changed: write code live on an esp32, without an IDE in the loop. It just doesn't have to be a led animation any more.

Issues and feature requests are welcome, same as v1.

As always enjoy and have fun.

<div align="center">

**⚡ Happy scripting! ⚡**

</div>

---

# API reference

Everything a sketch calls, grouped by header. A `(char *)` cast in the examples only silences the compiler's warning about string literals. The calls marked **esp32 only** need FreeRTOS tasks.

## Compiling and running `script_executable.h`

### `parseScript()`

```cpp
ScriptExecutable parseScript(const char *script);
```

Compiles `script` and loads it, ready to run. Check `isExeExists()`: on a compile error it is empty and `showCompileError()` / `lastCompileError()` say why. Keep the result alive as long as you run the script, and declare it `static` (or global) when something calls it after the current function returns (a task, an interrupt, a callback). It can't be copied or moved.

```cpp
static ScriptExecutable exec = parseScript(script);
if (!exec.isExeExists())
   showCompileError();
```

### `ScriptExecutable`

| Method | Inputs | Returns | What it does |
|---|---|---|---|
| `isExeExists()` | | `bool` | `true` when the script compiled and loaded. |
| `execute(name, result)` | `const char *name`: the script function; `int32_t *result`: receives its return value, or `NULL` | `bool` | Runs the script's initialization (global initializers, constructors), then `name`. `false` if there is no such function or a runtime error stopped it. |
| `execute(name, args, result)` | `Arguments *args`: up to 6 arguments | `bool` | The same, with arguments. |
| `execute(name, args, nargs, result)` | `const int32_t *args`, `int nargs`: up to 6 raw 32-bit arguments | `bool` | The same, from an array. |
| `executeOnly(...)` | the same three forms | `bool` | Calls `name` **without** the initialization, so globals keep their values. Use it for callbacks (keys, interrupts). |
| `execute(name, json, result)` | `const char *json`: a JSON document | `bool` | Initialization, then the `json` variables filled, then `name`. See [Filling variables from JSON](#filling-variables-from-json). |
| `executeOnly(name, json, result)` | the same | `bool` | The same without the initialization. |
| `updateJson(json)` | `const char *json` | `bool` | Only fills the `json` variables. |
| `free()` | | | Frees the compiled script now (also kills its task). |
| `hasRuntimeError()` | | `bool` | `true` if the last call was stopped by a `safe_mode` check. |
| `runtimeError()` | | `const runtime_error_struct &` | Which array, its size and the index. |

A float argument or return value travels as its 32-bit pattern: use `Arguments::add(float)`, and read a float result with `memcpy(&f, &result, 4)`. A structure goes as its address: `args.add((int)(uintptr_t)&myStruct)`.

### `setCompileIdle()`

```cpp
void setCompileIdle(void (*idle)());
```

A function called often while a script compiles, whether the percentage moves or not: where a sketch with other tasks lets them run now and then (a `vTaskDelay(1)` every 300 ms, say), so that a long compile neither starves them nor wakes the task watchdog. It must look at the clock and return at once most of the time. `NULL`: none.

### `setCompileProgress()`

```cpp
void setCompileProgress(void (*progress)(int percent, const char *stage, void *ctx), void *ctx);
```

See [Watching a long compile](#watching-a-long-compile).

### `checkScript()`

```cpp
bool checkScript(const char *script);
```

Checks a script's language without compiling it: it is read and parsed, no code is generated, so it is much quicker and needs much less memory than `parseScript()`. True when the script is right; else `lastCompileError()` says where and why. Everything it used is freed before it returns. `setCompileProgress()` sees the parsing go from 0 to 100%.

### Where the code goes `asm_execute.h`

| Function | What it does |
|---|---|
| `setExecutableAllocator(alloc, release)` | Your own allocator for the scripts' code; `(NULL, NULL)` for the default. |
| `setScriptCodeMemory(where)` | `SCRIPT_CODE_IRAM` (default), `SCRIPT_CODE_PSRAM` or `SCRIPT_CODE_AUTO` (ESP32-S3 with PSRAM); `false` on a chip that can't. |
| `executableCodeMemory(&exe)` | Where a loaded script's code is. |

See [Where the code goes](#where-the-code-goes).

## Arguments `arguments.h`

```cpp
Arguments args;
args.add(42);        // int
args.add(1.5f);      // float
exec.execute("move", &args);
```

| Method | What it does |
|---|---|
| `add(int)` | Appends an integer (also a pointer: `(int)(uintptr_t)&x`). |
| `add(float)` | Appends a float. |
| `clear()` | Empties the list, to reuse it. |
| `size()` | Number of arguments. |

## Running as a task `script_executable.h`

**esp32 only.**

```cpp
bool executeAsTask(const char *name, uint32_t stackSize = 8192, UBaseType_t priority = 1,
                   BaseType_t core = tskNO_AFFINITY, const char *taskName = NULL);
bool executeAsTask(const char *name, Arguments *args, uint32_t stackSize = 8192, UBaseType_t priority = 1,
                   BaseType_t core = tskNO_AFFINITY, const char *taskName = NULL);
bool executeAsTask(const char *name, const int32_t *args, int nargs, uint32_t stackSize = 8192,
                   UBaseType_t priority = 1, BaseType_t core = tskNO_AFFINITY, const char *taskName = NULL);
```

`true` once the task is created; a task this script already had is killed first.

| Method | Returns | What it does |
|---|---|---|
| `pause()` | `bool`, `false` if not running | Suspends the task where it is. |
| `restart()` | `bool`, `false` if not paused | Resumes it from where it stopped. |
| `kill()` | `bool`, `false` if not running or paused | Deletes the task. |
| `state()` | `ScriptState` | `notStarted`, `running`, `paused` or `stopped`. |
| `isRunning()`, `isPaused()` | `bool` | Shortcuts for `state()`. |
| `task()` | `TaskHandle_t` | The FreeRTOS handle, for statistics. |

See [Running scripts in the background](#running-scripts-in-the-background).

## Compile errors `script_executable.h`

| Function | Returns | What it does |
|---|---|---|
| `showCompileError()` | | Prints the last error: the message, the line and a caret under the position. |
| `lastCompileError()` | `const CompileError &` | The last error, to show it your own way. |

```cpp
struct CompileError
{
   bool failed;           // false: the last compile succeeded
   int line;              // line in your script, from 1 (0 when unknown)
   int position;          // column, from 1
   char message[160];     // e.g. "Expecting ;"
   char sourceLine[120];  // the text of that line
};
```

## Saving and loading compiled scripts `script_executable.h`

| Function | Inputs | Returns | What it does |
|---|---|---|---|
| `parseScriptToBinary(script, size)` | `const char *script`; `uint32_t *size`: receives the length | `uint8_t *`, or `NULL` on a compile error | Compiles without loading, as one buffer to write to a file. `free()` it. |
| `createExecutableFromBuffer(buf, size)` | a buffer from `parseScriptToBinary()` | `ScriptExecutable` | Loads a saved script. Bind every `external` name it uses first. |
| `createExecutableFromStream(read, ctx)` | `size_t read(void *ctx, uint8_t *buf, size_t len)`, `void *ctx` | `ScriptExecutable` | The same, read from a file a piece at a time. |
| `lastLoadError()` | | `const char *` | Why the last load failed, `""` when it worked. |

See [Saving executables](#saving-executables).

## Binding your C++ functions, variables and structures `binding.h`

Call these **before** compiling (and before loading a saved script).

### `bindFunction()`

```cpp
void bindFunction(char *returnType, char *name, char *parameterTypes, void *function);
```

| | |
|---|---|
| `returnType` | The return type in script terms: `"void"`, `"int"`, `"float"`, `"uint32_t"`, `"CRGB"`... |
| `name` | The name the script calls it by. |
| `parameterTypes` | The parameter types, comma separated: `"int,int,float"`; `"char*,Args"` for a printf-like function; `NULL` for none. They may name the parameters, all or some, as in C: `"int x,int y,float speed"`, `"int ,int h"`, `"char *format,Args"`; the names are dropped (an editor can show them), so both ways bind the same function. |
| `function` | The function's address: `(void *)myFunction`. |

```cpp
bindFunction((char *)"void", (char *)"setPixel", (char *)"int,int,int", (void *)setPixel);
bindFunction((char *)"void", (char *)"setPixel", (char *)"int x,int y,int color", (void *)setPixel);  // the same
```

A parameter can be a structure bound with `bindStruct()`, by value (`"mode"`) or by pointer (`"mode *"`); either way your function receives its address:

```cpp
SCRIPT_STRUCT(mode, { int width; int height; int divx; int divy; })

mode M400x240 = {400, 240, 2, 2};

void setMode(mode *m)
{
   printf("%d x %d\n", m->width, m->height);
}

bindStruct(mode_definition);
bindVariable((char *)"mode", (char *)"M400x240", NULL, (void *)&M400x240);
bindFunction((char *)"void", (char *)"setMode", (char *)"mode", (void *)setMode);
// the script: setMode(M400x240);
```

### `bindVariable()`

```cpp
void bindVariable(char *type, char *name, char *arraySize, void *address);
```

| | |
|---|---|
| `type` | The type in script terms: `"int"`, `"float"`, `"uint8_t"`, `"CRGB"`, a pointer such as `"uint16_t *"`, or a bound structure's name. |
| `name` | The name the script uses. |
| `arraySize` | `NULL` for a single variable, `"[10]"` for an array, `"[]"` when the script's own `external` declaration gives the size. |
| `address` | The variable's address: `(void *)&value`, or `(void *)array` for an array. |

See [Binding an array or a pointer](#binding-an-array-or-a-pointer).

### `replaceExternal()`

```cpp
void replaceExternal(char *name, void *address);
```

Points an already bound name at another function or variable, for the scripts loaded afterwards.

### `bindStruct()`, `SCRIPT_STRUCT()`, `BIND_STRUCT()`

| | What it does |
|---|---|
| `bindStruct(definition)` | A structure definition as text (`"struct key_event { char key; char code; };"`), known to every script compiled afterwards. |
| `SCRIPT_STRUCT(name, { fields })` | Declares the C++ struct `name` and keeps its definition in `name_definition`. At file scope. |
| `BIND_STRUCT(type, field1, ...)` | Binds a struct defined anywhere, a library's header included, from its fields in order (up to 16); `true` once bound, `false` with the reason printed when the layout wouldn't match. |

See [Structures](#structures).

### `scriptHeaderBegin()`, `scriptHeaderEnd()`

```cpp
void scriptHeaderBegin(const char *name);
void scriptHeaderEnd();
```

What is bound between the two calls is there only for the scripts that have the line `#include "name"` (or `<name>`): see [Headers](#headers-functions-for-the-scripts-that-ask-for-them). Up to 32 headers; the same name again adds to the same header.

`bool scriptHeaderKnown(const char *name)` says whether the sketch has a header of that name: for a host that puts files into a script itself before the compile (XtOs32's `#include "mine.sc"`), which then leaves the line of such a name to the compiler.

```cpp
scriptHeaderBegin("leds.h");
bindFunction((char *)"void", (char *)"show", NULL, (void *)show);
scriptHeaderEnd();
// the script: #include "leds.h"
```

The network is such a header, `net.h`: `#define USE_SCRIPT_NET` before `#include "script_executable.h"`, or `registerNetworkHeader()` (`script_net.h`), gives it to the sketch; `registerNetworkBuiltins()` gives the network to every script instead. See [Switching the network on](#switching-the-network-on).

## Runtime errors `runtime_functions.h`

```cpp
struct runtime_error_struct
{
   bool error;        // true after such a stop
   char array[32];    // the array's name in the script
   uint32_t size;     // its number of elements
   int32_t index;     // the index that was out of range
};

extern void (*onScriptRuntimeError)(const runtime_error_struct *error);
```

Set `onScriptRuntimeError` to report a `safe_mode` stop your way. See [Safe mode and arrays](#safe-mode-and-arrays).

## The script scheduler `script_scheduler.h`

**esp32 only.** One global object, `scriptScheduler`, holds up to 8 named scripts, each on its own task.

| Method | Returns | What it does |
|---|---|---|
| `add(name, source)` | `bool`, `false` on a compile error | Compiles `source` under `name` (up to 23 characters), replacing a script of that name. |
| `run(name, function, stackSize, priority, core)` | `bool` | Runs `function` (default `"main"`) on a new task. |
| `execute(name, function)` | `bool` | Runs it on the calling task and waits. |
| `pause(name)`, `restart(name)`, `kill(name)` | `bool` | As on `ScriptExecutable`. |
| `remove(name)` | `bool` | Kills it, frees it, forgets the name. |
| `killAll()`, `removeAll()` | | The same for every script. |
| `count()` | `int` | Number of scripts. |
| `info(index or name, &info)` | `bool` | Fills a `ScriptInfo`. |
| `find(name)` | `ScriptExecutable *`, or `NULL` | The script itself. |
| `sample()`, `coreLoad(core)` | | Measures CPU use; a core's load in %. |
| `list()` | | Prints the table of every script and the core loads. |

```cpp
struct ScriptInfo
{
   char name[24];
   char function[24];     // what run() started
   ScriptState state;
   float cpuPercent;      // % of one core since the previous sample, -1 unknown
   uint32_t stackFree;    // bytes of its stack never used
   uint32_t codeSize;     // bytes of machine code
   uint32_t dataSize;     // bytes of globals
   int core;              // core it is pinned to, -1 if none
   UBaseType_t priority;
};
```

## Built into every script

| Name | Signature | What it does |
|---|---|---|
| `printf` | `void printf(char *format, ...)` | Prints like C's `printf`: `%d`, `%i`, `%u`, `%x`, `%o`, `%c`, `%s`, `%p`, `%%`, floats with `%f`, `%e`, `%g`, widths and precisions. |
| `printfln` | `void printfln(char *format, ...)` | The same, followed by a new line. |
| `alloc` | `uint32_t alloc(int bytes)` | Allocates `bytes` bytes, returns the address, 0 if there isn't enough memory. |
| `free` | `void free(uint32_t address)` | Frees memory from `alloc()`. |
| `writeInt` | `void writeInt(uint32_t address, int offset, int value)` | Writes a 32-bit `value` at `address + offset` (bytes, a multiple of 4). |
| `readInt` | `int readInt(uint32_t address, int offset)` | Reads the 32-bit value at `address + offset`. |
| `_handle_` | `uint32_t` | The address of the script's own executable, to hand to the sketch (`pinInterrupt(_handle_, "f", 23)`). |
| `true`, `false` | | `1` and `0`. |
| `safe_mode` | keyword | Turns on index checks, see [Safe mode and arrays](#safe-mode-and-arrays). |
| `json path as type name;` | declaration | A global variable the sketch's JSON fills, see [Filling variables from JSON](#filling-variables-from-json). |
