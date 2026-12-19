// 4_counter.sc: a number that the buttons change. uiSetNumber() writes a
// number in a widget; only that widget is drawn again.

int shown;               // the label that shows the number
int count = 0;

void onPlus(int id)
{
   count++;
   uiSetNumber(shown, count);
}

void onMinus(int id)
{
   count--;
   uiSetNumber(shown, count);
}

void onReset(int id)
{
   count = 0;
   uiSetNumber(shown, count);
}

void onQuit(int id)
{
   uiQuit();
}

int main()
{
   uiBegin("Counter");
   shown = uiLabel(20, 44, 300, 50, "0");
   int plus = uiButton(20, 110, 100, 56, "+1");
   int minus = uiButton(135, 110, 100, 56, "-1");
   int reset = uiButton(250, 110, 100, 56, "Reset");
   int quit = uiButton(365, 110, 95, 56, "Quit");
   uiOnPress(plus, onPlus);
   uiOnPress(minus, onMinus);
   uiOnPress(reset, onReset);
   uiOnPress(quit, onQuit);
   // keys of the keyboard that press them
   uiKey(plus, '+');
   uiKey(minus, '-');
   uiKey(reset, 'r');
   uiKey(quit, 'q');
   uiRun();
   return 0;
}
