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
// The widgets: uiButton(), uiLabel(), uiCheckbox() (uiValue(): 0 or 1) and
// uiSlider(x, y, w, h, min, max) (uiValue(): where it is). uiSetText(),
// uiSetNumber() and uiSetValue() change one; only what changed is redrawn.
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
// One application at a time (the screen is one): uiBegin() starts anew.
// At most SCRIPT_UI_MAX widgets, texts of SCRIPT_UI_TEXT - 1 characters.

#include <stddef.h>
#include <stdint.h>

#define SCRIPT_UI_MAX 32
#define SCRIPT_UI_TEXT 40

// the keys the port's key() gives besides characters
#define SCRIPT_UI_KEY_TAB 9
#define SCRIPT_UI_KEY_ENTER 10
#define SCRIPT_UI_KEY_ESCAPE 27
#define SCRIPT_UI_KEY_UP 128
#define SCRIPT_UI_KEY_DOWN 129
#define SCRIPT_UI_KEY_LEFT 130
#define SCRIPT_UI_KEY_RIGHT 131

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
void scriptUiOnPress(int id, const char *function);
void scriptUiKey(int id, int key);
void scriptUiSetText(int id, const char *text);
void scriptUiSetNumber(int id, int n);
int scriptUiValue(int id);
void scriptUiSetValue(int id, int value);
int scriptUiUpdate();
void scriptUiRun();
void scriptUiQuit();

#endif
