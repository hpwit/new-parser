// 2_quit.sc (console look): a button, and Quit in the frame's side bar,
// which asks before leaving.
//
// uiSideButton() puts a button in the side bar: create it first. It takes
// its colour from the look's colour scheme: no colour is written here.

void onHello(int id)
{
   uiMessage("Hello", "You pressed the button.", "OK");
}

void onQuit(int id)
{
   if (uiMessage("Quit", "Leave the application?", "Yes|No") == 0)
      uiQuit();
}

int main()
{
   uiTheme(1);
   uiBegin("Two buttons");
   int quit = uiSideButton("Quit");                // in the side bar
   int hello = uiButton(0, uiTop(), 180, 44, "Press me");
   uiOnPress(hello, onHello);
   uiOnPress(quit, onQuit);
   uiKey(quit, 'q');
   uiRun();
   return 0;
}
