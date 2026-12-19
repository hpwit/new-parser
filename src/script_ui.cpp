// Applications with buttons for scripts: see script_ui.h. The widgets are
// kept and drawn here, through the host's ScriptUiPort; their actions are
// functions of the script, called by name with callFunction().
#include "script_ui.h"
#include "asm_types.h"
#include "asm_execute.h"
#include "binding.h"
#include "runtime_functions.h"
#include "script_ui_font.h"
#include <stdio.h>
#include <string.h>

static const ScriptUiPort *g_ui = NULL;

void scriptSetUiPort(const ScriptUiPort *port) { g_ui = port; }

namespace
{
enum UiKind : uint8_t
{
    uiNone,
    uiButtonKind,
    uiLabelKind,
    uiCheckboxKind,
    uiSliderKind,
};

struct Widget
{
    UiKind kind = uiNone;
    bool dirty = false;
    int16_t x = 0, y = 0, w = 0, h = 0;
    int value = 0, min = 0, max = 0;
    int key = 0;               // presses it, 0: none
    // its own colours, 0xRRGGBB; -1: the application's
    int32_t textColor = -1, backColor = -1, borderColor = -1;
    bool visible = true, enabled = true;
    char text[SCRIPT_UI_TEXT] = "";
    char function[32] = "";    // the script's, "" : none
};

// the look: 0xRRGGBB
const uint32_t colBack = 0x101418, colTitle = 0x1C2630, colFace = 0x2A3440, colEdge = 0x5A6B7C,
               colAccent = 0x3D9BE9, colText = 0xFFFFFF, colDim = 0x9AA7B4, colTrack = 0x1F2831;

struct Ui
{
    bool begun = false;
    executable *ex = NULL;     // whose functions are called
    Widget widgets[SCRIPT_UI_MAX];
    int count = 0;
    int focus = -1;            // the widget the keyboard is on
    bool focusShown = false;   // once the keyboard has been used
    int captured = -1;         // the widget the finger went down on
    bool wasDown = false;
    int lastX = 0, lastY = 0;
    bool quit = false;
    bool drawn = false;        // something to present
    int top = 0;               // under the title bar
};
Ui ui;
} // namespace

static bool ready(const char *what)
{
    if (g_ui == NULL)
    {
        printf("%s: no screen for applications on this platform\r\n", what);
        return false;
    }
    if (!ui.begun)
    {
        printf("%s: call uiBegin() first\r\n", what);
        return false;
    }
    return true;
}

static Widget *widgetOf(int id)
{
    return ui.begun && id >= 0 && id < ui.count ? &ui.widgets[id] : NULL;
}

static bool focusable(const Widget *w)
{
    return w->kind != uiNone && w->kind != uiLabelKind && w->visible && w->enabled;
}

static bool inside(const Widget *w, int x, int y)
{
    return x >= w->x && x < w->x + w->w && y >= w->y && y < w->y + w->h;
}

// Text: the port's own, or the 5x7 font drawn with fill(), a dot size x
// size, a character 6 dots wide.
static bool ownText() { return g_ui->text != NULL && g_ui->textWidth != NULL && g_ui->textHeight != NULL; }

static int textWidth(const char *s, int size)
{
    if (ownText())
        return g_ui->textWidth(s, size);
    const int n = (int)strlen(s);
    return n > 0 ? (n * 6 - 1) * size : 0;
}

// 7 rows and one under the line, for the tails of g, p, y
static int textHeight(int size) { return ownText() ? g_ui->textHeight(size) : 8 * size; }

static void drawText(int x, int y, const char *s, uint32_t rgb, int size)
{
    if (ownText())
    {
        g_ui->text(x, y, s, rgb, size);
        return;
    }
    for (; *s != 0; s++, x += 6 * size)
    {
        const int c = (uint8_t)*s >= 32 && (uint8_t)*s < 127 ? (uint8_t)*s - 32 : '?' - 32;
        for (int col = 0; col < 5; col++)
        {
            const uint8_t bits = scriptUiFont[c * 5 + col];
            // each run of dots down the column, one rectangle
            for (int row = 0; row < 8; row++)
            {
                if ((bits & (1 << row)) == 0)
                    continue;
                int end = row;
                while (end + 1 < 8 && (bits & (1 << (end + 1))) != 0)
                    end++;
                g_ui->fill(x + col * size, y + row * size, size, (end - row + 1) * size, rgb);
                row = end;
            }
        }
    }
}

// the largest text size, up to 3, at which s fits in w x h
static int fitSize(const char *s, int w, int h)
{
    for (int size = 3; size > 1; size--)
        if (textWidth(s, size) <= w && textHeight(size) <= h)
            return size;
    return 1;
}

static void frame(int x, int y, int w, int h, int t, uint32_t rgb)
{
    g_ui->fill(x, y, w, t, rgb);
    g_ui->fill(x, y + h - t, w, t, rgb);
    g_ui->fill(x, y + t, t, h - 2 * t, rgb);
    g_ui->fill(x + w - t, y + t, t, h - 2 * t, rgb);
}

static void drawWidget(int i, bool pressed)
{
    Widget *w = &ui.widgets[i];
    if (!w->visible)
    {
        g_ui->fill(w->x, w->y, w->w, w->h, colBack);
        w->dirty = false;
        ui.drawn = true;
        return;
    }
    const bool focused = ui.focusShown && ui.focus == i;
    const int edge = focused ? 3 : 1;
    // the widget's own colours, or the application's
    const uint32_t text = !w->enabled ? colDim : w->textColor >= 0 ? (uint32_t)w->textColor : colText;
    const uint32_t face = w->backColor >= 0 ? (uint32_t)w->backColor : colFace;
    const uint32_t border = w->borderColor >= 0 ? (uint32_t)w->borderColor : colEdge;
    const uint32_t edgeColour = focused ? colAccent : border;
    switch (w->kind)
    {
    case uiButtonKind:
    {
        g_ui->fill(w->x, w->y, w->w, w->h, pressed ? colAccent : face);
        frame(w->x, w->y, w->w, w->h, edge, pressed ? colText : edgeColour);
        const int size = fitSize(w->text, w->w - 10, w->h - 8);
        drawText(w->x + (w->w - textWidth(w->text, size)) / 2,
                 w->y + (w->h - textHeight(size)) / 2 + size / 2, w->text, pressed ? colText : text, size);
        break;
    }
    case uiLabelKind:
    {
        // a label has no face of its own: the application's background
        g_ui->fill(w->x, w->y, w->w, w->h, w->backColor >= 0 ? (uint32_t)w->backColor : colBack);
        if (w->borderColor >= 0)
            frame(w->x, w->y, w->w, w->h, 1, border);
        const int pad = w->backColor >= 0 || w->borderColor >= 0 ? 6 : 0;
        const int size = fitSize(w->text, w->w - 2 * pad, w->h);
        drawText(w->x + pad, w->y + (w->h - textHeight(size)) / 2, w->text, text, size);
        break;
    }
    case uiCheckboxKind:
    {
        g_ui->fill(w->x, w->y, w->w, w->h, colBack);
        const int box = w->h - 8 > 8 ? w->h - 8 : 8;
        const int by = w->y + (w->h - box) / 2;
        g_ui->fill(w->x, by, box, box, pressed ? colAccent : face);
        frame(w->x, by, box, box, edge, edgeColour);
        if (w->value != 0)
            g_ui->fill(w->x + box / 4, by + box / 4, box - 2 * (box / 4), box - 2 * (box / 4),
                       w->enabled ? colAccent : colDim);
        const int size = fitSize(w->text, w->w - box - 8, w->h);
        drawText(w->x + box + 8, w->y + (w->h - textHeight(size)) / 2, w->text, text, size);
        break;
    }
    case uiSliderKind:
    {
        g_ui->fill(w->x, w->y, w->w, w->h, colBack);
        const int knob = w->h / 2 > 10 ? w->h / 2 : 10;
        const int track = w->h / 4 > 4 ? w->h / 4 : 4;
        const int ty = w->y + (w->h - track) / 2;
        const int span = w->w - knob;
        const int range = w->max - w->min;
        const int at = range > 0 ? (int)((int64_t)(w->value - w->min) * span / range) : 0;
        g_ui->fill(w->x, ty, w->w, track, colTrack);
        // the part done: the text colour if the slider has one
        g_ui->fill(w->x, ty, at + knob / 2, track,
                   !w->enabled ? colDim : w->textColor >= 0 ? (uint32_t)w->textColor : colAccent);
        frame(w->x, ty, w->w, track, 1, border);
        g_ui->fill(w->x + at, w->y, knob, w->h, pressed ? colAccent : face);
        frame(w->x + at, w->y, knob, w->h, edge, edgeColour);
        break;
    }
    default:
        break;
    }
    w->dirty = false;
    ui.drawn = true;
}

static void drawDirty()
{
    for (int i = 0; i < ui.count; i++)
        if (ui.widgets[i].dirty)
            drawWidget(i, ui.captured == i && ui.wasDown && inside(&ui.widgets[i], ui.lastX, ui.lastY));
    if (ui.drawn)
    {
        g_ui->present();
        ui.drawn = false;
    }
}

// the widget's function, if it has one
static void call(int i)
{
    Widget *w = &ui.widgets[i];
    if (ui.ex == NULL || w->function[0] == 0)
        return;
    int32_t arg = i;
    // false when the script was stopped or failed in it: reported already
    (void)callFunction(ui.ex, w->function, &arg, 1, NULL);
}

// pressed: a button's action, a checkbox toggled
static void activate(int i)
{
    Widget *w = &ui.widgets[i];
    if (w->kind == uiCheckboxKind)
        w->value = w->value != 0 ? 0 : 1;
    w->dirty = true;
    call(i);
}

static void setSlider(int i, int value)
{
    Widget *w = &ui.widgets[i];
    if (value < w->min)
        value = w->min;
    if (value > w->max)
        value = w->max;
    if (value == w->value)
        return;
    w->value = value;
    w->dirty = true;
    call(i);
}

static void setFocus(int i)
{
    if (ui.focus >= 0 && ui.focus < ui.count)
        ui.widgets[ui.focus].dirty = true;
    ui.focus = i;
    ui.focusShown = true;
    if (i >= 0)
        ui.widgets[i].dirty = true;
}

// the next widget the keyboard can be on, forwards or backwards, around
static int nextFocus(int from, int step)
{
    for (int n = 1; n <= ui.count; n++)
    {
        const int i = ((from < 0 ? (step > 0 ? -1 : 0) : from) + n * step + 2 * ui.count) % ui.count;
        if (focusable(&ui.widgets[i]))
            return i;
    }
    return -1;
}

// the nearest widget in that direction (dx, dy: one of them 1 or -1), or
// the next one around when there is none
static int focusTowards(int dx, int dy)
{
    if (ui.focus < 0)
        return nextFocus(-1, 1);
    const Widget *f = &ui.widgets[ui.focus];
    const int fx = f->x + f->w / 2, fy = f->y + f->h / 2;
    int best = -1, bestScore = 0;
    for (int i = 0; i < ui.count; i++)
    {
        const Widget *w = &ui.widgets[i];
        if (i == ui.focus || !focusable(w))
            continue;
        const int ox = w->x + w->w / 2 - fx, oy = w->y + w->h / 2 - fy;
        const int along = ox * dx + oy * dy;                  // how far that way
        const int across = dx != 0 ? (oy < 0 ? -oy : oy) : (ox < 0 ? -ox : ox);
        if (along <= 0)
            continue;
        const int score = along + 2 * across;
        if (best < 0 || score < bestScore)
        {
            best = i;
            bestScore = score;
        }
    }
    return best >= 0 ? best : nextFocus(ui.focus, dx + dy > 0 ? 1 : -1);
}

// pressed from the keyboard: shown pressed for a moment
static void pressByKey(int i)
{
    drawWidget(i, true);
    g_ui->present();
    ui.drawn = false;
    g_ui->wait(80);
    activate(i);
}

static int handleKey(int key)
{
    for (int i = 0; i < ui.count; i++)
        if (ui.widgets[i].key == key && focusable(&ui.widgets[i]))
        {
            pressByKey(i);
            return i;
        }
    Widget *f = ui.focus >= 0 ? &ui.widgets[ui.focus] : NULL;
    switch (key)
    {
    case SCRIPT_UI_KEY_TAB:
        setFocus(nextFocus(ui.focus, 1));
        break;
    case SCRIPT_UI_KEY_LEFT:
    case SCRIPT_UI_KEY_RIGHT:
        if (ui.focusShown && f != NULL && f->kind == uiSliderKind)
        {
            const int step = (f->max - f->min) / 20 > 0 ? (f->max - f->min) / 20 : 1;
            setSlider(ui.focus, f->value + (key == SCRIPT_UI_KEY_RIGHT ? step : -step));
        }
        else
            setFocus(ui.focusShown ? focusTowards(key == SCRIPT_UI_KEY_RIGHT ? 1 : -1, 0) : nextFocus(-1, 1));
        break;
    case SCRIPT_UI_KEY_UP:
    case SCRIPT_UI_KEY_DOWN:
        setFocus(ui.focusShown ? focusTowards(0, key == SCRIPT_UI_KEY_DOWN ? 1 : -1) : nextFocus(-1, 1));
        break;
    case SCRIPT_UI_KEY_ENTER:
    case 13:
    case ' ':
        if (ui.focusShown && f != NULL)
        {
            const int i = ui.focus;
            if (f->kind == uiSliderKind)
                break;
            pressByKey(i);
            return i;
        }
        break;
    default:
        break;
    }
    return -1;
}

static void slideTo(int i, int x)
{
    Widget *w = &ui.widgets[i];
    const int knob = w->h / 2 > 10 ? w->h / 2 : 10;
    const int span = w->w - knob;
    int at = x - w->x - knob / 2;
    if (at < 0)
        at = 0;
    if (at > span)
        at = span;
    setSlider(i, span > 0 ? w->min + (int)((int64_t)at * (w->max - w->min) / span) : w->min);
}

static int handlePointer()
{
    int x = ui.lastX, y = ui.lastY;
    const bool down = g_ui->pointer != NULL && g_ui->pointer(&x, &y) != 0;
    int pressed = -1;
    if (down)
    {
        if (!ui.wasDown)
        {
            // the finger comes down: on which widget
            ui.captured = -1;
            for (int i = ui.count - 1; i >= 0 && ui.captured < 0; i--)
                if (focusable(&ui.widgets[i]) && inside(&ui.widgets[i], x, y))
                    ui.captured = i;
            if (ui.captured >= 0)
                ui.widgets[ui.captured].dirty = true;
        }
        else if (ui.captured >= 0 &&
                 inside(&ui.widgets[ui.captured], x, y) != inside(&ui.widgets[ui.captured], ui.lastX, ui.lastY))
            ui.widgets[ui.captured].dirty = true; // slid off it, or back
        ui.lastX = x;
        ui.lastY = y;
        ui.wasDown = true;
        if (ui.captured >= 0 && ui.widgets[ui.captured].kind == uiSliderKind)
            slideTo(ui.captured, x);
    }
    else if (ui.wasDown)
    {
        // lifted: a press if it is still on the widget it came down on
        ui.wasDown = false;
        const int i = ui.captured;
        ui.captured = -1;
        if (i >= 0)
        {
            ui.widgets[i].dirty = true;
            if (ui.widgets[i].kind != uiSliderKind && inside(&ui.widgets[i], ui.lastX, ui.lastY))
            {
                activate(i);
                pressed = i;
            }
        }
    }
    return pressed;
}

// ---- the calls ----

void scriptUiBegin(const char *title, uint32_t handle)
{
    if (g_ui == NULL)
    {
        printf("uiBegin: no screen for applications on this platform\r\n");
        return;
    }
    if (g_ui->begin != NULL)
        g_ui->begin();
    ui = Ui();
    ui.begun = true;
    ui.ex = (executable *)(uintptr_t)handle;
    g_ui->fill(0, 0, g_ui->width(), g_ui->height(), colBack);
    if (title != NULL && title[0] != 0)
    {
        ui.top = textHeight(2) + 10;
        g_ui->fill(0, 0, g_ui->width(), ui.top, colTitle);
        g_ui->fill(0, ui.top - 2, g_ui->width(), 2, colAccent);
        drawText(8, 4, title, colText, 2);
    }
    ui.drawn = true;
}

static int addWidget(const char *what, UiKind kind, int x, int y, int w, int h, const char *text)
{
    if (!ready(what))
        return -1;
    if (ui.count >= SCRIPT_UI_MAX)
    {
        printf("%s: %d widgets already\r\n", what, SCRIPT_UI_MAX);
        return -1;
    }
    Widget *n = &ui.widgets[ui.count];
    *n = Widget();
    n->kind = kind;
    n->x = (int16_t)x;
    n->y = (int16_t)y;
    n->w = (int16_t)(w > 4 ? w : 4);
    n->h = (int16_t)(h > 4 ? h : 4);
    snprintf(n->text, sizeof(n->text), "%s", text != NULL ? text : "");
    n->dirty = true;
    return ui.count++;
}

int scriptUiButton(int x, int y, int w, int h, const char *text)
{
    return addWidget("uiButton", uiButtonKind, x, y, w, h, text);
}

int scriptUiLabel(int x, int y, int w, int h, const char *text)
{
    return addWidget("uiLabel", uiLabelKind, x, y, w, h, text);
}

int scriptUiCheckbox(int x, int y, int w, int h, const char *text)
{
    return addWidget("uiCheckbox", uiCheckboxKind, x, y, w, h, text);
}

int scriptUiSlider(int x, int y, int w, int h, int min, int max)
{
    const int id = addWidget("uiSlider", uiSliderKind, x, y, w, h, "");
    if (id >= 0)
    {
        ui.widgets[id].min = min;
        ui.widgets[id].max = max > min ? max : min;
        ui.widgets[id].value = min;
    }
    return id;
}

void scriptUiOnPress(int id, const char *function)
{
    Widget *w = widgetOf(id);
    if (w != NULL)
        snprintf(w->function, sizeof(w->function), "%s", function != NULL ? function : "");
}

void scriptUiKey(int id, int key)
{
    Widget *w = widgetOf(id);
    if (w != NULL)
        w->key = key;
}

void scriptUiSetText(int id, const char *text)
{
    Widget *w = widgetOf(id);
    if (w == NULL || text == NULL || strncmp(w->text, text, sizeof(w->text) - 1) == 0)
        return;
    snprintf(w->text, sizeof(w->text), "%s", text);
    w->dirty = true;
}

void scriptUiSetNumber(int id, int n)
{
    char text[16];
    snprintf(text, sizeof(text), "%d", n);
    scriptUiSetText(id, text);
}

int scriptUiValue(int id)
{
    Widget *w = widgetOf(id);
    return w != NULL ? w->value : 0;
}

// the value set, without calling the widget's function
void scriptUiSetValue(int id, int value)
{
    Widget *w = widgetOf(id);
    if (w == NULL)
        return;
    if (w->kind == uiCheckboxKind)
        value = value != 0 ? 1 : 0;
    else if (w->kind == uiSliderKind)
        value = value < w->min ? w->min : value > w->max ? w->max : value;
    if (value != w->value)
    {
        w->value = value;
        w->dirty = true;
    }
}

// ---- properties: w.textColor = c; in a script (the parser's
// rewriteProperty()) is __uiSet(w, property, c) ----

void scriptUiSet(int id, int property, int value)
{
    Widget *w = widgetOf(id);
    if (w == NULL)
        return;
    int old = scriptUiGet(id, property);
    if (property == SCRIPT_UI_VALUE)
    {
        scriptUiSetValue(id, value);
        return;
    }
    if (old == value)
        return;
    // moved, resized or hidden: what it covered goes back to the background
    const bool placed = property >= SCRIPT_UI_X && property <= SCRIPT_UI_HEIGHT;
    if (g_ui != NULL && (placed || (property == SCRIPT_UI_VISIBLE && value == 0)))
    {
        g_ui->fill(w->x, w->y, w->w, w->h, colBack);
        ui.drawn = true;
    }
    switch (property)
    {
    case SCRIPT_UI_TEXT_COLOR:
        w->textColor = value;
        break;
    case SCRIPT_UI_BACK_COLOR:
        w->backColor = value;
        break;
    case SCRIPT_UI_BORDER_COLOR:
        w->borderColor = value;
        break;
    case SCRIPT_UI_VISIBLE:
        w->visible = value != 0;
        break;
    case SCRIPT_UI_ENABLED:
        w->enabled = value != 0;
        break;
    case SCRIPT_UI_X:
        w->x = (int16_t)value;
        break;
    case SCRIPT_UI_Y:
        w->y = (int16_t)value;
        break;
    case SCRIPT_UI_WIDTH:
        w->w = (int16_t)(value > 4 ? value : 4);
        break;
    case SCRIPT_UI_HEIGHT:
        w->h = (int16_t)(value > 4 ? value : 4);
        break;
    default:
        return;
    }
    // the keyboard's frame leaves a widget that can no longer have it
    if (ui.focus == id && !focusable(w))
        ui.focus = -1;
    if (ui.captured == id && !focusable(w))
        ui.captured = -1;
    w->dirty = true;
}

int scriptUiGet(int id, int property)
{
    Widget *w = widgetOf(id);
    if (w == NULL)
        return 0;
    switch (property)
    {
    case SCRIPT_UI_VALUE:
        return w->value;
    case SCRIPT_UI_TEXT_COLOR:
        return w->textColor;
    case SCRIPT_UI_BACK_COLOR:
        return w->backColor;
    case SCRIPT_UI_BORDER_COLOR:
        return w->borderColor;
    case SCRIPT_UI_VISIBLE:
        return w->visible ? 1 : 0;
    case SCRIPT_UI_ENABLED:
        return w->enabled ? 1 : 0;
    case SCRIPT_UI_X:
        return w->x;
    case SCRIPT_UI_Y:
        return w->y;
    case SCRIPT_UI_WIDTH:
        return w->w;
    case SCRIPT_UI_HEIGHT:
        return w->h;
    default:
        return 0;
    }
}

int scriptUiUpdate()
{
    if (!ready("uiUpdate"))
        return -1;
    int pressed = handlePointer();
    for (int n = 0; n < 8 && g_ui->key != NULL; n++)
    {
        const int key = g_ui->key();
        if (key == 0)
            break;
        const int byKey = handleKey(key);
        if (byKey >= 0)
            pressed = byKey;
    }
    drawDirty();
    return pressed;
}

void scriptUiRun()
{
    if (!ready("uiRun"))
        return;
    while (!ui.quit)
    {
        (void)scriptUiUpdate();
        g_ui->wait(10);
    }
    ui.quit = false;
}

void scriptUiQuit() { ui.quit = true; }

static int artiUiWidth() { return g_ui != NULL ? g_ui->width() : 0; }
static int artiUiHeight() { return g_ui != NULL ? g_ui->height() : 0; }

void registerUiBuiltins()
{
    registerBuiltinRuntimeFunctions(); // first: printf and the others keep their places
    struct Builtin
    {
        const char *out, *name, *in;
        void *fn;
    };
    static const Builtin builtins[] = {
        {"void", "uiBegin", "char*,uint32_t", (void *)scriptUiBegin},
        {"int", "uiButton", "int,int,int,int,char*", (void *)scriptUiButton},
        {"int", "uiLabel", "int,int,int,int,char*", (void *)scriptUiLabel},
        {"int", "uiCheckbox", "int,int,int,int,char*", (void *)scriptUiCheckbox},
        {"int", "uiSlider", "int,int,int,int,int,int", (void *)scriptUiSlider},
        {"void", "uiOnPress", "int,char*", (void *)scriptUiOnPress},
        {"void", "uiKey", "int,int", (void *)scriptUiKey},
        {"void", "uiSetText", "int,char*", (void *)scriptUiSetText},
        {"void", "uiSetNumber", "int,int", (void *)scriptUiSetNumber},
        {"int", "uiValue", "int", (void *)scriptUiValue},
        {"void", "uiSetValue", "int,int", (void *)scriptUiSetValue},
        {"int", "uiUpdate", NULL, (void *)scriptUiUpdate},
        {"void", "uiRun", NULL, (void *)scriptUiRun},
        {"void", "uiQuit", NULL, (void *)scriptUiQuit},
        {"int", "uiWidth", NULL, (void *)artiUiWidth},
        {"int", "uiHeight", NULL, (void *)artiUiHeight},
        // the properties' (w.textColor = c;): see addProperty() below
        {"void", "__uiSet", "int,int,int", (void *)scriptUiSet},
        {"int", "__uiGet", "int,int", (void *)scriptUiGet},
    };
    for (unsigned i = 0; i < sizeof(builtins) / sizeof(builtins[0]); i++)
    {
        const Builtin &b = builtins[i];
        if (findLink((char *)b.name, function) >= 0)
            continue; // the sketch's own
        bindFunction((char *)b.out, (char *)b.name, (char *)b.in, b.fn);
    }
    addHandleFunction("uiBegin");   // which script's functions to call
    addCallbackFunction("uiOnPress", 1);
    // w.text = "..."; is uiSetText(w, "..."); the others __uiSet(w, id, v)
    // and __uiGet(w, id)
    addProperty("text", -1, "uiSetText", NULL);
    static const struct
    {
        const char *name;
        int id;
    } numbers[] = {
        {"value", SCRIPT_UI_VALUE},     {"textColor", SCRIPT_UI_TEXT_COLOR},
        {"backColor", SCRIPT_UI_BACK_COLOR}, {"borderColor", SCRIPT_UI_BORDER_COLOR},
        {"visible", SCRIPT_UI_VISIBLE}, {"enabled", SCRIPT_UI_ENABLED},
        {"x", SCRIPT_UI_X},             {"y", SCRIPT_UI_Y},
        {"width", SCRIPT_UI_WIDTH},     {"height", SCRIPT_UI_HEIGHT},
    };
    for (unsigned i = 0; i < sizeof(numbers) / sizeof(numbers[0]); i++)
        addProperty(numbers[i].name, numbers[i].id, "__uiSet", "__uiGet");
}
