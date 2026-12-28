// The guide, step 2: a script with a mistake (totl instead of total), and
// showCompileError(), which says where it is.
//
// What it prints on the Serial Monitor (115200):
//
//   error   : Impossible to find variable declaration
//   line 7  :       totl = total + i;
//                   ^

#include "script_executable.h"

char script[] = R"EOF(
void main()
{
   int total = 0;
   for (int i = 1; i <= 5; i++)
   {
      totl = total + i;
   }
   printfln("total: %d", total);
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
