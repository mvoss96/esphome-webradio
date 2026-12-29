#include "round_ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>

namespace round_ui {

Hooks hooks;

namespace {

constexpr int SIZE = 240, CENTER = SIZE / 2;

constexpr uint32_t BG = 0x060608;
constexpr uint32_t TEXT = 0xFFFFFF;
constexpr uint32_t SUB = 0xC4C4CC;
constexpr uint32_t DIM = 0x8F939D;
constexpr uint32_t TRACK = 0x282830;
constexpr uint32_t TILE = 0x33343C;  // behind the initials of a station without a logo
constexpr uint32_t BLUE = 0x4C8DFF;
constexpr uint32_t AMBER = 0xF2B44B;
constexpr uint32_t BAR_TRACK = 0x55585F;
constexpr int BAR_W = 140;  // progress bar of a track

// Station list: the selected station in the middle on a bar, two neighbours above and below. With another UI
// the entry "Design" comes before the first station; it opens the same list with the designs.
constexpr uint32_t SELECTED = 0x202028;
struct RowLayout {
  int offset;  // from the selected station
  int x, y;    // centre of the logo
  int logo;    // its size
  int width;   // of the name
  uint32_t color;
};
constexpr RowLayout ROWS[] = {{-2, 78, 34, 20, 95, DIM}, {-1, 58, 70, 26, 130, SUB}, {0, 42, 120, 36, 145, TEXT},
                              {1, 58, 170, 26, 130, SUB}, {2, 78, 206, 20, 95, DIM}};
// Position mark at the right edge, in degrees.
constexpr int SCROLL_SPAN = 56;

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

/// A label that is only touched when its text, colour or font changes; every LVGL setter causes a redraw.
struct Label {
  lv_obj_t *o = nullptr;
  std::string text;
  uint32_t color = 0;
  const lv_font_t *font = nullptr;

  void create(lv_obj_t *parent, int y, int width, const lv_font_t *f, uint32_t c) {
    o = lv_label_create(parent);
    lv_label_set_text(o, "");
    lv_label_set_long_mode(o, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_pos(o, (SIZE - width) / 2, y);
    lv_obj_set_width(o, width);
    lv_obj_set_style_text_align(o, LV_TEXT_ALIGN_CENTER, 0);
    set_font(f);
    set_height(1);
    set_color(c);
  }
  void set(const std::string &t) {
    if (t == text) return;
    text = t;
    lv_label_set_text(o, t.c_str());
  }
  void set_color(uint32_t c) {
    if (c == color && c != 0) return;
    color = c;
    lv_obj_set_style_text_color(o, lv_color_hex(c), 0);
  }
  void set_font(const lv_font_t *f) {
    if (f == font) return;
    font = f;
    lv_obj_set_style_text_font(o, f, 0);
  }
  void set_height(int lines) { lv_obj_set_height(o, lines * lv_font_get_line_height(font)); }
  int width() const { return lv_obj_get_style_width(o, LV_PART_MAIN); }
};

void show(lv_obj_t *o, bool visible) {
  if (visible == !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
  if (visible)
    lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
  else
    lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

/// An arc centred on the screen; the angles are set later.
lv_obj_t *make_arc(lv_obj_t *parent, int diameter, int width, uint32_t track) {
  lv_obj_t *o = lv_arc_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, diameter, diameter);
  lv_obj_center(o);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  for (const lv_part_t part : {LV_PART_MAIN, LV_PART_INDICATOR}) {
    lv_obj_set_style_arc_width(o, width, part);
    lv_obj_set_style_arc_rounded(o, true, part);
    lv_obj_set_style_arc_opa(o, LV_OPA_COVER, part);
  }
  lv_obj_set_style_arc_color(o, lv_color_hex(track), LV_PART_MAIN);
  return o;
}

/// A transparent container over the whole screen.
lv_obj_t *layer(lv_obj_t *parent) {
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, SIZE, SIZE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  return o;
}

std::string printable(const std::string &s) {
  std::string out;
  for (const unsigned char c : s)
    if (c >= 0x20 && c != 0x7F) out += (char) c;
  return out;
}

int text_width(const std::string &text, const lv_font_t *font) {
  lv_point_t size;
  lv_text_get_size(&size, text.c_str(), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return size.x;
}

int line_count(const std::string &text, const lv_font_t *font, int width) {
  lv_point_t size;
  lv_text_get_size(&size, text.c_str(), font, 0, 0, width, LV_TEXT_FLAG_NONE);
  return std::max(1, (int) lroundf(size.y / (float) lv_font_get_line_height(font)));
}

/// Show text in the largest of the fonts in which it takes at most max_lines without breaking a word, else
/// in the last one, cut off with dots. Returns the height.
int fit(Label &label, const std::string &text, std::initializer_list<const lv_font_t *> fonts, int max_lines = 2) {
  const int width = label.width();
  for (const lv_font_t *font : fonts) {
    bool ok = line_count(text, font, width) <= max_lines;
    for (size_t pos = 0; ok && pos < text.size();) {
      const size_t end = std::min(text.find(' ', pos), text.size());
      ok = text_width(text.substr(pos, end - pos), font) <= width;
      pos = end + 1;
    }
    label.set_font(font);
    if (ok) break;
  }
  const int lines = std::min(max_lines, line_count(text, label.font, width));
  label.set_height(lines);
  label.set(text);
  return lines * lv_font_get_line_height(label.font);
}

// ---------------- pictures ----------------

struct Rgb {
  float r, g, b;
  Rgb mix(const Rgb &o, float k) const { return {r + (o.r - r) * k, g + (o.g - g) * k, b + (o.b - b) * k}; }
  /// Cut off the low bits like LVGL does, so that the background matches the page around a picture.
  uint16_t to565() const {
    return (uint16_t) ((lroundf(r) >> 3 << 11) | (lroundf(g) >> 2 << 5) | lroundf(b) >> 3);
  }
};
Rgb rgb(uint32_t hex) { return {(float) (hex >> 16 & 0xFF), (float) (hex >> 8 & 0xFF), (float) (hex & 0xFF)}; }

float clamp01(float v) { return std::max(0.0f, std::min(1.0f, v)); }

/// An RGB565 picture with its own pixels, allocated on first use.
struct Picture {
  uint16_t *px = nullptr;
  lv_image_dsc_t dsc{};

  bool alloc(int size) {
    if (px != nullptr) return true;
    px = static_cast<uint16_t *>(lv_malloc(size * size * 2));
    if (px == nullptr) return false;
    dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    dsc.header.w = dsc.header.h = size;
    dsc.header.stride = size * 2;
    dsc.data_size = size * size * 2;
    dsc.data = reinterpret_cast<const uint8_t *>(px);
    return true;
  }
};

Rgb pixel(const lv_image_dsc_t *src, int x, int y) {
  const int stride = src->header.stride ? src->header.stride : src->header.w * 2;
  const uint16_t v = reinterpret_cast<const uint16_t *>(src->data + y * stride)[x];
  return {(v >> 11 & 0x1F) * 255 / 31.0f, (v >> 5 & 0x3F) * 255 / 63.0f, (v & 0x1F) * 255 / 31.0f};
}

/// Copy a square logo as a disc on the background colour. Discs are baked into the pixels, because LVGL
/// would clip them through a temporary layer on every redraw.
void copy_disc(const lv_image_dsc_t *logo, Picture &dst, uint32_t background) {
  const int n = dst.dsc.header.w;
  const Rgb bg = rgb(background);
  for (int y = 0; y < n; y++) {
    for (int x = 0; x < n; x++) {
      const float d = std::hypot(x + 0.5f - n / 2.0f, y + 0.5f - n / 2.0f);
      dst.px[y * n + x] = bg.mix(pixel(logo, x, y), clamp01(n / 2.0f - d + 0.5f)).to565();
    }
  }
}

/// Copy a cover, darkened so that white text stays readable on it.
void copy_dark(const lv_image_dsc_t *cover, Picture &dst) {
  const int n = dst.dsc.header.w;
  const Rgb bg = rgb(BG);
  for (int y = 0; y < n; y++)
    for (int x = 0; x < n; x++)
      dst.px[y * n + x] = bg.mix(pixel(cover, x * cover->header.w / n, y * cover->header.h / n), 0.38f).to565();
}

/// A station as a disc: its logo, or initials on grey while there is none. Also shows a symbol on grey.
struct Disc {
  lv_obj_t *box = nullptr, *image = nullptr, *initials = nullptr;
  Picture pic;
  int size = 0;
  uint32_t background = BG;
  const lv_font_t *letters = nullptr;

  void create(lv_obj_t *parent, int x, int y, int side, const lv_font_t *font, uint32_t bg = BG) {
    size = side;
    background = bg;
    letters = font;
    box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, size, size);
    lv_obj_set_pos(box, x - size / 2, y - size / 2);
    lv_obj_set_style_radius(box, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(box, lv_color_hex(TILE), 0);
    initials = lv_label_create(box);
    lv_obj_center(initials);
    lv_obj_set_style_text_color(initials, lv_color_hex(SUB), 0);
    image = lv_image_create(box);
    lv_obj_center(image);
  }
  void set(int station, const std::string &name) {
    const lv_image_dsc_t *logo = hooks.logo(station, size);
    if (logo == nullptr || !pic.alloc(size)) {
      set_text(hooks.initials(name).c_str(), letters);
      return;
    }
    copy_disc(logo, pic, background);
    lv_image_set_src(image, &pic.dsc);
    lv_obj_invalidate(image);
    show_picture(true);
  }
  void set_text(const char *text, const lv_font_t *font) {
    lv_obj_set_style_text_font(initials, font, 0);
    lv_label_set_text(initials, text);
    show_picture(false);
  }
  void show_picture(bool on) {
    show(image, on);
    show(initials, !on);
    lv_obj_set_style_bg_opa(box, on ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
  }
};

// ---------------- state ----------------

enum Screen { BOOT, CLOCK, PLAY, SELECT, OTA };
enum Ring { NO_RING, PART, FULL };

struct Row {
  Disc disc;
  Label name;
};

Screen screen = BOOT;
State s;
Fonts font;

// Set by the event functions, handled by the next sync().
bool selected_event = false, volume_event = false, cover_event = false, logos_event = false;

Timer volume_shown;  // the volume is shown instead of the clock or the track position
Timer connecting;    // a station was picked and may still be connecting
Timer idle;          // the playing screen stays this long after the end
Timer menu;          // the station list closes without input
Timer connected;     // "Verbunden" on the startup screen
Timer ota_failed;

lv_obj_t *root = nullptr;
lv_obj_t *cover, *arc, *play_layer, *progress, *clock_layer, *number_layer, *select_layer, *selected_bar, *scroll;
Label source, title, artist, bottom;  // startup, playing and update screen
Label elapsed, remaining, loudness;   // of a track
Label date, number, number_unit, no_stations;
Label design_name;  // of this UI, below the selected entry "Design"
Disc art;
Row rows[std::size(ROWS)];
Picture cover_pic;

constexpr int DESIGN = -1, UNDRAWN = -2;
bool choosing = false;    // the list shows the designs instead of the stations
int sel = 0;              // selected station or DESIGN; while choosing the selected design
int shown_sel = UNDRAWN;  // entry drawn as selected
std::string art_key;     // what the playing screen shows
int clock_minute = -1;   // minute the hands show

int station_count() { return s.stations != nullptr ? (int) s.stations->size() : 0; }
int first_entry() { return choosing || hooks.designs.empty() ? 0 : DESIGN; }
int entry_end() { return choosing ? (int) hooks.designs.size() : station_count(); }
int last_entry() { return std::max(first_entry(), entry_end() - 1); }
std::string station_name(int i) { return i >= 0 && i < station_count() ? (*s.stations)[i] : ""; }

void point(float r, float deg, float &x, float &y) {
  const float a = (deg - 90) * (float) M_PI / 180;
  x = CENTER + r * std::cos(a);
  y = CENTER + r * std::sin(a);
}

// ---------------- ring at the edge ----------------

Ring ring_kind = NO_RING;
uint32_t ring_color = 0;
int ring_start = -1, ring_end = -1;

/// Show the ring with the value drawn between two angles in degrees. PART is open at the bottom (volume),
/// FULL starts at the top. Only touches the arc on a change; every setter causes a redraw.
void set_ring(Ring kind, uint32_t color = BLUE, int start = 0, int end = 0) {
  if (kind != ring_kind) {
    ring_kind = kind;
    show(arc, kind != NO_RING);
    if (kind != NO_RING) {
      lv_arc_set_rotation(arc, kind == PART ? 135 : 270);
      lv_arc_set_bg_angles(arc, 0, kind == PART ? 270 : 360);
    }
  }
  if (kind == NO_RING) return;
  if (color != ring_color) {
    ring_color = color;
    lv_obj_set_style_arc_color(arc, lv_color_hex(color), LV_PART_INDICATOR);
  }
  if (start == ring_start && end == ring_end) return;
  // An empty value would still draw its round ends.
  if (ring_end < 0 || (start == end) != (ring_start == ring_end))
    lv_obj_set_style_arc_opa(arc, start == end ? LV_OPA_TRANSP : LV_OPA_COVER, LV_PART_INDICATOR);
  ring_start = start;
  ring_end = end;
  lv_arc_set_angles(arc, start, end);
}

void set_ring_value(Ring kind, uint32_t color, float value) {
  set_ring(kind, color, 0, lroundf(clamp01(value) * (kind == PART ? 270 : 360)));
}

void spin_ring() {
  const int start = hooks.millis() / 5 % 360;
  set_ring(FULL, BLUE, start, (start + 60) % 360);
}

float volume() { return s.muted ? 0 : s.volume; }

std::string volume_text() {
  if (volume() < 0.005f) return "Stumm";
  char buf[12];
  snprintf(buf, sizeof(buf), "%d %%", (int) lroundf(s.volume * 100));
  return buf;
}

std::string time_text(float seconds) {
  const int t = (int) seconds;
  char buf[16];
  if (t >= 3600)
    snprintf(buf, sizeof(buf), "%d:%02d:%02d", t / 3600, t / 60 % 60, t % 60);
  else
    snprintf(buf, sizeof(buf), "%d:%02d", t / 60, t % 60);
  return buf;
}

// ---------------- screens ----------------

void open(Screen next) {
  if (next == SELECT) {
    choosing = false;
    sel = std::clamp(s.station, 0, std::max(0, station_count() - 1));
    shown_sel = UNDRAWN;
    menu.set(20000);
  }
  if (next == PLAY) idle.set(2000);
  screen = next;
  art_key.clear();
}

/// Show the designs in the list, or the stations with the entry "Design" selected.
void choose_design(bool on) {
  open(SELECT);
  choosing = on;
  sel = on ? hooks.design : DESIGN;
}

void home() { open(s.playing || connecting.running() ? PLAY : CLOCK); }

/// Title and a line below it, centred around y.
void place_text(const std::string &head, const std::string &sub, int y, int width) {
  if (title.width() != width) {
    lv_obj_set_width(title.o, width);
    lv_obj_set_x(title.o, (SIZE - width) / 2);
  }
  const int h = fit(title, head, {font.bold20, font.bold16});
  const int sub_h = sub.empty() ? 0 : lv_font_get_line_height(font.text14) + 4;
  lv_obj_set_y(title.o, y - (h + sub_h) / 2);
  lv_obj_set_y(artist.o, y - (h + sub_h) / 2 + h + 4);
  artist.set(sub);
}

void draw_boot() {
  spin_ring();
  source.set("");
  if (s.wifi_setup) {
    place_text("WLAN einrichten", s.ap_ssid, CENTER, 180);
  } else {
    place_text("Web Radio", s.wifi ? "Verbunden" : "Verbinde mit WLAN …", CENTER, 180);
  }
  bottom.set("");
}

void draw_play() {
  // A picked station is shown right away, before it plays.
  const bool pending = connecting.running() && (s.source != RADIO || !s.playing);
  if (s.source == NONE && !pending) return;  // keep what played on screen until the clock returns
  const bool radio = pending || s.source == RADIO;
  const std::string name = radio ? station_name(s.station) : s.source == UDP ? "UDP Audio" : printable(s.title);
  const std::string sub = radio ? "" : printable(s.artist);
  const char *from = s.source == AIRPLAY ? "AIRPLAY" : s.source == UDP ? "" : "SENDSPIN";
  const std::string key = std::string(radio ? "r" : from) + "\n" + std::to_string(radio ? s.station : 0) + name + "\n" + sub;
  const bool new_picture = radio ? logos_event : cover_event;
  if (key != art_key || new_picture) {
    art_key = key;
    const lv_image_dsc_t *picture = radio ? nullptr : hooks.cover();
    if (radio) art.set(s.station, name);
    if (picture != nullptr && cover_pic.alloc(ART)) {
      copy_dark(picture, cover_pic);
      lv_image_set_src(cover, &cover_pic.dsc);
      lv_obj_invalidate(cover);
    } else {
      picture = nullptr;
    }
    show(cover, picture != nullptr);
    show(art.box, radio);
    source.set(radio ? "" : from);
    // A station: logo above its name. A track: the text in the middle of the cover.
    place_text(name.empty() && !radio ? "Kein Titel" : name, sub, radio ? 146 : 107, radio ? 168 : 184);
  }

  // The ring always means volume. A track shows it only after a change, instead of its progress.
  const bool loud = volume_shown.running();
  if (radio || loud) {
    set_ring_value(PART, BLUE, volume());
  } else {
    set_ring(NO_RING);
  }
  const bool timed = !radio && !loud && !s.live;
  show(progress, timed);
  elapsed.set(timed ? time_text(s.pos_s) : "");
  remaining.set(timed ? "-" + time_text(std::max(0.0f, s.len_s - s.pos_s)) : "");
  if (timed) lv_bar_set_value(progress, lroundf(clamp01(s.pos_s / s.len_s) * BAR_W), LV_ANIM_OFF);
  loudness.set(!radio && loud ? volume_text() : "");

  if (pending && !loud) {
    bottom.set("Verbinde …");
  } else if (s.paused && !loud) {
    bottom.set("Pause");
  } else {
    bottom.set(radio ? volume_text() : "");
  }
}

void draw_clock() {
  if (volume_shown.running()) {
    set_ring_value(PART, BLUE, volume());
    const bool muted = volume() < 0.005f;
    char buf[8];
    snprintf(buf, sizeof(buf), "%d", (int) lroundf(volume() * 100));
    number.set(buf);
    number_unit.set(muted ? "Stumm" : "Lautstärke");
    return;
  }
  set_ring(NO_RING);
  const int minute = s.time_valid ? s.hour * 60 + s.minute : -1;
  if (minute == clock_minute) return;
  clock_minute = minute;
  static const char *const DAYS[] = {"So", "Mo", "Di", "Mi", "Do", "Fr", "Sa"};
  char buf[24] = "";
  if (s.time_valid) snprintf(buf, sizeof(buf), "%s %d.%d.", DAYS[s.weekday % 7], s.day, s.month);
  date.set(buf);
  lv_obj_invalidate(clock_layer);
}

/// Hour marks and hands, drawn over the date.
void draw_hands(lv_event_t *e) {
  lv_layer_t *l = lv_event_get_layer(e);
  auto line = [l](float r0, float r1, float deg, int width, uint32_t color) {
    float x0, y0, x1, y1;
    point(r0, deg, x0, y0);
    point(r1, deg, x1, y1);
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = lv_color_hex(color);
    d.width = width;
    d.round_start = d.round_end = 1;
    d.p1.x = x0;
    d.p1.y = y0;
    d.p2.x = x1;
    d.p2.y = y1;
    lv_draw_line(l, &d);
  };
  for (int h = 0; h < 12; h++) line(h % 3 == 0 ? 98 : 105, 114, h * 30, h % 3 == 0 ? 4 : 2, h % 3 == 0 ? TEXT : DIM);
  if (clock_minute < 0) return;
  line(0, 56, clock_minute % 720 * 0.5f, 7, TEXT);
  line(0, 86, clock_minute % 60 * 6, 5, TEXT);
  lv_draw_rect_dsc_t dot;
  lv_draw_rect_dsc_init(&dot);
  dot.bg_color = lv_color_hex(BLUE);
  dot.radius = LV_RADIUS_CIRCLE;
  const lv_area_t area = {CENTER - 6, CENTER - 6, CENTER + 5, CENTER + 5};
  lv_draw_rect(l, &dot, &area);
}

void draw_select() {
  set_ring(NO_RING);
  const int end = entry_end(), first = first_entry(), n = end - first;
  no_stations.set(n == 0 ? "Keine Sender" : "");
  show(selected_bar, n > 0);
  show(scroll, n > 1);
  sel = std::clamp(sel, first, last_entry());
  if (sel == shown_sel && !logos_event) return;
  shown_sel = sel;
  for (size_t i = 0; i < std::size(ROWS); i++) {
    const int entry = sel + ROWS[i].offset;
    const bool on = entry >= first && entry < end;
    const std::string text = !on ? "" : entry == DESIGN ? "Design" : choosing ? hooks.designs[entry] : station_name(entry);
    show(rows[i].disc.box, on);
    if (on && (choosing || entry == DESIGN))
      rows[i].disc.set_text(choosing && entry == hooks.design ? "\uEA5E" : "\uEB01", ROWS[i].offset == 0 ? font.icon24 : font.icon16);
    else if (on)
      rows[i].disc.set(entry, text);
    Label &name = rows[i].name;
    const int h = ROWS[i].offset == 0 ? fit(name, text, {font.bold20, font.bold16, font.bold13}, 1)
                                      : fit(name, text, {font.text14}, 1);
    lv_obj_set_y(name.o, ROWS[i].y - h / 2 - (entry == DESIGN && ROWS[i].offset == 0 ? 8 : 0));
  }
  design_name.set(sel == DESIGN ? hooks.designs[hooks.design] : "");
  if (n > 1) {
    const int mark = std::max(5, SCROLL_SPAN / n);
    const int start = (SCROLL_SPAN - mark) * (sel - first) / (n - 1);
    lv_arc_set_angles(scroll, start, start + mark);
  }
}

void draw() {
  const bool number_on = screen == CLOCK && volume_shown.running();
  show(play_layer, screen == BOOT || screen == PLAY || screen == OTA);
  show(clock_layer, screen == CLOCK && !number_on);
  show(number_layer, number_on);
  show(select_layer, screen == SELECT);
  if (screen != PLAY) {
    show(cover, false);
    show(art.box, false);
    show(progress, false);
    elapsed.set("");
    remaining.set("");
    loudness.set("");
  }
  switch (screen) {
    case BOOT: draw_boot(); break;
    case CLOCK: draw_clock(); break;
    case PLAY: draw_play(); break;
    case SELECT: draw_select(); break;
    case OTA: break;
  }
}

void draw_ota(const char *head, float percent, uint32_t color) {
  source.set("");
  place_text(head, "", CENTER, 180);
  set_ring_value(FULL, color, percent / 100);
  char buf[12] = "";
  if (percent < 100) snprintf(buf, sizeof(buf), "%.0f %%", percent);
  bottom.set(buf);
  draw();
  lv_task_handler();
}

float ota_percent = 0;

}  // namespace

// ---------------- interface ----------------

void start(lv_obj_t *parent, const Fonts &fonts) {
  if (root != nullptr) return;
  font = fonts;
  root = parent;
  lv_obj_set_style_bg_color(root, lv_color_hex(BG), 0);
  lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
  lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);

  cover = lv_image_create(root);
  // Slightly larger than the screen: LVGL fades out the last pixels of a scaled image.
  lv_obj_set_size(cover, SIZE + 8, SIZE + 8);
  lv_obj_center(cover);
  lv_image_set_inner_align(cover, LV_IMAGE_ALIGN_STRETCH);
  show(cover, false);

  arc = make_arc(root, 230, 8, TRACK);
  show(arc, false);

  play_layer = layer(root);
  art.create(play_layer, CENTER, 72, ART, font.bold20);
  source.create(play_layer, 44, 120, font.bold13, AMBER);
  title.create(play_layer, 0, 184, font.bold20, TEXT);
  artist.create(play_layer, 0, 184, font.text14, SUB);
  bottom.create(play_layer, 192, 110, font.text14, SUB);
  loudness.create(play_layer, 166, 120, font.bold20, TEXT);
  progress = lv_bar_create(play_layer);
  lv_obj_remove_style_all(progress);
  lv_obj_set_size(progress, BAR_W, 5);
  lv_obj_set_pos(progress, (SIZE - BAR_W) / 2, 156);
  lv_bar_set_range(progress, 0, BAR_W);
  for (const lv_part_t part : {LV_PART_MAIN, LV_PART_INDICATOR}) {
    lv_obj_set_style_radius(progress, LV_RADIUS_CIRCLE, part);
    lv_obj_set_style_bg_opa(progress, LV_OPA_COVER, part);
    lv_obj_set_style_bg_color(progress, lv_color_hex(part == LV_PART_MAIN ? BAR_TRACK : AMBER), part);
  }
  elapsed.create(play_layer, 166, BAR_W, font.text14, SUB);
  lv_obj_set_style_text_align(elapsed.o, LV_TEXT_ALIGN_LEFT, 0);
  remaining.create(play_layer, 166, BAR_W, font.text14, SUB);
  lv_obj_set_style_text_align(remaining.o, LV_TEXT_ALIGN_RIGHT, 0);

  clock_layer = layer(root);
  date.create(clock_layer, 158, 100, font.text14, DIM);
  lv_obj_add_event_cb(clock_layer, draw_hands, LV_EVENT_DRAW_POST, nullptr);

  number_layer = layer(root);
  number.create(number_layer, 82, 140, font.number44, TEXT);
  number_unit.create(number_layer, 140, 140, font.text14, SUB);

  select_layer = layer(root);
  selected_bar = lv_obj_create(select_layer);
  lv_obj_remove_style_all(selected_bar);
  lv_obj_set_size(selected_bar, 208, 44);
  lv_obj_set_pos(selected_bar, 16, CENTER - 22);
  lv_obj_set_style_radius(selected_bar, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(selected_bar, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(selected_bar, lv_color_hex(SELECTED), 0);
  for (size_t i = 0; i < std::size(ROWS); i++) {
    const RowLayout &l = ROWS[i];
    rows[i].disc.create(select_layer, l.x, l.y, l.logo, font.bold13, l.offset == 0 ? SELECTED : BG);
    Label &name = rows[i].name;
    name.create(select_layer, 0, l.width, font.text14, l.color);
    lv_obj_set_x(name.o, l.x + l.logo / 2 + 9);
    lv_obj_set_style_text_align(name.o, LV_TEXT_ALIGN_LEFT, 0);
  }
  design_name.create(select_layer, CENTER + 2, ROWS[2].width, font.text14, SUB);
  lv_obj_set_x(design_name.o, ROWS[2].x + ROWS[2].logo / 2 + 9);
  lv_obj_set_style_text_align(design_name.o, LV_TEXT_ALIGN_LEFT, 0);
  scroll = make_arc(select_layer, 234, 4, TRACK);
  lv_arc_set_rotation(scroll, 360 - SCROLL_SPAN / 2);
  lv_arc_set_bg_angles(scroll, 0, SCROLL_SPAN);
  lv_obj_set_style_arc_color(scroll, lv_color_hex(TEXT), LV_PART_INDICATOR);
  no_stations.create(select_layer, CENTER - lv_font_get_line_height(font.bold20) / 2, 180, font.bold20, TEXT);
}

void show() {
  screen = hooks.read().wifi ? CLOCK : BOOT;
  connected.on = connecting.on = volume_shown.on = false;
  cover_event = logos_event = true;
  sync();
}

void sync() {
  if (root == nullptr) return;
  s = hooks.read();

  if (selected_event) {
    selected_event = false;
    connecting.set(15000);
    if (screen != BOOT && screen != OTA) open(PLAY);
  }
  if (volume_event) {
    volume_event = false;
    volume_shown.set(2000);
  }
  if (s.playing) {
    idle.set(2000);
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
    case SELECT:
      if (!menu.running()) home();
      break;
    case OTA:
      if (ota_failed.on && !ota_failed.running()) home();
      break;
  }
  draw();
  cover_event = logos_event = false;
}

void station_selected() { selected_event = true; }
void volume_changed() { volume_event = true; }
void cover_changed() { cover_event = true; }
void logos_changed() { logos_event = true; }

void turn(int dir) {
  if (screen == CLOCK || screen == PLAY) {
    hooks.volume_step(dir);
  } else if (screen == SELECT) {
    menu.set(20000);
    sel = std::clamp(sel + dir, first_entry(), last_entry());
  }
}

void click() {
  if (screen == CLOCK || screen == PLAY) {
    open(SELECT);
  } else if (screen == SELECT && choosing) {
    if (sel == hooks.design) choose_design(false);
    else hooks.show_design(sel);
  } else if (screen == SELECT && sel == DESIGN) {
    choose_design(true);
  } else if (screen == SELECT && station_count() > 0) {
    hooks.play(sel);
  }
}

void hold() {
  if (screen == SELECT) {
    if (choosing) choose_design(false);
    else home();
  } else if (screen == PLAY) {
    connecting.on = false;
    hooks.stop();
    open(SELECT);
  }
}

void ota_begin() {
  screen = OTA;
  ota_failed.on = false;
  ota_progress(0);
}

void ota_progress(float percent) {
  ota_percent = percent;
  draw_ota("Update", percent, BLUE);
}

void ota_end() { draw_ota("Update fertig", 100, BLUE); }

void ota_error() {
  ota_failed.set(5000);
  draw_ota("Update fehlgeschlagen", ota_percent, DIM);
}

}  // namespace round_ui
