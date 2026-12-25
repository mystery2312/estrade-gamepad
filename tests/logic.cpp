// SPDX-License-Identifier: MIT
// Everything that needs no Windows: translation of the reports. g++ -std=c++20 -I driver tests/logic.cpp driver/xbox.cpp driver/report_pump.cpp
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "report_pump.h"
#include "xbox.h"
using namespace estrade;
static int bad = 0;
static void check(bool ok, const char *what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad += !ok; }

int main() {
  // CTL_CODE values, as ViGEmClient computes them
  check(k_plugin == 0x2AA004 && k_unplug == 0x2AA008 && k_check_version == 0x2AA00C && k_wait_ready == 0x2AA010, "control codes");
  check(k_request_notification == 0x2AE804 && k_submit_report == 0x2AA808, "control codes, reports");

  input_report r = encode({});
  check(r.id == 1 && r.left_x == 32768 && r.left_y == 32767 && !r.hat && !r.buttons && !r.left_trigger, "at rest");
  r = encode({0, 255, 128, 32767, 32767, -32768, -32768});
  check(r.left_x == 65535 && r.left_y == 0 && r.right_x == 0 && r.right_y == 65535, "sticks to their ends");
  check(r.left_trigger == 1023 && r.right_trigger == 513, "triggers");
  const int hats[9][2] = {{1, 1}, {9, 2}, {8, 3}, {10, 4}, {2, 5}, {6, 6}, {4, 7}, {5, 8}, {3, 0}};
  bool ok = true;
  for (auto &h : hats) ok &= encode({static_cast<std::uint16_t>(h[0]), 0, 0, 0, 0, 0, 0}).hat == h[1];
  check(ok, "directions");
  std::uint16_t seen = 0; ok = true;
  for (int bit : {4, 5, 6, 7, 8, 9, 10, 12, 13, 14, 15}) {
    const auto b = encode({static_cast<std::uint16_t>(1u << bit), 0, 0, 0, 0, 0, 0}).buttons;
    ok &= b && !(b & (b - 1)) && !(seen & b); seen |= b;
  }
  check(ok && seen == 0x7CDB, "each button has its own place");

  rumble m {};
  const std::uint8_t both[9] = {3, 0x0F, 0, 0, 100, 50, 255, 0, 0}, left[9] = {3, 0x08, 0, 0, 200, 50, 0, 0, 0}, other[9] = {4};
  check(decode(both, 9, &m) && m.large == 255 && m.small == 127, "rumble");
  check(decode(left, 9, &m) && m.large == 255 && m.small == 0, "motor left out, value out of range");
  check(!decode(other, 9, &m) && !decode(both, 8, &m) && !decode(nullptr, 9, &m), "foreign or short report refused");

  // Declared report sizes against the structures: walk the descriptor
  std::size_t in = 0, out = 0, size = 0, count = 0;
  for (std::size_t i = 0; i < k_descriptor_size;) {
    const std::uint8_t head = k_descriptor[i], n = (head & 3) == 3 ? 4 : head & 3; std::size_t v = 0;
    for (int k = 0; k < n; ++k) v |= static_cast<std::size_t>(k_descriptor[i + 1 + k]) << (8 * k);
    switch (head & 0xFC) { case 0x74: size = v; break; case 0x94: count = v; break; case 0x80: in += size * count; break; case 0x90: out += size * count; break; }
    i += 1 + n;
  }
  check(in == (sizeof(input_report) - 1) * 8 && out == (sizeof(output_report) - 1) * 8, "descriptor matches the structures");

  report_pump p; p.reset();
  auto send = [&](std::uint16_t b, std::int16_t x) { xusb_report x1 {b, 0, 0, x, 0, 0, 0}; auto e = encode(x1); p.enqueue(&e, sizeof(e), 1, p.classify(b, 0, 0)); };
  send(0, 1); send(0x1000, 2); send(0, 3); send(0, 4); send(0, 5);
  check(!p.take(), "nothing leaves before Windows asks");
  int presses = 0, last = 0;
  for (;;) { p.set_ready(); auto *b = p.take(); if (!b) break; input_report e; std::memcpy(&e, b->data, sizeof(e)); presses += e.buttons == 1; last = e.left_x - 32768; }
  check(presses == 1 && last == 5, "a short press is never lost, the last position arrives");
  std::printf("%d failed\n", bad);
  return bad;
}
