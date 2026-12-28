#include "radio_ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include <esp_heap_caps.h>

namespace esphome::radio_ui {

static void hide(lv_obj_t *o) { lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
static void show(lv_obj_t *o) { lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); }
static lv_color_t col(uint32_t hex) { return lv_color_hex(hex); }

// Accent border inside a logo box, drawn after the logo image (border_post). It stays within
// the box, which LVGL redraws as a whole; an outline outside the box was redrawn only in parts.
static void mark_playing(const Slot &s, bool playing) {
  lv_obj_set_style_border_width(s.logo_box, playing ? scale_f(2) : 0, 0);
  lv_obj_set_style_border_color(s.logo_box, col(ACCENT), 0);
  lv_obj_set_style_border_opa(s.logo_box, LV_OPA_COVER, 0);
  lv_obj_set_style_border_post(s.logo_box, true, 0);
}

const lv_font_t *fit_font(const char *text, const lv_font_t *const *fonts, int count, int max_width) {
  for (int i = 0; i < count; i++) {
    lv_point_t size;
    lv_text_get_size(&size, text, fonts[i], 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (size.x <= max_width)
      return fonts[i];
  }
  return fonts[count - 1];
}

const lv_font_t *fit_lines(const char *text, const lv_font_t *const *fonts, int count, int max_width, int max_lines) {
  for (int i = 0; i < count; i++) {
    // Every word must fit on a line of its own, otherwise LVGL would break it.
    bool words_fit = true;
    const char *p = text;
    while (*p != '\0' && words_fit) {
      while (*p == ' ')
        p++;
      const char *end = p;
      while (*end != '\0' && *end != ' ')
        end++;
      if (end > p) {
        std::string word(p, end - p);
        lv_point_t size;
        lv_text_get_size(&size, word.c_str(), fonts[i], 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        words_fit = size.x <= max_width;
      }
      p = end;
    }
    lv_point_t size;
    lv_text_get_size(&size, text, fonts[i], 0, 0, max_width, LV_TEXT_FLAG_NONE);
    const int lines = (size.y + lv_font_get_line_height(fonts[i]) / 2) / lv_font_get_line_height(fonts[i]);
    if (words_fit && lines <= max_lines)
      return fonts[i];
  }
  return fonts[count - 1];
}

const lv_image_dsc_t *make_backdrop(const lv_image_dsc_t *src) {
  // Blur at half resolution, then scale up bilinearly. Only the output stays allocated;
  // PSRAM is tight while audio plays.
  static constexpr int OW = SCREEN_W, OH = SCREEN_H, W = OW / 2, H = OH / 2, BLUR = 2;
  static constexpr float DARK = 0.33f;
  static uint16_t *out = nullptr;
  static lv_image_dsc_t dsc;
  if (src == nullptr || src->data == nullptr || src->header.cf != LV_COLOR_FORMAT_RGB565)
    return nullptr;
  const int sw = src->header.w, sh = src->header.h;
  if (sw <= 0 || sh <= 0)
    return nullptr;
  if (out == nullptr) {
    out = static_cast<uint16_t *>(heap_caps_malloc(OW * OH * 2, MALLOC_CAP_SPIRAM));
    if (out == nullptr)
      return nullptr;
  }
  auto *rgb = static_cast<uint8_t *>(heap_caps_malloc(W * H * 3, MALLOC_CAP_SPIRAM));
  auto *tmp = static_cast<uint8_t *>(heap_caps_malloc(W * H * 3, MALLOC_CAP_SPIRAM));
  if (rgb == nullptr || tmp == nullptr) {
    heap_caps_free(rgb);
    heap_caps_free(tmp);
    return nullptr;
  }
  // Scale to fill the working image (the overflowing side is cropped), nearest pixel.
  const int stride = src->header.stride ? src->header.stride : sw * 2;
  const float scale = std::max(W / (float) sw, H / (float) sh);
  const float ox = (sw * scale - W) / 2, oy = (sh * scale - H) / 2;
  for (int y = 0; y < H; y++) {
    const int sy = std::min(sh - 1, (int) ((y + oy) / scale));
    const uint16_t *row = reinterpret_cast<const uint16_t *>(src->data + sy * stride);
    for (int x = 0; x < W; x++) {
      const uint16_t v = row[std::min(sw - 1, (int) ((x + ox) / scale))];
      uint8_t *p = &rgb[(y * W + x) * 3];
      p[0] = ((v >> 11) & 0x1F) * 255 / 31;
      p[1] = ((v >> 5) & 0x3F) * 255 / 63;
      p[2] = (v & 0x1F) * 255 / 31;
    }
  }
  // Box blur: horizontal into tmp, vertical back into rgb; edges repeat the border pixel.
  for (int pass = 0; pass < 2; pass++) {
    const uint8_t *in = pass == 0 ? rgb : tmp;
    uint8_t *dst = pass == 0 ? tmp : rgb;
    const int len = pass == 0 ? W : H, lines = pass == 0 ? H : W;
    for (int l = 0; l < lines; l++) {
      for (int c = 0; c < 3; c++) {
        auto at = [&](int i) {
          i = std::max(0, std::min(len - 1, i));
          return pass == 0 ? in[(l * W + i) * 3 + c] : in[(i * W + l) * 3 + c];
        };
        int sum = 0;
        for (int i = -BLUR; i <= BLUR; i++)
          sum += at(i);
        for (int i = 0; i < len; i++) {
          const uint8_t v = sum / (2 * BLUR + 1);
          if (pass == 0)
            dst[(l * W + i) * 3 + c] = v;
          else
            dst[(i * W + l) * 3 + c] = v;
          sum += at(i + BLUR + 1) - at(i - BLUR);
        }
      }
    }
  }
  // Bilinear 2x upscale with pixel centres aligned, darkened, into RGB565.
  for (int y = 0; y < OH; y++) {
    const float fy = std::max(0.0f, (y + 0.5f) / 2 - 0.5f);
    const int y0 = std::min(H - 1, (int) fy), y1 = std::min(H - 1, y0 + 1);
    const float wy = fy - y0;
    for (int x = 0; x < OW; x++) {
      const float fx = std::max(0.0f, (x + 0.5f) / 2 - 0.5f);
      const int x0 = std::min(W - 1, (int) fx), x1 = std::min(W - 1, x0 + 1);
      const float wx = fx - x0;
      uint8_t c[3];
      for (int k = 0; k < 3; k++) {
        const float top = rgb[(y0 * W + x0) * 3 + k] * (1 - wx) + rgb[(y0 * W + x1) * 3 + k] * wx;
        const float bot = rgb[(y1 * W + x0) * 3 + k] * (1 - wx) + rgb[(y1 * W + x1) * 3 + k] * wx;
        c[k] = (top * (1 - wy) + bot * wy) * DARK;
      }
      out[y * OW + x] = ((c[0] & 0xF8) << 8) | ((c[1] & 0xFC) << 3) | (c[2] >> 3);
    }
  }
  heap_caps_free(rgb);
  heap_caps_free(tmp);
  memset(&dsc, 0, sizeof(dsc));
  dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  dsc.header.cf = LV_COLOR_FORMAT_RGB565;
  dsc.header.w = OW;
  dsc.header.h = OH;
  dsc.header.stride = OW * 2;
  dsc.data_size = OW * OH * 2;
  dsc.data = reinterpret_cast<const uint8_t *>(out);
  return &dsc;
}

std::string gain_text(float value) {
  char buf[12];
  if (std::fabs(value) < 0.01f)
    return "0";
  if (std::fabs(value - std::round(value)) < 0.01f)
    snprintf(buf, sizeof(buf), "%+d", (int) std::lround(value));
  else
    snprintf(buf, sizeof(buf), "%+.1f", value);
  return buf;
}

int dim_step(float seconds) {
  int best = 0;
  for (int i = 1; i < DIM_STEP_COUNT; i++) {
    if (std::fabs(DIM_STEPS[i] - seconds) < std::fabs(DIM_STEPS[best] - seconds))
      best = i;
  }
  return best;
}

std::string dim_text(float seconds) {
  const int s = (int) std::lround(seconds);
  if (s <= 0)
    return "Aus";
  char buf[20];
  if (s >= 60 && s % 60 == 0)
    snprintf(buf, sizeof(buf), "%d min", s / 60);
  else
    snprintf(buf, sizeof(buf), "%d s", s);
  return buf;
}

/// Cover scaled to size x size (centre crop, area average) with rounded corners and an
/// optional dimming baked in, in a buffer per carousel slot. nullptr when src is not RGB565.
static const lv_image_dsc_t *cover_tile(const lv_image_dsc_t *src, int slot, int size, bool dim) {
  static constexpr int MAX = TILE_CENTER;
  static uint16_t *bufs[3] = {nullptr, nullptr, nullptr};
  static lv_image_dsc_t dscs[3];
  if (src == nullptr || src->data == nullptr || src->header.cf != LV_COLOR_FORMAT_RGB565 || slot < 0 ||
      slot > 2 || size > MAX)
    return nullptr;
  if (bufs[slot] == nullptr)
    bufs[slot] = static_cast<uint16_t *>(heap_caps_malloc(MAX * MAX * 2, MALLOC_CAP_SPIRAM));
  if (bufs[slot] == nullptr)
    return nullptr;
  const int sw = src->header.w, sh = src->header.h;
  const int stride = src->header.stride ? src->header.stride : sw * 2;
  const int side = std::min(sw, sh);  // square centre crop of the source
  const int x0 = (sw - side) / 2, y0 = (sh - side) / 2;
  const int radius = std::max(scale_f(7), size * 12 / 56);
  const float k = dim ? 0.6f : 1.0f;
  for (int y = 0; y < size; y++) {
    for (int x = 0; x < size; x++) {
      // Average the source pixels covered by this target pixel.
      const int sx0 = x0 + x * side / size, sx1 = std::max(sx0 + 1, x0 + (x + 1) * side / size);
      const int sy0 = y0 + y * side / size, sy1 = std::max(sy0 + 1, y0 + (y + 1) * side / size);
      uint32_t r = 0, g = 0, b = 0, n = 0;
      for (int sy = sy0; sy < sy1; sy++) {
        const uint16_t *row = reinterpret_cast<const uint16_t *>(src->data + sy * stride);
        for (int sx = sx0; sx < sx1; sx++) {
          const uint16_t v = row[sx];
          r += (v >> 11) & 0x1F;
          g += (v >> 5) & 0x3F;
          b += v & 0x1F;
          n++;
        }
      }
      // Rounded corners: coverage against the corner circle, blended towards the page background.
      float cov = 1.0f;
      const int cx = x < radius ? radius : (x >= size - radius ? size - radius : -1);
      const int cy = y < radius ? radius : (y >= size - radius ? size - radius : -1);
      if (cx >= 0 && cy >= 0) {
        const float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
        cov = std::max(0.0f, std::min(1.0f, radius - std::sqrt(dx * dx + dy * dy) + 0.5f));
      }
      const float f = cov * k;
      const uint8_t r8 = 6 + ((r / n) * 255 / 31 - 6) * f, g8 = 6 + ((g / n) * 255 / 63 - 6) * f,
                    b8 = 8 + ((b / n) * 255 / 31 - 8) * f;
      bufs[slot][y * size + x] = ((r8 & 0xF8) << 8) | ((g8 & 0xFC) << 3) | (b8 >> 3);
    }
  }
  lv_image_dsc_t &d = dscs[slot];
  memset(&d, 0, sizeof(d));
  d.header.magic = LV_IMAGE_HEADER_MAGIC;
  d.header.cf = LV_COLOR_FORMAT_RGB565;
  d.header.w = size;
  d.header.h = size;
  d.header.stride = size * 2;
  d.data_size = size * size * 2;
  d.data = reinterpret_cast<const uint8_t *>(bufs[slot]);
  return &d;
}

static void render_slot(const Slot &s, int slot, const Item *it, bool center,
                        station_logos::StationLogos *logos, const std::vector<std::string> &names) {
  if (it == nullptr) {
    hide(s.root);
    return;
  }
  show(s.root);
  hide(s.logo_box);
  hide(s.icon);
  // No whole-object opacity here: it would make LVGL allocate a layer buffer on every
  // redraw. Side logos come pre-dimmed from station_logos, side icons use the dim grey.
  switch (it->kind) {
    case Item::STATION: {
      if (it->station < 0 || it->station >= (int) names.size())
        return;
      show(s.logo_box);
      lv_obj_align(s.logo_lbl, LV_ALIGN_CENTER, 0, 0);
      const lv_image_dsc_t *logo = logos->get(slot, it->station, center ? TILE_CENTER : TILE_SIDE, !center);
      station_logos::show_logo(s.logo_box, s.logo_img, s.logo_lbl, logo, names[it->station], !center);
      lv_obj_align(s.logo_img, LV_ALIGN_CENTER, 0, 0);
      lv_obj_set_style_image_opa(s.logo_img, LV_OPA_COVER, 0);
      mark_playing(s, it->playing);
      break;
    }
    case Item::ICON: {
      // The playing source with a cover: the cover replaces the icon on the tile.
      const lv_image_dsc_t *cover =
          it->playing && it->cover != nullptr ? cover_tile(it->cover, slot, center ? TILE_CENTER : TILE_SIDE, !center)
                                              : nullptr;
      if (cover != nullptr) {
        show(s.logo_box);
        hide(s.logo_lbl);
        show(s.logo_img);
        lv_image_set_src(s.logo_img, cover);
        lv_obj_align(s.logo_img, LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_style_image_opa(s.logo_img, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_opa(s.logo_box, LV_OPA_TRANSP, 0);
        mark_playing(s, true);
        break;
      }
      show(s.icon);
      lv_label_set_text(s.icon, it->icon);
      if (it->playing) {
        // The playing source: the icon sits on a tile background with the accent border.
        show(s.logo_box);
        hide(s.logo_img);
        hide(s.logo_lbl);
        lv_obj_set_style_bg_opa(s.logo_box, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(s.logo_box, col(center ? 0x26262E : 0x17171C), 0);
        mark_playing(s, true);
        if (it->letter != nullptr) {
          // The letter sits in the screen of the cast icon, right of the centre.
          show(s.logo_lbl);
          lv_label_set_text(s.logo_lbl, it->letter);
          lv_obj_set_style_text_color(s.logo_lbl, col(center ? TEXT : DIM), 0);
          lv_obj_align(s.logo_lbl, LV_ALIGN_CENTER, center ? scale_x(6) : scale_x(3), 0);
        }
      }
      lv_obj_set_style_text_color(s.icon, col(center ? TEXT : DIM), 0);
      break;
    }
  }
}

void render(const Carousel &c, const std::vector<Item> &items, int sel,
            station_logos::StationLogos *logos, const std::vector<std::string> &names) {
  const int n = (int) items.size();
  if (n == 0)
    return;
  if (sel < 0)
    sel = 0;
  if (sel >= n)
    sel = n - 1;
  const Item &cur = items[sel];

  render_slot(c.center, 0, &cur, true, logos, names);
  render_slot(c.left, 1, sel > 0 ? &items[sel - 1] : nullptr, false, logos, names);
  render_slot(c.right, 2, sel + 1 < n ? &items[sel + 1] : nullptr, false, logos, names);

  lv_label_set_text(c.name, cur.label.c_str());
  lv_obj_set_style_text_font(c.name, fit_font(cur.label.c_str(), c.name_fonts, 3, scale_x(148)), 0);
  if (cur.sub.empty()) {
    hide(c.sub);
  } else {
    show(c.sub);
    lv_label_set_text(c.sub, cur.sub.c_str());
    lv_obj_set_style_text_color(c.sub, col(SUB), 0);
  }
}

void render_designs(lv_obj_t *body, const std::vector<std::string> &names, int shown, int sel,
                    const lv_font_t *text_font, const lv_font_t *icon_font) {
  static const int VISIBLE = 4, ROW = 24;
  lv_obj_clean(body);
  const int first = std::max(0, sel - (VISIBLE - 1));
  for (int i = first; i <= (int) names.size() && i < first + VISIBLE; i++) {
    const int y = ROW * (1 + i - first);
    if (i == sel) {
      lv_obj_t *pill = lv_obj_create(body);
      lv_obj_remove_style_all(pill);
      lv_obj_set_pos(pill, scale_x(4), scale_y(y));
      lv_obj_set_size(pill, scale_x(152), scale_y(ROW));
      lv_obj_set_style_radius(pill, LV_RADIUS_CIRCLE, 0);
      lv_obj_set_style_bg_color(pill, lv_color_hex(TEXT), 0);
      lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);
    }
    auto label = [&](const char *text, int x, const lv_font_t *font) {
      lv_obj_t *l = lv_label_create(body);
      lv_label_set_text(l, text);
      lv_obj_set_pos(l, scale_x(x), scale_y(y + 4));
      lv_obj_set_style_text_font(l, font, 0);
      lv_obj_set_style_text_color(l, lv_color_hex(i == sel ? BG : TEXT), 0);
      return l;
    };
    if (i == 0) label(ICON_BACK, 12, icon_font);
    else if (i - 1 == shown) label(ICON_CHECK, 12, icon_font);
    lv_obj_t *name = label(i == 0 ? "Zurück" : names[i - 1].c_str(), 34, text_font);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(name, scale_x(114), lv_font_get_line_height(text_font));
  }
}

void settle_in(lv_obj_t *body) {
  lv_anim_delete(body, nullptr);
  lv_obj_set_y(body, scale_y(10));
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, body);
  lv_anim_set_values(&a, scale_y(10), 0);
  lv_anim_set_duration(&a, 220);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_set_exec_cb(&a, [](void *o, int32_t v) { lv_obj_set_y((lv_obj_t *) o, v); });
  lv_anim_start(&a);
}

}  // namespace esphome::radio_ui
