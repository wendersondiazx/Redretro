// Small always-on-top card shown over a game when Redretro recognises it.
#include "game_toast.h"
#include <QApplication>
#include <QGuiApplication>
#include <QScreen>
#include <QPainter>
#include <QPainterPath>
#include <QFontMetrics>
#include <QEasingCurve>
#include <algorithm>
#include <windows.h>

GameToast::GameToast(QWidget* parent)
    : QWidget(parent), mark_(":/art/app-icon.png"), fade_(this, "windowOpacity", this) {
    setObjectName("GameToast");
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus |
                   Qt::WindowTransparentForInput);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    setFixedSize(356, 88);
    hideTimer_.setSingleShot(true);
    connect(&hideTimer_, &QTimer::timeout, this, &GameToast::dismiss);
    connect(&fade_, &QPropertyAnimation::finished, this, [this] {
        if (fadingOut_) hide();
    });
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE,
                      GetWindowLongPtrW(hwnd, GWL_EXSTYLE) | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW);
}

void GameToast::showToast(const QString& title, const QString& detail, QScreen* screen, int durationMs, int corner) {
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (!screen) return;
    hideTimer_.stop();
    fade_.stop();
    fadingOut_ = false;
    title_ = title;
    detail_ = detail;
    const QRect area = screen->availableGeometry();
    const int margin = 20;
    const bool left = corner == 2 || corner == 3;
    const bool bottom = corner == 1 || corner == 3;
    // Qt coordinates remain logical pixels on every monitor, including mixed DPI.
    move(left ? area.left() + margin : area.right() - width() - margin + 1,
         bottom ? area.bottom() - height() - margin + 1 : area.top() + margin);
    update();
    setWindowOpacity(0.0);
    show();
    SetWindowPos(reinterpret_cast<HWND>(winId()), HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    fade_.setDuration(180);
    fade_.setStartValue(0.0);
    fade_.setEndValue(1.0);
    fade_.setEasingCurve(QEasingCurve::OutCubic);
    fade_.start();
    hideTimer_.start(std::clamp(durationMs, 1200, 10000));
}

void GameToast::dismiss() {
    hideTimer_.stop();
    fade_.stop();
    fadingOut_ = true;
    fade_.setDuration(220);
    fade_.setStartValue(windowOpacity());
    fade_.setEndValue(0.0);
    fade_.start();
}

void GameToast::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRectF panel = QRectF(rect()).adjusted(2, 2, -2, -2);
    p.setPen(QPen(QColor(105, 44, 57), 1));
    QLinearGradient bg(panel.topLeft(), panel.bottomRight());
    bg.setColorAt(0, QColor(35, 20, 29, 248));
    bg.setColorAt(1, QColor(15, 17, 24, 248));
    p.setBrush(bg);
    p.drawRoundedRect(panel, 14, 14);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#FF3C59"));
    p.drawRoundedRect(QRectF(3, 20, 3, 48), 1.5, 1.5);
    p.drawPixmap(QRect(16, 21, 46, 46), mark_);
    QFont font("Segoe UI");
    font.setPixelSize(12);
    font.setWeight(QFont::Bold);
    p.setFont(font);
    p.setPen(QColor("#FFF4F6"));
    p.drawText(QRect(76, 16, 260, 20), Qt::AlignVCenter, p.fontMetrics().elidedText(title_, Qt::ElideRight, 260));
    font.setPixelSize(12);
    font.setWeight(QFont::Normal);
    p.setFont(font);
    p.setPen(QColor("#CDC0CA"));
    p.drawText(QRect(76, 38, 260, 19), Qt::AlignVCenter, p.fontMetrics().elidedText(detail_, Qt::ElideRight, 260));
    font.setPixelSize(10);
    p.setFont(font);
    p.setPen(QColor("#F3788A"));
    p.drawText(QRect(76, 59, 260, 15), Qt::AlignVCenter, "SHIFT + R");
}
