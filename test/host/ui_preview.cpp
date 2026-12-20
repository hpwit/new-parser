// ui_preview: script_ui.cpp's widgets drawn on the host into PPM pictures,
// through a ScriptUiPort that fills a memory frame: what an application
// looks like without a board.   make ui_preview && build/ui_preview out_dir
#include "script_ui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

static int W = 480, H = 320;
static std::vector<uint8_t> frame;
static std::string outDir = ".";
// the input the scenes play
static int pointerDown = 0, pointerX = 0, pointerY = 0;
static std::vector<int> keys;

static int pWidth() { return W; }
static int pHeight() { return H; }
static void pFill(int x, int y, int w, int h, uint32_t rgb)
{
    for (int j = y < 0 ? 0 : y; j < y + h && j < H; j++)
        for (int i = x < 0 ? 0 : x; i < x + w && i < W; i++)
        {
            uint8_t *p = &frame[(size_t)(j * W + i) * 3];
            p[0] = (uint8_t)(rgb >> 16);
            p[1] = (uint8_t)(rgb >> 8);
            p[2] = (uint8_t)rgb;
        }
}
static void pPresent() {}
// a canvas's pixels (RGB565) into the frame
static void pBlit(int x, int y, int w, int h, const uint16_t *pixels, int stride)
{
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
        {
            const uint16_t c = pixels[(size_t)j * stride + i];
            if (x + i < 0 || y + j < 0 || x + i >= W || y + j >= H)
                continue;
            uint8_t *p = &frame[(size_t)((y + j) * W + x + i) * 3];
            p[0] = (uint8_t)(((c >> 11) & 31) * 255 / 31);
            p[1] = (uint8_t)(((c >> 5) & 63) * 255 / 63);
            p[2] = (uint8_t)((c & 31) * 255 / 31);
        }
}
// files kept in memory
static std::vector<std::pair<std::string, std::string>> files;
static int pSave(const char *name, const void *data, int size)
{
    for (auto &f : files)
        if (f.first == name)
        {
            f.second.assign((const char *)data, (size_t)size);
            return 0;
        }
    files.push_back({name, std::string((const char *)data, (size_t)size)});
    return 0;
}
static int pLoad(const char *name, void *data, int max)
{
    for (auto &f : files)
        if (f.first == name)
        {
            const int n = (int)f.second.size() < max ? (int)f.second.size() : max;
            memcpy(data, f.second.data(), (size_t)n);
            return n;
        }
    return -1;
}
static int pPointer(int *x, int *y)
{
    *x = pointerX;
    *y = pointerY;
    return pointerDown;
}
static int pKey()
{
    if (keys.empty())
        return 0;
    int k = keys.front();
    keys.erase(keys.begin());
    return k;
}
static void save(const char *name);
static void pWait(int);
static void gallery();
static void player();
static void playerCompact();

// the pictures' names: "c_" before them in the console look
static std::string prefix;
// where the widgets' x = 0 is on the screen (the console's frame)
static bool consoleLook = false;
static int originX() { return consoleLook ? (W - W / 40) - scriptUiWidth() : 0; }

static void save(const char *name)
{
    std::string path = outDir + "/" + prefix + name + ".ppm";
    FILE *f = fopen(path.c_str(), "wb");
    if (f == NULL)
    {
        printf("cannot write %s\n", path.c_str());
        exit(1);
    }
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    fwrite(frame.data(), 1, frame.size(), f);
    fclose(f);
    printf("%s\n", path.c_str());
}

// a finger at (x, y) in the widgets' coordinates
static void touch(int x, int y)
{
    pointerDown = 1;
    pointerX = x + originX();
    pointerY = y;
    scriptUiUpdate();
}
static void lift()
{
    pointerDown = 0;
    scriptUiUpdate();
}

// A message box waits for one of its buttons: at its first wait, the
// picture is saved and Enter pressed.
static const char *shotAtWait = NULL;
static int keyAtWait = SCRIPT_UI_KEY_ENTER; // what closes the window after the picture

static void messageShot(const char *name, const char *title, const char *text, const char *buttons)
{
    shotAtWait = name;
    scriptUiMessage(title, text, buttons);
}

// The scenes are docs/ui's scripts, built with the same calls.

// docs/ui/1_hello.sc
static void hello()
{
    scriptUiBegin("Hello", 0);
    scriptUiButton(20, 50, 180, 50, "Press me");
    scriptUiUpdate();
    save("1_hello");
    touch(60, 70);
    save("1_hello_pressed");
    lift();
    messageShot("1_hello_message", "Hello", "You pressed the button.", "OK");
}

// docs/ui/2_quit.sc
static void quit()
{
    scriptUiBegin("Two buttons", 0);
    scriptUiButton(20, 50, 180, 50, "Press me");
    scriptUiButton(220, 50, 120, 50, "Quit");
    scriptUiUpdate();
    save("2_quit");
    messageShot("2_quit_question", "Quit", "Leave the application?", "Yes|No");
    // the keyboard: the frame of dots on a button
    keys = {SCRIPT_UI_KEY_TAB, SCRIPT_UI_KEY_TAB};
    scriptUiUpdate();
    save("2_quit_keyboard");
}

// docs/ui/3_textbox.sc
static void textbox()
{
    scriptUiBegin("Text box", 0);
    scriptUiLabel(20, 44, 200, 28, "Your name:");
    int name = scriptUiTextBox(20, 76, 300, 40, "");
    scriptUiButton(20, 134, 140, 46, "Greet");
    scriptUiButton(180, 134, 140, 46, "Clear");
    scriptUiButton(340, 134, 120, 46, "Quit");
    scriptUiUpdate();
    // a touch in the box, then typing
    touch(60, 90);
    lift();
    keys = {'Y', 'v', 'e', 's'};
    scriptUiUpdate();
    save("3_textbox");
    messageShot("3_textbox_message", "Hello", scriptUiText(name), "OK");
}

// docs/ui/4_counter.sc
static void counter()
{
    scriptUiBegin("Counter", 0);
    int shown = scriptUiLabel(20, 44, 300, 50, "0");
    scriptUiButton(20, 110, 100, 56, "+1");
    scriptUiButton(135, 110, 100, 56, "-1");
    scriptUiButton(250, 110, 100, 56, "Reset");
    scriptUiButton(365, 110, 95, 56, "Quit");
    scriptUiSetNumber(shown, 12);
    scriptUiUpdate();
    save("4_counter");
    // from the keyboard: the frame moved to Reset with the arrows
    keys = {SCRIPT_UI_KEY_RIGHT, SCRIPT_UI_KEY_RIGHT, SCRIPT_UI_KEY_RIGHT};
    scriptUiUpdate();
    save("4_counter_keyboard");
}

// docs/ui/5_options.sc
static void options()
{
    scriptUiBegin("Options", 0);
    int sound = scriptUiCheckbox(20, 48, 200, 34, "Sound");
    scriptUiLabel(20, 96, 100, 34, "Volume");
    int volume = scriptUiSlider(130, 96, 240, 34, 0, 100);
    int shown = scriptUiLabel(385, 96, 80, 34, "40");
    scriptUiButton(20, 160, 120, 46, "Quit");
    scriptUiSetValue(sound, 1);
    scriptUiSetValue(volume, 40);
    scriptUiUpdate();
    save("5_options");
    // the box unticked: the slider greyed
    scriptUiSetValue(sound, 0);
    scriptUiSet(volume, SCRIPT_UI_ENABLED, 0);
    (void)shown;
    scriptUiUpdate();
    save("5_options_off");
}

// docs/ui/6_colors.sc
static void colors()
{
    scriptUiBegin("Colours", 0);
    int sample = scriptUiLabel(20, 44, 440, 50, "Choose a colour");
    scriptUiSet(sample, SCRIPT_UI_BACK_COLOR, 0xFFFFE0);
    scriptUiSet(sample, SCRIPT_UI_BORDER_COLOR, 0x000000);
    int red = scriptUiButton(20, 110, 135, 50, "Red");
    int green = scriptUiButton(172, 110, 135, 50, "Green");
    int blue = scriptUiButton(325, 110, 135, 50, "Blue");
    scriptUiSet(red, SCRIPT_UI_BACK_COLOR, 0xB23A3A);
    scriptUiSet(green, SCRIPT_UI_BACK_COLOR, 0x2E7D32);
    scriptUiSet(blue, SCRIPT_UI_BACK_COLOR, 0x1E4FA3);
    scriptUiSet(blue, SCRIPT_UI_TEXT_COLOR, 0xFFFF80);
    scriptUiCheckbox(20, 176, 200, 34, "Hide it");
    int off = scriptUiButton(240, 176, 220, 40, "Greyed");
    scriptUiSet(off, SCRIPT_UI_ENABLED, 0);
    scriptUiButton(20, 230, 120, 46, "Quit");
    scriptUiUpdate();
    save("6_colors");
    // Green pressed
    scriptUiSet(sample, SCRIPT_UI_BACK_COLOR, 0x2E7D32);
    scriptUiSetText(sample, "Green");
    scriptUiUpdate();
    save("6_colors_green");
}

// docs/ui/7_calculator.sc: 20 keys placed from the screen's size, and the
// script's own logic, word for word, so that its arithmetic is checked here
// (press() is what a button's uiOnPress() does on a board).
namespace calc
{
#define KEYS 20
const char *faces = "789/r456*%123-s0.=+o";
int buttons[KEYS];
int result, pending;
char one[2];
float acc = 0.0f, entry = 0.0f, scale = 1.0f;
int op = 0, fresh = 1, point = 0, decimals = 0, digits = 0;
std::string lastError;

float root(float x)
{
    if (x <= 0.0f)
        return 0.0f;
    float r = x;
    if (r < 1.0f)
        r = 1.0f;
    for (int i = 0; i < 24; i++)
        r = (r + x / r) * 0.5f;
    return r;
}
void showOp()
{
    one[0] = (char)op;
    one[1] = 0;
    scriptUiSetText(pending, one);
}
void showResult()
{
    scriptUiSetFloat(result, entry, -6);
    fresh = 1;
}
void clearAll()
{
    acc = 0.0f;
    entry = 0.0f;
    op = 0;
    fresh = 1;
    showOp();
    scriptUiSetText(result, "0");
}
void fail(const char *why)
{
    clearAll();
    lastError = why;
}
void startNumber()
{
    if (fresh == 1)
    {
        entry = 0.0f;
        fresh = 0;
        point = 0;
        decimals = 0;
        digits = 0;
        scale = 1.0f;
    }
}
void typeDigit(int d)
{
    startNumber();
    if (digits >= 7)
        return;
    digits++;
    float f = (float)d;
    if (point == 0)
        entry = entry * 10.0f + f;
    else
    {
        scale = scale / 10.0f;
        entry = entry + f * scale;
        decimals++;
    }
    scriptUiSetFloat(result, entry, decimals);
}
int apply()
{
    if (op == 0)
        acc = entry;
    else if (op == '+')
        acc = acc + entry;
    else if (op == '-')
        acc = acc - entry;
    else if (op == '*')
        acc = acc * entry;
    else if (op == '/')
    {
        if (entry == 0.0f)
            return 0;
        acc = acc / entry;
    }
    entry = acc;
    return 1;
}
void onKey(int c)
{
    if (c >= '0' && c <= '9')
        typeDigit(c - '0');
    else if (c == '.')
    {
        startNumber();
        point = 1;
        scriptUiSetFloat(result, entry, 0);
    }
    else if (c == 'r')
    {
        if (entry < 0.0f)
        {
            fail("No square root of a negative number.");
            return;
        }
        entry = root(entry);
        showResult();
    }
    else if (c == 's')
    {
        entry = sinf(entry * 0.01745329f);
        showResult();
    }
    else if (c == 'o')
    {
        entry = sinf((entry + 90.0f) * 0.01745329f);
        showResult();
    }
    else if (c == '%')
    {
        if (op != 0)
            entry = acc * entry / 100.0f;
        else
            entry = entry / 100.0f;
        showResult();
    }
    else
    {
        if (apply() == 0)
        {
            fail("Cannot divide by 0.");
            return;
        }
        op = c;
        if (c == '=')
            op = 0;
        showResult();
        showOp();
    }
}
// the keys typed, then what the number shows
std::string type(const char *typed)
{
    lastError.clear();
    for (const char *t = typed; *t != 0; t++)
        if (*t == 'c')
            clearAll();
        else
            onKey(*t);
    return lastError.empty() ? scriptUiText(result) : "error: " + lastError;
}
} // namespace calc

static void calculator()
{
    using namespace calc;
    scriptUiBegin("Calculator", 0);
    const int m = 6, top = 30, resultH = H / 7, lastH = H / 9;
    result = scriptUiLabel(m * 2, top, W - m * 4 - resultH, resultH, "0");
    pending = scriptUiLabel(W - m * 2 - resultH, top, resultH, resultH, "");
    const int gridTop = top + resultH + m, cellW = (W - m * 6) / 5;
    const int cellH = (H - gridTop - lastH - m * 2) / 4 - m;
    for (int i = 0; i < KEYS; i++)
    {
        const int c = faces[i];
        char text[2] = {(char)c, 0};
        buttons[i] = scriptUiButton(m + (i % 5) * (cellW + m), gridTop + (i / 5) * (cellH + m), cellW, cellH, text);
        scriptUiKey(buttons[i], c);
        if (c == 'r')
            scriptUiSetText(buttons[i], "sqrt");
        if (c == 's')
            scriptUiSetText(buttons[i], "sin");
        if (c == 'o')
            scriptUiSetText(buttons[i], "cos");
        if (c == '=')
            scriptUiSet(buttons[i], SCRIPT_UI_BACK_COLOR, 0x2E7D32);
        else if (c == 'r' || c == 's' || c == 'o' || c == '%')
            scriptUiSet(buttons[i], SCRIPT_UI_BACK_COLOR, 0x1E4FA3);
        else if (c != '.' && (c < '0' || c > '9'))
        {
            scriptUiSet(buttons[i], SCRIPT_UI_BACK_COLOR, 0x8A5A00);
            scriptUiSet(buttons[i], SCRIPT_UI_TEXT_COLOR, 0xFFE0A0);
        }
    }
    scriptUiSet(result, SCRIPT_UI_BACK_COLOR, 0x0B1F14);
    scriptUiSet(result, SCRIPT_UI_TEXT_COLOR, 0x7CFC9A);
    scriptUiSet(result, SCRIPT_UI_BORDER_COLOR, 0x2E7D32);
    scriptUiSet(pending, SCRIPT_UI_BACK_COLOR, 0x0B1F14);
    scriptUiSet(pending, SCRIPT_UI_TEXT_COLOR, 0xFFD54F);
    scriptUiSet(pending, SCRIPT_UI_BORDER_COLOR, 0x2E7D32);
    const int half = (W - m * 3) / 2;
    int clear = scriptUiButton(m, H - lastH - m, half, lastH, "Clear");
    scriptUiButton(m * 2 + half, H - lastH - m, half, lastH, "Quit");
    scriptUiSet(clear, SCRIPT_UI_BACK_COLOR, 0xB23A3A);

    // the arithmetic: the keys typed, and what the number must show
    static const char *const checks[][2] = {
        {"c12.5*4=", "50"},      {"c2r", "1.414214"},     {"c30s", "0.5"},        {"c60o", "0.5"},
        {"c200+10%=", "220"},    {"c50%", "0.5"},         {"c1/0=", "error: Cannot divide by 0."},
        {"c1.50", "1.50"},       {"c0.05+0.1=", "0.15"},  {"c7-9=", "-2"},        {"c7-9=r", "error: No square root of a negative number."},
        {"c9r+16r=", "7"},       {"c1/3=", "0.333333"},   {"c2*3*4=", "24"},      {"c90s", "1"},
        {"c90o", "0"},           {"c12345678", "1234567"},
    };
    int wrong = 0;
    for (unsigned i = 0; i < sizeof(checks) / sizeof(checks[0]); i++)
    {
        std::string got = type(checks[i][0]);
        if (got != checks[i][1])
        {
            printf("calculator: %s gives %s, expected %s\n", checks[i][0], got.c_str(), checks[i][1]);
            wrong++;
        }
    }
    printf("calculator: %d of %d sequences right\n", (int)(sizeof(checks) / sizeof(checks[0])) - wrong,
           (int)(sizeof(checks) / sizeof(checks[0])));
    // the picture: 12.5 typed, then *, then 4
    type("c12.5*4");
    scriptUiUpdate();
    save("7_calculator");
    // a result with decimals: the root of 2
    type("c2r");
    scriptUiUpdate();
    save("7_calculator_root");
    // an error is a message
    type("c1/0=");
    scriptUiUpdate();
    messageShot("7_calculator_error", "Calculator", "Cannot divide by 0.", "OK");
}

// docs/ui/8_paint.sc: menus, dropdown lists, a picture
static void paint()
{
    scriptUiBegin("Paint", 0);
    int file = scriptUiMenu("File");
    scriptUiMenuItem(file, "New");
    scriptUiMenuItem(file, "Open...");
    scriptUiMenuItem(file, "Save...");
    scriptUiMenuItem(file, "Quit");
    int help = scriptUiMenu("Help");
    scriptUiMenuItem(help, "About...");
    const int top = 56;
    int shape = scriptUiDropdown(6, top, 160, 30, "Pen|Line|Box|Oval|Full box|Full oval");
    int size = scriptUiDropdown(172, top, 110, 30, "1 px|2 px|4 px|8 px|12 px");
    int colour = scriptUiDropdown(288, top, scriptUiWidth() - 294, 30, "Black|Red|Green|Blue|Yellow|Orange|Purple|White");
    scriptUiSetValue(size, 1);
    int canvas = scriptUiCanvas(6, top + 36, scriptUiWidth() - 12, scriptUiHeight() - top - 42);
    scriptUiUpdate();
    save("8_paint");

    // a drawing: what the script's onCanvas() draws
    scriptUiPen(0x1E4FA3, 4);
    scriptUiDraw(canvas, SCRIPT_UI_RECTANGLE, 30, 30, 170, 150);
    scriptUiPen(0xFBC02D, 2);
    scriptUiDraw(canvas, SCRIPT_UI_FILLED_ELLIPSE, 330, 20, 400, 90);
    scriptUiPen(0x2E7D32, 4);
    scriptUiDraw(canvas, SCRIPT_UI_FILLED_RECTANGLE, 0, 170, W, 230);
    scriptUiPen(0xD32F2F, 4);
    scriptUiDraw(canvas, SCRIPT_UI_LINE, 30, 30, 100, -20 + 30);
    scriptUiDraw(canvas, SCRIPT_UI_LINE, 100, 10, 170, 30);
    scriptUiPen(0x000000, 2);
    scriptUiDraw(canvas, SCRIPT_UI_RECTANGLE, 85, 95, 115, 150);
    scriptUiPen(0x7B1FA2, 2);
    for (int i = 0; i < 60; i++) // the pen: short lines
        scriptUiDraw(canvas, SCRIPT_UI_LINE, 200 + i * 2, 120 + (int)(18 * sin(i * 0.3)), 202 + i * 2,
                     120 + (int)(18 * sin((i + 1) * 0.3)));
    scriptUiSetValue(shape, 3);
    scriptUiSetValue(colour, 5);
    // an oval being placed: shown over the picture
    scriptUiPen(0xEF6C00, 4);
    scriptUiPreview(canvas, SCRIPT_UI_ELLIPSE, 230, 25, 300, 80);
    scriptUiUpdate();
    save("8_paint_drawing");
    scriptUiDraw(canvas, SCRIPT_UI_ELLIPSE, 230, 25, 300, 80);

    // saved, erased, read back, saved again: the same bytes
    const int saved = scriptUiCanvasSave(canvas, "drawing");
    scriptUiCanvasClear(canvas, 0xFFFFFF);
    const int loaded = scriptUiCanvasLoad(canvas, "drawing");
    scriptUiCanvasSave(canvas, "again");
    printf("paint: save %d, load %d, %d bytes for %d pixels, read back %s\n", saved, loaded,
           files.empty() ? 0 : (int)files[0].second.size(), (W - 16) * (H - top - 46),
           files.size() == 2 && files[0].second == files[1].second ? "the same" : "DIFFERENT");
    printf("paint: a missing file gives %d\n", scriptUiCanvasLoad(canvas, "nothing"));
    scriptUiUpdate();

    // the File menu open (a touch on it), then closed with Escape
    shotAtWait = "8_paint_menu";
    keyAtWait = SCRIPT_UI_KEY_ESCAPE;
    if (consoleLook)
        touch(W / 8 + 4 - W / 16 + 12, H / 32);
    else
        touch(20, 36);
    lift();
    // the list of shapes open
    shotAtWait = "8_paint_list";
    keyAtWait = SCRIPT_UI_KEY_ESCAPE;
    touch(40, top + 10);
    lift();
    // the name asked for
    shotAtWait = "8_paint_save";
    keyAtWait = SCRIPT_UI_KEY_ESCAPE;
    scriptUiInput("Save", "File name:", "drawing");
    scriptUiUpdate();
}

// ---- the console look ----

// docs/ui/console/7_calculator.sc: the calculator, its layout from uiTop(),
// uiWidth() and uiHeight(), after 1234.5 x was typed
static void consoleCalculator()
{
    static const char *faces = "789/r456*%123-s0.=+o";
    scriptUiBegin("Calculator", 0);
    scriptUiSideButton("Clear");
    scriptUiSideButton("Quit");
    const int w = scriptUiWidth(), h = scriptUiHeight(), top = scriptUiTop(), m = 8;
    const int displayH = h / 6, opW = displayH * 3 / 2;
    int caption = scriptUiLabel(0, top - 10, 100, 18, "Entry");
    scriptUiSet(caption, SCRIPT_UI_TEXT_COLOR, scriptUiColor(SCRIPT_UI_COLOR_ACCENT));
    const int numberTop = top + 8;
    int result = scriptUiLabel(0, numberTop, w - opW - m * 2, displayH, "1234.5");
    scriptUiSet(result, SCRIPT_UI_ALIGN, SCRIPT_UI_ALIGN_RIGHT);
    scriptUiSet(result, SCRIPT_UI_TEXT_COLOR, scriptUiColor(SCRIPT_UI_COLOR_ACCENT));
    int line = scriptUiLabel(0, numberTop + displayH + 2, w - opW - m * 2, 3, "");
    scriptUiSet(line, SCRIPT_UI_BACK_COLOR, scriptUiColor(SCRIPT_UI_COLOR_ACCENT));
    int pending = scriptUiButton(w - opW, numberTop + displayH / 4, opW, displayH / 2, "x");
    scriptUiSet(pending, SCRIPT_UI_BACK_COLOR, scriptUiColor(SCRIPT_UI_COLOR_ACCENT));
    const int gridTop = numberTop + displayH + 16, cellW = (w - m * 4) / 5, cellH = (h - gridTop - m * 3) / 4;
    for (int i = 0; i < 20; i++)
    {
        const int c = faces[i];
        char text[2] = {(char)c, 0};
        int b = scriptUiButton((i % 5) * (cellW + m), gridTop + (i / 5) * (cellH + m), cellW, cellH, text);
        scriptUiKey(b, c);
        if (c == '*')
            scriptUiSetText(b, "x");
        if (c == 'r')
            scriptUiSetText(b, "sqrt");
        if (c == 's')
            scriptUiSetText(b, "sin");
        if (c == 'o')
            scriptUiSetText(b, "cos");
        if (c == '=')
            scriptUiSet(b, SCRIPT_UI_BACK_COLOR, scriptUiColor(SCRIPT_UI_COLOR_THIRD));
        else if (c == 'r' || c == 's' || c == 'o' || c == '%')
        {
            scriptUiSet(b, SCRIPT_UI_BACK_COLOR, scriptUiColor(SCRIPT_UI_COLOR_SECOND));
            scriptUiSet(b, SCRIPT_UI_ALIGN, SCRIPT_UI_ALIGN_RIGHT);
        }
        else if (c != '.' && (c < '0' || c > '9'))
            scriptUiSet(b, SCRIPT_UI_BACK_COLOR, scriptUiColor(SCRIPT_UI_COLOR_ACCENT));
    }
    // the keyboard's frame on 5
    keys = {SCRIPT_UI_KEY_DOWN, SCRIPT_UI_KEY_DOWN, SCRIPT_UI_KEY_RIGHT};
    scriptUiUpdate();
    save("7_calculator");
    messageShot("7_calculator_error", "Calculator", "Cannot divide by 0.", "OK");
}

// docs/ui/console/9_panel.sc: the home-control panel
static void consolePanel()
{
    static const char *const roomNames[4] = {"LIGHTS", "HEATING", "DOORS", "ALARM"};
    static const int on[4] = {1, 1, 0, 0};
    scriptUiBegin("Home control", 0);
    const int dayAccent = scriptUiColor(SCRIPT_UI_COLOR_ACCENT);
    scriptUiSideButton("All off");
    scriptUiSideButton("Exit");
    const int w = scriptUiWidth(), h = scriptUiHeight(), top = scriptUiTop(), m = 10, left = w * 2 / 5;
    int bh = (h - top - m * 3) / 4;
    if (bh > 60)
        bh = 60;
    int rooms[4];
    for (int k = 0; k < 4; k++)
    {
        char text[24];
        snprintf(text, sizeof(text), "%s %s", roomNames[k], on[k] ? "ON" : "OFF");
        rooms[k] = scriptUiButton(0, top + k * (bh + m), left - m, bh, text);
        scriptUiSet(rooms[k], SCRIPT_UI_BACK_COLOR, on[k] ? dayAccent : 0x4A4A52);
        scriptUiSet(rooms[k], SCRIPT_UI_TEXT_COLOR, on[k] ? 0x000000 : 0xAAAAAA);
    }
    const int x = left + m, rw = w - x;
    scriptUiLabel(x, top, rw, 24, "Temperature");
    int t = scriptUiSlider(x, top + 30, rw - 60, 30, 15, 28);
    int reading = scriptUiLabel(x + rw - 50, top + 30, 50, 30, "21");
    scriptUiSet(reading, SCRIPT_UI_TEXT_COLOR, dayAccent);
    scriptUiSetValue(t, 21);
    int night = scriptUiCheckbox(x, top + 76, rw, 30, "Night mode");
    int status = scriptUiLabel(x, h - 34, rw, 30, "Heating on");
    scriptUiSet(status, SCRIPT_UI_BACK_COLOR, scriptUiColor(SCRIPT_UI_COLOR_THIRD));
    scriptUiUpdate();
    save("9_panel");
    // Night mode: the scheme's accent becomes its alert colour, for the
    // frame and everything that takes it (the script's onNight())
    scriptUiSetValue(night, 1);
    scriptUiSetColor(SCRIPT_UI_COLOR_ACCENT, scriptUiColor(SCRIPT_UI_COLOR_ALERT));
    scriptUiSet(reading, SCRIPT_UI_TEXT_COLOR, scriptUiColor(SCRIPT_UI_COLOR_ACCENT));
    for (int k = 0; k < 4; k++)
        if (on[k])
            scriptUiSet(rooms[k], SCRIPT_UI_BACK_COLOR, scriptUiColor(SCRIPT_UI_COLOR_ACCENT));
    scriptUiSetText(status, "Night mode");
    scriptUiUpdate();
    save("9_panel_night");
    scriptUiSetColor(SCRIPT_UI_COLOR_ACCENT, dayAccent);
}

// docs/ui/console/1_hello.sc to 6_colors.sc and 8_paint.sc: the scripts'
// own layouts, from uiTop() and uiWidth()
static int sideQuit()
{
    // its colour is the scheme's
    return scriptUiSideButton("Quit");
}

static void consoleHello()
{
    scriptUiBegin("Hello", 0);
    const int top = scriptUiTop();
    scriptUiButton(0, top, 180, 44, "Press me");
    scriptUiUpdate();
    save("1_hello");
    touch(60, top + 20);
    save("1_hello_pressed");
    lift();
    messageShot("1_hello_message", "Hello", "You pressed the button.", "OK");
}

static void consoleQuit()
{
    scriptUiBegin("Two buttons", 0);
    sideQuit();
    scriptUiButton(0, scriptUiTop(), 180, 44, "Press me");
    scriptUiUpdate();
    save("2_quit");
    messageShot("2_quit_question", "Quit", "Leave the application?", "Yes|No");
}

static void consoleTextbox()
{
    scriptUiBegin("Text box", 0);
    sideQuit();
    const int top = scriptUiTop(), w = scriptUiWidth(), boxW = w < 300 ? w : 300;
    scriptUiLabel(0, top, 200, 24, "Your name:");
    int name = scriptUiTextBox(0, top + 28, boxW, 40, "");
    int greet = scriptUiButton(0, top + 84, 140, 44, "Greet");
    int clear = scriptUiButton(150, top + 84, 140, 44, "Clear");
    scriptUiSet(greet, SCRIPT_UI_BACK_COLOR, scriptUiColor(SCRIPT_UI_COLOR_ACCENT));
    scriptUiSet(clear, SCRIPT_UI_BACK_COLOR, scriptUiColor(SCRIPT_UI_COLOR_QUIET));
    scriptUiUpdate();
    touch(60, top + 40);
    lift();
    keys = {'Y', 'v', 'e', 's'};
    scriptUiUpdate();
    save("3_textbox");
    messageShot("3_textbox_message", "Hello", scriptUiText(name), "OK");
}

static void consoleCounter()
{
    scriptUiBegin("Counter", 0);
    sideQuit();
    const int top = scriptUiTop(), w = scriptUiWidth(), wide = w < 340 ? w : 340;
    int caption = scriptUiLabel(0, top - 10, 100, 18, "Count");
    scriptUiSet(caption, SCRIPT_UI_TEXT_COLOR, scriptUiColor(SCRIPT_UI_COLOR_ACCENT));
    int shown = scriptUiLabel(0, top + 8, wide, 56, "12");
    scriptUiSet(shown, SCRIPT_UI_ALIGN, SCRIPT_UI_ALIGN_RIGHT);
    scriptUiSet(shown, SCRIPT_UI_TEXT_COLOR, scriptUiColor(SCRIPT_UI_COLOR_ACCENT));
    int line = scriptUiLabel(0, top + 66, wide, 3, "");
    scriptUiSet(line, SCRIPT_UI_BACK_COLOR, scriptUiColor(SCRIPT_UI_COLOR_ACCENT));
    const int bw = (wide - 20) / 3;
    scriptUiButton(0, top + 82, bw, 44, "+1");
    scriptUiButton(bw + 10, top + 82, bw, 44, "-1");
    int reset = scriptUiButton((bw + 10) * 2, top + 82, bw, 44, "Reset");
    scriptUiSet(reset, SCRIPT_UI_BACK_COLOR, scriptUiColor(SCRIPT_UI_COLOR_HIGHLIGHT));
    scriptUiUpdate();
    save("4_counter");
}

static void consoleOptions()
{
    scriptUiBegin("Options", 0);
    sideQuit();
    const int top = scriptUiTop(), w = scriptUiWidth(), wide = w < 420 ? w : 420;
    int sound = scriptUiCheckbox(0, top, 200, 30, "Sound");
    scriptUiLabel(0, top + 44, 90, 30, "Volume");
    int volume = scriptUiSlider(100, top + 44, wide - 170, 30, 0, 100);
    int shown = scriptUiLabel(wide - 56, top + 44, 56, 30, "40");
    scriptUiSet(shown, SCRIPT_UI_ALIGN, SCRIPT_UI_ALIGN_RIGHT);
    scriptUiSet(shown, SCRIPT_UI_TEXT_COLOR, scriptUiColor(SCRIPT_UI_COLOR_ACCENT));
    scriptUiSetValue(sound, 1);
    scriptUiSetValue(volume, 40);
    scriptUiUpdate();
    save("5_options");
    scriptUiSetValue(sound, 0);
    scriptUiSet(volume, SCRIPT_UI_ENABLED, 0);
    scriptUiSet(shown, SCRIPT_UI_ENABLED, 0);
    scriptUiUpdate();
    save("5_options_off");
}

static void consoleColors()
{
    scriptUiBegin("Colours", 0);
    sideQuit();
    const int top = scriptUiTop(), w = scriptUiWidth(), wide = w < 440 ? w : 440;
    int sample = scriptUiLabel(0, top, wide, 44, "Choose a colour");
    scriptUiSet(sample, SCRIPT_UI_BACK_COLOR, scriptUiColor(SCRIPT_UI_COLOR_BUTTON));
    const int bw = (wide - 20) / 3;
    int red = scriptUiButton(0, top + 58, bw, 44, "Red");
    int green = scriptUiButton(bw + 10, top + 58, bw, 44, "Green");
    int blue = scriptUiButton((bw + 10) * 2, top + 58, bw, 44, "Blue");
    scriptUiSet(red, SCRIPT_UI_BACK_COLOR, 0xDD4444);
    scriptUiSet(green, SCRIPT_UI_BACK_COLOR, 0x66CC88);
    scriptUiSet(blue, SCRIPT_UI_BACK_COLOR, 0x5566FF);
    scriptUiSet(blue, SCRIPT_UI_TEXT_COLOR, 0xFFFF80);
    scriptUiCheckbox(0, top + 116, 180, 30, "Hide it");
    int off = scriptUiButton(wide - 200, top + 112, 200, 38, "Greyed");
    scriptUiSet(off, SCRIPT_UI_ENABLED, 0);
    scriptUiUpdate();
    save("6_colors");
    scriptUiSet(sample, SCRIPT_UI_BACK_COLOR, 0x66CC88);
    scriptUiSetText(sample, "Green");
    scriptUiUpdate();
    save("6_colors_green");
}

static void consolePaint()
{
    scriptUiBegin("Paint", 0);
    int file = scriptUiMenu("File");
    scriptUiMenuItem(file, "New");
    scriptUiMenuItem(file, "Open...");
    scriptUiMenuItem(file, "Save...");
    scriptUiMenuItem(file, "Quit");
    int help = scriptUiMenu("Help");
    scriptUiMenuItem(help, "About...");
    const int w = scriptUiWidth(), h = scriptUiHeight(), top = scriptUiTop() - 6, third = (w - 12) / 3;
    int shape = scriptUiDropdown(0, top, third, 28, "Pen|Line|Box|Oval|Full box|Full oval");
    int size = scriptUiDropdown(third + 6, top, third, 28, "1 px|2 px|4 px|8 px|12 px");
    int colour = scriptUiDropdown(third * 2 + 12, top, w - third * 2 - 12, 28,
                                  "Black|Red|Green|Blue|Yellow|Orange|Purple|White");
    scriptUiSetValue(size, 1);
    int canvas = scriptUiCanvas(0, top + 34, w, h - top - 38);
    // the drawing, in proportion to the picture
    const int cw = w - 4, ch = h - top - 42;
    scriptUiPen(0x1E4FA3, 3);
    scriptUiDraw(canvas, SCRIPT_UI_RECTANGLE, cw / 16, ch * 3 / 10, cw * 5 / 16, ch * 7 / 10);
    scriptUiPen(0xD32F2F, 3);
    scriptUiDraw(canvas, SCRIPT_UI_LINE, cw / 16, ch * 3 / 10, cw * 3 / 16, ch * 2 / 10);
    scriptUiDraw(canvas, SCRIPT_UI_LINE, cw * 3 / 16, ch * 2 / 10, cw * 5 / 16, ch * 3 / 10);
    scriptUiPen(0x000000, 2);
    scriptUiDraw(canvas, SCRIPT_UI_RECTANGLE, cw * 5 / 32, ch / 2, cw * 7 / 32, ch * 7 / 10);
    scriptUiPen(0xFBC02D, 2);
    scriptUiDraw(canvas, SCRIPT_UI_FILLED_ELLIPSE, cw * 12 / 16, ch / 10, cw * 14 / 16, ch * 4 / 10);
    scriptUiPen(0x2E7D32, 4);
    scriptUiDraw(canvas, SCRIPT_UI_FILLED_RECTANGLE, 0, ch * 7 / 10, cw, ch);
    scriptUiPen(0x7B1FA2, 2);
    for (int i = 0; i < 60; i++)
        scriptUiDraw(canvas, SCRIPT_UI_LINE, cw * 6 / 16 + i * 2, ch / 2 + (int)(ch / 12 * sin(i * 0.3)),
                     cw * 6 / 16 + 2 + i * 2, ch / 2 + (int)(ch / 12 * sin((i + 1) * 0.3)));
    scriptUiSetValue(shape, 3);
    scriptUiSetValue(colour, 5);
    scriptUiPen(0xEF6C00, 3);
    scriptUiPreview(canvas, SCRIPT_UI_ELLIPSE, cw * 8 / 16, ch / 10, cw * 11 / 16, ch * 4 / 10);
    scriptUiUpdate();
    save("8_paint_drawing");
    scriptUiDraw(canvas, SCRIPT_UI_ELLIPSE, cw * 8 / 16, ch / 10, cw * 11 / 16, ch * 4 / 10);
    scriptUiUpdate();
    // the File menu: a tab of the top bar
    shotAtWait = "8_paint_menu";
    keyAtWait = SCRIPT_UI_KEY_ESCAPE;
    touch(W / 8 + 4 - W / 16 + 12, H / 32);
    lift();
    shotAtWait = "8_paint_list";
    keyAtWait = SCRIPT_UI_KEY_ESCAPE;
    touch(20, top + 10);
    lift();
    shotAtWait = "8_paint_save";
    keyAtWait = SCRIPT_UI_KEY_ESCAPE;
    scriptUiInput("Save", "File name:", "drawing");
    scriptUiUpdate();
}

// A host with a sound (the port's feedback(), as LiveScript's chirp): the
// frame's top left block is its switch.
static int chirps = 0;
static void pFeedback(int) { chirps++; }
static const ScriptUiPort *plainPort = NULL, *soundPort = NULL;

static void consoleSound()
{
    scriptSetUiPort(soundPort);
    scriptUiSound(1);
    scriptUiBegin("Hello", 0);
    scriptUiButton(0, scriptUiTop(), 180, 44, "Press me");
    scriptUiUpdate();
    save("1_hello_sound");
    // a touch on the block: off
    pointerDown = 1;
    pointerX = 30;
    pointerY = H / 8;
    scriptUiUpdate();
    pointerDown = 0;
    scriptUiUpdate();
    save("1_hello_sound_off");
    const int silent = chirps;
    touch(60, scriptUiTop() + 20);
    lift();
    printf("sound: off, a press chirps %d times; ", chirps - silent);
    scriptUiSound(1);
    touch(60, scriptUiTop() + 20);
    lift();
    printf("on, %d\n", chirps - silent);
    scriptSetUiPort(plainPort);
}

// every console script, at the frame's current size
static void consoleScenes()
{
    consoleHello();
    consoleQuit();
    consoleTextbox();
    consoleCounter();
    consoleOptions();
    consoleColors();
    consoleCalculator();
    consolePaint();
    consolePanel();
    consoleSound();
    gallery();
    player();
}


// the pictures of docs/ui/pictures, as files the port's loadFile() reads
static void loadPictures()
{
    static const char *const names[4] = {"stage1.bmp", "stage2.bmp", "boss.bmp", "select.bmp"};
    for (const char *name : names)
    {
        std::string path = std::string("../../docs/ui/pictures/") + name;
        FILE *f = fopen(path.c_str(), "rb");
        if (f == NULL)
        {
            printf("no %s\n", path.c_str());
            continue;
        }
        std::string data;
        char buffer[4096];
        size_t n;
        while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0)
            data.append(buffer, n);
        fclose(f);
        files.push_back({name, data});
    }
}

// docs/ui/10_gallery.sc (and console/): a list of pictures, the one
// chosen shown in an image
static void gallery()
{
    static const char *const titles[4] = {"Green hills", "City at night", "The eye", "Stage select"};
    static const char *const pictures[4] = {"stage1.bmp", "stage2.bmp", "boss.bmp", "select.bmp"};
    scriptUiBegin("Gallery", 0);
    scriptUiSideButton("Quit");
    const int w = scriptUiWidth(), h = scriptUiHeight(), top = scriptUiTop(), m = 8, bh = 40;
    const int lw = w * 2 / 5;
    int list = scriptUiList(0, top, lw, h - top - bh - m);
    for (int k = 0; k < 4; k++)
        scriptUiListAdd(list, titles[k]);
    const int iw = w - lw - m, ih = h - top - bh - m;
    int image = scriptUiImage(lw + m, top, iw, ih, pictures[1]);
    scriptUiSetValue(list, 1);
    scriptUiButton(0, h - bh, lw, bh, "Previous");
    scriptUiButton(lw + m, h - bh, iw, bh, "Next");
    scriptUiUpdate();
    save("10_gallery");
    // another line touched: its picture
    touch(10, top + 2 + 3 * (consoleLook ? 24 : 26) + 5);
    lift();
    scriptUiSetText(image, pictures[scriptUiValue(list) >= 0 ? scriptUiValue(list) : 0]);
    scriptUiUpdate();
    save("10_gallery_chosen");
}

// solaros-livescript's examples/player/player.sc: the same layout, a
// track playing
static void player()
{
    static const char *const titles[4] = {"Stage 1", "Stage 2", "Boss Fight", "Stage Select"};
    scriptUiBegin("WAV player", 0);
    scriptUiSideButton("Quit");
    const int w = scriptUiWidth(), h = scriptUiHeight(), top = scriptUiTop(), m = 8, bh = 40;
    // the classic script: a smaller cover, four taller lines under it
    int s = consoleLook ? (h - top) / 2 - m : (h - top) * 2 / 5 - m;
    if (s > 128)
        s = 128;
    scriptUiImage(0, top, s, s, "boss.bmp");
    const int x = s + m * 2, rw = w - x;
    int title = scriptUiLabel(x, top, rw, 30, "Boss Fight");
    scriptUiSet(title, SCRIPT_UI_TEXT_COLOR, scriptUiColor(SCRIPT_UI_COLOR_ACCENT));
    int status = scriptUiLabel(x, top + 34, rw, 24, "Playing 0:05");
    scriptUiSet(status, SCRIPT_UI_TEXT_COLOR, scriptUiColor(SCRIPT_UI_COLOR_ACCENT));
    int volume;
    if (consoleLook)
    {
        scriptUiLabel(x, top + s - 54, rw, 22, "Volume");
        volume = scriptUiSlider(x, top + s - 28, rw, 28, 0, 100);
    }
    else
    {
        scriptUiLabel(x, top + s - 28, 50, 28, "Vol");
        volume = scriptUiSlider(x + 54, top + s - 28, rw - 54, 28, 0, 100);
    }
    scriptUiSetValue(volume, 60);
    const int ly = top + s + m;
    int list = scriptUiList(0, ly, w, h - bh - m - ly);
    for (int k = 0; k < 4; k++)
        scriptUiListAdd(list, titles[k]);
    scriptUiSetValue(list, 2);
    const int bw = (w - m * 3) / 4;
    scriptUiButton(0, h - bh, bw, bh, "Back");
    int go = scriptUiButton(bw + m, h - bh, bw, bh, "Play");
    int halt = scriptUiButton((bw + m) * 2, h - bh, bw, bh, "Stop");
    scriptUiButton((bw + m) * 3, h - bh, bw, bh, "Next");
    scriptUiSet(go, SCRIPT_UI_BACK_COLOR, scriptUiColor(SCRIPT_UI_COLOR_ACCENT));
    scriptUiSet(halt, SCRIPT_UI_BACK_COLOR, scriptUiColor(SCRIPT_UI_COLOR_ALERT));
    scriptUiUpdate();
    save("player");
}


// player_compact.sc: the layout from uiRowHeight()
static void playerCompact()
{
    static const char *const titles[4] = {"Stage 1", "Stage 2", "Boss Fight", "Stage Select"};
    scriptUiBegin("WAV player", 0);
    scriptUiSideButton("Quit");
    const int w = scriptUiWidth(), h = scriptUiHeight(), top = scriptUiTop();
    const int r = scriptUiRowHeight(), m = 4, bh = r + 4;
    int s = (h - top) / 2 - m;
    if (s > 128)
        s = 128;
    scriptUiImage(0, top, s, s, "boss.bmp");
    const int x = s + m * 2, rw = w - x;
    scriptUiLabel(x, top, rw, r, "Boss Fight");
    scriptUiLabel(x, top + r, rw, r, "Playing 0:05");
    scriptUiLabel(x, top + s - r * 2, rw, r, "Volume");
    int volume = scriptUiSlider(x, top + s - r, rw, r, 0, 100);
    scriptUiSetValue(volume, 60);
    const int ly = top + s + m;
    int list = scriptUiList(0, ly, w, h - bh - m - ly);
    for (int k = 0; k < 4; k++)
        scriptUiListAdd(list, titles[k]);
    scriptUiSetValue(list, 2);
    const int bw = (w - m * 3) / 4;
    scriptUiButton(0, h - bh, bw, bh, "Back");
    int go = scriptUiButton(bw + m, h - bh, bw, bh, "Play");
    int halt = scriptUiButton((bw + m) * 2, h - bh, bw, bh, "Stop");
    scriptUiButton((bw + m) * 3, h - bh, bw, bh, "Next");
    scriptUiSet(go, SCRIPT_UI_BACK_COLOR, scriptUiColor(SCRIPT_UI_COLOR_ACCENT));
    scriptUiSet(halt, SCRIPT_UI_BACK_COLOR, scriptUiColor(SCRIPT_UI_COLOR_ALERT));
    scriptUiUpdate();
    save("player");
}

static void pWait(int)
{
    if (shotAtWait != NULL)
    {
        save(shotAtWait);
        shotAtWait = NULL;
        keys.push_back(keyAtWait);
        keyAtWait = SCRIPT_UI_KEY_ENTER;
    }
}

int main(int argc, char **argv)
{
    if (argc > 1)
        outDir = argv[1];
    if (argc > 3)
    {
        W = atoi(argv[2]);
        H = atoi(argv[3]);
    }
    frame.assign((size_t)W * H * 3, 0);
    static const ScriptUiPort port = {pWidth, pHeight, pFill, NULL,  NULL,  NULL, pPresent,
                                      pPointer, pKey, pWait, NULL, pBlit, pSave, pLoad};
    static const ScriptUiPort withSound = {pWidth, pHeight, pFill, NULL,  NULL,  NULL, pPresent, pPointer,
                                           pKey,   pWait,   NULL,  pBlit, pSave, pLoad, pFeedback};
    plainPort = &port;
    soundPort = &withSound;
    scriptSetUiPort(&port);
    hello();
    quit();
    textbox();
    counter();
    options();
    colors();
    calculator();
    paint();
    loadPictures();
    gallery();
    player();
    // the compact look (k_): the classic scenes as they are, smaller texts
    // and bars, and the compact player laid out from uiRowHeight()
    scriptUiTheme(SCRIPT_UI_THEME_COMPACT);
    prefix = "k_";
    hello();
    quit();
    textbox();
    counter();
    options();
    colors();
    calculator();
    paint();
    gallery();
    playerCompact();
    scriptUiTheme(SCRIPT_UI_THEME_CLASSIC);
    prefix = "";
    // the console look: docs/ui/console's scripts, at this size (c_) and
    // on an 800 x 480 screen (c800_)
    const int w0 = W, h0 = H;
    scriptUiTheme(SCRIPT_UI_THEME_CONSOLE);
    consoleLook = true;
    prefix = "c_";
    consoleScenes();
    W = 800;
    H = 480;
    frame.assign((size_t)W * H * 3, 0);
    prefix = "c800_";
    consoleScenes();
    scriptUiTheme(SCRIPT_UI_THEME_CLASSIC);
    consoleLook = false;
    prefix = "";
    W = w0;
    H = h0;
    frame.assign((size_t)W * H * 3, 0);
    return 0;
}
