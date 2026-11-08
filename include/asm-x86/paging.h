#ifndef __KERNEL_PAGING_H
#define __KERNEL_PAGING_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define PAGING_CACHE_DISABLED  0b00010000
#define PAGING_WRITE_THROUGH   0b00001000
#define PAGING_ACCESS_FROM_ALL 0b00000100
#define PAGING_IS_WRITEABLE    0b00000010
#define PAGING_IS_PRESENT      0b00000001

#define PAGING_TOTAL_ENTRIES_PER_TABLE 1024

#define PAGE_SHIFT	12
#define PAGE_SIZE	(1 << PAGE_SHIFT)
#define PAGE_MASK	(~(PAGE_SIZE-1))

#define _ALIGN_UP(addr)	\
	( (typeof(addr))( ((uintptr_t)(addr) + (PAGE_SIZE-1)) & PAGE_MASK) )
#define _ALIGN_DOWN(addr)	\
	( (typeof(addr))( ((uintptr_t)(addr)) & PAGE_MASK) )
#define PAGE_ALIGN(addr)	_ALIGN_UP(addr)
#define PAGE_ALIGN_DOWN(addr)   _ALIGN_DOWN(addr)

typedef uint32_t* pgd_t;

extern void enable_paging();

pgd_t paging_new_pgd(uint8_t flag);
void paging_free_pgd(pgd_t pgd);

void paging_switch(pgd_t pgd);

int paging_map_to(pgd_t pgd, void *virt, void *phys, void *phys_end, int flags);

uint32_t paging_get(pgd_t pgd, void *virt);
int paging_set(pgd_t pgd, void *virtual, uint32_t val);

void *paging_get_physical_address(pgd_t pgd, void *virt);

#endif