/* Fortress OS implementation of the engine platform interface (engine/platform.h). */
#include "platform.h"
#include "gfx.h"
#include "mm.h"
#include "power.h"
#include "util.h"

int platform_scene_file(enum platform_file_action action, struct scene *scene,
                        char *message, size_t size)
{
    (void)action;
    (void)scene;
    k_strcpy(message, "File dialogs are not available on Fortress OS.", size);
    klog("%s", message);
    return -1;
}

int platform_ai_configure(char *message, size_t size)
{
    k_strcpy(message, "Ollama requires the Windows host. Offline commands still work.", size);
    klog("%s", message);
    return 0;
}

int platform_ai_request(const char *prompt, const struct scene *scene, char *message, size_t size)
{
    (void)prompt;
    (void)scene;
    return platform_ai_configure(message, size);
}

int platform_ai_poll(struct ai_response *response)
{
    (void)response;
    return 0;
}

const char *platform_ai_status(void)
{
    return "offline";
}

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
