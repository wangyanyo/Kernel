#include "asm-x86/thread_info.h"
#include "asm-x86/processor.h"

#include "kernel/init_task.h"
#include "kernel/sched.h"
#include "kernel/mm_types.h"

extern struct task_struct init_task;

struct mm_struct init_mm = INIT_MM(init_mm);

union thread_union init_thread_union = { INIT_THREAD_INFO(init_task) }; 

struct task_struct init_task = INIT_TASK(init_task);