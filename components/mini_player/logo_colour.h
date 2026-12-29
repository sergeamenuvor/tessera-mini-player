#pragma once
// The colour a logo is known by, read from the picture the screen already holds.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include "esphome/components/smart_display/plugin_api.h"

namespace esphome::mini_player {

struct LogoColour {
  bool empty = true;     // nothing but the ground: there is no logo in the picture
  bool usable = false;   // the logo has a colour to take
  lv_color_t colour{};
};

// Relative luminance, 0 to 1 (WCAG).
inline float luminance(lv_color_t c) {
  auto part = [](uint8_t v) {
    const float f = v / 255.0f;
    return f <= 0.03928f ? f / 12.92f : powf((f + 0.055f) / 1.055f, 2.4f);
  };
  return 0.2126f * part(c.red) + 0.7152f * part(c.green) + 0.0722f * part(c.blue);
}
// White or black, whichever has more contrast on `ground`. White wins a near tie: it looks better on a strong colour.
inline lv_color_t ink_on(lv_color_t ground) {
  const float l = luminance(ground);
  const float white = 1.05f / (l + 0.05f), black = (l + 0.05f) / 0.05f;
  return white >= 4.5f || white >= black ? lv_color_white() : lv_color_black();
}

// Reads the picture `place` shows, whose empty parts have the colour `ground`. False when there is no picture, or one
// in a format this does not know: the tile then keeps its plain look.
inline bool read_logo(lv_obj_t *place, lv_color_t ground, LogoColour &out) {
#if LV_USE_IMAGE
  lv_obj_t *image = lv_obj_get_child_count(place) ? lv_obj_get_child(place, 0) : nullptr;
  if (!image || !lv_obj_check_type(image, &lv_image_class)) return false;
  const void *src = lv_image_get_src(image);
  if (!src || lv_image_src_get_type(src) != LV_IMAGE_SRC_VARIABLE) return false;
  const auto *dsc = static_cast<const lv_image_dsc_t *>(src);
  const int cf = dsc->header.cf;
  const bool swapped = cf == LV_COLOR_FORMAT_RGB565_SWAPPED, two = swapped || cf == LV_COLOR_FORMAT_RGB565;
  const int bytes = two ? 2 : cf == LV_COLOR_FORMAT_RGB888 ? 3 : cf == LV_COLOR_FORMAT_XRGB8888 || cf == LV_COLOR_FORMAT_ARGB8888 ? 4 : 0;
  if (!bytes || !dsc->data) return false;
  lv_obj_update_layout(place);
  const int stride = dsc->header.stride ? dsc->header.stride : dsc->header.w * bytes;
  const int x0 = -lv_image_get_offset_x(image), y0 = -lv_image_get_offset_y(image);
  const int w = lv_obj_get_width(image), h = lv_obj_get_height(image);
  if (x0 < 0 || y0 < 0 || x0 + w > (int) dsc->header.w || y0 + h > (int) dsc->header.h || w <= 0 || h <= 0) return false;

  struct Bin { uint32_t n, r, g, b; };
  static Bin strong[64], plain[64];   // 4 x 4 x 4 cells of colour; static, so the stack of the screen's loop stays small
  std::fill_n(strong, 64, Bin{});
  std::fill_n(plain, 64, Bin{});
  uint32_t seen = 0, vivid = 0, all = 0;
  const int step = std::max(1, std::min(w, h) / 64);
  for (int y = y0; y < y0 + h; y += step)
    for (int x = x0; x < x0 + w; x += step) {
      const uint8_t *p = dsc->data + y * stride + x * bytes;
      int r, g, b;
      if (two) {
        const uint16_t v = swapped ? (p[0] << 8 | p[1]) : (p[1] << 8 | p[0]);
        r = (v >> 11) * 255 / 31, g = (v >> 5 & 63) * 255 / 63, b = (v & 31) * 255 / 31;
      } else {
        b = p[0], g = p[1], r = p[2];
      }
      ++all;
      if (std::abs(r - ground.red) + std::abs(g - ground.green) + std::abs(b - ground.blue) < 36) continue;
      ++seen;
      const int high = std::max({r, g, b}), low = std::min({r, g, b});
      const int cell = (r >> 6) << 4 | (g >> 6) << 2 | b >> 6;
      const bool colour = high - low > 60 && high > 60;
      Bin &bin = colour ? strong[cell] : plain[cell];
      if (colour) ++vivid;
      ++bin.n, bin.r += r, bin.g += g, bin.b += b;
    }
  out.empty = seen * 100 < all;
  if (out.empty) return true;
  // A colour when the logo has some of it, else its grey: a black logo makes a dark tile, a white one none.
  const bool colour = vivid * 100 >= seen * 6;
  const Bin *bins = colour ? strong : plain, *best = bins;
  for (int i = 1; i < 64; ++i)
    if (bins[i].n > best->n) best = &bins[i];
  if (!best->n) return true;
  out.colour = lv_color_make(best->r / best->n, best->g / best->n, best->b / best->n);
  out.usable = colour || luminance(out.colour) < 0.6f;
#endif
  return true;
}

}  // namespace esphome::mini_player
