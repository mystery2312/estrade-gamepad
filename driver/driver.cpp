// SPDX-License-Identifier: MIT
// Estrade Virtual Gamepad: a user-mode (UMDF2) driver that answers the ViGEmBus interface and
// creates its controllers with Windows' Virtual HID Framework (VHF). It sits above the inbox VHF
// driver as an upper filter, so none of our code runs in the kernel.
//
// Locks: `gate` covers a whole creation or removal; `state` is held briefly and never across a VHF
// call, because VHF may call back before returning.

#define WIN32_NO_STATUS
#include <windows.h>
#undef WIN32_NO_STATUS
#include <wdf.h>
#include <vhf.h>
#include <cfgmgr32.h>

#include <cstring>
#include <cwchar>

#include "protocol.h"
#include "report_pump.h"
#include "xbox.h"

namespace {

using namespace estrade;

constexpr ULONG k_slots = 16;

// {96E42B22-F5E9-42F8-B043-ED0F932F014F}: ViGEmBus's own interface, on purpose (see README).
constexpr GUID k_interface = {0x96E42B22, 0xF5E9, 0x42F8, {0xB0, 0x43, 0xED, 0x0F, 0x93, 0x2F, 0x01, 0x4F}};
// {7C0B5D52-3F0C-4E0B-9A3E-5E57AD0E00xx}: one container per controller, so Windows shows them apart.
constexpr GUID k_container = {0x7C0B5D52, 0x3F0C, 0x4E0B, {0x9A, 0x3E, 0x5E, 0x57, 0xAD, 0x0E, 0x00, 0x00}};
// IG_00 is what makes Windows attach xinputhid.sys, hence XInput.
constexpr wchar_t k_hardware_ids[] = L"HID\\VID_045E&PID_0B12&IG_00\0HID\\VID_045E&PID_02FF&IG_00\0";

struct device_context;

struct slot {
  device_context *parent;
  ULONG serial;            // 1-based, as clients number them
  WDFFILEOBJECT owner;     // null: free
  VHFHANDLE vhf;           // null while closing
  LONG submitting;         // reports being handed to VHF right now
  report_pump pump;
  HID_XFER_PACKET packet;
  input_report last;
  rumble motors;
  bool motors_new;
  WDFQUEUE waiting;        // clients waiting for the next rumble
  wchar_t instance[16];
};

struct device_context {
  WDFDEVICE device;
  WDFIOTARGET target;
  HANDLE file;
  WDFWAITLOCK gate;
  SRWLOCK state;
  bool powered;
  slot slots[k_slots];
};
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(device_context, get_context);

class state_guard {
 public:
  explicit state_guard(device_context *c) : c_(c) { AcquireSRWLockExclusive(&c_->state); }
  ~state_guard() { ReleaseSRWLockExclusive(&c_->state); }
  state_guard(const state_guard &) = delete;
  state_guard &operator=(const state_guard &) = delete;
 private:
  device_context *c_;
};

class gate_guard {
 public:
  explicit gate_guard(device_context *c) : c_(c) { WdfWaitLockAcquire(c_->gate, nullptr); }
  ~gate_guard() { WdfWaitLockRelease(c_->gate); }
  gate_guard(const gate_guard &) = delete;
  gate_guard &operator=(const gate_guard &) = delete;
 private:
  device_context *c_;
};

// ---------- towards Windows ----------

// Hands VHF one report if it wants one. Its buffer belongs to the pump until VHF asks for the next.
void drain(slot *s) {
  VHFHANDLE vhf = nullptr;
  {
    state_guard lock(s->parent);
    if (!s->vhf) return;
    report_buffer *next = s->pump.take();
    if (!next) return;
    s->packet = {next->data, next->length, next->report_id};
    vhf = s->vhf;
    ++s->submitting;
  }
  static_cast<void>(VhfReadReportSubmit(vhf, &s->packet));
  state_guard lock(s->parent);
  --s->submitting;
}

void on_ready(PVOID context) {
  auto *s = static_cast<slot *>(context);
  {
    state_guard lock(s->parent);
    if (!s->vhf) return;
    s->pump.set_ready();
  }
  drain(s);
}

void on_get_input(PVOID context, VHFOPERATIONHANDLE operation, PVOID, PHID_XFER_PACKET packet) {
  auto *s = static_cast<slot *>(context);
  NTSTATUS status = STATUS_INVALID_DEVICE_REQUEST;
  if (packet && packet->reportBuffer && (packet->reportId == 0 || packet->reportId == k_input_id)) {
    if (packet->reportBufferLen < sizeof(input_report)) status = STATUS_BUFFER_TOO_SMALL;
    else {
      state_guard lock(s->parent);
      std::memcpy(packet->reportBuffer, &s->last, sizeof(s->last));
      status = STATUS_SUCCESS;
    }
  }
  VhfAsyncOperationComplete(operation, status);
}

void complete_notification(WDFREQUEST request, ULONG serial, rumble motors) {
  notification *out = nullptr;
  NTSTATUS status = WdfRequestRetrieveOutputBuffer(request, sizeof(notification), reinterpret_cast<PVOID *>(&out), nullptr);
  if (NT_SUCCESS(status)) *out = {sizeof(notification), serial, motors.heavy, motors.light, static_cast<std::uint8_t>(serial - 1)};
  WdfRequestCompleteWithInformation(request, status, NT_SUCCESS(status) ? sizeof(notification) : 0);
}

// Gives the latest rumble to a waiting client, or keeps it for the next one that asks.
void deliver_rumble(slot *s) {
  WDFREQUEST request = nullptr;
  rumble motors {};
  {
    state_guard lock(s->parent);
    if (!s->motors_new || !NT_SUCCESS(WdfIoQueueRetrieveNextRequest(s->waiting, &request))) return;
    s->motors_new = false;
    motors = s->motors;
  }
  complete_notification(request, s->serial, motors);
}

void on_write(PVOID context, VHFOPERATIONHANDLE operation, PVOID, PHID_XFER_PACKET packet) {
  auto *s = static_cast<slot *>(context);
  rumble motors {};
  const bool ok = packet && decode(packet->reportBuffer, packet->reportBufferLen, &motors);
  if (ok) {
    {
      state_guard lock(s->parent);
      if (motors.heavy != s->motors.heavy || motors.light != s->motors.light) {
        s->motors = motors;
        s->motors_new = true;
      }
    }
    deliver_rumble(s);
  }
  VhfAsyncOperationComplete(operation, ok ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER);
}

// ---------- controllers ----------

// Opens our own device through its stack: that is how VHF is reached. Only works once started.
NTSTATUS open_target(device_context *c) {
  if (c->file) return STATUS_SUCCESS;
  WDF_IO_TARGET_OPEN_PARAMS params;
  WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_FILE(&params, nullptr);
  NTSTATUS status = WdfIoTargetOpen(c->target, &params);
  if (!NT_SUCCESS(status)) return status;
  c->file = WdfIoTargetWdmGetTargetFileHandle(c->target);
  if (c->file) return STATUS_SUCCESS;
  WdfIoTargetClose(c->target);
  return STATUS_DEVICE_NOT_READY;
}

// Windows removes a controller in the background: its name cannot be used again until it is gone.
bool still_present(const wchar_t *instance) {
  constexpr ULONG flags = CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT;
  ULONG length = 0;
  if (CM_Get_Device_ID_List_SizeW(&length, L"HID", flags) != CR_SUCCESS || length < 1 || length > 1024 * 1024) return true;
  auto *list = static_cast<wchar_t *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (length + 2) * sizeof(wchar_t)));
  if (!list) return true;
  bool found = CM_Get_Device_ID_ListW(L"HID", list, length, flags) != CR_SUCCESS;
  for (const wchar_t *id = list; !found && *id; id += std::wcslen(id) + 1) {
    const wchar_t *last = std::wcsrchr(id, L'&');
    found = last && _wcsicmp(last + 1, instance) == 0;
  }
  HeapFree(GetProcessHeap(), 0, list);
  return found;
}

// The gate is held.
void remove(slot *s) {
  VHFHANDLE vhf;
  {
    state_guard lock(s->parent);
    if (!s->owner) return;
    vhf = s->vhf;
    s->vhf = nullptr;  // no new report from here on
  }
  if (vhf) {
    for (;;) {
      { state_guard lock(s->parent); if (!s->submitting) break; }
      SwitchToThread();
    }
    VhfDelete(vhf, TRUE);  // waits for the callbacks in progress
  }
  for (WDFREQUEST request; NT_SUCCESS(WdfIoQueueRetrieveNextRequest(s->waiting, &request));) WdfRequestComplete(request, STATUS_CANCELLED);
  state_guard lock(s->parent);
  s->owner = nullptr;
}

void remove_all(device_context *c, WDFFILEOBJECT owner) {
  // Nothing to do: do not even wait for the gate, held while our own target is being closed.
  bool any = false;
  { state_guard lock(c); for (const slot &s : c->slots) any |= s.owner && (!owner || s.owner == owner); }
  if (!any) return;
  gate_guard gate(c);
  for (slot &s : c->slots) {
    bool mine;
    { state_guard lock(c); mine = s.owner && (!owner || s.owner == owner); }
    if (mine) remove(&s);
  }
}

NTSTATUS plug(device_context *c, WDFFILEOBJECT owner, const plugin_request &in) {
  if (in.type != k_type_xbox360) return STATUS_NOT_SUPPORTED;
  if (in.serial < 1 || in.serial > k_slots) return STATUS_INVALID_PARAMETER;
  slot *s = &c->slots[in.serial - 1];

  gate_guard gate(c);
  {
    state_guard lock(c);
    if (!c->powered) return STATUS_DEVICE_NOT_READY;
    if (s->owner) return STATUS_DEVICE_BUSY;  // clients then try the next number
  }
  if (still_present(s->instance)) return STATUS_DEVICE_BUSY;
  NTSTATUS status = open_target(c);
  if (!NT_SUCCESS(status)) return status;

  {
    state_guard lock(c);
    s->owner = owner;
    s->pump.reset();
    s->last = encode({});
    s->motors = {};
    s->motors_new = false;
    s->submitting = 0;
  }

  VHF_CONFIG config;
  VHF_CONFIG_INIT(&config, c->file, static_cast<USHORT>(k_descriptor_size), const_cast<PUCHAR>(k_descriptor));
  config.VhfClientContext = s;
  config.VendorID = k_vendor;
  config.ProductID = k_product;
  config.VersionNumber = k_revision;
  config.ContainerID = k_container;
  config.ContainerID.Data4[7] = static_cast<UCHAR>(s->serial);
  config.InstanceID = s->instance;
  config.InstanceIDLength = static_cast<USHORT>((std::wcslen(s->instance) + 1) * sizeof(wchar_t));
  config.HardwareIDs = const_cast<PWSTR>(k_hardware_ids);
  config.HardwareIDsLength = sizeof(k_hardware_ids);
  config.EvtVhfReadyForNextReadReport = on_ready;
  config.EvtVhfAsyncOperationWriteReport = on_write;
  config.EvtVhfAsyncOperationGetInputReport = on_get_input;

  VHFHANDLE vhf = nullptr;
  status = VhfCreate(&config, &vhf);
  if (NT_SUCCESS(status)) {
    { state_guard lock(c); s->vhf = vhf; }  // before starting: VHF may ask for a report at once
    status = VhfStart(vhf);
  }
  if (!NT_SUCCESS(status)) remove(s);
  return status;
}

// ---------- requests ----------

template <class T>
bool read(WDFREQUEST request, const T **out) {
  PVOID raw = nullptr;
  size_t size = 0;
  if (!NT_SUCCESS(WdfRequestRetrieveInputBuffer(request, sizeof(T), &raw, &size))) return false;
  *out = static_cast<const T *>(raw);
  return (*out)->size == sizeof(T);
}

// The state lock is held. Refusing with ACCESS_DENIED is what ends ViGEmClient's notification thread.
slot *find(device_context *c, ULONG serial, WDFFILEOBJECT owner) {
  if (serial < 1 || serial > k_slots || !owner) return nullptr;
  slot *s = &c->slots[serial - 1];
  return s->owner == owner && s->vhf ? s : nullptr;
}

NTSTATUS submit(device_context *c, WDFFILEOBJECT owner, const submit_request &in) {
  slot *s;
  {
    state_guard lock(c);
    s = find(c, in.serial, owner);
    if (!s) return STATUS_ACCESS_DENIED;
    s->last = encode(in.report);
    const report_kind kind = s->pump.classify(in.report.buttons, in.report.left_trigger, in.report.right_trigger);
    s->pump.enqueue(&s->last, sizeof(s->last), k_input_id, kind);
  }
  drain(s);
  return STATUS_SUCCESS;
}

void on_control(WDFQUEUE queue, WDFREQUEST request, size_t, size_t, ULONG code) {
  device_context *c = get_context(WdfIoQueueGetDevice(queue));
  const WDFFILEOBJECT owner = WdfRequestGetFileObject(request);
  NTSTATUS status = STATUS_INVALID_PARAMETER;
  switch (code) {
    case k_check_version: {
      const version_request *in;
      if (read(request, &in)) status = in->version == k_version ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED;
      break;
    }
    case k_plugin: {
      const plugin_request *in;
      if (read(request, &in)) status = owner ? plug(c, owner, *in) : STATUS_ACCESS_DENIED;
      break;
    }
    case k_wait_ready: {  // VhfStart has already returned by the time the client asks
      const serial_request *in;
      if (read(request, &in)) { state_guard lock(c); status = find(c, in->serial, owner) ? STATUS_SUCCESS : STATUS_ACCESS_DENIED; }
      break;
    }
    case k_unplug: {
      const serial_request *in;
      if (!read(request, &in)) break;
      if (!in->serial && owner) { remove_all(c, owner); status = STATUS_SUCCESS; break; }  // 0: all of the caller's
      gate_guard gate(c);
      slot *s;
      { state_guard lock(c); s = find(c, in->serial, owner); }
      if (s) remove(s);
      status = s ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;
      break;
    }
    case k_submit_report: {
      const submit_request *in;
      if (read(request, &in)) status = submit(c, owner, *in);
      break;
    }
    case k_request_notification: {
      const notification *in;
      if (!read(request, &in)) break;
      gate_guard gate(c);  // a removal must not empty the queue between the check and the wait
      slot *s;
      { state_guard lock(c); s = find(c, in->serial, owner); }
      if (!s) { status = STATUS_ACCESS_DENIED; break; }
      status = WdfRequestForwardToIoQueue(request, s->waiting);
      if (!NT_SUCCESS(status)) break;
      deliver_rumble(s);
      return;
    }
    default: break;
  }
  WdfRequestComplete(request, status);
}

// ---------- life of the device ----------

void on_file_create(WDFDEVICE, WDFREQUEST request, WDFFILEOBJECT) { WdfRequestComplete(request, STATUS_SUCCESS); }

// A program that stops, even by crashing, takes its controllers with it.
void on_file_cleanup(WDFFILEOBJECT file) {
  if (file) remove_all(get_context(WdfFileObjectGetDevice(file)), file);
}

NTSTATUS on_power_up(WDFDEVICE device, WDF_POWER_DEVICE_STATE) {
  device_context *c = get_context(device);
  state_guard lock(c);
  c->powered = true;
  return STATUS_SUCCESS;
}

NTSTATUS on_power_down(WDFDEVICE device, WDF_POWER_DEVICE_STATE) {
  device_context *c = get_context(device);
  { state_guard lock(c); c->powered = false; }
  remove_all(c, nullptr);
  return STATUS_SUCCESS;
}

NTSTATUS on_release(WDFDEVICE device, WDFCMRESLIST) {
  device_context *c = get_context(device);
  remove_all(c, nullptr);
  gate_guard gate(c);
  if (c->file) { c->file = nullptr; WdfIoTargetClose(c->target); }
  return STATUS_SUCCESS;
}

NTSTATUS on_device_add(WDFDRIVER, PWDFDEVICE_INIT init) {
  WdfFdoInitSetFilter(init);  // the inbox VHF driver stays the function driver and power owner

  WDF_FILEOBJECT_CONFIG files;
  WDF_FILEOBJECT_CONFIG_INIT(&files, on_file_create, WDF_NO_EVENT_CALLBACK, on_file_cleanup);
  files.AutoForwardCleanupClose = WdfFalse;
  WdfDeviceInitSetFileObjectConfig(init, &files, WDF_NO_OBJECT_ATTRIBUTES);

  WDF_PNPPOWER_EVENT_CALLBACKS power;
  WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&power);
  power.EvtDeviceD0Entry = on_power_up;
  power.EvtDeviceD0Exit = on_power_down;
  power.EvtDeviceReleaseHardware = on_release;
  WdfDeviceInitSetPnpPowerEventCallbacks(init, &power);

  WDF_OBJECT_ATTRIBUTES attributes;
  WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attributes, device_context);
  WDFDEVICE device;
  NTSTATUS status = WdfDeviceCreate(&init, &attributes, &device);
  if (!NT_SUCCESS(status)) return status;

  device_context *c = get_context(device);  // zeroed by the framework
  c->device = device;
  InitializeSRWLock(&c->state);

  WDF_OBJECT_ATTRIBUTES_INIT(&attributes);
  attributes.ParentObject = device;
  status = WdfWaitLockCreate(&attributes, &c->gate);
  if (!NT_SUCCESS(status)) return status;
  status = WdfIoTargetCreate(device, &attributes, &c->target);
  if (!NT_SUCCESS(status)) return status;

  WDF_IO_QUEUE_CONFIG queue;
  for (ULONG i = 0; i < k_slots; ++i) {
    slot &s = c->slots[i];
    s.parent = c;
    s.serial = i + 1;
    static_cast<void>(std::swprintf(s.instance, ARRAYSIZE(s.instance), L"Estrade%lu", s.serial));
    WDF_IO_QUEUE_CONFIG_INIT(&queue, WdfIoQueueDispatchManual);
    queue.PowerManaged = WdfFalse;
    status = WdfIoQueueCreate(device, &queue, WDF_NO_OBJECT_ATTRIBUTES, &s.waiting);
    if (!NT_SUCCESS(status)) return status;
  }

  WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queue, WdfIoQueueDispatchSequential);
  queue.PowerManaged = WdfFalse;  // required above the power owner
  queue.EvtIoDeviceControl = on_control;
  status = WdfIoQueueCreate(device, &queue, WDF_NO_OBJECT_ATTRIBUTES, nullptr);
  if (!NT_SUCCESS(status)) return status;

  return WdfDeviceCreateDeviceInterface(device, &k_interface, nullptr);
}

}  // namespace

extern "C" NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING registry) {
  WDF_DRIVER_CONFIG config;
  WDF_DRIVER_CONFIG_INIT(&config, on_device_add);
  return WdfDriverCreate(driver, registry, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
