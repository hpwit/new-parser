// 1_hello.sc (console look): one button. Pressing it opens a message.
// Stop the script with Ctrl+C.
//
// The same as ../1_hello.sc with two changes: uiTheme(1) before uiBegin(),
// and the button placed from uiTop(), the first row free under the frame.

void onHello(int id)
{
   uiMessage("Hello", "You pressed the button.", "OK");
}

int main()
{
   uiTheme(1);                                     // the console look
   uiBegin("Hello");
   int hello = uiButton(0, uiTop(), 180, 44, "Press me");
   uiOnPress(hello, onHello);
   uiRun();
   return 0;
}
