#include <stdint.h>

#include "power.h"
#include "serial.h"
#include "util.h"
#include "io.h"

void power_shutdown(void)
{
    klog("POWER shutdown requested");
    /*
     * No AML interpreter yet, so write SLP_TYP=0|SLP_EN to the PM1a control
     * ports used by known virtual machines.
     */
    outw(0x604, 0x2000);  /* QEMU (PIIX4/ICH9 PM base 0x600 set by SeaBIOS/OVMF) */
    outw(0xb004, 0x2000); /* Bochs and older QEMU */
    outw(0x4004, 0x3400); /* VirtualBox */
    klog("POWER shutdown failed: no supported power-off port");
}

void power_reboot(void)
{
    klog("POWER reboot requested");
    __asm__ volatile("cli");
    for (int i = 0; i < 100000 && (inb(0x64) & 2); i++) __asm__ volatile("pause");
    outb(0x64, 0xfe); /* 8042 CPU reset line */
    for (int i = 0; i < 1000000; i++) __asm__ volatile("pause");

    /* Fallback: triple fault with an empty IDT. */
    struct __attribute__((packed)) {
        uint16_t limit;
        uint64_t base;
    } null_idt = {0, 0};
    __asm__ volatile("lidt %0; int3" :: "m"(null_idt));
    for (;;) __asm__ volatile("hlt");
}
