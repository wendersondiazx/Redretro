// Controller discovery and input: XInput pads (Xbox and compatibles) and Sony pads read straight
// from HID (DualShock 3, DualShock 4, DualSense) over USB or Bluetooth.
#include "redretro.h"
#include <Xinput.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>

namespace {
constexpr unsigned kGuide = 0x0400, kTouchpad = 0x10000, kMute = 0x20000;

short axis(BYTE v, bool invert) {
    const int value = (int(v) - 128) * 258;
    return short(std::clamp(invert ? -value : value, -32768, 32767));
}
unsigned hat(BYTE h) { // 0 = N, clockwise, 8 = released
    static const unsigned map[] = {XINPUT_GAMEPAD_DPAD_UP,    XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_RIGHT,
                                   XINPUT_GAMEPAD_DPAD_RIGHT, XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_RIGHT,
                                   XINPUT_GAMEPAD_DPAD_DOWN,  XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_LEFT,
                                   XINPUT_GAMEPAD_DPAD_LEFT,  XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_LEFT};
    return h < 8 ? map[h] : 0;
}

// DualShock 4 / DualSense share a button layout; `b` points at the left stick X byte.
void parseSony(PadInfo& s, const BYTE* b, bool dualSenseFull) {
    s.lx = axis(b[0], false);
    s.ly = axis(b[1], true);
    s.rx = axis(b[2], false);
    s.ry = axis(b[3], true);
    BYTE b0, b1, b2;
    if (dualSenseFull) {
        s.leftTrigger = b[4];
        s.rightTrigger = b[5];
        b0 = b[7];
        b1 = b[8];
        b2 = b[9];
    } else {
        b0 = b[4];
        b1 = b[5];
        b2 = b[6];
        s.leftTrigger = b[7];
        s.rightTrigger = b[8];
    }
    unsigned bits = hat(b0 & 0x0F);
    if (b0 & 0x10) bits |= XINPUT_GAMEPAD_X;
    if (b0 & 0x20) bits |= XINPUT_GAMEPAD_A;
    if (b0 & 0x40) bits |= XINPUT_GAMEPAD_B;
    if (b0 & 0x80) bits |= XINPUT_GAMEPAD_Y;
    if (b1 & 0x01) bits |= XINPUT_GAMEPAD_LEFT_SHOULDER;
    if (b1 & 0x02) bits |= XINPUT_GAMEPAD_RIGHT_SHOULDER;
    if (b1 & 0x10) bits |= XINPUT_GAMEPAD_BACK;
    if (b1 & 0x20) bits |= XINPUT_GAMEPAD_START;
    if (b1 & 0x40) bits |= XINPUT_GAMEPAD_LEFT_THUMB;
    if (b1 & 0x80) bits |= XINPUT_GAMEPAD_RIGHT_THUMB;
    if (b2 & 0x01) bits |= kGuide;
    if (b2 & 0x02) bits |= kTouchpad;
    if (dualSenseFull && (b2 & 0x04)) bits |= kMute;
    s.buttons = bits;
}

void parseDualShock3(PadInfo& s, const BYTE* d) {
    unsigned bits = 0;
    const BYTE a = d[2], b = d[3];
    if (a & 0x01) bits |= XINPUT_GAMEPAD_BACK;
    if (a & 0x02) bits |= XINPUT_GAMEPAD_LEFT_THUMB;
    if (a & 0x04) bits |= XINPUT_GAMEPAD_RIGHT_THUMB;
    if (a & 0x08) bits |= XINPUT_GAMEPAD_START;
    if (a & 0x10) bits |= XINPUT_GAMEPAD_DPAD_UP;
    if (a & 0x20) bits |= XINPUT_GAMEPAD_DPAD_RIGHT;
    if (a & 0x40) bits |= XINPUT_GAMEPAD_DPAD_DOWN;
    if (a & 0x80) bits |= XINPUT_GAMEPAD_DPAD_LEFT;
    if (b & 0x04) bits |= XINPUT_GAMEPAD_LEFT_SHOULDER;
    if (b & 0x08) bits |= XINPUT_GAMEPAD_RIGHT_SHOULDER;
    if (b & 0x10) bits |= XINPUT_GAMEPAD_Y;
    if (b & 0x20) bits |= XINPUT_GAMEPAD_B;
    if (b & 0x40) bits |= XINPUT_GAMEPAD_A;
    if (b & 0x80) bits |= XINPUT_GAMEPAD_X;
    if (d[4] & 0x01) bits |= kGuide;
    s.buttons = bits;
    s.lx = axis(d[6], false);
    s.ly = axis(d[7], true);
    s.rx = axis(d[8], false);
    s.ry = axis(d[9], true);
    s.leftTrigger = d[18];
    s.rightTrigger = d[19];
}

// Reads one Sony HID pad on a background thread; Windows exposes these as plain HID, not XInput.
class SonyReader {
public:
    SonyReader(std::wstring path, int model) : path_(std::move(path)), model_(model) {
        thread_ = std::thread([this] { run(); });
    }
    ~SonyReader() {
        stop_ = true;
        {
            std::lock_guard lock(m_);
            if (file_ != INVALID_HANDLE_VALUE) CancelIoEx(file_, nullptr);
        }
        if (thread_.joinable()) thread_.join();
    }
    bool alive() const { return alive_; }
    bool snapshot(PadInfo& out) {
        std::lock_guard lock(m_);
        if (!received_) return false;
        out.buttons = state_.buttons;
        out.leftTrigger = state_.leftTrigger;
        out.rightTrigger = state_.rightTrigger;
        out.lx = state_.lx;
        out.ly = state_.ly;
        out.rx = state_.rx;
        out.ry = state_.ry;
        out.bluetooth = bluetooth_;
        return true;
    }
    bool bluetooth() {
        std::lock_guard lock(m_);
        return bluetooth_;
    }
    bool received() {
        std::lock_guard lock(m_);
        return received_;
    }
    bool rumble(int percent) {
        bool bt;
        {
            std::lock_guard lock(m_);
            bt = bluetooth_;
        }
        if (bt || model_ == 1) return false; // Bluetooth output needs CRC-signed reports.
        HANDLE h = CreateFileW(path_.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                               OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        PHIDP_PREPARSED_DATA prep = nullptr;
        HIDP_CAPS caps{};
        if (HidD_GetPreparsedData(h, &prep)) {
            HidP_GetCaps(prep, &caps);
            HidD_FreePreparsedData(prep);
        }
        std::vector<BYTE> report(std::max<size_t>(caps.OutputReportByteLength, 48), 0);
        const BYTE strength = BYTE(std::clamp(percent, 0, 100) * 255 / 100);
        if (model_ == 2) {
            report[0] = 0x05;
            report[1] = 0x01;
            report[4] = strength;
            report[5] = strength;
        } else {
            report[0] = 0x02;
            report[1] = 0x03;
            report[3] = strength;
            report[4] = strength;
        }
        if (caps.OutputReportByteLength) report.resize(caps.OutputReportByteLength);
        DWORD written = 0;
        const bool ok = WriteFile(h, report.data(), DWORD(report.size()), &written, nullptr) != FALSE;
        CloseHandle(h);
        return ok;
    }

private:
    void run() {
        HANDLE h = CreateFileW(path_.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                               OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (h == INVALID_HANDLE_VALUE)
            h = CreateFileW(path_.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                            FILE_FLAG_OVERLAPPED, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            alive_ = false;
            return;
        }
        PHIDP_PREPARSED_DATA prep = nullptr;
        HIDP_CAPS caps{};
        if (HidD_GetPreparsedData(h, &prep)) {
            HidP_GetCaps(prep, &caps);
            HidD_FreePreparsedData(prep);
        }
        const size_t length = std::max<size_t>(caps.InputReportByteLength, 64);
        {
            std::lock_guard lock(m_);
            file_ = h;
            bluetooth_ =
                (model_ == 2 && caps.InputReportByteLength > 64) || (model_ == 3 && caps.InputReportByteLength == 78);
        }
        if (model_ == 1) { // DualShock 3 only streams after this feature request.
            BYTE feature[64]{};
            feature[0] = 0xF2;
            HidD_GetFeature(h, feature, 18);
        }
        std::vector<BYTE> buffer(length);
        OVERLAPPED ov{};
        ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        while (!stop_) {
            ResetEvent(ov.hEvent);
            DWORD got = 0;
            if (!ReadFile(h, buffer.data(), DWORD(buffer.size()), nullptr, &ov) && GetLastError() != ERROR_IO_PENDING)
                break;
            DWORD wait;
            while ((wait = WaitForSingleObject(ov.hEvent, 250)) == WAIT_TIMEOUT && !stop_) {
            }
            if (stop_) {
                CancelIoEx(h, &ov);
                GetOverlappedResult(h, &ov, &got, TRUE);
                break;
            }
            if (!GetOverlappedResult(h, &ov, &got, FALSE)) break;
            parse(buffer.data(), got);
        }
        CloseHandle(ov.hEvent);
        {
            std::lock_guard lock(m_);
            file_ = INVALID_HANDLE_VALUE;
        }
        CloseHandle(h);
        alive_ = false;
    }
    void parse(const BYTE* d, DWORD n) {
        PadInfo s;
        bool ok = false;
        if (model_ == 1 && n >= 20 && d[0] == 0x01) {
            parseDualShock3(s, d);
            ok = true;
        } else if (model_ == 2) {
            if (d[0] == 0x01 && n >= 10) {
                parseSony(s, d + 1, false);
                ok = true;
            } else if (d[0] == 0x11 && n >= 12) {
                parseSony(s, d + 3, false);
                ok = true;
            }
        } else if (model_ == 3) {
            if (d[0] == 0x01 && n >= 64) {
                parseSony(s, d + 1, true);
                ok = true;
            } else if (d[0] == 0x01 && n >= 10) {
                parseSony(s, d + 1, false);
                ok = true;
            } else if (d[0] == 0x31 && n >= 12) {
                parseSony(s, d + 2, true);
                ok = true;
            }
        }
        if (!ok) return;
        std::lock_guard lock(m_);
        state_ = s;
        received_ = true;
    }
    std::wstring path_;
    int model_;
    std::thread thread_;
    std::atomic<bool> stop_{false}, alive_{true};
    std::mutex m_;
    HANDLE file_{INVALID_HANDLE_VALUE};
    PadInfo state_;
    bool received_{}, bluetooth_{};
};

std::mutex g_readersMutex;
std::map<std::wstring, std::unique_ptr<SonyReader>>& readers() {
    static std::map<std::wstring, std::unique_ptr<SonyReader>> map;
    return map;
}

std::vector<PadInfo> sonyDevices() {
    std::vector<PadInfo> result;
    GUID guid{};
    HidD_GetHidGuid(&guid);
    HDEVINFO devices = SetupDiGetClassDevsW(&guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devices == INVALID_HANDLE_VALUE) return result;
    std::set<std::wstring> seen;
    SP_DEVICE_INTERFACE_DATA iface{sizeof(iface)};
    for (DWORD n = 0; SetupDiEnumDeviceInterfaces(devices, nullptr, &guid, n, &iface); ++n) {
        DWORD bytes = 0;
        SetupDiGetDeviceInterfaceDetailW(devices, &iface, nullptr, 0, &bytes, nullptr);
        if (!bytes) continue;
        std::vector<BYTE> buffer(bytes);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buffer.data());
        detail->cbSize = sizeof(*detail);
        if (!SetupDiGetDeviceInterfaceDetailW(devices, &iface, detail, bytes, nullptr, nullptr)) continue;
        HANDLE h =
            CreateFileW(detail->DevicePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        HIDD_ATTRIBUTES attr{sizeof(attr)};
        const bool valid = HidD_GetAttributes(h, &attr) != FALSE;
        PHIDP_PREPARSED_DATA prep = nullptr;
        HIDP_CAPS caps{};
        if (HidD_GetPreparsedData(h, &prep)) {
            HidP_GetCaps(prep, &caps);
            HidD_FreePreparsedData(prep);
        }
        CloseHandle(h);
        if (!valid || attr.VendorID != 0x054c || caps.UsagePage != 1 || (caps.Usage != 4 && caps.Usage != 5)) continue;
        PadInfo pad;
        pad.connected = true;
        pad.playstation = true;
        pad.index = std::numeric_limits<unsigned>::max();
        switch (attr.ProductID) {
        case 0x0268:
            pad.model = 1;
            pad.name = L"DualShock 3";
            break;
        case 0x05c4:
        case 0x09cc:
        case 0x0ba0:
            pad.model = 2;
            pad.name = L"DualShock 4";
            break;
        case 0x0ce6:
        case 0x0df2:
            pad.model = 3;
            pad.name = attr.ProductID == 0x0df2 ? L"DualSense Edge" : L"DualSense";
            break;
        default:
            continue;
        }
        pad.id = detail->DevicePath;
        if (seen.insert(pad.id).second) result.push_back(pad);
    }
    SetupDiDestroyDeviceInfoList(devices);
    return result;
}

// Looks for Microsoft controller hardware IDs (USB, Bluetooth, BLE) to tell Xbox One and Series pads apart.
int xboxModelHint() {
    static const std::set<unsigned> series = {0x0B12, 0x0B13};
    static const std::set<unsigned> one = {0x02D1, 0x02DD, 0x02E0, 0x02E3, 0x02EA,
                                           0x02FD, 0x0B00, 0x0B05, 0x0B20, 0x0B22};
    HDEVINFO devices = SetupDiGetClassDevsW(nullptr, nullptr, nullptr, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (devices == INVALID_HANDLE_VALUE) return 0;
    int found = 0;
    SP_DEVINFO_DATA info{sizeof(info)};
    for (DWORD i = 0; SetupDiEnumDeviceInfo(devices, i, &info); ++i) {
        wchar_t ids[2048]{};
        DWORD type = 0;
        if (!SetupDiGetDeviceRegistryPropertyW(devices, &info, SPDRP_HARDWAREID, &type, reinterpret_cast<BYTE*>(ids),
                                               sizeof(ids) - 4, nullptr))
            continue;
        std::wstring id(ids);
        std::transform(id.begin(), id.end(), id.begin(), ::towupper);
        const auto vid = id.find(L"045E");
        if (vid == std::wstring::npos) continue;
        const auto pid = id.find(L"PID", vid);
        if (pid == std::wstring::npos || pid + 8 > id.size()) continue;
        const unsigned value = unsigned(std::wcstoul(id.substr(pid + 4, 4).c_str(), nullptr, 16));
        if (series.count(value)) {
            found = 5;
            break;
        }
        if (one.count(value)) found = 4;
    }
    SetupDiDestroyDeviceInfoList(devices);
    return found;
}

using GetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
using BatteryFn = DWORD(WINAPI*)(DWORD, BYTE, XINPUT_BATTERY_INFORMATION*);
HMODULE xinputModule() {
    static HMODULE m = LoadLibraryExW(L"xinput1_4.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return m;
}
// Ordinal 100 (XInputGetStateEx) also reports the Guide button.
DWORD xinputState(DWORD index, XINPUT_STATE* state) {
    static auto ex = xinputModule()
                         ? reinterpret_cast<GetStateFn>(GetProcAddress(xinputModule(), reinterpret_cast<LPCSTR>(100)))
                         : nullptr;
    return ex ? ex(index, state) : XInputGetState(index, state);
}
void fillXInput(PadInfo& pad, const XINPUT_STATE& state) {
    pad.buttons = state.Gamepad.wButtons;
    pad.leftTrigger = state.Gamepad.bLeftTrigger;
    pad.rightTrigger = state.Gamepad.bRightTrigger;
    pad.lx = state.Gamepad.sThumbLX;
    pad.ly = state.Gamepad.sThumbLY;
    pad.rx = state.Gamepad.sThumbRX;
    pad.ry = state.Gamepad.sThumbRY;
}
} // namespace

std::vector<PadInfo> controllers() {
    std::vector<PadInfo> result;
    static auto battery =
        xinputModule() ? reinterpret_cast<BatteryFn>(GetProcAddress(xinputModule(), "XInputGetBatteryInformation"))
                       : nullptr;
    static int hint = 0;
    static unsigned lastMask = ~0u;
    static auto nextHint = std::chrono::steady_clock::time_point{};
    unsigned mask = 0;
    for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
        XINPUT_STATE state{};
        if (xinputState(i, &state) != ERROR_SUCCESS) continue;
        mask |= 1u << i;
        PadInfo pad;
        pad.connected = true;
        pad.index = i;
        pad.id = L"xinput:" + std::to_wstring(i);
        fillXInput(pad, state);
        XINPUT_BATTERY_INFORMATION info{};
        if (battery && battery(i, BATTERY_DEVTYPE_GAMEPAD, &info) == ERROR_SUCCESS &&
            info.BatteryType != BATTERY_TYPE_UNKNOWN && info.BatteryType != BATTERY_TYPE_DISCONNECTED &&
            info.BatteryType != BATTERY_TYPE_WIRED) {
            const int levels[] = {5, 30, 65, 100};
            if (info.BatteryLevel < 4) pad.batteryPercent = levels[info.BatteryLevel];
        }
        result.push_back(pad);
    }
    const auto now = std::chrono::steady_clock::now();
    if (mask && (mask != lastMask || now >= nextHint)) {
        hint = xboxModelHint();
        nextHint = now + std::chrono::seconds(30);
    }
    lastMask = mask;
    for (auto& pad : result) {
        pad.model = hint ? hint : 5;
        pad.name = hint == 5   ? L"Xbox Series X|S Controller"
                   : hint == 4 ? L"Xbox One Controller"
                               : L"XInput / Xbox-compatible";
        pad.name += L"  ·  P" + std::to_wstring(pad.index + 1);
    }

    static std::vector<PadInfo> hid;
    static auto nextHid = std::chrono::steady_clock::time_point{};
    if (now >= nextHid) {
        hid = sonyDevices();
        nextHid = now + std::chrono::seconds(2);
    }
    std::lock_guard lock(g_readersMutex);
    auto& map = readers();
    for (auto it = map.begin(); it != map.end();) { // drop readers of unplugged or dead devices
        const bool present = std::any_of(hid.begin(), hid.end(), [&](const PadInfo& p) { return p.id == it->first; });
        if (!present || !it->second->alive())
            it = map.erase(it);
        else
            ++it;
    }
    for (auto pad : hid) {
        auto& reader = map[pad.id];
        if (!reader) reader = std::make_unique<SonyReader>(pad.id, pad.model);
        pad.supportsInput = reader->received();
        pad.bluetooth = reader->bluetooth();
        pad.name += pad.bluetooth ? L"  ·  Bluetooth" : L"  ·  USB";
        reader->snapshot(pad);
        result.push_back(pad);
    }
    return result;
}

bool read_pad(const std::wstring& id, PadInfo& out) {
    if (id.rfind(L"xinput:", 0) == 0) {
        XINPUT_STATE state{};
        if (xinputState(DWORD(std::stoul(id.substr(7))), &state) != ERROR_SUCCESS) return false;
        fillXInput(out, state);
        return true;
    }
    std::lock_guard lock(g_readersMutex);
    const auto it = readers().find(id);
    return it != readers().end() && it->second->alive() && it->second->snapshot(out);
}

bool rumble_pad(const std::wstring& id, int percent) {
    if (id.rfind(L"xinput:", 0) == 0) {
        XINPUT_VIBRATION v{};
        v.wLeftMotorSpeed = v.wRightMotorSpeed = WORD(std::clamp(percent, 0, 100) * 65535 / 100);
        return XInputSetState(DWORD(std::stoul(id.substr(7))), &v) == ERROR_SUCCESS;
    }
    std::lock_guard lock(g_readersMutex);
    const auto it = readers().find(id);
    return it != readers().end() && it->second->rumble(percent);
}
