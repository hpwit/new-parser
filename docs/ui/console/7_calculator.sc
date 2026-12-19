// 7_calculator.sc (console look): the calculator of step 7.
//
// uiTheme(1) before uiBegin(): a black panel in a frame of flat coloured
// bars, pill keys, tall capitals. Clear and Quit are buttons of the frame's
// side bar (uiSideButton()). The layout comes from uiTop(), uiWidth() and
// uiHeight(), the room inside the frame, so it fits any screen.
//
// Keys: 0 to 9 and the point, + - * /, =, % for percent, r for the root,
// s for sine, o for cosine, c to clear, q to quit.

#define KEYS 20

// the colour scheme's roles, for uiColor()
#define ACCENT 3
#define SECOND 4
#define THIRD 5
#define ALERT 6
#define QUIET 7
#define HIGHLIGHT 8

// the keys, row by row: r is the root, s the sine, o the cosine
char *faces = "789/r456*%123-s0.=+o";
int keys[KEYS];
int result;              // the number
int pending;             // the operation waiting, at its right
char one[2];

float acc = 0.0;
float entry = 0.0;
int op = 0;
int fresh = 1;
int point = 0;
int decimals = 0;
int digits = 0;
float scale = 1.0;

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

// the operation waiting, on the small pill (x for *)
void showOp()
{
   one[0] = op;
   if (op == '*')
      one[0] = 'x';
   one[1] = 0;
   pending.text = one;
}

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

void typeDigit(int d)
{
   startNumber();
   if (digits >= 7)
      return;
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
   uiSetFloat(result, entry, decimals);
}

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
      if (op != 0)
         entry = acc * entry / 100.0;
      else
         entry = entry / 100.0;
      showResult();
   }
   else
   {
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
   uiTheme(1);
   uiBegin("Calculator");
   // the side bar's buttons first: they take room in the frame (their
   // colours are the scheme's)
   int clear = uiSideButton("Clear");
   int quit = uiSideButton("Quit");
   uiOnPress(clear, onClear);
   uiOnPress(quit, onQuit);
   uiKey(clear, 'c');
   uiKey(quit, 'q');

   int w = uiWidth();
   int h = uiHeight();
   int top = uiTop();
   int m = 8;

   // the display: a caption, the number at the right, a line under it,
   // and the operation waiting on a small pill
   int displayH = h / 6;
   int opW = displayH * 3 / 2;
   int caption = uiLabel(0, top - 10, 100, 18, "Entry");
   caption.textColor = uiColor(ACCENT);
   int numberTop = top + 8;         // under the caption
   result = uiLabel(0, numberTop, w - opW - m * 2, displayH, "0");
   result.align = 3;
   result.textColor = uiColor(ACCENT);
   int line = uiLabel(0, numberTop + displayH + 2, w - opW - m * 2, 3, "");
   line.backColor = uiColor(ACCENT);
   pending = uiButton(w - opW, numberTop + displayH / 4, opW, displayH / 2, "");
   pending.backColor = uiColor(ACCENT);

   // 4 rows of 5 keys
   int gridTop = numberTop + displayH + 16;
   int cellW = (w - m * 4) / 5;
   int cellH = (h - gridTop - m * 3) / 4;
   one[1] = 0;
   for (int i = 0; i < KEYS; i++)
   {
      int col = i % 5;
      int row = i / 5;
      int c = faces[i];
      one[0] = c;
      keys[i] = uiButton(col * (cellW + m), gridTop + row * (cellH + m), cellW, cellH, one);
      uiOnPress(keys[i], onKey);
      uiKey(keys[i], c);
      if (c == '*')
         keys[i].text = "x";
      if (c == 'r')
         keys[i].text = "sqrt";
      if (c == 's')
         keys[i].text = "sin";
      if (c == 'o')
         keys[i].text = "cos";
      // the colours, from the look's scheme: digits the default,
      // operations the accent, functions the second colour with their
      // name at the bottom right, = the third
      if (c == '=')
         keys[i].backColor = uiColor(THIRD);
      else if (c == 'r' || c == 's' || c == 'o' || c == '%')
      {
         keys[i].backColor = uiColor(SECOND);
         keys[i].align = 3;
      }
      else if (c != '.' && (c < '0' || c > '9'))
         keys[i].backColor = uiColor(ACCENT);
   }

   uiRun();
   return 0;
}
