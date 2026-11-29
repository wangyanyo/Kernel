#ifndef __KERNEL_INIT_TASK_H
#define __KERNEL_INIT_TASK_H

#include "asm-x86/thread_info.h"

#include "kernel/list.h"

// Linux内核在编译期间创建了一个初始页表，目前先打桩为0
#define swapper_pg_dir 0

#define INIT_MM(name) {						\
	.pgd		= swapper_pg_dir,			\
	.vmas_list	= LIST_HEAD_INIT(name.vmas_list),	\
	.exe_path	= "",					\
	.elf_file	= NULL,					\
}

#define INIT_THREAD  {						\
	.esp = sizeof(init_stack) + (long)&init_stack,		\
}

#define INIT_TASK(tsk)			\
{					\
	.id 	= 0,			\
	.stack	= &init_thread_info,	\
	.mm	= &init_mm,		\
	.thread	= INIT_THREAD		\
}

#endif