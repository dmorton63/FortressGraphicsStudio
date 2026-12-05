#ifndef SERIAL_H
#define SERIAL_H

void serial_init(void);
void serial_write(const char *text);

/* klog() (platform.h) writes to COM1 and the QEMU 0xE9 debug port. */
#include "platform.h"

#endif
