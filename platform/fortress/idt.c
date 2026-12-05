#include <stdint.h>

#include "io.h"

struct idt_entry {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t flags;
    uint16_t offset_mid;
    uint32_t offset_high;
    uint32_t reserved;
} __attribute__((packed));

struct idt_ptr {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

static struct idt_entry idt[256];

extern void isr_keyboard(void);
extern void isr_mouse(void);

void outb(uint16_t port, uint8_t value)
{
    __asm__ volatile("outb %0, %1" :: "a"(value), "Nd"(port));
}

uint8_t inb(uint16_t port)
{
    uint8_t value;
    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void set_gate(uint8_t vector, void (*handler)(void))
{
    uint64_t address = (uint64_t)handler;
    idt[vector].offset_low = address & 0xffff;
    idt[vector].selector = 0x28;
    idt[vector].ist = 0;
    idt[vector].flags = 0x8e;
    idt[vector].offset_mid = (address >> 16) & 0xffff;
    idt[vector].offset_high = (address >> 32) & 0xffffffff;
    idt[vector].reserved = 0;
}

void idt_install(void)
{
    set_gate(33, isr_keyboard);
    set_gate(44, isr_mouse);
    struct idt_ptr ptr = {
        .limit = sizeof(idt) - 1,
        .base = (uint64_t)&idt
    };
    __asm__ volatile("lidt %0" :: "m"(ptr));
}
