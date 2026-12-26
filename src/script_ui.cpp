// Applications with buttons for scripts: see script_ui.h. The widgets are
// kept and drawn here, through the host's ScriptUiPort; their actions are
// functions of the script, resolved when uiOnPress() registers them.
#include "script_ui.h"
#include "asm_types.h"
#include "asm_execute.h"
#include "binding.h"
#include "runtime_functions.h"
#include "script_ui_font.h"
#include "script_ui_icons.h"
#include "script_ui_font_console.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <new>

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
    uiMenuKind,      // a title in the menu bar
    uiMenuItemKind,  // a line of a menu: shown when its menu is open
    uiDropdownKind,  // a choice among its text's options ("A|B|C"): value
    uiCanvasKind,    // a picture the script draws in: value is its canvas
    uiSideKind,      // a button in the frame's side bar (uiSideButton())
    uiImageKind,     // a picture from a BMP file: value is its picture, text the file
    uiListKind,      // lines to choose from: value is the line chosen (-1: none)
};

struct Widget
{
    UiKind kind = uiNone;
    bool dirty = false;
    int16_t x = 0, y = 0, w = 0, h = 0;
    int value = 0, min = 0, max = 0;
    int key = 0;               // presses it, 0: none
    int16_t parent = -1;       // a menu item's menu
    // its own colours, 0xRRGGBB; -1: the application's
    int32_t textColor = -1, backColor = -1, borderColor = -1;
    bool visible = true, enabled = true;
    int8_t align = SCRIPT_UI_ALIGN_AUTO;
    int8_t valign = SCRIPT_UI_VALIGN_AUTO;
    char text[SCRIPT_UI_TEXT] = "";
    const globalcall *function = NULL;
    bool icon = false; // a button that shows the icon its text names (uiIcon())
    // a text box: the caret (before which character) and the first one shown
    int16_t caret = 0, view = 0;
};

// The look, the one of a classic Windows application: a grey window, a navy
// title bar, raised buttons, sunken white fields. 0xRRGGBB.
uint32_t colBack = 0xC0C0C0;         // the window (black in the console theme)
// the scheme's accent (uiSetColor()): the title bar, what is selected
uint32_t colTitle = 0x000080, colSelect = 0x000080;
const uint32_t colFace = 0xC0C0C0,   // the buttons' face
               colTitleText = 0xFFFFFF, colText = 0x000000,
               colDim = 0x808080,    // a greyed widget's text
               colField = 0xFFFFFF,  // where one types or ticks
               colWhite = 0xFFFFFF, colLight = 0xDFDFDF, colShadow = 0x808080, colDark = 0x000000;

// A canvas's picture: RGB565 pixels kept here, shown again whenever
// something was drawn over it (a menu, a message).
struct Canvas
{
    uint16_t *pixels = NULL;
    int w = 0, h = 0;
    // what changed since it was last shown (x1 < x0: nothing)
    int x0 = 0, y0 = 0, x1 = -1, y1 = -1;
    // a shape shown over the picture while it is being placed
    bool preview = false, previewChanged = false;
    int shape = 0, px0 = 0, py0 = 0, px1 = 0, py1 = 0;
    uint16_t previewColor = 0;
    int previewSize = 1;
};
const int canvasMax = 2;

// An image's picture: the file's pixels scaled to the widget, RGB565.
struct Picture
{
    uint16_t *pixels = NULL;
    int w = 0, h = 0;
};
const int pictureMax = 4;

// A list's lines, and the first one shown.
const int listMax = 2, listLines = 32, listText = 40;
struct ListLines
{
    char lines[listLines][listText];
    int count = 0;
    int top = 0;
};

// The console theme: a black screen framed by flat coloured bars, pill
// buttons, capitals (in the style of the LCARS screens of 1980s science
// fiction). 0xRRGGBB.
// The scheme's colours (uiColor(), uiSetColor()): named here after their
// defaults.
uint32_t conOrange = 0xFF9900,   // accent: the frame, titles, what is on
         conPeach = 0xFFCC99,    // button: a button's face
         conLavender = 0xCC99CC, // second
         conBlue = 0x9999FF,     // third
         conRed = 0xCC6666,      // alert
         conTan = 0xCC9966,      // quiet
         conCream = 0xFFEEDD,    // highlight: where the keyboard is
         conText = 0xEEEEEE;     // text on the black
const uint32_t conGold = 0xFFCC66, conGrey = 0x4A4A52, conDimText = 0x9A9A9A, conTrack = 0x5A4636,
               conOff = 0x555555;

// Each look's colour scheme: the roles of script_ui.h (SCRIPT_UI_COLOR_...)
// and their defaults.
const uint32_t schemeDefaults[2][SCRIPT_UI_COLORS] = {
    // background, text, button, accent, second, third, alert, quiet, highlight
    {0xC0C0C0, 0x000000, 0xC0C0C0, 0x000080, 0x808080, 0x1E4FA3, 0xB23A3A, 0xDFDFDF, 0xFFFFFF},
    {0x000000, 0xEEEEEE, 0xFFCC99, 0xFF9900, 0xCC99CC, 0x9999FF, 0xCC6666, 0xCC9966, 0xFFEEDD},
};
uint32_t scheme[2][SCRIPT_UI_COLORS] = {
    {0xC0C0C0, 0x000000, 0xC0C0C0, 0x000080, 0x808080, 0x1E4FA3, 0xB23A3A, 0xDFDFDF, 0xFFFFFF},
    {0x000000, 0xEEEEEE, 0xFFCC99, 0xFF9900, 0xCC99CC, 0x9999FF, 0xCC6666, 0xCC9966, 0xFFEEDD},
};

struct Ui
{
    bool begun = false;
    int theme = SCRIPT_UI_THEME_CLASSIC;
    int originX = 0;           // the widgets' x = 0: right of the console's frame
    // the console's frame: side bar's width, top and bottom bars' thickness,
    // the panel's corners, where the content ends
    int sideW = 0, topH = 0, botH = 0, panelR = 0, contentRight = 0, contentBottom = 0;
    int sideCount = 0;         // uiSideButton()s
    int bottomReserve = 0;     // classic: the row of uiSideButton()s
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
    int barTop = 0, barHeight = 0, barNext = 6; // the menu bar
    Canvas canvases[canvasMax];
    int canvasCount = 0;
    Picture pictures[pictureMax];
    int pictureCount = 0;
    int listCount = 0;         // of listStore (outside: ui = Ui() stays small)
    // a finger sliding a list: where it came down, the list's first line
    // then, and whether it has moved enough to scroll rather than choose
    int dragY = 0, dragTop = 0;
    bool dragged = false;
    uint16_t pen = 0;          // the colour drawn with, RGB565
    int penSize = 2;
    // the finger on a canvas, for its function
    int pointerX = 0, pointerY = 0, pointerDown = 0;
};
// (zeroed room, the state built in it at the start: a board may keep zeroed
// data in its external RAM, not data with initial values)
alignas(Ui) unsigned char uiRoom[sizeof(Ui)];
Ui &ui = *new (uiRoom) Ui();
ListLines listStore[listMax];
// the theme of the next uiBegin()
int nextTheme = SCRIPT_UI_THEME_CLASSIC;
} // namespace

static bool console() { return ui.theme == SCRIPT_UI_THEME_CONSOLE; }
// the compact look: the classic one, its texts at size 1, its bars thinner
static bool compact() { return ui.theme == SCRIPT_UI_THEME_COMPACT; }
// the classic look's larger texts and buttons: on a screen 400 wide or more
static bool big(int W) { return W >= 400 && !compact(); }
// a look's colour scheme (the compact look shares the classic one's)
static int schemeOf(int theme) { return theme == SCRIPT_UI_THEME_CONSOLE ? 1 : 0; }


static bool appKeys = false; // uiKeys(0): the application reads the keyboard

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

// what a finger presses
static bool touchable(const Widget *w)
{
    return w->kind != uiNone && w->kind != uiLabelKind && w->kind != uiMenuItemKind && w->visible && w->enabled &&
           (w->kind != uiImageKind || w->function != NULL); // an image: when it has a function
}

// what the keyboard's frame goes on
static bool focusable(const Widget *w)
{
    return touchable(w) && w->kind != uiCanvasKind && w->kind != uiImageKind;
}

static bool inside(const Widget *w, int x, int y)
{
    return x >= w->x && x < w->x + w->w && y >= w->y && y < w->y + w->h;
}

// Text: the port's own, or the 5x7 font drawn with fill(), a dot size x
// size, a character 6 dots wide.
static bool ownText() { return g_ui->text != NULL && g_ui->textWidth != NULL && g_ui->textHeight != NULL; }

static bool console();

// The console look's own font: Antonio's letters, drawn at their real size
// (script_ui_font_console.h). Sizes 1 to 4 are its four faces; above, a
// face shown two or three times as big.
static const ScriptUiConsoleFace *consoleFace(int size, int *scale)
{
    static const int8_t faces[8] = {0, 1, 2, 3, 2, 3, 2, 3}, scales[8] = {1, 1, 1, 1, 2, 2, 3, 3};
    const int n = size < 1 ? 0 : size > 8 ? 7 : size - 1;
    *scale = scales[n];
    return &scriptUiConsoleFaces[faces[n]];
}

// The console look writes in capitals, measured and drawn alike; what is
// typed (a text box, a line asked for) keeps its small letters.
static bool consoleTyped = false;

// a character's place in a face: a capital for a small letter (unless it
// is typed text and the face has small letters), '?' for anything else
static int consoleGlyph(const ScriptUiConsoleFace *face, char c)
{
    int g = (uint8_t)c >= 32 && (uint8_t)c < 127 ? (uint8_t)c - 32 : '?' - 32;
    if (c >= 'a' && c <= 'z' && (!consoleTyped || face->advance[g] == 0))
        g = c - 'a' + 'A' - 32;
    return g;
}

static bool tallFont() { return console() && !ownText(); }

static int textWidth(const char *s, int size)
{
    if (ownText())
        return g_ui->textWidth(s, size);
    if (tallFont())
    {
        int scale, width = 0;
        const ScriptUiConsoleFace *face = consoleFace(size, &scale);
        for (; *s != 0; s++)
            width += face->advance[consoleGlyph(face, *s)] * scale;
        return width;
    }
    const int n = (int)strlen(s);
    return n > 0 ? (n * 6 - 1) * size : 0;
}

// 7 rows and one under the line, for the tails of g, p, y
static int textHeight(int size)
{
    if (ownText())
        return g_ui->textHeight(size);
    if (tallFont())
    {
        int scale;
        const ScriptUiConsoleFace *face = consoleFace(size, &scale);
        return face->height * scale;
    }
    return 8 * size;
}

// the rows of a line of text that are under its baseline (the tails'): a
// text in capitals is centred that much lower
static int textDrop(int size)
{
    if (tallFont())
    {
        int scale;
        const ScriptUiConsoleFace *face = consoleFace(size, &scale);
        return face->drop * scale;
    }
    return size;
}

static void drawText(int x, int y, const char *s, uint32_t rgb, int size)
{
    if (ownText())
    {
        g_ui->text(x, y, s, rgb, size);
        return;
    }
    if (tallFont())
    {
        int scale;
        const ScriptUiConsoleFace *face = consoleFace(size, &scale);
        for (; *s != 0; s++)
        {
            const int g = consoleGlyph(face, *s);
            const int advance = face->advance[g], bytes = (advance + 7) / 8;
            const uint8_t *rows = face->rows + face->offset[g];
            // each distinct row, as high as it is repeated: a fill for each
            // run of dots across it
            for (int row = 0; row < face->height;)
            {
                const int repeat = *rows++;
                for (int col = 0; col < advance; col++)
                {
                    if ((rows[col >> 3] & (0x80 >> (col & 7))) == 0)
                        continue;
                    int end = col;
                    while (end + 1 < advance && (rows[(end + 1) >> 3] & (0x80 >> ((end + 1) & 7))) != 0)
                        end++;
                    g_ui->fill(x + col * scale, y + row * scale, (end - col + 1) * scale, repeat * scale, rgb);
                    col = end;
                }
                rows += bytes;
                row += repeat;
            }
            x += advance * scale;
        }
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

// the largest text size, up to max, at which s fits in w x h
static bool compact();
static int fitSize(const char *s, int w, int h, int max = 3)
{
    if (compact())
        return 1;
    for (int size = max; size > 1; size--)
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
    const bool grey = face == colFace || face == colField;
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

// ---- the console theme's shapes ----

// how far in row `row` of a corner of radius r starts (0 at its middle)
static int cornerInset(int r, int row)
{
    if (r <= 0 || row >= r)
        return 0;
    const float dy = r - row - 0.5f;
    const float dx = sqrtf((float)r * r - dy * dy);
    return r - (int)(dx + 0.5f);
}

// A rectangle with rounded corners: which ones by a mask (1 top left,
// 2 top right, 4 bottom left, 8 bottom right), one fill a row.
static void roundRect(int x, int y, int w, int h, int r, uint32_t rgb, int corners = 15)
{
    if (w <= 0 || h <= 0)
        return;
    if (r > h / 2)
        r = h / 2;
    if (r > w / 2)
        r = w / 2;
    for (int j = 0; j < h; j++)
    {
        int left = 0, right = 0;
        if (j < r)
        {
            const int in = cornerInset(r, j);
            left = corners & 1 ? in : 0;
            right = corners & 2 ? in : 0;
        }
        else if (j >= h - r)
        {
            const int in = cornerInset(r, h - 1 - j);
            left = corners & 4 ? in : 0;
            right = corners & 8 ? in : 0;
        }
        g_ui->fill(x + left, y + j, w - left - right, 1, rgb);
    }
}

// a pill: both ends round
static void pill(int x, int y, int w, int h, uint32_t rgb) { roundRect(x, y, w, h, h / 2, rgb); }

// its outline, t thick, on a black ground
static void pillRing(int x, int y, int w, int h, int t, uint32_t rgb)
{
    pill(x, y, w, h, rgb);
    pill(x + t, y + t, w - 2 * t, h - 2 * t, 0x000000);
}

// a text of the console look: in capitals (see consoleGlyph())
static void drawCaps(int x, int y, const char *s, uint32_t rgb, int size) { drawText(x, y, s, rgb, size); }

// a code to decorate the frame with: "47-1173", the same each time
static void frameCode(int n, char *out, size_t size)
{
    uint32_t v = 2166136261u ^ (uint32_t)(n * 7919);
    v = v * 16777619u ^ (v >> 13);
    v = v * 16777619u;
    snprintf(out, size, "%02u-%04u", (unsigned)(v % 100), (unsigned)((v >> 8) % 10000));
}

// A console button: a pill of its colour, its label in black capitals at
// its right end (in its middle when it is narrow); lighter while pressed,
// a white ring where the keyboard is, grey when it cannot be pressed.
static void consoleButton(int x, int y, int w, int h, const char *text, bool pressed, bool focused, bool enabled,
                          uint32_t face, int32_t textColor, int align = SCRIPT_UI_ALIGN_AUTO, int maxSize = 3,
                          int valign = SCRIPT_UI_VALIGN_AUTO)
{
    // dark when pressed, cream where the keyboard is, grey when it cannot be
    if (!enabled)
        face = conGrey;
    else if (pressed)
        face = mix(face, 0x000000, 90);
    else if (focused)
        face = conCream;
    pill(x, y, w, h, face);
    const uint32_t ink = !enabled ? conDimText : textColor >= 0 ? (uint32_t)textColor : readableOn(face);
    const int pad = h / 2 > 6 ? h / 2 : 6;
    // the label about half as tall as the pill, as on a panel (a figure or
    // a sign alone, a little more)
    const int size = fitSize(text, w - pad - 6, strlen(text) <= 1 ? h * 3 / 4 : h * 6 / 10, maxSize);
    const int tw = textWidth(text, size), th = textHeight(size);
    int tx = x + (w - tw) / 2, ty = y + (h - th) / 2 + textDrop(size) / 2;
    if (align == SCRIPT_UI_ALIGN_RIGHT)
    {
        // at its bottom right, as a label on a panel
        tx = x + w - pad / 2 - tw - 2;
        ty = y + h - th - h / 10;
    }
    else if (align == SCRIPT_UI_ALIGN_LEFT)
        tx = x + pad / 2 + 2;
    if (valign == SCRIPT_UI_VALIGN_TOP)
        ty = y + h / 10;
    else if (valign == SCRIPT_UI_VALIGN_MIDDLE)
        ty = y + (h - th) / 2 + textDrop(size) / 2;
    else if (valign == SCRIPT_UI_VALIGN_BOTTOM)
        ty = y + h - th - h / 10;
    drawCaps(tx, ty, text, ink, size);
}

// A button's face: raised, sunken when pressed (its text one dot down and
// right), a black frame and a rectangle of dots when the keyboard is on it.
// Also the message box's buttons.
static void drawButtonFace(int x, int y, int w, int h, const char *text, bool pressed, bool focused, bool enabled,
                           uint32_t face, int32_t textColor, int32_t borderColor)
{
    if (console())
    {
        consoleButton(x, y, w, h, text, pressed, focused, enabled, face == colFace ? conCream : face, textColor);
        return;
    }
    int in = 0;
    if (focused || borderColor >= 0)
    {
        frame(x, y, w, h, 1, borderColor >= 0 && !focused ? (uint32_t)borderColor : colDark);
        in = 1;
    }
    g_ui->fill(x + in, y + in, w - 2 * in, h - 2 * in, face);
    bevel(x + in, y + in, w - 2 * in, h - 2 * in, face, !pressed);
    const uint32_t ink = textColor >= 0 ? (uint32_t)textColor : face == colFace ? colText : readableOn(face);
    const int size = fitSize(text, w - 12, h - 8);
    const int push = pressed ? 1 : 0;
    drawLabelText(x + (w - textWidth(text, size)) / 2 + push, y + (h - textHeight(size)) / 2 + size / 2 + push,
                  text, ink, size, enabled);
    if (focused && w > 12 && h > 12)
        dotted(x + 4, y + 4, w - 8, h - 8, face == colFace ? colDark : readableOn(face));
}

// The icon `name` in the middle of w x h at (x, y): each dot a pixel, two on
// a button large enough. A name that is no icon's: a question mark.
static void drawIcon(int x, int y, int w, int h, const char *name, uint32_t rgb, int push)
{
    const ScriptUiIcon *icon = NULL;
    for (int i = 0; i < scriptUiIconCount && icon == NULL; i++)
        if (strcmp(scriptUiIcons[i].name, name) == 0)
            icon = &scriptUiIcons[i];
    if (icon == NULL)
    {
        const int size = h >= 40 ? 2 : 1;
        drawText(x + (w - 6 * size) / 2 + push, y + (h - 8 * size) / 2 + push, "?", rgb, size);
        return;
    }
    const int scale = w >= 44 && h >= 36 ? 2 : 1;
    // the larger drawing on a button that has room for it and not for the
    // small one doubled
    const bool large = scale == 1 && w >= 32 && h >= 24;
    const int index = (int)(icon - scriptUiIcons);
    const int iconW = large ? SCRIPT_UI_ICON_LARGE_W : 16, iconH = large ? SCRIPT_UI_ICON_LARGE_H : 12;
    const int left = x + (w - iconW * scale) / 2 + push, top = y + (h - iconH * scale) / 2 + push;
    for (int row = 0; row < iconH; row++)
    {
        const uint32_t dots = large ? scriptUiIconsLarge[index].rows[row] : icon->rows[row];
        const uint32_t first = 1u << (iconW - 1);
        for (int col = 0; col < iconW; col++)
        {
            if ((dots & (first >> col)) == 0)
                continue;
            int end = col;
            while (end + 1 < iconW && (dots & (first >> (end + 1))) != 0)
                end++;
            g_ui->fill(left + col * scale, top + row * scale, (end - col + 1) * scale, scale, rgb);
            col = end;
        }
    }
}

// ---- the options of a dropdown list: its text, "Pen|Line|Rectangle" ----

static int optionCount(const char *options)
{
    if (options[0] == 0)
        return 0;
    int n = 1;
    for (const char *c = options; *c != 0; c++)
        if (*c == '|')
            n++;
    return n;
}

// the option of that number, copied; "" past the last
static void optionAt(const char *options, int index, char *out, size_t size)
{
    const char *from = options;
    for (int i = 0; i < index && from != NULL; i++)
    {
        from = strchr(from, '|');
        if (from != NULL)
            from++;
    }
    size_t n = 0;
    for (; from != NULL && from[n] != 0 && from[n] != '|' && n + 1 < size; n++)
        out[n] = from[n];
    out[n] = 0;
}

// ---- a canvas's picture ----

static uint16_t to565(uint32_t rgb)
{
    return (uint16_t)(((rgb >> 8) & 0xF800) | ((rgb >> 5) & 0x07E0) | ((rgb >> 3) & 0x001F));
}

static uint32_t from565(uint16_t c)
{
    const uint32_t r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    return ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
}

static Canvas *canvasOf(const Widget *w)
{
    return w->kind == uiCanvasKind && w->value >= 0 && w->value < ui.canvasCount ? &ui.canvases[w->value] : NULL;
}

// Where a shape's dots go: into the picture, or straight to the screen (a
// shape still being placed, over the picture).
struct Target
{
    Canvas *canvas;
    bool screen;
    int originX, originY; // the picture's corner on the screen
};

// a rectangle of the picture's pixels, clipped to it
static void put(const Target *t, int x, int y, int w, int h, uint16_t color)
{
    Canvas *c = t->canvas;
    if (x < 0)
    {
        w += x;
        x = 0;
    }
    if (y < 0)
    {
        h += y;
        y = 0;
    }
    if (x + w > c->w)
        w = c->w - x;
    if (y + h > c->h)
        h = c->h - y;
    if (w <= 0 || h <= 0)
        return;
    if (t->screen)
    {
        g_ui->fill(t->originX + x, t->originY + y, w, h, from565(color));
        return;
    }
    for (int j = y; j < y + h; j++)
    {
        uint16_t *row = c->pixels + (size_t)j * c->w + x;
        for (int i = 0; i < w; i++)
            row[i] = color;
    }
    if (c->x1 < c->x0)
    {
        c->x0 = x;
        c->y0 = y;
        c->x1 = x + w - 1;
        c->y1 = y + h - 1;
    }
    else
    {
        if (x < c->x0)
            c->x0 = x;
        if (y < c->y0)
            c->y0 = y;
        if (x + w - 1 > c->x1)
            c->x1 = x + w - 1;
        if (y + h - 1 > c->y1)
            c->y1 = y + h - 1;
    }
}

// a dot of the pen: a square of its size around (x, y)
static void dot(const Target *t, int x, int y, uint16_t color, int size)
{
    put(t, x - size / 2, y - size / 2, size, size, color);
}

static void line(const Target *t, int x0, int y0, int x1, int y1, uint16_t color, int size)
{
    const int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y1 - y0 : y0 - y1;
    // a straight side of a rectangle: one piece
    if (dy == 0)
    {
        put(t, (x0 < x1 ? x0 : x1) - size / 2, y0 - size / 2, dx + size, size, color);
        return;
    }
    if (dx == 0)
    {
        put(t, x0 - size / 2, (y0 < y1 ? y0 : y1) - size / 2, size, dy + size, color);
        return;
    }
    const int steps = dx > dy ? dx : dy;
    for (int i = 0; i <= steps; i++)
        dot(t, x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps, color, size);
}

// The shapes of uiDraw(): between two corners.
static void drawShape(const Target *t, int shape, int x0, int y0, int x1, int y1, uint16_t color, int size)
{
    const int left = x0 < x1 ? x0 : x1, right = x0 < x1 ? x1 : x0;
    const int top = y0 < y1 ? y0 : y1, bottom = y0 < y1 ? y1 : y0;
    switch (shape)
    {
    case SCRIPT_UI_LINE:
        line(t, x0, y0, x1, y1, color, size);
        break;
    case SCRIPT_UI_RECTANGLE:
        line(t, left, top, right, top, color, size);
        line(t, left, bottom, right, bottom, color, size);
        line(t, left, top, left, bottom, color, size);
        line(t, right, top, right, bottom, color, size);
        break;
    case SCRIPT_UI_FILLED_RECTANGLE:
        put(t, left, top, right - left + 1, bottom - top + 1, color);
        break;
    case SCRIPT_UI_ELLIPSE:
    case SCRIPT_UI_FILLED_ELLIPSE:
    {
        const float cx = (left + right) * 0.5f, cy = (top + bottom) * 0.5f;
        const float rx = (right - left) * 0.5f, ry = (bottom - top) * 0.5f;
        if (shape == SCRIPT_UI_FILLED_ELLIPSE)
        {
            // one piece a row
            for (int y = top; y <= bottom; y++)
            {
                const float v = ry > 0 ? (y - cy) / ry : 0;
                const float half = v * v < 1.0f ? rx * sqrtf(1.0f - v * v) : 0;
                put(t, (int)(cx - half + 0.5f), y, (int)(2 * half + 0.5f) + 1, 1, color);
            }
            break;
        }
        // its outline: a dot every pixel around
        const int around = (int)(6.3f * (rx > ry ? rx : ry)) + 8;
        for (int i = 0; i < around; i++)
        {
            const float a = i * 6.2831853f / around;
            dot(t, (int)(cx + rx * cosf(a) + 0.5f), (int)(cy + ry * sinf(a) + 0.5f), color, size);
        }
        break;
    }
    default:
        break;
    }
}

// A part of the picture to the screen: the port's blit(), or fill() for
// each run of one colour.
static void showCanvas(const Widget *w, const Canvas *c, int x0, int y0, int x1, int y1)
{
    if (x1 < x0 || y1 < y0)
        return;
    const int sx = w->x + 2, sy = w->y + 2; // inside its sunken edge
    if (g_ui->blit != NULL)
    {
        g_ui->blit(sx + x0, sy + y0, x1 - x0 + 1, y1 - y0 + 1, c->pixels + (size_t)y0 * c->w + x0, c->w);
        return;
    }
    for (int y = y0; y <= y1; y++)
    {
        const uint16_t *row = c->pixels + (size_t)y * c->w;
        for (int x = x0; x <= x1;)
        {
            int end = x;
            while (end < x1 && row[end + 1] == row[x])
                end++;
            g_ui->fill(sx + x, sy + y, end - x + 1, 1, from565(row[x]));
            x = end + 1;
        }
    }
}

// ---- images ----

static Picture *pictureOf(const Widget *w)
{
    return w->kind == uiImageKind && w->value >= 0 && w->value < ui.pictureCount ? &ui.pictures[w->value] : NULL;
}

// an image's picture to the screen, as a canvas's
static void showPicture(const Widget *w, const Picture *p)
{
    if (g_ui->blit != NULL)
    {
        g_ui->blit(w->x, w->y, p->w, p->h, p->pixels, p->w);
        return;
    }
    for (int y = 0; y < p->h; y++)
    {
        const uint16_t *row = p->pixels + (size_t)y * p->w;
        for (int x = 0; x < p->w;)
        {
            int end = x;
            while (end + 1 < p->w && row[end + 1] == row[x])
                end++;
            g_ui->fill(w->x + x, w->y + y, end - x + 1, 1, from565(row[x]));
            x = end + 1;
        }
    }
}

static uint32_t le16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | le16(p + 2) << 16; }

// a colour field out of a pixel by its mask, to 8 bits
static uint32_t maskTo8(uint32_t v, uint32_t mask)
{
    if (mask == 0)
        return 0;
    int shift = 0;
    while (((mask >> shift) & 1) == 0)
        shift++;
    const uint32_t max = mask >> shift;
    return ((v & mask) >> shift) * 255 / max;
}

// A BMP file (uncompressed: 1, 4 or 8 bits with a palette, 16, 24 or 32
// bits) into the picture, scaled to fit it whole and centred on back. 0, or
// -1 (the picture is then left back).
static int decodeBmp(Picture *p, const uint8_t *d, int size, uint32_t back)
{
    const uint16_t fill = to565(back);
    for (int i = 0; i < p->w * p->h; i++)
        p->pixels[i] = fill;
    if (size < 54 || d[0] != 'B' || d[1] != 'M')
        return -1;
    const uint32_t offset = le32(d + 10), dib = le32(d + 14);
    const int sw = (int32_t)le32(d + 18);
    int sh = (int32_t)le32(d + 22);
    const int bpp = (int)le16(d + 28);
    const uint32_t compression = le32(d + 30);
    const bool topDown = sh < 0;
    if (topDown)
        sh = -sh;
    if (sw <= 0 || sh <= 0 || sw > 4096 || sh > 4096 || (compression != 0 && compression != 3) ||
        (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32))
        return -1;
    const size_t stride = ((size_t)sw * bpp + 31) / 32 * 4;
    if (offset + stride * sh > (size_t)size)
        return -1;
    // the palette, or the masks of 16 and 32 bits
    const uint8_t *palette = d + 14 + dib;
    uint32_t colours = le32(d + 46);
    if (bpp <= 8 && (colours == 0 || colours > (1u << bpp)))
        colours = 1u << bpp;
    if (bpp <= 8 && palette + colours * 4 > d + size)
        return -1;
    uint32_t rMask = 0x7C00, gMask = 0x03E0, bMask = 0x001F; // 16 bits: 5 5 5
    if (bpp == 32)
    {
        rMask = 0xFF0000;
        gMask = 0x00FF00;
        bMask = 0x0000FF;
    }
    if (compression == 3 && size >= 66)
    {
        rMask = le32(d + 54);
        gMask = le32(d + 58);
        bMask = le32(d + 62);
    }
    // fitted: as big as the picture allows, its proportions kept
    int tw = p->w, th = (int)((int64_t)sh * p->w / sw);
    if (th > p->h)
    {
        th = p->h;
        tw = (int)((int64_t)sw * p->h / sh);
    }
    if (tw < 1)
        tw = 1;
    if (th < 1)
        th = 1;
    const int ox = (p->w - tw) / 2, oy = (p->h - th) / 2;
    for (int y = 0; y < th; y++)
    {
        const int sy = (int)((int64_t)y * sh / th);
        const uint8_t *row = d + offset + stride * (size_t)(topDown ? sy : sh - 1 - sy);
        uint16_t *out = p->pixels + (size_t)(oy + y) * p->w + ox;
        for (int x = 0; x < tw; x++)
        {
            const int sx = (int)((int64_t)x * sw / tw);
            uint32_t rgb;
            if (bpp <= 8)
            {
                const int perByte = 8 / bpp;
                const uint32_t index =
                    (row[sx / perByte] >> ((perByte - 1 - sx % perByte) * bpp)) & ((1u << bpp) - 1);
                const uint8_t *c = palette + (index < colours ? index : 0) * 4;
                rgb = (uint32_t)c[2] << 16 | (uint32_t)c[1] << 8 | c[0];
            }
            else if (bpp == 24)
            {
                const uint8_t *c = row + sx * 3;
                rgb = (uint32_t)c[2] << 16 | (uint32_t)c[1] << 8 | c[0];
            }
            else
            {
                const uint32_t v = bpp == 16 ? le16(row + sx * 2) : le32(row + sx * 4);
                rgb = maskTo8(v, rMask) << 16 | maskTo8(v, gMask) << 8 | maskTo8(v, bMask);
            }
            out[x] = to565(rgb);
        }
    }
    return 0;
}

// Pixels a host decoded (iw x ih, RGB565) into the picture: scaled to fit it
// whole, their proportions kept, and centred on back, as a BMP file is.
static void fitPixels(Picture *p, const uint16_t *pixels, int iw, int ih, uint32_t back)
{
    const uint16_t fill = to565(back);
    for (int i = 0; i < p->w * p->h; i++)
        p->pixels[i] = fill;
    int tw = p->w, th = (int)((int64_t)ih * p->w / iw);
    if (th > p->h)
    {
        th = p->h;
        tw = (int)((int64_t)iw * p->h / ih);
    }
    if (tw < 1)
        tw = 1;
    if (th < 1)
        th = 1;
    const int ox = (p->w - tw) / 2, oy = (p->h - th) / 2;
    for (int y = 0; y < th; y++)
    {
        const uint16_t *row = pixels + (size_t)((int64_t)y * ih / th) * iw;
        uint16_t *out = p->pixels + (size_t)(oy + y) * p->w + ox;
        if (tw == iw)
            memcpy(out, row, (size_t)tw * sizeof(uint16_t));
        else
            for (int x = 0; x < tw; x++)
                out[x] = row[(int64_t)x * iw / tw];
    }
}

// whether a file's name ends in .bmp (in any case): the toolkit's own reader
static bool bmpName(const char *name)
{
    const size_t n = strlen(name);
    if (n < 4 || name[n - 4] != '.')
        return false;
    const char *e = name + n - 3;
    return (e[0] == 'b' || e[0] == 'B') && (e[1] == 'm' || e[1] == 'M') && (e[2] == 'p' || e[2] == 'P');
}

// the image's file (its text) read through the port and decoded. 0, or -1.
static int loadPicture(Widget *w)
{
    Picture *p = pictureOf(w);
    if (p == NULL)
        return -1;
    const uint32_t back = w->backColor >= 0 ? (uint32_t)w->backColor : console() ? 0x000000 : colBack;
    // a file that is not a BMP (a JPEG): the host's decoder, when it has one
    if (w->text[0] != 0 && g_ui->loadImage != NULL && !bmpName(w->text))
    {
        int iw = 0, ih = 0;
        uint16_t *pixels = g_ui->loadImage(w->text, p->w, p->h, &iw, &ih);
        if (pixels != NULL && iw > 0 && ih > 0)
        {
            fitPixels(p, pixels, iw, ih, back);
            free(pixels);
            return 0;
        }
        // (the host said why)
        free(pixels);
        decodeBmp(p, NULL, 0, back);
        return -1;
    }
    if (w->text[0] == 0 || g_ui->loadFile == NULL)
    {
        decodeBmp(p, NULL, 0, back);
        return -1;
    }
    // the file whole: as much room as can be had, up to 512 KB
    size_t max = 512 * 1024;
    uint8_t *data = (uint8_t *)malloc(max);
    while (data == NULL && max > 8192)
    {
        max /= 2;
        data = (uint8_t *)malloc(max);
    }
    if (data == NULL)
    {
        decodeBmp(p, NULL, 0, back);
        return -1;
    }
    const int size = g_ui->loadFile(w->text, data, (int)max);
    const int result = decodeBmp(p, data, size, back);
    free(data);
    if (result != 0)
        printf("uiImage: %s: not a BMP file it can show\r\n", w->text);
    return result;
}

// ---- lists ----

static int fieldSize(int h);

static ListLines *listOf(const Widget *w)
{
    return w->kind == uiListKind && w->min >= 0 && w->min < ui.listCount ? &listStore[w->min] : NULL;
}

// size 2 when at least 4 lines (or all of them) fit at it, 1 otherwise
static int listSize(const Widget *w)
{
    if (console())
        return w->h >= 120 ? 2 : 1;
    if (compact())
        return 1;
    const ListLines *l = w->kind == uiListKind && w->min >= 0 && w->min < listMax ? &listStore[w->min] : NULL;
    const int rows2 = (w->h - 4) / (textHeight(2) + 8);
    return rows2 >= 4 || (l != NULL && l->count > 0 && rows2 >= l->count) ? 2 : 1;
}
static int listRowH(const Widget *w) { return textHeight(listSize(w)) + (console() ? 10 : compact() ? 6 : 8); }
// the lines it has room for
static int listRows(const Widget *w)
{
    const int rows = (w->h - 4) / listRowH(w);
    return rows > 0 ? rows : 1;
}

// the width of its scroll bar: 0 while all its lines fit
static int listBar(const Widget *w)
{
    const ListLines *l = listOf(w);
    return l != NULL && l->count > listRows(w) ? (console() ? 8 : 14) : 0;
}

// the first line shown, within bounds and so that line `keep` is seen
static void listScroll(Widget *w, int top, int keep)
{
    ListLines *l = listOf(w);
    if (l == NULL)
        return;
    const int rows = listRows(w);
    if (keep >= 0)
    {
        if (keep < top)
            top = keep;
        if (keep >= top + rows)
            top = keep - rows + 1;
    }
    if (top > l->count - rows)
        top = l->count - rows;
    if (top < 0)
        top = 0;
    if (top != l->top)
    {
        l->top = top;
        w->dirty = true;
    }
}

// a small triangle pointing down: a dropdown list's button
static void downArrow(int cx, int cy, int half, uint32_t rgb)
{
    for (int i = 0; i <= half; i++)
        g_ui->fill(cx - half + i, cy - half / 2 + i, 2 * (half - i) + 1, 1, rgb);
}

// the size at which a line of text is written in a field h high
static int fieldSize(int h)
{
    if (compact())
        return 1;
    for (int size = 3; size > 1; size--)
        if (textHeight(size) <= h - 8)
            return size;
    return 1;
}

// ---- a line one types in: uiTextBox(), and uiInput()'s ----

// the width of n characters of s
static int partWidth(const char *s, int n, int size)
{
    char part[256];
    snprintf(part, sizeof(part), "%.*s", n, s);
    return textWidth(part, size);
}

// The first character shown in `room` pixels, from the one before: moved
// only as much as the caret asks to stay in view, and the room at the
// right filled when there is text on the left to fill it with.
static int fieldView(const char *text, int caret, int view, int room, int size)
{
    const int n = (int)strlen(text);
    if (view > caret)
        view = caret;
    while (view < caret && partWidth(text + view, caret - view, size) > room)
        view++;
    while (view > 0 && textWidth(text + view - 1, size) <= room)
        view--;
    return view > n ? n : view;
}

// how many characters have room from the first one shown
static int fieldShown(const char *text, int view, int room, int size)
{
    int n = (int)strlen(text + view);
    while (n > 0 && partWidth(text + view, n, size) > room)
        n--;
    return n;
}

// where the caret goes for a finger dx pixels from the text's left
static int fieldCaretAt(const char *text, int view, int room, int size, int dx)
{
    if (dx < 0)
        return view > 0 ? view - 1 : 0; // (slid out on the left: the text follows)
    const int n = fieldShown(text, view, room, size);
    int before = 0;
    for (int i = 0; i < n; i++)
    {
        const int after = partWidth(text + view, i + 1, size);
        if (dx < (before + after) / 2)
            return view + i;
        before = after;
    }
    return text[view + n] != 0 && dx > room ? view + n + 1 : view + n;
}

// The caret between two characters: a thin line before the next one's
// left, this far from the text's left.
const int caretWide = 2;
static int fieldCaretX(const char *text, int view, int caret, int size)
{
    return partWidth(text + view, caret - view + 1, size) - partWidth(text + caret, 1, size) -
           (size > 1 ? caretWide : 1);
}

// drawn: a little taller than the letters, and in the console look white
// among its orange ones, to be told from them
static void thinCaret(int x, int y, int h, int size, uint32_t color)
{
    g_ui->fill(x, y - 2, size > 1 ? caretWide : 1, h + 4, console() ? 0xFFFFFF : color);
}

// A key in the line: a character where the caret is, the one before or
// after it taken out, the caret moved. False: not a key of the line's.
static bool fieldKey(char *text, size_t room, int *caret, int key)
{
    const int n = (int)strlen(text);
    int at = *caret < 0 ? 0 : *caret > n ? n : *caret;
    if (key >= 32 && key < 127)
    {
        if ((size_t)n + 1 < room)
        {
            memmove(text + at + 1, text + at, (size_t)(n - at) + 1);
            text[at++] = (char)key;
        }
    }
    else if (key == 8 || key == 127)
    {
        if (at > 0)
        {
            memmove(text + at - 1, text + at, (size_t)(n - at) + 1);
            at--;
        }
    }
    else if (key == SCRIPT_UI_KEY_DELETE)
    {
        if (at < n)
            memmove(text + at, text + at + 1, (size_t)(n - at));
    }
    else if (key == SCRIPT_UI_KEY_LEFT)
        at -= at > 0 ? 1 : 0;
    else if (key == SCRIPT_UI_KEY_RIGHT)
        at += at < n ? 1 : 0;
    else if (key == SCRIPT_UI_KEY_HOME)
        at = 0;
    else if (key == SCRIPT_UI_KEY_END)
        at = n;
    else
        return false;
    *caret = at;
    return true;
}

// a text box's text: its left, its room, its size
struct FieldPlace
{
    int x, room, size;
};
static FieldPlace fieldPlace(const Widget *w)
{
    if (!console())
    {
        const int size = fieldSize(w->h);
        return {w->x + 6, w->w - 12 - 2 * size, size};
    }
    const int bar = w->h / 8 > 3 ? w->h / 8 : 3;
    int size = 3;
    while (size > 1 && textHeight(size) > w->h - 8)
        size--;
    return {w->x + bar + 6, w->w - 2 * bar - 12 - 4 * size, size};
}

// A list in either look: its lines from the first shown, the one chosen
// marked, a bar at its right when there are more lines than room.
static void drawList(int i)
{
    Widget *w = &ui.widgets[i];
    ListLines *l = listOf(w);
    const bool focused = ui.focusShown && ui.focus == i;
    const int size = listSize(w), rowH = listRowH(w), rows = listRows(w);
    const int bar = listBar(w);
    const bool more = bar > 0;
    const int32_t back = w->backColor, ink = w->textColor;
    uint32_t field, text, chosenFace, chosenText;
    if (console())
    {
        field = back >= 0 ? (uint32_t)back : 0x000000;
        text = !w->enabled ? conDimText : ink >= 0 ? (uint32_t)ink : conPeach;
        chosenFace = focused ? conCream : conOrange;
        chosenText = 0x000000;
        g_ui->fill(w->x, w->y, w->w, w->h, field);
        // a bar down its left, as the frame's
        roundRect(w->x, w->y, 6, w->h, 3, !w->enabled ? conGrey : conLavender);
    }
    else
    {
        field = !w->enabled ? colBack : back >= 0 ? (uint32_t)back : colField;
        text = ink >= 0 ? (uint32_t)ink : field == colField ? colText : readableOn(field);
        chosenFace = colSelect;
        chosenText = colTitleText;
        g_ui->fill(w->x, w->y, w->w, w->h, field);
        bevel(w->x, w->y, w->w, w->h, colField, false);
    }
    if (l == NULL)
        return;
    const int left = w->x + (console() ? 12 : 2), right = w->x + w->w - 2 - bar;
    for (int r = 0; r < rows && l->top + r < l->count; r++)
    {
        const int n = l->top + r;
        const int y = w->y + 2 + r * rowH;
        const bool chosen = n == w->value;
        if (chosen)
        {
            if (console())
                roundRect(left, y + 1, right - left, rowH - 2, (rowH - 2) / 2, chosenFace, 2 | 8);
            else
                g_ui->fill(left, y, right - left, rowH, chosenFace);
        }
        char shown[listText];
        snprintf(shown, sizeof(shown), "%s", l->lines[n]);
        while (shown[0] != 0 && textWidth(shown, size) > right - left - 16)
            shown[strlen(shown) - 1] = 0;
        const int ty = y + (rowH - textHeight(size)) / 2 + (console() ? textDrop(size) / 2 : size / 2);
        if (console())
            drawCaps(left + 10, ty, shown, chosen ? chosenText : text, size);
        else
        {
            drawLabelText(left + 6, ty, shown, chosen ? chosenText : text, size, w->enabled);
            if (focused && chosen)
                dotted(left + 1, y + 1, right - left - 2, rowH - 2, colWhite);
        }
    }
    if (focused && !console() && (w->value < l->top || w->value >= l->top + rows))
        dotted(w->x + 3, w->y + 3, w->w - 6 - bar, w->h - 6, colDark);
    if (more)
    {
        // where the lines shown are among them all
        const int tx = w->x + w->w - 2 - bar, ty = w->y + 2, th = w->h - 4;
        const int thumbH = th * rows / l->count > 12 ? th * rows / l->count : 12;
        const int thumbY = ty + (th - thumbH) * l->top / (l->count - rows);
        if (console())
        {
            roundRect(tx + 2, ty, bar - 2, th, (bar - 2) / 2, conGrey);
            roundRect(tx + 2, thumbY, bar - 2, thumbH, (bar - 2) / 2, conLavender);
        }
        else
        {
            g_ui->fill(tx, ty, bar, th, colLight);
            g_ui->fill(tx, thumbY, bar, thumbH, colFace);
            bevel(tx, thumbY, bar, thumbH, colFace, true);
        }
    }
}

// an image: its picture, or its back while it has none
static void drawImage(Widget *w)
{
    Picture *p = pictureOf(w);
    if (p != NULL && p->pixels != NULL)
        showPicture(w, p);
    else
        g_ui->fill(w->x, w->y, w->w, w->h, w->backColor >= 0 ? (uint32_t)w->backColor : colBack);
}

// A widget in the console theme.
static void drawConsoleWidget(int i, bool pressed)
{
    Widget *w = &ui.widgets[i];
    const bool focused = ui.focusShown && ui.focus == i;
    const int32_t back = w->backColor, ink = w->textColor;
    switch (w->kind)
    {
    case uiButtonKind:
        g_ui->fill(w->x, w->y, w->w, w->h, 0x000000);
        consoleButton(w->x, w->y, w->w, w->h, w->icon ? "" : w->text, pressed, focused, w->enabled,
                      back >= 0 ? (uint32_t)back : conPeach, ink, w->align, 3, w->valign);
        if (w->icon)
            drawIcon(w->x, w->y, w->w, w->h, w->text, w->enabled ? 0x000000 : 0x404040, 0);
        break;
    case uiSideKind:
    {
        // a block of the side bar, its label at its bottom right. Without
        // a colour of its own, the scheme's: alert for the first, then
        // quiet, third, second
        int nth = 0;
        for (int k = 0; k < i; k++)
            if (ui.widgets[k].kind == uiSideKind)
                nth++;
        const uint32_t turn[4] = {conRed, conTan, conBlue, conLavender};
        uint32_t face = back >= 0 ? (uint32_t)back : turn[nth % 4];
        if (!w->enabled)
            face = conGrey;
        else if (pressed)
            face = mix(face, 0x000000, 90);
        else if (focused)
            face = conCream;
        g_ui->fill(w->x, w->y, w->w, w->h, face);
        const int size = fitSize(w->text, w->w - 8, w->h / 2, 2);
        // its label at the bottom right, or where align and valign say
        const int tw = textWidth(w->text, size), th = textHeight(size);
        const int tx = w->align == SCRIPT_UI_ALIGN_LEFT     ? w->x + 5
                     : w->align == SCRIPT_UI_ALIGN_CENTRE ? w->x + (w->w - tw) / 2
                                                          : w->x + w->w - tw - 5;
        const int ty = w->valign == SCRIPT_UI_VALIGN_TOP      ? w->y + 3
                     : w->valign == SCRIPT_UI_VALIGN_MIDDLE ? w->y + (w->h - th) / 2 + textDrop(size) / 2
                                                            : w->y + w->h - th - 3;
        drawCaps(tx, ty, w->text, !w->enabled ? conDimText : ink >= 0 ? (uint32_t)ink : readableOn(face), size);
        break;
    }
    case uiLabelKind:
    {
        // a text; with a colour, a flat block with its text at its right
        g_ui->fill(w->x, w->y, w->w, w->h, back >= 0 ? (uint32_t)back : 0x000000);
        if (w->borderColor >= 0)
            frame(w->x, w->y, w->w, w->h, 2, (uint32_t)w->borderColor);
        const bool boxed = back >= 0 || w->borderColor >= 0;
        const int pad = boxed ? 8 : 0;
        const int size = fitSize(w->text, w->w - 2 * pad, w->h - (boxed ? 4 : 0), 8);
        const uint32_t color = !w->enabled ? conDimText : ink >= 0 ? (uint32_t)ink
                             : back >= 0 ? readableOn((uint32_t)back) : conText;
        int align = w->align;
        if (align == SCRIPT_UI_ALIGN_AUTO)
            align = back >= 0 ? SCRIPT_UI_ALIGN_RIGHT : SCRIPT_UI_ALIGN_LEFT;
        const int tw = textWidth(w->text, size);
        const int tx = align == SCRIPT_UI_ALIGN_RIGHT ? w->x + w->w - pad - tw
                     : align == SCRIPT_UI_ALIGN_CENTRE ? w->x + (w->w - tw) / 2 : w->x + pad;
        const int th = textHeight(size);
        const int ty = w->valign == SCRIPT_UI_VALIGN_TOP      ? w->y + 2
                     : w->valign == SCRIPT_UI_VALIGN_BOTTOM ? w->y + w->h - th - 2
                                                            : w->y + (w->h - th) / 2 + textDrop(size) / 2;
        drawCaps(tx, ty, w->text, color, size);
        break;
    }
    case uiCheckboxKind:
    {
        // a switch: a pill filled when on, a ring when off
        g_ui->fill(w->x, w->y, w->w, w->h, 0x000000);
        int th = w->h * 7 / 10;
        if (th < 12)
            th = 12;
        const int tw = th * 9 / 5, ty = w->y + (w->h - th) / 2;
        const uint32_t on = !w->enabled ? conGrey : back >= 0 ? (uint32_t)back : conOrange;
        if (w->value != 0)
            pill(w->x, ty, tw, th, pressed ? mix(on, 0x000000, 90) : on);
        else
        {
            pill(w->x, ty, tw, th, pressed ? conTrack : focused ? conCream : conOff);
            pill(w->x + 2, ty + 2, tw - 4, th - 4, 0x000000);
        }
        const int size = fitSize(w->text, w->w - tw - 12, w->h, 3);
        const int lx = w->x + tw + 10, ly = w->y + (w->h - textHeight(size)) / 2 + textDrop(size) / 2;
        drawCaps(lx, ly, w->text, !w->enabled ? conDimText : ink >= 0 ? (uint32_t)ink : conText, size);
        if (focused)
            g_ui->fill(lx, w->y + w->h - 2, textWidth(w->text, size), 2, conCream);
        break;
    }
    case uiSliderKind:
    {
        // a row of cells, lit up to the knob, and a thin lavender knob
        g_ui->fill(w->x, w->y, w->w, w->h, 0x000000);
        const int knob = w->h / 4 > 6 ? w->h / 4 : 6;
        const int cellH = w->h * 11 / 20, cy = w->y + (w->h - cellH) / 2;
        const int span = w->w - knob;
        const int range = w->max - w->min;
        const int at = range > 0 ? (int)((int64_t)(w->value - w->min) * span / range) : 0;
        const int cell = w->h / 6 > 3 ? w->h / 6 : 3;
        const uint32_t lit = !w->enabled ? 0x777777 : ink >= 0 ? (uint32_t)ink : conPeach;
        const uint32_t dark = !w->enabled ? 0x333333 : conTrack;
        for (int cx = 0; cx + cell <= w->w; cx += cell + 2)
            g_ui->fill(w->x + cx, cy, cell, cellH, cx + cell / 2 < at + knob / 2 ? lit : dark);
        const uint32_t face = !w->enabled ? 0x666666 : focused ? conCream : back >= 0 ? (uint32_t)back : conLavender;
        g_ui->fill(w->x + at - 1, w->y, knob + 2, w->h, 0x000000);
        roundRect(w->x + at, w->y + w->h / 20, knob, w->h - w->h / 10, knob / 2,
                  pressed ? mix(face, 0xFFFFFF, 120) : face);
        break;
    }
    case uiTextBoxKind:
    {
        // an orange line under what is typed, between two upright bars
        g_ui->fill(w->x, w->y, w->w, w->h, back >= 0 ? (uint32_t)back : 0x000000);
        const uint32_t line = !w->enabled ? conGrey : focused ? conGold : conOrange;
        const int bar = w->h / 8 > 3 ? w->h / 8 : 3;
        roundRect(w->x, w->y, bar, w->h, bar / 2, line);
        roundRect(w->x + w->w - bar, w->y, bar, w->h, bar / 2, line);
        g_ui->fill(w->x, w->y + w->h - 3, w->w, 3, line);
        const FieldPlace place = fieldPlace(w);
        const int size = place.size;
        consoleTyped = true; // as typed, with its small letters
        w->view = (int16_t)fieldView(w->text, w->caret, w->view, place.room, size);
        char shown[SCRIPT_UI_TEXT];
        snprintf(shown, sizeof(shown), "%.*s", fieldShown(w->text, w->view, place.room, size), w->text + w->view);
        const int ty = w->y + (w->h - 3 - textHeight(size)) / 2 + textDrop(size) / 2;
        const uint32_t typed = !w->enabled ? conDimText : ink >= 0 ? (uint32_t)ink : conOrange;
        drawText(place.x, ty, shown, typed, size);
        // the caret: a block where the next letter goes, a line between two
        if (focused && (ui.ticks / 40) % 2 == 0)
        {
            const int high = textHeight(size) - textDrop(size);
            if (w->text[w->caret] == 0)
                g_ui->fill(place.x + textWidth(shown, size) + (shown[0] != 0 ? size : 0), ty, 3 * size, high, typed);
            else
                thinCaret(place.x + fieldCaretX(w->text, w->view, w->caret, size), ty, high, size, typed);
        }
        consoleTyped = false;
        break;
    }
    case uiMenuKind:
    {
        // a tab in the frame's top bar
        uint32_t face = back >= 0 ? (uint32_t)back : conLavender;
        if (pressed)
            face = conOrange;
        else if (focused)
            face = conCream;
        g_ui->fill(w->x - 3, w->y, w->w + 6, w->h, 0x000000);
        g_ui->fill(w->x, w->y, w->w, w->h, face);
        const int size = fitSize(w->text, w->w - 6, w->h - 2, 2);
        drawCaps(w->x + (w->w - textWidth(w->text, size)) / 2, w->y + (w->h - textHeight(size)) / 2 + 1, w->text,
                 !w->enabled ? conDimText : 0x000000, size);
        break;
    }
    case uiDropdownKind:
    {
        // the option chosen on a flat field, and a small square button
        g_ui->fill(w->x, w->y, w->w, w->h, 0x000000);
        uint32_t face = !w->enabled ? conGrey : back >= 0 ? (uint32_t)back : conPeach;
        if (focused)
            face = conCream;
        const int button = w->h - 4;
        g_ui->fill(w->x, w->y + 2, w->w - button - 4, w->h - 4, face);
        roundRect(w->x + w->w - button, w->y + 2, button, w->h - 4, 4, pressed ? conOrange : face);
        char chosen[SCRIPT_UI_TEXT];
        optionAt(w->text, w->value, chosen, sizeof(chosen));
        int size = 2;
        while (size > 1 && textHeight(size) > w->h - 8)
            size--;
        while (chosen[0] != 0 && textWidth(chosen, size) > w->w - button - 16)
            chosen[strlen(chosen) - 1] = 0;
        const uint32_t color = !w->enabled ? conDimText : ink >= 0 ? (uint32_t)ink : 0x000000;
        drawCaps(w->x + 6, w->y + (w->h - textHeight(size)) / 2 + textDrop(size) / 2, chosen, color, size);
        downArrow(w->x + w->w - button / 2 - 1, w->y + w->h / 2, button / 4 > 3 ? button / 4 : 3, color);
        break;
    }
    case uiListKind:
        drawList(i);
        break;
    case uiImageKind:
        drawImage(w);
        break;
    case uiCanvasKind:
    {
        Canvas *c = canvasOf(w);
        frame(w->x, w->y, w->w, w->h, 2, 0x333333);
        if (c == NULL)
            break;
        showCanvas(w, c, 0, 0, c->w - 1, c->h - 1);
        c->x1 = -1;
        if (c->preview)
        {
            const Target screen = {c, true, w->x + 2, w->y + 2};
            drawShape(&screen, c->shape, c->px0, c->py0, c->px1, c->py1, c->previewColor, c->previewSize);
        }
        break;
    }
    default:
        break;
    }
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
    if (console())
    {
        drawConsoleWidget(i, pressed);
        return;
    }
    const bool focused = ui.focusShown && ui.focus == i;
    const uint32_t ink = w->textColor >= 0 ? (uint32_t)w->textColor : colText;
    switch (w->kind)
    {
    case uiButtonKind:
    case uiSideKind:
    {
        const uint32_t face = w->backColor >= 0 ? (uint32_t)w->backColor : colFace;
        drawButtonFace(w->x, w->y, w->w, w->h, w->icon ? "" : w->text, pressed, focused, w->enabled, face,
                       w->textColor, w->borderColor);
        if (w->icon)
            drawIcon(w->x, w->y, w->w, w->h, w->text,
                     !w->enabled ? colDim : w->textColor >= 0 ? (uint32_t)w->textColor
                                                           : face == colFace ? colText : readableOn(face),
                     pressed ? 1 : 0);
        break;
    }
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
        const uint32_t face = w->backColor >= 0 ? (uint32_t)w->backColor : colFace;
        g_ui->fill(w->x + at, w->y, knob, w->h, face);
        bevel(w->x + at, w->y, knob, w->h, face, !pressed);
        if (focused)
            dotted(w->x + at + 3, w->y + 3, knob - 6, w->h - 6, face == colFace ? colDark : readableOn(face));
        break;
    }
    case uiTextBoxKind:
    {
        // a white field one types in: what is around the caret if the text
        // is longer
        const uint32_t field = !w->enabled ? colBack : w->backColor >= 0 ? (uint32_t)w->backColor : colField;
        g_ui->fill(w->x, w->y, w->w, w->h, field);
        bevel(w->x, w->y, w->w, w->h, colField, false);
        const FieldPlace place = fieldPlace(w);
        const int size = place.size;
        w->view = (int16_t)fieldView(w->text, w->caret, w->view, place.room, size);
        char shown[SCRIPT_UI_TEXT];
        snprintf(shown, sizeof(shown), "%.*s", fieldShown(w->text, w->view, place.room, size), w->text + w->view);
        const int ty = w->y + (w->h - textHeight(size)) / 2 + size / 2;
        const uint32_t typed = w->textColor >= 0 ? ink : field == colField ? colText : readableOn(field);
        drawLabelText(place.x, ty, shown, typed, size, w->enabled);
        // the caret, blinking, where the next character goes
        if (focused && (ui.ticks / 40) % 2 == 0)
        {
            if (w->text[w->caret] == 0)
                g_ui->fill(place.x + textWidth(shown, size) + (shown[0] != 0 ? size : 0), ty - 1,
                           size > 1 ? caretWide : 1, textHeight(size), typed);
            else
                thinCaret(place.x + fieldCaretX(w->text, w->view, w->caret, size), ty - 1, textHeight(size), size,
                          typed);
        }
        break;
    }
    case uiMenuKind:
    {
        // a title in the bar: sunken while its menu is open
        g_ui->fill(w->x, w->y, w->w, w->h - 2, pressed ? colTitle : colBack);
        const int size = fieldSize(w->h);
        drawLabelText(w->x + 8, w->y + (w->h - 2 - textHeight(size)) / 2 + size / 2, w->text,
                      pressed ? colTitleText : colText, size, w->enabled || pressed);
        if (focused && !pressed)
            dotted(w->x + 2, w->y + 1, w->w - 4, w->h - 4, colDark);
        break;
    }
    case uiDropdownKind:
    {
        // the option chosen in a white field, and a button with an arrow
        const int button = w->h;
        const uint32_t field = !w->enabled ? colBack : w->backColor >= 0 ? (uint32_t)w->backColor : colField;
        g_ui->fill(w->x, w->y, w->w, w->h, field);
        bevel(w->x, w->y, w->w, w->h, colField, false);
        char chosen[SCRIPT_UI_TEXT];
        optionAt(w->text, w->value, chosen, sizeof(chosen));
        const int size = fieldSize(w->h);
        while (size > 0 && chosen[0] != 0 && textWidth(chosen, size) > w->w - button - 10)
            chosen[strlen(chosen) - 1] = 0;
        drawLabelText(w->x + 6, w->y + (w->h - textHeight(size)) / 2 + size / 2, chosen,
                      w->textColor >= 0 ? ink : field == colField ? colText : readableOn(field), size, w->enabled);
        g_ui->fill(w->x + w->w - button + 1, w->y + 2, button - 3, w->h - 4, colFace);
        bevel(w->x + w->w - button + 1, w->y + 2, button - 3, w->h - 4, colFace, !pressed);
        downArrow(w->x + w->w - button / 2 - 1 + (pressed ? 1 : 0), w->y + w->h / 2 + (pressed ? 1 : 0),
                  button / 5 > 2 ? button / 5 : 3, w->enabled ? colDark : colDim);
        if (focused)
            dotted(w->x + 3, w->y + 3, w->w - button - 4, w->h - 6, colDark);
        break;
    }
    case uiListKind:
        drawList(i);
        break;
    case uiImageKind:
        drawImage(w);
        break;
    case uiCanvasKind:
    {
        Canvas *c = canvasOf(w);
        bevel(w->x, w->y, w->w, w->h, colField, false);
        if (c == NULL)
            break;
        showCanvas(w, c, 0, 0, c->w - 1, c->h - 1);
        c->x1 = -1;
        if (c->preview)
        {
            const Target screen = {c, true, w->x + 2, w->y + 2};
            drawShape(&screen, c->shape, c->px0, c->py0, c->px1, c->py1, c->previewColor, c->previewSize);
        }
        break;
    }
    default:
        break;
    }
}

// the window: its face and its title bar
// The console's frame: a side bar on the left, joined by rounded elbows to
// a top bar and a bottom bar, both in segments; the title at the top bar's
// end; blocks down the side bar with codes, or the uiSideButton()s; and a
// black panel with rounded corners where the widgets are.

// the side bar's blocks between the two elbows: their top and height
static int sideBlocks(int *tops, int *heights, const uint32_t **colours)
{
    static const uint32_t deco[3] = {conPeach, conLavender, conTan};
    static const int shares[3] = {33, 22, 45};
    const int H = g_ui->height();
    const int top = ui.topH * 3 + 8, bottom = H - ui.botH * 3 - 4;
    const int buttons = ui.sideCount < 4 ? ui.sideCount : 4;
    const int decoCount = buttons > 0 ? 2 : 3;
    const int n = decoCount + buttons;
    const int room = bottom - top - (n - 1) * 4;
    int y = top;
    for (int k = 0; k < n; k++)
    {
        int h;
        if (buttons == 0)
            h = room * shares[k] / 100;
        else if (k < decoCount)
            h = room * (k == 0 ? 22 : 16) / 100;
        else
            h = (room - room * 38 / 100) / buttons;
        if (k == n - 1)
            h = bottom - y;
        tops[k] = y;
        heights[k] = h;
        y += h + 4;
    }
    *colours = deco;
    return decoCount;
}

static void drawSoundLabel();

static void drawConsoleFrame()
{
    const int W = g_ui->width(), H = g_ui->height();
    const int S = ui.sideW, T = ui.topH, B = ui.botH, R = ui.panelR;
    g_ui->fill(0, 0, W, H, 0x000000);
    char code[16];

    // the top elbow: the side bar's top joined to the top bar
    const int elbowTop = T * 3 + 4;
    const int seg1 = S + W / 8;
    g_ui->fill(0, 0, seg1, T, conOrange);
    g_ui->fill(0, 0, S, elbowTop, conOrange);
    const int outer = S * 2 / 3 < elbowTop ? S * 2 / 3 : elbowTop;
    for (int j = 0; j < outer; j++)
        g_ui->fill(0, j, cornerInset(outer, j), 1, 0x000000);
    drawSoundLabel();
    // the top bar: segments, then the title, then a rounded cap
    const char *title = ui.title;
    // as tall as the bar (its letters' 7 rows)
    int titleSize = 4;
    while (titleSize > 1 && textHeight(titleSize) - textDrop(titleSize) > T - 2)
        titleSize--;
    const int titleW = title[0] != 0 ? textWidth(title, titleSize) : 0;
    const int titleX = W - 22 - 14 - titleW;
    int seg2 = W * 48 / 100;
    if (seg2 > titleX - 40)
        seg2 = titleX - 40;
    if (seg2 > seg1 + 8)
        g_ui->fill(seg1 + 4, 0, seg2 - seg1 - 4, T, conOrange);
    if (titleX - 8 > seg2 + 4)
        g_ui->fill(seg2 + 4, 0, titleX - 8 - seg2 - 4, T, conLavender);
    roundRect(W - 22, 0, 22, T, T / 2, conOrange, 2 | 8);

    // the bottom elbow and bar
    const int elbowBottom = B * 3 + 4;
    const int bseg1 = S + W / 5;
    g_ui->fill(0, H - B, bseg1, B, conLavender);
    g_ui->fill(0, H - elbowBottom, S, elbowBottom, conLavender);
    const int outerB = S * 2 / 3 < elbowBottom ? S * 2 / 3 : elbowBottom;
    for (int j = 0; j < outerB; j++)
        g_ui->fill(0, H - 1 - j, cornerInset(outerB, j), 1, 0x000000);
    const int bseg2 = W * 82 / 100;
    g_ui->fill(bseg1 + 4, H - B, bseg2 - bseg1 - 4, B, conPeach);
    g_ui->fill(bseg2 + 4, H - B, W - 22 - 4 - bseg2 - 4, B, conOrange);
    roundRect(W - 22, H - B, 22, B, B / 2, conLavender, 2 | 8);

    // the side bar's blocks: codes, or the side buttons drawn over them
    int tops[8], heights[8];
    const uint32_t *colours;
    const int deco = sideBlocks(tops, heights, &colours);
    for (int k = 0; k < deco; k++)
    {
        g_ui->fill(0, tops[k], S, heights[k], colours[k]);
        frameCode(k + 1, code, sizeof(code));
        if (heights[k] > textHeight(1) + 4)
            drawText(S - textWidth(code, 1) - 4, tops[k] + heights[k] - textHeight(1) - 2, code, 0x000000, 1);
    }

    // the panel: black, its left corners rounded into the elbows
    g_ui->fill(S, T, R, R, conOrange);
    g_ui->fill(S, H - B - R, R, R, conLavender);
    roundRect(S, T, W - S, H - T - B, R, 0x000000, 1 | 4);
    // the title, last: in the top bar's gap
    if (title[0] != 0)
        drawCaps(titleX, (T - (textHeight(titleSize) - textDrop(titleSize))) / 2, title, conOrange, titleSize);
}

static void drawWindow()
{
    if (console())
    {
        drawConsoleFrame();
        for (int i = 0; i < ui.count; i++)
            ui.widgets[i].dirty = true;
        ui.drawn = true;
        return;
    }
    g_ui->fill(0, 0, g_ui->width(), g_ui->height(), colBack);
    if (ui.title[0] != 0)
    {
        // the title bar ends where the menu bar starts
        g_ui->fill(0, 0, g_ui->width(), ui.barTop - 2, colTitle);
        // bold: written twice, a dot apart
        const int ts = compact() ? 1 : 2;
        drawText(8, (ui.barTop - 2 - textHeight(ts)) / 2, ui.title, colTitleText, ts);
        drawText(9, (ui.barTop - 2 - textHeight(ts)) / 2, ui.title, colTitleText, ts);
        g_ui->fill(0, ui.barTop - 2, g_ui->width(), 1, colWhite);
        g_ui->fill(0, ui.barTop - 1, g_ui->width(), 1, colShadow);
    }
    if (ui.barHeight > 0)
    {
        // the menu bar: a line of light and shadow under it
        g_ui->fill(0, ui.barTop + ui.barHeight - 2, g_ui->width(), 1, colShadow);
        g_ui->fill(0, ui.barTop + ui.barHeight - 1, g_ui->width(), 1, colWhite);
    }
    for (int i = 0; i < ui.count; i++)
        ui.widgets[i].dirty = true;
    ui.drawn = true;
}

static void drawDirty()
{
    // the hidden ones erased first, then the visible ones drawn: a widget
    // hidden after another was created at its place (a page of widgets
    // hidden where another is shown) does not wipe it out
    for (int i = 0; i < ui.count; i++)
    {
        Widget *w = &ui.widgets[i];
        if (!w->dirty || w->visible || w->kind == uiMenuItemKind)
            continue;
        drawWidget(i, false);
        for (int k = 0; k < ui.count; k++)
        {
            Widget *o = &ui.widgets[k];
            if (k != i && o->visible && o->x < w->x + w->w && w->x < o->x + o->w && o->y < w->y + w->h &&
                w->y < o->y + o->h)
                o->dirty = true;
        }
    }
    for (int i = 0; i < ui.count; i++)
    {
        Widget *w = &ui.widgets[i];
        if (w->kind == uiMenuItemKind)
        {
            w->dirty = false;
            continue;
        }
        Canvas *c = canvasOf(w);
        // a shape being placed, or just placed: the whole picture again
        if (c != NULL && c->previewChanged)
        {
            c->previewChanged = false;
            w->dirty = w->visible;
        }
        if (w->dirty)
            drawWidget(i, ui.captured == i && ui.wasDown && w->kind != uiCanvasKind &&
                              inside(w, ui.lastX, ui.lastY));
        else if (c != NULL && c->x1 >= c->x0 && w->visible)
        {
            // only what was drawn since
            showCanvas(w, c, c->x0, c->y0, c->x1, c->y1);
            c->x1 = -1;
            ui.drawn = true;
        }
    }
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
    if (w->function == NULL)
        return;
    int32_t arg = i;
    // false when the script was stopped or failed in it: reported already
    (void)callResolvedScriptFunction(ui.ex, w->function, &arg, 1, NULL);
}

static void setFocus(int i);

// The host's sound when something is pressed (the port's feedback()), on
// or off: uiSound(), and in the console look a touch on the frame's top
// left block, which says which.
static bool soundOn = true;

// something was pressed: the host's sound, if it has one and it is on
static void feedback()
{
    if (g_ui->feedback != NULL && soundOn)
        g_ui->feedback(ui.theme);
}

// The console frame's top left block, under its corner: SOUND ON or SOUND
// OFF for a host with a sound, a code as the other blocks otherwise.
static void drawSoundLabel()
{
    const int S = ui.sideW, elbowTop = ui.topH * 3 + 4;
    char code[16];
    if (g_ui->feedback != NULL)
    {
        // the longest that fits the side bar (a narrow screen's is ~57 px)
        static const char *const words[3][2] = {{"SOUND OFF", "SOUND ON"}, {"SND OFF", "SND ON"}, {"OFF", "ON"}};
        int k = 0;
        while (k < 2 && textWidth(words[k][0], 1) > S - 8)
            k++;
        snprintf(code, sizeof(code), "%s", words[k][soundOn ? 1 : 0]);
    }
    else
        frameCode(0, code, sizeof(code));
    const int th = textHeight(1);
    // (over the label before: the widest of the two)
    g_ui->fill(4, elbowTop - th - 3, S - 4, th + 2, conOrange);
    drawText(S - textWidth(code, 1) - 4, elbowTop - th - 2, code, 0x000000, 1);
    ui.drawn = true;
}

// A window over the application (a message, a line asked for): its face
// and its title. Classic: grey, raised, a navy title bar. Console: black, a
// lavender rounded border, an orange bar with the title in capitals.
static void dialogFrame(int bx, int by, int boxW, int boxH, int titleH, const char *title, int size)
{
    if (console())
    {
        // a bracket: a blue bar down the left joined by rounded corners to
        // a top bar (the title at its end) and a bottom bar
        const int L = 12, T = 8;
        g_ui->fill(bx, by, boxW, boxH, 0x000000);
        // the title is taller than the bar: the bracket starts lower, so
        // that it stays inside the window
        const int over = (textHeight(size) - textDrop(size) - T) / 2 > 0 ? (textHeight(size) - textDrop(size) - T) / 2 + 1 : 0;
        by += over;
        boxH -= over;
        roundRect(bx, by, L * 2, boxH, L, conBlue, 1 | 4);
        g_ui->fill(bx + L, by + T, L, boxH - 2 * T, 0x000000);
        g_ui->fill(bx, by + boxH / 3, L, boxH / 3, conLavender);
        g_ui->fill(bx + L, by, boxW * 3 / 10, T, conBlue);
        const int tw = textWidth(title, size);
        const int titleX = bx + boxW - 18 - 6 - tw;
        if (titleX - 6 > bx + L + boxW * 3 / 10 + 4)
            g_ui->fill(bx + L + boxW * 3 / 10 + 4, by, titleX - 6 - (bx + L + boxW * 3 / 10 + 4), T, conLavender);
        drawCaps(titleX, by + T / 2 - (textHeight(size) - textDrop(size)) / 2, title, conBlue, size);
        roundRect(bx + boxW - 14, by, 14, T, T / 2, conBlue, 2 | 8);
        g_ui->fill(bx + L, by + boxH - T, boxW * 3 / 10, T, conBlue);
        g_ui->fill(bx + L + boxW * 3 / 10 + 4, by + boxH - T, boxW - L - boxW * 3 / 10 - 4 - 18, T, conLavender);
        roundRect(bx + boxW - 14, by + boxH - T, 14, T, T / 2, conLavender, 2 | 8);
        // the inner corners, rounded
        g_ui->fill(bx + L, by + T, 6, 6, conBlue);
        roundRect(bx + L, by + T, 12, 12, 6, 0x000000, 1);
        g_ui->fill(bx + L, by + boxH - T - 6, 6, 6, conBlue);
        roundRect(bx + L, by + boxH - T - 12, 12, 12, 6, 0x000000, 4);
        return;
    }
    g_ui->fill(bx, by, boxW, boxH, colBack);
    bevel(bx, by, boxW, boxH, colBack, true);
    g_ui->fill(bx + 3, by + 3, boxW - 6, titleH, colTitle);
    drawText(bx + 8, by + 7, title, colTitleText, size);
    drawText(bx + 9, by + 7, title, colTitleText, size);
}

// a dialog's button in the console look: the one the keyboard is on
// orange (cream when it is the only one), the others cream
static void dialogButton(int x, int y, int w, int h, const char *text, bool pressed, bool focused, int count)
{
    if (console())
        consoleButton(x, y, w, h, text, pressed, false, true,
                      focused && count > 1 ? conOrange : conCream, -1, SCRIPT_UI_ALIGN_CENTRE, 2);
    else
        drawButtonFace(x, y, w, h, text, pressed, focused, true, colFace, -1, -1);
}

// a window's text
static void dialogText(int x, int y, const char *s, int size)
{
    if (console())
        drawCaps(x, y, s, conText, size);
    else
        drawText(x, y, s, colText, size);
}

// ---- a list that opens over the application: a menu's, a dropdown's ----

const int popupCancelled = -1, popupLeft = -2, popupRight = -3;
// how the left and right arrows are taken: not at all (the right one
// chooses a line that opens a list of its own), as a menu bar's (the menu
// beside it), as a second list's (the left one closes it)
const int popupPlain = 0, popupBar = 1, popupSecond = 2;

// where the last list was drawn, for the one that opens beside it
static struct
{
    int x, y, w, h, lineH, count;
} popupBox;

// the lines of the list uiPopup() opened last, and where it was: the list
// that opens beside one of them (uiPopupBeside()) draws it again
static char popupLabels[12][SCRIPT_UI_TEXT];
static int popupCount = 0;
static struct
{
    int x, y, w, h, lineH;
    bool shown; // still on the screen: a line that opens a list was chosen
} popupFirst;

// a line whose text ends with '>' opens a list of its own: the mark is
// drawn as an arrow at the line's right
static bool opensList(const char *label)
{
    const size_t n = strlen(label);
    return n > 0 && label[n - 1] == '>';
}

// its text without the mark and the blanks before it
static const char *popupLabel(const char *label, char *out, size_t size)
{
    if (!opensList(label))
        return label;
    snprintf(out, size, "%s", label);
    size_t n = strlen(out);
    while (n > 0 && (out[n - 1] == '>' || out[n - 1] == ' '))
        out[--n] = 0;
    return out;
}

static void drawPopup(int x, int y, int w, int h, int lineH, int size, char labels[][SCRIPT_UI_TEXT],
                      const bool *enabled, int count, int hot)
{
    char plain[SCRIPT_UI_TEXT];
    if (console())
    {
        // flat rows, peach, their text at their right; the line
        // chosen orange
        g_ui->fill(x, y, w, h, 0x000000);
        for (int i = 0; i < count; i++)
        {
            const bool on = i == hot && enabled[i];
            const char *text = popupLabel(labels[i], plain, sizeof(plain));
            const int arrow = opensList(labels[i]) ? 12 : 0;
            const int rowY = y + 2 + i * lineH;
            g_ui->fill(x + 2, rowY, w - 4, lineH - 2, on ? conOrange : conPeach);
            drawCaps(x + w - 8 - arrow - textWidth(text, size), rowY + (lineH - 2 - textHeight(size)) / 2 + 1, text,
                     !enabled[i] ? conDimText : 0x000000, size);
            for (int k = 0; k < 4 && arrow != 0; k++)
                g_ui->fill(x + w - 13 + k, rowY + (lineH - 2) / 2 - 3 + k, 1, 7 - 2 * k, 0x000000);
        }
    }
    else
    {
        g_ui->fill(x, y, w, h, colBack);
        bevel(x, y, w, h, colBack, true);
        for (int i = 0; i < count; i++)
        {
            const bool on = i == hot && enabled[i];
            const int rowY = y + 2 + i * lineH;
            if (on)
                g_ui->fill(x + 2, rowY, w - 4, lineH, colSelect);
            drawLabelText(x + 10, rowY + 4, popupLabel(labels[i], plain, sizeof(plain)), on ? colTitleText : colText,
                          size, enabled[i]);
            for (int k = 0; k < 4 && opensList(labels[i]); k++)
                g_ui->fill(x + w - 12 + k, rowY + lineH / 2 - 3 + k, 1, 7 - 2 * k, on ? colTitleText : colText);
        }
    }
}

// The list under (or over) the rectangle it opens from; beside it when the
// rectangle has no height (a second list, beside the first one's line).
// Waits for a line to be chosen: a touch, the up and down arrows then Enter
// or the space bar; Escape or a touch elsewhere closes it. `current` is the
// line the keyboard starts on. arrows: what the left and right ones do
// (popupPlain...).
static int popupList(int ax, int ay, int aw, int ah, char labels[][SCRIPT_UI_TEXT], const bool *enabled, int count,
                     int current, int arrows)
{
    if (count <= 0)
        return popupCancelled;
    const int W = g_ui->width(), H = g_ui->height();
    const int size = console() ? 1 : big(W) ? 2 : 1;
    const int lineH = textHeight(size) + (compact() ? 4 : console() ? 6 : 8);
    int w = ah > 0 ? aw : 0;
    char plain[SCRIPT_UI_TEXT];
    for (int i = 0; i < count; i++)
    {
        const int need = textWidth(popupLabel(labels[i], plain, sizeof(plain)), size) + 24 + (opensList(labels[i]) ? 12 : 0);
        if (need > w)
            w = need;
    }
    if (w > W)
        w = W;
    // as many lines as the screen has room for
    if (count * lineH + 4 > H)
        count = (H - 4) / lineH;
    const int h = count * lineH + 4;
    int x = ax + w > W ? W - w : ax;
    // (a second list that has no room at the first one's right: at its left)
    if (ah == 0 && ax + w > W && ax - aw - w + 4 >= 0)
        x = ax - aw - w + 4;
    if (x < 0)
        x = 0;
    int y = ay + ah;
    if (y + h > H)
        y = ah > 0 && ay - h >= 0 ? ay - h : H - h;
    popupBox.x = x;
    popupBox.y = y;
    popupBox.w = w;
    popupBox.h = h;
    popupBox.lineH = lineH;
    popupBox.count = count;

    int hot = current >= 0 && current < count ? current : 0;
    for (int n = 0; n < count && !enabled[hot]; n++)
        hot = (hot + 1) % count;
    int result = -4;
    bool wasDown = true; // the finger that opened it lifts first
    bool tracking = false, redraw = true;
    int lastX = -1, lastY = -1;
    while (result == -4)
    {
        if (redraw)
        {
            drawPopup(x, y, w, h, lineH, size, labels, enabled, count, hot);
            g_ui->present();
            redraw = false;
        }
        // where the finger is; once lifted, where it last was (a port may
        // give no position without a finger)
        int px = lastX, py = lastY;
        const int pointer = g_ui->pointer != NULL ? g_ui->pointer(&px, &py) : 0;
        const bool isDown = pointer > 0;
        if (isDown)
        {
            lastX = px;
            lastY = py;
        }
        const bool in = px >= x && px < x + w && py >= y + 2 && py < y + 2 + count * lineH;
        const int over = in ? (py - y - 2) / lineH : -1;
        if (isDown && !wasDown)
        {
            if (!in)
                result = popupCancelled; // a touch elsewhere
            tracking = in;
        }
        if (isDown && tracking && over >= 0 && over != hot && enabled[over])
        {
            hot = over;
            redraw = true;
        }
        if (!isDown && wasDown && tracking)
        {
            // lifted on a line
            if (pointer == 0 && over >= 0 && enabled[over])
                result = over;
            tracking = false;
        }
        wasDown = isDown;
        for (int n = 0; n < 8 && g_ui->key != NULL && result == -4; n++)
        {
            const int key = g_ui->key();
            if (key == 0)
                break;
            if (key == SCRIPT_UI_KEY_DOWN || key == SCRIPT_UI_KEY_UP)
            {
                const int step = key == SCRIPT_UI_KEY_DOWN ? 1 : count - 1;
                for (int k = 0; k < count; k++)
                {
                    hot = (hot + step) % count;
                    if (enabled[hot])
                        break;
                }
                redraw = true;
            }
            else if (key == SCRIPT_UI_KEY_ENTER || key == 13 || key == ' ')
                result = enabled[hot] ? hot : popupCancelled;
            else if (key == SCRIPT_UI_KEY_ESCAPE || key == SCRIPT_UI_KEY_TAB)
                result = popupCancelled;
            else if (arrows == popupBar && key == SCRIPT_UI_KEY_LEFT)
                result = popupLeft;
            else if (arrows == popupBar && key == SCRIPT_UI_KEY_RIGHT)
                result = popupRight;
            else if (arrows == popupSecond && key == SCRIPT_UI_KEY_LEFT)
                result = popupCancelled;
            else if (arrows == popupPlain && key == SCRIPT_UI_KEY_RIGHT && enabled[hot] && opensList(labels[hot]))
                result = hot;
        }
        if (result == -4)
            g_ui->wait(10);
    }
    ui.wasDown = false;
    ui.captured = -1;
    if (result >= 0)
        feedback(); // a line was chosen
    return result;
}

static void call(int i);

// A menu of the bar, open: its lines, the one chosen called. The left and
// right arrows go to the menu beside it.
static void openMenu(int menu)
{
    int item = -1;
    while (menu >= 0 && item < 0)
    {
        static char labels[12][SCRIPT_UI_TEXT];
        bool enabled[12];
        int items[12], count = 0;
        for (int i = 0; i < ui.count && count < 12; i++)
            if (ui.widgets[i].kind == uiMenuItemKind && ui.widgets[i].parent == menu && ui.widgets[i].visible)
            {
                snprintf(labels[count], sizeof(labels[count]), "%s", ui.widgets[i].text);
                enabled[count] = ui.widgets[i].enabled;
                items[count++] = i;
            }
        const Widget *m = &ui.widgets[menu];
        drawWidget(menu, true);
        const int chosen = popupList(m->x, m->y, m->w, m->h - 2, labels, enabled, count, 0, popupBar);
        drawWindow();
        if (chosen >= 0)
            item = items[chosen];
        else if (chosen == popupLeft || chosen == popupRight)
        {
            // the menu before or after it in the bar, around
            int next = menu;
            for (int n = 0; n < ui.count; n++)
            {
                next = (next + (chosen == popupRight ? 1 : ui.count - 1)) % ui.count;
                if (ui.widgets[next].kind == uiMenuKind && touchable(&ui.widgets[next]))
                    break;
            }
            menu = next;
            if (ui.focusShown)
                ui.focus = menu;
        }
        else
            menu = -1;
    }
    if (item >= 0)
    {
        // the application as it was, then the line's function
        for (int i = 0; i < ui.count; i++)
            if (ui.widgets[i].dirty && ui.widgets[i].kind != uiMenuItemKind)
                drawWidget(i, false);
        g_ui->present();
        ui.drawn = false;
        call(item);
    }
}

// a dropdown list, open: its options; true if another one was chosen
static bool openDropdown(int i)
{
    Widget *w = &ui.widgets[i];
    static char labels[12][SCRIPT_UI_TEXT];
    bool enabled[12];
    int count = optionCount(w->text);
    if (count > 12)
        count = 12;
    for (int n = 0; n < count; n++)
    {
        optionAt(w->text, n, labels[n], sizeof(labels[n]));
        enabled[n] = true;
    }
    drawWidget(i, true);
    const int chosen = popupList(w->x, w->y, w->w, w->h, labels, enabled, count, w->value, popupPlain);
    drawWindow();
    if (chosen < 0 || chosen == w->value)
        return false;
    w->value = chosen;
    return true;
}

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
    if (w->kind == uiMenuKind)
    {
        feedback();
        openMenu(i);
        return;
    }
    if (w->kind == uiDropdownKind)
    {
        feedback();
        if (!openDropdown(i))
            return;
    }
    else
        feedback();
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
    // a menu's line by its key, a menu, a list: nothing to show pressed
    if (ui.widgets[i].kind == uiMenuItemKind || ui.widgets[i].kind == uiMenuKind ||
        ui.widgets[i].kind == uiDropdownKind || ui.widgets[i].kind == uiListKind)
    {
        activate(i);
        return;
    }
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
        int caret = t->caret;
        if (fieldKey(t->text, sizeof(t->text), &caret, key))
        {
            t->caret = (int16_t)caret;
            t->dirty = true;
            ui.ticks = 0; // (the caret seen at once where it went)
            return -1;
        }
        if (key == SCRIPT_UI_KEY_ENTER || key == 13)
        {
            const int i = ui.focus;
            call(i);
            return i;
        }
    }
    // (Enter comes as 10 or as 13: a widget whose key it is takes both)
    const int asked = key == 13 ? SCRIPT_UI_KEY_ENTER : key;
    for (int i = 0; i < ui.count; i++)
        if (ui.widgets[i].key == asked && (focusable(&ui.widgets[i]) ||
                                         (ui.widgets[i].kind == uiMenuItemKind && ui.widgets[i].enabled)))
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
        if (ui.focusShown && f != NULL && f->kind == uiListKind)
        {
            // in a list: the line above or below, until its first or last
            ListLines *l = listOf(f);
            const int next = f->value + (key == SCRIPT_UI_KEY_DOWN ? 1 : -1);
            if (l != NULL && next >= 0 && next < l->count)
            {
                f->value = next;
                f->dirty = true;
                listScroll(f, l->top, next);
                break;
            }
        }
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
    const int pointer = g_ui->pointer != NULL ? g_ui->pointer(&x, &y) : 0;
    const bool down = pointer > 0;
    int pressed = -1;
    if (down)
    {
        if (!ui.wasDown)
        {
            // the finger comes down: on which widget
            ui.captured = -1;
            for (int i = ui.count - 1; i >= 0 && ui.captured < 0; i--)
                if (touchable(&ui.widgets[i]) && inside(&ui.widgets[i], x, y))
                    ui.captured = i;
            if (ui.captured >= 0)
            {
                Widget *c = &ui.widgets[ui.captured];
                c->dirty = true;
                ListLines *l = listOf(c);
                ui.dragged = false;
                const int bar = c->kind == uiListKind ? listBar(c) : 0;
                if (l != NULL && bar > 0 && x >= c->x + c->w - 2 - bar - 4)
                {
                    // on its scroll bar: a page up or down, above or below the
                    // thumb (the middle of the lines shown); no line chosen
                    const int rows = listRows(c);
                    const int middle = c->y + 2 + (c->h - 4) * (2 * l->top + rows) / (2 * l->count);
                    listScroll(c, l->top + (y < middle ? -rows : rows), -1);
                    ui.dragged = true;
                }
                ui.dragY = y;
                ui.dragTop = l != NULL ? l->top : 0;
            }
            else if (console() && g_ui->feedback != NULL && x < ui.sideW && y < ui.topH * 3 + 4)
            {
                // the frame's top left block: the sound on or off (heard
                // when it comes on)
                soundOn = !soundOn;
                drawSoundLabel();
                feedback();
            }
        }
        else if (ui.captured >= 0 &&
                 inside(&ui.widgets[ui.captured], x, y) != inside(&ui.widgets[ui.captured], ui.lastX, ui.lastY))
            ui.widgets[ui.captured].dirty = true; // slid off it, or back
        const bool moved = !ui.wasDown || x != ui.lastX || y != ui.lastY;
        ui.lastX = x;
        ui.lastY = y;
        ui.wasDown = true;
        if (ui.captured >= 0 && ui.widgets[ui.captured].kind == uiSliderKind)
            slideTo(ui.captured, x);
        if (ui.captured >= 0 && ui.widgets[ui.captured].kind == uiTextBoxKind && moved)
        {
            // in a text box: the caret where the finger is, and with it
            Widget *w = &ui.widgets[ui.captured];
            if (ui.focus != ui.captured || !ui.focusShown)
                setFocus(ui.captured);
            const FieldPlace place = fieldPlace(w);
            consoleTyped = console();
            w->caret = (int16_t)fieldCaretAt(w->text, w->view, place.room, place.size, x - place.x);
            consoleTyped = false;
            w->dirty = true;
            ui.ticks = 0;
        }
        if (ui.captured >= 0 && ui.widgets[ui.captured].kind == uiListKind)
        {
            // a finger sliding up or down scrolls it, a line for a line
            Widget *w = &ui.widgets[ui.captured];
            const int rowH = listRowH(w);
            if (!ui.dragged && (y - ui.dragY > rowH / 2 || ui.dragY - y > rowH / 2))
                ui.dragged = true;
            if (ui.dragged)
                listScroll(w, ui.dragTop - (y - ui.dragY) / rowH, -1);
        }
        if (ui.captured >= 0 && ui.widgets[ui.captured].kind == uiCanvasKind && moved)
        {
            // on a picture: its function, with where the finger is in it
            ui.widgets[ui.captured].dirty = false;
            ui.pointerX = x - ui.widgets[ui.captured].x - 2;
            ui.pointerY = y - ui.widgets[ui.captured].y - 2;
            ui.pointerDown = 1;
            call(ui.captured);
        }
    }
    else if (ui.wasDown)
    {
        ui.wasDown = false;
        const int i = ui.captured;
        ui.captured = -1;
        if (i >= 0 && ui.widgets[i].kind == uiCanvasKind)
        {
            if (pointer == 0)
            {
                ui.pointerX = x - ui.widgets[i].x - 2;
                ui.pointerY = y - ui.widgets[i].y - 2;
                pressed = i;
            }
            else if (Canvas *c = canvasOf(&ui.widgets[i]); c != NULL && c->preview)
            {
                c->preview = false;
                c->previewChanged = true;
            }
            ui.pointerDown = pointer;
            call(i);
        }
        else if (i >= 0 && ui.widgets[i].kind == uiListKind)
        {
            // lifted where it came down: that line chosen, the function called
            Widget *w = &ui.widgets[i];
            ListLines *l = listOf(w);
            w->dirty = true;
            const int row = (ui.lastY - w->y - 2) / listRowH(w);
            if (pointer == 0 && !ui.dragged && l != NULL && inside(w, ui.lastX, ui.lastY) && row >= 0 &&
                row < listRows(w) &&
                l->top + row < l->count)
            {
                w->value = l->top + row;
                activate(i);
                pressed = i;
            }
        }
        else if (i >= 0)
        {
            ui.widgets[i].dirty = true;
            if (pointer == 0 && ui.widgets[i].kind != uiSliderKind && inside(&ui.widgets[i], x, y))
            {
                activate(i);
                pressed = i;
            }
        }
    }
    return pressed;
}

// ---- the calls ----

// The memory of the application's images and canvases given back (they are
// as large as their widgets: an image the size of the screen is 768 KB at
// 800 x 480). For the host, once the script has ended; the next uiBegin()
// does it too.
void scriptUiRelease()
{
    for (int i = 0; i < ui.canvasCount; i++)
        free(ui.canvases[i].pixels);
    for (int i = 0; i < ui.pictureCount; i++)
        free(ui.pictures[i].pixels);
    ui = Ui();
}

void scriptUiBegin(const char *title, uint32_t handle)
{
    appKeys = false;
    popupFirst.shown = false;
    popupCount = 0;
    if (g_ui == NULL)
    {
        printf("uiBegin: no screen for applications on this platform\r\n");
        return;
    }
    if (g_ui->begin != NULL)
        g_ui->begin();
    // the pictures of the application before
    for (int i = 0; i < ui.canvasCount; i++)
        free(ui.canvases[i].pixels);
    for (int i = 0; i < ui.pictureCount; i++)
        free(ui.pictures[i].pixels);
    ui = Ui();
    ui.begun = true;
    ui.ex = (executable *)(uintptr_t)handle;
    ui.theme = nextTheme;
    colBack = console() ? 0x000000 : 0xC0C0C0;
    const int W = g_ui->width(), H = g_ui->height();
    if (title != NULL && title[0] != 0)
    {
        snprintf(ui.title, sizeof(ui.title), "%s", title);
        ui.top = compact() ? textHeight(1) + 6 : textHeight(2) + 10;
    }
    ui.barTop = ui.top;
    ui.contentRight = W;
    ui.contentBottom = H;
    if (console())
    {
        // the frame: a side bar, a top bar and a bottom bar; the widgets'
        // x counts from the panel's padding, right of the side bar
        ui.sideW = W * 18 / 100;
        ui.sideW = ui.sideW < 56 ? 56 : ui.sideW > 160 ? 160 : ui.sideW;
        ui.topH = H / 16 < 14 ? 14 : H / 16;
        ui.botH = H / 22 < 10 ? 10 : H / 22;
        ui.panelR = ui.topH + ui.topH / 2;
        ui.originX = ui.sideW + W / 16;
        ui.contentRight = W - W / 40;
        ui.contentBottom = H - ui.botH - 6;
        // menus: tabs in the top bar, after its first segment
        ui.barTop = 0;
        ui.barNext = W / 8 + 4 - (W / 16);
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
    n->x = (int16_t)(x + ui.originX);
    n->y = (int16_t)y;
    n->w = (int16_t)(w > 4 ? w : 4);
    n->h = (int16_t)(h > 4 ? h : 4);
    snprintf(n->text, sizeof(n->text), "%s", text != NULL ? text : "");
    n->caret = (int16_t)strlen(n->text); // (a text box: after its text)
    n->dirty = true;
    return ui.count++;
}

int scriptUiButton(int x, int y, int w, int h, const char *text)
{
    return addWidget("uiButton", uiButtonKind, x, y, w, h, text);
}

// A button that shows an icon: back, forward, up, down, home, close, menu,
// keyboard, reload, search, ok, plus, minus (script_ui_icons.h). A button
// in all the rest: its function, its key, its colours; icon.text = "close";
// shows another one.
int scriptUiIcon(int x, int y, int w, int h, const char *name)
{
    const int id = addWidget("uiIcon", uiButtonKind, x, y, w, h, name);
    if (id >= 0)
        ui.widgets[id].icon = true;
    return id;
}

static int readOptions(const char *options, char labels[][SCRIPT_UI_TEXT], bool *enabled)
{
    int count = optionCount(options);
    if (count > 12)
        count = 12;
    for (int n = 0; n < count; n++)
    {
        optionAt(options, n, labels[n], SCRIPT_UI_TEXT);
        enabled[n] = true;
    }
    return count;
}

// the window as it was before a list, at once
static void popupGone()
{
    popupFirst.shown = false;
    ui.wasDown = false;
    ui.captured = -1;
    drawWindow();
    drawDirty();
}

// A list that opens under a widget (a button's menu): the options of
// "Small|Normal|Large" (12 at most), `current` shown as the one in use (-1:
// none). The number of the one chosen, from 0; -1 when it is closed without
// a choice (Escape, a touch elsewhere). An option whose text ends with '>'
// ("Size >") has a list of its own, an arrow drawn at its right: chosen
// (the right arrow chooses it too), the list stays on the screen for
// uiPopupBeside() to open the second one.
int scriptUiPopup(int id, const char *options, int current)
{
    if (!ready("uiPopup"))
        return -1;
    Widget *w = widgetOf(id);
    if (w == NULL || options == NULL)
        return -1;
    if (popupFirst.shown)
        popupGone();
    bool enabled[12];
    popupCount = readOptions(options, popupLabels, enabled);
    const int chosen = popupList(w->x, w->y, w->w, w->h, popupLabels, enabled, popupCount, current, popupPlain);
    popupFirst.x = popupBox.x;
    popupFirst.y = popupBox.y;
    popupFirst.w = popupBox.w;
    popupFirst.h = popupBox.h;
    popupFirst.lineH = popupBox.lineH;
    if (chosen >= 0 && chosen < popupBox.count && opensList(popupLabels[chosen]))
    {
        // left as it is, its line chosen; whatever comes next (uiUpdate()
        // if no list does) draws the window again
        popupCount = popupBox.count;
        popupFirst.shown = true;
        ui.wasDown = false;
        ui.captured = -1;
        return chosen;
    }
    // the window as it was, at once: another list may open right after
    popupGone();
    return chosen >= 0 ? chosen : -1;
}

// A second list, beside the line `line` of the one uiPopup() just gave
// (which stays on the screen behind it, that line chosen): a menu's own
// list. The number of the option chosen; -1 when it is closed without a
// choice (Escape, the left arrow, a touch elsewhere): uiPopup() again shows
// the first list.
int scriptUiPopupBeside(int line, const char *options, int current)
{
    if (!ready("uiPopupBeside"))
        return -1;
    if (options == NULL || popupCount <= 0 || line < 0 || line >= popupCount)
        return -1;
    static char labels[12][SCRIPT_UI_TEXT];
    bool enabled[12], all[12];
    for (int n = 0; n < 12; n++)
        all[n] = true;
    const int count = readOptions(options, labels, enabled);
    const int size = console() ? 1 : big(g_ui->width()) ? 2 : 1;
    if (!popupFirst.shown)
        drawPopup(popupFirst.x, popupFirst.y, popupFirst.w, popupFirst.h, popupFirst.lineH, size, popupLabels, all,
                  popupCount, line);
    const int chosen = popupList(popupFirst.x + popupFirst.w - 2, popupFirst.y + line * popupFirst.lineH, popupFirst.w,
                                 0, labels, enabled, count, current, popupSecond);
    popupGone();
    return chosen >= 0 ? chosen : -1;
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

// a widget's text: what was typed in a text box, the option chosen in a
// dropdown list
const char *scriptUiText(int id)
{
    Widget *w = widgetOf(id);
    if (w == NULL)
        return "";
    if (w->kind == uiDropdownKind)
    {
        static char chosen[SCRIPT_UI_TEXT];
        optionAt(w->text, w->value, chosen, sizeof(chosen));
        return chosen;
    }
    if (w->kind == uiListKind)
    {
        ListLines *l = listOf(w);
        return l != NULL && w->value >= 0 && w->value < l->count ? l->lines[w->value] : "";
    }
    return w->text;
}

// ---- menus ----

// A menu in the bar under the title: its number, for uiMenuItem(). The
// bar appears with the first one.
int scriptUiMenu(const char *title)
{
    if (!ready("uiMenu"))
        return -1;
    if (console())
    {
        // a tab in the frame's top bar: the widgets do not move
        const int size = textHeight(2) <= ui.topH - 2 ? 2 : 1;
        const int w = textWidth(title != NULL ? title : "", size) + 16;
        const int id = addWidget("uiMenu", uiMenuKind, ui.barNext, 0, w, ui.topH, title);
        if (id >= 0)
            ui.barNext += w + 4;
        return id;
    }
    const int size = compact() ? 1 : 2;
    const int h = textHeight(size) + (compact() ? 6 : 10);
    const int w = textWidth(title != NULL ? title : "", size) + (compact() ? 12 : 16);
    const bool first = ui.barHeight == 0;
    // (addWidget() adds the frame's width: barNext counts from there too)
    const int id = addWidget("uiMenu", uiMenuKind, ui.barNext, ui.barTop, w, h, title);
    if (id < 0)
        return -1;
    ui.barNext += w + 4;
    if (first)
    {
        ui.barHeight = h;
        ui.top = ui.barTop + h;
        drawWindow();
    }
    return id;
}

// a line of a menu: a widget like the others (uiOnPress(), uiKey(), its
// text, enabled, visible), shown when the menu opens
int scriptUiMenuItem(int menu, const char *text)
{
    Widget *m = widgetOf(menu);
    if (m == NULL || m->kind != uiMenuKind)
    {
        printf("uiMenuItem: its first argument is a menu (uiMenu())\r\n");
        return -1;
    }
    const int id = addWidget("uiMenuItem", uiMenuItemKind, 0, 0, 4, 4, text);
    if (id >= 0)
    {
        ui.widgets[id].parent = (int16_t)menu;
        ui.widgets[id].dirty = false;
    }
    return id;
}

// ---- buttons in the frame's side bar ----

// Where the side buttons go: in the console look, the side bar's blocks
// above its bottom elbow; in the classic look, a row along the bottom of
// the window (uiHeight() is then above it).
static void placeSideButtons()
{
    int k = 0;
    if (console())
    {
        int tops[8], heights[8];
        const uint32_t *colours;
        const int deco = sideBlocks(tops, heights, &colours);
        for (int i = 0; i < ui.count; i++)
            if (ui.widgets[i].kind == uiSideKind)
            {
                Widget *w = &ui.widgets[i];
                const bool shown = k < 4;
                w->x = 0;
                w->w = (int16_t)ui.sideW;
                w->y = (int16_t)(shown ? tops[deco + k] : -100);
                w->h = (int16_t)(shown ? heights[deco + k] : 4);
                w->visible = shown;
                k++;
            }
        return;
    }
    const int H = g_ui->height(), W = g_ui->width();
    const int bw = compact() ? (W >= 640 ? 100 : 72) : W >= 640 ? 140 : 100, bh = compact() ? 20 : 34;
    ui.bottomReserve = ui.sideCount > 0 ? bh + (compact() ? 5 : 10) : 0;
    for (int i = 0; i < ui.count; i++)
        if (ui.widgets[i].kind == uiSideKind)
        {
            Widget *w = &ui.widgets[i];
            w->x = (int16_t)(6 + k * (bw + 6));
            w->y = (int16_t)(H - bh - (compact() ? 2 : 6));
            w->w = (int16_t)bw;
            w->h = (int16_t)bh;
            k++;
        }
}

// A button in the frame's side bar, the next one down (4 at most): in the
// console look a block of the bar with its label at its bottom right, in
// the classic look a button in a row at the bottom. Its number, as any
// widget's. Create them first: they take room the layout must leave.
int scriptUiSideButton(const char *text)
{
    if (!ready("uiSideButton"))
        return -1;
    const int id = addWidget("uiSideButton", uiSideKind, 0, 0, 10, 10, text);
    if (id < 0)
        return -1;
    ui.sideCount++;
    placeSideButtons();
    drawWindow();
    return id;
}

// ---- dropdown lists ----

// options: "Pen|Line|Rectangle" (up to 12). Its value is the number of the
// one chosen, from 0; its function is called when another one is.
int scriptUiDropdown(int x, int y, int w, int h, const char *options)
{
    return addWidget("uiDropdown", uiDropdownKind, x, y, w, h, options);
}

// ---- pictures ----

// A picture the script draws in, white at first. Its pixels are kept (2
// bytes each): -1 when there is no memory for them.
int scriptUiCanvas(int x, int y, int w, int h)
{
    if (!ready("uiCanvas"))
        return -1;
    if (ui.canvasCount >= canvasMax || w < 8 || h < 8)
    {
        printf("uiCanvas: %d pictures already, or too small\r\n", canvasMax);
        return -1;
    }
    Canvas *c = &ui.canvases[ui.canvasCount];
    *c = Canvas();
    c->w = w - 4;
    c->h = h - 4;
    c->pixels = (uint16_t *)malloc((size_t)c->w * c->h * sizeof(uint16_t));
    if (c->pixels == NULL)
    {
        printf("uiCanvas: no memory for %d x %d pixels\r\n", c->w, c->h);
        return -1;
    }
    memset(c->pixels, 0xFF, (size_t)c->w * c->h * sizeof(uint16_t));
    const int id = addWidget("uiCanvas", uiCanvasKind, x, y, w, h, "");
    if (id < 0)
    {
        free(c->pixels);
        c->pixels = NULL;
        return -1;
    }
    ui.widgets[id].value = ui.canvasCount++;
    return id;
}

// ---- images and lists ----

int scriptUiImage(int x, int y, int w, int h, const char *file)
{
    if (!ready("uiImage"))
        return -1;
    if (ui.pictureCount >= pictureMax || w < 4 || h < 4)
    {
        printf("uiImage: %d images already, or too small\r\n", pictureMax);
        return -1;
    }
    Picture *p = &ui.pictures[ui.pictureCount];
    *p = Picture();
    p->w = w;
    p->h = h;
    p->pixels = (uint16_t *)malloc((size_t)w * h * sizeof(uint16_t));
    if (p->pixels == NULL)
    {
        printf("uiImage: no memory for %d x %d pixels\r\n", w, h);
        return -1;
    }
    const int id = addWidget("uiImage", uiImageKind, x, y, w, h, file);
    if (id < 0)
    {
        free(p->pixels);
        p->pixels = NULL;
        return -1;
    }
    ui.widgets[id].value = ui.pictureCount++;
    loadPicture(&ui.widgets[id]);
    return id;
}

int scriptUiList(int x, int y, int w, int h)
{
    if (!ready("uiList"))
        return -1;
    if (ui.listCount >= listMax)
    {
        printf("uiList: %d lists already\r\n", listMax);
        return -1;
    }
    const int id = addWidget("uiList", uiListKind, x, y, w, h, "");
    if (id < 0)
        return -1;
    ListLines *l = &listStore[ui.listCount];
    l->count = 0;
    l->top = 0;
    ui.widgets[id].min = ui.listCount++;
    ui.widgets[id].value = -1;
    return id;
}

static ListLines *listFor(int id, Widget **w)
{
    *w = widgetOf(id);
    return *w != NULL ? listOf(*w) : NULL;
}

// a line at the end: its number, or -1 when the list is full
int scriptUiListAdd(int id, const char *text)
{
    Widget *w;
    ListLines *l = listFor(id, &w);
    if (l == NULL || l->count >= listLines)
        return -1;
    snprintf(l->lines[l->count], listText, "%s", text != NULL ? text : "");
    w->dirty = true;
    return l->count++;
}

void scriptUiListClear(int id)
{
    Widget *w;
    ListLines *l = listFor(id, &w);
    if (l == NULL)
        return;
    l->count = 0;
    l->top = 0;
    w->value = -1;
    w->dirty = true;
}

int scriptUiListCount(int id)
{
    Widget *w;
    ListLines *l = listFor(id, &w);
    return l != NULL ? l->count : 0;
}

static Canvas *canvasFor(int id)
{
    Widget *w = widgetOf(id);
    return w != NULL ? canvasOf(w) : NULL;
}

// the colour (0xRRGGBB) and the thickness the shapes are drawn with
void scriptUiPen(int color, int size)
{
    ui.pen = to565((uint32_t)color);
    ui.penSize = size < 1 ? 1 : size > 64 ? 64 : size;
}

// A shape between two corners of the picture, in its pixels:
// SCRIPT_UI_LINE (1), _RECTANGLE (2), _ELLIPSE (3), _FILLED_RECTANGLE (4),
// _FILLED_ELLIPSE (5).
void scriptUiDraw(int id, int shape, int x0, int y0, int x1, int y1)
{
    Canvas *c = canvasFor(id);
    if (c == NULL)
        return;
    if (c->preview)
    {
        c->preview = false;
        c->previewChanged = true;
    }
    const Target picture = {c, false, 0, 0};
    drawShape(&picture, shape, x0, y0, x1, y1, ui.pen, ui.penSize);
}

// The same shape shown over the picture, not in it: while it is being
// placed. The next uiPreview() replaces it; uiDraw() or uiPreview() with
// shape 0 removes it.
void scriptUiPreview(int id, int shape, int x0, int y0, int x1, int y1)
{
    Canvas *c = canvasFor(id);
    if (c == NULL)
        return;
    c->preview = shape != 0;
    c->previewChanged = true;
    c->shape = shape;
    c->px0 = x0;
    c->py0 = y0;
    c->px1 = x1;
    c->py1 = y1;
    c->previewColor = ui.pen;
    c->previewSize = ui.penSize;
}

// the whole picture one colour (0xRRGGBB)
void scriptUiCanvasClear(int id, int color)
{
    Canvas *c = canvasFor(id);
    if (c == NULL)
        return;
    c->preview = false;
    const Target picture = {c, false, 0, 0};
    put(&picture, 0, 0, c->w, c->h, to565((uint32_t)color));
}

// ---- text and pixels in a picture ----

// The 5x7 font's letters with an accent (Latin-1, 160 to 255): the letter
// each is drawn with, and its mark: 0 none, 1 grave, 2 acute, 3 circumflex,
// 4 tilde, 5 diaeresis, 6 ring, 7 cedilla. A small letter has two free rows
// above it for the mark; a capital has none and is drawn bare.
static const char latinBase[97] = " !cLoY|S\"ca<--R-"
                                  "o+23'uP.,1o>///?"
                                  "AAAAAAACEEEEIIII"
                                  "DNOOOOOxOUUUUYPB"
                                  "aaaaaaaceeeeiiii"
                                  "dnooooo/ouuuuypy";
static const char latinMark[97] = "0000000000000000"
                                  "0000000000000000"
                                  "0000000700000000"
                                  "0000000000000000"
                                  "1234560712351235"
                                  "0412345001235205";

// the five columns of a character (0 to 255, Latin-1), a bit a row from the top
static void glyphColumns(int code, uint8_t cols[5])
{
    int base = code >= 32 && code < 127 ? code : '?';
    int mark = 0;
    if (code >= 160 && code <= 255)
    {
        base = latinBase[code - 160];
        mark = latinMark[code - 160] - '0';
    }
    for (int i = 0; i < 5; i++)
        cols[i] = scriptUiFont[(base - 32) * 5 + i];
    if (code == 176 || code == 186) // the degree sign: a small ring at the top
    {
        static const uint8_t ring[5] = {0x00, 0x02, 0x05, 0x02, 0x00};
        memcpy(cols, ring, 5);
        return;
    }
    if (code == 183) // the middle dot
    {
        static const uint8_t dotGlyph[5] = {0x00, 0x00, 0x08, 0x00, 0x00};
        memcpy(cols, dotGlyph, 5);
        return;
    }
    if (mark == 7)
    {
        cols[2] |= 0x80; // under the letter
        return;
    }
    if (mark == 0 || base < 'a' || base > 'z')
        return;
    if (base == 'i')
        for (int i = 0; i < 5; i++)
            cols[i] &= (uint8_t)~0x03; // without its dot
    // (column, row) of each dot of the mark, rows 0 and 1
    static const uint8_t marks[6][5] = {
        {0x10, 0x21, 0xFF, 0xFF, 0xFF},       // grave
        {0x30, 0x21, 0xFF, 0xFF, 0xFF},       // acute
        {0x20, 0x11, 0x31, 0xFF, 0xFF},       // circumflex
        {0x11, 0x20, 0x31, 0x40, 0xFF},       // tilde
        {0x10, 0x30, 0xFF, 0xFF, 0xFF},       // diaeresis
        {0x20, 0x30, 0x21, 0x31, 0xFF},       // ring
    };
    for (int k = 0; k < 5 && marks[mark - 1][k] != 0xFF; k++)
        cols[marks[mark - 1][k] >> 4] |= (uint8_t)(1 << (marks[mark - 1][k] & 15));
}

// A line of text in the picture, its top left corner at (x, y), in the
// pen's colour; the pen's size is the text's (1: the 5x7 font as it is, a
// character every 6 pixels, 8 high). UTF-8: the letters with an accent of
// Latin-1 are drawn (small ones with their mark), any other character
// as ?. Where the text ends: the x of what would follow it.
int scriptUiDrawText(int id, int x, int y, const char *text)
{
    Canvas *c = canvasFor(id);
    if (c == NULL || text == NULL)
        return x;
    if (c->preview)
    {
        c->preview = false;
        c->previewChanged = true;
    }
    const Target picture = {c, false, 0, 0};
    const int size = ui.penSize > 8 ? 8 : ui.penSize;
    for (const uint8_t *s = (const uint8_t *)text; *s != 0; x += 6 * size)
    {
        int code = *s++;
        if (code >= 0xC0)
        {
            // a character of several bytes: Latin-1's are two (C2, C3)
            int value = code;
            int more = code >= 0xF0 ? 3 : code >= 0xE0 ? 2 : 1;
            bool whole = true;
            for (int k = 0; k < more; k++)
            {
                if ((*s & 0xC0) != 0x80)
                {
                    whole = false;
                    break;
                }
                value = k == 0 ? ((code & (more == 1 ? 0x1F : more == 2 ? 0x0F : 0x07)) << 6) | (*s & 0x3F)
                               : (value << 6) | (*s & 0x3F);
                s++;
            }
            // (a byte that starts no such character: Latin-1's own)
            code = !whole ? code : value <= 255 ? value : '?';
        }
        if (x + 6 * size <= 0 || x >= c->w || code == ' ')
            continue;
        uint8_t cols[5];
        glyphColumns(code, cols);
        for (int col = 0; col < 5; col++)
            for (int row = 0; row < 8; row++)
            {
                if ((cols[col] & (1 << row)) == 0)
                    continue;
                int end = row;
                while (end + 1 < 8 && (cols[col] & (1 << (end + 1))) != 0)
                    end++;
                put(&picture, x + col * size, y + row * size, size, (end - row + 1) * size, ui.pen);
                row = end;
            }
    }
    return x;
}

// A picture of w x h pixels (RGB565, rows one after the other: what
// loadPicture() gives) copied into the canvas's, its top left corner at
// (x, y); what falls outside is left out.
void scriptUiDrawPixels(int id, int x, int y, const uint16_t *pixels, int w, int h)
{
    Canvas *c = canvasFor(id);
    if (c == NULL || pixels == NULL || w <= 0 || h <= 0)
        return;
    if (c->preview)
    {
        c->preview = false;
        c->previewChanged = true;
    }
    int fromX = 0, fromY = 0, cw = w, ch = h;
    if (x < 0)
    {
        fromX = -x;
        cw += x;
        x = 0;
    }
    if (y < 0)
    {
        fromY = -y;
        ch += y;
        y = 0;
    }
    if (x + cw > c->w)
        cw = c->w - x;
    if (y + ch > c->h)
        ch = c->h - y;
    if (cw <= 0 || ch <= 0)
        return;
    for (int j = 0; j < ch; j++)
        memcpy(c->pixels + (size_t)(y + j) * c->w + x, pixels + (size_t)(fromY + j) * w + fromX,
               (size_t)cw * sizeof(uint16_t));
    if (c->x1 < c->x0)
    {
        c->x0 = x;
        c->y0 = y;
        c->x1 = x + cw - 1;
        c->y1 = y + ch - 1;
    }
    else
    {
        c->x0 = x < c->x0 ? x : c->x0;
        c->y0 = y < c->y0 ? y : c->y0;
        c->x1 = x + cw - 1 > c->x1 ? x + cw - 1 : c->x1;
        c->y1 = y + ch - 1 > c->y1 ? y + ch - 1 : c->y1;
    }
}

// where the finger is in the picture whose function is called, and
// whether it is still down (0: it was just lifted)
int scriptUiPointerX() { return ui.pointerX; }
int scriptUiPointerY() { return ui.pointerY; }
int scriptUiPointerDown() { return ui.pointerDown; }

// the file's name: ".lsp" added to a name without an extension
static void pictureName(const char *name, char *out, size_t size)
{
    snprintf(out, size, strchr(name, '.') != NULL ? "%s" : "%s.lsp", name);
}

// A picture in a file and back, through the port's saveFile() and
// loadFile(): "LSP1", its width and height, then runs of one colour (a
// count and an RGB565 colour, 16 bits each, low byte first). 0, or -1.
int scriptUiCanvasSave(int id, const char *given)
{
    Canvas *c = canvasFor(id);
    if (c == NULL || given == NULL || given[0] == 0 || g_ui->saveFile == NULL)
        return -1;
    char name[SCRIPT_UI_TEXT + 8];
    pictureName(given, name, sizeof(name));
    const size_t total = (size_t)c->w * c->h;
    size_t runs = 0;
    for (size_t i = 0; i < total;)
    {
        size_t n = 1;
        while (i + n < total && n < 65535 && c->pixels[i + n] == c->pixels[i])
            n++;
        runs++;
        i += n;
    }
    const size_t size = 8 + runs * 4;
    uint8_t *data = (uint8_t *)malloc(size);
    if (data == NULL)
        return -1;
    memcpy(data, "LSP1", 4);
    data[4] = (uint8_t)c->w;
    data[5] = (uint8_t)(c->w >> 8);
    data[6] = (uint8_t)c->h;
    data[7] = (uint8_t)(c->h >> 8);
    uint8_t *out = data + 8;
    for (size_t i = 0; i < total;)
    {
        size_t n = 1;
        while (i + n < total && n < 65535 && c->pixels[i + n] == c->pixels[i])
            n++;
        *out++ = (uint8_t)n;
        *out++ = (uint8_t)(n >> 8);
        *out++ = (uint8_t)c->pixels[i];
        *out++ = (uint8_t)(c->pixels[i] >> 8);
        i += n;
    }
    const int result = g_ui->saveFile(name, data, (int)size);
    free(data);
    return result == 0 ? 0 : -1;
}

int scriptUiCanvasLoad(int id, const char *given)
{
    Canvas *c = canvasFor(id);
    if (c == NULL || given == NULL || given[0] == 0 || g_ui->loadFile == NULL)
        return -1;
    char name[SCRIPT_UI_TEXT + 8];
    pictureName(given, name, sizeof(name));
    // room for a picture of this size at its worst, or what there is
    size_t max = 8 + (size_t)c->w * c->h * 4;
    uint8_t *data = (uint8_t *)malloc(max);
    while (data == NULL && max > 4096)
    {
        max /= 2;
        data = (uint8_t *)malloc(max);
    }
    if (data == NULL)
        return -1;
    const int size = g_ui->loadFile(name, data, (int)max);
    if (size < 8 || (size_t)size > max || memcmp(data, "LSP1", 4) != 0 || (size - 8) % 4 != 0)
    {
        free(data);
        return -1;
    }
    const int w = data[4] | data[5] << 8, h = data[6] | data[7] << 8;
    // Validate the entire run stream before changing the current picture.
    size_t remaining = (size_t)w * h;
    bool valid = remaining != 0;
    for (const uint8_t *run = data + 8; valid && run < data + size; run += 4)
    {
        const size_t count = run[0] | run[1] << 8;
        valid = count != 0 && count <= remaining;
        if (valid)
            remaining -= count;
    }
    if (!valid || remaining != 0)
    {
        free(data);
        return -1;
    }
    // its pixels in order, those that fall in this picture kept
    c->preview = false;
    const Target picture = {c, false, 0, 0};
    put(&picture, 0, 0, c->w, c->h, 0xFFFF);
    size_t at = 0;
    for (const uint8_t *run = data + 8; run < data + size; run += 4)
    {
        size_t n = run[0] | run[1] << 8;
        const uint16_t color = (uint16_t)(run[2] | run[3] << 8);
        for (; n > 0; n--, at++)
        {
            const int x = (int)(at % w), y = (int)(at / w);
            if (x < c->w && y < c->h)
                c->pixels[(size_t)y * c->w + x] = color;
        }
    }
    free(data);
    return 0;
}

// ---- a line of text asked for ----
//
// A window over the application with a text, a field to type in and the
// buttons OK and Cancel: Enter is OK, Escape Cancel. What was typed, or ""
// when cancelled. On a screen that is touched and 480 pixels wide or more,
// the window has keys to tap under the field (letters, digits, the signs
// of an address, Shift for one capital or sign, Space, Del), so that a
// board without a keyboard can answer.
static const char *const inputRows[2][4] = {
    {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm./:"},
    {"!@#$%^&*()", "QWERTYUIOP", "ASDFGHJKL_", "ZXCVBNM,?;"},
};
// the fifth row: Shift, two signs, Space, Del; how many keys' widths each takes
static const int inputWide[5] = {2, 1, 1, 4, 2};

const char *scriptUiInput(const char *title, const char *label, const char *initial)
{
    static char typed[256];
    typed[0] = 0;
    if (!ready("uiInput"))
        return typed;
    snprintf(typed, sizeof(typed), "%s", initial != NULL ? initial : "");
    int caretAt = (int)strlen(typed), view = 0;
    if (title == NULL)
        title = "";
    if (label == NULL)
        label = "";
    const int W = g_ui->width(), H = g_ui->height();
    const int size = console() ? (W >= 640 ? 2 : 1) : big(W) ? 2 : 1;
    const int buttonW = console() ? (W >= 640 ? 80 : 56) : big(W) ? 96 : 64;
    const int buttonH = console() ? (W >= 640 ? 30 : 22) : big(W) ? 36 : compact() ? 20 : 26, gap = 10;
    const int titleH = textHeight(size) + 8, fieldH = textHeight(size) + 12;
    // the keys to tap: ten a row, five rows
    const bool keys = g_ui->pointer != NULL && W >= 480 && H >= 300;
    int keyH = keys ? (compact() ? 26 : 34) : 0;
    int boxW = W >= 400 ? (compact() ? 280 : 360) : W - 8;
    if (keys)
        boxW = W >= 640 ? (compact() ? 440 : 560) : W - 8;
    if (boxW > W - 8)
        boxW = W - 8;
    const int plainH = 4 + titleH + 12 + textHeight(size) + 8 + fieldH + 14 + buttonH + 14;
    if (keys && plainH + 5 * keyH + 10 > H)
        keyH = (H - plainH - 10) / 5;
    const int keysH = keys ? 5 * keyH + 10 : 0;
    const int boxH = plainH + keysH;
    const int bx = (W - boxW) / 2, by = (H - boxH) / 2 > 0 ? (H - boxH) / 2 : 0;
    const int fieldY = by + 4 + titleH + 12 + textHeight(size) + 8;
    const int keysY = fieldY + fieldH + 10;
    const int buttonsY = fieldY + fieldH + 14 + keysH;
    const int buttonsX = bx + (boxW - (2 * buttonW + gap)) / 2;
    const int keyW = (boxW - 32) / 10, keysX = bx + (boxW - 10 * keyW) / 2;
    static const char *const labels[2] = {"OK", "Cancel"};
    const int in = console() ? 30 : 16; // the console's bracket on the left

    // the key at (x, y): 0 to 39 a character's, 40 to 44 the fifth row's; -1 none
    auto keyAt = [&](int x, int y) -> int
    {
        if (!keys || x < keysX || x >= keysX + 10 * keyW || y < keysY || y >= keysY + 5 * keyH)
            return -1;
        const int row = (y - keysY) / keyH, col = (x - keysX) / keyW;
        if (row < 4)
            return row * 10 + col;
        int at = 0;
        for (int k = 0; k < 5; k++)
        {
            at += inputWide[k];
            if (col < at)
                return 40 + k;
        }
        return -1;
    };
    bool shift = false;
    int keyDown = -1;
    auto drawKey = [&](int k)
    {
        char name[8];
        int x = keysX, w = keyW;
        const int y = keysY + (k < 40 ? k / 10 : 4) * keyH;
        if (k < 40)
        {
            x += (k % 10) * keyW;
            name[0] = inputRows[shift ? 1 : 0][k / 10][k % 10];
            name[1] = 0;
        }
        else
        {
            for (int n = 0; n < k - 40; n++)
                x += inputWide[n] * keyW;
            w = inputWide[k - 40] * keyW;
            static const char *const wide[2][5] = {{"Shift", "=", "&", "Space", "Del"}, {"Shift", "+", "'", "Space", "Del"}};
            snprintf(name, sizeof(name), "%s", wide[shift ? 1 : 0][k - 40]);
        }
        dialogButton(x + 1, y + 1, w - 2, keyH - 2, name, keyDown == k || (k == 40 && shift), false, 1);
    };
    const int typedX = console() ? bx + in + 10 : bx + 22; // where its text starts
    const int typedRoom = boxW - in - 16 - 12 - 4 * size;
    auto drawField = [&](bool caret)
    {
        const uint32_t typedColor = console() ? conOrange : colText;
        consoleTyped = true; // as typed
        view = fieldView(typed, caretAt, view, typedRoom, size);
        char shown[256];
        snprintf(shown, sizeof(shown), "%.*s", fieldShown(typed, view, typedRoom, size), typed + view);
        const bool atEnd = typed[caretAt] == 0;
        const int caretX = typedX + (atEnd ? textWidth(shown, size) + (shown[0] != 0 ? size : 0)
                                           : fieldCaretX(typed, view, caretAt, size));
        if (console())
        {
            // as a text box: an orange line under it, two upright bars
            const int fx = bx + in, fw = boxW - in - 16;
            g_ui->fill(fx, fieldY, fw, fieldH, 0x000000);
            roundRect(fx, fieldY, 4, fieldH, 2, conOrange);
            roundRect(fx + fw - 4, fieldY, 4, fieldH, 2, conOrange);
            g_ui->fill(fx, fieldY + fieldH - 3, fw, 3, conOrange);
            drawText(typedX, fieldY + 4, shown, typedColor, size);
            const int high = textHeight(size) - textDrop(size);
            if (caret && atEnd)
                g_ui->fill(caretX, fieldY + 4, 3 * size, high, typedColor);
            else if (caret)
                thinCaret(caretX, fieldY + 4, high, size, typedColor);
        }
        else
        {
            g_ui->fill(bx + 16, fieldY, boxW - 32, fieldH, colField);
            bevel(bx + 16, fieldY, boxW - 32, fieldH, colField, false);
            drawText(typedX, fieldY + 6, shown, typedColor, size);
            if (caret && atEnd)
                g_ui->fill(caretX, fieldY + 5, 2, textHeight(size), typedColor);
            else if (caret)
                thinCaret(caretX, fieldY + 5, textHeight(size), size, typedColor);
        }
        consoleTyped = false;
    };
    auto type = [&](int key) { (void)fieldKey(typed, sizeof(typed), &caretAt, key); };

    int result = -1, captured = -1, down = -1, ticks = 0;
    bool wasDown = true, redraw = true, fieldChanged = false;
    bool inField = false; // the finger came down in the line
    int fieldX = 0;       // and was there last
    while (result < 0)
    {
        if (redraw)
        {
            dialogFrame(bx, by, boxW, boxH, titleH, title, size);
            dialogText(bx + in, by + 4 + titleH + 12, label, size);
            drawField((ticks / 40) % 2 == 0);
            for (int k = 0; keys && k < 45; k++)
                drawKey(k);
            for (int i = 0; i < 2; i++)
                // (the console look shows OK as the one Enter presses)
                dialogButton(buttonsX + i * (buttonW + gap), buttonsY, buttonW, buttonH, labels[i], down == i,
                             console() && i == 0, 2);
            g_ui->present();
            redraw = fieldChanged = false;
        }
        else if (fieldChanged || ticks % 40 == 0)
        {
            if (fieldChanged)
                ticks = 0; // (the caret seen at once where it went)
            // what is typed and its caret, which blinks: the field alone
            drawField((ticks / 40) % 2 == 0);
            g_ui->present();
            fieldChanged = false;
        }
        ticks++;
        int x = -1, y = -1;
        const int pointer = g_ui->pointer != NULL ? g_ui->pointer(&x, &y) : 0;
        const bool isDown = pointer > 0;
        int over = -1;
        for (int i = 0; i < 2; i++)
            if (x >= buttonsX + i * (buttonW + gap) && x < buttonsX + i * (buttonW + gap) + buttonW &&
                y >= buttonsY && y < buttonsY + buttonH)
                over = i;
        if (isDown && !wasDown)
        {
            captured = over;
            inField = x >= bx + in && x < bx + boxW - 16 && y >= fieldY && y < fieldY + fieldH;
            fieldX = x - 1; // (not where it is: the caret goes there)
            // a key: typed as the finger comes down
            const int k = keyAt(x, y);
            if (k >= 0)
            {
                const bool wasShift = shift;
                if (k == 40)
                    shift = !shift;
                else
                {
                    if (k < 40)
                        type(inputRows[shift ? 1 : 0][k / 10][k % 10]);
                    else if (k == 41)
                        type(shift ? '+' : '=');
                    else if (k == 42)
                        type(shift ? '\'' : '&');
                    else if (k == 43)
                        type(' ');
                    else
                        type(8);
                    shift = false;
                }
                keyDown = k;
                if (shift != wasShift)
                    for (int n = 0; n < 45; n++)
                        drawKey(n);
                else
                    drawKey(k);
                fieldChanged = true;
            }
        }
        if (!isDown)
            inField = false;
        if (inField && x != fieldX)
        {
            // the caret where the finger is, and with it
            fieldX = x;
            consoleTyped = true;
            caretAt = fieldCaretAt(typed, view, typedRoom, size, x - typedX);
            consoleTyped = false;
            fieldChanged = true;
        }
        if (!isDown && keyDown >= 0)
        {
            const int k = keyDown;
            keyDown = -1;
            drawKey(k);
            fieldChanged = true;
        }
        const int shownDown = isDown && captured >= 0 && over == captured ? captured : -1;
        if (pointer == 0 && wasDown && captured >= 0 && over == captured)
            result = captured;
        if (!isDown)
            captured = -1;
        if (shownDown != down)
        {
            down = shownDown;
            redraw = true;
        }
        wasDown = isDown;
        for (int n = 0; n < 8 && g_ui->key != NULL && result < 0; n++)
        {
            const int key = g_ui->key();
            if (key == 0)
                break;
            if (key == SCRIPT_UI_KEY_ENTER || key == 13)
                result = 0;
            else if (key == SCRIPT_UI_KEY_ESCAPE)
                result = 1;
            else
                type(key);
            fieldChanged = true;
        }
        if (result < 0)
            g_ui->wait(10);
    }
    feedback();
    if (result != 0)
        typed[0] = 0;
    ui.wasDown = false;
    ui.captured = -1;
    drawWindow();
    return typed;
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
        w->function = findScriptFunction(ui.ex, function, "(num)");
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
    if (w == NULL || text == NULL || w->kind == uiListKind || strncmp(w->text, text, sizeof(w->text) - 1) == 0)
        return;
    snprintf(w->text, sizeof(w->text), "%s", text);
    w->caret = (int16_t)strlen(w->text);
    w->dirty = true;
    if (w->kind == uiImageKind)
        loadPicture(w); // its file: another picture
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
    else if (w->kind == uiDropdownKind)
        value = value < 0 || value >= optionCount(w->text) ? 0 : value;
    else if (w->kind == uiCanvasKind || w->kind == uiImageKind)
        return; // which picture it is: not the script's to change
    else if (w->kind == uiListKind)
    {
        ListLines *l = listOf(w);
        value = l == NULL || value < 0 || value >= l->count ? -1 : value;
        if (l != NULL && value >= 0)
            listScroll(w, l->top, value);
    }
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
        // the widgets it covered, or that cover the same place, are drawn
        // again: one page of widgets shown where another was hidden
        for (int i = 0; i < ui.count; i++)
        {
            Widget *o = &ui.widgets[i];
            if (i != id && o->visible && o->x < w->x + w->w && w->x < o->x + o->w && o->y < w->y + w->h &&
                w->y < o->y + o->h)
                o->dirty = true;
        }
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
    case SCRIPT_UI_ALIGN:
        w->align = (int8_t)(value >= SCRIPT_UI_ALIGN_AUTO && value <= SCRIPT_UI_ALIGN_RIGHT ? value : 0);
        break;
    case SCRIPT_UI_VALIGN:
        w->valign = (int8_t)(value >= SCRIPT_UI_VALIGN_AUTO && value <= SCRIPT_UI_VALIGN_BOTTOM ? value : 0);
        break;
    case SCRIPT_UI_X:
        w->x = (int16_t)(value + ui.originX);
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
    if (ui.captured == id && !touchable(w))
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
    case SCRIPT_UI_ALIGN:
        return w->align;
    case SCRIPT_UI_VALIGN:
        return w->valign;
    case SCRIPT_UI_X:
        return w->x - ui.originX;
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
    const int size = console() ? (W >= 640 ? 2 : 1) : big(W) ? 2 : 1;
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
    const int buttonW = console() ? (W >= 640 ? 80 : 56) : big(W) ? 96 : 64;
    const int buttonH = console() ? (W >= 640 ? 30 : 22) : big(W) ? 36 : compact() ? 20 : 26, gap = 10;
    const int titleH = textHeight(size) + 8, lineH = textHeight(size) + 4;
    int boxW = widest + (console() ? 60 : 40);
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
            dialogFrame(bx, by, boxW, boxH, titleH, title, size);
            for (int i = 0; i < lineCount; i++)
                dialogText(bx + (console() ? 30 : 20), by + 4 + titleH + 14 + i * lineH, lines[i], size);
            for (int i = 0; i < count; i++)
                dialogButton(buttonsX + i * (buttonW + gap), buttonsY, buttonW, buttonH, labels[i], down == i,
                             focus == i, count);
            g_ui->present();
            redraw = false;
        }
        int x = -1, y = -1;
        const int pointer = g_ui->pointer != NULL ? g_ui->pointer(&x, &y) : 0;
        const bool isDown = pointer > 0;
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
        if (pointer == 0 && wasDown && captured >= 0 && over == captured)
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
    feedback();
    ui.wasDown = false;
    ui.captured = -1;
    drawWindow();
    return result;
}

int scriptUiUpdate()
{
    if (!ready("uiUpdate"))
        return -1;
    // (a first list left on the screen, no second one opened: gone)
    if (popupFirst.shown)
        popupGone();
    // the caret of the text box the keyboard is in blinks
    ui.ticks++;
    if (ui.ticks % 40 == 0 && ui.focusShown && ui.focus >= 0 && ui.widgets[ui.focus].kind == uiTextBoxKind)
        ui.widgets[ui.focus].dirty = true;
    int pressed = handlePointer();
    // (uiKeys(0): the keyboard is the application's)
    for (int n = 0; n < 8 && g_ui->key != NULL && !appKeys; n++)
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

// uiKeys(0): uiUpdate() leaves the keyboard alone, for an application that
// reads its keys itself (the widgets' keys and the arrows no longer act;
// a window or a list that is open still reads them). uiKeys(1), and each
// uiBegin(): the widgets have it again.
void scriptUiKeys(int on) { appKeys = on == 0; }

// the sound when a widget is pressed (a host that has one): 1 on, 0 off
void scriptUiSound(int on)
{
    soundOn = on != 0;
    if (ui.begun && console() && g_ui != NULL)
        drawSoundLabel();
}

int scriptUiSoundOn() { return soundOn ? 1 : 0; }

// The scheme's colours, to where the drawing takes them. The classic look
// draws its greys as they are: its accent is its title bar and what is
// selected.
static void applyScheme()
{
    const uint32_t *classic = scheme[0], *con = scheme[1];
    colTitle = colSelect = classic[SCRIPT_UI_COLOR_ACCENT];
    conText = con[SCRIPT_UI_COLOR_TEXT];
    conPeach = con[SCRIPT_UI_COLOR_BUTTON];
    conOrange = con[SCRIPT_UI_COLOR_ACCENT];
    conLavender = con[SCRIPT_UI_COLOR_SECOND];
    conBlue = con[SCRIPT_UI_COLOR_THIRD];
    conRed = con[SCRIPT_UI_COLOR_ALERT];
    conTan = con[SCRIPT_UI_COLOR_QUIET];
    conCream = con[SCRIPT_UI_COLOR_HIGHLIGHT];
}

// the look of the applications started after it (uiBegin()), with its
// colour scheme's defaults
void scriptUiTheme(int theme)
{
    nextTheme = theme == SCRIPT_UI_THEME_CONSOLE || theme == SCRIPT_UI_THEME_COMPACT ? theme : SCRIPT_UI_THEME_CLASSIC;
    const int k = schemeOf(nextTheme);
    memcpy(scheme[k], schemeDefaults[k], sizeof(scheme[k]));
    applyScheme();
}

// A colour of the scheme of the look in use (the next uiBegin()'s before
// one): SCRIPT_UI_COLOR_ACCENT... 0xRRGGBB; -1 for a role there is not.
int scriptUiColor(int role)
{
    if (role < 0 || role >= SCRIPT_UI_COLORS)
        return -1;
    return (int)scheme[schemeOf(ui.begun ? ui.theme : nextTheme)][role];
}

// A colour of the scheme changed, for every widget that takes it from
// there; the application is drawn again. The background is the look's own.
void scriptUiSetColor(int role, int color)
{
    if (role <= SCRIPT_UI_COLOR_BACKGROUND || role >= SCRIPT_UI_COLORS)
        return;
    scheme[schemeOf(ui.begun ? ui.theme : nextTheme)][role] = (uint32_t)color & 0xFFFFFF;
    applyScheme();
    if (ui.begun && g_ui != NULL)
        drawWindow();
}

// the room for the widgets: the screen, less the console's frame
int scriptUiWidth()
{
    if (g_ui == NULL)
        return 0;
    return ui.begun ? ui.contentRight - ui.originX : g_ui->width();
}

// the first row free for the widgets: under the title bar, or the
// console's top bar
int scriptUiTop()
{
    if (!ui.begun)
        return 0;
    return console() ? ui.topH + 14 : ui.top + (compact() ? 3 : 4);
}

// a comfortable height for a button or a line of text in the look in use:
// what a layout computed from it fits each look with
int scriptUiRowHeight()
{
    const int W = g_ui != NULL ? g_ui->width() : 480;
    const int theme = ui.begun ? ui.theme : nextTheme;
    if (theme == SCRIPT_UI_THEME_CONSOLE)
        return W >= 640 ? 48 : 36;
    if (theme == SCRIPT_UI_THEME_COMPACT)
        return W >= 640 ? 22 : 18;
    return W >= 400 ? 36 : 28;
}

int scriptUiHeight()
{
    if (g_ui == NULL)
        return 0;
    return ui.begun ? ui.contentBottom - ui.bottomReserve : g_ui->height();
}

void registerUiBuiltins()
{
    registerBuiltinRuntimeFunctions(); // first: printf and the others keep their places
    struct Builtin
    {
        const char *out, *name, *in;
        void *fn;
    };
    static const Builtin builtins[] = {
        {"void", "uiBegin", "char* title,uint32_t handle", (void *)scriptUiBegin},
        {"int", "uiButton", "int x,int y,int w,int h,char* text", (void *)scriptUiButton},
        {"int", "uiIcon", "int x,int y,int w,int h,char* name", (void *)scriptUiIcon},
        {"int", "uiPopup", "int widget,char* options,int current", (void *)scriptUiPopup},
        {"int", "uiPopupBeside", "int line,char* options,int current", (void *)scriptUiPopupBeside},
        {"int", "uiLabel", "int x,int y,int w,int h,char* text", (void *)scriptUiLabel},
        {"int", "uiCheckbox", "int x,int y,int w,int h,char* text", (void *)scriptUiCheckbox},
        {"int", "uiSlider", "int x,int y,int w,int h,int minimum,int maximum", (void *)scriptUiSlider},
        {"int", "uiTextBox", "int x,int y,int w,int h,char* text", (void *)scriptUiTextBox},
        {"char *", "uiText", "int widget", (void *)scriptUiText},
        {"int", "uiMessage", "char* title,char* text,char* buttons", (void *)scriptUiMessage},
        {"char *", "uiInput", "char* title,char* label,char* initial", (void *)scriptUiInput},
        {"int", "uiMenu", "char* title", (void *)scriptUiMenu},
        {"int", "uiMenuItem", "int menu,char* text", (void *)scriptUiMenuItem},
        {"int", "uiDropdown", "int x,int y,int w,int h,char* options", (void *)scriptUiDropdown},
        {"int", "uiCanvas", "int x,int y,int w,int h", (void *)scriptUiCanvas},
        {"int", "uiImage", "int x,int y,int w,int h,char* file", (void *)scriptUiImage},
        {"int", "uiList", "int x,int y,int w,int h", (void *)scriptUiList},
        {"int", "uiListAdd", "int list,char* text", (void *)scriptUiListAdd},
        {"void", "uiListClear", "int list", (void *)scriptUiListClear},
        {"int", "uiListCount", "int list", (void *)scriptUiListCount},
        {"void", "uiPen", "int color,int size", (void *)scriptUiPen},
        {"void", "uiDraw", "int canvas,int shape,int x0,int y0,int x1,int y1", (void *)scriptUiDraw},
        {"void", "uiPreview", "int canvas,int shape,int x0,int y0,int x1,int y1", (void *)scriptUiPreview},
        {"void", "uiCanvasClear", "int canvas,int color", (void *)scriptUiCanvasClear},
        {"int", "uiDrawText", "int canvas,int x,int y,char* text", (void *)scriptUiDrawText},
        {"void", "uiDrawPixels", "int canvas,int x,int y,uint16_t* pixels,int w,int h", (void *)scriptUiDrawPixels},
        {"int", "uiCanvasSave", "int canvas,char* file", (void *)scriptUiCanvasSave},
        {"int", "uiCanvasLoad", "int canvas,char* file", (void *)scriptUiCanvasLoad},
        {"int", "uiPointerX", NULL, (void *)scriptUiPointerX},
        {"int", "uiPointerY", NULL, (void *)scriptUiPointerY},
        {"int", "uiPointerDown", NULL, (void *)scriptUiPointerDown},
        {"void", "uiOnPress", "int widget,char* function", (void *)scriptUiOnPress},
        {"void", "uiKey", "int widget,int key", (void *)scriptUiKey},
        {"void", "uiSetText", "int widget,char* text", (void *)scriptUiSetText},
        {"void", "uiSetNumber", "int widget,int number", (void *)scriptUiSetNumber},
        {"void", "uiSetFloat", "int widget,float number,int decimals", (void *)scriptUiSetFloat},
        {"int", "uiValue", "int widget", (void *)scriptUiValue},
        {"void", "uiSetValue", "int widget,int value", (void *)scriptUiSetValue},
        {"int", "uiUpdate", NULL, (void *)scriptUiUpdate},
        {"void", "uiRun", NULL, (void *)scriptUiRun},
        {"void", "uiQuit", NULL, (void *)scriptUiQuit},
        {"void", "uiKeys", "int on", (void *)scriptUiKeys},
        {"void", "uiTheme", "int theme", (void *)scriptUiTheme},
        {"int", "uiSideButton", "char* text", (void *)scriptUiSideButton},
        {"int", "uiTop", NULL, (void *)scriptUiTop},
        {"int", "uiColor", "int role", (void *)scriptUiColor},
        {"void", "uiSetColor", "int role,int color", (void *)scriptUiSetColor},
        {"int", "uiWidth", NULL, (void *)scriptUiWidth},
        {"int", "uiHeight", NULL, (void *)scriptUiHeight},
        {"int", "uiRowHeight", NULL, (void *)scriptUiRowHeight},
        // the properties' (w.textColor = c;): see addProperty() below
        {"void", "__uiSet", "int widget,int property,int value", (void *)scriptUiSet},
        {"int", "__uiGet", "int widget,int property", (void *)scriptUiGet},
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
        {"align", SCRIPT_UI_ALIGN},     {"valign", SCRIPT_UI_VALIGN},
    };
    for (unsigned i = 0; i < sizeof(numbers) / sizeof(numbers[0]); i++)
        addProperty(numbers[i].name, numbers[i].id, "__uiSet", "__uiGet");
}
