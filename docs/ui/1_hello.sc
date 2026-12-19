// 1_hello.sc: one button. Pressing it opens a message.
// Stop the script with Ctrl+C.

// the button's action: a function of the script, called when it is pressed
void onHello(int id)
{
   uiMessage("Hello", "You pressed the button.", "OK");
}

int main()
{
   uiBegin("Hello");                               // the window and its title
   int hello = uiButton(20, 50, 180, 50, "Press me");  // x, y, width, height, text
   uiOnPress(hello, onHello);                      // what pressing it does
   uiRun();                                        // the application runs
   return 0;
}
