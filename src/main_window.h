// Main window of the app (see main_window.cpp).
#pragma once
#include <QMainWindow>
#include <QAbstractNativeEventFilter>
#include <QTimer>
#include <QFutureWatcher>
#include <QHash>
#include <QSet>
#include <QVector>
#include "redretro.h"
#include "virtual_pad.h"
class QStackedWidget;
class QListWidget;
class QTableWidget;
class QComboBox;
class QLabel;
class QPushButton;
class QLineEdit;
class QCheckBox;
class QProgressBar;
class QSlider;
class QScreen;
class QSystemTrayIcon;
class ControllerArt;
class GameToast;
class StickScope;
class MainWindow;
class HotkeyFilter final : public QAbstractNativeEventFilter {
public:
    MainWindow* owner{};
    bool nativeEventFilter(const QByteArray&, void*, qintptr*) override;
};
class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;
    void showFromTray();
    void openGameEditor();

protected:
    void closeEvent(QCloseEvent*) override;

private:
    QString t(const char* pt, const char* en) const;
    void buildUi();
    QWidget* dashboardPage();
    QWidget* libraryPage();
    QWidget* profilesPage();
    QWidget* controllersPage();
    QWidget* settingsPage();
    void navigate(int index);
    void notify(const QString& message);
    void scanGames();
    void rebuildLibrary();
    void addGame();
    void selectGame(const QString& key);
    void launchGame();
    void loadProfile();
    void saveProfile();
    bool leaveProfile();
    void exportProfile();
    void importProfile();
    void refreshDevices();
    void pollInput();
    void refreshForeground();
    void previewToast();
    void showGameToast(const QString& title, QScreen* screen);
    int selectedModel() const;
    QString modelName() const;
    void setStartup(bool enabled);
    QWidget* sidebar_{};
    QStackedWidget* pages_{};
    QLabel* pageTitle_{};
    QLabel* pageHint_{};
    QLabel* notice_{};
    QVector<QPushButton*> nav_;
    QSystemTrayIcon* tray_{};
    GameToast* popup_{};
    QLabel* gameCount_{};
    QLabel* deviceCount_{};
    QLabel* session_{};
    QLabel* homeDevice_{};
    QLabel* hotkeyStatus_{};
    QListWidget* recent_{};
    QListWidget* library_{};
    QLineEdit* search_{};
    QComboBox* storeFilter_{};
    QLabel* selectedTitle_{};
    QLabel* selectedInfo_{};
    QPushButton* launch_{};
    QPushButton* favorite_{};
    QPushButton* scanButton_{};
    QComboBox* profileGame_{};
    QTableWidget* mapping_{};
    QLabel* profileStatus_{};
    bool dirty_{};
    bool loadingProfile_{};
    ControllerArt* homeArt_{};
    ControllerArt* deviceArt_{};
    QComboBox* model_{};
    QComboBox* device_{};
    QLabel* deviceInfo_{};
    QLabel* inputInfo_{};
    QProgressBar* lt_{};
    QProgressBar* rt_{};
    StickScope* left_{};
    StickScope* right_{};
    QVector<QLabel*> buttonLeds_;
    QSlider* rumble_{};
    QSlider* deadzone_{};
    QTimer deviceTimer_, inputTimer_, foregroundTimer_, noticeTimer_;
    HotkeyFilter hotkey_;
    bool hotkeyRegistered_{};
    bool quitting_{};
    bool english_{};
    QFutureWatcher<std::vector<GameInfo>> scan_;
    QHash<QString, GameInfo> games_;
    QString selected_;
    QString sessionKey_;
    QSet<QString> favorites_;
    QSet<DWORD> notified_;
    std::vector<PadInfo> pads_;
    Profile profile_;

    // Virtual gamepad (driver/RedretroVhid): status line, on/off switch and the feeder thread.
    void refreshDriver();
    void setVirtualPad(bool on);
    void applySessionMapping();
    QLabel* driverStatus_{};
    QCheckBox* virtualPad_{};
    QPushButton* driverInstall_{};
    QPushButton* driverRemove_{};
    vpad::Feeder feeder_;
};
