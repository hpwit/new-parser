# Applications with buttons: a tutorial

This tutorial builds small applications in ESPLiveScript, one step at a time: a button, a message, a text box, a counter, options, colours, a calculator, a paint application with menus and dropdown lists, a second look for all of them, and finally a gallery of pictures chosen from a list. Each step is a complete script of its own in [docs/ui](ui), and each one adds one idea to the step before.

You need to know how to write and run a script. You don't need to know anything about drawing: the widgets draw themselves, and they work with a touch screen, a keyboard, or both.

**Contents**

1. [A button and a message](#1-a-button-and-a-message)
2. [Two buttons, a question, and a key](#2-two-buttons-a-question-and-a-key)
3. [A text box](#3-a-text-box)
4. [A counter](#4-a-counter)
5. [A checkbox and a slider](#5-a-checkbox-and-a-slider)
6. [Colours and other properties](#6-colours-and-other-properties)
7. [A calculator](#7-a-calculator)
8. [A paint application: menus, lists, a picture](#8-a-paint-application-menus-lists-a-picture)
9. [Another look: the console theme](#9-another-look-the-console-theme)
10. [Pictures and lists: a gallery](#10-pictures-and-lists-a-gallery)
11. [Reference](#reference)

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

![A window with two buttons](ui/2_quit.png)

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
- **`uiTextBox()`** is a line you can type in. Touch it, or reach it with Tab or the arrows: a caret blinks in it, and what you type on the keyboard goes into it. The caret moves: with the left and right arrows, Home and End, or with a finger put between two letters (slide it to go further). What you type goes in where the caret is; backspace deletes the character before it, Delete the one after.
- **`name.text`** is the text in the box. This is a *property*: it is read with `name.text` and changed with `name.text = "..."`. Every widget has a `text`.
- **The box is a global variable** (`int name;` above the functions) because `onGreet()` and `onClear()` need it. A widget that only `main()` uses, like the buttons, can stay a local variable.
- **`uiOnPress(name, onGreet)`** on a text box sets what the Enter key does while typing in it.

![The message shows what was typed](ui/3_textbox_message.png)

A text box holds one line of up to 95 characters, typed on a keyboard. There is no on-screen keyboard yet.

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
- **Each button has its key**, so the counter can be driven entirely from the keyboard: `+`, `-`, `r`, `q`. The arrows and Enter work too: here the dotted frame was moved to Reset.

![The dotted frame on Reset](ui/4_counter_keyboard.png)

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
| `valign` | in the console look, up and down: 0 automatic, 1 top, 2 middle, 3 bottom (buttons, side buttons, labels) |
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

![The square root of 2](ui/7_calculator_root.png)

![Dividing by 0: a message](ui/7_calculator_error.png)

The sine comes from `sin()`, a function of the host (LiveScript has it). The square root is computed in the script, in `root()`.

## 8. A paint application: menus, lists, a picture

[8_paint.sc](ui/8_paint.sc)

![A drawing, with an oval being placed](ui/8_paint_drawing.png)

The paint application has no buttons at all. Its commands are in **menus**, its choices in **dropdown lists**, and the rest of the window is a **picture** to draw in with a finger.

### Menus

```c
   int file = uiMenu("File");
   int fileNew = uiMenuItem(file, "New");
   int fileOpen = uiMenuItem(file, "Open...");
   int fileSave = uiMenuItem(file, "Save...");
   int fileQuit = uiMenuItem(file, "Quit");
   int help = uiMenu("Help");
   int about = uiMenuItem(help, "About...");
   uiOnPress(fileNew, onNew);
   uiOnPress(fileQuit, onQuit);
   uiKey(fileQuit, 'q');
```

![The File menu open](ui/8_paint_menu.png)

- **`uiMenu("File")`** adds a menu to the bar under the title. The bar appears with the first menu. Create the menus first: they take the 26 pixels under the title bar, so the other widgets start lower: at `y = 56` here.
- **`uiMenuItem(file, "New")`** adds a line to a menu. A line is a widget like a button: it has a function (`uiOnPress()`), can have a key (`uiKey()`), and has the same properties. `fileSave.enabled = 0;` greys a line, `fileSave.text = "Save again";` renames it.
- **Opening a menu:** touch its title, then a line. From the keyboard, move the dotted frame to the title and press Enter; the up and down arrows choose a line, the left and right arrows go to the next menu, Enter picks, and Escape closes.

### Dropdown lists

```c
   shape = uiDropdown(6, top, 160, 30, "Pen|Line|Box|Oval|Full box|Full oval");
   size = uiDropdown(172, top, 110, 30, "1 px|2 px|4 px|8 px|12 px");
   colour = uiDropdown(288, top, w - 294, 30, "Black|Red|Green|Blue|Yellow|Orange|Purple|White");
   size.value = 1;
   uiOnPress(size, onPen);
   uiOnPress(colour, onPen);
```

![The list of shapes open](ui/8_paint_list.png)

- **`uiDropdown(x, y, w, h, options)`** shows one option and opens a list of all of them when pressed. The options are one text, separated by `|`.
- **Its `value`** is the number of the option chosen, starting at 0. `size.value = 1;` chooses "2 px". Its `text` is the option itself.
- **Its function** is called when another option is chosen. Here both lists call `onPen()`, which turns the two choices into a colour and a thickness:

```c
void setPen()
{
   int c = 0x000000;                   // Black
   int k = colour.value;
   if (k == 1)
      c = 0xD32F2F;                    // Red
   ...
   uiPen(c, s);
}
```

### A picture to draw in

```c
   canvas = uiCanvas(6, top + 36, w - 12, h - top - 42);
   uiOnPress(canvas, onCanvas);
```

- **`uiCanvas(x, y, w, h)`** is a white picture. The library keeps its pixels, so it comes back by itself after a menu or a message was shown over it. It returns -1 if there is not enough memory (2 bytes a pixel: about 200 KB here).
- **`uiPen(colour, size)`** sets what the next shapes are drawn with.
- **`uiDraw(canvas, shape, x0, y0, x1, y1)`** draws a shape between two corners, in the picture's own pixels (0, 0 is its top left corner):

| Shape | |
|---|---|
| 1 | a line |
| 2 | a rectangle |
| 3 | an ellipse |
| 4 | a filled rectangle |
| 5 | a filled ellipse |

**The picture's function is called while a finger moves on it, and once more when it lifts.** Three functions say where it is:

```c
void onCanvas(int id)
{
   int x = uiPointerX();           // where the finger is, in the picture
   int y = uiPointerY();
   int tool = shape.value;         // 0 the pen, then uiDraw()'s shapes 1 to 5
   if (uiPointerDown() == 1)
   {
      if (drawing == 0)
      {
         drawing = 1;              // it just came down: remember where
         startX = x;
         startY = y;
         lastX = x;
         lastY = y;
      }
      if (tool == 0)
      {
         uiDraw(canvas, 1, lastX, lastY, x, y);   // the pen: a line from where it was
         lastX = x;
         lastY = y;
      }
      else
         uiPreview(canvas, tool, startX, startY, x, y);   // shown, not drawn yet
   }
   else
   {
      if (tool != 0)
         uiDraw(canvas, tool, startX, startY, x, y);      // lifted: drawn
      drawing = 0;
      changed = 1;
   }
}
```

- **The list's options are in the order of the shapes**, so `shape.value` is directly the shape to draw; 0, the pen, draws short lines that follow the finger.
- **`uiPreview()`** shows a shape over the picture without drawing it in: while the finger moves, the box or the oval follows it, and only `uiDraw()` at the end puts it in the picture.

### Saving and opening a drawing

```c
void onSave(int id)
{
   char *name = uiInput("Save", "File name:", "drawing");
   if (name[0] == 0)
      return;                          // cancelled
   if (uiCanvasSave(canvas, name) == 0)
   {
      changed = 0;
      uiMessage("Save", "The drawing is saved.", "OK");
   }
   else
      uiMessage("Save", "The file could not be written.", "OK");
}
```

![The name of the file asked for](ui/8_paint_save.png)

- **`uiInput(title, label, initial)`** opens a window with a line to type in, whose caret moves as a text box's, and the buttons OK and Cancel. It returns what was typed, or an empty text when cancelled. Without a keyboard, OK keeps the name proposed.
- **`uiCanvasSave(canvas, name)`** and **`uiCanvasLoad(canvas, name)`** write and read the picture in a file next to the script, named `drawing.lsp` here (`.lsp` is added to a name without an extension). They return 0, or -1 when it failed.
- **The script remembers whether the drawing changed** (`changed`), to ask before erasing it in New, Open and Quit:

```c
void onQuit(int id)
{
   if (changed == 1 && uiMessage("Quit", "Leave without saving?", "Yes|No") != 0)
      return;
   uiQuit();
}
```

## 9. Another look: the console theme

Every example of this tutorial has a version in the console look, in [docs/ui/console](ui/console): the same names, [1_hello.sc](ui/console/1_hello.sc) to [8_paint.sc](ui/console/8_paint.sc), and a panel of controls, [9_panel.sc](ui/console/9_panel.sc).

![The calculator in the console look, 800 x 480](ui/c800_7_calculator.png)

Every application so far has had the look of a classic desktop. One line before `uiBegin()` gives any of them another one, in the style of the LCARS screens of 1980s science fiction:

```c
   uiTheme(1);                       // the console look
   uiBegin("Calculator");
```

- **A frame of flat coloured bars:** a side bar on the left, joined by rounded **elbows** to a bar along the top and a bar along the bottom, both in segments. The title is at the end of the top bar.
- **A black panel** with rounded corners, where the widgets are.
- **Blocks down the side bar**, each with a code number, for decoration.
- **Pill buttons**, peach unless they have a colour of their own, their labels in black capitals: cream where the keyboard is, darker while pressed.
- **Tall, narrow capitals** everywhere, in a condensed typeface drawn at its real size (Antonio, under the Open Font License), and no shadows or gradients.

`uiTheme(0)` gives back the classic look. The theme applies from the next `uiBegin()`, so call it first.

### The same widgets, another look

Nothing else changes: the same widgets, functions, keys and properties. Each console version differs from its classic one in three ways only: `uiTheme(1);` before `uiBegin()`, the widgets placed from `uiTop()` instead of a fixed row, and Quit moved to the frame's side bar. Here they are on an 800 x 480 screen:

| | |
|---|---|
| ![A button](ui/c800_1_hello.png)<br>**1.** [1_hello.sc](ui/console/1_hello.sc): a button | ![A message](ui/c800_1_hello_message.png)<br>**1.** Its message: a bracket, the title in its top bar |
| ![Quit in the side bar](ui/c800_2_quit.png)<br>**2.** [2_quit.sc](ui/console/2_quit.sc): Quit in the side bar | ![A question](ui/c800_2_quit_question.png)<br>**2.** Its question |
| ![A text box](ui/c800_3_textbox.png)<br>**3.** [3_textbox.sc](ui/console/3_textbox.sc): a line under the text, a block caret | ![A counter](ui/c800_4_counter.png)<br>**4.** [4_counter.sc](ui/console/4_counter.sc): the number large, at the right |
| ![A switch and a slider](ui/c800_5_options.png)<br>**5.** [5_options.sc](ui/console/5_options.sc): the checkbox is a switch, the slider a row of cells | ![Greyed](ui/c800_5_options_off.png)<br>**5.** The switch off, the slider greyed |
| ![Colours](ui/c800_6_colors.png)<br>**6.** [6_colors.sc](ui/console/6_colors.sc): a label with a colour is a flat block | ![Green](ui/c800_6_colors_green.png)<br>**6.** After Green was pressed |
| ![The calculator](ui/c800_7_calculator.png)<br>**7.** [7_calculator.sc](ui/console/7_calculator.sc) | ![An error](ui/c800_7_calculator_error.png)<br>**7.** Dividing by 0 |
| ![Paint](ui/c800_8_paint_drawing.png)<br>**8.** [8_paint.sc](ui/console/8_paint.sc) | ![Its menu](ui/c800_8_paint_menu.png)<br>**8.** Its menus are tabs in the top bar |
| ![Its list](ui/c800_8_paint_list.png)<br>**8.** A dropdown list | ![Save](ui/c800_8_paint_save.png)<br>**8.** The name asked for |

### Laying out for both looks

The frame takes room that the title bar of the classic look does not, so a script that should fit either look asks where the room is:

| | |
|---|---|
| `uiTop()` | the first row free for the widgets, under the title bar or the frame's top bar |
| `uiWidth()`, `uiHeight()` | how far the room goes, right and down |

A widget's `x` counts from the left of that room, so `0` is right of the side bar. The calculator lays itself out from them:

```c
   int w = uiWidth();
   int h = uiHeight();
   int top = uiTop();
   int displayH = h / 6;
   int numberTop = top + 8;         // under the caption
   int gridTop = numberTop + displayH + 16;
   int cellW = (w - m * 4) / 5;
   int cellH = (h - gridTop - m * 3) / 4;
```

The console versions take at most the width they have, so they also fit a 480 x 320 screen:

![The calculator on a 480 x 320 screen](ui/c_7_calculator.png)

### Buttons in the side bar

`uiSideButton("Clear")` puts a button in the frame's side bar: a block of the bar with its label at its bottom right, under the decorative ones. It is a widget like the others, with its function, its key and its properties:

```c
   int clear = uiSideButton("Clear");
   int quit = uiSideButton("Quit");
   clear.backColor = 0xCC6666;
   quit.backColor = 0xCC9966;
   uiOnPress(clear, onClear);
   uiOnPress(quit, onQuit);
```

Create them first, before laying out the rest. In the classic look they become a row of buttons along the bottom of the window, and `uiHeight()` ends above it. There can be up to four.

### Where a label sits: align

The **`align`** property places a widget's text: 0 automatic, 1 left, 2 centre, 3 right. In the console look, a button with `align = 3` has its label at its bottom right, as the calculator's functions do; a label with `align = 3` is right-aligned, as its number is:

```c
   result.align = 3;                 // the number at the right
   keys[i].align = 3;                // SQRT, %, SIN, COS at the bottom right
```

The number's size comes from its label's height: a label as tall as a sixth of the screen gives large figures.


In the console look, **`valign`** places it up and down: 0 automatic, 1 top, 2 middle, 3 bottom. It applies to buttons, to the buttons of the side bar and to labels. A side bar's button has its label at its bottom right; `align` and `valign` move it, for instance into the middle of a thin block:

```c
int sound = uiSideButton("Sound");
sound.align = 2;     // centre
sound.valign = 2;    // middle
```

### The colour scheme

Each look comes with a **colour scheme**: a few colours with a role each. The widgets take their colours from it, so a script in the console look needs no colour at all: buttons are the scheme's button colour, the frame its accent, side buttons its alert colour, then its quiet one.

`uiColor(role)` gives one of the scheme's colours, to colour a widget without writing a colour:

| Role | | Classic look | Console look |
|---|---|---|---|
| 0 | background | grey | black |
| 1 | text | black | near white |
| 2 | button | grey | peach |
| 3 | accent | navy | orange |
| 4 | second | grey | lavender |
| 5 | third | blue | periwinkle blue |
| 6 | alert | red | red |
| 7 | quiet | light grey | tan |
| 8 | highlight | white | cream |

The scripts give the roles names with `#define`, then use them. The calculator colours its keys this way:

```c
#define ACCENT 3
#define SECOND 4
#define THIRD 5
```

```c
      if (c == '=')
         keys[i].backColor = uiColor(THIRD);
      else if (c == 'r' || c == 's' || c == 'o' || c == '%')
         keys[i].backColor = uiColor(SECOND);
      else if (c != '.' && (c < '0' || c > '9'))
         keys[i].backColor = uiColor(ACCENT);
```

A widget's own `backColor` or `textColor` still takes any colour (`0xRRGGBB`), as in step 6.

**`uiSetColor(role, colour)` changes a colour of the scheme for the whole application**: everything that takes it is drawn again in the new colour. The panel below uses it for its night mode, which makes the accent the alert colour, and puts the day's accent back afterwards:

```c
void onNight(int id)
{
   if (night.value == 1)
      uiSetColor(ACCENT, uiColor(ALERT));
   else
      uiSetColor(ACCENT, dayAccent);     // dayAccent = uiColor(ACCENT); at the start
   ...
}
```

![Night mode: the accent is red](ui/c800_9_panel_night.png)

`uiTheme()` puts a look's scheme back to its defaults. In the classic look the scheme's accent is the title bar and what is selected; its greys are drawn as they are.

### A smaller look: compact

`uiTheme(2)` is the compact look: the classic one with its texts at size 1 (the 5x7 font as it is, 8 pixels high instead of 16) and a thinner title bar, menu bar, row of side buttons, dropdown lists and message windows. On a 480 x 320 screen it leaves more room for the widgets. It shares the classic look's colour scheme.

![The paint application in the compact look](ui/k_8_paint_list.png)

A widget keeps the size the script gives it, so a layout written for the classic look keeps its tall buttons. `uiRowHeight()` gives a comfortable height for a button or a line of text in the look in use (at 480 wide: 18 in the compact look, 36 in the classic and console ones): a layout computed from it fits each look.

```c
int r = uiRowHeight();
int ok = uiButton(0, uiTop(), 100, r + 6, "OK");
```

![The calculator in the compact look](ui/k_7_calculator.png)

### A panel of controls

[9_panel.sc](ui/console/9_panel.sc) is a home-control panel: the rooms' buttons switch their equipment on and off, their colour showing the state (the accent when on, grey when off), and All off and Exit are side buttons.

![The home-control panel](ui/c800_9_panel.png)

## 10. Pictures and lists: a gallery

[10_gallery.sc](ui/10_gallery.sc) shows four pictures, chosen from a list. Two widgets are new: `uiImage()` shows a picture from a file, and `uiList()` is a list of lines to choose from.

![A list of pictures, and the one chosen](ui/10_gallery.png)

### An image

```c
picture = uiImage(lw + m, top, w - lw - m, h - top - bh - m, "stage1.bmp");
```

The file is a BMP, read with the port's `loadFile()`: next to the script for LiveScript. Uncompressed BMPs of 1, 4 or 8 bits with a palette, or 16, 24 or 32 bits, all work. The picture is scaled to fit the image whole, keeping its proportions, and centred on the image's `backColor`. An 8-bit BMP keeps the file small: a 128 x 128 picture takes 17 KB.

The image's `text` is its file. Writing it shows another picture:

```c
picture.text = "boss.bmp";
```

An image with a function is pressed like a button: here a touch on the picture shows the next one. Up to four images in an application.

On a host that has a decoder (its port's `loadImage()`: XtOs32 has one for JPEG files), the same widget shows the other kinds of picture, at the size the image is given:

```c
photo = uiImage(10, top, 320, 240, "holiday.jpg");
```

Every name that does not end in `.bmp` goes to the host's decoder. The picture is fitted the same way: whole, its proportions kept, centred on the `backColor`. A file the host cannot show leaves the image empty and says why on the console.

### A list

```c
list = uiList(0, top, lw, h - top - bh - m);
uiListAdd(list, "Green hills");
uiListAdd(list, "City at night");
uiOnPress(list, onList);
```

`uiListAdd()` adds a line at the end (up to 32 lines of 39 characters) and returns its number; `uiListClear()` empties the list and `uiListCount()` counts its lines. The list's `value` is the line chosen, from 0 (-1 while none is), and `uiText(list)` that line's text. Setting the value chooses a line and scrolls the list to bring it into view:

```c
list.value = current;
```

A touch on a line chooses it and calls the list's function. With more lines than room, a bar at the right shows where the lines shown are: a finger sliding up or down scrolls them, and a touch on the bar, above or below its thumb, scrolls a page. From the keyboard, the frame goes onto the list like onto any widget, up and down choose the line, and Enter calls the function.

![Another line touched](ui/10_gallery_chosen.png)

In the console look the list has a bar down its left, its lines in capitals, the one chosen on an orange tab: [console/10_gallery.sc](ui/console/10_gallery.sc).

![The gallery in the console look](ui/c800_10_gallery_chosen.png)

The pictures of this example are in [docs/ui/pictures](ui/pictures): copy them next to the script. LiveScript's WAV player (examples/player in solaros-livescript) uses the same two widgets for its covers and its playlist.

## Reference

**The application**

| | |
|---|---|
| `uiBegin(char *title)` | opens the window (no title bar for `""`) |
| `uiTheme(int theme)` | the look of the next `uiBegin()`: 0 classic, 1 console, 2 compact (classic with small texts and thin bars), with its colour scheme's defaults |
| `int uiRowHeight()` | a comfortable height for a button or a line of text in the look in use |
| `int uiColor(int role)` | a colour of the look's scheme: 0 background, 1 text, 2 button, 3 accent, 4 second, 5 third, 6 alert, 7 quiet, 8 highlight |
| `uiSetColor(int role, int colour)` | changes a colour of the scheme for the whole application |
| `int uiTop()` | the first row free for the widgets, under the title bar or the console's top bar |
| `uiSideButton(char *text)` | a button in the console's side bar (up to 4), or in a row at the bottom in the classic look; create them first |
| `uiRun()` | shows it and waits, calling the widgets' functions, until `uiQuit()` |
| `uiQuit()` | makes `uiRun()` return |
| `int uiUpdate()` | one round of input and drawing, for a script that has a loop of its own instead of `uiRun()`; returns the widget pressed in that round, or -1 |
| `int uiWidth()`, `int uiHeight()` | how far the room for the widgets goes: right, and down |

**The widgets.** Each returns the widget's number, or -1 when there are already 48.

| | |
|---|---|
| `uiButton(x, y, w, h, char *text)` | a button |
| `uiLabel(x, y, w, h, char *text)` | a text |
| `uiTextBox(x, y, w, h, char *text)` | a line to type in |
| `uiCheckbox(x, y, w, h, char *text)` | a box to tick |
| `uiSlider(x, y, w, h, int min, int max)` | a knob to drag |
| `uiDropdown(x, y, w, h, char *options)` | a list of options (`"A\|B\|C"`, 12 at most) to choose one from; its `value` is the number of the one chosen |
| `uiMenu(char *title)` | a menu in the bar under the title |
| `uiMenuItem(menu, char *text)` | a line of a menu |
| `uiCanvas(x, y, w, h)` | a picture to draw in |
| `uiImage(x, y, w, h, char *file)` | a picture from a BMP file (or a JPEG, on a host with a decoder), scaled to fit; its `text` is the file |
| `uiList(x, y, w, h)` | lines to choose from; its `value` is the line chosen (-1: none) |

**Actions**

| | |
|---|---|
| `uiOnPress(widget, f)` | `f`, a `void f(int id)` of the script: called when a button is pressed, a checkbox ticked or unticked, a slider moved, or Enter typed in a text box |
| `uiKey(widget, key)` | a key of the keyboard that presses the widget |
| `int uiIcon(int x, int y, int w, int h, char *name)` | a button that shows an icon: `back`, `forward`, `up`, `down`, `home`, `close`, `menu`, `keyboard`, `reload`, `search`, `ok`, `plus`, `minus`; its function, key and colours as a button's. The drawing is 16 x 12 pixels, 20 x 15 on a button of 32 x 24 or more, 32 x 24 on one of 44 x 36 or more |
| `int uiPopup(int widget, char *options, int current)` | a list `"A|B|C"` that opens under a widget (a button's menu); the option chosen from 0, -1 when none; `current` is shown as the one in use. An option written `"Size >"` has a list of its own (an arrow at its right; the right arrow chooses it too) |
| `int uiPopupBeside(int line, char *options, int current)` | that list, beside the line `line` of the one `uiPopup()` just gave, which stays shown; the option chosen from 0, -1 when it is closed (Escape, the left arrow, a touch elsewhere) |
| `uiKeys(int on)` | 0: `uiUpdate()` leaves the keyboard to the application, which reads it itself |
| `char *uiInput(char *title, char *label, char *initial)` | a window with a line to type in, OK and Cancel; returns the text, empty when cancelled; on a touched screen 480 pixels wide or more, with keys to tap |
| `int uiMessage(char *title, char *text, char *buttons)` | a window over the application; `buttons` is `"OK"`, `"Yes\|No"`... (up to three); returns the number of the one pressed, from 0 |

**Texts and values**, besides the properties above

| | |
|---|---|
| `uiSetText(widget, char *text)`, `uiSetNumber(widget, int n)` | writes a text or a number in a widget |
| `uiSetFloat(widget, float value, int decimals)` | writes a number with decimals: `decimals` of them, or for a negative number at most that many with the end zeros dropped |
| `char *uiText(widget)` | its text (the same as `widget.text`) |
| `int uiValue(widget)`, `uiSetValue(widget, int v)` | its value (the same as `widget.value`) |

**Pictures**

| | |
|---|---|
| `uiPen(int colour, int size)` | the colour (0xRRGGBB) and thickness of the next shapes |
| `uiDraw(canvas, shape, x0, y0, x1, y1)` | a shape in the picture: 1 line, 2 rectangle, 3 ellipse, 4 filled rectangle, 5 filled ellipse |
| `uiPreview(canvas, shape, x0, y0, x1, y1)` | the same shape shown over the picture, until the next `uiPreview()` or `uiDraw()` |
| `uiCanvasClear(canvas, int colour)` | the whole picture one colour |
| `int uiDrawText(canvas, int x, int y, char *text)` | a line of text in the picture from (x, y), in the pen's colour and at the pen's size (1: a character every 6 pixels, 8 high); the accented letters of Latin-1 (UTF-8) are drawn; returns the x after it |
| `uiDrawPixels(canvas, int x, int y, uint16_t *pixels, int w, int h)` | a picture of w x h RGB565 pixels copied into the canvas's at (x, y), clipped to it |
| `int uiCanvasSave(canvas, char *name)`, `int uiCanvasLoad(canvas, char *name)` | the picture to a file and back; 0, or -1 |
| `int uiPointerX()`, `int uiPointerY()`, `int uiPointerDown()` | in a picture's function: where the finger is in it, and 1 while it is down, 0 when it lifts, -1 when the host cancels the touch (a host that never cancels gives 1 and 0 only) |

**Lists**

| | |
|---|---|
| `int uiListAdd(list, char *text)` | a line at the end; its number, or -1 when the list has 32 |
| `uiListClear(list)` | no line any more, none chosen |
| `int uiListCount(list)` | how many lines it has |

**The keyboard**

| Key | What it does |
|---|---|
| Arrows, Tab | move the dotted frame from widget to widget |
| Enter, space bar | press the widget the frame is on |
| Left, right | on a slider, move it |
| A widget's own key (`uiKey()`) | presses it |
| In a text box | typing writes, backspace deletes, Enter calls its function |
| In a message | arrows or Tab choose a button, Enter presses it, Escape presses the last one |
| In a menu or a dropdown list | up and down choose a line, Enter picks it, Escape closes; in a menu, left and right go to the next menu |
| In a list (`uiList()`) | up and down choose a line, Enter calls its function |

**Limits.** 48 widgets in an application; a menu and each of its lines count as one. A text of up to 95 characters, which is also the room for a dropdown list's options (12 at most). Two pictures to draw in, four images, two lists of up to 32 lines. A menu shows up to 12 lines. One application at a time: `uiBegin()` starts a new one. A message's text is cut into at most 6 lines.
