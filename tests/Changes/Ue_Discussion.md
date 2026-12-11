
David Morton

Auto



What would be a good name for a material Instance like UE but in FortressStudio?
FortressStudio is an environment-authoring application that can export work to Unreal Engine, Unity, Godot, or another target engine. Avoid copying a target engine's editor terminology directly when a clearer FortressStudio term serves the artist.

Some ideas:

Familiar to UE Developers
Material Variant
Material Instance
Material Override
Material Preset
Material Profile
More Engine-Oriented
Material Asset (base material)
Material Configuration (instance)
Material Template (base)
Material Derivative (instance)
Material Definition (base)
Fortress-Themed
Material Blueprint
Material Manifest
Material Form
Material Schema
Material Facet
Material Forge
Material Imprint
Material Layer
My Favorites
If I were designing FortressStudio from scratch:

Unreal	FortressStudio
Material	Material
Material Instance	Material Preset
Material Parameter	Material Property
Material Function	Material Module
My preference:



Material
Material Preset

Reasons:

1. Non-programmers instantly understand "preset."
2. Artists already use presets in many tools.
3. It implies inheritance without needing to explain inheritance.

Example:



Metal.material
Gold.preset
Brushed.preset
Rusty.preset

This is approachable and conveys that presets inherit from a base material.
If FortressStudio is already leaning into your fortress/citadel theme, Material Imprint is particularly unique:



Stone.mat
AncientStone.imprint
CastleStone.imprint
That conveys "same material definition, different parameterized appearance" without sounding like a UE clone.

I considered **Variant** because it is technically cleaner, but **Preset** is probably easier for artists.






I think one of the things that makes UE so hard to learn is all the different options an actor can have.
My thought process is Collisions, Materials, etc should be show but you select them from the linkages or tree view of the actor.
Actor
  + Collision
  + Materials
  + Meshes
  + Etc...

Honestly, I think you're onto something that a lot of modern engine designers eventually rediscover.

One of Unreal's biggest usability problems is that an Actor appears to own everything. You click on an actor and suddenly you're staring at hundreds of unrelated properties:

Transform
Rendering
Materials
Collision
Physics
Navigation
Networking
Audio
AI
Replication
Tags
Events
Components
For a beginner, it's difficult to answer:

"What actually is this thing?"

Your tree approach naturally answers that question.

Something like:



PlayerCharacter
├─ Transform
├─ Meshes
│  └─ CharacterMesh
├─ Materials
│  ├─ Body
│  └─ Eyes
├─ Collision
│  └─ Capsule
├─ Physics
├─ Audio
├─ AI
└─ Scripts
Now the actor becomes a container of systems instead of a giant property dump.

I'd even consider making the tree the primary editor experience.

Instead of:



Actor
  Details Panel
     500 properties
You get:



Scene
 └─ CastleWall_01
     ├─ Transform
     ├─ Mesh
     ├─ Materials
     └─ Collision
When "Collision" is selected, the property panel becomes:



Collision
-----------
Type: Box
Dynamic: No
Trigger: No
Layer: World
When "Materials" is selected:



Materials
-----------
Slot 0: Brick
Slot 1: Moss
Only show what is relevant to the thing currently selected.

The philosophy I'd suggest for FortressStudio is:

"Everything is discoverable through hierarchy."

Not:

"Everything is hidden somewhere in a giant Details panel."

That aligns well with how you've already described Fortress OS itself: make structures explicit instead of magical.

You might even go one step further and stop treating Collision, Materials, and Physics as properties at all.



Actor
├─ Mesh Component
├─ Collision Component
├─ Physics Component
├─ Audio Component
└─ Script Component
Then materials belong to Mesh:



Actor
└─ Mesh Component
    ├─ Material Slot 0
    ├─ Material Slot 1
    └─ Material Slot 2
This mirrors how the engine actually works under the hood and avoids the Unreal problem where the editor UI sometimes hides the true ownership relationships.

A FortressStudio user should be able to look at the tree and immediately understand:

Actor → Mesh → Material

instead of asking:

"Why is the material setting over here while the mesh is over there?"

The more the editor hierarchy clearly represents ownership and exportable scene structure, the easier it is for artists to understand and prepare environments. FortressStudio should organize content for transfer to the target engine, not hide behind an incomplete imitation of that engine's runtime.

---

# Fortress Studio: proposed editor flow

These are design directions, not features that are all implemented today.

## Intended scope

FortressStudio allows artists to create environments for export to game engines
such as Unreal Engine, Unity, and Godot. Its primary job is authoring, arranging,
texturing, lighting, previewing, and organizing environment content.

FortressStudio is not intended to become a complete game runtime or replace the
target engine's gameplay systems. Game logic, character behavior, physics tuning,
AI, and real-time scripting can be completed in the destination engine.
FortressStudio components should therefore describe authoring structure and
portable scene intent rather than implement every target-engine subsystem.

The application can still include preview behavior and lightweight component
settings for an artist's workflow, but those values must be designed with
export in mind. The scene hierarchy should remain understandable even when the
destination engine uses different names or replaces one component with several
native objects.

## Contextual hierarchy

The scene hierarchy should let users select an object and then choose the
part they want to work on:

```text
Scene
  Cube_1
    Transform
    Mesh
    Material
  Light_1
    Transform
    Light
```

Selecting a branch shows its relevant controls in Properties, while keeping
the object selected in the scene so its gizmo and editing tools remain usable.
Start with the capabilities that exist today. Collision and physics should
only appear when supported. Materials remain shared assets linked from objects,
not private copies owned by the hierarchy.

The aim is one contextual Properties panel rather than many nested scrollable
regions. Keep the viewport central and make common changes visible immediately.

### Scene elements and components

The scene hierarchy should use plain, recognizable names. **Element** is the
general term for an object in the scene, while a more specific name describes
what it represents:

```text
Scene
├─ Rock
├─ Character
├─ Light
└─ Audio
```

An element can expand to show only the components it supports or uses:

```text
Scene
├─ Rock
│  ├─ Transform
│  ├─ Mesh
│  ├─ Materials
│  └─ Collision
├─ Character
│  ├─ Transform
│  ├─ Mesh
│  ├─ Materials
│  ├─ Skeleton
│  ├─ Animation
│  ├─ Collision
│  └─ Audio
└─ Light
   ├─ Transform
   └─ Light
```

Components that do not apply to an element should remain hidden rather than
shown as disabled placeholders. For example, a stationary rock should not show
Skeleton or Animation. An optional Audio component can be present on a rock
that produces sound, such as gravel or rolling debris, but footstep audio
belongs to the character. The character may determine the surface beneath it
and use that surface's material or sound information.

This distinction keeps the visible interface approachable:

- **Elements are containers.** An element owns a scene object's transform,
  components, and nested structure.
- **Components are abilities.** A component gives an element behavior or
  functionality, such as rendering a mesh, producing light, detecting
  collision, or playing audio.
- **Templates are conveniences.** A template preconfigures an element and its
  components so an artist can create a ready-to-use setup quickly.
- Components are added only when needed.
- Components may contain subcomponents when the relationship is meaningful. For
  example, Mesh may contain material slots, Collision may contain collider
  shapes, and Audio may contain sound entries.
- The hierarchy exposes structure; advanced or optional capabilities should
  remain available through contextual add-component actions and search.

## Workspaces and panels

Use tabs for workspaces, with dockable panels within them:

- **Scene** is the main scene and hierarchy workspace.
- Opening or creating a material opens a **Material** workspace, with room for
  a material preview and its controls.
- Panels can be detached into separate windows and docked again. The Material
  workspace can also be detached so the scene remains visible.
- A small live **scene glimpse** can be shown while focusing on the material.
- Save panel arrangements and provide a way to reset the layout. Support wide
  screens without forcing important controls to opposite edges.

## Material editing and preview

The name **Material Preset** refers to a material that inherits from a base
material and can override its properties.

Material editing should use temporary changes:

1. Edits update the material preview and scene glimpse immediately.
2. The scene preview updates every object sharing the material or preset.
3. **Cancel** discards the temporary edits and restores the original material.
4. **Accept** commits the edits to the scene. Saving the scene writes the
   accepted changes to disk.

The currently implemented material editor applies edits immediately; the
workspace, detached windows, scene glimpse and accept/cancel preview flow
remain future work.

## Startup and new scenes

Startup and **New Scene** should both begin with a clean, static scene:

- One stationary cube and a grid for orientation.
- No explicitly assigned material on the cube; it displays with a neutral
  gray default material.
- No scene light objects or automatic animation. The renderer's existing
  camera headlight keeps the cube visible until scene lights are added.

This is a proposed change; the current startup and New Scene still create the
existing populated demonstration scene.

## Future landscape mode

Landscape mode is a larger future project for creating and editing terrain
meshes. It should provide familiar terrain-editing tools found in modern
engines, including:

- Brush-based sculpting, such as raising, lowering, smoothing and flattening
  terrain, with adjustable brush size, strength and falloff.
- Selection and direct dragging of individual or multiple vertices to form
  custom hills, riverbeds and lake basins.
- Terrain material painting and undo/redo for editing operations.

Terrain shaping and visible or simulated water are separate concerns; water
rendering and behavior will need their own specification. The terrain data
model, size limits and implementation order also remain to be determined.

### Terrain sizing, tiles and resources

Before creating terrain, inspect available system resources and renderer
capabilities to suggest a safe size and estimate its resource cost. The minimum
size should follow the terrain format; the maximum should account for engine
limits and available resources. Recheck resources as they change, and warn the
user instead of silently reducing terrain size.

Allow users to add adjoining terrain tiles and focus editing on a selected tile
while neighboring tiles remain visible. Show the estimated resource cost before
adding a tile. Shared edges must remain aligned, including when sculpting across
tile boundaries.

Use culling to skip drawing loaded tiles that are not visible. For larger
landscapes, streaming can release distant tile resources and reload them as the
camera approaches. Preserve unsaved edits before unloading, and load neighbors
early enough to avoid visible gaps or broken seams. Visibility distance can be
adjustable within the available resource budget. The details of streaming,
storage and resource budgets remain future design work.