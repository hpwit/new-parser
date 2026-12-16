// A script's own tasks (script_tasks.h) end to end, meant to run as a real
// ESP32 application under QEMU's esp32 machine (see ../run.sh) -- or on a
// board. The script is compiled on the (emulated) chip and starts FreeRTOS
// tasks of its own functions: startTask(), startTaskOn(), waitTask(),
// taskRunning(), stopTask(), lock(), unlock().
//
// Prints one "ok"/"FAIL" line per check, then "RESULT PASS" or
// "RESULT FAIL".
#include "script_executable.h"
#include "runtime_functions.h"
#include "binding.h"
#include <string.h>

// written by the script's tasks: the host sees them run and stop
static volatile int g_ticks = 0;
static volatile int g_progress = 0;
static int g_hookCalls = 0;

static void scriptDelay(uint32_t ms) { vTaskDelay(pdMS_TO_TICKS(ms ? ms : 1)); }

char taskScript[] = R"EOF(
safe_mode
external int ticks;
external int progress;
external void delay(uint32_t ms);
int counter;
int buf[4];
int ids[9];

// n times counter + 1, under lock 0
void adder(int n)
{
   for (int i = 0; i < n; i++)
   {
      lock(0);
      counter = counter + 1;
      unlock(0);
   }
}

// until stopped
void forever(int k)
{
   while (true)
   {
      ticks = ticks + 1;
      delay(1);
   }
}

// takes lock 1 and keeps it
void holder(int k)
{
   lock(1);
   while (true)
   {
      ticks = ticks + 1;
      delay(1);
   }
}

// a safe_mode error: buf has 4 elements
void bad(int k)
{
   for (int i = 0; i < 10; i++)
      buf[i] = i;
   progress = 99;
}

int twoCores()
{
   counter = 0;
   int a = startTaskOn(adder, 20000, 0, 1, 4096);
   int b = startTaskOn(adder, 20000, 1, 1, 4096);
   waitTask(a);
   waitTask(b);
   return counter;
}

int runningAfterWait()
{
   int t = startTask(adder, 10);
   waitTask(t);
   return taskRunning(t);
}

int startForever()
{
   return startTask(forever, 0);
}

int isRunning(int t)
{
   return taskRunning(t);
}

void stop(int t)
{
   stopTask(t);
}

int lockAfterStop()
{
   int t = startTask(holder, 0);
   delay(50);
   stopTask(t);
   lock(1);
   unlock(1);
   return 1;
}

int badTask()
{
   progress = 0;
   int t = startTask(bad, 0);
   waitTask(t);
   return taskRunning(t) + 10;
}

int tooMany()
{
   for (int i = 0; i < 8; i++)
      ids[i] = startTask(forever, 0);
   int ninth = startTask(forever, 0);
   for (int i = 0; i < 8; i++)
      stopTask(ids[i]);
   return ninth;
}

// the same work twice: one after the other, or one half on each core
int halves[2];
void work(int half)
{
   int s = 0;
   for (int i = 0; i < 400000; i++)
      s = s + (i * half) % 7;
   halves[half] = s;
}

int oneCore()
{
   work(0);
   work(1);
   return halves[0] + halves[1];
}

int splitCores()
{
   // core 0: Arduino's setup() (the caller) runs on core 1
   int t = startTaskOn(work, 1, 0, 1, 4096);
   work(0);
   waitTask(t);
   return halves[0] + halves[1];
}

int main()
{
   int t = startTask(forever, 0);
   delay(30);
   return t;
}
)EOF";

static int g_failed = 0;

static void check(bool ok, const char *what)
{
   printf("%s %s\n", ok ? "ok  " : "FAIL", what);
   if (!ok)
      g_failed++;
}

static void onError(const runtime_error_struct *e)
{
   g_hookCalls++;
   printf("     runtime error: %s[%d] (size %u)\n", e->array, (int)e->index, (unsigned)e->size);
}

// ticks keeps growing over `ms`
static bool ticking(int ms)
{
   int before = g_ticks;
   vTaskDelay(pdMS_TO_TICKS(ms));
   return g_ticks > before;
}

void setup()
{
   Serial.begin(115200);
   delay(200);
   printf("START script tasks test\n");

   bindVariable((char *)"int", (char *)"ticks", NULL, (void *)&g_ticks);
   bindVariable((char *)"int", (char *)"progress", NULL, (void *)&g_progress);
   bindFunction((char *)"void", (char *)"delay", (char *)"uint32_t", (void *)scriptDelay);
   onScriptRuntimeError = onError;

   static ScriptExecutable s = parseScript(taskScript);
   check(s.isExeExists(), "the script with tasks compiles and loads");
   if (!s.isExeExists())
   {
      printf("RESULT FAIL\n");
      return;
   }
   int32_t r = 0;

   bool done = s.execute("twoCores", &r);
   check(done && r == 40000, "two tasks on two cores, 20000 locked additions each: 40000");
   if (r != 40000)
      printf("     counter %d\n", (int)r);

   done = s.execute("runningAfterWait", &r);
   check(done && r == 0, "after waitTask(t), taskRunning(t) is 0");

   int32_t t = -1;
   s.execute("startForever", &t);
   check(t >= 0, "startTask() gives a task number");
   check(ticking(100), "a task left running by a function (not main) keeps running");
   s.execute("isRunning", &t, 1, &r);
   check(r == 1, "taskRunning() is 1 while it runs");
   s.execute("stop", &t, 1, NULL);
   vTaskDelay(pdMS_TO_TICKS(20));
   check(!ticking(100), "stopTask() stops it");
   s.execute("isRunning", &t, 1, &r);
   check(r == 0, "taskRunning() is 0 after stopTask()");

   done = s.execute("lockAfterStop", &r);
   check(done && r == 1, "a lock held by a stopped task is given back (lock() does not block)");

   int before = g_hookCalls;
   done = s.execute("badTask", &r);
   check(done && r == 10, "a safe_mode error in a task ends that task only: the caller goes on");
   check(g_progress == 0, "nothing after the task's failed write ran");
   check(g_hookCalls == before + 1, "the task's error is reported once");

   done = s.execute("tooMany", &r);
   check(done && r == -1, "a ninth task at once: startTask() gives -1");
   vTaskDelay(pdMS_TO_TICKS(20));
   check(!ticking(100), "the eight tasks were stopped");

   done = s.execute("main", &r);
   check(done && r >= 0, "main() started a task");
   vTaskDelay(pdMS_TO_TICKS(20));
   check(!ticking(100), "main() returned: the task it left running was stopped");

   done = s.execute("twoCores", &r);
   check(done && r == 40000, "tasks start again after main() ended: 40000");

   // informational: the work split over the two cores
   int32_t a = 0, b = 0;
   uint32_t t0 = millis();
   s.execute("oneCore", &a);
   uint32_t t1 = millis();
   s.execute("splitCores", &b);
   uint32_t t2 = millis();
   check(a == b, "the work gives the same result on one core and split over two");
   printf("     one core: %u ms, split over two cores: %u ms\n", (unsigned)(t1 - t0), (unsigned)(t2 - t1));

   s.execute("startForever", &t);
   check(ticking(50), "a task runs while the script is freed...");
   s.free();
   vTaskDelay(pdMS_TO_TICKS(20));
   check(!ticking(100), "...and is stopped before the script's code goes");

   printf("RESULT %s\n", g_failed == 0 ? "PASS" : "FAIL");
}

void loop()
{
   vTaskDelay(pdMS_TO_TICKS(1000));
}
