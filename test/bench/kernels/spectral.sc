// float division and int to float conversion in the inner loop
external void emit(int v);
external float root(float x);
float u[24];
float w[24];
float t[24];
float A(int i, int j)
{
   return 1.0 / (float)((((i + j) * (i + j + 1)) >> 1) + i + 1);
}
void mulAv()
{
   for (int i = 0; i < 24; i++)
   {
      float s = 0;
      for (int j = 0; j < 24; j++)
         s += A(i, j) * u[j];
      t[i] = s;
   }
   for (int i = 0; i < 24; i++)
   {
      float s = 0;
      for (int j = 0; j < 24; j++)
         s += A(j, i) * t[j];
      w[i] = s;
   }
}
void main()
{
   for (int i = 0; i < 24; i++)
      u[i] = 1.0;
   for (int k = 0; k < 6; k++)
   {
      mulAv();
      for (int i = 0; i < 24; i++)
         u[i] = w[i];
   }
   float vbv = 0;
   float vv = 0;
   mulAv();
   for (int i = 0; i < 24; i++)
   {
      vbv += u[i] * w[i];
      vv += u[i] * u[i];
   }
   emit((int)(root(vbv / vv) * 1000.0));
}
