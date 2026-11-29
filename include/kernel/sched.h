#ifndef __KERNEL_SCHED_H
#define __KERNEL_SCHED_H

#include "asm-x86/paging.h"
#include "asm-x86/thread_info.h"
#include "asm-x86/processor.h"

#include "kernel/sched.h"
#include "kernel/config.h"
#include "kernel/list.h"
#include "kernel/mm_types.h"

struct interrupt_frame;

struct command_argument {
	char argument[512];
	struct command_argument *next;
};

struct task_argument {
	int argc;
	char **argv;
};

struct sched_entity {
	struct list_head node;
};

union thread_union {
	struct thread_info thread_info;
	unsigned long stack[THREAD_SIZE/sizeof(long)];
};

struct task_struct {

	uint16_t id;

	void *stack;

	struct mm_struct *mm;

	struct thread_struct thread;

	struct sched_entity se;

	struct keyboard_buffer {
		char buffer[KERNEL_KEYBOARD_BUFFER_SIZE];
		int head;
		int tail;
		int size;
	} keyboard;

	struct task_argument argument;

	int res;
};

struct task_struct *task_get(int pid);
struct task_struct *task_current();

int task_switch(struct task_struct *task);
void task_next();
int task_page();
int task_run_first_ever_task();
int task_load(struct task_struct **tsk, char *filename);
void task_terminate(struct task_struct *tsk);

void *task_malloc(struct task_struct *tsk, size_t size);
void task_free(struct task_struct *tsk, void *ptr);
void task_get_argument(struct task_struct *tsk, int *argc, char ***argv);
int task_inject_argument(struct task_struct *tsk, struct command_argument *root_argument);

void task_current_save_state(struct interrupt_frame *frame);
int copy_string_from_task(struct task_struct *tsk, void *virtual, void *phys, int max);
void *task_get_stack_item(struct task_struct *tsk, int index);
void *task_virtual_addr_to_physical(struct task_struct *task, void *virtual_addr);

#endif