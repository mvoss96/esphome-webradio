// Touch UI of the web radio for an 800 x 480 display. ui/touch.yaml fills `hooks`, calls start() and show(),
// sync() every 40 ms and the event functions; screens and touch handling live in touch_ui.cpp.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>
#include <lvgl.h>

namespace touch_ui {

// Side of the cover on the playing screen in pixels; covers are stored at the same size.
static constexpr int ART = 480;

enum Source { NONE, RADIO, AIRPLAY, SENDSPIN, UDP };
enum Setting { BASS, MID, TREBLE, DIM };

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
  float volume = 0;
  bool muted = false;
  bool time_valid = false;
  int hour = 0, minute = 0, day = 1, month = 1;
  int weekday = 0;  // 0 = Sunday
};

struct Hooks {
  std::function<State()> read;
  std::function<uint32_t()> millis;
  std::function<void(int)> play;  // station index
  std::function<void()> stop;
  std::function<void(bool)> pause;    // true pauses, false resumes
  std::function<void(float)> volume;  // 0 to 1; also unmutes
  std::function<float(Setting)> get;
  std::function<void(Setting, float)> set;
  std::function<std::vector<std::pair<std::string, std::string>>()> info;  // name and value of each line
  std::function<const lv_image_dsc_t *(int station)> logo;                 // RGB565, nullptr while missing
  std::function<const lv_image_dsc_t *()> cover;                           // RGB565, nullptr for none
  std::function<void()> touched;  // on every touch
  std::vector<std::string> designs;       // names of the UIs; empty with only one, then the settings have no entry for them
  int design = 0;                         // index of this UI
  std::function<void(int)> show_design;   // show the UI with this index
};
extern Hooks hooks;

struct Fonts {
  const lv_font_t *bold270, *bold200, *bold150;  // station names; without rare letters
  const lv_font_t *bold104, *bold56, *bold40, *bold30;
  const lv_font_t *medium34;
  const lv_font_t *number300;  // digits and : -
  const lv_font_t *icons40;    // Material Icons
};

/// Create the drawing area on parent (an 800 x 480 page). Later calls do nothing.
void start(lv_obj_t *parent, const Fonts &fonts);

/// Open the clock or the playing screen, or the startup screen before Wi-Fi connects.
void show();

/// Read the state and redraw what changed.
void sync();

// ---------------- events ----------------
void station_selected();  // a station was picked, here or from the web page or Home Assistant
void cover_changed();
void logos_changed();

// ---------------- update ----------------
// The main loop stalls during the upload, so these draw directly.
void ota_begin();
void ota_progress(float percent);
void ota_end();
void ota_error();

}  // namespace touch_ui
