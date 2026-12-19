// 2_quit.sc: two buttons, and a question before leaving.
// uiMessage() gives the number of the button pressed: 0 for the first.

void onHello(int id)
{
   uiMessage("Hello", "You pressed the button.", "OK");
}

void onQuit(int id)
{
   if (uiMessage("Quit", "Leave the application?", "Yes|No") == 0)
      uiQuit();                                    // uiRun() returns
}

int main()
{
   uiBegin("Two buttons");
   int hello = uiButton(20, 50, 180, 50, "Press me");
   int quit = uiButton(220, 50, 120, 50, "Quit");
   uiOnPress(hello, onHello);
   uiOnPress(quit, onQuit);
   uiKey(quit, 'q');                               // the q key presses Quit
   uiRun();
   return 0;
}
