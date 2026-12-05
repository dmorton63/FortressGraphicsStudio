#ifndef PLATFORM_H
#define PLATFORM_H

#include <stdint.h>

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
