# Fortress Studio

A software-rendered 3D graphics workstation. The engine is portable C with no
OS dependencies; small platform hosts run it:

- **Windows** (primary) – a normal `.exe`; Windows handles windowing, files,
  and later networking
- **Fortress OS** – the original x86-64 Limine kernel, which boots straight
  into the studio

## The studio

Fortress Studio is a 3D editor shell using the professional Unreal/Unity-style
layout:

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
  create cube/sphere/empty/light/mesh,
  build, grid/animation toggles, camera reset, help)
- **Toolbar** – Select `Q`, Move `W`, Rotate `E`, Scale `R`, Paint `P`,
  Camera `C`, Play/Stop `Space`. Move, Rotate and Scale show a **transform
  gizmo** on the selection (red X, green Y, blue Z): drag an arrow to move
  along a world axis, a ring to rotate about X/Y/Z, or an axis box to stretch
  along that local axis. Dragging the gizmo centre or the object body slides it
  on the ground (Move), turns it (Rotate) or resizes it while keeping it on the
  grid (Scale; on a light this changes intensity).
  Paint applies the toolbar paint material (click the swatch or a MATERIALS
  tile to change it). Camera always orbits; with other tools, dragging empty space
  orbits. Play animates the scene and Stop restores the edited state.
- **Hierarchy** – click to select objects (cubes, spheres, meshes, empties
  and lights)
- **Viewport** – software-rendered perspective scene with a grid,
  back-face culling and painter sorting. Shading is Blinn-Phong driven by the
  light objects in the scene (falls back to a camera headlight when there are
  none) and by each object's material. Picking uses each object's
  projected size; arrows orbit, `+`/`-` zoom
- **Properties** – rows depend on the object: position, scale, stretch
  (click to reset), rotation X/Y/Z, spin, material, roughness and metallic for
  surfaces; intensity and light color for lights. Roughness/metallic edit the
  shared material, so every object using it changes. Drag a value left/right to
  scrub it, or click it to type (first key replaces the value, Enter/Tab
  applies, Esc cancels, clicking elsewhere applies)
- **AI Assistant** – local, offline rule-based command interpreter (click the
  panel or press Tab to type). Accepts natural phrasing with optional object
  names, commas and filler words. Try `help`, `help move`, `create a sphere`,
  `move cube_2 left 2 spaces`, `move x 50`, `move -190, -20, 0`, `scale 120`,
  `spin 4`, `color cube_1 red`, `material gold`, `roughness 30`,
  `metallic 80`, `rotate x 45`, `stretch y 200`, `create torus`,
  `create light`, `intensity 150`, `rename Hero`, `select cube_2`, `list`,
  `list materials`, `list meshes`, `grid off`, `restart`, `shutdown` / `exit`
- **Assets** tab – live previews of Cube, Sphere, Empty, Light and every
  loaded mesh; click to add one
- **Materials** tab – material balls (Blue … Pink, Gold, Chrome, Copper,
  Plastic, Rubber); click to set the paint material and apply it to the
  selection. Shaders, Audio and Scripts are placeholders

### Scene model

- **Materials** – `struct material { name, base_color, roughness, metallic }`
  shared by objects through an index (`engine/scene.h`)
- **Lights** – `OBJECT_LIGHT` objects with color and intensity, up to 8 used
  for shading, listed in the hierarchy as `Light_N`
- **Meshes** – Wavefront `.obj` files in `assets/` are parsed by
  `engine/mesh.c` (fixed point, triangles/quads/n-gons, `v/vt/vn` indices).
  On Windows every `assets\*.obj` next to the EXE is loaded at startup. On
  Fortress OS they ship as Limine modules, so add a `module_path` line to
  `limine.conf` as well. `tools/gen_meshes.py` regenerates the sample torus,
  pyramid and gem

## Platform interface

Each host implements `engine/platform.h` (`klog`, platform name, free memory,
quit/restart and their menu labels, native cursor) and `engine/input.h`
(mouse state, key queue, per-frame reset). It then drives the engine:
`gfx_init` → load meshes → `scene_reset` → `ui_init`, then each frame
`ui_update` → `ui_draw` → `gfx_present` → copy the frame to the screen.
The engine keeps integer-only maths so it still builds for the kernel
(`-mno-sse`).

## Windows host (`platform/win32`)

- Resizable Win32 window; the frame is shown with `StretchDIBits`, at an
  integer pixel scale on high-DPI screens when it fits
- Uses the Windows cursor; mouse, buttons (with capture while dragging) and
  keyboard come from window messages
- Pinned to 60 fps with `QueryPerformanceCounter`
- File → Exit closes the app; Restart Studio relaunches it
- Debug log: `studio.log` next to the EXE (the Windows version of
  `serial.log`), also sent to `OutputDebugString`

## Fortress OS host (`platform/fortress`)

Press any key or move the mouse on the splash screen to start.

- Limine higher-half kernel entry (BIOS and UEFI bootable ISO)
- Double-buffered 32-bit software framebuffer, 8x8 bitmap font, integer-only 3D
- Polled PS/2 keyboard (set 1, shift, arrows, Delete) and mouse (buttons + motion)
- VMware/QEMU `vmmouse` absolute pointer when available, so the studio cursor
  tracks the host pointer exactly in QEMU/VMware; relative PS/2 is the fallback
- Limine memmap/HHDM page allocator
- Shutdown via VM power-off ports (QEMU, Bochs, VirtualBox) and reboot via the
  8042 reset line (`platform/fortress/power.c`); full ACPI is on the roadmap
- USB HID implementation boundary (stub)

## Source layout

| File | Purpose |
| --- | --- |
| `engine/platform.h` | Services each host must provide |
| `engine/input.h` | Input API and key codes each host implements |
| `engine/gfx.c` | Back buffer, clipping, primitives, text, present |
| `engine/render3d.c` | Camera, mesh/primitive rendering, lighting, gizmos, previews, picking |
| `engine/scene.c` | Scene objects, lights, materials and selection |
| `engine/mesh.c` | OBJ loader and mesh pool |
| `engine/ui.c` | Studio layout, menus, panels, AI assistant |
| `engine/util.c` | String helpers and `k_format` |
| `platform/win32/main.c` | Windows host: window, input, log, assets, frame loop |
| `platform/fortress/kernel.c` | Limine requests, init, splash screen, main loop |
| `platform/fortress/platform.c` | Fortress OS `platform.h` implementation |
| `platform/fortress/input.c` | PS/2 keyboard and mouse, vmmouse |
| `platform/fortress/mm.c` | Physical page allocator |
| `platform/fortress/power.c` | Shutdown and reboot |
| `platform/fortress/serial.c` | COM1 driver and `klog()` |
| `platform/fortress/libc.c` | Freestanding `memset`/`memcpy`/`memmove`/`memcmp` |

## Build

### Windows EXE

Cross-compiled from Linux/WSL with MinGW-w64
(`sudo apt install mingw-w64`):

```sh
make win       # build/win/FortressStudio.exe plus build/win/assets/
make run-win   # launch it (works directly from WSL)
```

Copy the `build/win` folder anywhere on Windows and run `FortressStudio.exe`.
It is statically linked, so no DLLs are needed.

### Fortress OS ISO

Requires GCC, NASM, GNU ld, xorriso, and make.

```sh
make iso
make run
```

Use `make run-bios` for the BIOS boot path. The default UEFI ISO path is
`make run`. `make` with no target builds both the ISO and the EXE.

## Fortress OS debug log (serial.log)

`make run` and `make run-bios` redirect COM1 to `serial.log` in the repo root
(`-serial file:serial.log`). Watch it live with `tail -f serial.log`.
The kernel logs with `klog()` (`platform/fortress/serial.c`); every line also goes to the
QEMU `0xE9` debug port.

Logged events:

- Boot: `MODULES n` and `MESH name: vertices, faces` per loaded OBJ, framebuffer mode, memory, PS/2 controller config, mouse reset/ID and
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

- AI provider layer: connect the assistant to a local model (Ollama) or cloud
  APIs through the host's networking (WinHTTP on Windows)
- Open/save scenes and import meshes from any folder through host file dialogs
- Mouse-wheel zoom and other host input extras
- Linux and macOS hosts (e.g. SDL or native)
- Add a software triangle rasterizer and depth buffer
- 3D panel mode (studio panels as surfaces in the scene)
- Webcam capture and voice recognition through host APIs
- Fortress OS: xHCI USB HID, ACPI shutdown, networking stack
