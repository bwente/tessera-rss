#pragma once
#include "esphome/core/component.h"
#include "esphome/components/smart_display/plugin_api.h"

#include <string>

namespace esphome::rss_reader {

class StoryPopup;

// The plugin: an ESPHome component and a tessera::Plugin. It registers its tile types in setup().
class RssReader : public Component, public tessera::Plugin {
 public:
  void setup() override;
  float get_setup_priority() const override { return setup_priority::DATA; }
  void on_message(JsonObjectConst message) override;

  // A tap on a slideshow of a feed sensor: a popup with the story, and its summary asked of Home Assistant's script.
  void read_story(const char *entity, int index, const char *title, const std::string &meta);
  void popup_gone(StoryPopup *popup);

 private:
  StoryPopup *popup_ = nullptr;
  uint32_t asked_ = 0;
};

}  // namespace esphome::rss_reader
