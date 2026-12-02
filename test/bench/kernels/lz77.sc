// compression with hash chains, then decompression: bytes, branches
external void emit(int v);
uint8_t src[1024];
uint8_t packed[2048];
uint8_t dst[1024];
s_int head[256];
s_int prev[1024];
int pack(int n)
{
   int out = 0;
   for (int i = 0; i < 256; i++)
      head[i] = -1;
   int i = 0;
   while (i < n)
   {
      int best = 0;
      int bestPos = 0;
      int h = 0;
      if (i + 3 < n)
      {
         h = (src[i] * 33 + src[i + 1] * 7 + src[i + 2] * 131) & 255;
         int c = head[h];
         int tries = 8;
         while (c >= 0 && tries > 0)
         {
            int len = 0;
            while (len < 130 && i + len < n && src[c + len] == src[i + len])
               len++;
            if (len > best)
            {
               best = len;
               bestPos = c;
            }
            c = prev[c];
            tries--;
         }
         prev[i] = head[h];
         head[h] = i;
      }
      if (best >= 4)
      {
         int d = i - bestPos;
         packed[out] = 128 + best - 4;
         packed[out + 1] = d & 255;
         packed[out + 2] = d >> 8;
         out += 3;
         i += best;
      }
      else
      {
         packed[out] = 1;
         packed[out + 1] = src[i];
         out += 2;
         i++;
      }
   }
   return out;
}
int unpack(int n)
{
   int o = 0;
   int i = 0;
   while (i < n)
   {
      int c = packed[i];
      if (c >= 128)
      {
         int len = c - 124;
         int from0 = o - (packed[i + 1] | (packed[i + 2] << 8));
         for (int k = 0; k < len; k++)
            dst[o + k] = dst[from0 + k];
         o += len;
         i += 3;
      }
      else
      {
         dst[o] = packed[i + 1];
         o++;
         i += 2;
      }
   }
   return o;
}
void main()
{
   uint32_t seed = 7;
   for (int i = 0; i < 1024; i++)
   {
      seed = seed * 1103515245 + 12345;
      if (i > 64 && ((seed >> 20) & 15) != 0)
         src[i] = src[i - 61];
      else
         src[i] = (seed >> 16) & 63;
   }
   int n = pack(1024);
   emit(n);
   emit(unpack(n));
   int bad = 0;
   for (int i = 0; i < 1024; i++)
   {
      if (src[i] != dst[i])
         bad++;
   }
   emit(bad);
}
