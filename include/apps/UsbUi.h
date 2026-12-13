#pragma once

#include <stdint.h>

#include "core/Services.h"

class UsbService;

// Small helpers shared by the USB screens.
namespace usbui {
// Switches to USB mode, with a toast for the result.  The console and the Web
// Flasher stay unavailable until the board restarts.
bool activate(Services& services, UsbService& usb);
// One-line state of the USB link, and its color.
const char* linkLabel(const UsbService& usb, uint16_t& color);
}  // namespace usbui
