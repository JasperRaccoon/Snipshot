#pragma once

#include <QWidget>
#include "capture.h"

enum class Action { Copy, Save, SaveAs, Dismiss };

class Panel final : public QWidget {
public:
    Panel(const QImage &image, Mode mode, const QRect &available);
    std::function<void(Action)> choose;
    void setBusy(bool busy);
private:
    void keyPressEvent(QKeyEvent *) override;
    void paintEvent(QPaintEvent *) override;

    QString title, details;
    QImage preview;
    QRect photo;
    bool busy = false;
};

QWidget *showToast(const QRect &available, const QString &message, bool error = false);
