// The guide, step 1: a first script. The sketch holds the script as a text,
// compiles it on the board and runs its main().
//
// What it prints on the Serial Monitor (115200):
//
//   1 times 7 is 7
//   2 times 7 is 14
//   3 times 7 is 21
//   4 times 7 is 28
//   5 times 7 is 35

#include "script_executable.h"

char script[] = R"EOF(
void main()
{
   for (int i = 1; i <= 5; i++)
   {
      printfln("%d times 7 is %d", i, i * 7);
   }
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
}

void loop()
{
}
