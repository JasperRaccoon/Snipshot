#include "selector.h"
#include "capture.h"

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>

namespace {
QCursor crosshair() {
    QPixmap icon(33, 33);
    icon.fill(Qt::transparent);
    QPainter p(&icon);
    for (int w : {3, 1}) {
        p.setPen(QPen(w == 3 ? QColor(0, 0, 0, 210) : Qt::white, w));
        for (int offset : {-1, 1}) {
            p.drawLine(16, 16 + 4 * offset, 16, 16 + 14 * offset);
            p.drawLine(16 + 4 * offset, 16, 16 + 14 * offset, 16);
        }
    }
    p.end();
    return QCursor(icon, 16, 16);
}
}

Selector::Selector(QImage image, QRect desktop, QRect screen)
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::X11BypassWindowManagerHint
                       | Qt::WindowStaysOnTopHint), frame(std::move(image)) {
    setWindowTitle("Snipshot — Select area");
    setAttribute(Qt::WA_OpaquePaintEvent);
    setAttribute(Qt::WA_DeleteOnClose);
    setGeometry(desktop);
    setCursor(crosshair());
    QFont f = font();
    f.setPixelSize(13);
    f.setWeight(QFont::DemiBold);
    setFont(f);
    hint = QRect(0, 0, fontMetrics().horizontalAdvance("Drag to capture     ·     Esc to cancel") + 36, 38);
    hint.moveCenter(QPoint(screen.center().x(), screen.bottom() - 48) - desktop.topLeft());
    for (auto s : qApp->screens())
        connect(s, &QScreen::geometryChanged, this, &QWidget::close);
    connect(qApp, &QGuiApplication::screenRemoved, this, &QWidget::close);
}

void Selector::start() {
    skipCloseAnimation(winId());
    show();
    raise();
    grabKeyboard();
    grabMouse(cursor());
}

QRect Selector::badge() const {
    if (!dragging || area.isEmpty()) return {};
    auto screen = QGuiApplication::screenAt(mapToGlobal(pointer));
    QRect bounds = screen ? screen->geometry().translated(-geometry().topLeft()) : rect();
    QRect box(pointer + QPoint(18, 19), QSize(114, 30));
    if (box.right() > bounds.right() - 4) box.moveRight(pointer.x() - 18);
    if (box.bottom() > bounds.bottom() - 4) box.moveBottom(pointer.y() - 19);
    return box;
}

void Selector::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.drawImage(0, 0, frame);
    p.save();
    p.setClipRegion(QRegion(rect()).subtracted(area));
    p.fillRect(rect(), QColor(6, 10, 20, 92));
    p.restore();

    if (!area.isEmpty()) {
        p.setPen(QPen(QColor(0, 0, 0, 165), 3));
        p.drawRect(area.adjusted(-1, -1, 0, 0));
        p.setPen(QPen(Qt::white, 1));
        p.drawRect(area.adjusted(-1, -1, 0, 0));
        int size = qMin(14, qMin(area.width(), area.height()) / 3);
        p.setPen(QPen(QColor("#69ffcd"), 3));
        for (auto corner : {area.topLeft(), area.topRight(), area.bottomLeft(), area.bottomRight()}) {
            int dx = corner.x() == area.x() ? 1 : -1;
            int dy = corner.y() == area.y() ? 1 : -1;
            auto edge = corner - QPoint(dx, dy);
            p.drawLine(edge, edge + QPoint(dx * size, 0));
            p.drawLine(edge, edge + QPoint(0, dy * size));
        }
    }
    QRect box = dragging ? badge() : hint;
    if (box.isEmpty()) return;
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(QColor(20, 23, 30, 244));
    p.setPen(QColor(255, 255, 255, 56));
    p.drawRoundedRect(box.adjusted(1, 1, -1, -1), 10, 10);
    p.setPen(Qt::white);
    p.drawText(box, Qt::AlignCenter, dragging
        ? QString("%1 × %2").arg(area.width()).arg(area.height())
        : QStringLiteral("Drag to capture     ·     Esc to cancel"));
}

void Selector::mousePressEvent(QMouseEvent *e) {
    if (e->button() == Qt::RightButton) { close(); return; }
    if (e->button() != Qt::LeftButton) return;
    origin = end = pointer = e->pos();
    dragging = true;
    update(hint);
}

void Selector::drag(QPoint point) {
    auto before = area;
    QRegion dirty(badge());
    if (moving) {
        auto delta = point - pointer;
        delta.rx() = qBound(-qMin(origin.x(), end.x()), delta.x(), width() - qMax(origin.x(), end.x()));
        delta.ry() = qBound(-qMin(origin.y(), end.y()), delta.y(), height() - qMax(origin.y(), end.y()));
        origin += delta;
        end += delta;
    } else {
        end = point;
        if (end.x() == width() - 1) end.rx()++;
        if (end.y() == height() - 1) end.ry()++;
    }
    pointer = point;
    area = QRect(qMin(origin.x(), end.x()), qMin(origin.y(), end.y()),
                 qAbs(end.x() - origin.x()), qAbs(end.y() - origin.y())).intersected(rect());
    // Redraw only the strips that changed, including the corner strokes.
    auto changed = QRegion(before).xored(area);
    for (const QRect &r : changed) dirty += r.adjusted(-18, -18, 18, 18);
    update(dirty + badge());
}

void Selector::mouseMoveEvent(QMouseEvent *e) {
    if (dragging) drag(e->pos());
}

void Selector::mouseReleaseEvent(QMouseEvent *e) {
    if (e->button() != Qt::LeftButton || !dragging) return;
    if (pointer != e->pos()) drag(e->pos());
    if (area.isEmpty()) {
        dragging = moving = false;
        update(hint);
        return;
    }
    auto image = frame.copy(area);
    close();
    selected(std::move(image));
}

void Selector::keyPressEvent(QKeyEvent *e) {
    if (e->key() == Qt::Key_Escape) close();
    if (e->key() == Qt::Key_Space && dragging) moving = true;
}

void Selector::keyReleaseEvent(QKeyEvent *e) {
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) moving = false;
}
