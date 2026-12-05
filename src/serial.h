#ifndef SERIAL_H
#define SERIAL_H

void serial_init(void);
void serial_write(const char *text);

/* printf-style log line to COM1 and the QEMU 0xE9 debug port, newline appended. */
void klog(const char *fmt, ...);

#endif
