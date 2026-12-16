// A script's own tasks: see script_tasks.h.
#include "script_tasks.h"
#include "asm_execute.h"
#include "asm_types.h"
#include "binding.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

void (*scriptTaskWaitHook)(executable *ex) = NULL;

#if defined(ESP32) || defined(ARDUINO_ARCH_ESP32) || defined(ESP_PLATFORM)
#define SCRIPT_TASKS_FREERTOS 1
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#endif

// _handle_ is the executable's address, or its ScriptExecutable's, whose
// only data member is the executable, at offset 0 (asm_execute.cpp's
// fillHandleWord()).
static executable *executableOf(uint32_t handle) { return (executable *)(uintptr_t)handle; }

#ifdef SCRIPT_TASKS_FREERTOS

namespace
{
enum SlotState : uint8_t
{
    slotFree,    // never used, or its task is gone
    slotRunning, // its task runs the function
};

struct Slot
{
    TaskHandle_t handle = NULL;
    // what the task's own entries into the script come back to on a
    // safe_mode error (scriptUnwindSlot())
    void *unwind = NULL;
    volatile SlotState state = slotFree;
    // given once when the task has returned or was stopped: waitTask()
    SemaphoreHandle_t done = NULL;
    // counts the slot's uses: a task number is generation * SCRIPT_TASKS_MAX + slot,
    // so a number of a task that ended does not name the slot's next one
    uint16_t generation = 0;
    char name[48];
    int32_t arg = 0;
    executable *ex = NULL;
};

// lock(n): a binary semaphore and who holds it, so that the locks of a
// stopped task can be given back for it (a FreeRTOS mutex can only be given
// by its holder, and deleting one others wait for is not allowed).
struct ScriptLock
{
    SemaphoreHandle_t sem = NULL;
    TaskHandle_t holder = NULL;
    int depth = 0; // lock() of a lock the task holds already: recursive
};

struct ScriptTasks
{
    portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
    Slot slots[SCRIPT_TASKS_MAX];
    ScriptLock locks[SCRIPT_TASK_LOCKS];
};
} // namespace

static ScriptTasks *tasksOf(executable *ex, bool create)
{
    if (ex == NULL)
        return NULL;
    if (ex->tasks == NULL && create)
    {
        ScriptTasks *t = new ScriptTasks();
        for (int i = 0; i < SCRIPT_TASKS_MAX; i++)
            t->slots[i].done = xSemaphoreCreateBinary();
        for (int i = 0; i < SCRIPT_TASK_LOCKS; i++)
        {
            t->locks[i].sem = xSemaphoreCreateBinary();
            xSemaphoreGive(t->locks[i].sem); // free
        }
        ex->tasks = t;
    }
    return (ScriptTasks *)ex->tasks;
}

static Slot *currentSlot(executable *ex)
{
    ScriptTasks *t = tasksOf(ex, false);
    if (t == NULL)
        return NULL;
    TaskHandle_t me = xTaskGetCurrentTaskHandle();
    for (int i = 0; i < SCRIPT_TASKS_MAX; i++)
        if (t->slots[i].state == slotRunning && t->slots[i].handle == me)
            return &t->slots[i];
    return NULL;
}

void **scriptUnwindSlot(executable *ex)
{
    Slot *s = currentSlot(ex);
    return s != NULL ? &s->unwind : &ex->runtimeUnwind;
}

bool scriptInTask(executable *ex) { return currentSlot(ex) != NULL; }

// The task: the function, then the slot back. Deleted by itself, or by
// stopTask()/scriptTasksStopAll() while it runs.
static void taskEntry(void *param)
{
    Slot *s = (Slot *)param;
    ScriptTasks *t = (ScriptTasks *)s->ex->tasks;
    int32_t arg = s->arg;
    // false when a safe_mode error abandoned it: reported already
    (void)callFunction(s->ex, s->name, &arg, 1, NULL);
    portENTER_CRITICAL(&t->lock);
    s->handle = NULL;
    s->unwind = NULL;
    s->state = slotFree;
    portEXIT_CRITICAL(&t->lock);
    xSemaphoreGive(s->done);
    vTaskDelete(NULL);
}

static Slot *slotOf(ScriptTasks *t, int id)
{
    if (t == NULL || id < 0)
        return NULL;
    Slot *s = &t->slots[id % SCRIPT_TASKS_MAX];
    return s->generation == (uint16_t)(id / SCRIPT_TASKS_MAX) ? s : NULL;
}

// The locks a task held, given back for it: it was stopped, or main() is
// over (NULL: every lock).
static void releaseLocksOf(ScriptTasks *t, TaskHandle_t task)
{
    for (int i = 0; i < SCRIPT_TASK_LOCKS; i++)
    {
        ScriptLock *l = &t->locks[i];
        portENTER_CRITICAL(&t->lock);
        bool held = l->depth > 0 && (task == NULL || l->holder == task);
        if (held)
        {
            l->holder = NULL;
            l->depth = 0;
        }
        portEXIT_CRITICAL(&t->lock);
        if (held)
            xSemaphoreGive(l->sem);
    }
}

// Stops the slot's task if it still runs. true if it did.
static bool stopSlot(ScriptTasks *t, Slot *s)
{
    portENTER_CRITICAL(&t->lock);
    TaskHandle_t task = s->state == slotRunning ? s->handle : NULL;
    if (task != NULL)
    {
        s->handle = NULL;
        s->unwind = NULL;
        s->state = slotFree;
    }
    portEXIT_CRITICAL(&t->lock);
    if (task == NULL)
        return false;
    if (task == xTaskGetCurrentTaskHandle())
    {
        // stopTask() of itself: as if it had returned
        releaseLocksOf(t, task);
        xSemaphoreGive(s->done);
        vTaskDelete(NULL);
    }
    vTaskDelete(task);
    releaseLocksOf(t, task);
    xSemaphoreGive(s->done);
    return true;
}

void scriptTasksStopAll(executable *ex)
{
    ScriptTasks *t = tasksOf(ex, false);
    if (t == NULL)
        return;
    for (int i = 0; i < SCRIPT_TASKS_MAX; i++)
        stopSlot(t, &t->slots[i]);
    // a lock main() left taken: free for the next run
    releaseLocksOf(t, NULL);
}

void scriptTasksFree(executable *ex)
{
    ScriptTasks *t = tasksOf(ex, false);
    if (t == NULL)
        return;
    scriptTasksStopAll(ex);
    for (int i = 0; i < SCRIPT_TASKS_MAX; i++)
        if (t->slots[i].done != NULL)
            vSemaphoreDelete(t->slots[i].done);
    for (int i = 0; i < SCRIPT_TASK_LOCKS; i++)
        if (t->locks[i].sem != NULL)
            vSemaphoreDelete(t->locks[i].sem);
    delete t;
    ex->tasks = NULL;
}

// startTask(f, arg) / startTaskOn(f, arg, core, priority, stack): the task's
// number, or -1 (no such function, all the slots taken, no memory).
static int32_t artiStartTaskOn(char *name, int32_t arg, int32_t core, int32_t priority, int32_t stack,
                               uint32_t handle)
{
    executable *ex = executableOf(handle);
    if (ex == NULL || name == NULL || scriptFunctionArgs(ex, name) != 1)
    {
        printf("startTask: no function void %s(int) in the script\r\n", name != NULL ? name : "?");
        return -1;
    }
    ScriptTasks *t = tasksOf(ex, true);
    if (stack < SCRIPT_TASK_MIN_STACK)
        stack = SCRIPT_TASK_MIN_STACK;
    if (stack > SCRIPT_TASK_MAX_STACK)
        stack = SCRIPT_TASK_MAX_STACK;
    if (priority < 0)
        priority = 0;
    if (priority > configMAX_PRIORITIES - 1)
        priority = configMAX_PRIORITIES - 1;
    const BaseType_t onCore = core == 0 || core == 1 ? (BaseType_t)core : tskNO_AFFINITY;

    Slot *s = NULL;
    portENTER_CRITICAL(&t->lock);
    for (int i = 0; i < SCRIPT_TASKS_MAX && s == NULL; i++)
        if (t->slots[i].state == slotFree && t->slots[i].handle == NULL)
        {
            s = &t->slots[i];
            s->state = slotRunning; // taken
            s->generation++;
        }
    portEXIT_CRITICAL(&t->lock);
    if (s == NULL)
    {
        printf("startTask: %d tasks run already\r\n", SCRIPT_TASKS_MAX);
        return -1;
    }
    strncpy(s->name, name, sizeof(s->name) - 1);
    s->name[sizeof(s->name) - 1] = 0;
    s->arg = arg;
    s->ex = ex;
    s->unwind = NULL;
    (void)xSemaphoreTake(s->done, 0); // a give left from the slot's last task
    const int id = s->generation * SCRIPT_TASKS_MAX + (int)(s - t->slots);
    // xTaskCreatePinnedToCore() stores the handle before the task can run,
    // so the task finds its slot (scriptUnwindSlot()) from its first entry.
    if (xTaskCreatePinnedToCore(taskEntry, s->name, (uint32_t)stack, s, (UBaseType_t)priority, &s->handle,
                                onCore) != pdPASS)
    {
        portENTER_CRITICAL(&t->lock);
        s->handle = NULL;
        s->state = slotFree;
        portEXIT_CRITICAL(&t->lock);
        printf("startTask: no memory for a %d-byte task\r\n", (int)stack);
        return -1;
    }
    return id;
}

// waitTask(t): until task t has returned or was stopped
static void artiWaitTask(int32_t id, uint32_t handle)
{
    executable *ex = executableOf(handle);
    ScriptTasks *t = tasksOf(ex, false);
    Slot *s = slotOf(t, id);
    if (s == NULL)
        return;
    while (s->state == slotRunning && s->generation == (uint16_t)(id / SCRIPT_TASKS_MAX))
    {
        if (xSemaphoreTake(s->done, pdMS_TO_TICKS(10)) == pdTRUE)
        {
            xSemaphoreGive(s->done); // for another waitTask() of the same task
            break;
        }
        if (scriptTaskWaitHook != NULL)
            scriptTaskWaitHook(ex);
    }
}

// taskRunning(t): 1 while task t runs
static int32_t artiTaskRunning(int32_t id, uint32_t handle)
{
    Slot *s = slotOf(tasksOf(executableOf(handle), false), id);
    return s != NULL && s->state == slotRunning ? 1 : 0;
}

// stopTask(t): stops task t at once (it may be in the middle of anything)
static void artiStopTask(int32_t id, uint32_t handle)
{
    ScriptTasks *t = tasksOf(executableOf(handle), false);
    Slot *s = slotOf(t, id);
    if (s != NULL)
        stopSlot(t, s);
}

// lock(n) / unlock(n): n from 0 to 7. A task may take a lock it holds
// again, and gives it back as many times. unlock() of a lock the task does
// not hold does nothing.
static void artiLock(int32_t n, uint32_t handle)
{
    ScriptTasks *t = tasksOf(executableOf(handle), true);
    if (t == NULL || n < 0 || n >= SCRIPT_TASK_LOCKS)
        return;
    ScriptLock *l = &t->locks[n];
    TaskHandle_t me = xTaskGetCurrentTaskHandle();
    portENTER_CRITICAL(&t->lock);
    bool mine = l->depth > 0 && l->holder == me;
    if (mine)
        l->depth++;
    portEXIT_CRITICAL(&t->lock);
    if (mine)
        return;
    (void)xSemaphoreTake(l->sem, portMAX_DELAY);
    portENTER_CRITICAL(&t->lock);
    l->holder = me;
    l->depth = 1;
    portEXIT_CRITICAL(&t->lock);
}

static void artiUnlock(int32_t n, uint32_t handle)
{
    ScriptTasks *t = tasksOf(executableOf(handle), false);
    if (t == NULL || n < 0 || n >= SCRIPT_TASK_LOCKS)
        return;
    ScriptLock *l = &t->locks[n];
    portENTER_CRITICAL(&t->lock);
    bool give = l->depth > 0 && l->holder == xTaskGetCurrentTaskHandle() && --l->depth == 0;
    if (give)
        l->holder = NULL;
    portEXIT_CRITICAL(&t->lock);
    if (give)
        xSemaphoreGive(l->sem);
}

#else // no FreeRTOS: no tasks

void **scriptUnwindSlot(executable *ex) { return &ex->runtimeUnwind; }
bool scriptInTask(executable *ex)
{
    (void)ex;
    return false;
}
void scriptTasksStopAll(executable *ex) { (void)ex; }
void scriptTasksFree(executable *ex) { (void)ex; }

static int32_t artiStartTaskOn(char *name, int32_t arg, int32_t core, int32_t priority, int32_t stack,
                               uint32_t handle)
{
    (void)arg, (void)core, (void)priority, (void)stack, (void)handle;
    printf("startTask(%s): no tasks on this platform\r\n", name != NULL ? name : "?");
    return -1;
}
static void artiWaitTask(int32_t id, uint32_t handle) { (void)id, (void)handle; }
static int32_t artiTaskRunning(int32_t id, uint32_t handle)
{
    (void)id, (void)handle;
    return 0;
}
static void artiStopTask(int32_t id, uint32_t handle) { (void)id, (void)handle; }
static void artiLock(int32_t n, uint32_t handle) { (void)n, (void)handle; }
static void artiUnlock(int32_t n, uint32_t handle) { (void)n, (void)handle; }

#endif

void *scriptCurrentUnwind(executable *ex) { return ex != NULL ? *scriptUnwindSlot(ex) : NULL; }

// waitTask(t), taskRunning(t), stopTask(t), lock(n), unlock(n): one
// built-in, the operation as its first argument (SCRIPT_TASK_OP_...), so
// that they take one binding, not five: every binding's declaration stays
// in memory during each compile.
static int32_t artiTaskOp(int32_t op, int32_t value, uint32_t handle)
{
    switch (op)
    {
    case SCRIPT_TASK_OP_WAIT:
        artiWaitTask(value, handle);
        return 0;
    case SCRIPT_TASK_OP_RUNNING:
        return artiTaskRunning(value, handle);
    case SCRIPT_TASK_OP_STOP:
        artiStopTask(value, handle);
        return 0;
    case SCRIPT_TASK_OP_LOCK:
        artiLock(value, handle);
        return 0;
    case SCRIPT_TASK_OP_UNLOCK:
        artiUnlock(value, handle);
        return 0;
    }
    return 0;
}

void registerScriptTaskBuiltins()
{
    // as registerBuiltinRuntimeFunctions(): a host's own binding first
    if (findLink((char *)"__startTaskOn", function) < 0)
        bindFunction((char *)"int", (char *)"__startTaskOn", (char *)"char*,int,int,int,int,uint32_t",
                     (void *)artiStartTaskOn);
    if (findLink((char *)"__taskOp", function) < 0)
        bindFunction((char *)"int", (char *)"__taskOp", (char *)"int,int,uint32_t", (void *)artiTaskOp);
}
