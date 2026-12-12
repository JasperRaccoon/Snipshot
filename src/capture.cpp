#include "capture.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QScreen>
#include <QPixmap>
#include <QTextStream>
#include <cstring>
#include <QX11Info>
#include <xcb/shm.h>
#include <sys/shm.h>
#include <memory>

namespace {
auto *connection() { return QX11Info::connection(); }
xcb_window_t root() { return QX11Info::appRootWindow(); }

template <class T>
auto reply(T *p) { return std::unique_ptr<T, decltype(&free)>(p, free); }

xcb_atom_t atom(const char *name) {
    auto c = connection();
    auto result = reply(xcb_intern_atom_reply(c, xcb_intern_atom(c, false, strlen(name), name), nullptr));
    return result ? result->atom : 0;
}

// Only recycle an unshared frame. The clipboard and the PNG worker may
// still be reading a previous shot when another shortcut arrives.
class SharedBuffer {
    std::shared_ptr<uchar> data;
    size_t capacity = 0;
    xcb_shm_seg_t segment = 0;

    static size_t bytes(QSize size) {
        return size_t(size.width()) * size.height() * 4;
    }

    // Final QImage release may happen on the PNG worker. Keep the mapping
    // alive until the used pixels are scrubbed, without touching XCB there.
    struct Frame {
        std::shared_ptr<uchar> pixels;
        size_t length;
        ~Frame() { std::memset(pixels.get(), 0, length); }
    };

    bool allocate(size_t length) {
        int id = shmget(IPC_PRIVATE, length, IPC_CREAT | 0600);
        if (id == -1) return false;
        void *ptr = shmat(id, nullptr, 0);
        shmctl(id, IPC_RMID, nullptr); // Linux permits attaching until the last detach.
        if (ptr == reinterpret_cast<void *>(-1)) return false;

        auto c = connection();
        auto seg = xcb_generate_id(c);
        if (reply(xcb_request_check(c, xcb_shm_attach_checked(c, seg, id, false)))) {
            shmdt(ptr);
            return false;
        }
        if (segment) xcb_shm_detach(c, segment);
        segment = seg;
        data.reset(static_cast<uchar *>(ptr), shmdt);
        capacity = length;
        return true;
    }
public:
    void prepare() {
        auto length = bytes(desktopBounds().size());
        if (!data && length && allocate(length)) std::memset(data.get(), 0, length);
    }

    QImage read(QRect r) {
        auto length = bytes(r.size());
        if ((capacity < length || data.use_count() != 1) && !allocate(length)) return {};
        auto c = connection();
        auto cookie = xcb_shm_get_image(c, root(), r.x(), r.y(), r.width(), r.height(),
                                        UINT32_MAX, XCB_IMAGE_FORMAT_Z_PIXMAP, segment, 0);
        auto pixels = reply(xcb_shm_get_image_reply(c, cookie, nullptr));
        if (!pixels || pixels->size != length) return {};
        return QImage(data.get(), r.width(), r.height(), r.width() * 4, QImage::Format_RGB32,
                      [](void *p) { delete static_cast<Frame *>(p); }, new Frame{data, length});
    }
};

SharedBuffer buffer;

bool hasShm() {
    static const bool shm = xcb_get_extension_data(connection(), &xcb_shm_id)->present;
    return shm;
}

bool nativePixelFormat() {
    auto setup = xcb_get_setup(connection());
    if (setup->image_byte_order != XCB_IMAGE_ORDER_LSB_FIRST) return false;
    auto screens = xcb_setup_roots_iterator(setup);
    while (screens.rem && screens.data->root != root()) xcb_screen_next(&screens);
    if (!screens.rem || screens.data->root_depth != 24) return false;
    for (auto f = xcb_setup_pixmap_formats_iterator(setup); f.rem; xcb_format_next(&f))
        if (f.data->depth == 24) return f.data->bits_per_pixel == 32;
    return false;
}
}

QRect desktopBounds() {
    return qApp->primaryScreen()->virtualGeometry();
}

void prepareCapture() {
    if (nativePixelFormat() && hasShm()) buffer.prepare();
}

void skipCloseAnimation(WId window) {
    // Let KWin drop the old surface immediately on fast consecutive shots.
    static const auto property = atom("_KDE_NET_WM_SKIP_CLOSE_ANIMATION");
    const uint32_t enabled = 1;
    if (property) xcb_change_property(connection(), XCB_PROP_MODE_REPLACE, window,
                                      property, XCB_ATOM_CARDINAL, 32, 1, &enabled);
}

QRect activeWindowBounds() {
    auto c = connection();
    static const auto active = atom("_NET_ACTIVE_WINDOW");
    static const auto frame = atom("_NET_FRAME_EXTENTS");
    auto prop = reply(xcb_get_property_reply(c, xcb_get_property(c, false, root(), active,
                       XCB_ATOM_WINDOW, 0, 1), nullptr));
    if (!prop || xcb_get_property_value_length(prop.get()) != 4) return {};
    auto id = *static_cast<xcb_window_t *>(xcb_get_property_value(prop.get()));
    if (!id || id == root()) return {};

    auto geoCookie = xcb_get_geometry(c, id);
    auto posCookie = xcb_translate_coordinates(c, id, root(), 0, 0);
    auto extCookie = xcb_get_property(c, false, id, frame, XCB_ATOM_CARDINAL, 0, 4);
    auto geo = reply(xcb_get_geometry_reply(c, geoCookie, nullptr));
    auto pos = reply(xcb_translate_coordinates_reply(c, posCookie, nullptr));
    auto ext = reply(xcb_get_property_reply(c, extCookie, nullptr));
    if (!geo || !pos) return {};
    QRect bounds(pos->dst_x, pos->dst_y, geo->width, geo->height);
    if (ext && xcb_get_property_value_length(ext.get()) == 16) {
        auto margins = static_cast<int32_t *>(xcb_get_property_value(ext.get()));
        bounds.adjust(-margins[0], -margins[2], margins[1], margins[3]);
    }
    return bounds.intersected(desktopBounds());
}

QImage capture(const QRect &r, bool *shared) {
    if (shared) *shared = false;
    if (r.isEmpty()) return {};
    auto c = connection();
    static const bool native = nativePixelFormat();
    if (!native) {
        auto screen = qApp->primaryScreen();
        auto local = r.translated(-screen->geometry().topLeft());
        return screen->grabWindow(0, local.x(), local.y(), r.width(), r.height()).toImage();
    }
    if (hasShm()) {
        auto image = buffer.read(r);
        if (!image.isNull()) {
            if (shared) *shared = true;
            return image;
        }
    }
    auto cookie = xcb_get_image(c, XCB_IMAGE_FORMAT_Z_PIXMAP, root(), r.x(), r.y(),
                                r.width(), r.height(), UINT32_MAX);
    auto pixels = reply(xcb_get_image_reply(c, cookie, nullptr));
    if (!pixels || xcb_get_image_data_length(pixels.get()) != r.width() * r.height() * 4)
        return {};
    auto data = xcb_get_image_data(pixels.get());
    return QImage(data, r.width(), r.height(), r.width() * 4, QImage::Format_RGB32, free, pixels.release());
}

Shortcuts::Shortcuts(std::function<void(Mode)> action) : trigger(std::move(action)) {
    bind();
    qApp->installNativeEventFilter(this);
}

Shortcuts::~Shortcuts() {
    qApp->removeNativeEventFilter(this);
}

void Shortcuts::bind() {
    auto c = connection();
    auto setup = xcb_get_setup(c);
    auto mapping = reply(xcb_get_keyboard_mapping_reply(c, xcb_get_keyboard_mapping(c,
        setup->min_keycode, setup->max_keycode - setup->min_keycode + 1), nullptr));
    if (!mapping) return;
    auto symbols = xcb_get_keyboard_mapping_keysyms(mapping.get());
    // Mod4 = Super, Mod2 = Num Lock on the standard XKB PC map.
    constexpr int mods = XCB_MOD_MASK_4 | XCB_MOD_MASK_SHIFT;
    constexpr int locks[] = {0, XCB_MOD_MASK_LOCK, XCB_MOD_MASK_2, XCB_MOD_MASK_LOCK | XCB_MOD_MASK_2};
    for (auto code : codes)
        if (code) for (int lock : locks) xcb_ungrab_key(c, code, root(), mods | lock);
    codes.fill(0);
    for (size_t i = 0; i < codes.size(); ++i) {
        for (int key = setup->min_keycode; key <= setup->max_keycode; ++key) {
            auto sym = symbols[(key - setup->min_keycode) * mapping->keysyms_per_keycode];
            if (sym != uint32_t(bindings[i].digit)) continue;
            bool ok = true;
            for (int lock : locks) {
                auto grab = xcb_grab_key_checked(c, false, root(), mods | lock, key,
                                                  XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC);
                if (reply(xcb_request_check(c, grab))) ok = false;
            }
            if (ok) codes[i] = key;
            else for (int lock : locks) xcb_ungrab_key(c, key, root(), mods | lock);
            break;
        }
    }
    xcb_flush(c);
}

QByteArray Shortcuts::status() const {
    QByteArray out;
    for (size_t i = 0; i < codes.size(); ++i) {
        out += QByteArray("Super+Shift+") + bindings[i].digit + "  " + bindings[i].command
               + (codes[i] ? "  ready\n" : "  unavailable\n");
    }
    return out;
}

bool Shortcuts::nativeEventFilter(const QByteArray &type, void *message, long *) {
    if (type != "xcb_generic_event_t") return false;
    auto event = static_cast<xcb_generic_event_t *>(message);
    if ((event->response_type & 127) == XCB_MAPPING_NOTIFY) {
        if (static_cast<xcb_mapping_notify_event_t *>(message)->request == XCB_MAPPING_KEYBOARD)
            bind();
        return false;
    }
    if ((event->response_type & 127) != XCB_KEY_PRESS) return false;
    auto key = static_cast<xcb_key_press_event_t *>(message);
    if (key->event != root()) return false;
    for (size_t i = 0; i < codes.size(); ++i) {
        if (!codes[i] || key->detail != codes[i]) continue;
        xcb_ungrab_keyboard(connection(), key->time);
        QX11Info::setAppUserTime(key->time);
        auto delta = key->time - lastPress;
        lastPress = key->time;
        if (delta > 150) trigger(bindings[i].mode);
        return true;
    }
    return false;
}

int benchmark() {
    auto r = desktopBounds();
    prepareCapture();
    QVector<double> ms;
    double first = 0;
    bool shared = false;
    for (int i = 0; i < 31; ++i) {
        QElapsedTimer clock;
        clock.start();
        auto frame = capture(r, &shared);
        if (frame.isNull()) return 1;
        auto elapsed = clock.nsecsElapsed() / 1e6;
        if (i) ms.append(elapsed);
        else first = elapsed;
    }
    std::sort(ms.begin(), ms.end());
    QTextStream(stdout) << r.width() << 'x' << r.height() << (shared ? " MIT-SHM" : " fallback")
        << "  first " << first << " ms  30 warm captures  median " << (ms[14] + ms[15]) / 2
        << " ms  p95 " << ms[28] << " ms\n";
    return 0;
}
