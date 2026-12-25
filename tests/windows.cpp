// SPDX-License-Identifier: MIT
// End-to-end check on a real Windows: the untouched ViGEmClient library on one side, XInput (what games read) on the other.
#include <windows.h>
#include <Xinput.h>
#include <ViGEm/Client.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>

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

int main(int argc, char **argv) {
  PVIGEM_CLIENT client = vigem_alloc();
  VIGEM_ERROR e = vigem_connect(client);
  if (argc > 1 && !std::strcmp(argv[1], "crash")) {  // leaves without unplugging
    PVIGEM_TARGET t = vigem_target_x360_alloc();
    e = vigem_target_add(client, t);
    if (VIGEM_SUCCESS(e)) wait(15000, [] { return count() > 0; });
    TerminateProcess(GetCurrentProcess(), VIGEM_SUCCESS(e) ? 0 : 1);
  }
  check(VIGEM_SUCCESS(e), "ViGEmClient connects");
  if (!VIGEM_SUCCESS(e)) { std::printf("error %x\n", e); return 1; }
  check(count() == 0, "no controller before");

  PVIGEM_TARGET a = vigem_target_x360_alloc(), b = vigem_target_x360_alloc();
  e = vigem_target_add(client, a);
  check(VIGEM_SUCCESS(e), "first controller added");
  if (!VIGEM_SUCCESS(e)) { std::printf("error %x, %lu\n", e, GetLastError()); return 1; }
  if (!wait(20000, [] { return count() == 1; })) {
    check(false, "games see it (XInput)");
    std::system("powershell -NoProfile -Command \"Get-PnpDevice -PresentOnly | ? InstanceId -match 'VID_045E' | % { $_ | fl InstanceId, FriendlyName, Class, Status, Problem, Service; Get-PnpDeviceProperty $_.InstanceId | ? KeyName -match 'HardwareIds|CompatibleIds|DriverInf|LowerFilters|UpperFilters|Stack|Children' | fl KeyName, Data }\"");
    return 1;
  }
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

  LARGE_INTEGER f, t0, t1; QueryPerformanceFrequency(&f);
  double worst = 0, sum = 0; const int n = 500; int lost = 0;
  for (int i = 0; i < n; ++i) {  // from the program to the game and back to the program's eyes
    XUSB_REPORT_INIT(&r); r.wButtons = i & 1 ? XUSB_GAMEPAD_X : XUSB_GAMEPAD_Y;
    QueryPerformanceCounter(&t0); vigem_target_x360_update(client, a, r);
    const ULONGLONG end = GetTickCount64() + 200;
    while (!shows(ia, r.wButtons)) if (GetTickCount64() > end) { ++lost; break; }
    QueryPerformanceCounter(&t1);
    const double ms = 1000.0 * (t1.QuadPart - t0.QuadPart) / f.QuadPart; sum += ms; if (ms > worst) worst = ms;
  }
  std::printf("     %.2f ms on average, %.2f at worst, %d lost\n", sum / n, worst, lost);
  check(!lost, "500 presses, none lost");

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
