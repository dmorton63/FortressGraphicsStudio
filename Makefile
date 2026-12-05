CC := gcc
AS := nasm
LD := ld

CFLAGS := -std=c17 -O2 -g -Wall -Wextra -Werror -ffreestanding -fno-stack-protector \
          -fno-pic -mno-red-zone -mno-mmx -mno-sse -mno-sse2 -mcmodel=kernel

KERNEL := build/graphics-os.elf
ISO := build/graphics-os.iso

.PHONY: all run run-bios clean iso

all: $(KERNEL)

build:
	mkdir -p build

C_SOURCES := $(wildcard src/*.c)
ASM_SOURCES := $(wildcard src/*.asm)
OBJECTS := $(patsubst src/%.c,build/%.o,$(C_SOURCES)) \
           $(patsubst src/%.asm,build/%.asm.o,$(ASM_SOURCES))

build/%.o: src/%.c $(wildcard src/*.h) include/limine.h | build
	$(CC) $(CFLAGS) -Iinclude -c $< -o $@

build/%.asm.o: src/%.asm | build
	$(AS) -f elf64 $< -o $@

$(KERNEL): $(OBJECTS) kernel.ld
	$(LD) -nostdlib -static -z noexecstack -T kernel.ld $(OBJECTS) -o $@

iso: $(ISO)

ASSETS := $(wildcard assets/*.obj)

$(ISO): $(KERNEL) limine.conf $(ASSETS) limine-bin/source/bin/limine
	rm -rf build/iso
	mkdir -p build/iso/boot build/iso/EFI/BOOT build/iso/assets
	cp $(ASSETS) build/iso/assets/
	cp $(KERNEL) build/iso/boot/graphics-os.elf
	cp limine.conf build/iso/boot/limine.conf
	cp limine-bin/source/bin/limine build/iso/boot/limine
	cp limine-bin/source/bin/limine-bios.sys build/iso/boot/limine-bios.sys
	cp limine-bin/source/bin/limine-bios-cd.bin build/iso/boot/limine-bios-cd.bin
	cp limine-bin/source/bin/limine-uefi-cd.bin build/iso/EFI/BOOT/limine-uefi-cd.bin
	xorriso -as mkisofs -b boot/limine-bios-cd.bin \
	        -no-emul-boot -boot-load-size 4 -boot-info-table \
	        --efi-boot EFI/BOOT/limine-uefi-cd.bin \
	        -efi-boot-part --efi-boot-image --protective-msdos-label \
	        build/iso -o $(ISO)
	limine-bin/source/bin/limine bios-install $(ISO)

run: $(ISO)
	qemu-system-x86_64 -cdrom $(ISO) -m 512M -boot d -device VGA -serial file:serial.log

run-bios: $(ISO)
	qemu-system-x86_64 -machine pc -cdrom $(ISO) -m 512M -boot d -serial file:serial.log

clean:
	rm -rf build
