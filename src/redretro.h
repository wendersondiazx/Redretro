// Core types and the platform layer shared by the UI: games, profiles and controllers.
#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <optional>

struct GameInfo {
    DWORD pid{};
    std::wstring name;
    std::wstring executable;
    std::wstring source{L"Manual"};
    std::wstring launchUri;
    std::wstring installDirectory;
};
struct Mapping {
    std::wstring source;
    std::wstring target;
};
struct Profile {
    std::wstring game;
    std::vector<Mapping> mappings;
};
// Buttons use the XInput bit layout plus the PadBit extensions in controller_art.h.
struct PadInfo {
    bool connected{};
    bool playstation{};
    unsigned index{};
    std::wstring name;
    unsigned buttons{};
    unsigned char leftTrigger{};
    unsigned char rightTrigger{};
    int model{};
    short lx{}, ly{}, rx{}, ry{};
    int batteryPercent{-1};
    bool supportsInput{true};
    std::wstring id;
    bool bluetooth{};
};

std::optional<GameInfo> foreground_game();
std::vector<GameInfo> running_games();
std::vector<GameInfo> installed_games();
Profile load_profile(const std::wstring& game);
bool save_profile(const Profile& profile);
std::wstring profile_directory();
std::vector<PadInfo> controllers();
// Fresh input for one pad from controllers(); false when it has no readable input right now.
bool read_pad(const std::wstring& id, PadInfo& out);
// Rumble at 0..100 % (XInput pads, and DualShock 4 / DualSense over USB).
bool rumble_pad(const std::wstring& id, int percent);
