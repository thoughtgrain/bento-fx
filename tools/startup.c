// Minimal Cortex-M7 start-up for QEMU mps2-an500: FPU on, .data/.bss set up,
// semihosting for printf, then main, then a semihosting exit.
#include <string.h>
extern unsigned __stack, __etext, __data_start__, __data_end__, __bss_start__, __bss_end__;
extern int main(void);
extern void initialise_monitor_handles(void);
void reset_handler(void);
void fault(void) { for (;;) {} }
__attribute__((section(".vectors"), used)) void* const vectors[16] = { &__stack, reset_handler, fault, fault, fault, fault, fault };
void _init(void) {}
void _fini(void) {}
static void sh_exit(void)
{
	register unsigned r0 __asm("r0") = 0x18;		// SYS_EXIT
	register unsigned r1 __asm("r1") = 0x20026;		// ADP_Stopped_ApplicationExit
	__asm volatile ("bkpt 0xAB" : : "r"(r0), "r"(r1) : "memory");
}
void reset_handler(void)
{
	*(volatile unsigned*)0xE000ED88 |= (0xFu << 20);
	__asm volatile ("dsb\n isb");
	unsigned* s = &__etext; unsigned* d = &__data_start__;
	while (d < &__data_end__) *d++ = *s++;
	for (d = &__bss_start__; d < &__bss_end__; ) *d++ = 0;
	initialise_monitor_handles();
	main();
	sh_exit();
	for (;;) {}
}
