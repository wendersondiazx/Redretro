// Virtual gamepad: driver setup, profile mapping and the thread that streams input to the driver.
#include "virtual_pad.h"
#include "controller_art.h" // PadBit
#include <winioctl.h>
#include <initguid.h>
#include <devguid.h>
#include <setupapi.h>
#include <newdev.h>
#include <wincrypt.h>
#include <shellapi.h>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include "../driver/RedretroVhid/RedretroVhidPublic.h"

namespace vpad {
namespace {

const GUID kInterface = REDRETRO_INTERFACE_GUID_INIT;
const wchar_t kHardwareId[] = L"Root\\RedretroVirtualGamepad";

// Path of the first present Redretro device interface, or empty.
std::wstring interfacePath() {
    HDEVINFO set = SetupDiGetClassDevsW(&kInterface, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return {};
    std::wstring path;
    SP_DEVICE_INTERFACE_DATA itf{sizeof(itf)};
    if (SetupDiEnumDeviceInterfaces(set, nullptr, &kInterface, 0, &itf)) {
        DWORD size = 0;
        SetupDiGetDeviceInterfaceDetailW(set, &itf, nullptr, 0, &size, nullptr);
        std::vector<BYTE> buffer(size);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buffer.data());
        detail->cbSize = sizeof(*detail);
        if (size && SetupDiGetDeviceInterfaceDetailW(set, &itf, detail, size, nullptr, nullptr))
            path = detail->DevicePath;
    }
    SetupDiDestroyDeviceInfoList(set);
    return path;
}

// DeviceIoControl on an overlapped handle. `cancel` (optional) aborts a pended request.
bool control(HANDLE device, HANDLE event, DWORD code, const void* in, DWORD inSize, void* out, DWORD outSize,
             HANDLE cancel = nullptr) {
    OVERLAPPED ov{};
    ov.hEvent = event;
    ResetEvent(event);
    DWORD got = 0;
    if (DeviceIoControl(device, code, const_cast<void*>(in), inSize, out, outSize, &got, &ov)) return true;
    if (GetLastError() != ERROR_IO_PENDING) return false;
    if (cancel) {
        HANDLE waits[] = {event, cancel};
        if (WaitForMultipleObjects(2, waits, FALSE, INFINITE) != WAIT_OBJECT_0) CancelIoEx(device, &ov);
    }
    return GetOverlappedResult(device, &ov, &got, TRUE);
}

// Physical source of each profile row, in the order of the default profile.
struct Source {
    const wchar_t* prefix; // start of the row label in the profile file
    unsigned bit;          // PadBit for buttons, 0 for the analog triggers
};
const Source kSources[kMappable] = {
    {L"A", PadBit::A},
    {L"B", PadBit::B},
    {L"X", PadBit::X},
    {L"Y", PadBit::Y},
    {L"L1", PadBit::LB},
    {L"R1", PadBit::RB},
    {L"L2", 0},
    {L"R2", 0},
    {L"Options", PadBit::Start},
    {L"Share", PadBit::Back},
    {L"L3", PadBit::LS},
    {L"R3", PadBit::RS},
    {L"D-pad ↑", PadBit::Up},
    {L"D-pad ↓", PadBit::Down},
    {L"D-pad ←", PadBit::Left},
    {L"D-pad →", PadBit::Right},
};
// Targets as named in the profile editor. Same order as the sources.
const wchar_t* const kTargets[kMappable] = {L"A",       L"B",         L"X",         L"Y",         L"LB", L"RB",
                                            L"LT",      L"RT",        L"Start",     L"Back",      L"LS", L"RS",
                                            L"DPad Up", L"DPad Down", L"DPad Left", L"DPad Right"};
enum Target { T_A, T_B, T_X, T_Y, T_LB, T_RB, T_LT, T_RT, T_START, T_BACK, T_LS, T_RS, T_UP, T_DOWN, T_LEFT, T_RIGHT };

// Trigger travel that counts as a press when a trigger drives a button.
constexpr unsigned char kTriggerPress = 40;

short flipY(short v) {
    return v == -32768 ? short(32767) : short(-v);
}

// Builds the HID report for the virtual pad from a physical reading and a mapping.
REDRETRO_GAMEPAD_REPORT buildReport(const PadInfo& pad, const Mapping& map) {
    bool on[kMappable] = {};
    unsigned char lt = 0, rt = 0;
    for (int s = 0; s < kMappable; ++s) {
        const int target = map[size_t(s)];
        if (target < 0) continue;
        const bool isTrigger = s == T_LT || s == T_RT;
        const unsigned char analog = s == T_LT ? pad.leftTrigger : pad.rightTrigger;
        const bool pressed = isTrigger ? analog >= kTriggerPress : (pad.buttons & kSources[s].bit) != 0;
        if (target == T_LT || target == T_RT) {
            // Keep analog travel when a trigger lands on a trigger, full pull for a button.
            unsigned char& out = target == T_LT ? lt : rt;
            out = std::max<unsigned char>(out, isTrigger ? analog : (pressed ? 255 : 0));
        } else if (pressed) {
            on[target] = true;
        }
    }
    REDRETRO_GAMEPAD_REPORT r{};
    r.ReportId = REDRETRO_INPUT_REPORT_ID;
    const std::pair<int, int> buttons[] = {{T_A, RRB_A},   {T_B, RRB_B},   {T_X, RRB_X},       {T_Y, RRB_Y},
                                           {T_LB, RRB_LB}, {T_RB, RRB_RB}, {T_BACK, RRB_BACK}, {T_START, RRB_START},
                                           {T_LS, RRB_LS}, {T_RS, RRB_RS}};
    for (auto [target, bit] : buttons)
        if (on[target]) r.Buttons |= USHORT(1u << bit);
    // Buttons with no row in the profile are passed through as they are.
    if (pad.buttons & PadBit::Guide) r.Buttons |= 1u << RRB_GUIDE;
    if (pad.buttons & PadBit::Share) r.Buttons |= 1u << RRB_SHARE;
    if (pad.buttons & PadBit::Touchpad) r.Buttons |= 1u << RRB_TOUCHPAD;
    if (pad.buttons & PadBit::Mute) r.Buttons |= 1u << RRB_MUTE;
    // Hat switch: 1 = north, then clockwise; opposite directions cancel out.
    const int dx = int(on[T_RIGHT]) - int(on[T_LEFT]), dy = int(on[T_DOWN]) - int(on[T_UP]);
    static const UCHAR hat[3][3] = {{8, 1, 2}, {7, 0, 3}, {6, 5, 4}}; // [dy+1][dx+1]
    r.Hat = hat[dy + 1][dx + 1];
    r.LeftX = pad.lx;
    r.LeftY = flipY(pad.ly); // HID axes grow downwards
    r.RightX = pad.rx;
    r.RightY = flipY(pad.ry);
    r.LeftTrigger = lt;
    r.RightTrigger = rt;
    return r;
}

// Runs a console tool hidden and returns its exit code (or -1).
int runHidden(std::wstring commandLine) {
    STARTUPINFOW si{sizeof(si)};
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si,
                        &pi))
        return -1;
    WaitForSingleObject(pi.hProcess, 60000);
    DWORD code = DWORD(-1);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return int(code);
}

std::wstring systemTool(const wchar_t* exe) {
    wchar_t dir[MAX_PATH]{};
    GetSystemDirectoryW(dir, MAX_PATH);
    return L"\"" + std::wstring(dir) + L"\\" + exe + L"\"";
}

// Trusts the test certificate on this machine so Windows accepts the test-signed driver.
bool trustCertificate(const std::wstring& cerPath) {
    std::ifstream in(std::filesystem::path(cerPath), std::ios::binary);
    const std::vector<char> der{std::istreambuf_iterator<char>(in), {}};
    if (der.empty()) return false;
    bool ok = true;
    for (const wchar_t* name : {L"Root", L"TrustedPublisher"}) {
        HCERTSTORE store = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, CERT_SYSTEM_STORE_LOCAL_MACHINE, name);
        if (!store) return false;
        ok &= CertAddEncodedCertificateToStore(store, X509_ASN_ENCODING, reinterpret_cast<const BYTE*>(der.data()),
                                               DWORD(der.size()), CERT_STORE_ADD_REPLACE_EXISTING, nullptr) != FALSE;
        CertCloseStore(store, 0);
    }
    return ok;
}

// Calls `fn(set, info)` for every device (present or not) whose hardware id is ours.
template <class Fn> void forEachOurDevice(Fn fn) {
    HDEVINFO set = SetupDiGetClassDevsW(nullptr, nullptr, nullptr, DIGCF_ALLCLASSES);
    if (set == INVALID_HANDLE_VALUE) return;
    SP_DEVINFO_DATA info{sizeof(info)};
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &info); ++i) {
        wchar_t ids[512]{};
        if (!SetupDiGetDeviceRegistryPropertyW(set, &info, SPDRP_HARDWAREID, nullptr, reinterpret_cast<BYTE*>(ids),
                                               sizeof(ids) - sizeof(wchar_t), nullptr))
            continue;
        for (const wchar_t* id = ids; *id; id += wcslen(id) + 1)
            if (_wcsicmp(id, kHardwareId) == 0) {
                fn(set, info);
                break;
            }
    }
    SetupDiDestroyDeviceInfoList(set);
}

// Creates the root-enumerated device node the INF binds to.
bool createDeviceNode() {
    HDEVINFO set = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_SYSTEM, nullptr);
    if (set == INVALID_HANDLE_VALUE) return false;
    SP_DEVINFO_DATA info{sizeof(info)};
    bool ok =
        SetupDiCreateDeviceInfoW(set, L"System", &GUID_DEVCLASS_SYSTEM, nullptr, nullptr, DICD_GENERATE_ID, &info);
    if (ok) {
        wchar_t ids[64]{};
        wcscpy_s(ids, kHardwareId); // REG_MULTI_SZ: the zeroed tail ends the list
        ok = SetupDiSetDeviceRegistryPropertyW(set, &info, SPDRP_HARDWAREID, reinterpret_cast<const BYTE*>(ids),
                                               DWORD((wcslen(ids) + 2) * sizeof(wchar_t))) &&
             SetupDiCallClassInstaller(DIF_REGISTERDEVICE, set, &info);
    }
    SetupDiDestroyDeviceInfoList(set);
    return ok;
}

} // namespace

DriverStatus driver_status() {
    DriverStatus s;
    s.installed = !interfacePath().empty();
    HKEY key{};
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control", 0, KEY_READ, &key) == ERROR_SUCCESS) {
        wchar_t options[1024]{};
        DWORD size = sizeof(options) - sizeof(wchar_t);
        if (RegQueryValueExW(key, L"SystemStartOptions", nullptr, nullptr, reinterpret_cast<BYTE*>(options), &size) ==
            ERROR_SUCCESS) {
            std::wstring text = options;
            std::transform(text.begin(), text.end(), text.begin(), ::towupper);
            s.testSigning = text.find(L"TESTSIGNING") != std::wstring::npos;
        }
        RegCloseKey(key);
    }
    return s;
}

std::wstring package_directory() {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    return (std::filesystem::path(exe).parent_path() / L"driver").wstring();
}

bool request_setup(bool install) {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    SHELLEXECUTEINFOW sei{sizeof(sei)};
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas"; // UAC prompt
    sei.lpFile = exe;
    sei.lpParameters = install ? L"--driver-install" : L"--driver-remove";
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei)) return false;
    if (sei.hProcess) {
        WaitForSingleObject(sei.hProcess, 120000);
        CloseHandle(sei.hProcess);
    }
    return true;
}

int run_setup(bool install) {
    const std::filesystem::path dir = package_directory();
    BOOL reboot = FALSE;
    if (!install) {
        forEachOurDevice([&](HDEVINFO set, SP_DEVINFO_DATA& info) {
            BOOL r = FALSE;
            DiUninstallDevice(nullptr, set, &info, 0, &r);
            reboot |= r;
        });
        const std::wstring inf = (dir / L"RedretroVhid.inf").wstring();
        BOOL r = FALSE;
        DiUninstallDriverW(nullptr, inf.c_str(), 0, &r); // removes the package from the driver store
        return (reboot || r) ? 3 : 0;
    }
    const std::wstring inf = (dir / L"RedretroVhid.inf").wstring();
    if (!std::filesystem::exists(inf)) return 1;
    if (!trustCertificate((dir / L"RedretroTest.cer").wstring())) return 1;
    // Test-signed kernel drivers only load with test signing on (and Secure Boot off).
    bool needReboot = false;
    if (!driver_status().testSigning) {
        if (runHidden(systemTool(L"bcdedit.exe") + L" /set testsigning on") != 0) return 1;
        needReboot = true;
    }
    bool exists = false;
    forEachOurDevice([&](HDEVINFO, SP_DEVINFO_DATA&) { exists = true; });
    if (!exists && !createDeviceNode()) return 1;
    if (!UpdateDriverForPlugAndPlayDevicesW(nullptr, kHardwareId, inf.c_str(), INSTALLFLAG_FORCE, &reboot)) {
        // Without test signing active yet the driver cannot start; it will after the reboot.
        if (!needReboot) return 1;
    }
    return (needReboot || reboot) ? 3 : 0;
}

Mapping identity_mapping() {
    Mapping m{};
    for (int i = 0; i < kMappable; ++i) m[size_t(i)] = i;
    return m;
}

Mapping mapping_from_profile(const Profile& profile) {
    Mapping m = identity_mapping();
    for (const auto& row : profile.mappings) {
        // Rows are matched by the start of their label ("A / Cross", "L2 / LT", "D-pad ↑"...).
        int source = -1;
        for (int s = 0; s < kMappable && source < 0; ++s) {
            const std::wstring prefix = kSources[s].prefix;
            if (row.source.compare(0, prefix.size(), prefix) == 0 &&
                (row.source.size() == prefix.size() || row.source[prefix.size()] == L' '))
                source = s;
        }
        if (source < 0) continue;
        int target = -1;
        for (int t = 0; t < kMappable; ++t)
            if (row.target == kTargets[t]) target = t;
        m[size_t(source)] = target; // "None" and unknown names disable the source
    }
    return m;
}

bool Feeder::start() {
    if (running_) return true;
    const std::wstring path = interfacePath();
    if (path.empty()) {
        lastError_ = ERROR_FILE_NOT_FOUND;
        return false;
    }
    device_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED,
                          nullptr);
    if (device_ == INVALID_HANDLE_VALUE) {
        lastError_ = GetLastError();
        return false;
    }
    HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ULONG version = 0, slot = 0;
    const bool ok = control(device_, event, IOCTL_REDRETRO_GET_VERSION, nullptr, 0, &version, sizeof(version)) &&
                    version == REDRETRO_PROTOCOL_VERSION &&
                    control(device_, event, IOCTL_REDRETRO_PLUGIN, &slot, sizeof(slot), nullptr, 0);
    lastError_ = ok ? 0 : (version && version != REDRETRO_PROTOCOL_VERSION ? ERROR_REVISION_MISMATCH : GetLastError());
    CloseHandle(event);
    if (!ok) {
        CloseHandle(device_);
        device_ = INVALID_HANDLE_VALUE;
        return false;
    }
    stopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    running_ = true;
    input_ = std::thread(&Feeder::inputLoop, this);
    rumble_ = std::thread(&Feeder::rumbleLoop, this);
    return true;
}

void Feeder::stop() {
    if (!running_) return;
    running_ = false;
    SetEvent(stopEvent_);
    input_.join();
    rumble_.join();
    // Closing the handle unplugs the virtual pad (the driver cleans up per handle).
    CloseHandle(device_);
    device_ = INVALID_HANDLE_VALUE;
    CloseHandle(stopEvent_);
    stopEvent_ = nullptr;
}

void Feeder::setSource(const std::wstring& id) {
    std::lock_guard lock(lock_);
    source_ = id;
}

void Feeder::setMapping(const Mapping& mapping) {
    std::lock_guard lock(lock_);
    mapping_ = mapping;
}

std::wstring Feeder::sourceId() {
    std::lock_guard lock(lock_);
    return source_;
}

void Feeder::inputLoop() {
    // A 4 ms high-resolution timer: the default Windows tick (15.6 ms) adds visible lag.
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
    LARGE_INTEGER due{};
    due.QuadPart = -40000; // 4 ms, in 100 ns units
    SetWaitableTimer(timer, &due, 4, nullptr, nullptr, FALSE);
    HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    REDRETRO_SUBMIT last{};
    ULONGLONG lastSent = 0;
    HANDLE waits[] = {stopEvent_, timer};
    while (WaitForMultipleObjects(2, waits, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) {
        PadInfo pad;
        const std::wstring id = sourceId();
        if (id.empty() || !read_pad(id, pad)) pad = PadInfo{}; // released state while the pad is gone
        Mapping map;
        {
            std::lock_guard lock(lock_);
            map = mapping_;
        }
        REDRETRO_SUBMIT submit{};
        submit.Slot = 0;
        submit.Report = buildReport(pad, map);
        // Only send changes, plus a refresh twice a second.
        const ULONGLONG now = GetTickCount64();
        if (memcmp(&submit, &last, sizeof(submit)) == 0 && now - lastSent < 500) continue;
        if (control(device_, event, IOCTL_REDRETRO_SUBMIT_REPORT, &submit, sizeof(submit), nullptr, 0)) {
            last = submit;
            lastSent = now;
        }
    }
    CloseHandle(event);
    CloseHandle(timer);
}

void Feeder::rumbleLoop() {
    HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ULONG slot = 0;
    while (running_) {
        REDRETRO_RUMBLE rumble{};
        if (!control(device_, event, IOCTL_REDRETRO_WAIT_RUMBLE, &slot, sizeof(slot), &rumble, sizeof(rumble),
                     stopEvent_)) {
            if (WaitForSingleObject(stopEvent_, 50) == WAIT_OBJECT_0) break;
            continue;
        }
        const std::wstring id = sourceId();
        if (!id.empty()) rumble_pad(id, std::max(rumble.Strong, rumble.Weak) * 100 / 255);
    }
    CloseHandle(event);
}

} // namespace vpad
