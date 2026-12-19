#pragma once
#ifndef __SCRIPT_UI__
#define __SCRIPT_UI__
// Applications with buttons for scripts: widgets drawn and run by the host
// side, their actions functions of the script. Opt in: the sketch gives the
// screen and the input with scriptSetUiPort() and calls registerUiBuiltins()
// once, before compiling a script that uses them (each bound function's
// declaration takes memory during every compile).
//
//   int label;
//   int count = 0;
//   void onPlus(int id) { count++; uiSetNumber(label, count); }
//   void onQuit(int id) { uiQuit(); }
//   int main()
//   {
//      uiBegin("Counter");                          // the screen, a title bar
//      label = uiLabel(20, 50, 200, 40, "0");
//      int plus = uiButton(20, 110, 120, 50, "+1"); // x, y, width, height, text
//      int quit = uiButton(160, 110, 120, 50, "Quit");
//      uiOnPress(plus, onPlus);                     // a function of the script: void f(int id)
//      uiOnPress(quit, onQuit);
//      uiKey(quit, 'q');                            // a key that presses it
//      uiRun();                                     // until uiQuit()
//      return 0;
//   }
//
// The widgets: uiButton(), uiLabel(), uiCheckbox() (uiValue(): 0 or 1),
// uiSlider(x, y, w, h, min, max) (uiValue(): where it is) and uiTextBox(),
// a line one types in (uiText(): what was typed). uiSetText(),
// uiSetNumber() and uiSetValue() change one; only what changed is redrawn.
// They look like a classic Windows application's: a grey window, a navy
// title bar, raised buttons, sunken white fields.
//
// uiMessage("Title", "A text.", "Yes|No") opens a window over the
// application and waits for one of its buttons: 0 for the first ("OK"
// alone when the third argument is ""). A text box takes the keyboard when
// it is touched or reached with the arrows or Tab: what is typed goes into
// it, the backspace key deletes, Enter calls its function.
//
// A button is pressed by a touch released on it, by its key (uiKey()), or
// from the keyboard: the arrows (or Tab) move a frame from widget to widget,
// Enter or the space bar presses the one it is on; on a slider, left and
// right move it. A checkbox's function is called when it is toggled, a
// slider's when it moves.
//
// uiRun() draws, waits and calls the functions until uiQuit(). A script
// with a loop of its own calls uiUpdate() in it instead: one round of input
// and drawing, the functions called, and the widget pressed in that round
// (or -1) returned -- so a script can also do without functions:
//   if (uiUpdate() == plus) count++;
//
// Properties, as in Visual Basic, on the int that holds a widget's number:
//   plus.text = "Add";            plus.textColor = 0xFFFFFF;
//   plus.backColor = 0x2E7D32;    plus.borderColor = 0x81C784;
//   label.visible = 0;            quit.enabled = 0;     // greyed, not pressable
//   if (box.value == 1) slider.value = 50;
//   plus.x = 10; plus.y = 40; plus.width = 100; plus.height = 50;
// Colours are 0xRRGGBB; -1 gives the application's back. On an element of
// an array too: keys[i].backColor = 0x303030;
//
// One application at a time (the screen is one): uiBegin() starts anew.
// At most SCRIPT_UI_MAX widgets, texts of SCRIPT_UI_TEXT - 1 characters.

#include <stddef.h>
#include <stdint.h>

#define SCRIPT_UI_MAX 32
#define SCRIPT_UI_TEXT 64

// the keys the port's key() gives besides characters
#define SCRIPT_UI_KEY_TAB 9
#define SCRIPT_UI_KEY_ENTER 10
#define SCRIPT_UI_KEY_ESCAPE 27
#define SCRIPT_UI_KEY_UP 128
#define SCRIPT_UI_KEY_DOWN 129
#define SCRIPT_UI_KEY_LEFT 130
#define SCRIPT_UI_KEY_RIGHT 131

// The properties' numbers: w.textColor = c; in a script is
// scriptUiSet(w, SCRIPT_UI_TEXT_COLOR, c).
#define SCRIPT_UI_VALUE 0
#define SCRIPT_UI_TEXT_COLOR 1
#define SCRIPT_UI_BACK_COLOR 2
#define SCRIPT_UI_BORDER_COLOR 3
#define SCRIPT_UI_VISIBLE 4
#define SCRIPT_UI_ENABLED 5
#define SCRIPT_UI_X 6
#define SCRIPT_UI_Y 7
#define SCRIPT_UI_WIDTH 8
#define SCRIPT_UI_HEIGHT 9

// The screen and the input, the host's: a display driver in an Arduino
// sketch, SolarOS's services for LiveScript. Colours are 0xRRGGBB.
struct ScriptUiPort
{
    int (*width)(void);
    int (*height)(void);
    void (*fill)(int x, int y, int w, int h, uint32_t rgb);
    // Optional, the three together: the host's own font. A line of text,
    // its top left corner at (x, y); size 1, 2, 3... NULL: a 5x7 font
    // drawn with fill(), a dot size x size.
    void (*text)(int x, int y, const char *s, uint32_t rgb, int size);
    int (*textWidth)(const char *s, int size);
    int (*textHeight)(int size);
    // what was drawn since the last call, to the screen
    void (*present)(void);
    // 1 while a finger (or a mouse button) is down, and where; NULL: no touch
    int (*pointer)(int *x, int *y);
    // the next key pressed, 0 when none is waiting; NULL: no keyboard
    int (*key)(void);
    // waits (and lets the host stop the script: it may not return)
    void (*wait)(int ms);
    // Optional: uiBegin() was called, before anything is drawn (the host
    // readies the screen, width() and height() are asked after it).
    void (*begin)(void) = NULL;
};
void scriptSetUiPort(const ScriptUiPort *port);

// Binds the ui... functions.
void registerUiBuiltins();

// The same calls from C++ (a host's own screens, tests). handle: the
// script's _handle_, or 0 when no script's functions are to be called.
void scriptUiBegin(const char *title, uint32_t handle);
int scriptUiButton(int x, int y, int w, int h, const char *text);
int scriptUiLabel(int x, int y, int w, int h, const char *text);
int scriptUiCheckbox(int x, int y, int w, int h, const char *text);
int scriptUiSlider(int x, int y, int w, int h, int min, int max);
int scriptUiTextBox(int x, int y, int w, int h, const char *text);
const char *scriptUiText(int id);
// a window over the application; the number of the button pressed, from 0
int scriptUiMessage(const char *title, const char *text, const char *buttons);
void scriptUiOnPress(int id, const char *function);
void scriptUiKey(int id, int key);
void scriptUiSetText(int id, const char *text);
void scriptUiSetNumber(int id, int n);
// decimals >= 0: that many; < 0: at most that many, end zeros dropped
void scriptUiSetFloat(int id, float value, int decimals);
int scriptUiValue(int id);
void scriptUiSetValue(int id, int value);
// a property by its number (SCRIPT_UI_TEXT_COLOR...)
void scriptUiSet(int id, int property, int value);
int scriptUiGet(int id, int property);
int scriptUiUpdate();
void scriptUiRun();
void scriptUiQuit();

#endif
