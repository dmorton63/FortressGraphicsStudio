#ifndef SCENE_H
#define SCENE_H

#include <stdint.h>

#define SCENE_MAX_OBJECTS 32
#define SCENE_NAME_LEN 24

enum object_kind {
    OBJECT_CUBE,
    OBJECT_EMPTY,
    OBJECT_SPHERE,
};

struct scene_object {
    int used;
    enum object_kind kind;
    char name[SCENE_NAME_LEN];
    int x;
    int y;
    int z;
    int scale;
    int spin;
    int angle;
    uint32_t color;
    /* Filled in by the renderer for viewport picking. */
    int screen_x;
    int screen_y;
    int screen_r;
    int visible;
};

struct scene {
    struct scene_object objects[SCENE_MAX_OBJECTS];
    int selected;
    int camera_yaw;
    int camera_pitch;
    int camera_distance;
    int animate;
    int show_grid;
    unsigned int frame;
};

void scene_reset(struct scene *s);
int scene_add(struct scene *s, enum object_kind kind, uint32_t color);
void scene_delete(struct scene *s, int index);
int scene_duplicate(struct scene *s, int index);
int scene_count(const struct scene *s);
int scene_find(const struct scene *s, const char *name);
struct scene_object *scene_selected(struct scene *s);
void scene_animate(struct scene *s);

#endif
