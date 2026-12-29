#pragma once
// What both tiles share: the player as Home Assistant reports it, the icons, and a few helpers.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "mini_player.h"

namespace esphome::mini_player {

using tessera::Font;
using tessera::Wish;
namespace ui = tessera::ui;

// Home Assistant's MediaPlayerEntityFeature.
constexpr uint32_t PAUSE = 1, SEEK = 2, VOLUME_SET = 4, VOLUME_MUTE = 8, PREVIOUS = 16, NEXT = 32, TURN_ON = 128,
                   TURN_OFF = 256, VOLUME_STEP = 1024, SELECT_SOURCE = 2048, STOP = 4096, PLAY = 16384,
                   SHUFFLE = 32768, REPEAT = 262144, GROUPING = 524288;
// Icons of Tessera's set.
constexpr uint32_t ICON_PLAY = 0xF040A, ICON_PAUSE = 0xF03E4, ICON_STOP = 0xF04DB, ICON_PREVIOUS = 0xF04AE,
                   ICON_NEXT = 0xF04AD, ICON_SHUFFLE = 0xF049F, ICON_REPEAT = 0xF0456, ICON_REPEAT_ONE = 0xF0458,
                   ICON_VOLUME = 0xF057E, ICON_MUTED = 0xF0581, ICON_UP = 0xF075D, ICON_DOWN = 0xF075E,
                   ICON_POWER = 0xF0425, ICON_SPEAKER = 0xF04C3, ICON_SPEAKERS = 0xF0D38, ICON_CHECK = 0xF012C;
constexpr int SHORTCUTS = 4, SPEAKERS = 4;
// The app cuts a text at 48 bytes: a longer source name could not be chosen by what arrives here.
constexpr size_t TEXT_MAX = 48;

// The player as its entity reports it. Everything on the tile and the card is painted from here.
struct Player {
  std::string state, name, title, artist, app, source, repeat;
  uint32_t features = 0, updated = 0;
  float volume = -1, position = -1, duration = 0;
  bool muted = false, shuffle = false, sources = false;

  void read(JsonObjectConst data) {
    JsonObjectConst a = data["attributes"];
    state = data["state"] | "";
    name = data["name"] | "";
    title = a["media_title"] | "";
    artist = a["media_artist"] | "";
    app = a["app_name"] | "";
    source = a["source"] | "";
    repeat = a["repeat"] | "off";
    features = a["supported_features"] | 0u;
    volume = a["volume_level"] | -1.0f;
    muted = a["is_volume_muted"] | false;
    shuffle = a["shuffle"] | false;
    position = a["media_position"] | -1.0f;
    duration = a["media_duration"] | 0.0f;
    updated = a["media_position_updated_at"] | 0u;
    sources = a["source_list"].as<JsonArrayConst>().size() > 0;
  }
  bool has(uint32_t bits) const { return features & bits; }
  bool chosen() const { return !state.empty(); }
  bool gone() const { return state == "unavailable" || state == "unknown"; }
  bool off() const { return state == "off" || gone(); }
  bool playing() const { return state == "playing" || state == "buffering"; }
  bool media() const { return (playing() || state == "paused") && !title.empty(); }
  // Where the track is now, counted on from Home Assistant's last word.
  float at(uint32_t epoch) const {
    float p = position;
    if (state == "playing" && epoch && updated && epoch > updated) p += epoch - updated;
    return std::clamp(p, 0.0f, duration);
  }
};

inline std::string time_text(float seconds) {
  const int s = std::max(0, (int) seconds);
  char out[16];
  if (s >= 3600) snprintf(out, sizeof(out), "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
  else snprintf(out, sizeof(out), "%d:%02d", s / 60, s % 60);
  return out;
}

inline void show(lv_obj_t *obj, bool on) {
  if (!obj) return;
  if (on) lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

struct Box {
  int x = 0, y = 0, w = 0, h = 0;
  bool holds(tessera::Point p, int slack_x, int slack_y) const {
    return w > 0 && p.x >= x - slack_x && p.x < x + w + slack_x && p.y >= y - slack_y && p.y < y + h + slack_y;
  }
};

inline void place(lv_obj_t *obj, const Box &b) {
  lv_obj_set_pos(obj, b.x, b.y);
  lv_obj_set_size(obj, b.w, b.h);
}

}  // namespace esphome::mini_player
