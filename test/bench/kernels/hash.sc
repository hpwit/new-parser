// open-addressing hash table of 32-bit keys, unsigned modulo
external void emit(int v);
uint32_t keys[1021];
int values[1021];
int find(uint32_t k)
{
   int i = k % 1021;
   while (keys[i] != 0 && keys[i] != k)
   {
      i++;
      if (i == 1021)
         i = 0;
   }
   return i;
}
void main()
{
   uint32_t seed = 99;
   int distinct = 0;
   for (int n = 0; n < 6000; n++)
   {
      seed = seed * 1664525 + 1013904223;
      uint32_t k = ((seed >> 12) % 700) * 2654435 + 1;
      int i = find(k);
      if (keys[i] == 0)
      {
         keys[i] = k;
         distinct++;
      }
      values[i]++;
   }
   emit(distinct);
   int h = 0;
   for (int i = 0; i < 1021; i++)
      h = h * 31 + values[i];
   emit(h);
}
