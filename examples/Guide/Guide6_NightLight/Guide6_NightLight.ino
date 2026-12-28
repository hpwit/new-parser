// The guide, step 6: a whole program. The sketch has the hands (a sensor, a
// lamp), the script decides. Its function step() is called again and again
// with executeOnly(), so that the script's variables keep their values.
//
// What it prints on the Serial Monitor (115200):
//
//      lamp off
//   light 100
//   light 70
//   light 50
//   light 38
//   light 30
//      lamp ON
//   light 20
//   light 10
//   light 30
//   light 42
//   light 50
//      lamp off
//   light 70
//   light 100
//   the lamp was switched 2 times

#include "script_executable.h"
#include "binding.h"

const int LED_PIN = 2;

int light = 100;            // what the light sensor reads; the sketch keeps it up to date
int threshold = 40;         // a setting

void lamp(int on)
{
   digitalWrite(LED_PIN, on);
   Serial.printf("   lamp %s\n", on ? "ON" : "off");
}

char script[] = R"EOF(
int lampOn = 0;
int switches = 0;

void start()
{
   lampOn = 0;
   switches = 0;
   lamp(0);
}

void step()
{
   if (lampOn == 0 && light < threshold - 5)
   {
      lampOn = 1;
      switches++;
      lamp(1);
   }
   if (lampOn == 1 && light > threshold + 5)
   {
      lampOn = 0;
      switches++;
      lamp(0);
   }
}

int count()
{
   return switches;
}
)EOF";

ScriptExecutable *brain = NULL;

void setup()
{
   Serial.begin(115200);
   pinMode(LED_PIN, OUTPUT);

   bindVariable((char *)"int", (char *)"light", NULL, (void *)&light);
   bindVariable((char *)"int", (char *)"threshold", NULL, (void *)&threshold);
   bindFunction((char *)"void", (char *)"lamp", (char *)"int on", (void *)lamp);

   static ScriptExecutable exec = parseScript(script);
   if (!exec.isExeExists())
   {
      showCompileError();
      return;
   }
   brain = &exec;
   brain->execute("start");          // once: the script's variables are set up
}

void loop()
{
   static int minute = 0;
   if (brain == NULL || minute >= 12)
   {
      return;
   }
   // the evening comes, then the morning (a real sketch would read a sensor)
   const int evening[12] = {100, 70, 50, 38, 30, 20, 10, 30, 42, 50, 70, 100};
   light = evening[minute];
   Serial.printf("light %d\n", light);

   brain->executeOnly("step");       // each time: the script goes on from where it was

   minute++;
   if (minute == 12)
   {
      int32_t result = 0;
      brain->executeOnly("count", &result);
      Serial.printf("the lamp was switched %d times\n", (int)result);
   }
   delay(200);
}
