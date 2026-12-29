#pragma once
#include <string>
#include "esphome/core/component.h"
#include "esphome/components/smart_display/plugin_api.h"

namespace esphome::mini_player {

// The plugin: an ESPHome component and a tessera::Plugin. It registers its tile and its card in setup().
class MiniPlayer : public Component, public tessera::Plugin {
 public:
  void setup() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  // The speakers of the tile whose card opened last, by their entity ids.
  std::string speaker[4];
};

}  // namespace esphome::mini_player
