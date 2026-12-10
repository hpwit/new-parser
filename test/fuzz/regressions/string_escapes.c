// A string's escapes: \" did not end the string but the compile ("invalid character |92|"), and only \n was decoded; now \" \\ \t \r \e as in C and in a character literal, an unknown one kept as written.
#include <stdio.h>
#include <string.h>
static void emit(int v) { printf("EMIT %d\n", v); }
const char *s = "a\"b\\c\td\re";
const char *k = "q\\zq";      // the script keeps an unknown escape as written
const char *n = "x\r\ny";     // the script's \n is CR LF
int main()
{
   for (int i = 0; i < (int)strlen(s); i++)
      emit(s[i]);
   emit((int)strlen(s));
   emit((int)strlen(k));
   emit(k[1]);
   emit(k[2]);
   emit((int)strlen(n));
   emit(n[1]);
   emit(n[2]);
   const char *e = "\x1b[0m";
   emit(e[0]);
   emit((int)strlen(e));
   printf("DONE\n");
   return 0;
}
