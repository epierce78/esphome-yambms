#pragma once

#include "esphome/components/number/number.h"
#include "../pace_paceic.h"

namespace esphome {
namespace pace_paceic {

// One pack setting : shows the value read from the pack, writes it on change
class PaceNumber : public number::Number {
 public:
  void init(PacePaceicComponent *parent, uint8_t address, uint8_t index) {
    this->parent_ = parent;
    this->address_ = address;
    this->index_ = index;
    parent->add_setting_listener(address, index, [this](float value) { this->publish_state(value); });
  }

 protected:
  // The entity updates when the pack is read back after the write
  void control(float value) override { this->parent_->write_setting(this->address_, this->index_, value); }

  PacePaceicComponent *parent_{nullptr};
  uint8_t address_{0};
  uint8_t index_{0};
};

}  // namespace pace_paceic
}  // namespace esphome
