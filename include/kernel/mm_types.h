#ifndef __KERNEL_MM_TYPES_H
#define __KERNEL_MM_TYPES_H

#include "config.h"

#include "asm-x86/paging.h"

struct vm_area_struct {
	void *ptr;
	size_t size;
	struct list_head list;
};

struct mm_struct {
	pgd_t pgd;
	struct list_head vmas_list;
	char exe_path[KERNEL_MAX_PATH];
	struct elf_file *elf_file;
};

#endif