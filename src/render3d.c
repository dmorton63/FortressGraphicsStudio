#include "render3d.h"
#include "trig.h"

#define NEAR_Z 30
#define GRID_Y (-100)
#define SPHERE_LAT 8
#define SPHERE_LON 16
#define MAX_FACES (SCENE_MAX_OBJECTS * SPHERE_LAT * SPHERE_LON)

struct camera {
    int ys, yc;
    int ps, pc;
    int distance;
    int focal;
    int cx, cy;
};

struct view_point {
    int x, y, z;
};

struct face {
    int points[4][2];
    int depth;
    uint32_t color;
    int outline;
};

static struct face faces[MAX_FACES];

static const int cube_vertices[8][3] = {
    {-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1},
    {-1, -1, 1},  {1, -1, 1},  {1, 1, 1},  {-1, 1, 1},
};

static const int cube_faces[6][4] = {
    {0, 3, 2, 1}, {4, 5, 6, 7}, {0, 4, 7, 3},
    {1, 2, 6, 5}, {3, 7, 6, 2}, {0, 1, 5, 4},
};

static const int cube_normals[6][3] = {
    {0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, -1, 0},
};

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
    *sx = c->cx + v.x * c->focal / v.z;
    *sy = c->cy - v.y * c->focal / v.z;
    return 1;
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
        out->x = in->x + (out->x - in->x) * t_num / t_den;
        out->y = in->y + (out->y - in->y) * t_num / t_den;
        out->z = NEAR_Z;
    }
    int sx0, sy0, sx1, sy1;
    if (project(c, a, &sx0, &sy0) && project(c, b, &sx1, &sy1)) {
        gfx_line(sx0, sy0, sx1, sy1, color);
    }
}

static void draw_grid(const struct camera *c)
{
    const int extent = 400;
    const int step = 50;
    for (int i = -extent; i <= extent; i += step) {
        uint32_t color = i == 0 ? rgb(90, 100, 130) : rgb(52, 58, 76);
        draw_world_line(c, i, GRID_Y, -extent, i, GRID_Y, extent, color);
        draw_world_line(c, -extent, GRID_Y, i, extent, GRID_Y, i, color);
    }
}

static void draw_empty(const struct camera *c, struct scene_object *o, int selected)
{
    int s = o->scale;
    uint32_t boost = selected ? 1 : 0;
    draw_world_line(c, o->x, o->y, o->z, o->x + s, o->y, o->z,
                    boost ? rgb(255, 120, 120) : rgb(220, 70, 70));
    draw_world_line(c, o->x, o->y, o->z, o->x, o->y + s, o->z,
                    boost ? rgb(140, 255, 140) : rgb(70, 200, 90));
    draw_world_line(c, o->x, o->y, o->z, o->x, o->y, o->z + s,
                    boost ? rgb(140, 170, 255) : rgb(80, 120, 230));
}

/* Light from upper-left-front; normal components are scaled by 1024. */
static int light_intensity(int nx, int ny, int nz)
{
    int light = (nx * -5 + ny * 8 + nz * -6) / 11;
    return 90 + (light > 0 ? light * 166 / 1024 : 0);
}

static int collect_cube(const struct camera *c, struct scene_object *o, int selected,
                        int count)
{
    int as = isin(o->angle);
    int ac = icos(o->angle);
    struct view_point view[8];
    int screen[8][2];
    int on_screen[8];

    for (int i = 0; i < 8; i++) {
        int lx = cube_vertices[i][0] * o->scale;
        int ly = cube_vertices[i][1] * o->scale;
        int lz = cube_vertices[i][2] * o->scale;
        int wx = (lx * ac - lz * as) / 1024 + o->x;
        int wz = (lx * as + lz * ac) / 1024 + o->z;
        view[i] = to_view(c, wx, ly + o->y, wz);
        on_screen[i] = project(c, view[i], &screen[i][0], &screen[i][1]);
    }

    for (int f = 0; f < 6 && count < MAX_FACES; f++) {
        const int *idx = cube_faces[f];
        if (!on_screen[idx[0]] || !on_screen[idx[1]] ||
            !on_screen[idx[2]] || !on_screen[idx[3]]) {
            continue;
        }
        /* Backface cull via signed screen-space area. */
        long area = 0;
        for (int k = 0; k < 4; k++) {
            const int *p = screen[idx[k]];
            const int *q = screen[idx[(k + 1) & 3]];
            area += (long)p[0] * q[1] - (long)q[0] * p[1];
        }
        if (area <= 0) continue;

        int nx = cube_normals[f][0] * 1024;
        int ny = cube_normals[f][1] * 1024;
        int nz = cube_normals[f][2] * 1024;
        int wnx = (nx * ac - nz * as) / 1024;
        int wnz = (nx * as + nz * ac) / 1024;
        int intensity = light_intensity(wnx, ny, wnz);

        struct face *out = &faces[count++];
        int depth = 0;
        for (int k = 0; k < 4; k++) {
            out->points[k][0] = screen[idx[k]][0];
            out->points[k][1] = screen[idx[k]][1];
            depth += view[idx[k]].z;
        }
        out->depth = depth;
        out->color = shade(o->color, intensity, 256);
        out->outline = selected;
    }
    return count;
}

static int collect_sphere(const struct camera *c, struct scene_object *o, int count)
{
    struct view_point view[SPHERE_LAT + 1][SPHERE_LON];
    int screen[SPHERE_LAT + 1][SPHERE_LON][2];
    int on_screen[SPHERE_LAT + 1][SPHERE_LON];
    const int lat_step = 128 / SPHERE_LAT;
    const int lon_step = 256 / SPHERE_LON;

    for (int i = 0; i <= SPHERE_LAT; i++) {
        int lat = -64 + i * lat_step;
        int ring = o->scale * icos(lat) / 1024;
        int y = o->scale * isin(lat) / 1024;
        for (int j = 0; j < SPHERE_LON; j++) {
            int lon = j * lon_step + o->angle;
            view[i][j] = to_view(c, o->x + ring * icos(lon) / 1024, o->y + y,
                                 o->z + ring * isin(lon) / 1024);
            on_screen[i][j] = project(c, view[i][j], &screen[i][j][0], &screen[i][j][1]);
        }
    }

    for (int i = 0; i < SPHERE_LAT; i++) {
        for (int j = 0; j < SPHERE_LON && count < MAX_FACES; j++) {
            int jn = (j + 1) % SPHERE_LON;
            int idx[4][2] = {{i, j}, {i + 1, j}, {i + 1, jn}, {i, jn}};
            int ok = 1;
            for (int k = 0; k < 4; k++) ok &= on_screen[idx[k][0]][idx[k][1]];
            if (!ok) continue;

            long area = 0;
            for (int k = 0; k < 4; k++) {
                const int *p = screen[idx[k][0]][idx[k][1]];
                const int *q = screen[idx[(k + 1) & 3][0]][idx[(k + 1) & 3][1]];
                area += (long)p[0] * q[1] - (long)q[0] * p[1];
            }
            if (area <= 0) continue;

            int lat = -64 + i * lat_step + lat_step / 2;
            int lon = j * lon_step + lon_step / 2 + o->angle;
            int nx = icos(lat) * icos(lon) / 1024;
            int ny = isin(lat);
            int nz = icos(lat) * isin(lon) / 1024;

            struct face *out = &faces[count++];
            int depth = 0;
            for (int k = 0; k < 4; k++) {
                out->points[k][0] = screen[idx[k][0]][idx[k][1]][0];
                out->points[k][1] = screen[idx[k][0]][idx[k][1]][1];
                depth += view[idx[k][0]][idx[k][1]].z;
            }
            out->depth = depth;
            out->color = shade(o->color, light_intensity(nx, ny, nz), 256);
            out->outline = 0;
        }
    }
    return count;
}

static void draw_selection_ring(int cx, int cy, int r)
{
    for (int a = 0; a < 256; a += 8) {
        gfx_line(cx + icos(a) * r / 1024, cy + isin(a) * r / 1024,
                 cx + icos(a + 8) * r / 1024, cy + isin(a + 8) * r / 1024, rgb(255, 210, 60));
    }
}

static void sort_faces_far_first(int count)
{
    for (int i = 1; i < count; i++) {
        struct face key = faces[i];
        int j = i - 1;
        while (j >= 0 && faces[j].depth < key.depth) {
            faces[j + 1] = faces[j];
            j--;
        }
        faces[j + 1] = key;
    }
}

void render_scene(struct scene *s, struct rect viewport)
{
    struct camera c;
    c.ys = isin(s->camera_yaw);
    c.yc = icos(s->camera_yaw);
    c.ps = isin(s->camera_pitch);
    c.pc = icos(s->camera_pitch);
    c.distance = s->camera_distance;
    c.focal = viewport.h;
    c.cx = viewport.x + viewport.w / 2;
    c.cy = viewport.y + viewport.h / 2;

    gfx_set_clip(viewport);
    if (s->show_grid) draw_grid(&c);

    int count = 0;
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        struct scene_object *o = &s->objects[i];
        o->visible = 0;
        if (!o->used) continue;
        struct view_point center = to_view(&c, o->x, o->y, o->z);
        o->visible = project(&c, center, &o->screen_x, &o->screen_y);
        o->screen_r = o->visible ? o->scale * c.focal / center.z : 0;
        if (o->kind == OBJECT_CUBE) count = collect_cube(&c, o, i == s->selected, count);
        if (o->kind == OBJECT_SPHERE) count = collect_sphere(&c, o, count);
    }

    sort_faces_far_first(count);
    for (int i = 0; i < count; i++) {
        gfx_fill_quad((const int (*)[2])faces[i].points, faces[i].color);
        if (faces[i].outline) {
            for (int k = 0; k < 4; k++) {
                const int *p = faces[i].points[k];
                const int *q = faces[i].points[(k + 1) & 3];
                gfx_line(p[0], p[1], q[0], q[1], rgb(255, 210, 60));
            }
        }
    }

    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        struct scene_object *o = &s->objects[i];
        if (o->used && o->kind == OBJECT_EMPTY) draw_empty(&c, o, i == s->selected);
        if (o->used && o->visible && o->kind == OBJECT_SPHERE && i == s->selected) {
            draw_selection_ring(o->screen_x, o->screen_y, o->screen_r + 2);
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
        int r = o->kind == OBJECT_CUBE ? o->screen_r * 3 / 2 : o->screen_r + 4;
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
