#ifndef RENDER3D_H
#define RENDER3D_H

#include "gfx.h"
#include "scene.h"

enum gizmo_mode {
    GIZMO_NONE,
    GIZMO_MOVE,
    GIZMO_ROTATE,
    GIZMO_SCALE,
};

/* Gizmo handles: 0..2 = X/Y/Z axis (or ring), GIZMO_CENTER = free/uniform handle. */
#define GIZMO_CENTER 3

/* Wireframe draws all mesh edges, including back-facing and occluded edges. */
void render_scene(struct scene *s, struct rect viewport, int wireframe);
/* Returns the object index under the point, or -1. */
int render_pick(const struct scene *s, int x, int y);

/* Draws the transform gizmo for the selected object using the last render_scene camera. */
void render_gizmo(const struct scene *s, enum gizmo_mode mode, int hot_handle);
/* Returns the gizmo handle under the point, or -1. */
int render_gizmo_pick(int x, int y);
/* Screen-space drag vector for a handle: for axes, pixels covered by *world_len units along the
 * axis; for rings, pixels covered by 8 angle units of rotation at the grabbed point. */
void render_gizmo_drag_vector(int handle, int x, int y, int *vx, int *vy, int *world_len);

/* Small lit preview of a material on a sphere. */
void render_material_ball(int cx, int cy, int r, const struct material *m);
/* Small lit preview of a primitive or mesh rotating in a box. */
void render_object_preview(enum object_kind kind, int mesh, const struct material *m, struct rect r,
                           int yaw);

#endif
