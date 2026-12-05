#ifndef POWER_H
#define POWER_H

/* Attempts an ACPI-style power off; returns only if no known method worked. */
void power_shutdown(void);
/* Resets the machine; does not return. */
__attribute__((noreturn)) void power_reboot(void);

#endif
