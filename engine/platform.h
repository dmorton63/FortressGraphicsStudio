#ifndef PLATFORM_H
#define PLATFORM_H

#include <stdint.h>
#include <stddef.h>

struct scene;

enum platform_file_action {
    PLATFORM_OPEN_SCENE,
    PLATFORM_SAVE_SCENE,
    PLATFORM_IMPORT_MESH,
};

/* Returns 1 on success, 0 on cancellation, -1 on error; message describes errors. */
int platform_scene_file(enum platform_file_action action, struct scene *scene,
                        char *message, size_t size);

#define AI_COMMANDS_SIZE 2048
struct ai_response {
    char message[512];
    char commands[AI_COMMANDS_SIZE];
};

/* Asynchronous local-model service. Start returns a status message; poll consumes completion. */
int platform_ai_configure(char *message, size_t size);
int platform_ai_request(const char *prompt, const struct scene *scene, char *message, size_t size);
int platform_ai_poll(struct ai_response *response);
const char *platform_ai_status(void);

/*
 * Services the engine needs from its host. Each platform (Fortress OS kernel,
 * Windows, ...) implements these plus the input API in input.h.
 */

/* printf-style log line (k_format syntax); the platform appends a newline. */
void klog(const char *fmt, ...);

/* Short host name shown in the UI, e.g. "Fortress OS" or "Windows". */
const char *platform_name(void);

/* Free memory in bytes for the info panel; 0 if unknown. */
uint64_t platform_free_memory(void);

/* Labels for the FILE menu entries that end or restart the session. */
const char *platform_quit_label(void);
const char *platform_restart_label(void);

/* Ends the session (power off or exit the app). May return on hosted platforms. */
void platform_quit(void);
/* Restarts the machine or the application. May return on hosted platforms. */
void platform_restart(void);

/* Nonzero when the host draws its own mouse pointer, so the engine should not. */
int platform_native_cursor(void);

#endif
