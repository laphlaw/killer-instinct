/* The SDK defaults to an 8 MiB USB region. The playable cart reserves its last 64 KiB. */
#include <usb.h>
#undef DEBUG_ADDRESS_SIZE
#define DEBUG_ADDRESS_SIZE (64 * 1024)
#include KI_LIBDRAGON_USB_SOURCE
