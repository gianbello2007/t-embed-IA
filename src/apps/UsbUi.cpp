#include "apps/UsbUi.h"

#include "core/AppManager.h"
#include "ui/Theme.h"
#include "usb/UsbService.h"

namespace usbui {

bool activate(Services& services, UsbService& usb) {
  const char* error = nullptr;
  if (!usb.activate(error)) {
    services.apps->toast(error != nullptr ? error : "Não foi possível ativar o USB", theme::kError, 2600);
    return false;
  }
  services.apps->toast("Modo USB ativo: teclado e porta de dados", theme::kGood, 2200);
  return true;
}

const char* linkLabel(const UsbService& usb, uint16_t& color) {
  if (!usb.active()) {
    color = theme::kTextMuted;
    return "Modo console: o USB é o console serial e o Web Flasher";
  }
  if (!usb.mounted()) {
    color = theme::kWarning;
    return "Conecte o cabo USB ao computador";
  }
  if (usb.suspended()) {
    color = theme::kWarning;
    return "O computador está em repouso";
  }
  color = theme::kGood;
  return "Conectado ao computador: teclado e porta de dados";
}

}  // namespace usbui
