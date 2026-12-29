// Round colour UI of the web radio for a 240 x 240 display. ui/round.yaml fills `hooks`, calls start(), show(),
// sync() every 50 ms and the input functions; screens and navigation live in round_ui.cpp.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include <lvgl.h>

namespace round_ui {

// Side of the picture on the playing screen (station logo) in pixels; covers are stored at the same size.
static constexpr int ART = 80;

enum Source { NONE, RADIO, AIRPLAY, SENDSPIN, UDP };

/// The radio's state as the screens show it.
struct State {
  bool wifi = false;
  bool wifi_setup = false;  // the setup access point is open
  std::string ap_ssid;
  bool playing = false;  // playing or paused
  bool paused = false;
  Source source = NONE;
  int station = 0;
  const std::vector<std::string> *stations = nullptr;
  std::string title, artist;
  bool live = true;  // no end known: a station or a live stream
  float pos_s = 0, len_s = 0;
  float volume = 0;
  bool muted = false;
  bool time_valid = false;
  int hour = 0, minute = 0, day = 1, month = 1;
  int weekday = 0;  // 0 = Sunday
};

struct Hooks {
  std::function<State()> read;
  std::function<uint32_t()> millis;
  std::function<void(int)> play;         // station index
  std::function<void(int)> volume_step;  // +1 or -1
  std::function<void()> stop;
  std::function<std::string(const std::string &)> initials;  // of a station name, shown without a logo
  std::function<const lv_image_dsc_t *(int station, int size)> logo;  // RGB565, nullptr while missing
  std::function<const lv_image_dsc_t *()> cover;                      // RGB565, nullptr for none
  std::vector<std::string> designs;       // names of the UIs; empty with only one, then the list has no entry for them
  int design = 0;                         // index of this UI
  std::function<void(int)> show_design;   // show the UI with this index
};
extern Hooks hooks;

struct Fonts {
  const lv_font_t *bold20, *bold16, *bold13, *text14, *number44;
  const lv_font_t *icon24, *icon16;  // U+EB01, a palette, and U+EA5E, a check mark
};

/// Create the widgets on parent (a 240 x 240 page). Later calls do nothing.
void start(lv_obj_t *parent, const Fonts &fonts);

/// Open the clock or the playing screen, or the startup screen before Wi-Fi connects.
void show();

/// Read the state and update what changed.
void sync();

// ---------------- events ----------------
void station_selected();  // a station was picked, here or from the web page or Home Assistant
void volume_changed();
void cover_changed();
void logos_changed();

// ---------------- input ----------------
void turn(int dir);
void click();
void hold();

// ---------------- update ----------------
// The main loop stalls during the upload, so these draw directly.
void ota_begin();
void ota_progress(float percent);
void ota_end();
void ota_error();

}  // namespace round_ui
