// neural network layers: int8 weights and activations, multiply-add
external void emit(int v);
int8_t weights[64 * 128];
int8_t input[128];
int8_t output[64];
int bias[64];
void dense(int nIn, int nOut)
{
   for (int o = 0; o < nOut; o++)
   {
      int s = bias[o];
      int p = o * nIn;
      for (int i = 0; i < nIn; i++)
         s += weights[p + i] * input[i];
      s = s >> 9;
      if (s < 0)
         s = 0;
      if (s > 127)
         s = 127;
      output[o] = s;
   }
}
void main()
{
   for (int i = 0; i < 64 * 128; i++)
      weights[i] = (i * 73 + (i >> 4)) & 255;
   for (int i = 0; i < 64; i++)
      bias[i] = i * 50 - 1000;
   int h = 0;
   for (int k = 0; k < 4; k++)
   {
      for (int i = 0; i < 128; i++)
         input[i] = (i * (k + 5)) & 127;
      dense(128, 64);
      for (int i = 0; i < 64; i++)
         h = h * 31 + output[i];
      emit(h);
   }
}
