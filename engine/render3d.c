#include "render3d.h"
#include "mesh.h"
#include "trig.h"
#include <string.h>

#define NEAR_Z 30
#define SPHERE_LAT 8
#define SPHERE_LON 16
#define MAX_LIGHTS 8
#define RING_STEPS 32
#define GIZMO_PIXELS 90
#define GROUND_EXTENT 400
/* One 6.25-unit square per texel, shared by all eight light masks. */
#define GROUND_RES 128

struct camera {
    int ys, yc;
    int ps, pc;
    int distance;
    int focal;
    int cx, cy;
    struct rect viewport;
};

struct view_point {
    int x, y, z;
};

struct raster_point {
    int x, y;
    int64_t depth; /* 2^30 / view-space Z; larger is nearer. */
};

struct outline_edge {
    struct raster_point a, b;
};

/* A light as seen from one surface point: direction (normalized to 1024) and RGB
 * strength where 1024 is a full-intensity white light. */
struct light_hit {
    int l[3];
    int rgb[3];
};

struct light {
    struct view_point pos;
    int rgb[3];
    int direction[3];
    int spotlight;
    int cone_cos;
    const struct scene_object *object;
};

struct xform {
    int s[3];
    int yaw, pitch, roll;
    int t[3];
};

static uint32_t depth_buffer[GFX_MAX_W * GFX_MAX_H];
static struct rect raster_clip;
static struct outline_edge outlines[36];
static int outline_count;
static struct view_point mesh_view[MESH_MAX_VERTICES];

static struct light lights[MAX_LIGHTS];
static int light_count;
static uint8_t ground_mask[GROUND_RES * GROUND_RES];
static uint32_t ground_color[GROUND_RES * GROUND_RES];

static struct camera last_camera;
static int have_camera;

static const int cube_vertices[8][3] = {
    {-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1},
    {-1, -1, 1},  {1, -1, 1},  {1, 1, 1},  {-1, 1, 1},
};

static const int cube_faces[6][4] = {
    {0, 3, 2, 1}, {4, 5, 6, 7}, {0, 4, 7, 3},
    {1, 2, 6, 5}, {3, 7, 6, 2}, {0, 1, 5, 4},
};

static const int cube_edges[12][2] = {
    {0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
    {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7},
};

/* ---------- Math ---------- */

static uint64_t isqrt64(uint64_t v)
{
    uint64_t r = 0;
    uint64_t bit = (uint64_t)1 << 62;
    while (bit > v) bit >>= 2;
    while (bit != 0) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

/* Normalizes to length 1024; returns the original length. */
static int normalize3(int64_t x, int64_t y, int64_t z, int out[3])
{
    int shift = 0;
    while (x > (1 << 24) || x < -(1 << 24) || y > (1 << 24) || y < -(1 << 24) ||
           z > (1 << 24) || z < -(1 << 24)) {
        x /= 16;
        y /= 16;
        z /= 16;
        shift += 4;
    }
    int64_t len = (int64_t)isqrt64((uint64_t)(x * x + y * y + z * z));
    if (len == 0) {
        out[0] = 0;
        out[1] = 0;
        out[2] = -1024;
        return 0;
    }
    out[0] = (int)(x * 1024 / len);
    out[1] = (int)(y * 1024 / len);
    out[2] = (int)(z * 1024 / len);
    return (int)(len << shift);
}

static int dot3(const int a[3], const int b[3])
{
    return (a[0] * b[0] + a[1] * b[1] + a[2] * b[2]) / 1024;
}

/* Rotates by roll (Z), then pitch (X), then yaw (Y); 256 angle units per turn. */
static void rotate_vec(int v[3], int yaw, int pitch, int roll)
{
    int x = v[0], y = v[1], z = v[2];
    if (roll & 255) {
        int c = icos(roll), s = isin(roll);
        int nx = (x * c - y * s) / 1024;
        y = (x * s + y * c) / 1024;
        x = nx;
    }
    if (pitch & 255) {
        int c = icos(pitch), s = isin(pitch);
        int ny = (y * c - z * s) / 1024;
        z = (y * s + z * c) / 1024;
        y = ny;
    }
    if (yaw & 255) {
        int c = icos(yaw), s = isin(yaw);
        int nx = (x * c - z * s) / 1024;
        z = (x * s + z * c) / 1024;
        x = nx;
    }
    v[0] = x;
    v[1] = y;
    v[2] = z;
}

/* ---------- Camera ---------- */

static void camera_init(struct camera *c, int yaw, int pitch, int distance, int focal,
                        struct rect viewport)
{
    c->ys = isin(yaw);
    c->yc = icos(yaw);
    c->ps = isin(pitch);
    c->pc = icos(pitch);
    c->distance = distance;
    c->focal = focal;
    c->cx = viewport.x + viewport.w / 2;
    c->cy = viewport.y + viewport.h / 2;
    c->viewport = viewport;
}

/* World space -> camera space (orbit: yaw around Y, then pitch around X). */
static struct view_point to_view(const struct camera *c, int x, int y, int z)
{
    struct view_point v;
    int rx = (x * c->yc - z * c->ys) / 1024;
    int rz = (x * c->ys + z * c->yc) / 1024;
    v.x = rx;
    v.y = (y * c->pc + rz * c->ps) / 1024;
    v.z = (-y * c->ps + rz * c->pc) / 1024 + c->distance;
    return v;
}

static int project(const struct camera *c, struct view_point v, int *sx, int *sy)
{
    if (v.z < NEAR_Z) return 0;
    int64_t x = c->cx + (int64_t)v.x * c->focal / v.z;
    int64_t y = c->cy - (int64_t)v.y * c->focal / v.z;
    /* Also bounds products while clipping extreme off-screen geometry. */
    if (x < -500000000) x = -500000000;
    if (x > 500000000) x = 500000000;
    if (y < -500000000) y = -500000000;
    if (y > 500000000) y = 500000000;
    *sx = (int)x;
    *sy = (int)y;
    return 1;
}

static int project_world(const struct camera *c, int x, int y, int z, int *sx, int *sy)
{
    return project(c, to_view(c, x, y, z), sx, sy);
}

static void draw_world_line(const struct camera *c, int x0, int y0, int z0,
                            int x1, int y1, int z1, uint32_t color)
{
    struct view_point a = to_view(c, x0, y0, z0);
    struct view_point b = to_view(c, x1, y1, z1);
    if (a.z < NEAR_Z && b.z < NEAR_Z) return;
    if (a.z < NEAR_Z || b.z < NEAR_Z) {
        /* Clip the segment against the near plane. */
        struct view_point *in = a.z >= NEAR_Z ? &a : &b;
        struct view_point *out = a.z >= NEAR_Z ? &b : &a;
        int t_num = in->z - NEAR_Z;
        int t_den = in->z - out->z;
        out->x = in->x + (int)((int64_t)(out->x - in->x) * t_num / t_den);
        out->y = in->y + (int)((int64_t)(out->y - in->y) * t_num / t_den);
        out->z = NEAR_Z;
    }
    int sx0, sy0, sx1, sy1;
    if (project(c, a, &sx0, &sy0) && project(c, b, &sx1, &sy1)) {
        gfx_line(sx0, sy0, sx1, sy1, color);
    }
}

static void draw_grid(const struct camera *c)
{
    const int extent = GROUND_EXTENT;
    const int step = 50;
    for (int i = -extent; i <= extent; i += step) {
        uint32_t color = i == 0 ? rgb(90, 100, 130) : rgb(52, 58, 76);
        draw_world_line(c, i, GRID_Y, -extent, i, GRID_Y, extent, color);
        draw_world_line(c, -extent, GRID_Y, i, extent, GRID_Y, i, color);
    }
}

/* ---------- Object transform ---------- */

static void xform_init(struct xform *t, const struct scene_object *o)
{
    for (int a = 0; a < 3; a++) t->s[a] = o->scale * o->stretch[a] / 100;
    t->yaw = o->angle;
    t->pitch = o->pitch;
    t->roll = o->roll;
    t->t[0] = o->x;
    t->t[1] = o->y;
    t->t[2] = o->z;
}

/* Local coordinates are unit-object space scaled by 1024 (a unit cube is +/-1024). */
static void xform_world(const struct xform *t, int lx, int ly, int lz, int out[3])
{
    out[0] = lx * t->s[0] / 1024;
    out[1] = ly * t->s[1] / 1024;
    out[2] = lz * t->s[2] / 1024;
    rotate_vec(out, t->yaw, t->pitch, t->roll);
    out[0] += t->t[0];
    out[1] += t->t[1];
    out[2] += t->t[2];
}

static struct view_point xform_view(const struct camera *c, const struct xform *t,
                                    int lx, int ly, int lz)
{
    int w[3];
    xform_world(t, lx, ly, lz, w);
    return to_view(c, w[0], w[1], w[2]);
}

/* ---------- Shading ---------- */

static int pow_fixed(int base, int e)
{
    int result = 1024;
    while (e != 0) {
        if (e & 1) result = result * base >> 10;
        base = base * base >> 10;
        e >>= 1;
    }
    return result;
}

/* Blinn-Phong with a metallic/roughness flavour: roughness widens and dims the highlight,
 * metallic tints it with the base color and trades diffuse for a fake environment term. */
static uint32_t shade_surface(const struct material *m, const int n[3], const int v[3],
                              const struct light_hit *hits, int count)
{
    int base[3] = {(int)(m->base_color >> 16) & 255, (int)(m->base_color >> 8) & 255,
                   (int)m->base_color & 255};
    int metal = m->metallic * 1024 / 100;
    int gloss = 100 - m->roughness;
    int shininess = 2 + gloss * gloss / 80;
    int spec_strength = (gloss * 5 * (1024 - metal) + (350 + gloss * 7) * metal) / 1024;
    int ambient = 220 + n[1] * 80 / 1024;
    int diffuse[3] = {0, 0, 0};
    int spec[3] = {0, 0, 0};

    for (int i = 0; i < count; i++) {
        const struct light_hit *h = &hits[i];
        int ndl = dot3(n, h->l);
        if (ndl <= 0) continue;
        int half[3];
        normalize3(h->l[0] + v[0], h->l[1] + v[1], h->l[2] + v[2], half);
        int ndh = dot3(n, half);
        int s = ndh > 0 ? pow_fixed(ndh, shininess) : 0;
        for (int ch = 0; ch < 3; ch++) {
            diffuse[ch] += ndl * h->rgb[ch] / 1024;
            spec[ch] += s * h->rgb[ch] / 1024;
        }
    }

    int diffuse_weight = 1024 - metal * 3 / 4;
    int env = metal * 200 / 1024;
    int out[3];
    for (int ch = 0; ch < 3; ch++) {
        int spec_color = (255 * (1024 - metal) + base[ch] * metal) / 1024;
        int value = base[ch] * (ambient + env + diffuse[ch] * diffuse_weight / 1024) / 1024 +
                    spec_color * (spec[ch] * spec_strength / 1024) / 1024;
        out[ch] = value < 0 ? 0 : value > 255 ? 255 : value;
    }
    return rgb((uint8_t)out[0], (uint8_t)out[1], (uint8_t)out[2]);
}

static int gather_lights(struct view_point p, const int v[3], struct light_hit *hits)
{
    if (light_count == 0) {
        /* No light objects: fall back to a camera headlight so the scene stays visible. */
        for (int a = 0; a < 3; a++) {
            hits[0].l[a] = v[a];
            hits[0].rgb[a] = 820;
        }
        return 1;
    }
    for (int i = 0; i < light_count; i++) {
        const struct light *L = &lights[i];
        int dist = normalize3(L->pos.x - p.x, L->pos.y - p.y, L->pos.z - p.z, hits[i].l);
        int att = 1024 * 1000 / (1000 + dist);
        if (L->spotlight && -dot3(L->direction, hits[i].l) < L->cone_cos) att = 0;
        for (int ch = 0; ch < 3; ch++) hits[i].rgb[ch] = L->rgb[ch] * att / 1024;
    }
    return light_count;
}

/* ---------- Face pipeline ---------- */

static void raster_begin(struct rect viewport)
{
    int x0 = viewport.x < 0 ? 0 : viewport.x;
    int y0 = viewport.y < 0 ? 0 : viewport.y;
    if (x0 > gfx_width()) x0 = gfx_width();
    if (y0 > gfx_height()) y0 = gfx_height();
    int64_t right = (int64_t)viewport.x + viewport.w;
    int64_t bottom = (int64_t)viewport.y + viewport.h;
    int x1 = right < 0 ? 0 : right > gfx_width() ? gfx_width() : (int)right;
    int y1 = bottom < 0 ? 0 : bottom > gfx_height() ? gfx_height() : (int)bottom;
    raster_clip = (struct rect){x0, y0, x1 > x0 ? x1 - x0 : 0, y1 > y0 ? y1 - y0 : 0};
    for (int y = raster_clip.y; y < raster_clip.y + raster_clip.h; y++) {
        memset(&depth_buffer[y * gfx_width() + raster_clip.x], 0,
               (size_t)raster_clip.w * sizeof(depth_buffer[0]));
    }
    outline_count = 0;
}

static void depth_pixel(int x, int y, uint32_t depth, uint32_t color)
{
    if (!rect_contains(raster_clip, x, y)) return;
    uint32_t *stored = &depth_buffer[y * gfx_width() + x];
    if (depth > *stored) {
        *stored = depth;
        gfx_pixel(x, y, color);
    }
}

/* Convex polygon clipping before projection keeps triangles crossing the near plane. */
static int clip_near(const struct view_point *v, int n, struct view_point *out)
{
    int count = 0;
    for (int i = 0; i < n; i++) {
        struct view_point a = v[i], b = v[(i + 1) % n];
        int ai = a.z >= NEAR_Z, bi = b.z >= NEAR_Z;
        if (ai) out[count++] = a;
        if (ai != bi) {
            int64_t num = NEAR_Z - (int64_t)a.z;
            int64_t den = (int64_t)b.z - a.z;
            out[count++] = (struct view_point){
                a.x + (int)(((int64_t)b.x - a.x) * num / den),
                a.y + (int)(((int64_t)b.y - a.y) * num / den), NEAR_Z
            };
        }
    }
    return count;
}

/* Clip projected coordinates before edge evaluation to bound integer arithmetic. */
static int clip_screen(struct raster_point *p, int n, int axis, int edge, int above)
{
    struct raster_point out[12];
    int count = 0;
    for (int i = 0; i < n; i++) {
        struct raster_point a = p[i], b = p[(i + 1) % n];
        int av = axis ? a.y : a.x, bv = axis ? b.y : b.x;
        int ai = above ? av >= edge : av <= edge;
        int bi = above ? bv >= edge : bv <= edge;
        if (ai) out[count++] = a;
        if (ai != bi) {
            int64_t num = (int64_t)edge - av, den = (int64_t)bv - av;
            struct raster_point q = {
                a.x + (int)(((int64_t)b.x - a.x) * num / den),
                a.y + (int)(((int64_t)b.y - a.y) * num / den),
                a.depth + (b.depth - a.depth) * num / den
            };
            if (axis) q.y = edge; else q.x = edge;
            out[count++] = q;
        }
    }
    for (int i = 0; i < count; i++) p[i] = out[i];
    return count;
}

static int wire_outcode(int x, int y)
{
    int code = 0;
    if (x < raster_clip.x) code |= 1;
    if (x >= raster_clip.x + raster_clip.w) code |= 2;
    if (y < raster_clip.y) code |= 4;
    if (y >= raster_clip.y + raster_clip.h) code |= 8;
    return code;
}

static void draw_wire_edge(const struct camera *c, struct view_point a, struct view_point b, uint32_t color)
{
    if (!raster_clip.w || !raster_clip.h || (a.z < NEAR_Z && b.z < NEAR_Z)) return;
    if (a.z < NEAR_Z || b.z < NEAR_Z) {
        struct view_point *outside = a.z < NEAR_Z ? &a : &b;
        const struct view_point *inside = a.z < NEAR_Z ? &b : &a;
        int64_t num = NEAR_Z - (int64_t)outside->z;
        int64_t den = (int64_t)inside->z - outside->z;
        outside->x += (int)(((int64_t)inside->x - outside->x) * num / den);
        outside->y += (int)(((int64_t)inside->y - outside->y) * num / den);
        outside->z = NEAR_Z;
    }
    int x0, y0, x1, y1;
    if (!project(c, a, &x0, &y0) || !project(c, b, &x1, &y1)) return;
    for (;;) {
        int c0 = wire_outcode(x0, y0), c1 = wire_outcode(x1, y1);
        if (!(c0 | c1)) {
            gfx_line(x0, y0, x1, y1, color);
            return;
        }
        if (c0 & c1) return;
        int code = c0 ? c0 : c1;
        int x, y;
        if (code & (4 | 8)) {
            y = code & 4 ? raster_clip.y : raster_clip.y + raster_clip.h - 1;
            x = x0 + (int)(((int64_t)x1 - x0) * (y - (int64_t)y0) / ((int64_t)y1 - y0));
        } else {
            x = code & 1 ? raster_clip.x : raster_clip.x + raster_clip.w - 1;
            y = y0 + (int)(((int64_t)y1 - y0) * (x - (int64_t)x0) / ((int64_t)x1 - x0));
        }
        if (c0) { x0 = x; y0 = y; } else { x1 = x; y1 = y; }
    }
}

static void draw_wire_face(const struct camera *c, const struct view_point *v, int n, uint32_t color)
{
    for (int i = 0; i < n; i++) draw_wire_edge(c, v[i], v[(i + 1) % n], color);
}

static int64_t edge_value(const struct raster_point *a, const struct raster_point *b,
                          int64_t x2, int64_t y2)
{
    return ((int64_t)b->x - a->x) * (y2 - 2 * a->y) -
           ((int64_t)b->y - a->y) * (x2 - 2 * a->x);
}

static int top_left(const struct raster_point *a, const struct raster_point *b)
{
    return b->y < a->y || (b->y == a->y && b->x > a->x);
}

static void raster_triangle(struct raster_point a, struct raster_point b,
                            struct raster_point c, uint32_t color)
{
    int64_t area = edge_value(&a, &b, 2 * (int64_t)c.x, 2 * (int64_t)c.y);
    if (area <= 0) return;
    int minx = a.x < b.x ? a.x : b.x, maxx = a.x > b.x ? a.x : b.x;
    int miny = a.y < b.y ? a.y : b.y, maxy = a.y > b.y ? a.y : b.y;
    if (c.x < minx) minx = c.x;
    if (c.x > maxx) maxx = c.x;
    if (c.y < miny) miny = c.y;
    if (c.y > maxy) maxy = c.y;
    if (minx < raster_clip.x) minx = raster_clip.x;
    if (miny < raster_clip.y) miny = raster_clip.y;
    if (maxx >= raster_clip.x + raster_clip.w) maxx = raster_clip.x + raster_clip.w - 1;
    if (maxy >= raster_clip.y + raster_clip.h) maxy = raster_clip.y + raster_clip.h - 1;
    if (minx > maxx || miny > maxy) return;

    int64_t row0 = edge_value(&b, &c, 2 * (int64_t)minx + 1, 2 * (int64_t)miny + 1);
    int64_t row1 = edge_value(&c, &a, 2 * (int64_t)minx + 1, 2 * (int64_t)miny + 1);
    int64_t row2 = edge_value(&a, &b, 2 * (int64_t)minx + 1, 2 * (int64_t)miny + 1);
    int64_t dx0 = -2 * (int64_t)(c.y - b.y), dx1 = -2 * (int64_t)(a.y - c.y);
    int64_t dx2 = -2 * (int64_t)(b.y - a.y);
    int64_t dy0 = 2 * (int64_t)(c.x - b.x), dy1 = 2 * (int64_t)(a.x - c.x);
    int64_t dy2 = 2 * (int64_t)(b.x - a.x);
    int t0 = top_left(&b, &c), t1 = top_left(&c, &a), t2 = top_left(&a, &b);
    for (int y = miny; y <= maxy; y++) {
        int64_t e0 = row0, e1 = row1, e2 = row2;
        int64_t z = e0 * a.depth + e1 * b.depth + e2 * c.depth;
        int64_t dz = dx0 * a.depth + dx1 * b.depth + dx2 * c.depth;
        for (int x = minx; x <= maxx; x++) {
            if ((e0 > 0 || (e0 == 0 && t0)) && (e1 > 0 || (e1 == 0 && t1)) &&
                (e2 > 0 || (e2 == 0 && t2))) {
                depth_pixel(x, y, (uint32_t)(z / area), color);
            }
            e0 += dx0; e1 += dx1; e2 += dx2; z += dz;
        }
        row0 += dy0; row1 += dy1; row2 += dy2;
    }
}

static int emit_face(const struct camera *c, const struct view_point *v, int n,
                     const struct material *m, int outline, int count)
{
    if (!raster_clip.w || !raster_clip.h) return count;
    struct view_point clipped[6];
    int vertices = clip_near(v, n, clipped);
    if (vertices < 3) return count;
    struct raster_point p[12];
    for (int k = 0; k < vertices; k++) {
        if (!project(c, clipped[k], &p[k].x, &p[k].y)) return count;
        p[k].depth = ((int64_t)1 << 30) / clipped[k].z;
    }
    vertices = clip_screen(p, vertices, 0, raster_clip.x, 1);
    if (vertices) vertices = clip_screen(p, vertices, 0, raster_clip.x + raster_clip.w, 0);
    if (vertices) vertices = clip_screen(p, vertices, 1, raster_clip.y, 1);
    if (vertices) vertices = clip_screen(p, vertices, 1, raster_clip.y + raster_clip.h, 0);
    if (vertices < 3) return count;
    int64_t area = 0;
    for (int k = 0; k < vertices; k++) {
        int j = (k + 1) % vertices;
        area += (int64_t)p[k].x * p[j].y - (int64_t)p[j].x * p[k].y;
    }
    if (area <= 0) return count;

    /* Newell's method: robust for quads with a collapsed edge (sphere poles, triangles). */
    int64_t nx = 0, ny = 0, nz = 0;
    struct view_point center = {0, 0, 0};
    for (int k = 0; k < n; k++) {
        int j = (k + 1) % n;
        nx += (int64_t)(v[k].y - v[j].y) * (v[k].z + v[j].z);
        ny += (int64_t)(v[k].z - v[j].z) * (v[k].x + v[j].x);
        nz += (int64_t)(v[k].x - v[j].x) * (v[k].y + v[j].y);
        center.x += v[k].x;
        center.y += v[k].y;
        center.z += v[k].z;
    }
    center.x /= n;
    center.y /= n;
    center.z /= n;
    int normal[3];
    int to_eye[3];
    normalize3(nx, ny, nz, normal);
    normalize3(-center.x, -center.y, -center.z, to_eye);

    struct light_hit hits[MAX_LIGHTS];
    int hit_count = gather_lights(center, to_eye, hits);

    uint32_t color = shade_surface(m, normal, to_eye, hits, hit_count);
    for (int k = 1; k + 1 < vertices; k++)
        raster_triangle(p[0], p[k], p[k + 1], color);
    if (outline) {
        for (int k = 0; k < vertices && outline_count < (int)(sizeof(outlines) / sizeof(outlines[0])); k++) {
            outlines[outline_count++] = (struct outline_edge){p[k], p[(k + 1) % vertices]};
        }
    }
    return count + 1;
}

static int collect_cube(const struct camera *c, const struct xform *t, const struct material *m,
                        int outline, int count, int wireframe)
{
    struct view_point view[8];
    for (int i = 0; i < 8; i++) {
        view[i] = xform_view(c, t, cube_vertices[i][0] * 1024, cube_vertices[i][1] * 1024,
                             cube_vertices[i][2] * 1024);
    }
    for (int f = 0; f < 6; f++) {
        struct view_point q[4];
        for (int k = 0; k < 4; k++) q[k] = view[cube_faces[f][k]];
        if (wireframe) draw_wire_face(c, q, 4, outline ? rgb(255, 210, 60) : blend(m->base_color, 0xffffff, 96));
        else count = emit_face(c, q, 4, m, outline, count);
    }
    return count;
}

static int collect_sphere(const struct camera *c, const struct xform *t, const struct material *m,
                          int outline, int count, int wireframe)
{
    struct view_point view[SPHERE_LAT + 1][SPHERE_LON];
    const int lat_step = 128 / SPHERE_LAT;
    const int lon_step = 256 / SPHERE_LON;

    for (int i = 0; i <= SPHERE_LAT; i++) {
        int lat = -64 + i * lat_step;
        int ring = icos(lat);
        int y = isin(lat);
        for (int j = 0; j < SPHERE_LON; j++) {
            int lon = j * lon_step;
            view[i][j] = xform_view(c, t, ring * icos(lon) / 1024, y, ring * isin(lon) / 1024);
        }
    }
    for (int i = 0; i < SPHERE_LAT; i++) {
        for (int j = 0; j < SPHERE_LON; j++) {
            int jn = (j + 1) % SPHERE_LON;
            struct view_point q[4] = {view[i][j], view[i + 1][j], view[i + 1][jn], view[i][jn]};
            if (wireframe) draw_wire_face(c, q, 4, outline ? rgb(255, 210, 60) : blend(m->base_color, 0xffffff, 96));
            else count = emit_face(c, q, 4, m, 0, count);
        }
    }
    return count;
}

static int collect_mesh(const struct camera *c, const struct xform *t, const struct material *m,
                        int mesh_index, int outline, int count, int wireframe)
{
    const struct mesh *mesh = mesh_get(mesh_index);
    if (mesh == 0) return count;
    for (int i = 0; i < mesh->vertex_count; i++) {
        const struct mesh_vertex *mv = &mesh->vertices[i];
        mesh_view[i] = xform_view(c, t, mv->x, mv->y, mv->z);
    }
    for (int f = 0; f < mesh->face_count; f++) {
        const struct mesh_face *mf = &mesh->faces[f];
        int n = mf->v[3] == mf->v[2] ? 3 : 4;
        struct view_point q[4];
        for (int k = 0; k < n; k++) q[k] = mesh_view[mf->v[k]];
        if (wireframe) draw_wire_face(c, q, n, outline ? rgb(255, 210, 60) : blend(m->base_color, 0xffffff, 96));
        else count = emit_face(c, q, n, m, 0, count);
    }
    return count;
}

static int collect_object(const struct camera *c, const struct scene_object *o,
                          const struct material *m, int outline, int count, int wireframe)
{
    struct xform t;
    xform_init(&t, o);
    if (o->kind == OBJECT_CUBE) return collect_cube(c, &t, m, outline, count, wireframe);
    if (o->kind == OBJECT_SPHERE) return collect_sphere(c, &t, m, outline, count, wireframe);
    if (o->kind == OBJECT_MESH) return collect_mesh(c, &t, m, o->mesh, outline, count, wireframe);
    return count;
}

/* Shadow polygons are clipped in world space before projection. A bit per
 * light unions every face and every caster, so overlapping faces never darken
 * the same light twice. */
struct shadow_point { int64_t x, y, z; };
static struct shadow_point shadow_vertices[MESH_MAX_VERTICES];

static int shadow_clip(struct shadow_point *p, int n, int axis, int64_t edge, int keep_above)
{
    struct shadow_point out[16];
    int count = 0;
    for (int i = 0; i < n; i++) {
        struct shadow_point a = p[i], b = p[(i + 1) % n];
        int64_t av = axis == 0 ? a.x : axis == 1 ? a.y : a.z;
        int64_t bv = axis == 0 ? b.x : axis == 1 ? b.y : b.z;
        int ai = keep_above ? av >= edge : av <= edge;
        int bi = keep_above ? bv >= edge : bv <= edge;
        if (ai) out[count++] = a;
        if (ai != bi) {
            int64_t t = (edge - av) * 16777216 / (bv - av);
            struct shadow_point q = {
                a.x + (b.x - a.x) * t / 16777216,
                a.y + (b.y - a.y) * t / 16777216,
                a.z + (b.z - a.z) * t / 16777216
            };
            if (axis == 0) q.x = edge;
            else if (axis == 1) q.y = edge;
            else q.z = edge;
            out[count++] = q;
        }
    }
    for (int i = 0; i < count; i++) p[i] = out[i];
    return count;
}

static void shadow_face(const struct scene_object *light, int bit,
                        const struct shadow_point *vertices, const int *index, int n)
{
    struct shadow_point p[16];
    for (int i = 0; i < n; i++) p[i] = vertices[index[i]];
    n = shadow_clip(p, n, 1, GRID_Y, 1);
    if (!n) return;
    n = shadow_clip(p, n, 1, light->y - 1, 0);
    if (n < 3) return;
    for (int i = 0; i < n; i++) {
        int64_t den = light->y - p[i].y;
        p[i].x = light->x + (p[i].x - light->x) * (light->y - GRID_Y) / den;
        p[i].z = light->z + (p[i].z - light->z) * (light->y - GRID_Y) / den;
    }
    n = shadow_clip(p, n, 0, -GROUND_EXTENT, 1);
    if (n) n = shadow_clip(p, n, 0, GROUND_EXTENT, 0);
    if (n) n = shadow_clip(p, n, 2, -GROUND_EXTENT, 1);
    if (n) n = shadow_clip(p, n, 2, GROUND_EXTENT, 0);
    if (n < 3) return;
    int64_t minz = p[0].z, maxz = p[0].z;
    for (int i = 1; i < n; i++) {
        if (p[i].z < minz) minz = p[i].z;
        if (p[i].z > maxz) maxz = p[i].z;
    }
    int first = (int)((minz + GROUND_EXTENT) * GROUND_RES / (2 * GROUND_EXTENT));
    int last = (int)((maxz + GROUND_EXTENT) * GROUND_RES / (2 * GROUND_EXTENT));
    if (last >= GROUND_RES) last = GROUND_RES - 1;
    for (int row = first; row <= last; row++) {
        /* World coordinates scaled by GROUND_RES, sampled at texel centers. */
        int64_t z = (int64_t)(2 * row + 1) * GROUND_EXTENT -
                    (int64_t)GROUND_EXTENT * GROUND_RES;
        int64_t left = (int64_t)GROUND_EXTENT * GROUND_RES;
        int64_t right = -left;
        for (int i = 0; i < n; i++) {
            struct shadow_point a = p[i], b = p[(i + 1) % n];
            int64_t az = a.z * GROUND_RES, bz = b.z * GROUND_RES;
            if ((z >= az && z < bz) || (z >= bz && z < az)) {
                int64_t x = a.x * GROUND_RES + (z - az) * (b.x - a.x) / (b.z - a.z);
                if (x < left) left = x;
                if (x > right) right = x;
            }
        }
        if (left > right) continue;
        if (right < -(int64_t)GROUND_EXTENT * GROUND_RES + GROUND_EXTENT) continue;
        int col0 = (int)((left + (int64_t)GROUND_EXTENT * GROUND_RES +
                          GROUND_EXTENT - 1) / (2 * GROUND_EXTENT));
        int col1 = (int)((right + (int64_t)GROUND_EXTENT * GROUND_RES -
                          GROUND_EXTENT) / (2 * GROUND_EXTENT));
        if (col0 < 0) col0 = 0;
        if (col1 >= GROUND_RES) col1 = GROUND_RES - 1;
        for (int col = col0; col <= col1; col++)
            ground_mask[row * GROUND_RES + col] |= (uint8_t)bit;
    }
}

static void shadow_object(const struct scene_object *o, const struct scene_object *light, int bit)
{
    struct xform t;
    int count, face_count;
    const struct mesh *mesh = 0;
    if (o->kind != OBJECT_CUBE && o->kind != OBJECT_SPHERE && o->kind != OBJECT_MESH) return;
    xform_init(&t, o);
    if (o->kind == OBJECT_MESH) {
        mesh = mesh_get(o->mesh);
        if (!mesh) return;
        count = mesh->vertex_count;
        face_count = mesh->face_count;
    } else if (o->kind == OBJECT_CUBE) {
        count = 8;
        face_count = 6;
    } else {
        count = (SPHERE_LAT + 1) * SPHERE_LON;
        face_count = SPHERE_LAT * SPHERE_LON;
    }
    for (int i = 0; i < count; i++) {
        int x, y, z, w[3];
        if (mesh) {
            x = mesh->vertices[i].x; y = mesh->vertices[i].y; z = mesh->vertices[i].z;
        } else if (o->kind == OBJECT_CUBE) {
            x = cube_vertices[i][0] * 1024;
            y = cube_vertices[i][1] * 1024;
            z = cube_vertices[i][2] * 1024;
        } else {
            int lat = -64 + (i / SPHERE_LON) * (128 / SPHERE_LAT);
            int lon = (i % SPHERE_LON) * (256 / SPHERE_LON);
            x = icos(lat) * icos(lon) / 1024;
            y = isin(lat);
            z = icos(lat) * isin(lon) / 1024;
        }
        xform_world(&t, x, y, z, w);
        shadow_vertices[i] = (struct shadow_point){w[0], w[1], w[2]};
    }
    for (int f = 0; f < face_count; f++) {
        int ids[4], n = 4;
        if (mesh) {
            for (int j = 0; j < 4; j++) ids[j] = mesh->faces[f].v[j];
            if (ids[2] == ids[3]) n = 3;
        } else if (o->kind == OBJECT_CUBE) {
            for (int j = 0; j < 4; j++) ids[j] = cube_faces[f][j];
        } else {
            int row = f / SPHERE_LON, col = f % SPHERE_LON;
            int next = (col + 1) % SPHERE_LON;
            ids[0] = row * SPHERE_LON + col;
            ids[1] = (row + 1) * SPHERE_LON + col;
            ids[2] = (row + 1) * SPHERE_LON + next;
            ids[3] = row * SPHERE_LON + next;
        }
        shadow_face(light, bit, shadow_vertices, ids, n);
    }
}

static void prepare_ground(const struct camera *c, const struct scene *s)
{
    for (int i = 0; i < GROUND_RES * GROUND_RES; i++) ground_mask[i] = 0;
    for (int i = 0; i < light_count; i++) {
        const struct scene_object *l = lights[i].object;
        if (!l->cast_shadows || l->intensity <= 0 || l->light_alpha <= 0 || l->y <= GRID_Y ||
            !(l->light_color & 0xffffff)) continue;
        for (int j = 0; j < SCENE_MAX_OBJECTS; j++) {
            if (s->objects[j].used) shadow_object(&s->objects[j], l, 1 << i);
        }
    }
    for (int z = 0; z < GROUND_RES; z++) {
        for (int x = 0; x < GROUND_RES; x++) {
            int wx = ((2 * x + 1) * GROUND_EXTENT / GROUND_RES) - GROUND_EXTENT;
            int wz = ((2 * z + 1) * GROUND_EXTENT / GROUND_RES) - GROUND_EXTENT;
            struct view_point p = to_view(c, wx, GRID_Y, wz);
            int v[3] = {0, 0, -1024};
            struct light_hit hits[MAX_LIGHTS];
            int count = gather_lights(p, v, hits);
            int normal[3] = {0, c->pc, -c->ps};
            int value[3] = {42, 45, 54};
            for (int i = 0; i < count; i++) {
                if (light_count && (ground_mask[z * GROUND_RES + x] & (1 << i))) continue;
                int diffuse = dot3(normal, hits[i].l);
                if (diffuse <= 0) continue;
                for (int ch = 0; ch < 3; ch++)
                    value[ch] += 60 * diffuse / 1024 * hits[i].rgb[ch] / 1024;
            }
            for (int ch = 0; ch < 3; ch++) if (value[ch] > 255) value[ch] = 255;
            ground_color[z * GROUND_RES + x] = rgb(value[0], value[1], value[2]);
        }
    }
}

/* Invert the camera ray at GRID_Y, restricting work to the visible viewport.
 * The near-plane and finite grid extent checks also clip the ground itself. */
static void draw_ground(const struct camera *c)
{
    int x0 = c->viewport.x < 0 ? 0 : c->viewport.x;
    int y0 = c->viewport.y < 0 ? 0 : c->viewport.y;
    int x1 = c->viewport.x + c->viewport.w;
    int y1 = c->viewport.y + c->viewport.h;
    if (x1 > gfx_width()) x1 = gfx_width();
    if (y1 > gfx_height()) y1 = gfx_height();
    int64_t oy = (int64_t)c->distance * c->ps / 1024;
    int64_t rz = -(int64_t)c->distance * c->pc / 1024;
    int64_t ox = rz * c->ys / 1024, oz = rz * c->yc / 1024;
    for (int y = y0; y < y1; y++) {
        int64_t vy = c->cy - y;
        int64_t dy = (vy * c->pc - (int64_t)c->focal * c->ps) * 1024;
        int64_t dz = vy * c->ps + (int64_t)c->focal * c->pc;
        int64_t height = GRID_Y - oy;
        if (!dy || (height < 0) != (dy < 0) ||
            height * 1048576 * c->focal / dy < NEAR_Z) continue;
        int64_t depth = dy * 1024 / (height * c->focal);
        if (depth <= 0) continue;
        for (int x = x0; x < x1; x++) {
            int64_t vx = x - c->cx;
            int64_t wx = ox + height * (vx * c->yc * 1024 + dz * c->ys) / dy;
            int64_t wz = oz + height * (-vx * c->ys * 1024 + dz * c->yc) / dy;
            if (wx < -GROUND_EXTENT || wx >= GROUND_EXTENT ||
                wz < -GROUND_EXTENT || wz >= GROUND_EXTENT) continue;
            int col = (int)((wx + GROUND_EXTENT) * GROUND_RES / (2 * GROUND_EXTENT));
            int row = (int)((wz + GROUND_EXTENT) * GROUND_RES / (2 * GROUND_EXTENT));
            depth_pixel(x, y, (uint32_t)depth, ground_color[row * GROUND_RES + col]);
        }
    }
}

static void draw_outlines(void)
{
    for (int i = 0; i < outline_count; i++) {
        const struct raster_point *a = &outlines[i].a, *b = &outlines[i].b;
        int dx = b->x - a->x, dy = b->y - a->y;
        int steps = (dx < 0 ? -dx : dx);
        int height = (dy < 0 ? -dy : dy);
        if (height > steps) steps = height;
        for (int k = 0; k <= steps; k++) {
            int x = a->x + (steps ? (int)((int64_t)dx * k / steps) : 0);
            int y = a->y + (steps ? (int)((int64_t)dy * k / steps) : 0);
            if (rect_contains(raster_clip, x, y)) {
                int64_t depth = a->depth + (steps ? (b->depth - a->depth) * k / steps : 0);
                uint32_t stored = depth_buffer[y * gfx_width() + x];
                /* Allow a small subpixel bias against the adjacent filled face. */
                if (depth + depth / 100 >= stored)
                    gfx_pixel(x, y, rgb(255, 210, 60));
            }
        }
    }
}

/* ---------- Overlays ---------- */

static void fill_circle(int cx, int cy, int r, uint32_t color)
{
    for (int dy = -r; dy <= r; dy++) {
        int w = (int)isqrt64((uint64_t)(r * r - dy * dy));
        gfx_hline(cx - w, cx + w, cy + dy, color);
    }
}

static void draw_circle(int cx, int cy, int r, uint32_t color)
{
    for (int a = 0; a < 256; a += 8) {
        gfx_line(cx + icos(a) * r / 1024, cy + isin(a) * r / 1024,
                 cx + icos(a + 8) * r / 1024, cy + isin(a + 8) * r / 1024, color);
    }
}

static void draw_empty(const struct camera *c, const struct scene_object *o, int selected)
{
    static const uint32_t normal[3] = {0xdc4646, 0x46c85a, 0x5078e6};
    static const uint32_t bright[3] = {0xff7878, 0x8cff8c, 0x8caaff};
    struct xform t;
    xform_init(&t, o);
    for (int a = 0; a < 3; a++) {
        int local[3] = {0, 0, 0};
        local[a] = 1024;
        int end[3];
        xform_world(&t, local[0], local[1], local[2], end);
        draw_world_line(c, o->x, o->y, o->z, end[0], end[1], end[2],
                        selected ? bright[a] : normal[a]);
    }
}

static void draw_light(const struct camera *c, const struct scene_object *o, int selected)
{
    uint32_t stem = rgb(80, 86, 100);
    draw_world_line(c, o->x, o->y, o->z, o->x, GRID_Y, o->z, stem);
    draw_world_line(c, o->x - 12, GRID_Y, o->z, o->x + 12, GRID_Y, o->z, stem);
    draw_world_line(c, o->x, GRID_Y, o->z - 12, o->x, GRID_Y, o->z + 12, stem);
    if (selected && o->spotlight) {
        int d[3], u[3], v[3];
        scene_light_direction(o, d);
        if (d[0] == 0 && d[2] == 0) {
            u[0] = 1024; u[1] = u[2] = 0;
        } else {
            normalize3(d[2], 0, -d[0], u);
        }
        normalize3((int64_t)d[1] * u[2] - (int64_t)d[2] * u[1],
                   (int64_t)d[2] * u[0] - (int64_t)d[0] * u[2],
                   (int64_t)d[0] * u[1] - (int64_t)d[1] * u[0], v);
        int cone = o->cone < 10 ? 10 : o->cone > 160 ? 160 : o->cone;
        int angle = cone * 256 / 720;
        int end[16][3];
        for (int i = 0; i < 16; i++) {
            for (int a = 0; a < 3; a++) {
                int radial = (u[a] * icos(i * 16) + v[a] * isin(i * 16)) / 1024;
                int offset = (d[a] * icos(angle) + radial * isin(angle)) / 1024;
                int origin = a == 0 ? o->x : a == 1 ? o->y : o->z;
                end[i][a] = origin + offset * 140 / 1024;
            }
        }
        for (int i = 0; i < 16; i++) {
            int j = (i + 1) & 15;
            draw_world_line(c, end[i][0], end[i][1], end[i][2],
                            end[j][0], end[j][1], end[j][2], rgb(255, 210, 60));
            if ((i & 3) == 0)
                draw_world_line(c, o->x, o->y, o->z, end[i][0], end[i][1], end[i][2],
                                rgb(255, 210, 60));
        }
        draw_world_line(c, o->x, o->y, o->z, o->x + d[0] * 160 / 1024,
                        o->y + d[1] * 160 / 1024, o->z + d[2] * 160 / 1024,
                        rgb(255, 210, 60));
    }
    if (!o->visible) return;
    int x = o->screen_x;
    int y = o->screen_y;
    for (int a = 0; a < 256; a += 32) {
        gfx_line(x + icos(a) * 9 / 1024, y + isin(a) * 9 / 1024, x + icos(a) * 14 / 1024,
                 y + isin(a) * 14 / 1024, o->light_color);
    }
    fill_circle(x, y, 6, o->light_color);
    draw_circle(x, y, 6, rgb(20, 20, 24));
    if (selected) draw_circle(x, y, 18, rgb(255, 210, 60));
}

static void draw_bounds(const struct camera *c, const struct scene_object *o)
{
    const struct mesh *m = mesh_get(o->mesh);
    int hh = m != 0 ? m->half_height : 1024;
    struct xform t;
    xform_init(&t, o);
    int corner[8][3];
    for (int i = 0; i < 8; i++) {
        xform_world(&t, cube_vertices[i][0] * 1024, cube_vertices[i][1] * hh,
                    cube_vertices[i][2] * 1024, corner[i]);
    }
    for (int e = 0; e < 12; e++) {
        const int *a = corner[cube_edges[e][0]];
        const int *b = corner[cube_edges[e][1]];
        draw_world_line(c, a[0], a[1], a[2], b[0], b[1], b[2], rgb(255, 210, 60));
    }
}

/* ---------- Scene ---------- */

void render_scene(struct scene *s, struct rect viewport, int wireframe)
{
    struct camera c;
    camera_init(&c, s->camera_yaw, s->camera_pitch, s->camera_distance, viewport.h, viewport);
    last_camera = c;
    have_camera = 1;

    gfx_set_clip(viewport);
    raster_begin(viewport);
    light_count = 0;
    for (int i = 0; i < SCENE_MAX_OBJECTS && light_count < MAX_LIGHTS; i++) {
        const struct scene_object *o = &s->objects[i];
        if (!o->used || o->kind != OBJECT_LIGHT) continue;
        struct light *L = &lights[light_count++];
        L->pos = to_view(&c, o->x, o->y, o->z);
        L->object = o;
        L->spotlight = o->spotlight;
        int direction[3];
        scene_light_direction(o, direction);
        struct view_point vd = to_view(&c, direction[0], direction[1], direction[2]);
        L->direction[0] = vd.x;
        L->direction[1] = vd.y;
        L->direction[2] = vd.z - c.distance;
        int cone = o->cone < 10 ? 10 : o->cone > 160 ? 160 : o->cone;
        L->cone_cos = icos(cone * 256 / 720);
        L->rgb[0] = (int)((o->light_color >> 16) & 255) * 4 * o->intensity * o->light_alpha / 25500;
        L->rgb[1] = (int)((o->light_color >> 8) & 255) * 4 * o->intensity * o->light_alpha / 25500;
        L->rgb[2] = (int)(o->light_color & 255) * 4 * o->intensity * o->light_alpha / 25500;
    }
    prepare_ground(&c, s);
    draw_ground(&c);
    if (s->show_grid) draw_grid(&c);

    int count = 0;
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        struct scene_object *o = &s->objects[i];
        o->visible = 0;
        if (!o->used) continue;
        struct view_point center = to_view(&c, o->x, o->y, o->z);
        o->visible = project(&c, center, &o->screen_x, &o->screen_y);
        int extent = o->scale;
        for (int a = 0; a < 3; a++) {
            if (o->scale * o->stretch[a] / 100 > extent) extent = o->scale * o->stretch[a] / 100;
        }
        o->screen_r = !o->visible ? 0 : o->kind == OBJECT_LIGHT ? 12 : extent * c.focal / center.z;
        if (!wireframe || i != s->selected) {
            struct material material;
            scene_material_resolve(s, o->material, &material);
            count = collect_object(&c, o, &material, i == s->selected, count, wireframe);
        }
    }
    if (wireframe && s->selected >= 0 && s->selected < SCENE_MAX_OBJECTS && s->objects[s->selected].used) {
        const struct scene_object *o = &s->objects[s->selected];
        struct material material;
        scene_material_resolve(s, o->material, &material);
        collect_object(&c, o, &material, 1, count, 1);
    }
    draw_outlines();

    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        const struct scene_object *o = &s->objects[i];
        if (!o->used) continue;
        int selected = i == s->selected;
        if (o->kind == OBJECT_EMPTY) draw_empty(&c, o, selected);
        if (o->kind == OBJECT_LIGHT) draw_light(&c, o, selected);
        if (!wireframe && selected && o->kind == OBJECT_MESH) draw_bounds(&c, o);
        if (!wireframe && selected && o->kind == OBJECT_SPHERE && o->visible) {
            draw_circle(o->screen_x, o->screen_y, o->screen_r + 2, rgb(255, 210, 60));
        }
    }

    gfx_reset_clip();
}

int render_pick(const struct scene *s, int x, int y)
{
    /* Hit test against each object's projected bounds (cube corners reach ~1.7x the
     * half-size); among overlapping hits prefer the one closest to its own centre. */
    int best = -1;
    long best_score = 0;
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        const struct scene_object *o = &s->objects[i];
        if (!o->used || !o->visible) continue;
        int r = o->kind == OBJECT_CUBE || o->kind == OBJECT_MESH ? o->screen_r * 3 / 2
                                                                  : o->screen_r + 4;
        if (r < 20) r = 20;
        long dx = o->screen_x - x;
        long dy = o->screen_y - y;
        long d = dx * dx + dy * dy;
        if (d > (long)r * r) continue;
        long score = d * 1024 / ((long)r * r);
        if (best < 0 || score < best_score) {
            best_score = score;
            best = i;
        }
    }
    return best;
}

/* ---------- Transform gizmo ---------- */

static struct {
    int active;
    enum gizmo_mode mode;
    int origin[2];
    int world_len;
    int axis_end[3][2];
    int axis_ok[3];
    int ring[3][RING_STEPS + 1][2];
    int ring_ok[3][RING_STEPS + 1];
    int ring_front[3][RING_STEPS + 1];
} giz;

static const uint32_t axis_colors[3] = {0xe64646, 0x5ad25a, 0x5082f0};
#define GIZMO_HOT rgb(255, 220, 60)

static void thick_line(int x0, int y0, int x1, int y1, uint32_t color)
{
    gfx_line(x0, y0, x1, y1, color);
    gfx_line(x0 + 1, y0, x1 + 1, y1, color);
    gfx_line(x0, y0 + 1, x1, y1 + 1, color);
}

static void draw_arrowhead(int x0, int y0, int x1, int y1, uint32_t color)
{
    int dx = x1 - x0;
    int dy = y1 - y0;
    int len = (int)isqrt64((uint64_t)(dx * dx + dy * dy));
    if (len < 4) return;
    int ux = dx * 1024 / len;
    int uy = dy * 1024 / len;
    int tip[2] = {x1 + ux * 10 / 1024, y1 + uy * 10 / 1024};
    int pts[4][2] = {
        {x1 - uy * 5 / 1024, y1 + ux * 5 / 1024},
        {tip[0], tip[1]},
        {x1 + uy * 5 / 1024, y1 - ux * 5 / 1024},
        {x1 + uy * 5 / 1024, y1 - ux * 5 / 1024},
    };
    /* Either winding: fill_quad draws scanline spans. */
    gfx_fill_quad((const int (*)[2])pts, color);
}

static void ring_point(const struct scene_object *o, int axis, int t, int out[3])
{
    int c = icos(t);
    int s = isin(t);
    out[0] = out[1] = out[2] = 0;
    if (axis == 0) {
        out[1] = c;
        out[2] = s;
        rotate_vec(out, o->angle, 0, 0);
    } else if (axis == 1) {
        out[0] = c;
        out[2] = s;
    } else {
        out[0] = c;
        out[1] = s;
        rotate_vec(out, o->angle, o->pitch, 0);
    }
}

void render_gizmo(const struct scene *s, enum gizmo_mode mode, int hot)
{
    giz.active = 0;
    if (mode == GIZMO_NONE || !have_camera) return;
    if (s->selected < 0 || s->selected >= SCENE_MAX_OBJECTS) return;
    const struct scene_object *o = &s->objects[s->selected];
    if (!o->used) return;
    if (o->kind == OBJECT_LIGHT && mode == GIZMO_SCALE) return;

    const struct camera *c = &last_camera;
    struct view_point center = to_view(c, o->x, o->y, o->z);
    if (center.z < NEAR_Z * 2) return;
    if (!project(c, center, &giz.origin[0], &giz.origin[1])) return;
    giz.mode = mode;
    giz.world_len = GIZMO_PIXELS * center.z / c->focal;
    int G = giz.world_len;

    gfx_set_clip(c->viewport);
    if (mode == GIZMO_ROTATE) {
        for (int a = 0; a < 3; a++) {
            for (int k = 0; k <= RING_STEPS; k++) {
                int p[3];
                ring_point(o, a, k * 256 / RING_STEPS, p);
                struct view_point v = to_view(c, o->x + p[0] * G / 1024, o->y + p[1] * G / 1024,
                                              o->z + p[2] * G / 1024);
                giz.ring_front[a][k] = v.z <= center.z;
                giz.ring_ok[a][k] = project(c, v, &giz.ring[a][k][0], &giz.ring[a][k][1]);
            }
        }
        for (int pass = 0; pass < 2; pass++) {
            for (int a = 0; a < 3; a++) {
                uint32_t color = hot == a ? GIZMO_HOT : axis_colors[a];
                for (int k = 0; k < RING_STEPS; k++) {
                    if (!giz.ring_ok[a][k] || !giz.ring_ok[a][k + 1]) continue;
                    int front = giz.ring_front[a][k] && giz.ring_front[a][k + 1];
                    if (front != pass) continue;
                    const int *p = giz.ring[a][k];
                    const int *q = giz.ring[a][k + 1];
                    if (front) thick_line(p[0], p[1], q[0], q[1], color);
                    else gfx_line(p[0], p[1], q[0], q[1], shade(color, 1, 2));
                }
            }
        }
        draw_circle(giz.origin[0], giz.origin[1], 3, rgb(230, 230, 230));
    } else {
        for (int a = 0; a < 3; a++) {
            int dir[3] = {0, 0, 0};
            dir[a] = 1024;
            if (mode == GIZMO_SCALE) rotate_vec(dir, o->angle, o->pitch, o->roll);
            giz.axis_ok[a] = project_world(c, o->x + dir[0] * G / 1024, o->y + dir[1] * G / 1024,
                                           o->z + dir[2] * G / 1024, &giz.axis_end[a][0],
                                           &giz.axis_end[a][1]);
        }
        for (int a = 0; a < 3; a++) {
            if (!giz.axis_ok[a]) continue;
            uint32_t color = hot == a ? GIZMO_HOT : axis_colors[a];
            const int *e = giz.axis_end[a];
            thick_line(giz.origin[0], giz.origin[1], e[0], e[1], color);
            if (mode == GIZMO_MOVE) {
                draw_arrowhead(giz.origin[0], giz.origin[1], e[0], e[1], color);
            } else {
                gfx_fill_rect(e[0] - 4, e[1] - 4, 9, 9, color);
                gfx_rect(e[0] - 4, e[1] - 4, 9, 9, rgb(20, 20, 24));
            }
        }
        uint32_t center_color = hot == GIZMO_CENTER ? GIZMO_HOT : rgb(230, 230, 230);
        if (mode == GIZMO_MOVE) {
            gfx_rect(giz.origin[0] - 6, giz.origin[1] - 6, 13, 13, center_color);
            gfx_rect(giz.origin[0] - 5, giz.origin[1] - 5, 11, 11, center_color);
        } else {
            gfx_fill_rect(giz.origin[0] - 5, giz.origin[1] - 5, 11, 11, center_color);
        }
    }
    gfx_reset_clip();
    giz.active = 1;
}

static long segment_dist2(int px, int py, const int a[2], const int b[2])
{
    long dx = b[0] - a[0];
    long dy = b[1] - a[1];
    long len2 = dx * dx + dy * dy;
    long t = len2 > 0 ? ((long)(px - a[0]) * dx + (long)(py - a[1]) * dy) * 1024 / len2 : 0;
    if (t < 0) t = 0;
    if (t > 1024) t = 1024;
    long cx = a[0] + dx * t / 1024 - px;
    long cy = a[1] + dy * t / 1024 - py;
    return cx * cx + cy * cy;
}

/* Returns the handle under the point and, for rings, the nearest segment. */
static int gizmo_hit(int x, int y, int *segment)
{
    if (!giz.active) return -1;
    const long limit = 7 * 7;
    int best = -1;
    long best_d = limit + 1;
    if (giz.mode == GIZMO_ROTATE) {
        for (int a = 0; a < 3; a++) {
            for (int k = 0; k < RING_STEPS; k++) {
                if (!giz.ring_ok[a][k] || !giz.ring_ok[a][k + 1]) continue;
                long d = segment_dist2(x, y, giz.ring[a][k], giz.ring[a][k + 1]);
                /* Prefer front-facing segments when rings overlap. */
                if (!giz.ring_front[a][k]) d += 9;
                if (d < best_d) {
                    best_d = d;
                    best = a;
                    if (segment) *segment = k;
                }
            }
        }
        return best_d <= limit ? best : -1;
    }
    long dx = x - giz.origin[0];
    long dy = y - giz.origin[1];
    if (dx * dx + dy * dy <= 8 * 8) return GIZMO_CENTER;
    for (int a = 0; a < 3; a++) {
        if (!giz.axis_ok[a]) continue;
        long d = segment_dist2(x, y, giz.origin, giz.axis_end[a]);
        long ex = x - giz.axis_end[a][0];
        long ey = y - giz.axis_end[a][1];
        if (ex * ex + ey * ey <= 10 * 10) d = 0;
        if (d < best_d) {
            best_d = d;
            best = a;
        }
    }
    return best_d <= limit ? best : -1;
}

int render_gizmo_pick(int x, int y)
{
    return gizmo_hit(x, y, 0);
}

void render_gizmo_drag_vector(int handle, int x, int y, int *vx, int *vy, int *world_len)
{
    *vx = 0;
    *vy = 0;
    *world_len = giz.world_len;
    if (!giz.active || handle < 0 || handle > 2) return;
    if (giz.mode == GIZMO_ROTATE) {
        int segment = 0;
        if (gizmo_hit(x, y, &segment) != handle) segment = 0;
        *vx = giz.ring[handle][segment + 1][0] - giz.ring[handle][segment][0];
        *vy = giz.ring[handle][segment + 1][1] - giz.ring[handle][segment][1];
        *world_len = 256 / RING_STEPS;
        return;
    }
    *vx = giz.axis_end[handle][0] - giz.origin[0];
    *vy = giz.axis_end[handle][1] - giz.origin[1];
}

/* ---------- Asset previews ---------- */

#define BALL_MAX_R 32
#define BALL_SIZE (2 * BALL_MAX_R + 1)
#define BALL_CACHE 20
#define BALL_EMPTY 0xffffffffu

struct ball_entry {
    int valid;
    uint32_t color;
    int roughness;
    int metallic;
    int r;
    uint32_t pixels[BALL_SIZE * BALL_SIZE];
};

static struct ball_entry ball_cache[BALL_CACHE];
static int ball_next;

static void build_ball(struct ball_entry *b, const struct material *m, int r)
{
    struct light_hit hits[2];
    normalize3(-500, 650, -600, hits[0].l);
    normalize3(800, 250, 350, hits[1].l);
    for (int ch = 0; ch < 3; ch++) {
        hits[0].rgb[ch] = 1000;
        hits[1].rgb[ch] = ch == 2 ? 420 : 300;
    }
    int eye[3] = {0, 0, -1024};
    for (int dy = -r; dy <= r; dy++) {
        for (int dx = -r; dx <= r; dx++) {
            uint32_t *px = &b->pixels[(dy + BALL_MAX_R) * BALL_SIZE + dx + BALL_MAX_R];
            int d2 = dx * dx + dy * dy;
            if (d2 > r * r) {
                *px = BALL_EMPTY;
                continue;
            }
            int n[3];
            normalize3(dx, -dy, -(int64_t)isqrt64((uint64_t)(r * r - d2)), n);
            *px = shade_surface(m, n, eye, hits, 2);
        }
    }
    b->valid = 1;
    b->color = m->base_color;
    b->roughness = m->roughness;
    b->metallic = m->metallic;
    b->r = r;
}

void render_material_ball(int cx, int cy, int r, const struct material *m)
{
    if (r > BALL_MAX_R) r = BALL_MAX_R;
    struct ball_entry *b = 0;
    for (int i = 0; i < BALL_CACHE; i++) {
        struct ball_entry *e = &ball_cache[i];
        if (e->valid && e->color == m->base_color && e->roughness == m->roughness &&
            e->metallic == m->metallic && e->r == r) {
            b = e;
            break;
        }
    }
    if (b == 0) {
        b = &ball_cache[ball_next];
        ball_next = (ball_next + 1) % BALL_CACHE;
        build_ball(b, m, r);
    }
    for (int dy = -r; dy <= r; dy++) {
        for (int dx = -r; dx <= r; dx++) {
            uint32_t px = b->pixels[(dy + BALL_MAX_R) * BALL_SIZE + dx + BALL_MAX_R];
            if (px != BALL_EMPTY) gfx_pixel(cx + dx, cy + dy, px);
        }
    }
}

void render_object_preview(enum object_kind kind, int mesh, const struct material *m, struct rect r,
                           int yaw)
{
    struct camera c;
    camera_init(&c, yaw, 22, 420, r.h * 5 / 4, r);
    struct scene_object o;
    for (unsigned int i = 0; i < sizeof(o); i++) ((char *)&o)[i] = 0;
    o.used = 1;
    o.kind = kind;
    o.mesh = mesh;
    o.scale = kind == OBJECT_SPHERE ? 120 : 100;
    o.stretch[0] = o.stretch[1] = o.stretch[2] = 100;

    int saved_count = light_count;
    struct light saved = lights[0];
    light_count = 1;
    lights[0].spotlight = 0;
    lights[0].pos = (struct view_point){-500, 600, 0};
    lights[0].rgb[0] = lights[0].rgb[1] = lights[0].rgb[2] = 1300;

    gfx_set_clip(r);
    raster_begin(r);
    collect_object(&c, &o, m, 0, 0, 0);
    gfx_reset_clip();

    lights[0] = saved;
    light_count = saved_count;
}
