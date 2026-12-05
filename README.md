# GraphicsOS

A small x86-64 software-rendered operating system built on the Limine protocol.

## Fortress Studio

The OS boots straight into **Fortress Studio**, a 3D editor shell using the
professional Unreal/Unity-style layout:

```
 ---------------------------------------------------
| FILE EDIT CREATE AI BUILD SETTINGS HELP           |
| [Select][Move][Rotate][Scale][Paint][Camera][Play]|
 ---------------------------------------------------
|HIERARCHY |                 | PROPERTIES           |
|----------|    VIEWPORT     |----------------------|
|SCENE     |                 | AI ASSISTANT         |
 ---------------------------------------------------
| ASSETS | MATERIALS | SHADERS | AUDIO | SCRIPTS    |
 ---------------------------------------------------
```

- **Menu bar** with dropdowns (new scene, restart, shut down, duplicate/delete,
  create cube/sphere/empty,
  build, grid/animation toggles, camera reset, help)
- **Toolbar** – Select `Q`, Move `W`, Rotate `E`, Scale `R`, Paint `P`,
  Camera `C`, Play/Stop `Space`. Drag an object with Move (ground plane,
  camera-relative), Rotate (left/right) or Scale (up/down; stays on the grid).
  Paint applies the toolbar paint color (click the swatch or a MATERIALS tile
  to change it). Camera always orbits; with other tools, dragging empty space
  orbits. Play animates the scene and Stop restores the edited state.
- **Hierarchy** – click to select objects
- **Viewport** – software-rendered perspective scene with a grid, lit
  back-face-culled cubes and painter sorting. Picking uses each object's
  projected size; arrows orbit, `+`/`-` zoom
- **Properties** – `-`/`+` buttons for position, scale, rotation, spin and color
- **AI Assistant** – local, offline rule-based command interpreter (click the
  panel or press Tab to type). Accepts natural phrasing with optional object
  names, commas and filler words. Try `help`, `help move`, `create a sphere`,
  `move cube_2 left 2 spaces`, `move x 50`, `move -190, -20, 0`, `scale 120`,
  `spin 4`, `color cube_1 red`, `rename Hero`, `select cube_2`, `list`,
  `grid off`, `restart`, `shutdown` / `exit`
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
- Shutdown via VM power-off ports (QEMU, Bochs, VirtualBox) and reboot via the
  8042 reset line (`src/power.c`); full ACPI is on the roadmap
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
| `src/power.c` | Shutdown and reboot |
| `src/serial.c` | COM1 driver and `klog()` |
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
- ACPI (FADT/DSDT `_S5`) shutdown for real hardware
- Add webcam capture device support
- Add voice recognition pipeline
