// Controller art: the original photo of each supported controller, with live input drawn on top.
// Button positions below are in pixels of the cut-out photos in assets/controllers.
#include "controller_art.h"
#include <QPainter>
#include <QPainterPath>
#include <QMouseEvent>
#include <QSettings>
#include <QtMath>
#include <algorithm>
#include <vector>

// Each controller is the original hardware photographed top-down (see assets/controllers/CREDITS.md),
// cut out of its background. Live input is drawn on top at calibrated positions in image pixels.
namespace {
const QColor kAccent("#FF3B5C");

enum class Kind { Round, Arm, Pill, Stick, Touch, Shoulder, Trigger };
struct Spot {
    Kind kind;
    unsigned bit;
    qreal x, y, r;
    const char* name;
};
struct Photo {
    const char* resource;
    const char* title;
    bool playstation;
    std::vector<Spot> spots;
    QRectF touchpad; // image px, empty when absent
};

constexpr unsigned kLT = 0x40000000u, kRT = 0x80000000u;

const Photo& photoFor(int model) {
    using K = Kind;
    static const Photo photos[] = {
        {}, // 0 unused
        {":/art/controllers/ps3.png",
         "PS3  /  DUALSHOCK 3",
         true,
         {{K::Round, PadBit::Y, 1105, 186, 42, "Triangle  △"},
          {K::Round, PadBit::X, 988, 289, 42, "Square  □"},
          {K::Round, PadBit::B, 1229, 289, 42, "Circle  ○"},
          {K::Round, PadBit::A, 1112, 390, 42, "Cross  ✕"},
          {K::Arm, PadBit::Up, 260, 215, 38, "D-pad ↑"},
          {K::Arm, PadBit::Down, 260, 375, 38, "D-pad ↓"},
          {K::Arm, PadBit::Left, 180, 292, 38, "D-pad ←"},
          {K::Arm, PadBit::Right, 340, 292, 38, "D-pad →"},
          {K::Pill, PadBit::Back, 565, 299, 30, "Select"},
          {K::Pill, PadBit::Start, 819, 299, 30, "Start"},
          {K::Round, PadBit::Guide, 689, 381, 38, "PS"},
          {K::Stick, PadBit::LS, 475, 494, 100, "L3  ·  Left stick"},
          {K::Stick, PadBit::RS, 893, 494, 100, "R3  ·  Right stick"},
          {K::Shoulder, PadBit::LB, 286, 40, 70, "L1"},
          {K::Shoulder, PadBit::RB, 1098, 40, 70, "R1"},
          {K::Trigger, kLT, 286, 40, 70, "L2"},
          {K::Trigger, kRT, 1098, 40, 70, "R2"}},
         {}},
        {":/art/controllers/ps4.png",
         "PS4  /  DUALSHOCK 4",
         true,
         {{K::Round, PadBit::Y, 1268, 178, 48, "Triangle  △"},
          {K::Round, PadBit::X, 1145, 280, 48, "Square  □"},
          {K::Round, PadBit::B, 1392, 288, 48, "Circle  ○"},
          {K::Round, PadBit::A, 1265, 400, 48, "Cross  ✕"},
          {K::Arm, PadBit::Up, 257, 195, 42, "D-pad ↑"},
          {K::Arm, PadBit::Down, 215, 372, 42, "D-pad ↓"},
          {K::Arm, PadBit::Left, 145, 285, 42, "D-pad ←"},
          {K::Arm, PadBit::Right, 325, 290, 42, "D-pad →"},
          {K::Pill, PadBit::Back, 450, 122, 28, "Share"},
          {K::Pill, PadBit::Start, 1105, 147, 28, "Options"},
          {K::Round, PadBit::Guide, 742, 510, 38, "PS"},
          {K::Stick, PadBit::LS, 468, 508, 118, "L3  ·  Left stick"},
          {K::Stick, PadBit::RS, 1010, 515, 118, "R3  ·  Right stick"},
          {K::Touch, PadBit::Touchpad, 770, 200, 130, "Touchpad"},
          {K::Shoulder, PadBit::LB, 300, 40, 80, "L1"},
          {K::Shoulder, PadBit::RB, 1290, 55, 80, "R1"},
          {K::Trigger, kLT, 300, 40, 80, "L2"},
          {K::Trigger, kRT, 1290, 55, 80, "R2"}},
         QRectF(492, 62, 560, 268)},
        {":/art/controllers/ps5.png",
         "PS5  /  DUALSENSE",
         true,
         {{K::Round, PadBit::Y, 1293, 135, 48, "Triangle  △"},
          {K::Round, PadBit::X, 1188, 240, 48, "Square  □"},
          {K::Round, PadBit::B, 1410, 243, 48, "Circle  ○"},
          {K::Round, PadBit::A, 1305, 350, 48, "Cross  ✕"},
          {K::Arm, PadBit::Up, 332, 158, 42, "D-pad ↑"},
          {K::Arm, PadBit::Down, 342, 322, 42, "D-pad ↓"},
          {K::Arm, PadBit::Left, 255, 240, 42, "D-pad ←"},
          {K::Arm, PadBit::Right, 410, 233, 42, "D-pad →"},
          {K::Pill, PadBit::Back, 450, 82, 24, "Create"},
          {K::Pill, PadBit::Start, 1170, 86, 24, "Options"},
          {K::Round, PadBit::Guide, 825, 445, 40, "PS"},
          {K::Pill, PadBit::Mute, 825, 540, 24, "Mute"},
          {K::Stick, PadBit::LS, 585, 428, 95, "L3  ·  Left stick"},
          {K::Stick, PadBit::RS, 1083, 428, 95, "R3  ·  Right stick"},
          {K::Touch, PadBit::Touchpad, 812, 170, 130, "Touchpad"},
          {K::Shoulder, PadBit::LB, 300, 30, 85, "L1"},
          {K::Shoulder, PadBit::RB, 1300, 30, 85, "R1"},
          {K::Trigger, kLT, 300, 30, 85, "L2"},
          {K::Trigger, kRT, 1300, 30, 85, "R2"}},
         QRectF(495, 42, 625, 258)},
        {":/art/controllers/xbox_one.png",
         "XBOX ONE",
         false,
         {{K::Round, PadBit::Y, 1264, 209, 52, "Y"},
          {K::Round, PadBit::X, 1160, 307, 52, "X"},
          {K::Round, PadBit::B, 1369, 324, 52, "B"},
          {K::Round, PadBit::A, 1278, 422, 52, "A"},
          {K::Arm, PadBit::Up, 640, 494, 44, "D-pad ↑"},
          {K::Arm, PadBit::Down, 640, 666, 44, "D-pad ↓"},
          {K::Arm, PadBit::Left, 554, 580, 44, "D-pad ←"},
          {K::Arm, PadBit::Right, 727, 575, 44, "D-pad →"},
          {K::Round, PadBit::Back, 738, 307, 38, "View"},
          {K::Round, PadBit::Start, 973, 309, 38, "Menu"},
          {K::Round, PadBit::Guide, 842, 151, 60, "Guide"},
          {K::Stick, PadBit::LS, 430, 302, 102, "LS  ·  Left stick"},
          {K::Stick, PadBit::RS, 1107, 556, 102, "RS  ·  Right stick"},
          {K::Shoulder, PadBit::LB, 316, 67, 90, "LB"},
          {K::Shoulder, PadBit::RB, 1275, 67, 90, "RB"},
          {K::Trigger, kLT, 316, 67, 90, "LT"},
          {K::Trigger, kRT, 1275, 67, 90, "RT"}},
         {}},
        {":/art/controllers/xbox_series.png",
         "XBOX SERIES X|S",
         false,
         {{K::Round, PadBit::Y, 1278, 207, 50, "Y"},
          {K::Round, PadBit::X, 1175, 318, 50, "X"},
          {K::Round, PadBit::B, 1392, 328, 50, "B"},
          {K::Round, PadBit::A, 1298, 437, 50, "A"},
          {K::Arm, PadBit::Up, 613, 525, 44, "D-pad ↑"},
          {K::Arm, PadBit::Down, 613, 700, 44, "D-pad ↓"},
          {K::Arm, PadBit::Left, 525, 612, 44, "D-pad ←"},
          {K::Arm, PadBit::Right, 705, 612, 44, "D-pad →"},
          {K::Round, PadBit::Back, 720, 315, 38, "View"},
          {K::Round, PadBit::Start, 975, 312, 38, "Menu"},
          {K::Pill, PadBit::Share, 852, 408, 38, "Share"},
          {K::Round, PadBit::Guide, 840, 150, 66, "Guide"},
          {K::Stick, PadBit::LS, 378, 315, 112, "LS  ·  Left stick"},
          {K::Stick, PadBit::RS, 1110, 580, 112, "RS  ·  Right stick"},
          {K::Shoulder, PadBit::LB, 360, 70, 95, "LB"},
          {K::Shoulder, PadBit::RB, 1230, 45, 95, "RB"},
          {K::Trigger, kLT, 360, 70, 95, "LT"},
          {K::Trigger, kRT, 1230, 45, 95, "RT"}},
         {}},
    };
    return photos[std::clamp(model, 1, 5)];
}

QImage& pictureFor(int model) {
    static QImage cache[6];
    model = std::clamp(model, 1, 5);
    if (cache[model].isNull())
        cache[model] = QImage(photoFor(model).resource).convertToFormat(QImage::Format_ARGB32_Premultiplied);
    return cache[model];
}

void boxBlurAlpha(QImage& img, int radius) {
    if (radius < 1) return;
    const int w = img.width(), h = img.height();
    std::vector<int> buf(size_t(std::max(w, h)));
    auto pass = [&](bool horizontal) {
        const int lines = horizontal ? h : w, len = horizontal ? w : h;
        for (int line = 0; line < lines; ++line) {
            auto px = [&](int i) -> QRgb& {
                return horizontal ? reinterpret_cast<QRgb*>(img.scanLine(line))[i]
                                  : reinterpret_cast<QRgb*>(img.scanLine(i))[line];
            };
            for (int i = 0; i < len; ++i) buf[size_t(i)] = qAlpha(px(i));
            int sum = 0;
            for (int i = -radius; i <= radius; ++i) sum += buf[size_t(std::clamp(i, 0, len - 1))];
            for (int i = 0; i < len; ++i) {
                px(i) = qRgba(0, 0, 0, sum / (2 * radius + 1));
                sum += buf[size_t(std::min(i + radius + 1, len - 1))] - buf[size_t(std::max(i - radius, 0))];
            }
        }
    };
    for (int k = 0; k < 3; ++k) {
        pass(true);
        pass(false);
    }
}

void glow(QPainter& p, QPointF c, qreal r, const QColor& color, qreal strength = 1) {
    QRadialGradient g(c, r);
    g.setColorAt(0, QColor(color.red(), color.green(), color.blue(), int(std::clamp(170 * strength, 0.0, 255.0))));
    g.setColorAt(.5, QColor(color.red(), color.green(), color.blue(), int(std::clamp(70 * strength, 0.0, 255.0))));
    g.setColorAt(1, QColor(color.red(), color.green(), color.blue(), 0));
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawEllipse(c, r, r);
}

bool pressed(const Spot& s, const ControllerState& st) {
    if (s.kind == Kind::Trigger) return (s.bit == kLT ? st.lt : st.rt) > .02f;
    return st.buttons & s.bit;
}
} // namespace

ControllerArt::ControllerArt(QWidget* parent) : QWidget(parent) {
    setMinimumSize(280, 220);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMouseTracking(true);
    anim_.setInterval(40);
    connect(&anim_, &QTimer::timeout, this, [this] {
        phase_ += .04;
        if (live_) update();
    });
}

void ControllerArt::setModel(int model) {
    model = std::clamp(model, 0, 5);
    if (model_ == model) return;
    model_ = model;
    hover_ = -1;
    cacheModel_ = -1;
    update();
}
void ControllerArt::setState(const ControllerState& state, bool live) {
    if (state_ == state && live_ == live) return;
    state_ = state;
    live_ = live;
    update();
}
void ControllerArt::setFooterVisible(bool visible) {
    footer_ = visible;
    cacheModel_ = -1;
    update();
}
void ControllerArt::resizeEvent(QResizeEvent*) {
    cacheModel_ = -1;
}
void ControllerArt::showEvent(QShowEvent*) {
    anim_.start();
}
void ControllerArt::hideEvent(QHideEvent*) {
    anim_.stop();
}
void ControllerArt::leaveEvent(QEvent*) {
    if (hover_ != -1) {
        hover_ = -1;
        update();
    }
}

// Maps image pixels of the current photo to widget coordinates.
static QTransform photoTransform(int model, QSizeF size, bool footer) {
    const QImage& img = pictureFor(model);
    const QRectF area = QRectF(QPointF(0, 0), size).adjusted(24, 52, -24, footer ? -50 : -20);
    const qreal s = std::min(area.width() / img.width(), area.height() / img.height());
    const QPointF o = area.center() - QPointF(img.width() * s / 2, img.height() * s / 2);
    return QTransform(s, 0, 0, s, o.x(), o.y());
}

void ControllerArt::mouseMoveEvent(QMouseEvent* e) {
    if (model_ <= 0) return;
    const QPointF w = photoTransform(model_, size(), footer_).inverted().map(e->position());
    const auto& spots = photoFor(model_).spots;
    int found = -1;
    for (int i = 0; i < int(spots.size()); ++i) {
        const auto& s = spots[size_t(i)];
        if (s.kind == Kind::Trigger) continue;
        if (QLineF(w, QPointF(s.x, s.y)).length() <= s.r) {
            found = i;
            break;
        }
    }
    if (found != hover_) {
        hover_ = found;
        setCursor(found >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
}

void ControllerArt::paintEvent(QPaintEvent*) {
    QPainter p(this);
    paintAll(p, size(), devicePixelRatioF());
}

QImage ControllerArt::render(int model, const ControllerState& state, QSize size, bool live) {
    ControllerArt art;
    art.resize(size);
    art.setModel(model);
    art.setState(state, live);
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    art.paintAll(p, size, 1.0);
    return img;
}

void ControllerArt::paintAll(QPainter& p, QSizeF size, qreal dpr) {
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform | QPainter::TextAntialiasing);
    const QRectF stage = QRectF(QPointF(0, 0), size).adjusted(1, 1, -1, -1);
    QPainterPath clip;
    clip.addRoundedRect(stage, 16, 16);
    p.setClipPath(clip);
    const qreal breathe = .5 + .5 * std::sin(phase_ * 2.2);

    // Studio backdrop: dark gradient, warm spotlight, faint grid.
    QLinearGradient bg(stage.topLeft(), stage.bottomLeft());
    bg.setColorAt(0, QColor("#1A1620"));
    bg.setColorAt(1, QColor("#0B0B10"));
    p.fillRect(stage, bg);
    QRadialGradient spot(QPointF(stage.center().x(), stage.top() + stage.height() * .45), stage.width() * .6);
    spot.setColorAt(0, QColor(255, 59, 92, live_ ? 48 : 30));
    spot.setColorAt(.6, QColor(255, 59, 92, 8));
    spot.setColorAt(1, QColor(255, 59, 92, 0));
    p.fillRect(stage, spot);
    p.setPen(QPen(QColor(255, 255, 255, 8), 1));
    for (qreal x = stage.left() + 24; x < stage.right(); x += 24)
        p.drawLine(QPointF(x, stage.top()), QPointF(x, stage.bottom()));
    for (qreal y = stage.top() + 24; y < stage.bottom(); y += 24)
        p.drawLine(QPointF(stage.left(), y), QPointF(stage.right(), y));

    if (model_ <= 0) {
        p.setPen(QColor("#D4D4DE"));
        p.setFont(QFont("Segoe UI", 14, QFont::DemiBold));
        p.drawText(stage.adjusted(24, 24, -24, -24), Qt::AlignCenter | Qt::TextWordWrap,
                   QString::fromUtf8("Selecione o modelo do controle\nChoose your controller model"));
        return;
    }
    const Photo& photo = photoFor(model_);
    const QImage& img = pictureFor(model_);
    const QTransform xf = photoTransform(model_, size, footer_);
    const QRectF target = xf.mapRect(QRectF(img.rect()));

    // Contact shadow from the photo's own silhouette (cached per size).
    const QSize px = (size * dpr).toSize();
    if (cacheModel_ != model_ || cacheSize_ != px) {
        const QSize small = (target.size() * dpr / 4).toSize().expandedTo(QSize(8, 8));
        QImage sh(small + QSize(40, 40), QImage::Format_ARGB32_Premultiplied);
        sh.fill(Qt::transparent);
        {
            QPainter sp(&sh);
            sp.setRenderHint(QPainter::SmoothPixmapTransform);
            sp.drawImage(QRect(QPoint(20, 20), small), img);
        }
        for (int y = 0; y < sh.height(); ++y) {
            QRgb* r = reinterpret_cast<QRgb*>(sh.scanLine(y));
            for (int x = 0; x < sh.width(); ++x) r[x] = qRgba(0, 0, 0, qAlpha(r[x]));
        }
        boxBlurAlpha(sh, std::max(3, small.width() / 60));
        shadowCache_ = QPixmap::fromImage(sh);
        cacheModel_ = model_;
        cacheSize_ = px;
    }
    {
        const qreal k = target.width() / (shadowCache_.width() - 40);
        const QRectF shadowRect(target.left() - 20 * k, target.top() - 20 * k + target.height() * .04,
                                shadowCache_.width() * k, shadowCache_.height() * k);
        p.setOpacity(.85);
        p.drawPixmap(shadowRect, shadowCache_, QRectF(shadowCache_.rect()));
        p.setOpacity(1);
    }
    p.drawImage(target, img);

    p.save();
    p.setTransform(xf, true);
    // Sticks: lift the real cap out of the photo and move it with the input.
    for (const auto& s : photo.spots) {
        if (s.kind != Kind::Stick) continue;
        const bool left = s.bit == PadBit::LS;
        const QPointF tilt(left ? state_.lx : state_.rx, -(left ? state_.ly : state_.ry));
        const QPointF c(s.x, s.y), off = tilt * s.r * .38;
        const bool down = state_.buttons & s.bit;
        if (QLineF(QPointF(), off).length() > .5 || down) {
            QRadialGradient well(c, s.r * 1.02);
            well.setColorAt(0, QColor(6, 6, 9, 235));
            well.setColorAt(.85, QColor(10, 10, 14, 200));
            well.setColorAt(1, QColor(10, 10, 14, 0));
            p.setPen(Qt::NoPen);
            p.setBrush(well);
            p.drawEllipse(c, s.r * 1.02, s.r * 1.02);
            QRadialGradient sh(c + off * .6 + QPointF(0, s.r * .12), s.r * 1.1);
            sh.setColorAt(0, QColor(0, 0, 0, 170));
            sh.setColorAt(1, QColor(0, 0, 0, 0));
            p.setBrush(sh);
            p.drawEllipse(c + off * .6 + QPointF(0, s.r * .12), s.r * 1.1, s.r * 1.1);
            p.save();
            QPainterPath cap;
            cap.addEllipse(c + off, s.r, s.r);
            p.setClipPath(cap, Qt::IntersectClip);
            const qreal scale = down ? .96 : 1.0;
            const QRectF src(s.x - s.r, s.y - s.r, 2 * s.r, 2 * s.r);
            const QRectF dst(c.x() + off.x() - s.r * scale, c.y() + off.y() - s.r * scale, 2 * s.r * scale,
                             2 * s.r * scale);
            p.drawImage(dst, img, src);
            p.restore();
        }
        if (down) {
            glow(p, c + off, s.r * 1.5, kAccent, .9);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(kAccent, 4));
            p.drawEllipse(c + off, s.r * 1.02, s.r * 1.02);
        }
        if (QLineF(QPointF(), off).length() > 2) { // direction trace
            p.setPen(QPen(QColor(255, 59, 92, 200), 5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(c, c + off * 1.25);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 120, 140));
            p.drawEllipse(c + off * 1.25, 7, 7);
        }
    }
    // Buttons, d-pad, touchpad and shoulders.
    p.setCompositionMode(QPainter::CompositionMode_Plus);
    for (const auto& s : photo.spots) {
        if (s.kind == Kind::Stick || !pressed(s, state_)) continue;
        const QPointF c(s.x, s.y);
        switch (s.kind) {
        case Kind::Touch:
            if (!photo.touchpad.isEmpty()) {
                p.save();
                QPainterPath tp;
                tp.addRoundedRect(photo.touchpad, 24, 24);
                p.setClipPath(tp, Qt::IntersectClip);
                glow(p, photo.touchpad.center(), photo.touchpad.width() * .6, kAccent, .9);
                p.restore();
            }
            break;
        case Kind::Shoulder: {
            p.save();
            p.translate(c);
            p.scale(1.9, .55);
            glow(p, QPointF(), s.r * 1.4, kAccent, 1.3);
            p.restore();
            break;
        }
        case Kind::Trigger: {
            const qreal v = s.bit == kLT ? state_.lt : state_.rt;
            p.save();
            p.translate(c - QPointF(0, s.r * .25));
            p.scale(1.6, .7);
            glow(p, QPointF(), s.r * 1.6, QColor(255, 110, 60), .4 + v);
            p.restore();
            break;
        }
        default:
            glow(p, c, s.r * (s.kind == Kind::Arm ? 1.7 : 1.9), kAccent, 1.2);
        }
    }
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    for (const auto& s : photo.spots) { // crisp rings on pressed buttons
        if ((s.kind != Kind::Round && s.kind != Kind::Arm && s.kind != Kind::Pill) || !pressed(s, state_)) continue;
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(255, 90, 115), 4));
        p.drawEllipse(QPointF(s.x, s.y), s.r * 1.08, s.r * 1.08);
    }
    if (photo.touchpad.isEmpty() == false && (state_.buttons & PadBit::Touchpad)) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(255, 90, 115), 4));
        p.drawRoundedRect(photo.touchpad, 24, 24);
    }
    // Trigger meters above the shoulders.
    for (const auto& s : photo.spots) {
        if (s.kind != Kind::Trigger) continue;
        const qreal v = s.bit == kLT ? state_.lt : state_.rt;
        const qreal k = 1 / xf.m11(); // keep HUD readable at any zoom: size in widget px
        const QString text = QString("%1  %2%").arg(s.name).arg(int(std::lround(v * 100)));
        QFont f("Segoe UI");
        f.setPixelSize(int(13 * k));
        f.setWeight(QFont::Bold);
        p.setFont(f);
        const qreal w = p.fontMetrics().horizontalAdvance(text) + 24 * k, h = 26 * k;
        const QRectF pill(s.x - w / 2, s.y - s.r * .2 - h - 18 * k, w, h);
        p.setPen(QPen(v > .02 ? QColor(255, 90, 115, 200) : QColor(255, 255, 255, 30), 1.2 * k));
        p.setBrush(QColor(18, 10, 16, 225));
        p.drawRoundedRect(pill, h / 2, h / 2);
        if (v > .002) {
            QRectF bar = pill.adjusted(4 * k, h - 6 * k, -4 * k, -3 * k);
            bar.setWidth(bar.width() * v);
            p.setPen(Qt::NoPen);
            p.setBrush(kAccent);
            p.drawRoundedRect(bar, 1.5 * k, 1.5 * k);
        }
        p.setPen(v > .02 ? QColor("#FFE7EC") : QColor("#8E879B"));
        p.drawText(pill.adjusted(0, -2 * k, 0, -2 * k), Qt::AlignCenter, text);
    }
    if (photoFor(model_).playstation == false) { // Xbox guide breathes softly while live
        for (const auto& s : photo.spots)
            if (s.bit == PadBit::Guide && live_ && !(state_.buttons & PadBit::Guide)) {
                p.setCompositionMode(QPainter::CompositionMode_Plus);
                glow(p, QPointF(s.x, s.y), s.r * 1.5, QColor(255, 255, 255), .12 + .1 * breathe);
                p.setCompositionMode(QPainter::CompositionMode_SourceOver);
            }
    }
    // Hover label.
    if (hover_ >= 0 && hover_ < int(photo.spots.size())) {
        const auto& h = photo.spots[size_t(hover_)];
        const qreal k = 1 / xf.m11();
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(255, 255, 255, 210), 2 * k, Qt::DashLine));
        p.drawEllipse(QPointF(h.x, h.y), h.r + 6 * k, h.r + 6 * k);
        QFont f("Segoe UI");
        f.setPixelSize(int(14 * k));
        f.setWeight(QFont::Bold);
        p.setFont(f);
        const QString name = QString::fromUtf8(h.name);
        const qreal w = p.fontMetrics().horizontalAdvance(name) + 26 * k, ht = 30 * k;
        QRectF tip(h.x - w / 2, h.y - h.r - ht - 12 * k, w, ht);
        if (tip.top() < 0) tip.moveTop(h.y + h.r + 12 * k);
        p.setPen(QPen(QColor("#FF6B84"), 1.2 * k));
        p.setBrush(QColor(24, 12, 19, 238));
        p.drawRoundedRect(tip, 9 * k, 9 * k);
        p.setPen(QColor("#FFF0F4"));
        p.drawText(tip, Qt::AlignCenter, name);
    }
    p.restore();

    if (footer_) {
        const QRectF bar(stage.left(), stage.bottom() - 36, stage.width(), 36);
        p.fillRect(bar, QColor(12, 12, 17, 225));
        p.setPen(QColor(255, 255, 255, 18));
        p.drawLine(bar.topLeft(), bar.topRight());
        p.setFont(QFont("Segoe UI", 9, QFont::DemiBold));
        p.setPen(QColor("#DADAE3"));
        p.drawText(bar.adjusted(16, 0, -16, 0), Qt::AlignVCenter | Qt::AlignLeft, photo.title);
        const bool en = QSettings().value("english", false).toBool();
        const QString tag =
            live_ ? QStringLiteral("LIVE INPUT") : (en ? QStringLiteral("PREVIEW") : QStringLiteral("PRÉVIA"));
        p.setPen(live_ ? QColor("#FF536B") : QColor("#8C8798"));
        p.drawText(bar.adjusted(16, 0, -16, 0), Qt::AlignVCenter | Qt::AlignRight, tag);
        if (live_) {
            const qreal tw = p.fontMetrics().horizontalAdvance(tag);
            const QPointF dot(bar.right() - 16 - tw - 12, bar.center().y());
            glow(p, dot, 9, kAccent, .4 + .6 * breathe);
            p.setPen(Qt::NoPen);
            p.setBrush(kAccent);
            p.drawEllipse(dot, 3.5, 3.5);
        }
    }
}
