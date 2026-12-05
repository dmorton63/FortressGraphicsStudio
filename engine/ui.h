#ifndef UI_H
#define UI_H

#include "scene.h"

void ui_init(struct scene *s);
void ui_update(void);
/* Recomputes the panel layout after the framebuffer size changed. */
void ui_resize(void);
void ui_draw(void);

#endif
