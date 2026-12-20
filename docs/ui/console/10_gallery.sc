// 10_gallery.sc (console look): pictures chosen from a list.
//
// A uiList() of four pictures on the left and a uiImage() on the right
// that shows the one chosen: touch a line, or press Previous and Next (the
// keys p and n; the arrows and Enter in the list). The pictures are BMP
// files next to the script (docs/ui/pictures: copy them beside it), read
// with the port's loadFile() and scaled to fit; picture.text = "name.bmp"
// shows another one. A touch on the picture shows the next.

#define PICTURES 4

char *titles = "Green hills|City at night|The eye|Stage select";
char *files = "stage1.bmp|stage2.bmp|boss.bmp|select.bmp";
char part[40];

int list;                // the titles
int picture;             // the image
int current = 0;

// part k of a list "A|B|C" into part[]
void pick(char *all, int k)
{
   int i = 0;
   int n = 0;
   while (all[i] != 0 && k > 0)
   {
      if (all[i] == '|')
         k--;
      i++;
   }
   while (all[i] != 0 && all[i] != '|' && n < 39)
   {
      part[n] = all[i];
      n++;
      i++;
   }
   part[n] = 0;
}

void show()
{
   pick(files, current);
   picture.text = part;          // the image loads this file
   list.value = current;         // its line chosen and in view
}

void onList(int id)
{
   current = list.value;
   show();
}

void onPrevious(int id)
{
   current = (current + PICTURES - 1) % PICTURES;
   show();
}

void onNext(int id)
{
   current = (current + 1) % PICTURES;
   show();
}

void onQuit(int id)
{
   uiQuit();
}

int main()
{
   uiTheme(1);
   uiBegin("Gallery");
   int quit = uiSideButton("Quit");
   uiOnPress(quit, onQuit);
   uiKey(quit, 'q');

   int w = uiWidth();
   int h = uiHeight();
   int top = uiTop();
   int m = 8;
   int bh = 40;
   int lw = w * 2 / 5;

   list = uiList(0, top, lw, h - top - bh - m);
   for (int k = 0; k < PICTURES; k++)
   {
      pick(titles, k);
      uiListAdd(list, part);
   }
   uiOnPress(list, onList);

   picture = uiImage(lw + m, top, w - lw - m, h - top - bh - m, "");
   uiOnPress(picture, onNext);

   int previous = uiButton(0, h - bh, lw, bh, "Previous");
   int next = uiButton(lw + m, h - bh, w - lw - m, bh, "Next");
   uiOnPress(previous, onPrevious);
   uiOnPress(next, onNext);
   uiKey(previous, 'p');
   uiKey(next, 'n');

   show();
   uiRun();
   return 0;
}
