// Holds the radio's UIs, shows one of them and passes the core's events and the input on to it.
// A UI only displays the current state of the core, so it can be brought on screen at any time.
#pragma once
#include <string>
#include <vector>

#include "esphome/core/automation.h"
#include "esphome/core/defines.h"
#include "esphome/core/preferences.h"
#ifdef USE_UI_HOST_SELECT
#include "esphome/components/select/select.h"
#endif

namespace esphome::ui_host {

/// Same names as EVENTS in __init__.py; core.yaml describes them.
enum Event : uint8_t {
  SHOW, HIDE, WIFI_CONNECTED, TIME_CHANGED, STATIONS_LOADED, SOURCE_CHANGED, PLAY_STARTED, PAUSED, IDLE,
  VOLUME_CHANGED, TRACK_CHANGED, PROGRESS_CHANGED, COVER_CHANGED, SETTING_CHANGED, OTA_BEGIN, OTA_END, OTA_ERROR,
  WAKE, UP, DOWN, ENTER, BACK, NEXT, PREV, EVENT_COUNT
};

/// One UI: its name and what it does on each event. An event without an automation does nothing.
class Ui {
 public:
  explicit Ui(const char *name) : name(name) {}
  Trigger<> *get_trigger(Event event) { return &this->triggers_[event]; }
  Trigger<bool> *get_station_selected_trigger() { return &this->station_selected_; }
  Trigger<float> *get_ota_progress_trigger() { return &this->ota_progress_; }

  const char *const name;

 protected:
  Trigger<> triggers_[EVENT_COUNT];
  Trigger<bool> station_selected_;
  Trigger<float> ota_progress_;
};

class UiHost {
 public:
  void add_ui(Ui *ui) { this->uis_.push_back(ui); }
#ifdef USE_UI_HOST_SELECT
  void set_select(select::Select *select) { this->select_ = select; }
#endif

  /// Show the UI picked last. Events before this call are dropped.
  void start();
  /// Hide the shown UI and show another one.
  void show(size_t index);
  size_t count() const { return this->uis_.size(); }
  const char *name(size_t index) const { return this->uis_[index]->name; }
  /// Names of the UIs to choose from; empty with only one.
  std::vector<std::string> choices() const;
  /// Index of the UI on screen, -1 before start() and without UIs.
  int shown() const { return this->shown_; }

  // Passed on to the shown UI.
  void send(Event event);
  void station_selected(bool started);
  void ota_progress(float percent);

 protected:
  Ui *current_() { return this->shown_ < 0 ? nullptr : this->uis_[this->shown_]; }
  void publish_();

  std::vector<Ui *> uis_;
  int shown_{-1};  // -1 before start() and without UIs
  ESPPreferenceObject pref_;
#ifdef USE_UI_HOST_SELECT
  select::Select *select_{nullptr};
#endif
};

#ifdef USE_UI_HOST_SELECT
/// The entity that shows and picks the UI.
class UiSelect : public select::Select {
 public:
  explicit UiSelect(UiHost *host) : host_(host) {}

 protected:
  void control(size_t index) override { this->host_->show(index); }

  UiHost *host_;
};
#endif

}  // namespace esphome::ui_host
