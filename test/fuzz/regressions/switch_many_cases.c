// A switch of 8 cases or more finds its case by halving the sorted values: values in and out of the B4CONST table, 0, negatives, large ones, cases out of order, fall through, default in the middle or absent, nested.
#include <stdio.h>
static void emit(int v) { printf("EMIT %d\n", v); }

int big(int v)
{
   int r = 0;
   switch (v)
   {
   case 300000:
      r = 1;
      break;
   case -7:
      r = 2;
      break;
   case 0:
      r = 3;
      break;
   case 256:
      r = 4;
   case 5:
      r = r + 5;
      break;
   default:
      r = 99;
      break;
   case 1000:
      r = 6;
      break;
   case -1:
      r = 7;
      break;
   case 10:
      r = 8;
      break;
   case 11:
      r = 9;
      break;
   case 12:
      r = 10;
      break;
   case 13:
      r = 11;
      break;
   case 4096:
      r = 12;
      break;
   case -100000:
      r = 13;
      break;
   case 64:
      r = 14;
      break;
   case 63:
      r = 15;
      break;
   case 65:
      r = 16;
      break;
   case 2:
      r = 17;
      break;
   }
   return r;
}

int noDefault(int v)
{
   int r = -1;
   switch (v * 2)
   {
   case 2:
      r = 1;
      break;
   case 4:
      r = 2;
      break;
   case 6:
      r = 3;
      break;
   case 8:
      r = 4;
      break;
   case 20:
      r = 5;
      break;
   case 22:
      r = 6;
      break;
   case 24:
      r = 7;
      break;
   case 26:
      r = 8;
      break;
   }
   return r;
}

int nested(int a, int b)
{
   int r = 0;
   switch (a)
   {
   case 1:
   case 2:
   case 3:
   case 4:
      switch (b)
      {
      case 1: r = 10; break;
      case 2: r = 20; break;
      case 3: r = 30; break;
      case 4: r = 40; break;
      case 5: r = 50; break;
      case 6: r = 60; break;
      case 7: r = 70; break;
      case 8: r = 80; break;
      case 9: r = 90; break;
      }
      r = r + a;
      break;
   case 5: r = 5; break;
   case 6: r = 6; break;
   case 7: r = 7; break;
   case 8: r = 8; break;
   default: r = -a; break;
   }
   return r;
}

int main()
{
   int values[24] = {300000, -7, 0, 256, 5, 1000, -1, 10, 11, 12, 13, 4096, -100000, 64, 63, 65, 2, 1, 3, -2, 299999, 300001, 66, -100001};
   for (int i = 0; i < 24; i++)
   {
      emit(big(values[i]));
   }
   int sum = 0;
   for (int v = -20; v < 400; v++)
   {
      sum = (int)((unsigned)sum * 3u + (unsigned)big(v));
   }
   emit(sum);
   for (int v = -2; v < 16; v++)
   {
      emit(noDefault(v));
   }
   for (int a = 0; a < 10; a++)
   {
      for (int b = 0; b < 11; b++)
      {
         emit(nested(a, b));
      }
   }
   printf("DONE\n");
   return 0;
}
