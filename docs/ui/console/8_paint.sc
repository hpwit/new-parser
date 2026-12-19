// 8_paint.sc (console look): a small paint application.
//
// Menus as tabs in the frame's top bar (File: New, Open, Save, Quit; Help:
// About), three dropdown
// lists (the shape, the brush's size, the colour) and a picture to draw in
// with a finger. Save and Open ask for a name and keep the drawing in a
// file next to the script.
//
// Everything on the screen comes from the ui library: uiMenu() and
// uiMenuItem(), uiDropdown(), uiCanvas() with uiPen(), uiDraw() and
// uiPreview(), uiInput() and uiMessage().

int canvas;              // the picture
int shape;               // the dropdown lists
int size;
int colour;

int drawing = 0;         // 1 while a finger is drawing
int startX;              // where it came down
int startY;
int lastX;               // where it was a moment ago
int lastY;
int changed = 0;         // the drawing is not saved

// the pen from the lists: its colour and its size
void setPen()
{
   int c = 0x000000;                   // Black
   int k = colour.value;
   if (k == 1)
      c = 0xD32F2F;                    // Red
   if (k == 2)
      c = 0x2E7D32;                    // Green
   if (k == 3)
      c = 0x1E4FA3;                    // Blue
   if (k == 4)
      c = 0xFBC02D;                    // Yellow
   if (k == 5)
      c = 0xEF6C00;                    // Orange
   if (k == 6)
      c = 0x7B1FA2;                    // Purple
   if (k == 7)
      c = 0xFFFFFF;                    // White: the eraser
   int s = 1;
   k = size.value;
   if (k == 1)
      s = 2;
   if (k == 2)
      s = 4;
   if (k == 3)
      s = 8;
   if (k == 4)
      s = 12;
   uiPen(c, s);
}

// a size or a colour was chosen in its list
void onPen(int id)
{
   setPen();
}

// A finger on the picture: called while it moves, and once when it lifts.
// The first list's options are in the order of uiDraw()'s shapes: 0 the
// pen, then 1 a line, 2 a rectangle, 3 an ellipse, 4 and 5 the filled ones.
void onCanvas(int id)
{
   int x = uiPointerX();
   int y = uiPointerY();
   int tool = shape.value;
   if (uiPointerDown() == 1)
   {
      if (drawing == 0)
      {
         drawing = 1;
         startX = x;
         startY = y;
         lastX = x;
         lastY = y;
      }
      if (tool == 0)
      {
         // the pen: a line from where the finger was
         uiDraw(canvas, 1, lastX, lastY, x, y);
         lastX = x;
         lastY = y;
      }
      else
         uiPreview(canvas, tool, startX, startY, x, y);   // shown, not drawn yet
   }
   else
   {
      // lifted: the shape is drawn
      if (tool != 0)
         uiDraw(canvas, tool, startX, startY, x, y);
      drawing = 0;
      changed = 1;
   }
}

void onNew(int id)
{
   if (changed == 1 && uiMessage("New", "Erase the drawing?", "Yes|No") != 0)
      return;
   uiCanvasClear(canvas, 0xFFFFFF);
   changed = 0;
}

void onSave(int id)
{
   char *name = uiInput("Save", "File name:", "drawing");
   if (name[0] == 0)
      return;                          // cancelled
   if (uiCanvasSave(canvas, name) == 0)
   {
      changed = 0;
      uiMessage("Save", "The drawing is saved.", "OK");
   }
   else
      uiMessage("Save", "The file could not be written.", "OK");
}

void onOpen(int id)
{
   if (changed == 1 && uiMessage("Open", "Replace the drawing?", "Yes|No") != 0)
      return;
   char *name = uiInput("Open", "File name:", "drawing");
   if (name[0] == 0)
      return;
   if (uiCanvasLoad(canvas, name) == 0)
      changed = 0;
   else
      uiMessage("Open", "There is no such drawing.", "OK");
}

void onQuit(int id)
{
   if (changed == 1 && uiMessage("Quit", "Leave without saving?", "Yes|No") != 0)
      return;
   uiQuit();
}

void onAbout(int id)
{
   uiMessage("About", "A small paint application, written in ESPLiveScript with its ui library.", "OK");
}

int main()
{
   uiTheme(1);
   uiBegin("Paint");

   // the menus: each line is a widget, with its function and its key
   int file = uiMenu("File");
   int fileNew = uiMenuItem(file, "New");
   int fileOpen = uiMenuItem(file, "Open...");
   int fileSave = uiMenuItem(file, "Save...");
   int fileQuit = uiMenuItem(file, "Quit");
   int help = uiMenu("Help");
   int about = uiMenuItem(help, "About...");
   uiOnPress(fileNew, onNew);
   uiOnPress(fileOpen, onOpen);
   uiOnPress(fileSave, onSave);
   uiOnPress(fileQuit, onQuit);
   uiOnPress(about, onAbout);
   uiKey(fileQuit, 'q');

   // the lists, at the top of the panel (the menus are in the frame)
   int w = uiWidth();
   int h = uiHeight();
   int top = uiTop() - 6;
   int third = (w - 12) / 3;
   shape = uiDropdown(0, top, third, 28, "Pen|Line|Box|Oval|Full box|Full oval");
   size = uiDropdown(third + 6, top, third, 28, "1 px|2 px|4 px|8 px|12 px");
   colour = uiDropdown(third * 2 + 12, top, w - third * 2 - 12, 28, "Black|Red|Green|Blue|Yellow|Orange|Purple|White");
   size.value = 1;
   uiOnPress(size, onPen);
   uiOnPress(colour, onPen);
   setPen();

   // the picture: the rest of the screen
   canvas = uiCanvas(0, top + 34, w, h - top - 38);
   if (canvas < 0)
   {
      uiMessage("Paint", "Not enough memory for the picture.", "OK");
      return 1;
   }
   uiOnPress(canvas, onCanvas);

   uiRun();
   return 0;
}
