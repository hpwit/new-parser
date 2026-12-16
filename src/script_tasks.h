#pragma once
#ifndef __SCRIPT_TASKS__
#define __SCRIPT_TASKS__
// A script's own tasks: functions of the script started as FreeRTOS tasks
// from the script itself.
//
//   void worker(int id) { ... }
//   int t = startTask(worker, 1);                 // core any, priority 1, 8 KB
//   int u = startTaskOn(worker, 2, 1, 2, 4096);   // arg, core, priority, stack
//   waitTask(t); taskRunning(u); stopTask(u);
//   lock(0); ... unlock(0);                       // locks 0..7
//
// The parser (parser.cpp's rewriteTaskCall()) turns these calls into two
// built-ins, __startTaskOn("f", arg, core, priority, stack, _handle_) and
// __taskOp(op, value, _handle_): the function by its name, and the script's
// own _handle_ word, through which each built-in finds the executable it
// belongs to. A task function is `void f(int)`, checked at
// compile time. Globals are shared by all the script's tasks; each task has
// its own stack.
//
// At most SCRIPT_TASKS_MAX tasks of one script run at the same time. They
// all stop when main() returns (or is abandoned by a safe_mode error or a
// host's stop), when ScriptExecutable::kill() runs, and before the
// executable is freed: no task outlives its script. A safe_mode error in a
// task ends that task only (each task has its own unwind point, see
// scriptUnwindSlot()).
//
// Only on the ESP32 (FreeRTOS). Elsewhere (the host tests) startTask()
// returns -1 and the others do nothing.

#include <stdint.h>
#include <stddef.h>

#define SCRIPT_TASKS_MAX 8
#define SCRIPT_TASK_LOCKS 8
// startTask()'s defaults, and startTaskOn()'s limits
#define SCRIPT_TASK_DEFAULT_STACK 8192
#define SCRIPT_TASK_MIN_STACK 2048
#define SCRIPT_TASK_MAX_STACK 65536
#define SCRIPT_TASK_ANY_CORE 255

struct executable;

// Where the current task keeps its unwind point for this script: the
// script task's own when the caller is one of the script's tasks,
// otherwise ex->runtimeUnwind (the host's entries: main(), callbacks).
// asm_execute.cpp's enterScript() arms it; safeModeError() and a host's
// own stop (a longjmp to it) use it through scriptCurrentUnwind().
void **scriptUnwindSlot(executable *ex);
// The jmp_buf * to longjmp() to, to abandon what the current task is
// running of this script (NULL: nothing to come back to).
void *scriptCurrentUnwind(executable *ex);
// true when the caller is one of the script's tasks
bool scriptInTask(executable *ex);

// Stops every task of the script (and frees nothing else): main() returned,
// or the host is stopping the script. Not from one of the script's tasks.
void scriptTasksStopAll(executable *ex);
// scriptTasksStopAll(), then frees the tasks' table: freeExecutable().
void scriptTasksFree(executable *ex);

// A host's own threads, for a host where FreeRTOS's tasks are not the
// script's to create and delete (SolarOS's native modules: LiveScript).
// With one, a task asked to stop -- stopTask(), the end of main() -- ends at
// the next call of a host function that checks scriptTaskStopRequested()
// and then longjmp()s to scriptCurrentUnwind(); waitTask() and lock() wait a
// millisecond at a time, calling scriptTaskWaitHook (where the host makes
// that check). Set it once, before any script runs.
struct ScriptTaskPort
{
    // runs entry(arg) on a thread of its own; NULL: could not. core: 0, 1,
    // or -1 for any.
    void *(*start)(void (*entry)(void *arg), void *arg, uint32_t stackBytes, int priority, int core);
    // waits until that thread's entry has returned, and frees the thread
    void (*join)(void *thread);
    // the arg start() gave the calling thread's entry, NULL on other threads
    void *(*current)(void);
    void (*sleep)(uint32_t ms);
    // Optional: memory for the task table, whose words the tasks use
    // atomically. On the ESP32-S3 atomic instructions need internal RAM: a
    // host whose heap is PSRAM gives internal RAM here. NULL: the heap.
    void *(*allocShared)(size_t bytes);
    void (*freeShared)(void *p);
    // Optional: the host's mutexes for lock(n) / unlock(n) (lock(): blocks;
    // they are given back on the thread that took them). NULL: atomics.
    void *(*mutexCreate)(void);
    void (*mutexLock)(void *m);
    void (*mutexUnlock)(void *m);
    void (*mutexDestroy)(void *m);
};
void scriptSetTaskPort(const ScriptTaskPort *port);

// true when the calling thread is one of the script's tasks and was asked
// to stop (only with a ScriptTaskPort: FreeRTOS's tasks are deleted)
bool scriptTaskStopRequested(executable *ex);

// Called about every 10 ms while waitTask() waits, from the waiting task:
// a host can stop the script there (e.g. longjmp to scriptCurrentUnwind()
// on Ctrl+C). NULL: none.
extern void (*scriptTaskWaitHook)(executable *ex);

// __taskOp(op, value, _handle_)'s operations: what waitTask(),
// taskRunning(), stopTask(), lock() and unlock() become
#define SCRIPT_TASK_OP_WAIT 1
#define SCRIPT_TASK_OP_RUNNING 2
#define SCRIPT_TASK_OP_STOP 3
#define SCRIPT_TASK_OP_LOCK 4
#define SCRIPT_TASK_OP_UNLOCK 5

// Binds __startTaskOn and __taskOp (runtime_functions.cpp's
// registerBuiltinRuntimeFunctions()).
void registerScriptTaskBuiltins();

#endif
