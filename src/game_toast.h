// In-game notification card (see game_toast.cpp).
#pragma once
#include <QWidget>
#include <QTimer>
#include <QPropertyAnimation>
#include <QPixmap>

class QScreen;

// A desktop overlay for windowed/borderless games. Never steals keyboard focus.
class GameToast final : public QWidget {
public:
    explicit GameToast(QWidget* parent = nullptr);
    void showToast(const QString& title, const QString& detail, QScreen* screen = nullptr, int durationMs = 3500,
                   int corner = 0);
    void dismiss();

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QString title_, detail_;
    QPixmap mark_;
    QTimer hideTimer_;
    QPropertyAnimation fade_;
    bool fadingOut_ = false;
};
