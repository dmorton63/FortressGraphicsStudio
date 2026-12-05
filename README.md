# GraphicsOS

A small x86-64 software-rendered operating system built on the Limine protocol.

## Fortress Studio

The OS boots straight into **Fortress Studio**, a 3D editor shell using the
professional Unreal/Unity-style layout:

```
 ---------------------------------------------------
| FILE EDIT CREATE AI BUILD SETTINGS HELP           |
 ---------------------------------------------------
|HIERARCHY |                 | PROPERTIES           |
|----------|    VIEWPORT     |----------------------|
|SCENE     |                 | AI ASSISTANT         |
 ---------------------------------------------------
| ASSETS | MATERIALS | SHADERS | AUDIO | SCRIPTS    |
 ---------------------------------------------------
```

- **Menu bar** with dropdowns (new scene, duplicate/delete, create cube/empty,
  build, grid/animation toggles, camera reset, help)
- **Hierarchy** – click to select objects
- **Viewport** – software-rendered perspective scene with a grid, lit
  back-face-culled cubes and painter sorting. Drag to orbit, click to pick, arrows
  orbit, `+`/`-` zoom
- **Properties** – `-`/`+` buttons for position, scale, spin and color
- **AI Assistant** – local, offline rule-based command interpreter (click the
  panel or press Tab to type). Try `help`, `create cube`, `move x 50`,
  `scale 120`, `spin 4`, `color red`, `rename Hero`, `select cube_2`, `list`,
  `grid off`
- **Assets / Materials** tabs – click tiles to add objects or apply colors;
  Shaders, Audio and Scripts are placeholders

Press any key or move the mouse on the splash screen to start.

## Kernel features

- Limine higher-half kernel entry (BIOS and UEFI bootable ISO)
- Double-buffered 32-bit software framebuffer, 8x8 bitmap font, integer-only 3D
- Polled PS/2 keyboard (set 1, shift, arrows, Delete) and mouse (buttons + motion)
- VMware/QEMU `vmmouse` absolute pointer when available, so the studio cursor
  tracks the host pointer exactly in QEMU/VMware; relative PS/2 is the fallback
- Limine memmap/HHDM page allocator
- USB HID implementation boundary (stub)

## Source layout

| File | Purpose |
| --- | --- |
| `src/kernel.c` | Limine requests, init, splash screen, main loop |
| `src/gfx.c` | Back buffer, clipping, primitives, text, present |
| `src/render3d.c` | Orbit camera, cube/grid rendering, picking |
| `src/scene.c` | Scene objects and selection |
| `src/ui.c` | Studio layout, menus, panels, AI assistant |
| `src/input.c` | PS/2 keyboard and mouse polling |
| `src/mm.c` | Physical page allocator |
| `src/util.c` | Freestanding libc helpers and `k_format` |

## Build

Requires GCC, NASM, GNU ld, xorriso, and make.

```sh
make iso
make run
```

Use `make run-bios` for the BIOS boot path. The default UEFI ISO path is
`make run`.

## Debug log (serial.log)

`make run` and `make run-bios` redirect COM1 to `serial.log` in the repo root
(`-serial file:serial.log`). Watch it live with `tail -f serial.log`.
The kernel logs with `klog()` (`src/serial.c`); every line also goes to the
QEMU `0xE9` debug port.

Logged events:

- Boot: framebuffer mode, memory, PS/2 controller config, mouse reset/ID and
  packet size (3-byte standard or 4-byte wheel)
- `MOUSE raw=.. dx=.. dy=.. -> screen move (..) pos=(..) btn=LMR` for every
  packet: raw bytes, the mouse's own delta (+dx = right, +dy = up in PS/2
  terms) and how the cursor actually moved
- `MOUSE abs raw=(x,y) pos=(..)` for vmmouse absolute positions (0-65535 scaled
  to the screen); the INPUT lines at boot say whether vmmouse or PS/2 is in use
- `MOUSE sync-drop` / `overflow-drop` when bytes are discarded
- `CLICK left|right DOWN|UP at (x,y)` on button changes
- `UI click ... region=...`, menu selections, picks, property edits, AI commands
- `KEY scancode=..`

## Roadmap

- Replace PS/2 fallback with native xHCI USB HID
- Add EHCI/UHCI transports
- Add a software triangle rasterizer and depth buffer
- 3D panel mode (studio panels as surfaces in the scene)
- Native asset database and mesh import
- Connect the AI Assistant to a real model
- Add webcam capture device support
- Add voice recognition pipeline
