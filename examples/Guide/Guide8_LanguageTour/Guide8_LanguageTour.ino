// The guide, step 8: the language by example. Numbers, arrays, texts, a
// structure with a function of its own, switch, while.
//
// What it prints on the Serial Monitor (115200):
//
//   sum of the squares: 30 (big)
//   total 7.75, average of the first two 1.875
//   red green blue 
//   counters: 3 and 130
//   busy or full (11)
//   doubling stops at 64; its square is 4096

#include "script_executable.h"

char script[] = R"EOF(
#define SIZE 5

const int LIMIT = 12;
enum Mood { CALM, BUSY = 10, FULL };

int squares[SIZE];
float prices[] = {1.5, 2.25, 4.0};
char *names[] = {"red", "green", "blue"};

struct Counter
{
   int value;
   int step;
   void next()
   {
      value = value + step;
   }
};

Counter counters[2] = {{0, 1}, {100, 10}};

int twice(int n)
{
   return n * 2;
}

float average(float a, float b)
{
   return (a + b) / 2;
}

char *word(int n)
{
   if (n > LIMIT)
   {
      return "big";
   }
   return "small";
}

void main()
{
   // numbers and loops
   for (int i = 0; i < SIZE; i++)
   {
      squares[i] = i * i;
   }
   int sum = 0;
   for (s in squares)
   {
      sum += s;
   }
   printfln("sum of the squares: %d (%s)", sum, word(sum));

   // floats
   float total = 0;
   for (p in prices)
   {
      total += p;
   }
   printfln("total %.2f, average of the first two %.3f", total, average(prices[0], prices[1]));

   // texts
   for (n in names)
   {
      printf("%s ", n);
   }
   printfln("");

   // a structure with a function of its own
   for (int i = 0; i < 3; i++)
   {
      counters[0].next();
      counters[1].next();
   }
   printfln("counters: %d and %d", counters[0].value, counters[1].value);

   // a choice among several
   Mood m = FULL;
   switch (m)
   {
   case CALM:
      printfln("calm");
      break;
   case BUSY:
   case FULL:
      printfln("busy or full (%d)", m);
      break;
   default:
      printfln("?");
   }

   // while, and the square
   int n = 1;
   while (twice(n) < 100)
   {
      n = twice(n);
   }
   printfln("doubling stops at %d; its square is %d", n, n^2);
}
)EOF";

void setup()
{
   Serial.begin(115200);

   ScriptExecutable exec = parseScript(script);
   if (exec.isExeExists())
   {
      exec.execute("main");
   }
   else
   {
      showCompileError();
   }
}

void loop()
{
}
