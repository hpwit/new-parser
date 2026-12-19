// 3_textbox.sc: a text box to type in, and a button that uses what was
// typed. Touch the box (or reach it with Tab or the arrows), type a name,
// then press Greet or the Enter key.

int name;                // the text box: a global, the functions use it

void onGreet(int id)
{
   // name.text is what is in the box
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
   uiBegin("Text box");
   uiLabel(20, 44, 200, 28, "Your name:");
   name = uiTextBox(20, 76, 300, 40, "");
   int greet = uiButton(20, 134, 140, 46, "Greet");
   int clear = uiButton(180, 134, 140, 46, "Clear");
   int quit = uiButton(340, 134, 120, 46, "Quit");
   uiOnPress(greet, onGreet);
   uiOnPress(name, onGreet);      // Enter in the box does the same
   uiOnPress(clear, onClear);
   uiOnPress(quit, onQuit);
   uiRun();
   return 0;
}
