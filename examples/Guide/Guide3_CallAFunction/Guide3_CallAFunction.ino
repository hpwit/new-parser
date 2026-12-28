// The guide, step 3: the sketch calls two functions of the script by their
// names, gives them values and reads their results.
//
// What it prints on the Serial Monitor (115200):
//
//   add(20, 22) = 42
//   biggest(4, 9, 7) = 9

#include "script_executable.h"

char script[] = R"EOF(
int add(int a, int b)
{
   return a + b;
}

int biggest(int a, int b, int c)
{
   int m = a;
   if (b > m)
   {
      m = b;
   }
   if (c > m)
   {
      m = c;
   }
   return m;
}
)EOF";

void setup()
{
   Serial.begin(115200);

   ScriptExecutable exec = parseScript(script);
   if (!exec.isExeExists())
   {
      showCompileError();
      return;
   }

   Arguments args;
   int32_t result = 0;

   args.add(20);
   args.add(22);
   exec.execute("add", &args, &result);
   Serial.printf("add(20, 22) = %d\n", (int)result);

   args.clear();
   args.add(4);
   args.add(9);
   args.add(7);
   exec.execute("biggest", &args, &result);
   Serial.printf("biggest(4, 9, 7) = %d\n", (int)result);
}

void loop()
{
}
