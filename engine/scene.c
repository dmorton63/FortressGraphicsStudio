#include "scene.h"
#include "gfx.h"
#include "mesh.h"
#include "util.h"
#include "trig.h"

static unsigned int name_counter;

static const struct material default_materials[] = {
    {1, "Blue", 0x4696ff, 55, 0},    {1, "Orange", 0xf0783c, 55, 0},
    {1, "Green", 0x5adc8c, 55, 0},   {1, "Red", 0xe04848, 40, 0},
    {1, "Yellow", 0xf0d040, 55, 0},  {1, "Purple", 0xa070f0, 45, 0},
    {1, "White", 0xe8e8e8, 60, 0},   {1, "Gray", 0x8890a0, 70, 0},
    {1, "Cyan", 0x40d8e0, 50, 0},    {1, "Pink", 0xf080c0, 50, 0},
    {1, "Gold", 0xf0b840, 25, 100},  {1, "Chrome", 0xd8dce4, 8, 100},
    {1, "Copper", 0xd88050, 35, 100}, {1, "Plastic", 0xe03838, 10, 0},
    {1, "Rubber", 0x34343c, 95, 0},
};
#define DEFAULT_MATERIAL_COUNT ((int)(sizeof(default_materials) / sizeof(default_materials[0])))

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
    for (int i = 0; i < DEFAULT_MATERIAL_COUNT; i++) s->materials[i] = default_materials[i];

    int hero = scene_add(s, OBJECT_CUBE, scene_find_material(s, "Blue"));
    s->objects[hero].spin = 2;
    s->objects[hero].x = 0;
    s->objects[hero].z = 0;

    int left = scene_add(s, OBJECT_SPHERE, scene_find_material(s, "Gold"));
    s->objects[left].x = -200;
    s->objects[left].z = 0;
    s->objects[left].scale = 60;
    s->objects[left].y = GRID_Y + 60;

    int torus = mesh_find("torus");
    int right = torus >= 0 ? scene_add_mesh(s, torus, scene_find_material(s, "Chrome"))
                           : scene_add(s, OBJECT_CUBE, scene_find_material(s, "Green"));
    s->objects[right].x = 200;
    s->objects[right].z = 80;
    s->objects[right].scale = 70;
    s->objects[right].y = GRID_Y + scene_half_height(&s->objects[right]);
    s->objects[right].spin = -1;

    int key = scene_add_light(s, rgb(255, 236, 210), 110);
    s->objects[key].x = -260;
    s->objects[key].y = 320;
    s->objects[key].z = -260;
    int fill = scene_add_light(s, rgb(150, 180, 255), 45);
    s->objects[fill].x = 320;
    s->objects[fill].y = 140;
    s->objects[fill].z = -120;

    s->selected = hero;
}

static struct scene_object *alloc_object(struct scene *s, enum object_kind kind, const char *base)
{
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        struct scene_object *o = &s->objects[i];
        if (o->used) continue;
        memset(o, 0, sizeof(*o));
        o->kind = kind;
        o->scale = kind == OBJECT_EMPTY ? 40 : kind == OBJECT_LIGHT ? 20 : 80;
        o->stretch[0] = o->stretch[1] = o->stretch[2] = 100;
        o->mesh = -1;
        name_counter++;
        /* Spread new objects over the grid so they don't spawn inside each other. */
        o->x = ((int)(name_counter % 5) - 2) * 130;
        o->z = -180 + (int)((name_counter / 5) % 3) * 180;
        o->y = kind == OBJECT_EMPTY ? 0 : kind == OBJECT_LIGHT ? 220 : GRID_Y + o->scale;
        k_format(o->name, sizeof(o->name), "%s_%u", base, name_counter);
        while (scene_find(s, o->name) >= 0) {
            name_counter++;
            k_format(o->name, sizeof(o->name), "%s_%u", base, name_counter);
        }
        o->used = 1;
        s->selected = i;
        return o;
    }
    return 0;
}

int scene_add(struct scene *s, enum object_kind kind, int material)
{
    const char *base = kind == OBJECT_CUBE ? "Cube" : kind == OBJECT_SPHERE ? "Sphere"
                     : kind == OBJECT_LIGHT ? "Light" : kind == OBJECT_MESH ? "Mesh" : "Empty";
    struct scene_object *o = alloc_object(s, kind, base);
    if (o == 0) return -1;
    o->material = material >= 0 ? material : 0;
    return (int)(o - s->objects);
}

int scene_add_mesh(struct scene *s, int mesh, int material)
{
    const struct mesh *m = mesh_get(mesh);
    if (m == 0) return -1;
    char base[MESH_NAME_LEN];
    k_strcpy(base, m->name, sizeof(base));
    if (base[0] >= 'a' && base[0] <= 'z') base[0] = (char)(base[0] - 32);
    struct scene_object *o = alloc_object(s, OBJECT_MESH, base);
    if (o == 0) return -1;
    o->mesh = mesh;
    o->material = material >= 0 ? material : 0;
    return (int)(o - s->objects);
}

int scene_add_light(struct scene *s, uint32_t color, int intensity)
{
    struct scene_object *o = alloc_object(s, OBJECT_LIGHT, "Light");
    if (o == 0) return -1;
    o->light_color = color;
    o->intensity = intensity;
    o->light_alpha = 255;
    o->cone = 60;
    o->cast_shadows = 1;
    return (int)(o - s->objects);
}

void scene_light_direction(const struct scene_object *o, int out[3])
{
    int tilt = isin(o->pitch);
    out[0] = tilt * isin(o->angle) / 1024;
    out[1] = -icos(o->pitch);
    out[2] = -tilt * icos(o->angle) / 1024;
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
    int copy = source.kind == OBJECT_MESH ? scene_add_mesh(s, source.mesh, source.material)
                                          : scene_add(s, source.kind, source.material);
    if (copy < 0) return -1;
    struct scene_object *o = &s->objects[copy];
    char name[SCENE_NAME_LEN];
    k_strcpy(name, o->name, sizeof(name));
    *o = source;
    k_strcpy(o->name, name, sizeof(o->name));
    o->x = source.x + 40;
    o->z = source.z + 40;
    return copy;
}

int scene_count(const struct scene *s)
{
    int n = 0;
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) n += s->objects[i].used ? 1 : 0;
    return n;
}

int scene_count_kind(const struct scene *s, enum object_kind kind)
{
    int n = 0;
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        n += s->objects[i].used && s->objects[i].kind == kind ? 1 : 0;
    }
    return n;
}

static int name_matches(const char *a, const char *b)
{
    while (*a != '\0' && k_tolower(*a) == k_tolower(*b)) {
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

int scene_find(const struct scene *s, const char *name)
{
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        if (s->objects[i].used && name_matches(s->objects[i].name, name)) return i;
    }
    return -1;
}

int scene_find_material(const struct scene *s, const char *name)
{
    for (int i = 0; i < SCENE_MAX_MATERIALS; i++) {
        if (s->materials[i].used && name_matches(s->materials[i].name, name)) return i;
    }
    if (name_matches("grey", name)) return scene_find_material(s, "gray");
    return -1;
}

int scene_material_count(const struct scene *s)
{
    int n = 0;
    while (n < SCENE_MAX_MATERIALS && s->materials[n].used) n++;
    return n;
}

int scene_material_create(struct scene *s, int source, int preset)
{
    int count = scene_material_count(s);
    if (count >= SCENE_MAX_MATERIALS || source < 0 || source >= count ||
        (preset && s->material_parent[source])) return -1;
    struct material *m = &s->materials[count];
    scene_material_resolve(s, source, m);
    m->used = 0;
    s->material_parent[count] = preset ? source + 1 : 0;
    s->material_overrides[count] = 0;
    for (int n = count + 1; ; n++) {
        k_format(m->name, sizeof(m->name), "%s_%d", preset ? "Preset" : "Material", n);
        if (scene_find_material(s, m->name) < 0) break;
    }
    m->used = 1;
    return count;
}

int scene_material_duplicate(struct scene *s, int source)
{
    int index = scene_material_create(s, source, 0);
    if (index < 0) return -1;
    s->materials[index].base_color = s->materials[source].base_color;
    s->materials[index].roughness = s->materials[source].roughness;
    s->materials[index].metallic = s->materials[source].metallic;
    s->material_parent[index] = s->material_parent[source];
    s->material_overrides[index] = s->material_overrides[source];
    return index;
}

void scene_material_resolve(const struct scene *s, int index, struct material *out)
{
    if (index < 0 || index >= SCENE_MAX_MATERIALS || !s->materials[index].used) index = 0;
    *out = s->materials[index];
    int parent = s->material_parent[index] - 1;
    if (parent < 0) return;
    unsigned int mask = s->material_overrides[index];
    if (!(mask & MATERIAL_OVERRIDE_COLOR)) out->base_color = s->materials[parent].base_color;
    if (!(mask & MATERIAL_OVERRIDE_ROUGHNESS)) out->roughness = s->materials[parent].roughness;
    if (!(mask & MATERIAL_OVERRIDE_METALLIC)) out->metallic = s->materials[parent].metallic;
}

struct scene_object *scene_selected(struct scene *s)
{
    if (s->selected < 0 || s->selected >= SCENE_MAX_OBJECTS) return 0;
    if (!s->objects[s->selected].used) return 0;
    return &s->objects[s->selected];
}

const struct material *scene_object_material(const struct scene *s, const struct scene_object *o)
{
    int m = o->material;
    if (m < 0 || m >= SCENE_MAX_MATERIALS || !s->materials[m].used) m = 0;
    return &s->materials[m];
}

uint32_t scene_object_color(const struct scene *s, const struct scene_object *o)
{
    if (o->kind == OBJECT_LIGHT) return o->light_color;
    if (o->kind == OBJECT_EMPTY) return 0x828898;
    struct material resolved;
    scene_material_resolve(s, o->material, &resolved);
    return resolved.base_color;
}

const char *scene_kind_name(const struct scene_object *o)
{
    switch (o->kind) {
    case OBJECT_CUBE: return "Cube";
    case OBJECT_SPHERE: return "Sphere";
    case OBJECT_MESH: return "Mesh";
    case OBJECT_LIGHT: return "Light";
    default: return "Empty";
    }
}

int scene_half_height(const struct scene_object *o)
{
    int h = o->scale * o->stretch[1] / 100;
    if (o->kind == OBJECT_MESH) {
        const struct mesh *m = mesh_get(o->mesh);
        if (m != 0) h = h * m->half_height / 1024;
    }
    return h;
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
