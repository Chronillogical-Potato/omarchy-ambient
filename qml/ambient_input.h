// Live inputs for QML scenes: the pointer (also while it is over windows), the
// first game controller, how busy the CPU is, and the music that is playing.
// Each one starts on its first use, so a scene that never reads it pays nothing.
#pragma once

#include <QCursor>
#include <QDir>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QKeyEvent>
#include <QLocalSocket>
#include <QMatrix4x4>
#include <QMouseEvent>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QQuickWindow>
#include <QRect>
#include <QSocketNotifier>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <chrono>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <linux/input.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <unistd.h>
#include <utility>

// Where the pointer is on this output, -1..1 on both axes with y up.
//
// A layer surface only gets pointer events while nothing covers it, so on
// Hyprland the position is also asked for over its request socket: 30 times a
// second while the pointer moves, 4 while it rests.
class AmbientPointer : public QObject {
    Q_OBJECT
    Q_PROPERTY(double x READ x NOTIFY moved)
    Q_PROPERTY(double y READ y NOTIFY moved)
    Q_PROPERTY(bool inside READ inside NOTIFY moved)
    Q_PROPERTY(double idleSeconds READ idleSeconds)
    Q_PROPERTY(int buttons READ buttons NOTIFY buttonsChanged)

public:
    explicit AmbientPointer(QObject *parent = nullptr) : QObject(parent) {
        m_poll.setInterval(33);
        connect(&m_poll, &QTimer::timeout, this, &AmbientPointer::ask);
        connect(&m_socket, &QLocalSocket::connected, this, [this]() {
            m_socket.write("j/cursorpos");
            m_socket.flush();
        });
        connect(&m_socket, &QLocalSocket::readyRead, this, [this]() { m_reply += m_socket.readAll(); });
        connect(&m_socket, &QLocalSocket::disconnected, this, &AmbientPointer::answer);

        const QByteArray runtime = qgetenv("XDG_RUNTIME_DIR");
        const QByteArray instance = qgetenv("HYPRLAND_INSTANCE_SIGNATURE");
        if (!runtime.isEmpty() && !instance.isEmpty()) {
            m_path = QString::fromLocal8Bit(runtime + "/hypr/" + instance + "/.socket.sock");
        }
    }

    double x() const { return m_x; }
    double y() const { return m_y; }
    bool inside() const { return m_inside; }
    // Those pressed on the desktop and still down, wherever it has gone since.
    int buttons() const { return m_buttons; }
    double idleSeconds() const {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - m_lastMove).count();
    }

    // `globalRect` is the surface in the compositor's logical coordinates.
    void attach(QQuickWindow *window, const QRect &globalRect, bool poll) {
        m_window = window;
        m_global = globalRect;
        window->installEventFilter(this);
        if (poll && !m_path.isEmpty()) m_poll.start();
    }

    // Presses reach a scene only when the desktop itself is clicked.
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (watched == m_window) {
            switch (event->type()) {
            case QEvent::MouseMove:
                place(static_cast<QMouseEvent *>(event)->position());
                break;
            case QEvent::MouseButtonRelease:
                hold(static_cast<QMouseEvent *>(event)->buttons());
                break;
            case QEvent::Leave:
                hold(0);
                break;
            case QEvent::MouseButtonPress:
                place(static_cast<QMouseEvent *>(event)->position());
                hold(static_cast<QMouseEvent *>(event)->buttons());
                emit pressed(m_x, m_y, static_cast<QMouseEvent *>(event)->button());
                break;
            case QEvent::Wheel:
                emit wheel(static_cast<QWheelEvent *>(event)->angleDelta().y() / 120.0);
                break;
            default:
                break;
            }
        }
        return QObject::eventFilter(watched, event);
    }

signals:
    void moved();
    void pressed(double x, double y, int button);
    void wheel(double steps);
    void buttonsChanged();

private:
    void hold(int buttons) {
        if (buttons == m_buttons) return;
        m_buttons = buttons;
        emit buttonsChanged();
    }

    void place(const QPointF &p) {
        if (!m_window || m_window->width() <= 0 || m_window->height() <= 0) return;
        const double x = p.x() / m_window->width() * 2.0 - 1.0;
        const double y = 1.0 - p.y() / m_window->height() * 2.0;
        const bool inside = std::abs(x) <= 1.0 && std::abs(y) <= 1.0;
        if (std::abs(x - m_x) < 1e-4 && std::abs(y - m_y) < 1e-4 && inside == m_inside) return;
        // The first answer is where the pointer already was, not a movement.
        if (m_known) m_lastMove = std::chrono::steady_clock::now();
        m_known = true;
        m_x = x;
        m_y = y;
        m_inside = inside;
        emit moved();
    }

    void ask() {
        const int want = idleSeconds() < 1.5 ? 33 : 250;
        if (m_poll.interval() != want) m_poll.setInterval(want);
        // A request still in flight (a busy compositor) is left alone.
        if (m_socket.state() != QLocalSocket::UnconnectedState) return;
        m_reply.clear();
        m_socket.connectToServer(m_path);
    }

    void answer() {
        // {"x": 812, "y": 433}
        auto number = [this](const char *key, double &out) {
            const int at = m_reply.indexOf(key);
            if (at < 0) return false;
            const int colon = m_reply.indexOf(':', at);
            if (colon < 0) return false;
            char *end = nullptr;
            const char *start = m_reply.constData() + colon + 1;
            out = std::strtod(start, &end);
            return end != start;
        };
        double gx = 0, gy = 0;
        if (number("\"x\"", gx) && number("\"y\"", gy)) {
            place(QPointF(gx - m_global.x(), gy - m_global.y()));
            if (idleSeconds() < 1.5 && m_poll.interval() != 33) m_poll.setInterval(33);
        }
    }

    QPointer<QQuickWindow> m_window;
    QRect m_global;
    QTimer m_poll;
    QLocalSocket m_socket;
    QString m_path;
    QByteArray m_reply;
    double m_x = 0, m_y = 0;
    int m_buttons = 0;
    bool m_inside = false, m_known = false;
    std::chrono::steady_clock::time_point m_lastMove = std::chrono::steady_clock::now() - std::chrono::hours(1);
};

// How much of the background the windows leave to be seen, in percent, as Ambient's
// Hyprland plugin tells it. Without the plugin it is never known.
class AmbientSight : public QObject {
    Q_OBJECT

public:
    AmbientSight(const QString &output, QObject *parent) : QObject(parent), m_output(output.toUtf8()) {
        const QByteArray runtime = qgetenv("XDG_RUNTIME_DIR"), instance = qgetenv("HYPRLAND_INSTANCE_SIGNATURE");
        if (runtime.isEmpty() || instance.isEmpty() || output.isEmpty()) return;
        m_path = QString::fromLocal8Bit(runtime + "/hypr/" + instance);
        connect(&m_events, &QLocalSocket::readyRead, this, &AmbientSight::hear);
        connect(&m_events, &QLocalSocket::connected, this, &AmbientSight::look);
        connect(&m_events, &QLocalSocket::disconnected, &m_retry, qOverload<>(&QTimer::start));
        m_retry.setSingleShot(true);
        m_retry.setInterval(2000);
        connect(&m_retry, &QTimer::timeout, this, &AmbientSight::listen);
        m_soon.setSingleShot(true);
        m_soon.setInterval(60);
        connect(&m_soon, &QTimer::timeout, this, &AmbientSight::look);
        listen();
    }

signals:
    void seen(double percent);

private:
    void listen() { m_events.connectToServer(m_path + QStringLiteral("/.socket2.sock")); }

    void hear() {
        m_line += m_events.readAll();
        for (int end; (end = m_line.indexOf('\n')) >= 0; m_line.remove(0, end + 1)) {
            const QByteArray line = m_line.left(end);
            if ((line == "ambient_rects>>" + m_output || line.startsWith("ambient>>" + m_output + ',')) && !m_soon.isActive()) m_soon.start();
        }
    }

    // Each line is `OUTPUT STATE PERCENT`.
    void look() {
        auto *socket = new QLocalSocket(this);
        connect(socket, &QLocalSocket::connected, socket, [socket]() {
            socket->write("ambient");
            socket->flush();
        });
        connect(socket, &QLocalSocket::disconnected, this, [this, socket]() {
            const QList<QByteArray> lines = socket->readAll().split('\n');
            socket->deleteLater();
            for (const QByteArray &line : lines) {
                const QList<QByteArray> words = line.simplified().split(' ');
                bool number = false;
                const double percent = words.size() == 3 ? words[2].toDouble(&number) : 0;
                if (number && words[0] == m_output) emit seen(percent);
            }
        });
        connect(socket, &QLocalSocket::errorOccurred, socket, [socket](QLocalSocket::LocalSocketError e) {
            if (e != QLocalSocket::PeerClosedError) socket->deleteLater();
        });
        socket->connectToServer(m_path + QStringLiteral("/.socket.sock"));
    }

    QByteArray m_output, m_line;
    QString m_path;
    QLocalSocket m_events;
    QTimer m_retry, m_soon;
};

// The keys of a game, while the desktop itself has the focus.
//
// A background never takes the keyboard from a window: the surface only accepts
// it while Hyprland says that no window is focused, and gives it back as soon as
// one is. Only the few keys below are heard, by their place on the keyboard, so
// that `w a s d` lie together on every layout; the rest is not even looked at.
class AmbientKeys : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool focused READ focused NOTIFY focusedChanged)
    Q_PROPERTY(QStringList held READ held NOTIFY changed)

public:
    explicit AmbientKeys(QObject *parent = nullptr) : QObject(parent) {
        const QByteArray runtime = qgetenv("XDG_RUNTIME_DIR");
        const QByteArray instance = qgetenv("HYPRLAND_INSTANCE_SIGNATURE");
        if (!runtime.isEmpty() && !instance.isEmpty()) {
            m_path = QString::fromLocal8Bit(runtime + "/hypr/" + instance);
        }
        connect(&m_events, &QLocalSocket::readyRead, this, &AmbientKeys::hear);
        connect(&m_events, &QLocalSocket::connected, this, &AmbientKeys::resync);
        connect(&m_events, &QLocalSocket::disconnected, this, [this]() {
            // Nobody left to say when a window takes over.
            want(false);
            m_retry.start(2000);
        });
        m_retry.setSingleShot(true);
        connect(&m_retry, &QTimer::timeout, this, &AmbientKeys::listen);
        m_nudge.setSingleShot(true);
        connect(&m_nudge, &QTimer::timeout, this, &AmbientKeys::nudge);
    }

    bool focused() const { return m_focused; }
    QStringList held() const { return m_held; }

    // Without `manage` the surface keeps whatever keyboard mode it was given.
    void attach(QQuickWindow *window, const QRect &globalRect, bool manage) {
        if (m_window) return;
        m_window = window;
        m_global = globalRect;
        window->installEventFilter(this);
        m_manage = manage && !m_path.isEmpty();
        if (m_manage) listen();
    }

    // After a pause events may be missing: ask who has the focus now.
    void resync() {
        if (!m_manage) return;
        m_opened.clear();
        ask("j/activewindow", [this](const QByteArray &reply) {
            if (reply.trimmed().startsWith('{')) want(!reply.contains("\"address\""));
        });
    }

    bool eventFilter(QObject *watched, QEvent *event) override {
        if (watched == m_window) {
            switch (event->type()) {
            case QEvent::KeyPress:
            case QEvent::KeyRelease: {
                const auto *key = static_cast<QKeyEvent *>(event);
                const bool down = event->type() == QEvent::KeyPress;
                // Ctrl, Alt and Super make it somebody's shortcut.
                const bool chord = key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
                if (!key->isAutoRepeat() && !(down && chord)) hold(keyName(key), down);
                break;
            }
            case QEvent::FocusIn:
                focus(true);
                break;
            case QEvent::FocusOut:
                focus(false);
                break;
            default:
                break;
            }
        }
        return QObject::eventFilter(watched, event);
    }

signals:
    void focusedChanged();
    void changed();
    void pressed(const QString &key);
    // Whether the surface may take the keyboard now.
    void wanted(bool on);

private:
    static QString keyName(const QKeyEvent *key) {
        switch (int(key->nativeScanCode()) - 8) {
        case KEY_W: return QStringLiteral("w");
        case KEY_A: return QStringLiteral("a");
        case KEY_S: return QStringLiteral("s");
        case KEY_D: return QStringLiteral("d");
        case KEY_UP: return QStringLiteral("up");
        case KEY_LEFT: return QStringLiteral("left");
        case KEY_DOWN: return QStringLiteral("down");
        case KEY_RIGHT: return QStringLiteral("right");
        case KEY_SPACE: return QStringLiteral("space");
        case KEY_ESC: return QStringLiteral("escape");
        default: return QString();
        }
    }

    void hold(const QString &key, bool down) {
        if (key.isEmpty() || m_held.contains(key) == down) return;
        if (down) m_held.append(key);
        else m_held.removeAll(key);
        emit changed();
        if (down) emit pressed(key);
    }

    void focus(bool on) {
        if (on == m_focused) return;
        m_focused = on;
        // Keys let go elsewhere are never heard of.
        if (!on && !m_held.isEmpty()) {
            m_held.clear();
            emit changed();
        }
        emit focusedChanged();
    }

    void listen() {
        if (m_events.state() == QLocalSocket::UnconnectedState) m_events.connectToServer(m_path + QStringLiteral("/.socket2.sock"));
        if (m_events.state() == QLocalSocket::UnconnectedState) m_retry.start(2000);
    }

    void hear() {
        m_line += m_events.readAll();
        for (int end; (end = m_line.indexOf('\n')) >= 0; m_line.remove(0, end + 1)) {
            const QByteArray line = m_line.left(end);
            if (line.startsWith("activewindowv2>>")) {
                // Letting go for a new window says that none is focused, too.
                const bool none = line.size() == 16;
                if (!none) m_opened.clear();
                if (!none || m_opened.isEmpty()) want(none);
            } else if (line.startsWith("openwindow>>") && m_want) {
                // Hyprland does not focus a new window while a layer that may have
                // the keyboard has it, so step aside; letting go also makes it look
                // for one under the pointer.
                want(false);
                m_opened = line.mid(12, line.indexOf(',') - 12);
                QTimer::singleShot(90, this, &AmbientKeys::handOver);
            }
        }
    }

    // The pointer was elsewhere: the new window gets the focus it was denied, if
    // it is one to be seen here.
    void handOver() {
        if (m_opened.isEmpty()) return;
        const QByteArray opened = "0x" + m_opened;
        ask("j/activewindow", [this, opened](const QByteArray &active) {
            if (active.contains("\"address\"")) {
                m_opened.clear();
                return;
            }
            ask("j/monitors", [this, opened](const QByteArray &monitors) {
                ask("j/clients", [this, opened, monitors](const QByteArray &clients) {
                    if (onScreen(opened, clients, monitors)) {
                        ask("dispatch hl.dsp.focus({ window = \"address:" + opened + "\" })", [this, opened](const QByteArray &said) {
                            if (!said.startsWith("ok")) ask("dispatch focuswindow address:" + opened, [](const QByteArray &) {});
                        });
                    }
                    QTimer::singleShot(150, this, [this]() {
                        m_opened.clear();
                        resync();
                    });
                });
            });
        });
    }

    // Opened for the user to see: not silently on another workspace, nor one of
    // the nameless helpers of X11.
    static bool onScreen(const QByteArray &window, const QByteArray &clients, const QByteArray &monitors) {
        const QString name = QStringLiteral("name"), workspace = QStringLiteral("workspace");
        QStringList shown;
        const QJsonArray outputs = QJsonDocument::fromJson(monitors).array(), all = QJsonDocument::fromJson(clients).array();
        for (const QJsonValue &one : outputs) {
            shown << one[QStringLiteral("activeWorkspace")][name].toString() << one[QStringLiteral("specialWorkspace")][name].toString();
        }
        shown.removeAll(QString());
        for (const QJsonValue &one : all) {
            if (one[QStringLiteral("address")].toString().toLatin1() == window) {
                return !one[QStringLiteral("class")].toString().isEmpty() && shown.contains(one[workspace][name].toString());
            }
        }
        return false;
    }

    void want(bool on) {
        if (on == m_want) return;
        m_want = on;
        emit wanted(on);
        if (on) m_nudge.start(150);
        else m_nudge.stop();
    }

    // Hyprland looks again at what is under the pointer only when that moves. On
    // an empty workspace reached from the keyboard it rests, so move it to where
    // it is. A menu or a launcher over the desktop keeps the keyboard.
    void nudge() {
        if (!m_want || m_focused) return;
        ask("j/cursorpos", [this](const QByteArray &reply) {
            int x = 0, y = 0;
            const int a = reply.indexOf("\"x\":"), b = reply.indexOf("\"y\":");
            if (a < 0 || b < 0 || !m_want || m_focused) return;
            x = std::atoi(reply.constData() + a + 4);
            y = std::atoi(reply.constData() + b + 4);
            if (!m_global.contains(x, y)) return;
            const QByteArray at = QByteArray::number(x), by = QByteArray::number(y);
            ask("dispatch hl.dsp.cursor.move({ x = " + at + ", y = " + by + " })", [this, at, by](const QByteArray &said) {
                // Before its Lua configuration.
                if (!said.startsWith("ok")) ask("dispatch movecursor " + at + ' ' + by, [](const QByteArray &) {});
            });
        });
    }

    template <typename Then> void ask(const QByteArray &what, Then then) {
        auto *socket = new QLocalSocket(this);
        connect(socket, &QLocalSocket::connected, socket, [socket, what]() {
            socket->write(what);
            socket->flush();
        });
        connect(socket, &QLocalSocket::disconnected, this, [socket, then]() {
            then(socket->readAll());
            socket->deleteLater();
        });
        connect(socket, &QLocalSocket::errorOccurred, socket, [socket](QLocalSocket::LocalSocketError e) {
            if (e != QLocalSocket::PeerClosedError) socket->deleteLater();
        });
        socket->connectToServer(m_path + QStringLiteral("/.socket.sock"));
    }

    QPointer<QQuickWindow> m_window;
    QRect m_global;
    QString m_path;
    QLocalSocket m_events;
    QTimer m_retry, m_nudge;
    QByteArray m_line, m_opened;
    QStringList m_held;
    bool m_manage = false, m_want = false, m_focused = false;
};

// The first game controller, read from evdev, with sticks and triggers already
// calibrated: sticks -1..1 with y up and a dead zone, triggers 0..1.
//
// Which event node is a controller is decided from sysfs, so keyboards and
// mice are never opened, whatever groups the user is in.
class AmbientGamepad : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QString name READ name NOTIFY connectedChanged)
    Q_PROPERTY(double leftX READ leftX NOTIFY changed)
    Q_PROPERTY(double leftY READ leftY NOTIFY changed)
    Q_PROPERTY(double rightX READ rightX NOTIFY changed)
    Q_PROPERTY(double rightY READ rightY NOTIFY changed)
    Q_PROPERTY(double leftTrigger READ leftTrigger NOTIFY changed)
    Q_PROPERTY(double rightTrigger READ rightTrigger NOTIFY changed)
    Q_PROPERTY(QStringList held READ held NOTIFY changed)

public:
    explicit AmbientGamepad(QObject *parent = nullptr) : QObject(parent) {
        m_rescan.setSingleShot(true);
        connect(&m_rescan, &QTimer::timeout, this, &AmbientGamepad::scan);
        // udev grants the seat's user access a moment after the node appears.
        connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, [this]() { m_rescan.start(700); });
        m_fixed = QString::fromLocal8Bit(qgetenv("OMARCHY_AMBIENT_GAMEPAD_DEVICE"));
        if (m_fixed.isEmpty()) m_watch.addPath(QStringLiteral("/dev/input"));
        scan();
    }
    ~AmbientGamepad() override { drop(false); }

    bool connected() const { return m_fd >= 0; }
    QString name() const { return m_name; }
    double leftX() const { return m_lx; }
    double leftY() const { return m_ly; }
    double rightX() const { return m_rx; }
    double rightY() const { return m_ry; }
    double leftTrigger() const { return m_lt; }
    double rightTrigger() const { return m_rt; }
    QStringList held() const { return m_held; }

    // After a pause the queue holds a backlog, or was dropped: throw it away
    // and read where everything is now, without replaying presses.
    void resync() {
        if (m_fd < 0) return;
        input_event ev[64];
        while (::read(m_fd, ev, sizeof ev) > 0) {
        }
        m_dropped = false;
        readState();
        emit changed();
    }

signals:
    void connectedChanged();
    void changed();
    void pressed(const QString &button);

private:
    struct Axis {
        double min = -32768, max = 32767;
        bool present = false;
    };

    static bool bitSet(const QList<QByteArray> &words, int bit) {
        // sysfs prints the bitmap as longs, the most significant first.
        const int word = bit / 64;
        if (word >= words.size()) return false;
        return (words[words.size() - 1 - word].toULongLong(nullptr, 16) >> (bit % 64)) & 1ULL;
    }

    static bool isGamepad(const QString &node) {
        QFile f(QStringLiteral("/sys/class/input/") + node + QStringLiteral("/device/capabilities/key"));
        if (!f.open(QIODevice::ReadOnly)) return false;
        return bitSet(f.readAll().simplified().split(' '), BTN_GAMEPAD);
    }

    void scan() {
        if (m_fd >= 0) return;
        if (!m_fixed.isEmpty()) {
            open(m_fixed);
            return;
        }
        const QStringList nodes = QDir(QStringLiteral("/dev/input")).entryList({QStringLiteral("event*")}, QDir::System);
        for (const QString &node : nodes) {
            if (isGamepad(node) && open(QStringLiteral("/dev/input/") + node)) return;
        }
    }

    bool open(const QString &path) {
        const int fd = ::open(path.toLocal8Bit().constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) return false;
        m_fd = fd;
        char name[128] = "Controller";
        ::ioctl(fd, EVIOCGNAME(sizeof name - 1), name);
        m_name = QString::fromUtf8(name);

        // A pipe (the tests) answers no ioctl: it is a plain Xbox-style pad.
        m_live = false;
        for (int code : {ABS_X, ABS_Y, ABS_Z, ABS_RX, ABS_RY, ABS_RZ, ABS_GAS, ABS_BRAKE}) {
            Axis a;
            input_absinfo info{};
            if (::ioctl(fd, EVIOCGABS(code), &info) == 0) {
                m_live = true;
                if (info.maximum > info.minimum) {
                    a.min = info.minimum;
                    a.max = info.maximum;
                    a.present = true;
                }
            }
            m_axes[code] = a;
        }
        if (!m_live) {
            for (int code : {ABS_X, ABS_Y, ABS_RX, ABS_RY}) m_axes[code].present = true;
            for (int code : {ABS_Z, ABS_RZ}) m_axes[code] = Axis{0, 255, true};
        }
        // Pads without RX/RY (many over Bluetooth) carry the right stick on Z/RZ.
        m_stickOnZ = !m_axes[ABS_RX].present && m_axes[ABS_Z].present && m_axes[ABS_RZ].present;

        m_notifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        connect(m_notifier, &QSocketNotifier::activated, this, &AmbientGamepad::readEvents);
        readState();
        emit connectedChanged();
        emit changed();
        return true;
    }

    void drop(bool notify) {
        if (m_fd < 0) return;
        // Deleted later: this may run inside the notifier's own signal.
        m_notifier->setEnabled(false);
        m_notifier->deleteLater();
        m_notifier = nullptr;
        ::close(m_fd);
        m_fd = -1;
        m_name.clear();
        m_held.clear();
        m_lx = m_ly = m_rx = m_ry = m_lt = m_rt = 0;
        if (notify) {
            emit changed();
            emit connectedChanged();
            if (m_fixed.isEmpty()) m_rescan.start(700);
        }
    }

    double stick(int code, int value) const {
        const Axis &a = m_axes[code];
        const double v = std::clamp((value - a.min) / (a.max - a.min) * 2.0 - 1.0, -1.0, 1.0);
        constexpr double dead = 0.14;
        return std::abs(v) < dead ? 0.0 : std::copysign((std::abs(v) - dead) / (1.0 - dead), v);
    }
    double trigger(int code, int value) const {
        const Axis &a = m_axes[code];
        const double v = std::clamp((value - a.min) / (a.max - a.min), 0.0, 1.0);
        return v < 0.03 ? 0.0 : v;
    }

    void axis(int code, int value) {
        switch (code) {
        case ABS_X: m_lx = stick(code, value); break;
        case ABS_Y: m_ly = -stick(code, value); break;
        case ABS_RX: m_rx = stick(code, value); break;
        case ABS_RY: m_ry = -stick(code, value); break;
        case ABS_Z:
            if (m_stickOnZ) m_rx = stick(code, value);
            else m_lt = trigger(code, value);
            break;
        case ABS_RZ:
            if (m_stickOnZ) m_ry = -stick(code, value);
            else m_rt = trigger(code, value);
            break;
        case ABS_BRAKE: m_lt = trigger(code, value); break;
        case ABS_GAS: m_rt = trigger(code, value); break;
        case ABS_HAT0X:
            hold(QStringLiteral("left"), value < 0, true);
            hold(QStringLiteral("right"), value > 0, true);
            break;
        case ABS_HAT0Y:
            hold(QStringLiteral("up"), value < 0, true);
            hold(QStringLiteral("down"), value > 0, true);
            break;
        default: break;
        }
    }

    static QString buttonName(int code) {
        switch (code) {
        case BTN_SOUTH: return QStringLiteral("a");
        case BTN_EAST: return QStringLiteral("b");
        case BTN_NORTH: return QStringLiteral("x");
        case BTN_WEST: return QStringLiteral("y");
        case BTN_TL: return QStringLiteral("l1");
        case BTN_TR: return QStringLiteral("r1");
        case BTN_TL2: return QStringLiteral("l2");
        case BTN_TR2: return QStringLiteral("r2");
        case BTN_SELECT: return QStringLiteral("select");
        case BTN_START: return QStringLiteral("start");
        case BTN_THUMBL: return QStringLiteral("l3");
        case BTN_THUMBR: return QStringLiteral("r3");
        case BTN_DPAD_UP: return QStringLiteral("up");
        case BTN_DPAD_DOWN: return QStringLiteral("down");
        case BTN_DPAD_LEFT: return QStringLiteral("left");
        case BTN_DPAD_RIGHT: return QStringLiteral("right");
        default: return QString();
        }
    }

    void hold(const QString &button, bool down, bool announce) {
        if (button.isEmpty() || m_held.contains(button) == down) return;
        if (down) m_held.append(button);
        else m_held.removeAll(button);
        // Pads whose triggers are plain buttons still pull all the way.
        if (button == QLatin1String("l2") && !m_axes[ABS_BRAKE].present && (m_stickOnZ || !m_axes[ABS_Z].present)) m_lt = down;
        if (button == QLatin1String("r2") && !m_axes[ABS_GAS].present && (m_stickOnZ || !m_axes[ABS_RZ].present)) m_rt = down;
        if (down && announce) emit pressed(button);
    }

    void readState() {
        if (!m_live) return;
        for (int code : {ABS_X, ABS_Y, ABS_Z, ABS_RX, ABS_RY, ABS_RZ, ABS_GAS, ABS_BRAKE}) {
            input_absinfo info{};
            if (m_axes[code].present && ::ioctl(m_fd, EVIOCGABS(code), &info) == 0) axis(code, info.value);
        }
        unsigned char keys[KEY_MAX / 8 + 1] = {};
        if (::ioctl(m_fd, EVIOCGKEY(sizeof keys), keys) >= 0) {
            m_held.clear();
            for (int code = BTN_GAMEPAD; code <= BTN_THUMBR; ++code) {
                hold(buttonName(code), keys[code / 8] >> (code % 8) & 1, false);
            }
            for (int code = BTN_DPAD_UP; code <= BTN_DPAD_RIGHT; ++code) {
                hold(buttonName(code), keys[code / 8] >> (code % 8) & 1, false);
            }
        }
    }

    void readEvents() {
        input_event ev[64];
        bool any = false;
        for (;;) {
            const ssize_t n = ::read(m_fd, ev, sizeof ev);
            if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) {
                drop(true);
                return;
            }
            if (n < 0) break;
            any = true;
            for (size_t i = 0; i < size_t(n) / sizeof ev[0]; ++i) {
                if (ev[i].type == EV_SYN && ev[i].code == SYN_DROPPED) m_dropped = true;
                else if (m_dropped) continue;
                else if (ev[i].type == EV_ABS) axis(ev[i].code, ev[i].value);
                else if (ev[i].type == EV_KEY) hold(buttonName(ev[i].code), ev[i].value != 0, true);
            }
        }
        if (m_dropped) {
            m_dropped = false;
            readState();
        }
        if (any) emit changed();
    }

    QString m_fixed, m_name;
    QStringList m_held;
    QFileSystemWatcher m_watch;
    QTimer m_rescan;
    QSocketNotifier *m_notifier = nullptr;
    int m_fd = -1;
    bool m_live = false, m_stickOnZ = false, m_dropped = false;
    Axis m_axes[ABS_CNT];
    double m_lx = 0, m_ly = 0, m_rx = 0, m_ry = 0, m_lt = 0, m_rt = 0;
};

// How busy the CPU has been over the last second, 0..1 across every core.
class AmbientLoad : public QObject {
    Q_OBJECT
    Q_PROPERTY(double cpu READ cpu NOTIFY changed)

public:
    explicit AmbientLoad(QObject *parent = nullptr) : QObject(parent) {
        sample();
        connect(&m_timer, &QTimer::timeout, this, &AmbientLoad::sample);
        m_timer.start(1000);
    }
    double cpu() const { return m_cpu; }

signals:
    void changed();

private:
    void sample() {
        QFile f(QStringLiteral("/proc/stat"));
        if (!f.open(QIODevice::ReadOnly)) return;
        const QList<QByteArray> v = f.readLine().simplified().split(' ');
        if (v.size() < 9) return;
        quint64 total = 0;
        // guest time is already part of user time.
        for (int i = 1; i <= 8; ++i) total += v[i].toULongLong();
        const quint64 idle = v[4].toULongLong() + v[5].toULongLong();
        if (m_total && total > m_total) {
            m_cpu = std::clamp(1.0 - double(idle - m_idle) / double(total - m_total), 0.0, 1.0);
            emit changed();
        }
        m_total = total;
        m_idle = idle;
    }

    QTimer m_timer;
    quint64 m_total = 0, m_idle = 0;
    double m_cpu = 0;
};

// What is playing, for scenes that move to it. It listens to the monitor of the
// default output, never to a microphone, and only while something plays: the
// rest of the time a single idle `pactl subscribe` waits for a stream to start,
// so the sound card can go to sleep.
//
// Everything is 0..1 and already smoothed (a fast rise, a slow fall), relative
// to how loud the music has been lately, so a quiet song moves a scene as much
// as a loud one. In silence it is all 0.
class AmbientAudio : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
    Q_PROPERTY(double level READ level NOTIFY changed)
    Q_PROPERTY(double bass READ bass NOTIFY changed)
    Q_PROPERTY(double mid READ mid NOTIFY changed)
    Q_PROPERTY(double treble READ treble NOTIFY changed)
    Q_PROPERTY(double kick READ kick NOTIFY changed)
    Q_PROPERTY(double energy READ energy NOTIFY changed)
    Q_PROPERTY(QMatrix4x4 spectrum READ spectrum NOTIFY changed)

public:
    static constexpr int BANDS = 16;

    explicit AmbientAudio(QObject *parent = nullptr) : QObject(parent) {
        for (int i = 0; i < BLOCK; ++i) {
            m_window[i] = float(0.5 - 0.5 * std::cos(2.0 * M_PI * i / (BLOCK - 1)));
        }
        for (int b = 0; b < BANDS; ++b) {
            // Evenly spaced to the ear, 50 Hz to 9 kHz. Music has less and less
            // of the higher ones, so they count for more.
            const double hz = 50.0 * std::pow(180.0, double(b) / (BANDS - 1));
            m_turn[b] = float(2.0 * std::cos(2.0 * M_PI * hz / RATE));
            m_weight[b] = float(std::sqrt(hz / 50.0));
        }
        for (QProcess *p : {&m_events, &m_query, &m_capture}) {
            // The words in pactl's answers must not depend on the language.
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
            p->setProcessEnvironment(env);
            p->setStandardErrorFile(QProcess::nullDevice());
            // A killed scene leaves nobody listening.
            p->setChildProcessModifier([]() { ::prctl(PR_SET_PDEATHSIG, SIGTERM); });
        }

        m_ask.setSingleShot(true);
        connect(&m_ask, &QTimer::timeout, this, &AmbientAudio::ask);
        m_again.setSingleShot(true);
        connect(&m_again, &QTimer::timeout, this, &AmbientAudio::listen);
        // A stream that is open but silent, such as a paused video, is only
        // looked at now and then.
        m_probe.setSingleShot(true);
        connect(&m_probe, &QTimer::timeout, this, [this]() { m_resting = false; ask(); });

        connect(&m_events, &QProcess::readyReadStandardOutput, this, [this]() {
            const QByteArray lines = m_events.readAllStandardOutput();
            // Only streams coming and going, and another default output.
            if (!lines.contains("sink-input") && !lines.contains("server")) return;
            if (!lines.contains("'change' on sink-input") || !m_playing) m_resting = false;
            if (!m_ask.isActive()) m_ask.start(180);
        });
        connect(&m_events, &QProcess::finished, this, [this]() { lost(); });
        connect(&m_events, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
            // No pactl on this system: the scene simply does not hear.
            if (e == QProcess::FailedToStart) m_wanted = false;
        });
        connect(&m_query, &QProcess::finished, this, &AmbientAudio::answered);
        connect(&m_capture, &QProcess::readyReadStandardOutput, this, &AmbientAudio::hear);
        connect(&m_capture, &QProcess::finished, this, [this]() {
            m_device.clear();
            setPlaying(false);
            // Its device went away; ask again where the sound is now.
            if (m_wanted && !m_resting && !m_ask.isActive()) m_ask.start(1000);
        });
    }
    ~AmbientAudio() override { stop(); }

    // Nobody is left listening, as if it had never started.
    void stop() {
        m_wanted = false;
        for (QProcess *p : {&m_events, &m_query, &m_capture}) {
            p->disconnect(this);
            end(*p);
        }
    }

    bool playing() const { return m_playing; }
    double level() const { return m_level; }
    double bass() const { return m_bass; }
    double mid() const { return m_mid; }
    double treble() const { return m_treble; }
    double kick() const { return m_kick; }
    double energy() const { return m_energy; }
    // The 16 bands, low to high: band i is spectrum[i / 4][i % 4] in a shader.
    QMatrix4x4 spectrum() const {
        QMatrix4x4 m;
        for (int i = 0; i < BANDS; ++i) m(i % 4, i / 4) = float(m_shown[i]);
        return m;
    }
    Q_INVOKABLE double band(int i) const { return i >= 0 && i < BANDS ? m_shown[i] : 0.0; }

    void start() {
        if (m_wanted) return;
        m_wanted = true;
        listen();
    }

    // After a pause the pipe holds sound from back then.
    void resync() {
        if (!m_wanted) return;
        m_resting = false;
        end(m_capture);
        ask();
    }

    // Once per frame, before the scene's own step.
    void advance(double dt) {
        const bool quiet = !m_playing && m_level < 1e-3 && m_energy < 1e-3 && m_kick < 1e-3;
        if (quiet) {
            if (!m_still) {
                m_still = true;
                m_shown.fill(0.0);
                m_level = m_bass = m_mid = m_treble = m_kick = m_punch = m_energy = 0.0;
                emit changed();
            }
            return;
        }
        m_still = false;
        const double rise = 1.0 - std::exp(-dt * 30.0), fall = 1.0 - std::exp(-dt * 6.0);
        auto follow = [&](double &v, double to) { v += (to - v) * (to > v ? rise : fall); };
        for (int i = 0; i < BANDS; ++i) follow(m_shown[i], m_playing ? m_heard[i] : 0.0);
        auto mean = [this](int from, int to) {
            double sum = 0;
            for (int i = from; i < to; ++i) sum += m_shown[i];
            return sum / (to - from);
        };
        m_bass = mean(0, 4);
        m_mid = mean(4, 11);
        m_treble = mean(11, 16);
        follow(m_level, m_playing ? m_loud : 0.0);
        // The mood of the last seconds rather than the note of the moment.
        m_energy += ((m_playing ? m_loud : 0.0) - m_energy) * (1.0 - std::exp(-dt * 0.8));
        // A beat comes up in some 90 ms and not in one frame: scenes light up with
        // it, and a whole screen that jumps with every drum is a strobe.
        const double hit = std::exchange(m_hit, 0.0);
        if (hit > m_kick) m_punch = std::max(m_punch, hit);
        if (m_punch > m_kick) {
            m_kick = std::min(m_punch, m_kick + dt * std::max(m_punch, 0.4) / 0.09);
            if (m_kick >= m_punch) m_punch = 0.0;
        } else {
            m_kick *= std::exp(-dt * 5.5);
        }
        emit changed();
        if (hit > 0.0) emit beat(hit);
    }

signals:
    void playingChanged();
    void changed();
    void beat(double strength);

private:
    static constexpr int RATE = 24000;
    static constexpr int BLOCK = 1024;
    static constexpr int HOP = 512;

    static void end(QProcess &p) {
        if (p.state() == QProcess::NotRunning) return;
        p.kill();
        p.waitForFinished(300);
    }

    void listen() {
        if (!m_wanted || m_events.state() != QProcess::NotRunning) return;
        m_since.start();
        m_events.start(QStringLiteral("pactl"), {QStringLiteral("subscribe")}, QIODevice::ReadOnly);
        ask();
    }

    // The sound server restarted, or is not there yet.
    void lost() {
        if (!m_wanted) return;
        m_wait = m_since.elapsed() > 10000 ? 1000 : std::min(m_wait * 2, 60000);
        m_again.start(m_wait);
    }

    void ask() {
        if (!m_wanted || m_resting) return;
        if (m_query.state() != QProcess::NotRunning) {
            m_ask.start(180);
            return;
        }
        // One shell-free question at a time: first who plays, then where to.
        m_asking = Streams;
        m_query.start(QStringLiteral("pactl"), {QStringLiteral("list"), QStringLiteral("sink-inputs")}, QIODevice::ReadOnly);
    }

    // Speakers corrected in software, as on Apple laptops, have a stream of
    // their own that never ends. It is passive: it plays only what others do.
    static bool anyonePlays(const QByteArray &streams) {
        for (qsizetype at = streams.indexOf("Sink Input #"); at >= 0;) {
            const qsizetype next = streams.indexOf("Sink Input #", at + 1);
            const QByteArray one = streams.mid(at, next < 0 ? -1 : next - at);
            if (one.contains("Corked: no") && !one.contains("node.passive = \"true\"")) return true;
            at = next;
        }
        return false;
    }

    void answered(int code) {
        const QByteArray out = m_query.readAllStandardOutput();
        if (!m_wanted || code != 0) return;
        if (m_asking == Streams) {
            if (!anyonePlays(out)) {
                end(m_capture);
                return;
            }
            m_asking = Output;
            m_query.start(QStringLiteral("pactl"), {QStringLiteral("get-default-sink")}, QIODevice::ReadOnly);
            return;
        }
        const QString sink = QString::fromUtf8(out.trimmed());
        if (sink.isEmpty() || (sink == m_device && m_capture.state() != QProcess::NotRunning)) return;
        end(m_capture);
        m_device = sink;
        m_bytes.clear();
        m_silent = 0;
        m_capture.start(QStringLiteral("parec"),
                        {QStringLiteral("--device=") + sink + QStringLiteral(".monitor"), QStringLiteral("--format=s16le"),
                         QStringLiteral("--rate=%1").arg(RATE), QStringLiteral("--channels=1"), QStringLiteral("--latency-msec=20"),
                         QStringLiteral("--client-name=omarchy-ambient")},
                        QIODevice::ReadOnly);
    }

    void setPlaying(bool playing) {
        if (playing == m_playing) return;
        m_playing = playing;
        if (!playing) {
            m_heard.fill(0.0);
            m_loud = 0.0;
        }
        emit playingChanged();
    }

    void hear() {
        m_bytes += m_capture.readAllStandardOutput();
        // Late is worse than missing: never more than a few blocks behind.
        constexpr int most = (BLOCK + 6 * HOP) * 2;
        if (m_bytes.size() > most) m_bytes.remove(0, (m_bytes.size() - most) & ~1);
        while (m_bytes.size() >= BLOCK * 2) {
            analyze(reinterpret_cast<const qint16 *>(m_bytes.constData()));
            m_bytes.remove(0, HOP * 2);
            if (m_resting) {
                end(m_capture);
                return;
            }
        }
    }

    void analyze(const qint16 *pcm) {
        std::array<float, BLOCK> x;
        double power = 0;
        for (int i = 0; i < BLOCK; ++i) {
            const float v = pcm[i] / 32768.0f;
            power += double(v) * v;
            x[i] = v * m_window[i];
        }
        const double rms = std::sqrt(power / BLOCK);
        if (rms < 2e-5) {
            m_heard.fill(0.0);
            m_loud = 0.0;
            // Four seconds of nothing, or a short look at a stream still silent.
            if (++m_silent > (m_playing ? 188 : 24)) {
                m_resting = true;
                m_probe.start(8000);
            }
            return;
        }
        m_silent = 0;
        setPlaying(true);

        std::array<double, BANDS> raw;
        double top = 0, low = 0;
        for (int b = 0; b < BANDS; ++b) {
            float s1 = 0, s2 = 0;
            const float turn = m_turn[b];
            for (int i = 0; i < BLOCK; ++i) {
                const float s = x[i] + turn * s1 - s2;
                s2 = s1;
                s1 = s;
            }
            const double magnitude = std::sqrt(std::max(0.0, double(s1) * s1 + double(s2) * s2 - double(turn) * s1 * s2)) / BLOCK;
            raw[b] = magnitude * m_weight[b];
            m_tops[b] = std::max({m_tops[b] * 0.998, raw[b], 1e-6});
            top = std::max(top, raw[b]);
            if (b < 4) low += magnitude;
        }
        // Loudness is judged against the last ten seconds or so.
        m_peak = std::max({m_peak * 0.998, top, 1e-5});
        m_loudest = std::max({m_loudest * 0.998, rms, 1e-4});
        // Halfway between how loud a band is and how loud it can get, so the
        // faint ones dance too.
        for (int b = 0; b < BANDS; ++b) m_heard[b] = std::min(1.0, std::pow(raw[b] / std::sqrt(m_peak * m_tops[b]), 0.6));
        m_loud = std::min(1.0, rms / m_loudest);

        // A beat is a jump in the bass, or in everything when there is none.
        ++m_gap;
        const double jump = std::max(low / std::max(m_lowMean, 1e-5) - 1.35, rms / std::max(m_rmsMean, 5e-5) - 1.6);
        if (jump > 0.0 && (low > m_lowLast * 1.08 || rms > m_rmsLast * 1.2) && m_gap > 10) {
            m_gap = 0;
            m_hit = std::max(m_hit, std::clamp(0.45 + jump * 0.5, 0.0, 1.0));
        }
        m_lowMean += (low - m_lowMean) * 0.03;
        m_rmsMean += (rms - m_rmsMean) * 0.03;
        m_lowLast = low;
        m_rmsLast = rms;
    }

    enum Question { Streams, Output };

    QProcess m_events, m_query, m_capture;
    QTimer m_ask, m_again, m_probe;
    QElapsedTimer m_since;
    Question m_asking = Streams;
    QString m_device;
    QByteArray m_bytes;
    bool m_wanted = false, m_playing = false, m_resting = false, m_still = true;
    int m_wait = 500, m_silent = 0, m_gap = 0;

    std::array<float, BLOCK> m_window{};
    std::array<float, BANDS> m_turn{}, m_weight{};
    std::array<double, BANDS> m_heard{}, m_shown{}, m_tops{};
    double m_peak = 0, m_loudest = 0, m_loud = 0, m_hit = 0, m_punch = 0;
    double m_lowMean = 0, m_rmsMean = 0, m_lowLast = 0, m_rmsLast = 0;
    double m_level = 0, m_bass = 0, m_mid = 0, m_treble = 0, m_kick = 0, m_energy = 0;
};
