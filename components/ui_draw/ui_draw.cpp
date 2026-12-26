#include "ui_draw.h"

#include <algorithm>
#include <cmath>

namespace ui_draw {

// ---------------- colours ----------------

Rgb rgb(uint32_t hex) { return {(float) (hex >> 16 & 0xFF), (float) (hex >> 8 & 0xFF), (float) (hex & 0xFF)}; }
uint32_t hex(const Rgb &c) { return (uint32_t) lroundf(c.r) << 16 | (uint32_t) lroundf(c.g) << 8 | (uint32_t) lroundf(c.b); }

uint32_t mix(uint32_t a, uint32_t b, float k) {
  const Rgb x = rgb(a), y = rgb(b);
  return hex({x.r + (y.r - x.r) * k, x.g + (y.g - x.g) * k, x.b + (y.b - x.b) * k});
}

// Relative luminance as in WCAG, 0 to 1.
static float luminance(const Rgb &c) {
  auto linear = [](float v) {
    v /= 255;
    return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
  };
  return 0.2126f * linear(c.r) + 0.7152f * linear(c.g) + 0.0722f * linear(c.b);
}

uint32_t darken(uint32_t color, float limit) {
  Rgb c = rgb(color);
  while (luminance(c) > limit) c = {c.r * 0.97f, c.g * 0.97f, c.b * 0.97f};
  return hex(c);
}

Look look_of(uint32_t color, uint32_t dark_ink) {
  if (luminance(rgb(color)) > 0.28f) return {color, dark_ink};
  return {darken(color, 0.18f), WHITE};  // 4.5:1 against white
}

Rgb pixel(const lv_image_dsc_t *src, int x, int y) {
  const int stride = src->header.stride ? src->header.stride : src->header.w * 2;
  const uint16_t v = reinterpret_cast<const uint16_t *>(src->data + y * stride)[x];
  return {(v >> 11 & 0x1F) * 255 / 31.0f, (v >> 5 & 0x3F) * 255 / 63.0f, (v & 0x1F) * 255 / 31.0f};
}

// Every pixel counts for one of 18 hues, by its chroma. The result is the mean of the strongest hue and its
// two neighbours, taken from their purest pixels only: the edges of letters are blends with the background.
// Of large pictures only every few pixels count.
uint32_t main_color(const lv_image_dsc_t *src, uint32_t fallback) {
  constexpr int BINS = 18;
  constexpr float MIN_CHROMA = 30;
  float weight[BINS] = {}, purest[BINS] = {};
  const int w = src->header.w, h = src->header.h, step = std::max(1, w / 80);
  // Call use(colour, chroma, hue bin) for every pixel that is not grey.
  auto each = [&](auto use) {
    for (int y = 0; y < h; y += step) {
      for (int x = 0; x < w; x += step) {
        const Rgb c = pixel(src, x, y);
        const float hi = std::max({c.r, c.g, c.b}), chroma = hi - std::min({c.r, c.g, c.b});
        if (chroma < MIN_CHROMA) continue;
        float hue = hi == c.r ? (c.g - c.b) / chroma : hi == c.g ? 2 + (c.b - c.r) / chroma : 4 + (c.r - c.g) / chroma;
        if (hue < 0) hue += 6;
        use(c, chroma, (int) (hue / 6 * BINS) % BINS);
      }
    }
  };
  each([&](const Rgb &, float chroma, int bin) {
    weight[bin] += chroma / 255;
    purest[bin] = std::max(purest[bin], chroma);
  });
  int best = 0;
  float best_weight = 0, limit = 0;
  for (int i = 0; i < BINS; i++) {
    const int l = (i + BINS - 1) % BINS, n = (i + 1) % BINS;
    const float sum = weight[l] + weight[i] + weight[n];
    if (sum <= best_weight) continue;
    best = i;
    best_weight = sum;
    limit = 0.75f * std::max({purest[l], purest[i], purest[n]});
  }
  if (best_weight < (w / step) * (h / step) * 0.004f) return fallback;
  Rgb sum{0, 0, 0};
  int count = 0;
  each([&](const Rgb &c, float chroma, int bin) {
    const int distance = (bin - best + BINS) % BINS;
    if (chroma < limit || (distance > 1 && distance < BINS - 1)) return;
    sum = {sum.r + c.r, sum.g + c.g, sum.b + c.b};
    count++;
  });
  return hex({sum.r / count, sum.g / count, sum.b / count});
}

// ---------------- text ----------------

std::string printable(const std::string &s) {
  std::string out;
  for (const unsigned char c : s)
    if (c >= 0x20 && c != 0x7F) out += (char) c;
  return out;
}

int text_width(const std::string &text, const lv_font_t *font) {
  lv_point_t size;
  lv_text_get_size(&size, text.c_str(), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_EXPAND);
  return size.x;
}

std::string cut(std::string s, const lv_font_t *font, int width) {
  if (text_width(s, font) <= width) return s;
  while (!s.empty() && text_width(s + "…", font) > width) {
    // Remove a whole UTF-8 character.
    while (!s.empty() && (s.back() & 0xC0) == 0x80) s.pop_back();
    if (!s.empty()) s.pop_back();
  }
  while (!s.empty() && (s.back() == ' ' || s.back() == '&')) s.pop_back();
  return s + "…";
}

// ---------------- canvas ----------------

bool overlap(lv_area_t &out, const lv_area_t &a, const lv_area_t &b) {
  out = {std::max(a.x1, b.x1), std::max(a.y1, b.y1), std::min(a.x2, b.x2), std::min(a.y2, b.y2)};
  return out.x1 <= out.x2 && out.y1 <= out.y2;
}

static bool same(const lv_area_t &a, const lv_area_t &b) {
  return a.x1 == b.x1 && a.y1 == b.y1 && a.x2 == b.x2 && a.y2 == b.y2;
}

bool Canvas::Item::operator==(const Item &o) const {
  return kind == o.kind && same(area, o.area) && same(clip, o.clip) && color == o.color && radius == o.radius &&
         font == o.font && text == o.text && image == o.image && version == o.version;
}

void Canvas::create(lv_obj_t *parent, int width, int height) {
  this->width_ = width;
  this->height_ = height;
  this->obj = lv_obj_create(parent);
  lv_obj_remove_style_all(this->obj);
  lv_obj_set_size(this->obj, width, height);
  lv_obj_remove_flag(this->obj, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(this->obj, paint_, LV_EVENT_DRAW_MAIN, this);
}

void Canvas::begin() {
  this->items_.clear();
  this->clip_none();
}

void Canvas::commit() {
  auto &items = this->items_, &shown = this->shown_;
  for (size_t i = 0; i < std::max(items.size(), shown.size()); i++) {
    if (i < items.size() && i < shown.size() && items[i] == shown[i]) continue;
    if (i < items.size()) lv_obj_invalidate_area(this->obj, &items[i].clip);
    if (i < shown.size()) lv_obj_invalidate_area(this->obj, &shown[i].clip);
  }
  std::swap(items, shown);
}

void Canvas::clip_rows(int y0, int y1) {
  this->clip = {0, std::max(0, y0), this->width_ - 1, std::min(this->height_, y1) - 1};
}

void Canvas::add_(Item item) {
  if (!overlap(item.clip, item.area, this->clip)) return;
  this->items_.push_back(std::move(item));
}

void Canvas::rect(int x, int y, int w, int h, uint32_t color, int radius) {
  if (w <= 0 || h <= 0) return;
  Item i;
  i.area = {x, y, x + w - 1, y + h - 1};
  i.color = color;
  i.radius = radius;
  this->add_(std::move(i));
}

void Canvas::picture(int x, int y, const lv_image_dsc_t *image, int version) {
  Item i;
  i.kind = Item::IMAGE;
  i.area = {x, y, x + (int) image->header.w - 1, y + (int) image->header.h - 1};
  i.image = image;
  i.version = version;
  this->add_(std::move(i));
}

void Canvas::text(int x, int y, const std::string &s, const lv_font_t *font, uint32_t color, Align align) {
  if (s.empty()) return;
  const int w = text_width(s, font);
  if (align == CENTER) x -= w / 2;
  if (align == RIGHT) x -= w;
  Item i;
  i.kind = Item::TEXT;
  const int top = y - (font->line_height - font->base_line);
  i.area = {x, top, x + w - 1, top + font->line_height - 1};
  i.color = color;
  i.font = font;
  i.text = s;
  this->add_(std::move(i));
}

void Canvas::paint_(lv_event_t *e) {
  const auto *canvas = static_cast<const Canvas *>(lv_event_get_user_data(e));
  lv_layer_t *layer = lv_event_get_layer(e);
  const lv_area_t before = layer->_clip_area;
  for (const Item &i : canvas->shown_) {
    if (!overlap(layer->_clip_area, before, i.clip)) continue;
    if (i.kind == Item::RECT) {
      lv_draw_rect_dsc_t d;
      lv_draw_rect_dsc_init(&d);
      d.bg_color = lv_color_hex(i.color);
      d.radius = i.radius;
      lv_draw_rect(layer, &d, &i.area);
    } else if (i.kind == Item::TEXT) {
      lv_draw_label_dsc_t d;
      lv_draw_label_dsc_init(&d);
      d.font = i.font;
      d.color = lv_color_hex(i.color);
      d.flag = LV_TEXT_FLAG_EXPAND;
      d.text = i.text.c_str();
      d.text_local = 1;
      lv_draw_label(layer, &d, &i.area);
    } else {
      lv_draw_image_dsc_t d;
      lv_draw_image_dsc_init(&d);
      d.src = i.image;
      lv_draw_image(layer, &d, &i.area);
    }
  }
  layer->_clip_area = before;
}

}  // namespace ui_draw
