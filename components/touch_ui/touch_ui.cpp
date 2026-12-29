#include "touch_ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>

#include "esphome/components/ui_draw/ui_draw.h"

namespace touch_ui {

Hooks hooks;

namespace {

using namespace ui_draw;

constexpr int W = 800, H = 480;
constexpr int MARGIN = 40, TEXT_W = W - 2 * MARGIN;
constexpr int ART_SMALL = ART / 2;  // cover above the controls

constexpr int PANEL_H = 240, ROW_H = PANEL_H / 2;     // controls: the volume above the buttons
constexpr int BAR_H = 96;                             // buttons below the other screens
constexpr int TILE_H = (H - BAR_H) / 3;               // stations, three by three
constexpr int SETTING_H = (H - BAR_H) / 4;
constexpr int SCROLL_START = 16;                      // a finger that moves further scrolls instead of tapping

constexpr uint32_t DARK_INK = 0x101418;  // text on bright colours
constexpr uint32_t DARK = 0x101214;      // menus and startup
constexpr uint32_t CLOCK_PANEL = 0x1B1D20;
constexpr uint32_t CLOCK_TEXT = 0xF1EEE8, SOFT = 0xA6A8AD;
constexpr uint32_t UPDATE_COLOR = 0x3E5C8A, FAILED_COLOR = 0x6A6C72;
constexpr uint32_t NO_COVER = 0x3A3D44;
// Stations without a logo take one of these by their name.
constexpr uint32_t PALETTE[] = {0x1F5FA8, 0xB3262C, 0x16776F, 0x8A3FA0, 0xA8501C, 0x4C6B3A, 0x3F4FB0, 0xA0225F};

constexpr int DIM_STEPS[] = {0, 10, 15, 30, 60, 120, 300};
constexpr uint32_t CONTROLS_MS = 6000, MENU_MS = 20000, IDLE_MS = 2000, GLIDE_MS = 200;
constexpr uint32_t VOLUME_MS = 120;  // shortest time between two volume changes; more of them are audible

// Code points of Material Icons.
constexpr uint16_t ICON_LIST = 0xE241, ICON_STOP = 0xE047, ICON_PLAY = 0xE037, ICON_PAUSE = 0xE034, ICON_VOLUME = 0xE050,
                   ICON_SETTINGS = 0xE429, ICON_BACK = 0xE5C4, ICON_INFO = 0xE88E, ICON_UI = 0xE40A, ICON_CHECK = 0xE5CA;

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

// ---------------- colours ----------------

/// The background of the controls below a screen, and their lines and unfilled sliders.
uint32_t panel_of(const Look &look) { return mix(look.bg, BLACK, look.ink == WHITE ? 0.34f : 0.16f); }
uint32_t line_on(uint32_t bg, uint32_t ink) { return mix(bg, ink, ink == WHITE ? 0.22f : 0.4f); }
uint32_t track_on(uint32_t bg, uint32_t ink) { return mix(bg, ink, ink == WHITE ? 0.3f : 0.5f); }

// ---------------- drawing ----------------

Canvas canvas;

struct Lines {
  const lv_font_t *font = nullptr;
  std::vector<std::string> lines;
  int size = 0, step = 0;  // font size and line distance in pixels
  int height() const { return step * (int) lines.size(); }
};

/// A font and how many lines may be set in it.
struct Size {
  const lv_font_t *font;
  int size, lines;
};

/// Whether the font has every character of a UTF-8 text.
bool has_letters(const lv_font_t *font, const std::string &s) {
  lv_font_glyph_dsc_t glyph;
  for (size_t i = 0; i < s.size();) {
    const unsigned char c = s[i++];
    uint32_t code = c < 0x80 ? c : c < 0xE0 ? c & 0x1F : c < 0xF0 ? c & 0x0F : c & 0x07;
    while (i < s.size() && (s[i] & 0xC0) == 0x80) code = code << 6 | (s[i++] & 0x3F);
    if (!lv_font_get_glyph_dsc(font, &glyph, code, 0)) return false;
  }
  return true;
}

/// Break text at spaces. When it does not fit, return false, or with force cut it off with dots.
bool wrap(std::vector<std::string> &out, const std::string &s, const Size &f, int width, bool force) {
  out.clear();
  size_t from = 0;
  while (from < s.size()) {
    // The last space, or the end, up to which the line fits.
    size_t end = std::string::npos;
    for (size_t p = from; p <= s.size();) {
      const size_t space = std::min(s.find(' ', p), s.size());
      if (text_width(s.substr(from, space - from), f.font) > width) break;
      end = space;
      p = space + 1;
    }
    const bool last = (int) out.size() + 1 == f.lines;
    if (end == std::string::npos || (last && end < s.size())) {
      if (!force) return false;
      if (last) {
        out.push_back(cut(s.substr(from), f.font, width));
        return true;
      }
      end = std::min(s.find(' ', from), s.size());
    }
    out.push_back(cut(s.substr(from, end - from), f.font, width));
    from = end + 1;
  }
  return true;
}

/// Set text in the first of the sizes in which it fits, else cut off in the last one.
Lines fit(const std::string &s, std::initializer_list<Size> sizes, int width) {
  Lines out;
  for (const Size &f : sizes) {
    const bool last = &f == sizes.end() - 1;
    if (!last && !has_letters(f.font, s)) continue;
    out.font = f.font;
    out.size = f.size;
    out.step = lroundf(f.size * (f.size < 50 ? 1.12f : 0.95f));
    if (wrap(out.lines, s, f, width, last)) break;
  }
  return out;
}

/// Lines of text; y is the top of the first one.
void draw_lines(int x, int y, const Lines &l, uint32_t color) {
  // Capitals are 0.7 of the size high and stand in the middle of a line.
  for (size_t i = 0; i < l.lines.size(); i++)
    canvas.text(x, lroundf(y + l.step * (i + 0.5f) + l.size * 0.35f), l.lines[i], l.font, color);
}

/// An icon centred on a point.
void icon(int x, int y, uint16_t code, const lv_font_t *font, uint32_t color) {
  lv_font_glyph_dsc_t g;
  if (!lv_font_get_glyph_dsc(font, &g, code, 0)) return;
  const std::string s = {(char) (0xE0 | code >> 12), (char) (0x80 | (code >> 6 & 0x3F)), (char) (0x80 | (code & 0x3F))};
  canvas.text(x - g.adv_w / 2, y + g.ofs_y + g.box_h / 2, s, font, color);
}

// ---------------- state ----------------

enum Screen { BOOT, CLOCK, PLAY, STATIONS, SETTINGS, INFO, DESIGNS, OTA };

Screen screen = BOOT;
State s;
Fonts font;

// Set by the event functions, handled by the next sync().
bool selected_event = false, cover_event = false, logos_event = false;

Timer connecting;  // a station was picked and may still be connecting
Timer idle;        // the playing screen stays this long after the end
Timer menu_open;   // controls and menus close without a touch
Timer connected;   // "Verbunden" on the startup screen
Timer ota_failed;

Glide panel;   // the controls over the clock or the playing screen, 0 hidden to 1 open
Glide scroll;  // of the stations, in pixels

// What played last; it stays on the screen for IDLE_MS after the end.
Source last_source = NONE;
std::string last_title, last_artist;

std::vector<Look> station_looks;  // by station; filled on demand
std::vector<bool> station_look_ok;

int cover_version = 0;
bool has_cover = false;
uint32_t cover_color = NO_COVER;

/// A square RGB565 picture with its own pixels, allocated on first use.
struct Picture {
  explicit Picture(int size) : size(size) {}
  const int size;
  uint16_t *px = nullptr;
  lv_image_dsc_t dsc{};
  bool allocate() {
    if (px != nullptr) return true;
    px = static_cast<uint16_t *>(lv_malloc(size * size * 2));
    dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    dsc.header.w = dsc.header.h = size;
    dsc.header.stride = size * 2;
    dsc.data_size = size * size * 2;
    dsc.data = reinterpret_cast<const uint8_t *>(px);
    return px != nullptr;
  }
};
// Copies of the cover, because the original is freed when a new one arrives.
Picture cover(ART), cover_small(ART_SMALL);

int station_count() { return s.stations != nullptr ? (int) s.stations->size() : 0; }
std::string station_name(int i) { return i >= 0 && i < station_count() ? (*s.stations)[i] : ""; }

/// The colour of a station: from its logo, or from the palette while there is none.
Look station_look(int i) {
  if (i < 0 || i >= station_count()) return {DARK, WHITE};
  if ((int) station_looks.size() != station_count()) {
    station_looks.assign(station_count(), {});
    station_look_ok.assign(station_count(), false);
  }
  if (!station_look_ok[i]) {
    uint32_t hash = 2166136261u;
    for (const unsigned char c : station_name(i)) hash = (hash ^ c) * 16777619u;
    const lv_image_dsc_t *logo = hooks.logo(i);
    station_looks[i] = look_of(logo != nullptr ? main_color(logo, NO_COVER) : PALETTE[hash % std::size(PALETTE)], DARK_INK);
    station_look_ok[i] = true;
  }
  return station_looks[i];
}

void load_cover() {
  const lv_image_dsc_t *src = hooks.cover();
  has_cover = false;
  cover_color = NO_COVER;
  cover_version++;
  if (src == nullptr || !cover.allocate() || !cover_small.allocate()) return;
  const int stride = src->header.stride ? src->header.stride : src->header.w * 2;
  for (int y = 0; y < ART; y++) {
    const auto *row = reinterpret_cast<const uint16_t *>(src->data + y * src->header.h / ART * stride);
    for (int x = 0; x < ART; x++) cover.px[y * ART + x] = row[x * src->header.w / ART];
  }
  for (int y = 0; y < ART_SMALL; y++) {
    for (int x = 0; x < ART_SMALL; x++) {
      // The mean of 2 x 2 pixels.
      int r = 0, g = 0, b = 0;
      for (int k = 0; k < 4; k++) {
        const uint16_t v = cover.px[(2 * y + k / 2) * ART + 2 * x + k % 2];
        r += v >> 11;
        g += v >> 5 & 0x3F;
        b += v & 0x1F;
      }
      cover_small.px[y * ART_SMALL + x] = (uint16_t) (r / 4 << 11 | g / 4 << 5 | b / 4);
    }
  }
  has_cover = true;
  cover_color = main_color(&cover_small.dsc, NO_COVER);
}

std::string number_text(int v) {
  char buf[12];
  snprintf(buf, sizeof(buf), "%d", v);
  return buf;
}

// ---------------- sliders ----------------

int dim_step() {
  const float v = hooks.get(DIM);
  int best = 0;
  for (size_t i = 1; i < std::size(DIM_STEPS); i++)
    if (std::fabs(DIM_STEPS[i] - v) < std::fabs(DIM_STEPS[best] - v)) best = i;
  return best;
}

/// A setting's value as a part of its range.
float setting_part(Setting k) {
  if (k == DIM) return dim_step() / (float) (std::size(DIM_STEPS) - 1);
  return k == BASS ? hooks.get(k) / 9 : (hooks.get(k) + 12) / 18;
}

void set_setting(Setting k, float part) {
  float v;
  if (k == DIM) v = DIM_STEPS[lroundf(part * (std::size(DIM_STEPS) - 1))];
  else if (k == BASS) v = lroundf(part * 18) / 2.0f;
  else v = lroundf(part * 36) / 2.0f - 12;
  if (std::fabs(v - hooks.get(k)) > 0.01f) hooks.set(k, v);
}

std::string setting_text(Setting k) {
  const float v = hooks.get(k);
  if (k == DIM) {
    const int t = lroundf(v);
    if (t <= 0) return "Aus";
    return t >= 60 && t % 60 == 0 ? number_text(t / 60) + " min" : number_text(t) + " s";
  }
  if (std::fabs(v) < 0.01f) return "0 dB";
  char buf[16];
  snprintf(buf, sizeof(buf), std::fabs(v - std::round(v)) < 0.01f ? "%+.0f dB" : "%+.1f dB", v);
  if (char *point = strchr(buf, '.')) *point = ',';
  return buf;
}

const char *setting_name(Setting k) {
  static const char *const NAMES[] = {"Bass", "Mitten", "Höhen", "Abdunkeln"};
  return NAMES[k];
}

// The volume under the finger. It is shown until the player has taken it over.
float volume_picked = 0;
bool volume_unsent = false;
uint32_t volume_sent_at = 0;
Timer volume_own;

float volume() { return volume_own.running() ? volume_picked : s.muted ? 0 : s.volume; }

void pick_volume(float part) {
  part = lroundf(part * 100) / 100.0f;
  volume_own.set(1000);
  if (part == volume_picked) return;
  volume_picked = part;
  volume_unsent = true;
}

// ---------------- touch ----------------

/// What a touch does.
enum Action {
  NOTHING, HIDE, VOLUME, SETTING, STATION, START, STOP, PAUSE, RESUME, BACK, OPEN_STATIONS, OPEN_SETTINGS, OPEN_INFO,
  OPEN_DESIGNS, DESIGN
};

/// A part of the screen that reacts to a touch; drawing the screen creates them.
struct Zone {
  lv_area_t area{};
  Action action = NOTHING;
  int index = 0;  // station, setting or design
};
std::vector<Zone> zones;

struct Finger {
  bool down = false;
  lv_point_t start{}, at{};
  Zone zone;         // touched first
  float value = 0;   // of the slider or the scroll position at the start
  bool scrolls = false;
} finger;

bool inside(const lv_area_t &a, const lv_point_t &p) { return p.x >= a.x1 && p.x <= a.x2 && p.y >= a.y1 && p.y <= a.y2; }

void zone(int x, int y, int w, int h, Action action, int index = 0) {
  Zone z{{x, y, x + w - 1, y + h - 1}, action, index};
  if (overlap(z.area, z.area, canvas.clip)) zones.push_back(z);
}

/// The finger is on a zone and lifting it there triggers the action.
bool pressed(Action action, int index = 0) {
  return finger.down && finger.zone.action == action && finger.zone.index == index && inside(finger.zone.area, finger.at);
}

bool pending() { return connecting.running() && (s.source != RADIO || !s.playing); }

float scroll_max() { return std::max(0, (station_count() + 2) / 3 - 3) * TILE_H; }

void open(Screen next) {
  screen = next;
  menu_open.set(MENU_MS);
}

/// The clock or the playing screen, without the controls or with them.
void home(bool controls) {
  screen = s.playing || pending() || idle.running() ? PLAY : CLOCK;
  panel.jump(controls);
  if (controls) menu_open.set(CONTROLS_MS);
}

void act(const Zone &z) {
  switch (z.action) {
    case HIDE: panel.go(0); break;
    case STATION: hooks.play(z.index); break;
    case START: hooks.play(s.station); break;
    case STOP:
      connecting.on = false;
      hooks.stop();
      break;
    case PAUSE: hooks.pause(true); break;
    case RESUME: hooks.pause(false); break;
    case BACK:
      if (screen == INFO || screen == DESIGNS) open(SETTINGS);
      else home(true);
      break;
    case OPEN_STATIONS:
      open(STATIONS);
      scroll.jump(std::min(scroll_max(), (float) std::max(0, s.station / 3 - 1) * TILE_H));
      break;
    case OPEN_SETTINGS: open(SETTINGS); break;
    case OPEN_INFO: open(INFO); break;
    case OPEN_DESIGNS: open(DESIGNS); break;
    case DESIGN:
      if (z.index == hooks.design) open(SETTINGS);
      else hooks.show_design(z.index);
      break;
    default: break;
  }
}

/// Distance the finger moves for the whole range of a slider.
constexpr int VOLUME_X0 = 128, VOLUME_X1 = 624, SETTING_X0 = 250, SETTING_X1 = 590;

void press(lv_point_t p) {
  hooks.touched();
  finger = {};
  finger.down = true;
  finger.start = finger.at = p;
  if (screen == BOOT || screen == OTA) return;
  if ((screen == CLOCK || screen == PLAY) && panel.to == 0) {
    // The first touch only brings up the controls.
    panel.go(1);
    menu_open.set(CONTROLS_MS);
    return;
  }
  for (const Zone &z : zones)
    if (inside(z.area, p)) finger.zone = z;
  if (finger.zone.action == VOLUME) {
    volume_picked = finger.value = volume();
  } else if (finger.zone.action == SETTING) {
    finger.value = setting_part((Setting) finger.zone.index);
  } else if (screen == STATIONS) {
    finger.value = scroll.value();
  }
}

/// Sliders follow the movement of the finger, so that a touch alone never changes the volume.
void move(lv_point_t p) {
  finger.at = p;
  const int dx = p.x - finger.start.x, dy = p.y - finger.start.y;
  if (finger.zone.action == VOLUME) {
    pick_volume(clamp01(finger.value + dx / (float) (VOLUME_X1 - VOLUME_X0)));
  } else if (finger.zone.action == SETTING) {
    set_setting((Setting) finger.zone.index, clamp01(finger.value + dx / (float) (SETTING_X1 - SETTING_X0)));
  } else if (finger.scrolls) {
    scroll.jump(std::clamp(finger.value - dy, 0.0f, scroll_max()));
  } else if (finger.zone.action == STATION && std::abs(dy) > SCROLL_START && scroll_max() > 0) {
    finger.scrolls = true;
    finger.zone = {};
  }
}

void release(bool lost) {
  if (!finger.down) return;
  finger.down = false;
  if (finger.scrolls) {
    // Stop at a full row, in the direction of the movement.
    const float row = scroll.value() / TILE_H;
    const float stop = finger.at.y < finger.start.y ? std::ceil(row - 0.1f) : std::floor(row + 0.1f);
    scroll.go(std::clamp(stop * TILE_H, 0.0f, scroll_max()));
  } else if (!lost && inside(finger.zone.area, finger.at)) {
    act(finger.zone);
  }
}

void on_touch(lv_event_t *e) {
  const lv_event_code_t code = lv_event_get_code(e);
  lv_point_t p;
  lv_indev_get_point(lv_indev_active(), &p);
  if (code == LV_EVENT_PRESSED) press(p);
  if (code == LV_EVENT_PRESSING && finger.down) move(p);
  if (code == LV_EVENT_RELEASED) release(false);
  if (code == LV_EVENT_PRESS_LOST) release(true);
  if (screen == CLOCK || screen == PLAY) menu_open.set(CONTROLS_MS);
  else menu_open.set(MENU_MS);
}

// ---------------- parts of the screens ----------------

/// A slider with its middle at y.
void slider(int x0, int x1, int y, float part, uint32_t bg, uint32_t ink) {
  const int x = x0 + lroundf(clamp01(part) * (x1 - x0));
  canvas.rect(x0, y - 6, x1 - x0, 12, track_on(bg, ink), 6);
  canvas.rect(x0, y - 6, x - x0, 12, ink, 6);
  canvas.rect(x - 27, y - 27, 54, 54, ink, 27);
}

struct Button {
  uint16_t icon;
  const char *label;
  Action action;
};

/// A row of equally wide buttons over the full width.
void buttons(int y, int h, uint32_t bg, uint32_t ink, const std::vector<Button> &row) {
  canvas.rect(0, y, W, h, bg);
  const int n = row.size();
  for (int i = 0; i < n; i++) {
    const int x0 = i * W / n, x1 = (i + 1) * W / n, middle = y + h / 2;
    const Button &b = row[i];
    if (b.action != NOTHING) {
      if (pressed(b.action)) canvas.rect(x0, y, x1 - x0, h, mix(bg, ink, 0.2f));
      const int x = x0 + (x1 - x0 - 54 - text_width(b.label, font.bold30)) / 2;
      icon(x + 20, middle, b.icon, font.icons40, ink);
      canvas.text(x + 54, middle + 10, b.label, font.bold30, ink);
      zone(x0, y, x1 - x0, h, b.action);
    }
    if (i > 0) canvas.rect(x0 - 1, y + 24, 2, h - 48, line_on(bg, ink));
  }
}

/// The volume and the buttons; y is the upper edge.
void draw_controls(int y, uint32_t bg, uint32_t ink) {
  Button playback{0, "", NOTHING};
  if (pending() || (s.playing && (s.source == RADIO || s.source == UDP) && !s.paused)) playback = {ICON_STOP, "Stopp", STOP};
  else if (s.playing && s.paused) playback = {ICON_PLAY, "Weiter", RESUME};
  else if (s.playing) playback = {ICON_PAUSE, "Pause", PAUSE};
  else if (s.station >= 0 && s.station < station_count()) playback = {ICON_PLAY, "Start", START};
  canvas.rect(0, y, W, ROW_H, bg);
  const int middle = y + ROW_H / 2;
  icon(MARGIN + 24, middle, ICON_VOLUME, font.icons40, ink);
  slider(VOLUME_X0, VOLUME_X1, middle, volume(), bg, ink);
  canvas.text(W - MARGIN, middle + 20, number_text(lroundf(volume() * 100)), font.bold56, ink, RIGHT);
  zone(0, y, W, ROW_H, VOLUME);
  buttons(y + ROW_H, ROW_H, bg, ink,
          {{ICON_LIST, "Sender", OPEN_STATIONS}, playback, {ICON_SETTINGS, "Einstellungen", OPEN_SETTINGS}});
  canvas.rect(0, y + ROW_H - 1, W, 2, line_on(bg, ink));
}

// ---------------- screens ----------------

void draw_boot() {
  canvas.rect(0, 0, W, H, DARK);
  canvas.text(MARGIN, 230, "Web Radio", font.bold104, WHITE);
  canvas.text(MARGIN, 300, s.wifi ? "Verbunden" : s.wifi_setup ? "WLAN zum Einrichten" : "Verbinde mit WLAN …", font.medium34, SOFT);
  if (!s.wifi && s.wifi_setup) canvas.text(MARGIN, 370, cut(s.ap_ssid, font.bold56, TEXT_W), font.bold56, WHITE);
}

/// The screens below take small = true while the controls cover the lower half.
void draw_station(const Look &look, bool small) {
  canvas.rect(0, 0, W, H, look.bg);
  const std::string name = station_name(s.station);
  const Lines l = small ? fit(name, {{font.bold150, 150, 1}, {font.bold104, 104, 2}, {font.bold56, 56, 3}}, TEXT_W)
                        : fit(name, {{font.bold270, 270, 1}, {font.bold200, 200, 2}, {font.bold150, 150, 2},
                               {font.bold104, 104, 3}, {font.bold56, 56, 4}}, TEXT_W);
  draw_lines(MARGIN, ((small ? H - PANEL_H : H) - l.height()) / 2, l, look.ink);
  if (pending() && !small) canvas.text(MARGIN, 44, "Verbinde …", font.medium34, look.ink);
}

void draw_track(uint32_t bg, bool small) {
  canvas.rect(0, 0, W, H, bg);
  int x = MARGIN;
  if (has_cover) {
    const Picture &p = small ? cover_small : cover;
    canvas.picture(0, 0, &p.dsc, cover_version);
    x = p.size + (small ? MARGIN : 32);
  }
  const int width = W - x - (has_cover && !small ? 24 : MARGIN);
  const std::string title = last_title.empty() ? (last_source == AIRPLAY ? "AirPlay" : last_source == UDP ? "UDP Audio" : "Sendspin") : last_title;
  const Lines head = small       ? fit(title, {{font.bold56, 56, 2}, {font.bold40, 40, 2}, {font.bold30, 30, 3}}, width)
                     : has_cover ? fit(title, {{font.bold56, 56, 4}, {font.bold40, 40, 5}, {font.bold30, 30, 6}}, width)
                                 : fit(title, {{font.bold104, 104, 2}, {font.bold56, 56, 4}, {font.bold40, 40, 5}}, width);
  const Lines sub = fit(last_artist, {{font.medium34, 34, small ? 1 : 2}}, width);
  const int gap = sub.lines.empty() ? 0 : 10, height = head.height() + gap + sub.height();
  const int y = ((small ? H - PANEL_H : H) - height) / 2;
  draw_lines(x, y, head, WHITE);
  draw_lines(x, y + head.height() + gap, sub, mix(bg, WHITE, 0.78f));
  if (s.paused && !small) {
    canvas.rect(x, y + height + 36, 13, 44, WHITE);
    canvas.rect(x + 24, y + height + 36, 13, 44, WHITE);
  }
}

void draw_clock(bool small) {
  static const char *const DAYS[] = {"Sonntag", "Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag", "Samstag"};
  static const char *const MONTHS[] = {"Januar", "Februar", "März", "April", "Mai", "Juni", "Juli",
                                       "August", "September", "Oktober", "November", "Dezember"};
  char time[16] = "--:--";
  std::string date;
  if (s.time_valid) {
    snprintf(time, sizeof(time), "%02d:%02d", s.hour, s.minute);
    date = std::string(DAYS[s.weekday % 7]) + ", " + number_text(s.day) + ". " + MONTHS[(s.month + 11) % 12];
  }
  canvas.rect(0, 0, W, H, BLACK);
  if (small) {
    canvas.text(MARGIN, 144, time, font.bold150, CLOCK_TEXT);
    canvas.text(MARGIN, 204, date, font.medium34, SOFT);
  } else {
    canvas.text(W / 2, 312, time, font.number300, CLOCK_TEXT, CENTER);
    canvas.text(W / 2, 392, date, font.medium34, SOFT, CENTER);
  }
}

/// The clock or the playing screen, with the controls when they are open.
void draw_home() {
  const float opened = panel.value();
  const bool small = panel.to > 0 || opened > 0;
  uint32_t bg = CLOCK_PANEL, ink = WHITE;
  if (screen == CLOCK) {
    draw_clock(small);
  } else if (pending() || last_source == RADIO || last_source == NONE) {
    const Look look = station_look(s.station);
    draw_station(look, small);
    bg = panel_of(look);
    ink = look.ink;
  } else {
    const Look look{darken(cover_color, 0.08f), WHITE};
    draw_track(look.bg, small);
    bg = panel_of(look);
  }
  if (!small) return;
  const int y = H - lroundf(opened * PANEL_H);
  zone(0, 0, W, y, HIDE);
  draw_controls(y, bg, ink);
}

/// Three stations in a row, each in its colour. More than nine scroll.
void draw_stations() {
  canvas.rect(0, 0, W, H, DARK);
  if (station_count() == 0) canvas.text(W / 2, (H - BAR_H) / 2 + 20, "Keine Sender", font.bold56, WHITE, CENTER);
  const bool scrolls = scroll_max() > 0;
  const int width = scrolls ? W - 14 : W, offset = lroundf(scroll.value());
  canvas.clip_rows(0, H - BAR_H);
  for (int i = offset / TILE_H * 3; i < station_count(); i++) {
    const int x = i % 3 * width / 3, x1 = (i % 3 + 1) * width / 3, y = i / 3 * TILE_H - offset;
    if (y >= H - BAR_H) break;
    const Look look = station_look(i);
    const uint32_t bg = pressed(STATION, i) ? mix(look.bg, look.ink, 0.25f) : look.bg;
    const bool playing = s.playing && s.source == RADIO && s.station == i;
    // The gap separates neighbours of the same colour.
    const int w = x1 - x - (x1 < W ? 2 : 0), h = TILE_H - 2;
    canvas.rect(x, y, w, h, playing ? look.ink : bg);
    if (playing) canvas.rect(x + 7, y + 7, w - 14, h - 14, bg);
    const Lines l = fit(station_name(i), {{font.bold30, 30, 3}}, x1 - x - 48);
    draw_lines(x + 24, y + (TILE_H - l.height()) / 2, l, look.ink);
    zone(x, y, x1 - x, TILE_H, STATION, i);
  }
  if (scrolls) {
    const float all = scroll_max() + H - BAR_H;
    canvas.rect(W - 10, lroundf(offset / all * (H - BAR_H)) + 4, 6, lroundf((H - BAR_H) / all * (H - BAR_H)) - 8, WHITE, 3);
  }
  canvas.clip_none();
  buttons(H - BAR_H, BAR_H, DARK, WHITE, {{ICON_BACK, "Zurück", BACK}});
}

void draw_settings() {
  canvas.rect(0, 0, W, H, DARK);
  for (int i = BASS; i <= DIM; i++) {
    const auto k = (Setting) i;
    const int y = i * SETTING_H, middle = y + SETTING_H / 2;
    canvas.text(MARGIN, middle + 10, setting_name(k), font.bold30, WHITE);
    // Mark 0 dB where it is not at the end; bass cannot go below it.
    if (k == MID || k == TREBLE)
      canvas.rect(SETTING_X0 + (SETTING_X1 - SETTING_X0) * 12 / 18 - 2, middle - 18, 4, 36, track_on(DARK, WHITE), 2);
    slider(SETTING_X0, SETTING_X1, middle, setting_part(k), DARK, WHITE);
    canvas.text(W - MARGIN, middle + 10, setting_text(k), font.bold30, WHITE, RIGHT);
    canvas.rect(0, y + SETTING_H - 2, W, 2, line_on(DARK, WHITE));
    zone(0, y, W, SETTING_H, SETTING, i);
  }
  std::vector<Button> row = {{ICON_BACK, "Zurück", BACK}, {ICON_INFO, "Info", OPEN_INFO}};
  if (!hooks.designs.empty()) row.push_back({ICON_UI, "Design", OPEN_DESIGNS});
  buttons(H - BAR_H, BAR_H, DARK, WHITE, row);
}

/// One row for each design, a check mark at this one.
void draw_designs() {
  canvas.rect(0, 0, W, H, DARK);
  const int n = hooks.designs.size(), rows = std::max(n, (H - BAR_H) / SETTING_H);
  for (int i = 0; i < n; i++) {
    const int y = i * (H - BAR_H) / rows, h = (i + 1) * (H - BAR_H) / rows - y, middle = y + h / 2;
    if (pressed(DESIGN, i)) canvas.rect(0, y, W, h - 2, mix(DARK, WHITE, 0.2f));
    canvas.text(MARGIN, middle + 10, cut(hooks.designs[i], font.bold30, TEXT_W - 60), font.bold30, WHITE);
    if (i == hooks.design) icon(W - MARGIN - 20, middle, ICON_CHECK, font.icons40, WHITE);
    canvas.rect(0, y + h - 2, W, 2, line_on(DARK, WHITE));
    zone(0, y, W, h, DESIGN, i);
  }
  buttons(H - BAR_H, BAR_H, DARK, WHITE, {{ICON_BACK, "Zurück", BACK}});
  canvas.rect(0, H - BAR_H - 1, W, 2, line_on(DARK, WHITE));
}

void draw_info() {
  canvas.rect(0, 0, W, H, DARK);
  int y = 58;
  for (const auto &[name, value] : hooks.info()) {
    canvas.text(MARGIN, y, name, font.medium34, SOFT);
    canvas.text(W - MARGIN, y, cut(value, font.medium34, TEXT_W - 40 - text_width(name, font.medium34)), font.medium34, WHITE, RIGHT);
    y += 60;
  }
  buttons(H - BAR_H, BAR_H, DARK, WHITE, {{ICON_BACK, "Zurück", BACK}});
  canvas.rect(0, H - BAR_H - 1, W, 2, line_on(DARK, WHITE));
}

void draw() {
  if (screen == OTA) return;
  canvas.begin();
  zones.clear();
  switch (screen) {
    case BOOT: draw_boot(); break;
    case CLOCK:
    case PLAY: draw_home(); break;
    case STATIONS: draw_stations(); break;
    case SETTINGS: draw_settings(); break;
    case INFO: draw_info(); break;
    case DESIGNS: draw_designs(); break;
    case OTA: break;
  }
  canvas.commit();
}

float ota_percent = 0;

/// The update screen, filled from the left. With a message it shows that instead of the percentage.
void draw_ota(uint32_t color, const char *message) {
  canvas.begin();
  zones.clear();
  const int x = lroundf(clamp01(ota_percent / 100) * W);
  canvas.rect(x, 0, W - x, H, mix(color, BLACK, 0.35f));
  canvas.rect(0, 0, x, H, color);
  if (message != nullptr) {
    const Lines l = fit(message, {{font.bold104, 104, 2}}, TEXT_W);
    draw_lines(MARGIN, (H - l.height()) / 2, l, WHITE);
  } else {
    canvas.text(MARGIN, 70, "Update", font.bold56, WHITE);
    const std::string number = number_text(lroundf(ota_percent));
    canvas.text(MARGIN, 335, number, font.bold270, WHITE);
    canvas.text(MARGIN + text_width(number, font.bold270) + 16, 335, "%", font.bold104, WHITE);
  }
  canvas.commit();
  lv_task_handler();
}

}  // namespace

// ---------------- interface ----------------

void start(lv_obj_t *parent, const Fonts &fonts) {
  if (canvas.obj != nullptr) return;
  font = fonts;
  lv_obj_remove_flag(parent, LV_OBJ_FLAG_SCROLLABLE);
  canvas.create(parent, W, H);
  for (const auto code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST})
    lv_obj_add_event_cb(canvas.obj, on_touch, code, nullptr);
}

void show() {
  screen = hooks.read().wifi ? CLOCK : BOOT;
  connected.on = connecting.on = volume_own.on = volume_unsent = finger.down = false;
  panel.jump(0);
  cover_event = logos_event = true;
  sync();
}

void sync() {
  if (canvas.obj == nullptr) return;
  s = hooks.read();

  if (logos_event) {
    logos_event = false;
    station_looks.clear();
  }
  if (selected_event) {
    selected_event = false;
    connecting.set(15000);
    if (screen == STATIONS || screen == SETTINGS || screen == INFO || screen == DESIGNS) panel.jump(0);
    if (screen != BOOT && screen != OTA) screen = PLAY;
  }
  if (s.playing) {
    last_source = s.source;
    last_title = printable(s.title);
    last_artist = printable(s.artist);
    // The cover is cleared at the end; the last track keeps it while it is still on the screen.
    if (cover_event) {
      cover_event = false;
      load_cover();
    }
    idle.set(IDLE_MS);
    // The previous station may still count as playing for a moment after a change.
    if (connecting.running() && hooks.millis() - connecting.at > 3000) connecting.on = false;
  }
  if (volume_unsent && hooks.millis() - volume_sent_at >= VOLUME_MS) {
    volume_unsent = false;
    volume_sent_at = hooks.millis();
    hooks.volume(volume_picked);
  }
  if (finger.down) menu_open.at = hooks.millis();

  switch (screen) {
    case BOOT:
      if (!s.wifi) connected.on = false;
      else if (!connected.on) connected.set(700);
      else if (!connected.running()) home(false);
      break;
    case CLOCK:
    case PLAY:
      screen = s.playing || connecting.running() || idle.running() ? PLAY : CLOCK;
      if (!menu_open.running()) panel.go(0);
      break;
    case STATIONS:
    case SETTINGS:
    case INFO:
    case DESIGNS:
      if (!menu_open.running()) home(false);
      break;
    case OTA:
      if (ota_failed.on && !ota_failed.running()) home(false);
      break;
  }
  draw();
}

void station_selected() { selected_event = true; }
void cover_changed() { cover_event = true; }
void logos_changed() { logos_event = true; }

void ota_begin() {
  screen = OTA;
  ota_failed.on = false;
  ota_progress(0);
}

void ota_progress(float percent) {
  ota_percent = percent;
  draw_ota(UPDATE_COLOR, nullptr);
}

void ota_end() {
  ota_percent = 100;
  draw_ota(UPDATE_COLOR, "Update fertig");
}

void ota_error() {
  ota_failed.set(5000);
  draw_ota(FAILED_COLOR, "Update fehlgeschlagen");
}

}  // namespace touch_ui
