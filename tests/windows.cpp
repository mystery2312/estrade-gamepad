// SPDX-License-Identifier: MIT
// End-to-end check on a real Windows: the untouched ViGEmClient library on one side, XInput (what games read) on the other.
#include <windows.h>
#include <Xinput.h>
#include <ViGEm/Client.h>
#include <mmsystem.h>
#include <cfgmgr32.h>
#include <hidsdi.h>
#include "xbox.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <thread>
#include <vector>

static int bad = 0;
static void check(bool ok, const char *what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); std::fflush(stdout); bad += !ok; }
static bool wait(int ms, const std::function<bool()> &done) {
  for (const auto end = GetTickCount64() + ms; ;) { if (done()) return true; if (GetTickCount64() > end) return false; Sleep(2); }
}
static bool plugged(DWORD i) { XINPUT_STATE s {}; return XInputGetState(i, &s) == ERROR_SUCCESS; }
static int count() { int n = 0; for (DWORD i = 0; i < 4; ++i) n += plugged(i); return n; }
static bool shows(DWORD i, WORD buttons) { XINPUT_STATE s {}; return XInputGetState(i, &s) == ERROR_SUCCESS && s.Gamepad.wButtons == buttons; }
static bool close(int a, int b, int by) { return std::abs(a - b) <= by; }

static std::atomic<int> large {-1}, small_ {-1};
static VOID CALLBACK on_rumble(PVIGEM_CLIENT, PVIGEM_TARGET, UCHAR l, UCHAR s, UCHAR, LPVOID) { large = l; small_ = s; }

// Windows Server ships without xinputhid.sys, so XInput sees no controller there: read the HID device itself.
static std::vector<std::wstring> pads() {
  GUID hid; HidD_GetHidGuid(&hid);
  ULONG n = 0; std::vector<std::wstring> out;
  if (CM_Get_Device_Interface_List_SizeW(&n, &hid, nullptr, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || n < 2) return out;
  std::vector<wchar_t> all(n);
  if (CM_Get_Device_Interface_ListW(&hid, nullptr, all.data(), n, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS) return out;
  for (const wchar_t *p = all.data(); *p; p += wcslen(p) + 1) {
    std::wstring s = p; for (auto &c : s) c = towlower(c);
    if (s.find(L"vid_045e&pid_0b12") != std::wstring::npos) out.push_back(p);
  }
  return out;
}
static bool xbox_driver() {
  wchar_t f[MAX_PATH]; GetSystemDirectoryW(f, MAX_PATH); wcscat_s(f, L"\\DriverStore\\FileRepository\\xinputhid.inf_*");
  WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW(f, &d); if (h == INVALID_HANDLE_VALUE) return false; FindClose(h); return true;
}
// From the program's order to the moment the other side sees it
static double delays(PVIGEM_CLIENT client, PVIGEM_TARGET a, const char *what, const std::function<bool(const XUSB_REPORT &)> &seen, DWORD pause, int *lost) {
  LARGE_INTEGER f, t0, t1, t2; QueryPerformanceFrequency(&f);
  double order = 0, sum = 0, worst = 0; const int n = 150;
  for (int i = 0; i < n; ++i) {
    XUSB_REPORT r; XUSB_REPORT_INIT(&r); r.wButtons = i & 1 ? XUSB_GAMEPAD_X : XUSB_GAMEPAD_Y;
    QueryPerformanceCounter(&t0); vigem_target_x360_update(client, a, r); QueryPerformanceCounter(&t1);
    const ULONGLONG end = GetTickCount64() + 300;
    while (!seen(r)) { if (GetTickCount64() > end) { ++*lost; break; } if (pause) Sleep(pause); }
    QueryPerformanceCounter(&t2);
    order += 1000.0 * (t1.QuadPart - t0.QuadPart) / f.QuadPart;
    const double ms = 1000.0 * (t2.QuadPart - t0.QuadPart) / f.QuadPart; sum += ms; if (ms > worst) worst = ms;
    Sleep(8);  // a hand is not that fast, and a report in flight must not hide the next
  }
  std::printf("     %s: order %.2f ms, seen after %.2f ms on average, %.2f at worst, %d lost\n", what, order / n, sum / n, worst, *lost);
  return sum / n;
}
static double hid_delays(PVIGEM_CLIENT client, PVIGEM_TARGET a) {
  double best = 999;
  for (const auto &path : pads()) {  // the one that moves is ours
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (f == INVALID_HANDLE_VALUE) { std::printf("     HID: not opened, %lu\n", GetLastError()); continue; }
    HidD_SetNumInputBuffers(f, 8);
    OVERLAPPED o {}; o.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr); int lost = 0;
    BYTE got[64]; bool pending = false;
    const double d = delays(client, a, "HID", [&](const XUSB_REPORT &r) {
      estrade::xusb_report x; std::memcpy(&x, &r, sizeof(x)); const auto want = estrade::encode(x); DWORD n = 0;
      if (!pending) { if (!ReadFile(f, got, sizeof(want), nullptr, &o) && GetLastError() != ERROR_IO_PENDING) return false; pending = true; }
      if (WaitForSingleObject(o.hEvent, 50) != WAIT_OBJECT_0) return false;
      pending = false;
      return GetOverlappedResult(f, &o, &n, FALSE) && !std::memcmp(got, &want, sizeof(want));
    }, 0, &lost);
    CancelIo(f); DWORD n; if (pending) GetOverlappedResult(f, &o, &n, TRUE); CloseHandle(o.hEvent); CloseHandle(f);
    if (d < best) best = d;
  }
  return best;
}
// How often XInput gives something new while a stick moves every 4 ms, for 2 seconds
static bool moves(PVIGEM_CLIENT client, PVIGEM_TARGET a, DWORD i) {
  std::atomic<bool> stop {false}; int sent = 0;
  std::thread hand([&] { for (int k = 0; !stop; ++k, ++sent) { XUSB_REPORT r; XUSB_REPORT_INIT(&r); r.sThumbLX = static_cast<SHORT>((k % 60) * 500 + 500); vigem_target_x360_update(client, a, r); Sleep(4); } });
  XINPUT_STATE s {}; SHORT last = 0; int fresh = 0;
  for (const auto end = GetTickCount64() + 2000; GetTickCount64() < end;) if (XInputGetState(i, &s) == ERROR_SUCCESS && s.Gamepad.sThumbLX != last) { last = s.Gamepad.sThumbLX; ++fresh; }
  stop = true; hand.join();
  std::printf("     stick: %d positions sent, %d seen in 2 s\n", sent, fresh);
  return fresh > sent * 9 / 10;
}
static int speed(PVIGEM_CLIENT client) {
  PVIGEM_TARGET a = vigem_target_x360_alloc(); const VIGEM_ERROR e = vigem_target_add(client, a);
  if (!VIGEM_SUCCESS(e) || !wait(20000, [] { return count() == 1; })) { std::printf("no controller, %x\n", e); return 1; }
  DWORD i = 0; while (!plugged(i)) ++i;
  Sleep(1000); int lost = 0;
  timeBeginPeriod(1);
  delays(client, a, "button", [&](const XUSB_REPORT &x) { return shows(i, x.wButtons); }, 0, &lost);
  moves(client, a, i);
  DWORD session = 0; ProcessIdToSessionId(GetCurrentProcessId(), &session); std::printf("     session %lu, window in front %p\n", session, static_cast<void *>(GetForegroundWindow()));
  std::fflush(stdout); TerminateProcess(GetCurrentProcess(), 0); return 0;
}
static int as_hid(PVIGEM_CLIENT client, PVIGEM_TARGET a, PVIGEM_TARGET b) {
  std::printf("     no Xbox driver on this Windows, reading HID reports\n");
  if (!wait(20000, [] { return pads().size() == 1; })) { check(false, "Windows lists it"); return bad; }
  check(true, "Windows lists it");
  HANDLE f = INVALID_HANDLE_VALUE;
  wait(5000, [&] { f = CreateFileW(pads()[0].c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr); return f != INVALID_HANDLE_VALUE; });
  check(f != INVALID_HANDLE_VALUE, "it opens"); if (f == INVALID_HANDLE_VALUE) return bad;
  HIDD_ATTRIBUTES at {sizeof(at)}; HidD_GetAttributes(f, &at);
  check(at.VendorID == 0x045E && at.ProductID == 0x0B12, "Xbox identity");
  OVERLAPPED o {}, w {}; o.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr); w.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  auto arrives = [&](const XUSB_REPORT &r) {
    estrade::xusb_report x; static_assert(sizeof(x) == sizeof(r)); std::memcpy(&x, &r, sizeof(x));
    const auto want = estrade::encode(x);
    for (const auto end = GetTickCount64() + 1000; GetTickCount64() < end;) {
      BYTE got[64] {}; DWORD n = 0;
      if (!ReadFile(f, got, sizeof(want), nullptr, &o) && GetLastError() != ERROR_IO_PENDING) return false;
      if (WaitForSingleObject(o.hEvent, 1000) != WAIT_OBJECT_0) { CancelIo(f); GetOverlappedResult(f, &o, &n, TRUE); return false; }
      if (GetOverlappedResult(f, &o, &n, FALSE) && n == sizeof(want) && !std::memcmp(got, &want, n)) return true;
    }
    return false;
  };
  XUSB_REPORT r; bool ok = true;
  for (int bit : {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 13, 14, 15}) { XUSB_REPORT_INIT(&r); r.wButtons = static_cast<USHORT>(1u << bit); vigem_target_x360_update(client, a, r); ok &= arrives(r); }
  check(ok, "every button");
  XUSB_REPORT_INIT(&r); r.sThumbLX = 32767; r.sThumbLY = -32768; r.sThumbRX = -1234; r.sThumbRY = 20000; r.bLeftTrigger = 255; r.bRightTrigger = 100;
  vigem_target_x360_update(client, a, r); check(arrives(r), "sticks and triggers");
  check(VIGEM_SUCCESS(vigem_target_x360_register_notification(client, a, on_rumble, nullptr)), "rumble subscribed");
  estrade::output_report v {estrade::k_output_id, 0x0F, 0, 0, 100, 50, 255, 0, 0}; DWORD n = 0;
  const bool sent = WriteFile(f, &v, sizeof(v), nullptr, &w) || GetLastError() == ERROR_IO_PENDING;
  check(sent && GetOverlappedResult(f, &w, &n, TRUE) && wait(3000, [] { return large == 255 && close(small_, 128, 3); }), "both motors");
  check(hid_delays(client, a) < 5, "under 5 ms");
  {  // twenty reports at once, faster than anyone reads: all there, in order
    HidD_SetNumInputBuffers(f, 128); HidD_FlushQueue(f); bool all = true;
    for (int k = 1; k <= 20; ++k) { XUSB_REPORT_INIT(&r); r.wButtons = k & 1 ? XUSB_GAMEPAD_A : 0; r.sThumbLX = static_cast<SHORT>(k * 1000); vigem_target_x360_update(client, a, r); }
    for (int k = 1; k <= 20 && all; ++k) {
      estrade::xusb_report x {}; x.buttons = k & 1 ? XUSB_GAMEPAD_A : 0; x.left_x = static_cast<std::int16_t>(k * 1000);
      const auto want = estrade::encode(x); BYTE got[64] {}; DWORD m = 0;
      if (!ReadFile(f, got, sizeof(want), nullptr, &o) && GetLastError() != ERROR_IO_PENDING) { all = false; break; }
      if (WaitForSingleObject(o.hEvent, 1000) != WAIT_OBJECT_0) { CancelIo(f); GetOverlappedResult(f, &o, &m, TRUE); all = false; break; }
      all = GetOverlappedResult(f, &o, &m, FALSE) && !std::memcmp(got, &want, sizeof(want));
    }
    check(all, "twenty reports at once arrive in order");
  }
  const VIGEM_ERROR e = vigem_target_add(client, b);
  check(VIGEM_SUCCESS(e) && wait(20000, [] { return pads().size() == 2; }), "second controller");
  CloseHandle(f);
  check(VIGEM_SUCCESS(vigem_target_remove(client, a)) && wait(10000, [] { return pads().size() == 1; }), "first one unplugged, second stays");
  vigem_disconnect(client);
  check(wait(10000, [] { return pads().empty(); }), "closing the program unplugs everything");
  std::printf("%d failed\n", bad); std::fflush(stdout);
  TerminateProcess(GetCurrentProcess(), bad);
  return bad;
}

int main(int argc, char **argv) {
  PVIGEM_CLIENT client = vigem_alloc();
  VIGEM_ERROR e = vigem_connect(client);
  if (argc > 1 && !std::strcmp(argv[1], "crash")) {  // leaves without unplugging
    PVIGEM_TARGET t = vigem_target_x360_alloc();
    e = vigem_target_add(client, t);
    if (VIGEM_SUCCESS(e)) wait(15000, [] { return count() > 0; });
    TerminateProcess(GetCurrentProcess(), VIGEM_SUCCESS(e) ? 0 : 1);
  }
  if (argc > 1 && !std::strcmp(argv[1], "speed")) return speed(client);  // also works on top of ViGEmBus, to compare
  check(VIGEM_SUCCESS(e), "ViGEmClient connects");
  if (!VIGEM_SUCCESS(e)) { std::printf("error %x\n", e); return 1; }
  check(count() == 0, "no controller before");

  PVIGEM_TARGET a = vigem_target_x360_alloc(), b = vigem_target_x360_alloc();
  e = vigem_target_add(client, a);
  check(VIGEM_SUCCESS(e), "first controller added");
  if (!VIGEM_SUCCESS(e)) { std::printf("error %x, %lu\n", e, GetLastError()); return 1; }
  if (!xbox_driver()) return as_hid(client, a, b);
  if (!wait(20000, [] { return count() == 1; })) { check(false, "games see it (XInput)"); return 1; }
  check(true, "games see it (XInput)");
  e = vigem_target_add(client, b);
  check(VIGEM_SUCCESS(e) && wait(20000, [] { return count() == 2; }), "second controller");

  XUSB_REPORT r;
  XUSB_REPORT_INIT(&r); r.wButtons = XUSB_GAMEPAD_A; vigem_target_x360_update(client, a, r);
  XUSB_REPORT_INIT(&r); r.wButtons = XUSB_GAMEPAD_B; vigem_target_x360_update(client, b, r);
  DWORD ia = 9, ib = 9;
  wait(5000, [&] { for (DWORD i = 0; i < 4; ++i) { if (shows(i, XINPUT_GAMEPAD_A)) ia = i; if (shows(i, XINPUT_GAMEPAD_B)) ib = i; } return ia < 4 && ib < 4; });
  check(ia < 4 && ib < 4 && ia != ib, "each keeps its own buttons");
  if (ia > 3 || ib > 3) return bad;

  bool ok = true;
  for (int bit : {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 13, 14, 15}) {
    XUSB_REPORT_INIT(&r); r.wButtons = static_cast<USHORT>(1u << bit); vigem_target_x360_update(client, a, r);
    if (!wait(1000, [&] { return shows(ia, r.wButtons); })) { std::printf("     button %04x\n", r.wButtons); ok = false; }
  }
  check(ok, "the fourteen buttons");
  XUSB_REPORT_INIT(&r);
  r.sThumbLX = 32767; r.sThumbLY = 32767; r.sThumbRX = -32768; r.sThumbRY = -16384; r.bLeftTrigger = 255; r.bRightTrigger = 100;
  vigem_target_x360_update(client, a, r);
  XINPUT_STATE s {};
  wait(1000, [&] { XInputGetState(ia, &s); return s.Gamepad.bLeftTrigger == 255; });
  const auto &g = s.Gamepad;
  std::printf("     %d %d %d %d %d %d\n", g.sThumbLX, g.sThumbLY, g.sThumbRX, g.sThumbRY, g.bLeftTrigger, g.bRightTrigger);
  check(close(g.sThumbLX, 32767, 64) && close(g.sThumbLY, 32767, 64) && close(g.sThumbRX, -32768, 64) && close(g.sThumbRY, -16384, 64), "sticks");
  check(close(g.bLeftTrigger, 255, 1) && close(g.bRightTrigger, 100, 1), "triggers");

  check(VIGEM_SUCCESS(vigem_target_x360_register_notification(client, a, on_rumble, nullptr)), "rumble subscribed");
  XINPUT_VIBRATION v {65535, 0}; XInputSetState(ia, &v);
  check(wait(3000, [] { return large == 255 && small_ == 0; }), "large motor");
  v = {0, 32768}; XInputSetState(ia, &v);
  check(wait(3000, [] { return large == 0 && close(small_, 128, 3); }), "small motor");
  v = {0, 0}; XInputSetState(ia, &v);
  check(wait(3000, [] { return large == 0 && small_ == 0; }), "rumble stops");

  int lost = 0;
  check(delays(client, a, "button", [&](const XUSB_REPORT &x) { return shows(ia, x.wButtons); }, 0, &lost) < 5, "under 5 ms from the order to the game");
  check(moves(client, a, ia), "a moving stick is followed");
  check(!lost, "every press arrives");

  check(VIGEM_SUCCESS(vigem_target_remove(client, a)) && wait(10000, [] { return count() == 1; }), "first one unplugged, second stays");
  e = vigem_target_add(client, a);
  check(VIGEM_SUCCESS(e) && wait(20000, [] { return count() == 2; }), "plugged again at once");
  vigem_disconnect(client);
  check(wait(10000, [] { return count() == 0; }), "closing the program unplugs everything");

  wchar_t self[MAX_PATH], line[MAX_PATH + 16]; GetModuleFileNameW(nullptr, self, MAX_PATH); swprintf_s(line, L"\"%s\" crash", self);
  STARTUPINFOW si {sizeof(si)}; PROCESS_INFORMATION pi {}; DWORD code = 1;
  if (CreateProcessW(nullptr, line, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { WaitForSingleObject(pi.hProcess, 60000); GetExitCodeProcess(pi.hProcess, &code); }
  check(code == 0 && wait(10000, [] { return count() == 0; }), "a program that crashes leaves no controller behind");
  std::printf("%d failed\n", bad);
  std::fflush(stdout);
  TerminateProcess(GetCurrentProcess(), bad);  // ViGEmClient leaves threads behind
}
