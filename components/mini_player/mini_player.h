#pragma once
#include <string>
#include "esphome/core/component.h"
#include "esphome/components/smart_display/plugin_api.h"

namespace esphome::mini_player {

// The plugin: an ESPHome component and a tessera::Plugin. It registers its tiles and its card in setup(), and asks the app
// for the address of a station's logo when a tile first needs it.
class MiniPlayer : public Component, public tessera::Plugin {
 public:
  void setup() override;
  float get_setup_priority() const override { return setup_priority::DATA; }
  void on_message(JsonObjectConst message) override;

  // Where the Radio Browser says a station's logo is: empty when it has none, nullptr while that is not known yet.
  const tessera::Text *logo_of(const tessera::Text &station);

  // The speakers of the tile whose card opened last, by their entity ids.
  std::string speaker[4];

 private:
  struct Logo {
    tessera::Text station, address;
    uint32_t asked = 0, at = 0;   // the number of the question that is out (0: none), and when it was asked or failed
    bool known = false, failed = false;
  };
  tessera::List<Logo> logos_;
};

}  // namespace esphome::mini_player
