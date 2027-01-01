#pragma once
// What a tile with stations is made of: the stations a person picked, which one plays, its logo and the logo's colour.
#include "logo_colour.h"
#include "player.h"

namespace esphome::mini_player {

constexpr int STATIONS = 16;   // the most Tessera keeps in one list
constexpr uint32_t ICON_RADIO = 0xF0439;

struct Station {
  tessera::Text id, name, stream;   // the Radio Browser's id, the name, where it streams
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

class StationTile : public tessera::Tile {
 public:
  explicit StationTile(MiniPlayer *plugin) : plugin_(plugin) {}

 protected:
  // Where a logo is looked for, in this order.
  enum Stage : uint8_t { OWN_FILE, WEB, PLAYER, NOWHERE };

  virtual void relay() = 0;                          // lay the tile out and paint it: what plays changed
  virtual bool wants_logo() const { return true; }

  void begin(const tessera::TileContext &c) {
    W_ = c.width, H_ = c.height;
    entity_ = c.entity;
    look_ = c.options["logo_look"] | true;
    web_ = c.options["logo_web"] | true;
    for (JsonVariantConst pick : c.options["stations"].as<JsonArrayConst>()) {
      if (stations_.size() == STATIONS) break;
      const char *id = pick["value"] | "";
      if (*id) stations_.push_back({id, pick["label"] | "", ""});
    }
  }

  // Makes the ground and gives the room everything else goes in.
  lv_obj_t *make_ground(const tessera::TileContext &c) {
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
    return root;
  }

  void read(JsonObjectConst data) {
    p_.read(data);
    for (JsonObjectConst item : data["items"].as<JsonArrayConst>()) {
      const char *id = item["id"] | "";
      for (auto &s : stations_)
        if (s.id == id) s.stream = item["stream"] | "";
    }
    follow(data["attributes"]["media_content_id"] | "");
    ask_logo();
  }

  struct MoreKey {
    lv_obj_t *box{}, *face{};
    Box at;
  };
  void make_more(lv_obj_t *root) {
    more_.box = ui::block(root, theme::BUTTON);
    ui::takes_taps(more_.box);
    more_.face = ui::label(more_.box, Font::BODY, theme::INK);
    lv_obj_set_style_text_align(more_.face, LV_TEXT_ALIGN_CENTER, 0);
    show(more_.box, false);
  }
  bool more_tapped(tessera::Point at, int slack) {
    if (!more_.at.holds(at, slack, slack)) return false;
    ++page_;
    relay();
    return true;
  }

  // Where not every wide key fits in `spare` rows: rows that stand closer together, if that leaves room for more of them.
  // `room` is what the rows have, `others` the rows beside them that keep the same step.
  static void closer(int room, int others, int key, int &spare, int &gap) {
    const int close = std::max(ui::px(3), gap / 2), more = room / (key + close) - others;
    if (more > std::max(spare, 0)) spare = more, gap = close;
  }

  // Gives the wide keys their places in the rows above `floor`, at most `spare` of them, and says how many rows it took.
  // Where not all fit, the last place is the key that turns to the rest. The page with the station that plays comes up
  // by itself when another station starts.
  int arrange(const std::vector<Box *> &wide, int x, int W, int floor, int spare, int widest, int key, int gap) {
    more_.at = {};
    const int count = wide.size(), row = key + gap;
    if (!count || spare <= 0) return 0;
    const int needed = (count + widest - 1) / widest;
    const int across = spare >= needed ? (count + needed - 1) / needed : widest, rows = std::min(spare, needed);
    const int places = rows * across, w = (W - (across - 1) * gap) / across, top = floor - rows * row + gap;
    auto cell = [&](int i) { return Box{x + (i % across) * (w + gap), top + (i / across) * row, w, key}; };
    if (count <= places || places < 2) {
      for (int i = 0; i < std::min(count, places); ++i) *wide[i] = cell(i);
      return rows;
    }
    const int per = places - 1, pages = (count + per - 1) / per;
    if (paged_for_ != current_) {
      paged_for_ = current_;
      if (current_ >= 0) page_ = current_ / per;
    }
    page_ %= pages;
    for (int i = 0; i < per && page_ * per + i < count; ++i) *wide[page_ * per + i] = cell(i);
    more_.at = cell(per);
    ui::set_text(more_.face, std::string(plugin_->text("more")) + " " + std::to_string(page_ + 1) + "/" + std::to_string(pages));
    return rows;
  }
  void lay_more(int inset) {
    show(more_.box, more_.at.w > 0);
    if (!more_.at.w) return;
    place(more_.box, more_.at);
    const int h = ui::line_height(Font::BODY);
    lv_obj_set_size(more_.face, more_.at.w - 2 * inset, h + ui::px(3));
    lv_obj_set_pos(more_.face, inset, (more_.at.h - h) / 2);
  }

  bool on_air() const { return starting_ > 0 || p_.playing(); }
  bool dressed() const { return look_ && on_air() && coloured_ && logo_shown_; }

  void tick() {
    reach();
    if (waiting_) ask_logo();
    if (starting_ && --starting_ == 0) {
      ask_logo();
      relay();
    }
  }
  void logo_came(tessera::PictureState state) { state == tessera::PictureState::SHOWN ? take_colour() : next_logo(); }

  void stop() {
    starting_ = 0;
    if (p_.has(STOP)) tessera::action("media_player.media_stop", entity_);
    else tessera::wish(entity_, Wish::PLAYING, "0");
  }
  void step_station(int by) {
    const int count = stations_.size();
    play(current_ < 0 ? (by > 0 ? 0 : count - 1) : (current_ + by + count) % count);
  }
  // What a station says under its name: what its stream reports, else that it plays.
  std::string says(const std::string &name) const {
    if (starting_) return plugin_->text("starting");
    if (p_.title.empty() || p_.title == name || p_.title.find("://") != std::string::npos) return plugin_->text("playing");
    return p_.artist.empty() || p_.artist == name ? p_.title : p_.artist + " \u00B7 " + p_.title;
  }

  void play(int i) {
    if (i < 0 || i >= (int) stations_.size()) return;
    JsonDocument d;
    d["media_content_id"] = "media-source://radio_browser/" + roomy::plain(stations_[i].id);
    d["media_content_type"] = "music";
    if (!tessera::action("media_player.play_media", entity_, d)) return;
    choose(i);
    before_ = content_;
    bound_.clear();
    starting_ = 15;
    ask_logo();
    relay();
  }

  void choose(int i) {
    if (i == current_) return;
    current_ = i;
    stage_ = OWN_FILE;
    logo_shown_ = false;
    // Asked for at once, so the address is here by the time there turns out to be no picture of one's own.
    if (i >= 0 && web_ && logo_) plugin_->logo_of(stations_[i].id);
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
      const std::string source = "media-source://radio_browser/" + roomy::plain(s.id);
      if (!content_.empty() && content_.compare(0, CUT, source.substr(0, CUT)) == 0 && content_.size() >= CUT) return i;
      if (!content_.empty() && !s.stream.empty() && roomy::same(content_.substr(0, CUT), s.stream.substr(0, CUT))) return i;
      if (!s.name.empty() && (roomy::same(p_.title, s.name) || roomy::same(p_.artist, s.name))) return i;
    }
    return -1;
  }

  std::string logo_address() {
    waiting_ = false;
    for (; stage_ < NOWHERE; ++stage_) {
      if (stage_ == OWN_FILE && current_ >= 0) {
        const std::string file = file_name(roomy::plain(stations_[current_].name));
        if (!file.empty()) return "/local/radio/" + file + ".png";
      }
      if (stage_ == WEB && web_ && current_ >= 0) {
        const tessera::Text *web = plugin_->logo_of(stations_[current_].id);
        if (!web) {
          waiting_ = true;
          return "";
        }
        if (!web->empty()) return "https://wsrv.nl/?url=" + url_encoded(roomy::plain(*web)) + "&w=256&h=256&fit=inside&output=png";
      }
      if (stage_ == PLAYER && p_.playing()) return "cover:" + entity_;
    }
    return "";
  }

  void ask_logo() {
    if (!logo_) return;
    if (!wants_logo()) {
      waiting_ = false;
      know_.clear();
      logo_shown_ = false;
      ui::set_picture(logo_, "", tessera::Fit::CONTAIN);
      return;
    }
    // Nothing found while the player was silent: look again now there may be one.
    const std::string know = std::to_string(current_) + (p_.playing() ? "p" : "s");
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
    relay();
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
    relay();
  }

  // The screen keeps a tile's drawing within the card's padding, and says so again whenever it draws the card: here the
  // ground may use the padding too.
  void reach() {
    if (lv_obj_has_flag(room_, LV_OBJ_FLAG_OVERFLOW_VISIBLE)) return;
    lv_obj_add_flag(room_, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_refresh_ext_draw_size(room_);
    lv_obj_invalidate(lv_obj_get_parent(room_));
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
  tessera::List<Station> stations_;
  lv_color_t colour_{};
  bool look_ = true, web_ = true, coloured_ = false, logo_shown_ = false;
  bool waiting_ = false;   // for the address of the logo of the station that plays
  MoreKey more_;
  int page_ = 0, paged_for_ = -1;
  int W_ = 0, H_ = 0, current_ = -1, starting_ = 0, stage_ = OWN_FILE;
  lv_obj_t *room_{}, *ground_{}, *logo_{};
};

}  // namespace esphome::mini_player
