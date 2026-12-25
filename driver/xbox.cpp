// SPDX-License-Identifier: MIT
// The HID report descriptor below comes from libvirtualgamepad, Copyright (c) 2026 Chase Payne (MIT).
#include "xbox.h"

namespace estrade {

// The shape of a real Xbox Series controller. Windows' own xinputhid.sys reads the pad through
// these usages, which is what turns it into an XInput controller for games.
const std::uint8_t k_descriptor[] = {
  0x05, 0x01,              // Usage Page (Generic Desktop)
  0x09, 0x05,              // Usage (Game Pad)
  0xA1, 0x01,              // Collection (Application)
  0x85, 0x01,              //   Report ID (1)
  0x09, 0x01,              //   Usage (Pointer)
  0xA1, 0x00,              //   Collection (Physical)
  0x09, 0x30,              //     Usage (X)
  0x09, 0x31,              //     Usage (Y)
  0x15, 0x00,              //     Logical Minimum (0)
  0x27, 0xFF, 0xFF, 0x00, 0x00,  // Logical Maximum (65535)
  0x95, 0x02,              //     Report Count (2)
  0x75, 0x10,              //     Report Size (16)
  0x81, 0x02,              //     Input (Data, Variable, Absolute)
  0xC0,                    //   End Collection
  0x09, 0x01,              //   Usage (Pointer)
  0xA1, 0x00,              //   Collection (Physical)
  0x09, 0x32,              //     Usage (Z)
  0x09, 0x35,              //     Usage (Rz)
  0x15, 0x00,              //     Logical Minimum (0)
  0x27, 0xFF, 0xFF, 0x00, 0x00,  // Logical Maximum (65535)
  0x95, 0x02,              //     Report Count (2)
  0x75, 0x10,              //     Report Size (16)
  0x81, 0x02,              //     Input (Data, Variable, Absolute)
  0xC0,                    //   End Collection
  0x05, 0x02,              //   Usage Page (Simulation Controls)
  0x09, 0xC5,              //   Usage (Brake)
  0x15, 0x00,              //   Logical Minimum (0)
  0x26, 0xFF, 0x03,        //   Logical Maximum (1023)
  0x95, 0x01,              //   Report Count (1)
  0x75, 0x0A,              //   Report Size (10)
  0x81, 0x02,              //   Input (Data, Variable, Absolute)
  0x15, 0x00,              //   Logical Minimum (0)
  0x25, 0x00,              //   Logical Maximum (0)
  0x75, 0x06,              //   Report Size (6)
  0x95, 0x01,              //   Report Count (1)
  0x81, 0x03,              //   Input (Constant, Variable, Absolute)
  0x05, 0x02,              //   Usage Page (Simulation Controls)
  0x09, 0xC4,              //   Usage (Accelerator)
  0x15, 0x00,              //   Logical Minimum (0)
  0x26, 0xFF, 0x03,        //   Logical Maximum (1023)
  0x95, 0x01,              //   Report Count (1)
  0x75, 0x0A,              //   Report Size (10)
  0x81, 0x02,              //   Input (Data, Variable, Absolute)
  0x15, 0x00,              //   Logical Minimum (0)
  0x25, 0x00,              //   Logical Maximum (0)
  0x75, 0x06,              //   Report Size (6)
  0x95, 0x01,              //   Report Count (1)
  0x81, 0x03,              //   Input (Constant, Variable, Absolute)
  0x05, 0x01,              //   Usage Page (Generic Desktop)
  0x09, 0x39,              //   Usage (Hat switch)
  0x15, 0x01,              //   Logical Minimum (1)
  0x25, 0x08,              //   Logical Maximum (8)
  0x35, 0x00,              //   Physical Minimum (0)
  0x46, 0x3B, 0x01,        //   Physical Maximum (315)
  0x66, 0x14, 0x00,        //   Unit (English Rotation: Degrees)
  0x75, 0x04,              //   Report Size (4)
  0x95, 0x01,              //   Report Count (1)
  0x81, 0x42,              //   Input (Data, Variable, Absolute, Null state)
  0x75, 0x04,              //   Report Size (4)
  0x95, 0x01,              //   Report Count (1)
  0x15, 0x00,              //   Logical Minimum (0)
  0x25, 0x00,              //   Logical Maximum (0)
  0x35, 0x00,              //   Physical Minimum (0)
  0x45, 0x00,              //   Physical Maximum (0)
  0x65, 0x00,              //   Unit (None)
  0x81, 0x03,              //   Input (Constant, Variable, Absolute)
  0x05, 0x09,              //   Usage Page (Button)
  0x19, 0x01,              //   Usage Minimum (1)
  0x29, 0x0F,              //   Usage Maximum (15)
  0x15, 0x00,              //   Logical Minimum (0)
  0x25, 0x01,              //   Logical Maximum (1)
  0x75, 0x01,              //   Report Size (1)
  0x95, 0x0F,              //   Report Count (15)
  0x81, 0x02,              //   Input (Data, Variable, Absolute)
  0x15, 0x00,              //   Logical Minimum (0)
  0x25, 0x00,              //   Logical Maximum (0)
  0x75, 0x01,              //   Report Size (1)
  0x95, 0x01,              //   Report Count (1)
  0x81, 0x03,              //   Input (Constant, Variable, Absolute)
  0x05, 0x0C,              //   Usage Page (Consumer)
  0x0A, 0xB2, 0x00,        //   Usage (Record)
  0x15, 0x00,              //   Logical Minimum (0)
  0x25, 0x01,              //   Logical Maximum (1)
  0x95, 0x01,              //   Report Count (1)
  0x75, 0x01,              //   Report Size (1)
  0x81, 0x02,              //   Input (Data, Variable, Absolute)
  0x15, 0x00,              //   Logical Minimum (0)
  0x25, 0x00,              //   Logical Maximum (0)
  0x75, 0x07,              //   Report Size (7)
  0x95, 0x01,              //   Report Count (1)
  0x81, 0x03,              //   Input (Constant, Variable, Absolute)

  // Rumble. Real hardware describes this with Physical Interface Device
  // usages, and four one-byte magnitudes: both trigger motors and both body
  // motors, gated by an actuator-enable mask.
  0x05, 0x0F,              //   Usage Page (Physical Interface Device)
  0x09, 0x21,              //   Usage (Set Effect Report)
  0x85, 0x03,              //   Report ID (3)
  0xA1, 0x02,              //   Collection (Logical)
  0x09, 0x97,              //     Usage (DC Enable Actuators)
  0x15, 0x00,              //     Logical Minimum (0)
  0x25, 0x01,              //     Logical Maximum (1)
  0x75, 0x04,              //     Report Size (4)
  0x95, 0x01,              //     Report Count (1)
  0x91, 0x02,              //     Output (Data, Variable, Absolute)
  0x15, 0x00,              //     Logical Minimum (0)
  0x25, 0x00,              //     Logical Maximum (0)
  0x75, 0x04,              //     Report Size (4)
  0x95, 0x01,              //     Report Count (1)
  0x91, 0x03,              //     Output (Constant, Variable, Absolute)
  0x09, 0x70,              //     Usage (Magnitude)
  0x15, 0x00,              //     Logical Minimum (0)
  0x25, 0x64,              //     Logical Maximum (100)
  0x75, 0x08,              //     Report Size (8)
  0x95, 0x04,              //     Report Count (4)
  0x91, 0x02,              //     Output (Data, Variable, Absolute)
  0x09, 0x50,              //     Usage (Duration)
  0x66, 0x01, 0x10,        //     Unit (SI Linear: Seconds)
  0x55, 0x0E,              //     Unit Exponent (-2)
  0x15, 0x00,              //     Logical Minimum (0)
  0x26, 0xFF, 0x00,        //     Logical Maximum (255)
  0x75, 0x08,              //     Report Size (8)
  0x95, 0x01,              //     Report Count (1)
  0x91, 0x02,              //     Output (Data, Variable, Absolute)
  0x09, 0xA7,              //     Usage (Start Delay)
  0x15, 0x00,              //     Logical Minimum (0)
  0x26, 0xFF, 0x00,        //     Logical Maximum (255)
  0x75, 0x08,              //     Report Size (8)
  0x95, 0x01,              //     Report Count (1)
  0x91, 0x02,              //     Output (Data, Variable, Absolute)
  0x65, 0x00,              //     Unit (None)
  0x55, 0x00,              //     Unit Exponent (0)
  0x09, 0x7C,              //     Usage (Loop Count)
  0x15, 0x00,              //     Logical Minimum (0)
  0x26, 0xFF, 0x00,        //     Logical Maximum (255)
  0x75, 0x08,              //     Report Size (8)
  0x95, 0x01,              //     Report Count (1)
  0x91, 0x02,              //     Output (Data, Variable, Absolute)
  0xC0,                    //   End Collection
  0xC0,                    // End Collection
};

const std::size_t k_descriptor_size = sizeof(k_descriptor);

namespace {

// Clockwise from up, 1 to 8; 0 is the centre.
std::uint8_t hat(std::uint16_t b) {
  const bool up = b & 0x0001, down = b & 0x0002, left = b & 0x0004, right = b & 0x0008;
  if ((up && down) || (left && right)) return 0;
  if (up) return right ? 2 : left ? 8 : 1;
  if (down) return right ? 4 : left ? 6 : 5;
  return right ? 3 : left ? 7 : 0;
}

std::uint8_t from_percent(std::uint8_t v) {
  return static_cast<std::uint8_t>((v > 100 ? 100u : v) * 255u / 100u);
}

}  // namespace

input_report encode(const xusb_report &in) {
  // XInput bit -> HID button bit. The gaps (3, 6, 9, 10) exist on the real controller.
  static constexpr struct { std::uint16_t from, to; } map[] = {
    {0x1000, 1u << 0}, {0x2000, 1u << 1}, {0x4000, 1u << 3}, {0x8000, 1u << 4},     // A B X Y
    {0x0100, 1u << 6}, {0x0200, 1u << 7}, {0x0020, 1u << 10}, {0x0010, 1u << 11},  // LB RB Back Start
    {0x0400, 1u << 12}, {0x0040, 1u << 13}, {0x0080, 1u << 14},                     // Guide LS RS
  };
  input_report r {};
  r.id = k_input_id;
  r.left_x = static_cast<std::uint16_t>(in.left_x + 32768);
  r.left_y = static_cast<std::uint16_t>(32767 - in.left_y);  // down is positive on this controller
  r.right_x = static_cast<std::uint16_t>(in.right_x + 32768);
  r.right_y = static_cast<std::uint16_t>(32767 - in.right_y);
  r.left_trigger = static_cast<std::uint16_t>(in.left_trigger * 1023u / 255u);
  r.right_trigger = static_cast<std::uint16_t>(in.right_trigger * 1023u / 255u);
  r.hat = hat(in.buttons);
  for (const auto &m : map) if (in.buttons & m.from) r.buttons = static_cast<std::uint16_t>(r.buttons | m.to);
  return r;
}

bool decode(const std::uint8_t *data, std::size_t size, rumble *out) {
  if (!data || !out || size < sizeof(output_report) || data[0] != k_output_id) return false;
  // 1: enable mask, 4: large (left) motor, 5: small (right) motor. A motor left out of the mask is silent.
  out->heavy = data[1] & 0x08 ? from_percent(data[4]) : std::uint8_t {0};
  out->light = data[1] & 0x04 ? from_percent(data[5]) : std::uint8_t {0};
  return true;
}

}  // namespace estrade
