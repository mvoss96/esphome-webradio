// Amber dot-matrix UI of the web radio for the LilyGO T-Display-S3 (320 x 170): a 106 x 56 virtual screen,
// each dot 2 x 2 pixels on a 3-pixel pitch. ui/retro.yaml fills `hooks`, calls the input functions and
// render() from the display lambda, which the UI task (show()) updates; screens and navigation live here.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <vector>
#include "driver/gpio.h"
#include "esphome/components/display/display.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/time.h"
#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif

namespace retro {

inline const int VW = 106, VH = 56;
inline bool v[VH][VW];

// ---------------- font ----------------
// One glyph: five rows, '#' = lit; the width is the row length.
struct Glyph {
  char c;
  const char *rows[5];
};

inline const Glyph FONT[] = {
    {'A', {".###.", "#...#", "#####", "#...#", "#...#"}}, {'B', {"####.", "#...#", "####.", "#...#", "####."}},
    {'C', {".####", "#....", "#....", "#....", ".####"}}, {'D', {"####.", "#...#", "#...#", "#...#", "####."}},
    {'E', {"#####", "#....", "####.", "#....", "#####"}}, {'F', {"#####", "#....", "####.", "#....", "#...."}},
    {'G', {".####", "#....", "#..##", "#...#", ".####"}}, {'H', {"#...#", "#...#", "#####", "#...#", "#...#"}},
    {'I', {"#", "#", "#", "#", "#"}},                     {'J', {"....#", "....#", "....#", "#...#", ".###."}},
    {'K', {"#...#", "#..#.", "###..", "#..#.", "#...#"}}, {'L', {"#....", "#....", "#....", "#....", "#####"}},
    {'M', {"#...#", "##.##", "#.#.#", "#...#", "#...#"}}, {'N', {"#...#", "##..#", "#.#.#", "#..##", "#...#"}},
    {'O', {".###.", "#...#", "#...#", "#...#", ".###."}}, {'P', {"####.", "#...#", "####.", "#....", "#...."}},
    {'R', {"####.", "#...#", "####.", "#..#.", "#...#"}}, {'S', {".####", "#....", ".###.", "....#", "####."}},
    {'T', {"#####", "..#..", "..#..", "..#..", "..#.."}}, {'U', {"#...#", "#...#", "#...#", "#...#", ".###."}},
    {'V', {"#...#", "#...#", "#...#", ".#.#.", "..#.."}}, {'W', {"#...#", "#...#", "#.#.#", "##.##", "#...#"}},
    {'X', {"#...#", ".#.#.", "..#..", ".#.#.", "#...#"}}, {'Y', {"#...#", ".#.#.", "..#..", "..#..", "..#.."}},
    {'Z', {"#####", "...#.", "..#..", ".#...", "#####"}}, {'0', {".###.", "#..##", "#.#.#", "##..#", ".###."}},
    {'1', {".#.", "##.", ".#.", ".#.", "###"}},           {'2', {"####.", "....#", ".###.", "#....", "#####"}},
    {'3', {"####.", "....#", ".###.", "....#", "####."}}, {'4', {"#...#", "#...#", "#####", "....#", "....#"}},
    {'5', {"#####", "#....", "####.", "....#", "####."}}, {'6', {".###.", "#....", "####.", "#...#", ".###."}},
    {'7', {"#####", "....#", "...#.", "..#..", "..#.."}}, {'8', {".###.", "#...#", ".###.", "#...#", ".###."}},
    {'9', {".###.", "#...#", ".####", "....#", ".###."}}, {':', {".", "#", ".", "#", "."}},
    {'.', {".", ".", ".", ".", "#"}},                     {'-', {"...", "...", "###", "...", "..."}},
    {'/', {"....#", "...#.", "..#..", ".#...", "#...."}}, {' ', {"...", "...", "...", "...", "..."}},
    {'>', {"#..", ".#.", "..#", ".#.", "#.."}},           {'<', {"..#", ".#.", "#..", ".#.", "..#"}},
    {'%', {"#...#", "...#.", "..#..", ".#...", "#...#"}}, {'+', {"...", ".#.", "###", ".#.", "..."}},
    {',', {"..", "..", "..", ".#", "#."}},                {'?', {"###.", "...#", ".##.", "....", ".#.."}},
    {'!', {"#", "#", "#", ".", "#"}},                     {'(', {".#", "#.", "#.", "#.", ".#"}},
    {')', {"#.", ".#", ".#", ".#", "#."}},                {'Q', {".###.", "#...#", "#.#.#", "#..#.", ".##.#"}},
    {'\'', {"#", "#", ".", ".", "."}},                    {'&', {".#..", "#.#.", ".#..", "#.#.", ".#.#"}},
};

inline const Glyph *glyph(char c) {
  for (const auto &g : FONT)
    if (g.c == c) return &g;
  return nullptr;
}

// Upper-case copy of a UTF-8 text in the characters the font has: Ä, Ö, Ü stay (drawn with dots),
// ß becomes SS, other Latin-1 letters lose their accent, everything else outside ASCII is dropped.
inline std::string up(const std::string &s) {
  // Latin-1 letters U+00C0..U+00DF and U+00E0..U+00FF share this order.
  static const char *const LATIN[32] = {"A", "A", "A", "A", "\xC3\x84", "A", "AE", "C", "E", "E", "E",
                                        "E", "I", "I", "I", "I", "D", "N", "O", "O", "O", "O",
                                        "\xC3\x96", "", "O", "U", "U", "U", "\xC3\x9C", "Y", "", "SS"};
  std::string out;
  for (size_t i = 0; i < s.size(); i++) {
    const uint8_t c = s[i];
    if (c < 0x80) {
      out += (c >= 'a' && c <= 'z') ? (char) (c - 32) : (char) c;
    } else if (c == 0xC3 && i + 1 < s.size()) {
      const uint8_t n = s[++i];
      out += n == 0xBF ? "Y" : n >= 0x80 && n <= 0xBF ? LATIN[(n - 0x80) & 0x1F] : "";
    } else if (c >= 0xC0) {
      // skip the continuation bytes of any other character
      while (i + 1 < s.size() && ((uint8_t) s[i + 1] & 0xC0) == 0x80) i++;
    }
  }
  return out;
}

// ---------------- drawing ----------------
inline void clear() { memset(v, 0, sizeof(v)); }

// Drawing is limited to the columns clip_x0 .. clip_x1 - 1 (used by the scrolling text).
// ink = false erases dots, for dark text on a lit bar.
inline int clip_x0 = 0, clip_x1 = VW;
inline bool ink = true;

inline void rect(int x, int y, int w, int h) {
  for (int j = y; j < y + h; j++)
    for (int i = x; i < x + w; i++)
      if (i >= clip_x0 && i < clip_x1 && j >= 0 && j < VH) v[j][i] = ink;
}

inline int pmod(int a, int m) { return ((a % m) + m) % m; }

// Map one UTF-8 character to a font character; Ä, Ö, Ü are drawn as A, O, U with two dots above (umlaut = true).
inline const char *next_char(const char *s, char &c, bool &umlaut) {
  umlaut = false;
  if ((uint8_t) s[0] == 0xC3 && s[1]) {
    uint8_t n = (uint8_t) s[1];
    if (n == 0x84 || n == 0x96 || n == 0x9C) {
      c = n == 0x84 ? 'A' : n == 0x96 ? 'O' : 'U';
      umlaut = true;
      return s + 2;
    }
  }
  c = *s;
  return s + 1;
}

// Width of a character's cell: digits all take 5 columns, so numbers keep their place when they change.
inline int cell_width(char c, const Glyph *g) { return c >= '0' && c <= '9' ? 5 : strlen(g->rows[0]); }

inline int text_width(const char *s, int scale) {
  int w = 0;
  char c;
  bool u;
  while (*s) {
    s = next_char(s, c, u);
    const Glyph *g = glyph(c);
    if (g) w += (cell_width(c, g) + 1) * scale;
  }
  return w > 0 ? w - scale : 0;
}

// Text with its baseline at y; align: 0 left, 1 centre, 2 right.
inline void text(const char *s, int x, int y, int scale = 1, int align = 0) {
  int w = text_width(s, scale);
  if (align == 1) x -= w / 2;
  if (align == 2) x -= w;
  int top = y - 5 * scale;
  char c;
  bool umlaut;
  while (*s) {
    s = next_char(s, c, umlaut);
    const Glyph *g = glyph(c);
    if (!g) continue;
    int gw = strlen(g->rows[0]), cw = cell_width(c, g), gx = x + (cw - gw) / 2 * scale;
    for (int r = 0; r < 5; r++)
      for (int k = 0; k < gw; k++)
        if (g->rows[r][k] == '#') rect(gx + k * scale, top + r * scale, scale, scale);
    if (umlaut) {
      rect(x + 1 * scale, top - 2 * scale, scale, scale);
      rect(x + 3 * scale, top - 2 * scale, scale, scale);
    }
    x += (cw + 1) * scale;
  }
}

// Large digits, 8 x 14 dots with a 2-dot stroke, for the clock.
inline const int BIG_W = 8, BIG_H = 14;
inline const char *BIG[10][BIG_H] = {
    {".######.", "########", "##....##", "##....##", "##....##", "##....##", "##....##", "##....##", "##....##",
     "##....##", "##....##", "##....##", "########", ".######."},
    {"...##...", "..###...", ".####...", ".#.##...", "...##...", "...##...", "...##...", "...##...", "...##...",
     "...##...", "...##...", "...##...", ".######.", ".######."},
    {".######.", "########", "##....##", "......##", "......##", "......##", ".######.", "######..", "##......",
     "##......", "##......", "##......", "########", "########"},
    {".######.", "########", "##....##", "......##", "......##", "......##", "..#####.", "..#####.", "......##",
     "......##", "......##", "##....##", "########", ".######."},
    {"##....##", "##....##", "##....##", "##....##", "##....##", "##....##", "########", ".#######", "......##",
     "......##", "......##", "......##", "......##", "......##"},
    {"########", "########", "##......", "##......", "##......", "##......", "#######.", "########", "......##",
     "......##", "......##", "##....##", "########", ".######."},
    {".######.", "########", "##....##", "##......", "##......", "##......", "#######.", "########", "##....##",
     "##....##", "##....##", "##....##", "########", ".######."},
    {"########", "########", "......##", "......##", ".....##.", ".....##.", "....##..", "....##..", "...##...",
     "...##...", "...##...", "...##...", "...##...", "...##..."},
    {".######.", "########", "##....##", "##....##", "##....##", "##....##", ".######.", ".######.", "##....##",
     "##....##", "##....##", "##....##", "########", ".######."},
    {".######.", "########", "##....##", "##....##", "##....##", "##....##", "########", ".#######", "......##",
     "......##", "......##", "##....##", "########", ".######."},
};

inline void big_digit(int d, int x, int y) {
  for (int r = 0; r < BIG_H; r++)
    for (int c = 0; c < BIG_W; c++)
      if (BIG[d % 10][r][c] == '#') rect(x + c, y + r, 1, 1);
}

// Start of the scrolling texts; reset when what they show changes.
inline uint32_t scroll_t0 = 0;

// Animations move per frame (50 ms), not per millisecond: a step that is no multiple of the frame time
// moves 0 or 1 dots per frame and judders. Rounded to whole frames, so small timing jitter does not matter.
inline const uint32_t FRAME_MS = 50;
inline uint32_t frames_since(uint32_t t0) { return (esphome::millis() - t0 + FRAME_MS / 2) / FRAME_MS; }

// Left end of a big text: centred if it fits, at the left edge if it scrolls.
inline int rest_x(const char *s, int scale) {
  int w = text_width(s, scale);
  return w <= VW ? (VW - w) / 2 : 0;
}

// Text that scrolls dot by dot when it is wider than maxw, with a 2 s pause at the start of every pass.
// A text that fits is centred when centre is set.
inline void marquee(const char *s, int y, int maxw, int scale = 1, bool centre = false) {
  const int GAP = 18 * scale;
  const uint32_t STEP = 2, PAUSE = 40;  // frames per dot, frames of pause at the start (2 s)
  int w = text_width(s, scale);
  if (w <= maxw) {
    centre ? text(s, maxw / 2, y, scale, 1) : text(s, 0, y, scale);
    return;
  }
  uint32_t period = PAUSE + (w + GAP) * STEP;
  uint32_t f = frames_since(scroll_t0) % period;
  int off = f < PAUSE ? 0 : (f - PAUSE) / STEP;
  clip_x1 = maxw;
  text(s, -off, y, scale);
  text(s, -off + w + GAP, y, scale);
  clip_x1 = VW;
}

// Big line: centred if it fits, otherwise scrolling.
inline void big(const std::string &s) { marquee(s.c_str(), 25, VW, 2, true); }

// Second line for a status or a description: centred, scrolling when too long.
inline void line(const std::string &s) {
  if (s.empty()) return;
  marquee(s.c_str(), 37, VW, 1, true);
}

// Second line with the ">" lead of the radio text, for what the source sends (artist).
inline void radio_text(const std::string &s) {
  if (s.empty()) return;
  marquee((">  " + s).c_str(), 37, VW);
}

// ---------------- graphics of the bottom zone ----------------
// 26 bands with a peak dot. The levels come from a simulated beat (120 bpm) plus noise while something
// plays and fall flat otherwise. Bars rise at once and fall at FALL per second; a peak holds, then sinks.
inline const int BANDS = 26;
inline float lvl[BANDS], peak[BANDS];
inline uint32_t peak_t[BANDS], lvl_t = 0;

inline float noise(uint32_t now, int b) {
  uint32_t h = (now / 100) * 2654435761u ^ (b + 1) * 40503u;
  h ^= h >> 15;
  h *= 2246822519u;
  h ^= h >> 13;
  return (h & 0xFF) / 255.0f;
}

// gain 0 lets every band fall to zero.
inline void update_levels(uint32_t now, float gain) {
  const float FALL = 2.0f, PEAK_FALL = 0.8f;
  const uint32_t PEAK_HOLD_MS = 450;
  float dt = (now - lvl_t) / 1000.0f;
  lvl_t = now;
  float beat = expf(-(float) (now % 500) / 110.0f);
  for (int b = 0; b < BANDS; b++) {
    float f = b / (float) (BANDS - 1);  // 0 = bass, 1 = treble
    float base = 0.32f - 0.18f * f, kick = 0.6f * (1.0f - f) * (1.0f - f), nz = 0.2f + 0.3f * f;
    float target = std::min(1.0f, (base + kick * beat + nz * noise(now, b)) * gain);
    lvl[b] = target > lvl[b] ? target : std::max(target, lvl[b] - FALL * dt);
    if (lvl[b] >= peak[b]) {
      peak[b] = lvl[b];
      peak_t[b] = now;
    } else if (now - peak_t[b] > PEAK_HOLD_MS) {
      peak[b] = std::max(lvl[b], peak[b] - PEAK_FALL * dt);
    }
  }
}

// Spectrum over the full width: 26 bars in the segment rows (47..54), each with its falling peak dot.
inline void spectrum() {
  for (int b = 0; b < BANDS; b++) {
    int x = 1 + b * 4, h = std::max(1, (int) lroundf(lvl[b] * 8)), p = (int) lroundf(peak[b] * 8);
    rect(x, 55 - h, 3, h);
    if (p > h) rect(x, 54 - p, 3, 1);
  }
}

// Row of 26 segments with the first `lit` ones on, the rest as a base line.
inline void segments(int y_bottom, int h, int lit) {
  for (int b = 0; b < BANDS; b++) {
    int x = 1 + b * 4;
    b < lit ? rect(x, y_bottom - h + 1, 3, h) : rect(x, y_bottom, 3, 1);
  }
}

// Three lit segments that run back and forth along the row while waiting.
inline void chaser() {
  int step = frames_since(0) % 46, pos = step < 23 ? step : 46 - step;
  for (int b = 0; b < BANDS; b++) {
    int x = 1 + b * 4;
    (b >= pos && b < pos + 3) ? rect(x, 47, 3, 8) : rect(x, 54, 3, 1);
  }
}

// Thin progress line on row 55: solid up to frac, dotted after.
inline void progress_line(float frac) {
  int p = (int) (std::max(0.0f, std::min(1.0f, frac)) * VW);
  rect(0, 55, p, 1);
  for (int x = p + 1; x < VW; x += 2) rect(x, 55, 1, 1);
}

// Position in a short list: one segment per entry, the current one tall.
inline void index_bar(int count, int current) {
  int w = count * 6 - 2, x0 = (VW - w) / 2;
  for (int i = 0; i < count; i++) i == current ? rect(x0 + i * 6, 47, 4, 8) : rect(x0 + i * 6, 54, 4, 1);
}

// Position in a long list: dotted track with a 6-dot block at frac.
inline void pos_bar(float frac) {
  for (int x = 0; x < VW; x += 2) rect(x, 54, 1, 1);
  rect((int) (frac * (VW - 6)), 52, 6, 3);
}

// Markers for `count` entries: one per entry while they fit, a position bar beyond.
inline void markers(int count, int current) {
  if (count <= 17) index_bar(count, current);
  else pos_bar(current / (float) (count - 1));
}

// Bipolar bar for -6..+6 dB: segments from the centre to the value, a mark at 0.
inline void db_bar(float db) {
  const int mid = 13, half = (int) lroundf(db * 2);  // two segments per dB
  for (int b = 0; b < BANDS; b++) {
    int x = 1 + b * 4, k = b - mid;
    bool on = half > 0 ? (k >= 0 && k < half) : (k < 0 && k >= half);
    on ? rect(x, 47, 3, 8) : rect(x, 54, 3, 1);
  }
  rect(1 + mid * 4 - 1, 44, 1, 11);
}

// Longest prefix of s that fits into maxw dots: cut at a space, or mid-word with a "."; the longer wins.
inline std::string fit(const std::string &s, int maxw) {
  if (text_width(s.c_str(), 1) <= maxw) return s;
  std::string word = s;
  size_t sp;
  while ((sp = word.rfind(' ')) != std::string::npos) {
    word.resize(sp);
    if (text_width(word.c_str(), 1) <= maxw) break;
  }
  if (text_width(word.c_str(), 1) > maxw) word.clear();
  std::string chars;
  for (size_t len = s.size(); len > 1; len--) {
    chars = s.substr(0, len - 1) + ".";
    if (text_width(chars.c_str(), 1) <= maxw) break;
  }
  return chars.size() > word.size() + 1 ? chars : word;
}

// Second line with the neighbours: one name left (with "<"), one right (with ">"). The names share the width:
// one gets what the other leaves.
inline void neighbours(const std::string &left, const std::string &right) {
  const int ARROW = 9, GAP = 6;
  int avail = VW - 2 * ARROW - GAP, wr = text_width(right.c_str(), 1);
  std::string l = fit(left, std::max(avail / 2, avail - std::min(wr, avail / 2)));
  std::string r = fit(right, avail - text_width(l.c_str(), 1));
  if (!l.empty()) text(("< " + l).c_str(), 0, 37);
  if (!r.empty()) text((r + " >").c_str(), VW - 1, 37, 1, 2);
}

// ---------------- state from the radio ----------------
enum Source { NONE, RADIO, AIRPLAY, SENDSPIN };

// What the screens show, read from the core by hooks.read once per frame and before each input.
struct State {
  bool wifi = false;
  bool wifi_setup = false;  // own access point open for Wi-Fi setup
  std::string ap_ssid;
  bool playing = false;  // playing or paused
  bool paused = false;
  Source source = NONE;
  int station = 0;
  const std::vector<std::string> *stations = nullptr;
  std::string title, artist, sender;
  float pos_s = 0, len_s = 0;  // len_s 0: no end
  float volume = 0;            // 0..1
  bool muted = false;
  float rssi = NAN;
  std::string ip;
  bool ha = false;
  const char *version = "";
  esphome::ESPTime now{};
  float dim_after = 15, bass = 0, mid = 0, treble = 0;
  int bl_on = 16, bl_standby = 3;
  bool grid = true;
};

enum Setting { DIM, BASS, MID, TREBLE, BL_ON, BL_STANDBY, GRID };

// Set by ui/retro.yaml at boot.
struct Hooks {
  std::function<void(State &)> read;
  std::function<void(int)> play;         // play the station with this index
  std::function<void(int)> volume_step;  // +1 / -1 = 5 %
  std::function<void()> stop, pause_toggle;
  std::function<void(Setting, float)> set;
  std::vector<std::string> designs;       // names of the UIs; empty with only one, then SETUP has no entry for them
  int design = 0;                         // index of this UI
  std::function<void(int)> show_design;   // show the UI with this index
};
inline Hooks hooks;

inline State read() {
  State s;
  if (hooks.read) hooks.read(s);
  return s;
}

// ---------------- main loop and UI task ----------------
// The screen is drawn by its own task (show()), so it keeps moving while the main loop stalls, e.g. for
// seconds while the media player cancels a stream that is still connecting. The main loop runs the
// inputs and the hooks; sync() hands the radio's state to the task. `lock` guards everything both use.
inline std::recursive_mutex lock;
using Guard = std::lock_guard<std::recursive_mutex>;
inline State shared;                         // the state the task draws, copied by sync()
inline std::vector<std::string> shared_stations;
inline int play_request = -1;                // a station the task wants started; sync() starts it

inline int station_count(const State &s) { return s.stations ? (int) s.stations->size() : 0; }
inline std::string station_name(const State &s, int i) {
  int n = station_count(s);
  return n ? up((*s.stations)[pmod(i, n)]) : "";
}

// ---------------- backlight ----------------
// The AW9364 LED driver has 16 levels. Each short low pulse on its EN pin steps one level down,
// wrapping from 1 to 16; low for more than 2.5 ms switches it off.
inline const gpio_num_t BL_PIN = GPIO_NUM_38;
inline int bl_level = 0;

inline void set_backlight(int value) {
  value = std::min(16, value);
  if (value == bl_level) return;
  if (value <= 0) {
    gpio_set_level(BL_PIN, 0);
    esphome::delay(3);
    bl_level = 0;
    return;
  }
  if (bl_level == 0) {
    gpio_set_level(BL_PIN, 1);
    bl_level = 16;
    esphome::delayMicroseconds(30);
  }
  int num = (16 + (16 - value) - (16 - bl_level)) % 16;
  {
    esphome::InterruptLock lock;
    for (int i = 0; i < num; i++) {
      gpio_set_level(BL_PIN, 0);
      esphome::delayMicroseconds(1);
      gpio_set_level(BL_PIN, 1);
      esphome::delayMicroseconds(1);
    }
  }
  bl_level = value;
}

inline void backlight_init() {
  gpio_reset_pin(BL_PIN);
  gpio_set_direction(BL_PIN, GPIO_MODE_OUTPUT);
  gpio_set_level(BL_PIN, 0);
  esphome::delay(3);
  bl_level = 0;
  set_backlight(16);
}

// ---------------- navigation state ----------------
enum Screen { HOME, MENU, STATIONS, SETUP, EDIT, INFO, DESIGNS };
enum Edit { EDIT_DIM, EDIT_BRIGHTNESS, EDIT_EQ };

inline Screen screen = HOME;
inline int sel = 0;            // entry of MENU, SETUP, INFO, DESIGNS; station in STATIONS
inline Edit edit = EDIT_DIM;   // what EDIT changes
inline int edit_part = 0;      // brightness: 0 on, 1 standby; EQ: band 0..2
inline float edit_old[2] = {};  // values on entry, restored by hold
inline uint32_t last_input = 0, volume_until = 0, toast_until = 0, connect_until = 0;
// Station chosen with the keys on the playing screen. It plays once no key was pressed for PLAY_DELAY_MS:
// starting or cancelling a stream stalls the main loop for up to 2.5 s, and key presses during that time
// are lost.
inline int key_station = -1;
inline uint32_t key_t0 = 0;
// The station the playing screen shows: the chosen one until the radio has switched to it.
inline int shown_station(const State &s) {
  return key_station >= 0 ? key_station : play_request >= 0 ? play_request : s.station;
}
// OTA: percent while running, then 1 done or -1 failed.
inline bool ota = false;
inline float ota_pct = 0;
inline int ota_result = 0;
inline uint32_t ota_error_t = 0;

inline const uint32_t MENU_TIMEOUT_MS = 20000, VOLUME_MS = 3000, TOAST_MS = 2000, PLAY_DELAY_MS = 1000;
inline const int DIM_STEPS[] = {0, 5, 10, 15, 30, 60, 120, 300};
inline const int DIM_COUNT = sizeof(DIM_STEPS) / sizeof(DIM_STEPS[0]);

inline int dim_index(float seconds) {
  int best = 0;
  for (int i = 0; i < DIM_COUNT; i++)
    if (std::fabs(DIM_STEPS[i] - seconds) < std::fabs(DIM_STEPS[best] - seconds)) best = i;
  return best;
}

// The display dims only when idle: the home screen while nothing plays (stopped or paused) and the radio
// is not busy. The dim time counts from the last input or from the moment the radio became idle.
inline uint32_t idle_t0 = 0;  // set by render() on every frame that is not idle
inline bool dimmed(const State &s) {
  uint32_t since = esphome::millis() - std::max(last_input, idle_t0);
  return s.dim_after > 0 && since > (uint32_t) (s.dim_after * 1000);
}

// The playing screen shows while something plays, or while a station connects.
inline bool show_playing(const State &s) {
  return (s.playing || esphome::millis() < connect_until) && !(s.paused && dimmed(s));
}

// Entries of the main menu; the playing source only while AirPlay or Sendspin plays.
struct Entry {
  std::string name, text;
};
inline std::vector<Entry> menu_entries(const State &s) {
  std::vector<Entry> e{{"STATION", "CHOOSE A STATION"}};
  if (s.playing && s.source == AIRPLAY) e.push_back({"AIRPLAY", "BACK TO PLAYBACK"});
  if (s.playing && s.source == SENDSPIN) e.push_back({"SENDSPIN", "BACK TO PLAYBACK"});
  e.push_back({"SETUP", "SOUND, DISPLAY, INFO"});
  return e;
}

// Entries of SETUP; DESIGN only with another UI.
inline std::vector<Entry> setup_entries() {
  std::vector<Entry> e{{"EQUALIZER", "BASS, MID, HIGH"}, {"DIM", ""}, {"BRIGHT", ""}, {"GRID", ""}};
  if (!hooks.designs.empty()) e.push_back({"DESIGN", up(hooks.designs[hooks.design])});
  e.push_back({"INFO", "IP, WIFI, VERSION"});
  return e;
}
inline int setup_last() { return setup_entries().size() - 1; }

inline const int INFO_COUNT = 5;

// ---------------- hooks from the core ----------------
inline void station_selected(bool started) {
  Guard g(lock);
  uint32_t ms = esphome::millis();
  if (started) connect_until = ms + 15000;
  scroll_t0 = ms;
  screen = HOME;
}

inline void play_started() {
  Guard g(lock);
  connect_until = 0;
}

inline void source_changed() {
  Guard g(lock);
  State s = read();
  scroll_t0 = esphome::millis();
  if (screen == HOME && (s.source == AIRPLAY || s.source == SENDSPIN)) toast_until = scroll_t0 + TOAST_MS;
}

inline void track_changed() {
  Guard g(lock);
  scroll_t0 = esphome::millis();
}
inline void volume_changed() {
  Guard g(lock);
  volume_until = esphome::millis() + VOLUME_MS;
}
inline bool volume_shown() { return esphome::millis() < volume_until; }

// While the volume shows, any other input only closes it; the screen behind stays as it was.
inline bool close_volume() {
  if (!volume_shown()) return false;
  volume_until = 0;
  return true;
}

// An input or a direct action: the display wakes. The input acts as well, since a dimmed display stays
// readable.
inline void wake() {
  Guard g(lock);
  last_input = esphome::millis();
}

inline void ota_begin() {
  Guard g(lock);
  ota = true;
  ota_pct = 0;
  ota_result = 0;
}

// ---------------- input ----------------
inline void open_edit(const State &s, Edit e) {
  screen = EDIT;
  edit = e;
  edit_part = 0;
  edit_old[0] = e == EDIT_DIM ? s.dim_after : s.bl_on;
  edit_old[1] = s.bl_standby;
}

// Lists wrap around at both ends; values in the edit screens stop at their limits.
// Without Wi-Fi the boot screen shows and the inputs only wake the display.

// Knob turn (ui_up / ui_down).
inline void turn(int dir) {
  Guard g(lock);
  wake();
  if (ota || !read().wifi || (screen != HOME && close_volume())) return;
  State s = read();
  switch (screen) {
    case HOME:
      hooks.volume_step(dir);
      volume_changed();
      break;
    case MENU:
      sel = pmod(sel + dir, menu_entries(s).size());
      scroll_t0 = esphome::millis();
      break;
    case STATIONS:
      if (station_count(s) > 0) sel = pmod(sel + dir, station_count(s));
      scroll_t0 = esphome::millis();
      break;
    case SETUP:
      sel = pmod(sel + dir, setup_entries().size());
      scroll_t0 = esphome::millis();
      break;
    case INFO:
      sel = pmod(sel + dir, INFO_COUNT);
      scroll_t0 = esphome::millis();
      break;
    case DESIGNS:
      sel = pmod(sel + dir, hooks.designs.size());
      scroll_t0 = esphome::millis();
      break;
    case EDIT:
      if (edit == EDIT_DIM) {
        hooks.set(DIM, DIM_STEPS[std::max(0, std::min(DIM_COUNT - 1, dim_index(s.dim_after) + dir))]);
      } else if (edit == EDIT_BRIGHTNESS) {
        int cur = edit_part == 0 ? s.bl_on : s.bl_standby;
        hooks.set(edit_part == 0 ? BL_ON : BL_STANDBY, std::max(1, std::min(16, cur + dir)));
      } else {
        static const float LO[3] = {0, -12, -12}, HI[3] = {9, 6, 6};
        const float cur[3] = {s.bass, s.mid, s.treble};
        hooks.set((Setting) (BASS + edit_part),
                  std::max(LO[edit_part], std::min(HI[edit_part], cur[edit_part] + 0.5f * dir)));
      }
      break;
  }
}

// Keys up / down (ui_next / ui_prev): station on the playing screen and the clock, otherwise like turning.
inline void key(int dir) {
  Guard g(lock);
  if (ota) return;
  State s = read();
  if (screen != HOME) {
    turn(dir);
    return;
  }
  wake();
  if (!s.wifi || close_volume()) return;
  int n = station_count(s);
  if (n == 0 || (s.playing && s.source != RADIO)) return;
  if (!s.playing && esphome::millis() >= connect_until) {
    hooks.play(s.station);
    return;
  }
  int from = shown_station(s);
  key_station = pmod(from + dir, n);
  key_t0 = esphome::millis();
  scroll_t0 = key_t0;
}

inline void hold();

// Knob click (ui_enter).
inline void click() {
  Guard g(lock);
  wake();
  if (ota || !read().wifi || close_volume()) return;
  State s = read();
  switch (screen) {
    case HOME:
      screen = MENU;
      sel = 0;
      break;
    case MENU: {
      std::string name = menu_entries(s)[sel].name;
      if (name == "STATION") {
        screen = STATIONS;
        sel = std::min(s.station, std::max(0, station_count(s) - 1));
        scroll_t0 = esphome::millis();
      } else if (name == "SETUP") {
        screen = SETUP;
        sel = 0;
      } else {
        screen = HOME;
      }
      break;
    }
    case STATIONS:
      if (station_count(s) > 0) hooks.play(sel);
      screen = HOME;
      break;
    case SETUP:
      if (sel == 0) open_edit(s, EDIT_EQ);
      else if (sel == 1) open_edit(s, EDIT_DIM);
      else if (sel == 2) open_edit(s, EDIT_BRIGHTNESS);
      else if (sel == 3) hooks.set(GRID, s.grid ? 0 : 1);
      else if (sel < setup_last()) {
        screen = DESIGNS;
        sel = hooks.design;
        scroll_t0 = esphome::millis();
      } else {
        screen = INFO;
        sel = 0;
      }
      break;
    case INFO:
      screen = SETUP;
      sel = setup_last();
      break;
    case DESIGNS:
      if (sel == hooks.design) hold();
      else hooks.show_design(sel);
      break;
    case EDIT:
      // EQ: next band, round and round; the others: next value, then accept.
      if (edit == EDIT_EQ) {
        edit_part = (edit_part + 1) % 3;
      } else if (edit == EDIT_BRIGHTNESS && edit_part == 0) {
        edit_part = 1;
      } else {
        screen = SETUP;
        sel = edit == EDIT_DIM ? 1 : 2;
      }
      break;
  }
}

// Knob hold (ui_back).
inline void hold() {
  Guard g(lock);
  wake();
  if (ota || !read().wifi || close_volume()) return;
  State s = read();
  switch (screen) {
    case HOME:
      if (s.source == RADIO && (s.playing || esphome::millis() < connect_until)) {
        hooks.stop();
        connect_until = 0;
        key_station = play_request = -1;  // a station chosen just before must not start now
      } else if (s.playing) {
        hooks.pause_toggle();
      }
      break;
    case MENU:
      screen = HOME;
      break;
    case STATIONS:
    case SETUP:
      sel = screen == STATIONS ? 0 : (int) menu_entries(s).size() - 1;
      screen = MENU;
      break;
    case INFO:
      screen = SETUP;
      sel = setup_last();
      break;
    case DESIGNS:
      screen = SETUP;
      sel = setup_last() - 1;
      break;
    case EDIT:
      // DIM and brightness: discard; EQ keeps its values.
      if (edit == EDIT_DIM) hooks.set(DIM, edit_old[0]);
      if (edit == EDIT_BRIGHTNESS) {
        hooks.set(BL_ON, edit_old[0]);
        hooks.set(BL_STANDBY, edit_old[1]);
      }
      screen = SETUP;
      sel = edit == EDIT_EQ ? 0 : edit == EDIT_DIM ? 1 : 2;
      break;
  }
}

// ---------------- screens ----------------
inline int wifi_bars(const State &s) {
  if (!s.wifi || std::isnan(s.rssi)) return 0;
  float x = s.rssi;
  return x >= -55 ? 4 : x >= -65 ? 3 : x >= -75 ? 2 : x >= -85 ? 1 : 0;
}

// Status row: inverted tag, Wi-Fi bars, and on the right either `right` or the time (when show_time).
inline void status_row(const State &s, const std::string &tag, const std::string &right = "", bool show_time = true) {
  int w = text_width(tag.c_str(), 1);
  rect(0, 0, w + 4, 9);
  ink = false;
  text(tag.c_str(), 2, 7);
  ink = true;
  int x = w + 7, bars = wifi_bars(s);
  for (int i = 0; i < 4; i++) i < bars ? rect(x + i * 3, 7 - (i + 2), 2, i + 2) : rect(x + i * 3, 6, 2, 1);
  if (!right.empty()) {
    text(right.c_str(), VW - 1, 7, 1, 2);
  } else if (show_time && s.now.is_valid()) {
    char buf[8];
    snprintf(buf, sizeof(buf), "%02d:%02d", s.now.hour, s.now.minute);
    text(buf, VW - 1, 7, 1, 2);
  }
}

inline std::string mmss(float sec) {
  int t = std::max(0, (int) sec);
  char buf[12];
  snprintf(buf, sizeof(buf), "%d:%02d", t / 60, t % 60);
  return buf;
}

// Volume as a number 0..20 (steps of 5 %), MUTE when muted or at 0; the whole screen apart from the status row.
inline void volume_overlay(const State &s) {
  bool mute = s.muted || s.volume < 0.001f;
  int n = (int) lroundf(s.volume * 20);
  char buf[12];
  if (mute) {
    text("MUTE", 53, 25, 2, 1);
  } else {
    // Placed like the widest value, so "VOL" stays put when the number gains a digit.
    snprintf(buf, sizeof(buf), "VOL %d", n);
    text(buf, 53 - text_width("VOL 20", 2) / 2, 25, 2);
  }
  // Second line: what is playing.
  if (s.playing && s.source == RADIO) line(station_name(s, s.station));
  else if (s.playing) line(s.title.empty() ? (s.source == AIRPLAY ? "AIRPLAY" : "SENDSPIN") : up(s.title));
  segments(54, 8, mute ? 0 : (int) lroundf(s.volume * BANDS));
}


inline void screen_radio(const State &s) {
  uint32_t ms = esphome::millis();
  int n = station_count(s);
  status_row(s, "RADIO");
  if (volume_shown()) {
    volume_overlay(s);
    return;
  }
  // Laid out like the station list, so choosing a station leaves the name in place.
  int shown = shown_station(s);
  big(station_name(s, shown));
  if (n > 1) neighbours(station_name(s, shown - 1), station_name(s, shown + 1));
  // The bottom bar shows what the radio does: the running bar while a station connects, else the spectrum.
  if (!s.playing && ms < connect_until) chaser();
  else spectrum();
}

inline void screen_stream(const State &s) {
  std::string right = s.paused ? "PAUSE" : s.len_s > 0 ? "-" + mmss(s.len_s - s.pos_s) : "";
  status_row(s, s.source == AIRPLAY ? "AIRPLAY" : "SENDSPIN", right);
  std::string title = up(s.title), artist = up(s.artist);
  if (volume_shown()) {
    volume_overlay(s);
    return;
  }
  big(title.empty() ? (s.source == AIRPLAY ? "AIRPLAY" : "SENDSPIN") : title);
  radio_text(artist);
  spectrum();
  if (s.len_s > 0) progress_line(s.pos_s / s.len_s);
}

// A source takes over: its name big, the sending device in the radio text, the chaser below.
inline void screen_toast(const State &s) {
  const char *name = s.source == AIRPLAY ? "AIRPLAY" : "SENDSPIN";
  status_row(s, name);
  big(name);
  line(s.sender.empty() ? "CONNECTED" : "FROM " + up(s.sender));
  chaser();
}

inline void screen_clock(const State &s) {
  static const char *DAYS[] = {"SUNDAY", "MONDAY", "TUESDAY", "WEDNESDAY", "THURSDAY", "FRIDAY", "SATURDAY"};
  static const char *MONTHS[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
  status_row(s, "OFF", "", false);
  if (volume_shown()) {
    volume_overlay(s);
    return;
  }
  // four fixed digit cells and a colon: 8 + 2 + 8 + 6 + 8 + 2 + 8 = 42 dots wide
  const int Y = 13, X0 = (VW - 42) / 2;
  const int XS[4] = {X0, X0 + 10, X0 + 24, X0 + 34};
  if (!s.now.is_valid()) {
    for (int x : XS) rect(x + 1, Y + 6, BIG_W - 2, 2);
  } else {
    int d[4] = {s.now.hour / 10, s.now.hour % 10, s.now.minute / 10, s.now.minute % 10};
    for (int i = 0; i < 4; i++) big_digit(d[i], XS[i], Y);
    char buf[32];
    snprintf(buf, sizeof(buf), "%s %d %s", DAYS[s.now.day_of_week - 1], s.now.day_of_month, MONTHS[s.now.month - 1]);
    line(buf);
  }
  spectrum();
  // colon blinks once per second; steady while the time is unknown
  if (!s.now.is_valid() || s.now.second % 2 == 0) {
    rect(X0 + 20, Y + 3, 2, 2);
    rect(X0 + 20, Y + 9, 2, 2);
  }
}

inline void screen_menu(const State &s) {
  auto e = menu_entries(s);
  sel = std::min(sel, (int) e.size() - 1);
  status_row(s, "MENU");
  big(e[sel].name);
  line(e[sel].text);
  index_bar(e.size(), sel);
}

inline void screen_stations(const State &s) {
  int n = station_count(s);
  if (n == 0) {
    status_row(s, "STATION");
    big("EMPTY");
    line("ADD ON WEB PAGE");
    return;
  }
  sel = std::min(sel, n - 1);
  char pos[24];
  snprintf(pos, sizeof(pos), "%d/%d", sel + 1, n);
  status_row(s, "STATION", pos);
  big(station_name(s, sel));
  if (n > 1) neighbours(station_name(s, pmod(sel - 1, n)), station_name(s, pmod(sel + 1, n)));
  markers(n, sel);
}

inline std::string db_text(float db) {
  char buf[12];
  if (std::fabs(db - lroundf(db)) < 0.01f) snprintf(buf, sizeof(buf), "%+d", (int) lroundf(db));
  else snprintf(buf, sizeof(buf), "%+.1f", db);
  return db == 0 ? "0" : buf;
}

inline std::string dim_text(int sec) {
  if (sec <= 0) return "NEVER";
  char buf[16];
  sec < 60 ? snprintf(buf, sizeof(buf), "%d S", sec) : snprintf(buf, sizeof(buf), "%d MIN", sec / 60);
  return buf;
}

inline void screen_setup(const State &s) {
  status_row(s, "SETUP");
  const auto e = setup_entries();
  big(e[sel].name);
  char buf[48];
  switch (sel) {
    case 1:
      snprintf(buf, sizeof(buf), "%s", s.dim_after <= 0 ? "NEVER" : ("AFTER " + dim_text(s.dim_after)).c_str());
      break;
    case 2:
      snprintf(buf, sizeof(buf), "ON %d  STANDBY %d", s.bl_on, s.bl_standby);
      break;
    case 3:
      snprintf(buf, sizeof(buf), "%s", s.grid ? "LIGHT" : "OFF");
      break;
    default:
      snprintf(buf, sizeof(buf), "%s", e[sel].text.c_str());
  }
  line(buf);
  index_bar(e.size(), sel);
}

inline void screen_designs(const State &s) {
  const int n = hooks.designs.size();
  status_row(s, "DESIGN", std::to_string(sel + 1) + "/" + std::to_string(n));
  big(up(hooks.designs[sel]));
  if (sel == hooks.design) line("ACTIVE");
  index_bar(n, sel);
}

inline void screen_edit(const State &s) {
  if (edit == EDIT_EQ) {
    static const char *NAMES[3] = {"BASS", "MID", "HIGH"};
    const float val[3] = {s.bass, s.mid, s.treble};
    status_row(s, "EQ");
    big(std::string(NAMES[edit_part]) + " " + db_text(val[edit_part]));
    std::string rest;
    for (int k = 1; k <= 2; k++) {
      int b = (edit_part + k) % 3;
      rest += std::string(k == 2 ? "   " : "") + NAMES[b] + " " + db_text(val[b]);
    }
    line(rest);
    db_bar(std::max(-6.5f, std::min(6.5f, val[edit_part])));
    return;
  }
  status_row(s, "SETUP");
  int lit;
  if (edit == EDIT_DIM) {
    big(dim_text(s.dim_after));
    line("DIM AFTER");
    lit = dim_index(s.dim_after) * BANDS / (DIM_COUNT - 1);
  } else {
    int cur = edit_part == 0 ? s.bl_on : s.bl_standby;
    big(std::string(edit_part == 0 ? "ON " : "STANDBY ") + std::to_string(cur));
    line(edit_part == 0 ? "CLICK FOR STANDBY" : "CLICK TO KEEP");
    lit = cur * BANDS / 16;
  }
  text("<", 0, 25, 2);
  text(">", VW - 1, 25, 2, 2);
  segments(54, 8, lit);
}

inline void screen_info(const State &s) {
  status_row(s, "INFO");
  std::string value, label;
  char buf[32];
  switch (sel) {
    case 0:
      value = s.ip.empty() ? "-" : s.ip;
      label = "IP ADDRESS";
      break;
    case 1:
      if (std::isnan(s.rssi)) {
        value = "-";
      } else {
        snprintf(buf, sizeof(buf), "%d DBM", (int) s.rssi);
        value = buf;
      }
      label = std::string("WIFI SIGNAL - ") + (wifi_bars(s) >= 3 ? "GOOD" : wifi_bars(s) == 2 ? "FAIR" : "WEAK");
      break;
    case 2:
      value = s.ha ? "CONNECTED" : "OFFLINE";
      label = "HOME ASSISTANT";
      break;
    case 3:
      value = up(s.version);
      label = "FIRMWARE VERSION";
      break;
    default: {
      uint32_t t = esphome::millis() / 1000;
      if (t >= 86400) snprintf(buf, sizeof(buf), "%uD %uH", (unsigned) (t / 86400), (unsigned) (t / 3600 % 24));
      else snprintf(buf, sizeof(buf), "%uH %uM", (unsigned) (t / 3600), (unsigned) (t / 60 % 60));
      value = buf;
      label = "UPTIME";
    }
  }
  big(value);
  line(label);
  if (sel == 1 && !std::isnan(s.rssi)) segments(54, 8, std::max(0, std::min(BANDS, (int) ((s.rssi + 95) * BANDS / 50))));
  else index_bar(INFO_COUNT, sel);
}

inline void screen_update(const State &s) {
  status_row(s, "UPDATE", "", false);
  if (ota_result == 1) {
    big("DONE");
    line("RESTARTING");
    segments(54, 8, BANDS);
  } else if (ota_result == -1) {
    big("FAILED");
    line("OLD VERSION KEPT");
  } else {
    char buf[8];
    snprintf(buf, sizeof(buf), "%d %%", (int) ota_pct);
    big(buf);
    line("DO NOT SWITCH OFF");
    segments(54, 8, (int) (ota_pct * BANDS / 100));
  }
}

inline void screen_boot(const State &s) {
  status_row(s, "WIFI", "", false);
  if (s.wifi_setup) {
    big("SETUP");
    line("JOIN " + up(s.ap_ssid));
  } else {
    big("WIFI");
    line("CONNECTING");
  }
  chaser();
}

// ---------------- transfer to the panel ----------------
// Lit dots amber with a dark halo; unlit dots black, with a faint grid between them when grid is set.
// Each dot owns a 3 x 3 pixel cell starting at (1 + 3x, 1 + 3y): the dot in the top left 2 x 2 pixels, the
// gap (halo of a lit dot or grid line) in the right column and bottom row. The display keeps its buffer
// between frames (auto_clear_enabled: false), so only cells whose dot changed are written.
inline bool shown[VH][VW];
inline int shown_grid = -1;  // -1: draw everything

inline void paint_cell(esphome::display::Display &it, int x, int y, bool lit, bool grid) {
  using esphome::Color;
  static const Color black(0, 0, 0), halo(0x5a, 0x3a, 0x08), on(0xff, 0xb2, 0x1e), line(0x0c, 0x09, 0x04);
  const Color dot = lit ? on : black;
  const Color gap = lit ? halo : grid ? line : black;
  int X = 1 + x * 3, Y = 1 + y * 3;
  it.draw_pixel_at(X, Y, dot);
  it.draw_pixel_at(X + 1, Y, dot);
  it.draw_pixel_at(X, Y + 1, dot);
  it.draw_pixel_at(X + 1, Y + 1, dot);
  for (int i = 0; i < 3; i++) {
    it.draw_pixel_at(X + 2, Y + i, gap);
    it.draw_pixel_at(X + i, Y + 2, gap);
  }
}

inline void paint(esphome::display::Display &it, bool grid) {
  using esphome::Color;
  bool full = (int) grid != shown_grid;
  if (full) {
    it.fill(Color(0, 0, 0));
    const Color edge = grid ? Color(0x0c, 0x09, 0x04) : Color(0, 0, 0);
    for (int i = 0; i < 3 * VW + 1; i++) it.draw_pixel_at(i, 0, edge);
    for (int i = 0; i < 3 * VH + 1; i++) it.draw_pixel_at(0, i, edge);
    shown_grid = grid;
  }
  for (int y = 0; y < VH; y++)
    for (int x = 0; x < VW; x++)
      if (full || v[y][x] != shown[y][x]) {
        paint_cell(it, x, y, v[y][x], grid);
        shown[y][x] = v[y][x];
      }
}

// Main loop: copy the radio's state for the task and start a station the task asked for.
inline void sync() {
  Guard g(lock);
  if (play_request >= 0) {
    hooks.play(play_request);
    play_request = -1;
  }
  shared = read();
  if (shared.stations) shared_stations = *shared.stations;
  shared.stations = &shared_stations;
}

// Draw the current screen and send the changed dots to the panel. Called by the display lambda.
inline void render(esphome::display::Display &it) {
  Guard g(lock);
  uint32_t ms = esphome::millis();
  State s = shared;
  if (screen != HOME && ms - last_input > MENU_TIMEOUT_MS) screen = HOME;
  if (ota_result == -1 && ms - ota_error_t > 5000) ota = false;
  // Busy: the radio works on something by itself (OTA update, Wi-Fi connection or setup, a station
  // connecting). Idle: the home screen while nothing plays and the radio is not busy; only then it dims.
  bool busy = ota || !s.wifi || (!s.playing && ms < connect_until);
  bool idle = screen == HOME && !busy && !(s.playing && !s.paused);
  if (!idle) idle_t0 = ms;
  if (key_station >= 0 && ms - key_t0 >= PLAY_DELAY_MS) {
    play_request = key_station;
    key_station = -1;
  }
  bool active = s.playing && !s.paused && !s.muted && s.volume > 0.001f;
  update_levels(ms, active ? 0.45f + 0.55f * s.volume : 0.0f);

  clear();
  if (ota) screen_update(s);
  else if (!s.wifi) screen_boot(s);
  else switch (screen) {
      case HOME:
        if (ms < toast_until && s.playing && s.source != RADIO) screen_toast(s);
        else if (!show_playing(s)) screen_clock(s);
        else if (s.source == RADIO) screen_radio(s);
        else screen_stream(s);
        break;
      case MENU: screen_menu(s); break;
      case STATIONS: screen_stations(s); break;
      case SETUP: screen_setup(s); break;
      case EDIT: screen_edit(s); break;
      case INFO: screen_info(s); break;
      case DESIGNS: screen_designs(s); break;
    }
  // A volume change on a menu screen (encoder set to volume): the overlay below that screen's status row.
  if (!ota && s.wifi && screen != HOME && volume_shown()) {
    ink = false;
    rect(0, 9, VW, VH - 9);
    ink = true;
    volume_overlay(s);
  }
  paint(it, s.grid);

  // Editing the standby brightness shows it.
  bool standby = (screen == EDIT && edit == EDIT_BRIGHTNESS && edit_part == 1) || (idle && dimmed(s));
  set_backlight(standby ? s.bl_standby : s.bl_on);
}

// False while another UI is on screen; the task then leaves the display alone.
inline bool visible = false;

#ifdef ESP_PLATFORM
// The UI task: one display update every FRAME_MS on core 1, above the audio tasks (priority 2) and the
// main loop (1). The display has update_interval: never, so nothing else draws on it.
inline void task(void *display) {
  auto *d = static_cast<esphome::display::Display *>(display);
  TickType_t next = xTaskGetTickCount();
  for (;;) {
    {
      Guard g(lock);  // hide() returns only after a running update
      if (visible) d->update();
    }
    vTaskDelayUntil(&next, pdMS_TO_TICKS(FRAME_MS));
  }
}

/// Open the home screen; the first call starts the UI task.
inline void show(esphome::display::Display *d) {
  static bool started = false;
  Guard g(lock);
  screen = HOME;
  shown_grid = -1;  // another UI may have drawn on the display
  visible = true;
  if (!started) xTaskCreatePinnedToCore(task, "retro_ui", 8192, d, 3, nullptr, 1);
  started = true;
}
#endif

/// Another UI comes on screen.
inline void hide() {
  Guard g(lock);
  visible = false;
  key_station = -1;  // a station chosen just before must not start when this UI returns
}

}  // namespace retro
