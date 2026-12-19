// ui_preview: script_ui.cpp's widgets drawn on the host into PPM pictures,
// through a ScriptUiPort that fills a memory frame: what an application
// looks like without a board.   make ui_preview && build/ui_preview out_dir
#include "script_ui.h"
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
static void pWait(int) {}

static void save(const char *name)
{
    std::string path = outDir + "/" + name + ".ppm";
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

static void touch(int x, int y)
{
    pointerDown = 1;
    pointerX = x;
    pointerY = y;
    scriptUiUpdate();
}
static void lift()
{
    pointerDown = 0;
    scriptUiUpdate();
}

// the counter of script_ui.h, as examples/UiCounter builds it
static void counter()
{
    scriptUiBegin("Counter", 0);
    int label = scriptUiLabel(20, 50, 300, 50, "0");
    int plus = scriptUiButton(20, 120, 130, 60, "+1");
    int minus = scriptUiButton(165, 120, 130, 60, "-1");
    int reset = scriptUiButton(310, 120, 150, 60, "Reset");
    int by10 = scriptUiCheckbox(20, 200, 220, 36, "by 10");
    int level = scriptUiSlider(20, 256, 300, 36, 0, 100);
    int quit = scriptUiButton(350, 250, 110, 50, "Quit");
    (void)minus; (void)reset; (void)quit; (void)label;
    scriptUiSetValue(level, 40);
    scriptUiUpdate();
    save("1_start");
    // a finger on +1: shown pressed
    touch(60, 150);
    save("2_touch_plus");
    lift();
    scriptUiSetNumber(label, 1);
    scriptUiUpdate();
    // the keyboard: the frame moves to the right, then down
    keys = {SCRIPT_UI_KEY_RIGHT, SCRIPT_UI_KEY_RIGHT};
    scriptUiUpdate();
    save("3_keyboard_focus");
    // the checkbox by a touch, the slider dragged
    touch(30, 215);
    lift();
    touch(250, 270);
    save("4_checkbox_slider");
    lift();
    (void)by10; (void)plus;
}

// a calculator: 16 keys placed from the screen's size, as an example script
// would (solaros-livescript's examples/calculator.sc)
static void calculator()
{
    static const char *faces = "789/456*123-0c=+";
    scriptUiBegin("Calculator", 0);
    const int m = 6, top = 30, resultH = H / 7, quitH = H / 10;
    int result = scriptUiLabel(m * 2, top, W - m * 4, resultH, "0");
    const int gridTop = top + resultH + m, cellW = (W - m * 5) / 4;
    const int cellH = (H - gridTop - quitH - m * 2) / 4 - m;
    int keyIds[16];
    for (int i = 0; i < 16; i++)
    {
        char one[2] = {faces[i], 0};
        keyIds[i] = scriptUiButton(m + (i % 4) * (cellW + m), gridTop + (i / 4) * (cellH + m), cellW, cellH, one);
        scriptUiKey(keyIds[i], faces[i]);
        // the colours a script gives with keys[i].backColor = ...
        if (faces[i] == '=')
            scriptUiSet(keyIds[i], SCRIPT_UI_BACK_COLOR, 0x2E7D32);
        else if (faces[i] == 'c')
            scriptUiSet(keyIds[i], SCRIPT_UI_BACK_COLOR, 0xB23A3A);
        else if (faces[i] < '0' || faces[i] > '9')
        {
            scriptUiSet(keyIds[i], SCRIPT_UI_BACK_COLOR, 0x8A5A00);
            scriptUiSet(keyIds[i], SCRIPT_UI_TEXT_COLOR, 0xFFE0A0);
        }
    }
    scriptUiSet(result, SCRIPT_UI_BACK_COLOR, 0x0B1F14);
    scriptUiSet(result, SCRIPT_UI_TEXT_COLOR, 0x7CFC9A);
    scriptUiSet(result, SCRIPT_UI_BORDER_COLOR, 0x2E7D32);
    scriptUiButton(m, H - quitH - m, W - m * 2, quitH, "Quit");
    scriptUiUpdate();
    save("5_calculator");
    // 12 typed, a finger on *
    scriptUiSetNumber(result, 12);
    touch(m + 3 * (cellW + m) + cellW / 2, gridTop + (cellH + m) + cellH / 2);
    save("6_calculator_touch");
    lift();
    // the keyboard: the frame on 5
    keys = {SCRIPT_UI_KEY_DOWN, SCRIPT_UI_KEY_DOWN, SCRIPT_UI_KEY_RIGHT};
    scriptUiSetNumber(result, 84);
    scriptUiUpdate();
    save("7_calculator_keyboard");
}

// the properties: colours, a widget greyed, one hidden, one moved
static void properties()
{
    scriptUiBegin("Properties", 0);
    int title = scriptUiLabel(20, 40, 440, 40, "label.backColor = 0x3A1F5C");
    scriptUiSet(title, SCRIPT_UI_BACK_COLOR, 0x3A1F5C);
    scriptUiSet(title, SCRIPT_UI_BORDER_COLOR, 0xB388FF);
    scriptUiSet(title, SCRIPT_UI_TEXT_COLOR, 0xE9DDFF);
    int ok = scriptUiButton(20, 100, 130, 56, "OK");
    scriptUiSet(ok, SCRIPT_UI_BACK_COLOR, 0x2E7D32);
    int cancel = scriptUiButton(165, 100, 130, 56, "Cancel");
    scriptUiSet(cancel, SCRIPT_UI_BACK_COLOR, 0xB23A3A);
    scriptUiSet(cancel, SCRIPT_UI_BORDER_COLOR, 0xFF9E9E);
    int off = scriptUiButton(310, 100, 150, 56, "enabled=0");
    scriptUiSet(off, SCRIPT_UI_ENABLED, 0);
    int warn = scriptUiButton(20, 172, 200, 50, "textColor");
    scriptUiSet(warn, SCRIPT_UI_TEXT_COLOR, 0xFFD54F);
    int hidden = scriptUiButton(240, 172, 220, 50, "hidden");
    scriptUiSet(hidden, SCRIPT_UI_VISIBLE, 0);
    int box = scriptUiCheckbox(20, 236, 200, 34, "checkbox");
    scriptUiSet(box, SCRIPT_UI_TEXT_COLOR, 0x80DEEA);
    scriptUiSetValue(box, 1);
    int level = scriptUiSlider(20, 278, 300, 30, 0, 100);
    scriptUiSet(level, SCRIPT_UI_TEXT_COLOR, 0xFF7043);
    scriptUiSetValue(level, 70);
    scriptUiUpdate();
    save("8_properties");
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
    static const ScriptUiPort port = {pWidth, pHeight, pFill, NULL, NULL, NULL, pPresent, pPointer, pKey, pWait};
    scriptSetUiPort(&port);
    counter();
    calculator();
    properties();
    return 0;
}
