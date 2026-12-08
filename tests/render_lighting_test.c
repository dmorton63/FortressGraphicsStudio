#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

/* Access the ground mask as well as the actual rendered framebuffer. */
#include "../engine/render3d.c"

#define WIDTH 320
#define HEIGHT 240
static uint32_t framebuffer[WIDTH * HEIGHT];
static uint32_t reference[WIDTH * HEIGHT];
static uint8_t mask_reference[GROUND_RES * GROUND_RES];
void klog(const char *fmt, ...) { (void)fmt; }

static void setup(struct scene *s, int *cube, int *light)
{
    scene_reset(s);
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) s->objects[i].used = 0;
    s->selected = -1;
    s->show_grid = 0;
    s->camera_yaw = 0;
    s->camera_pitch = 24;
    s->camera_distance = 600;
    *cube = scene_add(s, OBJECT_CUBE, 0);
    s->objects[*cube].x = 0;
    s->objects[*cube].z = 0;
    s->objects[*cube].y = 0;
    s->objects[*cube].scale = 70;
    *light = scene_add_light(s, 0xffffff, 200);
    s->objects[*light].x = -150;
    s->objects[*light].y = 300;
    s->objects[*light].z = -100;
    s->selected = -1;
}

static void draw(struct scene *s)
{
    gfx_clear(0x121418);
    render_scene(s, (struct rect){0, 0, WIDTH, HEIGHT}, 0);
    gfx_present();
}

static int image_difference(void)
{
    int count = 0;
    for (int i = 0; i < WIDTH * HEIGHT; i++) count += framebuffer[i] != reference[i];
    return count;
}

static int mask_count(void)
{
    int count = 0;
    for (int i = 0; i < GROUND_RES * GROUND_RES; i++) count += ground_mask[i] != 0;
    return count;
}

static void test_lighting(void)
{
    struct scene s;
    int cube, light;
    setup(&s, &cube, &light);
    struct scene_object *l = &s.objects[light];
    l->x = 0; l->z = 0; l->spotlight = 1; l->cone = 60;
    draw(&s);
    memcpy(reference, framebuffer, sizeof(reference));
    l->pitch = 128;
    draw(&s);
    assert(image_difference() > 100);
    memcpy(reference, framebuffer, sizeof(reference));
    l->cast_shadows = 0;
    draw(&s);
    assert(image_difference() == 0);
    l->cast_shadows = 1;
    l->pitch = 32;
    l->angle = 0;
    draw(&s);
    memcpy(reference, framebuffer, sizeof(reference));
    l->angle = 128;
    draw(&s);
    assert(image_difference() > 100);
    l->spotlight = 0;
    draw(&s);
    memcpy(reference, framebuffer, sizeof(reference));
    l->pitch = 0; l->angle = 47;
    draw(&s);
    assert(image_difference() == 0);
    s.selected = light;
    render_gizmo(&s, GIZMO_ROTATE, -1);
    assert(giz.active);
    render_gizmo(&s, GIZMO_SCALE, -1);
    assert(!giz.active);
    s.selected = -1;

    /* A preview must not inherit the most recently rendered spotlight. */
    l->spotlight = 1;
    draw(&s);
    gfx_clear(0);
    render_object_preview(OBJECT_CUBE, -1, &s.materials[0], (struct rect){0, 0, 160, 160}, 20);
    gfx_present();
    memcpy(reference, framebuffer, sizeof(reference));
    l->spotlight = 0;
    draw(&s);
    gfx_clear(0);
    render_object_preview(OBJECT_CUBE, -1, &s.materials[0], (struct rect){0, 0, 160, 160}, 20);
    gfx_present();
    assert(image_difference() == 0);
}

static void test_light_alpha(void)
{
    struct scene s;
    int cube, light;
    setup(&s, &cube, &light);
    assert(s.objects[light].light_alpha == 255);
    draw(&s);
    assert(lights[0].rgb[0] == 2040);
    assert(mask_count() > 0);
    memcpy(reference, framebuffer, sizeof(reference));
    s.objects[light].light_alpha = 128;
    draw(&s);
    assert(lights[0].rgb[0] == 1024);
    assert(image_difference() > 100);
    s.objects[light].light_color = 0x204080;
    draw(&s);
    assert(lights[0].rgb[0] == 128 && lights[0].rgb[1] == 257 && lights[0].rgb[2] == 514);
    s.objects[light].light_color = 0xffffff;
    s.objects[light].light_alpha = 0;
    draw(&s);
    assert(mask_count() == 0);
    memcpy(reference, framebuffer, sizeof(reference));
    s.objects[light].light_alpha = 255;
    s.objects[light].intensity = 0;
    draw(&s);
    assert(image_difference() == 0);
}

static void test_material_preset_rendering(void)
{
    struct scene s;
    int cube, light;
    setup(&s, &cube, &light);
    s.objects[light].used = 0;
    int preset = scene_material_create(&s, 0, 1);
    assert(preset >= 0);
    s.objects[cube].material = preset;
    draw(&s);
    memcpy(reference, framebuffer, sizeof(reference));
    s.materials[0].base_color = 0xff2000;
    draw(&s);
    assert(image_difference() > 100);
    assert(scene_object_color(&s, &s.objects[cube]) == 0xff2000);
    s.materials[preset].base_color = 0x00ff00;
    s.material_overrides[preset] = MATERIAL_OVERRIDE_COLOR;
    draw(&s);
    memcpy(reference, framebuffer, sizeof(reference));
    s.materials[0].base_color = 0x0000ff;
    draw(&s);
    assert(image_difference() == 0);
}

static void test_shadows(void)
{
    struct scene s;
    int cube, light;
    setup(&s, &cube, &light);
    draw(&s);
    assert(mask_count() > 100);
    memcpy(mask_reference, ground_mask, sizeof(mask_reference));
    memcpy(reference, framebuffer, sizeof(reference));
    int cx = s.objects[cube].screen_x, cy = s.objects[cube].screen_y;
    uint32_t foreground = framebuffer[cy * WIDTH + cx];
    s.objects[light].cast_shadows = 0;
    draw(&s);
    assert(image_difference() > 100);
    assert(framebuffer[cy * WIDTH + cx] == foreground);
    assert(framebuffer[0] == reference[0]);
    s.objects[light].cast_shadows = 1;
    s.objects[light].x = 150;
    draw(&s);
    assert(memcmp(mask_reference, ground_mask, sizeof(mask_reference)) != 0);

    /* Duplicate faces/casters must be a union, not accumulated darkness. */
    draw(&s);
    memcpy(mask_reference, ground_mask, sizeof(mask_reference));
    int duplicate = scene_duplicate(&s, cube);
    assert(duplicate >= 0);
    s.objects[duplicate].x = s.objects[cube].x;
    s.objects[duplicate].y = s.objects[cube].y;
    s.objects[duplicate].z = s.objects[cube].z;
    s.selected = -1;
    draw(&s);
    assert(memcmp(mask_reference, ground_mask, sizeof(mask_reference)) == 0);
    s.objects[duplicate].used = 0;

    s.objects[cube].y = GRID_Y - 500;
    draw(&s);
    assert(mask_count() == 0);
    s.objects[cube].y = s.objects[light].y + 500;
    draw(&s);
    assert(mask_count() == 0);
    s.objects[cube].y = s.objects[light].y;
    draw(&s);
    assert(mask_count() > 0);
    s.objects[cube].y = 0;
    s.objects[light].y = GRID_Y - 1;
    draw(&s);
    assert(mask_count() == 0);
    s.objects[light].y = 300;
    s.objects[light].intensity = 0;
    draw(&s);
    assert(mask_count() == 0);
}

static void test_multiple_lights_and_clipping(void)
{
    struct scene s;
    int cube, light;
    setup(&s, &cube, &light);
    int fill = scene_add_light(&s, 0xffffff, 200);
    s.objects[fill].x = 220; s.objects[fill].y = 300; s.objects[fill].z = 0;
    s.objects[fill].cast_shadows = 0;
    s.selected = -1;
    draw(&s);
    memcpy(reference, framebuffer, sizeof(reference));
    int cell = -1;
    for (int i = 0; i < GROUND_RES * GROUND_RES; i++) {
        if (ground_mask[i] == 1) { cell = i; break; }
    }
    assert(cell >= 0);
    uint32_t filled = ground_color[cell];
    s.objects[fill].intensity = 0;
    draw(&s);
    assert((filled & 255) > (ground_color[cell] & 255));
    int brighter = 0;
    for (int i = 0; i < WIDTH * HEIGHT; i++)
        if ((reference[i] & 255) > (framebuffer[i] & 255)) brighter++;
    assert(brighter > 100);
    s.objects[cube].kind = OBJECT_SPHERE;
    s.objects[cube].pitch = 29;
    s.objects[cube].stretch[0] = 200;
    draw(&s);
    assert(mask_count() > 0);
    memcpy(mask_reference, ground_mask, sizeof(mask_reference));
    static const char obj[] =
        "v 0 1 0\nv -1 -1 -1\nv 1 -1 -1\nv 0 -1 1\n"
        "f 1 2 3\nf 1 3 4\nf 1 4 2\nf 2 4 3\n";
    int mesh = mesh_load_obj("shadow-test", obj, sizeof(obj) - 1);
    assert(mesh >= 0);
    s.objects[cube].kind = OBJECT_MESH;
    s.objects[cube].mesh = mesh;
    draw(&s);
    assert(mask_count() > 0);
    assert(memcmp(mask_reference, ground_mask, sizeof(mask_reference)) != 0);
    s.objects[cube].kind = OBJECT_SPHERE;
    s.objects[cube].y = 300; /* Intersects the light plane. */
    s.objects[cube].scale = 300;
    s.objects[cube].stretch[0] = 1000;
    s.objects[cube].x = 100000;
    s.objects[light].x = -100000;
    s.objects[light].y = 100000;
    s.camera_distance = 210;
    s.camera_pitch = 61;
    draw(&s);
    s.objects[cube].x = 0;
    s.objects[cube].y = 100000;
    s.objects[light].x = 0;
    draw(&s);
    s.camera_pitch = -21;
    draw(&s);
    gfx_clear(0x123456);
    render_scene(&s, (struct rect){30, 20, 200, 150}, 0);
    gfx_present();
    for (int y = 0; y < HEIGHT; y++)
        for (int x = 0; x < WIDTH; x++)
            if (x < 30 || x >= 230 || y < 20 || y >= 170)
                assert(framebuffer[y * WIDTH + x] == 0x123456);
}

static void test_depth_rasterizer(void)
{
    const uint32_t red = 0xff0000, blue = 0x0000ff;
    struct raster_point a = {20, 20, 12000000}, b = {220, 20, 3000000},
                        c = {20, 220, 12000000};
    struct raster_point d = {20, 20, 7000000}, e = {220, 20, 7000000},
                        f = {20, 220, 7000000};
    gfx_clear(0);
    raster_begin((struct rect){0, 0, WIDTH, HEIGHT});
    raster_triangle(a, b, c, red);
    raster_triangle(d, e, f, blue);
    gfx_present();
    assert(framebuffer[40 * WIDTH + 40] == red);
    assert(framebuffer[40 * WIDTH + 170] == blue);
    memcpy(reference, framebuffer, sizeof(reference));
    gfx_clear(0);
    raster_begin((struct rect){0, 0, WIDTH, HEIGHT});
    raster_triangle(d, e, f, blue);
    raster_triangle(a, b, c, red);
    gfx_present();
    assert(!memcmp(reference, framebuffer, sizeof(reference)));

    /* Two triangles sharing a diagonal cover the rectangle without cracks. */
    gfx_clear(0);
    raster_begin((struct rect){0, 0, WIDTH, HEIGHT});
    struct raster_point p = {30, 30, 8000000}, q = {80, 30, 8000000},
                        r = {80, 80, 8000000}, s = {30, 80, 8000000};
    raster_triangle(p, q, r, red);
    raster_triangle(p, r, s, red);
    gfx_present();
    for (int y = 30; y < 80; y++)
        for (int x = 30; x < 80; x++) assert(framebuffer[y * WIDTH + x] == red);

    /* Fully hidden outlines stay hidden after later foreground geometry. */
    outlines[0] = (struct outline_edge){{35, 40, 1000000}, {70, 40, 1000000}};
    outline_count = 1;
    draw_outlines();
    gfx_present();
    assert(framebuffer[40 * WIDTH + 50] == red);

    struct camera camera;
    camera_init(&camera, 0, 0, 0, 100, (struct rect){0, 0, WIDTH, HEIGHT});
    struct material material = {1, "test", 0xffffff, 50, 0};
    struct view_point crossing[] = {{-20, 20, 10}, {20, 20, 100}, {0, -20, 100}};
    gfx_clear(0);
    raster_begin(camera.viewport);
    light_count = 0;
    assert(emit_face(&camera, crossing, 3, &material, 0, 0) == 1);
    gfx_present();
    int pixels = 0;
    for (int i = 0; i < WIDTH * HEIGHT; i++) pixels += framebuffer[i] != 0;
    assert(pixels > 100);
    for (int i = 0; i < 3; i++) crossing[i].z = NEAR_Z - 1;
    assert(emit_face(&camera, crossing, 3, &material, 0, 0) == 0);

    /* Large offscreen projected coordinates are clipped without overflow. */
    struct view_point huge[] = {{-100000, 100000, 30}, {100000, 100000, 30},
                                {0, -100000, 30}};
    assert(emit_face(&camera, huge, 3, &material, 0, 0) == 1);
    raster_begin((struct rect){WIDTH + 20, 0, 100, HEIGHT});
    assert(!raster_clip.w);
    assert(emit_face(&camera, huge, 3, &material, 0, 0) == 0);
    raster_begin((struct rect){-500, 0, 100, HEIGHT});
    assert(!raster_clip.w);
}

static void test_intersecting_meshes(void)
{
    static const char red_obj[] =
        "v -1 -1 -0.8\nv 1 -1 0.8\nv 0 1 0\nf 1 2 3\n";
    static const char blue_obj[] =
        "v -1 -1 0.8\nv 1 -1 -0.8\nv 0 1 0\nf 1 2 3\n";
    int red_mesh = mesh_load_obj("depth-red", red_obj, sizeof(red_obj) - 1);
    int blue_mesh = mesh_load_obj("depth-blue", blue_obj, sizeof(blue_obj) - 1);
    assert(red_mesh >= 0 && blue_mesh >= 0);
    struct scene scene;
    scene_reset(&scene);
    memset(scene.objects, 0, sizeof(scene.objects));
    scene.camera_yaw = 0;
    scene.camera_pitch = 0;
    scene.camera_distance = 600;
    scene.show_grid = 0;
    int a = scene_add_mesh(&scene, red_mesh, 3);
    int b = scene_add_mesh(&scene, blue_mesh, 0);
    assert(a >= 0 && b >= 0);
    scene.objects[a].x = scene.objects[a].y = scene.objects[a].z = 0;
    scene.objects[b].x = scene.objects[b].y = scene.objects[b].z = 0;
    scene.objects[a].scale = scene.objects[b].scale = 120;
    scene.selected = -1;
    draw(&scene);
    uint32_t left = framebuffer[120 * WIDTH + 145], right = framebuffer[120 * WIDTH + 175];
    assert((left & 255) > ((left >> 16) & 255));
    assert(((right >> 16) & 255) > (right & 255));
    memcpy(reference, framebuffer, sizeof(reference));
    struct scene_object temp = scene.objects[a];
    scene.objects[a] = scene.objects[b];
    scene.objects[b] = temp;
    draw(&scene);
    assert(!memcmp(reference, framebuffer, sizeof(reference)));
}

static void test_ground_depth(void)
{
    struct scene s;
    int cube, light;
    setup(&s, &cube, &light);
    s.objects[light].used = 0;
    s.objects[cube].y = GRID_Y - 70;
    s.objects[cube].scale = 20;
    s.objects[cube].used = 0;
    draw(&s);
    memcpy(reference, framebuffer, sizeof(reference));
    s.objects[cube].used = 1;
    draw(&s);
    int x = s.objects[cube].screen_x, y = s.objects[cube].screen_y;
    assert(x > 0 && x < WIDTH && y > 0 && y < HEIGHT);
    assert(framebuffer[y * WIDTH + x] == reference[y * WIDTH + x]);
    s.objects[cube].y = GRID_Y + 70;
    draw(&s);
    x = s.objects[cube].screen_x; y = s.objects[cube].screen_y;
    assert(framebuffer[y * WIDTH + x] != reference[y * WIDTH + x]);
}

static int count_color(uint32_t color)
{
    int total = 0;
    for (int i = 0; i < WIDTH * HEIGHT; i++) total += framebuffer[i] == color;
    return total;
}

static void test_wireframe(void)
{
    struct scene s;
    int cube, light;
    setup(&s, &cube, &light);
    s.objects[light].used = 0;
    s.objects[cube].x = s.objects[cube].y = s.objects[cube].z = 0;
    s.objects[cube].scale = 100;
    s.camera_yaw = s.camera_pitch = 0;
    s.selected = -1;
    s.objects[cube].used = 0;
    draw(&s);
    memcpy(reference, framebuffer, sizeof(reference));
    s.objects[cube].used = 1;
    draw(&s);
    assert(framebuffer[100 * WIDTH + 160] != reference[100 * WIDTH + 160]);

    uint32_t wire = blend(s.materials[0].base_color, 0xffffff, 96);
    gfx_clear(0x121418);
    render_scene(&s, (struct rect){0, 0, WIDTH, HEIGHT}, 1);
    gfx_present();
    assert(framebuffer[100 * WIDTH + 160] == reference[100 * WIDTH + 160]);
    assert(framebuffer[86 * WIDTH + 160] == wire); /* rear upper edge, visible through the front face */
    assert(framebuffer[72 * WIDTH + 160] == wire);
    assert(s.objects[cube].visible && render_pick(&s, s.objects[cube].screen_x, s.objects[cube].screen_y) == cube);

    s.selected = cube;
    gfx_clear(0x121418);
    render_scene(&s, (struct rect){0, 0, WIDTH, HEIGHT}, 1);
    gfx_present();
    assert(framebuffer[86 * WIDTH + 160] == rgb(255, 210, 60));

    s.selected = -1;
    s.objects[cube].kind = OBJECT_SPHERE;
    gfx_clear(0x121418);
    render_scene(&s, (struct rect){0, 0, WIDTH, HEIGHT}, 1);
    gfx_present();
    assert(count_color(wire) > 200);

    static const char obj[] = "v -1 -1 0\nv 1 -1 0\nv 0 1 0\nf 1 2 3\n";
    int mesh = mesh_load_obj("wire-test", obj, sizeof(obj) - 1);
    assert(mesh >= 0);
    s.objects[cube].kind = OBJECT_MESH;
    s.objects[cube].mesh = mesh;
    gfx_clear(0x121418);
    render_scene(&s, (struct rect){0, 0, WIDTH, HEIGHT}, 1);
    gfx_present();
    assert(count_color(wire) > 50);
    assert(framebuffer[120 * WIDTH + 160] == reference[120 * WIDTH + 160]);

    gfx_clear(0);
    render_object_preview(OBJECT_CUBE, -1, &s.materials[0], (struct rect){0, 0, 160, 160}, 20);
    gfx_present();
    memcpy(reference, framebuffer, sizeof(reference));
    draw(&s);
    gfx_clear(0);
    render_object_preview(OBJECT_CUBE, -1, &s.materials[0], (struct rect){0, 0, 160, 160}, 20);
    gfx_present();
    assert(image_difference() == 0);

    struct camera camera;
    camera_init(&camera, 0, 0, 0, 100, (struct rect){30, 20, 200, 150});
    gfx_clear(0);
    gfx_set_clip(camera.viewport);
    raster_begin(camera.viewport);
    draw_wire_edge(&camera, (struct view_point){-100000, 0, 30},
                   (struct view_point){100000, 0, 30}, wire);
    gfx_present();
    assert(count_color(wire) == 200);
    for (int y = 0; y < HEIGHT; y++)
        for (int x = 0; x < WIDTH; x++)
            if (x < 30 || x >= 230 || y < 20 || y >= 170) assert(framebuffer[y * WIDTH + x] == 0);
    gfx_clear(0);
    draw_wire_edge(&camera, (struct view_point){0, 20, 10},
                   (struct view_point){0, -20, 100}, wire);
    gfx_present();
    assert(count_color(wire) > 10);
    gfx_clear(0);
    draw_wire_edge(&camera, (struct view_point){0, 0, 1},
                   (struct view_point){10, 10, NEAR_Z - 1}, wire);
    draw_wire_edge(&camera, (struct view_point){100000, 0, 30},
                   (struct view_point){200000, 0, 30}, wire);
    gfx_present();
    assert(count_color(wire) == 0);
    gfx_reset_clip();
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--bench") == 0) {
        static uint32_t large[1280 * 720];
        struct scene scene;
        scene_reset(&scene);
        gfx_init(large, 1280, 720, 1280 * 4);
        clock_t start = clock();
        for (int i = 0; i < 30; i++) {
            gfx_clear(0);
            render_scene(&scene, (struct rect){0, 0, 1280, 720}, 0);
        }
        printf("30 default-scene frames: %.1f ms/frame CPU\n",
               1000.0 * (clock() - start) / CLOCKS_PER_SEC / 30);
        return 0;
    }
    gfx_init(framebuffer, WIDTH, HEIGHT, WIDTH * 4);
    test_lighting();
    test_light_alpha();
    test_material_preset_rendering();
    test_shadows();
    test_multiple_lights_and_clipping();
    test_depth_rasterizer();
    test_intersecting_meshes();
    test_ground_depth();
    test_wireframe();
    puts("render lighting tests passed");
    return 0;
}
