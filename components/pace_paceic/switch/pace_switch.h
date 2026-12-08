#pragma once

#include "esphome/components/switch/switch.h"
#include "../pace_paceic.h"

namespace esphome {
namespace pace_paceic {

// On/off pack setting : state from the status information, writes a switch command
class PaceSwitch : public switch_::Switch {
 public:
  void init(PacePaceicComponent *parent, uint8_t address, uint8_t type) {
    this->parent_ = parent;
    this->address_ = address;
    this->type_ = type;
    parent->add_switch_listener(address, type, [this](bool on) { this->publish_state(on); });
  }

 protected:
  // The entity updates when the status is read back after the command
  void write_state(bool state) override { this->parent_->write_switch(this->address_, this->type_, state); }

  PacePaceicComponent *parent_{nullptr};
  uint8_t address_{0};
  uint8_t type_{0};
};

}  // namespace pace_paceic
}  // namespace esphome
