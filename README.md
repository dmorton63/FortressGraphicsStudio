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
- **Hierarchy** – a tree view of objects in the scene (cubes, spheres, meshes,
  empties and lights). Click `+` or `-` beside an element to expand or collapse
  it; selecting a component shows only that component's relevant properties
- **Viewport** – software-rendered perspective scene with a grid,
  back-face culling, near-plane clipping, triangle rasterization and a per-pixel
  depth buffer. Intersecting surfaces and the ground are depth-tested instead
  of relying on face sorting. Shading is Blinn-Phong driven by the
  light objects in the scene (falls back to a camera headlight when there are
  none) and by each object's material. Use **Settings → Toggle Wireframe** or
  `V` (outside text fields) to switch between solid and wireframe-only views.
  Wireframe shows all object edges, including hidden edges; the ground, grid,
  light icons and gizmos remain visible. This view setting is session-only and
  is not saved in scene files. Picking still uses approximate projected
  object bounds, rather than the depth buffer; arrows orbit, `+`/`-` zoom
- **Properties** – rows depend on the object: position, scale, stretch
  (click to reset), rotation X/Y/Z, spin, material, roughness and metallic for
  surfaces; intensity and light color for lights. Each light has independent
  Red, Green, Blue and Alpha controls (0–255), alongside color presets.
  Alpha scales emitted light strength: 0 disables its contribution and 255
  uses the full intensity. Roughness/metallic edit the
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
  selection. Create and edit base materials and Material Presets as described
  below. Shaders, Audio and Scripts are placeholders

### Material editor

Open **MATERIALS** and select a material. **New** creates a base material by
copying its current appearance; **Preset** creates a preset inheriting from the
selected base; **Duplicate** copies the selected material or preset. Creation
opens the material editor in Properties. **Edit/Done** opens or closes it.
Click a name or value, type, then press Enter; numeric values also have +/-
buttons. Names are unique, up to 15 ASCII letters, digits, underscores or
hyphens. **Prev/Next** or the mouse wheel browse the material tiles.

Presets inherit color, roughness and metallic from their base. The **I/O**
buttons switch each property between inherited and overridden; editing a value
automatically overrides that property. Color is one override covering all three
RGB channels. Changing a base updates properties still inherited by its presets;
changing a preset affects every object using it. Presets can only have base
materials as parents. Select a tile to apply it as before. Stop Play before
creating materials or using the material editor.

Materials and presets belong to the scene and save in `.fscene` files, with up
to 64 per scene. A cross-scene material library, textures, material transparency
and shader graphs are not yet implemented.

### Scene model

- **Materials** – `struct material { name, base_color, roughness, metallic }`
  shared by objects through an index (`engine/scene.h`)
- **Lights** – `OBJECT_LIGHT` objects with color and intensity, up to 8 used
  for shading, listed in the hierarchy as `Light_N`. Point lights remain
  omnidirectional; optional spotlights have editable tilt, heading and cone
  angle, plus a per-light ground-shadow toggle
- **Meshes** – Wavefront `.obj` files in `assets/` are parsed by
  `engine/mesh.c` (fixed point, triangles/quads/n-gons, `v/vt/vn` indices).
  On Windows every `assets\*.obj` next to the EXE is loaded at startup. On
  Fortress OS they ship as Limine modules, so add a `module_path` line to
  `limine.conf` as well. `tools/gen_meshes.py` regenerates the sample torus,
  pyramid and gem

## Platform interface

Each host implements `engine/platform.h` (`klog`, platform name, free memory,
quit/restart and their menu labels, native cursor) and `engine/input.h`
(mouse state including wheel detents, key queue, per-frame reset). File dialogs
and asynchronous AI requests also go through `platform.h`; Fortress OS reports
these hosted services as unavailable while retaining its offline commands.
It then drives the engine:
`gfx_init` → load meshes → `scene_reset` → `ui_init`, then each frame
`ui_update` → `ui_draw` → `gfx_present` → copy the frame to the screen.
The engine keeps integer-only maths so it still builds for the kernel
(`-mno-sse`).

## Windows host (`platform/win32`)

- Resizable Win32 window; the frame is shown with `StretchDIBits`, at an
  integer pixel scale on high-DPI screens when it fits
- Uses the Windows cursor; mouse, buttons (with capture while dragging) and
  keyboard come from window messages. Wheel up/down over the viewport zooms
  in/out; partial wheel deltas accumulate until a full detent. Zoom is bounded
  to 250..1600 camera units, including the existing +/- keyboard controls
- Pinned to 60 fps with `QueryPerformanceCounter`
- File → Exit closes the app; Restart Studio relaunches it
- Debug log: `studio.log` next to the EXE (the Windows version of
  `serial.log`), also sent to `OutputDebugString`

### Local Ollama assistant

Run Ollama on **Windows** at `http://127.0.0.1:11434`. Install a model with
Ollama if needed (for example `ollama pull llama3.2`), then choose
**AI → Choose Ollama Model...**. One installed model is selected automatically;
multiple models appear in a chooser. Select a model again after restarting
Studio. Requests use WinHTTP on a worker thread, so rendering and input continue
while the model loads or responds. This connection is local-only, with no cloud
provider, API key or automatic redirect to another endpoint.

The existing offline editor commands still work directly. Prefix model requests
with `ask`, for example:

```text
ask create a red cube at position 100 20 0
apply
```

Ollama receives a textual summary of objects, selection, available materials and
meshes, plus your request. Structured replies contain an answer and up to 16
complete editor commands. The host validates a bounded command allowlist and
numeric ranges; there is no shell, scripting, file access or power command in
that allowlist. Commands are displayed as a proposal and **never run until you
type `apply`**. Type `discard` to cancel. Review the proposed commands against
the current selection before applying; model output can still be mistaken.
New/Open Scene invalidates proposals from the previous scene. Stop Play before
applying a proposal. Errors appear in chat and `studio.log`; rejected model
output is also recorded there for debugging. The bitmap-font UI is ASCII-only.

### Scene files and mesh import

Use **FILE → Save Scene... / Open Scene...** for `.fscene` files. The versioned,
little-endian format includes objects, editable transforms, lights, shared
materials, selection, camera, grid/animation settings and the entire normalized
mesh pool. It does not save transient picking data, animation frame counters or
Play snapshots. Files are self-contained: original OBJ paths are not required
when opening on another machine. Opening replaces both the scene and mesh pool.
Corrupt or incompatible files leave the current scene untouched. Saving uses a
temporary file beside the destination and replaces it only after a successful
write/flush. Stop Play before opening, saving or importing.

**FILE → Import OBJ...** opens a Windows file dialog, loads the mesh and adds a
selected mesh object. Unicode file paths are supported; mesh names are shortened
to 15 lowercase ASCII characters, replacing non-identifier characters with
underscores. If that name already exists, rename the source file
before importing. Engine limits remain 32 objects, 8 meshes, 4096 vertices and
4096 faces **across the mesh pool**; scene files are limited to 64 KiB, OBJ files
to 16 MiB. Invalid OBJ records or exhausted pools reject the import without
partially adding geometry. Meshes are centered and normalized, not imported in
their original world-space scale.

### Aimable lights

Select a light in the hierarchy and change **Light type** from Point to Spot
(click the value or use either button). Edit **Rotation X** to tilt the beam
from straight down and **Rotation Y** to change its heading. The Rotate tool
also supports lights. **Cone angle** is the full beam width in degrees
(10..160); its value can be scrubbed or typed like other numeric properties.
Roll does not change a circular spotlight's beam. Point lights ignore aiming
angles. **Shadows** toggles ground-plane shadows for that light.

The offline command parser and approval-gated Ollama proposals support:

```text
select light_4
light spot
rotate x 45
rotate y 30
cone 60
shadows on
```

Switch back with `light point`. Saved scene files use version 4 and retain each
light's color channels, alpha, mode, cone width and shadow settings, plus material
preset inheritance. Versions 1–3 remain loadable; version 1 and 2 lights use
alpha 255, and version 1 lights become shadow-casting point lights with a
60-degree cone setting. Older Studio builds cannot open version 4 files.

### Ground-plane shadows

The viewport now has a lit ground surface at `GRID_Y`, covering the same
800-by-800 world-unit area as the grid. Turning grid lines off does not hide the
ground. Cubes, spheres and loaded meshes cast shadows from their transformed
geometry, including stretch and rotation. Each light's overlapping faces and
casters form one shadow mask; other lights still illuminate those regions.
Disabled, zero-intensity, zero-alpha or below-ground lights do not cast ground shadows.

This first implementation uses a **128-by-128 world-space ground mask** to keep
the integer-only renderer fast on both hosts. Shadow and beam edges can look
pixelated. Spotlight cutoff is hard-edged and object lighting remains per-face,
as in the existing flat-shaded renderer. Selected spotlights show a cone and
aim-axis guide. Shadows fall **only on the finite ground plane**, not on other
objects; object-to-object shadows, self-shadowing and soft shadows are not yet
implemented.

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
It is statically linked, so no extra runtime DLLs are needed beyond Windows'
system libraries.

### Fortress OS ISO

Requires GCC, NASM, GNU ld, xorriso, and make.

```sh
make iso
make run
```

Use `make run-bios` for the BIOS boot path. The default UEFI ISO path is
`make run`. `make` with no target builds the kernel and EXE; `make iso` packages
the bootable image.

### Focused validation

```sh
make test            # scene format, OBJ, AI, UI and lighting/shadows; ASan/UBSan
make test-win-files  # Windows save/open/import I/O, with scripted dialog choices
make test-win-input  # Windows wheel accumulation, fast clicks and focus loss
make test-ollama     # live Windows Ollama request; requires an installed model
```

The Windows tests run directly from WSL. The live test exercises the provider,
validates cube and spotlight proposals and verifies that the scene is unchanged before
approval. The portable UI test covers apply/discard, stale proposals and wheel
zoom bounds. Lighting tests cover beam direction, point-light compatibility,
shadow movement/overlap, multiple-light fill, transformed mesh/sphere casters,
foreground isolation and camera/light-plane clipping. The render tests also
cover intersecting imported meshes in both draw orders, depth interpolation,
shared triangle edges, ground occlusion and near-plane clipping.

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

- Additional AI providers and richer scene-generation commands (local Ollama
  through WinHTTP and approval-gated editor commands are implemented)
- Additional asset formats and larger scene/mesh capacities
- Linux and macOS hosts (e.g. SDL or native)
- Object-to-object and soft shadows (ground-plane shadows are implemented)
- 3D panel mode (studio panels as surfaces in the scene)
- Webcam capture and voice recognition through host APIs
- Fortress OS: xHCI USB HID, ACPI shutdown, networking stack
