// 2D float arrays
external void emit(int v);
float a[32][32];
float b[32][32];
float c[32][32];
void mul()
{
   for (int i = 0; i < 32; i++)
   {
      for (int j = 0; j < 32; j++)
      {
         float s = 0;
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
         a[i][j] = (float)(i - j);
         b[i][j] = (float)((i + j) % 7);
      }
   }
   mul();
   float s = 0;
   for (int i = 0; i < 32; i++)
   {
      for (int j = 0; j < 32; j++)
         s += c[i][j] * (float)(j + 1);
   }
   emit((int)(s));
}
