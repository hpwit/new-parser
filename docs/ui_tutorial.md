# Applications with buttons: a tutorial

This tutorial builds small applications in ESPLiveScript, one step at a time: a button, a message, a text box, a counter, options, colours, and finally a calculator. Each step is a complete script of its own in [docs/ui](ui), and each one adds one idea to the step before.

You need to know how to write and run a script. You don't need to know anything about drawing: the widgets draw themselves, and they work with a touch screen, a keyboard, or both.

**Contents**

1. [A button and a message](#1-a-button-and-a-message)
2. [Two buttons, a question, and a key](#2-two-buttons-a-question-and-a-key)
3. [A text box](#3-a-text-box)
4. [A counter](#4-a-counter)
5. [A checkbox and a slider](#5-a-checkbox-and-a-slider)
6. [Colours and other properties](#6-colours-and-other-properties)
7. [A calculator](#7-a-calculator)
8. [Reference](#reference)

## Before you start

**Running a script.** With LiveScript on SolarOS, copy the script to the board and run it from the shell:

```text
livescript run 1_hello.sc
```

In an Arduino sketch, ask for the widgets before including the library and give them your screen; see [Applications with buttons](../README.md#applications-with-buttons) in the README:

```cpp
#define USE_SCRIPT_UI
#include "script_executable.h"
```

**Positions.** A widget is placed with four numbers: `x` and `y`, the position of its top left corner in pixels from the top left of the screen, then its width and its height. The examples are laid out for a screen of 480 x 320 pixels. The title bar takes the top 26 pixels.

**Stopping.** Ctrl+C stops a script at any time. From step 2 on, the examples have a Quit button.

## 1. A button and a message

[1_hello.sc](ui/1_hello.sc)

![A window with one button](ui/1_hello.png)

```c
// the button's action: a function of the script, called when it is pressed
void onHello(int id)
{
   uiMessage("Hello", "You pressed the button.", "OK");
}

int main()
{
   uiBegin("Hello");                               // the window and its title
   int hello = uiButton(20, 50, 180, 50, "Press me");  // x, y, width, height, text
   uiOnPress(hello, onHello);                      // what pressing it does
   uiRun();                                        // the application runs
   return 0;
}
```

An application has four parts, and every example in this tutorial has the same four:

1. **`uiBegin("Hello")`** opens the window, with its title.
2. **`uiButton(...)`** creates a widget and returns its number. Keep it in an `int`: that variable is how you refer to the button afterwards.
3. **`uiOnPress(hello, onHello)`** says which function of the script to call when the button is pressed. The function is written `void name(int id)` and must be defined above `main()`. It receives the number of the widget that was pressed.
4. **`uiRun()`** shows the window and waits. From here on the script only does something when a button is pressed.

Press the button with a finger: it goes down while your finger is on it, and its function is called when you lift it.

![The button pressed](ui/1_hello_pressed.png)

**`uiMessage(title, text, buttons)`** opens a small window over the application and waits until its button is pressed.

![The message](ui/1_hello_message.png)

## 2. Two buttons, a question, and a key

[2_quit.sc](ui/2_quit.sc)

```c
void onQuit(int id)
{
   if (uiMessage("Quit", "Leave the application?", "Yes|No") == 0)
      uiQuit();                                    // uiRun() returns
}

int main()
{
   uiBegin("Two buttons");
   int hello = uiButton(20, 50, 180, 50, "Press me");
   int quit = uiButton(220, 50, 120, 50, "Quit");
   uiOnPress(hello, onHello);
   uiOnPress(quit, onQuit);
   uiKey(quit, 'q');                               // the q key presses Quit
   uiRun();
   return 0;
}
```

![A question with Yes and No](ui/2_quit_question.png)

- **A message can ask a question.** Its third argument lists up to three buttons, separated by `|`. `uiMessage()` returns the number of the one pressed, starting at 0: here 0 for Yes and 1 for No.
- **`uiQuit()`** ends the application: `uiRun()` returns, and `main()` goes on to its `return`.
- **`uiKey(quit, 'q')`** gives the button a key of the keyboard: typing `q` presses it.

**The keyboard works without any more code.** The arrow keys or Tab move a dotted frame from widget to widget, and Enter or the space bar presses the one the frame is on. In a message, the arrows choose a button, Enter presses it, and Escape presses the last one.

![The dotted frame on a button](ui/2_quit_keyboard.png)

## 3. A text box

[3_textbox.sc](ui/3_textbox.sc)

![A text box with a name typed in](ui/3_textbox.png)

```c
int name;                // the text box: a global, the functions use it

void onGreet(int id)
{
   // name.text is what is in the box
   uiMessage("Hello", name.text, "OK");
}

void onClear(int id)
{
   name.text = "";
}

int main()
{
   uiBegin("Text box");
   uiLabel(20, 44, 200, 28, "Your name:");
   name = uiTextBox(20, 76, 300, 40, "");
   int greet = uiButton(20, 134, 140, 46, "Greet");
   int clear = uiButton(180, 134, 140, 46, "Clear");
   int quit = uiButton(340, 134, 120, 46, "Quit");
   uiOnPress(greet, onGreet);
   uiOnPress(name, onGreet);      // Enter in the box does the same
   uiOnPress(clear, onClear);
   uiOnPress(quit, onQuit);
   uiRun();
   return 0;
}
```

- **`uiLabel()`** writes a text on the window.
- **`uiTextBox()`** is a line you can type in. Touch it, or reach it with Tab or the arrows: a caret blinks in it, and what you type on the keyboard goes into it. The backspace key deletes the last character.
- **`name.text`** is the text in the box. This is a *property*: it is read with `name.text` and changed with `name.text = "..."`. Every widget has a `text`.
- **The box is a global variable** (`int name;` above the functions) because `onGreet()` and `onClear()` need it. A widget that only `main()` uses, like the buttons, can stay a local variable.
- **`uiOnPress(name, onGreet)`** on a text box sets what the Enter key does while typing in it.

![The message shows what was typed](ui/3_textbox_message.png)

A text box holds one line of up to 63 characters, typed on a keyboard. There is no on-screen keyboard yet.

## 4. A counter

[4_counter.sc](ui/4_counter.sc)

![A number and four buttons](ui/4_counter.png)

```c
int shown;               // the label that shows the number
int count = 0;

void onPlus(int id)
{
   count++;
   uiSetNumber(shown, count);
}
```

```c
   shown = uiLabel(20, 44, 300, 50, "0");
   int plus = uiButton(20, 110, 100, 56, "+1");
   ...
   uiKey(plus, '+');
   uiKey(minus, '-');
   uiKey(reset, 'r');
   uiKey(quit, 'q');
```

- **The script keeps its own data** (`count`) in ordinary variables. A function changes the data, then updates the widget that shows it.
- **`uiSetNumber(shown, count)`** writes a number in a widget. Only that widget is drawn again, so the screen doesn't flicker.
- **Each button has its key**, so the counter can be driven entirely from the keyboard: `+`, `-`, `r`, `q`.

## 5. A checkbox and a slider

[5_options.sc](ui/5_options.sc)

![A ticked checkbox and a slider](ui/5_options.png)

```c
int sound;               // the checkbox
int volume;              // the slider
int shown;               // the label with the slider's value

void onSound(int id)
{
   // the slider is greyed while the box is not ticked
   volume.enabled = sound.value;
}

void onVolume(int id)
{
   uiSetNumber(shown, volume.value);
}
```

```c
   sound = uiCheckbox(20, 48, 200, 34, "Sound");
   uiLabel(20, 96, 100, 34, "Volume");
   volume = uiSlider(130, 96, 240, 34, 0, 100);    // from 0 to 100
   shown = uiLabel(385, 96, 80, 34, "40");
   sound.value = 1;
   volume.value = 40;
   uiOnPress(sound, onSound);
   uiOnPress(volume, onVolume);
```

- **`uiCheckbox()`** is a box to tick. Its `value` is 1 when ticked, 0 when not. Its function is called each time it changes.
- **`uiSlider(x, y, w, h, min, max)`** is a knob to drag. Its `value` goes from `min` to `max`. Its function is called while it moves. From the keyboard, the left and right arrows move it when the frame is on it.
- **`value` is a property**, like `text`: `volume.value` reads it, `volume.value = 40` sets it.
- **`enabled`** is another property: 0 greys a widget, and it can no longer be pressed.

![The box unticked, the slider greyed](ui/5_options_off.png)

## 6. Colours and other properties

[6_colors.sc](ui/6_colors.sc)

![Coloured buttons, a coloured label, a greyed button](ui/6_colors.png)

```c
int sample;              // the label the buttons colour
int hide;                // the checkbox that hides it

void onGreen(int id)
{
   sample.backColor = 0x2E7D32;
   sample.text = "Green";
}

void onHide(int id)
{
   sample.visible = 1 - hide.value;
}
```

```c
   sample = uiLabel(20, 44, 440, 50, "Choose a colour");
   sample.backColor = 0xFFFFE0;
   sample.borderColor = 0x000000;

   // a button's own colours
   red.backColor = 0xB23A3A;
   green.backColor = 0x2E7D32;
   blue.backColor = 0x1E4FA3;
   blue.textColor = 0xFFFF80;

   int off = uiButton(240, 176, 220, 40, "Greyed");
   off.enabled = 0;                // cannot be pressed
```

Every widget has these properties, set and read the same way:

| Property | What it is |
|---|---|
| `text` | its text |
| `value` | a checkbox's 0 or 1, a slider's position |
| `textColor` | the colour of its text |
| `backColor` | the colour of its face (a button), of its box (a label, a text box) |
| `borderColor` | a line around it |
| `enabled` | 0: greyed, cannot be pressed |
| `visible` | 0: hidden |
| `x`, `y`, `width`, `height` | where it is and how big |

- **A colour is written `0xRRGGBB`**: two hexadecimal digits each for red, green and blue. `0xFF0000` is red, `0x00FF00` green, `0x0000FF` blue, `0xFFFFFF` white, `0x000000` black. `-1` gives back the default colour.
- **A button with a `backColor`** keeps its raised edges, in lighter and darker shades of that colour, and its text turns white or black, whichever reads better, unless you set `textColor`.
- **A label with a `backColor` or a `borderColor`** becomes a box around its text.
- **Properties can change at any time**, from any function: here the three buttons recolour the label, and the checkbox hides it.

![The label after Green was pressed](ui/6_colors_green.png)

## 7. A calculator

[7_calculator.sc](ui/7_calculator.sc)

![A calculator of 22 buttons](ui/7_calculator.png)

The last example puts everything together: numbers with decimals, `+ - * /`, the square root, `%`, sine and cosine (of an angle in degrees). It adds four techniques for applications with many buttons.

**The widgets in an array, created in a loop.** The 20 keys are placed in 4 rows of 5. One character stands for each key; `r`, `s` and `o` are the root, the sine and the cosine, whose buttons get their names afterwards:

```c
#define KEYS 20
char *faces = "789/r456*%123-s0.=+o";      // the keys, row by row
int keys[KEYS];
char one[2];                               // a key's text
```

```c
   for (int i = 0; i < KEYS; i++)
   {
      int col = i % 5;
      int row = i / 5;
      int c = faces[i];
      one[0] = c;
      keys[i] = uiButton(m + col * (cellW + m), gridTop + row * (cellH + m), cellW, cellH, one);
      uiOnPress(keys[i], onKey);
      uiKey(keys[i], c);
      if (c == 'r')
         keys[i].text = "sqrt";
      ...
   }
```

**One function for all of them.** Every key calls `onKey()`. It finds which key it was from the widget's number, which is what the `id` parameter is for:

```c
void onKey(int id)
{
   int k = 0;
   while (k < KEYS - 1 && keys[k] != id)
      k++;
   int c = faces[k];          // the character of the key
   if (c >= '0' && c <= '9')
      typeDigit(c - '0');
   else if (c == 'r')
   ...
```

**Sizes computed from the screen.** `uiWidth()` and `uiHeight()` give the screen's size, so the same script fills a 480 x 320 screen and an 800 x 480 one:

```c
   int w = uiWidth();
   int h = uiHeight();
   int cellW = (w - m * 6) / 5;
```

**Numbers with decimals.** The calculator computes with `float` variables. `uiSetFloat(widget, value, decimals)` writes one in a widget:

```c
   uiSetFloat(result, entry, decimals);   // while typing: as typed, 1.50
   uiSetFloat(result, entry, -6);         // a result: up to 6 decimals, 1.5
```

With a positive number of decimals, that many are always shown. With a negative one, that many at most, and the zeros at the end are dropped.

Three more things to notice in the script:

- **Properties work on array elements**: `keys[i].backColor = 0x8A5A00;` colours the operation keys.
- **A label as a display.** The number is a label with dark colours, and a second, square label at its right shows the operation that is waiting (`+ - * /`) until `=` or the next operation.
- **Errors are messages.** Dividing by 0 or taking the root of a negative number opens a `uiMessage()`.

The sine comes from `sin()`, a function of the host (LiveScript has it). The square root is computed in the script, in `root()`.

## Reference

**The application**

| | |
|---|---|
| `uiBegin(char *title)` | opens the window (no title bar for `""`) |
| `uiRun()` | shows it and waits, calling the widgets' functions, until `uiQuit()` |
| `uiQuit()` | makes `uiRun()` return |
| `int uiUpdate()` | one round of input and drawing, for a script that has a loop of its own instead of `uiRun()`; returns the widget pressed in that round, or -1 |
| `int uiWidth()`, `int uiHeight()` | the screen's size |

**The widgets.** Each returns the widget's number, or -1 when there are already 32.

| | |
|---|---|
| `uiButton(x, y, w, h, char *text)` | a button |
| `uiLabel(x, y, w, h, char *text)` | a text |
| `uiTextBox(x, y, w, h, char *text)` | a line to type in |
| `uiCheckbox(x, y, w, h, char *text)` | a box to tick |
| `uiSlider(x, y, w, h, int min, int max)` | a knob to drag |

**Actions**

| | |
|---|---|
| `uiOnPress(widget, f)` | `f`, a `void f(int id)` of the script: called when a button is pressed, a checkbox ticked or unticked, a slider moved, or Enter typed in a text box |
| `uiKey(widget, key)` | a key of the keyboard that presses the widget |
| `int uiMessage(char *title, char *text, char *buttons)` | a window over the application; `buttons` is `"OK"`, `"Yes\|No"`... (up to three); returns the number of the one pressed, from 0 |

**Texts and values**, besides the properties above

| | |
|---|---|
| `uiSetText(widget, char *text)`, `uiSetNumber(widget, int n)` | writes a text or a number in a widget |
| `uiSetFloat(widget, float value, int decimals)` | writes a number with decimals: `decimals` of them, or for a negative number at most that many with the end zeros dropped |
| `char *uiText(widget)` | its text (the same as `widget.text`) |
| `int uiValue(widget)`, `uiSetValue(widget, int v)` | its value (the same as `widget.value`) |

**The keyboard**

| Key | What it does |
|---|---|
| Arrows, Tab | move the dotted frame from widget to widget |
| Enter, space bar | press the widget the frame is on |
| Left, right | on a slider, move it |
| A widget's own key (`uiKey()`) | presses it |
| In a text box | typing writes, backspace deletes, Enter calls its function |
| In a message | arrows or Tab choose a button, Enter presses it, Escape presses the last one |

**Limits.** 32 widgets in an application. A text of up to 63 characters. One application at a time: `uiBegin()` starts a new one. A message's text is cut into at most 6 lines.
