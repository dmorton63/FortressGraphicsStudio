#include "mesh.h"
#include "platform.h"
#include "util.h"

static struct mesh meshes[MESH_MAX];
static int mesh_total;
static struct mesh_vertex vertex_pool[MESH_MAX_VERTICES];
static struct mesh_face face_pool[MESH_MAX_FACES];
static int vertices_used;
static int faces_used;
/* Raw OBJ coordinates in 16.16 fixed point before normalization. */
static int64_t raw[MESH_MAX_VERTICES][3];

struct cursor {
    const char *p;
    const char *end;
};

static int at_end(const struct cursor *c) { return c->p >= c->end; }

static void skip_blanks(struct cursor *c)
{
    while (!at_end(c) && (*c->p == ' ' || *c->p == '\t' || *c->p == '\r')) c->p++;
}

static void skip_line(struct cursor *c)
{
    while (!at_end(c) && *c->p != '\n') c->p++;
    if (!at_end(c)) c->p++;
}

static int is_digit(char ch) { return ch >= '0' && ch <= '9'; }

/* Parses [-]digits[.digits][e[-]digits] into 16.16 fixed point without floats. */
static int parse_fixed(struct cursor *c, int64_t *out)
{
    skip_blanks(c);
    int negative = 0;
    if (!at_end(c) && (*c->p == '-' || *c->p == '+')) negative = *c->p++ == '-';
    if (at_end(c) || (!is_digit(*c->p) && *c->p != '.')) return 0;
    int64_t whole = 0;
    while (!at_end(c) && is_digit(*c->p)) whole = whole * 10 + (*c->p++ - '0');
    int64_t frac = 0;
    int64_t scale = 1;
    if (!at_end(c) && *c->p == '.') {
        c->p++;
        while (!at_end(c) && is_digit(*c->p)) {
            if (scale < 100000000) {
                frac = frac * 10 + (*c->p - '0');
                scale *= 10;
            }
            c->p++;
        }
    }
    int64_t value = (whole << 16) + (frac << 16) / scale;
    if (!at_end(c) && (*c->p == 'e' || *c->p == 'E')) {
        c->p++;
        int eneg = 0;
        if (!at_end(c) && (*c->p == '-' || *c->p == '+')) eneg = *c->p++ == '-';
        int e = 0;
        while (!at_end(c) && is_digit(*c->p)) e = e * 10 + (*c->p++ - '0');
        for (int i = 0; i < e && i < 12; i++) value = eneg ? value / 10 : value * 10;
    }
    *out = negative ? -value : value;
    return 1;
}

/* Parses one face corner "v", "v/vt", "v//vn" or "v/vt/vn"; returns 1-based or negative index. */
static int parse_index(struct cursor *c, int *out)
{
    skip_blanks(c);
    int negative = 0;
    if (!at_end(c) && *c->p == '-') {
        negative = 1;
        c->p++;
    }
    if (at_end(c) || !is_digit(*c->p)) return 0;
    int v = 0;
    while (!at_end(c) && is_digit(*c->p)) v = v * 10 + (*c->p++ - '0');
    while (!at_end(c) && *c->p != ' ' && *c->p != '\t' && *c->p != '\r' && *c->p != '\n') c->p++;
    *out = negative ? -v : v;
    return 1;
}

static int add_face(int a, int b, int c, int d)
{
    if (faces_used >= MESH_MAX_FACES) return 0;
    struct mesh_face *f = &face_pool[faces_used++];
    f->v[0] = (uint16_t)a;
    f->v[1] = (uint16_t)b;
    f->v[2] = (uint16_t)c;
    f->v[3] = (uint16_t)d;
    return 1;
}

int mesh_load_obj(const char *name, const char *text, size_t size)
{
    if (mesh_total >= MESH_MAX) return -1;
    struct cursor c = {text, text + size};
    int first_vertex = vertices_used;
    int first_face = faces_used;
    int count = 0;
    int bad = 0;

    while (!at_end(&c)) {
        skip_blanks(&c);
        if (c.end - c.p >= 2 && c.p[0] == 'v' && (c.p[1] == ' ' || c.p[1] == '\t')) {
            c.p += 2;
            int64_t xyz[3];
            if (vertices_used + count < MESH_MAX_VERTICES && parse_fixed(&c, &xyz[0]) &&
                parse_fixed(&c, &xyz[1]) && parse_fixed(&c, &xyz[2])) {
                raw[count][0] = xyz[0];
                raw[count][1] = xyz[1];
                /* OBJ is right-handed; the engine is left-handed (+Z into the screen). */
                raw[count][2] = -xyz[2];
                count++;
            } else {
                bad++;
            }
        } else if (c.end - c.p >= 2 && c.p[0] == 'f' && (c.p[1] == ' ' || c.p[1] == '\t')) {
            c.p += 2;
            int idx[32];
            int n = 0;
            int v;
            while (n < 32 && parse_index(&c, &v)) {
                int resolved = v < 0 ? count + v : v - 1;
                if (resolved < 0 || resolved >= count) {
                    bad++;
                    n = 0;
                    break;
                }
                idx[n++] = resolved;
            }
            /* Mirroring Z keeps OBJ's counter-clockwise front faces counter-clockwise on
             * screen; the engine treats clockwise as front-facing, so reverse the order. */
            if (n == 3) add_face(idx[0], idx[2], idx[1], idx[1]);
            else if (n == 4) add_face(idx[0], idx[3], idx[2], idx[1]);
            else for (int i = 1; i + 1 < n; i++) add_face(idx[0], idx[i + 1], idx[i], idx[i]);
        }
        skip_line(&c);
    }

    if (count == 0 || faces_used == first_face) {
        faces_used = first_face;
        klog("MESH %s: no geometry (%d bad records)", name, bad);
        return -1;
    }

    int64_t lo[3], hi[3];
    for (int a = 0; a < 3; a++) lo[a] = hi[a] = raw[0][a];
    for (int i = 1; i < count; i++) {
        for (int a = 0; a < 3; a++) {
            if (raw[i][a] < lo[a]) lo[a] = raw[i][a];
            if (raw[i][a] > hi[a]) hi[a] = raw[i][a];
        }
    }
    int64_t half = 1;
    for (int a = 0; a < 3; a++) {
        if ((hi[a] - lo[a]) / 2 > half) half = (hi[a] - lo[a]) / 2;
    }
    for (int i = 0; i < count; i++) {
        struct mesh_vertex *out = &vertex_pool[first_vertex + i];
        out->x = (int16_t)((raw[i][0] - (lo[0] + hi[0]) / 2) * 1024 / half);
        out->y = (int16_t)((raw[i][1] - (lo[1] + hi[1]) / 2) * 1024 / half);
        out->z = (int16_t)((raw[i][2] - (lo[2] + hi[2]) / 2) * 1024 / half);
    }
    vertices_used += count;

    struct mesh *m = &meshes[mesh_total];
    k_strcpy(m->name, name, sizeof(m->name));
    m->vertex_count = count;
    m->half_height = (int)((hi[1] - lo[1]) / 2 * 1024 / half);
    m->face_count = faces_used - first_face;
    m->vertices = &vertex_pool[first_vertex];
    m->faces = &face_pool[first_face];
    klog("MESH %s: %d vertices, %d faces (%d bad records)", m->name, count, m->face_count, bad);
    return mesh_total++;
}

int mesh_count(void)
{
    return mesh_total;
}

const struct mesh *mesh_get(int index)
{
    if (index < 0 || index >= mesh_total) return 0;
    return &meshes[index];
}

int mesh_find(const char *name)
{
    for (int i = 0; i < mesh_total; i++) {
        const char *a = meshes[i].name;
        const char *b = name;
        while (*a != '\0' && k_tolower(*a) == k_tolower(*b)) {
            a++;
            b++;
        }
        if (*a == '\0' && *b == '\0') return i;
    }
    return -1;
}
