// Per-game button profiles, stored as UTF-8 text in %APPDATA%\Redretro\profiles.
#include "redretro.h"
#include <shlobj.h>
#include <filesystem>
#include <QFile>
#include <QSaveFile>
#include <QString>
#include <QStringList>

std::wstring profile_directory() {
    PWSTR path{};
    std::wstring result = L".\\profiles";
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &path))) {
        result = std::wstring(path) + L"\\Redretro\\profiles";
        CoTaskMemFree(path);
    }
    std::error_code ec;
    std::filesystem::create_directories(result, ec);
    return result;
}
static std::wstring safe_name(std::wstring name) {
    for (auto& c : name)
        if (c == L'\\' || c == L'/' || c == L':' || c == L'*' || c == L'?' || c == L'"' || c == L'<' || c == L'>' ||
            c == L'|')
            c = L'_';
    return name;
}
static QString profile_path(const std::wstring& game) {
    return QString::fromStdWString(
        (std::filesystem::path(profile_directory()) / (safe_name(game) + L".ini")).wstring());
}
Profile load_profile(const std::wstring& game) {
    Profile p{game,
              {{L"A / Cross", L"A"},
               {L"B / Circle", L"B"},
               {L"X / Square", L"X"},
               {L"Y / Triangle", L"Y"},
               {L"L1 / LB", L"LB"},
               {L"R1 / RB", L"RB"},
               {L"L2 / LT", L"LT"},
               {L"R2 / RT", L"RT"},
               {L"Options / Menu", L"Start"},
               {L"Share / View", L"Back"},
               {L"L3 / LS", L"LS"},
               {L"R3 / RS", L"RS"},
               {L"D-pad ↑", L"DPad Up"},
               {L"D-pad ↓", L"DPad Down"},
               {L"D-pad ←", L"DPad Left"},
               {L"D-pad →", L"DPad Right"}}};
    QFile in(profile_path(game));
    if (!in.open(QIODevice::ReadOnly | QIODevice::Text)) return p;
    // Two lines per mapping (source, target), UTF-8. Older ASCII profiles read the same way.
    const QStringList lines = QString::fromUtf8(in.readAll()).split('\n');
    std::vector<Mapping> loaded;
    for (int i = 0; i + 1 < lines.size(); i += 2) {
        const QString source = lines[i].trimmed(), target = lines[i + 1].trimmed();
        if (!source.isEmpty()) loaded.push_back({source.toStdWString(), target.toStdWString()});
    }
    if (!loaded.empty()) p.mappings = loaded;
    return p;
}
bool save_profile(const Profile& profile) {
    QSaveFile out(profile_path(profile.game));
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
    QString text;
    for (const auto& m : profile.mappings)
        text += QString::fromStdWString(m.source) + '\n' + QString::fromStdWString(m.target) + '\n';
    return out.write(text.toUtf8()) >= 0 && out.commit();
}
