/* Fortress OS implementation of the engine platform interface (engine/platform.h). */
#include "platform.h"
#include "gfx.h"
#include "mm.h"
#include "power.h"

const char *platform_name(void)
{
    return "Fortress OS";
}

uint64_t platform_free_memory(void)
{
    return mm_free_bytes();
}

const char *platform_quit_label(void)
{
    return "Shut Down";
}

const char *platform_restart_label(void)
{
    return "Restart";
}

void platform_quit(void)
{
    power_shutdown();
    const char *msg = "It is now safe to turn off your computer.";
    gfx_reset_clip();
    gfx_clear(rgb(0, 0, 0));
    gfx_text_scaled((gfx_width() - gfx_text_width(msg) * 2) / 2, gfx_height() / 2 - 8, msg,
                    rgb(255, 170, 40), 2);
    gfx_present();
    for (;;) __asm__ volatile("cli; hlt");
}

void platform_restart(void)
{
    power_reboot();
}

int platform_native_cursor(void)
{
    return 0;
}
