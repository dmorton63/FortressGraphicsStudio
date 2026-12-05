#include <stdint.h>

/*
 * Reserved implementation boundary for USB HID.  The current boot path uses
 * the PS/2 controller so QEMU and real hardware remain usable while xHCI/EHCI
 * transport support is developed.
 */
uint8_t usb_hid_status(void)
{
    return 0;
}
