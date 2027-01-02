# ESPLiveScript 2

Write a program as a text, give it to your ESP32, and it runs: the board compiles it itself. No re-flash to change what the program does.

A script is written in a language close to C. It can use the variables and the functions of your sketch, and your sketch can call the functions of the script. So the sketch keeps what belongs to the board (the pins, the screen, Wi-Fi, your libraries) and the script holds what you want to change often: an animation, a rule, a game, a menu.

```c
void main()
{
   for (int i = 1; i <= 5; i++)
   {
      printfln("%d times 7 is %d", i, i * 7);
   }
}
```

Works on the ESP32, the ESP32-S2 and the ESP32-S3, as an Arduino library; and on the ESP32-S31, a RISC-V chip, in an ESP-IDF project ([what to know about it](docs/details.md#risc-v-the-esp32-s31)).

This page teaches how to use it, step by step. How the compiler works inside, how fast it is and how it is tested is in [docs/details.md](docs/details.md).

## Contents

**The guide**

- [Installing](#installing)
- [1. A first script](#1-a-first-script)
- [2. When the script has a mistake](#2-when-the-script-has-a-mistake)
- [3. Calling a function of the script](#3-calling-a-function-of-the-script)
- [4. Linking a variable of the sketch](#4-linking-a-variable-of-the-sketch)
- [5. Linking a function of the sketch](#5-linking-a-function-of-the-sketch)
- [6. A whole program: the sketch has the hands, the script decides](#6-a-whole-program-the-sketch-has-the-hands-the-script-decides)
- [7. A script that runs by itself](#7-a-script-that-runs-by-itself)
- [8. The language by example](#8-the-language-by-example)
- [What is not as in C](#what-is-not-as-in-c)
- [A new program in six questions](#a-new-program-in-six-questions)

**More you can do**

- [Structures shared with the sketch](#structures-shared-with-the-sketch)
- [Settings sent as JSON](#settings-sent-as-json)
- [Leds: CRGB](#leds-crgb)
- [A script function called on an event](#a-script-function-called-on-an-event)
- [Tasks started by the script](#tasks-started-by-the-script)
- [Several scripts, managed by name](#several-scripts-managed-by-name)
- [Keeping a compiled script](#keeping-a-compiled-script)
- [Macros, #if and sizeof](#macros-if-and-sizeof)
- [Finding a write outside an array](#finding-a-write-outside-an-array)
- [The ESP32-S3's vector instructions](#the-esp32-s3s-vector-instructions)
- [The network, applications with buttons, shaders](#the-network-applications-with-buttons-shaders)

**Looking things up**

- [The examples, explained](#the-examples-explained)
- [Reference: the language](#reference-the-language)
- [Reference: what the sketch calls](#reference-what-the-sketch-calls)
- [Known limits](#known-limits)
- [Going deeper](#going-deeper)

---

# The guide

Each step is a complete sketch that you can run: they are in [examples/Guide](examples/Guide) (in the Arduino IDE: File > Examples > ESPLiveScript2 > Guide). The outputs shown are what each one really prints.

## Installing

- **Arduino IDE**: download this repository (Code > Download ZIP), then Sketch > Include Library > Add .ZIP Library. Or clone it into your `Arduino/libraries` folder.
- **PlatformIO**: `lib_deps = https://github.com/hpwit/new-parser`

Choose an ESP32, ESP32-S2 or ESP32-S3 board. Open the Serial Monitor at 115200 to see what the scripts print.

## 1. A first script

```cpp
#include "script_executable.h"

char script[] = R"EOF(
void main()
{
   for (int i = 1; i <= 5; i++)
   {
      printfln("%d times 7 is %d", i, i * 7);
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

```
1 times 7 is 7
2 times 7 is 14
3 times 7 is 21
4 times 7 is 28
5 times 7 is 35
```

What each part does:

| | |
|---|---|
| `#include "script_executable.h"` | brings the library in |
| `char script[] = R"EOF( ... )EOF";` | the script, as a text. `R"EOF(` and `)EOF"` are C++'s way to write a text of several lines as it is. The text could just as well come from a file, a web page or the serial port |
| `parseScript(script)` | compiles the text, on the board. What comes back, `exec`, is the program ready to run |
| `exec.isExeExists()` | true when the script compiled. When it is false there is nothing to run |
| `exec.execute("main")` | runs the function `main` of the script. Any function of the script can be run this way, by its name |
| `printfln(...)` | in the script: prints a line, like C's `printf`. Nothing to set up: it is always there |

To change what the program does, change the text and compile it again: the sketch stays the same.

## 2. When the script has a mistake

Here `totl` should be `total`:

```cpp
#include "script_executable.h"

char script[] = R"EOF(
void main()
{
   int total = 0;
   for (int i = 1; i <= 5; i++)
   {
      totl = total + i;
   }
   printfln("total: %d", total);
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
   else
   {
      showCompileError();
   }
}

void loop()
{
}
```

```
error   : Impossible to find variable declaration
line 7  :       totl = total + i;
                ^
```

`showCompileError()` prints what is wrong, the line, and a `^` under the place. Two things to know when reading it:

- **Lines are counted from the start of the text.** With `R"EOF(` followed by a new line, the script's first line is an empty line 1.
- **A missing `;` is noticed at the next statement**, so the error points at the line after the one that lacks it.

To show the error somewhere else (a screen, a web page), `lastCompileError()` gives its parts: `message`, `line`, `position`, `sourceLine`.

## 3. Calling a function of the script

A script is not only a `main`. The sketch can call any of its functions, give it values, and read what it returns.

```cpp
#include "script_executable.h"

char script[] = R"EOF(
int add(int a, int b)
{
   return a + b;
}

int biggest(int a, int b, int c)
{
   int m = a;
   if (b > m)
   {
      m = b;
   }
   if (c > m)
   {
      m = c;
   }
   return m;
}
)EOF";

void setup()
{
   Serial.begin(115200);

   ScriptExecutable exec = parseScript(script);
   if (!exec.isExeExists())
   {
      showCompileError();
      return;
   }

   Arguments args;
   int32_t result = 0;

   args.add(20);
   args.add(22);
   exec.execute("add", &args, &result);
   Serial.printf("add(20, 22) = %d\n", (int)result);

   args.clear();
   args.add(4);
   args.add(9);
   args.add(7);
   exec.execute("biggest", &args, &result);
   Serial.printf("biggest(4, 9, 7) = %d\n", (int)result);
}

void loop()
{
}
```

```
add(20, 22) = 42
biggest(4, 9, 7) = 9
```

| | |
|---|---|
| `Arguments args;` | the list of values for the call |
| `args.add(20);` | adds a value: a whole number, or a number with a point (`args.add(1.5f)`). They fill the function's parameters in order |
| `args.clear();` | empties the list, to use it again |
| `exec.execute("add", &args, &result);` | calls `add` with those values; what it returns is put in `result` |

Up to 6 values in a call. A function that returns a `float` gives it back as 4 bytes: read it with `float f; memcpy(&f, &result, 4);`.

## 4. Linking a variable of the sketch

Arguments are copies. To let the script work on a variable of the sketch itself (a sensor's value, a setting, a buffer of pixels), link it with `bindVariable()`, **before** `parseScript()`.

```cpp
#include "script_executable.h"
#include "binding.h"

int level = 3;       // a number of the sketch
int samples[8];      // an array of the sketch

char script[] = R"EOF(
void fill()
{
   for (int i = 0; i < 8; i++)
   {
      samples[i] = i * level;
   }
}

void raise()
{
   level = level + 1;
}
)EOF";

void show()
{
   Serial.printf("level %d, samples:", level);
   for (int i = 0; i < 8; i++)
   {
      Serial.printf(" %d", samples[i]);
   }
   Serial.println();
}

void setup()
{
   Serial.begin(115200);

   bindVariable((char *)"int", (char *)"level", NULL, (void *)&level);
   bindVariable((char *)"int", (char *)"samples", (char *)"[8]", (void *)samples);

   ScriptExecutable exec = parseScript(script);
   if (!exec.isExeExists())
   {
      showCompileError();
      return;
   }

   exec.execute("fill");     // the script writes into the sketch's array
   show();

   exec.execute("raise");    // the script changes the sketch's number
   show();

   level = 10;               // the sketch changes it: the script sees 10
   exec.execute("fill");
   show();
}

void loop()
{
}
```

```
level 3, samples: 0 3 6 9 12 15 18 21
level 4, samples: 0 3 6 9 12 15 18 21
level 10, samples: 0 10 20 30 40 50 60 70
```

The script uses `level` and `samples` as if they were its own. They are the sketch's: what one side writes, the other reads.

`bindVariable()` takes four things:

```cpp
bindVariable((char *)"int", (char *)"samples", (char *)"[8]", (void *)samples);
//                   type          name in the script   size        where it is
```

| | A number | An array | A pointer |
|---|---|---|---|
| Type | `"int"`, `"float"`, `"uint8_t"`... | the type of one element: `"int"`, `"uint16_t"`, `"CRGB"` | the type with a star: `"uint16_t *"` |
| Size | `NULL` | `"[8]"`, or `"[]"` | `NULL` |
| Where it is | `(void *)&level` | `(void *)samples` (no `&`) | `(void *)&pointer` (the address of the pointer) |

- The name in the script can differ from the name in the sketch.
- The `(char *)` in front of each text only keeps the C++ compiler quiet.
- Link an array as an array and a pointer as a pointer: mixing them up crashes the board.
- A script may declare a linked variable itself, with the word `external` (`external int level;`). It is optional; it is the way to give a linked array two dimensions: `external CRGB leds[96, 128];` then `leds[y, x]`.

## 5. Linking a function of the sketch

A script cannot read a sensor or switch a pin by itself: the sketch does that. Link the sketch's functions with `bindFunction()`, before `parseScript()`, and the script calls them.

```cpp
#include "script_executable.h"
#include "binding.h"

const int LED_PIN = 2;

int readTemperature()            // a sensor would be read here
{
   static int degrees = 18;
   return degrees++;
}

void lamp(int on)
{
   digitalWrite(LED_PIN, on);
   Serial.printf("   lamp %s\n", on ? "on" : "off");
}

void waitMs(int ms)
{
   delay(ms);
}

char script[] = R"EOF(
void main()
{
   for (int i = 0; i < 6; i++)
   {
      int t = temperature();
      printfln("temperature %d", t);
      if (t > 20)
      {
         lamp(1);
      }
      else
      {
         lamp(0);
      }
      wait(200);
   }
}
)EOF";

void setup()
{
   Serial.begin(115200);
   pinMode(LED_PIN, OUTPUT);

   bindFunction((char *)"int", (char *)"temperature", NULL, (void *)readTemperature);
   bindFunction((char *)"void", (char *)"lamp", (char *)"int on", (void *)lamp);
   bindFunction((char *)"void", (char *)"wait", (char *)"int ms", (void *)waitMs);

   ScriptExecutable exec = parseScript(script);
   if (exec.isExeExists())
   {
      exec.execute("main");
   }
   else
   {
      showCompileError();
   }
}

void loop()
{
}
```

```
temperature 18
   lamp off
temperature 19
   lamp off
temperature 20
   lamp off
temperature 21
   lamp on
temperature 22
   lamp on
temperature 23
   lamp on
```

`bindFunction()` takes four things:

```cpp
bindFunction((char *)"void", (char *)"lamp", (char *)"int on", (void *)lamp);
//                   what it returns  name in the script  what it takes   the function
```

| | |
|---|---|
| What it returns | `"void"`, `"int"`, `"float"`, `"uint32_t"`, `"char *"`, `"CRGB"`... |
| Name in the script | any name: here the sketch's `readTemperature` is `temperature` in the script |
| What it takes | the types, separated by commas: `"int,int,float"`. Names may be added for the reader, `"int x,int y"`. `NULL` for a function that takes nothing. A text is `"char *text"` |
| The function | its name, with `(void *)` in front |

Two habits that save trouble:

- **Write a small function of your own for each thing the script may do**, as `lamp()` and `waitMs()` above, instead of linking a library's function directly. You choose the name and the types, and the script can only do what you offer.
- **Give the script a way to wait.** A script that loops has no `delay()` unless you link one. It will need it in step 7.

## 6. A whole program: the sketch has the hands, the script decides

A night light: the sketch reads a light sensor and switches a lamp; the script holds the rule. The rule keeps something in mind between two calls (is the lamp on? how many times was it switched?), so the script has variables of its own.

```cpp
#include "script_executable.h"
#include "binding.h"

const int LED_PIN = 2;

int light = 100;            // what the light sensor reads; the sketch keeps it up to date
int threshold = 40;         // a setting

void lamp(int on)
{
   digitalWrite(LED_PIN, on);
   Serial.printf("   lamp %s\n", on ? "ON" : "off");
}

char script[] = R"EOF(
int lampOn = 0;
int switches = 0;

void start()
{
   lampOn = 0;
   switches = 0;
   lamp(0);
}

void step()
{
   if (lampOn == 0 && light < threshold - 5)
   {
      lampOn = 1;
      switches++;
      lamp(1);
   }
   if (lampOn == 1 && light > threshold + 5)
   {
      lampOn = 0;
      switches++;
      lamp(0);
   }
}

int count()
{
   return switches;
}
)EOF";

ScriptExecutable *brain = NULL;

void setup()
{
   Serial.begin(115200);
   pinMode(LED_PIN, OUTPUT);

   bindVariable((char *)"int", (char *)"light", NULL, (void *)&light);
   bindVariable((char *)"int", (char *)"threshold", NULL, (void *)&threshold);
   bindFunction((char *)"void", (char *)"lamp", (char *)"int on", (void *)lamp);

   static ScriptExecutable exec = parseScript(script);
   if (!exec.isExeExists())
   {
      showCompileError();
      return;
   }
   brain = &exec;
   brain->execute("start");          // once: the script's variables are set up
}

void loop()
{
   static int minute = 0;
   if (brain == NULL || minute >= 12)
   {
      return;
   }
   // the evening comes, then the morning (a real sketch would read a sensor)
   const int evening[12] = {100, 70, 50, 38, 30, 20, 10, 30, 42, 50, 70, 100};
   light = evening[minute];
   Serial.printf("light %d\n", light);

   brain->executeOnly("step");       // each time: the script goes on from where it was

   minute++;
   if (minute == 12)
   {
      int32_t result = 0;
      brain->executeOnly("count", &result);
      Serial.printf("the lamp was switched %d times\n", (int)result);
   }
   delay(200);
}
```

```
   lamp off
light 100
light 70
light 50
light 38
light 30
   lamp ON
light 20
light 10
light 30
light 42
light 50
   lamp off
light 70
light 100
the lamp was switched 2 times
```

Three things are new here, and they are the ones that matter most in a real program:

- **`execute()` or `executeOnly()`.** `execute()` first puts the script's variables back to their starting values (`lampOn = 0`, `switches = 0`), then calls the function. `executeOnly()` only calls the function: the variables keep what they had. So: `execute()` once to start, `executeOnly()` for every call after that. With `execute("step")` in `loop()`, the script would forget at each call that the lamp is on.
- **`static ScriptExecutable exec`.** The compiled script must still be there when `loop()` uses it, so it is declared `static` (or outside any function) and reached through a pointer. A `ScriptExecutable` cannot be copied.
- **The roles.** The sketch owns `light`, `threshold` and `lamp()`. The rule (switch on under 35, off above 45, so that the lamp does not flicker around 40) is in the script: it can be changed, sent over Wi-Fi or stored in a file, and compiled again without touching the sketch.

## 7. A script that runs by itself

So far a script ran while the sketch waited for it. `executeAsTask()` starts a function of the script and comes back at once: the script runs beside `loop()`.

```cpp
#include "script_executable.h"
#include "binding.h"

void waitMs(int ms)
{
   delay(ms);
}

char script[] = R"EOF(
void main()
{
   int beat = 0;
   while (true)
   {
      beat++;
      printfln("script: beat %d", beat);
      wait(1000);
   }
}
)EOF";

ScriptExecutable *worker = NULL;

void setup()
{
   Serial.begin(115200);

   bindFunction((char *)"void", (char *)"wait", (char *)"int ms", (void *)waitMs);

   static ScriptExecutable exec = parseScript(script);
   if (!exec.isExeExists())
   {
      showCompileError();
      return;
   }
   worker = &exec;
   worker->executeAsTask("main");     // returns at once: main() runs beside the sketch
}

void loop()
{
   static int turn = 0;
   if (worker == NULL || turn > 5)
   {
      return;
   }
   delay(2500);
   turn++;
   Serial.printf("sketch: turn %d of loop()\n", turn);
   if (turn == 2)
   {
      Serial.println("sketch: pause");
      worker->pause();
   }
   if (turn == 3)
   {
      Serial.println("sketch: restart");
      worker->restart();
   }
   if (turn == 5)
   {
      Serial.println("sketch: kill");
      worker->kill();
   }
}
```

```
script: beat 1
script: beat 2
script: beat 3
sketch: turn 1 of loop()
script: beat 4
script: beat 5
sketch: turn 2 of loop()
sketch: pause
sketch: turn 3 of loop()
sketch: restart
script: beat 6
script: beat 7
script: beat 8
sketch: turn 4 of loop()
script: beat 9
script: beat 10
sketch: turn 5 of loop()
sketch: kill
sketch: turn 6 of loop()
```

| | |
|---|---|
| `executeAsTask("main")` | starts `main()` of the script on its own and returns at once |
| `pause()` | stops it where it is |
| `restart()` | lets it go on from there (it carried on at beat 6) |
| `kill()` | stops it for good |
| `isRunning()`, `isPaused()` | where it is |

> A script that loops for ever **must wait now and then**, by calling a function of the sketch that waits (the `wait()` linked above). Without it the board restarts after a few seconds.

A function started this way can take values too: `executeAsTask("count", &args)`. A linked variable is the simple way to talk to a running script: the sketch writes `brightness`, the script reads it at its next turn.

## 8. The language by example

One script that uses most of what the language has. Read it with its output below.

```c
#define SIZE 5

const int LIMIT = 12;
enum Mood { CALM, BUSY = 10, FULL };

int squares[SIZE];
float prices[] = {1.5, 2.25, 4.0};
char *names[] = {"red", "green", "blue"};

struct Counter
{
   int value;
   int step;
   void next()
   {
      value = value + step;
   }
};

Counter counters[2] = {{0, 1}, {100, 10}};

int twice(int n)
{
   return n * 2;
}

float average(float a, float b)
{
   return (a + b) / 2;
}

char *word(int n)
{
   if (n > LIMIT)
   {
      return "big";
   }
   return "small";
}

void main()
{
   // numbers and loops
   for (int i = 0; i < SIZE; i++)
   {
      squares[i] = i * i;
   }
   int sum = 0;
   for (s in squares)
   {
      sum += s;
   }
   printfln("sum of the squares: %d (%s)", sum, word(sum));

   // floats
   float total = 0;
   for (p in prices)
   {
      total += p;
   }
   printfln("total %.2f, average of the first two %.3f", total, average(prices[0], prices[1]));

   // texts
   for (n in names)
   {
      printf("%s ", n);
   }
   printfln("");

   // a structure with a function of its own
   for (int i = 0; i < 3; i++)
   {
      counters[0].next();
      counters[1].next();
   }
   printfln("counters: %d and %d", counters[0].value, counters[1].value);

   // a choice among several
   Mood m = FULL;
   switch (m)
   {
   case CALM:
      printfln("calm");
      break;
   case BUSY:
   case FULL:
      printfln("busy or full (%d)", m);
      break;
   default:
      printfln("?");
   }

   // while, and the square
   int n = 1;
   while (twice(n) < 100)
   {
      n = twice(n);
   }
   printfln("doubling stops at %d; its square is %d", n, n^2);
}
```

```
sum of the squares: 30 (big)
total 7.75, average of the first two 1.875
red green blue 
counters: 3 and 130
busy or full (11)
doubling stops at 64; its square is 4096
```

What to take from it:

| In the script | |
|---|---|
| `#define SIZE 5`, `const int LIMIT = 12;`, `enum Mood { ... };` | three ways to name a number (`#define` does [more](#macros-if-and-sizeof)) |
| `int squares[SIZE];` | an array. `float prices[] = {1.5, 2.25, 4.0};` takes its size from its values |
| `char *names[] = {"red", "green", "blue"};` | texts are `char *`, here an array of three |
| `struct Counter { ... void next() { ... } };` | a structure groups values, and can have functions of its own that use them |
| `Counter counters[2] = {{0, 1}, {100, 10}};` | an array of structures, with its starting values |
| `int twice(int n)`, `char *word(int n)` | functions take and return numbers and texts. A function is written **above** the place that calls it |
| `for (s in squares)` | goes through an array, element by element |
| `sum += s;`, `beat++;` | on a line of their own |
| `printfln("%d %s %.2f", ...)` | prints whole numbers, texts and numbers with a point, as C's `printf` |
| `switch`, `case`, `default` | a choice among several values |
| `n^2` | the square: in this language `^` is the power (`n^3` the cube, and so on) |

## What is not as in C

Most of C works as you expect. These are the differences that bite:

| | |
|---|---|
| `^` is the power | `x^2` is x squared, `x^3` its cube. There is no xor. The power is a whole number, written or computed (`x ^ n`; between ints a negative one gives 0). It has the priority of `*` and is read from the left: `2 * x^2` is `(2 * x)^2`. Write `2 * (x^2)` |
| `++`, `--`, `+=`, `-=`... stand alone | `count++;` and `total += 3;` are lines of their own. `j = i++;` and `a = b = c;` are not possible |
| a conversion needs parentheses | `(int)(x)`, `(float)(a + b)`; not `(int)x` |
| `/` between whole numbers | gives a number with a point when the result goes into a `float`: `float f = 7 / 2;` is 3.5. `int q = 7 / 2;` is 3 |
| `&` and `\|` bind like `*`; `<<` and `>>` like `+` | `a + b & 4` is `a + (b & 4)`. Put parentheses when mixing them |
| `&&` and `\|\|` have the same priority | read from left to right: put parentheses when mixing them |
| one starting value a line | `int a = 1;` then `int b = 2;` (not `int a = 1, b = 2;`); `int a, b;` is fine |
| a function is written before it is used | or announced first: `int f(int a);` |
| no string library | no `strlen`, `strcpy`, `sprintf`: a text is read letter by letter with `s[i]`. `==` between two texts compares where they are, not their letters |
| `\n` in a text | is a new line as terminals and the network want it (carriage return and line feed): never write `\r\n` |
| an array declared in a function | is kept between calls, and shared by a function that calls itself |
| a structure | holds numbers, `char` and `char *`; not an array nor another structure. A function cannot return one: give it a pointer to fill |
| these words cannot be names | `from`, `import`, `then`, `and`, `or`, `as`, `json`, `override`, `external`, `define`, `abs`, `fabs`, `enum`, `const`, `do`, `switch`, `case`, `default` |

## A new program in six questions

1. **What does the board do?** Write those as small functions in the sketch: `lamp(on)`, `temperature()`, `show()`, `wait(ms)`.
2. **What do both sides share?** Variables of the sketch: a reading, a setting, a buffer of pixels.
3. **Link them**, before compiling: `bindFunction()` for each function, `bindVariable()` for each variable.
4. **Write the script**: its own variables, its functions, each above the ones that use it.
5. **Compile and check**: `parseScript()`, `isExeExists()`, `showCompileError()`.
6. **Run it** the way that fits:

| The script... | Use |
|---|---|
| does one thing and ends | `exec.execute("main")` |
| has functions the sketch calls again and again | `execute("start")` once, then `executeOnly("step")` |
| loops by itself | `executeAsTask("main")`, with a linked `wait()` in its loop |

---

# More you can do

Short introductions. Each has a complete example in `examples/`, and its full description in [docs/details.md](docs/details.md).

## Structures shared with the sketch

A structure of the sketch can be used by a script, with the same fields. `SCRIPT_STRUCT` declares it once for both sides:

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
   probe.count = probe.count + 1;
   for (int i = 0; i < 3; i++)
   {
      probes[i].average = probes[i].value / 8.0;
   }
}
)EOF";

void setup()
{
   bindStruct(sensor_definition);
   bindVariable((char *)"sensor", (char *)"probe", NULL, (void *)&probe);
   bindVariable((char *)"sensor", (char *)"probes", (char *)"[3]", (void *)probes);
   static ScriptExecutable exec = parseScript(script);
   exec.execute("main");
}
```

For a structure that comes from a library's header, `BIND_STRUCT(type, field1, field2...)` does the same. A script's functions take structures by value (`void f(ball b)`, a copy) or by pointer (`void f(ball *b)`, the caller's own). Examples: [HostStructs](examples/HostStructs), [LibraryStruct](examples/LibraryStruct), [StructArguments](examples/StructArguments).

## Settings sent as JSON

A web page, an MQTT message or a file can send new settings as a JSON text; the script says which of its variables each value fills:

```c
json "speed" as int speed = 50;       // 50 until a JSON has a "speed"
json dp.value as int g2;              // the number at dp.value
json "name" as char label[16];

void main()
{
   printfln("%s: speed %d, g2 %d", label, speed, g2);
}
```

```cpp
#include <ArduinoJson.h>               // switches the JSON support on
#include "script_executable.h"

exec.execute("main", "{\"speed\":80,\"dp\":{\"value\":6},\"name\":\"first run\"}");
```

`exec.updateJson(text)` only fills the variables, for a script that is running by itself. It needs the ArduinoJson library. Examples: [JsonInput](examples/JsonInput), [JsonLiveSettings](examples/JsonLiveSettings).

Which way to give a value to a script?

| | An argument | A JSON variable | A linked variable |
|---|---|---|---|
| The sketch gives it | at each call | as a text, when it wants | never: the script uses the sketch's own variable |
| A change reaches the script | at the next call | when `updateJson()` runs | at once |
| Best for | values that change at every call | settings that arrive as text | what both sides use all the time |

## Leds: CRGB

The colour type of led libraries is part of the language: `CRGB(red, green, blue)`, with its parts `red`, `green` and `blue`. Link your led buffer and your library's functions like any others:

```cpp
CRGB ledsBuffer[256];
CRGB scriptHsv(int hue, int sat, int val) { return CHSV(hue, sat, val); }   // with FastLED
void scriptShow() { FastLED.show(); }

bindVariable((char *)"CRGB", (char *)"leds", (char *)"[256]", (void *)ledsBuffer);
bindFunction((char *)"CRGB", (char *)"hsv", (char *)"int,int,int", (void *)scriptHsv);
bindFunction((char *)"void", (char *)"show", NULL, (void *)scriptShow);
```

```c
void main()
{
   int k = 0;
   while (true)
   {
      for (int i = 0; i < 16; i++)
      {
         for (int j = 0; j < 16; j++)
         {
            leds[j * 16 + i] = hsv(i + j + k, 255, 255);
         }
      }
      leds[0].red = 255;
      k++;
      show();
   }
}
```

Examples: [BouncingBalls](examples/BouncingBalls), [DisplayIcon](examples/DisplayIcon), [GameOfLife](examples/GameOfLife), [ProceduralEffects](examples/ProceduralEffects).

## A script function called on an event

A key pressed, a pin that changes, a message that arrives: the sketch's handler calls a function of the script with `executeOnly()`, so that the script's variables keep their values from one event to the next.

```cpp
ScriptExecutable *keys = NULL;      // set in setup(), as in step 6

void onKey(char c)                  // your handler, called by a library
{
   lastKey = c;                     // a linked variable
   if (keys != NULL)
   {
      keys->executeOnly("keyboard");
   }
}
```

Every script also has a variable `_handle_`, itself: it can hand it to a function of the sketch that will call it back later, from a pin's interrupt for instance. Examples: [KeyboardCallback](examples/KeyboardCallback), [KeyboardTest](examples/KeyboardTest) (a USB keyboard on an ESP32-S3), [PinInterrupt](examples/PinInterrupt).

## Tasks started by the script

A script can run several of its own functions at once:

```c
int counter = 0;

void worker(int id)
{
   for (int i = 0; i < 1000; i++)
   {
      lock(0);
      counter = counter + 1;
      unlock(0);
   }
}

int main()
{
   int t1 = startTask(worker, 1);
   int t2 = startTask(worker, 2);
   waitTask(t1);
   waitTask(t2);
   printfln("counter = %d", counter);    // 2000
   return 0;
}
```

| | |
|---|---|
| `int startTask(f, arg)` | runs `f(arg)` beside the rest; `f` is a function of the script, `void f(int)`. Its number, or -1 |
| `int startTaskOn(f, arg, core, priority, stack)` | the same on a chosen core, at a priority, with a stack size in bytes |
| `waitTask(t)`, `int taskRunning(t)`, `stopTask(t)` | waits for it, asks whether it runs, stops it |
| `lock(n)`, `unlock(n)` | 8 locks (0 to 7): one task at a time between the two |

Up to 8 at once; they stop when the script ends.

## Several scripts, managed by name

`scriptScheduler` (`script_scheduler.h`) keeps up to 8 scripts by name, each running by itself, and lists them with how much of the processor each takes:

```cpp
#include "script_scheduler.h"

scriptScheduler.add("fire", fireScript);     // compiles it under that name
scriptScheduler.add("blink", blinkScript);
scriptScheduler.run("fire");                 // its main(), by itself
scriptScheduler.run("blink");
scriptScheduler.list();                      // a table on the Serial Monitor
scriptScheduler.pause("fire");
scriptScheduler.restart("fire");
scriptScheduler.kill("blink");
scriptScheduler.remove("blink");
```

Example: [SchedulerDemo](examples/SchedulerDemo).

## Keeping a compiled script

A script can be compiled once, kept in a file, and run later without its text, even by another sketch:

```cpp
uint32_t size = 0;
uint8_t *binary = parseScriptToBinary(script, &size);
// ... write binary (size bytes) to a file, then free(binary);

// later, after the same bindVariable() and bindFunction() calls:
ScriptExecutable exec = createExecutableFromBuffer(buffer, size);
if (!exec.isExeExists())
{
   printf("cannot load: %s\n", lastLoadError());
}
```

The links are found again by their names when it is loaded: link the same names first. Examples: [SaveScriptBinary](examples/SaveScriptBinary), [LoadScriptBinary](examples/LoadScriptBinary).

## Macros, #if and sizeof

They work as in C. A macro is a text that takes the place of its call before the script is compiled: it costs nothing when the script runs.

**Small calculations**, one macro using others:

```c
#define MIN(a, b)        ((a) < (b) ? (a) : (b))
#define MAX(a, b)        ((a) > (b) ? (a) : (b))
#define CLAMP(x, lo, hi) MIN(MAX(x, lo), hi)
```

**Shortcuts and loops of your own.** `sizeof` is a size in bytes, so `COUNT(a)` is the number of elements of an array:

```c
#define W 32
#define H 24
#define PIXEL(x, y)      screen[(y) * W + (x)]
#define REPEAT(i, n)     for (int i = 0; i < (n); i++)
#define EACH_PIXEL(x, y) REPEAT(y, H) REPEAT(x, W)
#define COUNT(a)         (sizeof(a) / sizeof(a[0]))

uint16_t screen[W * H];
int values[] = {4, 8, 15, 16, 23, 42};

void main()
{
   EACH_PIXEL(i, j)
      PIXEL(i, j) = i + j;
   int sum = 0;
   REPEAT(k, COUNT(values))
      sum += values[k];
}
```

**On several lines**, with a `\` at the end of each but the last:

```c
#define SWAP(type, a, b) \
   {                     \
      type kept = a;     \
      a = b;             \
      b = kept;          \
   }
```

**Texts, any number of arguments, new names**: `#v` is the argument as a text, `...` takes all that remain, `##` makes one word of two:

```c
#define LOG(...) printfln(__VA_ARGS__)
#define SHOW(v)  printfln("%s = %d", #v, v)     // SHOW(a + 1); prints: a + 1 = 13

#define COUNTER(name)                  \
   int name##_count = 0;               \
   void name##_add(int n)              \
   {                                   \
      name##_count = name##_count + n; \
   }
COUNTER(coins)                                  // makes coins_count and coins_add()
```

**Parts of a script left out**, here the checks of a script that is finished:

```c
#define DEBUG 1

#if DEBUG
#define CHECK(test) if (!(test)) printfln("wrong: %s", #test)
#else
#define CHECK(test)
#endif
```

Three things to watch:

- **Put parentheses** around each parameter and around the whole: with `#define DOUBLE(x) x * 2`, `DOUBLE(a + 1)` is `a + 1 * 2`.
- **An argument used twice is computed twice**: `MAX(f(1), 2)` can call `f` two times.
- `^` is the power in a macro too.

They work in shaders and vector functions as well. A mistake is shown where the macro is called. The rules in full: [the # lines](docs/details.md#define-if-and-the-other--lines), [sizeof](docs/details.md#sizeof).

## Finding a write outside an array

Put `safe_mode` as the script's first line while you look for such a mistake. A write outside an array then stops the script and says where, and `execute()` returns `false`:

```c
safe_mode
int table[10];

void main()
{
   for (int i = 0; i < 20; i++)
   {
      table[i] = i;
   }
}
```

```
Execution error: index 10 is out of bounds for array 'table' (size 10)
```

Example: [SafeMode](examples/SafeMode).

## The ESP32-S3's vector instructions

The ESP32-S3 has instructions that work on 8 numbers of 16 bits at once (its vector unit, called PIE). A script uses them in two ways, on that chip only: a vector function for arrays of numbers, a shader for pictures. The compiler writes the instructions.

**A vector function**, for arrays of numbers. It is written like any function, with the word `vector` before it; the compiler writes the vector instructions. It works on 8 numbers, what a vector register holds: each `vint16` parameter is 8 numbers of an `s_int` array, and giving one a value writes them. An `int` parameter is a plain int. For numbers with a point there is `vffloat`, further down.

```c
s_int x[1024];
s_int y[1024];
s_int total[1024];

// 8 numbers of sum = 8 of a + 8 of b, stopping at 32767 and -32768 instead
// of wrapping round
vector void addSat(vint16 a, vint16 b, vint16 sum)
{
   sum = a + b;
}

// out = a * k / 256: the product keeps its 32 bits before the shift
vector void scale(vint16 a, vint16 out, int k)
{
   out = a * k >> 8;
}

// the largest of a: a static vint16 keeps its value from 8 numbers to the next
vector int largest(vint16 a)
{
   static vint16 best = -32768;
   best = vmax(best, a);
   return hmax(best);                      // the largest of its 8, at the end
}
...
addSat(x, y, total);                       // as it is declared: the first 8 numbers
addSat(&x[8], &y[8], &total[8]);           // the next 8

vloop(1024, addSat, x, y, total);          // 1024 numbers, 8 at a time
vloop(1024, scale, x, total, 77);
int m = vloop(1024, largest, x);
```

Called as it is declared, the function computes 8 numbers. `vloop(count, name, ...)` runs it over `count` numbers, with the loop inside the vector code: that is the fast way. A loop of your own around 8-number calls gives the same numbers but pays a call for every 8 (on an ESP32-S3, 1024 numbers: about 50 µs that way, 5 µs with `vloop`, 100 µs as a plain loop).

| In a vector function | |
|---|---|
| `+` `-` | stop at 32767 and -32768 |
| `a * b`, `a * b >> n`, `a >> n`, `a << n` | `a * b >> n` keeps the whole product before the shift |
| `&` `\|` `~`, `<` `>` `==` `<=` `>=` `!=` | a comparison gives all ones where it is true |
| `sel(mask, a, b)`, `vmin`, `vmax`, `clamp(v, low, high)`, `vabs` | `sel` is the `if`: `a` where the mask is set, `b` elsewhere |
| `static vint16 v = start;` | kept from 8 numbers to the next: from one call to the next, and a `vloop` starts it again |
| `return` with `hmax(v)`, `hmin(v)`, `hsum(v)` | in a `vector int`: the largest, the smallest, the sum of the 8 numbers of a static |
| `lanes(a, b, c, d, e, f, g, h)` | 8 different ints, one for each of the 8 numbers |
| `swap(v, n)` | neighbouring groups of `n` numbers exchanged (`n` is 1, 2 or 4) |
| `complex(re, im)`, `cmul(a, b, n)`, `cmulc(a, b, n)` | 4 complex numbers (re, im, re, im...); their product shifted right by `n` (`cmulc`: the conjugate of `a`) |

**Numbers with a point: `vffloat`.** 8 numbers written like floats; the compiler does the scaling. Each is 16 bits, 256 for 1: from -128 to 127.996 in steps of 1/256 (an `ffloat`, the script's own number with a point, is 32 bits). A `vffloat` parameter is 8 numbers of an `s_int` array that holds 256 times each value; an `ffloat` parameter is a plain number, the same for the 8.

```c
// a curve: v * v / 2 - v / 4 + 2
vector void curve(vffloat v, vffloat result)
{
   result = v * v * 0.5 - v * 0.25 + 2;
}

// from q (k = 0) to p (k = 1)
vector void fade(vffloat p, vffloat q, vffloat result, ffloat k)
{
   result = p * k + q * (1 - k);
}

// the highest of an array: a `vector ffloat` returns a number with a point
vector ffloat highest(vffloat v)
{
   static vffloat best = -128;
   best = vmax(best, v);
   return hmax(best);
}
...
vloop(1024, curve, x, out);
vloop(1024, fade, x, y, out, 0.375);
ffloat top = vloop(1024, highest, x);
```

A whole number meeting a `vffloat` is converted for you; a `vffloat` given to a `vint16` is rounded down. To put a value in the array: `ffloat scaled = v * 256; int held = scaled; x[i] = held;`, and back: `ffloat v = x[i]; v = v / 256;`.

As in a shader there is no `if`, loop or division on a `vint16`; plain `int` statements are ordinary code, run once per call or per `vloop`. A script's arrays start on multiples of 16 bytes, which the vector instructions need: from the start of an array, or from a multiple of 8 numbers, with a count that is a multiple of 8, the function works on the arrays as they are. From anywhere else, or for another count, it gives the same numbers through a copy, slower. The reference is in [docs/details.md](docs/details.md#vector-functions-arrays-8-numbers-at-a-time).

**A shader**: a function of the script run for every pixel of a picture. Its values of type `vint16` are computed for 8 pixels at a time:

```c
shader uint16_t rings(vint16 x, int y)
{
   int dy = (y - cy) * 2;                  // an int: computed once for the row
   int dy2 = dy * dy;
   vint16 dx = x - cx;                     // a vint16: 8 columns at once
   vint16 d2 = dx * dx + dy2;              // the square of the distance to the middle
   vint16 turn = (d2 - t) & 255;           // 0 to 255, again and again: rings
   vint16 level = vabs(turn - 128) * 2;
   return rgb565(rgb(level, level, level));
}
...
shade(picture, 64, 24, rings);             // every pixel of a picture of 64 x 24
```

[ShaderArt](examples/ShaderArt) prints that picture as characters on the Serial Monitor, no screen needed. The [shaders guide](docs/shaders.md) goes from one colour to a plasma in eight steps.

| Example | What it shows | Measured on an ESP32-S3 |
|---|---|---|
| [PieSpeed](examples/PieSpeed) | how much faster: seven computations on 1024 numbers (sum, product, brightness, blend, distance, largest, count), each as a plain loop and as a vector function, in a table | 4 to 41 times faster (5 to 8 µs against 29 to 297 µs), the same results |
| [PieFfloat](examples/PieFfloat) | numbers with a point, 8 at a time (`vffloat`): a curve, a fade and the highest of an array, each against a plain loop on `ffloat` | 6 to 9 µs against 31 to 112 µs; the results differ by under 0.01, the precision of 16 bits |
| [PieVectors](examples/PieVectors) | the first one to read: a sum that stops at the ends, a product and the largest of an array of 1024 numbers, each as a vector function and as a plain loop; the function called for 8 numbers, and through `vloop` | vector functions 5 to 6 µs each, plain script 36 to 111 µs; the same results |
| [PieFFT](examples/PieFFT) | a Fourier transform (FFT) of 256 numbers of 16 bits, 4 complex numbers at a time, with vector functions (`cmulc`, `complex`, `swap`, `lanes`), and in plain script | vector functions 59 µs, plain script about 1 ms; the same 512 values |
| [ShaderArt](examples/ShaderArt) | a shader with `vint16`, its picture printed as characters, and the same picture one pixel at a time | 3.1 ms for 256 x 96 pixels; plain script 5.0 ms, the same pixels |

These instructions can also be written by hand, in an assembly function of the script (`__ASM__`), those the chip has for the Fourier transform included: [docs/details.md](docs/details.md#vector-instructions-in-assembly) has the list and the rules.

## The network, applications with buttons, shaders

Three families of functions that a sketch switches on for its scripts. Each has a guide of its own:

| | Switched on with | What a script gets | Read |
|---|---|---|---|
| **The network** | `#define USE_SCRIPT_NET` before the include (the sketch connects to Wi-Fi itself), and `#include "net.h"` in the scripts that use it. About 320 KB of flash, only in the sketches that switch it on | `netConnect()`, `netConnectTLS()`, `netSend()`, `netRecv()`, `netListen()`, `netUdp()`, `netPing()`... | [details](docs/details.md#the-network-tcp-tls-udp-ping), [NetHttpPing](examples/NetHttpPing), [NetTelnetChat](examples/NetTelnetChat), [NetUdp](examples/NetUdp) |
| **Applications with buttons** | `#define USE_SCRIPT_UI` before the include, and a few functions that tell the library how to draw on your screen | windows with buttons, labels, sliders, text boxes, lists, menus, pictures: `uiBegin()`, `uiButton()`, `uiOnPress()`, `uiRun()`... | [the widgets tutorial](docs/ui_tutorial.md): nine small applications, step by step |
| **Shaders** (ESP32-S3) | nothing | a function written once and run for every pixel of a picture, very fast | [the shaders guide](docs/shaders.md): from one colour to a plasma in eight steps |

![A calculator made of widgets](docs/ui/7_calculator.png)

Whole games written as scripts, from 400 to 5200 lines, have their own page: [README_GAMES.md](README_GAMES.md).

---

# Looking things up

## The examples, explained

All are in `examples/`, one folder each, ready to open in the Arduino IDE. In learning order:

**Start here**

| Example | What you learn from it |
|---|---|
| [Guide](examples/Guide) | the eight steps of the guide above, each a sketch with its output written at its top |
| [SimpleScript](examples/SimpleScript), [ScriptPrintf](examples/ScriptPrintf) | the shortest sketches: a script that prints |
| [CompileErrors](examples/CompileErrors) | two broken scripts and the three ways to see what is wrong |
| [TwoScripts](examples/TwoScripts) | two scripts one after the other, the first one's memory given back with `exec.free()` |

**Values in and out**

| Example | What you learn from it |
|---|---|
| [Factorial](examples/Factorial) | the sketch calls `fact()` three times with different values and prints each result |
| [CallScriptFunction](examples/CallScriptFunction) | the same with a plain array of values instead of `Arguments` |
| [StructsAndHostBindings](examples/StructsAndHostBindings) | a small script that uses linked functions and variables together |
| [KeyboardCallback](examples/KeyboardCallback) | a linked variable, and a function of the script called again on each event |
| [JsonInput](examples/JsonInput), [JsonLiveSettings](examples/JsonLiveSettings) | variables filled from a JSON text; new settings every 2 seconds for a script that runs by itself |

**The language**

| Example | What you learn from it |
|---|---|
| [SwitchCase](examples/SwitchCase) | `switch`: a small machine with states, cases that share their lines |
| [StringFunctions](examples/StringFunctions) | texts given to functions and returned by them |
| [ForInArrays](examples/ForInArrays) | `for (x in array)` over numbers, structures and texts |
| [StructArguments](examples/StructArguments) | structures given by value and by pointer, and the sketch calling a script function with its own structure |
| [HostStructs](examples/HostStructs), [LibraryStruct](examples/LibraryStruct) | a structure of the sketch, then one of a library, used by a script |
| [MemoryAllocator](examples/MemoryAllocator) | memory taken and given back by the script: `alloc()`, `free()` |
| [SafeMode](examples/SafeMode) | `safe_mode` catching a write outside an array |
| [FloatVsFfloat](examples/FloatVsFfloat) | the same sums with `float` and with `ffloat`, the fixed-point type |

**Running beside the sketch**

| Example | What you learn from it |
|---|---|
| [ExecuteAsTask](examples/ExecuteAsTask) | a script running by itself: started, paused, restarted, stopped |
| [TaskParameters](examples/TaskParameters) | script functions started with values typed in the Serial Monitor |
| [TaskPointerParameters](examples/TaskPointerParameters) | a text, an array and a structure given to a script that runs by itself |
| [SchedulerDemo](examples/SchedulerDemo) | three scripts managed by name, with the table of what each takes |
| [PinInterrupt](examples/PinInterrupt) | a pin that changes calls a function of the running script |
| [KeyboardTest](examples/KeyboardTest) | a USB keyboard on an ESP32-S3: each key runs a function of the script |

**Leds and pictures**

| Example | What you learn from it |
|---|---|
| [BouncingBalls](examples/BouncingBalls) | balls as structures with their own functions, drawn on a matrix of leds |
| [GameOfLife](examples/GameOfLife) | the Game of Life on a linked matrix with two dimensions |
| [DisplayIcon](examples/DisplayIcon) | small pictures moving over a rainbow, with a scrolling text |
| [ProceduralEffects](examples/ProceduralEffects) | plasma, fire, cells, a mandala and turning squares for a 128 x 96 matrix |
| [MultiEffectController](examples/MultiEffectController) | a real script of several hundred lines that switches between effects |
| [matouch](examples/matouch) | scripts for an 800 x 480 screen: rainbows, the Game of Life, Mandelbrot, shaders |
| [ShaderArt](examples/ShaderArt) | a shader on an ESP32-S3 without a screen: its picture printed as characters |

**The network, files, large programs**

| Example | What you learn from it |
|---|---|
| [NetHttpPing](examples/NetHttpPing), [NetTelnetChat](examples/NetTelnetChat), [NetUdp](examples/NetUdp) | a web page fetched, a chat server for four, messages to everyone on the network |
| [SaveScriptBinary](examples/SaveScriptBinary), [LoadScriptBinary](examples/LoadScriptBinary) | a script compiled once and kept, then run by another sketch |
| [CompileProgress](examples/CompileProgress) | a progress bar while a long script compiles |
| [BasicInterpreter](examples/BasicInterpreter), [ForthInterpreter](examples/ForthInterpreter) | a BASIC and a Forth, each written as one script, to type programs into at the Serial Monitor |
| [README_GAMES.md](README_GAMES.md) | whole games: Tetris, a maze, a racing game, a shooter, adventures, a Game Boy emulator |

**For the curious: speed and what is inside**

| Example | What you learn from it |
|---|---|
| [FibonacciTiming](examples/FibonacciTiming) | how long a script takes, measured with `micros()` |
| [MandelbrotCompare](examples/MandelbrotCompare), [BouncingBallsCompare](examples/BouncingBallsCompare), [RainbowCompare](examples/RainbowCompare) | the same program as a script and as plain C++, timed side by side |
| [MandelbrotFfloat](examples/MandelbrotFfloat), [MandelbrotFixedPoint](examples/MandelbrotFixedPoint), [BouncingBallsFfloat](examples/BouncingBallsFfloat) | the same pictures with fixed-point numbers |
| [DirectGPIO](examples/DirectGPIO), [DirectGPIOSpeed](examples/DirectGPIOSpeed) | pins driven by a script through the chip's registers |
| [AssemblyFunctions](examples/AssemblyFunctions), [AssemblyGPIO](examples/AssemblyGPIO) | functions written in assembly inside a script |
| [PieSpeed](examples/PieSpeed) | the ESP32-S3's vector instructions against plain loops: seven computations, timed in a table |
| [PieFfloat](examples/PieFfloat) | `vffloat`: numbers with a point, 8 at a time, against plain `ffloat` loops |
| [PieVectors](examples/PieVectors), [PieFFT](examples/PieFFT) | the ESP32-S3's vector instructions in vector functions (`vint16` objects): sums, products and the largest of an array 8 numbers at a time; a Fourier transform |
| [LanguageBasics](examples/LanguageBasics), [PrintFibonacciAssembly](examples/PrintFibonacciAssembly), [PrintBinaryHex](examples/PrintBinaryHex) | what the compiler makes of a script |

## Reference: the language

**Types**

| Type | |
|---|---|
| `int` | a whole number, 32 bits |
| `uint32_t`, `uint16_t`, `uint8_t` | whole numbers without a sign, of 32, 16 and 8 bits |
| `s_int`, `int8_t` | whole numbers with a sign, of 16 and 8 bits |
| `char`, `bool` | a letter; `true` or `false` |
| `float` | a number with a point |
| `ffloat` | a number with a point kept as a whole number inside (about ±32768, in steps of 1/65536): written like a `float` |
| `CRGB`, `CRGBW` | a led's colour: `red`, `green`, `blue` (and `white`) |
| `char *` | a text |
| `struct` | values grouped, with functions of their own and a constructor if wanted |
| `type *` | a pointer: `*p`, `p[i]`, `p->field`, `&variable`, `&array[i]` |

**Arrays**: `int a[23];`, two or three dimensions `int g[H][W];` or `int g[H, W];` used as `g[y][x]` or `g[y, x]`; with values `int n[] = {1, 2, 3};`, `int m[2][3] = {{1, 2, 3}, {4, 5, 6}};`.

**Statements**: `if`/`else`, `while`, `do`/`while`, `for`, `for (x in array)`, `break`, `continue`, `switch`/`case`/`default`, `return`, `test ? a : b`, blocks `{ }` with their own variables.

**Operators**: `+ - * / %`, `== != < > <= >=`, `&& || !`, `& | ~ << >>` (the words `and` and `or` too), `^` the power; `++ --` and `+= -= *= /= %= &= |= <<= >>=` as statements.

**Numbers and texts**: `0x1F`, `0b101`, `'a'`, `2.5`; in a text `\"`, `\\`, `\t`, `\n`.

**Names for values**: `#define NAME value`, `const int N = 64;`, `enum State { IDLE, RUN = 10, JUMP };`.

**Before compiling**, as in C: macros with parameters `#define MAX(a, b) ((a) > (b) ? (a) : (b))`, and `#if`, `#ifdef`, `#ifndef`, `#elif`, `#else`, `#endif`, `#undef`, `#error` ([more](docs/details.md#define-if-and-the-other--lines)).

**Sizes**: `sizeof(type)`, `sizeof(variable)`, in bytes: `sizeof(a) / sizeof(a[0])` is the number of elements of an array.

**Always there in a script**

| | |
|---|---|
| `printf(format, ...)`, `printfln(format, ...)` | prints (`printfln` ends the line): `%d %u %x %c %s %f %g`, widths and precisions |
| `uint32_t alloc(int bytes)`, `free(address)` | memory taken and given back |
| `writeInt(address, offset, value)`, `int readInt(address, offset)` | a number written in such memory, and read |
| `abs(x)`, `fabs(x)` | a number without its sign |
| `vfill16(dst, value, n)`, `vcopy16(dst, src, n)` | n values of 16 bits set to one value, copied |
| `vadd16(dst, a, b, n)`, `vsub16`, `vmax16`, `vmin16` | n sums, differences, largest, smallest of 16-bit values |
| `startTask()`, `startTaskOn()`, `waitTask()`, `taskRunning()`, `stopTask()`, `lock()`, `unlock()` | [tasks started by the script](#tasks-started-by-the-script) |
| `_handle_` | the script itself, to hand to the sketch |
| `safe_mode` | as the first line: writes outside arrays are caught |
| `json path as type name;` | a variable filled from a JSON text |
| `external type name;` | a linked variable or function, declared (optional) |
| `__ASM__` | before a function written in assembly |

Everything else a script calls (a way to wait, the time, a sensor, the leds, the screen) is a function of the sketch that you link.

## Reference: what the sketch calls

**Compiling and running** (`script_executable.h`)

| | |
|---|---|
| `ScriptExecutable exec = parseScript(text);` | compiles a script. It cannot be copied; declare it `static` or global when it is used after the function ends |
| `exec.isExeExists()` | true when it compiled |
| `exec.execute(name)`, `execute(name, &result)`, `execute(name, &args, &result)` | puts the script's variables to their starting values, then calls the function. `false` when there is no such function or the script was stopped |
| `exec.executeOnly(...)` | the same without touching the variables: for every call after the first |
| `exec.execute(name, json)`, `executeOnly(name, json)`, `updateJson(json)` | with a JSON text for the script's `json` variables |
| `exec.free()` | gives its memory back now (it does so by itself when `exec` ends) |
| `checkScript(text)` | only checks that a script is right, quickly, without making the program |
| `showCompileError()`, `lastCompileError()` | the last mistake, printed; or its parts (`failed`, `message`, `line`, `position`, `sourceLine`) |
| `setCompileProgress(function, context)` | your function is called with a percentage and a stage while a script compiles |

**Values for a call** (`arguments.h`): `Arguments args;`, `args.add(int)`, `args.add(float)`, `args.clear()`, `args.size()`. A text, an array or a structure goes as its address: `args.add((int)(uintptr_t)text)`.

**Linking** (`binding.h`), before compiling:

| | |
|---|---|
| `bindVariable(type, name, size, address)` | [step 4](#4-linking-a-variable-of-the-sketch) |
| `bindFunction(returns, name, takes, function)` | [step 5](#5-linking-a-function-of-the-sketch) |
| `bindStruct(definition)`, `SCRIPT_STRUCT(name, { fields })`, `BIND_STRUCT(type, fields...)` | [structures](#structures-shared-with-the-sketch) |
| `replaceExternal(name, address)` | points a linked name at another function or variable, for the scripts compiled afterwards |

**A script running by itself** (ESP32)

| | |
|---|---|
| `exec.executeAsTask(name)`, `executeAsTask(name, &args)` | starts the function and returns at once. Optional after them: the stack in bytes (8192), the priority (1), the core, a name |
| `exec.pause()`, `restart()`, `kill()` | stops it where it is, lets it go on, stops it for good |
| `exec.isRunning()`, `isPaused()`, `state()` | where it is |

**Keeping a compiled script**: `parseScriptToBinary(text, &size)`, `createExecutableFromBuffer(buffer, size)`, `createExecutableFromStream(read, context)`, `lastLoadError()`.

**Checks while it runs**: `exec.hasRuntimeError()`, `exec.runtimeError()` (the array, its size, the index) after a `safe_mode` stop; `onScriptRuntimeError` to be told your own way.

**Several scripts** (`script_scheduler.h`): `scriptScheduler.add()`, `run()`, `execute()`, `pause()`, `restart()`, `kill()`, `remove()`, `list()`, `find()`.

Every call with all its parameters is in the [API reference of docs/details.md](docs/details.md#api-reference).

## Known limits

- **The power of `^` is a whole number.** `x ^ 3` and `x ^ n` work; `x ^ 0.5` does not compile (the message says so): put the power in an `int`.
- A function cannot return a structure (give it a pointer to fill), and there are no arrays of pointers to structures.
- `import` does not work: link a function of the sketch instead.
- There is no built-in `hsv()` nor led driver: link your library's, as in [Leds: CRGB](#leds-crgb).
- A call carries 6 values at most.

## Going deeper

| | |
|---|---|
| [docs/details.md](docs/details.md) | everything in depth: each feature with all its cases, where the compiled code lives, how fast scripts run compared with C++, loops the compiler speeds up on the ESP32-S3, assembly in scripts, the full API reference, how the compiler is tested |
| [docs/ui_tutorial.md](docs/ui_tutorial.md) | applications with buttons, in nine steps |
| [docs/shaders.md](docs/shaders.md) | shaders on the ESP32-S3 |
| [README_GAMES.md](README_GAMES.md) | the games and how they are built |
| [changes.md](changes.md) | what changed in each version |
