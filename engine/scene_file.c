#include "scene_file.h"
#include "mesh.h"
#include <stdint.h>
#include <string.h>

#define LEGACY_MATERIALS 16

struct stream {
    unsigned char *out;
    const unsigned char *in;
    size_t size, pos;
    int ok;
};

static void put8(struct stream *s, unsigned int v)
{
    if (s->out) {
        if (s->pos >= s->size) { s->ok = 0; return; }
        s->out[s->pos] = (unsigned char)v;
    }
    s->pos++;
}

static void put16(struct stream *s, unsigned int v)
{
    put8(s, v); put8(s, v >> 8);
}

static void put32(struct stream *s, uint32_t v)
{
    put16(s, v); put16(s, v >> 16);
}

static unsigned int get8(struct stream *s)
{
    if (s->pos >= s->size) { s->ok = 0; return 0; }
    return s->in[s->pos++];
}

static unsigned int get16(struct stream *s)
{
    unsigned int a = get8(s), b = get8(s);
    return a | (b << 8);
}

static uint32_t get32(struct stream *s)
{
    uint32_t a = get16(s), b = get16(s);
    return a | (b << 16);
}

static int getint(struct stream *s)
{
    uint32_t v = get32(s);
    return v <= INT32_MAX ? (int)v : -1 - (int)(UINT32_MAX - v);
}

static int getshort(struct stream *s)
{
    unsigned int v = get16(s);
    return v <= 32767 ? (int)v : -1 - (int)(65535u - v);
}

static uint32_t crc32(const unsigned char *p, size_t n)
{
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < n; i++) {
        crc ^= p[i];
        for (int j = 0; j < 8; j++)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static int valid_name(const char *s, size_t n)
{
    if (!s[0]) return 0;
    for (size_t i = 1; i < n; i++) if (!s[i]) return 1;
    return 0;
}

static void put_name(struct stream *s, const char *name, size_t n)
{
    int ended = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = ended ? 0 : (unsigned char)name[i];
        if (!c) ended = 1;
        put8(s, c);
    }
}

static void get_name(struct stream *s, char *name, size_t n)
{
    for (size_t i = 0; i < n; i++) name[i] = (char)get8(s);
}

static int between(int x, int lo, int hi) { return x >= lo && x <= hi; }

static int valid_scene(const struct scene *s, int meshes_count)
{
    int gap = 0, material_count = 0;
    if (!s || !between(s->camera_yaw, 0, 255) ||
        !between(s->camera_pitch, -21, 61) || !between(s->camera_distance, 210, 1639) ||
        !between(s->animate, 0, 1) || !between(s->show_grid, 0, 1)) return 0;
    for (int i = 0; i < SCENE_MAX_MATERIALS; i++) {
        const struct material *m = &s->materials[i];
        if (!between(m->used, 0, 1)) return 0;
        if (!m->used) { gap = 1; continue; }
        if (gap || !valid_name(m->name, sizeof(m->name)) || m->base_color > 0xffffffu ||
            !between(m->roughness, 0, 100) || !between(m->metallic, 0, 100)) return 0;
        material_count++;
    }
    if (!material_count || !between(s->selected, -1, SCENE_MAX_OBJECTS - 1) ||
        (s->selected >= 0 && !s->objects[s->selected].used)) return 0;
    for (int i = 0; i < material_count; i++) {
        int parent = s->material_parent[i];
        if (!between(parent, 0, material_count) || parent == i + 1 ||
            (parent && s->material_parent[parent - 1]) ||
            (s->material_overrides[i] & ~MATERIAL_OVERRIDE_ALL) ||
            (!parent && s->material_overrides[i])) return 0;
    }
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        const struct scene_object *o = &s->objects[i];
        if (!between(o->used, 0, 1)) return 0;
        if (!o->used) continue;
        if (!between((int)o->kind, OBJECT_CUBE, OBJECT_LIGHT) ||
            !valid_name(o->name, sizeof(o->name)) ||
            !between(o->x, -100000, 100000) || !between(o->y, -100000, 100000) ||
            !between(o->z, -100000, 100000) || !between(o->scale, 5, 300) ||
            !between(o->spin, -16, 16) || !between(o->angle, 0, 255) ||
            !between(o->pitch, 0, 255) || !between(o->roll, 0, 255) ||
            !between(o->material, 0, material_count - 1) ||
            (o->kind == OBJECT_MESH ? !between(o->mesh, 0, meshes_count - 1) : o->mesh != -1) ||
            o->light_color > 0xffffffu || !between(o->intensity, 0, 300)) return 0;
        if (o->kind == OBJECT_LIGHT && (!between(o->light_alpha, 0, 255) || !between(o->spotlight, 0, 1) ||
            !between(o->cone, 10, 160) || !between(o->cast_shadows, 0, 1))) return 0;
        for (int j = 0; j < 3; j++) if (!between(o->stretch[j], 10, 1000)) return 0;
    }
    return 1;
}

static void write_payload(struct stream *w, const struct scene *s, const struct mesh *meshes, int count)
{
    put32(w, (uint32_t)s->selected); put32(w, (uint32_t)s->camera_yaw);
    put32(w, (uint32_t)s->camera_pitch); put32(w, (uint32_t)s->camera_distance);
    put32(w, (uint32_t)s->animate); put32(w, (uint32_t)s->show_grid);
    for (int i = 0; i < LEGACY_MATERIALS; i++) {
        const struct material *m = &s->materials[i];
        put32(w, (uint32_t)m->used);
        if (!m->used) continue;
        put_name(w, m->name, sizeof(m->name));
        put32(w, m->base_color); put32(w, (uint32_t)m->roughness); put32(w, (uint32_t)m->metallic);
    }
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        const struct scene_object *o = &s->objects[i];
        put32(w, (uint32_t)o->used);
        if (!o->used) continue;
        put_name(w, o->name, sizeof(o->name)); put32(w, (uint32_t)o->kind);
        put32(w, (uint32_t)o->x); put32(w, (uint32_t)o->y); put32(w, (uint32_t)o->z);
        put32(w, (uint32_t)o->scale);
        for (int j = 0; j < 3; j++) put32(w, (uint32_t)o->stretch[j]);
        put32(w, (uint32_t)o->spin); put32(w, (uint32_t)o->angle);
        put32(w, (uint32_t)o->pitch); put32(w, (uint32_t)o->roll);
        put32(w, (uint32_t)o->material); put32(w, (uint32_t)o->mesh);
        put32(w, o->light_color); put32(w, (uint32_t)o->intensity);
    }
    put32(w, (uint32_t)count);
    for (int i = 0; i < count; i++) {
        const struct mesh *m = &meshes[i];
        put_name(w, m->name, sizeof(m->name));
        put32(w, (uint32_t)m->vertex_count); put32(w, (uint32_t)m->face_count);
        put32(w, (uint32_t)m->half_height);
        for (int j = 0; j < m->vertex_count; j++) {
            put16(w, (uint16_t)m->vertices[j].x); put16(w, (uint16_t)m->vertices[j].y);
            put16(w, (uint16_t)m->vertices[j].z);
        }
        for (int j = 0; j < m->face_count; j++)
            for (int k = 0; k < 4; k++) put16(w, m->faces[j].v[k]);
    }
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        const struct scene_object *o = &s->objects[i];
        if (!o->used || o->kind != OBJECT_LIGHT) continue;
        put32(w, (uint32_t)o->spotlight);
        put32(w, (uint32_t)o->cone);
        put32(w, (uint32_t)o->cast_shadows);
    }
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        const struct scene_object *o = &s->objects[i];
        if (o->used && o->kind == OBJECT_LIGHT) put32(w, (uint32_t)o->light_alpha);
    }
    int materials = scene_material_count(s);
    int extra = materials > LEGACY_MATERIALS ? materials - LEGACY_MATERIALS : 0;
    put32(w, (uint32_t)extra);
    for (int i = LEGACY_MATERIALS; i < materials; i++) {
        const struct material *m = &s->materials[i];
        put_name(w, m->name, sizeof(m->name));
        put32(w, m->base_color); put32(w, (uint32_t)m->roughness); put32(w, (uint32_t)m->metallic);
    }
    for (int i = 0; i < materials; i++) {
        put32(w, (uint32_t)s->material_parent[i]);
        put32(w, s->material_overrides[i]);
    }
}

static int snapshot_meshes(struct mesh *items)
{
    int count = mesh_count();
    if (count < 0 || count > MESH_MAX) return -1;
    for (int i = 0; i < count; i++) items[i] = *mesh_get(i);
    return mesh_validate_pool(items, count) ? count : -1;
}

size_t scene_file_size(const struct scene *scene)
{
    struct mesh items[MESH_MAX];
    int count = snapshot_meshes(items);
    struct stream w = {0, 0, 0, 16, 1};
    if (count < 0 || !valid_scene(scene, count)) return 0;
    write_payload(&w, scene, items, count);
    return w.pos <= SCENE_FILE_MAX_SIZE ? w.pos : 0;
}

int scene_file_encode(const struct scene *scene, void *buffer, size_t capacity, size_t *written)
{
    struct mesh items[MESH_MAX];
    size_t size = scene_file_size(scene);
    int count;
    struct stream w;
    if (written) *written = 0;
    if (!size || !buffer || capacity < size) return 0;
    count = snapshot_meshes(items);
    if (count < 0) return 0;
    w = (struct stream){buffer, 0, capacity, 0, 1};
    put8(&w, 'F'); put8(&w, 'S'); put8(&w, 'C'); put8(&w, 'N');
    put32(&w, 4); put32(&w, (uint32_t)size); put32(&w, 0);
    write_payload(&w, scene, items, count);
    if (!w.ok || w.pos != size) return 0;
    w.pos = 12;
    put32(&w, crc32((const unsigned char *)buffer + 16, size - 16));
    if (written) *written = size;
    return 1;
}

int scene_file_decode(struct scene *scene, const void *buffer, size_t size)
{
    static struct mesh items[MESH_MAX];
    static struct mesh_vertex vertices[MESH_MAX_VERTICES];
    static struct mesh_face faces[MESH_MAX_FACES];
    struct scene result;
    struct stream r = {0, buffer, size, 0, 1};
    int nv = 0, nf = 0, count;
    if (!scene || !buffer || size < 16 || size > SCENE_FILE_MAX_SIZE) return 0;
    if (get8(&r) != 'F' || get8(&r) != 'S' || get8(&r) != 'C' || get8(&r) != 'N') return 0;
    uint32_t version = get32(&r);
    if ((version < 1 || version > 4) || get32(&r) != size) return 0;
    if (get32(&r) != crc32((const unsigned char *)buffer + 16, size - 16)) return 0;
    memset(&result, 0, sizeof(result));
    result.selected = getint(&r); result.camera_yaw = getint(&r);
    result.camera_pitch = getint(&r); result.camera_distance = getint(&r);
    result.animate = getint(&r); result.show_grid = getint(&r);
    for (int i = 0; i < LEGACY_MATERIALS; i++) {
        struct material *m = &result.materials[i];
        m->used = getint(&r);
        if (m->used != 0 && m->used != 1) return 0;
        if (!m->used) continue;
        get_name(&r, m->name, sizeof(m->name));
        m->base_color = get32(&r); m->roughness = getint(&r); m->metallic = getint(&r);
    }
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        struct scene_object *o = &result.objects[i];
        o->used = getint(&r);
        if (o->used != 0 && o->used != 1) return 0;
        if (!o->used) continue;
        get_name(&r, o->name, sizeof(o->name));
        { int kind = getint(&r); if (!between(kind, OBJECT_CUBE, OBJECT_LIGHT)) return 0;
          o->kind = (enum object_kind)kind; }
        o->x = getint(&r); o->y = getint(&r); o->z = getint(&r); o->scale = getint(&r);
        for (int j = 0; j < 3; j++) o->stretch[j] = getint(&r);
        o->spin = getint(&r); o->angle = getint(&r);
        o->pitch = getint(&r); o->roll = getint(&r);
        o->material = getint(&r); o->mesh = getint(&r);
        o->light_color = get32(&r); o->intensity = getint(&r);
    }
    count = getint(&r);
    if (!r.ok || !between(count, 0, MESH_MAX)) return 0;
    for (int i = 0; i < count; i++) {
        struct mesh *m = &items[i];
        get_name(&r, m->name, sizeof(m->name));
        m->vertex_count = getint(&r); m->face_count = getint(&r); m->half_height = getint(&r);
        if (!r.ok || !between(m->vertex_count, 1, MESH_MAX_VERTICES - nv) ||
            !between(m->face_count, 1, MESH_MAX_FACES - nf)) return 0;
        m->vertices = vertices + nv; m->faces = faces + nf;
        for (int j = 0; j < m->vertex_count; j++) {
            vertices[nv + j].x = (int16_t)getshort(&r);
            vertices[nv + j].y = (int16_t)getshort(&r);
            vertices[nv + j].z = (int16_t)getshort(&r);
        }
        for (int j = 0; j < m->face_count; j++)
            for (int k = 0; k < 4; k++) faces[nf + j].v[k] = (uint16_t)get16(&r);
        nv += m->vertex_count; nf += m->face_count;
    }
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        struct scene_object *o = &result.objects[i];
        if (!o->used || o->kind != OBJECT_LIGHT) continue;
        o->spotlight = version >= 2 ? getint(&r) : 0;
        o->cone = version >= 2 ? getint(&r) : 60;
        o->cast_shadows = version >= 2 ? getint(&r) : 1;
    }
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        struct scene_object *o = &result.objects[i];
        if (o->used && o->kind == OBJECT_LIGHT) o->light_alpha = version >= 3 ? getint(&r) : 255;
    }
    if (version >= 4) {
        int extra = getint(&r);
        if (!r.ok || !between(extra, 0, SCENE_MAX_MATERIALS - LEGACY_MATERIALS) ||
            (extra && scene_material_count(&result) != LEGACY_MATERIALS)) return 0;
        for (int i = LEGACY_MATERIALS; i < LEGACY_MATERIALS + extra; i++) {
            struct material *m = &result.materials[i];
            m->used = 1;
            get_name(&r, m->name, sizeof(m->name));
            m->base_color = get32(&r); m->roughness = getint(&r); m->metallic = getint(&r);
        }
        int materials = scene_material_count(&result);
        for (int i = 0; i < materials; i++) {
            result.material_parent[i] = getint(&r);
            result.material_overrides[i] = get32(&r);
        }
    }
    if (!r.ok || r.pos != size || !valid_scene(&result, count) ||
        !mesh_validate_pool(items, count)) return 0;
    if (!mesh_replace_pool(items, count)) return 0;
    *scene = result;
    return 1;
}
