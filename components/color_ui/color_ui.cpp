#include "color_ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>

namespace color_ui {

Hooks hooks;

namespace {

constexpr int W = 160, H = 128;
constexpr int MARGIN = 8, TEXT_W = W - 2 * MARGIN;

constexpr uint32_t BLACK = 0x000000, WHITE = 0xFFFFFF;
constexpr uint32_t DARK_INK = 0x17181A;  // text on bright colours
constexpr uint32_t CLOCK_TEXT = 0xF1EEE8, CLOCK_DATE = 0x8D8A84;
constexpr uint32_t GREY = 0x34363B, DARK_GREY = 0x26282C;  // menu entries
constexpr uint32_t SELECTED = 0xF4F4F2;                    // selected menu entry
constexpr uint32_t VALUE_COLOR = 0x3E5C8A;                 // settings and updates
constexpr uint32_t NO_COVER = 0x3A3D44;
// Stations without a logo take one of these by their name.
constexpr uint32_t PALETTE[] = {0x1F5FA8, 0xB3262C, 0x16776F, 0x8A3FA0, 0xA8501C, 0x4C6B3A, 0x3F4FB0, 0xA0225F};

// Bands of the lists.
constexpr float BAND = 27, BAND_SELECTED = 58;

constexpr int DIM_STEPS[] = {0, 10, 15, 30, 60, 120, 300};
constexpr uint32_t MENU_MS = 20000, VOLUME_MS = 2000, IDLE_MS = 2000, GLIDE_MS = 160;

// ---------------- small helpers ----------------

struct Timer {
  bool on = false;
  uint32_t at = 0, ms = 0;
  void set(uint32_t duration) {
    on = true;
    at = hooks.millis();
    ms = duration;
  }
  bool running() {
    if (on && hooks.millis() - at >= ms) on = false;
    return on;
  }
};

/// A value that moves to its target within GLIDE_MS.
struct Glide {
  float from = 0, to = 0;
  uint32_t at = 0;
  float value() const {
    const float t = std::min(1.0f, (hooks.millis() - at) / (float) GLIDE_MS);
    return to + (from - to) * (1 - t) * (1 - t) * (1 - t);
  }
  void go(float target) {
    if (target == to) return;
    from = value();
    to = target;
    at = hooks.millis();
  }
  void jump(float target) { from = to = target; }
};

float clamp01(float v) { return std::max(0.0f, std::min(1.0f, v)); }

std::string printable(const std::string &s) {
  std::string out;
  for (const unsigned char c : s)
    if (c >= 0x20 && c != 0x7F) out += (char) c;
  return out;
}

// ---------------- colours ----------------

struct Rgb {
  float r, g, b;
};
Rgb rgb(uint32_t hex) { return {(float) (hex >> 16 & 0xFF), (float) (hex >> 8 & 0xFF), (float) (hex & 0xFF)}; }
uint32_t hex(const Rgb &c) { return (uint32_t) lroundf(c.r) << 16 | (uint32_t) lroundf(c.g) << 8 | (uint32_t) lroundf(c.b); }

uint32_t mix(uint32_t a, uint32_t b, float k) {
  const Rgb x = rgb(a), y = rgb(b);
  return hex({x.r + (y.r - x.r) * k, x.g + (y.g - x.g) * k, x.b + (y.b - x.b) * k});
}

/// Relative luminance as in WCAG, 0 to 1.
float luminance(const Rgb &c) {
  auto linear = [](float v) {
    v /= 255;
    return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
  };
  return 0.2126f * linear(c.r) + 0.7152f * linear(c.g) + 0.0722f * linear(c.b);
}

/// Darken a colour until its luminance is at most the limit; the hue stays.
uint32_t darken(uint32_t color, float limit) {
  Rgb c = rgb(color);
  while (luminance(c) > limit) c = {c.r * 0.97f, c.g * 0.97f, c.b * 0.97f};
  return hex(c);
}

/// A background and the text colour that is readable on it.
struct Look {
  uint32_t bg = BLACK, ink = WHITE;
};

Look look_of(uint32_t color) {
  if (luminance(rgb(color)) > 0.28f) return {color, DARK_INK};
  return {darken(color, 0.18f), WHITE};  // 4.5:1 against white
}

Rgb pixel(const lv_image_dsc_t *src, int x, int y) {
  const int stride = src->header.stride ? src->header.stride : src->header.w * 2;
  const uint16_t v = reinterpret_cast<const uint16_t *>(src->data + y * stride)[x];
  return {(v >> 11 & 0x1F) * 255 / 31.0f, (v >> 5 & 0x3F) * 255 / 63.0f, (v & 0x1F) * 255 / 31.0f};
}

/// The colour that stands out in an RGB565 picture, or fallback when it has only greys.
///
/// Every pixel counts for one of 18 hues, by its chroma. The result is the mean of the strongest hue and its
/// two neighbours, taken from their purest pixels only: the edges of letters are blends with the background.
uint32_t main_color(const lv_image_dsc_t *src, uint32_t fallback) {
  constexpr int BINS = 18;
  constexpr float MIN_CHROMA = 30;
  float weight[BINS] = {}, purest[BINS] = {};
  const int w = src->header.w, h = src->header.h;
  // Call use(colour, chroma, hue bin) for every pixel that is not grey.
  auto each = [&](auto use) {
    for (int y = 0; y < h; y++) {
      for (int x = 0; x < w; x++) {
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
  if (best_weight < w * h * 0.004f) return fallback;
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

// ---------------- drawing ----------------

/// One element of the screen.
struct Item {
  enum Kind { RECT, TEXT, IMAGE } kind = RECT;
  lv_area_t area{};  // where to draw it
  lv_area_t clip{};  // the part that is visible
  uint32_t color = 0;
  const lv_font_t *font = nullptr;
  std::string text;
  const lv_image_dsc_t *image = nullptr;
  int version = 0;  // of the pixels of the image

  bool operator==(const Item &o) const {
    return kind == o.kind && same(area, o.area) && same(clip, o.clip) && color == o.color && font == o.font &&
           text == o.text && image == o.image && version == o.version;
  }
  static bool same(const lv_area_t &a, const lv_area_t &b) {
    return a.x1 == b.x1 && a.y1 == b.y1 && a.x2 == b.x2 && a.y2 == b.y2;
  }
};

// The screen is a list of elements, back to front. Every sync builds it anew and redraws the elements that
// differ from the list on the display.
std::vector<Item> items, shown;
lv_obj_t *canvas = nullptr;
lv_area_t clip;

/// The common part of two areas; false when there is none.
bool overlap(lv_area_t &out, const lv_area_t &a, const lv_area_t &b) {
  out = {std::max(a.x1, b.x1), std::max(a.y1, b.y1), std::min(a.x2, b.x2), std::min(a.y2, b.y2)};
  return out.x1 <= out.x2 && out.y1 <= out.y2;
}

void clip_rows(int y0, int y1) { clip = {0, std::max(0, y0), W - 1, std::min(H, y1) - 1}; }
void clip_none() { clip_rows(0, H); }

void add(Item item) {
  lv_area_t visible;
  if (!overlap(visible, item.area, clip)) return;
  item.clip = visible;
  items.push_back(std::move(item));
}

void rect(int x, int y, int w, int h, uint32_t color) {
  if (w <= 0 || h <= 0) return;
  Item i;
  i.area = {x, y, x + w - 1, y + h - 1};
  i.color = color;
  add(std::move(i));
}

int text_width(const std::string &text, const lv_font_t *font) {
  lv_point_t size;
  lv_text_get_size(&size, text.c_str(), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_EXPAND);
  return size.x;
}

enum Align { LEFT, CENTER, RIGHT };

/// One line of text with its baseline at y; x is its left edge, centre or right edge.
void text(int x, int y, const std::string &s, const lv_font_t *font, uint32_t color, Align align = LEFT) {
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
  add(std::move(i));
}

/// Shorten text with dots until it fits.
std::string cut(std::string s, const lv_font_t *font, int width) {
  if (text_width(s, font) <= width) return s;
  while (!s.empty() && text_width(s + "…", font) > width) {
    // Remove a whole UTF-8 character.
    while (!s.empty() && (s.back() & 0xC0) == 0x80) s.pop_back();
    if (!s.empty()) s.pop_back();
  }
  while (!s.empty() && s.back() == ' ') s.pop_back();
  return s + "…";
}

struct Lines {
  const lv_font_t *font = nullptr;
  std::vector<std::string> lines;
  int size = 0;  // font size in pixels
};

struct Size {
  const lv_font_t *font;
  int size;
};

/// Set text in one line in the largest font of `one` that fits, else in two lines in the largest of `two`,
/// else cut off with dots.
Lines fit(const std::string &s, std::initializer_list<Size> one, std::initializer_list<Size> two, int width) {
  for (const Size &f : one)
    if (text_width(s, f.font) <= width) return {f.font, {s}, f.size};
  Lines out;
  for (const Size &f : two) {
    // Break at the last space that lets the first line fit.
    size_t space = std::string::npos;
    for (size_t p = s.find(' '); p != std::string::npos && text_width(s.substr(0, p), f.font) <= width; p = s.find(' ', p + 1))
      space = p;
    if (space == std::string::npos) {
      if (text_width(s, f.font) <= width) return {f.font, {s}, f.size};
      out = {f.font, {cut(s, f.font, width)}, f.size};
      continue;
    }
    const std::string rest = s.substr(space + 1);
    if (text_width(rest, f.font) <= width) return {f.font, {s.substr(0, space), rest}, f.size};
    out = {f.font, {s.substr(0, space), cut(rest, f.font, width)}, f.size};
  }
  return out;
}

void paint(lv_event_t *e) {
  lv_layer_t *layer = lv_event_get_layer(e);
  const lv_area_t before = layer->_clip_area;
  for (const Item &i : shown) {
    if (!overlap(layer->_clip_area, before, i.clip)) continue;
    if (i.kind == Item::RECT) {
      lv_draw_rect_dsc_t d;
      lv_draw_rect_dsc_init(&d);
      d.bg_color = lv_color_hex(i.color);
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

/// Put the new list on the display.
void commit() {
  for (size_t i = 0; i < std::max(items.size(), shown.size()); i++) {
    if (i < items.size() && i < shown.size() && items[i] == shown[i]) continue;
    if (i < items.size()) lv_obj_invalidate_area(canvas, &items[i].clip);
    if (i < shown.size()) lv_obj_invalidate_area(canvas, &shown[i].clip);
  }
  std::swap(items, shown);
}

// ---------------- state ----------------

enum Screen { BOOT, CLOCK, PLAY, LIST, VALUE, INFO, OTA };
enum Menu { STATIONS, SETTINGS, SOUND };

Screen screen = BOOT;
Menu menu = STATIONS;
State s;
Fonts font;

// Set by the event functions, handled by the next sync().
bool selected_event = false, volume_event = false, cover_event = false, logos_event = false;

Timer volume_shown;  // the volume covers the clock or the playing screen
Timer connecting;    // a station was picked and may still be connecting
Timer idle;          // the playing screen stays this long after the end
Timer menu_open;     // menus close without input
Timer connected;     // "Verbunden" on the startup screen
Timer ota_failed;

int sel = 0;           // selected entry of the list
Glide list_pos;        // follows sel
Setting setting = BASS;  // shown on the value screen
Glide level;           // filled part of the volume and value screens

std::vector<Look> station_looks;    // by station; filled on demand
std::vector<bool> station_look_ok;
uint16_t *cover_px = nullptr;  // copy of the cover, because the original is freed when a new one arrives
lv_image_dsc_t cover{};
bool has_cover = false;
int cover_version = 0;
uint32_t cover_color = NO_COVER;

int station_count() { return s.stations != nullptr ? (int) s.stations->size() : 0; }
std::string station_name(int i) { return i >= 0 && i < station_count() ? (*s.stations)[i] : ""; }

/// The colour of a station: from its logo, or from the palette while there is none.
Look station_look(int i) {
  if (i < 0 || i >= station_count()) return {DARK_GREY, WHITE};
  if ((int) station_looks.size() != station_count()) {
    station_looks.assign(station_count(), {});
    station_look_ok.assign(station_count(), false);
  }
  if (!station_look_ok[i]) {
    uint32_t hash = 2166136261u;
    for (const unsigned char c : station_name(i)) hash = (hash ^ c) * 16777619u;
    const lv_image_dsc_t *logo = hooks.logo(i);
    station_looks[i] = look_of(logo != nullptr ? main_color(logo, DARK_GREY) : PALETTE[hash % std::size(PALETTE)]);
    station_look_ok[i] = true;
  }
  return station_looks[i];
}

void load_cover() {
  const lv_image_dsc_t *src = hooks.cover();
  has_cover = false;
  cover_color = NO_COVER;
  cover_version++;
  if (src == nullptr) return;
  if (cover_px == nullptr) cover_px = static_cast<uint16_t *>(lv_malloc(ART * ART * 2));
  if (cover_px == nullptr) return;
  for (int y = 0; y < ART; y++) {
    for (int x = 0; x < ART; x++) {
      const Rgb c = pixel(src, x * src->header.w / ART, y * src->header.h / ART);
      cover_px[y * ART + x] = (uint16_t) (lroundf(c.r) >> 3 << 11 | lroundf(c.g) >> 2 << 5 | lroundf(c.b) >> 3);
    }
  }
  cover.header.magic = LV_IMAGE_HEADER_MAGIC;
  cover.header.cf = LV_COLOR_FORMAT_RGB565;
  cover.header.w = cover.header.h = ART;
  cover.header.stride = ART * 2;
  cover.data_size = ART * ART * 2;
  cover.data = reinterpret_cast<const uint8_t *>(cover_px);
  has_cover = true;
  cover_color = main_color(&cover, NO_COVER);
}

float volume() { return s.muted ? 0 : s.volume; }

std::string number_text(int v) {
  char buf[12];
  snprintf(buf, sizeof(buf), "%d", v);
  return buf;
}

std::string clock_text() {
  if (!s.time_valid) return "";
  char buf[16];
  snprintf(buf, sizeof(buf), "%02d:%02d", s.hour, s.minute);
  return buf;
}

std::string gain_text(float v) {
  char buf[12];
  if (std::fabs(v) < 0.01f) return "0";
  snprintf(buf, sizeof(buf), std::fabs(v - std::round(v)) < 0.01f ? "%+.0f" : "%+.1f", v);
  return buf;
}

int dim_step() {
  const float v = hooks.get(DIM);
  int best = 0;
  for (size_t i = 1; i < std::size(DIM_STEPS); i++)
    if (std::fabs(DIM_STEPS[i] - v) < std::fabs(DIM_STEPS[best] - v)) best = i;
  return best;
}

/// The dim time as number and unit, "Aus" without a unit.
std::pair<std::string, std::string> dim_text() {
  const int v = lroundf(hooks.get(DIM));
  if (v <= 0) return {"Aus", ""};
  if (v >= 60 && v % 60 == 0) return {number_text(v / 60), "min"};
  return {number_text(v), "s"};
}

const char *setting_name(Setting k) {
  static const char *const NAMES[] = {"Bass", "Mitten", "Höhen", "Abdunkeln"};
  return NAMES[k];
}

/// A setting's value as a part of its range.
float setting_part(Setting k) {
  if (k == DIM) return dim_step() / (float) (std::size(DIM_STEPS) - 1);
  return k == BASS ? hooks.get(k) / 9 : (hooks.get(k) + 12) / 18;
}

// ---------------- lists ----------------

struct Entry {
  std::string text, value;
  Look look;
  bool playing = false;
};

int entry_count() { return menu == STATIONS ? 1 + station_count() : menu == SETTINGS && hooks.next_ui ? 5 : 4; }

Entry entry(int i) {
  Entry e;
  e.look = {i % 2 ? DARK_GREY : GREY, WHITE};
  if (menu == STATIONS) {
    if (i == 0) {
      e.text = "Einstellungen";
    } else {
      e.text = station_name(i - 1);
      e.look = station_look(i - 1);
      e.playing = s.playing && s.source == RADIO && s.station == i - 1;
    }
  } else if (i == 0) {
    e.text = "Zurück";
  } else if (menu == SOUND) {
    e.text = setting_name((Setting) (i - 1));
    e.value = gain_text(hooks.get((Setting) (i - 1)));
  } else if (i == 2) {
    const auto [number, unit] = dim_text();
    e.text = setting_name(DIM);
    e.value = unit.empty() ? number : number + " " + unit;
  } else {
    e.text = i == 1 ? "Klang" : i == 3 ? "Info" : "Oberfläche";
  }
  return e;
}

void open_list(Menu next, int selected) {
  screen = LIST;
  menu = next;
  sel = std::clamp(selected, 0, entry_count() - 1);
  list_pos.jump(sel);
  menu_open.set(MENU_MS);
}

void open_stations() { open_list(STATIONS, 1 + s.station); }

void open_value(Setting k) {
  screen = VALUE;
  setting = k;
  level.jump(setting_part(k));
}

void close_value() {
  if (setting == DIM) {
    open_list(SETTINGS, 2);
  } else {
    open_list(SOUND, 1 + setting);
  }
}

void open(Screen next) {
  if (next == PLAY) idle.set(IDLE_MS);
  screen = next;
}

void home() { open(s.playing || connecting.running() ? PLAY : CLOCK); }

// ---------------- screens ----------------

/// Playing bars with their bottom edge at y; they rest at 3 px unless they move.
void bars(int x, int y, uint32_t color, bool moving) {
  static const float SPEED[] = {9.0f, 6.5f, 7.8f};
  const float t = hooks.millis() % 600000 / 1000.0f;
  for (int i = 0; i < 3; i++) {
    const int h = 3 + (moving ? (int) (8 * std::fabs(std::sin(t * SPEED[i] + i))) : 0);
    rect(x + i * 4, y - h, 3, h, color);
  }
}

/// The screen filled from the bottom: the filled part is a lighter shade.
void fill_screen(const Look &look, float part) {
  const int h = lroundf(clamp01(part) * H);
  rect(0, 0, W, H - h, mix(look.bg, BLACK, look.ink == WHITE ? 0.35f : 0.15f));
  rect(0, H - h, W, h, mix(look.bg, WHITE, 0.22f));
}

/// Lines of text with the baseline of the last one at y.
void lines_up(const Lines &l, int y, uint32_t color) {
  const int step = lroundf(l.size * 0.92f);
  for (size_t i = 0; i < l.lines.size(); i++)
    text(MARGIN, y - step * (int) (l.lines.size() - 1 - i), l.lines[i], l.font, color);
}

Lines fit_large(const std::string &s) {
  return fit(s, {{font.bold58, 58}, {font.bold46, 46}, {font.bold35, 35}},
             {{font.bold46, 46}, {font.bold35, 35}, {font.bold29, 29}, {font.bold25, 25}, {font.bold21, 21}, {font.bold17, 17}}, W - MARGIN - 4);
}

void draw_boot() {
  rect(0, 0, W, H, DARK_GREY);
  if (!s.wifi && !s.wifi_setup) {
    // A block runs back and forth until Wi-Fi connects.
    const int x = lroundf((W - 48) * (0.5f - 0.5f * std::cos(hooks.millis() % 2400 / 2400.0f * 2 * (float) M_PI)));
    rect(x, ART, 48, H - ART, GREY);
  }
  text(MARGIN, 58, "Web Radio", font.bold29, WHITE);
  if (s.wifi_setup) {
    text(MARGIN, 97, "WLAN einrichten:", font.medium15, WHITE);
    text(MARGIN, 116, cut(s.ap_ssid, font.bold17, TEXT_W), font.bold17, WHITE);
  } else {
    text(MARGIN, 106, s.wifi ? "Verbunden" : "Verbinde mit WLAN …", font.medium15, WHITE);
  }
}

void draw_station(bool pending) {
  const Look look = station_look(s.station);
  const uint32_t soft = mix(look.bg, look.ink, 0.85f);
  rect(0, 0, W, H, look.bg);
  if (pending) {
    text(MARGIN, 20, "Verbinde …", font.medium15, soft);
  } else {
    bars(MARGIN + 1, 20, look.ink, !s.paused);
  }
  text(W - MARGIN, 20, clock_text(), font.medium15, soft, RIGHT);
  lines_up(fit_large(station_name(s.station)), 115, look.ink);
}

/// A track. The lower part fills from the left with the position.
void draw_track() {
  const uint32_t bg = darken(cover_color, 0.10f), soft = mix(bg, WHITE, 0.85f), softer = mix(bg, WHITE, 0.75f);
  rect(0, 0, W, H, bg);
  const bool timed = !s.live && s.len_s > 0;
  if (timed) rect(0, ART, lroundf(clamp01(s.pos_s / s.len_s) * W), H - ART, mix(bg, WHITE, 0.18f));
  int x = MARGIN;
  if (has_cover) {
    Item i;
    i.kind = Item::IMAGE;
    i.area = {0, 0, ART - 1, ART - 1};
    i.image = &cover;
    i.version = cover_version;
    add(std::move(i));
    x = ART + 9;
  }
  text(W - MARGIN, 20, clock_text(), font.medium15, soft, RIGHT);
  text(x, 50, s.source == AIRPLAY ? "AirPlay" : "Sendspin", font.medium15, softer);
  if (s.paused) {
    text(x, 68, "Pause", font.bold17, WHITE);
  } else if (timed) {
    const int left = std::max(0.0f, s.len_s - s.pos_s);
    char buf[16];
    if (left >= 3600)
      snprintf(buf, sizeof(buf), "-%d:%02d:%02d", left / 3600, left / 60 % 60, left % 60);
    else
      snprintf(buf, sizeof(buf), "-%d:%02d", left / 60, left % 60);
    text(x, 68, buf, font.bold17, WHITE);
  } else {
    bars(x + 1, 67, WHITE, true);
  }
  const std::string title = printable(s.title), artist = printable(s.artist);
  const Lines l = fit(title.empty() ? "Kein Titel" : title, {{font.bold21, 21}, {font.bold17, 17}}, {{font.bold17, 17}}, TEXT_W);
  const bool two = l.lines.size() > 1;
  for (size_t i = 0; i < l.lines.size(); i++) text(MARGIN, (two ? 90 : 97) + 16 * (int) i, l.lines[i], l.font, WHITE);
  text(MARGIN, two ? 123 : 117, cut(artist, font.medium15, TEXT_W), font.medium15, soft);
}

void draw_volume(const Look &look) {
  level.go(volume());
  fill_screen(look, level.value());
  const int percent = lroundf(volume() * 100);
  if (percent == 0) {
    text(W / 2, 81, "Stumm", font.bold46, look.ink, CENTER);
  } else {
    text(W / 2, 95, number_text(percent), font.number92, look.ink, CENTER);
  }
}

/// Returns false to leave the display as it is.
bool draw_play() {
  // A picked station is shown right away, before it plays.
  const bool pending = connecting.running() && (s.source != RADIO || !s.playing);
  const bool radio = pending || s.source == RADIO;
  if (volume_shown.running()) {
    draw_volume(radio || s.source == NONE ? station_look(s.station) : Look{darken(cover_color, 0.10f), WHITE});
  } else if (radio) {
    draw_station(pending);
  } else if (s.source != NONE) {
    draw_track();
  } else {
    return false;  // what played stays on screen until the clock returns
  }
  return true;
}

void draw_clock() {
  if (volume_shown.running()) {
    draw_volume(station_look(s.station));
    return;
  }
  static const char *const DAYS[] = {"Sonntag", "Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag", "Samstag"};
  static const char *const MONTHS[] = {"Januar", "Februar", "März", "April", "Mai", "Juni", "Juli",
                                       "August", "September", "Oktober", "November", "Dezember"};
  rect(0, 0, W, H, BLACK);
  text(W / 2, 84, s.time_valid ? clock_text() : "--:--", font.number74, CLOCK_TEXT, CENTER);
  if (!s.time_valid) return;
  const std::string day = DAYS[s.weekday % 7], rest = ", " + number_text(s.day) + ". " + MONTHS[(s.month + 11) % 12];
  const bool fits = text_width(day + rest, font.medium15) <= TEXT_W;
  text(W / 2, 112, (fits ? day : day.substr(0, 2)) + rest, font.medium15, CLOCK_DATE, CENTER);
}

/// Bands over the full width; the selected one is taller. All heights follow list_pos.
void draw_list() {
  sel = std::clamp(sel, 0, entry_count() - 1);
  list_pos.go(sel);
  const float pos = list_pos.value();
  rect(0, 0, W, H, BLACK);
  auto height = [pos](int i) { return BAND + (BAND_SELECTED - BAND) * std::max(0.0f, 1 - std::fabs(i - pos)); };
  int i = (int) std::floor(pos);
  float y = H / 2 - (pos - i) * (BAND + BAND_SELECTED) / 2 - height(i) / 2;
  while (i > 0 && y > 0) y -= height(--i);
  for (; i < entry_count() && y < H; y += height(i++)) {
    const int y0 = lroundf(y), y1 = lroundf(y + height(i)), centre = (y0 + y1) / 2;
    const bool selected = std::fabs(i - pos) < 0.5f;
    Entry e = entry(i);
    if (menu != STATIONS || i == 0) {
      const float near = std::max(0.0f, 1 - std::fabs(i - pos));
      e.look = {mix(e.look.bg, SELECTED, near), selected ? DARK_INK : WHITE};
    }
    clip_rows(y0, y1 - 1);  // a line of the background separates the bands
    rect(0, y0, W, y1 - y0, e.look.bg);
    const uint32_t ink = selected ? e.look.ink : mix(e.look.bg, e.look.ink, 0.78f);
    int width = TEXT_W;
    if (!e.value.empty()) {
      text(W - MARGIN, centre + 6, e.value, font.medium17, ink, RIGHT);
      width -= text_width(e.value, font.medium17) + 8;
    }
    if (e.playing) {
      bars(W - MARGIN - 11, centre + 5, ink, !s.paused);
      width -= 17;
    }
    if (selected) {
      const Lines l = fit(e.text, {{font.bold35, 35}, {font.bold29, 29}, {font.bold25, 25}}, {{font.bold25, 25}, {font.bold21, 21}, {font.bold17, 17}}, width);
      const int step = lroundf(l.size * 0.95f), n = l.lines.size();
      for (int k = 0; k < n; k++)
        text(MARGIN, lroundf(centre + l.size * 0.35f - step * (n - 1) / 2.0f) + step * k, l.lines[k], l.font, ink);
    } else {
      text(MARGIN, centre + 6, cut(e.text, font.medium17, width), font.medium17, ink);
    }
    clip_none();
  }
}

void draw_value() {
  level.go(setting_part(setting));
  fill_screen({VALUE_COLOR, WHITE}, level.value());
  text(MARGIN, 22, setting_name(setting), font.medium17, WHITE);
  const auto [number, unit] = setting == DIM ? dim_text() : std::make_pair(gain_text(hooks.get(setting)), std::string("dB"));
  text(W / 2, 90, number, unit.empty() ? font.bold58 : font.number74, WHITE, CENTER);
  text(W - MARGIN, 118, unit, font.medium17, WHITE, RIGHT);
}

void draw_info() {
  rect(0, 0, W, H, DARK_GREY);
  int y = 20;
  for (const auto &[name, value] : hooks.info()) {
    text(MARGIN, y, name, font.medium15, 0xA6A8AD);
    text(W - MARGIN, y, cut(value, font.medium15, TEXT_W - 8 - text_width(name, font.medium15)), font.medium15, WHITE, RIGHT);
    y += 20;
  }
}

void draw() {
  items.clear();
  clip_none();
  switch (screen) {
    case BOOT: draw_boot(); break;
    case CLOCK: draw_clock(); break;
    case PLAY:
      if (!draw_play()) return;
      break;
    case LIST: draw_list(); break;
    case VALUE: draw_value(); break;
    case INFO: draw_info(); break;
    case OTA: return;
  }
  commit();
}

float ota_percent = 0;

/// The update screen. With a message it shows that instead of the percentage.
void draw_ota(uint32_t color, const char *message) {
  items.clear();
  clip_none();
  fill_screen({color, WHITE}, ota_percent / 100);
  if (message != nullptr) {
    lines_up(fit_large(message), 115, WHITE);
  } else {
    text(MARGIN, 22, "Update", font.medium17, WHITE);
    text(W / 2, 95, number_text(lroundf(ota_percent)), font.number92, WHITE, CENTER);
  }
  commit();
  lv_task_handler();
}

}  // namespace

// ---------------- interface ----------------

void start(lv_obj_t *parent, const Fonts &fonts) {
  if (canvas != nullptr) return;
  font = fonts;
  lv_obj_remove_flag(parent, LV_OBJ_FLAG_SCROLLABLE);
  canvas = lv_obj_create(parent);
  lv_obj_remove_style_all(canvas);
  lv_obj_set_size(canvas, W, H);
  lv_obj_remove_flag(canvas, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(canvas, paint, LV_EVENT_DRAW_MAIN, nullptr);
}

void show() {
  screen = hooks.read().wifi ? CLOCK : BOOT;
  connected.on = connecting.on = volume_shown.on = false;
  cover_event = logos_event = true;
  sync();
}

void sync() {
  if (canvas == nullptr) return;
  s = hooks.read();

  if (logos_event) {
    logos_event = false;
    station_looks.clear();
  }
  if (cover_event) {
    cover_event = false;
    load_cover();
  }
  if (selected_event) {
    selected_event = false;
    connecting.set(15000);
    if (screen != BOOT && screen != OTA) open(PLAY);
  }
  if (volume_event) {
    volume_event = false;
    volume_shown.set(VOLUME_MS);
  }
  if (s.playing) {
    idle.set(IDLE_MS);
    // The previous station may still count as playing for a moment after a change.
    if (connecting.running() && hooks.millis() - connecting.at > 3000) connecting.on = false;
  }

  switch (screen) {
    case BOOT:
      if (!s.wifi) connected.on = false;
      else if (!connected.on) connected.set(700);
      else if (!connected.running()) home();
      break;
    case CLOCK:
      if (s.playing) open(PLAY);
      break;
    case PLAY:
      if (!s.playing && !connecting.running() && !idle.running()) open(CLOCK);
      break;
    case LIST:
    case VALUE:
    case INFO:
      if (!menu_open.running()) home();
      break;
    case OTA:
      if (ota_failed.on && !ota_failed.running()) home();
      break;
  }
  // Outside the volume screen the level follows at once, so that the screen opens at the old volume.
  if (screen != VALUE && !volume_shown.running()) level.jump(volume());
  draw();
}

void station_selected() { selected_event = true; }
void volume_changed() { volume_event = true; }
void cover_changed() { cover_event = true; }
void logos_changed() { logos_event = true; }

void turn(int dir) {
  menu_open.set(MENU_MS);
  if (screen == CLOCK || screen == PLAY) {
    hooks.volume_step(dir);
  } else if (screen == LIST) {
    sel = std::clamp(sel + dir, 0, entry_count() - 1);
  } else if (screen == VALUE) {
    if (setting == DIM) {
      hooks.set(DIM, DIM_STEPS[std::clamp(dim_step() + dir, 0, (int) std::size(DIM_STEPS) - 1)]);
    } else {
      hooks.set(setting, std::clamp(hooks.get(setting) + 0.5f * dir, setting == BASS ? 0.0f : -12.0f, setting == BASS ? 9.0f : 6.0f));
    }
  }
}

void click() {
  menu_open.set(MENU_MS);
  if (screen == CLOCK || screen == PLAY) {
    open_stations();
  } else if (screen == VALUE) {
    close_value();
  } else if (screen == INFO) {
    open_list(SETTINGS, 3);
  } else if (screen == LIST) {
    if (menu == STATIONS) {
      if (sel == 0) open_list(SETTINGS, 1);
      else hooks.play(sel - 1);
    } else if (sel == 0) {
      hold();
    } else if (menu == SOUND) {
      open_value((Setting) (sel - 1));
    } else if (sel == 1) {
      open_list(SOUND, 1);
    } else if (sel == 2) {
      open_value(DIM);
    } else if (sel == 3) {
      open(INFO);
    } else {
      hooks.next_ui();
    }
  }
}

/// One level back. On the playing screen: stop, then the station list.
void hold() {
  menu_open.set(MENU_MS);
  if (screen == PLAY) {
    connecting.on = false;
    hooks.stop();
    open_stations();
  } else if (screen == VALUE) {
    close_value();
  } else if (screen == INFO) {
    open_list(SETTINGS, 3);
  } else if (screen == LIST) {
    if (menu == STATIONS) home();
    else if (menu == SETTINGS) open_list(STATIONS, 0);
    else open_list(SETTINGS, 1);
  }
}

void ota_begin() {
  screen = OTA;
  ota_failed.on = false;
  ota_progress(0);
}

void ota_progress(float percent) {
  ota_percent = percent;
  draw_ota(VALUE_COLOR, nullptr);
}

void ota_end() {
  ota_percent = 100;
  draw_ota(VALUE_COLOR, "Update fertig");
}

void ota_error() {
  ota_failed.set(5000);
  draw_ota(0x6A6C72, "Update fehlgeschlagen");
}

}  // namespace color_ui
