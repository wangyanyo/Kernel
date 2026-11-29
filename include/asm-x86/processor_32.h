#ifndef __ASM_PROCESSOR_H
#define __ASM_PROCESSOR_H

#include <stddef.h>
#include <stdint.h>

struct thread_struct {
	uint32_t edi;
	uint32_t esi;
	uint32_t ebp;
	uint32_t ebx;
	uint32_t edx;
	uint32_t ecx;
	uint32_t eax;

	uint32_t ip;
	uint32_t cs;
	uint32_t flags;
	uint32_t esp;
	uint32_t ss;
};

#endif