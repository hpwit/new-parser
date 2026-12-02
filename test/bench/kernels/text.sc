// char arrays: word count, reversal, number printing and parsing
external void emit(int v);
char *story = "the quick brown fox jumps over the lazy dog and the dog sleeps while 12 foxes and 345 birds sing";
char buf[256];
int counts[26];
int length(char *s)
{
   int n = 0;
   while (s[n] != 0)
      n++;
   return n;
}
int number(char *s, int at)
{
   int v = 0;
   while (s[at] >= '0' && s[at] <= '9')
   {
      v = v * 10 + (s[at] - '0');
      at++;
   }
   return v;
}
int print10(int v, int at)
{
   int start = at;
   do
   {
      buf[at] = '0' + v % 10;
      v = v / 10;
      at++;
   } while (v > 0);
   int i = start;
   int j = at - 1;
   while (i < j)
   {
      char t = buf[i];
      buf[i] = buf[j];
      buf[j] = t;
      i++;
      j--;
   }
   return at;
}
void main()
{
   int h = 0;
   for (int k = 0; k < 40; k++)
   {
      int n = length(story);
      int words = 0;
      int total = 0;
      bool in = false;
      for (int i = 0; i < n; i++)
      {
         char c = story[i];
         if (c == ' ')
            in = false;
         else if (!in)
         {
            in = true;
            words++;
            if (c >= '0' && c <= '9')
               total += number(story, i);
         }
         if (c >= 'a' && c <= 'z')
            counts[c - 'a']++;
      }
      int p = print10(total * 1000 + k, 0);
      p = print10(words, p);
      buf[p] = 0;
      h = h * 31 + number(buf, 0) + length(buf);
   }
   emit(h);
   for (int i = 0; i < 26; i += 5)
      emit(counts[i]);
}
