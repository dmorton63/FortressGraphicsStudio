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
__attribute__((used, section(".limine_requests")))
static volatile struct limine_module_request module_request = {
    .id = LIMINE_MODULE_REQUEST_ID
};
__attribute__((used, section(".limine_requests_end_marker")))
static volatile uint64_t limine_requests_end_marker[] = LIMINE_REQUESTS_END_MARKER;

#include "gfx.h"
#include "input.h"
#include "mesh.h"
#include "mm.h"
#include "scene.h"
#include "serial.h"
#include "trig.h"
#include "ui.h"
#include "util.h"
#include "io.h"

static struct scene studio_scene;

static void halt_forever(void)
{
    for (;;) __asm__ volatile("cli; hlt");
}

/* Wait roughly one frame while keeping the PS/2 FIFO drained. */
static void frame_delay(void)
{
    for (int i = 0; i < 200; i++) {
        input_poll();
        for (volatile int j = 0; j < 1024; j++) __asm__ volatile("pause");
    }
}

static void draw_splash(unsigned int frame)
{
    int w = gfx_width();
    int h = gfx_height();
    gfx_vgradient((struct rect){0, 0, w, h}, rgb(20, 24, 40), rgb(6, 7, 12));

    const char *title = "FORTRESS STUDIO";
    int scale = w >= 1200 ? 6 : 4;
    int tw = gfx_text_width(title) * scale;
    gfx_text_scaled((w - tw) / 2 + 3, h / 2 - 80 + 3, title, rgb(0, 0, 0), scale);
    gfx_text_scaled((w - tw) / 2, h / 2 - 80, title, rgb(255, 170, 40), scale);

    const char *sub = "Graphics Operating System - Software 3D Engine";
    gfx_text((w - gfx_text_width(sub)) / 2, h / 2, sub, rgb(170, 176, 192));

    if ((frame / 25) % 2 == 0) {
        const char *prompt = "Press any key or move the mouse to start";
        gfx_text_scaled((w - gfx_text_width(prompt) * 2) / 2, h / 2 + 50, prompt,
                        rgb(230, 232, 240), 2);
    }

    int cx = w / 2;
    int cy = h / 2 + 140;
    int r = 24;
    int a = (int)(frame * 4);
    gfx_line(cx + icos(a) * r / 1024, cy + isin(a) * r / 1024,
             cx - icos(a) * r / 1024, cy - isin(a) * r / 1024, rgb(120, 200, 255));
    gfx_line(cx - isin(a) * r / 1024, cy + icos(a) * r / 1024,
             cx + isin(a) * r / 1024, cy - icos(a) * r / 1024, rgb(120, 200, 255));
}

/* Loads every *.obj boot module as a mesh; the module string (or file name) names it. */
static void load_mesh_modules(void)
{
    if (module_request.response == NULL) {
        klog("MODULES none");
        return;
    }
    uint64_t count = module_request.response->module_count;
    klog("MODULES %u", (unsigned int)count);
    for (uint64_t i = 0; i < count; i++) {
        struct limine_file *file = module_request.response->modules[i];
        const char *path = file->path;
        const char *base = path;
        for (const char *p = path; *p != '\0'; p++) {
            if (*p == '/') base = p + 1;
        }
        size_t len = k_strlen(base);
        if (len < 5 || !k_streq(base + len - 4, ".obj")) {
            klog("MODULE %s skipped (not .obj)", path);
            continue;
        }
        char name[MESH_NAME_LEN];
        if (file->string != NULL && file->string[0] != '\0') {
            k_strcpy(name, file->string, sizeof(name));
        } else {
            size_t n = len - 4 < sizeof(name) - 1 ? len - 4 : sizeof(name) - 1;
            for (size_t k = 0; k < n; k++) name[k] = k_tolower(base[k]);
            name[n] = '\0';
        }
        mesh_load_obj(name, (const char *)file->address, (size_t)file->size);
    }
}

void kmain(void)
{
    serial_init();
    klog("==== Fortress Studio boot ====");
    debug_string("KMAIN");
    if (framebuffer_request.response == NULL ||
        framebuffer_request.response->framebuffer_count < 1) {
        debug_string("NO FRAMEBUFFER");
        halt_forever();
    }

    struct limine_framebuffer *fb = framebuffer_request.response->framebuffers[0];
    gfx_init(fb->address, (uint32_t)fb->width, (uint32_t)fb->height, fb->pitch);
    klog("FRAMEBUFFER %dx%d pitch=%d bpp=%d", (int)fb->width, (int)fb->height,
         (int)fb->pitch, (int)fb->bpp);

    mm_init(memmap_request.response,
            hhdm_request.response != NULL ? hhdm_request.response->offset : 0);
    klog("MM total=%u MiB free=%u MiB", (unsigned int)(mm_total_bytes() >> 20),
         (unsigned int)(mm_free_bytes() >> 20));

    input_init(gfx_width(), gfx_height());
    debug_string("INPUT");

    unsigned int frame = 0;
    for (;;) {
        draw_splash(frame++);
        gfx_present();
        input_end_frame();
        frame_delay();
        if (input_activity()) break;
    }
    while (input_next_key() != KEY_NONE) {}
    input_end_frame();

    load_mesh_modules();
    scene_reset(&studio_scene);
    ui_init(&studio_scene);
    debug_string("STUDIO");

    for (;;) {
        ui_update();
        ui_draw();
        gfx_present();
        input_end_frame();
        frame_delay();
    }
}
