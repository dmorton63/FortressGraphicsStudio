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
    render_scene(s, (struct rect){0, 0, WIDTH, HEIGHT});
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
    render_scene(&s, (struct rect){30, 20, 200, 150});
    gfx_present();
    for (int y = 0; y < HEIGHT; y++)
        for (int x = 0; x < WIDTH; x++)
            if (x < 30 || x >= 230 || y < 20 || y >= 170)
                assert(framebuffer[y * WIDTH + x] == 0x123456);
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
            render_scene(&scene, (struct rect){0, 0, 1280, 720});
        }
        printf("30 default-scene frames: %.1f ms/frame CPU\n",
               1000.0 * (clock() - start) / CLOCKS_PER_SEC / 30);
        return 0;
    }
    gfx_init(framebuffer, WIDTH, HEIGHT, WIDTH * 4);
    test_lighting();
    test_shadows();
    test_multiple_lights_and_clipping();
    puts("render lighting tests passed");
    return 0;
}
