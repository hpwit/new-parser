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
// Menus: int file = uiMenu("File"); adds a menu to the bar under the title,
// int quit = uiMenuItem(file, "Quit"); a line to it, a widget like the
// others (uiOnPress(quit, onQuit); uiKey(quit, 'q'); quit.enabled = 0;).
// A menu opens at a touch or, with the frame on it, Enter; the arrows
// choose a line and go from menu to menu, Escape closes it.
//
// uiIcon(x, y, w, h, "home") is a button that shows an icon in place of a
// text: back, forward, up, down, home, close, menu, keyboard, reload,
// search, ok, plus, minus (drawn larger on a button of 32 x 24 pixels or
// more). uiPopup(widget, "Small|Normal|Large", current)
// opens a list under a widget, a button's menu: the number of the option
// chosen, -1 when none is. An option written "Size >" has a list of its
// own (an arrow at its right): once it is chosen,
// uiPopupBeside(line, "Small|Normal|Large", current) opens that list beside
// it, the first one still shown. uiKeys(0) leaves the keyboard to the
// application: uiUpdate() no longer reads it.
//
// uiDropdown(x, y, w, h, "Pen|Line|Rectangle") is a list that opens to
// choose one of its options (up to 12): its value is the number of the one
// chosen, from 0, uiText() that option; its function is called when
// another one is chosen.
//
// uiCanvas(x, y, w, h) is a picture the script draws in: uiPen(colour,
// size) then uiDraw(canvas, shape, x0, y0, x1, y1) with SCRIPT_UI_LINE (1),
// _RECTANGLE (2), _ELLIPSE (3), _FILLED_RECTANGLE (4), _FILLED_ELLIPSE (5),
// in the picture's own pixels. uiPreview() shows a shape over the picture
// while it is being placed. Its function is called while a finger moves on
// it, lifts or is cancelled: uiPointerX(), uiPointerY(), uiPointerDown().
// uiPointerDown() gives 1 while down, 0 on release, -1 on cancellation.
// uiDrawText(canvas, x, y, "text") writes a line of text in the picture
// (the pen's colour; its size is the text's, 1: a character every 6 pixels;
// UTF-8, the accented letters of Latin-1 are drawn), uiDrawPixels(canvas,
// x, y, pixels, w, h) copies RGB565 pixels into it.
// uiCanvasClear(), uiCanvasSave(canvas, "name") and uiCanvasLoad() (0, or
// -1). uiInput("Save", "File name:", "drawing") asks for a line of text.
//
// uiImage(x, y, w, h, "cover.bmp") shows a picture from a BMP file (read
// with the port's loadFile(); uncompressed, 1, 4 or 8 bits with a palette,
// 16, 24 or 32 bits), scaled to fit it whole, centred on its backColor.
// cover.text = "other.bmp"; shows another one. Up to 4; with a function
// (uiOnPress()) a touch on it calls it. On a host whose port has
// loadImage(), a file of another kind is shown the same way:
// uiImage(x, y, w, h, "photo.jpg"), a JPEG picture at the size chosen.
//
// uiList(x, y, w, h) is a list of lines to choose from: uiListAdd(list,
// "A line") adds one (up to 32, of 39 characters), uiListClear(list)
// empties it, uiListCount(list) counts them. Its value is the line chosen,
// from 0 (-1: none; list.value = 2; chooses one and brings it into view),
// uiText(list) that line. Its function is called when a line is touched or,
// with the frame on it, Enter pressed (up and down choose the line). A
// finger sliding on it scrolls it; a bar at its right shows where the lines
// shown are. Up to 2.
//
// uiTheme(1) before uiBegin() gives the console look, in the style of the
// LCARS screens of 1980s science fiction: a black panel in a frame of flat
// coloured bars (a side bar joined by rounded elbows to segmented top and
// bottom bars, the title at the top bar's end), pill buttons, tall
// capitals in a condensed font of its own (script_ui_font_console.h). uiTheme(0) is the classic look,
// uiTheme(2) the compact look: the classic one with its texts at size 1
// (the 5x7 font as it is) and thinner title bar, menu bar, side-button row,
// lists and message windows, for small screens (480 x 320). uiRowHeight()
// gives a comfortable height for a button or a line in the look in use
// (at 480 wide: 18 in the compact look, 36 in the classic and console ones). uiSideButton("Quit") puts a
// button in the frame's side bar (a row at the bottom in the classic look):
// create them first. uiTop(), uiWidth() and uiHeight() give the room for
// the widgets, whose x counts from its left: a layout computed from them
// fits both looks. Each look has a colour scheme: uiColor(role) gives one
// of its colours (3 accent, 4 second, 5 third, 6 alert, 7 quiet...), to
// colour a widget without writing a colour, and uiSetColor(role, colour)
// changes one for the whole application. The align property places a text: 0 automatic, 1 left,
// 2 centre, 3 right (a console button's label at its bottom right).
//
// One application at a time (the screen is one): uiBegin() starts anew.
// At most SCRIPT_UI_MAX widgets (a menu and each of its lines is one),
// texts of SCRIPT_UI_TEXT - 1 characters.

#include <stddef.h>
#include <stdint.h>

#define SCRIPT_UI_MAX 48
#define SCRIPT_UI_TEXT 96

// the keys the port's key() gives besides characters
#define SCRIPT_UI_KEY_TAB 9
#define SCRIPT_UI_KEY_ENTER 10
#define SCRIPT_UI_KEY_ESCAPE 27
#define SCRIPT_UI_KEY_UP 128
#define SCRIPT_UI_KEY_DOWN 129
#define SCRIPT_UI_KEY_LEFT 130
#define SCRIPT_UI_KEY_RIGHT 131
#define SCRIPT_UI_KEY_HOME 132
#define SCRIPT_UI_KEY_END 133
#define SCRIPT_UI_KEY_DELETE 134

#define SCRIPT_UI_POINTER_CANCELLED (-1)

// uiTheme()'s looks
#define SCRIPT_UI_THEME_CLASSIC 0
#define SCRIPT_UI_THEME_CONSOLE 1
#define SCRIPT_UI_THEME_COMPACT 2

// A look's colour scheme: the roles uiColor(role) gives and uiSetColor(role,
// colour) changes. Their defaults, classic / console: background (grey /
// black), text (black / near white), button (grey / peach), accent (navy /
// orange), second (grey / lavender), third (blue / periwinkle), alert (red),
// quiet (light grey / tan), highlight (white / cream).
#define SCRIPT_UI_COLOR_BACKGROUND 0
#define SCRIPT_UI_COLOR_TEXT 1
#define SCRIPT_UI_COLOR_BUTTON 2
#define SCRIPT_UI_COLOR_ACCENT 3
#define SCRIPT_UI_COLOR_SECOND 4
#define SCRIPT_UI_COLOR_THIRD 5
#define SCRIPT_UI_COLOR_ALERT 6
#define SCRIPT_UI_COLOR_QUIET 7
#define SCRIPT_UI_COLOR_HIGHLIGHT 8
#define SCRIPT_UI_COLORS 9

// uiDraw()'s shapes
#define SCRIPT_UI_LINE 1
#define SCRIPT_UI_RECTANGLE 2
#define SCRIPT_UI_ELLIPSE 3
#define SCRIPT_UI_FILLED_RECTANGLE 4
#define SCRIPT_UI_FILLED_ELLIPSE 5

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
#define SCRIPT_UI_ALIGN 10
#define SCRIPT_UI_VALIGN 11

// the align property's values: automatic (a button's label in its middle,
// a label's text at its left, or at its right on a colour), left, centre,
// right (in the console look, a button's label at its bottom right)
#define SCRIPT_UI_ALIGN_AUTO 0
#define SCRIPT_UI_ALIGN_LEFT 1
#define SCRIPT_UI_ALIGN_CENTRE 2
#define SCRIPT_UI_ALIGN_RIGHT 3

// the valign property's values, in the console look (a button's label, a
// side bar's button's, a label's text): automatic (a button's in its
// middle, at the bottom when align is right; a side button's at the
// bottom; a label's in the middle), top, middle, bottom
#define SCRIPT_UI_VALIGN_AUTO 0
#define SCRIPT_UI_VALIGN_TOP 1
#define SCRIPT_UI_VALIGN_MIDDLE 2
#define SCRIPT_UI_VALIGN_BOTTOM 3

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
    // 1 while down, 0 when up, SCRIPT_UI_POINTER_CANCELLED on lost input.
    // Report coordinates on release as well as while down. NULL: no touch.
    int (*pointer)(int *x, int *y);
    // the next key pressed, 0 when none is waiting; NULL: no keyboard
    int (*key)(void);
    // waits (and lets the host stop the script: it may not return)
    void (*wait)(int ms);
    // Optional: uiBegin() was called, before anything is drawn (the host
    // readies the screen, width() and height() are asked after it).
    void (*begin)(void) = NULL;
    // Optional: a rectangle of RGB565 pixels (rows `stride` pixels apart) to
    // the screen, for a canvas's picture. NULL: drawn with fill().
    void (*blit)(int x, int y, int w, int h, const uint16_t *pixels, int stride) = NULL;
    // Optional: a file written whole (0, or -1) and read (the bytes read,
    // at most max, or -1), for uiCanvasSave() and uiCanvasLoad(). NULL: they
    // give -1.
    int (*saveFile)(const char *name, const void *data, int size) = NULL;
    int (*loadFile)(const char *name, void *data, int max) = NULL;
    // Optional: a widget was pressed (a button, a line of a menu or of a
    // list, a button of a message), by a finger or a key, before its
    // function is called: for a sound, a vibration. theme: the look in use
    // (SCRIPT_UI_THEME_...). It must not wait. With it, the console look's
    // top left block is a switch, SOUND ON / SOUND OFF (scriptUiSound()).
    void (*feedback)(int theme) = NULL;
    // Optional: a picture file the toolkit does not read itself (a JPEG, on
    // a host that has a decoder) as RGB565 pixels, w x h of them in rows,
    // no larger than fitW x fitH when the host can make it so (the toolkit
    // scales what it gets all the same). The pixels are malloc()ed: the
    // toolkit free()s them. NULL when the file cannot be shown (the host
    // says why: the toolkit leaves the image empty). With it, uiImage()
    // shows such files: every name that does not end in .bmp.
    uint16_t *(*loadImage)(const char *name, int fitW, int fitH, int *w, int *h) = NULL;
};
void scriptSetUiPort(const ScriptUiPort *port);

// Binds the ui... functions.
void registerUiBuiltins();

// The same calls from C++ (a host's own screens, tests). handle: the
// script's _handle_, or 0 when no script's functions are to be called.
void scriptUiBegin(const char *title, uint32_t handle);
// For the host, once a script that used the toolkit has ended: the memory
// of its images and canvases given back (the next uiBegin() does it too).
void scriptUiRelease();
int scriptUiButton(int x, int y, int w, int h, const char *text);
int scriptUiIcon(int x, int y, int w, int h, const char *name);
int scriptUiPopup(int id, const char *options, int current);
int scriptUiPopupBeside(int line, const char *options, int current);
void scriptUiKeys(int on);
int scriptUiLabel(int x, int y, int w, int h, const char *text);
int scriptUiCheckbox(int x, int y, int w, int h, const char *text);
int scriptUiSlider(int x, int y, int w, int h, int min, int max);
int scriptUiTextBox(int x, int y, int w, int h, const char *text);
const char *scriptUiText(int id);
// a window over the application; the number of the button pressed, from 0
int scriptUiMessage(const char *title, const char *text, const char *buttons);
// a line of text asked for; "" when cancelled
const char *scriptUiInput(const char *title, const char *label, const char *initial);
int scriptUiMenu(const char *title);
int scriptUiMenuItem(int menu, const char *text);
int scriptUiDropdown(int x, int y, int w, int h, const char *options);
int scriptUiCanvas(int x, int y, int w, int h);
int scriptUiImage(int x, int y, int w, int h, const char *file);
int scriptUiList(int x, int y, int w, int h);
int scriptUiListAdd(int id, const char *text);
void scriptUiListClear(int id);
int scriptUiListCount(int id);
void scriptUiPen(int color, int size);
void scriptUiDraw(int id, int shape, int x0, int y0, int x1, int y1);
void scriptUiPreview(int id, int shape, int x0, int y0, int x1, int y1);
void scriptUiCanvasClear(int id, int color);
int scriptUiDrawText(int id, int x, int y, const char *text);
void scriptUiDrawPixels(int id, int x, int y, const uint16_t *pixels, int w, int h);
int scriptUiCanvasSave(int id, const char *name);
int scriptUiCanvasLoad(int id, const char *name);
int scriptUiPointerX();
int scriptUiPointerY();
int scriptUiPointerDown();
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
// the look of the next uiBegin(): SCRIPT_UI_THEME_CLASSIC or _CONSOLE
void scriptUiTheme(int theme);
// the room for the widgets (less the console's frame), the screen's height
int scriptUiSideButton(const char *text);
int scriptUiTop();
int scriptUiColor(int role);
void scriptUiSetColor(int role, int color);
// the sound of the port's feedback(): on (1, the default) or off; in the
// console look a touch on the frame's top left block does the same
void scriptUiSound(int on);
int scriptUiSoundOn();
int scriptUiWidth();
// a comfortable height for a button or a line of text in the look in use
int scriptUiRowHeight();
int scriptUiHeight();

#endif
