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
    uiTextBoxKind,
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

// The look, the one of a classic Windows application: a grey window, a navy
// title bar, raised buttons, sunken white fields. 0xRRGGBB.
const uint32_t colBack = 0xC0C0C0,   // the window and the buttons' face
               colTitle = 0x000080, colTitleText = 0xFFFFFF, colText = 0x000000,
               colDim = 0x808080,    // a greyed widget's text
               colField = 0xFFFFFF,  // where one types or ticks
               colSelect = 0x000080, // a slider's part done
               colWhite = 0xFFFFFF, colLight = 0xDFDFDF, colShadow = 0x808080, colDark = 0x000000;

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
    char title[SCRIPT_UI_TEXT] = "";
    int ticks = 0;             // rounds of uiUpdate(): the caret's blinking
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

// a colour towards another: amount of 256 of the way
static uint32_t mix(uint32_t a, uint32_t b, int amount)
{
    uint32_t out = 0;
    for (int shift = 0; shift <= 16; shift += 8)
    {
        const int ca = (int)(a >> shift) & 255, cb = (int)(b >> shift) & 255;
        out |= (uint32_t)(ca + (cb - ca) * amount / 256) << shift;
    }
    return out;
}

// black or white, whichever reads on that colour
static uint32_t readableOn(uint32_t rgb)
{
    const int luma = (int)((rgb >> 16) & 255) * 77 + (int)((rgb >> 8) & 255) * 150 + (int)(rgb & 255) * 29;
    return luma > 128 * 256 ? 0x000000 : 0xFFFFFF;
}

// The two lines of light and shadow around a face: raised (a button), or
// sunken (pressed, a field). The inside is not filled.
static void bevel(int x, int y, int w, int h, uint32_t face, bool raised)
{
    const bool grey = face == colBack || face == colField;
    const uint32_t hi = grey ? colWhite : mix(face, 0xFFFFFF, 160), lt = grey ? colLight : mix(face, 0xFFFFFF, 64),
                   sh = grey ? colShadow : mix(face, 0x000000, 110), dk = grey ? colDark : mix(face, 0x000000, 190);
    const uint32_t outerTL = raised ? hi : sh, outerBR = raised ? dk : hi;
    const uint32_t innerTL = raised ? lt : dk, innerBR = raised ? sh : lt;
    g_ui->fill(x, y, w - 1, 1, outerTL);
    g_ui->fill(x, y, 1, h - 1, outerTL);
    g_ui->fill(x, y + h - 1, w, 1, outerBR);
    g_ui->fill(x + w - 1, y, 1, h, outerBR);
    g_ui->fill(x + 1, y + 1, w - 3, 1, innerTL);
    g_ui->fill(x + 1, y + 1, 1, h - 3, innerTL);
    g_ui->fill(x + 1, y + h - 2, w - 2, 1, innerBR);
    g_ui->fill(x + w - 2, y + 1, 1, h - 2, innerBR);
}

// a rectangle of dots: where the keyboard is
static void dotted(int x, int y, int w, int h, uint32_t rgb)
{
    for (int i = 0; i < w; i += 2)
    {
        g_ui->fill(x + i, y, 1, 1, rgb);
        g_ui->fill(x + i, y + h - 1, 1, 1, rgb);
    }
    for (int i = 0; i < h; i += 2)
    {
        g_ui->fill(x, y + i, 1, 1, rgb);
        g_ui->fill(x + w - 1, y + i, 1, 1, rgb);
    }
}

// a line t thick, of small squares
static void stroke(int x0, int y0, int x1, int y1, int t, uint32_t rgb)
{
    const int dx = x1 - x0, dy = y1 - y0;
    const int steps = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
    for (int i = 0; i <= steps; i++)
        g_ui->fill(x0 + (steps > 0 ? dx * i / steps : 0), y0 + (steps > 0 ? dy * i / steps : 0), t, t, rgb);
}

// A greyed text, as engraved: white under grey.
static void drawLabelText(int x, int y, const char *s, uint32_t rgb, int size, bool enabled)
{
    if (!enabled)
    {
        drawText(x + 1, y + 1, s, colWhite, size);
        rgb = colDim;
    }
    drawText(x, y, s, rgb, size);
}

// A button's face: raised, sunken when pressed (its text one dot down and
// right), a black frame and a rectangle of dots when the keyboard is on it.
// Also the message box's buttons.
static void drawButtonFace(int x, int y, int w, int h, const char *text, bool pressed, bool focused, bool enabled,
                           uint32_t face, int32_t textColor, int32_t borderColor)
{
    int in = 0;
    if (focused || borderColor >= 0)
    {
        frame(x, y, w, h, 1, borderColor >= 0 && !focused ? (uint32_t)borderColor : colDark);
        in = 1;
    }
    g_ui->fill(x + in, y + in, w - 2 * in, h - 2 * in, face);
    bevel(x + in, y + in, w - 2 * in, h - 2 * in, face, !pressed);
    const uint32_t ink = textColor >= 0 ? (uint32_t)textColor : face == colBack ? colText : readableOn(face);
    const int size = fitSize(text, w - 12, h - 8);
    const int push = pressed ? 1 : 0;
    drawLabelText(x + (w - textWidth(text, size)) / 2 + push, y + (h - textHeight(size)) / 2 + size / 2 + push,
                  text, ink, size, enabled);
    if (focused && w > 12 && h > 12)
        dotted(x + 4, y + 4, w - 8, h - 8, face == colBack ? colDark : readableOn(face));
}

// the size at which a line of text is written in a field h high
static int fieldSize(int h)
{
    for (int size = 3; size > 1; size--)
        if (textHeight(size) <= h - 8)
            return size;
    return 1;
}

static void drawWidget(int i, bool pressed)
{
    Widget *w = &ui.widgets[i];
    w->dirty = false;
    ui.drawn = true;
    if (!w->visible)
    {
        g_ui->fill(w->x, w->y, w->w, w->h, colBack);
        return;
    }
    const bool focused = ui.focusShown && ui.focus == i;
    const uint32_t ink = w->textColor >= 0 ? (uint32_t)w->textColor : colText;
    switch (w->kind)
    {
    case uiButtonKind:
        drawButtonFace(w->x, w->y, w->w, w->h, w->text, pressed, focused, w->enabled,
                       w->backColor >= 0 ? (uint32_t)w->backColor : colBack, w->textColor, w->borderColor);
        break;
    case uiLabelKind:
    {
        // a label is written on the window; with a colour of its own or
        // a border, it is a box around its text
        const bool boxed = w->backColor >= 0 || w->borderColor >= 0;
        const uint32_t back = w->backColor >= 0 ? (uint32_t)w->backColor : colBack;
        g_ui->fill(w->x, w->y, w->w, w->h, back);
        if (w->borderColor >= 0)
            frame(w->x, w->y, w->w, w->h, 1, (uint32_t)w->borderColor);
        const int pad = boxed ? 6 : 0;
        const int size = fitSize(w->text, w->w - 2 * pad, w->h);
        drawLabelText(w->x + pad, w->y + (w->h - textHeight(size)) / 2, w->text,
                      w->textColor >= 0 ? ink : boxed ? readableOn(back) : colText, size, w->enabled);
        break;
    }
    case uiCheckboxKind:
    {
        g_ui->fill(w->x, w->y, w->w, w->h, colBack);
        int box = w->h - 6;
        if (box > 26)
            box = 26;
        if (box < 10)
            box = 10;
        const int by = w->y + (w->h - box) / 2;
        const uint32_t field = pressed || !w->enabled ? colBack : w->backColor >= 0 ? (uint32_t)w->backColor : colField;
        g_ui->fill(w->x, by, box, box, field);
        bevel(w->x, by, box, box, colField, false);
        if (w->value != 0)
        {
            // the tick: down to the bottom, up to the right
            const int t = box / 8 > 1 ? box / 8 : 2;
            const uint32_t tick = !w->enabled ? colDim : field == colField ? colDark : readableOn(field);
            stroke(w->x + box / 4, by + box / 2, w->x + box * 2 / 5, by + box * 2 / 3, t, tick);
            stroke(w->x + box * 2 / 5, by + box * 2 / 3, w->x + box * 3 / 4 - t, by + box / 4, t, tick);
        }
        const int size = fitSize(w->text, w->w - box - 12, w->h);
        drawLabelText(w->x + box + 8, w->y + (w->h - textHeight(size)) / 2, w->text, ink, size, w->enabled);
        if (focused)
            dotted(w->x + box + 5, w->y + 1, w->w - box - 5, w->h - 2, colDark);
        break;
    }
    case uiSliderKind:
    {
        g_ui->fill(w->x, w->y, w->w, w->h, colBack);
        const int knob = w->h / 2 > 12 ? w->h / 2 : 12;
        const int groove = 6;
        const int gy = w->y + (w->h - groove) / 2;
        const int span = w->w - knob;
        const int range = w->max - w->min;
        const int at = range > 0 ? (int)((int64_t)(w->value - w->min) * span / range) : 0;
        g_ui->fill(w->x, gy, w->w, groove, colField);
        // the part done
        g_ui->fill(w->x + 2, gy + 2, at + knob / 2 - 2, groove - 4,
                   !w->enabled ? colDim : w->textColor >= 0 ? (uint32_t)w->textColor : colSelect);
        bevel(w->x, gy, w->w, groove, colField, false);
        const uint32_t face = w->backColor >= 0 ? (uint32_t)w->backColor : colBack;
        g_ui->fill(w->x + at, w->y, knob, w->h, face);
        bevel(w->x + at, w->y, knob, w->h, face, !pressed);
        if (focused)
            dotted(w->x + at + 3, w->y + 3, knob - 6, w->h - 6, face == colBack ? colDark : readableOn(face));
        break;
    }
    case uiTextBoxKind:
    {
        // a white field one types in: the end of the text if it is longer
        const uint32_t field = !w->enabled ? colBack : w->backColor >= 0 ? (uint32_t)w->backColor : colField;
        g_ui->fill(w->x, w->y, w->w, w->h, field);
        bevel(w->x, w->y, w->w, w->h, colField, false);
        const int size = fieldSize(w->h);
        const char *shown = w->text;
        while (*shown != 0 && textWidth(shown, size) > w->w - 12 - 2 * size)
            shown++;
        const int ty = w->y + (w->h - textHeight(size)) / 2 + size / 2;
        const uint32_t typed = w->textColor >= 0 ? ink : field == colField ? colText : readableOn(field);
        drawLabelText(w->x + 6, ty, shown, typed, size, w->enabled);
        // the caret, blinking, where the next character goes
        if (focused && (ui.ticks / 40) % 2 == 0)
            g_ui->fill(w->x + 6 + textWidth(shown, size) + (*shown != 0 ? size : 0), ty - 1, size > 1 ? 2 : 1,
                       textHeight(size), typed);
        break;
    }
    default:
        break;
    }
}

// the window: its face and its title bar
static void drawWindow()
{
    g_ui->fill(0, 0, g_ui->width(), g_ui->height(), colBack);
    if (ui.title[0] != 0)
    {
        g_ui->fill(0, 0, g_ui->width(), ui.top - 2, colTitle);
        // bold: written twice, a dot apart
        drawText(8, 4, ui.title, colTitleText, 2);
        drawText(9, 4, ui.title, colTitleText, 2);
        g_ui->fill(0, ui.top - 2, g_ui->width(), 1, colWhite);
        g_ui->fill(0, ui.top - 1, g_ui->width(), 1, colShadow);
    }
    for (int i = 0; i < ui.count; i++)
        ui.widgets[i].dirty = true;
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

static void setFocus(int i);

// pressed: a button's action, a checkbox toggled; a text box takes the
// keyboard
static void activate(int i)
{
    Widget *w = &ui.widgets[i];
    if (w->kind == uiTextBoxKind)
    {
        setFocus(i);
        return;
    }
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
    // in a text box: what is typed goes into it (the widgets' own keys are
    // letters too), Enter calls its function
    if (ui.focusShown && ui.focus >= 0 && ui.widgets[ui.focus].kind == uiTextBoxKind)
    {
        Widget *t = &ui.widgets[ui.focus];
        const size_t n = strlen(t->text);
        if (key >= 32 && key < 127)
        {
            if (n + 1 < sizeof(t->text))
            {
                t->text[n] = (char)key;
                t->text[n + 1] = 0;
                t->dirty = true;
            }
            return -1;
        }
        if (key == 8 || key == 127)
        {
            if (n > 0)
            {
                t->text[n - 1] = 0;
                t->dirty = true;
            }
            return -1;
        }
        if (key == SCRIPT_UI_KEY_ENTER || key == 13)
        {
            const int i = ui.focus;
            call(i);
            return i;
        }
        if (key == SCRIPT_UI_KEY_LEFT || key == SCRIPT_UI_KEY_RIGHT)
            return -1;
    }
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
    if (title != NULL && title[0] != 0)
    {
        snprintf(ui.title, sizeof(ui.title), "%s", title);
        ui.top = textHeight(2) + 10;
    }
    drawWindow();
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

int scriptUiTextBox(int x, int y, int w, int h, const char *text)
{
    return addWidget("uiTextBox", uiTextBoxKind, x, y, w, h, text);
}

// a widget's text: what was typed in a text box
const char *scriptUiText(int id)
{
    Widget *w = widgetOf(id);
    return w != NULL ? w->text : "";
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

// A number with decimals. decimals >= 0: that many, always (1.50);
// decimals < 0: at most that many, the zeros at the end dropped (1.5, 3).
void scriptUiSetFloat(int id, float value, int decimals)
{
    const bool trim = decimals < 0;
    int n = trim ? -decimals : decimals;
    if (n > 9)
        n = 9;
    char text[SCRIPT_UI_TEXT];
    snprintf(text, sizeof(text), "%.*f", n, (double)value);
    if (trim && strchr(text, '.') != NULL)
    {
        size_t end = strlen(text);
        while (end > 0 && text[end - 1] == '0')
            end--;
        if (end > 0 && text[end - 1] == '.')
            end--;
        text[end] = 0;
        if (strcmp(text, "-0") == 0)
            snprintf(text, sizeof(text), "0");
    }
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

// ---- the message box ----
//
// A window over the application, with a title, a text and up to three
// buttons ("Yes|No|Cancel"; "OK" when none is given). It waits for one of
// them -- a touch, the arrows or Tab then Enter or the space bar, Escape
// for the last one -- and gives its number, from 0. The application under
// it is drawn again afterwards.

int scriptUiMessage(const char *title, const char *text, const char *buttons)
{
    if (!ready("uiMessage"))
        return -1;
    if (title == NULL)
        title = "";
    if (text == NULL)
        text = "";
    // the buttons' texts
    char labels[3][16];
    int count = 0;
    for (const char *b = buttons != NULL ? buttons : ""; *b != 0 && count < 3;)
    {
        size_t n = 0;
        while (b[n] != 0 && b[n] != '|')
            n++;
        snprintf(labels[count], sizeof(labels[count]), "%.*s", (int)(n < 15 ? n : 15), b);
        if (labels[count][0] != 0)
            count++;
        b += n + (b[n] == '|' ? 1 : 0);
    }
    if (count == 0)
    {
        snprintf(labels[0], sizeof(labels[0]), "OK");
        count = 1;
    }
    // the text in lines: cut at spaces to the window's width, and at \n
    const int W = g_ui->width(), H = g_ui->height();
    const int size = W >= 400 ? 2 : 1;
    const int maxLine = W - 60;
    char lines[6][SCRIPT_UI_TEXT * 2];
    int lineCount = 0, widest = 0;
    for (const char *t = text; *t != 0 && lineCount < 6;)
    {
        char *line = lines[lineCount];
        size_t n = 0, lastSpace = 0;
        const char *from = t;
        while (*t != 0 && *t != '\n' && n + 1 < sizeof(lines[0]))
        {
            if (*t == '\r')
            {
                t++;
                continue;
            }
            line[n] = *t;
            line[n + 1] = 0;
            if (textWidth(line, size) > maxLine && lastSpace > 0)
            {
                // back to the last space
                line[lastSpace] = 0;
                t = from + lastSpace + 1;
                n = lastSpace;
                break;
            }
            if (*t == ' ')
            {
                lastSpace = n;
                from = t - n;
            }
            n++;
            t++;
        }
        line[n] = 0;
        if (*t == '\n')
            t++;
        const int width = textWidth(line, size);
        if (width > widest)
            widest = width;
        lineCount++;
    }
    // the window: as wide as its text or its buttons
    const int buttonW = W >= 400 ? 96 : 64, buttonH = W >= 400 ? 36 : 26, gap = 10;
    const int titleH = textHeight(size) + 8, lineH = textHeight(size) + 4;
    int boxW = widest + 40;
    if (boxW < count * (buttonW + gap) + gap + 20)
        boxW = count * (buttonW + gap) + gap + 20;
    if (boxW < textWidth(title, size) + 30)
        boxW = textWidth(title, size) + 30;
    if (boxW > W - 8)
        boxW = W - 8;
    const int boxH = 4 + titleH + 14 + lineCount * lineH + 14 + buttonH + 14;
    const int bx = (W - boxW) / 2, by = (H - boxH) / 2 > 0 ? (H - boxH) / 2 : 0;
    const int buttonsY = by + boxH - 14 - buttonH;
    const int buttonsX = bx + (boxW - (count * buttonW + (count - 1) * gap)) / 2;

    int focus = 0, result = -1;
    int captured = -1;   // the button the finger came down on
    int down = -1;       // shown pressed: captured, while the finger is on it
    bool wasDown = true; // a finger that opened the box must lift first
    bool redraw = true;
    while (result < 0)
    {
        if (redraw)
        {
            g_ui->fill(bx, by, boxW, boxH, colBack);
            bevel(bx, by, boxW, boxH, colBack, true);
            g_ui->fill(bx + 3, by + 3, boxW - 6, titleH, colTitle);
            drawText(bx + 8, by + 7, title, colTitleText, size);
            drawText(bx + 9, by + 7, title, colTitleText, size);
            for (int i = 0; i < lineCount; i++)
                drawText(bx + 20, by + 4 + titleH + 14 + i * lineH, lines[i], colText, size);
            for (int i = 0; i < count; i++)
                drawButtonFace(buttonsX + i * (buttonW + gap), buttonsY, buttonW, buttonH, labels[i], down == i,
                               focus == i, true, colBack, -1, -1);
            g_ui->present();
            redraw = false;
        }
        int x = -1, y = -1;
        const bool isDown = g_ui->pointer != NULL && g_ui->pointer(&x, &y) != 0;
        int over = -1;
        for (int i = 0; i < count; i++)
            if (x >= buttonsX + i * (buttonW + gap) && x < buttonsX + i * (buttonW + gap) + buttonW &&
                y >= buttonsY && y < buttonsY + buttonH)
                over = i;
        if (isDown && !wasDown)
        {
            captured = over;
            if (over >= 0)
                focus = over;
        }
        const int shown = isDown && captured >= 0 && over == captured ? captured : -1;
        if (!isDown && wasDown && captured >= 0 && down == captured)
            result = captured; // lifted on the button it came down on
        if (!isDown)
            captured = -1;
        if (shown != down)
        {
            down = shown;
            redraw = true;
        }
        wasDown = isDown;
        for (int n = 0; n < 8 && g_ui->key != NULL && result < 0; n++)
        {
            const int key = g_ui->key();
            if (key == 0)
                break;
            if (key == SCRIPT_UI_KEY_RIGHT || key == SCRIPT_UI_KEY_TAB || key == SCRIPT_UI_KEY_DOWN)
                focus = (focus + 1) % count;
            else if (key == SCRIPT_UI_KEY_LEFT || key == SCRIPT_UI_KEY_UP)
                focus = (focus + count - 1) % count;
            else if (key == SCRIPT_UI_KEY_ENTER || key == 13 || key == ' ')
                result = focus;
            else if (key == SCRIPT_UI_KEY_ESCAPE)
                result = count - 1;
            redraw = true;
        }
        if (result < 0)
            g_ui->wait(10);
    }
    // the application again, as it was
    ui.wasDown = false;
    ui.captured = -1;
    drawWindow();
    return result;
}

int scriptUiUpdate()
{
    if (!ready("uiUpdate"))
        return -1;
    // the caret of the text box the keyboard is in blinks
    ui.ticks++;
    if (ui.ticks % 40 == 0 && ui.focusShown && ui.focus >= 0 && ui.widgets[ui.focus].kind == uiTextBoxKind)
        ui.widgets[ui.focus].dirty = true;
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
        {"int", "uiTextBox", "int,int,int,int,char*", (void *)scriptUiTextBox},
        {"char *", "uiText", "int", (void *)scriptUiText},
        {"int", "uiMessage", "char*,char*,char*", (void *)scriptUiMessage},
        {"void", "uiOnPress", "int,char*", (void *)scriptUiOnPress},
        {"void", "uiKey", "int,int", (void *)scriptUiKey},
        {"void", "uiSetText", "int,char*", (void *)scriptUiSetText},
        {"void", "uiSetNumber", "int,int", (void *)scriptUiSetNumber},
        {"void", "uiSetFloat", "int,float,int", (void *)scriptUiSetFloat},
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
    addProperty("text", -1, "uiSetText", "uiText");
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
