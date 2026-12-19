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
static void save(const char *name);
static void pWait(int);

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

// A message box waits for one of its buttons: at its first wait, the
// picture is saved and Enter pressed.
static const char *shotAtWait = NULL;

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

// docs/ui/7_calculator.sc: 16 keys placed from the screen's size
static void calculator()
{
    static const char *faces = "789/456*123-0c=+";
    scriptUiBegin("Calculator", 0);
    const int m = 6, top = 30, resultH = H / 7, quitH = H / 10;
    int result = scriptUiLabel(m * 2, top, W - m * 4 - resultH, resultH, "0");
    int pending = scriptUiLabel(W - m * 2 - resultH, top, resultH, resultH, "");
    const int gridTop = top + resultH + m, cellW = (W - m * 5) / 4;
    const int cellH = (H - gridTop - quitH - m * 2) / 4 - m;
    int keyIds[16];
    for (int i = 0; i < 16; i++)
    {
        char one[2] = {faces[i], 0};
        keyIds[i] = scriptUiButton(m + (i % 4) * (cellW + m), gridTop + (i / 4) * (cellH + m), cellW, cellH, one);
        scriptUiKey(keyIds[i], faces[i]);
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
    scriptUiSet(pending, SCRIPT_UI_BACK_COLOR, 0x0B1F14);
    scriptUiSet(pending, SCRIPT_UI_TEXT_COLOR, 0xFFD54F);
    scriptUiSet(pending, SCRIPT_UI_BORDER_COLOR, 0x2E7D32);
    scriptUiButton(m, H - quitH - m, W - m * 2, quitH, "Quit");
    // 84 typed, then *: the operation waiting at the right
    scriptUiSetNumber(result, 84);
    scriptUiSetText(pending, "*");
    keys = {SCRIPT_UI_KEY_DOWN, SCRIPT_UI_KEY_DOWN, SCRIPT_UI_KEY_RIGHT};
    scriptUiUpdate();
    save("7_calculator");
}

static void pWait(int)
{
    if (shotAtWait != NULL)
    {
        save(shotAtWait);
        shotAtWait = NULL;
        keys.push_back(SCRIPT_UI_KEY_ENTER);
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
    static const ScriptUiPort port = {pWidth, pHeight, pFill, NULL, NULL, NULL, pPresent, pPointer, pKey, pWait};
    scriptSetUiPort(&port);
    hello();
    quit();
    textbox();
    counter();
    options();
    colors();
    calculator();
    return 0;
}
