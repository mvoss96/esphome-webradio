#include "ui_host.h"

#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome::ui_host {

static const char *const TAG = "ui_host";

void UiHost::start() {
  if (this->uis_.empty())
    return;
  // The hash of the name is stored, so another order in the configuration does not change the choice.
  this->pref_ = global_preferences->make_preference<uint32_t>(fnv1_hash("ui_host"));
  uint32_t stored = 0;
  this->pref_.load(&stored);
  this->shown_ = 0;
  for (size_t i = 0; i < this->uis_.size(); i++) {
    if (fnv1_hash(this->uis_[i]->name) == stored)
      this->shown_ = i;
  }
  this->publish_();
  this->send(SHOW);
}

void UiHost::show(size_t index) {
  if (this->shown_ < 0 || index >= this->uis_.size() || (int) index == this->shown_)
    return;
  this->send(HIDE);
  this->shown_ = index;
  const uint32_t hash = fnv1_hash(this->current_()->name);
  this->pref_.save(&hash);
  this->publish_();
  this->send(SHOW);
}

std::vector<std::string> UiHost::choices() const {
  std::vector<std::string> names;
  if (this->uis_.size() > 1) {
    for (const Ui *ui : this->uis_) names.emplace_back(ui->name);
  }
  return names;
}

void UiHost::publish_() {
  ESP_LOGD(TAG, "Showing %s", this->current_()->name);
#ifdef USE_UI_HOST_SELECT
  if (this->select_ != nullptr)
    this->select_->publish_state((size_t) this->shown_);
#endif
}

void UiHost::send(Event event) {
  if (Ui *ui = this->current_())
    ui->get_trigger(event)->trigger();
}

void UiHost::station_selected(bool started) {
  if (Ui *ui = this->current_())
    ui->get_station_selected_trigger()->trigger(started);
}

void UiHost::ota_progress(float percent) {
  if (Ui *ui = this->current_())
    ui->get_ota_progress_trigger()->trigger(percent);
}

}  // namespace esphome::ui_host
