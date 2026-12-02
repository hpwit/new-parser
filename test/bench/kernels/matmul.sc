// 2D int arrays, triple loop
external void emit(int v);
int a[32][32];
int b[32][32];
int c[32][32];
void mul()
{
   for (int i = 0; i < 32; i++)
   {
      for (int j = 0; j < 32; j++)
      {
         int s = 0;
         for (int k = 0; k < 32; k++)
            s += a[i][k] * b[k][j];
         c[i][j] = s;
      }
   }
}
void main()
{
   for (int i = 0; i < 32; i++)
   {
      for (int j = 0; j < 32; j++)
      {
         a[i][j] = i * 3 - j;
         b[i][j] = (i + 1) * (j + 2) % 17;
      }
   }
   mul();
   int s = 0;
   for (int i = 0; i < 32; i++)
   {
      for (int j = 0; j < 32; j++)
         s = s * 31 + c[i][j];
   }
   emit(s);
}
