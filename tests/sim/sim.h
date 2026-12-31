// Interface simulator: the real screens (src/ui, src/apps, AppManager) over
// fake services and a panel in memory.  See run.sh.
#pragma once
#include <string>
#include <vector>

#include "ai/AiConfig.h"
#include "ai/AiService.h"
#include "ai/Conversation.h"
#include "core/HealthMonitor.h"
#include "core/PowerManager.h"
#include "hardware/Battery.h"
#include "hardware/Cc1101.h"
#include "hardware/Diagnostics.h"
#include "hardware/Display.h"
#include "hardware/Input.h"
#include "hardware/IrTransceiver.h"
#include "hardware/Microphone.h"
#include "hardware/Nrf24.h"
#include "hardware/Pn532.h"
#include "hardware/Rgb.h"
#include "hardware/SdBench.h"
#include "hardware/Speaker.h"
#include "hardware/SpiBus.h"
#include "hardware/Storage.h"
#include "phone/PhoneService.h"
#include "script/ScriptRunner.h"
#include "services/WiFiService.h"
#include "usb/UsbService.h"

namespace sim {
extern uint32_t now;        // what millis() returns
extern float micLevel;      // 0..1, what the microphone hears
extern bool cardReady;      // MicroSD inserted
extern bool usbActive;
extern std::vector<Conversation> chats;  // on the "card"
extern std::vector<std::string> scriptOutput;
extern std::vector<InputEventType> presses;  // made on the phone
extern int phoneSocket;        // stands for Bluetooth: a TCP connection, or -1
extern uint32_t phoneRate;     // bytes per second it carries, 0: no limit
extern std::string ip;         // of the board
extern std::string pcRequest;  // what the AI last asked of the computer
}  // namespace sim
