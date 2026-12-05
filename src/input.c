#include "input.h"
#include "util.h"

#define KEY_QUEUE_SIZE 64

static struct mouse_state mouse;
static int bounds_w;
static int bounds_h;
static int activity;

static uint8_t packet[3];
static int packet_index;

static int key_queue[KEY_QUEUE_SIZE];
static int key_head;
static int key_tail;
static int shift_down;
static int extended_prefix;

static const char scancode_lower[0x3a] = {
    0, 27, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', 8, 9,
    'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', 10, 0, 'a', 's',
    'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0, '\\', 'z', 'x', 'c', 'v',
    'b', 'n', 'm', ',', '.', '/', 0, '*', 0, ' ',
};

static const char scancode_upper[0x3a] = {
    0, 27, '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', 8, 9,
    'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', 10, 0, 'A', 'S',
    'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~', 0, '|', 'Z', 'X', 'C', 'V',
    'B', 'N', 'M', '<', '>', '?', 0, '*', 0, ' ',
};

static void push_key(int key)
{
    int next = (key_head + 1) % KEY_QUEUE_SIZE;
    if (next == key_tail) return;
    key_queue[key_head] = key;
    key_head = next;
}

static void wait_write(void)
{
    for (int i = 0; i < 100000 && (inb(0x64) & 2); i++) __asm__ volatile("pause");
}

static void flush_output(void)
{
    for (int i = 0; i < 64 && (inb(0x64) & 1); i++) (void)inb(0x60);
}

void input_init(int screen_w, int screen_h)
{
    bounds_w = screen_w;
    bounds_h = screen_h;
    mouse.x = screen_w / 2;
    mouse.y = screen_h / 2;

    wait_write(); outb(0x64, 0xa8);
    wait_write(); outb(0x64, 0x20);
    flush_output();
    wait_write(); outb(0x64, 0x60);
    wait_write(); outb(0x60, 0x47);
    wait_write(); outb(0x64, 0xd4);
    wait_write(); outb(0x60, 0xf4);
    for (int i = 0; i < 100000 && !(inb(0x64) & 1); i++) __asm__ volatile("pause");
    flush_output();
    packet_index = 0;
}

static void handle_scancode(uint8_t code)
{
    if (code == 0xfa || code == 0xfe || code == 0xee || code == 0xff) return;
    if (code == 0xe0) {
        extended_prefix = 1;
        return;
    }

    int released = (code & 0x80) != 0;
    uint8_t make = code & 0x7f;

    if (extended_prefix) {
        extended_prefix = 0;
        if (released) return;
        activity = 1;
        switch (make) {
        case 0x48: push_key(KEY_UP); break;
        case 0x50: push_key(KEY_DOWN); break;
        case 0x4b: push_key(KEY_LEFT); break;
        case 0x4d: push_key(KEY_RIGHT); break;
        case 0x53: push_key(KEY_DELETE); break;
        case 0x1c: push_key(KEY_ENTER); break;
        default: break;
        }
        return;
    }

    if (make == 0x2a || make == 0x36) {
        shift_down = !released;
        return;
    }
    if (released) return;

    activity = 1;
    if (make == 0x3b) {
        push_key(KEY_F1);
        return;
    }
    if (make < sizeof(scancode_lower)) {
        char c = shift_down ? scancode_upper[make] : scancode_lower[make];
        if (c != 0) push_key((unsigned char)c);
    }
}

static void handle_mouse_byte(uint8_t byte)
{
    if (packet_index == 0) {
        if ((byte & 0x08) == 0) return;
        packet[0] = byte;
        packet_index = 1;
        return;
    }
    packet[packet_index++] = byte;
    if (packet_index < 3) return;
    packet_index = 0;

    if ((packet[0] & 0xc0) != 0) return;

    int dx = (int)packet[1] - ((packet[0] & 0x10) ? 256 : 0);
    int dy = (int)packet[2] - ((packet[0] & 0x20) ? 256 : 0);
    if (dx > 32) dx = 32;
    if (dx < -32) dx = -32;
    if (dy > 32) dy = 32;
    if (dy < -32) dy = -32;

    int left = packet[0] & 1;
    int right = (packet[0] >> 1) & 1;
    if (dx != 0 || dy != 0 || left || right || mouse.left || mouse.right) activity = 1;

    if (left && !mouse.left) mouse.left_pressed = 1;
    if (!left && mouse.left) mouse.left_released = 1;
    mouse.left = left;
    mouse.right = right;

    /* Axis directions intentionally match the user's requested orientation. */
    int nx = mouse.x - dx;
    int ny = mouse.y + dy;
    if (nx < 0) nx = 0;
    if (nx >= bounds_w) nx = bounds_w - 1;
    if (ny < 0) ny = 0;
    if (ny >= bounds_h) ny = bounds_h - 1;
    mouse.dx += nx - mouse.x;
    mouse.dy += ny - mouse.y;
    mouse.x = nx;
    mouse.y = ny;
}

void input_poll(void)
{
    for (int i = 0; i < 32; i++) {
        uint8_t status = inb(0x64);
        if ((status & 1) == 0) break;
        uint8_t byte = inb(0x60);
        if (status & 0x20) {
            handle_mouse_byte(byte);
        } else {
            handle_scancode(byte);
        }
    }
}

void input_end_frame(void)
{
    mouse.dx = 0;
    mouse.dy = 0;
    mouse.left_pressed = 0;
    mouse.left_released = 0;
    activity = 0;
}

int input_next_key(void)
{
    if (key_tail == key_head) return KEY_NONE;
    int key = key_queue[key_tail];
    key_tail = (key_tail + 1) % KEY_QUEUE_SIZE;
    return key;
}

int input_activity(void)
{
    return activity;
}

const struct mouse_state *input_mouse(void)
{
    return &mouse;
}

/* Referenced by interrupt.asm; the kernel currently polls PS/2 instead. */
void keyboard_handler(void)
{
    handle_scancode(inb(0x60));
    outb(0x20, 0x20);
}

void mouse_handler(void)
{
    handle_mouse_byte(inb(0x60));
    outb(0xa0, 0x20);
    outb(0x20, 0x20);
}
