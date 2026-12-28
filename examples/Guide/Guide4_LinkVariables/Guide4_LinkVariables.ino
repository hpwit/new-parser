// The guide, step 4: a number and an array of the sketch linked to the script
// with bindVariable(). The script works on the sketch's own variables.
//
// What it prints on the Serial Monitor (115200):
//
//   level 3, samples: 0 3 6 9 12 15 18 21
//   level 4, samples: 0 3 6 9 12 15 18 21
//   level 10, samples: 0 10 20 30 40 50 60 70

#include "script_executable.h"
#include "binding.h"

int level = 3;       // a number of the sketch
int samples[8];      // an array of the sketch

char script[] = R"EOF(
void fill()
{
   for (int i = 0; i < 8; i++)
   {
      samples[i] = i * level;
   }
}

void raise()
{
   level = level + 1;
}
)EOF";

void show()
{
   Serial.printf("level %d, samples:", level);
   for (int i = 0; i < 8; i++)
   {
      Serial.printf(" %d", samples[i]);
   }
   Serial.println();
}

void setup()
{
   Serial.begin(115200);

   bindVariable((char *)"int", (char *)"level", NULL, (void *)&level);
   bindVariable((char *)"int", (char *)"samples", (char *)"[8]", (void *)samples);

   ScriptExecutable exec = parseScript(script);
   if (!exec.isExeExists())
   {
      showCompileError();
      return;
   }

   exec.execute("fill");     // the script writes into the sketch's array
   show();

   exec.execute("raise");    // the script changes the sketch's number
   show();

   level = 10;               // the sketch changes it: the script sees 10
   exec.execute("fill");
   show();
}

void loop()
{
}
