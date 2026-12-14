// Entry point: single instance, splash screen, tray start, and the command-line helpers
// (--render-art for previews, --driver-install / --driver-remove for the elevated driver setup).
#include "main_window.h"
#include "controller_art.h"
#include "virtual_pad.h"
#include <QDir>
#include <QApplication>
#include <QScreen>
#include <QGuiApplication>
#include <QFontDatabase>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QVariantAnimation>
#include <QVBoxLayout>
#include <QLabel>
#include <QGraphicsOpacityEffect>
#include <QPropertyAnimation>
#include <QEasingCurve>
#include <windows.h>
#include <QMessageBox>
#include <QWinEventNotifier>
#include <QIcon>
#include <shobjidl.h>

namespace {
constexpr wchar_t kInstanceMutex[] = L"Local\\WendersonDias.Redretro.Instance";
constexpr wchar_t kActivationEvent[] = L"Local\\WendersonDias.Redretro.Activate";
constexpr wchar_t kWindowProperty[] = L"WendersonDias.Redretro.MainWindow";
struct WinHandle {
    HANDLE value = nullptr;
    ~WinHandle() {
        if (value) CloseHandle(value);
    }
};
BOOL CALLBACK allowExistingForeground(HWND hwnd, LPARAM) {
    if (GetPropW(hwnd, kWindowProperty)) {
        DWORD processId = 0;
        GetWindowThreadProcessId(hwnd, &processId);
        AllowSetForegroundWindow(processId);
        return FALSE;
    }
    return TRUE;
}
} // namespace

class Splash final : public QWidget {
public:
    Splash() {
        setWindowFlags(Qt::SplashScreen | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
        setAttribute(Qt::WA_TranslucentBackground);
        setFixedSize(440, 310);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(30, 20, 30, 24);
        layout->setSpacing(8);
        auto* logo = new QLabel;
        logo->setAlignment(Qt::AlignCenter);
        logo->setPixmap(QPixmap(":/art/logo.png").scaled(158, 158, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        layout->addWidget(logo);
        auto* slogan = new QLabel("PLAY YOUR WAY  ·  JOGUE DO SEU JEITO");
        slogan->setAlignment(Qt::AlignCenter);
        slogan->setStyleSheet("color:#9AA8C2;font:700 10px 'Segoe UI';letter-spacing:2px;");
        layout->addWidget(slogan);
        layout->addStretch();
        auto* status = new QLabel("REDRETRO 26.12.0  ·  Preparando seu espaço de jogo…");
        status->setAlignment(Qt::AlignCenter);
        status->setStyleSheet("color:#A9B6CE;font:500 12px 'Segoe UI';");
        layout->addWidget(status);
        auto* effect = new QGraphicsOpacityEffect(this);
        setGraphicsEffect(effect);
        auto* fade = new QPropertyAnimation(effect, "opacity", this);
        fade->setDuration(420);
        fade->setStartValue(0.0);
        fade->setEndValue(1.0);
        fade->setEasingCurve(QEasingCurve::OutCubic);
        fade->start(QAbstractAnimation::DeleteWhenStopped);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QLinearGradient g(0, 0, width(), height());
        g.setColorAt(0, QColor("#28151B"));
        g.setColorAt(1, QColor("#0B0D12"));
        p.setBrush(g);
        p.setPen(QPen(QColor("#81313F"), 1.2));
        p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 24, 24);
    }
};

int main(int argc, char** argv) {
    SetCurrentProcessExplicitAppUserModelID(L"WendersonDias.Redretro");
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    // Developer aid: renders every controller (idle and pressed) to PNG files and exits.
    if (const int at = int(app.arguments().indexOf("--render-art")); at > 0 && at + 1 < app.arguments().size()) {
        const QDir out(app.arguments().at(at + 1));
        out.mkpath(".");
        ControllerState pressed;
        pressed.buttons = PadBit::A | PadBit::Y | PadBit::Right | PadBit::LB | PadBit::RS | PadBit::Guide |
                          PadBit::Start | PadBit::Touchpad;
        pressed.lt = .65f;
        pressed.rt = 1.f;
        pressed.lx = -.8f;
        pressed.ly = .5f;
        pressed.rx = .3f;
        pressed.ry = -.9f;
        for (int m = 1; m <= 5; ++m) {
            ControllerArt::render(m, {}, QSize(1100, 820), false)
                .save(out.filePath(QString("model%1_idle.png").arg(m)));
            ControllerArt::render(m, pressed, QSize(1100, 820), true)
                .save(out.filePath(QString("model%1_live.png").arg(m)));
        }
        return 0;
    }
    // Elevated helper started by the settings page (see vpad::request_setup).
    if (app.arguments().contains("--driver-install")) return vpad::run_setup(true);
    if (app.arguments().contains("--driver-remove")) return vpad::run_setup(false);
    // The event is created first so simultaneous launches cannot lose activation.
    WinHandle activation{CreateEventW(nullptr, FALSE, FALSE, kActivationEvent)};
    WinHandle singleInstance{CreateMutexW(nullptr, FALSE, kInstanceMutex)};
    const DWORD mutexResult = GetLastError();
    if (!activation.value || !singleInstance.value) {
        QMessageBox::critical(nullptr, "Redretro", "Não foi possível iniciar a sessão do Redretro.");
        return 1;
    }
    if (mutexResult == ERROR_ALREADY_EXISTS) {
        if (!app.arguments().contains("--background")) {
            EnumWindows(allowExistingForeground, 0);
            SetEvent(activation.value);
        }
        return 0;
    }
    QCoreApplication::setOrganizationName("Wenderson Dias");
    QCoreApplication::setApplicationName("Redretro");
    QCoreApplication::setApplicationVersion("26.12.0");
    app.setApplicationDisplayName("Redretro");
    app.setWindowIcon(QIcon(":/art/app-icon.png"));
    app.setStyle("Fusion");
    const bool background = app.arguments().contains("--background");
    Splash splash;
    if (const auto* s = QGuiApplication::primaryScreen())
        splash.move(s->availableGeometry().center() - splash.rect().center());
    if (!background) {
        splash.show();
        app.processEvents();
    }
    MainWindow window;
    window.setWindowIcon(app.windowIcon());
    const HWND hwnd = reinterpret_cast<HWND>(window.winId());
    SetPropW(hwnd, kWindowProperty, reinterpret_cast<HANDLE>(1));
    QWinEventNotifier activationNotifier(activation.value);
    QObject::connect(&activationNotifier, &QWinEventNotifier::activated, &window, [&window] {
        window.showNormal();
        window.raise();
        window.activateWindow();
        SetForegroundWindow(reinterpret_cast<HWND>(window.winId()));
    });
    const auto* screen = QGuiApplication::primaryScreen();
    if (screen) {
        const auto area = screen->availableGeometry();
        const int width = qBound(qMin(920, area.width() - 36), int(area.width() * 0.93), 1680);
        const int height = qBound(qMin(620, area.height() - 36), int(area.height() * 0.92), 1100);
        window.setMinimumSize(qMin(920, area.width() - 36), qMin(620, area.height() - 36));
        window.resize(width, height);
        window.move(area.center() - window.rect().center());
    }
    if (background)
        splash.close();
    else
        QTimer::singleShot(700, &window, [&window, &splash] {
            window.show();
            splash.close();
        });
    const int exitCode = app.exec();
    RemovePropW(hwnd, kWindowProperty);
    return exitCode;
}
