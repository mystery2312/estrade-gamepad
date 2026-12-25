// SPDX-License-Identifier: MIT
// The part of the ViGEmBus control interface that this driver answers, so that programs written
// for ViGEmBus (Sunshine among them) work unchanged. Layouts and numbers come from
// ViGEmClient's km/BusShared.h (MIT, Nefarius Software Solutions e.U.); tests/logic.cpp checks them.
#pragma once
#include <cstdint>

namespace estrade {

constexpr std::uint32_t control_code(std::uint32_t function, std::uint32_t access) {
  return (0x2Au << 16) | (access << 14) | (function << 2);  // FILE_DEVICE_BUS_EXTENDER, METHOD_BUFFERED
}
constexpr std::uint32_t k_read = 1, k_write = 2;
constexpr std::uint32_t k_plugin = control_code(0x801, k_write);
constexpr std::uint32_t k_unplug = control_code(0x802, k_write);
constexpr std::uint32_t k_check_version = control_code(0x803, k_write);
constexpr std::uint32_t k_wait_ready = control_code(0x804, k_write);
constexpr std::uint32_t k_request_notification = control_code(0xA01, k_read | k_write);
constexpr std::uint32_t k_submit_report = control_code(0xA02, k_write);

constexpr std::uint32_t k_version = 1;
constexpr std::uint32_t k_type_xbox360 = 0;

struct serial_request { std::uint32_t size, serial; };  // unplug, wait ready
struct version_request { std::uint32_t size, version; };
struct plugin_request { std::uint32_t size, serial, type; std::uint16_t vendor, product; };
struct xusb_report {
  std::uint16_t buttons;
  std::uint8_t left_trigger, right_trigger;
  std::int16_t left_x, left_y, right_x, right_y;
};
struct submit_request { std::uint32_t size, serial; xusb_report report; };
struct notification { std::uint32_t size, serial; std::uint8_t large_motor, small_motor, led; };

static_assert(sizeof(serial_request) == 8 && sizeof(version_request) == 8);
static_assert(sizeof(plugin_request) == 16);
static_assert(sizeof(submit_request) == 20);
static_assert(sizeof(notification) == 12);

}  // namespace estrade
