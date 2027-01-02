# ⚡ ESPLiveScript 2: changes

What changed, newest first. The [README](README.md) is the guide to writing scripts and linking them to a sketch, and [docs/details.md](docs/details.md) documents the library in depth as it is now; this page is what is new and how much it brings.

## Unreleased

### `#include "net.h"`: the network for the scripts that ask for it, switched on with `#define USE_SCRIPT_NET`

- **One line in the sketch**, `#define USE_SCRIPT_NET` before `#include "script_executable.h"`, as `USE_SCRIPT_UI` for the widgets: it links the network in (about 320 KB on an esp32) and offers it to scripts. Without it, none of the network is in the application.
- **One line in the script**, `#include "net.h"` (or `<net.h>`): the script has `netConnect()` and the others. A script without the line does not have them: a call is an error that says "it is in "net.h": add the line #include "net.h"", and the script may give the names to functions of its own.
- **A script with `#include "net.h"` in a sketch without the `#define` does not compile**: "the network is not in this program; its sketch needs the line #define USE_SCRIPT_NET before its #include".
- **`registerNetworkBuiltins()` is unchanged**: the network for every script, without a line in the script (XtOs32, SolarOS's LiveScript). The line is accepted there and changes nothing, so one script compiles in both kinds of host. `registerNetworkHeader()` is what the `#define` calls, for a host that builds the library's sources itself.
- **Headers of a sketch's own**: what is bound between `scriptHeaderBegin("leds.h")` and `scriptHeaderEnd()` (`binding.h`) is there for the scripts with `#include "leds.h"` only. No file is read: a header is a name for a group of linked functions and variables. `#include` was an error before; it still is for a name the sketch does not have, and the message lists the ones it has.
- **The three network examples** ([NetHttpPing](examples/NetHttpPing), [NetTelnetChat](examples/NetTelnetChat), [NetUdp](examples/NetUdp)) use the two lines. NetTelnetChat's script did not compile since it was written: a parameter was named `from`, a reserved word; it is `sender` now.
- **Tests**: a host test (headers, the network's, the messages, `registerNetworkBuiltins()` after `registerNetworkHeader()`); [NetHeader](test/qemu_full/NetHeader), a sketch for the emulated esp32 with `#define USE_SCRIPT_NET`; `test/qemu_full/run.sh` also fails when a sketch with the `#define` has no TLS in its application.
- **Documented** in [Switching the network on](docs/details.md#switching-the-network-on) and [Headers](docs/details.md#headers-functions-for-the-scripts-that-ask-for-them).

### The network is linked only into the sketches that use it: 320 KB less in the others

- **Every sketch carried lwIP's sockets, TLS and ping since 16 December**, used or not: 892 KB for [RainbowCompare](examples/RainbowCompare) on an esp32 where 571 KB do. The library closes a script's sockets when `main()` returns, when the script is killed and when it is freed, and it called `scriptNetCloseAll()` and `scriptNetFree()` directly for that, which was enough for the linker to keep the whole network. It now goes through two pointers, `scriptNetCloseAllHook` and `scriptNetFreeHook` (`script_net.h`), set when a script asks for its first socket. Nothing changes for a sketch that calls `registerNetworkBuiltins()`, nor for a host that calls the two functions itself.
- **It also cost 1 to 2.6 % of speed where a sketch calls FastLED per pixel**, script and native code alike: in the larger application `hsv()` was more than 512 KB from `hsv2rgb_rainbow()`, out of a direct call's reach, and the linker made it a load and an indirect call, 3 cycles more a pixel. Found by running the examples of [the Performance section](docs/details.md#performance) on an esp32 and looking for the commit from which they were slower; with the change they give the document's figures again (rainbow 7.08 ms, Mandelbrot 39.1 ms and 27.1 ms, balls 7.50 ms); the `ffloat` balls take 6.44 ms where the document says 6.89 ms, from the compiler's work since November.
- **Tests**: `test/qemu_full/run.sh` fails when a sketch that does not include `script_net.h` has TLS in its application (it does fail on the library as it was); [NetCleanup](test/qemu_full/NetCleanup), a new sketch for the emulated esp32 with a network of its own that only counts, checks the sockets closed in the three cases, and that the two pointers are empty before a first socket.
- **Documented** in [what a sketch carries](docs/details.md#what-a-sketch-carries), with the library's size as it is now: 275 KB of flash and 24 KB of RAM (170 KB and 10 KB in November).

### A float stored before a call is no longer lost; loops and array elements cost less

- **A float variable kept in the function's frame and stored right before a call without arguments was lost**: in `float dt = ms * 0.001; int k = readKey(); ... move(dt);` the optimizer took the store for a register saved across the call whose restore had gone, and removed it with the computation; `dt` was then whatever the frame held, 0 most of the time. It needs a function with more variables than registers, which is how a game's main loop found it (everything timed stood still). On both processors, in every version with the optimizer's call saves. A save is now removed only when nothing reads its slot before it is written again, followed along every path from the save.
- **A sketch on an ESP32-S3 could stop at start with "CORRUPT HEAP"**: when a script's code and its globals fell in the same 64 KB block of memory, the places tried for the globals were freed with `free()` though they come from `allocScriptData()`, whose address is a few bytes into its block. Since the aligned globals of 28 December; only on the ESP32-S3. They are freed with `freeScriptData()` now.
- **`a[i] = f(a[i])` works out the element's address once**, and a sum or a difference worked out twice in a straight run of lines is worked out once (`shareRepeatedValues()`).
- **A `while` loop jumps once a turn, not twice**: its test is copied to the end of the loop, as a `for` already had it (`rotateWhileLoops()`), when the test is short.
- **An index scaled after a loop** folds into one instruction where the function's liveness, not only the lines after, says the index is no longer needed.
- **RISC-V: no loop counter of its own** (a hardware loop has none there: the compare and branch the loop already has is shorter), and **a function that returns its first parameter after a call** (`int f(int a, int b) { b = g(1); return a; }`) returned the call's result: found by the random programs.
- **Speed**, instructions counted on the emulated ESP32-S3 (`test/bench`): matrix product of floats -27 %, quicksort -11 %, spectral -4 %, n-queens, text and idct -2.5 to -3.5 %, none of the 21 slower; against C++ `-O2` the mean goes from 1.42 to 1.38 times. On a board, the best of several runs, the same sums: pixel loops -11 % on the S3 and -19 % on the S31, a sort -6 % and -7 %, the matrix product -23 % and -22 %, a plain `while` -7 % and -27 %. A large script compiles in the same time (+2 %).
- Tests: `float_store_before_call`, `returned_parameter_across_call` and `returned_parameter_across_loop_call` in `test/fuzz/regressions` (each fails with the compiler before); the 96 saved programs and 400 random ones give the same numbers as in C on both processors; `test/bench/baseline.json` is the new counts.

### Macros with parameters, #if and #ifdef, sizeof

More of the C one already has compiles as it is.

- **Macros with parameters**: `#define MAX(a, b) ((a) > (b) ? (a) : (b))`, on several lines with `\`, using one another, with `#x`, `a##b` and `...`. An error in a macro's text is shown at its call.
- **`#if`, `#ifdef`, `#ifndef`, `#elif`, `#else`, `#endif`, `#undef`, `#error`**. The lines left out are not read; the line numbers do not move. In shaders and vector functions too.
- **`sizeof`** of a type, a variable, an array, an element, a member: a number, wherever a number can be (`int n = sizeof(a) / sizeof(a[0]);`, `uint8_t copy[sizeof(a)];`).
- **A `#define` given again** replaces the first, as in C (the first stayed). An unknown `#` line is an error that says so.
- **Two faults on wrong scripts**: a text (`"...`) or a `#define` that the end of the script cuts made the compiler read past the script; an unknown name in an array's index inside a call could show its error from memory already freed.
- The reference: [docs/details.md](docs/details.md#define-if-and-the-other--lines). All of it is in `src/preprocessor.cpp`, called by the tokenizer as it reads: no second copy of the script in memory. The 219 example and test scripts that compile here give the same code, byte for byte.
- On an ESP32-S3 board, through XtOs32: the macros of the README and a shader that uses some run; GT 32 (63 KB of code) compiles to the same code in the same time (20.4 s, 21.8 s before).
- Tests: `preprocessor` and `sizeof_values` in `test/fuzz/regressions`, the same text compiled as C, on both processors; the errors and their places in the test on the computer; and thousands of damaged scripts with the memory checked.

### RISC-V: the ESP32-S31

The compiler also makes RISC-V machine code, on the chips with a floating point unit. It runs on the ESP32-S31 (two cores at 320 MHz), with ESP-IDF v6.1; the ESP32-P4 has the same instructions but was not tried. The language, the optimizer, the errors and the functions of the sketch are the same: the last step, which encoded Xtensa instructions, now has a second version that turns them into RISC-V ones, function by function (`src/asm_riscv.cpp`).

- **Vector functions and shaders too**: the S31's own vector instructions stand for the S3's, one for one (`src/asm_pie_riscv.h`, written by `tools/pie/gen_pie_riscv.py` from Espressif's assembler). The vector and shader test programs give the same numbers as in C, on the chip.
- **Speed**, the S31 at 320 MHz against the S3 at 240, the same scripts on two boards of 800 x 480: `fib(40)` in 14.0 s against 19.2, a picture of the ball shader (400 x 240) in 16.4 ms against 19.6, a Fourier transform of 256 numbers in 43 µs.
- **A function's early return costs nothing**: `if (n < 2) return n;` at the start of a function that calls others saves no register (`fib(40)`: 21.5 s before that).
- **Code in the PSRAM**: with `setScriptCodeMemory(SCRIPT_CODE_AUTO)` a script too large for the internal memory runs from the PSRAM there too (a 3D game of 80 KB of code: 26 pictures a second).
- **Tests**: `test/fuzz/fuzz.py --riscv` runs the saved programs and random ones as RISC-V code on QEMU: the 91 saved ones and 600 random ones give the same numbers as in C. The Xtensa code of the 219 example and test scripts that compile here is unchanged, byte for byte.
- **Not done**: the loops the compiler vectorizes by itself stay plain on the S31. The memory protection must be off there (`CONFIG_ESP_SYSTEM_MEMPROT=n`): the code is written in the memory it runs from. The RISC-V chips without a floating point unit (C3, C6, H2) are refused when the library is built.

### `x ^ n` with a variable, pointers after the sixth argument, ffloats in printfln()

- **`x ^ n` with n computed by the script** gives the power; nothing was computed and the result was `x`, without a message. Ints, floats and `ffloat`s, by squarings, in a short routine added only to the scripts that need it. A negative power is `1 / x^-n` (between ints: 0, except for 1 and -1). A power with a fraction (`x ^ 0.5`, which gave 1, or `x ^ y` with a `float` y) no longer compiles: the message says to put it in an int. `x ^ 2` and the other written powers compile to the same code. The sketch Driftwing had an `x ^ y` meant as an exclusive or: it is written `(x | y) - (x & y)` now.
- **A pointer parameter after the sixth argument** was read with the load of what it points to: an `s_int *` or a `uint8_t *` lost its upper bytes, and the function crashed.
- **`printfln("%f", x)` prints an `ffloat`** (it printed 0): in the `...` of a function it goes as the float it stands for.
- **A cast ends the `ffloat` computation around it**: `printfln("%f", (float)(x))` printed 0 and `printfln("%d", (int)(x))` the bits of x. `HALFW + (int)(x * 230 / z)` is now an addition of ints: the same values, less code, and right above 32767 too.
- **`printfln()` with a float among its values** no longer loses the value after a division of `ffloat`s: `printfln("%f %d %f", x / y, k, r)` printed 0 for r.
- Tests: `power_of_variable`, `pointers_past_the_sixth`, `ffloat_printed` and `float_varargs_ordered` in `test/fuzz/regressions` (each fails with the compiler before). Of the 216 example and test scripts that compile here, only those with such casts or powers changed.

### The vector examples are written with vector functions only

[PieVectors](examples/PieVectors) and [PieFFT](examples/PieFFT) no longer carry the same computations as assembly functions: each is a vector function next to a plain loop. On an ESP32-S3: sums, products and the largest of 1024 numbers in 5 to 6 µs against 36 to 111 µs; the Fourier transform of 256 numbers in 59 µs against about 1 ms. The assembly versions stay as tests (`test/qemu_s3/programs/pie_asm.sc`, `fft_pie.sc`), and the README's section on the vector instructions shows vector functions and shaders; assembly is in [docs/details.md](docs/details.md#vector-instructions-in-assembly).

### vffloat: numbers with a point in the vector instructions; a speed table

- **`vffloat`**: 8 numbers with a point in a vector function, written like floats (`result = v * v * 0.5 - v * 0.25 + 2;`); the compiler does the scaling. 16 bits each, 256 for 1: -128 to 127.996 in steps of 1/256. A `vffloat` parameter is 8 numbers of an `s_int` array holding 256 times each value; an `ffloat` parameter or variable is the script's own, put in the 8 numbers when it meets them; whole numbers are converted; `vector ffloat name(...)` returns one. The reference: [docs/details.md](docs/details.md#numbers-with-a-point-vffloat).
- **[PieFfloat](examples/PieFfloat)**: a curve, a fade and the highest of 1024 numbers with `vffloat`, next to plain loops on `ffloat` arrays. On an ESP32-S3: 9, 8 and 6 µs against 87, 112 and 31 µs; the results differ by 0.007 at most.
- **[PieSpeed](examples/PieSpeed)**: how much faster the vector instructions are. Seven computations on 1024 numbers, each as a plain loop and as a vector function, in a table. On an ESP32-S3: a saturated sum 158 -> 5 µs, a product 68 -> 5, brightness kept between 0 and 255 185 -> 5, a blend 207 -> 8, a distance 297 -> 7, the largest 34 -> 5, a count 29 -> 7: 4 to 41 times faster, the same results.
- **`ffloat r = f(&b[2]);` reads the right place.** A pointer given to a function whose result goes to an `ffloat` was converted as an int going to an `ffloat` (shifted by 16 bits): the function read 65536 times too far, a crash. An address is now an int whatever the expression the call is in. The 144 example scripts compile to the same bytes; `test/fuzz/regressions/ffloat_pointer_argument` keeps it.
- Tests: `test/qemu_s3/programs/vector_ffloat` (each operation with a point against C); the test on the computer has the new cases and errors.

The scripts of the two examples were run on an ESP32-S3 board through XtOs32, which has the same compiler; the sketches themselves were only built.

### Vector functions: the ESP32-S3's vector instructions on arrays, written with `vint16` objects

- **`vector void name(vint16 a, vint16 b, int k) { ... }`**: a function for 8 numbers, what a vector register holds. Each `vint16` parameter is 8 numbers of an `s_int` array, giving it a value writes them, and the compiler writes the PIE instructions. It is called as it is declared, `name(x, y, 3)`, for 8 numbers; **`vloop(count, name, x, y, 3)`** runs it over `count` numbers with the loop inside the vector code. The operations are the shaders' (`+ - * >> << & | ~`, comparisons, `sel`, `vmin`, `vmax`, `clamp`, `vabs`), with what arrays need: `static vint16` (a value kept from 8 numbers to the next) and `hmax()`, `hmin()`, `hsum()` in the `return` of a `vector int`; `lanes()` (8 different ints); `swap(v, n)`; `complex(re, im)`, `cmul()` and `cmulc()` (the chip's product of complex numbers). Translated in `src/shader.cpp`, with the shaders; the errors are reported at the function's own lines. The reference: [docs/details.md](docs/details.md#vector-functions-arrays-8-numbers-at-a-time).
- **A script's global arrays of 16 bytes or more start on a multiple of 16 bytes** (the globals' block too), where the 128-bit loads and stores need them: a vector function, or an assembly one, works on a script's arrays as they are. A call from another address, or for a count that is not a multiple of 8, gives the same numbers through buffers. Existing scripts compile to the same instructions (144 example scripts: the same bytes with the placement switched off, the same sizes with it on); only the places of their data change, a few bytes further apart.
- **On an ESP32-S3** (1024 numbers): a saturated sum, a product, the largest of an array, 5 µs each as vector functions, 4 to 5 µs in assembly, 30 to 110 µs as plain loops. The sum with a loop of the script around 8-number calls: 80 µs. A Fourier transform of 256 numbers: 59 µs with vector functions (65 `vloop`s started by the script), 18 µs as one assembly function, about 1 ms in plain script. The same results each time. [PieVectors](examples/PieVectors) and [PieFFT](examples/PieFFT) now show the three ways side by side.
- Found on the way, not corrected: a script function crashes when one of its pointer parameters comes after its sixth argument (ints there are fine; corrected since). The functions written for a vector function keep their arrays first, and a `vint16` parameter must be among the first 6.
- Tests: `test/qemu_s3/programs/vector_ops` (every operation against C, arrays on multiples of 16 bytes and elsewhere, any count, nothing written around) and `fft_vector` (the transform against a C version of its arithmetic); a test on the computer for the errors and their lines.

The scripts of the two examples were run on an ESP32-S3 board through XtOs32, which has the same compiler; the sketches themselves were only built.

### The ESP32-S3's Fourier transform instructions, and three examples of its vector instructions

- **The assembler knows PIE's 13 instructions for the Fourier transform**: `ee.cmul.s16` (the product of complex numbers) and its two forms with a load or a store, `ee.fft.r2bf.s16` and `.st.incp`, `ee.fft.cmul.s16.ld.xp` and `.st.xp`, the four `ee.fft.ams.s16...`, `ee.fft.vst.r32.decp` and `ee.bitrev`. Eight of them are 4 bytes and have up to 8 operands, which the table of PIE instructions did not allow: `tools/pie/gen_pie.py` now reads each instruction's size from GNU as, finds which pairs of operands cannot be the same register, and writes the operands in one list for all (`src/asm_pie.h`). 71 instructions, 2,840 random operand sets encoded as GNU as does; the test on the computer compares 568 lines, 72 of them of 4 bytes.
- **[PieFFT](examples/PieFFT)**: a Fourier transform of 256 numbers of 16 bits as an `__ASM__` function, 4 complex numbers at a time, every stage in vector instructions. On an ESP32-S3: 18 to 21 µs, the same 512 values as the same transform in plain script (1 to 2 ms). `test/qemu_s3/programs/fft_pie` runs it on QEMU's ESP32-S3 against a C version of its arithmetic (`make_fft.py` writes both), and that C version is within 8 of the exact transform divided by N.
- **[PieVectors](examples/PieVectors)**: a saturated sum, a product and the largest of an array in PIE instructions, each against plain script (4 to 5 µs against 30 to 110 for 1024 numbers); `test/qemu_s3/programs/pie_asm` runs them on QEMU.
- **[ShaderArt](examples/ShaderArt)**: a shader (`vint16`) whose picture is printed as characters, for an ESP32-S3 without a screen.

The three scripts were run on an ESP32-S3 board through XtOs32, which has the same compiler; the sketches themselves were only built (QEMU's ESP32-S3 stops in the loader's look at the heap before any script runs).

### The README is a guide, with its sketches as examples

The README is rewritten for someone who wants to write a program: eight steps, each a complete sketch with its output (a first script, a mistake and its message, a function called with values, a variable linked, a function linked, a whole program whose rule is in the script, a script running by itself, the language by example), then what differs from C, short introductions to the rest, the examples in learning order and a short reference. The eight sketches are in [examples/Guide](examples/Guide), each run on Espressif's QEMU ESP32 before its output was written down. The page that was the README, with every feature in depth, the measurements, the vector code and the API reference, is [docs/details.md](docs/details.md), unchanged but for its links.

### `^` gives the right power

Found while the guide's examples were run. `x ^ n` (n a whole number written in the script) was wrong in two cases:

- **A whole number to a power above 2**: `3^3` gave 81, `2^10` gave 41472, `b^4` with b = 3 gave 243 (on an ESP32-S3; other values elsewhere). The compiler copied x to the register `a10` and multiplied x by it n - 1 times. Two faults in that: `a10` can hold a variable or a value still waited for, and the optimizer takes a value copied out of its register for one that has left it, so x went into the multiplications without its value. The same in `ffloat`.
- **A whole number to any power in a `float` expression** (`float f = n ^ 2;`): the conversion of `n` to a float was removed (the code that removes the unused conversion of the power's right operand blanked "the line before", which was that one), and a register never loaded was multiplied.

Now the partial products go in the register under x's, which is free (a right operand would be computed there) and above the function's register variables; x is never copied; and the right operand's conversion is not written in the first place. `x^0` is 1 and `x^1` is x (they were x squared). A square, and a `float` to any power, compile to the same code as before.

Tests: a new one on the computer (`b^3`, `b^4`, `2^10`, `b^2`, `b^1`, `b^0` and a power deep in an expression: it fails with the compiler before), and on Espressif's QEMU ESP32 the same with floats, `ffloat` and powers as arguments. Not changed: a power that is a variable (`x ^ y`) still compiles to nothing, the result being x (Driftwing's `makeDither()` has one, meant as a xor); and `^` has the priority of `*`, read from the left (`2 * x^3` is `(2 * x)^3`).

### A large script compiles a third faster on the ESP32

Four places found by sampling the compile of a 5,500-line script (the NES emulator) on an ESP32-S3, where the compiler's memory is the PSRAM. The machine code is the same, byte for byte (223 scripts compared, and the corpus of `test/corpus/compare.py`); on the board that script compiles in 30 s instead of 43.

- **Numbers are read without reading the rest of the script.** To tell `12` from `1.2` the tokenizer looked for a `.` from the number to the end of the whole text, then checked where it had found one: each number of a script with few decimal points read thousands of characters. It now looks at the number's own characters. This was a seventh of the compile.
- **The assembler's long branches are added in one move.** A branch too far for its instruction becomes a short branch round a jump: two lines more, each of which moved every line after it. A pass's lines are now added together (`Text::addPairsAfter()`).
- **The registers a function leaves unused are found in one reading of its lines**, not one reading for each of the five registers.
- **Moving a constant load out of a loop** worked out what the loop writes for every loop of a function; it now does so only for a loop that has such a load, and counts the writes last.

### Large functions compile faster, and the other tasks run meanwhile

- **A script with a very long function compiles faster.** For each line of a function the optimizer looked at all the lines after it, to find whether a loop ended there: a hundred million steps for the 5,000-line NES emulator, whose processor is one function. It now finds them all in one pass. The machine code is the same, byte for byte (131 scripts compared).
- **`setCompileIdle(f)`**: `f` is called often during a compile, even while the percentage stays where it is, so that a host can let its other tasks run.

### Applications: the caret of a text box moves

- **In `uiTextBox()` and in `uiInput()`'s line the caret goes where one wants it**: the left and right arrows, Home and End, or a finger put between two letters, then slid. A character goes in where the caret is; backspace takes out the one before it, Delete the one after. Between two letters it is a thin line, a little taller than they are; at the end of the text the applications look as they did, pixel for pixel. A text longer than its box shows what is around the caret, not always its end. The host's `key()` gives 132, 133 and 134 for Home, End and Delete (`SCRIPT_UI_KEY_HOME`...); one that does not give them loses nothing else.

### Applications: icons, a button's menu, text and pictures in a canvas, keys to tap in `uiInput()`

- **`uiIcon(x, y, w, h, "home")`** is a button that shows an icon in place of a text. Thirteen come with the toolkit (`src/script_ui_icons.h`, 16 x 12 dots each): `back`, `forward`, `up`, `down`, `home`, `close`, `menu`, `keyboard`, `reload`, `search`, `ok`, `plus`, `minus`. Each dot is a pixel, two on a large button; the icon is greyed with its button, and follows its colours in the three looks. In all the rest it is a button: `uiOnPress()`, `uiKey()`, and `icon.text = "close";` shows another icon.
- **Each icon is drawn a second time, larger**: 20 x 15 dots, used on a button of 32 x 24 pixels or more (a bar of icons a fifth larger than the first ones, easier under a finger), between the 16 x 12 drawing and that drawing doubled (44 x 36 or more). `tools/make_ui_icons.py` draws them and prints their rows.
- **`uiPopup(widget, "Small|Normal|Large", current)`** opens a list under a widget, which makes a menu of any button or icon: it returns the option chosen (from 0), or -1 when the list is closed without a choice; `current` is shown as the one in use.
- **A line of that list can have a list of its own**: an option whose text ends with `>` (`"Font size >|Again"`) is drawn with an arrow at its right; once it is chosen (Enter, a touch, or the right arrow) the list stays on the screen and **`uiPopupBeside(line, "Small|Normal|Large", current)`** opens the second one beside that line. It returns the option chosen, or -1 when it is closed (Escape, the left arrow, a touch elsewhere), after which `uiPopup()` shows the first list again. A second list that has no room at the right opens at the left.
- **`uiKeys(0)`** leaves the keyboard to the application: `uiUpdate()` no longer reads it, so a script that scrolls with the arrows or takes what is typed itself reads every key. Windows and lists that are open still read it.

- **`uiDrawText(canvas, x, y, text)`** writes a line of text in a canvas's picture, in the pen's colour and at the pen's size (1: the 5x7 font as it is, a character every 6 pixels). The text is UTF-8: the accented letters of Latin-1 are drawn, small ones with their accent above them (or the cedilla below), capitals bare. It returns the x after the text. An application can now show a page of text of its own, as many lines as fit, coloured word by word.
- **`uiDrawPixels(canvas, x, y, pixels, w, h)`** copies a picture of RGB565 pixels (what a host's picture loader gives) into the canvas's, clipped to it.
- **`uiInput()` has keys to tap** on a screen that is touched and 480 pixels wide or more: four rows of ten (digits, letters, `-` `.` `/` `:`), then Shift (one capital, or a sign: `!@#$%^&*()`, `_`, `,`, `?`, `;`), `=`, `&`, Space and Del. A board without a keyboard can answer it. The text it returns may be 255 characters long (it was 95), and only the field is drawn again when the caret blinks.
- **A widget whose key is Enter** (`uiKey(widget, 10)`) is pressed by either code of that key (10 or 13).

### The network: a connection made while the script goes on

- **`netConnectBegin(host, port, tls)`** starts a connection (`tls` 1: TLS, the server checked as `netConnectTLS()` does) and returns its number at once; **`netConnectStep(connection, timeoutMs)`** waits for it up to `timeoutMs` and says where it is: 1 made, 0 not yet, -1 it failed (the socket is closed). A TLS connection takes seconds on these chips, most of them the handshake's own computing: between two steps the script draws, turns a mark, reads a key. `netClose()` gives up a connection that is not made yet. Measured on an ESP32-S3 (XtOs32, a 5" screen): a script's turning mark moves 10 times a second during a handshake of 2.3 s, where it stood still.
- On the ESP32 a task of its own makes the connection (8 KB of stack while it lasts, `SCRIPT_NET_CONNECT_STACK`; in the PSRAM where ESP-IDF lets a task have its stack there, 5.4 on, so that it takes no internal RAM), at the script's priority and on its core. One such task at a time: a connection asked for while another is still being made (one given up with `netClose()`, which goes on to its end) starts when that one is done, so that two handshakes never share the memory. A `ScriptNetPort` of a host has three optional members for it (`connectBegin`, `connectStep`, `connectDrop`); without them `netConnectBegin()` makes the whole connection at once and `netConnectStep()` answers 1.

### Applications: corrections from SolarOS's LiveScript

From the patch SolarOS's LiveScript 0.12.0 applied to the compiler (its maintainer's, `patches/compiler/01-widget-runtime-corrections.patch`), now here so that every host has them:

- **A widget's function is found once**, when `uiOnPress()` names it, not at each press: `findScriptFunction()` and `callResolvedScriptFunction()` (asm_execute.h), which `callFunction()` now uses too. The function is one that takes the widget, `void f(int widget)`: another of the same name is not called.
- **A cancelled touch presses nothing.** A port's `pointer()` may return `SCRIPT_UI_POINTER_CANCELLED` (-1) when the host takes the touch away (the application loses the screen); it should give the position when the finger lifts as well as while it is down. A button, a list's line, a message's button are pressed only by a finger really lifted on them; a picture's function is called with `uiPointerDown()` -1, and a shape being placed is dropped. A port that returns 1 and 0 only behaves as before.
- **`uiCanvasLoad()` checks the whole file** (its size, each run, the total) before it changes the picture: a damaged file leaves the picture as it was.

### Faster compiles, less memory (the same code)

A review of the compiler for speed and memory, nothing else: every script compiles to the same bytes as before (392 scripts compared, test/corpus/compare.py and the 99 examples of XtOs32; a binary compiled on the board is the computer's, byte for byte), and nothing a host or a script sees has changed.

- **Speed.** On a MaTouch 5" (ESP32-S3, PSRAM), `check` of GT 32 (63 KB of code): 26.8 s -> 19.9 s; of scripts of 8 to 16 KB of code: 2.7-3.8 s -> 2.1-3.0 s. On a computer, a 128 KB script (105 KB of code): 244 ms -> 144 ms. What changed:
  - `removeUnreadWrites()` counts each register's readers once, where every written register cost a scan of the whole function; with `foldCopies()` it reads the function's decoded lines (IRCache) and copies a line only where its text is needed.
  - `preserveAcrossCalls()` works on one function at a time, the rest of the program parked (`vect::park()`, as `allocateLoopRegisters()` does): a save or a restore put round a call moved every line of the program after it.
  - `string_format()`, which writes nearly every line of assembly, formatted each text twice (once for its length): once now, into a buffer on the stack.
  - `SplitResult` cuts a line at a one-character delimiter without a call for each character; `optimize()`'s first pass reads the operands in place (`TwoWords`) instead of copying and cutting every line on each of its eight sweeps.
  - A function's flow (`buildFlow()`) is one block instead of four, its labels a short list while they are few; `tidyFunction()` keeps the flow it built when its first look changed nothing; `promoteFunction()` looks for a branch's target among the labels, not among every line before it.
  - The label indexes (`NameIndex`) of `buildFlow()` and `relaxBranches()` borrow the names from the lines instead of copying each one; `relaxBranches()` reads each line once for its offset and its label.
  - The parser: a word is compared with the `#define`s only when one starts with its first character, and with a keyword only when it starts the same; `findCandidate()` compared a called function's name by looking for it anywhere in every known name (`strstr`), and was called twice; `findFunction()` and `findVariable()` read each name once.
  - The assembler: no allocation for the "line as written" kept for an error message, plain copies where a `%s` was formatted, a loop head found by halves in a sorted list (no memory more), a branch form looked for only in lines that start with `b`.
- **Memory.** The peak of a compile, as the PSRAM-less budget test counts it (test/host `make run-large`): 260612 -> 208244 bytes of the 262144 allowed. A 128 KB script on a computer: 2.30 -> 1.73 MB, 519 000 -> 443 000 allocations.
  - The assembled lines (`parsedLines`) come in blocks of 64 as the text is assembled and freed, instead of one array reserved while all the text was still there: the two were whole in memory together, and that was the peak.
  - An assembled line is 20 bytes instead of 24 (32 on a computer): the function that works out a jump's offset is kept as its number in a list of nine, not as a pointer.
- **Found on the way, fixed:** a script that divides floats gets the `___div` routine (117 bytes of code) at its end; the flag that asks for it was never put back, so every script compiled after it in the same program (on a board: until its next restart) carried the routine too, used or not. A first compile is unchanged; a later one is now the same as a first. Test: "the float division routine is one script's, not the next one's" (a script that divides, and one that divides and fails to compile, before a plain one).
- **Checked with:** test/host (111 tests, the scripts' suite, the large script's budget, AddressSanitizer, the -Os build), the 84 regression programs and 48 random ones under QEMU (test/fuzz), the vectorized programs on QEMU's ESP32-S3 (test/qemu_s3), and on the board through XtOs32.

### Fixed

- **Tasks and the network on a host (from solaros-livescript 0.11.0's patches, by its maintainer):** `startTask()` fails (-1, with a message) instead of using the ordinary heap when the host's shared memory for the task table is exhausted; `lock(n)` calls the host's wait hook first, so a stop request reaches a task waiting there; when `main()` ends, its locks are given back before waiting for the tasks, so a task blocked on one of them can end. `ScriptNetPort` has an optional `lockSlots()` / `unlockSlots()` pair for hosts whose heap cannot hold an atomic lock (used instead of the spin lock), the socket table is created with `new (std::nothrow)`, and a slot is given back under the same lock that took it.

### Added

- **Applications: pictures the host decodes (a JPEG at the size chosen), and their memory given back.** The port gains an optional `loadImage(name, fitW, fitH, &w, &h)`: for a file whose name does not end in `.bmp`, `uiImage(x, y, w, h, "photo.jpg")` asks the host for its pixels (RGB565, `malloc()`ed, no larger than the image when the host can make them so) and fits them as it does a BMP: whole, the proportions kept, centred on the `backColor`; `image.text = "other.jpg"` shows another file. A file the host cannot show (NULL: it says why) leaves the image empty. A `.bmp` is still read by the toolkit itself, and a port without `loadImage()` behaves as before. `scriptUiRelease()`, for the host once a script has ended, frees the images' and the canvases' pixels (768 KB for an image of 800 x 480), which stayed until the next `uiBegin()`. XtOs32 fills `loadImage()` with the JPEG decoder of the ESP32-S3's ROM. Tests: the behaviour test on a fake screen has a host decoder (a 4 x 2 picture in an 8 x 8 image, a file refused, a `.bmp` beside it) and the release (twice, then a new application): 110 of 110, clean under AddressSanitizer. The tutorial's step 10 has a paragraph on it.
- **Applications: a compact look.** `uiTheme(2)`: the classic look with its texts at size 1 (the 5x7 font as it is) and a thinner title bar, menu bar, row of side buttons, dropdown lists and message windows, for 480 x 320 screens; it shares the classic colour scheme. `uiRowHeight()` gives a comfortable height for a button or a line in the look in use (at 480 wide: 18 compact, 36 classic and console), for layouts that fit each look. The classic and console pictures are pixel for pixel unchanged. The tutorial's step 9 shows it; `ui_preview` draws every classic scene in it too (k_ pictures).
- **Applications: pictures from BMP files, and lists.** `uiImage(x, y, w, h, "cover.bmp")` shows a picture read with the port's `loadFile()`: an uncompressed BMP of 1, 4 or 8 bits with a palette, or 16, 24 or 32 bits (bottom-up or top-down, with or without bit masks), scaled to fit the image whole with its proportions kept and centred on its `backColor`; `image.text = "other.bmp"` shows another, and with a function a touch on it calls it (up to 4 images). `uiList(x, y, w, h)` is a list of lines to choose from: `uiListAdd()` (up to 32 lines of 39 characters), `uiListClear()`, `uiListCount()`; its `value` is the line chosen (-1: none; setting it scrolls that line into view) and `uiText()` its text; a touch on a line or Enter calls its function, up and down choose from the keyboard, a finger sliding scrolls it, a bar at its right shows where the lines shown are and a touch on that bar scrolls a page (up to 2 lists); in the classic look its lines are at size 2 when four (or all) of them fit, at size 1 otherwise. Both looks: a white field with the navy selection in the classic look, a lavender bar and an orange tab for the line chosen in the console look. Example: docs/ui/10_gallery.sc (and console/), pictures in docs/ui/pictures; the tutorial's step 10. Tests: a compile case and a behaviour test on a fake screen (three BMP formats decoded, a picture scaled and centred, a list's keys, touch and clear): 109 of 109, clean under AddressSanitizer.
- **Applications: a sound when a widget is pressed, for a host that has one.** The port's optional `feedback(theme)` is called when a button, a checkbox, a menu, a dropdown list, a line of a list or a button of a message is pressed, before its function runs. With it, the console frame's top left block says SOUND ON or SOUND OFF and a touch on it switches the sound (`scriptUiSound()`, `scriptUiSoundOn()`); a port without it keeps the block's code and its pictures are unchanged.
- **Applications: a console look.** `uiTheme(1)` before `uiBegin()`, in the style of the LCARS screens: a black panel with rounded corners in a frame of flat coloured bars (a side bar joined by rounded elbows to segmented top and bottom bars, the title at the top bar's end, coloured blocks with codes down the side bar); pill buttons, peach by default, cream where the keyboard is, darker while pressed; tall, narrow capitals in a font of its own: Antonio (SIL Open Font License) rasterized at four sizes by tools/make_ui_font.py into src/script_ui_font_console.h, each distinct row of a glyph stored once with how many times it repeats (10.9 KB for the four), larger sizes a face shown two or three times as big; a switch for the checkbox, a row of cells and a thin knob for the slider, a line and two upright bars for a text box, flat fields with a square button for dropdown lists, tabs in the top bar for menus with lists of flat rows, a bracket for messages and the line asked for. The classic look is unchanged (its pictures are byte for byte the same). New: `uiSideButton(text)` (a block of the side bar; a row at the bottom in the classic look), `uiTop()`, the `align` property (a console button's label at its bottom right, a label right-aligned). A widget's `x` counts from the left of the room for the widgets, which `uiTop()`, `uiWidth()` and `uiHeight()` give, so a layout computed from them fits both looks. Each look has a colour scheme of nine roles (background, text, button, accent, second, third, alert, quiet, highlight) with defaults: `uiColor(role)` gives a colour of it, `uiSetColor(role, colour)` changes one for the whole application (drawn again), `uiTheme()` puts the defaults back; side buttons take theirs from it in turn (alert, quiet, third, second). The console scripts write no colour of their own but the ones their subject is. docs/ui/console: every example of the tutorial in that look (1_hello.sc to 8_paint.sc, Quit in the side bar, the layout from `uiTop()`) and 9_panel.sc, a home-control panel; the tutorial's step 9 shows them at 800 x 480.
- **Applications: menus, dropdown lists, pictures, a paint application.** `uiMenu("File")` and `uiMenuItem(menu, "Save...")`: a menu bar under the title, each line a widget with its function, its key and its properties. `uiDropdown(x, y, w, h, "Pen|Line|Box")`: a list that opens to choose one option, its number the widget's value. `uiCanvas()`: a picture whose pixels the library keeps (shown again after a menu or a message), drawn with `uiPen(colour, size)` and `uiDraw(canvas, shape, x0, y0, x1, y1)` (line, rectangle, ellipse, the filled ones), `uiPreview()` for a shape being placed, `uiPointerX()`, `uiPointerY()`, `uiPointerDown()` in its function, `uiCanvasClear()`, `uiCanvasSave()` and `uiCanvasLoad()` (runs of one colour: 6 KB for the tutorial's drawing of 101152 pixels). `uiInput(title, label, initial)` asks for a line of text. The port gains three optional functions: `blit()`, `saveFile()`, `loadFile()`. 48 widgets, texts of 95 characters. docs/ui/8_paint.sc and the tutorial's step 8 use all of them.
- **Applications: the look of a classic Windows application, a text box, a message box, a tutorial.** The widgets are drawn as Windows 95's: a grey window, a navy title bar, raised buttons that sink when pressed, a dotted frame where the keyboard is, sunken white fields, a tick in the checkbox, greyed texts engraved; a button with a `backColor` keeps its edges in shades of that colour and its text turns black or white. `uiTextBox()` is a line one types in (a blinking caret, backspace, Enter calls its function); `uiText(widget)` and the `text` property read a widget's text. `uiMessage(title, text, "Yes|No")` opens a window over the application and returns the button pressed. `uiSetFloat(widget, value, decimals)` writes a number with decimals. [docs/ui_tutorial.md](docs/ui_tutorial.md) builds the applications step by step, each a script in docs/ui, with pictures drawn by `ui_preview`.
- **Applications with buttons** (opt in with `registerUiBuiltins()` and a `ScriptUiPort`): `uiBegin()`, `uiButton()`, `uiLabel()`, `uiCheckbox()`, `uiSlider()`, `uiOnPress(widget, f)`, `uiKey()`, `uiSetText()`, `uiSetNumber()`, `uiValue()`, `uiSetValue()`, `uiRun()`, `uiQuit()`, `uiUpdate()`, `uiWidth()`, `uiHeight()`. The widgets are kept and drawn on the host side (src/script_ui.cpp), only what changed, through the sketch's port: fill a rectangle, present, the pointer, a key, wait; the texts in a built-in 5x7 font (Adafruit's, BSD) unless the port has its own. A widget is pressed by a touch released on it, by its key, or with the arrows, Tab, Enter and the space bar. Its action is a function of the script given by name, as for `startTask()`: `addCallbackFunction(name, argument)` tells the parser which argument of a bound function is one (checked: a `void f(int)` of the script; passed as its name), and the host calls it with `callFunction()`. A sketch asks for all this with `#define USE_SCRIPT_UI` before `#include "script_executable.h"` (registered with the built-ins before the first compile, through `scriptEnableOption()`); without it the linker leaves it out: 877731 bytes against 927551 for the same ESP32-S3 sketch (with the console look and its font). **Properties as in Visual Basic** on the `int` that holds a widget: `plus.textColor = 0xFFFFFF;`, `plus.backColor`, `borderColor`, `text`, `value`, `enabled`, `visible`, `x`, `y`, `width`, `height`, read and assigned, on an array element too (`keys[i].backColor = c;`): `addProperty(name, id, setter, getter)` names them and the parser's `rewriteProperty()` turns them into calls, for a variable of type `int` only. Fixed on the way: a member read on a number (`n.text` of an `int`) asserted in the parser instead of *member does not exist*. Tests: 9 parser cases (test/host), and `test/host/ui_preview.cpp` (`make ui_preview`), which draws the widgets into pictures on a computer. README: [Applications with buttons](docs/details.md#applications-with-buttons).
- **The network for scripts** (esp32, opt in with `registerNetworkBuiltins()`): `netConnect()`, `netConnectTLS()` (the certificate checked against ESP-IDF's bundle), `netListen()`, `netAccept()`, `netUdp()`, `netSend()`, `netPrint()`, `netRecv()` and `netSendTo()` with timeouts in ms, `netRemoteIP()`, `netRemotePort()`, `netClose()`, `netPing()`, `netReady()`, `netLocalIP()`, through lwIP's sockets. 8 sockets per script, closed when `main()` returns, at `kill()` and before `free()`. The parser adds the script's `_handle_` to the calls of bound functions named with `addHandleFunction()`, so that a host function knows which script called it (here, to find its sockets). Opt in, because every binding's declaration takes memory during each compile: the large-script test's compile is unchanged. Tests: 3 parser cases (test/host), and `test/board_s3/NetTest` on the MaTouch 5" over Wi-Fi (ping, DNS, HTTP, HTTPS, an expired certificate refused, TCP and UDP to the board itself, timeouts, the ninth socket refused, sockets closed at the end of `main()`): it passes. Examples: NetHttpPing, NetTelnetChat, NetUdp. README: [The network](docs/details.md#the-network-tcp-tls-udp-ping).
- **Tasks started by the script:** `startTask(f, arg)` and `startTaskOn(f, arg, core, priority, stack)` run a function of the script, `void f(int)`, on a FreeRTOS task of its own; `waitTask(t)`, `taskRunning(t)`, `stopTask(t)`, and 8 locks, `lock(n)` / `unlock(n)`, for the globals the tasks share. The function is named, not given as a string, and checked at compile time. At most 8 tasks of a script at once; they all stop when `main()` returns, at `kill()` and before `free()`, and a lock a stopped task held is given back. Each task has its own unwind point, so a `safe_mode` error in a task ends that task only. The parser turns the calls into two built-ins, `__startTaskOn()` and `__taskOp()`, with the script's `_handle_`; two bindings, not seven, because every binding's declaration is in memory during each compile (the large-script test's compile: 372 bytes more). On the MaTouch's ESP32-S3, a loop split between the two cores took 23 ms instead of 35. Tests: 7 parser cases (test/host), and the `ScriptTasks` sketch (test/qemu_full): two tasks on two cores, waiting, stopping, a stopped task's lock, a `safe_mode` error in a task, the ninth task refused, tasks stopped at the end of `main()` and when the script is freed; it passes in QEMU and on the MaTouch 5". README: [Tasks started by the script](docs/details.md#tasks-started-by-the-script).
- **Shaders for CRGB and RGB888 pictures:** `shader CRGB name(vint16 x, int y)` returns `rgb888(colour)` (bytes red, green, blue) or `bgr888(colour)`, into a `CRGB` picture (LEDs: `shade(leds, 128, 96, name)`) or a `uint8_t` one of 3 bytes a pixel (a function of each, found by the picture's type); `shade()` and `shadeRows()` as before, the width in pixels. The vector code stores two values for 8 pixels (red and green, then blue) and `sh_copy888()`, a short `__ASM__` loop, writes the 3 bytes of each pixel: 8 pixels at a time as 6 words when the picture's bytes start on a multiple of 4, one byte at a time otherwise. The rainbow of 128 x 96 LEDs in QEMU: 20 instructions an LED as a shader, 40 as a plain loop on the same tables, 59 with FastLED's `hsv()` for each (with the byte-by-byte copy, the shader took 25.6). A 400x240 plasma on the MaTouch 7", with the byte-by-byte copy: 13.9 ms a frame in RGB888, 11.1 ms in RGB565. Tests: `shader_rgb888` in QEMU (test/qemu_s3: a uint8_t picture and a CRGB one, read as red, green, blue), compared with the C written by `shader_c.py`, which now knows `shader CRGB`; the same program on the board gives the same 9469 values. Every other script compiles to the same code. Guide: [docs/shaders.md](docs/shaders.md#pictures-of-3-bytes-a-pixel-crgb-and-rgb888). Example: [matouch/ShaderRainbow888](examples/matouch/ShaderRainbow888), the rainbow in RGB888, every byte equal to FastLED's `CHSV` on the board, 51.8 ms a frame for 800x480.

### Fixed

- **`CRGB(r, g, b)` with an array read in its values stored them in the wrong places:** `leds[k] = CRGB(rg & 255, (rg >> 8) & 255, bTab[h]);` stored `h` as the red and `2 * h` as the green. Each component leaves the place where its store goes; an array read inside one (`bTab[h]`) left one more, and the stores took the array read's. Now only each component's last is kept. Found by a rainbow test in QEMU; in 2.5.0 too. Test: `crgb_constructor_array_read` (test/fuzz/regressions), equal to C.
- **Two `CRGB` compared with `==` or `!=` compared only their blue** (`leds[1] == CRGB(13, 5, 26)` was true for any red and green): now an error at the comparison, *Two CRGB can't be compared yet: compare their members*. Pointers to CRGB (`p == &leds[1]`) and members (`leds[1].red == 13`) are compared as before. No script of the repository compared two CRGB.
- **A `CRGB`'s `red`, `green` and `blue` (and a `CRGBW`'s `white`) as members:** `leds[i].red = 255;`, `c.green`, `p->blue`, `p[i].red` through a `CRGB *`, `+=` and `++` on them. They were refused with "Member does not exist" (since reading them once ran past the structure table and rebooted the board); `CRGB` now uses the members its type always listed, through the same code as a structure's members, and a pointer to it the same lowering as a pointer to a structure. Tests: `crgb_members` (test/fuzz/regressions: globals, locals, arrays, pointers, a pointer parameter, `CRGBW`) and `crgb_external` in QEMU's ESP32-S3 (an external `CRGB` array and an external `CRGB *`, as a sketch binds its LEDs; the S3 runner now binds two external variables for that), both equal to the same program in C. Every other script compiles to the same code.

## 2.5.0 (2026-12-11)

A compiler 18% faster on the board for the same machine code (GT 32 33.9 s -> 27.7 s), escapes in strings as in C, a `switch` of many cases found by halving, clear errors instead of wrong code, and two MaTouch games checked on the board.

### Added

- **Escapes in strings as in C:** `\"` (it ended the compile with "invalid character |92|"), `\\`, `\t`, `\r` and `\e` (Escape) -- only `\n` was decoded. `\n` stays `\r\n`; a backslash before any other character stays as it is written, as before. Test: `string_escapes` (test/fuzz/regressions).
- **`define` is a name** except right after a `#`, as in C: `int define = 3;` stopped on "Impossible to find token".
- **Tramway: Old Town**, a city sandbox for the MaTouch 7" in the manner of GT 32: an old town of gabled houses, cobbles, trams and a belfry, with models as polygon meshes. On the MaTouch it compiles in 33 s and runs at about 24 frames a second; the board prints the 24 checksums of the C build's tour. [matouch/Tramway](examples/matouch/Tramway), README [Tramway](README_GAMES.md#tramway-old-town-a-city-of-trams-and-gabled-houses).
- **Far Lantern**, a space trader for the MaTouch 7": forty systems, a market, jobs, pirates and patrols, docking at turning stations, ships as polygon meshes over pictured planets. On the MaTouch it compiles in 30 s and runs at 27 to 40 frames a second; the board prints the 30 checksums of the C build's tour. Five calls with two random draws as arguments were written as two statements: the script computes a call's arguments from the last to the first, C on a computer often from the first, and the checksums the C build gives must be the board's. [matouch/FarLantern](examples/matouch/FarLantern), README [Far Lantern](README_GAMES.md#far-lantern-a-space-trader).

### Faster

- **The optimizer finds the registers live across each call in one sweep** of the function, from the bottom, instead of a scan from each call to the end of the function (calls times lines). GT 32 compiles 7% faster on a computer, for the same machine code: the 187 scripts of the repository (test/corpus/compare.py), and every call of the repository's, the games' and SolarOS's scripts checked against the old scan with `-DIR_VERIFY`.
- **A function's flow is built again only when its lines changed.** The optimizer's passes asked for it 3673 times for GT 32 (661105 lines walked: decoded, labels indexed, liveness to a fixed point), mostly of lines nothing had changed since; `Text::version` now tells, and the last flow is reused: 1602 built. GT 32 compiles 5% faster again on a computer, for the same machine code (`-DIR_VERIFY` rebuilds every reused flow and compares it).
- **`tidyFunction()` splits only the lines it may change.** Run up to 32 times on each function by `allocateLoopRegisters()`, it copied and split every line of the function into its operands up to four times a run, to act on a few kinds of instruction (`mov`, `extui`, `mull`, `addi`, a write nothing reads). It now looks at a line's first word, or at the registers its flow says it writes, first. On the MaTouch (ESP32-S3), GT 32 compiles in 29.7 s instead of 31.1 s (`allocateLoopRegisters()` 12.0 s -> 10.7 s); on a computer 11% faster (184 -> 164 ms). The same machine code: the 193 scripts of the repository that compile on a computer, with and without vector code (test/corpus/compare.py).
- **Removing a line no longer moves the rest of the program.** The lines are one array of pointers, and the optimizer works on one function at a time: each line `allocateLoopRegisters()` removed or inserted moved every line after the function, 74 MB for GT 32, a computer's microseconds but seconds in PSRAM. The rest of the program now waits at the far end of the array's storage while a function is worked on (`vect::park()`, `unpark()`), and comes back a function at a time: 0.9 MB moved, and no more memory. On the MaTouch, GT 32 compiles in 27.7 s instead of 29.7 s (`allocateLoopRegisters()` 10.1 s -> 7.8 s); the same machine code (the 193 scripts, vector code on and off); the regression programs pass on the board (164 runs) and the games compile cleanly under AddressSanitizer.
- Measured on the MaTouch, for GT 32 and the same 46296 bytes of code: 33.9 s with 2.4.0, 31.1 s with the first two changes above, 29.7 s with `tidyFunction()`'s, 27.7 s with the lines left in place.
- **A `switch` of 8 cases or more finds its case by halving** the sorted values (a `blt` to the lower half, a `beq` on the same value, 3 or fewer compared in order) instead of comparing them one after the other: 2*log2(n) branches at most instead of n. The benchmark's bytecode interpreter (`vm`, 11 cases) runs 2.1% fewer instructions in QEMU's ESP32-S3 (674242 -> 660228) for 16 more bytes; below 8 cases the code is the same. Test: `switch_many_cases` (test/fuzz/regressions: values in and out of the B4CONST table, 0, negatives, large ones, out of order, falling through, `default` in the middle or absent, nested, against C in QEMU).

### Fixed

- An expression nested deeply on the right (`a - (b * (c + (d ...))))`) ran the registers out without a word: each level takes the next register down from `a15`, and past the registers in use the value went over one of them. From 10 levels, a store to an array element (`t[k] = ...`, whose address waits in `a6`) went somewhere else; from 14, a local kept in `a2` read a wrong value afterwards; from 15 the script crashed (`a1`, the stack); from 17 the compile stopped on `Unknown register a-1`. The compile now stops with *Expression too deep for the registers: put part of it in a variable first*, at the statement's line, one level before each of these (and above the registers a function's locals and parameters are kept in). Every script that compiled and ran right before still compiles to the same machine code (the 187 scripts of the repository, the 52 of the games and SolarOS). Tests: `runDeepExpressionTest` (the errors and their lines), `deepest_expressions` (test/fuzz/regressions: the deepest expressions that fit, against C in QEMU).
- The 257th structure type (the host's ones included) took the first one's place: its variables kept a wrapped index (a byte), and their members were looked up in another structure -- an error when the names differed, the wrong offsets when they matched. It is now an error at its definition: *Too many structures: 256 at most, the host's included*.
- Every store to a global variable read the entry before its type's table of sizes (`v->sizes[-1]`, in `_visitstoreGlobalVariableNode()`), a value it then did not use: harmless so far, but out of bounds, as UBSan reported.

## 2.4.0 (2026-12-10)

Shaders on the ESP32-S3, a compiler 2.5 times faster on the board for the same machine code, tests on every push, and three fixes.

### Added

- **Shaders, on the ESP32-S3**: LiveScript compiled to the PIE vector instructions, 8 pixels at a time. `shader uint16_t name(vint16 x, int y) { ... }`, then `shade(picture, w, h, name)` or `shadeRows(picture, w, y0, y1, name)`. Inside a shader the language is adapted: an `int` is computed once per row, in ordinary code; a `vint16` (and a `vrgb`, three of them) for 8 pixels at a time: `+ - * >> << & | ~`, comparisons, `sel`, `vmin`, `vmax`, `clamp`, `vabs`, `vsin`, `lerp`, `lut` (a table), `rgb`, `rgb565`, `rgb565swap`. The compiler translates it into a function for the row and an `__ASM__` function in PIE instructions (`src/shader.cpp`); the errors are reported at the shader's own lines. On an ESP32-S3 with PSRAM, the same animations computed one pixel at a time by ordinary scripts are 3.5 to 14 times slower, for the same pixels: a ray-traced ball 73.2 -> 20.7 ms a frame, a neon kaleidoscope 251.2 -> 31.5 ms, a Mandelbrot zoom 518-729 -> 52.6 ms. Tested in QEMU's ESP32-S3 against the same shaders in C (`test/qemu_s3`: `shader_ops`, `shader_scene`, `shader_c.py`) and on the board. The guide, with examples from one colour to a plasma: [docs/shaders.md](docs/shaders.md); the examples ShaderBall, ShaderNeon, ShaderMandelbrot and ShaderBalls.

### Faster

- **The compiler is 2.5 times faster on the board, for the same machine code.** On the ESP32-S3: GT 32 compiles in 33.8 s instead of 83.3 s, Wickwire 52.7 s (was 131 s), Lumenfall 25.9 s (61 s), Driftwing 21.9 s (52 s), the Game Boy 6.9 s (15 s). A profile showed the optimizer reading the same text again and again: `liveAcrossCall()` parsed every line once per register it looked for, `allocateLoopRegisters()` re-parsed a whole function after each round, and three passes looked for a label by scanning the whole program once per branch, a cost that grows with the square of the script. Each line is now decoded once into numbers (`src/ir.h`, the first stage of [the struct IR](docs/struct_ir_plan.md)) and kept for one function, labels are found through an index (`src/name_index.h`), and a line is split without allocating every piece (`src/split_result.h`). The 186 scripts of the repository that compile on a computer give the same bytes as before, with and without vector code (`test/corpus/compare.py` compares two versions of the compiler), and the compile's heap peak does not grow.

### Tests

- **CI** (`.github/workflows/tests.yml`): every push and pull request runs the host tests (with AddressSanitizer and the memory budget), the QEMU suites (execution checks, effects, the fuzzer's regressions and 200 fixed seeds, the ESP32-S3 vector code and shaders) and the sketches of `test/qemu_full` built with the ESP32 Arduino core, on Linux.

### Fixed

- A local variable and its type were swapped when the compiler was built by GCC for x86-64 (a crash on many scripts): `createNodeLocalVariableForCreation(list.pop_back(), list.pop_back())` left the order of the two pops to the C++ compiler, which GCC for x86-64 takes right to left. Builds for the ESP32 were not affected. Found by the new CI.
- A comment after a `#define`'s value was part of the value: `#define W 10 // cells` made `W` mean `10 // cells`, and every line using `W` lost its end to the comment, with the compile error on a line that looked right. The comment is now left out, as in C (`//`, and a `/* */` that ends on the same line). Test: `runDefineCommentTest`.
- `&`, `|`, `<<`, `>>` and `%` each kept a register until the end of the statement. With a few of them in one statement, the temporaries came down from `a15` to the registers used for other things: `t[1] = (((a >> 16) & 255) | ((b >> 16) & 255)) - (((a >> 16) & 255) & ((b >> 16) & 255));` computed its last term in `a6`, which holds the address of `t`, and the store hung the script; with more of them the compile stopped on `Unknown register a-1`. Each operator now gives its register back, as `+ - * /` did. Code that was short of registers gets faster: the `blend565` kernel executes 26% fewer instructions, `sha256` 5%. Of the 184 scripts of the examples and tests that compile outside a board, 136 compile to the same machine code and 47 change, about 100 bytes less in all. Test: `bit_operators_keep_registers` (test/fuzz/regressions).

## 2.3.0 (2026-12-02)

The pieces of C met most often in scripts, and wrong results fixed: some since the first version, found by comparing benchmark kernels with the same source compiled as C++, and by running the tests on an ESP32-S3. Code that was right runs at the same speed. A BASIC and a Forth, each one script, show what the language can do now. The 225 scripts of the examples, the tests and SolarOS that compile outside a board compile to the same machine code as with 2.2.2, with and without vector code, except the 19 that use `&&` on plain numbers, which get 32 to 288 bytes smaller, and Ironforge, Driftwing and Wickwire (see the second list).

### Fixed

- `a[i] += x` crashed the compiler (array elements; `-=`, `*=`, `/=` too).
- `a && c` with plain numbers was computed as `a & c`: 4 && 2 was false, in an `if` too. `a || c` as a value gave the bits (4, not 1). The README said that the words `and` and `or` are the same as `&&` and `||`: they are `&` and `|`, as before.
- `uint32_t` compared with a number (`a > 5`) was a signed comparison, wrong from 2^31 up. Now `bltui`/`bgeui`, as short and as fast.
- `~x` was ignored; `0b101` read as 0.
- `uint8_t`, `uint16_t` and `s_int` locals and parameters kept values too large for them (a `uint8_t` local at 260). A mask is added only where the compiler can't tell that the value fits; casts cut too. A function's returned value is not cut.
- Two functions could not each have a local array of the same name.
- A value alone as a statement (`5;`) reset the board; an array of pointers to structures read garbage, and a function returning a structure ended in an assembler error: both are now clear errors.

Found with the benchmark kernels of [test/bench](test/bench) and on the board (all in 2.2.2 too):

- A method's returned value: `int r = p.f(2);`, `if (b.hit(x))`, any expression but the call alone as a statement.
- A method called through a pointer, `p->f()` and `p[i].f()`, worked on the pointer itself.
- `<<`, `>>`, `&`, `|` between integers in a `float` expression: `float f = a >> 1;` gave `a`. In Driftwing and Wickwire an angle was not cut by its `& 1023`.
- `w[k] >> 2` with a `uint32_t` index (or `f(u) >> 2`) was an unsigned shift: a negative element became huge.
- Parameters past the sixth: a `float` one was lost, 8 and 16-bit ones were read at the wrong place, and a call with more than six arguments inside another's arguments overwrote them.
- The value of a comparison of floats: `bool b = x > 2.0;`, `return x > 2.0;`, `x > 1.0 && y < 2.0` as a value, `(x > 1.0) == 1`.
- `float f = c ? n : 0.5;` with an int `n`, and `float` in the branch of an int one.
- Compiled on the chip, a decimal number above 2147483647 became 2147483647 (`uint32_t u = 4000000000;` in a function), where a computer's compiler was right. Found by running the regression programs on an ESP32-S3 ([test/board_s3/Regressions](test/board_s3/Regressions)).

### New

`a[i]++`, `p.x--`, `%=` `&=` `|=` `<<=` `>>=`; values for arrays and structures in a function; `do`/`while`; `const` and `enum`; `int8_t`; `'a'`; constant expressions as array sizes. See the [language notes](docs/details.md#what-you-can-do-with-the-language).

PrismBreak (matouch and guiton) drew its ball's shine above the frame buffer while the ball waited at (0, 0) before a serve, over the system's memory there: a crash at the next `printf()`.

Examples: [BasicInterpreter](examples/BasicInterpreter) and [ForthInterpreter](examples/ForthInterpreter), a BASIC and a Forth, each written as one script.

Tests: 21 regression programs compared with C in QEMU; 21 benchmark kernels, each compiled as a script and as C++ from the same source, which must give the same values (`test/bench/run.py`, its instruction counts kept in `baseline.json`; `test/board_s3/BenchKernels` for the times on a board); all suites pass.

On an ESP32-S3: the kernels and the 78 regression programs (with and without vector code) give the C results; fib(40), the Mandelbrot, the bouncing balls, the rainbow, the vector tests and 10 games run at the same speed as with 2.2.2 (within 1-2%, the noise of a game whose code did not change); the kernels take 1.38 times as long as the same C++ (geometric mean).

## 2.2.2 (2026-11-29)

A fix for `safe_mode` on the ESP32-S3, a correction of what 2.2.0 said about SolarOS, and an example.

### 🛟 `safe_mode` loops are no longer vectorized

On the ESP32-S3, a vectorized loop did not check its writes: in a `safe_mode` script, `for (int x = 0; x < n; x++) a[x] = 5;` with `n` larger than the array wrote past it instead of stopping with an error. Fills had this since 2.1.0, the byte loops with variable bounds and the copies since 2.2.0. A script in `safe_mode` is now compiled without vector code. Host test.

### 🖥️ matouch/Resolutions

[matouch/Resolutions](examples/matouch/Resolutions): the six pixel sizes of the 800x480 panel one after the other, SolarOS's `resolutions.sc` run from a sketch.

### 📏 Correction: what was measured on SolarOS

The notes of 2.2.0 said that the new fills and copies left Lumenfall and GT 32 at the same speed, and gave GameOfLifeVec's gain on SolarOS as theirs. SolarOS was running its own older copy of the compiler, without the 2.2.0 loops: nothing was vectorized in the two games, so they compared the same code with itself, and GameOfLifeVec's gain (45.8 to 17.9 ms a frame) is the earlier vectorizer's. The effect of the 2.2.0 loops on the games has not been measured. The board tests (VectorBuiltins, VectorLoops), QEMU and the host tests ran the new code.

## 2.2.1 (2026-11-29)

Documentation only, the code is the same as 2.2.0. The README has a new section, [When and how to write loops for the vector unit](docs/details.md#when-and-how-to-write-loops-for-the-vector-unit): when vector code pays off (loops over arrays in internal RAM) and when it doesn't (a PSRAM frame buffer, pixel-by-pixel drawing), how to measure it, rewrites that bring a loop to a vectorized shape (masks instead of `if`, `uint8_t` temporaries, bounds and indexes in variables, one store per loop, `vadd16` for 16-bit sums), and what can't be rewritten.

## 2.2.0 (2026-11-29)

More vector code on the ESP32-S3, and an editor-friendly API. Six vector functions are built in (`vfill16`, `vcopy16`, `vadd16`, `vsub16`, `vmax16`, `vmin16`: `vadd16` 15 times faster than the same loop in C on internal RAM). The compiler vectorizes more loops: byte loops with variable bounds and without braces, 16-bit copies, and 16-bit fills and copies through pointers such as a frame buffer. `checkScript()` checks a script's language without compiling it, and `bindFunction()` accepts named parameters (`"int x,int y"`). The details follow.

### 🧮 Vector functions built in

`vfill16(dst, value, n)`, `vcopy16(dst, src, n)`, `vadd16(dst, a, b, n)` and `vsub16` (saturated), `vmax16` and `vmin16`, on arrays of 16-bit values, always available like `printf`. On the ESP32-S3 they run 8 values per instruction on the vector unit, at any alignment of the arrays; elsewhere they are plain loops. In internal RAM, 16384 values: `vadd16` 96 µs instead of 1499 µs for the same loop in C, `vfill16` 44 µs instead of 139, `vcopy16` 70 µs (`memcpy` 86). In PSRAM the memory sets the pace (`vadd16` 11.7 ms instead of 18.1 for a 400x240 picture). Checked against the same done one value at a time for every length up to 70 and every alignment, on the board (test/board_s3/VectorBuiltins) and on the host (`runVectorBuiltinsTest`). → [Vector functions built in](docs/details.md#vector-functions-built-in)

### 🔁 More loops vectorized on the ESP32-S3

Byte-array loops may have variables for bounds (`for (int x = x0; x < n - 1; x++)`), and a loop whose body has no braces is now vectorized like one in braces (it was always left alone, the README's examples included). A new shape copies one 16-bit array into another, `pic[o + x] = sprite[p + x]`, 8 pixels at a time at any alignment (the assembler learnt `ee.src.q.qup` for it). On the board: blur and threshold loops with variable bounds 58.0 ms to 13.3 ms, a sprite drawn into a PSRAM picture 18.1 ms to 11.8 ms (16.4 ms unaligned). Checked on the board against the same script compiled without vectors (test/board_s3/VectorLoops), on QEMU's esp32s3 with two new programs (`copy16`, `var_bounds`) and 150 random loops, and by the host test. → [Copying 16-bit arrays](docs/details.md#copying-16-bit-arrays)

The 16-bit fills and copies also take pointers: a bound one (SolarOS's `display`), a global or a local one (`uint16_t *src = layer;`); when two pointers make a copy's ranges overlap, it is done one element at a time. QEMU program `ptr16`.

### ✅ `checkScript()`: the language only, no code

`checkScript(script)` reads and parses a script without generating, optimizing or assembling any code: true when its language is right, else `lastCompileError()` says where and why, as after a compile. It is what an editor's "check" key wants: on `MultiEffectController` it needs about 160 KB of heap at its peak where a compile needs 260 KB, and it takes the parsing's share of a compile's time. Everything the parser used is freed before it returns, the script right or wrong; and a failed parse no longer leaves part of the parser's node pool allocated (16 to 25 KB), after `checkScript()` or `parseScript()`. Host test in `run-large`.

### 🏷️ Named parameters in `bindFunction()`

`bindFunction()`'s argument types may name the parameters, as in C: `"int x,int y"`, `"uint8_t *buf, int len"`, or only some (`"int ,int h"`). The names are dropped and the types read as before, so old bindings keep working and new ones can carry names for an editor's hints. Before, a name broke the binding ("Expecting )"), and a name containing a type's letters (`print`) could even change the type it was read as. Host test `runNamedBindingParametersTest`; every example compiles to the same bytes.

## 2.1.1 (2026-11-28)

Packaging only, the code is the same as 2.1.0. An example's local build (`examples/AssemblyGPIO/build`, 24 MB of `.elf`, `.map` and `.bin`) had been committed and would have been installed with the library: it is gone, and every example's `build/` folder is now ignored. The library is under the MIT licence (`LICENSE`).

## 2.1.0 (2026-11-28)

Faster code and a faster compiler. On the ESP32-S3, byte-array loops and 16-bit fills are vectorized with the chip's PIE instructions, and `__ASM__` functions can use 55 of them; zero-overhead loops, smaller instructions and better register use speed up all code. The compiler is 2 to 3 times faster than in 2.0.0 on a computer (on an esp32, `MultiEffectController` compiles in 6.9 s instead of 10.6 s), and on an ESP32-S3 with PSRAM large scripts compile in half the time again (Wickwire 332 s to 131 s). New in the language: `for (x in array)`, `int a[] = {...}`, pointer arithmetic in elements, `?:` and comparisons as values. New in the API: `setCompileProgress()`, `setScriptCodeMemory()` and `SCRIPT_CODE_AUTO`, `createExecutableFromStream()`, `setExecutableAllocator()`. Many fixes (`>>` on ints, casts, numbers above 65535, a call's result moved out of its loop, errors in nested blocks...). And new examples, up to a Game Boy emulator that runs at the real machine's speed. Every example compiles to the same or better code; the details follow.

### 🎮 A Game Boy emulator as a script

[matouch/GameBoy](examples/matouch/GameBoy): an emulator of the first Game Boy in 1342 lines of script, processor, cartridge chips MBC1, MBC3 and MBC5, timer, interrupts, picture, buttons. It lists the `.gb` files on the SD card or the FFat partition (and on SolarOS in `/flash` and `/sdcard`) and runs the one chosen at the real Game Boy's speed on the ESP32-S3: 59.7 frames a second with Super Mario Land and Link's Awakening, about 49 drawn. It passes Blargg's `cpu_instrs` and `instr_timing` and draws `dmg-acid2` exactly; the board and a computer reach the same state frame after frame. 14 KB of code, compiled on the board in 15 s. → [Game Boy](README_GAMES.md#game-boy-an-emulator-of-the-first-game-boy), [Built for speed](docs/details.md#-built-for-speed)

### ⏱️ Large scripts compile twice as fast on an ESP32-S3

Three of the compiler's lists were emptied from the front, one item at a time, and each removal moved everything after it: the tokens read ahead (the list grows through a script to about 6000 tokens, every operator adding one more), the assembly lines as the assembler took them, and the blank lines the optimizer removes. For GT 32 that was 2.6 GB of memory moved during one compile. A computer does it in milliseconds; in PSRAM, where an S3 compiler keeps its working memory, it took over a minute. The tokens read now wait behind an index and go in one move, the assembler frees each line in place, and the blank lines are removed in a single pass. Measured on the board, same code to the byte:

|Script|Before|Now|
|:----|----:|----:|
|Tetris|9.4s|7.1s|
|PrismBreak|26.0s|15.4s|
|NeonRacer|28.4s|18.1s|
|MazeChase|30.2s|17.3s|
|XenoWing|41.6s|32.4s|
|Driftwing|94.3s|52.2s|
|Lumenfall|124.0s|61.2s|
|GT 32 (CitySandbox)|185.1s|81.7s|
|Wickwire|331.9s|130.7s|

On an esp32 without PSRAM, where the same moves are in internal RAM, `MultiEffectController` compiles in 6.9 s instead of 8.0 s, and short scripts take the same time. Every example, game and fuzz regression script compiles to the same bytes as before; the compiler's heap peak is unchanged (host test `run-large`).

### 🧮 ESP32-S3 vector instructions (PIE) in `__ASM__` functions

The assembler knows 55 of the S3's `ee.` instructions: 128-bit loads and stores (`ee.vld.128.ip`, `.xp`, 64-bit halves, broadcasts), saturating add and subtract, min, max, compares and multiply on 8-, 16- and 32-bit lanes, bitwise operations and lane moves, on the registers `q0` to `q7`. Their encodings were taken from GNU as (`xtensa-esp32s3-elf-as`), bit by bit, and 440 of them are checked against it in the host tests; a script using them runs as expected on QEMU's esp32s3. For another chip they are an error.

### 🚀 Byte-array loops vectorized on the ESP32-S3

A loop like a game of life's rule, `for (int i = 1; i < 127; i++) { uint8_t n = hs[a, i] + hs[c, i] + hs[b, i]; copy[j, i] = (n == 3) | ((n == 4) & copy[j, i]); }`, is compiled to PIE code on the S3: 16 elements per pass, loads at any address (`ee.ld.128.usar.ip` + `ee.src.q`), 16-bit lanes so that the result is the scalar one exactly (the S3's vector adds saturate), and element-by-element code for the start, until the stored address is a multiple of 16, and for the end. The shape it takes: numbers as bounds, `uint8_t` arrays at `i` plus a number, `uint8_t` temporaries, one store, `+ - & |` and comparisons, the array written read only where it is written. 5 to 7 times fewer instructions per cell in the game of life; other loops compile as before (of the examples, only ProceduralEffects' row clear is taken). Checked on QEMU's esp32s3 against C: the game of life over 20 generations and 140 random loops, 127 of them vectorized (`test/qemu_s3`). On the board (ESP32-S3, matouch, `GameOfLifeVec`, 400x240 cells): a generation takes 7.2 ms instead of 34.5 ms (800x480: 30.3 instead of 140.2), with the same checksums over 400 generations; with the drawing, 18.9 ms a frame against 41.8 ms for the original `GameOfLife` script.

`__ASM__` functions are now assembled exactly as written: the optimizer, which reads the code's text, used to rewrite them too (it renamed `a5` to `a15` in `AssemblyFunctions`' loop) and would have reordered `ee.` instructions it can't follow.

### 🔁 `for (x in array)` and `int a[] = {...}`

```c
int notes[] = {60, 62, 64, 65};
for (n in notes) printfln("%d", n);
for (int n : notes) { }
```

An array given its values can leave its size out: before, `int a[] = {...}` silently made an array of one element and wrote the other values over the next globals. Too many values for a declared size (`int a[2] = {1, 2, 3};`) is now an error. Arrays of structures take one `{...}` per element (`voice voices[] = {{60, 0.5}, {64, 1.0}};`), in the C layout with its padding, a missing field being 0. `ffloat` arrays given values now hold them; before, `1.5` was read as an integer.

`for (x in a)` and the C++ form `for (int x : a)` go through an array of one dimension. They compile to the same code as the counted `for` they stand for, zero-overhead loop included. Over structures the variable is the element itself, as `for (auto &v : a)` in C++: `v.gain = 0;` changes the array. Example: `ForInArrays`.

Strings in arrays and structures: `char *colors[] = {"red", "green"};` is an array of strings. Before, any `T *a[N]` was an array of `T`, so `colors[1] = "x"` kept one byte of the address. A structure can have a `char *name;` field (it was refused), given its string in the braces too: `{{"apple", 3}}`. An element or a field goes to a function taking a `char *` as one, and `for (c in colors)` declares `c` a `char *`.

Two fixes found on the way: one character of a string passed to a function (`emit(s[0])`) found no function, and storing into a `char *` local deep in a large frame gave an `addi` past 127 that the assembler refused.

Hex numbers in initializers were stored as 0: `uint8_t font[] = {0x18, 0x3C};`, a structure's `{0x100, 0xA5}` and `CRGB(0xff, 0x80, 0)` all read their values as decimal and stopped at the `x`. So did `case 0x10:`. They now read hex as expressions always did.

### 🧭 Pointers: their value, and arithmetic in elements

```c
uint16_t *gp = buf;
uint16_t *d = gp;     // d holds what gp holds
uint16_t *p = gp + 2; // &buf[2]
p++; p += 3; p = p - 1;
int n = p - gp;       // elements between them
```

- A global or bound pointer (`uint16_t *gp;`, `external uint16_t *led16;`) read as a value gave its own address: `uint16_t *d = gp;` read whatever followed `gp` in memory, and writes through `d` went there too. `gp[i]` was right.
- `p + n`, `n + p`, `p - n` and `p += n` moved by `n` bytes; they move by `n` elements, as in C (`++` and `--` already did). `p - q` between two pointers is the number of elements between them, an `int`, and can be passed as one.
- A `float *` computed from an array (`float *f = fl + 2;`) lost the addition.
- `gs = pts;` with a global structure pointer `pt *gs;` stored the address at the wrong offset: `gs[i].x` then crashed.
- A global `char *word = "pointer";` held the characters themselves, like `char word[]`: it is now a pointer to them, so `word + 3` and `word = "zz";` work.

Every example, game and SolarOS script compiles to the same code as before, except DisplayIcon (its two `char *` texts), whose frames are unchanged.

### ⚡ A faster compiler, smaller and faster code

The compiler's line store is a hash instead of lists it scanned for every line it added or removed: compiling takes 2.2 to 3.2 times less time on a computer (Wickwire 3.2 s -> 1.0 s), and `MultiEffectController` compiles on an esp32 without PSRAM in 8.1 s instead of 10.6 s. On a board with PSRAM the compiler's working memory goes there, so a compile no longer competes with the sketch for internal RAM.

The generated code:

- `add`, `mov`, small `addi`/`movi` and `l32i`/`s32i` use their 16-bit forms: 9 to 17% less code (Wickwire 75 KB -> 64 KB);
- `a[i]` with 2, 4 or 8-byte elements is one `addx2`/`addx4`/`addx8` instead of two or three instructions;
- `/` and `%` by a power of two are shifts and masks instead of the divider (signed ones still round toward zero, as in C);
- a load and the instruction using it are moved apart when an independent instruction can sit between them (the one-cycle load-use stall);
- a number the code reads from memory (`4.0`, `2.0`, a constant over 2047) is read once before a loop instead of at each iteration;
- the first instruction of a branch target after a jump no longer straddles a 4-byte word (a cycle each time the branch is taken);
- counted loops without a call inside, `for` and `while` alike, become the Xtensa zero-overhead loop (`loop`): the processor counts the iterations and jumps back by itself, so the limit is not reloaded, compared and branched on at each iteration;
- on the ESP32-S3, a script's globals are kept out of the 64 KB block of internal RAM its code runs from: a loop reading them from there lost up to two cycles an iteration, depending on the address the script happened to load at (6% on a Mandelbrot).

On an esp32 at 240 MHz, against 2.0.0: `fib(40)` 21.72 s -> 20.37 s, Game of Life 7.15 -> 6.20 ms per generation, Mandelbrot 41.9 -> 39.1 ms (`float`) and 31.5 -> 27.1 ms (`ffloat`, now faster than fixed point written in C); the balls, the rainbow and the GPIO speed are within 0.5% (their loops call the host). On the ESP32-S3: `fib(40)` -7.5%, Mandelbrot 800x480 1753 -> 1614 ms, Game of Life 800x480 204 -> 171 ms. Every frame and checksum is the same as before. Host suite, QEMU frame-exact effects and the fuzzer (49 regressions, 800 new programs, every one of them with converted loops) pass.

### ⏳ `setCompileProgress()`: how far a compile has got

```cpp
void showProgress(int percent, const char *stage, void *ctx) { Serial.printf("%3d%% %s\n", percent, stage); }
setCompileProgress(showProgress, NULL);
ScriptExecutable exec = parseScript(script);
```

The compiler calls the function as it works: a percentage from 0 to 100 that never goes back, and the stage (`reading`, `parsing`, `generating`, `optimizing`, `assembling`, `done`). The stages are weighted from their time on Valmora, Ironforge, Tetris and NeonRacer, and the long ones (parsing, two optimizer passes, the assembler) report as they go, so the number follows the clock to within a few percent; 70 to 100 calls a compile. The generated code is unchanged (every SolarOS example script compiles to the same bytes). New example [CompileProgress](examples/CompileProgress), README [Watching a long compile](docs/details.md#watching-a-long-compile), host test.

### 🐛 Numbers above 65535 in a script

A decimal number in a script was read into 16 bits: `uint16_t cache[378880]` reserved 6784 elements, so the globals declared after it shared its memory (Valmora crashed as soon as it filled its tile cache), and `x == 65537` was compiled as a comparison with 1 (`bnei a2,1`). The number is read as 32 bits now. Host tests for both; the SolarOS example scripts compile to the same bytes as before.

### 🗺️ Valmora: an adventure in the style of the early role-playing games

[matouch/Valmora](examples/matouch/Valmora): a world map, three towns and 30 people, four torch-lit dungeons, every picture (32x32 tiles of 16 colours each out of 4096), map and line of talk in a WAD on the FFat partition, made by its `tools`. The GameLauncher runs it too (`valmora.bin`, `valmora.wad` beside it): it binds SolarOS's names (`display`, `stride`, `updateDisplay`, `enableGraphicMode`, `keyHeld`, `delay`), keeps one WAD at a time, and puts a game's code in PSRAM when internal RAM is short (`SCRIPT_CODE_AUTO`). See the README's [Valmora](README_GAMES.md#valmora-an-adventure-in-the-style-of-the-early-role-playing-games).

### 🧠 `SCRIPT_CODE_AUTO`: internal RAM, else PSRAM

`setScriptCodeMemory(SCRIPT_CODE_AUTO)` puts a script's code in executable internal RAM when a block that big is free, else in PSRAM (ESP32-S3 with PSRAM; false elsewhere). `executableCodeMemory(&exe)` says where a loaded script's code went.

### 🧠 `setScriptCodeMemory()`: a script's code in PSRAM (ESP32-S3)

`setScriptCodeMemory(SCRIPT_CODE_PSRAM)` puts the code of the scripts loaded next in PSRAM instead of executable internal RAM: written and relocated at its data address, run through the instruction bus's view of the same memory (`+0x06000000`), with ESP-IDF's `esp_cache_msync()` between the two, as ESP-IDF's ELF loader does. The code is then fetched through the instruction cache: on the matouch board, Ironforge (40.5 KB of code) runs about as fast from PSRAM as from internal RAM. It returns false, and changes nothing, on a chip that can't (the ESP32, a host). The ESP-IDF component now requires `esp_mm`. Host test `setScriptCodeMemory()`.

### 📼 `createExecutableFromStream()`: a saved binary loaded from its file

```cpp
File f = FFat.open("/game.bin");
ScriptExecutable exec = createExecutableFromStream(
    [](void *ctx, uint8_t *buf, size_t len) -> size_t { return ((File *)ctx)->read(buf, len); }, &f);
```

`createExecutableFromBuffer()` needs the whole file in memory, then copies the code and the relocation table out of it before relocating: a binary was held three times while it loaded (Ironforge: 59 KB file, 40.5 KB of code). Streaming copies the code from the file straight into its executable block, 256 bytes at a time, and relocates it there; only the relocation table and the literals after the code are read into the heap, and only while loading. On 67 example scripts the streamed load gives the same code (but for the data address it holds), globals and functions as the buffer one. Host test `loadExecutableFromStream()`, with a file cut short and one that is not a binary.

### 🧱 `setExecutableAllocator()`: the host chooses where the code goes

A script's machine code needs one contiguous block of executable internal RAM. In a busy firmware (SolarOS on the ESP32-S3-Touch-LCD-7) no free piece was as big as Ironforge's 40.5 KB, even right after a reboot, and the script could not load. `setExecutableAllocator(alloc, release)` lets the program hand out a block it set aside at start (see the README's "Where the code goes"); without it nothing changes. The load error now says which allocation failed and by how much: `could not allocate 40552 bytes of executable memory for this script (largest MALLOC_CAP_EXEC block: ... bytes)`. Host test `setExecutableAllocator()`.

### 🔁 A call's result is not moved out of its loop

```c
for (int i = 0; i < n; i++)
   N[ix(f(), 4), 1] = 1;   // wrote row 0 every time
```

The optimizer moves computations that do not change in a loop to before it. It took a value read from a register a call writes (a8..a15, the floats) as unchanged, because a call is not counted as writing anything: the row offset `ix(...) * 5` (`addx4 a5,a10,a10`, a10 being the call's result) was computed once before the loop, from whatever a10 held then. A loop with a call now keeps such lines inside. Found by the fuzzer (seed 251); regression `test/fuzz/regressions/call_result_hoisted_from_loop`. Of the examples, only two ProceduralEffects scripts change: the register allocator keeps a different constant in a register, the same size.

### ➗ `>>` keeps the sign of an int

```c
int m = -54;
int h = m >> 1;   // -27, as in C (it gave 2147483621)
```

`>>` always shifted in zeros (`srl`), even for an `int`, so a negative value became a huge positive one. It now keeps the sign (`sra`) unless the value shifted holds a `uint32_t` (`(u + 1) >> 8` still shifts in zeros, as C's conversions give). `uint8_t` and `uint16_t` values are never negative, so nothing changes for them. The examples that shift ints compile to the same size, with `sra` in place of `srl`; where they could shift a negative value the result is masked afterwards (`& 248`), or bounds-checked as a tile coordinate, so they behave as before. Regression `test/fuzz/regressions/signed_shift_right`.

### 🎯 A cast as the left operand keeps its operator

```c
int i = ((int)(x * 64.0)) & 63;   // was (int)(x * 64.0): the & was lost
```

A cast of a float expression passed the type of its operands (float) to the expression around it instead of its own, so `& | << >> %` after it were done as float operations, which dropped `&`, `|` and the shifts. The cast now gives its own type. The examples that use casts compile to smaller code with the same results (NeonRacer 336 bytes less); the others are byte-identical. Regression `test/fuzz/regressions/cast_left_operand`.

### ❓ `?:` and comparisons as values, as in v1

```c
int speed = boost > 0 ? 6 : 3;
color = hp < 25 && blink ? RED : WHITE;
ok = x > 2;                 // 1 or 0
return a < b ? a : b;
setLevel(n > 9 ? 9 : n);
```

The right side of an assignment, an initializer, a `return` value and a call argument only took arithmetic: a comparison, `&&` / `||`, or a `?:` whose condition is one, failed with `Expecting ;` (or `Expecting )`) unless put in parentheses (`(x > 2) ? 1 : 0`). They are now full expressions, as in v1 and C; `?:` keeps the lowest precedence and groups to the right. Host tests run the generated code (`r == 123169`, `r == 42`).

### 🧹 No crash after a parse error in nested blocks

A parse error deep inside `if` / `for` blocks freed part of the parse tree twice while cleaning up the failed compile (a use-after-free, then a corrupt node pool on the board). Each subtree is now freed once. Host test `runNestedErrorCleanupTest`.

### 🔁 Compiling again after an error

A compile that failed kept what it had generated so far, so compiling the corrected script failed in turn, with `label @_helper(num) is already declared` for every function the broken script had defined before its error; only restarting the board helped. A failed `parseScript()` / `parseScriptToBinary()` now frees everything a good compile frees (the parser's state and the generated assembly), right after copying the error into `lastCompileError()`, which is the place to read it from. Host test `runRecompileAfterErrorTest`; the suite runs clean under AddressSanitizer. → [Showing the error your own way](docs/details.md#showing-the-error-your-own-way)
### 🧱 Structures as parameters of your C++ functions

```cpp
bindStruct(mode_definition);
bindFunction((char *)"void", (char *)"setMode", (char *)"mode", (void *)setMode);   // void setMode(mode *m)
```

`bindFunction()` used to turn every parameter type it did not know into a number, so a function taking a structure could not be called (`Function not found: setMode(mode); there is setMode(number)`). A structure bound with `bindStruct()` is now recognised, by value (`"mode"`) or by pointer (`"mode *"`); the function receives its address. → [bindFunction()](docs/details.md#bindfunction)

### 🔗 Load errors that name the missing bindings

```cpp
ScriptExecutable exec = createExecutableFromBuffer(buf, size);
if (!exec.isExeExists())
   printf("%s\n", lastLoadError());   // missing binding: led16, show16()
```

Loading a saved binary in a program that has not bound some of its names used to report only one of them, on the console. The loader now lists every missing binding, once each, functions with `()`, and the new `lastLoadError()` gives that text (or `not a valid binary: ...`, or the out-of-memory message) to a sketch that wants to show it itself; `""` after a load that worked. [LoadScriptBinary](examples/LoadScriptBinary) prints it. → [Saving executables](docs/details.md#saving-executables)

### 🎛️ Parameters for a script run as a task

```c
void countTask(int times, float pause) { ... }
```

```cpp
Arguments args;
args.add(5);
args.add(0.5f);
exec.executeAsTask("countTask", &args);
```

`executeAsTask()` can now give the function its parameters, as `execute(name, &args)` does: an `Arguments` list (ints and floats keep their type; a string, structure or array goes by address, to a `char *` or pointer parameter) or a raw `int32_t[]`. Up to 6 values, copied before the call returns; the existing `executeAsTask(name, ...)` is unchanged. [TaskPointerParameters](examples/TaskPointerParameters) passes a string, an array and a structure by address, [TaskParameters](examples/TaskParameters) starts functions from commands typed in the Serial Monitor, and [matouch/BouncingBalls](examples/matouch/BouncingBalls) takes the number of balls as `main(int n)`'s parameter. → [Parameters for a task](docs/details.md#parameters-for-a-task)

### 📄 Variables filled from JSON, as in v1

```c
json dp.value as int g2;
json "name" as char label[16];
json "speed" as int speed = 50;
```

```cpp
#include <ArduinoJson.h>
exec.execute("main", "{\"dp\":{\"value\":6},\"name\":\"first run\"}");
```

v1's `json` declarations and `execute(name, json)` work again, with v1's unquoted paths, plus `executeOnly(name, json)` and `updateJson(json)`. The support comes on by itself when the sketch includes `<ArduinoJson.h>` (6 or 7). Compared with v1, each variable is written at its own size (a `uint8_t` used to get 4 bytes, overwriting its neighbours), a string is cut to its array and ended, a JSON array fills an array, `ffloat` works, a quoted path can index an array (`"list.1"`), and a key the document lacks leaves its variable alone. Saved binaries record each variable's size; older ones still load. → [Filling variables from JSON](docs/details.md#filling-variables-from-json), [JsonInput](examples/JsonInput)

### 🔄 New settings for a running script

A script running as a task sees the values `updateJson()` writes at its next read of each variable. [JsonLiveSettings](examples/JsonLiveSettings) shows how to apply several settings at once, between two frames, with a function the script calls at the top of its loop. → [Changing the settings of a running script](docs/details.md#changing-the-settings-of-a-running-script)

### 🐛 printfln with many values

Found while writing that example, both fixed:
- the 7th value and those after it never reached a called function: their stores were removed by the optimizer as never read (`printfln` with 8 values printed garbage for the last two);
- a string passed as the 4th or 5th value after the format arrived as one byte of its address, and `%s` crashed the board.

- a script function whose name contains `Args` (`withArgs()`) was taken for a printf-like one and matched any function starting the same way (`withJson()`: *Function already declared*).

The other scripts compile to exactly the same code as before.

### 🕹️ v1's display-icon script runs

`sc_examples/dsiplayicon.sc`, which v1 itself rejected, compiles and runs: a `uint8_t` array now goes to a `char *` parameter as in C (tried when nothing matches exactly), and a `CRGB` array to a `CRGB *` parameter (its call signature used to read `void *`). The new [DisplayIcon](examples/DisplayIcon) example runs it; its first 100 frames, from the emulated ESP32, are in [dsiplayicon.gif](examples/DisplayIcon/dsiplayicon.gif), and a real esp32 computes the same frames (same checksums). "Function not found" messages are no longer cut short on long signatures.

### 📖 Arguments, JSON variables or bound variables?

A new README section compares the three ways of giving values to a script: where each value lives, when a change reaches the script, what the script's writes do, and what each costs, measured on an esp32 (a call with 3 arguments 6.1 µs, with a 3-key JSON 112 µs, a bound variable nothing to pass). It also explains what happens when your C++ code changes a bound variable while the script runs (seen at the script's next read; declare it `volatile`). → [Arguments, JSON variables or bound variables?](docs/details.md#arguments-json-variables-or-bound-variables)

### 🐛 Unsized arrays

An array bound or declared without a size (`bindVariable("CRGB", "leds", "[]", leds)`, `external CRGB leds[];`) was taken for a pointer and dereferenced when indexed, since pointers are, and crashed at the first `leds[i] = ...`. It is an array again. The README's `bindVariable()` reference now says how an array and a pointer are each bound.

### 🖥️ Examples for the ESP32-S3-Touch-LCD-7

[RainbowScript, BouncingBalls, GameOfLife, Mandelbrot and Tetris](examples/matouch) for the ESP32-S3-Touch-LCD-7, a 7-inch 800x480 RGB touch screen: each script draws straight into the screen's frame buffer. Run on the board, Tetris played with a USB keyboard. Tetris is a whole game in about 400 lines of script; the README shows frames from it and what it uses from the language. → [Tetris: a whole game in a script](README_GAMES.md#tetris-a-whole-game-in-a-script) [CreateTetrisBinary](examples/matouch/CreateTetrisBinary) compiles it and saves the binary to the microSD card, [ExecuteTetrisBinary](examples/matouch/ExecuteTetrisBinary) plays it from there: loaded in 3 ms instead of compiled in 9.9 s, run on the board. → [On the ESP32-S3-Touch-LCD-7](README_GAMES.md#on-the-esp32-s3-touch-lcd-7)

### 🕹️ MazeChase

[MazeChase](examples/matouch/MazeChase), a maze game for the ESP32-S3-Touch-LCD-7 in about 1100 lines of script: an orb, four drones with their own strategies, power cells, a bonus apple, score, lives, levels, and a demo that plays itself until Space is pressed. The README shows frames from it. → [MazeChase: a maze game with four hunters](README_GAMES.md#mazechase-a-maze-game-with-four-hunters)

### 🏁 NeonRacer and the GameLauncher

[NeonRacer](examples/matouch/NeonRacer), an anti-gravity race on a neon track drawn in perspective (curves, hills, boost pads, three rivals, 3 laps) with 3D ships (lit polygons, rolling in the turns), in about 1050 lines of script. [GameLauncher](examples/matouch/GameLauncher) lists the compiled games on the FFat partition and runs the one you pick, with Escape back to the menu; its `data` folder has Tetris, MazeChase and NeonRacer as binaries. The README says how to make the partition's image and write it. → [NeonRacer: a race in perspective](README_GAMES.md#neonracer-a-race-in-perspective), [GameLauncher: games from the FFat partition](README_GAMES.md#gamelauncher-games-from-the-ffat-partition)

### 🛸 XenoWing

[XenoWing](examples/matouch/XenoWing), a horizontal shoot'em up with pixel art in flash: an organic manta ship over an alien world in five parallax layers (a ringed planet, far mountains, a forest of strange trees, a crystal ridge, plants in front), waves of bio creatures, a boss, power-ups and spore bombs, in about 1250 lines of script. The art comes from a Python tool in the example and reaches the script through bound pointers. Its binary is in the GameLauncher, which carries the art too. → [XenoWing: a shoot'em up with real art](README_GAMES.md#xenowing-a-shootem-up-with-real-art)

### 🌍 ChromaQuest

[ChromaQuest](examples/matouch/ChromaQuest), three grey worlds made from public-domain NASA photographs (the Moon with the Earth rising, Mount Sharp on Mars, Saturn): a lantern drone shoots the colour thieves and catches their red, green and blue drops, and the script gives each colour back to the photograph, mixing its grey and its colour channel by channel every frame. About 1000 lines of script; in the GameLauncher too. → [ChromaQuest: colour back to three worlds](README_GAMES.md#chromaquest-colour-back-to-three-worlds)

### 🛠️ Assembly functions, as in v1

`__ASM__ int f(int a, int b) { "entry a1,32" "add a2,a2,a3" "retw.n" }`: a function in Xtensa assembly, called from the script like any other. It worked already; it is documented now (calling convention, variables through `l32r @_name` and bound ones through `movExt @_ext_name`, labels), with two examples, [AssemblyFunctions](examples/AssemblyFunctions) and [AssemblyGPIO](examples/AssemblyGPIO), and a fuzz regression against gcc. The assembler learned `min`, `max`, `minu`, `maxu`, `nsau`, `nsa`, `clamps`, `sext`, `mul16u`, `mul16s`, `memw`, `extw`, `isync`, `nop` and special registers by name (`rsr a2,ccount`), each checked byte for byte against GNU as. Fixed on the way: a label starting with `b` in an assembly function crashed the optimizer, and an assembler error now shows the line as written instead of its number in the generated code. → [Assembly functions](docs/details.md#assembly-functions-__asm__)

### 🎮 XenoWing: the ship moves while a key is held

A press used to set the ship going until the same key came again, so stopping at a given height was hard. The keyboard library only reported presses; with an optional release hook (`hid_keyboard_release_char`, see the README's keyboard section), the ship now moves while a direction is held and stops when it is let go, standalone and from the GameLauncher.

### 🧹 The compiler gives its memory back after each compile

After a compile, the parse tree, the tokens and their text, and the assembler's loop list stayed in the heap until the next compile: about 21 KB in some 600 small blocks after Tetris, scattered through the heap. With several compiles in a row, a script's code and data (which need one free block) could no longer find room: on the ESP32-S3, MazeChase, NeonRacer and XenoWing failed to load after Tetris had been compiled. They are freed as soon as the binary is made now (after a failed compile, the state stays until the next one: the error's position points into it), and a line the code generator dropped as a repeat is freed instead of leaked (a few hundred bytes per float-heavy script). Measured: after five Tetris compiles, the ESP32's free heap is 250.5 KB instead of 230.8 KB (QEMU esp32 and esp32-S3 alike), and the S3 compiles and loads all five matouch games in a row. The generated code is the same.

### 🐛 % in a float expression

`float f = 57 % 13;` was 57: in an expression computed as a `float`, `%` between ints gave its left value (there is no float remainder). It is the integer remainder now, then a float, as in C. `/` there still divides as floats, as before (the README says so). A new fuzz regression (`float_modulo`) checks it against gcc. Of the existing examples, only DisplayIcon used it (`sin(3.14 * (m % 100) / 50)`, which worked by luck: the sine repeats every 100).

### 🐛 == and != between unsigned values

`if (rand(400) == 0)`, `rand` returning a `uint32_t`, did not assemble: the compiler asked for `bneu`/`bequ`, which Xtensa doesn't have (equality doesn't depend on the sign). They are `bne`/`beq` now; `<` and `>=` stay unsigned. A new fuzz regression (`unsigned_equality`) checks it against gcc.

### 🧱 PrismBreak, Escape in every game, GIFs

[PrismBreak](examples/matouch/PrismBreak), a brick breaker with patterned bevelled bricks, a scrolling diamond background, capsules (wider paddle, three balls, slower ball, a life) and five layouts, in about 1030 lines of script; its binary is in the GameLauncher. In every game Escape now gives the game up (in the launcher it comes back to the menu) and the arrows work as Z Q S D. The README shows each game moving: GIFs rendered frame by frame on the emulated ESP32-S3. → [PrismBreak: a brick breaker](README_GAMES.md#prismbreak-a-brick-breaker)

### 🐛 Negative values in array initializers

`int dys[4] = {-1, 0, 1, 0};` stored 0 for the -1: each value of a global initializer was read from its own text, and `-1` is a minus sign over a number. Signs are now read, for integer and `float` arrays. Found by MazeChase, whose drones walked into walls; a new fuzz regression (`negative_initializers`) checks it against gcc.

### 🐛 Binary `&`

`if (bits & 1)` crashed the compiler (an assertion) and `x = a & 3` did not compile: a single `&` was only read as an address-of. It is now the bitwise and after an operand, as `|` already was the bitwise or. Like `|`, it binds like `*` (`a + b & 4` is `a + (b & 4)`). Found while writing Tetris; a new fuzz regression (`bitwise_and`) checks it against gcc. No script that compiled before changes.

### 🧭 Pointer bindings with the script's dimensions

`bindVariable("CRGB *", "leds", NULL, &ptr)`, the pointer form, now works with scripts that declare `external CRGB leds[96, 128];`: they read the pointer each time, then use their dimensions, so `leds[y, x]` and `leds[i]` both go where `ptr` points (the script's array declaration used to win, and it wrote over the pointer and the memory after it). Indexing a single value (`leds[i]` on `external CRGB leds;`) is now an error instead of writing that value whatever `i` was, and `leds[y, x]` without dimensions says to declare them.

### 📖 Binding an array or a pointer

A README section explains, with one example run on an esp32, how an array (`"CRGB"`, `"[]"`, its own address) and a pointer (`"CRGB *"`, the pointer variable's address) are bound, what the script does with each, and why binding an array as `"CRGB *"` crashes since 2.0.0. And `leds[3].red` on a `CRGB` (not supported) now says *Member does not exist* instead of an assertion that rebooted the board. → [Binding an array or a pointer](docs/details.md#binding-an-array-or-a-pointer)

## 2.0.0 (2026-11-07)

The first tagged release of ESPLiveScript 2. Until now the library said 1.3.0, a number it inherited and never changed.

### 🏎️ Constant indexes cost nothing

A constant index is now part of the load or store instruction itself: `arr[3]`, `q[1]` through a pointer, `parts[2].h` and `p[2].x` through a struct pointer each compile to one instruction (`l32i a2,a6,12`) instead of computing `index × size` at run time. And a structure passed by value no longer copies its padding bytes. Measured on an esp32 at 240MHz, 20000 calls each ([the bench](docs/details.md#constant-indexes-and-structure-copies)):

|Code|Before|2.0.0| |
|:----|----:|----:|:----|
|struct fields through a pointer, constant indexes|6.20ms|**3.10ms**|2.0× faster|
|array cells with constant indexes|8.29ms|**5.36ms**|1.55× faster|
|calls passing a structure by value|2.52ms|**2.27ms**|10% faster|

The benchmarks of the [Performance](docs/details.md#performance) section compile to exactly the same code as before (they use none of this) and run at the same speed, to the microsecond.

### 🖨️ `%f` in a script's `printf`

`printfln("x = %.2f", x)` now prints the float. A float passed as the first value after the format arrived as nothing at all, and the floats after it were read by C's `%f` as a double, so neither printed right. Widths, precisions, `%e` and `%g` work too.

### 🔎 "Function not found" says why

```
error   : Function not found: setTag(P *, number); there is setTag(P *, char)
error   : Function not found: blink(number); no function has that name
error   : Function not found: make() can't give a structure: functions can't return one yet
```

The message shows what the call asked for and the functions of that name that exist, with their parameter types, in `showCompileError()` and `lastCompileError()` alike. → [Calling a function the wrong way](docs/details.md#calling-a-function-the-wrong-way)

### ⌨️ A USB keyboard driving a script

[KeyboardTest](examples/KeyboardTest), confirmed on an ESP32-S3 with a real keyboard: every key runs the script's `keyboard()` function, reading the keyboard library's own `key_return` structure through `BIND_STRUCT`. The README walks through it, including the few lines the keyboard library needs. → [A USB keyboard driving a script](docs/details.md#a-usb-keyboard-driving-a-script)

### 🧪 Tests in minutes, not hours

QEMU doesn't stop by itself when a test program ends, and the fuzzer and the effects check waited out their whole timeout every time (20 s per fuzzed program, 300 s per effect). They now stop it as soon as the program is done: 40 fuzzed programs in 12 s instead of over 100 s, the whole effects check in 14 s instead of about 5 minutes. The `fib()` timing check runs with QEMU's `-icount`, so it no longer fails when the computer is busy.

### 📦 Release

Version 2.0.0, tagged `v2.0.0`. The library sits at the root of the repository, and its `library.properties` follows the Arduino Library Manager rules (an old scratch sketch moved from `examples/` to `extras/`).

### 🧩 Structures, the whole way

Structures now behave like C's, in the script and across the border with your sketch:

```c
void step(ball *b)            // by pointer: b->x, b[i].x
{
   b->x = b->x + b->dx;
}

int distance2(ball b, int x)  // by value: the function gets its own copy
{
   b.x = b.x - x;
   return b.x * b.x;
}

step(&balls[2]);              // &variable, &array[i], &variable.field
```

- **Function arguments**: by value or by pointer, with `->`, `&` and `*`.
- **C memory layout**: fields are aligned exactly as the ESP32 compiler aligns them, so a script and your sketch read the same bytes.
- **`bindStruct()`**: define a structure once in your sketch and every script knows it. Bind variables or arrays of that type and the script works directly on your sketch's data.
- **`BIND_STRUCT()`**: the same for a structure from a library's header (the USB keyboard's `key_return`, the C library's `struct tm`): its definition is made from the C type and checked against C's layout.
- **Your sketch can call a script function with a pointer to its own structure**, e.g. a keyboard handler `void keyboard(key_event *k)`.
- Pointer fixes on the way: a pointer passed as the first argument (or declared as a local) was overwritten by `p[i] = v`, and reading `*p` gave the wrong value.

Every case is checked against the same code compiled by GCC on an emulated ESP32. → [Structures](docs/details.md#structures)

### 🗂️ A script scheduler, like v1's `scriptRuntime`

Run several scripts at the same time, each on its own FreeRTOS task, and manage them by name:

```cpp
scriptScheduler.add("fire", fireScript);   // compile and register
scriptScheduler.run("fire");               // main() on its own task
scriptScheduler.pause("fire");             // ... restart(), kill(), remove()
scriptScheduler.list();
```

```
 #  name             state      CPU%   stack   code   data core prio  function
 1  busy             running    82.1    7296    176     32    1    1  main
 2  blink            running     0.0    7336     64     24  any    1  main
    core 0 load 0.0%   core 1 load 83.7%
```

`list()` shows what every script is doing and **how much CPU it uses**, measured by FreeRTOS itself, with each core's load. It is FreeRTOS all the way down (tasks, suspend/resume/delete, a mutex, run-time statistics) and uses no STL. → [The script scheduler](docs/details.md#the-script-scheduler), [SchedulerDemo](examples/SchedulerDemo)

### 🚨 Compile errors you can show

```cpp
ScriptExecutable exec = parseScript(script);
if (exec.isExeExists())
   exec.execute("main");
else
   showCompileError();
```

```
error   : Expecting ;
line 5  :    a = a + 1;
             ^
```

`showCompileError()` prints the error with the line and a `^` where it was found; `lastCompileError()` gives you the message, line and position to put on a display or a web page. → [Checking for errors](docs/details.md#checking-for-errors), [CompileErrors](examples/CompileErrors)

### ⚡ Much faster code

The compiler now keeps loop constants and array addresses in registers, moves work out of loops, compiles `a && b` as short-circuit branches like C, and only saves float registers around a call when it has to. Measured on an esp32 at 240MHz:

|Test|Before|Now|Native C++|
|:----|----:|----:|----:|
|Mandelbrot `float`|61.7ms|**41.9ms**|33.5ms|
|Mandelbrot `ffloat`|49.3ms|**31.5ms**|30.0ms (fixed point)|
|Game of Life 128x128, per generation|13.7ms|**7.13ms**|5.95ms|
|60 bouncing balls `ffloat`|7.04ms|**6.86ms**|7.02ms (fixed point)|

Scripts now run at 1 to 1.3 times the time of gcc-compiled code, and the same pictures come out, checksum for checksum. → [Performance](docs/details.md#performance)

### 🧹 No more memory lost at each compile

Every successful compile used to lose about 300 bytes. Now compiling again and again keeps the free heap flat, and a large script needs about 20KB less heap while it compiles.

### 🐛 More bugs found and fixed

The differential fuzzer (random programs run through the compiler and as plain C) found three more miscompiles (in four failing programs), all fixed and kept as regression tests; a new frame-by-frame test covers float values kept across calls. → [Testing](docs/details.md#testing)

### 📚 New examples

[KeyboardTest](examples/KeyboardTest) (a USB keyboard driving a script, → [walkthrough](docs/details.md#a-usb-keyboard-driving-a-script)), [StructArguments](examples/StructArguments), [HostStructs](examples/HostStructs), [LibraryStruct](examples/LibraryStruct), [SchedulerDemo](examples/SchedulerDemo), [CompileErrors](examples/CompileErrors), [RainbowCompare](examples/RainbowCompare), [BouncingBallsCompare](examples/BouncingBallsCompare), [DirectGPIOSpeed](examples/DirectGPIOSpeed), and a [general purpose sample](docs/details.md#more-than-a-led-language) that has nothing to do with leds.
