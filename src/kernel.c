#include <stdint.h>
#include <stddef.h>

#include "limine.h"

__attribute__((used, section(".limine_requests")))
static volatile uint64_t limine_base_revision[] = LIMINE_BASE_REVISION(0);
__attribute__((used, section(".limine_requests_start_marker")))
static volatile uint64_t limine_requests_start_marker[] = LIMINE_REQUESTS_START_MARKER;
__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID
};
__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memmap_request = {
    .id = LIMINE_MEMMAP_REQUEST_ID
};
__attribute__((used, section(".limine_requests")))
static volatile struct limine_hhdm_request hhdm_request = {
    .id = LIMINE_HHDM_REQUEST_ID
};
__attribute__((used, section(".limine_requests_end_marker")))
static volatile uint64_t limine_requests_end_marker[] = LIMINE_REQUESTS_END_MARKER;

static volatile struct limine_framebuffer *screen;
static uint32_t back_buffer[1600 * 900];
static uint32_t screen_width;
static uint32_t screen_height;

static uint32_t cursor_x;
static uint32_t cursor_y;
static uint8_t mouse_packet[3];
static uint8_t mouse_packet_index;
static int mouse_ready;
static int boot_requested;

struct pmm_region {
    uint64_t base;
    uint64_t end;
};

static struct pmm_region pmm_regions[32];
static uint64_t pmm_region_count;
static uint64_t pmm_current_region;
static uint64_t pmm_next_page;
static uint64_t hhdm_offset;

static uint64_t align_up(uint64_t value, uint64_t alignment)
{
    return (value + alignment - 1) & ~(alignment - 1);
}

static void pmm_init(void)
{
    hhdm_offset = hhdm_request.response != NULL
        ? hhdm_request.response->offset
        : 0;

    if (memmap_request.response == NULL) {
        return;
    }

    struct limine_memmap_response *response = memmap_request.response;
    for (uint64_t i = 0;
         i < response->entry_count && pmm_region_count < 32;
         i++) {
        struct limine_memmap_entry *entry = response->entries[i];
        if (entry->type != LIMINE_MEMMAP_USABLE) {
            continue;
        }

        uint64_t base = align_up(entry->base, 4096);
        uint64_t end = entry->base + entry->length;
        end &= ~(uint64_t)(4095);
        if (base >= end) {
            continue;
        }
        pmm_regions[pmm_region_count].base = base;
        pmm_regions[pmm_region_count].end = end;
        pmm_region_count++;
    }

    if (pmm_region_count > 0) {
        pmm_next_page = pmm_regions[0].base;
    }
}

static uintptr_t pmm_alloc_page(void)
{
    while (pmm_current_region < pmm_region_count) {
        struct pmm_region *region = &pmm_regions[pmm_current_region];
        if (pmm_next_page + 4096 <= region->end) {
            uintptr_t physical = (uintptr_t)pmm_next_page;
            pmm_next_page += 4096;
            return physical;
        }
        pmm_current_region++;
        if (pmm_current_region < pmm_region_count) {
            pmm_next_page = pmm_regions[pmm_current_region].base;
        }
    }
    return 0;
}

static void *pmm_phys_to_virt(uintptr_t physical)
{
    return (void *)(uintptr_t)(physical + hhdm_offset);
}

extern void outb(uint16_t port, uint8_t value);
extern uint8_t inb(uint16_t port);

static void debug_char(char c)
{
    outb(0xe9, (uint8_t)c);
}

static void debug_string(const char *text)
{
    while (*text != '\0') {
        debug_char(*text++);
    }
    debug_char('\n');
}

static uint32_t color(uint8_t r, uint8_t g, uint8_t b)
{
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}

static void clear(uint32_t c)
{
    uint64_t count = (uint64_t)screen_width * screen_height;
    if (count > sizeof(back_buffer) / sizeof(back_buffer[0])) {
        count = sizeof(back_buffer) / sizeof(back_buffer[0]);
    }
    for (uint64_t i = 0; i < count; i++) {
        back_buffer[i] = c;
    }
}

static void set_pixel(int x, int y, uint32_t c)
{
    if (x < 0 || y < 0 || (uint32_t)x >= screen_width || (uint32_t)y >= screen_height) {
        return;
    }
    back_buffer[(uint64_t)y * screen_width + x] = c;
}

static void line(int x0, int y0, int x1, int y1, uint32_t c)
{
    int dx = x1 - x0;
    int dy = y1 - y0;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    int sx = x0 < x1 ? 1 : -1;
    int sy = y0 < y1 ? 1 : -1;
    int err = dx - dy;

    for (;;) {
        set_pixel(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 < dx) { err += dx; y0 += sy; }
    }
}

static void draw_cube(int cx, int cy, int size, int yaw)
{
    int vertices[8][3] = {
        {-1,-1,-1}, {1,-1,-1}, {1,1,-1}, {-1,1,-1},
        {-1,-1,1},  {1,-1,1},  {1,1,1},  {-1,1,1}
    };
    int projected[8][2];

    int sin_table[] = {0, 38, 71, 92, 100, 92, 71, 38, 0,-38,-71,-92,-100,-92,-71,-38};
    int cos_table[] = {100,92,71,38,0,-38,-71,-92,-100,-92,-71,-38,0,38,71,92};
    int s = sin_table[yaw & 15];
    int c = cos_table[yaw & 15];

    for (int i = 0; i < 8; i++) {
        int x = vertices[i][0] * size;
        int y = vertices[i][1] * size;
        int z = vertices[i][2] * size + size * 4;
        int rx = (x * c - z * s) / 100;
        int rz = (x * s + z * c) / 100;
        projected[i][0] = cx + (rx * 3) / (rz / size + 7);
        projected[i][1] = cy + (y * 3) / (rz / size + 7);
    }

    static const int edges[12][2] = {
        {0,1},{1,2},{2,3},{3,0},
        {4,5},{5,6},{6,7},{7,4},
        {0,4},{1,5},{2,6},{3,7}
    };
    for (int i = 0; i < 12; i++) {
        line(projected[edges[i][0]][0], projected[edges[i][0]][1],
             projected[edges[i][1]][0], projected[edges[i][1]][1],
             i < 4 ? color(80, 180, 255) : color(180, 100, 255));
    }
}

static void draw_cursor(void)
{
    if (cursor_x >= screen_width) cursor_x = screen_width - 1;
    if (cursor_y >= screen_height) cursor_y = screen_height - 1;
    line((int)cursor_x - 8, (int)cursor_y, (int)cursor_x + 8, (int)cursor_y, color(255,255,255));
    line((int)cursor_x, (int)cursor_y - 8, (int)cursor_x, (int)cursor_y + 8, color(255,255,255));
}

static void present(void)
{
    uint32_t *dst = (uint32_t *)screen->address;
    if (screen_width == 0) return;
    for (uint64_t y = 0; y < screen_height; y++) {
        uint64_t offset = y * (screen->pitch / 4);
        for (uint64_t x = 0; x < screen_width; x++) {
            dst[offset + x] = back_buffer[y * screen_width + x];
        }
    }
}

void isr_keyboard(void);
void isr_mouse(void);
void idt_install(void);

static void wait_keyboard(void)
{
    for (int i = 0; i < 100000 && (inb(0x64) & 2); i++) {
        __asm__ volatile("pause");
    }
}

static void enable_mouse(void)
{
    wait_keyboard(); outb(0x64, 0xa8);
    wait_keyboard(); outb(0x64, 0x20);
    while (inb(0x64) & 1) (void)inb(0x60);
    wait_keyboard(); outb(0x64, 0x60);
    wait_keyboard(); outb(0x60, 0x47);
    wait_keyboard(); outb(0x64, 0xd4);
    wait_keyboard(); outb(0x60, 0xf4);
}

static void poll_ps2(void)
{
    uint8_t status = inb(0x64);
    if ((status & 1) == 0) {
        return;
    }

    uint8_t byte = inb(0x60);
    if ((status & 0x20) != 0) {
        mouse_packet[mouse_packet_index++] = byte;
        if (mouse_packet_index == 3) {
            mouse_packet_index = 0;
            int dx = (int)mouse_packet[1] - ((mouse_packet[0] & 0x10) ? 256 : 0);
            int dy = (int)mouse_packet[2] - ((mouse_packet[0] & 0x20) ? 256 : 0);
            if (dx != 0 || dy != 0 || (mouse_packet[0] & 0x07) != 0) {
                boot_requested = 1;
            }
            if ((int)cursor_x + dx >= 0) cursor_x += dx;
            if (cursor_x > screen_width) cursor_x = screen_width;
            if ((int)cursor_y - dy >= 0) cursor_y -= dy;
            if (cursor_y > screen_height) cursor_y = screen_height;
        }
    } else if (byte == 0x1c || byte == 0x9c) {
        boot_requested = 1;
    }
}

void keyboard_handler(void)
{
    uint8_t scancode = inb(0x60);
    if (scancode == 0x9c || scancode == 0x1c) boot_requested = 1;
    if (scancode == 0xe0) {}
    outb(0x20, 0x20);
}

void mouse_handler(void)
{
    uint8_t byte = inb(0x60);
    mouse_packet[mouse_packet_index++] = byte;
    if (mouse_packet_index == 3) {
        mouse_packet_index = 0;
        mouse_ready = 1;
        int dx = (int)mouse_packet[1] - ((mouse_packet[0] & 0x10) ? 256 : 0);
        int dy = (int)mouse_packet[2] - ((mouse_packet[0] & 0x20) ? 256 : 0);
        if (dx != 0 || dy != 0 || (mouse_packet[0] & 0x07) != 0) {
            boot_requested = 1;
        }
        if ((int)cursor_x + dx >= 0) cursor_x += dx;
        if (cursor_x > screen_width) cursor_x = screen_width;
        if ((int)cursor_y - dy >= 0) cursor_y -= dy;
        if (cursor_y > screen_height) cursor_y = screen_height;
    }
    outb(0xa0, 0x20);
    outb(0x20, 0x20);
}

void kmain(void)
{
    debug_string("KMAIN");
    if (framebuffer_request.response == NULL ||
        framebuffer_request.response->framebuffer_count < 1) {
        debug_string("NO FRAMEBUFFER");
        for (;;) __asm__ volatile("hlt");
    }
    debug_string("FRAMEBUFFER");

    screen = framebuffer_request.response->framebuffers[0];
    screen_width = screen->width;
    screen_height = screen->height;
    pmm_init();
    uintptr_t test_page = pmm_alloc_page();
    (void)pmm_phys_to_virt(test_page);
    debug_string("PMM");
    if (screen_width > 1600) screen_width = 1600;
    if (screen_height > 900) screen_height = 900;
    cursor_x = screen_width / 2;
    cursor_y = screen_height / 2;

    enable_mouse();
    debug_string("MOUSE ENABLE");

    clear(color(8, 12, 24));
    present();
    debug_string("FIRST PRESENT");

    int frame = 0;
    while (!boot_requested) {
        clear(color(8, 12, 24));
        draw_cube((int)screen_width / 2, (int)screen_height / 2,
                  screen_width < screen_height ? (int)screen_width / 8 : (int)screen_height / 8,
                  frame);
        draw_cursor();
        present();
        frame++;
        poll_ps2();
        for (volatile int i = 0; i < 500000; i++) __asm__ volatile("pause");
        __asm__ volatile("hlt");
    }

    clear(color(20, 40, 20));
    draw_cube((int)screen_width / 2, (int)screen_height / 2,
              screen_width < screen_height ? (int)screen_width / 7 : (int)screen_height / 7, 2);
    present();

    for (;;) __asm__ volatile("hlt");
}
