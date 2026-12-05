CC := gcc
AS := nasm
LD := ld
WIN_CC := x86_64-w64-mingw32-gcc

ENGINE_SOURCES := $(wildcard engine/*.c)
ENGINE_HEADERS := $(wildcard engine/*.h)

# ---------- Fortress OS (freestanding kernel) ----------

FORTRESS := platform/fortress
CFLAGS := -std=c17 -O2 -g -Wall -Wextra -Werror -ffreestanding -fno-stack-protector \
          -fno-pic -mno-red-zone -mno-mmx -mno-sse -mno-sse2 -mcmodel=kernel \
          -Iengine -I$(FORTRESS) -I$(FORTRESS)/include

KERNEL := build/graphics-os.elf
ISO := build/graphics-os.iso

# ---------- Windows (MinGW-w64 cross compile) ----------

WIN_EXE := build/win/FortressStudio.exe
WIN_CFLAGS := -std=c17 -O2 -Wall -Wextra -Werror -Iengine
WIN_LDFLAGS := -mwindows -static -lgdi32 -luser32 -lwinmm

.PHONY: all run run-bios clean iso win run-win

all: $(KERNEL) $(WIN_EXE)

FORTRESS_SOURCES := $(wildcard $(FORTRESS)/*.c)
ASM_SOURCES := $(wildcard $(FORTRESS)/*.asm)
OBJECTS := $(patsubst engine/%.c,build/fortress/engine/%.o,$(ENGINE_SOURCES)) \
           $(patsubst $(FORTRESS)/%.c,build/fortress/%.o,$(FORTRESS_SOURCES)) \
           $(patsubst $(FORTRESS)/%.asm,build/fortress/%.asm.o,$(ASM_SOURCES))
FORTRESS_HEADERS := $(ENGINE_HEADERS) $(wildcard $(FORTRESS)/*.h) $(wildcard $(FORTRESS)/include/*.h)

build/fortress/engine/%.o: engine/%.c $(FORTRESS_HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/fortress/%.o: $(FORTRESS)/%.c $(FORTRESS_HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/fortress/%.asm.o: $(FORTRESS)/%.asm
	@mkdir -p $(dir $@)
	$(AS) -f elf64 $< -o $@

$(KERNEL): $(OBJECTS) $(FORTRESS)/kernel.ld
	$(LD) -nostdlib -static -z noexecstack -T $(FORTRESS)/kernel.ld $(OBJECTS) -o $@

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

win: $(WIN_EXE)

$(WIN_EXE): $(ENGINE_SOURCES) $(ENGINE_HEADERS) $(wildcard platform/win32/*.c) $(ASSETS)
	@mkdir -p build/win/assets
	$(WIN_CC) $(WIN_CFLAGS) $(ENGINE_SOURCES) $(wildcard platform/win32/*.c) -o $@ $(WIN_LDFLAGS)
	cp $(ASSETS) build/win/assets/

# From WSL this launches the exe on the Windows desktop.
run-win: $(WIN_EXE)
	cd build/win && ./FortressStudio.exe

clean:
	rm -rf build
