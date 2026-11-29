external void emit(int v);
#define width 200
uint8_t img[4, width];
uint8_t out[width];
uint8_t mask[width];
uint32_t seed = 3;

int rnd(int n)
{
   seed = seed * 1103515245 + 12345;
   return ((seed >> 16) & 32767) % n;
}

// byte loops whose bounds are variables
void blur(int y, int x0, int x1)
{
   for (int x = x0; x < x1; x++)
      out[x] = (img[y, x - 1] & 63) + (img[y, x] & 63) + (img[y, x + 1] & 63);
}

void threshold(int x0, int n)
{
   for (int i = x0; i < n - 1; i++)
      mask[i] = out[i] > 90;
}

void fadeRow(int y, int n)
{
   for (int i = 0; i < n; i++)
      img[y + 1, i] = img[y + 1, i] - (img[y + 1, i] > 0);
}

int sum()
{
   int s = 0;
   for (int h = 0; h < width; h++)
      s = s + (out[h] + 3 * mask[h]) * (h + 1);
   for (int h = 0; h < 4 * width; h++)
      s = s + img[h] * (h % 13 + 1);
   return s;
}

int main()
{
   for (int h = 0; h < 4 * width; h++)
      img[h] = (h * 37 + 11) % 251;
   for (int t = 0; t < 200; t++)
   {
      int y = rnd(4);
      int x0 = rnd(80) + 1;
      int x1 = x0 + rnd(140) - 20;
      if (x1 > width - 1) x1 = width - 1;
      blur(y, x0, x1);
      int a = rnd(50);
      int b = rnd(200) + 1;
      threshold(a, b);
      int r = rnd(3);
      int n = rnd(width);
      fadeRow(r, n);
      if (t % 10 == 9) emit(sum());
   }
}
