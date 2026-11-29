#ifndef __ASM_THREAD_H
#define __ASM_THREAD_H

#define THREAD_SIZE (8192)

struct thread_info {
	struct task_struct *task;
};

#define INIT_THREAD_INFO(tsk) 	\
{				\
	.task = &tsk,		\
}

#define init_thread_info	(init_thread_union.thread_info)
#define init_stack	 	(init_thread_union.stack)

#endif