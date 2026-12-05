#ifndef RENDER3D_H
#define RENDER3D_H

#include "gfx.h"
#include "scene.h"

void render_scene(struct scene *s, struct rect viewport);
/* Returns the object index nearest the point, or -1. */
int render_pick(const struct scene *s, int x, int y);

#endif
