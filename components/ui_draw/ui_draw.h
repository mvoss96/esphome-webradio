// Drawing helpers for the UIs that draw their screens themselves: colours, text and a canvas that redraws only
// what changed.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <lvgl.h>

namespace ui_draw {

constexpr uint32_t BLACK = 0x000000, WHITE = 0xFFFFFF;

// ---------------- colours ----------------

struct Rgb {
  float r, g, b;
};
Rgb rgb(uint32_t hex);
uint32_t hex(const Rgb &c);

/// Blend from a (k = 0) to b (k = 1).
uint32_t mix(uint32_t a, uint32_t b, float k);

/// Darken a colour until its luminance (WCAG, 0 to 1) is at most the limit; the hue stays.
uint32_t darken(uint32_t color, float limit);

/// A background and the text colour that is readable on it.
struct Look {
  uint32_t bg = BLACK, ink = WHITE;
};

/// Bright colours stay and take dark_ink, others are darkened until white is readable on them.
Look look_of(uint32_t color, uint32_t dark_ink);

/// A pixel of an RGB565 picture.
Rgb pixel(const lv_image_dsc_t *src, int x, int y);

/// The colour that stands out in an RGB565 picture, or fallback when it has only greys.
uint32_t main_color(const lv_image_dsc_t *src, uint32_t fallback);

// ---------------- text ----------------

/// The text without control characters.
std::string printable(const std::string &s);

int text_width(const std::string &text, const lv_font_t *font);

/// Shorten text with dots until it fits.
std::string cut(std::string s, const lv_font_t *font, int width);

// ---------------- canvas ----------------

/// The common part of two areas; false when there is none.
bool overlap(lv_area_t &out, const lv_area_t &a, const lv_area_t &b);

enum Align { LEFT, CENTER, RIGHT };

/// A screen as a list of elements, back to front. Every begin() ... commit() builds the list anew and redraws
/// the elements that differ from the list on the display.
class Canvas {
 public:
  lv_obj_t *obj = nullptr;  // nullptr before create()
  lv_area_t clip{};         // new elements are cut off at its edges

  /// Create the drawing area on parent. The canvas must stay at its address afterwards.
  void create(lv_obj_t *parent, int width, int height);

  void begin();
  void commit();

  void clip_rows(int y0, int y1);
  void clip_none() { this->clip_rows(0, this->height_); }

  void rect(int x, int y, int w, int h, uint32_t color, int radius = 0);
  /// Raise version when the pixels of the image change.
  void picture(int x, int y, const lv_image_dsc_t *image, int version);
  /// One line of text with its baseline at y; x is its left edge, centre or right edge.
  void text(int x, int y, const std::string &s, const lv_font_t *font, uint32_t color, Align align = LEFT);

 private:
  struct Item {
    enum Kind { RECT, TEXT, IMAGE } kind = RECT;
    lv_area_t area{};  // where to draw it
    lv_area_t clip{};  // the part that is visible
    uint32_t color = 0;
    int radius = 0;
    const lv_font_t *font = nullptr;
    std::string text;
    const lv_image_dsc_t *image = nullptr;
    int version = 0;  // of the pixels of the image

    bool operator==(const Item &o) const;
  };

  void add_(Item item);
  static void paint_(lv_event_t *e);

  int width_ = 0, height_ = 0;
  std::vector<Item> items_, shown_;
};

}  // namespace ui_draw
