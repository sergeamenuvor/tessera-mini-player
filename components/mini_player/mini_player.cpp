#include "player.h"
#include "radio_tile.h"

namespace esphome::mini_player {

enum Key : uint8_t { K_POWER, K_MORE, K_MUTE, K_DOWN, K_UP, K_SHUFFLE, K_PREVIOUS, K_PLAY, K_NEXT, K_REPEAT, K_SHORTCUT,
                     KEYS = K_SHORTCUT + SHORTCUTS };

class PlayerTile : public StationTile {
 public:
  using StationTile::StationTile;

  void create(const tessera::TileContext &c) override {
    begin(c);
    tile_ = c.tile;
    columns_ = c.columns;
    name_given_ = c.name;
    const std::string art = c.options["artwork"] | "thumbnail";
    background_ = art == "background" && ui::pictures();
    thumb_ = art != "none";
    modes_ = c.options["modes"] | true;
    progress_on_ = c.options["progress"] | true;
    power_on_ = c.options["power"] | true;
    buttons_ = std::string(c.options["volume"] | "bar") == "buttons";
    max_ = std::clamp(c.options["max_volume"] | 100, 10, 100);
    for (int i = 0; i < SHORTCUTS; ++i) {
      const std::string id = "shortcut" + std::to_string(i + 1);
      shortcut_[i] = c.options[id] | "";
      shortcut_name_[i] = c.options[id + "_name"] | "";
    }
    for (int i = 0; i < SPEAKERS; ++i) {
      speaker_[i] = c.options["speaker" + std::to_string(i + 1)] | "";
      speakers_ |= !speaker_[i].empty();
    }
    key_ = std::max(ui::mm(7), ui::px(ui::large() ? 44 : 34));
    gap_ = ui::px(ui::large() ? 8 : 5);

    lv_obj_t *root = make_ground(c);
    if (background_) {
      // The cover over the whole room of the card, and on it a shade that holds everything else, so the words read on
      // any picture.
      cover_ = ui::picture(root, tessera::Placeholder::NONE);
      place(cover_, {0, 0, W_, H_});
      shade_ = ui::block(root, theme::CARD);
      lv_obj_set_style_bg_color(shade_, lv_color_black(), 0);
      lv_obj_set_style_bg_opa(shade_, LV_OPA_TRANSP, 0);
      place(shade_, {0, 0, W_, H_});
      root = shade_;
    }
    if (thumb_ || background_) {
      disc_ = ui::block(root, theme::TRACK);
      disc_icon_ = ui::label(disc_, Font::ICON, theme::INK);
      lv_obj_set_style_text_align(disc_icon_, LV_TEXT_ALIGN_CENTER, 0);
      if (!background_ && ui::pictures()) cover_ = ui::picture(root, tessera::Placeholder::NONE);
      if (!stations_.empty() && ui::pictures()) logo_ = ui::picture(root, tessera::Placeholder::NONE);
    }
    first_ = ui::label(root, Font::TITLE, theme::INK);
    second_ = ui::label(root, Font::BODY, theme::MUTED);
    ui::marquee(first_);
    ui::marquee(second_);
    for (int i = 0; i < KEYS; ++i) {
      if (i >= K_SHORTCUT && shortcut_[i - K_SHORTCUT].empty()) continue;
      keys_[i] = ui::block(root, theme::BUTTON);
      ui::takes_taps(keys_[i]);
      faces_[i] = ui::label(keys_[i], i < K_SHORTCUT ? Font::ICON_SMALL : Font::BODY, theme::INK);
      lv_obj_set_style_text_align(faces_[i], LV_TEXT_ALIGN_CENTER, 0);
      if (i < K_SHORTCUT) lv_obj_set_style_radius(keys_[i], LV_RADIUS_CIRCLE, 0);
      show(keys_[i], false);
    }
    for (size_t i = 0; i < stations_.size(); ++i) {
      StationKey k;
      k.box = ui::block(root, theme::BUTTON);
      ui::takes_taps(k.box);
      k.face = ui::label(k.box, Font::BODY, theme::INK);
      lv_obj_set_style_text_align(k.face, LV_TEXT_ALIGN_CENTER, 0);
      ui::set_text(k.face, roomy::plain(stations_[i].name));
      station_keys_.push_back(k);
    }
    make_more(root);
    for (Bar *b : {&volume_, &progress_}) {
      b->track = ui::block(root, theme::TRACK);
      b->fill = ui::block(root, theme::ACCENT);
      for (lv_obj_t *o : {b->track, b->fill}) lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0), show(o, false);
    }
    elapsed_ = ui::label(root, Font::BODY, theme::MUTED);
    total_ = ui::label(root, Font::BODY, theme::MUTED);
    lv_obj_set_style_text_align(total_, LV_TEXT_ALIGN_RIGHT, 0);
  }

  void on_state(JsonObjectConst data) override {
    read(data);
    for (int i = 0; i < SHORTCUTS; ++i)
      if (keys_[K_SHORTCUT + i] && shortcut_name_[i].empty())
        shortcut_label_[i] = data["entities"]["shortcut" + std::to_string(i + 1)]["name"] | "";
      else shortcut_label_[i] = shortcut_name_[i];
    if (cover_) {
      const bool wanted = p_.media() && !radio();   // a station shows its logo instead
      if (!wanted) covered_ = false;
      ui::set_picture(cover_, wanted ? "cover:" + entity_ : "", tessera::Fit::COVER);
      const std::string track = p_.title + "|" + p_.artist;
      if (wanted && track != track_) {
        track_ = track;
        another_cover();
        again_ = 4;
      }
    }
    lay();
    paint();
  }

  void on_picture(lv_obj_t *place, tessera::PictureState state) override {
    if (place == logo_) return logo_came(state);
    covered_ = state == tessera::PictureState::SHOWN && p_.media();
    lay();
    paint();
  }
  void on_tick(uint32_t epoch) override {
    epoch_ = epoch;
    tick();
    // Some players name the next track a moment before its cover is there.
    if (again_ && --again_ == 0) another_cover();
    paint_progress();
  }
  void on_theme() override { paint(); }

  // The keys that only wish for a value may be tapped as fast as a person likes.
  bool tap_repeats() override {
    const int k = key_at(tessera::tap_point());
    return k == K_DOWN || k == K_UP || (k == K_PLAY && !radio() && !starts_radio()) || k == K_SHUFFLE || k == K_REPEAT;
  }

  void on_tap() override {
    if (!p_.chosen() || p_.gone() || entity_.empty()) return;
    const tessera::Point at = tessera::tap_point();
    if (more_tapped(at, gap_ / 2)) return;
    for (size_t i = 0; i < station_keys_.size(); ++i)
      if (station_keys_[i].at.holds(at, gap_ / 2, gap_ / 2)) return play(i);
    const int k = key_at(at);
    switch (k) {
      case K_POWER:
        starting_ = 0;
        tessera::action(p_.off() ? "media_player.turn_on" : "media_player.turn_off", entity_);
        return;
      case K_MORE: more(); return;
      case K_MUTE: tessera::wish(entity_, Wish::MUTED, p_.muted ? "0" : "1"); return;
      case K_DOWN: step(-1); return;
      case K_UP: step(1); return;
      case K_SHUFFLE: tessera::wish(entity_, Wish::SHUFFLE, p_.shuffle ? "0" : "1"); return;
      case K_REPEAT:
        tessera::wish(entity_, Wish::REPEAT, p_.repeat == "off" ? "all" : p_.repeat == "all" ? "one" : "off");
        return;
      case K_PREVIOUS: radio() ? step_station(-1) : (void) tessera::action("media_player.media_previous_track", entity_); return;
      case K_NEXT: radio() ? step_station(1) : (void) tessera::action("media_player.media_next_track", entity_); return;
      case K_PLAY:
        if (radio()) stop();
        else if (starts_radio()) play(std::max(0, current_));
        else if (stops()) tessera::action("media_player.media_stop", entity_);
        else tessera::wish(entity_, Wish::PLAYING, p_.playing() ? "0" : "1");
        return;
      default: break;
    }
    if (k >= K_SHORTCUT && k < KEYS) {
      const std::string &e = shortcut_[k - K_SHORTCUT];
      tessera::action(e.rfind("scene.", 0) == 0 ? "scene.turn_on" : "script.turn_on", e);
      return;
    }
    if (volume_.box.holds(at, gap_ / 2, key_ / 2)) {
      const int percent = (at.x - volume_.box.x) * max_ / std::max(1, volume_.box.w);
      tessera::wish(entity_, Wish::VOLUME, std::to_string(std::clamp(percent, 0, max_)));
      return;
    }
    if (p_.has(SEEK) && progress_.box.holds(at, gap_ / 2, ui::mm(2))) {
      JsonDocument d;
      d["seek_position"] = (int) (p_.duration * std::clamp(at.x - progress_.box.x, 0, progress_.box.w) / progress_.box.w);
      tessera::action("media_player.media_seek", entity_, d);
      return;
    }
    if (has_more()) more();
  }

 private:
  struct StationKey {
    lv_obj_t *box{}, *face{};
    Box at;
  };

  // A station of the tile's plays, or was just asked for.
  bool radio() const { return current_ >= 0 && on_air(); }
  // Nothing plays, and nothing with a title waits to go on (a Nest Hub says "paused" at rest too): play starts the last
  // station.
  bool starts_radio() const { return !stations_.empty() && !p_.playing() && !p_.media(); }
  bool wants_logo() const override { return radio(); }
  void relay() override {
    if (cover_ && radio()) {
      covered_ = false;
      ui::set_picture(cover_, "", tessera::Fit::COVER);
    }
    lay();
    paint();
  }

  struct Bar {
    lv_obj_t *track{}, *fill{};
    Box box;
  };

  // The address of a cover stays the same from track to track, and the screen asks again only for a place that changed:
  // a corner a pixel rounder is such a change, and nobody sees it.
  void another_cover() {
    turn_ = (turn_ + 1) % 4;
    if (cover_) lv_obj_set_style_radius(cover_, ui::px(ui::large() ? 10 : 7) + turn_, 0);
  }

  bool stops() const { return p_.playing() && !p_.has(PAUSE) && p_.has(STOP); }
  bool has_more() const { return !p_.off() && ((p_.has(SELECT_SOURCE) && p_.sources) || (speakers_ && p_.has(GROUPING))); }
  void more() {
    // The card hears the tile's data, not its options: the ids of the speakers go by the plugin.
    for (int i = 0; i < SPEAKERS; ++i) plugin_->speaker[i] = speaker_[i];
    tessera::open_card(plugin_->plugin_id(), "more", entity_, tile_, label());
  }
  std::string label() const { return name_given_.empty() ? p_.name : name_given_; }

  void step(int direction) {
    if (p_.has(VOLUME_SET) && p_.volume >= 0) {
      const int now = (int) std::lround(p_.volume * 100);
      tessera::wish(entity_, Wish::VOLUME, std::to_string(std::clamp(now + direction * 5, 0, max_)));
    } else {
      tessera::action(direction > 0 ? "media_player.volume_up" : "media_player.volume_down", entity_);
    }
  }

  int key_at(tessera::Point p) const {
    for (int i = 0; i < KEYS; ++i)
      if (boxes_[i].holds(p, gap_ / 2, gap_ / 2)) return i;
    return -1;
  }

  void put(int k, int x, int y, int w, int h) { boxes_[k] = {x, y, w, h}; }

  // Where everything stands: again only when what the player can do changed.
  void lay() {
    const bool on = p_.chosen() && !p_.off();
    const bool want[KEYS] = {power_on_ && !p_.gone() && p_.has(p_.off() ? TURN_ON : TURN_OFF), has_more()};
    const bool vol_set = on && p_.has(VOLUME_SET) && p_.volume >= 0, vol_step = on && p_.has(VOLUME_STEP | VOLUME_SET);
    const bool air = radio(), many = stations_.size() > 1;
    const bool play = on && (p_.has(PAUSE | PLAY | STOP) || air || starts_radio());
    // On a station the keys beside play go to the station before and after it.
    const bool back = air ? many : p_.has(PREVIOUS), next = air ? many : p_.has(NEXT);
    const bool progress = progress_on_ && !air && p_.media() && p_.duration > 0 && p_.position >= 0;
    for (auto &b : boxes_) b = {};
    volume_.box = progress_.box = {};
    times_ = false;

    const int pad = background_ ? gap_ : 0, W = W_ - 2 * pad;
    const int thin = ui::px(ui::large() ? 6 : 4), text_h = ui::line_height(Font::BODY);
    // The rows from the bottom up: shortcuts, the keys, the progress; what is left on top is the header's.
    int floor = H_ - pad;
    const int header = std::max(key_, ui::line_height(Font::TITLE) + text_h);
    int gap = gap_, row = key_ + gap;
    const bool bar_row = play || vol_step;
    const bool two = bar_row && floor - pad >= header + row;
    // The stations, then the shortcuts, in as many rows as fit; the key at the end turns to the rest.
    std::vector<Box *> wide;
    for (auto &k : station_keys_) {
      k.at = {};
      if (p_.chosen() && !p_.gone()) wide.push_back(&k.at);
    }
    for (int i = 0; i < SHORTCUTS; ++i)
      if (!shortcut_[i].empty()) wide.push_back(&boxes_[K_SHORTCUT + i]);
    int spare = (floor - pad - header - (bar_row ? row : 0)) / row;
    const int count = wide.size();
    const int fit = std::clamp((W + gap_) / (ui::px(ui::large() ? 140 : 84) + gap_), 1, std::max(1, count));
    if (!station_keys_.empty() && spare * fit < count) closer(floor - pad - header, bar_row, key_, spare, gap), row = key_ + gap;
    floor -= arrange(wide, pad, W, floor, spare, station_keys_.empty() ? std::max(1, count) : fit, key_, gap) * row;
    if (two) {
      const int y = floor - key_;
      // The transport at the right, the volume in what is left of it.
      std::vector<int> t;
      if (play && back) t.push_back(K_PREVIOUS);
      if (play) t.push_back(K_PLAY);
      if (play && next) t.push_back(K_NEXT);
      const int bar_least = ui::px(ui::large() ? 90 : 56);
      const int mute = p_.has(VOLUME_MUTE) ? key_ + gap_ : 0;
      const int volume_least = !vol_step ? 0 : buttons_ || !vol_set ? mute + 2 * key_ + 2 * gap_ : mute + bar_least + gap_;
      auto fits = [&](int more) { return (int) (t.size() + more) * (key_ + gap_) + volume_least <= W; };
      if (play && !air && modes_ && p_.has(SHUFFLE) && fits(1)) t.insert(t.begin(), K_SHUFFLE);
      if (play && !air && modes_ && p_.has(REPEAT) && fits(1)) t.push_back(K_REPEAT);
      const int tw = (int) t.size() * (key_ + gap_) - (t.empty() ? 0 : gap_);
      int x = vol_step ? pad + W - tw : pad + (W - tw) / 2;
      const int right = x - gap_ * 2;
      for (int k : t) put(k, x, y, key_, key_), x += key_ + gap_;
      if (vol_step) {
        int vx = pad;
        if (mute) put(K_MUTE, vx, y, key_, key_), vx += key_ + gap_;
        if (buttons_ || !vol_set) {
          put(K_DOWN, vx, y, key_, key_);
          put(K_UP, vx + key_ + gap_, y, key_, key_);
        } else {
          const int h = ui::px(ui::large() ? 10 : 7);
          volume_.box = {vx + gap_ / 2, y + (key_ - h) / 2, right - vx - gap_ / 2, h};
        }
      }
      floor -= row;
    }
    if (progress) {
      const bool times = floor - pad >= header + gap_ + text_h;
      if (times) {
        const int tw = ui::text_width(p_.duration >= 3600 ? "0:00:00" : "00:00", Font::BODY) + ui::px(4);
        const int y = floor - text_h;
        progress_.box = {pad + tw + gap_, y + (text_h - thin) / 2, W - 2 * (tw + gap_), thin};
        place(elapsed_, {pad, y, tw, text_h});
        place(total_, {pad + W - tw, y, tw, text_h});
        times_ = true;
        floor = y - gap_;
      } else if (floor - pad >= header + thin + gap_ / 2) {
        progress_.box = {pad, floor - thin, W, thin};
        floor -= thin + gap_ / 2;
      }
    }
    show(elapsed_, times_);
    show(total_, times_);

    // The header: the cover or the player's icon, two lines of words, and the keys that fit at the right.
    const int room = floor - pad;
    int right = pad + W;
    const int ky = pad + (room - key_) / 2;
    if (want[K_POWER]) right -= key_, put(K_POWER, right, ky, key_, key_), right -= gap_;
    // On a slim, narrow row the song needs the room: a tap on it opens the same card.
    if (want[K_MORE] && (two || !play || columns_ > 2)) right -= key_, put(K_MORE, right, ky, key_, key_), right -= gap_;
    // One row: the transport stands beside the words, as the card does without its volume.
    const bool disc = disc_ && !(background_ && covered_);
    const int side = disc ? std::min(room, std::max(header, std::min(W / 4, ui::px(ui::large() ? 200 : 100)))) : 0;
    const int left = pad + (side ? side + gap_ + ui::px(4) : 0);
    if (play && !two) {
      const int least = ui::px(ui::large() ? 110 : 70);
      const int n = 1 + back + next;
      const bool all = right - n * (key_ + gap_) - left >= least;
      if (next && all) right -= key_, put(K_NEXT, right, ky, key_, key_), right -= gap_;
      if (right - key_ - gap_ - left >= least / 2) right -= key_, put(K_PLAY, right, ky, key_, key_), right -= gap_;
      if (back && all) right -= key_, put(K_PREVIOUS, right, ky, key_, key_), right -= gap_;
    }
    show(disc_, disc);
    if (disc) {
      const Box b{pad, pad + (room - side) / 2, side, side};
      place(disc_, b);
      lv_obj_set_width(disc_icon_, side);
      lv_obj_set_pos(disc_icon_, 0, (side - ui::line_height(Font::ICON)) / 2);
      if (cover_ && !background_) place(cover_, b);
      if (logo_) {
        // Square and with a margin: the disc under it has the round corners.
        const int m = std::max(ui::px(4), side / 14);
        place(logo_, {b.x + m, b.y + m, side - 2 * m, side - 2 * m});
        lv_obj_set_style_radius(logo_, 0, 0);
      }
    }
    const bool roomy = room >= ui::line_height(Font::HEADLINE) + ui::line_height(Font::BODY_LARGE) && ui::large();
    ui::set_font(first_, roomy ? Font::HEADLINE : Font::TITLE);
    ui::set_font(second_, roomy ? Font::BODY_LARGE : Font::BODY);
    const int h1 = ui::line_height(roomy ? Font::HEADLINE : Font::TITLE), h2 = ui::line_height(roomy ? Font::BODY_LARGE : Font::BODY);
    const int ty = pad + (room - h1 - h2) / 2, tw = std::max(1, right - left);
    lv_obj_set_width(first_, tw), lv_obj_set_pos(first_, left, ty);
    lv_obj_set_size(second_, tw, h2 + ui::px(3)), lv_obj_set_pos(second_, left, ty + h1);   // room for the tail of a g

    for (int i = 0; i < KEYS; ++i) {
      if (!keys_[i]) continue;
      show(keys_[i], boxes_[i].w > 0);
      if (!boxes_[i].w) continue;
      place(keys_[i], boxes_[i]);
      const Font f = i < K_SHORTCUT ? Font::ICON_SMALL : Font::BODY;
      const int inset = i < K_SHORTCUT ? 0 : ui::px(6);
      lv_obj_set_size(faces_[i], boxes_[i].w - 2 * inset, ui::line_height(f) + ui::px(3));   // room for the tail of a g
      lv_obj_set_pos(faces_[i], inset, (boxes_[i].h - ui::line_height(f)) / 2);
    }
    lay_more(ui::px(6));
    for (auto &k : station_keys_) {
      show(k.box, k.at.w > 0);
      if (!k.at.w) continue;
      place(k.box, k.at);
      const int inset = ui::px(6), h = ui::line_height(Font::BODY);
      lv_obj_set_size(k.face, k.at.w - 2 * inset, h + ui::px(3));
      lv_obj_set_pos(k.face, inset, (k.at.h - h) / 2);
    }
    for (Bar *b : {&volume_, &progress_}) {
      show(b->track, b->box.w > 0);
      if (b->box.w > 0) place(b->track, b->box);
    }
  }

  // The words and the colours. Over a cover everything is white, as on the card this tile is modelled on.
  void paint() {
    reach();
    const bool over = background_ && covered_, dyed = radio() && dressed();
    lv_obj_set_style_bg_opa(ground_, dyed ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    if (dyed) bg(ground_, colour_);
    if (shade_) {
      lv_obj_set_style_bg_opa(shade_, over ? LV_OPA_60 : LV_OPA_TRANSP, 0);
      ui::set_card_color(over ? tessera::CardColor::INSTRUMENT : tessera::CardColor::NONE);
    }
    const lv_color_t white = lv_color_white();
    // Over a cover white, in a logo's colour black or white, whichever reads better on it.
    const lv_color_t ink = dyed ? ink_on(colour_) : over ? white : ui::color(theme::INK);
    const lv_color_t soft = dyed ? lv_color_mix(ink, colour_, 215) : over ? lv_color_make(225, 225, 225) : ui::color(theme::MUTED);
    const lv_color_t accent = dyed ? ink : over ? white : ui::color(theme::ACCENT);
    const lv_color_t on_accent = dyed ? colour_ : over ? lv_color_black() : ui::color(theme::ON_ACCENT);
    const lv_color_t quiet = dyed ? lv_color_mix(ink, colour_, 38) : over ? white : ui::color(theme::BUTTON);
    const lv_opa_t quiet_opa = over ? LV_OPA_20 : LV_OPA_COVER;
    auto fill = [](lv_obj_t *o, lv_color_t c, lv_opa_t opa) {
      lv_obj_set_style_bg_color(o, c, 0);
      lv_obj_set_style_bg_opa(o, opa, 0);
    };

    std::string one = label(), two;
    if (!p_.chosen()) {
      one = plugin_->text("choose_player");
    } else if (radio()) {
      one = roomy::plain(stations_[current_].name);
      two = says(one);
    } else if (p_.media()) {
      two = p_.artist.empty() ? (p_.app.empty() ? p_.source : p_.app) : p_.artist;
      two = two.empty() ? one : one + " \u00B7 " + two;
      one = p_.title;
    } else {
      two = plugin_->text(p_.gone() ? "unavailable" : p_.state == "off" ? "off" : p_.state == "standby" ? "standby" : p_.state == "on" ? "on"
                          : p_.playing() ? "playing" : p_.state == "paused" ? "paused" : "idle");
      if (!p_.off() && !p_.source.empty()) two += " \u00B7 " + p_.source;
    }
    ui::set_text(first_, one);
    ui::set_text(second_, two);
    words(first_, ink);
    words(second_, soft);
    words(elapsed_, soft);
    words(total_, soft);

    if (disc_) {
      const bool logo = radio() && logo_shown_, named = radio() && !logo_shown_;
      const Font face = named ? Font::HEADLINE : Font::ICON;
      fill(disc_, logo ? ui::card_color() : over ? white : ui::color(theme::TRACK), over && !logo ? LV_OPA_20 : LV_OPA_COVER);
      ui::set_font(disc_icon_, face);
      lv_obj_set_y(disc_icon_, (lv_obj_get_style_height(disc_, LV_PART_MAIN) - ui::line_height(face)) / 2);
      ui::set_text(disc_icon_, logo ? "" : named ? initials(roomy::plain(stations_[current_].name))
                               : ui::icon(stations_.empty() ? ICON_SPEAKER : ICON_RADIO));
      words(disc_icon_, p_.playing() && !named ? accent : soft);
    }

    const uint32_t icons[K_SHORTCUT] = {ICON_POWER, ICON_SPEAKERS, p_.muted ? ICON_MUTED : ICON_VOLUME, ICON_DOWN, ICON_UP,
                                        ICON_SHUFFLE, ICON_PREVIOUS,
                                        radio() || stops() ? ICON_STOP : p_.playing() ? ICON_PAUSE : ICON_PLAY, ICON_NEXT,
                                        p_.repeat == "one" ? ICON_REPEAT_ONE : ICON_REPEAT};
    for (int i = 0; i < KEYS; ++i) {
      if (!keys_[i] || !boxes_[i].w) continue;
      const bool main = i == K_PLAY || (i == K_SHUFFLE && p_.shuffle) || (i == K_REPEAT && p_.repeat != "off");
      fill(keys_[i], main ? accent : quiet, main ? LV_OPA_COVER : quiet_opa);
      words(faces_[i], main ? on_accent : i == K_SHUFFLE || i == K_REPEAT ? soft : ink);
      ui::set_text(faces_[i], i < K_SHORTCUT ? ui::icon(icons[i]) : shortcut_label_[i - K_SHORTCUT]);
    }

    fill(more_.box, quiet, quiet_opa);
    words(more_.face, soft);
    for (size_t i = 0; i < station_keys_.size(); ++i) {
      const bool lit = radio() && (int) i == current_;
      fill(station_keys_[i].box, lit ? accent : quiet, lit ? LV_OPA_COVER : quiet_opa);
      words(station_keys_[i].face, lit ? on_accent : ink);
    }

    for (Bar *b : {&volume_, &progress_}) {
      if (!b->box.w) { show(b->fill, false); continue; }
      fill(b->track, dyed ? lv_color_mix(ink, colour_, 70) : over ? white : ui::color(theme::TRACK), over ? LV_OPA_30 : LV_OPA_COVER);
      fill(b->fill, b == &volume_ && p_.muted ? soft : accent, LV_OPA_COVER);
    }
    if (volume_.box.w) fill_to(volume_, p_.volume * 100 / max_);
    paint_progress();
  }

  void fill_to(Bar &b, float part) {
    const int w = (int) (b.box.w * std::clamp(part, 0.0f, 1.0f));
    show(b.fill, w > 0);
    if (w > 0) place(b.fill, {b.box.x, b.box.y, std::max(w, b.box.h), b.box.h});
  }

  void paint_progress() {
    if (!progress_.box.w || p_.duration <= 0) return;
    const float now = p_.at(epoch_);
    fill_to(progress_, now / p_.duration);
    if (times_) {
      ui::set_text(elapsed_, time_text(now));
      ui::set_text(total_, time_text(p_.duration));
    }
  }

  std::string name_given_, shortcut_[SHORTCUTS], shortcut_name_[SHORTCUTS], shortcut_label_[SHORTCUTS],
      speaker_[SPEAKERS];
  bool background_ = false, thumb_ = true, modes_ = true, progress_on_ = true, power_on_ = true, buttons_ = false,
       speakers_ = false, covered_ = false, times_ = false;
  int tile_ = -1, max_ = 100, key_ = 0, gap_ = 0;
  int turn_ = 0, again_ = 0, columns_ = 0;
  uint32_t epoch_ = 0;
  std::string track_;
  lv_obj_t *cover_{}, *shade_{}, *disc_{}, *disc_icon_{}, *first_{}, *second_{}, *elapsed_{}, *total_{};
  lv_obj_t *keys_[KEYS]{}, *faces_[KEYS]{};
  Box boxes_[KEYS];
  tessera::List<StationKey> station_keys_;
  Bar volume_, progress_;
};

// The card behind the speakers key: the sources to play from at the left, the speakers to group with at the right.
class MoreCard : public tessera::Card {
 public:
  explicit MoreCard(const MiniPlayer *plugin) : plugin_(plugin) {}

  void open(const tessera::CardContext &c) override {
    entity_ = c.entity;
    W_ = c.width, H_ = c.height;
    row_h_ = std::max(ui::mm(9), ui::line_height(Font::BODY_LARGE) + ui::px(16));
    gap_ = ui::px(ui::large() ? 8 : 5);
    head_ = ui::line_height(Font::TITLE) + gap_;
    parent_ = c.parent;
    for (int i = 0; i < 2; ++i) {
      heads_[i] = ui::label(c.parent, Font::TITLE, theme::INK);
      lists_[i] = ui::scroller(c.parent);
      // A row's tap goes to the nearest part under it that takes the finger: that has to be the card, not its list. A
      // drag that begins on a row scrolls the list as before.
      lv_obj_remove_flag(lists_[i], LV_OBJ_FLAG_CLICKABLE);
    }
    lay();
  }

  void on_state(JsonObjectConst data) override {
    p_.read(data);
    sources_.clear();
    if (p_.has(SELECT_SOURCE))
      for (JsonVariantConst s : data["attributes"]["source_list"].as<JsonArrayConst>()) {
        const std::string name = s | "";
        if (!name.empty() && name.size() < TEXT_MAX - 1) sources_.push_back(name);
      }
    speakers_.clear();
    if (p_.has(GROUPING))
      for (int i = 0; i < SPEAKERS; ++i) {
        const std::string &id = plugin_->speaker[i];
        JsonObjectConst e = data["entities"]["speaker" + std::to_string(i + 1)];
        if (id.empty() || id == entity_ || e.isNull()) continue;
        bool in = false;
        for (JsonVariantConst m : data["attributes"]["group_members"].as<JsonArrayConst>())
          in |= id.compare(0, TEXT_MAX - 4, std::string(m | "").substr(0, TEXT_MAX - 4)) == 0 && *(m | "");
        const std::string name = e["name"] | "";
        speakers_.push_back({id, name.empty() ? id : name, in, std::string(e["state"] | "") == "unavailable"});
      }
    lay();
  }
  void on_theme() override { lay(); }

  void on_tap() override {
    const tessera::Point at = tessera::tap_point();
    if (at.y < head_) return;
    lv_area_t room;
    lv_obj_get_coords(parent_, &room);
    const int x = at.x + room.x1, y = at.y + room.y1;
    for (const auto &r : rows_) {
      if (r.source < 0 && r.speaker < 0) continue;
      // Where the row is now: its list may have scrolled.
      lv_area_t a;
      lv_obj_get_coords(r.box, &a);
      if (x < a.x1 || x > a.x2 || y < a.y1 || y > a.y2) continue;
      JsonDocument d;
      if (r.source >= 0) {
        d["source"] = sources_[r.source];
        tessera::action("media_player.select_source", entity_, d);
      } else if (r.speaker >= 0 && !speakers_[r.speaker].gone) {
        const Speaker &s = speakers_[r.speaker];
        if (s.in) {
          tessera::action("media_player.unjoin", s.id);
        } else {
          d["group_members"].add(s.id);
          tessera::action("media_player.join", entity_, d);
        }
      }
      return;
    }
  }

 private:
  struct Row {
    lv_obj_t *box{}, *name{}, *mark{};
    int list = 0;
    int source = -1, speaker = -1;
  };
  struct Speaker {
    std::string id, name;
    bool in, gone;
  };

  void lay() {
    const bool any[2] = {!sources_.empty(), !speakers_.empty()};
    const bool both = any[0] && any[1];
    const int split = gap_ * 3, col = (W_ - split) / 2;
    const char *heads[2] = {"sources", "speakers"};
    for (auto &r : rows_) show(r.box, false), r.source = r.speaker = -1;
    for (int i = 0; i < 2; ++i) {
      // Two lists stand side by side; one alone has the whole width, in two columns.
      const int x = both && i == 1 ? col + split : 0, columns = both ? 1 : 2;
      lv_obj_set_width(heads_[i], col);
      lv_obj_set_pos(heads_[i], x, 0);
      ui::set_text(heads_[i], any[i] ? plugin_->text(heads[i]) : i == 0 && !any[1] ? plugin_->text("nothing_to_choose") : "");
      ui::set_color(heads_[i], theme::INK);
      place(lists_[i], {x, head_, both ? col : W_, H_ - head_});
      show(lists_[i], any[i]);
      const int count = i == 0 ? sources_.size() : speakers_.size();
      for (int k = 0; k < count; ++k) {
        Row &r = row(i, k);
        // A little room at the right for the bar of a list that scrolls.
        const int inset = ui::px(12), mark = ui::line_height(Font::ICON_SMALL) + ui::px(4), w = col - ui::px(8);
        place(r.box, {(k % columns) * (col + split), (k / columns) * (row_h_ + gap_), w, row_h_});
        lv_obj_set_width(r.name, w - 2 * inset - mark);
        lv_obj_set_pos(r.name, inset, (row_h_ - ui::line_height(Font::BODY_LARGE)) / 2);
        lv_obj_set_pos(r.mark, w - inset - mark, (row_h_ - ui::line_height(Font::ICON_SMALL)) / 2);
        const bool on = i == 0 ? sources_[k] == p_.source : speakers_[k].in, faint = i == 1 && speakers_[k].gone;
        ui::set_text(r.name, i == 0 ? sources_[k] : speakers_[k].name);
        ui::set_color(r.name, faint ? theme::MUTED : theme::INK);
        ui::set_color(r.mark, theme::ACCENT);
        lv_obj_set_style_bg_color(r.box, ui::color(theme::CARD), 0);
        (i == 0 ? r.source : r.speaker) = k;
        show(r.mark, on);
        show(r.box, true);
      }
    }
  }

  // The k-th row of a list, made when a list first grows to it.
  Row &row(int list, int k) {
    for (auto &r : rows_)
      if (r.list == list && k-- == 0) return r;
    Row r;
    r.list = list;
    r.box = ui::block(lists_[list], theme::CARD);
    ui::takes_taps(r.box);
    r.name = ui::label(r.box, Font::BODY_LARGE, theme::INK);
    r.mark = ui::label(r.box, Font::ICON_SMALL, theme::ACCENT);
    ui::set_text(r.mark, ui::icon(ICON_CHECK));
    rows_.push_back(r);
    return rows_.back();
  }

  const MiniPlayer *plugin_;
  Player p_;
  std::string entity_;
  std::vector<std::string> sources_;
  std::vector<Speaker> speakers_;
  std::vector<Row> rows_;
  lv_obj_t *parent_{}, *heads_[2]{}, *lists_[2]{};
  int W_ = 0, H_ = 0, row_h_ = 0, gap_ = 0, head_ = 0;
};

// How long an answer may take, and how long a question that failed rests, in milliseconds.
constexpr uint32_t ANSWER_WITHIN = 10000, ASK_AGAIN_AFTER = 60000;

const tessera::Text *MiniPlayer::logo_of(const tessera::Text &station) {
  auto at = std::find_if(logos_.begin(), logos_.end(), [&](const Logo &l) { return l.station == station; });
  if (at == logos_.end()) {
    Logo fresh;
    fresh.station = station;
    at = logos_.insert(logos_.end(), fresh);
  }
  Logo &l = *at;
  const uint32_t now = millis();
  if (l.known) return &l.address;
  if (l.asked && now - l.at < ANSWER_WITHIN) return nullptr;
  if (l.asked) l.asked = 0, l.failed = true, l.at = now;
  if (l.failed && now - l.at < ASK_AGAIN_AFTER) return &l.address;   // without one for now: the tile looks elsewhere
  JsonDocument request;
  request["ask"] = "fetch:station_logo";
  request["data"]["station"] = station.c_str();
  l.asked = tessera::send(this, request.as<JsonObjectConst>());      // 0 while the app is away: asked again next time
  l.at = now;
  l.failed = false;
  return nullptr;
}

void MiniPlayer::on_message(JsonObjectConst message) {
  const uint32_t re = message["re"] | 0u;
  for (Logo &l : logos_) {
    if (!re || l.asked != re) continue;
    l.asked = 0;
    l.at = millis();
    l.known = message["ok"] | false;
    l.failed = !l.known;
    if (l.known) l.address = message["result"]["items"][0]["logo"] | "";
    return;
  }
}

void MiniPlayer::setup() {
  add_tile("player", [this]() { return new PlayerTile(this); });
  add_tile("radio", [this]() { return new RadioTile(this); });
  add_card("more", [this]() { return new MoreCard(this); });
}

}  // namespace esphome::mini_player
