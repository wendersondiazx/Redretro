#pragma once
// Feeds the Redretro virtual gamepad (driver/RedretroVhid) from a physical controller.
//
// The app reads the real pad, applies the button mapping of the game in focus and sends
// the result to the driver about 250 times per second. Games see a normal HID gamepad.
// Rumble sent by a game to the virtual pad is forwarded back to the physical one.
#include <windows.h>
#include <array>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include "redretro.h"

namespace vpad {

// What the settings page shows about the driver.
struct DriverStatus {
    bool installed{};   // the virtual device exists and its interface is up
    bool testSigning{}; // Windows booted with test signing (needed for the test-signed build)
};
DriverStatus driver_status();

// Folder with RedretroVhid.inf/.sys/.cat and RedretroTest.cer, next to Redretro.exe.
std::wstring package_directory();

// Starts an elevated copy of Redretro.exe that runs run_setup(). Returns false if the
// user declined the UAC prompt or the process could not start.
bool request_setup(bool install);

// Runs inside the elevated process (Redretro.exe --driver-install / --driver-remove).
// Returns a process exit code: 0 ok, 1 failed, 3 ok but a reboot is needed.
int run_setup(bool install);

// Number of profile rows the feeder understands (A..Y, LB, RB, LT, RT, Start, Back, LS, RS, D-pad).
constexpr int kMappable = 16;
// For each physical source in that order, the index of the virtual target, or -1 for "None".
using Mapping = std::array<int, kMappable>;
Mapping identity_mapping();
Mapping mapping_from_profile(const Profile& profile);

class Feeder {
public:
    ~Feeder() { stop(); }
    // Opens the driver and plugs in virtual pad slot 0. False when the driver is missing.
    bool start();
    void stop();
    bool running() const { return running_; }
    // Physical pad to read (an id from controllers()). Empty: the first connected pad.
    void setSource(const std::wstring& id);
    void setMapping(const Mapping& mapping);
    // Last Win32 error from start(), for the status line.
    DWORD lastError() const { return lastError_; }

private:
    void inputLoop();
    void rumbleLoop();
    std::wstring sourceId();

    HANDLE device_{INVALID_HANDLE_VALUE};
    HANDLE stopEvent_{};
    std::thread input_, rumble_;
    std::atomic_bool running_{false};
    std::mutex lock_; // guards source_ and mapping_
    std::wstring source_;
    Mapping mapping_ = identity_mapping();
    DWORD lastError_{};
};

} // namespace vpad
