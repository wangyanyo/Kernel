#include "asm-x86/idt.h"

#include "kernel/sched.h"
#include "kernel/config.h"
#include "kernel/status.h"
#include "kernel/kheap.h"
#include "kernel/file.h"
#include "kernel/string.h"
#include "kernel/elfloader.h"
#include "kernel/print.h"
#include "kernel/kernel.h"
#include "kernel/mm_types.h"

static struct task_struct *tasks[KERNEL_MAX_TASKS] = {};

struct task_struct *current_task = 0;

// 简易调度器，就绪队列为一条链表；调度实体为task_struct->se
LIST_HEAD(ready_queue);

extern void task_return(struct registers* regs);
extern void restore_general_purpose_registers(struct registers* regs);
extern void user_registers();

static struct task_struct *task_get_next()
{
	struct sched_entity *entity = NULL;

	if (list_empty(&ready_queue))
		panic("Kernel panic: no ready_queue exist!");

	entity = list_first_entry(&ready_queue, struct sched_entity, node);
	return container_of(entity, struct task_struct, se);
}

static void task_insert(struct task_struct *tsk)
{
	if (list_empty(&ready_queue))
		current_task = tsk;
	list_add(&tsk->se.node, &ready_queue);
}

static void task_list_remove(struct task_struct *tsk)
{
	list_del_init(&tsk->se.node);
	if (current_task == tsk)
		current_task = task_get_next();
}

static int task_paging_init(struct task_struct *tsk)
{
	struct mm_struct *mm = tsk->mm;
	mm->pgd = paging_new_pgd(PAGING_IS_PRESENT | PAGING_ACCESS_FROM_ALL);
	if (!mm->pgd)
		return -EIO;
	return 0;
}

static void task_paging_free(struct task_struct *tsk)
{
	paging_free_pgd(tsk->mm->pgd);
}

static int task_page_task(struct task_struct *task)
{
	user_registers();
	task_switch(task);
	return 0;
}

static void task_save_state(struct task_struct *tsk, struct interrupt_frame *frame)
{
	tsk->registers.ip = frame->ip;
	tsk->registers.cs = frame->cs;
	tsk->registers.flags = frame->flags;
	tsk->registers.esp = frame->esp;
	tsk->registers.ss = frame->ss;
	tsk->registers.eax = frame->eax;
	tsk->registers.ebp = frame->ebp;
	tsk->registers.ebx = frame->ebx;
	tsk->registers.ecx = frame->ecx;
	tsk->registers.edi = frame->edi;
	tsk->registers.edx = frame->edx;
	tsk->registers.esi = frame->esi;
}

struct task_struct *task_get(int pid)
{
	if (pid < 0 || pid >= KERNEL_MAX_TASKS)
		return NULL;
	
	return tasks[pid];
}

struct task_struct *task_current()
{
	return current_task;
}

int task_switch(struct task_struct *tsk)
{
	current_task = tsk;
	paging_switch(tsk->mm->pgd);
	return 0;
}

void task_next()
{
	struct task_struct* next_task = current_task;
	if (!next_task)
		panic("No more ready_queue!\n");

	task_switch(next_task);
	task_return(&next_task->registers);
}

int task_page()
{
	user_registers();
	task_switch(current_task);
	return 0;
}

int task_run_first_ever_task()
{
	if (!current_task)
		panic("task_run_first_ever_task: No current task exists!\n");

	task_switch(current_task);
	task_return(&current_task->registers);
	return 0;
}

void task_current_save_state(struct interrupt_frame *frame)
{
	if (!task_current())
		panic("No current task to save");
	
	struct task_struct *tsk = task_current();
	task_save_state(tsk, frame);
}

int copy_string_from_task(struct task_struct *tsk, void *virtual, void *phys, int max)
{
	int res = 0;
	struct mm_struct *mm = tsk->mm;

	if (!tsk || !virtual || !phys) {
		res = -EINVAGS;
		goto out;
	}

	if (max < 0 || max > PAGE_SIZE) {
		res = -EINVAGS;
		goto out;
	}

	void *tmp = kzalloc(max);
	if (!tmp) {
		res = -ENOMEM;
		goto out;
	}

	uint32_t old_entry = paging_get(mm->pgd, virtual);
	res = paging_set(mm->pgd, tmp, 
		(uint32_t)tmp | PAGING_IS_WRITEABLE | PAGING_IS_PRESENT | PAGING_ACCESS_FROM_ALL);
	if (res != KERNEL_ALL_OK)
		goto free_out;
	paging_switch(mm->pgd);
	strncpy(tmp, virtual, max);
	kernel_page();

	res = paging_set(mm->pgd, tmp, old_entry);
	if (res != KERNEL_ALL_OK)
		goto free_out;

	strncpy(phys, tmp, max);

free_out:
	kfree(tmp);
out:
	return res;

}

void *task_get_stack_item(struct task_struct *tsk, int index)
{
	void *result = 0;
	uint32_t *sp_ptr = (uint32_t *)tsk->registers.esp;
	task_page_task(tsk);
	result = (void *)sp_ptr[index];
	kernel_page();
	return result;
}

void *task_virtual_addr_to_physical(struct task_struct *tsk, void *virtual_addr)
{
	return paging_get_physical_address(tsk->mm->pgd, virtual_addr);
}

static int task_get_free_slot()
{
	for (int i = 0; i < KERNEL_MAX_TASKS; ++i) {
		if (tasks[i] == NULL)
			return i;
	}
	return -EISTKN;
}

static void task_init(struct task_struct *tsk)
{
	memset(tsk, 0x00, sizeof(struct task_struct));
	INIT_LIST_HEAD(&tsk->se.node);
}

static int task_load_elf(struct task_struct *tsk, char *filename)
{
	int res = 0;
	struct mm_struct *mm = tsk->mm;
	struct elf_file *elf_file = NULL;

	res = elf_load(&elf_file, filename);
	if (res < 0)
		return res;
	mm->elf_file = elf_file;
	return 0;
}

static int task_map_elf(struct task_struct *tsk)
{
	int res = 0;
	struct mm_struct *mm = tsk->mm;
	struct elf_file *file = mm->elf_file;
	struct elf_header *header = elf_header(file);

	for (int i = 0; i < header->e_phnum; ++i) {
		struct elf32_phdr* phdr = elf_program_header(header, i);
		void *phdr_phys_address = elf_phdr_phys_address(file, phdr);
		int flag = PAGING_IS_PRESENT | PAGING_ACCESS_FROM_ALL;
		if (phdr->p_flags & PF_W)
			flag |= PAGING_IS_WRITEABLE;
		res = paging_map_to(mm->pgd, PAGE_ALIGN_DOWN((void *)phdr->p_vaddr),
			PAGE_ALIGN_DOWN(phdr_phys_address), PAGE_ALIGN(phdr_phys_address + phdr->p_memsz), flag);
		if (IS_ERROR(res))
			break;
	}
	return res;
}

static int task_load_data(struct task_struct *tsk, char *filename)
{
	int res = 0;

	/* 目前仅支持加载ELF文件，之后向想搞一个类似VFS的框架，从而支持加载多种类型的可执行文件 */
	res = task_load_elf(tsk, filename);
	if (res < 0)
		goto out;
	res = task_map_elf(tsk);
	if (res < 0)
		goto out;
out:
	return res;
}

static void task_unload_data(struct task_struct *tsk)
{
	elf_close(tsk->mm->elf_file);
}

static int task_mm_init(struct task_struct *tsk, char *filename)
{
	int res = 0;
	struct mm_struct *mm = NULL;

	mm = kzalloc(sizeof(struct mm_struct));
	if (!mm) {
		res = -ENOMEM;
		goto out;
	}
	strncpy(mm->exe_path, filename, sizeof(mm->exe_path));
	INIT_LIST_HEAD(&mm->vmas_list);
	tsk->mm = mm;

	task_paging_init(tsk);

	res = task_load_data(tsk, filename);
	if (res < 0)
		goto out;

out:
	return res;
	
}

static void task_mm_free(struct task_struct *tsk)
{
	struct mm_struct *mm = tsk->mm;
	task_unload_data(tsk);
	task_paging_free(tsk);
	kfree(mm);
}

static int task_stack_init(struct task_struct *tsk)
{
	int res = 0;
	struct mm_struct *mm = tsk->mm;

	tsk->stack = kzalloc(KERNEL_USER_PROGRAM_STACK_SIZE);
	if (!tsk->stack) {
		res = -ENOMEM;
		goto out;
	}

	res = paging_map_to(mm->pgd, (void*)KERNEL_PROGRAM_VIRTUAL_STACK_ADDRESS_END,
		tsk->stack, PAGE_ALIGN(tsk->stack + KERNEL_USER_PROGRAM_STACK_SIZE),
		PAGING_IS_PRESENT | PAGING_ACCESS_FROM_ALL | PAGING_IS_WRITEABLE);
	if (res < 0)
		goto out;

out:
	return res;
}

static void task_stack_free(struct task_struct *tsk)
{
	kfree(tsk->stack);
}

static void task_register_init(struct task_struct *tsk)
{
	tsk->registers.ip = elf_header(tsk->mm->elf_file)->e_entry;
	tsk->registers.ss = USER_DATA_SEGMENT;
	tsk->registers.cs = USER_CODE_SEGMENT;
	tsk->registers.esp = KERNEL_PROGRAM_VIRTUAL_STACK_ADDRESS_START;
	tsk->registers.flags = 0x202;
}

static void task_terminate_command_argument(struct task_struct* tsk)
{
	int i;
	for (i = 0; i < tsk->argument.argc; ++i)
		kfree(tsk->argument.argv[i]);
}

int task_load(struct task_struct **tsk, char *filename)
{
	int res = 0;
	struct task_struct *_task = NULL;

	int task_slot = task_get_free_slot();
	if (task_slot < 0) {
		pr_err("task_get_free_slot fail\n");
		res = -EISTKN;
		goto out;
	}
	
	if (!filename || !tsk || task_get(task_slot)) {
		pr_err("invaild args\n");
		res = -EINVAGS;
		goto out;
	}

	_task = kzalloc(sizeof(struct task_struct));
	if (!_task) {
		res = -ENOMEM;
		goto out;
	}
	task_init(_task);

	res = task_mm_init(_task, filename);
	if (res < 0) {
		pr_err("task_mm_init fail\n");
		goto out;
	}

	res = task_stack_init(_task);
	if (res < 0) {
		pr_err("task_stack_init fail\n");
		goto out;
	}

	task_register_init(_task);

	_task->id = task_slot;
	tasks[task_slot] = _task;
	task_insert(_task);
out:
	if (IS_ERROR(res)) {
		task_terminate(_task);
		kfree(_task);
		_task = NULL;
	}

	*tsk = _task;
	return res;
}

void task_terminate(struct task_struct *tsk)
{
	if (!tsk)
		return;

	task_terminate_command_argument(tsk);
	task_list_remove(tsk);
	tasks[tsk->id] = 0x00;
	task_mm_free(tsk);
	task_stack_free(tsk);
}

static struct vm_area_struct *task_get_vma_by_addr(struct task_struct *tsk, void *ptr)
{
	struct mm_struct *mm = tsk->mm;
	struct vm_area_struct *vma = NULL;

	list_for_each_entry(vma, &mm->vmas_list, list)
		if (vma->ptr == ptr)
			return vma;
	return NULL;
}

void *task_malloc(struct task_struct *tsk, size_t size)
{
	int ret = 0;
	struct mm_struct *mm = tsk->mm;

	void *ptr = kzalloc(size);
	if (!ptr) {
		pr_err("kzalloc fail\n");
		ret = -ENOMEM;
		goto out;
	}

	ret = paging_map_to(mm->pgd, ptr, ptr, PAGE_ALIGN(ptr + size),
		PAGING_IS_PRESENT | PAGING_IS_WRITEABLE | PAGING_ACCESS_FROM_ALL);
	if (ret < 0) {
		pr_err("paging_map_to fail\n");
		goto out;
	}

	struct vm_area_struct *vma = kmalloc(sizeof(struct vm_area_struct));
	if (!vma) {
		ret = -ENOMEM;
		goto out;
	}

	vma->ptr = ptr;
	vma->size = size;
	list_add_tail(&vma->list, &mm->vmas_list);

out:
	if (ret < 0) {
		kfree(ptr);
		ptr = NULL;
	}
	return ptr;
}

void task_free(struct task_struct *tsk, void *ptr)
{
	struct mm_struct *mm = tsk->mm;
	struct vm_area_struct *vma = NULL;

	if (!tsk || !ptr)
		return;

	vma = task_get_vma_by_addr(tsk, ptr);
	if (!vma)
		return;
	list_del_init(&vma->list);
	
	paging_map_to(mm->pgd, ptr, vma->ptr,
		PAGE_ALIGN(vma->ptr + vma->size), 0x00);

	kfree(ptr);
	kfree(vma);
}

static struct command_argument *task_get_next_command_argument(struct command_argument *command_argument)
{
	return task_virtual_addr_to_physical(task_current(), command_argument->next);
}

static int task_count_command_argument(struct command_argument* root_argument)
{
	int res = 0;
	struct command_argument *current = root_argument;
	while (current) {
		res++;
		current = task_get_next_command_argument(current);
	}
	return res;
}

static void task_terminate_allocations(struct task_struct *tsk)
{
	struct mm_struct *mm = tsk->mm;
	struct vm_area_struct *vma = NULL;
	struct vm_area_struct *tmp = NULL;

	list_for_each_entry_safe(vma, tmp, &mm->vmas_list, list) {
		task_free(tsk, vma->ptr);
	}
}

void task_get_argument(struct task_struct *tsk, int *argc, char ***argv)
{
	*argc = tsk->argument.argc;
	*argv = tsk->argument.argv;
}

int task_inject_argument(struct task_struct *tsk, struct command_argument *root_argument)
{
	int res = 0;
	int i = 0;
	int argc;
	char **argv;
	char *argument_str;
	struct command_argument *current = root_argument;

	argc = task_count_command_argument(root_argument);
	if (argc == 0) {
		pr_err("task_count_command_argument fail\n");
		res = -EIO;
		goto out;
	}

	argv = task_malloc(tsk, sizeof(char *) * argc);
	if (!argv) {
		pr_err("task_malloc fail\n");
		res = -ENOMEM;
		goto out;
	}

	while (current) {
		argument_str = task_malloc(tsk, sizeof(current->argument) + 1);
		if (!argument_str) {
			pr_err("task_malloc fail\n");
			res = -ENOMEM;
			goto out;
		}

		strncpy(argument_str, current->argument, sizeof(current->argument));
		argv[i++] = argument_str;
		current = task_get_next_command_argument(current);
	}

	tsk->argument.argc = argc;
	tsk->argument.argv = argv;

out:
	if (res < 0) {
		for (i = 0; i < argc; ++i)
			task_free(tsk, argv[i]);
		task_free(tsk, argv);
	}
	return res;
}