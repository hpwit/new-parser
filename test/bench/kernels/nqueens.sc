// recursion with bit masks
external void emit(int v);
int solve(int all, int cols, int d1, int d2)
{
   if (cols == all)
      return 1;
   int n = 0;
   int freeBits = all & (~(cols | d1 | d2));
   while (freeBits != 0)
   {
      int bit = freeBits & (0 - freeBits);
      freeBits -= bit;
      n += solve(all, cols | bit, (d1 | bit) << 1, (d2 | bit) >> 1);
   }
   return n;
}
void main()
{
   emit(solve(255, 0, 0, 0));
   emit(solve(511, 0, 0, 0));
}
