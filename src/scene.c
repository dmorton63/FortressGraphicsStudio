#include "scene.h"
#include "gfx.h"
#include "util.h"

static unsigned int name_counter;

void scene_reset(struct scene *s)
{
    memset(s, 0, sizeof(*s));
    name_counter = 0;
    s->selected = -1;
    s->camera_yaw = 32;
    s->camera_pitch = 18;
    s->camera_distance = 600;
    s->animate = 1;
    s->show_grid = 1;

    int hero = scene_add(s, OBJECT_CUBE, rgb(70, 150, 255));
    s->objects[hero].spin = 2;
    s->objects[hero].x = 0;
    s->objects[hero].z = 0;
    int left = scene_add(s, OBJECT_CUBE, rgb(240, 120, 60));
    s->objects[left].x = -190;
    s->objects[left].z = 0;
    s->objects[left].scale = 60;
    int right = scene_add(s, OBJECT_CUBE, rgb(90, 220, 140));
    s->objects[right].x = 190;
    s->objects[right].z = 80;
    s->objects[right].scale = 50;
    s->objects[right].spin = -1;
    s->selected = hero;
}

int scene_add(struct scene *s, enum object_kind kind, uint32_t color)
{
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        struct scene_object *o = &s->objects[i];
        if (o->used) continue;
        memset(o, 0, sizeof(*o));
        o->used = 1;
        o->kind = kind;
        o->scale = kind == OBJECT_EMPTY ? 40 : 80;
        o->y = kind == OBJECT_EMPTY ? 0 : -100 + o->scale;
        o->color = color;
        name_counter++;
        /* Spread new objects over the grid so they don't spawn inside each other. */
        o->x = ((int)(name_counter % 5) - 2) * 130;
        o->z = -180 + (int)((name_counter / 5) % 3) * 180;
        k_format(o->name, sizeof(o->name), "%s_%u",
                 kind == OBJECT_CUBE ? "Cube" : kind == OBJECT_SPHERE ? "Sphere" : "Empty",
                 name_counter);
        s->selected = i;
        return i;
    }
    return -1;
}

void scene_delete(struct scene *s, int index)
{
    if (index < 0 || index >= SCENE_MAX_OBJECTS || !s->objects[index].used) return;
    s->objects[index].used = 0;
    s->selected = -1;
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        if (s->objects[i].used) {
            s->selected = i;
            break;
        }
    }
}

int scene_duplicate(struct scene *s, int index)
{
    if (index < 0 || index >= SCENE_MAX_OBJECTS || !s->objects[index].used) return -1;
    struct scene_object source = s->objects[index];
    int copy = scene_add(s, source.kind, source.color);
    if (copy < 0) return -1;
    struct scene_object *o = &s->objects[copy];
    o->x = source.x + 40;
    o->y = source.y;
    o->z = source.z + 40;
    o->scale = source.scale;
    o->spin = source.spin;
    o->angle = source.angle;
    return copy;
}

int scene_count(const struct scene *s)
{
    int n = 0;
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) n += s->objects[i].used ? 1 : 0;
    return n;
}

int scene_find(const struct scene *s, const char *name)
{
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        if (!s->objects[i].used) continue;
        const char *a = s->objects[i].name;
        const char *b = name;
        while (*a != '\0' && k_tolower(*a) == k_tolower(*b)) {
            a++;
            b++;
        }
        if (*a == '\0' && *b == '\0') return i;
    }
    return -1;
}

struct scene_object *scene_selected(struct scene *s)
{
    if (s->selected < 0 || s->selected >= SCENE_MAX_OBJECTS) return 0;
    if (!s->objects[s->selected].used) return 0;
    return &s->objects[s->selected];
}

void scene_animate(struct scene *s)
{
    s->frame++;
    if (!s->animate) return;
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        struct scene_object *o = &s->objects[i];
        if (o->used) o->angle = (o->angle + o->spin) & 255;
    }
}
