[BITS 32]
section .asm

global restore_general_purpose_registers
global task_return
global user_registers

; void task_return(struct thread_struct* regs);
task_return:
	mov ebp, esp
	mov ebx, [ebp+4]        ; ebx = struct thread_struct* regs

	; 构建 iretd 栈帧顺序: SS, ESP, EFLAGS, CS, EIP
	push dword [ebx+44]     ; SS
	push dword [ebx+40]     ; ESP

	mov eax, [ebx+36]
	or eax, 0x200           ; 置 IF 位，开启中断
	push eax                ; EFLAGS

	push dword [ebx+32]     ; CS
	push dword [ebx+28]     ; EIP

	; 加载用户态数据段选择子
	mov ax, [ebx+44]
	mov ds, ax
	mov es, ax
	mov fs, ax
	mov gs, ax

	push ebx
	call restore_general_purpose_registers
	add esp, 4

	iretd
    
; void restore_general_purpose_registers(struct thread_struct* regs);
restore_general_purpose_registers:
	push ebp
	mov ebp, esp
	mov eax, [ebp+8]        ; eax = regs指针

	mov edi, [eax]
	mov esi, [eax+4]
	mov ebp, [eax+8]
	mov ebx, [eax+12]
	mov edx, [eax+16]
	mov ecx, [eax+20]
	mov eax, [eax+24]

	pop ebp
	ret

; void user_registers();
user_registers:
	mov ax, 0x23
	mov ds, ax
	mov es, ax
	mov fs, ax
	mov gs, ax
	ret
