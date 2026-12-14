// Widget that shows the photo of a controller and lights up what is being pressed.
#pragma once
#include <QWidget>
#include <QPixmap>
#include <QImage>
#include <QTimer>

// Live controller state in XInput bit layout, plus Redretro extensions.
namespace PadBit {
enum : unsigned {
    Up = 0x0001,
    Down = 0x0002,
    Left = 0x0004,
    Right = 0x0008,
    Start = 0x0010,
    Back = 0x0020,
    LS = 0x0040,
    RS = 0x0080,
    LB = 0x0100,
    RB = 0x0200,
    Guide = 0x0400,
    Share = 0x0800,
    A = 0x1000,
    B = 0x2000,
    X = 0x4000,
    Y = 0x8000,
    Touchpad = 0x10000,
    Mute = 0x20000
};
}

struct ControllerState {
    unsigned buttons{};
    float lt{}, rt{};             // 0..1
    float lx{}, ly{}, rx{}, ry{}; // -1..1, y up
    bool operator==(const ControllerState&) const = default;
};

// Original controller photos with live input drawn on top (glows, moving sticks, trigger meters).
class ControllerArt final : public QWidget {
public:
    explicit ControllerArt(QWidget* parent = nullptr);
    void setModel(int model);
    void setState(const ControllerState& state, bool live);
    void setFooterVisible(bool visible);
    int model() const { return model_; }
    QSize sizeHint() const override { return QSize(680, 460); }
    // Offscreen render, used by `Redretro --render-art <folder>`.
    static QImage render(int model, const ControllerState& state, QSize size, bool live = true);

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;

private:
    void paintAll(QPainter& p, QSizeF size, qreal dpr);
    int model_{};
    ControllerState state_{};
    bool live_{};
    bool footer_{true};
    int hover_{-1};
    qreal phase_{};
    QTimer anim_;
    QPixmap shadowCache_;
    QSize cacheSize_;
    int cacheModel_{-1};
};
