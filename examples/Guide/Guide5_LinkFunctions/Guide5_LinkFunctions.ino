// The guide, step 5: three functions of the sketch linked to the script with
// bindFunction(). The script reads a "sensor", switches a lamp and waits.
//
// What it prints on the Serial Monitor (115200):
//
//   temperature 18
//      lamp off
//   temperature 19
//      lamp off
//   temperature 20
//      lamp off
//   temperature 21
//      lamp on
//   temperature 22
//      lamp on
//   temperature 23
//      lamp on

#include "script_executable.h"
#include "binding.h"

const int LED_PIN = 2;

int readTemperature()            // a sensor would be read here
{
   static int degrees = 18;
   return degrees++;
}

void lamp(int on)
{
   digitalWrite(LED_PIN, on);
   Serial.printf("   lamp %s\n", on ? "on" : "off");
}

void waitMs(int ms)
{
   delay(ms);
}

char script[] = R"EOF(
void main()
{
   for (int i = 0; i < 6; i++)
   {
      int t = temperature();
      printfln("temperature %d", t);
      if (t > 20)
      {
         lamp(1);
      }
      else
      {
         lamp(0);
      }
      wait(200);
   }
}
)EOF";

void setup()
{
   Serial.begin(115200);
   pinMode(LED_PIN, OUTPUT);

   bindFunction((char *)"int", (char *)"temperature", NULL, (void *)readTemperature);
   bindFunction((char *)"void", (char *)"lamp", (char *)"int on", (void *)lamp);
   bindFunction((char *)"void", (char *)"wait", (char *)"int ms", (void *)waitMs);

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
