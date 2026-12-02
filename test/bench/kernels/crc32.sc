// table of 32-bit values, unsigned shifts; no xor operator: (a|b)-(a&b)
external void emit(int v);
uint32_t table[256];
uint8_t data[4096];
void makeTable()
{
   for (int i = 0; i < 256; i++)
   {
      uint32_t c = i;
      for (int k = 0; k < 8; k++)
      {
         if ((c & 1) == 1)
         {
            c = c >> 1;
            c = (c | 0xEDB88320) - (c & 0xEDB88320);
         }
         else
            c = c >> 1;
      }
      table[i] = c;
   }
}
uint32_t crc(int n)
{
   uint32_t c = 0xFFFFFFFF;
   for (int i = 0; i < n; i++)
   {
      uint32_t d = data[i];
      uint32_t x = (c | d) - (c & d);
      uint32_t t = table[x & 255];
      uint32_t s = c >> 8;
      c = (s | t) - (s & t);
   }
   return ~c;
}
void main()
{
   makeTable();
   for (int i = 0; i < 4096; i++)
      data[i] = i * 7 + (i >> 5);
   emit(crc(9));
   for (int k = 0; k < 8; k++)
   {
      data[k] = k;
      emit(crc(4096));
   }
}
