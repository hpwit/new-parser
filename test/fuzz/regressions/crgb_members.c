// A CRGB's red, green and blue (and a CRGBW's white) read and written as members: global, local, arrays, through a pointer (p[i].red, p->red), a pointer parameter, += and ++; it stopped on "Member does not exist".
#include <stdio.h>
#include <stdint.h>
typedef struct { uint8_t red, green, blue; } CRGB;
typedef struct { uint8_t red, green, blue, white; } CRGBW;
static CRGB rgb(int r, int g, int b) { CRGB c = {(uint8_t)r, (uint8_t)g, (uint8_t)b}; return c; }
static void emit(int v) { printf("EMIT %d\n", v); }
CRGB g;
CRGB pic[6];
CRGBW w;

int sumOf(CRGB *q, int n)
{
   int s = 0;
   for (int k = 0; k < n; k++)
      s = s + q[k].red + q[k].green * 2 + q[k].blue * 3;
   return s;
}

void brighten(CRGB *q, int k)
{
   q->red = q->red + k;
   q[1].blue = q[1].blue + k;
}

int main()
{
   g = rgb(10, 20, 30);
   emit(g.red);
   emit(g.green);
   emit(g.blue);
   g.green = 77;
   emit(g.green);
   CRGB c = rgb(1, 2, 3);
   emit(c.red + c.green * 10 + c.blue * 100);
   c.blue = 200;
   emit(c.blue);
   for (int i = 0; i < 6; i++)
      pic[i] = rgb(i * 10, i * 10 + 1, i * 10 + 2);
   for (int i = 0; i < 6; i++)
   {
      pic[i].green = pic[i].red + 50;
      emit(pic[i].red);
      emit(pic[i].green);
      emit(pic[i].blue);
   }
   pic[2].red += 5;
   emit(pic[2].red);
   pic[4].blue++;
   emit(pic[4].blue);
   CRGB *p = pic;
   emit(p[2].green);
   p[3].blue = 99;
   emit(pic[3].blue);
   CRGB *q = &pic[1];
   emit(q->red);
   q->green = 44;
   emit(pic[1].green);
   brighten(&pic[4], 7);
   emit(pic[4].red);
   emit(pic[5].blue);
   emit(sumOf(pic, 6));
   CRGB arr[4];
   for (int k = 0; k < 4; k++)
      arr[k] = rgb(k, k + 1, k + 2);
   emit(arr[3].blue + arr[1].red);
   CRGBW ww = {5, 6, 7, 8};
   w = ww;
   emit(w.white);
   emit(w.blue);
   w.white = 250;
   emit(w.white + w.red);
   printf("DONE\n");
   return 0;
}
