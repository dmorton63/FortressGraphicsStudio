#include "ui.h"
#include "gfx.h"
#include "input.h"
#include "platform.h"
#include "scene.h"
#include "util.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct mouse_state mouse;
static int key;
static int has_response;
static struct ai_response reply;
static int requests;

void klog(const char *fmt, ...) { (void)fmt; }
const char *platform_name(void) { return "test"; }
uint64_t platform_free_memory(void) { return 0; }
const char *platform_quit_label(void) { return "Exit"; }
const char *platform_restart_label(void) { return "Restart"; }
void platform_quit(void) { assert(0); }
void platform_restart(void) { assert(0); }
int platform_native_cursor(void) { return 1; }
const char *platform_ai_status(void) { return "test"; }
int platform_ai_configure(char *message, size_t size)
{
    k_strcpy(message, "Configured", size);
    return 1;
}
int platform_ai_request(const char *prompt, const struct scene *scene, char *message, size_t size)
{
    assert(*prompt && scene);
    requests++;
    k_strcpy(message, "Waiting", size);
    return 1;
}
int platform_ai_poll(struct ai_response *response)
{
    if (!has_response) return 0;
    *response = reply;
    has_response = 0;
    return 1;
}
int platform_scene_file(enum platform_file_action action, struct scene *scene, char *message, size_t size)
{
    (void)action; (void)scene;
    k_strcpy(message, "Cancelled", size);
    return 0;
}
const struct mouse_state *input_mouse(void) { return &mouse; }
int input_next_key(void) { int result = key; key = KEY_NONE; return result; }

static void press(int k)
{
    key = k;
    ui_update();
}

static void type(const char *text)
{
    for (; *text; text++) press(*text);
    press(KEY_ENTER);
}

static void click(int x, int y)
{
    mouse.x = x; mouse.y = y;
    mouse.left_pressed = 1;
    ui_update();
    mouse.left_pressed = 0;
}

static int viewport_difference(const uint32_t *pixels, const uint32_t *reference)
{
    int count = 0;
    for (int y = 100; y < 500; y++)
        for (int x = 300; x < 900; x++)
            count += pixels[y * 1280 + x] != reference[y * 1280 + x];
    return count;
}

static void test_view_modes(struct scene *scene, uint32_t *pixels)
{
    uint32_t *solid = malloc(1280 * 800 * sizeof(uint32_t));
    uint32_t *wire = malloc(1280 * 800 * sizeof(uint32_t));
    assert(solid && wire);
    ui_draw(); gfx_present();
    memcpy(solid, pixels, 1280 * 800 * sizeof(uint32_t));
    press('v');
    ui_draw(); gfx_present();
    memcpy(wire, pixels, 1280 * 800 * sizeof(uint32_t));
    assert(viewport_difference(pixels, solid) > 100);
    press(KEY_TAB);
    press('v'); /* Text input must not switch views. */
    ui_draw(); gfx_present();
    assert(viewport_difference(pixels, wire) == 0);
    press(KEY_BACKSPACE);
    press(KEY_ESCAPE);
    click(1090, 240); /* Position X property */
    ui_update();
    press('v');
    ui_draw(); gfx_present();
    assert(viewport_difference(pixels, wire) == 0);
    press(KEY_ESCAPE);
    click(280, 10); /* Settings */
    click(280, 90); /* Toggle Wireframe */
    ui_draw(); gfx_present();
    assert(viewport_difference(pixels, solid) == 0);
    press('V');
    press(' ');
    press(' ');
    ui_draw(); gfx_present();
    assert(viewport_difference(pixels, wire) == 0);
    click(10, 10);
    click(10, 30); /* New Scene must preserve the view mode. */
    scene->animate = 0;
    ui_draw(); gfx_present();
    memcpy(wire, pixels, 1280 * 800 * sizeof(uint32_t));
    press('v');
    ui_draw(); gfx_present();
    assert(viewport_difference(pixels, wire) > 100);
    free(wire);
    free(solid);
}

static void test_material_editor(struct scene *scene)
{
    scene_reset(scene);
    scene->animate = 0;
    click(10, 10);
    click(10, 30); /* Reset UI Play state with New Scene. */
    click(120, 630); /* Materials tab */
    click(20, 758);  /* New base */
    assert(scene_material_count(scene) == 16);
    click(1090, 235);
    type("TestBase");
    assert(!strcmp(scene->materials[15].name, "TestBase"));
    click(1090, 295);
    type("123");
    assert((scene->materials[15].base_color >> 16) == 123);
    click(1090, 355);
    type("70");
    assert(scene->materials[15].roughness == 70);
    click(110, 765); /* Preset of selected base */
    assert(scene_material_count(scene) == 17 && scene->material_parent[16] == 16);
    assert(scene->material_overrides[16] == 0);
    click(1055, 275); /* Override color */
    assert(scene->material_overrides[16] == MATERIAL_OVERRIDE_COLOR);
    click(1090, 295);
    type("10");
    assert((scene->materials[16].base_color >> 16) == 10);
    click(1055, 355); /* Override roughness */
    click(1090, 355);
    type("25");
    assert(scene->materials[16].roughness == 25);
    scene->materials[15].roughness = 90;
    struct material effective;
    scene_material_resolve(scene, 16, &effective);
    assert(effective.roughness == 25);
    click(1055, 355); /* Return roughness to inherited. */
    scene_material_resolve(scene, 16, &effective);
    assert(effective.roughness == 90);
    click(1170, 660); /* Apply visible preset to selected object. */
    assert(scene_selected(scene)->material == 16);
    click(110, 765); /* Presets cannot be parents. */
    assert(scene_material_count(scene) == 17);
    click(470, 765); /* Duplicate preset */
    assert(scene_material_count(scene) == 18 && scene->material_parent[17] == 16 &&
           scene->material_overrides[17] == MATERIAL_OVERRIDE_COLOR);
    click(1090, 235);
    type("TestBase"); /* Duplicate names are rejected. */
    assert(strcmp(scene->materials[17].name, "TestBase"));
    click(200, 765); /* Done */
    press(' ');
    click(20, 765);
    assert(scene_material_count(scene) == 18);
    press(' ');
    click(46, 78); /* Return to element properties. */
    click(1090, 154); /* Select the Materials component. */
    click(1090, 254); /* Roughness property. */
    ui_update();
    type("33");
    assert(scene->materials[16].roughness == 33 &&
           (scene->material_overrides[16] & MATERIAL_OVERRIDE_ROUGHNESS));
    while (scene_material_count(scene) < SCENE_MAX_MATERIALS)
        assert(scene_material_create(scene, 0, 0) >= 0);
    press(KEY_TAB);
    type("list materials");
    press(KEY_ESCAPE);
}

int main(void)
{
    struct scene scene;
    uint32_t *pixels = calloc(1280 * 800, sizeof(uint32_t));
    assert(pixels);
    gfx_init(pixels, 1280, 800, 1280 * 4);
    scene_reset(&scene);
    scene.animate = 0;
    ui_init(&scene);
    click(46, 78); /* Select the first scene element. */
    assert(scene_selected(&scene) == &scene.objects[0]);
    test_view_modes(&scene, pixels);
    mouse.x = 500; mouse.y = 300; mouse.wheel = 1;
    ui_update();
    assert(scene.camera_distance == 560);
    mouse.wheel = 1000;
    ui_update();
    assert(scene.camera_distance == 250);
    mouse.wheel = -1000;
    ui_update();
    assert(scene.camera_distance == 1600);
    mouse.x = 1100;
    mouse.wheel = 1;
    ui_update();
    assert(scene.camera_distance == 1600);
    mouse.wheel = 0;
    scene.camera_distance = 260;
    press('+');
    assert(scene.camera_distance == 250);
    scene.camera_distance = 1590;
    press('-');
    assert(scene.camera_distance == 1600);

    int objects = scene_count(&scene);
    press(KEY_TAB);
    type("ask create a cube");
    assert(requests == 1 && scene_count(&scene) == objects);
    strcpy(reply.message, "Proposed cube");
    strcpy(reply.commands, "create cube\nmove 100 20 30\n");
    has_response = 1;
    ui_update();
    assert(scene_count(&scene) == objects);
    type("apply");
    assert(scene_count(&scene) == objects + 1);
    assert(scene_selected(&scene)->x == 100 && scene_selected(&scene)->y == 20 &&
           scene_selected(&scene)->z == 30);
    type("apply");
    assert(scene_count(&scene) == objects + 1);
    type("ask another cube");
    has_response = 1;
    ui_update();
    type("discard");
    type("apply");
    assert(scene_count(&scene) == objects + 1);

    type("ask create another cube");
    click(10, 10);
    click(10, 30); /* FILE > New Scene while the model request is running. */
    objects = scene_count(&scene);
    has_response = 1;
    ui_update();
    press(KEY_TAB);
    type("apply");
    assert(scene_count(&scene) == objects);
    scene.objects[10] = scene.objects[0];
    strcpy(scene.objects[10].name, "Cube_6");
    int added = scene_add(&scene, OBJECT_CUBE, 0);
    assert(added >= 0 && !strcmp(scene.objects[added].name, "Cube_7"));
    assert(scene_find(&scene, "Cube_6") == 10 && scene_find(&scene, "Cube_7") == added);
    type("select light_4");
    type("light spot");
    type("cone 45");
    type("rotate x 45");
    type("shadows off");
    struct scene_object *light = scene_selected(&scene);
    assert(light && light->kind == OBJECT_LIGHT && light->spotlight && light->cone == 45 &&
           light->pitch == 32 && !light->cast_shadows);
    click(1090, 138); /* Select the Light component in the Inspector. */
    type("cone 9");
    assert(light->cone == 45);
    click(1090, 302); /* Shadow value field toggles without entering numeric editing. */
    assert(light->cast_shadows);
    click(1090, 285); /* Cone value field supports typing. */
    ui_update();
    type("80");
    assert(light->cone == 80);
    uint32_t previous = light->light_color;
    click(1090, 319);
    ui_update();
    type("12");
    assert(light->light_color == ((previous & 0x00ffff) | 0x0c0000));
    click(1090, 336);
    ui_update();
    type("345");
    assert(((light->light_color >> 8) & 255) == 255);
    click(1240, 353);
    assert((light->light_color & 255) == ((previous & 255) == 255 ? 255 : (previous & 255) + 1));
    click(1090, 370);
    ui_update();
    type("0");
    assert(light->light_alpha == 0);
    assert(scene.objects[4].light_alpha == 255);
    mouse.x = 1090; mouse.y = 370; mouse.left = 1; mouse.left_pressed = 1;
    ui_update();
    mouse.left_pressed = 0; mouse.x += 20;
    ui_update();
    mouse.left = 0;
    ui_update();
    assert(light->light_alpha == 20);
    click(1090, 370); /* Presets must not overwrite alpha. */
    assert(light->light_alpha == 20);
    test_material_editor(&scene);
    ui_draw();
    gfx_present();
    free(pixels);
    puts("UI host tests passed");
    return 0;
}
