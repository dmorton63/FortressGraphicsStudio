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

build/kernel.o: src/kernel.c include/limine.h | build
	$(CC) $(CFLAGS) -Iinclude -c $< -o $@

build/idt.o: src/idt.c include/limine.h | build
	$(CC) $(CFLAGS) -Iinclude -c $< -o $@

build/usb_hid.o: src/usb_hid.c include/limine.h | build
	$(CC) $(CFLAGS) -Iinclude -c $< -o $@

build/interrupt.o: src/interrupt.asm | build
	$(AS) -f elf64 $< -o $@

$(KERNEL): build/kernel.o build/idt.o build/usb_hid.o build/interrupt.o kernel.ld
	$(LD) -nostdlib -static -z noexecstack -T kernel.ld build/kernel.o build/idt.o build/usb_hid.o build/interrupt.o -o $@

iso: $(ISO)

$(ISO): $(KERNEL) limine.conf limine-bin/source/bin/limine
	rm -rf build/iso
	mkdir -p build/iso/boot build/iso/EFI/BOOT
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
	qemu-system-x86_64 -cdrom $(ISO) -m 512M -boot d -device VGA

run-bios: $(ISO)
	qemu-system-x86_64 -machine pc -cdrom $(ISO) -m 512M -boot d

clean:
	rm -rf build
