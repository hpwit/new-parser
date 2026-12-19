// 3_textbox.sc (console look): a text box to type in, and buttons that use
// what was typed. Touch the box (or reach it with Tab or the arrows), type
// a name, then press Greet or the Enter key.

int name;                // the text box

// the colour scheme's roles, for uiColor()
#define ACCENT 3
#define SECOND 4
#define THIRD 5
#define ALERT 6
#define QUIET 7
#define HIGHLIGHT 8

void onGreet(int id)
{
   uiMessage("Hello", name.text, "OK");
}

void onClear(int id)
{
   name.text = "";
}

void onQuit(int id)
{
   uiQuit();
}

int main()
{
   uiTheme(1);
   uiBegin("Text box");
   int quit = uiSideButton("Quit");
   int top = uiTop();
   int w = uiWidth();
   int boxW = 300;                  // as wide as the room, 300 at most
   if (boxW > w)
      boxW = w;
   uiLabel(0, top, 200, 24, "Your name:");
   name = uiTextBox(0, top + 28, boxW, 40, "");
   int greet = uiButton(0, top + 84, 140, 44, "Greet");
   int clear = uiButton(150, top + 84, 140, 44, "Clear");
   greet.backColor = uiColor(ACCENT);   // colours of the look's scheme
   clear.backColor = uiColor(QUIET);
   uiOnPress(greet, onGreet);
   uiOnPress(name, onGreet);        // Enter in the box does the same
   uiOnPress(clear, onClear);
   uiOnPress(quit, onQuit);
   uiRun();
   return 0;
}
