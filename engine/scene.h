#ifndef SCENE_H
#define SCENE_H

#include <stdint.h>

#define SCENE_MAX_OBJECTS 32
#define SCENE_MAX_MATERIALS 64
#define SCENE_NAME_LEN 24
#define MATERIAL_NAME_LEN 16

enum object_kind {
    OBJECT_CUBE,
    OBJECT_EMPTY,
    OBJECT_SPHERE,
    OBJECT_MESH,
    OBJECT_LIGHT,
};

struct material {
    int used;
    char name[MATERIAL_NAME_LEN];
    uint32_t base_color;
    int roughness; /* 0 (mirror) .. 100 (chalk) */
    int metallic;  /* 0 (dielectric) .. 100 (metal) */
};

#define MATERIAL_OVERRIDE_COLOR 1
#define MATERIAL_OVERRIDE_ROUGHNESS 2
#define MATERIAL_OVERRIDE_METALLIC 4
#define MATERIAL_OVERRIDE_ALL 7

struct scene_object {
    int used;
    enum object_kind kind;
    char name[SCENE_NAME_LEN];
    int x;
    int y;
    int z;
    int scale;
    /* Per-axis stretch in percent, applied on top of the uniform scale. */
    int stretch[3];
    int spin;
    int angle; /* rotation about Y (yaw), 256 units per turn */
    int pitch; /* rotation about X */
    int roll;  /* rotation about Z */
    int material;
    int mesh;
    /* Lights only. */
    uint32_t light_color;
    int intensity;
    int light_alpha; /* 0..255, scales emitted light independently of intensity */
    int spotlight;
    int cone; /* Full spotlight cone angle in degrees, 10..160. */
    int cast_shadows;
    /* Filled in by the renderer for viewport picking. */
    int screen_x;
    int screen_y;
    int screen_r;
    int visible;
};

struct scene {
    struct scene_object objects[SCENE_MAX_OBJECTS];
    struct material materials[SCENE_MAX_MATERIALS];
    /* Zero means a base material; otherwise parent index plus one. */
    int material_parent[SCENE_MAX_MATERIALS];
    unsigned int material_overrides[SCENE_MAX_MATERIALS];
    int selected;
    int camera_yaw;
    int camera_pitch;
    int camera_distance;
    int animate;
    int show_grid;
    unsigned int frame;
};

#define GRID_Y (-100)

void scene_reset(struct scene *s);
int scene_add(struct scene *s, enum object_kind kind, int material);
int scene_add_mesh(struct scene *s, int mesh, int material);
int scene_add_light(struct scene *s, uint32_t color, int intensity);
void scene_delete(struct scene *s, int index);
int scene_duplicate(struct scene *s, int index);
int scene_count(const struct scene *s);
int scene_count_kind(const struct scene *s, enum object_kind kind);
int scene_find(const struct scene *s, const char *name);
int scene_find_material(const struct scene *s, const char *name);
int scene_material_count(const struct scene *s);
int scene_material_create(struct scene *s, int source, int preset);
int scene_material_duplicate(struct scene *s, int source);
/* Resolve preset overrides into a caller-owned material for rendering or display. */
void scene_material_resolve(const struct scene *s, int index, struct material *out);
struct scene_object *scene_selected(struct scene *s);
/* Returns the stored material identity, not its resolved preset values. */
const struct material *scene_object_material(const struct scene *s, const struct scene_object *o);
/* Swatch color for UI: material base color, light color, or gray for empties. */
uint32_t scene_object_color(const struct scene *s, const struct scene_object *o);
const char *scene_kind_name(const struct scene_object *o);
/* Half-height of the object along Y (scale * stretch), used to rest it on the grid. */
int scene_half_height(const struct scene_object *o);
/* Beam axis in world space, scaled by 1024; pitch zero points straight down. */
void scene_light_direction(const struct scene_object *o, int out[3]);
void scene_animate(struct scene *s);

#endif
