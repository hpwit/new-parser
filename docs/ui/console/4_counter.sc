// 4_counter.sc (console look): a number that the buttons change, shown
// large at the right over a line, as on a panel.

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
   uiTheme(1);
   uiBegin("Counter");
   int quit = uiSideButton("Quit");
   quit.backColor = 0xCC6666;
   int top = uiTop();
   int w = uiWidth();
   int wide = 340;                  // the display's width
   if (wide > w)
      wide = w;

   // a caption, the number at the right, a line under it
   int caption = uiLabel(0, top - 10, 100, 18, "Count");
   caption.textColor = 0xFF9900;
   shown = uiLabel(0, top + 8, wide, 56, "0");
   shown.align = 3;
   shown.textColor = 0xFF9900;
   int line = uiLabel(0, top + 66, wide, 3, "");
   line.backColor = 0xFF9900;

   int bw = (wide - 20) / 3;
   int plus = uiButton(0, top + 82, bw, 44, "+1");
   int minus = uiButton(bw + 10, top + 82, bw, 44, "-1");
   int reset = uiButton((bw + 10) * 2, top + 82, bw, 44, "Reset");
   reset.backColor = 0xFFEEDD;
   uiOnPress(plus, onPlus);
   uiOnPress(minus, onMinus);
   uiOnPress(reset, onReset);
   uiOnPress(quit, onQuit);
   uiKey(plus, '+');
   uiKey(minus, '-');
   uiKey(reset, 'r');
   uiKey(quit, 'q');
   uiRun();
   return 0;
}
