// SPDX-License-Identifier: MIT
// Translation between ViGEm's Xbox 360 state and the HID reports of an Xbox Series controller.
// No Windows call in here, so it can be tested anywhere (tests/logic.cpp).
#pragma once
#include <cstddef>
#include <cstdint>

#include "protocol.h"

namespace estrade {

constexpr std::uint16_t k_vendor = 0x045E, k_product = 0x0B12, k_revision = 0x0509;
constexpr std::uint8_t k_input_id = 1, k_output_id = 3;

#pragma pack(push, 1)
struct input_report {
  std::uint8_t id;
  std::uint16_t left_x, left_y, right_x, right_y, left_trigger, right_trigger;
  std::uint8_t hat;
  std::uint16_t buttons;
  std::uint8_t share;
};
struct output_report {
  std::uint8_t id, mask, left_trigger, right_trigger, left_motor, right_motor, duration, delay, loops;
};
#pragma pack(pop)
static_assert(sizeof(input_report) == 17 && sizeof(output_report) == 9);

struct rumble { std::uint8_t large, small; };

extern const std::uint8_t k_descriptor[];
extern const std::size_t k_descriptor_size;

input_report encode(const xusb_report &in);
/** False when the report is not a rumble order. */
bool decode(const std::uint8_t *data, std::size_t size, rumble *out);

}  // namespace estrade
