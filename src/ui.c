#include "ui.h"
#include "gfx.h"
#include "input.h"
#include "mm.h"
#include "power.h"
#include "render3d.h"
#include "trig.h"
#include "serial.h"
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
};

struct menu_item {
    const char *label;
    enum action action;
};

struct menu {
    const char *title;
    struct menu_item items[5];
    int item_count;
};

static const struct menu menus[] = {
    {"FILE", {{"New Scene", ACT_NEW_SCENE}, {"Restart", ACT_REBOOT}, {"Shut Down", ACT_SHUTDOWN},
              {"About", ACT_ABOUT}}, 4},
    {"EDIT", {{"Duplicate", ACT_DUPLICATE}, {"Delete", ACT_DELETE}, {"Deselect", ACT_DESELECT}}, 3},
    {"CREATE", {{"Cube", ACT_ADD_CUBE}, {"Sphere", ACT_ADD_SPHERE}, {"Empty", ACT_ADD_EMPTY}}, 3},
    {"AI", {{"Ask Assistant", ACT_AI_FOCUS}, {"Clear Chat", ACT_AI_CLEAR}, {"Commands", ACT_AI_HELP}}, 3},
    {"BUILD", {{"Build Scene", ACT_BUILD}}, 1},
    {"SETTINGS", {{"Toggle Grid", ACT_TOGGLE_GRID}, {"Toggle Animation", ACT_TOGGLE_ANIM},
                  {"Reset Camera", ACT_RESET_CAMERA}}, 3},
    {"HELP", {{"Controls", ACT_HELP_KEYS}, {"About", ACT_ABOUT}}, 2},
};
#define MENU_COUNT ((int)(sizeof(menus) / sizeof(menus[0])))

static const char *tab_names[] = {"ASSETS", "MATERIALS", "SHADERS", "AUDIO", "SCRIPTS"};
#define TAB_COUNT 5

struct named_color {
    const char *name;
    uint32_t value;
};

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
};

static struct scene *scene;
static int screen_w;
static int screen_h;

static struct rect r_menu, r_hier, r_info, r_view, r_props, r_ai, r_tabs, r_status;
static struct rect r_ai_input;

static int open_menu = -1;
static int active_tab;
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
    "Move: drag an object across the ground plane (camera-relative)",
    "Rotate: drag an object left/right to turn it",
    "Scale: drag an object up/down to resize it",
    "Paint: click an object to apply the paint color (pick colors in MATERIALS)",
    "Camera: drag to orbit, +/- or arrows to zoom and orbit",
};

enum drag_mode {
    DRAG_NONE,
    DRAG_ORBIT,
    DRAG_OBJECT,
};

static enum tool current_tool;
static enum drag_mode dragging;
static int drag_start_mouse_x;
static int drag_start_mouse_y;
static struct scene_object drag_start;
static uint32_t paint_color = 0xe04848;

static int playing;
static struct scene play_snapshot;

static struct rect r_toolbar;
static int last_mouse_x;
static int last_mouse_y;

static char chat[CHAT_LINES][CHAT_COLS];
static uint32_t chat_color[CHAT_LINES];
static int chat_count;
static char ai_input[INPUT_LEN];
static int ai_input_len;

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

    char full[512];
    k_format(full, sizeof(full), "%s%s", prefix, text);
    const char *p = full;
    while (*p != '\0') {
        int len = (int)k_strlen(p);
        int take = len;
        if (len > cols) {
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
        while (*p == ' ') p++;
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
    int right_top_h = body_h * 2 / 5;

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

void ui_init(struct scene *s)
{
    scene = s;
    screen_w = gfx_width();
    screen_h = gfx_height();
    layout();
    set_status("Ready");
    ai_reply("Fortress Studio assistant online (local, offline mode).");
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
    if (pending_power == POWER_REBOOT) power_reboot();

    power_shutdown();
    const char *msg = "It is now safe to turn off your computer.";
    gfx_clear(rgb(0, 0, 0));
    gfx_text_scaled((screen_w - gfx_text_width(msg) * 2) / 2, screen_h / 2 - 8, msg,
                    rgb(255, 170, 40), 2);
    gfx_present();
    for (;;) __asm__ volatile("cli; hlt");
}

/* ---------- AI command help ---------- */

struct ai_help {
    const char *name;
    const char *usage;
    const char *text;
    const char *example;
};

static const struct ai_help ai_help_table[] = {
    {"create", "create cube|sphere|empty",
     "Adds a new object and selects it. Also: add, make, new, spawn.",
     "create a sphere"},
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
    {"spin", "spin [name] <-16..16>", "Sets rotation speed around Y. 0 stops it. Also: rotate.",
     "spin 4"},
    {"color", "color [name] <color>",
     "Colors: blue orange green red yellow purple white gray cyan pink. Also: colour, paint.",
     "color cube_1 red"},
    {"rename", "rename <new name>", "Renames the selected object.", "rename Hero"},
    {"list", "list", "Lists all objects in the scene.", "list"},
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
    char line[160];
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

static void run_action(enum action a)
{
    struct scene_object *o = scene_selected(scene);
    klog("UI action %d", (int)a);
    switch (a) {
    case ACT_NONE:
        break;
    case ACT_NEW_SCENE:
        scene_reset(scene);
        set_status("New scene created");
        break;
    case ACT_ABOUT:
        ai_reply("Fortress Studio 0.1 - a graphics OS on Limine with a software 3D engine.");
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
        set_status(scene_add(scene, OBJECT_CUBE, palette[scene_count(scene) % PALETTE_COUNT].value) >= 0
                       ? "Cube created" : "Scene is full");
        break;
    case ACT_ADD_SPHERE:
        set_status(scene_add(scene, OBJECT_SPHERE, palette[scene_count(scene) % PALETTE_COUNT].value) >= 0
                       ? "Sphere created" : "Scene is full");
        break;
    case ACT_SHUTDOWN:
        request_power(POWER_SHUTDOWN);
        break;
    case ACT_REBOOT:
        request_power(POWER_REBOOT);
        break;
    case ACT_ADD_EMPTY:
        set_status(scene_add(scene, OBJECT_EMPTY, 0) >= 0 ? "Empty created" : "Scene is full");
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
                 "Delete removes, Esc closes menus, Tab focuses the AI box.");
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

static void ai_execute(const char *raw)
{
    static const char *const v_help[] = {"help", "?", "commands", 0};
    static const char *const v_create[] = {"create", "add", "make", "new", "spawn", 0};
    static const char *const v_delete[] = {"delete", "remove", "del", 0};
    static const char *const v_dup[] = {"duplicate", "copy", "clone", 0};
    static const char *const v_select[] = {"select", "pick", "choose", 0};
    static const char *const v_move[] = {"move", "translate", "put", "place", 0};
    static const char *const v_scale[] = {"scale", "size", "resize", 0};
    static const char *const v_spin[] = {"spin", "rotate", 0};
    static const char *const v_color[] = {"color", "colour", "paint", 0};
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
        if (k_streq(kind, "cube") || k_streq(kind, "box")) run_action(ACT_ADD_CUBE);
        else if (k_streq(kind, "sphere") || k_streq(kind, "ball")) run_action(ACT_ADD_SPHERE);
        else if (k_streq(kind, "empty")) run_action(ACT_ADD_EMPTY);
        else {
            ai_reply("I can create: cube, sphere, empty.");
            return;
        }
        struct scene_object *created = scene_selected(scene);
        k_format(msg, sizeof(msg), "Created %s.", created ? created->name : "nothing");
        ai_reply(msg);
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
                k_streq(verb, "rename");
    if (!known) {
        ai_reply("I don't understand that yet. Type 'help' for commands.");
        return;
    }

    if (!k_streq(verb, "rename")) take_object_name(&t, &pos);
    struct scene_object *o = scene_selected(scene);
    if (o == 0) {
        ai_reply("Select an object first (or name one), e.g. 'select cube_1'.");
        return;
    }

    if (word_is(verb, v_delete)) {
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
    } else if (word_is(verb, v_color)) {
        int found = 0;
        for (int i = 0; pos < t.count && i < PALETTE_COUNT; i++) {
            if (k_streq(t.word[pos], palette[i].name) ||
                (k_streq(t.word[pos], "grey") && k_streq(palette[i].name, "gray"))) {
                o->color = palette[i].value;
                found = 1;
            }
        }
        ai_reply(found ? "Color updated." : "Colors: blue orange green red yellow purple white gray cyan pink");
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
        int tw = gfx_text_width(menus[index].items[i].label);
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
    (void)x;
    int row = (y - r_hier.y - HEADER_H - 4) / ROW_H;
    int visible = 0;
    for (int i = 0; i < SCENE_MAX_OBJECTS; i++) {
        if (!scene->objects[i].used) continue;
        if (visible == row) {
            scene->selected = i;
            return;
        }
        visible++;
    }
}

/* Property rows: position x/y/z, scale, spin, color. */
#define PROP_ROWS 7
static struct rect prop_minus(int row)
{
    return (struct rect){r_props.x + r_props.w - 74, r_props.y + HEADER_H + 34 + row * 22, 22, 18};
}

static struct rect prop_plus(int row)
{
    return (struct rect){r_props.x + r_props.w - 44, r_props.y + HEADER_H + 34 + row * 22, 22, 18};
}

static void adjust_property(struct scene_object *o, int row, int dir)
{
    switch (row) {
    case 0: o->x += dir * 20; break;
    case 1: o->y += dir * 20; break;
    case 2: o->z += dir * 20; break;
    case 3:
        o->scale += dir * 10;
        if (o->scale < 10) o->scale = 10;
        if (o->scale > 300) o->scale = 300;
        break;
    case 4: o->angle = (o->angle + dir * 8) & 255; break;
    case 5:
        o->spin += dir;
        if (o->spin < -16) o->spin = -16;
        if (o->spin > 16) o->spin = 16;
        break;
    case 6: {
        int idx = 0;
        for (int i = 0; i < PALETTE_COUNT; i++) {
            if (palette[i].value == o->color) idx = i;
        }
        o->color = palette[(idx + dir + PALETTE_COUNT) % PALETTE_COUNT].value;
        break;
    }
    default:
        break;
    }
}

static void handle_props_click(int x, int y)
{
    struct scene_object *o = scene_selected(scene);
    if (o == 0) return;
    for (int row = 0; row < PROP_ROWS; row++) {
        if (rect_contains(prop_minus(row), x, y)) {
            adjust_property(o, row, -1);
            klog("UI property row %d -", row);
        }
        if (rect_contains(prop_plus(row), x, y)) {
            adjust_property(o, row, 1);
            klog("UI property row %d +", row);
        }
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

static void handle_tabs_click(int x, int y)
{
    for (int i = 0; i < TAB_COUNT; i++) {
        if (rect_contains(tab_rect(i), x, y)) {
            active_tab = i;
            return;
        }
    }
    if (active_tab == 0) {
        if (rect_contains(tile_rect(0), x, y)) run_action(ACT_ADD_CUBE);
        if (rect_contains(tile_rect(1), x, y)) run_action(ACT_ADD_SPHERE);
        if (rect_contains(tile_rect(2), x, y)) run_action(ACT_ADD_EMPTY);
    } else if (active_tab == 1) {
        struct scene_object *o = scene_selected(scene);
        for (int i = 0; i < PALETTE_COUNT; i++) {
            if (!rect_contains(tile_rect(i), x, y)) continue;
            paint_color = palette[i].value;
            klog("UI paint color %s", palette[i].name);
            if (o != 0 && current_tool != TOOL_PAINT) {
                o->color = palette[i].value;
                set_status("Material applied");
            } else {
                set_status("Paint color set - click objects to paint");
            }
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
        int idx = 0;
        for (int i = 0; i < PALETTE_COUNT; i++) {
            if (palette[i].value == paint_color) idx = i;
        }
        paint_color = palette[(idx + 1) % PALETTE_COUNT].value;
        klog("UI paint color %s", palette[(idx + 1) % PALETTE_COUNT].name);
    }
}

static void begin_orbit(int x, int y)
{
    dragging = DRAG_ORBIT;
    last_mouse_x = x;
    last_mouse_y = y;
}

static void handle_viewport_press(int x, int y)
{
    if (current_tool == TOOL_CAMERA) {
        begin_orbit(x, y);
        return;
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
        o->color = paint_color;
        set_status("Painted");
    } else if (current_tool != TOOL_SELECT) {
        dragging = DRAG_OBJECT;
        drag_start_mouse_x = x;
        drag_start_mouse_y = y;
        drag_start = *o;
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

    if (current_tool == TOOL_MOVE) {
        /* Convert screen drag to world units on the ground plane at the camera's yaw. */
        int units_x = dx * scene->camera_distance / r_view.h;
        int units_y = dy * scene->camera_distance / r_view.h;
        int ys = isin(scene->camera_yaw);
        int yc = icos(scene->camera_yaw);
        o->x = drag_start.x + (units_x * yc - units_y * ys) / 1024;
        o->z = drag_start.z + (-units_x * ys - units_y * yc) / 1024;
    } else if (current_tool == TOOL_ROTATE) {
        o->angle = (drag_start.angle + dx) & 255;
    } else if (current_tool == TOOL_SCALE) {
        int scale = drag_start.scale - dy / 2;
        if (scale < 5) scale = 5;
        if (scale > 300) scale = 300;
        o->scale = scale;
        /* Keep meshes resting on the same base while scaling. */
        if (o->kind != OBJECT_EMPTY) o->y = drag_start.y + (scale - drag_start.scale);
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
    if (handle_menu_click(x, y)) return;

    focus = FOCUS_NONE;
    if (rect_contains(r_hier, x, y)) {
        handle_hierarchy_click(x, y);
    } else if (rect_contains(r_toolbar, x, y)) {
        handle_toolbar_click(x, y);
    } else if (rect_contains(r_view, x, y)) {
        handle_viewport_press(x, y);
    } else if (rect_contains(r_props, x, y)) {
        handle_props_click(x, y);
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
    case '+': case '=': if (scene->camera_distance > 250) scene->camera_distance -= 40; break;
    case '-': if (scene->camera_distance < 1600) scene->camera_distance += 40; break;
    case KEY_F1: run_action(ACT_HELP_KEYS); break;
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

    if (m->left_pressed) handle_click(m->x, m->y);
    if (!m->left) dragging = DRAG_NONE;
    if (dragging == DRAG_OBJECT) update_object_drag(m);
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
        gfx_text(item.x + 10, item.y + 6, menus[open_menu].items[i].label, C_TEXT);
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
    gfx_fill_rect(sw.x, sw.y, sw.w, sw.h, paint_color);
    gfx_rect(sw.x, sw.y, sw.w, sw.h, C_BORDER);
    gfx_text(sw.x + sw.w + 8, r_toolbar.y + (TOOLBAR_H - 8) / 2, "Paint color", C_DIM);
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
        gfx_fill_rect(r_hier.x + 10, y + 4, 8, 8, o->kind != OBJECT_EMPTY ? o->color : C_DIM);
        gfx_text(r_hier.x + 26, y + 4, o->name, C_TEXT);
        y += ROW_H;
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
    k_format(line, sizeof(line), "RAM free  %u MiB", (unsigned int)(mm_free_bytes() >> 20));
    gfx_text(r_info.x + 10, y + 42, line, C_DIM);
}

static void draw_viewport(void)
{
    gfx_vgradient(r_view, rgb(44, 52, 72), rgb(16, 18, 24));
    render_scene(scene, r_view);

    gfx_fill_rect(r_view.x, r_view.y, r_view.w, HEADER_H, rgb(30, 33, 42));
    gfx_text(r_view.x + 8, r_view.y + 6, "VIEWPORT  Perspective | Software Rasterizer", C_TEXT);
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

static void draw_properties(void)
{
    static const char *labels[PROP_ROWS] = {"Position X", "Position Y", "Position Z",
                                            "Scale", "Rotation", "Spin", "Color"};
    char value[32];
    draw_panel(r_props, "PROPERTIES");
    struct scene_object *o = scene_selected(scene);
    if (o == 0) {
        gfx_text(r_props.x + 10, r_props.y + HEADER_H + 10, "No selection", C_DIM);
        return;
    }
    gfx_text(r_props.x + 10, r_props.y + HEADER_H + 10, o->name, C_ACCENT);
    gfx_text(r_props.x + r_props.w - 70, r_props.y + HEADER_H + 10,
             o->kind == OBJECT_CUBE ? "Cube" : o->kind == OBJECT_SPHERE ? "Sphere" : "Empty", C_DIM);

    const struct mouse_state *m = input_mouse();
    for (int row = 0; row < PROP_ROWS; row++) {
        struct rect minus = prop_minus(row);
        struct rect plus = prop_plus(row);
        if (minus.y + minus.h > r_props.y + r_props.h) break;
        int v = 0;
        switch (row) {
        case 0: v = o->x; break;
        case 1: v = o->y; break;
        case 2: v = o->z; break;
        case 3: v = o->scale; break;
        case 4: v = o->angle * 360 / 256; break;
        case 5: v = o->spin; break;
        default: break;
        }
        gfx_text(r_props.x + 10, minus.y + 5, labels[row], C_DIM);
        if (row == 6) {
            gfx_fill_rect(r_props.x + 120, minus.y + 2, 60, 14, o->color);
            gfx_rect(r_props.x + 120, minus.y + 2, 60, 14, C_BORDER);
        } else {
            k_format(value, sizeof(value), "%d", v);
            gfx_fill_rect(r_props.x + 120, minus.y, 110, 18, rgb(22, 24, 30));
            gfx_text(r_props.x + 126, minus.y + 5, value, C_TEXT);
        }
        draw_button(minus, "-", rect_contains(minus, m->x, m->y));
        draw_button(plus, "+", rect_contains(plus, m->x, m->y));
    }
}

static void draw_ai(void)
{
    draw_panel(r_ai, "AI ASSISTANT");
    gfx_text(r_ai.x + r_ai.w - 74, r_ai.y + 6, "offline", C_DIM);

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

static void draw_tile(struct rect r, const char *label, uint32_t swatch, int hot)
{
    gfx_fill_rect(r.x, r.y, r.w, r.h, hot ? C_HOVER : C_HEADER);
    gfx_fill_rect(r.x + 10, r.y + 10, r.w - 20, r.h - 40, swatch);
    gfx_rect(r.x, r.y, r.w, r.h, C_BORDER);
    gfx_text(r.x + (r.w - gfx_text_width(label)) / 2, r.y + r.h - 20, label, C_TEXT);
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
        draw_tile(tile_rect(0), "Cube", rgb(70, 150, 255), rect_contains(tile_rect(0), m->x, m->y));
        draw_tile(tile_rect(1), "Sphere", rgb(240, 120, 60), rect_contains(tile_rect(1), m->x, m->y));
        draw_tile(tile_rect(2), "Empty", rgb(90, 96, 112), rect_contains(tile_rect(2), m->x, m->y));
        gfx_text(tile_rect(3).x + 10, tile_rect(3).y + 40, "Click a tile to add it to the scene.", C_DIM);
    } else if (active_tab == 1) {
        for (int i = 0; i < PALETTE_COUNT; i++) {
            struct rect t = tile_rect(i);
            if (t.x + t.w > r_tabs.x + r_tabs.w) break;
            draw_tile(t, palette[i].name, palette[i].value, rect_contains(t, m->x, m->y));
        }
    } else {
        static const char *placeholder[] = {
            "", "",
            "Shader graph editor - coming soon (software rasterizer uses flat Lambert shading).",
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
    draw_cursor();
}
