#include "asm-x86/paging.h"

#include "kernel/config.h"
#include "kernel/status.h"
#include "kernel/kheap.h"

extern void paging_load_pgd(uint32_t *directory);

static pgd_t current_pgd = 0;

static bool paging_is_aligned(void *addr)
{
        return ((unsigned long)addr % PAGE_SIZE == 0);        
}

static int paging_get_indexes(void *virtual, uint32_t *pgd_index, uint32_t *table_index)
{
	if (virtual == NULL || pgd_index == NULL || table_index == NULL || !paging_is_aligned(virtual))
		return -EINVAGS;

	*pgd_index = (unsigned long)virtual / (PAGE_SIZE * PAGING_TOTAL_ENTRIES_PER_TABLE);
	*table_index = ((unsigned long)virtual % (PAGE_SIZE * PAGING_TOTAL_ENTRIES_PER_TABLE)) / PAGE_SIZE;
	return KERNEL_ALL_OK;
}

pgd_t paging_new_pgd(uint8_t flag)
{
	pgd_t pgd = kzalloc(sizeof(uint32_t) * PAGING_TOTAL_ENTRIES_PER_TABLE);
	uint32_t offset = 0;
	for (int i = 0; i < PAGING_TOTAL_ENTRIES_PER_TABLE; ++i) {
		uint32_t *entry = kzalloc(sizeof(uint32_t) * PAGING_TOTAL_ENTRIES_PER_TABLE);
		for (int j = 0; j < PAGING_TOTAL_ENTRIES_PER_TABLE; ++j) {
			entry[j] = (offset + j * PAGE_SIZE) | flag;
		}
		offset += PAGING_TOTAL_ENTRIES_PER_TABLE * PAGE_SIZE;
		pgd[i] = (uint32_t)entry | flag | PAGING_IS_WRITEABLE;
	}
	/* 0~4KB是不可访问的，如果不设置这个的话，访问空指针就变成了合法行为 */
	uint32_t *entry = (uint32_t *)(pgd[0] & PAGE_MASK);
	entry[0] = 0x00;
	return pgd;
}

void paging_free_pgd(pgd_t pgd)
{
	for (int i = 0; i < PAGING_TOTAL_ENTRIES_PER_TABLE; ++i) {
		uint32_t entry = pgd[i];
		uint32_t *table = (uint32_t *)(entry & PAGE_MASK);
		kfree(table);
	}

	kfree(pgd);
}

void paging_switch(pgd_t pgd)
{
        paging_load_pgd(pgd);
        current_pgd = pgd;
}

uint32_t paging_get(pgd_t pgd, void *virt)
{
	uint32_t pgd_index = 0;
	uint32_t table_index = 0;
	paging_get_indexes(virt, &pgd_index, &table_index);

	uint32_t entry = pgd[pgd_index];
	uint32_t *table = (uint32_t *)(entry & PAGE_MASK);
	return table[table_index];
}

int paging_set(pgd_t pgd, void *virtual, uint32_t val)
{
	if(pgd == NULL || !paging_is_aligned(virtual))
		return -EINVAGS;

	uint32_t pgd_index = 0;
	uint32_t table_index = 0;
	int res = paging_get_indexes(virtual, &pgd_index, &table_index);
	if (res != KERNEL_ALL_OK)
		return res;

	uint32_t pgd_entry = pgd[pgd_index];
	uint32_t *table = (uint32_t *)(pgd_entry & PAGE_MASK);
	table[table_index] = val;

	return KERNEL_ALL_OK;
}

static int paging_map_range(pgd_t pgd, void *virt, void *phys, int count, int flags)
{
	int res = 0;
	for (int i = 0; i < count; ++i) {
		res = paging_set(pgd, virt, (uint32_t)phys | flags);
		if (res < 0)
			return res;
		virt += PAGE_SIZE;
		phys += PAGE_SIZE;
	}
	return res;
}

int paging_map_to(pgd_t pgd, void *virt, void *phys, void *phys_end, int flags)
{
	int res = 0;
	if ((uint32_t)virt % PAGE_SIZE) {
		res = -EINVAGS;
		goto out;
	}

	if ((uint32_t)phys % PAGE_SIZE) {
		res = -EINVAGS;
		goto out;
	}

	if ((uint32_t)phys_end % PAGE_SIZE) {
		res = -EINVAGS;
		goto out;
	}

	if ((uint32_t)phys > (uint32_t)phys_end) {
		res = -EINVAGS;
		goto out;
	}

	uint32_t total_bytes = phys_end - phys;
	int total_pages = total_bytes / PAGE_SIZE;
	res = paging_map_range(pgd, virt, phys, total_pages, flags);

out:
	return res;
}

void *paging_get_physical_address(pgd_t pgd, void *virt)
{
	void *virt_addr_new = PAGE_ALIGN_DOWN(virt);
	uint32_t offset = (uint32_t)virt - (uint32_t)virt_addr_new;
	return (void *)((paging_get(pgd, virt_addr_new) & PAGE_MASK) + offset);
}