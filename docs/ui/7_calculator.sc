// calculator.sc: an application made of buttons. Each key of the calculator
// is a uiButton(); one function of the script, onKey(), is their action.
//
// Numbers with decimals, + - * /, the square root, %, sine and cosine (of
// an angle in degrees). The operation waiting is shown at the right of the
// number until = or the next operation.
//
// Press the buttons with a finger, or from the keyboard: each has its own
// key (0 to 9 and the point, + - * /, =, % for percent, r for the
// root, s for sine, o for cosine, c to clear, q to quit), and the arrows
// move a frame from button to button, which Enter or the space bar presses.
// The buttons are placed from the screen's size, and coloured through their
// properties (keys[i].backColor = ...).
//
// sin() is the host's (LiveScript has it); the square root is computed here.

#define KEYS 20

// the keys, row by row: r is the root, s the sine, o the cosine
char *faces = "789/r456*%123-s0.=+o";
int keys[KEYS];
int result;              // the label that shows the number
int pending;             // the label at its right: the operation waiting
char one[2];             // a key's text

float acc = 0.0;         // the result so far
float entry = 0.0;       // the number shown: being typed, or a result
int op = 0;              // the operation waiting: '+', '-', '*', '/', or 0
int fresh = 1;           // the next digit starts a new number
int point = 0;           // a decimal point was typed
int decimals = 0;        // digits typed after it
int digits = 0;          // digits typed in all
float scale = 1.0;       // what the next digit after the point is worth

// the square root, by Newton's method
float root(float x)
{
   if (x <= 0.0)
      return 0.0;
   float r = x;
   if (r < 1.0)
      r = 1.0;
   for (int i = 0; i < 24; i++)
      r = (r + x / r) * 0.5;
   return r;
}

// the operation waiting, at the right of the number ("" for none)
void showOp()
{
   one[0] = op;
   one[1] = 0;
   pending.text = one;
}

// a result: up to 6 decimals, the zeros at the end dropped
void showResult()
{
   uiSetFloat(result, entry, -6);
   fresh = 1;
}

void clearAll()
{
   acc = 0.0;
   entry = 0.0;
   op = 0;
   fresh = 1;
   showOp();
   uiSetText(result, "0");
}

void fail(char *why)
{
   clearAll();
   uiMessage("Calculator", why, "OK");
}

// the next digit starts a new number
void startNumber()
{
   if (fresh == 1)
   {
      entry = 0.0;
      fresh = 0;
      point = 0;
      decimals = 0;
      digits = 0;
      scale = 1.0;
   }
}

// a digit typed: before or after the point
void typeDigit(int d)
{
   startNumber();
   if (digits >= 7)
      return;              // what a float holds
   digits++;
   float f = d;
   if (point == 0)
      entry = entry * 10.0 + f;
   else
   {
      scale = scale / 10.0;
      entry = entry + f * scale;
      decimals++;
   }
   // as typed: with its zeros (1.50)
   uiSetFloat(result, entry, decimals);
}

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
      if (entry == 0.0)
         return 0;
      acc = acc / entry;
   }
   entry = acc;
   return 1;
}

// a key was pressed: id is its button
void onKey(int id)
{
   int k = 0;
   while (k < KEYS - 1 && keys[k] != id)
      k++;
   int c = faces[k];
   if (c >= '0' && c <= '9')
      typeDigit(c - '0');
   else if (c == '.')
   {
      startNumber();
      point = 1;
      uiSetFloat(result, entry, 0);
   }
   else if (c == 'r')
   {
      // the functions of one number apply to the number shown
      if (entry < 0.0)
      {
         fail("No square root of a negative number.");
         return;
      }
      entry = root(entry);
      showResult();
   }
   else if (c == 's')
   {
      entry = sin(entry * 0.01745329);
      showResult();
   }
   else if (c == 'o')
   {
      entry = sin((entry + 90.0) * 0.01745329);
      showResult();
   }
   else if (c == '%')
   {
      // 200 + 10 % is 200 + 20; alone, 10 % is 0.1
      if (op != 0)
         entry = acc * entry / 100.0;
      else
         entry = entry / 100.0;
      showResult();
   }
   else
   {
      // an operation, or =: the one before is done first
      if (apply() == 0)
      {
         fail("Cannot divide by 0.");
         return;
      }
      op = c;
      if (c == '=')
         op = 0;
      showResult();
      showOp();
   }
}

void onClear(int id)
{
   clearAll();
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
   int lastH = h / 9;               // the row of Clear and Quit
   // the number, and at its right a square for the operation waiting
   result = uiLabel(m * 2, top, w - m * 4 - resultH, resultH, "0");
   pending = uiLabel(w - m * 2 - resultH, top, resultH, resultH, "");

   // 4 rows of 5 keys between the number and the last row
   int gridTop = top + resultH + m;
   int cellW = (w - m * 6) / 5;
   int cellH = (h - gridTop - lastH - m * 2) / 4 - m;
   one[1] = 0;
   for (int i = 0; i < KEYS; i++)
   {
      int col = i % 5;
      int row = i / 5;
      int c = faces[i];
      one[0] = c;
      keys[i] = uiButton(m + col * (cellW + m), gridTop + row * (cellH + m), cellW, cellH, one);
      uiOnPress(keys[i], onKey);
      uiKey(keys[i], c);
      // the functions' names, and the colours: properties of the button
      if (c == 'r')
         keys[i].text = "sqrt";
      if (c == 's')
         keys[i].text = "sin";
      if (c == 'o')
         keys[i].text = "cos";
      if (c == '=')
         keys[i].backColor = 0x2E7D32;
      else if (c == 'r' || c == 's' || c == 'o' || c == '%')
         keys[i].backColor = 0x1E4FA3;
      else if (c != '.' && (c < '0' || c > '9'))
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

   int half = (w - m * 3) / 2;
   int clear = uiButton(m, h - lastH - m, half, lastH, "Clear");
   int quit = uiButton(m * 2 + half, h - lastH - m, half, lastH, "Quit");
   clear.backColor = 0xB23A3A;
   uiOnPress(clear, onClear);
   uiOnPress(quit, onQuit);
   uiKey(clear, 'c');
   uiKey(quit, 'q');

   uiRun();
   return 0;
}
