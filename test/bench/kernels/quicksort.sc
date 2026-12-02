// recursion, swaps in an int array
external void emit(int v);
int v[2048];
uint32_t seed = 1;
int rnd()
{
   seed = seed * 1103515245 + 12345;
   return (seed >> 16) & 32767;
}
void sort(int lo, int hi)
{
   int i = lo;
   int j = hi;
   int p = v[(lo + hi) >> 1];
   while (i <= j)
   {
      while (v[i] < p)
         i++;
      while (v[j] > p)
         j--;
      if (i <= j)
      {
         int t = v[i];
         v[i] = v[j];
         v[j] = t;
         i++;
         j--;
      }
   }
   if (lo < j)
      sort(lo, j);
   if (i < hi)
      sort(i, hi);
}
void main()
{
   for (int i = 0; i < 2048; i++)
      v[i] = rnd();
   sort(0, 2047);
   int s = 0;
   int bad = 0;
   for (int i = 0; i < 2048; i++)
   {
      s = s * 33 + v[i];
      if (i > 0 && v[i - 1] > v[i])
         bad++;
   }
   emit(s);
   emit(bad);
}
