#include "ui.h"
#include "gfx.h"
#include "input.h"
#include "mesh.h"
#include "render3d.h"
#include "trig.h"
#include "platform.h"
#include "util.h"

#define MENU_H 22
#define TOOLBAR_H 32
#define STATUS_H 20
#define TABS_H 160
#define LEFT_W 230
#define RIGHT_W 320
#define HEADER_H 20
#define ROW_H 16

#define CHAT_LINES 48
#define CHAT_COLS 96
#define INPUT_LEN 80

/* Palette */
#define C_BG        rgb(24, 26, 32)
#define C_PANEL     rgb(34, 37, 46)
#define C_HEADER    rgb(46, 50, 62)
#define C_BORDER    rgb(14, 15, 19)
#define C_TEXT      rgb(212, 216, 226)
#define C_DIM       rgb(130, 136, 152)
#define C_ACCENT    rgb(255, 170, 40)
#define C_SELECT    rgb(52, 86, 150)
#define C_HOVER     rgb(58, 63, 78)
#define C_AI        rgb(120, 200, 255)

enum action {
    ACT_NONE,
    ACT_NEW_SCENE,
    ACT_ABOUT,
    ACT_DUPLICATE,
    ACT_DELETE,
    ACT_DESELECT,
    ACT_ADD_CUBE,
    ACT_ADD_EMPTY,
    ACT_ADD_SPHERE,
    ACT_ADD_LIGHT,
    ACT_SHOW_ASSETS,
    ACT_SHUTDOWN,
    ACT_REBOOT,
    ACT_AI_FOCUS,
    ACT_AI_CLEAR,
    ACT_AI_HELP,
    ACT_BUILD,
    ACT_TOGGLE_GRID,
    ACT_TOGGLE_ANIM,
    ACT_RESET_CAMERA,
    ACT_HELP_KEYS,
    ACT_OPEN_SCENE,
    ACT_SAVE_SCENE,
    ACT_IMPORT_MESH,
    ACT_AI_CONFIGURE,
    ACT_TOGGLE_WIREFRAME,
};

struct menu_item {
    const char *label;
    enum action action;
};

struct menu {
    const char *title;
    struct menu_item items[7];
    int item_count;
};

static const struct menu menus[] = {
    {"FILE", {{"New Scene", ACT_NEW_SCENE}, {"Open Scene...", ACT_OPEN_SCENE},
              {"Save Scene...", ACT_SAVE_SCENE}, {"Import OBJ...", ACT_IMPORT_MESH},
              {"Restart", ACT_REBOOT}, {"Shut Down", ACT_SHUTDOWN}, {"About", ACT_ABOUT}}, 7},
    {"EDIT", {{"Duplicate", ACT_DUPLICATE}, {"Delete", ACT_DELETE}, {"Deselect", ACT_DESELECT}}, 3},
    {"CREATE", {{"Cube", ACT_ADD_CUBE}, {"Sphere", ACT_ADD_SPHERE}, {"Empty", ACT_ADD_EMPTY},
                {"Light", ACT_ADD_LIGHT}, {"Mesh (Assets)", ACT_SHOW_ASSETS}}, 5},
    {"AI", {{"Ask Assistant", ACT_AI_FOCUS}, {"Choose Ollama Model...", ACT_AI_CONFIGURE},
            {"Clear Chat", ACT_AI_CLEAR}, {"Commands", ACT_AI_HELP}}, 4},
    {"BUILD", {{"Build Scene", ACT_BUILD}}, 1},
    {"SETTINGS", {{"Toggle Grid", ACT_TOGGLE_GRID}, {"Toggle Animation", ACT_TOGGLE_ANIM},
                  {"Reset Camera", ACT_RESET_CAMERA}, {"Toggle Wireframe", ACT_TOGGLE_WIREFRAME}}, 4},
    {"HELP", {{"Controls", ACT_HELP_KEYS}, {"About", ACT_ABOUT}}, 2},
};
#define MENU_COUNT ((int)(sizeof(menus) / sizeof(menus[0])))

static const char *menu_label(const struct menu_item *item)
{
    if (item->action == ACT_SHUTDOWN) return platform_quit_label();
    if (item->action == ACT_REBOOT) return platform_restart_label();
    return item->label;
}

static const char *tab_names[] = {"ASSETS", "MATERIALS", "SHADERS", "AUDIO", "SCRIPTS"};
#define TAB_COUNT 5

struct named_color {
    const char *name;
    uint32_t value;
};

/* Named colors, used for light colors. Surface colors come from scene materials. */
static const struct named_color palette[] = {
    {"blue", 0x4696ff},   {"orange", 0xf0783c}, {"green", 0x5adc8c},
    {"red", 0xe04848},    {"yellow", 0xf0d040}, {"purple", 0xa070f0},
    {"white", 0xe8e8e8},  {"gray", 0x8890a0},   {"cyan", 0x40d8e0},
    {"pink", 0xf080c0},
};
#define PALETTE_COUNT ((int)(sizeof(palette) / sizeof(palette[0])))

enum focus {
    FOCUS_NONE,
    FOCUS_AI,
    FOCUS_PROP,
    FOCUS_MATERIAL_NAME,
    FOCUS_MATERIAL_VALUE,
};

static struct scene *scene;
static int screen_w;
static int screen_h;

static struct rect r_menu, r_hier, r_info, r_view, r_props, r_ai, r_tabs, r_status;
static struct rect r_ai_input;

static int open_menu = -1;
static int active_tab;
static int wireframe_view;
static enum focus focus;
enum tool {
    TOOL_SELECT,
    TOOL_MOVE,
    TOOL_ROTATE,
    TOOL_SCALE,
    TOOL_PAINT,
    TOOL_CAMERA,
    TOOL_COUNT,
};

static const char *tool_names[TOOL_COUNT] = {"Select", "Move", "Rotate", "Scale", "Paint", "Camera"};
static const char tool_keys[TOOL_COUNT] = {'q', 'w', 'e', 'r', 'p', 'c'};
static const char *tool_hints[TOOL_COUNT] = {
    "Select: click an object to select it, drag empty space to orbit",
    "Move: drag an arrow for X/Y/Z, the center square or the object to slide on the ground",
    "Rotate: drag a ring to rotate about X/Y/Z, or drag the object left/right to turn it",
    "Scale: drag an axis box to stretch, the center box or the object up/down to resize",
    "Paint: click an object to apply the paint material (choose it in MATERIALS)",
    "Camera: drag to orbit, +/- or arrows to zoom and orbit",
};

enum drag_mode {
    DRAG_NONE,
    DRAG_ORBIT,
    DRAG_OBJECT,
    DRAG_PROP,
};

static enum tool current_tool;
static enum drag_mode dragging;
static int drag_start_mouse_x;
static int drag_start_mouse_y;
static struct scene_object drag_start;
static int drag_handle = -1;
static int drag_vx;
static int drag_vy;
static int drag_len;
static int paint_material = 3;
static int material_editing;
static int material_offset;
static int material_field;
static char material_input[MATERIAL_NAME_LEN];
static int material_input_len;
static int material_input_fresh;

static int playing;
static struct scene play_snapshot;

static struct rect r_toolbar;
static int last_mouse_x;
static int last_mouse_y;

enum hierarchy_component {
    HIERARCHY_ELEMENT,
    HIERARCHY_TRANSFORM,
    HIERARCHY_MESH,
    HIERARCHY_MATERIAL,
    HIERARCHY_LIGHT,
};

static int hierarchy_expanded[SCENE_MAX_OBJECTS];
static int hierarchy_component_object = -1;
static enum hierarchy_component hierarchy_component = HIERARCHY_ELEMENT;

static char chat[CHAT_LINES][CHAT_COLS];
static uint32_t chat_color[CHAT_LINES];
static int chat_count;
static char ai_input[INPUT_LEN];
static int ai_input_len;
static char ai_proposal[AI_COMMANDS_SIZE];
static unsigned int scene_generation;
static unsigned int ai_generation;

static char status[96];

static void set_status(const char *text)
{
    k_strcpy(status, text, sizeof(status));
}

static void chat_push_line(const char *text, uint32_t color)
{
    if (chat_count == CHAT_LINES) {
        memmove(chat[0], chat[1], sizeof(chat[0]) * (CHAT_LINES - 1));
        memmove(&chat_color[0], &chat_color[1], sizeof(chat_color[0]) * (CHAT_LINES - 1));
        chat_count--;
    }
    k_strcpy(chat[chat_count], text, CHAT_COLS);
    chat_color[chat_count] = color;
    chat_count++;
}

/* Word-wrap a message into chat lines that fit the AI panel width. */
static void chat_say(const char *prefix, const char *text, uint32_t color)
{
    int cols = (r_ai.w - 16) / GFX_FONT_W;
    if (cols > CHAT_COLS - 1) cols = CHAT_COLS - 1;
    if (cols < 8) cols = 8;

    char full[AI_COMMANDS_SIZE + 16];
    k_format(full, sizeof(full), "%s%s", prefix, text);
    const char *p = full;
    while (*p != '\0') {
        int len = (int)k_strlen(p);
        int take = len;
        for (int i = 0; i < take; i++) {
            if (p[i] == '\n' || p[i] == '\r') {
                take = i;
                break;
            }
        }
        if (take > cols) {
            take = cols;
            for (int i = cols; i > cols / 2; i--) {
                if (p[i] == ' ') {
                    take = i;
                    break;
                }
            }
        }
        char line[CHAT_COLS];
        for (int i = 0; i < take; i++) line[i] = p[i];
        line[take] = '\0';
        chat_push_line(line, color);
        p += take;
        while (*p == ' ' || *p == '\n' || *p == '\r') p++;
    }
}

static void ai_reply(const char *text)
{
    chat_say("AI: ", text, C_AI);
}

static void layout(void)
{
    int body_y = MENU_H + TOOLBAR_H;
    int body_h = screen_h - body_y - TABS_H - STATUS_H;
    int left_top_h = body_h * 3 / 5;
    int right_top_h = body_h * 53 / 100;
    if (right_top_h < 300) right_top_h = 300;

    r_menu = (struct rect){0, 0, screen_w, MENU_H};
    r_toolbar = (struct rect){0, MENU_H, screen_w, TOOLBAR_H};
    r_hier = (struct rect){0, body_y, LEFT_W, left_top_h};
    r_info = (struct rect){0, body_y + left_top_h, LEFT_W, body_h - left_top_h};
    r_view = (struct rect){LEFT_W, body_y, screen_w - LEFT_W - RIGHT_W, body_h};
    r_props = (struct rect){screen_w - RIGHT_W, body_y, RIGHT_W, right_top_h};
    r_ai = (struct rect){screen_w - RIGHT_W, body_y + right_top_h, RIGHT_W, body_h - right_top_h};
    r_tabs = (struct rect){0, body_y + body_h, screen_w, TABS_H};
    r_status = (struct rect){0, screen_h - STATUS_H, screen_w, STATUS_H};
    r_ai_input = (struct rect){r_ai.x + 6, r_ai.y + r_ai.h - 26, r_ai.w - 12, 20};
}

void ui_resize(void)
{
    screen_w = gfx_width();
    screen_h = gfx_height();
    layout();
}

void ui_init(struct scene *s)
{
    scene = s;
    screen_w = gfx_width();
    screen_h = gfx_height();
    layout();
    set_status("Ready");
    ai_reply("Offline editor commands ready. Choose a model in the AI menu for Ollama.");
    ai_reply("Type 'help' for commands. Click here to type.");
}

/* ---------- Power ---------- */

enum power_request {
    POWER_NONE,
    POWER_SHUTDOWN,
    POWER_REBOOT,
};

static enum power_request pending_power;
static int power_countdown;

static void request_power(enum power_request request)
{
    pending_power = request;
    /* Let a few frames render so the user sees the message first. */
    power_countdown = 20;
    ai_reply(request == POWER_SHUTDOWN ? "Shutting down Fortress Studio..." : "Restarting...");
    set_status(request == POWER_SHUTDOWN ? "Shutting down..." : "Restarting...");
}

static void power_tick(void)
{
    if (pending_power == POWER_NONE || --power_countdown > 0) return;
    enum power_request request = pending_power;
    pending_power = POWER_NONE;
    if (request == POWER_REBOOT) platform_restart();
    else platform_quit();
}

/* ---------- AI command help ---------- */

struct ai_help {
    const char *name;
    const char *usage;
    const char *text;
    const char *example;
};

static const struct ai_help ai_help_table[] = {
    {"ask", "ask <request>", "Asks the chosen local Ollama model. Select a model in the AI menu first.",
     "ask create a small castle"},
    {"apply", "apply", "Runs the pending model proposal through the editor command parser.", "apply"},
    {"discard", "discard", "Discards the pending model proposal without changing the scene.", "discard"},
    {"create", "create cube|sphere|empty|light|<mesh>",
     "Adds a new object and selects it. Meshes are OBJ files loaded at boot (see 'list meshes'). "
     "Also: add, make, new, spawn.",
     "create a torus"},
    {"move", "move [name] x|y|z <n> | left|right|up|down|forward|back [n] | <x> <y> <z>",
     "Axis form moves by raw units. Direction form moves by grid spaces (50 units, default 1). "
     "Three numbers set the absolute position. Commas are optional.",
     "move cube_2 left 2 spaces / move x 50 / move -190, -20, 0"},
    {"select", "select <name>", "Selects an object by name. Use 'list' to see names.",
     "select cube_2"},
    {"delete", "delete [name]", "Deletes the named or selected object. Also: remove.",
     "delete sphere_4"},
    {"duplicate", "duplicate [name]", "Copies an object beside the original. Also: copy, clone.",
     "duplicate"},
    {"scale", "scale [name] <5..300>", "Sets the object's half-size / radius. Also: size.",
     "scale 120"},
    {"stretch", "stretch [name] x|y|z <10..1000>", "Sets per-axis scale in percent.",
     "stretch y 200"},
    {"rotate", "rotate [name] [x|y|z] <degrees>", "Sets rotation about an axis (default Y). Also: turn.",
     "rotate x 45"},
    {"spin", "spin [name] <-16..16>", "Sets rotation speed around Y. 0 stops it.", "spin 4"},
    {"color", "color [name] <material|color>",
     "Assigns a material (see 'list materials'), or sets a light's color. Also: colour, paint.",
     "color cube_1 red"},
    {"material", "material [name] <material>", "Assigns a material by name. Also: mat.",
     "material torus_3 gold"},
    {"roughness", "roughness [name] <0..100>",
     "Sets roughness of the object's (shared) material. 0 = mirror, 100 = chalk.", "roughness 10"},
    {"metallic", "metallic [name] <0..100>",
     "Sets metallic of the object's (shared) material. Also: metal.", "metallic 100"},
    {"intensity", "intensity [name] <0..300>", "Sets a light's brightness. Also: brightness.",
     "intensity 150"},
    {"light", "light [name] point|spot", "Changes a light between omnidirectional and aimable spotlight.",
     "light light_4 spot"},
    {"cone", "cone [name] <10..160>", "Sets the full spotlight cone angle in degrees.", "cone 60"},
    {"shadows", "shadows [name] on|off", "Enables or disables ground shadows from a light.", "shadows on"},
    {"rename", "rename <new name>", "Renames the selected object.", "rename Hero"},
    {"list", "list [materials|meshes]", "Lists objects, materials or loaded meshes.", "list meshes"},
    {"grid", "grid on|off", "Shows or hides the ground grid.", "grid off"},
    {"animate", "animate on|off", "Pauses or resumes object spinning.", "animate off"},
    {"clear", "clear", "Clears the chat log.", "clear"},
    {"shutdown", "shutdown", "Powers off the machine. Also: exit, quit, poweroff.", "exit"},
    {"restart", "restart", "Reboots the machine. Also: reboot.", "restart"},
    {"help", "help [command]", "Lists commands, or explains one command.", "help move"},
};
#define AI_HELP_COUNT ((int)(sizeof(ai_help_table) / sizeof(ai_help_table[0])))

static void help_list(void)
{
    char line[400];
    int n = k_format(line, sizeof(line), "Commands:");
    for (int i = 0; i < AI_HELP_COUNT; i++) {
        n += k_format(line + n, sizeof(line) - (size_t)n, " %s", ai_help_table[i].name);
    }
    ai_reply(line);
    ai_reply("Type 'help <command>' for details, e.g. 'help move'.");
}

static void help_command(const char *name)
{
    for (int i = 0; i < AI_HELP_COUNT; i++) {
        if (!k_streq(name, ai_help_table[i].name)) continue;
        char line[480];
        k_format(line, sizeof(line), "%s: %s", ai_help_table[i].usage, ai_help_table[i].text);
        ai_reply(line);
        k_format(line, sizeof(line), "Example: %s", ai_help_table[i].example);
        ai_reply(line);
        return;
    }
    ai_reply("No help for that. Type 'help' to list commands.");
}

/* ---------- Actions ---------- */

/* New surfaces cycle through the plain color materials. */
static int next_material(void)
{
    return scene_count(scene) % 10;
}

static int add_mesh_object(int mesh)
{
    int idx = scene_add_mesh(scene, mesh, scene_find_material(scene, "Chrome"));
    if (idx >= 0) {
        struct scene_object *o = &scene->objects[idx];
        o->y = GRID_Y + scene_half_height(o);
        set_status("Mesh created");
    } else {
        set_status("Scene is full");
    }
    return idx;
}

static int is_surface(const struct scene_object *o)
{
    return o->kind == OBJECT_CUBE || o->kind == OBJECT_SPHERE || o->kind == OBJECT_MESH;
}

static void run_action(enum action a)
{
    struct scene_object *o = scene_selected(scene);
    klog("UI action %d", (int)a);
    switch (a) {
    case ACT_NONE:
        break;
    case ACT_NEW_SCENE:
        scene_reset(scene);
        material_editing = 0;
        material_offset = 0;
        paint_material = 3;
        playing = 0;
        dragging = DRAG_NONE;
        ai_proposal[0] = '\0';
        scene_generation++;
        set_status("New scene created");
        break;
    case ACT_OPEN_SCENE:
    case ACT_SAVE_SCENE:
    case ACT_IMPORT_MESH: {
        char message[96];
        if (playing) {
            set_status("Stop Play before opening, saving or importing.");
            break;
        }
        enum platform_file_action file_action = a == ACT_OPEN_SCENE ? PLATFORM_OPEN_SCENE :
                                                a == ACT_SAVE_SCENE ? PLATFORM_SAVE_SCENE :
                                                                     PLATFORM_IMPORT_MESH;
        int result = platform_scene_file(file_action, scene, message, sizeof(message));
        if (result != 0) {
            set_status(message);
            if (result < 0) ai_reply(message);
        }
        if (result > 0 && a == ACT_OPEN_SCENE) {
            dragging = DRAG_NONE;
            focus = FOCUS_NONE;
            paint_material = 0;
            material_editing = 0;
            material_offset = 0;
            ai_proposal[0] = '\0';
            scene_generation++;
        }
        break;
    }
    case ACT_AI_CONFIGURE: {
        char message[128];
        platform_ai_configure(message, sizeof(message));
        ai_reply(message);
        break;
    }
    case ACT_ABOUT:
        ai_reply("Fortress Studio 0.1 - a portable software-rendered 3D workstation.");
        set_status("Fortress Studio 0.1");
        break;
    case ACT_DUPLICATE:
        set_status(scene_duplicate(scene, scene->selected) >= 0 ? "Duplicated" : "Nothing to duplicate");
        break;
    case ACT_DELETE:
        if (o != 0) {
            scene_delete(scene, scene->selected);
            set_status("Deleted");
        }
        break;
    case ACT_DESELECT:
        scene->selected = -1;
        break;
    case ACT_ADD_CUBE:
        set_status(scene_add(scene, OBJECT_CUBE, next_material()) >= 0 ? "Cube created" : "Scene is full");
        break;
    case ACT_ADD_SPHERE:
        set_status(scene_add(scene, OBJECT_SPHERE, next_material()) >= 0 ? "Sphere created"
                                                                         : "Scene is full");
        break;
    case ACT_ADD_LIGHT:
        set_status(scene_add_light(scene, rgb(255, 255, 255), 80) >= 0 ? "Light created"
                                                                       : "Scene is full");
        break;
    case ACT_SHOW_ASSETS:
        active_tab = 0;
        set_status("ASSETS: click a mesh tile to add it");
        break;
    case ACT_SHUTDOWN:
        request_power(POWER_SHUTDOWN);
        break;
    case ACT_REBOOT:
        request_power(POWER_REBOOT);
        break;
    case ACT_ADD_EMPTY:
        set_status(scene_add(scene, OBJECT_EMPTY, -1) >= 0 ? "Empty created" : "Scene is full");
        break;
    case ACT_AI_FOCUS:
        focus = FOCUS_AI;
        break;
    case ACT_AI_CLEAR:
        chat_count = 0;
        break;
    case ACT_AI_HELP:
        help_list();
        break;
    case ACT_BUILD: {
        char msg[96];
        k_format(msg, sizeof(msg), "Build OK: %d objects, 0 errors.", scene_count(scene));
        set_status(msg);
        ai_reply(msg);
        break;
    }
    case ACT_TOGGLE_GRID:
        scene->show_grid = !scene->show_grid;
        break;
    case ACT_TOGGLE_WIREFRAME:
        wireframe_view = !wireframe_view;
        set_status(wireframe_view ? "Wireframe view" : "Solid view");
        break;
    case ACT_TOGGLE_ANIM:
        scene->animate = !scene->animate;
        break;
    case ACT_RESET_CAMERA:
        scene->camera_yaw = 32;
        scene->camera_pitch = 18;
        break;
    case ACT_HELP_KEYS:
        ai_reply("Tools: Q select, W move, E rotate, R scale, P paint, C camera, "
                 "Space play/stop. Drag empty space to orbit. Arrows orbit, +/- zoom, "
                 "Wheel zooms, V toggles wireframe. Delete removes, Esc closes menus, Tab focuses AI.");
        break;
    }
}

/* ---------- AI assistant (local rule-based interpreter) ---------- */

#define MAX_TOKENS 16
#define TOKEN_LEN 24

struct tokens {
    char word[MAX_TOKENS][TOKEN_LEN];
    int count;
    int grid_units;
};

static int is_separator(char c)
{
    return c == ' ' || c == ',' || c == ';' || c == ':' || c == '(' || c == ')' || c == '\t';
}

static int is_filler(const char *w)
{
    static const char *fillers[] = {"a", "an", "the", "please", "to", "by", "it", "object", "of"};
    for (unsigned int i = 0; i < sizeof(fillers) / sizeof(fillers[0]); i++) {
        if (k_streq(w, fillers[i])) return 1;
    }
    return 0;
}

static void tokenize(const char *text, struct tokens *t)
{
    t->count = 0;
    t->grid_units = 0;
    while (*text != '\0' && t->count < MAX_TOKENS) {
        while (is_separator(*text)) text++;
        if (*text == '\0') break;
        char *w = t->word[t->count];
        int n = 0;
        while (*text != '\0' && !is_separator(*text)) {
            if (n < TOKEN_LEN - 1) w[n++] = k_tolower(*text);
            text++;
        }
        w[n] = '\0';
        if (k_streq(w, "space") || k_streq(w, "spaces") || k_streq(w, "square") ||
            k_streq(w, "squares")) {
            t->grid_units = 1;
            continue;
        }
        if (k_streq(w, "unit") || k_streq(w, "units")) continue;
        if (!is_filler(w)) t->count++;
    }
}

static int word_is(const char *w, const char *const *options)
{
    for (; *options != 0; options++) {
        if (k_streq(w, *options)) return 1;
    }
    return 0;
}

static int token_number(const char *w, int *value)
{
    const char *p = w;
    if (*p == '-' || *p == '+') p++;
    if (*p < '0' || *p > '9') return 0;
    return k_parse_int(w, value);
}

static int direction_vector(const char *w, int *dx, int *dy, int *dz)
{
    *dx = *dy = *dz = 0;
    if (k_streq(w, "left")) *dx = -1;
    else if (k_streq(w, "right")) *dx = 1;
    else if (k_streq(w, "up")) *dy = 1;
    else if (k_streq(w, "down")) *dy = -1;
    else if (k_streq(w, "forward") || k_streq(w, "forwards") || k_streq(w, "away")) *dz = 1;
    else if (k_streq(w, "back") || k_streq(w, "backward") || k_streq(w, "backwards") ||
             k_streq(w, "toward") || k_streq(w, "towards")) *dz = -1;
    else return 0;
    return 1;
}

/* If the token at *pos names an object, select it and advance. */
static void take_object_name(struct tokens *t, int *pos)
{
    if (*pos >= t->count) return;
    int idx = scene_find(scene, t->word[*pos]);
    if (idx >= 0) {
        scene->selected = idx;
        (*pos)++;
    }
}

static void describe_position(const struct scene_object *o)
{
    char msg[96];
    k_format(msg, sizeof(msg), "%s is now at %d, %d, %d.", o->name, o->x, o->y, o->z);
    ai_reply(msg);
}

static void ai_move(struct scene_object *o, struct tokens *t, int pos)
{
    int numbers = 0;
    int words = 0;
    for (int i = pos; i < t->count; i++) {
        int v, dx, dy, dz;
        if (token_number(t->word[i], &v)) numbers++;
        else if (direction_vector(t->word[i], &dx, &dy, &dz) ||
                 k_streq(t->word[i], "x") || k_streq(t->word[i], "y") || k_streq(t->word[i], "z")) words++;
        else {
            ai_reply("I didn't understand the move. Try 'help move'.");
            return;
        }
    }

    if (words == 0) {
        if (numbers != 3) {
            ai_reply("For an absolute move give three numbers: move <x> <y> <z>. See 'help move'.");
            return;
        }
        int xyz[3];
        for (int i = 0; i < 3; i++) token_number(t->word[pos + i], &xyz[i]);
        o->x = xyz[0];
        o->y = xyz[1];
        o->z = xyz[2];
        describe_position(o);
        return;
    }

    int used[MAX_TOKENS] = {0};
    for (int i = pos; i < t->count; i++) {
        int dx, dy, dz;
        const char *w = t->word[i];
        int is_axis = k_streq(w, "x") || k_streq(w, "y") || k_streq(w, "z");
        if (!is_axis && !direction_vector(w, &dx, &dy, &dz)) continue;

        /* Amount: the number after the word, else an unused number before it. */
        int amount = 0;
        int have = 0;
        if (i + 1 < t->count && token_number(t->word[i + 1], &amount)) {
            used[i + 1] = 1;
            have = 1;
        } else if (i > pos && !used[i - 1] && token_number(t->word[i - 1], &amount)) {
            used[i - 1] = 1;
            have = 1;
        }

        if (is_axis) {
            if (!have) {
                ai_reply("Give an amount after the axis, e.g. 'move x 50'.");
                return;
            }
            int step = t->grid_units ? 50 : 1;
            if (w[0] == 'x') o->x += amount * step;
            if (w[0] == 'y') o->y += amount * step;
            if (w[0] == 'z') o->z += amount * step;
        } else {
            int step = have ? amount : 1;
            o->x += dx * step * 50;
            o->y += dy * step * 50;
            o->z += dz * step * 50;
        }
    }
    describe_position(o);
}

static void list_materials(const char *intro)
{
    char line[SCENE_MAX_MATERIALS * MATERIAL_NAME_LEN + 100];
    int n = k_format(line, sizeof(line), "%s", intro);
    for (int i = 0; i < scene_material_count(scene); i++) {
        n += k_format(line + n, sizeof(line) - (size_t)n, " %s", scene->materials[i].name);
    }
    ai_reply(line);
}

static void list_meshes(const char *intro)
{
    char line[200];
    int n = k_format(line, sizeof(line), "%s", intro);
    for (int i = 0; i < mesh_count(); i++) {
        n += k_format(line + n, sizeof(line) - (size_t)n, " %s", mesh_get(i)->name);
    }
    if (mesh_count() == 0) k_format(line + n, sizeof(line) - (size_t)n, " (none loaded)");
    ai_reply(line);
}

static int axis_word(const char *w)
{
    if (k_streq(w, "x")) return 0;
    if (k_streq(w, "y")) return 1;
    if (k_streq(w, "z")) return 2;
    return -1;
}

static void ai_color(struct scene_object *o, struct tokens *t, int pos)
{
    char msg[128];
    if (pos >= t->count) {
        ai_reply("Name a material, e.g. 'color red' or 'material gold'.");
        return;
    }
    const char *w = t->word[pos];
    if (o->kind == OBJECT_LIGHT) {
        for (int i = 0; i < PALETTE_COUNT; i++) {
            if (k_streq(w, palette[i].name) || (k_streq(w, "grey") && k_streq(palette[i].name, "gray"))) {
                o->light_color = palette[i].value;
                k_format(msg, sizeof(msg), "%s is now %s.", o->name, palette[i].name);
                ai_reply(msg);
                return;
            }
        }
        ai_reply("Light colors: blue orange green red yellow purple white gray cyan pink");
        return;
    }
    if (!is_surface(o)) {
        ai_reply("Empties have no material.");
        return;
    }
    int m = scene_find_material(scene, w);
    if (m < 0) {
        list_materials("Unknown material. Materials:");
        return;
    }
    o->material = m;
    k_format(msg, sizeof(msg), "%s now uses %s.", o->name, scene->materials[m].name);
    ai_reply(msg);
}

static void ai_execute(const char *raw)
{
    static const char *const v_help[] = {"help", "?", "commands", 0};
    static const char *const v_create[] = {"create", "add", "make", "new", "spawn", 0};
    static const char *const v_delete[] = {"delete", "remove", "del", 0};
    static const char *const v_dup[] = {"duplicate", "copy", "clone", 0};
    static const char *const v_select[] = {"select", "pick", "choose", 0};
    static const char *const v_move[] = {"move", "translate", "put", "place", 0};
    static const char *const v_scale[] = {"scale", "size", "resize", 0};
    static const char *const v_spin[] = {"spin", 0};
    static const char *const v_rotate[] = {"rotate", "turn", 0};
    static const char *const v_stretch[] = {"stretch", 0};
    static const char *const v_color[] = {"color", "colour", "paint", 0};
    static const char *const v_material[] = {"material", "mat", 0};
    static const char *const v_rough[] = {"roughness", "rough", 0};
    static const char *const v_metal[] = {"metallic", "metal", 0};
    static const char *const v_intensity[] = {"intensity", "brightness", 0};
    static const char *const v_shutdown[] = {"shutdown", "exit", "quit", "poweroff", "halt", 0};
    static const char *const v_reboot[] = {"restart", "reboot", 0};

    struct tokens t;
    tokenize(raw, &t);
    if (t.count == 0) return;

    chat_say("> ", raw, C_TEXT);
    klog("AI command: %s", raw);

    const char *verb = t.word[0];
    char msg[128];
    int value;
    int pos = 1;

    if (k_streq(verb, "apply")) {
        if (!ai_proposal[0]) {
            ai_reply("No pending proposal.");
        } else if (playing) {
            ai_reply("Stop Play before applying a proposal.");
        } else {
            char commands[AI_COMMANDS_SIZE];
            k_strcpy(commands, ai_proposal, sizeof(commands));
            ai_proposal[0] = '\0';
            char *line = commands;
            while (*line) {
                char *end = line;
                while (*end && *end != '\n') end++;
                char separator = *end;
                *end = '\0';
                ai_execute(line);
                if (!separator) break;
                line = end + 1;
            }
            ai_reply("Proposal processed. See command results above.");
        }
        return;
    }
    if (k_streq(verb, "discard")) {
        ai_proposal[0] = '\0';
        ai_reply("Proposal discarded.");
        return;
    }
    if (k_streq(verb, "ask")) {
        char message[128];
        const char *prompt = k_skip_spaces(raw);
        while (*prompt && *prompt != ' ') prompt++;
        prompt = k_skip_spaces(prompt);
        if (!*prompt) {
            ai_reply("Usage: ask <request for the local model>");
        } else if (platform_ai_request(prompt, scene, message, sizeof(message))) {
            ai_generation = scene_generation;
            ai_proposal[0] = '\0';
            ai_reply(message);
        } else {
            ai_reply(message);
        }
        return;
    }
    if (word_is(verb, v_help)) {
        if (t.count > 1) help_command(t.word[1]);
        else help_list();
        return;
    }
    if (word_is(verb, v_shutdown) ||
        (k_streq(verb, "power") && t.count > 1 && k_streq(t.word[1], "off")) ||
        (k_streq(verb, "shut") && t.count > 1 && k_streq(t.word[1], "down"))) {
        request_power(POWER_SHUTDOWN);
        return;
    }
    if (word_is(verb, v_reboot)) {
        request_power(POWER_REBOOT);
        return;
    }
    if (word_is(verb, v_create)) {
        const char *kind = t.count > 1 ? t.word[1] : "cube";
        if (k_streq(kind, "mesh") && t.count > 2) kind = t.word[2];
        int mesh = mesh_find(kind);
        if (k_streq(kind, "cube") || k_streq(kind, "box")) run_action(ACT_ADD_CUBE);
        else if (k_streq(kind, "sphere") || k_streq(kind, "ball")) run_action(ACT_ADD_SPHERE);
        else if (k_streq(kind, "empty")) run_action(ACT_ADD_EMPTY);
        else if (k_streq(kind, "light") || k_streq(kind, "lamp")) run_action(ACT_ADD_LIGHT);
        else if (mesh >= 0) add_mesh_object(mesh);
        else {
            list_meshes("I can create: cube, sphere, empty, light, or a mesh:");
            return;
        }
        struct scene_object *created = scene_selected(scene);
        k_format(msg, sizeof(msg), "Created %s.", created ? created->name : "nothing");
        ai_reply(msg);
        return;
    }
    if (k_streq(verb, "list") && t.count > 1 &&
        (k_streq(t.word[1], "materials") || k_streq(t.word[1], "material"))) {
        list_materials("Materials:");
        return;
    }
    if (k_streq(verb, "list") && t.count > 1 &&
        (k_streq(t.word[1], "meshes") || k_streq(t.word[1], "mesh") || k_streq(t.word[1], "assets"))) {
        list_meshes("Meshes loaded from boot modules:");
        return;
    }
    if (k_streq(verb, "list")) {
        k_format(msg, sizeof(msg), "Scene has %d objects:", scene_count(scene));
        ai_reply(msg);
        for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
            if (scene->objects[i].used) ai_reply(scene->objects[i].name);
        }
        return;
    }
    if (k_streq(verb, "clear")) {
        chat_count = 0;
        return;
    }
    if (k_streq(verb, "grid") || k_streq(verb, "animate") || k_streq(verb, "animation")) {
        int on = t.count > 1 ? k_streq(t.word[1], "on") : -1;
        if (on < 0 || (!on && !k_streq(t.word[1], "off"))) {
            ai_reply(verb[0] == 'g' ? "Usage: grid on|off" : "Usage: animate on|off");
        } else if (verb[0] == 'g') {
            scene->show_grid = on;
            ai_reply(on ? "Grid shown." : "Grid hidden.");
        } else {
            scene->animate = on;
            ai_reply(on ? "Animation on." : "Animation paused.");
        }
        return;
    }
    if (word_is(verb, v_select)) {
        int idx = t.count > 1 ? scene_find(scene, t.word[1]) : -1;
        if (idx >= 0) {
            scene->selected = idx;
            k_format(msg, sizeof(msg), "Selected %s.", scene->objects[idx].name);
            ai_reply(msg);
        } else {
            ai_reply("I can't find an object with that name. Try 'list'.");
        }
        return;
    }

    int known = word_is(verb, v_delete) || word_is(verb, v_dup) || word_is(verb, v_move) ||
                word_is(verb, v_scale) || word_is(verb, v_spin) || word_is(verb, v_color) ||
                word_is(verb, v_rotate) || word_is(verb, v_stretch) || word_is(verb, v_material) ||
                word_is(verb, v_rough) || word_is(verb, v_metal) || word_is(verb, v_intensity) ||
                k_streq(verb, "rename") || k_streq(verb, "light") || k_streq(verb, "cone") ||
                k_streq(verb, "shadows");
    if (!known) {
        ai_reply("Use 'ask <request>' for Ollama, or 'help' for offline commands.");
        return;
    }

    if (!k_streq(verb, "rename")) take_object_name(&t, &pos);
    struct scene_object *o = scene_selected(scene);
    if (o == 0) {
        ai_reply("Select an object first (or name one), e.g. 'select cube_1'.");
        return;
    }

    if (k_streq(verb, "light") || k_streq(verb, "cone") || k_streq(verb, "shadows")) {
        if (o->kind != OBJECT_LIGHT) {
            ai_reply("Select a light first.");
        } else if (k_streq(verb, "cone")) {
            if (pos < t.count && token_number(t.word[pos], &value) && value >= 10 && value <= 160) {
                o->cone = value;
                ai_reply("Spotlight cone updated.");
            } else ai_reply("Usage: cone [name] <10..160>");
        } else if (k_streq(verb, "light")) {
            if (pos < t.count && (k_streq(t.word[pos], "point") || k_streq(t.word[pos], "spot"))) {
                o->spotlight = k_streq(t.word[pos], "spot");
                ai_reply(o->spotlight ? "Spotlight enabled. Rotate X tilts; Rotate Y changes heading." : "Point light enabled.");
            } else ai_reply("Usage: light [name] point|spot");
        } else {
            if (pos < t.count && (k_streq(t.word[pos], "on") || k_streq(t.word[pos], "off"))) {
                o->cast_shadows = k_streq(t.word[pos], "on");
                ai_reply(o->cast_shadows ? "Ground shadows enabled." : "Ground shadows disabled.");
            } else ai_reply("Usage: shadows [name] on|off");
        }
    } else if (word_is(verb, v_delete)) {
        k_format(msg, sizeof(msg), "Deleted %s.", o->name);
        run_action(ACT_DELETE);
        ai_reply(msg);
    } else if (word_is(verb, v_dup)) {
        run_action(ACT_DUPLICATE);
        struct scene_object *copy = scene_selected(scene);
        k_format(msg, sizeof(msg), "Duplicated as %s.", copy ? copy->name : "nothing");
        ai_reply(msg);
    } else if (word_is(verb, v_move)) {
        ai_move(o, &t, pos);
    } else if (word_is(verb, v_scale)) {
        if (pos < t.count && token_number(t.word[pos], &value) && value >= 5 && value <= 300) {
            o->scale = value;
            k_format(msg, sizeof(msg), "%s scale set to %d.", o->name, value);
            ai_reply(msg);
        } else {
            ai_reply("Usage: scale [name] <5..300>");
        }
    } else if (word_is(verb, v_spin)) {
        if (pos < t.count && token_number(t.word[pos], &value) && value >= -16 && value <= 16) {
            o->spin = value;
            k_format(msg, sizeof(msg), "%s spin set to %d.", o->name, value);
            ai_reply(msg);
        } else {
            ai_reply("Usage: spin [name] <-16..16>");
        }
    } else if (word_is(verb, v_color) || word_is(verb, v_material)) {
        ai_color(o, &t, pos);
    } else if (word_is(verb, v_rough) || word_is(verb, v_metal)) {
        int rough = word_is(verb, v_rough);
        if (!is_surface(o)) {
            ai_reply("Only cubes, spheres and meshes have materials.");
        } else if (pos < t.count && token_number(t.word[pos], &value) && value >= 0 && value <= 100) {
            struct material *mat = &scene->materials[o->material];
            if (rough) mat->roughness = value;
            else mat->metallic = value;
            if (scene->material_parent[o->material])
                scene->material_overrides[o->material] |= rough ? MATERIAL_OVERRIDE_ROUGHNESS :
                                                                  MATERIAL_OVERRIDE_METALLIC;
            k_format(msg, sizeof(msg), "%s %s set to %d (shared by objects using it).", mat->name,
                     rough ? "roughness" : "metallic", value);
            ai_reply(msg);
        } else {
            ai_reply(rough ? "Usage: roughness [name] <0..100>" : "Usage: metallic [name] <0..100>");
        }
    } else if (word_is(verb, v_intensity)) {
        if (o->kind != OBJECT_LIGHT) {
            ai_reply("Select a light first, e.g. 'select light_4'.");
        } else if (pos < t.count && token_number(t.word[pos], &value) && value >= 0 && value <= 300) {
            o->intensity = value;
            k_format(msg, sizeof(msg), "%s intensity set to %d.", o->name, value);
            ai_reply(msg);
        } else {
            ai_reply("Usage: intensity [name] <0..300>");
        }
    } else if (word_is(verb, v_rotate)) {
        int axis = pos < t.count ? axis_word(t.word[pos]) : -1;
        if (axis >= 0) pos++;
        else axis = 1;
        if (pos < t.count && token_number(t.word[pos], &value)) {
            int units = ((value % 360) + 360) % 360 * 256 / 360;
            if (axis == 0) o->pitch = units;
            else if (axis == 1) o->angle = units;
            else o->roll = units;
            k_format(msg, sizeof(msg), "%s rotated to %d degrees about %c.", o->name, value, 'X' + axis);
            ai_reply(msg);
        } else {
            ai_reply("Usage: rotate [name] [x|y|z] <degrees>");
        }
    } else if (word_is(verb, v_stretch)) {
        int axis = pos < t.count ? axis_word(t.word[pos]) : -1;
        if (axis >= 0 && pos + 1 < t.count && token_number(t.word[pos + 1], &value) && value >= 10 &&
            value <= 1000) {
            int before = scene_half_height(o);
            o->stretch[axis] = value;
            if (axis == 1 && is_surface(o)) o->y += scene_half_height(o) - before;
            k_format(msg, sizeof(msg), "%s stretch is now %d/%d/%d.", o->name, o->stretch[0],
                     o->stretch[1], o->stretch[2]);
            ai_reply(msg);
        } else {
            ai_reply("Usage: stretch [name] x|y|z <10..1000>");
        }
    } else {
        /* Preserve the user's original casing for the new name. */
        const char *name = k_skip_spaces(raw);
        while (*name != '\0' && *name != ' ') name++;
        name = k_skip_spaces(name);
        if (*name == '\0') {
            ai_reply("Usage: rename <new name>");
        } else {
            k_strcpy(o->name, name, sizeof(o->name));
            k_format(msg, sizeof(msg), "Renamed to %s.", o->name);
            ai_reply(msg);
        }
    }
}

/* ---------- Input handling ---------- */

static int menu_title_x(int index)
{
    int x = 8;
    for (int i = 0; i < index; i++) x += gfx_text_width(menus[i].title) + 20;
    return x;
}

static struct rect menu_dropdown_rect(int index)
{
    int w = 0;
    for (int i = 0; i < menus[index].item_count; i++) {
        int tw = gfx_text_width(menu_label(&menus[index].items[i]));
        if (tw > w) w = tw;
    }
    return (struct rect){menu_title_x(index) - 6, MENU_H, w + 28, menus[index].item_count * 20 + 4};
}

static int handle_menu_click(int x, int y)
{
    if (open_menu >= 0) {
        struct rect d = menu_dropdown_rect(open_menu);
        if (rect_contains(d, x, y)) {
            int item = (y - d.y - 2) / 20;
            if (item >= 0 && item < menus[open_menu].item_count) {
                enum action a = menus[open_menu].items[item].action;
                klog("UI menu %s > %s", menus[open_menu].title, menus[open_menu].items[item].label);
                open_menu = -1;
                run_action(a);
            }
            return 1;
        }
    }
    if (rect_contains(r_menu, x, y)) {
        for (int i = 0; i < MENU_COUNT; i++) {
            int tx = menu_title_x(i) - 6;
            int tw = gfx_text_width(menus[i].title) + 12;
            if (x >= tx && x < tx + tw) {
                open_menu = open_menu == i ? -1 : i;
                klog("UI menu %s %s", menus[i].title, open_menu == i ? "opened" : "closed");
                return 1;
            }
        }
        open_menu = -1;
        return 1;
    }
    if (open_menu >= 0) {
        open_menu = -1;
        return 1;
    }
    return 0;
}

static void handle_hierarchy_click(int x, int y)
{
    int row = (y - r_hier.y - HEADER_H - 4) / ROW_H;
    int visible = 0;
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        if (!scene->objects[i].used) continue;
        if (visible == row) {
            if (x >= r_hier.x + 6 && x < r_hier.x + 22) {
                hierarchy_expanded[i] = !hierarchy_expanded[i];
                return;
            }
            scene->selected = i;
            hierarchy_component_object = i;
            hierarchy_component = HIERARCHY_ELEMENT;
            return;
        }
        visible++;
        if (!hierarchy_expanded[i]) continue;

        if (visible == row) {
            scene->selected = i;
            hierarchy_component_object = i;
            hierarchy_component = HIERARCHY_TRANSFORM;
            return;
        }
        visible++;

        struct scene_object *o = &scene->objects[i];
        if (o->kind == OBJECT_LIGHT) {
            if (visible == row) {
                scene->selected = i;
                hierarchy_component_object = i;
                hierarchy_component = HIERARCHY_LIGHT;
                return;
            }
            visible++;
        } else if (o->kind != OBJECT_EMPTY) {
            if (visible == row) {
                scene->selected = i;
                hierarchy_component_object = i;
                hierarchy_component = HIERARCHY_MESH;
                return;
            }
            visible++;
            if (visible == row) {
                scene->selected = i;
                hierarchy_component_object = i;
                hierarchy_component = HIERARCHY_MATERIAL;
                return;
            }
            visible++;
        }
    }
}

/* ---------- Properties ---------- */

enum prop_id {
    P_POS_X,
    P_POS_Y,
    P_POS_Z,
    P_SCALE,
    P_STRETCH,
    P_ROT_X,
    P_ROT_Y,
    P_ROT_Z,
    P_SPIN,
    P_MATERIAL,
    P_ROUGHNESS,
    P_METALLIC,
    P_INTENSITY,
    P_LIGHT_COLOR,
    P_SPOTLIGHT,
    P_CONE,
    P_SHADOWS,
    P_LIGHT_RED,
    P_LIGHT_GREEN,
    P_LIGHT_BLUE,
    P_LIGHT_ALPHA,
    P_COUNT,
};

static const char *prop_labels[P_COUNT] = {
    "Position X", "Position Y", "Position Z", "Scale",     "Stretch",   "Rotation X", "Rotation Y",
    "Rotation Z", "Spin",       "Material",   "Roughness", "Metallic",  "Intensity",  "Light color",
    "Light type", "Cone angle", "Shadows", "Red", "Green", "Blue", "Alpha",
};

#define PROP_MAX_ROWS 14
#define PROP_ROW_H 20

/* Rows shown depend on the object kind: lights have no transform scale or material. */
static int prop_rows(const struct scene_object *o, enum prop_id *rows)
{
    int n = 0;
    if (hierarchy_component_object == scene_find(scene, o->name) &&
        hierarchy_component != HIERARCHY_ELEMENT) {
        if (hierarchy_component == HIERARCHY_TRANSFORM) {
            rows[n++] = P_POS_X;
            rows[n++] = P_POS_Y;
            rows[n++] = P_POS_Z;
            if (o->kind != OBJECT_LIGHT) {
                rows[n++] = P_SCALE;
                rows[n++] = P_STRETCH;
                rows[n++] = P_ROT_X;
                rows[n++] = P_ROT_Y;
                rows[n++] = P_ROT_Z;
                rows[n++] = P_SPIN;
            } else {
                rows[n++] = P_ROT_X;
                rows[n++] = P_ROT_Y;
            }
            return n;
        }
        if (hierarchy_component == HIERARCHY_MESH) return n;
        if (hierarchy_component == HIERARCHY_MATERIAL) {
            if (is_surface(o)) {
                rows[n++] = P_MATERIAL;
                rows[n++] = P_ROUGHNESS;
                rows[n++] = P_METALLIC;
            }
            return n;
        }
        if (hierarchy_component == HIERARCHY_LIGHT && o->kind == OBJECT_LIGHT) {
            rows[n++] = P_SPOTLIGHT;
            rows[n++] = P_INTENSITY;
            rows[n++] = P_LIGHT_COLOR;
            rows[n++] = P_CONE;
            rows[n++] = P_SHADOWS;
            rows[n++] = P_LIGHT_RED;
            rows[n++] = P_LIGHT_GREEN;
            rows[n++] = P_LIGHT_BLUE;
            rows[n++] = P_LIGHT_ALPHA;
            return n;
        }
    }
    rows[n++] = P_POS_X;
    rows[n++] = P_POS_Y;
    rows[n++] = P_POS_Z;
    if (o->kind == OBJECT_LIGHT) {
        rows[n++] = P_SPOTLIGHT;
        rows[n++] = P_INTENSITY;
        rows[n++] = P_LIGHT_COLOR;
        rows[n++] = P_ROT_X;
        rows[n++] = P_ROT_Y;
        rows[n++] = P_CONE;
        rows[n++] = P_SHADOWS;
        rows[n++] = P_LIGHT_RED;
        rows[n++] = P_LIGHT_GREEN;
        rows[n++] = P_LIGHT_BLUE;
        rows[n++] = P_LIGHT_ALPHA;
        return n;
    }
    rows[n++] = P_SCALE;
    rows[n++] = P_STRETCH;
    rows[n++] = P_ROT_X;
    rows[n++] = P_ROT_Y;
    rows[n++] = P_ROT_Z;
    rows[n++] = P_SPIN;
    if (is_surface(o)) {
        rows[n++] = P_MATERIAL;
        rows[n++] = P_ROUGHNESS;
        rows[n++] = P_METALLIC;
    }
    return n;
}

static int prop_row_y(int row)
{
    const struct scene_object *o = scene_selected(scene);
    int row_height = o && o->kind == OBJECT_LIGHT ? 17 : PROP_ROW_H;
    return r_props.y + HEADER_H + 30 + row * row_height;
}

static struct rect prop_minus(int row)
{
    return (struct rect){r_props.x + r_props.w - 74, prop_row_y(row), 22, 17};
}

static struct rect prop_plus(int row)
{
    return (struct rect){r_props.x + r_props.w - 44, prop_row_y(row), 22, 17};
}

static int clamp_int(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static int prop_is_numeric(enum prop_id id)
{
    return id != P_STRETCH && id != P_MATERIAL && id != P_LIGHT_COLOR &&
           id != P_SPOTLIGHT && id != P_SHADOWS;
}

static int deg_from_units(int u)
{
    return (u * 360 + 128) / 256;
}

static int units_from_deg(int deg)
{
    deg = ((deg % 360) + 360) % 360;
    return ((deg * 256 + 180) / 360) & 255;
}

static int get_prop_value(const struct scene_object *o, enum prop_id id)
{
    struct material effective;
    scene_material_resolve(scene, o->material, &effective);
    const struct material *mat = &effective;
    switch (id) {
    case P_POS_X: return o->x;
    case P_POS_Y: return o->y;
    case P_POS_Z: return o->z;
    case P_SCALE: return o->scale;
    case P_ROT_X: return deg_from_units(o->pitch);
    case P_ROT_Y: return deg_from_units(o->angle);
    case P_ROT_Z: return deg_from_units(o->roll);
    case P_SPIN: return o->spin;
    case P_ROUGHNESS: return mat->roughness;
    case P_METALLIC: return mat->metallic;
    case P_INTENSITY: return o->intensity;
    case P_CONE: return o->cone;
    case P_LIGHT_RED: return (o->light_color >> 16) & 255;
    case P_LIGHT_GREEN: return (o->light_color >> 8) & 255;
    case P_LIGHT_BLUE: return o->light_color & 255;
    case P_LIGHT_ALPHA: return o->light_alpha;
    default: return 0;
    }
}

static void set_prop_value(struct scene_object *o, enum prop_id id, int v)
{
    struct material *mat = &scene->materials[o->material];
    switch (id) {
    case P_POS_X: o->x = clamp_int(v, -5000, 5000); break;
    case P_POS_Y: o->y = clamp_int(v, -5000, 5000); break;
    case P_POS_Z: o->z = clamp_int(v, -5000, 5000); break;
    case P_SCALE: {
        int before = scene_half_height(o);
        o->scale = clamp_int(v, 5, 300);
        if (is_surface(o)) o->y += scene_half_height(o) - before;
        break;
    }
    case P_ROT_X: o->pitch = units_from_deg(v); break;
    case P_ROT_Y: o->angle = units_from_deg(v); break;
    case P_ROT_Z: o->roll = units_from_deg(v); break;
    case P_SPIN: o->spin = clamp_int(v, -16, 16); break;
    case P_ROUGHNESS:
        mat->roughness = clamp_int(v, 0, 100);
        if (scene->material_parent[o->material]) scene->material_overrides[o->material] |= MATERIAL_OVERRIDE_ROUGHNESS;
        break;
    case P_METALLIC:
        mat->metallic = clamp_int(v, 0, 100);
        if (scene->material_parent[o->material]) scene->material_overrides[o->material] |= MATERIAL_OVERRIDE_METALLIC;
        break;
    case P_INTENSITY: o->intensity = clamp_int(v, 0, 300); break;
    case P_CONE: o->cone = clamp_int(v, 10, 160); break;
    case P_LIGHT_RED: case P_LIGHT_GREEN: case P_LIGHT_BLUE: {
        int shift = id == P_LIGHT_RED ? 16 : id == P_LIGHT_GREEN ? 8 : 0;
        o->light_color = (o->light_color & ~(255u << shift)) | ((uint32_t)clamp_int(v, 0, 255) << shift);
        break;
    }
    case P_LIGHT_ALPHA: o->light_alpha = clamp_int(v, 0, 255); break;
    default: break;
    }
}

/* Button step, and drag sensitivity as value change per pixel (num/den). */
static void prop_steps(enum prop_id id, int *button, int *num, int *den)
{
    *button = 1;
    *num = 1;
    *den = 1;
    switch (id) {
    case P_POS_X: case P_POS_Y: case P_POS_Z: *button = 20; *num = 2; break;
    case P_SCALE: *button = 10; break;
    case P_ROT_X: case P_ROT_Y: case P_ROT_Z: *button = 15; break;
    case P_SPIN: *den = 12; break;
    case P_ROUGHNESS: case P_METALLIC: *button = 5; *den = 2; break;
    case P_INTENSITY: *button = 10; break;
    case P_CONE: *button = 5; break;
    default: break;
    }
}

static void adjust_property(struct scene_object *o, enum prop_id id, int dir)
{
    if (prop_is_numeric(id)) {
        int button, num, den;
        prop_steps(id, &button, &num, &den);
        set_prop_value(o, id, get_prop_value(o, id) + dir * button);
        return;
    }
    if (id == P_SPOTLIGHT) {
        o->spotlight = !o->spotlight;
    } else if (id == P_SHADOWS) {
        o->cast_shadows = !o->cast_shadows;
    } else if (id == P_MATERIAL) {
        int count = scene_material_count(scene);
        o->material = (o->material + dir + count) % count;
    } else if (id == P_LIGHT_COLOR) {
        int idx = 0;
        for (int i = 0; i < PALETTE_COUNT; i++) {
            if (palette[i].value == o->light_color) idx = i;
        }
        o->light_color = palette[(idx + dir + PALETTE_COUNT) % PALETTE_COUNT].value;
    }
}

static int prop_has_buttons(enum prop_id id)
{
    return id != P_STRETCH;
}

static struct rect prop_value_rect(int row)
{
    return (struct rect){r_props.x + 120, prop_row_y(row), 110, 17};
}

/* Value-field editing: press and drag left/right to scrub, click to type. */
#define PROP_EDIT_LEN 12
static enum prop_id prop_drag_id;
static int prop_drag_object = -1;
static int prop_drag_start_value;
static int prop_drag_moved;
static char prop_edit[PROP_EDIT_LEN];
static int prop_edit_len;
static int prop_edit_fresh;

static void begin_prop_edit(void)
{
    struct scene_object *o = scene_selected(scene);
    if (o == 0) return;
    focus = FOCUS_PROP;
    prop_edit_len = k_format(prop_edit, sizeof(prop_edit), "%d", get_prop_value(o, prop_drag_id));
    prop_edit_fresh = 1;
    klog("UI property %s edit", prop_labels[prop_drag_id]);
}

static void commit_prop_edit(int apply)
{
    if (focus != FOCUS_PROP) return;
    focus = FOCUS_NONE;
    struct scene_object *o = scene_selected(scene);
    if (!apply || o == 0 || scene->selected != prop_drag_object) return;
    prop_edit[prop_edit_len] = '\0';
    int v;
    if (prop_edit_len > 0 && token_number(prop_edit, &v)) {
        set_prop_value(o, prop_drag_id, v);
        klog("UI property %s = %d", prop_labels[prop_drag_id], v);
    } else {
        set_status("Not a number");
    }
}

static void handle_prop_key(int key)
{
    if (key == KEY_ESCAPE) {
        commit_prop_edit(0);
    } else if (key == KEY_ENTER || key == '\t') {
        commit_prop_edit(1);
    } else if (key == KEY_BACKSPACE) {
        prop_edit_fresh = 0;
        if (prop_edit_len > 0) prop_edit[--prop_edit_len] = '\0';
    } else if ((key >= '0' && key <= '9') || key == '-') {
        /* The first keystroke replaces the pre-filled value. */
        if (prop_edit_fresh) prop_edit_len = 0;
        prop_edit_fresh = 0;
        if (key == '-' && prop_edit_len != 0) return;
        if (prop_edit_len >= PROP_EDIT_LEN - 1) return;
        prop_edit[prop_edit_len++] = (char)key;
        prop_edit[prop_edit_len] = '\0';
    }
}

static void update_prop_drag(const struct mouse_state *m)
{
    struct scene_object *o = scene_selected(scene);
    if (o == 0 || scene->selected != prop_drag_object) {
        dragging = DRAG_NONE;
        return;
    }
    int dx = m->x - drag_start_mouse_x;
    if (!prop_drag_moved && (dx > 2 || dx < -2)) prop_drag_moved = 1;
    if (!prop_drag_moved) return;
    int button, num, den;
    prop_steps(prop_drag_id, &button, &num, &den);
    set_prop_value(o, prop_drag_id, prop_drag_start_value + dx * num / den);
}

static void handle_props_click(int x, int y)
{
    struct scene_object *o = scene_selected(scene);
    if (o == 0) return;
    enum prop_id rows[PROP_MAX_ROWS];
    int n = prop_rows(o, rows);
    for (int row = 0; row < n; row++) {
        enum prop_id id = rows[row];
        if (rect_contains(prop_value_rect(row), x, y)) {
            if (id == P_STRETCH) {
                int before = scene_half_height(o);
                o->stretch[0] = o->stretch[1] = o->stretch[2] = 100;
                if (is_surface(o)) o->y += scene_half_height(o) - before;
                set_status("Stretch reset");
            } else if (prop_is_numeric(id)) {
                dragging = DRAG_PROP;
                prop_drag_id = id;
                prop_drag_object = scene->selected;
                prop_drag_start_value = get_prop_value(o, id);
                prop_drag_moved = 0;
                drag_start_mouse_x = x;
                drag_start_mouse_y = y;
            } else {
                adjust_property(o, id, 1);
            }
            continue;
        }
        if (!prop_has_buttons(id)) continue;
        if (rect_contains(prop_minus(row), x, y)) {
            adjust_property(o, id, -1);
            klog("UI property %s -", prop_labels[id]);
        }
        if (rect_contains(prop_plus(row), x, y)) {
            adjust_property(o, id, 1);
            klog("UI property %s +", prop_labels[id]);
        }
    }
}

enum material_field_id { M_RED, M_GREEN, M_BLUE, M_ROUGHNESS, M_METALLIC };

static unsigned int material_field_mask(int field)
{
    return field <= M_BLUE ? MATERIAL_OVERRIDE_COLOR :
           field == M_ROUGHNESS ? MATERIAL_OVERRIDE_ROUGHNESS : MATERIAL_OVERRIDE_METALLIC;
}

static int material_field_value(int field)
{
    struct material effective;
    scene_material_resolve(scene, paint_material, &effective);
    if (field == M_RED) return (effective.base_color >> 16) & 255;
    if (field == M_GREEN) return (effective.base_color >> 8) & 255;
    if (field == M_BLUE) return effective.base_color & 255;
    return field == M_ROUGHNESS ? effective.roughness : effective.metallic;
}

static void material_set_value(int field, int value)
{
    struct material *m = &scene->materials[paint_material];
    if (field <= M_BLUE) {
        struct material effective;
        scene_material_resolve(scene, paint_material, &effective);
        int shift = field == M_RED ? 16 : field == M_GREEN ? 8 : 0;
        m->base_color = (effective.base_color & ~(255u << shift)) |
                        ((uint32_t)clamp_int(value, 0, 255) << shift);
    } else if (field == M_ROUGHNESS) {
        m->roughness = clamp_int(value, 0, 100);
    } else {
        m->metallic = clamp_int(value, 0, 100);
    }
    if (scene->material_parent[paint_material])
        scene->material_overrides[paint_material] |= material_field_mask(field);
}

static void material_toggle_override(unsigned int mask)
{
    if (!scene->material_parent[paint_material]) return;
    unsigned int *overrides = &scene->material_overrides[paint_material];
    if (*overrides & mask) {
        *overrides &= ~mask;
    } else {
        struct material effective;
        struct material *m = &scene->materials[paint_material];
        scene_material_resolve(scene, paint_material, &effective);
        if (mask == MATERIAL_OVERRIDE_COLOR) m->base_color = effective.base_color;
        if (mask == MATERIAL_OVERRIDE_ROUGHNESS) m->roughness = effective.roughness;
        if (mask == MATERIAL_OVERRIDE_METALLIC) m->metallic = effective.metallic;
        *overrides |= mask;
    }
}

static void commit_material_edit(int apply)
{
    enum focus old_focus = focus;
    if (old_focus != FOCUS_MATERIAL_NAME && old_focus != FOCUS_MATERIAL_VALUE) return;
    focus = FOCUS_NONE;
    if (!apply) return;
    material_input[material_input_len] = '\0';
    if (old_focus == FOCUS_MATERIAL_NAME) {
        int existing = scene_find_material(scene, material_input);
        if (!material_input_len || (existing >= 0 && existing != paint_material)) {
            set_status("Name is empty or already in use");
            return;
        }
        k_strcpy(scene->materials[paint_material].name, material_input, MATERIAL_NAME_LEN);
    } else {
        int value;
        if (!token_number(material_input, &value)) {
            set_status("Not a number");
            return;
        }
        material_set_value(material_field, value);
    }
}

static void handle_material_key(int key)
{
    if (key == KEY_ESCAPE) { commit_material_edit(0); return; }
    if (key == KEY_ENTER || key == '\t') { commit_material_edit(1); return; }
    if (key == KEY_BACKSPACE) {
        material_input_fresh = 0;
        if (material_input_len) material_input[--material_input_len] = '\0';
        return;
    }
    int valid = (key >= '0' && key <= '9') ||
                (focus == FOCUS_MATERIAL_NAME && ((key >= 'a' && key <= 'z') ||
                 (key >= 'A' && key <= 'Z') || key == '_' || key == '-'));
    if (!valid) return;
    if (material_input_fresh) material_input_len = 0;
    material_input_fresh = 0;
    if (material_input_len >= MATERIAL_NAME_LEN - 1) return;
    material_input[material_input_len++] = (char)key;
    material_input[material_input_len] = '\0';
}

static struct rect material_override_rect(int row)
{
    return (struct rect){r_props.x + 92, prop_row_y(row), 22, 17};
}

static void handle_material_props_click(int x, int y)
{
    if (rect_contains(prop_value_rect(0), x, y)) {
        k_strcpy(material_input, scene->materials[paint_material].name, sizeof(material_input));
        material_input_len = (int)k_strlen(material_input);
        material_input_fresh = 1;
        focus = FOCUS_MATERIAL_NAME;
        return;
    }
    if (rect_contains(material_override_rect(2), x, y)) {
        material_toggle_override(MATERIAL_OVERRIDE_COLOR);
        return;
    }
    for (int field = M_RED; field <= M_METALLIC; field++) {
        int row = field + 3;
        if (field >= M_ROUGHNESS && rect_contains(material_override_rect(row), x, y)) {
            material_toggle_override(material_field_mask(field));
            return;
        }
        if (rect_contains(prop_value_rect(row), x, y)) {
            material_field = field;
            material_input_len = k_format(material_input, sizeof(material_input), "%d", material_field_value(field));
            material_input_fresh = 1;
            focus = FOCUS_MATERIAL_VALUE;
            return;
        }
        if (rect_contains(prop_minus(row), x, y)) material_set_value(field, material_field_value(field) - 1);
        if (rect_contains(prop_plus(row), x, y)) material_set_value(field, material_field_value(field) + 1);
    }
}

static struct rect tab_rect(int i)
{
    return (struct rect){r_tabs.x + 4 + i * 110, r_tabs.y + 3, 106, 20};
}

static struct rect tile_rect(int i)
{
    return (struct rect){r_tabs.x + 12 + i * 112, r_tabs.y + 34, 100, 100};
}

#define ASSET_FIXED_TILES 4

static int asset_tile_count(void)
{
    int n = ASSET_FIXED_TILES + mesh_count();
    while (n > 0 && tile_rect(n - 1).x + tile_rect(n - 1).w > r_tabs.x + r_tabs.w) n--;
    return n;
}

static struct rect mat_tile_rect(int i)
{
    return (struct rect){r_tabs.x + 12 + (i - material_offset) * 82, r_tabs.y + 34, 76, 100};
}

static int material_page_size(void)
{
    int count = (r_tabs.w - 24) / 82;
    return count < 1 ? 1 : count;
}

static struct rect material_button(int i)
{
    return (struct rect){r_tabs.x + 12 + i * 90, r_tabs.y + 138, 84, 19};
}

static void material_page(int direction)
{
    int max = scene_material_count(scene) - material_page_size();
    if (max < 0) max = 0;
    material_offset = clamp_int(material_offset + direction * material_page_size(), 0, max);
}

static void apply_paint_material(void)
{
    struct scene_object *o = scene_selected(scene);
    klog("UI paint material %s", scene->materials[paint_material].name);
    if (o != 0 && is_surface(o) && current_tool != TOOL_PAINT) {
        o->material = paint_material;
        set_status("Material applied");
    } else {
        set_status("Paint material set - use the Paint tool to apply it");
    }
}

static void handle_tabs_click(int x, int y)
{
    for (int i = 0; i < TAB_COUNT; i++) {
        if (rect_contains(tab_rect(i), x, y)) {
            active_tab = i;
            return;
        }
    }
    if (active_tab == 0) {
        for (int i = 0; i < asset_tile_count(); i++) {
            if (!rect_contains(tile_rect(i), x, y)) continue;
            if (i == 0) run_action(ACT_ADD_CUBE);
            else if (i == 1) run_action(ACT_ADD_SPHERE);
            else if (i == 2) run_action(ACT_ADD_EMPTY);
            else if (i == 3) run_action(ACT_ADD_LIGHT);
            else add_mesh_object(i - ASSET_FIXED_TILES);
        }
    } else if (active_tab == 1) {
        if (rect_contains(material_button(0), x, y) || rect_contains(material_button(1), x, y) ||
            rect_contains(material_button(5), x, y)) {
            if (playing) {
                set_status("Stop Play before creating materials");
                return;
            }
            int preset = rect_contains(material_button(1), x, y);
            int duplicate = rect_contains(material_button(5), x, y);
            int created = duplicate ? scene_material_duplicate(scene, paint_material) :
                                      scene_material_create(scene, paint_material, preset);
            if (created < 0) {
                set_status(preset && scene->material_parent[paint_material] ?
                           "Select a base material for a preset" : "Material limit reached");
                return;
            }
            paint_material = created;
            material_editing = 1;
            material_offset = clamp_int(created - material_page_size() + 1, 0, created);
            set_status(duplicate ? "Material duplicated - edit properties" :
                       preset ? "Preset created - edit properties" : "Material created - edit properties");
            return;
        }
        if (rect_contains(material_button(2), x, y)) {
            if (playing) set_status("Stop Play before editing materials");
            else {
                material_editing = !material_editing;
                set_status(material_editing ? "Editing material" : "Object properties");
            }
            return;
        }
        if (rect_contains(material_button(3), x, y)) { material_page(-1); return; }
        if (rect_contains(material_button(4), x, y)) { material_page(1); return; }
        int end = material_offset + material_page_size();
        if (end > scene_material_count(scene)) end = scene_material_count(scene);
        for (int i = material_offset; i < end; i++) {
            if (!rect_contains(mat_tile_rect(i), x, y)) continue;
            paint_material = i;
            apply_paint_material();
            break;
        }
    }
}

/* ---------- Toolbar ---------- */

#define TOOL_BUTTON_W 92
#define PLAY_INDEX TOOL_COUNT

static struct rect tool_rect(int i)
{
    int gap = i >= PLAY_INDEX ? 24 : 0;
    return (struct rect){r_toolbar.x + 8 + i * (TOOL_BUTTON_W + 4) + gap, r_toolbar.y + 4,
                         TOOL_BUTTON_W, TOOLBAR_H - 8};
}

static struct rect paint_swatch_rect(void)
{
    struct rect play = tool_rect(PLAY_INDEX);
    return (struct rect){play.x + play.w + 24, r_toolbar.y + 6, 20, TOOLBAR_H - 12};
}

static void set_tool(enum tool t)
{
    current_tool = t;
    dragging = DRAG_NONE;
    set_status(tool_hints[t]);
    klog("UI tool %s", tool_names[t]);
}

static void toggle_play(void)
{
    if (!playing) {
        material_editing = 0;
        memcpy(&play_snapshot, scene, sizeof(play_snapshot));
        scene->animate = 1;
        playing = 1;
        set_status("PLAYING - press Stop (or Space) to restore the edited scene");
        klog("UI play");
    } else {
        /* Keep the live camera, restore everything the simulation touched. */
        int yaw = scene->camera_yaw;
        int pitch = scene->camera_pitch;
        int distance = scene->camera_distance;
        memcpy(scene, &play_snapshot, sizeof(*scene));
        scene->camera_yaw = yaw;
        scene->camera_pitch = pitch;
        scene->camera_distance = distance;
        playing = 0;
        set_status("Stopped - scene restored");
        klog("UI stop");
    }
    dragging = DRAG_NONE;
}

static void handle_toolbar_click(int x, int y)
{
    for (int i = 0; i < TOOL_COUNT; i++) {
        if (rect_contains(tool_rect(i), x, y)) set_tool((enum tool)i);
    }
    if (rect_contains(tool_rect(PLAY_INDEX), x, y)) toggle_play();
    if (rect_contains(paint_swatch_rect(), x, y)) {
        paint_material = (paint_material + 1) % scene_material_count(scene);
        klog("UI paint material %s", scene->materials[paint_material].name);
    }
}

static void begin_orbit(int x, int y)
{
    dragging = DRAG_ORBIT;
    last_mouse_x = x;
    last_mouse_y = y;
}

static enum gizmo_mode gizmo_mode_for_tool(void)
{
    switch (current_tool) {
    case TOOL_MOVE: return GIZMO_MOVE;
    case TOOL_ROTATE: return GIZMO_ROTATE;
    case TOOL_SCALE: return GIZMO_SCALE;
    default: return GIZMO_NONE;
    }
}

static void start_object_drag(int x, int y, int handle)
{
    struct scene_object *o = scene_selected(scene);
    if (o == 0) return;
    dragging = DRAG_OBJECT;
    drag_handle = handle;
    drag_start_mouse_x = x;
    drag_start_mouse_y = y;
    drag_start = *o;
    drag_vx = drag_vy = 0;
    drag_len = 0;
    if (handle >= 0 && handle <= 2) render_gizmo_drag_vector(handle, x, y, &drag_vx, &drag_vy, &drag_len);
}

static void handle_viewport_press(int x, int y)
{
    if (current_tool == TOOL_CAMERA) {
        begin_orbit(x, y);
        return;
    }
    if (gizmo_mode_for_tool() != GIZMO_NONE && scene_selected(scene) != 0) {
        int handle = render_gizmo_pick(x, y);
        if (handle >= 0) {
            klog("UI gizmo %s handle %d", tool_names[current_tool], handle);
            start_object_drag(x, y, handle);
            return;
        }
    }
    int picked = render_pick(scene, x, y);
    klog("UI viewport pick -> %d (tool %s)", picked, tool_names[current_tool]);
    if (picked < 0) {
        if (current_tool != TOOL_PAINT) begin_orbit(x, y);
        return;
    }
    scene->selected = picked;
    struct scene_object *o = &scene->objects[picked];

    if (current_tool == TOOL_PAINT) {
        if (is_surface(o)) {
            o->material = paint_material;
            set_status("Painted");
        } else {
            set_status("Lights and empties have no material");
        }
    } else if (current_tool != TOOL_SELECT) {
        start_object_drag(x, y, -1);
    }
}

/* Drag along a gizmo axis/ring: project the mouse delta onto the handle's screen vector. */
static void update_handle_drag(struct scene_object *o, int dx, int dy)
{
    long len2 = (long)drag_vx * drag_vx + (long)drag_vy * drag_vy;
    if (len2 < 9) return;
    long along = (long)dx * drag_vx + (long)dy * drag_vy;
    int axis = drag_handle;
    if (current_tool == TOOL_MOVE) {
        int delta = (int)(along * drag_len / len2);
        if (axis == 0) o->x = drag_start.x + delta;
        if (axis == 1) o->y = drag_start.y + delta;
        if (axis == 2) o->z = drag_start.z + delta;
    } else if (current_tool == TOOL_ROTATE) {
        int delta = (int)(along * drag_len / len2);
        if (axis == 0) o->pitch = (drag_start.pitch + delta) & 255;
        if (axis == 1) o->angle = (drag_start.angle + delta) & 255;
        if (axis == 2) o->roll = (drag_start.roll + delta) & 255;
    } else if (current_tool == TOOL_SCALE) {
        int start = drag_start.stretch[axis];
        o->stretch[axis] = clamp_int(start + (int)(start * along / len2), 10, 1000);
        if (axis == 1 && is_surface(o)) {
            o->y = drag_start.y - scene_half_height(&drag_start) + scene_half_height(o);
        }
    }
}

static void update_object_drag(const struct mouse_state *m)
{
    struct scene_object *o = scene_selected(scene);
    if (o == 0) {
        dragging = DRAG_NONE;
        return;
    }
    int dx = m->x - drag_start_mouse_x;
    int dy = m->y - drag_start_mouse_y;

    if (drag_handle >= 0 && drag_handle <= 2) {
        update_handle_drag(o, dx, dy);
    } else if (current_tool == TOOL_MOVE) {
        /* Convert screen drag to world units on the ground plane at the camera's yaw. */
        int units_x = dx * scene->camera_distance / r_view.h;
        int units_y = dy * scene->camera_distance / r_view.h;
        int ys = isin(scene->camera_yaw);
        int yc = icos(scene->camera_yaw);
        o->x = drag_start.x + (units_x * yc - units_y * ys) / 1024;
        o->z = drag_start.z + (-units_x * ys - units_y * yc) / 1024;
    } else if (current_tool == TOOL_ROTATE) {
        o->angle = (drag_start.angle + dx) & 255;
        if (o->kind == OBJECT_LIGHT) o->pitch = (drag_start.pitch + dy) & 255;
    } else if (current_tool == TOOL_SCALE) {
        if (o->kind == OBJECT_LIGHT) {
            o->intensity = clamp_int(drag_start.intensity - dy, 0, 300);
            return;
        }
        o->scale = clamp_int(drag_start.scale - dy / 2, 5, 300);
        /* Keep objects resting on the same base while scaling. */
        if (o->kind != OBJECT_EMPTY) {
            o->y = drag_start.y - scene_half_height(&drag_start) + scene_half_height(o);
        }
    }
}

static const char *region_name(int x, int y)
{
    if (rect_contains(r_menu, x, y)) return "menu-bar";
    if (rect_contains(r_toolbar, x, y)) return "toolbar";
    if (rect_contains(r_hier, x, y)) return "hierarchy";
    if (rect_contains(r_info, x, y)) return "scene-info";
    if (rect_contains(r_view, x, y)) return "viewport";
    if (rect_contains(r_props, x, y)) return "properties";
    if (rect_contains(r_ai, x, y)) return "ai-assistant";
    if (rect_contains(r_tabs, x, y)) return "bottom-tabs";
    if (rect_contains(r_status, x, y)) return "status-bar";
    return "none";
}

static void handle_click(int x, int y)
{
    int before = scene->selected;
    klog("UI click at (%d,%d) region=%s open_menu=%d", x, y, region_name(x, y), open_menu);
    commit_prop_edit(1);
    commit_material_edit(1);
    if (handle_menu_click(x, y)) return;

    focus = FOCUS_NONE;
    if (rect_contains(r_hier, x, y)) {
        material_editing = 0;
        handle_hierarchy_click(x, y);
    } else if (rect_contains(r_toolbar, x, y)) {
        handle_toolbar_click(x, y);
    } else if (rect_contains(r_view, x, y)) {
        handle_viewport_press(x, y);
    } else if (rect_contains(r_props, x, y)) {
        if (material_editing) handle_material_props_click(x, y);
        else handle_props_click(x, y);
    } else if (rect_contains(r_ai, x, y)) {
        focus = FOCUS_AI;
        klog("UI ai input focused");
    } else if (rect_contains(r_tabs, x, y)) {
        handle_tabs_click(x, y);
    }
    if (scene->selected != before) {
        struct scene_object *o = scene_selected(scene);
        klog("UI selected %s", o ? o->name : "(none)");
    }
}

static void handle_key(int key)
{
    if (focus == FOCUS_MATERIAL_NAME || focus == FOCUS_MATERIAL_VALUE) {
        handle_material_key(key);
        return;
    }
    if (focus == FOCUS_PROP) {
        handle_prop_key(key);
        return;
    }
    if (focus == FOCUS_AI) {
        if (key == KEY_ESCAPE) {
            focus = FOCUS_NONE;
        } else if (key == KEY_ENTER) {
            ai_input[ai_input_len] = '\0';
            ai_execute(ai_input);
            ai_input_len = 0;
            ai_input[0] = '\0';
        } else if (key == KEY_BACKSPACE) {
            if (ai_input_len > 0) ai_input[--ai_input_len] = '\0';
        } else if (key >= 32 && key < 127 && ai_input_len < INPUT_LEN - 1) {
            ai_input[ai_input_len++] = (char)key;
            ai_input[ai_input_len] = '\0';
        }
        return;
    }

    switch (key) {
    case KEY_ESCAPE: open_menu = -1; break;
    case KEY_LEFT: scene->camera_yaw = (scene->camera_yaw - 4) & 255; break;
    case KEY_RIGHT: scene->camera_yaw = (scene->camera_yaw + 4) & 255; break;
    case KEY_UP: if (scene->camera_pitch < 60) scene->camera_pitch += 2; break;
    case KEY_DOWN: if (scene->camera_pitch > -20) scene->camera_pitch -= 2; break;
    case KEY_DELETE: run_action(ACT_DELETE); break;
    case '\t': focus = FOCUS_AI; break;
    case '+': case '=': scene->camera_distance = clamp_int(scene->camera_distance - 40, 250, 1600); break;
    case '-': scene->camera_distance = clamp_int(scene->camera_distance + 40, 250, 1600); break;
    case KEY_F1: run_action(ACT_HELP_KEYS); break;
    case 'v': case 'V': run_action(ACT_TOGGLE_WIREFRAME); break;
    case ' ': toggle_play(); break;
    default:
        for (int i = 0; i < TOOL_COUNT; i++) {
            if (key == tool_keys[i] || key == tool_keys[i] - 32) set_tool((enum tool)i);
        }
        break;
    }
}

void ui_update(void)
{
    const struct mouse_state *m = input_mouse();
    struct ai_response response;
    if (platform_ai_poll(&response)) {
        ai_reply(response.message);
        if (response.commands[0]) {
            if (ai_generation != scene_generation) {
                ai_reply("Scene changed while waiting; proposal discarded. Ask again.");
            } else {
                k_strcpy(ai_proposal, response.commands, sizeof(ai_proposal));
                ai_reply(response.commands);
                ai_reply("Type 'apply' to run these commands, or 'discard'.");
            }
        }
    }
    if (m->wheel && open_menu < 0 && rect_contains(r_view, m->x, m->y)) {
        int steps = clamp_int(m->wheel, -40, 40);
        scene->camera_distance = clamp_int(scene->camera_distance - steps * 40, 250, 1600);
        klog("UI zoom distance %d", scene->camera_distance);
    }
    if (m->wheel && open_menu < 0 && active_tab == 1 && rect_contains(r_tabs, m->x, m->y))
        material_page(m->wheel > 0 ? -1 : 1);

    if (m->left_pressed) handle_click(m->x, m->y);
    if (!m->left && dragging == DRAG_PROP) {
        if (prop_drag_moved) klog("UI property %s dragged", prop_labels[prop_drag_id]);
        else begin_prop_edit();
    }
    if (!m->left) dragging = DRAG_NONE;
    if (dragging == DRAG_OBJECT) update_object_drag(m);
    if (dragging == DRAG_PROP) update_prop_drag(m);
    if (dragging == DRAG_ORBIT && (m->x != last_mouse_x || m->y != last_mouse_y)) {
        scene->camera_yaw = (scene->camera_yaw + (m->x - last_mouse_x) / 2) & 255;
        int pitch = scene->camera_pitch + (m->y - last_mouse_y) / 2;
        if (pitch > 60) pitch = 60;
        if (pitch < -20) pitch = -20;
        scene->camera_pitch = pitch;
        last_mouse_x = m->x;
        last_mouse_y = m->y;
    }

    for (int key = input_next_key(); key != KEY_NONE; key = input_next_key()) handle_key(key);

    scene_animate(scene);
    power_tick();
}

/* ---------- Drawing ---------- */

static void draw_panel(struct rect r, const char *title)
{
    gfx_fill_rect(r.x, r.y, r.w, r.h, C_PANEL);
    gfx_fill_rect(r.x, r.y, r.w, HEADER_H, C_HEADER);
    gfx_fill_rect(r.x, r.y + HEADER_H - 2, 3, 2, C_ACCENT);
    gfx_text(r.x + 8, r.y + 6, title, C_TEXT);
    gfx_rect(r.x, r.y, r.w, r.h, C_BORDER);
}

static void draw_button(struct rect r, const char *label, int hot)
{
    gfx_fill_rect(r.x, r.y, r.w, r.h, hot ? C_HOVER : C_HEADER);
    gfx_rect(r.x, r.y, r.w, r.h, C_BORDER);
    gfx_text(r.x + (r.w - gfx_text_width(label)) / 2, r.y + (r.h - 8) / 2, label, C_TEXT);
}

static void draw_menu_bar(void)
{
    const struct mouse_state *m = input_mouse();
    gfx_fill_rect(r_menu.x, r_menu.y, r_menu.w, r_menu.h, rgb(18, 19, 24));
    for (int i = 0; i < MENU_COUNT; i++) {
        int x = menu_title_x(i);
        int w = gfx_text_width(menus[i].title) + 12;
        struct rect hit = {x - 6, 0, w, MENU_H};
        if (open_menu == i || rect_contains(hit, m->x, m->y)) {
            gfx_fill_rect(hit.x, hit.y, hit.w, hit.h, open_menu == i ? C_SELECT : C_HOVER);
        }
        gfx_text(x, 7, menus[i].title, i == 3 ? C_AI : C_TEXT);
    }
    const char *brand = "FORTRESS STUDIO";
    gfx_text(screen_w - gfx_text_width(brand) - 10, 7, brand, C_ACCENT);
    gfx_hline(0, screen_w - 1, MENU_H - 1, C_BORDER);
}

static void draw_dropdown(void)
{
    if (open_menu < 0) return;
    const struct mouse_state *m = input_mouse();
    struct rect d = menu_dropdown_rect(open_menu);
    gfx_fill_rect(d.x + 3, d.y + 3, d.w, d.h, rgb(8, 8, 10));
    gfx_fill_rect(d.x, d.y, d.w, d.h, C_HEADER);
    gfx_rect(d.x, d.y, d.w, d.h, C_BORDER);
    for (int i = 0; i < menus[open_menu].item_count; i++) {
        struct rect item = {d.x + 2, d.y + 2 + i * 20, d.w - 4, 20};
        if (rect_contains(item, m->x, m->y)) gfx_fill_rect(item.x, item.y, item.w, item.h, C_SELECT);
        gfx_text(item.x + 10, item.y + 6, menu_label(&menus[open_menu].items[i]), C_TEXT);
    }
}

static void draw_tool_icon(int index, int x, int y, uint32_t c)
{
    switch (index) {
    case TOOL_SELECT:
        for (int i = 0; i < 10; i++) gfx_hline(x + 2, x + 2 + i * 6 / 10, y + i, c);
        gfx_line(x + 4, y + 7, x + 7, y + 12, c);
        break;
    case TOOL_MOVE:
        gfx_line(x + 6, y, x + 6, y + 12, c);
        gfx_line(x, y + 6, x + 12, y + 6, c);
        gfx_line(x + 6, y, x + 4, y + 2, c); gfx_line(x + 6, y, x + 8, y + 2, c);
        gfx_line(x + 6, y + 12, x + 4, y + 10, c); gfx_line(x + 6, y + 12, x + 8, y + 10, c);
        gfx_line(x, y + 6, x + 2, y + 4, c); gfx_line(x, y + 6, x + 2, y + 8, c);
        gfx_line(x + 12, y + 6, x + 10, y + 4, c); gfx_line(x + 12, y + 6, x + 10, y + 8, c);
        break;
    case TOOL_ROTATE:
        for (int a = 16; a < 224; a += 16) {
            gfx_line(x + 6 + icos(a) * 6 / 1024, y + 6 + isin(a) * 6 / 1024,
                     x + 6 + icos(a + 16) * 6 / 1024, y + 6 + isin(a + 16) * 6 / 1024, c);
        }
        gfx_line(x + 12, y + 6, x + 10, y + 3, c);
        gfx_line(x + 12, y + 6, x + 13, y + 3, c);
        break;
    case TOOL_SCALE:
        gfx_rect(x, y + 5, 7, 7, c);
        gfx_line(x + 4, y + 8, x + 12, y, c);
        gfx_line(x + 12, y, x + 8, y, c);
        gfx_line(x + 12, y, x + 12, y + 4, c);
        break;
    case TOOL_PAINT:
        gfx_fill_rect(x + 2, y, 8, 6, c);
        gfx_fill_rect(x + 5, y + 6, 2, 6, c);
        break;
    case TOOL_CAMERA:
        gfx_rect(x, y + 3, 10, 8, c);
        gfx_line(x + 10, y + 7, x + 13, y + 4, c);
        gfx_line(x + 10, y + 7, x + 13, y + 10, c);
        gfx_line(x + 13, y + 4, x + 13, y + 10, c);
        break;
    default:
        if (playing) {
            gfx_fill_rect(x + 1, y + 1, 10, 10, rgb(240, 80, 80));
        } else {
            for (int i = 0; i <= 6; i++) gfx_line(x + 2 + i, y + i, x + 2 + i, y + 12 - i, rgb(90, 220, 120));
        }
        break;
    }
}

static void draw_toolbar(void)
{
    const struct mouse_state *m = input_mouse();
    gfx_fill_rect(r_toolbar.x, r_toolbar.y, r_toolbar.w, r_toolbar.h, rgb(28, 30, 38));
    for (int i = 0; i <= PLAY_INDEX; i++) {
        struct rect b = tool_rect(i);
        int active = i < TOOL_COUNT ? (int)current_tool == i : playing;
        int hot = rect_contains(b, m->x, m->y);
        uint32_t bg = active ? (i == PLAY_INDEX ? rgb(110, 40, 40) : C_SELECT) : hot ? C_HOVER : C_HEADER;
        gfx_fill_rect(b.x, b.y, b.w, b.h, bg);
        gfx_rect(b.x, b.y, b.w, b.h, active ? C_ACCENT : C_BORDER);
        draw_tool_icon(i, b.x + 8, b.y + (b.h - 13) / 2, active ? C_ACCENT : C_TEXT);
        const char *label = i < TOOL_COUNT ? tool_names[i] : (playing ? "Stop" : "Play");
        gfx_text(b.x + 28, b.y + (b.h - 8) / 2, label, C_TEXT);
        if (i < TOOL_COUNT) {
            char key[2] = {(char)(tool_keys[i] - 32), 0};
            gfx_text(b.x + b.w - 12, b.y + (b.h - 8) / 2, key, C_DIM);
        }
    }
    struct rect sw = paint_swatch_rect();
    struct material effective;
    scene_material_resolve(scene, paint_material, &effective);
    render_material_ball(sw.x + sw.w / 2, sw.y + sw.h / 2, sw.h / 2, &effective);
    char label[40];
    k_format(label, sizeof(label), "Paint: %s", scene->materials[paint_material].name);
    gfx_text(sw.x + sw.w + 8, r_toolbar.y + (TOOLBAR_H - 8) / 2, label, C_DIM);
    gfx_hline(0, screen_w - 1, r_toolbar.y + r_toolbar.h - 1, C_BORDER);
}

static void draw_hierarchy(void)
{
    draw_panel(r_hier, "HIERARCHY");
    int y = r_hier.y + HEADER_H + 4;
    for (int i = 0; i < SCENE_MAX_OBJECTS && y + ROW_H < r_hier.y + r_hier.h; i++) {
        struct scene_object *o = &scene->objects[i];
        if (!o->used) continue;
        if (i == scene->selected) gfx_fill_rect(r_hier.x + 2, y, r_hier.w - 4, ROW_H, C_SELECT);
        gfx_text(r_hier.x + 8, y + 4, hierarchy_expanded[i] ? "-" : "+", C_TEXT);
        uint32_t swatch = o->kind != OBJECT_EMPTY ? scene_object_color(scene, o) : C_DIM;
        if (o->kind == OBJECT_LIGHT) {
            gfx_fill_rect(r_hier.x + 31, y + 5, 6, 6, swatch);
            gfx_rect(r_hier.x + 29, y + 3, 10, 10, swatch);
        } else {
            gfx_fill_rect(r_hier.x + 30, y + 4, 8, 8, swatch);
        }
        gfx_text(r_hier.x + 46, y + 4, o->name, C_TEXT);
        y += ROW_H;
        if (!hierarchy_expanded[i]) continue;
        if (y + ROW_H >= r_hier.y + r_hier.h) break;

        int selected_component = i == hierarchy_component_object ? hierarchy_component : HIERARCHY_ELEMENT;
        if (selected_component == HIERARCHY_TRANSFORM)
            gfx_fill_rect(r_hier.x + 24, y, r_hier.w - 26, ROW_H, C_SELECT);
        gfx_text(r_hier.x + 46, y + 4, "Transform", C_TEXT);
        y += ROW_H;

        if (o->kind == OBJECT_LIGHT) {
            if (y + ROW_H >= r_hier.y + r_hier.h) break;
            if (selected_component == HIERARCHY_LIGHT)
                gfx_fill_rect(r_hier.x + 24, y, r_hier.w - 26, ROW_H, C_SELECT);
            gfx_text(r_hier.x + 46, y + 4, "Light", C_TEXT);
            y += ROW_H;
        } else if (o->kind != OBJECT_EMPTY) {
            if (y + ROW_H >= r_hier.y + r_hier.h) break;
            if (selected_component == HIERARCHY_MESH)
                gfx_fill_rect(r_hier.x + 24, y, r_hier.w - 26, ROW_H, C_SELECT);
            gfx_text(r_hier.x + 46, y + 4, "Mesh", C_TEXT);
            y += ROW_H;
            if (y + ROW_H >= r_hier.y + r_hier.h) break;
            if (selected_component == HIERARCHY_MATERIAL)
                gfx_fill_rect(r_hier.x + 24, y, r_hier.w - 26, ROW_H, C_SELECT);
            gfx_text(r_hier.x + 46, y + 4, "Materials", C_TEXT);
            y += ROW_H;
        }
    }
}

static void draw_info(void)
{
    char line[64];
    draw_panel(r_info, "SCENE");
    int y = r_info.y + HEADER_H + 8;
    k_format(line, sizeof(line), "Objects   %d/%d", scene_count(scene), SCENE_MAX_OBJECTS);
    gfx_text(r_info.x + 10, y, line, C_TEXT);
    k_format(line, sizeof(line), "Camera    yaw %d pitch %d", scene->camera_yaw, scene->camera_pitch);
    gfx_text(r_info.x + 10, y + 14, line, C_DIM);
    k_format(line, sizeof(line), "Grid %s  Anim %s", scene->show_grid ? "on" : "off",
             scene->animate ? "on" : "off");
    gfx_text(r_info.x + 10, y + 28, line, C_DIM);
    k_format(line, sizeof(line), "Lights %d  Meshes %d", scene_count_kind(scene, OBJECT_LIGHT),
             scene_count_kind(scene, OBJECT_MESH));
    gfx_text(r_info.x + 10, y + 42, line, C_DIM);
    k_format(line, sizeof(line), "RAM free  %u MiB  (%s)", (unsigned int)(platform_free_memory() >> 20),
             platform_name());
    gfx_text(r_info.x + 10, y + 56, line, C_DIM);
}

static void draw_viewport(void)
{
    gfx_vgradient(r_view, rgb(44, 52, 72), rgb(16, 18, 24));
    render_scene(scene, r_view, wireframe_view);
    enum gizmo_mode gizmo = gizmo_mode_for_tool();
    if (gizmo != GIZMO_NONE && !playing) {
        const struct mouse_state *m = input_mouse();
        int hot = dragging == DRAG_OBJECT ? drag_handle : render_gizmo_pick(m->x, m->y);
        render_gizmo(scene, gizmo, hot);
    }

    gfx_fill_rect(r_view.x, r_view.y, r_view.w, HEADER_H, rgb(30, 33, 42));
    gfx_text(r_view.x + 8, r_view.y + 6,
             wireframe_view ? "VIEWPORT  Perspective | Wireframe" : "VIEWPORT  Perspective | Solid", C_TEXT);
    char mode[32];
    k_format(mode, sizeof(mode), "%s TOOL", tool_names[current_tool]);
    gfx_text(r_view.x + r_view.w - gfx_text_width(mode) - 10, r_view.y + 6, mode, C_ACCENT);
    gfx_text(r_view.x + 8, r_view.y + r_view.h - 14, tool_hints[current_tool], C_DIM);
    if (playing) {
        const char *label = "PLAYING";
        gfx_text_scaled(r_view.x + (r_view.w - gfx_text_width(label) * 2) / 2, r_view.y + HEADER_H + 8,
                        label, rgb(240, 90, 90), 2);
        for (int i = 0; i < 3; i++) {
            gfx_rect(r_view.x + i, r_view.y + i, r_view.w - 2 * i, r_view.h - 2 * i, rgb(220, 60, 60));
        }
    } else {
        gfx_rect(r_view.x, r_view.y, r_view.w, r_view.h, C_BORDER);
    }
}

static void draw_bar(int x, int y, int w, int value, uint32_t color)
{
    gfx_fill_rect(x, y, w, 4, rgb(40, 44, 54));
    gfx_fill_rect(x, y, w * value / 100, 4, color);
}

static void draw_material_properties(void)
{
    const struct mouse_state *mouse = input_mouse();
    const struct material *m = &scene->materials[paint_material];
    int parent = scene->material_parent[paint_material] - 1;
    draw_panel(r_props, "MATERIAL EDITOR");
    gfx_text(r_props.x + 10, r_props.y + HEADER_H + 10, parent < 0 ? "Base material" : "Material preset", C_ACCENT);
    gfx_text(r_props.x + 10, prop_row_y(0) + 5, "Name", C_DIM);
    gfx_fill_rect(prop_value_rect(0).x, prop_row_y(0), 110, 17, rgb(22, 24, 30));
    if (focus == FOCUS_MATERIAL_NAME) {
        struct rect r = prop_value_rect(0);
        gfx_rect(r.x, r.y, r.w, r.h, C_ACCENT);
    }
    struct rect name_clip = prop_value_rect(0);
    gfx_set_clip(name_clip);
    gfx_text(name_clip.x + 6, name_clip.y + 5,
             focus == FOCUS_MATERIAL_NAME ? material_input : m->name, C_TEXT);
    gfx_reset_clip();
    gfx_text(r_props.x + 10, prop_row_y(1) + 5, "Base", C_DIM);
    gfx_text(prop_value_rect(1).x + 6, prop_row_y(1) + 5,
             parent < 0 ? "(none)" : scene->materials[parent].name, C_TEXT);
    gfx_text(r_props.x + 10, prop_row_y(2) + 5, "Color", C_DIM);
    struct material effective;
    scene_material_resolve(scene, paint_material, &effective);
    gfx_fill_rect(prop_value_rect(2).x + 4, prop_row_y(2) + 3, 50, 11, effective.base_color);
    if (parent >= 0) {
        struct rect b = material_override_rect(2);
        draw_button(b, scene->material_overrides[paint_material] & MATERIAL_OVERRIDE_COLOR ? "O" : "I",
                    rect_contains(b, mouse->x, mouse->y));
    }
    static const char *const labels[] = {"Red", "Green", "Blue", "Roughness", "Metallic"};
    for (int field = M_RED; field <= M_METALLIC; field++) {
        int row = field + 3;
        int y = prop_row_y(row);
        struct rect value = prop_value_rect(row), minus = prop_minus(row), plus = prop_plus(row);
        gfx_text(r_props.x + 10, y + 5, labels[field], C_DIM);
        gfx_fill_rect(value.x, y, value.w, value.h, rgb(22, 24, 30));
        if (focus == FOCUS_MATERIAL_VALUE && material_field == field)
            gfx_rect(value.x, value.y, value.w, value.h, C_ACCENT);
        char text[16];
        if (focus == FOCUS_MATERIAL_VALUE && material_field == field)
            k_strcpy(text, material_input, sizeof(text));
        else k_format(text, sizeof(text), "%d", material_field_value(field));
        gfx_text(value.x + 6, y + 5, text, C_TEXT);
        draw_button(minus, "-", rect_contains(minus, mouse->x, mouse->y));
        draw_button(plus, "+", rect_contains(plus, mouse->x, mouse->y));
        if (parent >= 0 && field >= M_ROUGHNESS) {
            struct rect b = material_override_rect(row);
            draw_button(b, scene->material_overrides[paint_material] & material_field_mask(field) ? "O" : "I",
                        rect_contains(b, mouse->x, mouse->y));
        }
    }
    if (parent >= 0) gfx_text(r_props.x + 10, prop_row_y(8) + 8, "I = inherit, O = override", C_DIM);
    gfx_text(r_props.x + 10, prop_row_y(9) + 8, "Click value to type; Enter applies.", C_DIM);
}

static void draw_properties(void)
{
    char value[40];
    if (material_editing) {
        draw_material_properties();
        return;
    }
    draw_panel(r_props, "PROPERTIES");
    struct scene_object *o = scene_selected(scene);
    if (o == 0) {
        gfx_text(r_props.x + 10, r_props.y + HEADER_H + 10, "No selection", C_DIM);
        return;
    }
    gfx_text(r_props.x + 10, r_props.y + HEADER_H + 10, o->name, C_ACCENT);
    const char *kind = scene_kind_name(o);
    if (o->kind == OBJECT_MESH && mesh_get(o->mesh) != 0) kind = mesh_get(o->mesh)->name;
    gfx_text(r_props.x + r_props.w - 10 - gfx_text_width(kind), r_props.y + HEADER_H + 10, kind, C_DIM);

    const struct mouse_state *m = input_mouse();
    enum prop_id rows[PROP_MAX_ROWS];
    int n = prop_rows(o, rows);
    struct material effective;
    scene_material_resolve(scene, o->material, &effective);
    const struct material *mat = &effective;
    for (int row = 0; row < n; row++) {
        enum prop_id id = rows[row];
        struct rect minus = prop_minus(row);
        struct rect plus = prop_plus(row);
        if (minus.y + minus.h > r_props.y + r_props.h) break;
        int vx = r_props.x + 120;
        struct rect field = prop_value_rect(row);
        int editing = focus == FOCUS_PROP && id == prop_drag_id;
        int scrubbing = dragging == DRAG_PROP && id == prop_drag_id;
        gfx_text(r_props.x + 10, minus.y + 5, prop_labels[id], C_DIM);
        gfx_fill_rect(vx, minus.y, 110, 17, editing ? rgb(14, 16, 22) : rgb(22, 24, 30));
        if (editing || scrubbing) {
            gfx_rect(field.x, field.y, field.w, field.h, C_ACCENT);
        } else if (prop_is_numeric(id) && rect_contains(field, m->x, m->y)) {
            gfx_rect(field.x, field.y, field.w, field.h, C_BORDER);
            gfx_text(field.x + field.w - 22, field.y + 5, "<>", C_DIM);
        }
        value[0] = 0;
        switch (id) {
        case P_POS_X: k_format(value, sizeof(value), "%d", o->x); break;
        case P_POS_Y: k_format(value, sizeof(value), "%d", o->y); break;
        case P_POS_Z: k_format(value, sizeof(value), "%d", o->z); break;
        case P_SCALE: k_format(value, sizeof(value), "%d", o->scale); break;
        case P_STRETCH:
            k_format(value, sizeof(value), "%d %d %d %%", o->stretch[0], o->stretch[1], o->stretch[2]);
            break;
        case P_ROT_X: k_format(value, sizeof(value), "%d deg", deg_from_units(o->pitch)); break;
        case P_ROT_Y: k_format(value, sizeof(value), "%d deg", deg_from_units(o->angle)); break;
        case P_ROT_Z: k_format(value, sizeof(value), "%d deg", deg_from_units(o->roll)); break;
        case P_SPIN: k_format(value, sizeof(value), "%d", o->spin); break;
        case P_MATERIAL:
            render_material_ball(vx + 9, minus.y + 8, 7, mat);
            gfx_text(vx + 22, minus.y + 5, mat->name, C_TEXT);
            break;
        case P_ROUGHNESS:
            k_format(value, sizeof(value), "%d", mat->roughness);
            draw_bar(vx + 40, minus.y + 7, 64, mat->roughness, rgb(150, 160, 180));
            break;
        case P_METALLIC:
            k_format(value, sizeof(value), "%d", mat->metallic);
            draw_bar(vx + 40, minus.y + 7, 64, mat->metallic, rgb(230, 190, 90));
            break;
        case P_INTENSITY: k_format(value, sizeof(value), "%d", o->intensity); break;
        case P_SPOTLIGHT: k_strcpy(value, o->spotlight ? "Spot" : "Point", sizeof(value)); break;
        case P_CONE: k_format(value, sizeof(value), "%d deg", o->cone); break;
        case P_SHADOWS: k_strcpy(value, o->cast_shadows ? "On" : "Off", sizeof(value)); break;
        case P_LIGHT_RED: case P_LIGHT_GREEN: case P_LIGHT_BLUE: case P_LIGHT_ALPHA:
            k_format(value, sizeof(value), "%d", get_prop_value(o, id));
            break;
        case P_LIGHT_COLOR:
            gfx_fill_rect(vx + 4, minus.y + 3, 50, 11, o->light_color);
            gfx_rect(vx + 4, minus.y + 3, 50, 11, C_BORDER);
            break;
        default: break;
        }
        if (editing) {
            prop_edit[prop_edit_len] = '\0';
            if (prop_edit_fresh && prop_edit_len > 0) {
                gfx_fill_rect(vx + 4, minus.y + 3, gfx_text_width(prop_edit) + 4, 12, C_SELECT);
            }
            int cx = gfx_text(vx + 6, minus.y + 5, prop_edit, C_TEXT);
            if ((scene->frame / 20) % 2 == 0) gfx_fill_rect(cx + 1, minus.y + 4, 2, 10, C_ACCENT);
        } else if (value[0]) {
            gfx_text(vx + 6, minus.y + 5, value, C_TEXT);
        }
        if (prop_has_buttons(id)) {
            draw_button(minus, "-", rect_contains(minus, m->x, m->y));
            draw_button(plus, "+", rect_contains(plus, m->x, m->y));
        }
    }
    int note_y = prop_row_y(n) + 6;
    if (is_surface(o) && note_y + 8 < r_props.y + r_props.h) {
        gfx_text(r_props.x + 10, note_y, "Roughness/metallic edit the shared material.", C_DIM);
    } else if (o->kind == OBJECT_LIGHT && note_y + 8 < r_props.y + r_props.h) {
        gfx_text(r_props.x + 10, note_y, o->spotlight ? "X tilt (0=down); Y heading." :
                                                     "Point lights shine in all directions.", C_DIM);
    }
    note_y += 14;
    if (note_y + 8 < r_props.y + r_props.h) {
        gfx_text(r_props.x + 10, note_y, "Drag a value to scrub, click it to type.", C_DIM);
    }
}

static void draw_ai(void)
{
    draw_panel(r_ai, "AI ASSISTANT");
    const char *ai_status = platform_ai_status();
    gfx_text(r_ai.x + r_ai.w - gfx_text_width(ai_status) - 10, r_ai.y + 6, ai_status, C_DIM);

    int top = r_ai.y + HEADER_H + 6;
    int bottom = r_ai_input.y - 6;
    int capacity = (bottom - top) / 11;
    int first = chat_count > capacity ? chat_count - capacity : 0;
    gfx_set_clip((struct rect){r_ai.x + 1, top, r_ai.w - 2, bottom - top});
    for (int i = first; i < chat_count; i++) {
        gfx_text(r_ai.x + 8, top + (i - first) * 11, chat[i], chat_color[i]);
    }
    gfx_reset_clip();

    uint32_t box = focus == FOCUS_AI ? C_ACCENT : C_BORDER;
    gfx_fill_rect(r_ai_input.x, r_ai_input.y, r_ai_input.w, r_ai_input.h, rgb(18, 20, 26));
    gfx_rect(r_ai_input.x, r_ai_input.y, r_ai_input.w, r_ai_input.h, box);

    int cols = (r_ai_input.w - 16) / GFX_FONT_W;
    const char *shown = ai_input;
    if (ai_input_len > cols - 1) shown = ai_input + (ai_input_len - (cols - 1));
    int x = r_ai_input.x + 6;
    if (ai_input_len == 0 && focus != FOCUS_AI) {
        gfx_text(x, r_ai_input.y + 6, "Ask the assistant...", C_DIM);
    } else {
        x = gfx_text(x, r_ai_input.y + 6, shown, C_TEXT);
        if (focus == FOCUS_AI && (scene->frame / 20) % 2 == 0) {
            gfx_fill_rect(x + 1, r_ai_input.y + 5, 2, 10, C_ACCENT);
        }
    }
}

static void draw_tile_frame(struct rect r, const char *label, int hot, int active)
{
    gfx_fill_rect(r.x, r.y, r.w, r.h, hot ? C_HOVER : C_HEADER);
    gfx_rect(r.x, r.y, r.w, r.h, active ? C_ACCENT : C_BORDER);
    gfx_text(r.x + (r.w - gfx_text_width(label)) / 2, r.y + r.h - 16, label, C_TEXT);
}

static void draw_light_icon(int cx, int cy, uint32_t c)
{
    for (int i = 0; i < 8; i++) {
        int dx = icos(i * 32), dy = isin(i * 32);
        gfx_line(cx + dx * 14 / 1024, cy + dy * 14 / 1024, cx + dx * 22 / 1024, cy + dy * 22 / 1024, c);
    }
    gfx_fill_rect(cx - 8, cy - 8, 17, 17, c);
}

static void draw_asset_tiles(const struct mouse_state *m)
{
    for (int i = 0; i < asset_tile_count(); i++) {
        struct rect t = tile_rect(i);
        int hot = rect_contains(t, m->x, m->y);
        const struct mesh *mesh = i >= ASSET_FIXED_TILES ? mesh_get(i - ASSET_FIXED_TILES) : 0;
        const char *label = i == 0 ? "Cube" : i == 1 ? "Sphere" : i == 2 ? "Empty" : i == 3 ? "Light"
                                                                                       : mesh->name;
        draw_tile_frame(t, label, hot, 0);
        struct rect preview = {t.x + 4, t.y + 4, t.w - 8, t.h - 24};
        if (i == 2) {
            int cx = preview.x + preview.w / 2, cy = preview.y + preview.h / 2;
            gfx_line(cx - 22, cy, cx + 22, cy, rgb(230, 80, 80));
            gfx_line(cx, cy - 22, cx, cy + 22, rgb(90, 220, 110));
            gfx_line(cx - 14, cy + 14, cx + 14, cy - 14, rgb(90, 140, 255));
        } else if (i == 3) {
            draw_light_icon(preview.x + preview.w / 2, preview.y + preview.h / 2, rgb(255, 226, 120));
        } else {
            enum object_kind kind = i == 0 ? OBJECT_CUBE : i == 1 ? OBJECT_SPHERE : OBJECT_MESH;
            int yaw = hot ? (int)(scene->frame * 2) : 32;
            render_object_preview(kind, i - ASSET_FIXED_TILES, &scene->materials[i % 10], preview, yaw);
        }
    }
    int hint_x = tile_rect(asset_tile_count()).x + 4;
    if (hint_x + 200 < r_tabs.x + r_tabs.w) {
        gfx_text(hint_x, r_tabs.y + 60, "Click a tile to add it.", C_DIM);
        gfx_text(hint_x, r_tabs.y + 74, "Meshes load from /assets/*.obj", C_DIM);
    }
}

static void draw_material_tiles(const struct mouse_state *m)
{
    struct scene_object *sel = scene_selected(scene);
    int end = material_offset + material_page_size();
    if (end > scene_material_count(scene)) end = scene_material_count(scene);
    for (int i = material_offset; i < end; i++) {
        struct rect t = mat_tile_rect(i);
        if (t.x + t.w > r_tabs.x + r_tabs.w) break;
        int in_use = sel != 0 && is_surface(sel) && sel->material == i;
        draw_tile_frame(t, scene->materials[i].name, rect_contains(t, m->x, m->y), i == paint_material);
        if (in_use) gfx_rect(t.x + 1, t.y + 1, t.w - 2, t.h - 2, rgb(255, 210, 80));
        struct material effective;
        scene_material_resolve(scene, i, &effective);
        render_material_ball(t.x + t.w / 2, t.y + 40, 28, &effective);
    }
    static const char *const labels[] = {"New", "Preset", "Edit/Done", "< Prev", "Next >", "Duplicate"};
    for (int i = 0; i < 6; i++) {
        struct rect b = material_button(i);
        draw_button(b, labels[i], rect_contains(b, m->x, m->y));
    }
}

static void draw_tabs(void)
{
    const struct mouse_state *m = input_mouse();
    gfx_fill_rect(r_tabs.x, r_tabs.y, r_tabs.w, r_tabs.h, C_PANEL);
    gfx_fill_rect(r_tabs.x, r_tabs.y, r_tabs.w, 26, C_HEADER);
    for (int i = 0; i < TAB_COUNT; i++) {
        struct rect t = tab_rect(i);
        if (i == active_tab) {
            gfx_fill_rect(t.x, t.y, t.w, t.h + 3, C_PANEL);
            gfx_fill_rect(t.x, t.y, t.w, 2, C_ACCENT);
        } else if (rect_contains(t, m->x, m->y)) {
            gfx_fill_rect(t.x, t.y, t.w, t.h, C_HOVER);
        }
        gfx_text(t.x + (t.w - gfx_text_width(tab_names[i])) / 2, t.y + 7, tab_names[i],
                 i == active_tab ? C_TEXT : C_DIM);
    }

    if (active_tab == 0) {
        draw_asset_tiles(m);
    } else if (active_tab == 1) {
        draw_material_tiles(m);
    } else {
        static const char *placeholder[] = {
            "", "",
            "Shader graph editor - coming soon (renderer uses Blinn-Phong with roughness/metallic).",
            "Audio mixer - coming soon (requires HDA/AC97 driver).",
            "Script console - coming soon (planned: embedded scripting for scene logic).",
        };
        gfx_text(r_tabs.x + 16, r_tabs.y + 50, placeholder[active_tab], C_DIM);
    }
    gfx_rect(r_tabs.x, r_tabs.y, r_tabs.w, r_tabs.h, C_BORDER);
}

static void draw_status(void)
{
    char right[64];
    const struct mouse_state *m = input_mouse();
    gfx_fill_rect(r_status.x, r_status.y, r_status.w, r_status.h, rgb(18, 19, 24));
    gfx_text(r_status.x + 8, r_status.y + 6, status, C_DIM);
    k_format(right, sizeof(right), "%dx%d  cursor %d,%d  frame %u", screen_w, screen_h, m->x, m->y,
             scene->frame);
    gfx_text(r_status.x + r_status.w - gfx_text_width(right) - 8, r_status.y + 6, right, C_DIM);
}

static void draw_cursor(void)
{
    static const char *arrow[] = {
        "X...........", "XX..........", "X0X.........", "X00X........",
        "X000X.......", "X0000X......", "X00000X.....", "X000000X....",
        "X0000000X...", "X00000000X..", "X00000XXXXX.", "X00X00X.....",
        "X0X.X00X....", "XX..X00X....", "X....X00X...", ".....XXX....",
    };
    const struct mouse_state *m = input_mouse();
    for (int row = 0; row < 16; row++) {
        for (int col = 0; col < 12; col++) {
            char c = arrow[row][col];
            if (c == 'X') gfx_pixel(m->x + col, m->y + row, rgb(0, 0, 0));
            if (c == '0') gfx_pixel(m->x + col, m->y + row, rgb(255, 255, 255));
        }
    }
}

void ui_draw(void)
{
    gfx_clear(C_BG);
    draw_viewport();
    draw_hierarchy();
    draw_info();
    draw_properties();
    draw_ai();
    draw_tabs();
    draw_status();
    draw_toolbar();
    draw_menu_bar();
    draw_dropdown();
    if (!platform_native_cursor()) draw_cursor();
}
