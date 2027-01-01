#pragma once
// The Radio tile: the stations a person picked, and while one plays the whole tile in the colours of its logo.
#include "station_tile.h"

namespace esphome::mini_player {

class RadioTile : public StationTile {
 public:
  using StationTile::StationTile;

  void create(const tessera::TileContext &c) override {
    begin(c);
    max_ = std::clamp(c.options["max_volume"] | 100, 10, 100);
    key_ = std::max(ui::mm(7), ui::px(ui::large() ? 44 : 34));
    gap_ = ui::px(ui::large() ? 8 : 5);

    lv_obj_t *root = make_ground(c);
    plate_ = ui::block(root, theme::CARD);
    initials_ = ui::label(plate_, Font::HEADLINE, theme::INK);
    lv_obj_set_style_text_align(initials_, LV_TEXT_ALIGN_CENTER, 0);
    if (ui::pictures()) logo_ = ui::picture(root, tessera::Placeholder::NONE);
    name_ = ui::label(root, Font::TITLE, theme::INK);
    now_ = ui::label(root, Font::BODY, theme::MUTED);
    ui::marquee(name_);
    ui::marquee(now_);
    for (auto &k : keys_) k = make_key(root, Font::ICON_SMALL, true);
    for (size_t i = 0; i < stations_.size(); ++i) buttons_.push_back(make_key(root, Font::BODY, false));
    make_more(root);
    track_ = ui::block(root, theme::TRACK);
    fill_ = ui::block(root, theme::ACCENT);
    for (lv_obj_t *o : {track_, fill_}) lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
  }

  void on_state(JsonObjectConst data) override {
    read(data);
    lay();
    paint();
  }

  void on_tick(uint32_t) override { tick(); }
  void on_theme() override {
    // The logo is asked for again on the other look's ground; its colour stays until then.
    paint();
  }

  void on_picture(lv_obj_t *, tessera::PictureState state) override { logo_came(state); }

  void on_tap() override {
    if (!p_.chosen() || p_.gone() || entity_.empty()) return;
    const tessera::Point at = tessera::tap_point();
    if (more_tapped(at, gap_ / 2)) return;
    for (size_t i = 0; i < buttons_.size(); ++i)
      if (buttons_[i].at.holds(at, gap_ / 2, gap_ / 2)) return play(i);
    const int count = stations_.size();
    if (keys_[PLAY].at.holds(at, gap_ / 2, gap_ / 2)) {
      if (!on_air()) return play(std::max(0, current_));
      stop();
    } else if (count > 1 && keys_[BACK].at.holds(at, gap_ / 2, gap_ / 2)) {
      step_station(-1);
    } else if (count > 1 && keys_[ON].at.holds(at, gap_ / 2, gap_ / 2)) {
      step_station(1);
    } else if (keys_[MUTE].at.holds(at, gap_ / 2, gap_ / 2)) {
      tessera::wish(entity_, Wish::MUTED, p_.muted ? "0" : "1");
    } else if (bar_.holds(at, gap_ / 2, key_ / 2)) {
      const int percent = (at.x - bar_.x) * max_ / std::max(1, bar_.w);
      tessera::wish(entity_, Wish::VOLUME, std::to_string(std::clamp(percent, 0, max_)));
    }
  }

 private:
  void relay() override {
    lay();
    paint();
  }
  enum KeyId : uint8_t { BACK, PLAY, ON, MUTE, KEY_COUNT };
  struct KeyPart {
    lv_obj_t *box{}, *face{};
    Box at;
  };

  KeyPart make_key(lv_obj_t *parent, Font font, bool round) {
    KeyPart k;
    k.box = ui::block(parent, theme::BUTTON);
    ui::takes_taps(k.box);
    if (round) lv_obj_set_style_radius(k.box, LV_RADIUS_CIRCLE, 0);
    k.face = ui::label(k.box, font, theme::INK);
    lv_obj_set_style_text_align(k.face, LV_TEXT_ALIGN_CENTER, 0);
    show(k.box, false);
    return k;
  }

  void lay() {
    const bool on = p_.chosen() && !p_.gone(), any = !stations_.empty();
    const bool volume = on && p_.has(VOLUME_SET) && p_.volume >= 0;
    for (auto &k : keys_) k.at = {};
    for (auto &b : buttons_) b.at = {};
    more_.at = {};
    bar_ = {};
    int floor = H_;
    const int header = std::max(key_, ui::line_height(Font::TITLE) + ui::line_height(Font::BODY));
    int gap = gap_, row = key_ + gap;
    const int count = stations_.size();
    if (on && count) {
      // As many rows of stations as leave the logo a room worth looking at; the key at the end turns to the rest.
      const int logo = std::max(header, ui::px(ui::large() ? 96 : 56));
      const int widest = std::clamp((W_ + gap_) / (ui::px(ui::large() ? 140 : 84) + gap_), 1, count);
      // Where that leaves stations out, the logo gives way.
      int spare = (floor - logo - (volume ? row : 0)) / row;
      if (spare * widest < count) spare = (floor - header - (volume ? row : 0)) / row;
      if (spare * widest < count) closer(floor - header, volume, key_, spare, gap), row = key_ + gap;
      std::vector<Box *> wide;
      for (auto &b : buttons_) wide.push_back(&b.at);
      floor -= arrange(wide, 0, W_, floor, spare, widest, key_, gap) * row;
    }
    if (volume && floor >= header + row) {
      const int y = floor - key_, h = ui::px(ui::large() ? 10 : 7);
      int x = 0;
      if (p_.has(VOLUME_MUTE)) keys_[MUTE].at = {0, y, key_, key_}, x = key_ + gap_ * 2;
      bar_ = {x, y + (key_ - h) / 2, W_ - x - gap_, h};
      floor -= row;
    }
    const int side = std::min(floor, std::min(W_ * 38 / 100, ui::px(ui::large() ? 260 : 120)));
    plate_at_ = {0, (floor - side) / 2, side, side};
    place(plate_, plate_at_);
    lv_obj_set_width(initials_, side);
    lv_obj_set_pos(initials_, 0, (side - ui::line_height(Font::HEADLINE)) / 2);
    if (logo_) {
      // The logo stands on the plate with a margin; square, since the plate has the round corners.
      const int m = std::max(ui::px(5), side / 12);
      place(logo_, {plate_at_.x + m, plate_at_.y + m, side - 2 * m, side - 2 * m});
      lv_obj_set_style_radius(logo_, 0, 0);
    }
    int right = W_;
    const int left = side + gap_ + ui::px(6), ky = (floor - key_) / 2;
    if (on && any) {
      const bool three = count > 1 && right - 3 * (key_ + gap_) - left >= ui::px(ui::large() ? 110 : 70);
      if (three) right -= key_, keys_[ON].at = {right, ky, key_, key_}, right -= gap_;
      right -= key_, keys_[PLAY].at = {right, ky, key_, key_}, right -= gap_;
      if (three) right -= key_, keys_[BACK].at = {right, ky, key_, key_}, right -= gap_;
    }
    const bool roomy = ui::large() && floor >= ui::line_height(Font::HEADLINE) + ui::line_height(Font::BODY_LARGE);
    ui::set_font(name_, roomy ? Font::HEADLINE : Font::TITLE);
    ui::set_font(now_, roomy ? Font::BODY_LARGE : Font::BODY);
    const int h1 = ui::line_height(roomy ? Font::HEADLINE : Font::TITLE), h2 = ui::line_height(roomy ? Font::BODY_LARGE : Font::BODY);
    const int tw = std::max(1, right - left), ty = (floor - h1 - h2) / 2;
    lv_obj_set_width(name_, tw), lv_obj_set_pos(name_, left, ty);
    lv_obj_set_size(now_, tw, h2 + ui::px(3)), lv_obj_set_pos(now_, left, ty + h1);   // room for the tail of a g
    for (auto &k : keys_) lay_key(k, Font::ICON_SMALL, 0);
    for (auto &b : buttons_) lay_key(b, Font::BODY, ui::px(6));
    lay_more(ui::px(6));
    show(track_, bar_.w > 0);
    show(fill_, bar_.w > 0);
    if (bar_.w > 0) place(track_, bar_);
  }

  void lay_key(KeyPart &k, Font font, int inset) {
    show(k.box, k.at.w > 0);
    if (!k.at.w) return;
    place(k.box, k.at);
    lv_obj_set_size(k.face, k.at.w - 2 * inset, ui::line_height(font) + ui::px(3));   // room for the tail of a g
    lv_obj_set_pos(k.face, inset, (k.at.h - ui::line_height(font)) / 2);
  }

  void paint() {
    reach();
    const bool air = on_air();
    const bool dressed = this->dressed();
    // Over the logo's colour everything is black or white, whichever reads better on it.
    const lv_color_t ink = dressed ? ink_on(colour_) : ui::color(theme::INK);
    const lv_color_t soft = dressed ? lv_color_mix(ink, colour_, 215) : ui::color(theme::MUTED);
    const lv_color_t quiet = dressed ? lv_color_mix(ink, colour_, 38) : ui::color(theme::BUTTON);
    const lv_color_t main = dressed ? ink : ui::color(theme::ACCENT), on_main = dressed ? colour_ : ui::color(theme::ON_ACCENT);
    lv_obj_set_style_bg_opa(ground_, dressed ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    if (dressed) bg(ground_, colour_);
    bg(plate_, logo_shown_ ? ui::card_color() : dressed ? quiet : ui::color(theme::TRACK));

    std::string one, two;
    if (!p_.chosen()) one = plugin_->text("choose_player");
    else if (p_.gone()) one = p_.name, two = plugin_->text("unavailable");
    else if (stations_.empty()) one = plugin_->text("choose_stations"), two = p_.name;
    else {
      one = current_ >= 0 ? roomy::plain(stations_[current_].name) : air && !p_.title.empty() ? p_.title : p_.name;
      two = air ? says(one) : plugin_->text("stopped");
    }
    ui::set_text(name_, one);
    ui::set_text(now_, two);
    words(name_, ink);
    words(now_, soft);

    const bool named = current_ >= 0 && !logo_shown_;
    ui::set_font(initials_, named ? Font::HEADLINE : Font::ICON);
    lv_obj_set_y(initials_, (plate_at_.h - ui::line_height(named ? Font::HEADLINE : Font::ICON)) / 2);
    ui::set_text(initials_, logo_shown_ ? "" : named ? initials(roomy::plain(stations_[current_].name)) : ui::icon(ICON_RADIO));
    words(initials_, dressed ? ink : ui::color(theme::MUTED));

    const uint32_t icons[KEY_COUNT] = {ICON_PREVIOUS, air ? ICON_STOP : ICON_PLAY, ICON_NEXT, p_.muted ? ICON_MUTED : ICON_VOLUME};
    for (int i = 0; i < KEY_COUNT; ++i) {
      ui::set_text(keys_[i].face, ui::icon(icons[i]));
      bg(keys_[i].box, i == PLAY ? main : quiet);
      words(keys_[i].face, i == PLAY ? on_main : ink);
    }
    bg(more_.box, quiet);
    words(more_.face, soft);
    for (size_t i = 0; i < buttons_.size(); ++i) {
      const bool lit = air && (int) i == current_;
      ui::set_text(buttons_[i].face, roomy::plain(stations_[i].name));
      bg(buttons_[i].box, lit ? main : quiet);
      words(buttons_[i].face, lit ? on_main : ink);
    }
    if (bar_.w > 0) {
      bg(track_, dressed ? lv_color_mix(ink, colour_, 70) : ui::color(theme::TRACK));
      bg(fill_, p_.muted ? soft : main);
      const int w = (int) (bar_.w * std::clamp(p_.volume * 100 / max_, 0.0f, 1.0f));
      show(fill_, w > 0);
      if (w > 0) place(fill_, {bar_.x, bar_.y, std::max(w, bar_.h), bar_.h});
    }
  }

  tessera::List<KeyPart> buttons_;
  KeyPart keys_[KEY_COUNT];
  Box bar_, plate_at_;
  int max_ = 100, key_ = 0, gap_ = 0;
  lv_obj_t *plate_{}, *initials_{}, *name_{}, *now_{}, *track_{}, *fill_{};
};

}  // namespace esphome::mini_player
