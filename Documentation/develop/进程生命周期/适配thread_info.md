目前没有实现“按需调页”机制，因此我们在创建进程时必须手动为用户栈申请物理内存，并映射到对应地址上；
但是目前的代码没有为每个进程申请内核栈，所有进程进入内核态后都是共用同一个栈，这在单核处理器上还好，
但在多核处理器上是不能接受的，因为会出现多个进程并行操作同一个栈的情况；所以我们要新增“进程内核栈”
的机制，并将原有的用户栈放到mm中管理；
 - TODO: 新增进程内核栈机制，并将原有的用户栈放到mm中管理；
	在vmas_list中新增一个区域，代表用户栈；内核的代码有四种上下文：初始化上下文、中断上下文、
	系统调用上下文、内核线程上下文；对于后两者，使用的栈是进程内核栈，但是对于前两者，使用的是
	什么栈呢？
	- TODO：调研Linux内核在初始化上下文使用栈的情况；
		Linux内核在编译阶段定义了一个task_struct实例：
			struct task_struct init_task = INIT_TASK(init_task);
		在INIT_TASK中，静态配置了task_struct各个成员；
		使用init_task，在编译阶段定义了一个thread_union实例：
			union thread_union init_thread_union
			__attribute__((__section__(".data.init_task"))) =
				{ INIT_THREAD_INFO(init_task) };
		在INIT_THREAD_INFO中，静态配置了thread_union的各个成员；
		使用init_thread_union，创建了两个宏：
			#define init_thread_info	(init_thread_union.thread_info)
			#define init_stack		(init_thread_union.stack)
		而在init_task实例中，有一个名为thread的成员，用于存储寄存器信息；
			.thread		= INIT_THREAD,
		在INIT_THREAD中，有如下的定义：
			.esp0 = sizeof(init_stack) + (long)&init_stack,
		sizeof(init_stack)是thread_union中stack数组的大小，也就是内核栈的大小；
		init_stack指向栈顶，sizeof(init_stack) + (long)&init_stack就是栈底指针；
		将栈底指针值赋给esp0，代表init_stack的栈在编译期就已经分配好了；
		也就是说，Linux在编译期间就创建了一个初始进程，该进程的内核栈已经分配好了，用于内核初始化；
		那么是从哪里开始使用该内核栈的呢？其实是在很早的阶段，在启用分页之后就立即使用该内核栈了：
			/* Set up the stack pointer */
			lss stack_start,%esp
		在此之前不会使用栈，也就是说不会做push和pop的操作，也不会使用call指令；
		stack_start是这样定义的，栈顶指针加栈的大小，获得栈底指针值：
			.long init_thread_union+THREAD_SIZE
		内核初始化上下文中使用的栈就是init_task的内核栈，内核初始化结束后，会加载sbin/init程序(pid=1)，
		并切换到该进程执行，而init_task则退化为idle进程，仅在cpu上无任务执行时空转执行；
	- TODO：调研Linux内核在中断上下文使用栈的情况；
		主要看内核有没有使能编译宏：CONFIG_4KSTACKS，如果没有使能，代表使用8KB大小的内核栈，那么
		中断就默认使用当前进程的内核栈；如果使能了该编译宏，代表使用4KB大小的内核栈，Linux就为每个
		CPU创建一个专用于中断的上下文，irq_ctx的定义与thread_union几乎一模一样：
			static union irq_ctx *hardirq_ctx[NR_CPUS] __read_mostly;
			static union irq_ctx *softirq_ctx[NR_CPUS] __read_mostly;
		对应的栈是这样定义的，也是在编译期间申请的栈：
			static char softirq_stack[NR_CPUS * THREAD_SIZE]
					__attribute__((__section__(".bss.page_aligned")));
			static char hardirq_stack[NR_CPUS * THREAD_SIZE]
					__attribute__((__section__(".bss.page_aligned")));
		如果进入中断，检查获取当前CPU的中断上下文和实际上下文是否一致，如果不一致说明之前处于进程上下文
		中，首次进入中断上下文，要配置esp0的值及其他上下文相关成员；如果一致说明之前就处于中断上下文，不
		需要配置esp0；
	我的微型内核默认使用8K内核栈，未来会支持4K内核栈；
	- FEATURE: 支持4K内核栈
	对于执行环境，有几个非常重要的寄存器，IP、SP、CR3，分别代表当前指令地址、栈以及栈指针、地址空间；
	那么现状就清晰了很多，内核代码有四种执行上下文：初始化上下文、中断上下文、系统调用上下文、内核线程上下文；
	其中后三者都使用进程内核栈，初始化上下文使用init_task的内核栈，我现在要在我的内核中加入该特性；
	- TODO: 内核初始化时，使用init_task的栈
		首先我要调研以下我当前的内核在加载第一个进程之前使用栈的情况；
		- TODO：调研当前内核在初始化时使用栈的情况；
			在引导程序中，配置sp为0x7C00；进入protected模式后，设置esp为0x200000，进入到
			kernel_main函数中后，又设置tss.esp0 = 0x600000，也就是说内核栈的地址是
			0x600000，也就是6MB的位置；现在通过gdb实际验证一下：
			首先在0x100000位置打断点，也就是内核代码的起始地址，观察esp: 0x7C00，符合预期
			然后在kernel_main函数入口打断点，观察esp: 0x200000，符合预期
			在配置tss后打断点，观察esp: 0x200000，不符合预期
			在必经的系统调用回调函数入口打断点，观察esp：0x600000，符合预期
			用户栈的起始地址是0x3FF000，注意上面通过gdb观察的esp并不是精确等于预期值，只是
			根据实际预期值判断的栈起始地址；也就是说配置tss后，栈的值并不会跟着改变，而是从
			用户态切换到内核态时才会使用tss中配置的栈值；
	- TODO: 调研在Linux内核中，进程在内核态和用户态之间切换时，是如何切换栈的？
		x86硬件特性，如果发生特权级别提升，则会自动从当前CPU唯一的TSS中取出esp0、ss0，也就是内核栈指针
		及其段选择子，并将用户态各个寄存器的值push到内核栈中；系统调用实际上就是手动触发中断int 0x80，
		执行内核态代码，cs首先从特权级别3提升至0，触发如上所述的x86硬件机制；
		从内核态返回用户态时，会执行iret，该指令会从内核栈中弹出各个寄存器的值，其中就包含了esp；
	- TODO: 感觉当前内核的isr80h_wrapper写的有问题，调研一下
		该函数是int 0x80的中断处理函数，用户态程序执行系统调用后首先会执行该函数的代码，定义如下：
		isr80h_wrapper:
			pushad
			push esp
			push eax
			call isr80h_handler
			mov dword[tmp_res], eax
			add esp, 8
			popad
			mov eax, [tmp_res]
			iretd
		我不知道进入该函数后，esp指向的内核栈还是用户栈，如果esp指向的就是内核栈，那么pushad就是将内核栈的
		地址push到内核栈，我们将无法获取到用户栈的地址，也就没办法取出用户栈中的参数，而且此时的页表是用户态
		页表，即使esp指向内核栈地址，pushad也未必会将寄存器的值放在正确的地址上；如果esp指向的用户栈，跳转
		到isr80h_handler函数后才指向内核栈，那么pushad和popad就不是对称的，pushad是在用户栈中做的，
		popad是在内核栈中做的；
		以上是我的猜测，经过调研，实际的情况是这样的：执行int 0x80后，cs的特权级别上升，触发x86硬件机制，自动
		加载tss.esp0和tss.ss0，同时将之前用户进程的{ss, esp, eflags, cs, eip}依次压到内核栈中，然后我们
		调用pushad，将 {eax, ecx, edx, ebx, old_esp, ebp, esi, edi}依次压到内核栈中，保留用户态现场，
		实际上，{edi, esi, ebp, old_esp, ebx, edx, ecx, eax, eip, cs, eflags, esp, ss}就是我们的
		interrupt_frame结构的定义，接下来将内核栈指针压到内核栈中，该指针指向"interrupt_frame"，作为
		isr80h_handler的参数之一；然后将eax，也就是系统调用号压到内核栈中，同样作为isr80h_handler的参数；
		接着调用isr80h_handler，执行结束后，返回值存储在eax中，将其存储到临时内存，恢复栈指针，恢复用户态现场，
		然后将返回值从临时内存取出放入eax，作为系统调用的返回值，接着执行iretd，它会自动取出内核栈中的 {ss, esp,
		eflags, cs, eip} 赋值到对应寄存器；
		至于尚未加载内核页表的事情，其实在Linux内核中不是问题，因为每个进程的页表中都有保存同样映射的内核区域，
		而内核栈就位于内核区域内，因此pushad将用户态现场保存在内核栈中不会有任何问题，但是当前内核尚未支持；
	现在我对栈有了一个全面的理解，可以开始开发代码了，我的目的有三个：
	1、模仿Linux内核，实现初始化上下文使用的栈，也就是init_stack
		首先定义thread_union数据结构，将thread_info和内核栈放在一起：
			union thread_union {
				struct thread_info *thread_info;
				unsigned long stack[THREAD_SIZE/sizeof(unsigned long)];
			};
		定义栈的大小：
			#define THREAD_SIZE 8092
		定义thread_info数据结构：
			struct thread_info {
				struct task_struct *task;
			};
		目前我们的thread_info仅需要task成员；
		我们在编译期创建一个内核栈，初始化全局变量init_thread_union：
			union thread_union init_thread_union = INIT_THREAD_INFO(&init_task);
		定义INIT_THREAD_INFO宏：
			#define INIT_THREAD_INFO(tsk) \
			{			      \
				.task = tsk,	      \
			}
		我们注意到，创建thread_info的宏需要传入一个task_struct*类型的参数，这个就是我们在编译期间
		创建的进程init_task：
			struct task_struct init_task = INIT_TASK();
		定义INIT_TASK宏：
			#define INIT_TASK()		\
			{				\
				.id = 0,		\
				.stack = NULL,		\
				.mm = NULL,		\
			}
		这个INIT_TASK宏的定义有些疑惑，我不知道哪些成员需要做配置，哪些成员需要配置为空，哪些成员根本不需要配置；
		init_task并不是当前任务的重点，重点是在编译期间创建的内核栈地址：
			#define init_thread_info init_thread_union.thread_info
			#define init_stack       init_thread_union.stack
		注意此时的init_stack指向是栈顶的地址而不是栈底的地址，栈底地址为init_stack+THEAD_SIZE
		我们在使能页表后立即将(init_stack+THEAD_SIZE)加载到esp，然后再做call指令；
		以上都是我没看内核代码，没问AI，只凭回忆和理解分析出的，现在我要结合源码和AI纠正我的分析：
		在Linux内核中，thread_union的定义是这样的：
			union thread_union {
				struct thread_info thread_info;
				unsigned long stack[THREAD_SIZE/sizeof(long)];
			};
		sizeof(unsigned long) -> sizeof(long)，这两个值确是一样的，我用前者其实太过死板，纠正；
		Linux内核中是这样定义THREAD_SIZE的：
			#define THREAD_SIZE		(8192)
		不知道为什么要加一个括号，但是还是纠正；
		thread_info没什么问题；
		在Linux内核中，是这样初始化init_thread_union的：
			union thread_union init_thread_union
				__attribute__((__section__(".data.init_task"))) =
					{ INIT_THREAD_INFO(init_task) };
		如果删除前面的编译配置，那就是这样：
			union thread_union init_thread_union = { INIT_THREAD_INFO(init_task) };
		相较于我的定义，多了一对大括号，而且init_task也不是以指针的格式传入；INIT_THREAD_INFO是这样定义的：
			#define INIT_THREAD_INFO(tsk)			\
			{						\
				.task		= &tsk,			\
			}
		由于thread_union是一个联合体，而INIT_THREAD_INFO是初始化thread_info用的，所以要在它外面再套一层
		大括号，而init_task的传入方式，我认为没什么本质区别，但还是继承Linux内核的写法；
		在Linux内核中，init_task是这样初始化的：
			struct task_struct init_task = INIT_TASK(init_task);
		而INIT_TASK则是这样定义的：
			#define INIT_TASK(tsk)	\
			{									\
				.stack		= &init_thread_info,				\
				.active_mm	= &init_mm,					\
				.thread		= INIT_THREAD,					\
			}
		与我的代码相关的就是这几项，Linux内核博大精深，可以分析下INIT_TASK的定义：
		进程状态、进程标志、进程优先级、进程调度策略、进程CPU亲和性等成员配置成默认值；
		对各个链表做初始化操作，初始化进程关系也就是parent、group_leader这些；
		所有进程的初始usage都是2，进程退出时减1，父进程回收时再减1，但是init_task作为初始线程，
		没有父进程，也要将usage设置成2；
		有些成员需要特殊配置，比如：stack、active_mm、thread、fs、files、signal、sighand、
		nsproxy、pids、group_info，其中大部分时命名空间相关的，我目前在意的是：stack、active_mm和
		thread；尤其是thread的初始化，Linux内核在这里初始化了init_task的esp，定义如下：
			#define INIT_THREAD  {							\
				.esp0 = sizeof(init_stack) + (long)&init_stack,			\
			}
		在Linux内核中，宏定义都要加括号，这点我要注意：
			#define init_thread_info	(init_thread_union.thread_info)
			#define init_stack		(init_thread_union.stack)
		Linux内核在编译期创建了初始页表swapper_pg_dir，在内核初始化时，先加载这个页表，然后使能分页，
		然后才是给esp赋值，之后就可以正常使用call指令和ret指令了；
		- TODO: 调研Linux内核是如何创建和使用swapper_pg_dir的？
			Linux内核在x86系统上的默认内核区是0xC0000000~0xFFFFFFFF，因此在链接时需要将内核代码链接到
			对应的位置，这样在函数跳转或访问数据时才能使用正确的虚拟地址；但是我们内核实际加载的物理地址是
			0x100000，也就是说从内核代码起点到加载初始页表这段时间内，都不能做函数跳转，访问数据前要将对应
			的指针减0xC0000000；
			x86_32默认使用二级页表，pgd指向4KB页目录，页目录中有1024个PDE，每个PDE都指向一个页表，每个
			页表都有1024个PTE，每个PTE对应一个虚拟页到物理页的映射；
			swapper_pg_dir就是我们创建的初始页目录；它的虚拟地址0~4M直接映射物理地址0~4M，虚拟地址
			0xC0000000~0xC0400000也是直接映射物理地址0~4M，也就是说，pgd[0]和pgd[0x300]共享同一个pde；
			Linux内核在编译期间分配页目录的4KB内存，但是PDE的内存并没有显示分配，而是在链接是创建一个符号pg0，
			该符号就在内核镜像后，以4096对齐；我们将初始页目录的所有页表紧凑排列在pg0位置，也就是内核镜像后面；
			创建好swapper_pg_dir后，接下来加载pgd并使能分页，就可以正常访问数据了，但是还不能做函数跳转，因为
			我们还没有使能初始内核栈；因此下一步就是使能init_stack
		Linux内核的swapper_pg_dir，只映射了前4MB的内核地址空间，剩余1G左右的直接映射是如何创建的呢？其实也是在初始化
		阶段就建立好直接映射了，其他进程理论上都是复制自init_task，自然继承了初始页表swapper_pg_dir，共享同一份内核直接
		映射；进程复制时，内核为子进程创建一个新的页目录，其中内核空间的页目录项完全复制父进程，也就是和父进程共享同一份映射，
		对于用户地址空间，如果父进程有活跃的页表，则也要为子进程创建一个新的页表，并复制父进程页表中的内容，并设置为只读；
		COW机制是如何实现的呢？进程复制后，将父进程和子进程的页表项都设置成只读，并给对应的struct page实例的引用计加1，
		这样父子进程读对应的地址没有问题，但是写的话就会触发缺页中断，内核检查当前页表项是只读并且page实例的引用计数大于1，
		就会申请一个新的页并建立新的映射，原有page实例引用计数减1；当然这一切的前提都是对应地址的vm_area是可写的；
		- FEATURE：缺页中断相关处理、写时复制、struct page、vm_area
		- TODO：实现初始页表swapper_pg_dir、配置初始内核栈、初始化内核地址空间映射


	2、让每个进程都有自己的内核栈，而不是共用同一个内核栈，每个内核栈中都要放入thread_info
	3、进程进入到内核态后，要切换到当前进程的内核栈，要实现该切换机制

		
		
