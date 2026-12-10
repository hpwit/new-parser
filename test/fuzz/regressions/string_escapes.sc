// A string's escapes: \" did not end the string but the compile ("invalid character |92|"), and only \n was decoded; now \" \\ \t \r \e as in C and in a character literal, an unknown one kept as written.
external void emit(int v);
char *s = "a\"b\\c\td\re";
char *k = "q\zq";
char *n = "x\ny";

int length(char *p)
{
   int i = 0;
   while (p[i] != 0)
   {
      i++;
   }
   return i;
}

void main()
{
   for (int i = 0; i < length(s); i++)
   {
      emit(s[i]);
   }
   emit(length(s));
   emit(length(k));
   emit(k[1]);
   emit(k[2]);
   emit(length(n));
   emit(n[1]);
   emit(n[2]);
   char *e = "\e[0m";
   emit(e[0]);
   emit(length(e));
}
