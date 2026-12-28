// The guide, step 7: a script that runs by itself, on a task of its own,
// while loop() goes on; then paused, restarted and stopped by the sketch.
//
// What it prints on the Serial Monitor (115200):
//
//   script: beat 1
//   script: beat 2
//   script: beat 3
//   sketch: turn 1 of loop()
//   script: beat 4
//   script: beat 5
//   sketch: turn 2 of loop()
//   sketch: pause
//   sketch: turn 3 of loop()
//   sketch: restart
//   script: beat 6
//   script: beat 7
//   script: beat 8
//   sketch: turn 4 of loop()
//   script: beat 9
//   script: beat 10
//   sketch: turn 5 of loop()
//   sketch: kill
//   sketch: turn 6 of loop()

#include "script_executable.h"
#include "binding.h"

void waitMs(int ms)
{
   delay(ms);
}

char script[] = R"EOF(
void main()
{
   int beat = 0;
   while (true)
   {
      beat++;
      printfln("script: beat %d", beat);
      wait(1000);
   }
}
)EOF";

ScriptExecutable *worker = NULL;

void setup()
{
   Serial.begin(115200);

   bindFunction((char *)"void", (char *)"wait", (char *)"int ms", (void *)waitMs);

   static ScriptExecutable exec = parseScript(script);
   if (!exec.isExeExists())
   {
      showCompileError();
      return;
   }
   worker = &exec;
   worker->executeAsTask("main");     // returns at once: main() runs beside the sketch
}

void loop()
{
   static int turn = 0;
   if (worker == NULL || turn > 5)
   {
      return;
   }
   delay(2500);
   turn++;
   Serial.printf("sketch: turn %d of loop()\n", turn);
   if (turn == 2)
   {
      Serial.println("sketch: pause");
      worker->pause();
   }
   if (turn == 3)
   {
      Serial.println("sketch: restart");
      worker->restart();
   }
   if (turn == 5)
   {
      Serial.println("sketch: kill");
      worker->kill();
   }
}
