// Redretro asset tool (developer only): cuts a controller photo out of its background.
// usage: redretro_assets <in> <out.png> <crop x,y,w,h> <mode dark|cool|granite> [threshold] [maxWidth]
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QStringList>
#include <QDebug>
#include <QFile>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <queue>
#include <vector>

using Plane = std::vector<float>;

static void boxBlur(Plane& p, int w, int h, int r) {
    if (r < 1) return;
    Plane tmp(p.size());
    for (int pass = 0; pass < 3; ++pass) {
        for (int y = 0; y < h; ++y) { // horizontal
            float sum = 0;
            const float* row = &p[size_t(y) * w];
            float* out = &tmp[size_t(y) * w];
            for (int i = -r; i <= r; ++i) sum += row[std::clamp(i, 0, w - 1)];
            for (int x = 0; x < w; ++x) {
                out[x] = sum / (2 * r + 1);
                sum += row[std::min(x + r + 1, w - 1)] - row[std::max(x - r, 0)];
            }
        }
        for (int x = 0; x < w; ++x) { // vertical
            float sum = 0;
            for (int i = -r; i <= r; ++i) sum += tmp[size_t(std::clamp(i, 0, h - 1)) * w + x];
            for (int y = 0; y < h; ++y) {
                p[size_t(y) * w + x] = sum / (2 * r + 1);
                sum += tmp[size_t(std::min(y + r + 1, h - 1)) * w + x] - tmp[size_t(std::max(y - r, 0)) * w + x];
            }
        }
    }
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    const QStringList a = app.arguments();
    if (a.size() < 5) {
        qWarning("usage: <in> <out.png> <x,y,w,h> <dark|cool|granite> [threshold] [maxWidth]");
        return 2;
    }
    QImage src(a[1]);
    if (src.isNull()) {
        qWarning() << "cannot read" << a[1];
        return 1;
    }
    const QStringList c = a[3].split(',');
    QRect crop = c.size() == 4 ? QRect(c[0].toInt(), c[1].toInt(), c[2].toInt(), c[3].toInt()) : src.rect();
    crop &= src.rect();
    QImage img = src.copy(crop).convertToFormat(QImage::Format_ARGB32);
    const QString mode = a[4];
    if (mode == "grid") { // tracing aid: crop with a labelled 50 px grid in crop coordinates
        const qreal s = 1600.0 / img.width();
        QImage g = img.scaledToWidth(1600, Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32);
        QPainter p(&g);
        QFont f("Segoe UI");
        f.setPixelSize(13);
        f.setBold(true);
        p.setFont(f);
        for (int v = 0; v < std::max(img.width(), img.height()); v += 50) {
            p.setPen(QPen(v % 100 ? QColor(255, 0, 80, 70) : QColor(255, 0, 80, 170), 1));
            p.drawLine(QPointF(v * s, 0), QPointF(v * s, g.height()));
            p.drawLine(QPointF(0, v * s), QPointF(g.width(), v * s));
            if (v % 100 == 0) {
                p.setPen(QColor(0, 120, 255));
                p.drawText(QPointF(v * s + 2, 14), QString::number(v));
                p.drawText(QPointF(2, v * s - 2), QString::number(v));
            }
        }
        p.end();
        g.save(a[2]);
        return 0;
    }
    if (mode == "poly") { // hand-traced outline: "x,y" per line in crop coordinates, smoothed (Catmull-Rom)
        QFile file(a[5]);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            qWarning() << "no points file";
            return 1;
        }
        QVector<QPointF> pts;
        for (const QString& line : QString::fromUtf8(file.readAll()).split('\n')) {
            const QStringList xy = line.trimmed().split(',');
            if (xy.size() == 2) pts << QPointF(xy[0].toDouble(), xy[1].toDouble());
        }
        QPainterPath path(pts[0]);
        const int k = int(pts.size());
        for (int i = 0; i < k; ++i) {
            const QPointF p0 = pts[(i - 1 + k) % k], p1 = pts[i], p2 = pts[(i + 1) % k], p3 = pts[(i + 2) % k];
            path.cubicTo(p1 + (p2 - p0) / 6, p2 - (p3 - p1) / 6, p2);
        }
        QImage mask(img.size(), QImage::Format_ARGB32_Premultiplied);
        mask.fill(Qt::transparent);
        {
            QPainter p(&mask);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(Qt::NoPen);
            p.setBrush(Qt::white);
            p.drawPath(path);
        }
        const int w = img.width(), h = img.height();
        Plane m(size_t(w) * h);
        for (int y = 0; y < h; ++y) {
            const QRgb* r = reinterpret_cast<const QRgb*>(mask.constScanLine(y));
            for (int x = 0; x < w; ++x) m[size_t(y) * w + x] = qAlpha(r[x]) / 255.f;
        }
        if (a.size() > 7 && (a[7] == "granite" || a[7] == "dark")) {
            // Refine: inside a generous outline, eat speckled stone inward until the smooth dark plastic.
            const size_t n = m.size();
            const float thr = a.size() > 8 ? a[8].toFloat() : 85.f;
            Plane L(n), sq(n);
            for (int y = 0; y < h; ++y) {
                const QRgb* r = reinterpret_cast<const QRgb*>(img.constScanLine(y));
                for (int x = 0; x < w; ++x) {
                    const QRgb p = r[x];
                    L[size_t(y) * w + x] = 0.299f * qRed(p) + 0.587f * qGreen(p) + 0.114f * qBlue(p);
                }
            }
            for (size_t i = 0; i < n; ++i) sq[i] = L[i] * L[i];
            Plane mean = L;
            boxBlur(mean, w, h, 4);
            boxBlur(sq, w, h, 4);
            std::vector<unsigned char> fg(n), bg(n, 0);
            std::queue<size_t> q;
            for (size_t i = 0; i < n; ++i) {
                const float sd = std::sqrt(std::max(0.f, sq[i] - mean[i] * mean[i]));
                fg[i] = a[7] == "dark" ? L[i] < thr : (mean[i] < thr && sd < 22);
            }
            Plane band = m;
            boxBlur(band, w, h, std::max(8, w / 70)); // erosion may only reach this far in
            for (size_t i = 0; i < n; ++i)
                if (band[i] > .97f) fg[i] = 1;
            for (size_t i = 0; i < n; ++i)
                if (m[i] < .5f) {
                    bg[i] = 1;
                    q.push(i);
                }
            while (!q.empty()) {
                const size_t i = q.front();
                q.pop();
                const int x = int(i % w), y = int(i / w);
                auto go = [&](int xx, int yy) {
                    const size_t j = size_t(yy) * w + xx;
                    if (!bg[j] && !fg[j]) {
                        bg[j] = 1;
                        q.push(j);
                    }
                };
                if (x > 0) go(x - 1, y);
                if (x < w - 1) go(x + 1, y);
                if (y > 0) go(x, y - 1);
                if (y < h - 1) go(x, y + 1);
            }
            for (size_t i = 0; i < n; ++i) m[i] = bg[i] ? 0.f : 1.f;
            boxBlur(m, w, h, std::max(2, w / 500));
            for (size_t i = 0; i < n; ++i) m[i] = m[i] > .55f ? 1.f : 0.f;
        }
        boxBlur(m, w, h, 1);
        for (int y = 0; y < h; ++y) {
            QRgb* r = reinterpret_cast<QRgb*>(img.scanLine(y));
            for (int x = 0; x < w; ++x) {
                const float al = std::clamp((m[size_t(y) * w + x] - .15f) / .7f, 0.f, 1.f);
                r[x] = qRgba(qRed(r[x]), qGreen(r[x]), qBlue(r[x]), int(al * 255 + .5f));
            }
        }
        const QRect box =
            path.boundingRect().toAlignedRect().adjusted(-w / 100, -w / 100, w / 100, w / 100) & img.rect();
        QImage out = img.copy(box);
        const int maxW = a.size() > 6 ? a[6].toInt() : 1600;
        if (out.width() > maxW) out = out.scaledToWidth(maxW, Qt::SmoothTransformation);
        out.save(a[2]);
        QImage preview(out.size(), QImage::Format_ARGB32);
        preview.fill(QColor("#14121A"));
        {
            QPainter p(&preview);
            p.drawImage(0, 0, out);
        }
        preview.save(QString(a[2]).replace(".png", "_preview.png"));
        return 0;
    }
    const float thr = a.size() > 5 ? a[5].toFloat() : (mode == "dark" ? 120.f : mode == "cool" ? 3.f : 85.f);
    const int maxWidth = a.size() > 6 ? a[6].toInt() : 1600;
    const int w = img.width(), h = img.height();
    const size_t n = size_t(w) * h;

    Plane L(n), R(n), B(n), A(n);
    for (int y = 0; y < h; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            const QRgb p = row[x];
            const size_t i = size_t(y) * w + x;
            L[i] = 0.299f * qRed(p) + 0.587f * qGreen(p) + 0.114f * qBlue(p);
            R[i] = float(qRed(p));
            B[i] = float(qBlue(p));
            A[i] = float(qAlpha(p));
        }
    }
    // 1. foreground evidence per pixel
    std::vector<unsigned char> fg(n, 0);
    if (mode == "dark") {
        for (size_t i = 0; i < n; ++i) fg[i] = (L[i] < thr && A[i] > 128) ? 1 : 0;
    } else if (mode == "cool") {
        Plane warm(n);
        for (size_t i = 0; i < n; ++i) warm[i] = B[i] - R[i];
        boxBlur(warm, w, h, 4);
        for (size_t i = 0; i < n; ++i) fg[i] = (L[i] < 100 || warm[i] > thr) ? 1 : 0;
    } else { // granite: smooth and dark = controller; speckled = stone
        Plane mean = L, sq(n);
        for (size_t i = 0; i < n; ++i) sq[i] = L[i] * L[i];
        boxBlur(mean, w, h, 5);
        boxBlur(sq, w, h, 5);
        for (size_t i = 0; i < n; ++i) {
            const float sd = std::sqrt(std::max(0.f, sq[i] - mean[i] * mean[i]));
            fg[i] = (mean[i] < thr && sd < 16) ? 1 : 0;
        }
    }
    // 2. background = everything not foreground that touches the border (fills holes like glossy highlights)
    std::vector<unsigned char> bg(n, 0);
    std::queue<size_t> q;
    auto seed = [&](int x, int y) {
        const size_t i = size_t(y) * w + x;
        if (!fg[i] && !bg[i]) {
            bg[i] = 1;
            q.push(i);
        }
    };
    for (int x = 0; x < w; ++x) {
        seed(x, 0);
        seed(x, h - 1);
    }
    for (int y = 0; y < h; ++y) {
        seed(0, y);
        seed(w - 1, y);
    }
    while (!q.empty()) {
        const size_t i = q.front();
        q.pop();
        const int x = int(i % w), y = int(i / w);
        if (x > 0) seed(x - 1, y);
        if (x < w - 1) seed(x + 1, y);
        if (y > 0) seed(x, y - 1);
        if (y < h - 1) seed(x, y + 1);
    }
    // 3. keep the largest connected foreground component
    std::vector<int> label(n, 0);
    int best = 0, bestSize = 0, next = 0;
    for (size_t s = 0; s < n; ++s) {
        if (bg[s] || label[s]) continue;
        ++next;
        int size = 0;
        q.push(s);
        label[s] = next;
        while (!q.empty()) {
            const size_t i = q.front();
            q.pop();
            ++size;
            const int x = int(i % w), y = int(i / w);
            auto visit = [&](int xx, int yy) {
                const size_t j = size_t(yy) * w + xx;
                if (!bg[j] && !label[j]) {
                    label[j] = next;
                    q.push(j);
                }
            };
            if (x > 0) visit(x - 1, y);
            if (x < w - 1) visit(x + 1, y);
            if (y > 0) visit(x, y - 1);
            if (y < h - 1) visit(x, y + 1);
        }
        if (size > bestSize) {
            bestSize = size;
            best = next;
        }
    }
    // 4. smooth the silhouette, pull the edge in slightly (no background halo) and anti-alias
    Plane m(n);
    for (size_t i = 0; i < n; ++i) m[i] = label[i] == best ? 1.f : 0.f;
    const int smooth = std::max(2, w / 400);
    boxBlur(m, w, h, smooth);
    for (size_t i = 0; i < n; ++i) m[i] = m[i] > 0.62f ? 1.f : 0.f;
    boxBlur(m, w, h, std::max(1, w / 1400));
    int x0 = w, y0 = h, x1 = 0, y1 = 0;
    for (int y = 0; y < h; ++y) {
        QRgb* row = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * w + x;
            const float alpha = std::clamp((m[i] - .25f) / .5f, 0.f, 1.f) * (A[i] / 255.f);
            row[x] = qRgba(qRed(row[x]), qGreen(row[x]), qBlue(row[x]), int(alpha * 255 + .5f));
            if (alpha > .02f) {
                x0 = std::min(x0, x);
                y0 = std::min(y0, y);
                x1 = std::max(x1, x);
                y1 = std::max(y1, y);
            }
        }
    }
    if (x1 <= x0) {
        qWarning("empty mask");
        return 1;
    }
    const int pad = w / 100;
    QImage out = img.copy(QRect(QPoint(x0, y0), QPoint(x1, y1)).adjusted(-pad, -pad, pad, pad));
    if (out.width() > maxWidth) out = out.scaledToWidth(maxWidth, Qt::SmoothTransformation);
    out.save(a[2]);
    // Preview on a dark stage for review.
    QImage preview(out.size(), QImage::Format_ARGB32);
    preview.fill(QColor("#14121A"));
    {
        QPainter p(&preview);
        p.drawImage(0, 0, out);
    }
    preview.save(QString(a[2]).replace(".png", "_preview.png"));
    qInfo() << "saved" << a[2] << out.size();
    return 0;
}
