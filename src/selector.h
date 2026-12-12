#pragma once

#include <QWidget>
#include <functional>

class Selector final : public QWidget {
public:
    explicit Selector(QImage frame, QRect desktop, QRect screen);
    std::function<void(QImage)> selected;
    void start();
private:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void keyReleaseEvent(QKeyEvent *) override;
    void drag(QPoint point);
    QRect badge() const;

    QImage frame;
    QRect hint, area;
    QPoint origin, end, pointer;
    bool dragging = false;
    bool moving = false;
};
