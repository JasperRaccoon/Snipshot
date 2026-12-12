#pragma once

#include <QAbstractNativeEventFilter>
#include <QImage>
#include <array>
#include <functional>

enum class Mode { Full, Region, Window, Screen };
struct Binding {
    Mode mode;
    char digit;
    const char *command;
    const char *label;
};
inline constexpr Binding bindings[] = {
    {Mode::Full,   '3', "--full",   "Entire desktop"},
    {Mode::Region, '4', "--region", "Selected area"},
    {Mode::Window, '5', "--window", "Active window"},
    {Mode::Screen, '6', "--screen", "Current display"},
};

class Shortcuts : public QAbstractNativeEventFilter {
public:
    explicit Shortcuts(std::function<void(Mode)> trigger);
    ~Shortcuts() override;
    bool nativeEventFilter(const QByteArray &, void *, long *) override;
    QByteArray status() const;
private:
    void bind();
    std::function<void(Mode)> trigger;
    std::array<uint8_t, std::size(bindings)> codes{};
    uint32_t lastPress = 0;
};

void prepareCapture();
void skipCloseAnimation(WId window);
QRect desktopBounds();
QRect activeWindowBounds();
QImage capture(const QRect &bounds, bool *shared = nullptr);
int benchmark();
