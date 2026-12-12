#include "panel.h"
#include "output.h"

#include <QAbstractButton>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QX11Info>

namespace {
const QColor mint("#77f0c2");
const QColor ink("#112820");
const QColor paper("#f6f7fa");
const QColor muted("#adb4c1");

void clipUncomposited(QWidget *window, int radius) {
    if (QX11Info::isCompositingManagerRunning()) return;
    QPainterPath shape;
    shape.addRoundedRect(window->rect().adjusted(10, 10, -10, -10), radius, radius);
    window->setMask(QRegion(shape.toFillPolygon().toPolygon()));
}

QFont label(int size, int weight = QFont::Normal) {
    QFont f;
    f.setPixelSize(size);
    f.setWeight(weight);
    return f;
}

void surface(QPainter &p, QRect rect, int radius) {
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 15));
    for (int i = 1; i <= 8; ++i)
        p.drawRoundedRect(rect.adjusted(-i, -i + 2, i, i + 2), radius + i, radius + i);
    p.setBrush(QColor("#191c23"));
    p.setPen(QColor("#484b54"));
    p.drawRoundedRect(rect, radius, radius);
}

void symbol(QPainter &p, Action action, QPoint origin, QColor color) {
    p.save();
    p.translate(origin);
    p.setPen(QPen(color, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    switch (action) {
    case Action::Copy:
        p.drawRoundedRect(QRectF(6, 6, 10, 10), 2, 2);
        p.drawPolyline(QPolygonF({{3, 12}, {2, 12}, {2, 2}, {12, 2}, {12, 3}}));
        break;
    case Action::Save:
        p.drawLine(9, 2, 9, 11);
        p.drawPolyline(QPolygonF({{5, 7}, {9, 11}, {13, 7}}));
        p.drawPolyline(QPolygonF({{2, 12}, {2, 16}, {16, 16}, {16, 12}}));
        break;
    case Action::SaveAs:
        p.drawPolygon(QPolygonF({{1, 15}, {1, 3}, {7, 3}, {9, 5}, {17, 5}, {17, 15}}));
        p.drawLine(2, 8, 16, 8);
        break;
    case Action::Dismiss:
        p.drawLine(4, 4, 14, 14);
        p.drawLine(4, 14, 14, 4);
        break;
    }
    p.restore();
}

class Button final : public QAbstractButton {
public:
    Button(QWidget *parent, Action action, QString name, QString key, QString hint)
        : QAbstractButton(parent), action(action), key(std::move(key)) {
        setText(name);
        setAccessibleName(name);
        setToolTip(hint);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
    }
private:
    Action action;
    QString key;
    void enterEvent(QEvent *) override { update(); }
    void leaveEvent(QEvent *) override { update(); }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        bool close = action == Action::Dismiss;
        bool primary = action == Action::Copy;
        auto fill = primary ? mint : QColor("#30343e");
        if (isDown()) fill = fill.darker(120);
        else if (underMouse()) fill = fill.lighter(primary ? 110 : 130);
        else if (close) fill = Qt::transparent;
        p.setBrush(fill);
        p.setPen(hasFocus() ? QPen(paper, 1.5) : QPen(Qt::NoPen));
        p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 9, 9);
        if (close) {
            symbol(p, action, QPoint(7, 7), underMouse() ? paper : muted);
            return;
        }

        auto color = primary ? ink : paper;
        p.setFont(label(13, QFont::DemiBold));
        int left = (width() - p.fontMetrics().horizontalAdvance(text()) - 24 - 28) / 2;
        symbol(p, action, QPoint(left, height()/2 - 9), color);
        p.setPen(color);
        p.drawText(rect().adjusted(left + 24, 0, 0, 0), Qt::AlignVCenter, text());
        QRect keycap(width() - left - 21, height()/2 - 10, 21, 20);
        p.setPen(Qt::NoPen);
        p.setBrush(primary ? QColor(0, 40, 35, 29) : QColor(255, 255, 255, 23));
        p.drawRoundedRect(keycap, 5, 5);
        p.setPen(primary ? ink : QColor("#d3d6df"));
        if (action == Action::Save) {
            p.translate(keycap.topLeft());
            p.setPen(QPen(color, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(QPolygonF({{15, 6}, {15, 11}, {5, 11}, {8, 8}}));
            p.drawLine(5, 11, 8, 14);
        } else {
            p.setFont(label(11, QFont::DemiBold));
            p.drawText(keycap, Qt::AlignCenter, key);
        }
    }
};

class Toast final : public QWidget {
public:
    Toast(const QString &text, bool error)
        : QWidget(nullptr, Qt::ToolTip | Qt::X11BypassWindowManagerHint | Qt::WindowTransparentForInput),
          message(text), error(error) {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_DeleteOnClose);
        setFont(label(14, QFont::DemiBold));
        resize(fontMetrics().horizontalAdvance(message) + 82, 68);
        clipUncomposited(this, 14);
    }
private:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        surface(p, rect().adjusted(10, 10, -10, -10), 14);
        p.setPen(QPen(error ? QColor("#ff887a") : mint, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (error) p.drawText(QRect(24, 10, 22, 48), Qt::AlignCenter, "!");
        else p.drawPolyline(QPolygonF({{27, 34}, {32, 39}, {41, 29}}));
        p.setPen(paper);
        p.drawText(rect().adjusted(52, 0, 0, 0), Qt::AlignVCenter, message);
    }
    QString message;
    bool error;
};
}

QWidget *showToast(const QRect &available, const QString &message, bool error) {
    auto toast = new Toast(message, error);
    toast->move(available.bottomRight() - QPoint(toast->width() + 10, toast->height() + 10));
    skipCloseAnimation(toast->winId());
    toast->show();
    QTimer::singleShot(error ? 2800 : 1250, toast, &QWidget::close);
    return toast;
}

Panel::Panel(const QImage &image, Mode mode, const QRect &available)
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint) {
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle("Snipshot — Screenshot");
    for (auto binding : bindings) if (binding.mode == mode) title = binding.label;
    details = QString("%1 × %2 px   ·   PNG").arg(image.width()).arg(image.height());
    setAccessibleName(title + ", " + details);

    constexpr int width = 442;
    int photoHeight = qBound(94, qRound(388.0 * image.height() / image.width()), 208);
    photo = QRect(27, 78, 388, photoHeight);
    setFixedSize(width, photo.bottom() + 87);
    clipUncomposited(this, 19);
    move(available.bottomRight() - QPoint(width + 10, height() + 10));
    // Keep the entire frame visible, including the edges of wide desktops.
    preview = image.scaled(photo.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);

    auto add = [this](Action action, QRect box, QString name, QString key, QString hint) {
        auto button = new Button(this, action, name, key, hint);
        button->setGeometry(box);
        connect(button, &QAbstractButton::clicked, this, [this, action] {
            if (!busy) choose(action);
        });
    };
    int y = photo.bottom() + 15;
    add(Action::Copy, {26, y, 116, 44}, "Copy", "C", "Copy to clipboard  (Ctrl+C)");
    add(Action::Save, {148, y, 116, 44}, "Save", "", "Save to " + picturesFolder() + "  (Enter)");
    add(Action::SaveAs, {270, y, 146, 44}, "Save as…", "S", "Choose a name and folder  (S)");
    add(Action::Dismiss, {385, 27, 32, 32}, "Discard", "", "Discard  (Esc)");
    setFocusPolicy(Qt::StrongFocus);
    setFocus();
    skipCloseAnimation(winId());
}

void Panel::setBusy(bool value) {
    busy = value;
    setCursor(value ? Qt::BusyCursor : Qt::ArrowCursor);
    for (auto b : findChildren<QAbstractButton *>()) b->setEnabled(!busy);
    update();
}

void Panel::paintEvent(QPaintEvent *) {
    QPainter p(this);
    surface(p, rect().adjusted(10, 10, -10, -10), 19);
    p.setPen(paper);
    p.setFont(label(16, QFont::DemiBold));
    p.drawText(QRect(29, 22, 340, 23), Qt::AlignVCenter, busy ? "Saving…" : title);
    p.setFont(label(13));
    p.setPen(muted);
    p.drawText(QRect(29, 45, 340, 21), Qt::AlignVCenter, details);
    QPainterPath clip;
    clip.addRoundedRect(photo, 9, 9);
    p.setClipPath(clip);
    p.fillRect(photo, QColor("#101217"));
    p.drawImage(photo.x() + (photo.width() - preview.width()) / 2,
                photo.y() + (photo.height() - preview.height()) / 2, preview);
    p.setClipping(false);
    p.setPen(QColor(255, 255, 255, 34));
    p.setBrush(Qt::NoBrush);
    p.drawPath(clip);
}

void Panel::keyPressEvent(QKeyEvent *e) {
    if (busy) return;
    if (e->matches(QKeySequence::SaveAs)
        || (e->key() == Qt::Key_S && e->modifiers() == (Qt::ControlModifier | Qt::ShiftModifier))) {
        choose(Action::SaveAs);
        return;
    }
    if (e->matches(QKeySequence::Save)) { choose(Action::Save); return; }
    if (e->matches(QKeySequence::Copy)) { choose(Action::Copy); return; }
    if (e->modifiers() & (Qt::MetaModifier | Qt::AltModifier | Qt::ControlModifier)) return;
    switch (e->key()) {
    case Qt::Key_Escape: choose(Action::Dismiss); break;
    case Qt::Key_C: choose(Action::Copy); break;
    case Qt::Key_S: choose(Action::SaveAs); break;
    case Qt::Key_Enter:
    case Qt::Key_Return:
        if (auto b = qobject_cast<QAbstractButton *>(focusWidget())) b->click();
        else choose(Action::Save);
        break;
    default: QWidget::keyPressEvent(e);
    }
}
