#include "input.h"
#include "serial.h"
#include "util.h"

#define KEY_QUEUE_SIZE 64

static struct mouse_state mouse;
static int bounds_w;
static int bounds_h;
static int activity;

static uint8_t packet[4];
static int packet_index;
static int packet_size = 3;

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

static int read_byte_timeout(uint8_t *out)
{
    for (int i = 0; i < 2000000; i++) {
        if (inb(0x64) & 1) {
            *out = inb(0x60);
            return 1;
        }
        __asm__ volatile("pause");
    }
    return 0;
}

/* Send a byte to the mouse (via 0xD4) and return its ACK, or 0 on timeout. */
static uint8_t mouse_command(uint8_t command)
{
    uint8_t ack = 0;
    wait_write(); outb(0x64, 0xd4);
    wait_write(); outb(0x60, command);
    if (!read_byte_timeout(&ack)) return 0;
    return ack;
}

void input_init(int screen_w, int screen_h)
{
    bounds_w = screen_w;
    bounds_h = screen_h;
    mouse.x = screen_w / 2;
    mouse.y = screen_h / 2;

    wait_write(); outb(0x64, 0xa8);
    wait_write(); outb(0x64, 0x20);
    for (int i = 0; i < 100000 && !(inb(0x64) & 1); i++) __asm__ volatile("pause");
    uint8_t old_config = (inb(0x64) & 1) ? inb(0x60) : 0xff;
    flush_output();
    wait_write(); outb(0x64, 0x60);
    wait_write(); outb(0x60, 0x47);

    /* Firmware may leave the mouse in 4-byte wheel mode; reset it and ask. */
    uint8_t reset_ack = mouse_command(0xff);
    uint8_t self_test = 0;
    uint8_t reset_id = 0;
    (void)read_byte_timeout(&self_test);
    (void)read_byte_timeout(&reset_id);
    flush_output();
    uint8_t defaults_ack = mouse_command(0xf6);
    uint8_t id_ack = mouse_command(0xf2);
    uint8_t id = 0;
    (void)read_byte_timeout(&id);
    packet_size = (id == 3 || id == 4) ? 4 : 3;
    uint8_t enable_ack = mouse_command(0xf4);
    flush_output();
    packet_index = 0;
    klog("INPUT ps2 config old=%x new=47", old_config);
    klog("INPUT mouse reset ack=%x self-test=%x id=%x defaults ack=%x",
         reset_ack, self_test, reset_id, defaults_ack);
    klog("INPUT mouse get-id ack=%x id=%x -> %d-byte packets, enable ack=%x (fa=ok)",
         id_ack, id, packet_size, enable_ack);
    klog("INPUT cursor=(%d,%d) bounds=%dx%d", mouse.x, mouse.y, bounds_w, bounds_h);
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
        klog("KEY scancode=e0 %x", make);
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
    klog("KEY scancode=%x shift=%d", make, shift_down);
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
        /* Bit 3 is always set and overflow bits are rarely set in a real header. */
        if ((byte & 0x08) == 0) {
            klog("MOUSE sync-drop byte=%x (bit3 clear, waiting for packet start)", byte);
            return;
        }
        packet[0] = byte;
        packet_index = 1;
        return;
    }
    packet[packet_index++] = byte;
    if (packet_index < packet_size) return;
    packet_index = 0;

    if ((packet[0] & 0xc0) != 0) {
        klog("MOUSE overflow-drop raw=%x %x %x", packet[0], packet[1], packet[2]);
        return;
    }

    int dx = (int)packet[1] - ((packet[0] & 0x10) ? 256 : 0);
    int dy = (int)packet[2] - ((packet[0] & 0x20) ? 256 : 0);
    int raw_dx = dx;
    int raw_dy = dy;
    if (dx > 32) dx = 32;
    if (dx < -32) dx = -32;
    if (dy > 32) dy = 32;
    if (dy < -32) dy = -32;

    int left = packet[0] & 1;
    int right = (packet[0] >> 1) & 1;
    int middle = (packet[0] >> 2) & 1;
    if (dx != 0 || dy != 0 || left || right || mouse.left || mouse.right) activity = 1;

    int old_left = mouse.left;
    int old_right = mouse.right;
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
    int move_x = nx - mouse.x;
    int move_y = ny - mouse.y;
    mouse.dx += move_x;
    mouse.dy += move_y;
    mouse.x = nx;
    mouse.y = ny;

    klog("MOUSE raw=%x %x %x dx=%d dy=%d -> screen move (%d,%d) pos=(%d,%d) btn=%c%c%c",
         packet[0], packet[1], packet[2], raw_dx, raw_dy, move_x, move_y, nx, ny,
         left ? 'L' : '-', middle ? 'M' : '-', right ? 'R' : '-');
    if (left != old_left) klog("CLICK left %s at (%d,%d)", left ? "DOWN" : "UP", nx, ny);
    if (right != old_right) klog("CLICK right %s at (%d,%d)", right ? "DOWN" : "UP", nx, ny);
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
