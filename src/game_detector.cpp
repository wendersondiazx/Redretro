// Game discovery: the window in focus, running processes and the Steam / Epic libraries on disk.
#include "redretro.h"
#include <tlhelp32.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <regex>
#include <unordered_set>
#include <cwctype>
#include <shlobj.h>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

static std::wstring base_name(const std::wstring& path) {
    const auto p = path.find_last_of(L"\\/");
    return p == std::wstring::npos ? path : path.substr(p + 1);
}
static std::wstring fold(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return s;
}
static std::wstring env(const wchar_t* name) {
    DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
    if (!n) return {};
    std::wstring v(n, L'\0');
    GetEnvironmentVariableW(name, v.data(), n);
    if (!v.empty() && v.back() == L'\0') v.pop_back();
    return v;
}
static std::wstring reg_string(HKEY root, const wchar_t* key, const wchar_t* name) {
    wchar_t value[2048]{};
    DWORD bytes = sizeof(value), type = 0;
    if (RegGetValueW(root, key, name, RRF_RT_REG_SZ, &type, value, &bytes) != ERROR_SUCCESS) return {};
    return value;
}
static std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring r(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), r.data(), n);
    return r;
}
static std::wstring acf_value(const std::string& text, const char* key) {
    std::regex re(std::string("\\\"") + key + "\\\"\\s+\\\"([^\\\"]+)\\\"", std::regex::icase);
    std::smatch m;
    return std::regex_search(text, m, re) ? utf8_to_wide(m[1].str()) : std::wstring{};
}
static std::vector<std::filesystem::path> steam_libraries() {
    std::vector<std::filesystem::path> roots;
    std::wstring steam = reg_string(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath");
    if (steam.empty()) steam = reg_string(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath");
    if (steam.empty()) {
        auto pf = env(L"ProgramFiles(x86)");
        if (pf.empty()) pf = env(L"ProgramFiles");
        steam = pf + L"\\Steam";
    }
    if (steam.empty()) return roots;
    roots.emplace_back(steam);
    auto vdf = std::filesystem::path(steam) / L"steamapps" / L"libraryfolders.vdf";
    std::ifstream in(vdf);
    std::string contents((std::istreambuf_iterator<char>(in)), {});
    std::regex pathRe("\\\"path\\\"\\s+\\\"([^\\\"]+)\\\"", std::regex::icase);
    for (std::sregex_iterator i(contents.begin(), contents.end(), pathRe), e; i != e; ++i) {
        auto s = (*i)[1].str();
        std::replace(s.begin(), s.end(), char(92), '/');
        roots.emplace_back(utf8_to_wide(s));
    }
    std::vector<std::filesystem::path> unique;
    std::unordered_set<std::wstring> seen;
    for (auto& p : roots) {
        std::error_code ec;
        auto c = std::filesystem::weakly_canonical(p, ec);
        if (!ec && seen.insert(fold(c.wstring())).second) unique.push_back(c);
    }
    return unique;
}
std::vector<GameInfo> running_games() {
    std::vector<GameInfo> result;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return result;
    PROCESSENTRY32W e{sizeof(e)};
    if (Process32FirstW(snap, &e)) do {
            if (e.th32ProcessID <= 4) continue;
            HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID);
            if (!p) continue;
            wchar_t path[32768]{};
            DWORD n = static_cast<DWORD>(std::size(path));
            if (QueryFullProcessImageNameW(p, 0, path, &n)) result.push_back({e.th32ProcessID, base_name(path), path});
            CloseHandle(p);
        } while (Process32NextW(snap, &e));
    CloseHandle(snap);
    return result;
}
std::optional<GameInfo> foreground_game() {
    HWND w = GetForegroundWindow();
    if (!w) return {};
    DWORD pid{};
    GetWindowThreadProcessId(w, &pid);
    if (pid == GetCurrentProcessId()) return {};
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return {};
    wchar_t path[32768]{};
    DWORD n = static_cast<DWORD>(std::size(path));
    const bool ok = QueryFullProcessImageNameW(p, 0, path, &n) != FALSE;
    CloseHandle(p);
    return ok ? std::optional<GameInfo>(GameInfo{pid, base_name(path), path}) : std::nullopt;
}

std::vector<GameInfo> installed_games() {
    std::vector<GameInfo> result;
    std::unordered_set<std::wstring> seen;
    for (const auto& library : steam_libraries()) {
        const auto apps = library / L"steamapps";
        std::error_code ec;
        if (!std::filesystem::exists(apps, ec)) continue;
        for (std::filesystem::directory_iterator it(apps, ec), end; it != end; it.increment(ec)) {
            if (ec) {
                ec.clear();
                continue;
            }
            const auto file = it->path();
            const auto fn = file.filename().wstring();
            if (fn.rfind(L"appmanifest_", 0) != 0 || file.extension() != L".acf") continue;
            std::ifstream manifest(file);
            std::string data((std::istreambuf_iterator<char>(manifest)), {});
            const auto gameName = acf_value(data, "name"), installDir = acf_value(data, "installdir");
            if (gameName.empty() || installDir.empty()) continue;
            const auto folder = apps / L"common" / installDir;
            if (!std::filesystem::exists(folder, ec)) continue;
            std::vector<std::pair<std::filesystem::path, uintmax_t>> candidates;
            for (std::filesystem::recursive_directory_iterator
                     x(folder, std::filesystem::directory_options::skip_permission_denied, ec),
                 last;
                 x != last && candidates.size() < 256; x.increment(ec)) {
                if (ec) {
                    ec.clear();
                    continue;
                }
                if (x.depth() > 3) {
                    x.disable_recursion_pending();
                    continue;
                }
                if (!x->is_regular_file(ec) || ec) continue;
                auto path = x->path();
                if (_wcsicmp(path.extension().c_str(), L".exe") != 0) continue;
                auto rel = fold(path.lexically_relative(folder).wstring());
                if (rel.find(L"redist") != std::wstring::npos || rel.find(L"support") != std::wstring::npos ||
                    rel.find(L"easyanticheat") != std::wstring::npos ||
                    rel.find(L"_commonredist") != std::wstring::npos)
                    continue;
                auto stem = fold(path.stem().wstring());
                if (stem.find(L"unins") == 0 || stem.find(L"crash") != std::wstring::npos ||
                    stem.find(L"helper") != std::wstring::npos || stem.find(L"setup") != std::wstring::npos)
                    continue;
                candidates.push_back({path, std::filesystem::file_size(path, ec)});
                ec.clear();
            }
            if (candidates.empty()) continue;
            const auto expected = fold(installDir);
            std::sort(candidates.begin(), candidates.end(), [&](const auto& a, const auto& b) {
                auto score = [&](const auto& v) {
                    auto stem = fold(v.first.stem().wstring());
                    return (stem == expected ? 1000000000000ull : 0ull) +
                           std::min<uintmax_t>(v.second, 999999999999ull);
                };
                return score(a) > score(b);
            });
            auto full = std::filesystem::weakly_canonical(candidates.front().first, ec).wstring();
            if (ec || !seen.insert(fold(full)).second) continue;
            const auto appId = acf_value(data, "appid");
            const bool validId = !appId.empty() && std::all_of(appId.begin(), appId.end(),
                                                               [](wchar_t c) { return c >= L'0' && c <= L'9'; });
            result.push_back(
                {0, gameName, full, L"Steam", validId ? L"steam://rungameid/" + appId : L"", folder.wstring()});
        }
    }
    // Epic Games Launcher manifests: each .item records the installation root and launch executable.
    std::vector<std::filesystem::path> epicRoots;
    auto programData = env(L"ProgramData");
    if (!programData.empty()) epicRoots.emplace_back(programData + L"\\Epic\\EpicGamesLauncher\\Data\\Manifests");
    auto local = env(L"LOCALAPPDATA");
    if (!local.empty()) epicRoots.emplace_back(local + L"\\EpicGamesLauncher\\Saved\\Manifests");
    for (const auto& root : epicRoots) {
        std::error_code ec;
        if (!std::filesystem::exists(root, ec)) continue;
        for (std::filesystem::directory_iterator it(root, ec), end; it != end; it.increment(ec)) {
            if (ec) {
                ec.clear();
                continue;
            }
            if (it->path().extension() != L".item") continue;
            QFile file(QString::fromStdWString(it->path().wstring()));
            if (!file.open(QIODevice::ReadOnly)) continue;
            const auto doc = QJsonDocument::fromJson(file.readAll());
            if (!doc.isObject()) continue;
            const auto obj = doc.object();
            const auto name = obj.value("DisplayName").toString(), install = obj.value("InstallLocation").toString(),
                       exe = obj.value("LaunchExecutable").toString();
            if (name.isEmpty() || install.isEmpty() || exe.isEmpty() || obj.value("bIsIncompleteInstall").toBool())
                continue;
            const auto path = std::filesystem::path(install.toStdWString()) / exe.toStdWString();
            if (!std::filesystem::is_regular_file(path, ec) || ec) {
                ec.clear();
                continue;
            }
            const auto full = std::filesystem::weakly_canonical(path, ec).wstring();
            if (ec || !seen.insert(fold(full)).second) continue;
            const auto app = obj.value("AppName").toString();
            const auto ns = obj.value("CatalogNamespace").toString();
            const auto catalog = obj.value("CatalogItemId").toString();
            QString uri;
            if (!app.isEmpty()) {
                const auto identity = (!ns.isEmpty() && !catalog.isEmpty()) ? ns + ":" + catalog + ":" + app : app;
                uri = "com.epicgames.launcher://apps/" + QString::fromLatin1(QUrl::toPercentEncoding(identity)) +
                      "?action=launch&silent=true";
            }
            result.push_back({0, name.toStdWString(), full, L"Epic", uri.toStdWString(), install.toStdWString()});
        }
    }
    std::sort(result.begin(), result.end(),
              [](const auto& a, const auto& b) { return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0; });
    return result;
}
