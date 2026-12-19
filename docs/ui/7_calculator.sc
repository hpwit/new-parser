// calculator.sc: an application made of buttons. Each key of the calculator
// is a uiButton(); one function of the script, onKey(), is their action.
//
// Press the buttons with a finger, or from the keyboard: each has its own
// key (0 to 9, + - * /, = and c), and the arrows move a frame from button
// to button, which Enter or the space bar presses. q or the Quit button
// leaves. The buttons are placed from the screen's size, and coloured
// through their properties (keys[i].backColor = ...). The operation
// waiting (+ - * /) is shown at the right of the number until = or the
// next operation.

// the 16 keys, row by row
char *faces = "789/456*123-0c=+";
int keys[16];
int result;              // the label that shows the number
int pending;             // the label at its right: the operation waiting
char one[2];             // a key's text

int acc = 0;             // the result so far
int entry = 0;           // the number being typed
int op = 0;              // the operation waiting: '+', '-', '*', '/', or 0
int fresh = 1;           // the next digit starts a new number

// the waiting operation, done: acc op entry. 0 when it cannot be
int apply()
{
   if (op == 0)
      acc = entry;
   else if (op == '+')
      acc = acc + entry;
   else if (op == '-')
      acc = acc - entry;
   else if (op == '*')
      acc = acc * entry;
   else if (op == '/')
   {
      if (entry == 0)
         return 0;
      acc = acc / entry;
   }
   entry = acc;
   return 1;
}

// the operation waiting, at the right of the number ("" for none)
void showOp()
{
   one[0] = op;
   one[1] = 0;
   pending.text = one;
}

void clearAll()
{
   acc = 0;
   entry = 0;
   op = 0;
   fresh = 1;
   showOp();
}

// a key was pressed: id is its button
void onKey(int id)
{
   int k = 0;
   while (k < 15 && keys[k] != id)
      k++;
   int c = faces[k];
   if (c >= '0' && c <= '9')
   {
      if (fresh == 1)
      {
         entry = 0;
         fresh = 0;
      }
      if (entry < 100000000)
         entry = entry * 10 + c - '0';
      uiSetNumber(result, entry);
   }
   else if (c == 'c')
   {
      clearAll();
      uiSetNumber(result, 0);
   }
   else
   {
      // an operation, or =: the one before is done first
      if (apply() == 0)
      {
         clearAll();
         uiSetText(result, "cannot divide by 0");
         return;
      }
      op = c;
      if (c == '=')
         op = 0;
      fresh = 1;
      uiSetNumber(result, acc);
      showOp();
   }
}

void onQuit(int id)
{
   uiQuit();
}

int main()
{
   uiBegin("Calculator");
   int w = uiWidth();
   int h = uiHeight();
   int m = 6;                       // the space between buttons
   int top = 30;                    // under the title bar
   int resultH = h / 7;
   int quitH = h / 10;
   // the number, and at its right a square for the operation waiting
   result = uiLabel(m * 2, top, w - m * 4 - resultH, resultH, "0");
   pending = uiLabel(w - m * 2 - resultH, top, resultH, resultH, "");

   // 4 x 4 keys between the number and the Quit button
   int gridTop = top + resultH + m;
   int cellW = (w - m * 5) / 4;
   int cellH = (h - gridTop - quitH - m * 2) / 4 - m;
   one[1] = 0;
   for (int i = 0; i < 16; i++)
   {
      int col = i % 4;
      int row = i / 4;
      one[0] = faces[i];
      keys[i] = uiButton(m + col * (cellW + m), gridTop + row * (cellH + m), cellW, cellH, one);
      uiOnPress(keys[i], onKey);
      uiKey(keys[i], faces[i]);
      // the colours, properties of the button: = green, c red, the
      // operations amber
      int c = faces[i];
      if (c == '=')
         keys[i].backColor = 0x2E7D32;
      else if (c == 'c')
         keys[i].backColor = 0xB23A3A;
      else if (c < '0' || c > '9')
      {
         keys[i].backColor = 0x8A5A00;
         keys[i].textColor = 0xFFE0A0;
      }
   }
   // the number, as on a green display
   result.backColor = 0x0B1F14;
   result.textColor = 0x7CFC9A;
   result.borderColor = 0x2E7D32;
   pending.backColor = 0x0B1F14;
   pending.textColor = 0xFFD54F;
   pending.borderColor = 0x2E7D32;
   int quit = uiButton(m, h - quitH - m, w - m * 2, quitH, "Quit");
   uiOnPress(quit, onQuit);
   uiKey(quit, 'q');

   uiRun();
   return 0;
}
