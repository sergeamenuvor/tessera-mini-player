#pragma once
// The Radio tile: the stations a person picked, and while one plays the whole tile in the colours of its logo.
#include "logo_colour.h"
#include "player.h"

namespace esphome::mini_player {

constexpr int STATIONS = 8;
constexpr uint32_t ICON_RADIO = 0xF0439;

struct Station {
  std::string id, name, web, stream;   // the Radio Browser's id, the name, the address of its logo, where it streams
};

// "Chérie FM" -> "cherie_fm": the name of a logo of one's own in Home Assistant's www/radio folder.
inline std::string file_name(const std::string &name) {
  // The letters of Latin-1 after the byte C3, without their accents.
  static const char *const PLAIN = "aaaaaaaceeeeiiiidnooooo_ouuuuypsaaaaaaaceeeeiiiidnooooo_ouuuuypy";
  std::string out;
  for (size_t i = 0; i < name.size(); ++i) {
    const unsigned char c = name[i];
    char put = '_';
    if (c >= 'A' && c <= 'Z') put = c + 32;
    else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) put = c;
    else if (c == 0xC3 && i + 1 < name.size()) put = PLAIN[(unsigned char) name[++i] & 0x3F];
    else if (c >= 0x80 && c < 0xC0) continue;   // the rest of a letter already written as _
    if (put != '_' || (!out.empty() && out.back() != '_')) out += put;
  }
  while (!out.empty() && out.back() == '_') out.pop_back();
  return out;
}

inline std::string url_encoded(const std::string &text) {
  std::string out;
  char hex[4];
  for (unsigned char c : text) {
    if (isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~') out += c;
    else snprintf(hex, sizeof(hex), "%%%02X", c), out += hex;
  }
  return out;
}

class RadioTile : public tessera::Tile {
 public:
  explicit RadioTile(MiniPlayer *plugin) : plugin_(plugin) {}

  void create(const tessera::TileContext &c) override {
    W_ = c.width, H_ = c.height;
    entity_ = c.entity;
    max_ = std::clamp(c.options["max_volume"] | 100, 10, 100);
    look_ = c.options["logo_look"] | true;
    web_ = c.options["logo_web"] | true;
    for (JsonVariantConst pick : c.options["stations"].as<JsonArrayConst>()) {
      if (stations_.size() == STATIONS) break;
      const std::string id = pick["value"] | "";
      if (!id.empty()) stations_.push_back({id, pick["label"] | "", "", ""});
    }
    key_ = std::max(ui::mm(7), ui::px(ui::large() ? 44 : 34));
    gap_ = ui::px(ui::large() ? 8 : 5);

    // The ground in the logo's colour, out to the edge of the card. Everything else stands on it, in a room of its own
    // as large as the tile's.
    room_ = c.parent;
    lv_obj_t *card = lv_obj_get_parent(c.parent);
    lv_obj_update_layout(card);
    lv_area_t in, out;
    lv_obj_get_coords(c.parent, &in);
    lv_obj_get_coords(card, &out);
    ground_ = ui::block(c.parent, theme::CARD);
    // Within the card's hairline, and never far out: on a screen that lays its cards out another way it stays the room.
    const int most = ui::mm(6), line = ui::px(1);
    const int l = in.x1 - out.x1 - line, u = in.y1 - out.y1 - line, r = out.x2 - in.x2 - line, d = out.y2 - in.y2 - line;
    const bool fits = l >= 0 && u >= 0 && r >= 0 && d >= 0 && std::max({l, u, r, d}) <= most;
    place(ground_, fits ? Box{-l, -u, W_ + l + r, H_ + u + d} : Box{0, 0, W_, H_});
    if (fits) lv_obj_set_style_radius(ground_, lv_obj_get_style_radius(card, LV_PART_MAIN) - line, 0);
    lv_obj_t *root = ui::block(ground_, theme::CARD);
    lv_obj_set_style_bg_opa(root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(root, 0, 0);
    place(root, {fits ? l : 0, fits ? u : 0, W_, H_});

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
    track_ = ui::block(root, theme::TRACK);
    fill_ = ui::block(root, theme::ACCENT);
    for (lv_obj_t *o : {track_, fill_}) lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
  }

  void on_state(JsonObjectConst data) override {
    p_.read(data);
    for (JsonObjectConst item : data["items"].as<JsonArrayConst>()) {
      const std::string id = item["id"] | "";
      for (auto &s : stations_)
        if (s.id == id) s.web = item["logo"] | "", s.stream = item["stream"] | "";
    }
    const std::string content = data["attributes"]["media_content_id"] | "";
    follow(content);
    ask_logo();
    lay();
    paint();
  }

  void on_tick(uint32_t) override {
    reach();
    if (starting_ && --starting_ == 0) paint();
  }
  void on_theme() override {
    // The logo is asked for again on the other look's ground; its colour stays until then.
    paint();
  }

  void on_picture(lv_obj_t *, tessera::PictureState state) override {
    if (state == tessera::PictureState::SHOWN) {
      take_colour();
      return;
    }
    next_logo();
  }

  void on_tap() override {
    if (!p_.chosen() || p_.gone() || entity_.empty()) return;
    const tessera::Point at = tessera::tap_point();
    for (size_t i = 0; i < buttons_.size(); ++i)
      if (buttons_[i].at.holds(at, gap_ / 2, gap_ / 2)) return play(i);
    const int count = stations_.size();
    if (keys_[PLAY].at.holds(at, gap_ / 2, gap_ / 2)) {
      if (!on_air()) return play(std::max(0, current_));
      starting_ = 0;
      if (p_.has(STOP)) tessera::action("media_player.media_stop", entity_);
      else tessera::wish(entity_, Wish::PLAYING, "0");
    } else if (count > 1 && keys_[BACK].at.holds(at, gap_ / 2, gap_ / 2)) {
      play(current_ < 0 ? count - 1 : (current_ + count - 1) % count);
    } else if (count > 1 && keys_[ON].at.holds(at, gap_ / 2, gap_ / 2)) {
      play((current_ + 1) % count);
    } else if (keys_[MUTE].at.holds(at, gap_ / 2, gap_ / 2)) {
      tessera::wish(entity_, Wish::MUTED, p_.muted ? "0" : "1");
    } else if (bar_.holds(at, gap_ / 2, key_ / 2)) {
      const int percent = (at.x - bar_.x) * max_ / std::max(1, bar_.w);
      tessera::wish(entity_, Wish::VOLUME, std::to_string(std::clamp(percent, 0, max_)));
    }
  }

 private:
  enum KeyId : uint8_t { BACK, PLAY, ON, MUTE, KEY_COUNT };
  // Where a logo is looked for, in this order.
  enum Stage : uint8_t { OWN_FILE, WEB, PLAYER, NOWHERE };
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

  bool on_air() const { return starting_ > 0 || p_.playing(); }

  void play(int i) {
    if (i < 0 || i >= (int) stations_.size()) return;
    JsonDocument d;
    d["media_content_id"] = "media-source://radio_browser/" + stations_[i].id;
    d["media_content_type"] = "music";
    if (!tessera::action("media_player.play_media", entity_, d)) return;
    choose(i);
    before_ = content_;
    bound_.clear();
    starting_ = 15;
    ask_logo();
    lay();
    paint();
  }

  void choose(int i) {
    if (i == current_) return;
    current_ = i;
    stage_ = OWN_FILE;
    logo_shown_ = false;
  }

  // Which station plays: the one tapped here, for as long as the player goes on with what that tap started; else the
  // one whose id, stream or name the player reports.
  void follow(const std::string &content) {
    content_ = content;
    if (!p_.playing()) return;
    if (starting_ && !content.empty() && content == before_ && bound_.empty()) return;   // still the station before
    starting_ = 0;
    const int seen = reported();
    if (seen >= 0) {
      choose(seen);
      bound_ = content;
    } else if (bound_.empty() && current_ >= 0) {
      bound_ = content;
    } else if (content != bound_) {
      choose(-1);
      bound_ = content;
    }
  }

  int reported() const {
    // The app cuts a text at 48 bytes, so only the beginnings are compared.
    constexpr size_t CUT = 44;
    for (size_t i = 0; i < stations_.size(); ++i) {
      const Station &s = stations_[i];
      const std::string source = "media-source://radio_browser/" + s.id;
      if (!content_.empty() && content_.compare(0, CUT, source.substr(0, CUT)) == 0 && content_.size() >= CUT) return i;
      if (!content_.empty() && !s.stream.empty() && content_.substr(0, CUT) == s.stream.substr(0, CUT)) return i;
      if (!s.name.empty() && (p_.title == s.name || p_.artist == s.name)) return i;
    }
    return -1;
  }

  std::string logo_address() {
    for (; stage_ < NOWHERE; ++stage_) {
      if (stage_ == OWN_FILE && current_ >= 0) {
        const std::string file = file_name(stations_[current_].name);
        if (!file.empty()) return "/local/radio/" + file + ".png";
      }
      if (stage_ == WEB && web_ && current_ >= 0 && !stations_[current_].web.empty())
        return "https://wsrv.nl/?url=" + url_encoded(stations_[current_].web) + "&w=256&h=256&fit=inside&output=png";
      if (stage_ == PLAYER && p_.playing()) return "cover:" + entity_;
    }
    return "";
  }

  void ask_logo() {
    if (!logo_) return;
    // Nothing found while the player was silent, or before the list of logos was here: look again now there may be one.
    const std::string know = std::to_string(current_) + (p_.playing() ? "p" : "s") + (current_ >= 0 ? stations_[current_].web : "");
    if (know != know_) {
      if (stage_ >= PLAYER || know_.empty()) stage_ = OWN_FILE;
      know_ = know;
    }
    ui::set_picture(logo_, logo_address(), tessera::Fit::CONTAIN);
  }

  // Not there: the next place a logo may come from.
  void next_logo() {
    if (stage_ < NOWHERE) ++stage_;
    logo_shown_ = false;
    ask_logo();
    paint();
  }

  void take_colour() {
    logo_shown_ = logo_ && stage_ < NOWHERE;
    LogoColour found;
    if (logo_shown_ && read_logo(logo_, ui::card_color(), found)) {
      if (found.empty) {
        // A picture of nothing but the ground: that is how a logo that is not there may arrive.
        return next_logo();
      } else {
        colour_ = found.colour;
        coloured_ = found.usable;
      }
    }
    paint();
  }

  void lay() {
    const bool on = p_.chosen() && !p_.gone(), any = !stations_.empty();
    const bool volume = on && p_.has(VOLUME_SET) && p_.volume >= 0;
    for (auto &k : keys_) k.at = {};
    for (auto &b : buttons_) b.at = {};
    bar_ = {};
    int floor = H_;
    const int header = std::max(key_, ui::line_height(Font::TITLE) + ui::line_height(Font::BODY)), row = key_ + gap_;
    const int count = stations_.size();
    if (on && count) {
      // As many rows of stations as leave room for the header and the volume; the ones without a button are reached
      // with the keys beside play.
      // The logo keeps a room worth looking at.
      const int logo = std::max(header, ui::px(ui::large() ? 96 : 56));
      const int widest = std::clamp((W_ + gap_) / (ui::px(ui::large() ? 150 : 90) + gap_), 1, count);
      const int needed = (count + widest - 1) / widest, spare = (floor - logo - (volume ? row : 0)) / row;
      const int across = spare >= needed ? (count + needed - 1) / needed : widest;
      const int rows = std::clamp(spare, 0, needed);
      const int w = (W_ - (across - 1) * gap_) / across, top = floor - rows * row + gap_;
      for (int i = 0; i < std::min(count, rows * across); ++i)
        buttons_[i].at = {(i % across) * (w + gap_), top + (i / across) * row, w, key_};
      floor -= rows * row;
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
      const bool three = count > 1 && right - 3 * row - left >= ui::px(ui::large() ? 110 : 70);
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
    lv_obj_set_width(now_, tw), lv_obj_set_pos(now_, left, ty + h1);
    for (auto &k : keys_) lay_key(k, Font::ICON_SMALL, 0);
    for (auto &b : buttons_) lay_key(b, Font::BODY, ui::px(6));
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

  // The screen keeps a tile's drawing within the card's padding, and says so again whenever it draws the card: here the
  // ground may use the padding too.
  void reach() {
    if (lv_obj_has_flag(room_, LV_OBJ_FLAG_OVERFLOW_VISIBLE)) return;
    lv_obj_add_flag(room_, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_refresh_ext_draw_size(room_);
    lv_obj_invalidate(lv_obj_get_parent(room_));
  }

  void paint() {
    reach();
    const bool air = on_air();
    const bool dressed = look_ && air && coloured_ && logo_shown_;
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
      one = current_ >= 0 ? stations_[current_].name : air && !p_.title.empty() ? p_.title : p_.name;
      if (starting_) two = plugin_->text("starting");
      else if (!air) two = plugin_->text("stopped");
      else if (!p_.title.empty() && p_.title != one && p_.title.find("://") == std::string::npos)
        two = p_.artist.empty() || p_.artist == one ? p_.title : p_.artist + " \u00B7 " + p_.title;
      else two = plugin_->text("playing");
    }
    ui::set_text(name_, one);
    ui::set_text(now_, two);
    words(name_, ink);
    words(now_, soft);

    const bool named = current_ >= 0 && !logo_shown_;
    ui::set_font(initials_, named ? Font::HEADLINE : Font::ICON);
    lv_obj_set_y(initials_, (plate_at_.h - ui::line_height(named ? Font::HEADLINE : Font::ICON)) / 2);
    ui::set_text(initials_, logo_shown_ ? "" : named ? initials(stations_[current_].name) : ui::icon(ICON_RADIO));
    words(initials_, dressed ? ink : ui::color(theme::MUTED));

    const uint32_t icons[KEY_COUNT] = {ICON_PREVIOUS, air ? ICON_STOP : ICON_PLAY, ICON_NEXT, p_.muted ? ICON_MUTED : ICON_VOLUME};
    for (int i = 0; i < KEY_COUNT; ++i) {
      ui::set_text(keys_[i].face, ui::icon(icons[i]));
      bg(keys_[i].box, i == PLAY ? main : quiet);
      words(keys_[i].face, i == PLAY ? on_main : ink);
    }
    for (size_t i = 0; i < buttons_.size(); ++i) {
      const bool lit = air && (int) i == current_;
      ui::set_text(buttons_[i].face, stations_[i].name);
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

  static void bg(lv_obj_t *o, lv_color_t c) { lv_obj_set_style_bg_color(o, c, 0); }
  static void words(lv_obj_t *o, lv_color_t c) { lv_obj_set_style_text_color(o, c, 0); }

  // "France Inter" -> "FI", "Nova" -> "N": where no logo is found.
  static std::string initials(const std::string &name) {
    std::string out;
    bool start = true;
    for (char c : name) {
      const bool letter = isalnum((unsigned char) c);
      if (letter && start && out.size() < 3) out += toupper((unsigned char) c);
      start = !letter && !((unsigned char) c & 0x80);
    }
    return out;
  }

  MiniPlayer *plugin_;
  Player p_;
  std::string entity_, content_, before_, bound_, know_;
  std::vector<Station> stations_;
  std::vector<KeyPart> buttons_;
  KeyPart keys_[KEY_COUNT];
  Box bar_, plate_at_;
  lv_color_t colour_{};
  bool look_ = true, web_ = true, coloured_ = false, logo_shown_ = false;
  int W_ = 0, H_ = 0, max_ = 100, key_ = 0, gap_ = 0, current_ = -1, starting_ = 0, stage_ = OWN_FILE;
  lv_obj_t *room_{}, *ground_{}, *plate_{}, *initials_{}, *logo_{}, *name_{}, *now_{}, *track_{}, *fill_{};
};

}  // namespace esphome::mini_player
