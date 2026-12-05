# GraphicsOS

A small x86-64 software-rendered operating system built on the Limine protocol.

## Current milestone

- Limine higher-half kernel entry
- 32-bit software framebuffer
- Double-buffered pixel output
- Perspective 3D cube with rotating pitch and yaw
- Filled, depth-sorted faces and colored edges
- PS/2 keyboard and mouse input
- USB HID implementation boundary
- Limine memmap/HHDM page allocator
- BIOS and UEFI bootable ISO
- QEMU launch targets

Press Enter or move/click a mouse to start the demo. The kernel currently
uses PS/2 mouse and keyboard emulation while USB xHCI/EHCI HID transport is
under development.

## Build

Requires GCC, NASM, GNU ld, xorriso, and make.

```sh
make iso
make run
```

Use `make run-bios` for the BIOS boot path. The default UEFI ISO path is
`make run`.

## Roadmap

- Replace PS/2 fallback with native xHCI USB HID
- Add EHCI/UHCI transports
- Add a software triangle rasterizer and depth buffer
- Add webcam capture device support
- Add voice recognition pipeline
