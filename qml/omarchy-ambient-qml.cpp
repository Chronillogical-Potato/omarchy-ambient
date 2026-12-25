#include "ambient_input.h"
#include "flock.h"
#include "model_store.h"

#include <QAbstractAnimation>
#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QImage>
#include <QMargins>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLFramebufferObject>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickGraphicsDevice>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QScreen>
#include <QSGRendererInterface>
#include <QSet>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include <LayerShellQt/window.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <malloc.h>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

extern char **environ;

namespace {

int g_sigPipe[2] = {-1, -1};

void signalHandler(int sig) {
    if (g_sigPipe[1] < 0) return;
    unsigned char code = 0;
    if (sig == SIGTERM || sig == SIGINT) {
        code = 1;
    } else if (sig == SIGCONT) {
        code = 2;
    } else {
        return;
    }
    const ssize_t ignored = ::write(g_sigPipe[1], &code, 1);
    (void)ignored;
}

bool setupSignalPipe() {
    if (::pipe2(g_sigPipe, O_NONBLOCK | O_CLOEXEC) != 0) {
        return false;
    }
    struct sigaction sa {};
    sa.sa_handler = signalHandler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    ::sigaction(SIGTERM, &sa, nullptr);
    ::sigaction(SIGINT, &sa, nullptr);
    ::sigaction(SIGCONT, &sa, nullptr);
    return true;
}

QString envString(const char *name, const QString &fallback = QString()) {
    const char *v = std::getenv(name);
    if (!v || !*v) return fallback;
    return QString::fromLocal8Bit(v);
}

QString normalizeHexColor(const QString &raw) {
    QString s = raw.trimmed();
    if (s.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
        s = QLatin1Char('#') + s.mid(2);
    }
    if (!s.startsWith(QLatin1Char('#'))) {
        return QString();
    }
    QString hex = s.mid(1);
    if (hex.size() != 3 && hex.size() != 6 && hex.size() != 8) {
        return QString();
    }
    for (QChar c : hex) {
        if (!c.isDigit() && !(c >= QLatin1Char('a') && c <= QLatin1Char('f')) &&
            !(c >= QLatin1Char('A') && c <= QLatin1Char('F'))) {
            return QString();
        }
    }
    if (hex.size() == 3) {
        QString expanded;
        expanded.reserve(7);
        expanded.append(QLatin1Char('#'));
        for (QChar c : hex) {
            expanded.append(c.toLower());
            expanded.append(c.toLower());
        }
        return expanded;
    }
    return QLatin1Char('#') + hex.toLower();
}

double relativeLuminance(const QString &hexColor) {
    QColor c(hexColor);
    if (!c.isValid()) return 0.0;
    auto toLinear = [](double v) {
        return v <= 0.04045 ? (v / 12.92) : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * toLinear(c.redF()) +
           0.7152 * toLinear(c.greenF()) +
           0.0722 * toLinear(c.blueF());
}

QString resolveThemePath() {
    QString explicitFile = envString("OMARCHY_AMBIENT_THEME_FILE");
    if (explicitFile.isEmpty()) {
        explicitFile = envString("OMARCHY_AMBIENT_THEME");
    }
    if (!explicitFile.isEmpty()) {
        QFileInfo fi(explicitFile);
        return fi.isAbsolute() ? QDir::cleanPath(explicitFile) : fi.absoluteFilePath();
    }

    const QString home = envString("HOME");
    if (home.isEmpty()) return QString();

    const QString xdgState = envString("XDG_STATE_HOME", home + QLatin1String("/.local/state"));
    const QString statePath = QDir::cleanPath(xdgState + QLatin1String("/omarchy/current/theme/colors.toml"));
    if (QFileInfo::exists(statePath)) {
        return statePath;
    }

    const QString xdgConfig = envString("XDG_CONFIG_HOME", home + QLatin1String("/.config"));
    const QString configPath = QDir::cleanPath(xdgConfig + QLatin1String("/omarchy/current/theme/colors.toml"));
    if (QFileInfo::exists(configPath)) {
        return configPath;
    }

    return statePath;
}

QVariantMap parseThemeFile(const QString &themePath) {
    QMap<QString, QString> rawColors;
    QString explicitMode;

    QFile f(themePath);
    if (!themePath.isEmpty() && f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        while (!f.atEnd()) {
            QString line = QString::fromUtf8(f.readLine());
            // Strip comments outside quotes
            bool inDq = false;
            bool inSq = false;
            for (int i = 0; i < line.size(); ++i) {
                const QChar ch = line.at(i);
                if (ch == QLatin1Char('"') && !inSq) {
                    inDq = !inDq;
                } else if (ch == QLatin1Char('\'') && !inDq) {
                    inSq = !inSq;
                } else if (ch == QLatin1Char('#') && !inDq && !inSq) {
                    line.truncate(i);
                    break;
                }
            }
            const int eq = line.indexOf(QLatin1Char('='));
            if (eq <= 0) continue;

            const QString key = line.left(eq).trimmed().toLower();
            QString val = line.mid(eq + 1).trimmed();
            if (val.size() >= 2 &&
                ((val.startsWith(QLatin1Char('"')) && val.endsWith(QLatin1Char('"'))) ||
                 (val.startsWith(QLatin1Char('\'')) && val.endsWith(QLatin1Char('\''))))) {
                val = val.mid(1, val.size() - 2).trimmed();
            }
            if (key.isEmpty() || val.isEmpty()) continue;

            if (key == QLatin1String("mode")) {
                const QString lm = val.toLower();
                if (lm == QLatin1String("light") || lm == QLatin1String("dark")) {
                    explicitMode = lm;
                }
                continue;
            }

            const QString hex = normalizeHexColor(val);
            if (!hex.isEmpty()) {
                rawColors.insert(key, hex);
            }
        }
    }

    auto pick = [&](std::initializer_list<const char *> keys, const char *fallback) -> QString {
        for (const char *k : keys) {
            auto it = rawColors.constFind(QString::fromLatin1(k));
            if (it != rawColors.constEnd() && !it.value().isEmpty()) {
                return it.value();
            }
        }
        return QString::fromLatin1(fallback);
    };

    const QString background = pick({"background", "color0"}, "#1a1b26");
    const QString foreground = pick({"foreground", "color7"}, "#a9b1d6");
    const QString black = pick({"black", "color0", "background"}, "#1a1b26");
    const QString red = pick({"red", "color1"}, "#f7768e");
    const QString green = pick({"green", "color2"}, "#9ece6a");
    const QString yellow = pick({"yellow", "color3"}, "#e0af68");
    const QString blue = pick({"blue", "color4"}, "#7aa2f7");
    const QString magenta = pick({"magenta", "color5"}, "#ad8ee6");
    const QString cyan = pick({"cyan", "color6"}, "#449dab");
    const QString white = pick({"white", "color7", "foreground"}, "#a9b1d6");
    const QString accent = pick({"accent", "blue", "color4"}, "#7aa2f7");
    const QString cursor = pick({"cursor", "foreground", "color7"}, "#c0caf5");

    const QString color8 = pick({"color8", "bright_black", "muted"}, "#414868");
    const QString color9 = pick({"color9", "bright_red", "red", "color1"}, "#f7768e");
    const QString color10 = pick({"color10", "bright_green", "green", "color2"}, "#9ece6a");
    const QString color11 = pick({"color11", "bright_yellow", "yellow", "color3"}, "#e0af68");
    const QString color12 = pick({"color12", "bright_blue", "blue", "color4"}, "#7aa2f7");
    const QString color13 = pick({"color13", "bright_magenta", "magenta", "color5"}, "#ad8ee6");
    const QString color14 = pick({"color14", "bright_cyan", "cyan", "color6"}, "#449dab");
    const QString color15 = pick({"color15", "bright_white", "bright_foreground", "foreground"}, "#c0caf5");

    QString mode = explicitMode;
    if (mode.isEmpty() && !themePath.isEmpty()) {
        QFileInfo fi(themePath);
        if (QFileInfo::exists(fi.dir().filePath(QStringLiteral("light.mode")))) {
            mode = QStringLiteral("light");
        }
    }
    if (mode.isEmpty()) {
        mode = relativeLuminance(background) > 0.42 ? QStringLiteral("light") : QStringLiteral("dark");
    }

    QVariantMap out;
    // Include any extra hex keys parsed directly from colors.toml first.
    for (auto it = rawColors.constBegin(); it != rawColors.constEnd(); ++it) {
        out.insert(it.key(), it.value());
    }

    out.insert(QStringLiteral("background"), background);
    out.insert(QStringLiteral("foreground"), foreground);
    out.insert(QStringLiteral("accent"), accent);
    out.insert(QStringLiteral("cursor"), cursor);

    out.insert(QStringLiteral("color0"), pick({"color0", "black", "background"}, "#1a1b26"));
    out.insert(QStringLiteral("color1"), pick({"color1", "red"}, "#f7768e"));
    out.insert(QStringLiteral("color2"), pick({"color2", "green"}, "#9ece6a"));
    out.insert(QStringLiteral("color3"), pick({"color3", "yellow"}, "#e0af68"));
    out.insert(QStringLiteral("color4"), pick({"color4", "blue"}, "#7aa2f7"));
    out.insert(QStringLiteral("color5"), pick({"color5", "magenta"}, "#ad8ee6"));
    out.insert(QStringLiteral("color6"), pick({"color6", "cyan"}, "#449dab"));
    out.insert(QStringLiteral("color7"), pick({"color7", "white", "foreground"}, "#a9b1d6"));
    out.insert(QStringLiteral("color8"), color8);
    out.insert(QStringLiteral("color9"), color9);
    out.insert(QStringLiteral("color10"), color10);
    out.insert(QStringLiteral("color11"), color11);
    out.insert(QStringLiteral("color12"), color12);
    out.insert(QStringLiteral("color13"), color13);
    out.insert(QStringLiteral("color14"), color14);
    out.insert(QStringLiteral("color15"), color15);

    out.insert(QStringLiteral("black"), black);
    out.insert(QStringLiteral("red"), red);
    out.insert(QStringLiteral("green"), green);
    out.insert(QStringLiteral("yellow"), yellow);
    out.insert(QStringLiteral("blue"), blue);
    out.insert(QStringLiteral("magenta"), magenta);
    out.insert(QStringLiteral("cyan"), cyan);
    out.insert(QStringLiteral("white"), white);
    out.insert(QStringLiteral("muted"), color8);
    out.insert(QStringLiteral("mode"), mode);
    return out;
}

QVariantMap readAmbientSettings() {
    QVariantMap map;
    if (!environ) return map;
    constexpr const char *prefix = "OMARCHY_AMBIENT_SETTING_";
    const size_t prefixLen = std::strlen(prefix);
    for (char **ep = environ; *ep != nullptr; ++ep) {
        const char *entry = *ep;
        if (std::strncmp(entry, prefix, prefixLen) != 0) continue;
        const char *eq = std::strchr(entry + prefixLen, '=');
        if (!eq || eq == entry + prefixLen) continue;
        const QString key = QString::fromLocal8Bit(entry + prefixLen, static_cast<int>(eq - (entry + prefixLen))).toLower();
        const QString val = QString::fromLocal8Bit(eq + 1);
        map.insert(key, val);
    }
    return map;
}

bool detectOnBattery() {
    const QString suppliesPath = envString("OMARCHY_AMBIENT_POWER_SUPPLIES", QStringLiteral("/sys/class/power_supply"));
    QDir dir(suppliesPath);
    if (!dir.exists()) return false;
    bool foundMains = false;
    const QStringList entries = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &name : entries) {
        QFile typeFile(dir.filePath(name + QLatin1String("/type")));
        if (!typeFile.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
        if (QString::fromUtf8(typeFile.readAll()).trimmed() != QLatin1String("Mains")) continue;
        QFile onlineFile(dir.filePath(name + QLatin1String("/online")));
        if (!onlineFile.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
        if (QString::fromUtf8(onlineFile.readAll()).trimmed() == QLatin1String("1")) {
            return false;
        }
        foundMains = true;
    }
    return foundMains;
}

QString archPackageForModule(const QString &moduleUri) {
    if (moduleUri == QLatin1String("QtQuick3D.SpatialAudio") ||
        moduleUri.startsWith(QLatin1String("QtQuick3D.SpatialAudio."))) {
        return QStringLiteral("qt6-multimedia");
    }
    if (moduleUri == QLatin1String("QtQuick3D") ||
        moduleUri.startsWith(QLatin1String("QtQuick3D."))) {
        return QStringLiteral("qt6-quick3d");
    }
    if (moduleUri == QLatin1String("QtMultimedia") ||
        moduleUri.startsWith(QLatin1String("QtMultimedia."))) {
        return QStringLiteral("qt6-multimedia");
    }
    if (moduleUri == QLatin1String("Qt5Compat") ||
        moduleUri.startsWith(QLatin1String("Qt5Compat."))) {
        return QStringLiteral("qt6-5compat");
    }
    if (moduleUri == QLatin1String("QtWebEngine") ||
        moduleUri.startsWith(QLatin1String("QtWebEngine."))) {
        return QStringLiteral("qt6-webengine");
    }
    if (moduleUri == QLatin1String("QtGraphs") ||
        moduleUri.startsWith(QLatin1String("QtGraphs."))) {
        return QStringLiteral("qt6-graphs");
    }
    if (moduleUri == QLatin1String("QtCharts") ||
        moduleUri.startsWith(QLatin1String("QtCharts."))) {
        return QStringLiteral("qt6-charts");
    }
    if (moduleUri == QLatin1String("QtSvg") ||
        moduleUri.startsWith(QLatin1String("QtSvg."))) {
        return QStringLiteral("qt6-svg");
    }
    if (moduleUri == QLatin1String("QtSensors") ||
        moduleUri.startsWith(QLatin1String("QtSensors."))) {
        return QStringLiteral("qt6-sensors");
    }
    if (moduleUri == QLatin1String("QtShaderTools") ||
        moduleUri.startsWith(QLatin1String("QtShaderTools."))) {
        return QStringLiteral("qt6-shadertools");
    }
    if (moduleUri == QLatin1String("QtWayland") ||
        moduleUri.startsWith(QLatin1String("QtWayland."))) {
        return QStringLiteral("qt6-wayland");
    }
    if (moduleUri == QLatin1String("QtQuick") ||
        moduleUri.startsWith(QLatin1String("QtQuick.")) ||
        moduleUri == QLatin1String("QtQml") ||
        moduleUri.startsWith(QLatin1String("QtQml.")) ||
        moduleUri == QLatin1String("QML") ||
        moduleUri == QLatin1String("QtCore") ||
        moduleUri.startsWith(QLatin1String("Qt.labs."))) {
        return QStringLiteral("qt6-declarative");
    }
    return QString();
}

struct ParsedImport {
    QString uri;
    QString majorVersion;
};

QString stripQmlComments(const QString &src) {
    QString out;
    out.reserve(src.size());
    bool inBlock = false;
    bool inLine = false;
    bool inDq = false;
    bool inSq = false;
    for (int i = 0; i < src.size(); ++i) {
        const QChar c = src.at(i);
        const QChar next = (i + 1 < src.size()) ? src.at(i + 1) : QChar();
        if (inLine) {
            if (c == QLatin1Char('\n')) {
                inLine = false;
                out.append(c);
            }
            continue;
        }
        if (inBlock) {
            if (c == QLatin1Char('*') && next == QLatin1Char('/')) {
                inBlock = false;
                ++i;
            } else if (c == QLatin1Char('\n')) {
                out.append(c);
            }
            continue;
        }
        if (!inSq && c == QLatin1Char('"') && (i == 0 || src.at(i - 1) != QLatin1Char('\\'))) {
            inDq = !inDq;
            out.append(c);
            continue;
        }
        if (!inDq && c == QLatin1Char('\'') && (i == 0 || src.at(i - 1) != QLatin1Char('\\'))) {
            inSq = !inSq;
            out.append(c);
            continue;
        }
        if (!inDq && !inSq) {
            if (c == QLatin1Char('/') && next == QLatin1Char('/')) {
                inLine = true;
                ++i;
                continue;
            }
            if (c == QLatin1Char('/') && next == QLatin1Char('*')) {
                inBlock = true;
                ++i;
                continue;
            }
        }
        out.append(c);
    }
    return out;
}

std::vector<ParsedImport> scanQmlImports(const QString &qmlPath) {
    std::vector<ParsedImport> imports;
    QFile f(qmlPath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return imports;
    }
    const QString clean = stripQmlComments(QString::fromUtf8(f.readAll()));
    static const QRegularExpression re(
        QStringLiteral("^\\s*import\\s+([A-Za-z_][A-Za-z0-9_]*(?:\\.[A-Za-z_][A-Za-z0-9_]*)*)(?:\\s+(\\d+)(?:\\.\\d+)?)?(?:\\s+as\\s+[A-Za-z_][A-Za-z0-9_]*)?\\s*;?\\s*$"));

    QSet<QString> seen;
    const QStringList lines = clean.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const QRegularExpressionMatch m = re.match(line);
        if (!m.hasMatch()) continue;
        const QString uri = m.captured(1);
        const QString major = m.captured(2);
        const QString key = uri + QLatin1Char(':') + major;
        if (!seen.contains(key)) {
            seen.insert(key);
            imports.push_back({uri, major});
        }
    }
    return imports;
}

bool moduleExistsInPaths(const ParsedImport &imp, const QStringList &importPaths) {
    QString rel = imp.uri;
    rel.replace(QLatin1Char('.'), QLatin1Char('/'));

    for (const QString &rawBase : importPaths) {
        if (rawBase.isEmpty()) continue;
        QString base = rawBase;
        if (base.startsWith(QLatin1String("qrc:/"))) {
            base = QLatin1String(":/") + base.mid(5);
        } else if (base.startsWith(QLatin1String("file://"))) {
            base = QUrl(base).toLocalFile();
        }
        if (base.endsWith(QLatin1Char('/'))) {
            base.chop(1);
        }

        if (QFileInfo::exists(base + QLatin1Char('/') + rel + QLatin1String("/qmldir"))) {
            return true;
        }
        if (!imp.majorVersion.isEmpty()) {
            if (QFileInfo::exists(base + QLatin1Char('/') + rel + QLatin1Char('.') + imp.majorVersion + QLatin1String("/qmldir"))) {
                return true;
            }
        }
        // Qt 6 builtin QML / QtQml may be registered via qmltypes in import root.
        if (imp.uri == QLatin1String("QML") &&
            QFileInfo::exists(base + QLatin1String("/builtins.qmltypes"))) {
            return true;
        }
    }
    return false;
}

QString resolveSceneFile(const QString &input) {
    if (input.isEmpty()) return QString();
    QFileInfo fi(input);
    if (fi.isDir()) {
        QDir dir(fi.absoluteFilePath());
        if (QFileInfo::exists(dir.filePath(QStringLiteral("scene.qml")))) {
            fi = QFileInfo(dir.filePath(QStringLiteral("scene.qml")));
        } else if (QFileInfo::exists(dir.filePath(QStringLiteral("main.qml")))) {
            fi = QFileInfo(dir.filePath(QStringLiteral("main.qml")));
        }
    }
    if (!fi.exists() || !fi.isFile()) return QString();
    const QString canon = fi.canonicalFilePath();
    return canon.isEmpty() ? fi.absoluteFilePath() : canon;
}

// Where `import Omarchy.Ambient` lives: beside the installed runner, or in the
// source tree when it runs from build/.
QString sharedModuleDir() {
    const QString own = QCoreApplication::applicationDirPath();
    for (const QString &dir : {envString("OMARCHY_AMBIENT_QML_MODULES"), own + QLatin1String("/qml-modules"),
                               own + QLatin1String("/../qml/modules")}) {
        if (!dir.isEmpty() && QFileInfo::exists(dir + QLatin1String("/Omarchy/Ambient/qmldir"))) {
            return QDir::cleanPath(dir);
        }
    }
    return QString();
}

struct Options {
    QString scenePath;
    QString output;
    QString layer = QStringLiteral("bottom");
    QString keyboard = QStringLiteral("none");
    QString scope = QStringLiteral("omarchy-ambient-qml");
    QString onBatteryMode;
    QString posterPath;
    int posterMs = 150;
    int frames = 0; // > 0: raw RGBA frames on stdout instead of a window
    int fps = 0; // 0 = auto
    bool hasRect = false;
    int rectX = 0;
    int rectY = 0;
    int rectW = 0;
    int rectH = 0;
    int sizeW = 0;
    int sizeH = 0;
    bool checkMode = false;
    bool printPackages = false;
    bool modelsMode = false;
    bool previewMode = false;
};

bool parseRectString(const QString &s, int &x, int &y, int &w, int &h) {
    const QStringList parts = s.split(QLatin1Char(','));
    if (parts.size() != 4) return false;
    bool ok1 = false, ok2 = false, ok3 = false, ok4 = false;
    x = parts[0].toInt(&ok1);
    y = parts[1].toInt(&ok2);
    w = parts[2].toInt(&ok3);
    h = parts[3].toInt(&ok4);
    return ok1 && ok2 && ok3 && ok4 && w > 0 && h > 0;
}

bool parseSizeString(const QString &s, int &w, int &h) {
    const int xPos = s.indexOf(QLatin1Char('x'), 0, Qt::CaseInsensitive);
    if (xPos <= 0) return false;
    bool ok1 = false, ok2 = false;
    w = s.left(xPos).toInt(&ok1);
    h = s.mid(xPos + 1).toInt(&ok2);
    return ok1 && ok2 && w > 0 && h > 0;
}

void printUsage() {
    std::cerr << "Usage: omarchy-ambient-qml [options] [--scene <scene.qml> | <scene.qml>]\n"
              << "  --scene <path>            Path to .qml scene file or scene directory\n"
              << "  --output <name>           Target Wayland output (default: OMARCHY_AMBIENT_OUTPUT)\n"
              << "  --layer <layer>           background | bottom | top | overlay\n"
              << "  --keyboard <mode>         none | exclusive | on_demand\n"
              << "  --namespace <scope>       Layer-shell scope/namespace\n"
              << "  --rect <x,y,w,h>          Anchor top+left at (x,y) with size (w,h)\n"
              << "  --fps <N|auto>            Target frame rate hint\n"
              << "  --on-battery <mode>       Battery policy (full | 20fps | off | poster)\n"
              << "  --check [scene.qml]       Verify runtime and scene QML module imports\n"
              << "  --print-packages          With --check, print missing Arch packages on stdout\n"
              << "  --models                  Make the models the scene keeps in the cache and exit\n"
              << "  --poster <out.png>        Render an offscreen frame to PNG and exit\n"
              << "  --poster-ms <ms>          Settle delay before grabbing poster (default: 150)\n"
              << "  --frames <N>              Write N raw RGBA frames to stdout, --fps apart, starting\n"
              << "                            at --poster-ms of scene time, and exit\n"
              << "  --size <WxH>              Poster canvas size (default: 1280x720)\n";
}

bool parseArgs(int argc, char *argv[], Options &opt) {
    opt.output = envString("OMARCHY_AMBIENT_OUTPUT");
    opt.layer = envString("OMARCHY_AMBIENT_LAYER", QStringLiteral("bottom"));
    opt.keyboard = envString("OMARCHY_AMBIENT_KEYBOARD", QStringLiteral("none"));
    opt.scope = envString("OMARCHY_AMBIENT_NAMESPACE", QStringLiteral("omarchy-ambient-qml"));
    opt.onBatteryMode = envString("OMARCHY_AMBIENT_ON_BATTERY");

    const QString envRect = envString("OMARCHY_AMBIENT_RECT");
    if (!envRect.isEmpty()) {
        opt.hasRect = parseRectString(envRect, opt.rectX, opt.rectY, opt.rectW, opt.rectH);
    }

    const QString envFps = envString("OMARCHY_AMBIENT_FPS", envString("OMARCHY_AMBIENT_SETTING_FPS"));
    if (!envFps.isEmpty() && envFps.compare(QLatin1String("auto"), Qt::CaseInsensitive) != 0) {
        bool ok = false;
        int parsed = envFps.toInt(&ok);
        if (ok && parsed > 0) opt.fps = parsed;
    }

    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        auto nextVal = [&](QString &dst) -> bool {
            if (i + 1 >= argc) return false;
            dst = QString::fromLocal8Bit(argv[++i]);
            return true;
        };

        if (arg == QLatin1String("-h") || arg == QLatin1String("--help")) {
            printUsage();
            std::exit(0);
        } else if (arg == QLatin1String("--scene")) {
            if (!nextVal(opt.scenePath)) return false;
        } else if (arg == QLatin1String("--models")) {
            opt.modelsMode = true;
        } else if (arg == QLatin1String("--output")) {
            if (!nextVal(opt.output)) return false;
        } else if (arg == QLatin1String("--layer")) {
            if (!nextVal(opt.layer)) return false;
        } else if (arg == QLatin1String("--keyboard")) {
            if (!nextVal(opt.keyboard)) return false;
        } else if (arg == QLatin1String("--namespace") || arg == QLatin1String("--scope")) {
            if (!nextVal(opt.scope)) return false;
        } else if (arg == QLatin1String("--on-battery")) {
            if (!nextVal(opt.onBatteryMode)) return false;
        } else if (arg == QLatin1String("--fps")) {
            QString v;
            if (!nextVal(v)) return false;
            if (v.compare(QLatin1String("auto"), Qt::CaseInsensitive) == 0) {
                opt.fps = 0;
            } else {
                bool ok = false;
                int parsed = v.toInt(&ok);
                if (!ok || parsed < 0) return false;
                opt.fps = parsed;
            }
        } else if (arg == QLatin1String("--rect") || arg == QLatin1String("--preview-rect")) {
            QString v;
            if (!nextVal(v)) return false;
            if (!parseRectString(v, opt.rectX, opt.rectY, opt.rectW, opt.rectH)) return false;
            opt.hasRect = true;
            opt.previewMode = true;
        } else if (arg == QLatin1String("--preview")) {
            opt.previewMode = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                // Optional skew argument (accepted for CLI compatibility)
                bool ok = false;
                QString::fromLocal8Bit(argv[i + 1]).toInt(&ok);
                if (ok) ++i;
            }
        } else if (arg == QLatin1String("--check")) {
            opt.checkMode = true;
            if (i + 1 < argc && argv[i + 1][0] != '-' && opt.scenePath.isEmpty()) {
                opt.scenePath = QString::fromLocal8Bit(argv[++i]);
            }
        } else if (arg == QLatin1String("--print-packages")) {
            opt.printPackages = true;
        } else if (arg == QLatin1String("--poster")) {
            if (!nextVal(opt.posterPath)) return false;
        } else if (arg == QLatin1String("--poster-ms")) {
            QString v;
            if (!nextVal(v)) return false;
            bool ok = false;
            int ms = v.toInt(&ok);
            if (!ok || ms < 0) return false;
            opt.posterMs = ms;
        } else if (arg == QLatin1String("--frames")) {
            QString v;
            if (!nextVal(v)) return false;
            bool ok = false;
            opt.frames = v.toInt(&ok);
            if (!ok || opt.frames < 1) return false;
        } else if (arg == QLatin1String("--size")) {
            QString v;
            if (!nextVal(v)) return false;
            if (!parseSizeString(v, opt.sizeW, opt.sizeH)) return false;
        } else if (!arg.startsWith(QLatin1Char('-')) && opt.scenePath.isEmpty()) {
            opt.scenePath = arg;
        } else {
            std::cerr << "omarchy-ambient-qml: unknown argument: " << arg.toStdString() << '\n';
            return false;
        }
    }

    if (opt.scenePath.isEmpty() && !opt.checkMode) {
        const QString sourceDir = envString("OMARCHY_AMBIENT_SOURCE_DIR");
        const QString settingPage = envString("OMARCHY_AMBIENT_SETTING_PAGE");
        if (!sourceDir.isEmpty()) {
            if (!settingPage.isEmpty()) {
                opt.scenePath = QDir(sourceDir).filePath(settingPage);
            } else {
                opt.scenePath = sourceDir;
            }
        }
    }
    return true;
}

int runCheckMode(int argc, char *argv[], const Options &opt) {
    QCoreApplication app(argc, argv);
    if (opt.scenePath.isEmpty()) {
        return 0;
    }
    const QString resolved = resolveSceneFile(opt.scenePath);
    if (resolved.isEmpty()) {
        std::cerr << "omarchy-ambient-qml: scene file not found: "
                  << opt.scenePath.toStdString() << '\n';
        return 1;
    }

    QQmlEngine engine;
    QStringList searchPaths;
    const QString overrideEnv = envString("OMARCHY_AMBIENT_QML_IMPORT_OVERRIDE");
    if (!overrideEnv.isEmpty()) {
        searchPaths = overrideEnv.split(QLatin1Char(':'), Qt::SkipEmptyParts);
    } else {
        searchPaths = engine.importPathList();
    }
    const QString shared = sharedModuleDir();
    if (!shared.isEmpty()) searchPaths.append(shared);
    searchPaths.prepend(QFileInfo(resolved).absolutePath());

    const auto imports = scanQmlImports(resolved);
    QStringList missingModules;
    QStringList missingPackages;
    QSet<QString> seenPackages;

    for (const auto &imp : imports) {
        if (!moduleExistsInPaths(imp, searchPaths)) {
            missingModules.append(imp.uri);
            const QString pkg = archPackageForModule(imp.uri);
            if (!pkg.isEmpty() && !seenPackages.contains(pkg)) {
                seenPackages.insert(pkg);
                missingPackages.append(pkg);
            }
            if (!pkg.isEmpty()) {
                std::cerr << "omarchy-ambient-qml: missing QML module "
                          << imp.uri.toStdString()
                          << " (install Arch package: " << pkg.toStdString() << ")\n";
            } else {
                std::cerr << "omarchy-ambient-qml: missing QML module "
                          << imp.uri.toStdString() << '\n';
            }
        }
    }

    if (!missingModules.isEmpty()) {
        if (opt.printPackages && !missingPackages.isEmpty()) {
            std::cout << missingPackages.join(QLatin1Char(' ')).toStdString() << '\n';
        }
        return 1;
    }
    return 0;
}

} // namespace

// Emits once per display frame, from Qt's own animation clock.
class FrameDriver : public QAbstractAnimation {
    Q_OBJECT
public:
    using QAbstractAnimation::QAbstractAnimation;
    int duration() const override { return -1; }
signals:
    void frame();

protected:
    void updateCurrentTime(int) override { emit frame(); }
};

// The frame rate in the lower left corner, as every other renderer shows it, while
// the selector's F has left its mark (show-fps). Nothing is there otherwise.
class FpsCounter : public QObject {
public:
    FpsCounter(QQmlEngine *engine, QQuickWindow *window) : QObject(window), m_engine(engine), m_window(window) {
        m_flag = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QLatin1String("/omarchy-ttfx-layer/show-fps");
        m_look.setInterval(500);
        connect(&m_look, &QTimer::timeout, this, &FpsCounter::look);
        m_look.start();
        look();
    }

private:
    void look() {
        const bool wanted = QFile::exists(m_flag);
        if (wanted == !m_shown.isNull()) return;
        if (!wanted) {
            delete m_shown;
            return;
        }
        QQmlComponent component(m_engine);
        component.setData(R"(
import QtQuick
Rectangle {
    id: counter
    property int frames: 0
    property real span: 0
    property string rate: "--"
    x: 12
    y: (parent?.height ?? 0) - height - 10
    z: 1000000
    width: label.implicitWidth + 16
    height: label.implicitHeight + 6
    radius: 4
    color: Qt.rgba(8 / 255, 10 / 255, 14 / 255, 0.82)
    border.color: Qt.rgba(1, 1, 1, 0.18)
    Text {
        id: label
        anchors.centerIn: parent
        color: "#eeeeee"
        font { family: "monospace"; bold: true; pixelSize: 12 }
        text: `FPS ${counter.rate} · limit ${ambient.fps > 0 ? ambient.fps : "auto"}`
    }
    Connections {
        target: ambient
        function onFpsChanged() { counter.frames = 0; counter.span = 0; }
        function onDrawn(dt) {
            // Hidden or paused, not slow.
            if (dt > 1) { counter.frames = 0; counter.span = 0; return; }
            counter.frames += 1;
            counter.span += dt;
            if (counter.span < 1) return;
            counter.rate = String(Math.round(counter.frames / counter.span));
            counter.frames = 0;
            counter.span = 0;
        }
    }
}
)", QUrl());
        auto *item = qobject_cast<QQuickItem *>(component.create());
        if (!item) {
            std::cerr << "omarchy-ambient-qml: " << component.errorString().toStdString() << '\n';
            m_look.stop();
            return;
        }
        item->setParent(this);
        item->setParentItem(m_window->contentItem());
        m_shown = item;
    }

    QQmlEngine *m_engine;
    QQuickWindow *m_window;
    QString m_flag;
    QTimer m_look;
    QPointer<QQuickItem> m_shown;
};

class AmbientContext : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap theme READ theme NOTIFY themeChanged)
    Q_PROPERTY(QVariantMap settings READ settings CONSTANT)
    Q_PROPERTY(QString output READ output CONSTANT)
    Q_PROPERTY(QString placement READ placement CONSTANT)
    Q_PROPERTY(int fps READ fps NOTIFY fpsChanged)
    Q_PROPERTY(double rate READ rate NOTIFY fpsChanged)
    Q_PROPERTY(bool onBattery READ onBattery NOTIFY onBatteryChanged)
    Q_PROPERTY(QString batteryMode READ batteryMode CONSTANT)
    Q_PROPERTY(int width READ width NOTIFY sizeChanged)
    Q_PROPERTY(int height READ height NOTIFY sizeChanged)
    Q_PROPERTY(qreal scale READ scale NOTIFY sizeChanged)
    Q_PROPERTY(double maxDelta READ maxDelta CONSTANT)
    Q_PROPERTY(double time READ time NOTIFY tick)
    Q_PROPERTY(AmbientPointer *pointer READ pointer CONSTANT)
    Q_PROPERTY(AmbientKeys *keys READ keys CONSTANT)
    Q_PROPERTY(AmbientGamepad *gamepad READ gamepad CONSTANT)
    Q_PROPERTY(AmbientLoad *load READ load CONSTANT)
    Q_PROPERTY(AmbientAudio *audio READ audio CONSTANT)

public:
    explicit AmbientContext(const Options &opt, QObject *parent = nullptr)
        : QObject(parent),
          m_settings(readAmbientSettings()),
          m_output(opt.output),
          m_placement(envString("OMARCHY_AMBIENT_PLACEMENT", QStringLiteral("background"))),
          m_batteryMode(opt.onBatteryMode.isEmpty() ? QStringLiteral("20fps") : opt.onBatteryMode),
          m_baseFps(opt.fps),
          m_onBattery(detectOnBattery()),
          m_themePath(resolveThemePath()),
          m_lastTick(std::chrono::steady_clock::now()) {
        m_theme = parseThemeFile(m_themePath);

        m_reloadTimer.setSingleShot(true);
        m_reloadTimer.setInterval(60);
        connect(&m_reloadTimer, &QTimer::timeout, this, &AmbientContext::reloadTheme);

        connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &AmbientContext::scheduleReload);
        connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &AmbientContext::scheduleReload);
        refreshThemeWatches();

        // Periodic monotonic heartbeat so SIGCONT computes pause duration accurately
        // even for static scenes without continuous animation ticks.
        m_heartbeat.setInterval(500);
        connect(&m_heartbeat, &QTimer::timeout, this, [this]() {
            const auto now = std::chrono::steady_clock::now();
            // After SIGCONT this may run before the signal is read: keep the gap.
            const double gap = std::chrono::duration<double>(now - m_lastTick).count();
            m_missed = gap > 1.0 ? gap : 0.0;
            m_lastTick = now;
            const bool batt = detectOnBattery();
            if (batt != m_onBattery) {
                const int oldFps = fps();
                m_onBattery = batt;
                emit onBatteryChanged();
                if (fps() != oldFps) emit fpsChanged();
            }
        });
        m_heartbeat.start();
    }

    QVariantMap theme() const { return m_theme; }
    QVariantMap settings() const { return m_settings; }
    QString output() const { return m_output; }
    QString placement() const { return m_placement; }
    bool onBattery() const { return m_onBattery; }
    QString batteryMode() const { return m_batteryMode; }
    int width() const { return m_width; }
    int height() const { return m_height; }
    qreal scale() const { return m_scale; }
    double maxDelta() const { return m_maxDelta; }
    double time() const { return m_time; }

    AmbientPointer *pointer() {
        if (!m_pointer) {
            m_pointer = new AmbientPointer(this);
            attachPointer();
        }
        return m_pointer;
    }
    AmbientKeys *keys() {
        if (!m_keys) {
            m_keys = new AmbientKeys(this);
            connect(m_keys, &AmbientKeys::wanted, this, &AmbientContext::keyboardWanted);
            attachKeys();
        }
        return m_keys;
    }
    AmbientGamepad *gamepad() {
        if (!m_gamepad) m_gamepad = new AmbientGamepad(this);
        return m_gamepad;
    }
    AmbientLoad *load() {
        if (!m_load) m_load = new AmbientLoad(this);
        return m_load;
    }
    AmbientAudio *audio() {
        if (!m_audio) {
            m_audio = new AmbientAudio(this);
            attachAudio();
        }
        return m_audio;
    }

    // The surface the pointer is measured against. Without `live` (posters and
    // recordings) the user's pointer stays out of the picture.
    // With `freeKeyboard` nobody else decides whether it takes the keyboard.
    void setSurface(QQuickWindow *window, const QRect &globalRect, bool live, bool freeKeyboard = false) {
        m_window = window;
        m_globalRect = globalRect;
        m_live = live;
        m_freeKeyboard = freeKeyboard;
        attachPointer();
        attachKeys();
        // With the energy saver, a strip between windows does not need every frame.
        if (live && !m_sight && m_placement == QLatin1String("background") && qgetenv("OMARCHY_AMBIENT_ENERGY_SAVER") != "0") {
            m_sight = new AmbientSight(m_output, this);
            connect(m_sight, &AmbientSight::seen, this, [this](double percent) { setStrip(percent < STRIP_PERCENT); });
        }
        // From the render thread. `tick` cannot tell that the GPU is late: where a
        // timer paces it, it stays on time while the frames do not.
        if (live && window) {
            connect(window, &QQuickWindow::frameSwapped, this, &AmbientContext::frameDrawn,
                    Qt::QueuedConnection);
        }
    }

    // For whoever takes the place of this process.
    void stopAudio() { if (m_audio) m_audio->stop(); }

    // Drives `tick`: once per display frame up to 60 a second, or at the frame
    // rate in force. A display faster than that is paced by a timer, so the
    // scene is not drawn for frames nobody asked for.
    void startClock(double refresh) {
        m_refresh = refresh > 1.0 ? refresh : 60.0;
        m_paced.setTimerType(Qt::PreciseTimer);
        connect(&m_paced, &QTimer::timeout, this, &AmbientContext::liveTick);
        connect(&m_driver, &FrameDriver::frame, this, &AmbientContext::liveTick);
        connect(this, &AmbientContext::fpsChanged, this, &AmbientContext::pace);
        m_lastFrame = std::chrono::steady_clock::now();
        m_running = true;
        attachAudio();
        // `rate` knows the display from here on, and it starts the pace.
        emit fpsChanged();
    }

    // One step of scene time; recordings call it with a fixed step.
    void advance(double dt) {
        m_time += dt;
        if (m_audio) m_audio->advance(dt);
        emit tick(dt);
    }

    int fps() const {
        int most = m_strip ? STRIP_FPS : 0;
        if (most == 0 && m_onBattery && m_batteryMode == QLatin1String("20fps")) most = 20;
        return most > 0 && (m_baseFps == 0 || m_baseFps > most) ? most : m_baseFps;
    }

    // The frames a second that `pace` really asks for: whole milliseconds, or the display's own.
    double rate() const {
        const int cap = fps() > 0 ? fps() : 60;
        const double refresh = m_refresh > 1.0 ? m_refresh : 60.0;
        return refresh > cap * 1.1 ? 1000.0 / std::max(1, int(std::lround(1000.0 / cap))) : refresh;
    }

    // See ModelStore: what `make` gives, made once and read from the cache since.
    void openModels(QJSEngine *engine, const QString &scene, const QString &modules, bool making) {
        m_engine = engine;
        m_models.open(scene, modules, making);
    }
    Q_INVOKABLE QJSValue kept(const QString &name, const QJSValue &make) { return m_models.kept(m_engine, name, make); }

    Q_INVOKABLE double clampDelta(double dt) const {
        if (std::isnan(dt) || dt < 0.0) return 0.0;
        return std::min(dt, m_maxDelta);
    }

    void updateSize(int w, int h, qreal dpr) {
        if (w == m_width && h == m_height && qFuzzyCompare(dpr, m_scale)) return;
        m_width = w;
        m_height = h;
        m_scale = dpr > 0.0 ? dpr : 1.0;
        emit sizeChanged();
    }

    void notifyResumed() {
        const auto now = std::chrono::steady_clock::now();
        const double pauseSeconds = std::max(
            m_missed, std::chrono::duration<double>(now - m_lastTick).count());
        m_missed = 0.0;
        m_lastTick = now;
        m_lastFrame = now;
        if (m_gamepad) m_gamepad->resync();
        if (m_keys) m_keys->resync();
        if (m_audio) m_audio->resync();
        emit resumed(pauseSeconds);
    }

signals:
    void themeChanged();
    void fpsChanged();
    void onBatteryChanged();
    void sizeChanged();
    void resumed(double pauseSeconds);
    void tick(double dt);
    void drawn(double dt);
    void keyboardWanted(bool on);

private slots:
    void frameDrawn() {
        const auto now = std::chrono::steady_clock::now();
        const double dt = std::chrono::duration<double>(now - m_lastDrawn).count();
        m_lastDrawn = now;
        emit drawn(dt);
    }

    void liveTick() {
        const auto now = std::chrono::steady_clock::now();
        const double dt = std::chrono::duration<double>(now - m_lastFrame).count();
        m_lastFrame = now;
        advance(clampDelta(dt));
    }

    void pace() {
        const int cap = fps() > 0 ? fps() : 60;
        if (m_refresh > cap * 1.1) {
            m_driver.stop();
            m_paced.start(std::max(1, int(std::lround(1000.0 / cap))));
        } else {
            m_paced.stop();
            m_driver.start();
        }
    }

    void scheduleReload() {
        m_reloadTimer.start();
    }

    void reloadTheme() {
        m_themePath = resolveThemePath();
        refreshThemeWatches();
        const QVariantMap next = parseThemeFile(m_themePath);
        if (next != m_theme) {
            m_theme = next;
            emit themeChanged();
        }
    }

private:
    static constexpr int STRIP_FPS = 10;
    static constexpr double STRIP_PERCENT = 5;

    void setStrip(bool strip) {
        const int before = fps();
        m_strip = strip;
        if (fps() != before) emit fpsChanged();
    }

    void attachPointer() {
        if (m_pointer && m_window && m_live) m_pointer->attach(m_window, m_globalRect, true);
    }

    // As a screensaver any key ends it, so there the keys are not for the scene.
    void attachKeys() {
        if (m_keys && m_window && m_live && m_placement == QLatin1String("background")) m_keys->attach(m_window, m_globalRect, m_freeKeyboard);
    }

    // Posters and recordings have no clock and stay deaf, and so does `audio=0`.
    void attachAudio() {
        static const QStringList off{QStringLiteral("0"), QStringLiteral("off"), QStringLiteral("no"), QStringLiteral("false")};
        if (!m_audio || !m_running) return;
        if (!off.contains(m_settings.value(QStringLiteral("audio")).toString().trimmed().toLower())) m_audio->start();
    }

    void refreshThemeWatches() {
        if (m_themePath.isEmpty()) return;
        QStringList want;
        QFileInfo fi(m_themePath);
        if (fi.exists()) {
            want.append(fi.absoluteFilePath());
            const QString canon = fi.canonicalFilePath();
            if (!canon.isEmpty() && canon != fi.absoluteFilePath()) {
                want.append(canon);
            }
        }
        QDir dir = fi.dir();
        // Watch theme/, current/, and omarchy/ to catch atomic rename & symlink swaps.
        for (int depth = 0; depth < 3; ++depth) {
            if (dir.exists()) {
                want.append(dir.absolutePath());
            }
            if (!dir.cdUp()) break;
        }

        const QStringList existingFiles = m_watcher.files();
        const QStringList existingDirs = m_watcher.directories();
        QSet<QString> wantSet(want.begin(), want.end());
        QSet<QString> existing;
        for (const QString &p : existingFiles) {
            if (!wantSet.contains(p)) {
                m_watcher.removePath(p);
            } else {
                existing.insert(p);
            }
        }
        for (const QString &p : existingDirs) {
            if (!wantSet.contains(p)) {
                m_watcher.removePath(p);
            } else {
                existing.insert(p);
            }
        }

        for (const QString &p : want) {
            if (!existing.contains(p)) {
                m_watcher.addPath(p);
            }
        }
    }

    QVariantMap m_theme;
    QVariantMap m_settings;
    QString m_output;
    QString m_placement;
    QString m_batteryMode;
    int m_baseFps = 0;
    bool m_onBattery = false;
    int m_width = 0;
    int m_height = 0;
    qreal m_scale = 1.0;
    double m_maxDelta = 0.1;
    double m_missed = 0.0;

    QString m_themePath;
    QFileSystemWatcher m_watcher;
    QTimer m_reloadTimer;
    QTimer m_heartbeat;
    std::chrono::steady_clock::time_point m_lastTick;

    AmbientPointer *m_pointer = nullptr;
    AmbientKeys *m_keys = nullptr;
    AmbientSight *m_sight = nullptr;
    bool m_strip = false;
    AmbientGamepad *m_gamepad = nullptr;
    AmbientLoad *m_load = nullptr;
    AmbientAudio *m_audio = nullptr;
    ModelStore m_models;
    QJSEngine *m_engine = nullptr;
    QPointer<QQuickWindow> m_window;
    QRect m_globalRect;
    bool m_live = false;
    bool m_freeKeyboard = false;
    bool m_running = false;

    FrameDriver m_driver;
    QTimer m_paced;
    double m_refresh = 60.0;
    double m_time = 0.0;
    std::chrono::steady_clock::time_point m_lastFrame;
    std::chrono::steady_clock::time_point m_lastDrawn;
};

namespace {

LayerShellQt::Window::Layer parseLayer(const QString &name) {
    const QString low = name.trimmed().toLower();
    if (low == QLatin1String("background")) return LayerShellQt::Window::LayerBackground;
    if (low == QLatin1String("top")) return LayerShellQt::Window::LayerTop;
    if (low == QLatin1String("overlay")) return LayerShellQt::Window::LayerOverlay;
    return LayerShellQt::Window::LayerBottom;
}

LayerShellQt::Window::KeyboardInteractivity parseKeyboard(const QString &name) {
    const QString low = name.trimmed().toLower();
    if (low == QLatin1String("exclusive")) return LayerShellQt::Window::KeyboardInteractivityExclusive;
    if (low == QLatin1String("on_demand") || low == QLatin1String("ondemand") || low == QLatin1String("on-demand")) {
        return LayerShellQt::Window::KeyboardInteractivityOnDemand;
    }
    return LayerShellQt::Window::KeyboardInteractivityNone;
}

// A GL context with no window, for posters and recordings.
struct OffscreenGl {
    QOffscreenSurface surface;
    QOpenGLContext context;
    QQuickRenderControl control;
    bool ok = false;

    OffscreenGl() {
        QSurfaceFormat format;
        format.setDepthBufferSize(24);
        format.setStencilBufferSize(8);
        surface.setFormat(format);
        surface.create();
        context.setFormat(format);
        ok = surface.isValid() && context.create() && context.makeCurrent(&surface);
    }
    bool valid() const { return ok; }
};

// The clock of the scene's own animations and transitions while it is captured: a
// theme easing in takes as many frames as it would on screen, not as many as were
// drawn meanwhile.
class CaptureClock : public QAnimationDriver {
public:
    void step(double seconds) {
        m_ms += seconds * 1000.0;
        advanceAnimation();
    }
    void advance() override { advanceAnimation(); }
    qint64 elapsed() const override { return qint64(m_ms); }

private:
    double m_ms = 0;
};

// Never ends and changes nothing. While nothing moves Qt goes back to the time of the wall,
// and what began after a rest was over in its first frame.
class Endless : public QAbstractAnimation {
public:
    int duration() const override { return -1; }

protected:
    void updateCurrentTime(int) override {}
};

// Draws the scene into a texture in its own time: the frames come out evenly
// spaced however long each one takes to draw.
int captureOnGpu(QGuiApplication &app, AmbientContext &ambient, OffscreenGl &gl, QQuickWindow *window,
                 const QSize &size, const Options &opt) {
    gl.context.makeCurrent(&gl.surface);
    window->setGraphicsDevice(QQuickGraphicsDevice::fromOpenGLContext(&gl.context));
    if (!gl.control.initialize()) {
        std::cerr << "omarchy-ambient-qml: could not start the scene graph\n";
        return 1;
    }
    QOpenGLFramebufferObject fbo(size, QOpenGLFramebufferObject::CombinedDepthStencil);
    window->setRenderTarget(QQuickRenderTarget::fromOpenGLTexture(fbo.texture(), size));

    CaptureClock clock;
    clock.install();
    Endless going;
    going.start();

    auto draw = [&]() {
        app.processEvents();
        gl.context.makeCurrent(&gl.surface);
        gl.control.polishItems();
        gl.control.beginFrame();
        gl.control.sync();
        gl.control.render();
        gl.control.endFrame();
    };

    // Scene time up to the first frame, in steps an animation would see.
    const double step = 1.0 / (opt.frames > 0 && opt.fps > 0 ? opt.fps : 60);
    const int settle = std::max(2, int(std::lround(opt.posterMs / 1000.0 / step)));
    for (int i = 0; i < settle; ++i) {
        clock.step(step);
        ambient.advance(step);
        // Drawing every step would take long; the last ones let effects that
        // look at the previous frame settle.
        if (i < 2 || i > settle - 12) draw();
        else app.processEvents();
    }

    if (opt.frames == 0) {
        const QImage img = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        QDir().mkpath(QFileInfo(opt.posterPath).absolutePath());
        if (img.isNull() || !img.save(opt.posterPath, "PNG")) {
            std::cerr << "omarchy-ambient-qml: failed to save poster: " << opt.posterPath.toStdString() << '\n';
            return 1;
        }
        return 0;
    }
    for (int i = 0; i < opt.frames; ++i) {
        clock.step(step);
        ambient.advance(step);
        draw();
        const QImage img = fbo.toImage().convertToFormat(QImage::Format_RGBA8888);
        if (std::fwrite(img.constBits(), 1, size_t(img.sizeInBytes()), stdout) != size_t(img.sizeInBytes())) return 1;
    }
    std::fflush(stdout);
    return 0;
}

QScreen *findScreenByName(const QString &outputName) {
    if (!outputName.isEmpty()) {
        for (QScreen *s : QGuiApplication::screens()) {
            if (s && s->name() == outputName) {
                return s;
            }
        }
    }
    return QGuiApplication::primaryScreen();
}

// Qt keeps every shader and pipeline it ever made in one file of each kind, holds all
// of it in memory while it runs and never drops the ones of scenes that changed since.
// So every scene has its own, named after its folder. The largest, Cinque's, takes 5 MB
// with every quality in it; past 12 MB a file is mostly leftovers, and starts over.
void trimShaderCache() {
    constexpr qint64 most = 12 * 1024 * 1024;
    const QStringList kinds{QStringLiteral("q3dshadercache-*"), QStringLiteral("qtpipelinecache-*")};
    const QDir own(QStandardPaths::writableLocation(QStandardPaths::CacheLocation));
    for (const QString &kind : own.entryList(kinds, QDir::Dirs | QDir::NoSymLinks)) {
        const QDir dir(own.filePath(kind));
        for (const QFileInfo &file : dir.entryInfoList(QDir::Files | QDir::NoSymLinks))
            if (file.size() > most) QFile::remove(file.filePath());
    }
    // The ones all scenes shared until 0.9.10.
    const QDir shared(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QLatin1String("/omarchy-ambient-qml"));
    for (const QString &kind : shared.entryList(kinds + QStringList{QStringLiteral("qtshadercache-*"), QStringLiteral("qmlcache")}, QDir::Dirs | QDir::NoSymLinks)) {
        const QDir dir(shared.filePath(kind));
        for (const QFileInfo &file : dir.entryInfoList(QDir::Files | QDir::NoSymLinks)) QFile::remove(file.filePath());
        shared.rmdir(kind);
    }
}

// An Apple GPU draws in tiles. With OpenGL the four samples of every pixel leave the
// tile and come back to be averaged; with Vulkan that happens inside it, and the same
// picture takes a third less of an M2 Pro, a tenth less of an M1, as much of an M3, and
// from a tenth to a fifth less memory. Only for those: an A18 Pro (MacBook Neo) stays at
// a low clock with it, and falls to 30 to 45 fps where OpenGL holds about 50; the ones
// after it are to be measured first. And only with their driver there: the one that
// draws on the processor (lavapipe) is a Vulkan driver too. And only for
// the scenes that say so with `graphics` in their source.conf: a shader that writes its
// own POSITION comes out upside down unless it minds NDC_Y_UP.
bool vulkanIsBetter() {
    if (!qEnvironmentVariableIsEmpty("QSG_RHI_BACKEND") || !qEnvironmentVariableIsEmpty("QT_QUICK_BACKEND")) return false;
    const QByteArray wanted = qgetenv("OMARCHY_AMBIENT_SETTING_GRAPHICS");
    if (wanted == "vulkan") return true;
    if (wanted != "auto") return false;
    static const QRegularExpression apple(QStringLiteral("^(aurora|asahi)"));
    // M1, M2 and M3, each with its Pro, Max and Ultra.
    static const QRegularExpression measured(QStringLiteral("apple,agx-t(8103|600[0-2]|8112|602[0-2]|8122|603[0-4])\\b"));
    bool gpu = false;
    const QDir drm(QStringLiteral("/sys/class/drm"));
    for (const QString &node : drm.entryList({QStringLiteral("renderD*")}, QDir::Dirs | QDir::System))
        if (apple.match(QFileInfo(QFileInfo(drm.filePath(node) + QLatin1String("/device/driver")).symLinkTarget()).fileName()).hasMatch()) {
            QFile model(drm.filePath(node) + QLatin1String("/device/of_node/compatible"));
            gpu = gpu || (model.open(QIODevice::ReadOnly) && measured.match(QString::fromLatin1(model.readAll().replace('\0', ' '))).hasMatch());
        }
    if (!gpu) return false;
    for (const char *place : {"/usr/share/vulkan/icd.d", "/etc/vulkan/icd.d"})
        for (const QString &driver : QDir(QLatin1String(place)).entryList({QStringLiteral("*.json")}, QDir::Files))
            if (apple.match(driver).hasMatch()) return true;
    return false;
}

} // namespace

int main(int argc, char *argv[]) {
    // Before Qt takes its own out.
    const std::vector<std::string> given(argv, argv + argc);
    Options opt;
    if (!parseArgs(argc, argv, opt)) {
        printUsage();
        return 2;
    }

    if (opt.checkMode) {
        return runCheckMode(argc, argv, opt);
    }

    const QString resolvedScene = resolveSceneFile(opt.scenePath);
    if (resolvedScene.isEmpty()) {
        std::cerr << "omarchy-ambient-qml: scene file not found: "
                  << opt.scenePath.toStdString() << '\n';
        return 1;
    }

    const bool posterMode = !opt.modelsMode && (!opt.posterPath.isEmpty() || opt.frames > 0);
    if (opt.modelsMode) qputenv("QT_QPA_PLATFORM", "offscreen");
    if (posterMode && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        // Qt's offscreen platform only has the software renderer, which leaves a
        // View3D empty. In a session, draw on the GPU into a texture instead;
        // no window is shown either way.
        qputenv("QT_QPA_PLATFORM", qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") ? "offscreen" : "wayland");
    }
    if (posterMode) {
        QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
    }

    const bool vulkan = !posterMode && !opt.modelsMode && vulkanIsBetter();
    if (vulkan) {
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Vulkan);
        // Without the GPU's driver there is to be no Vulkan at all: OpenGL is used then,
        // and not the driver that draws on the processor.
        if (qgetenv("OMARCHY_AMBIENT_SETTING_GRAPHICS") == "auto" && qEnvironmentVariableIsEmpty("VK_LOADER_DRIVERS_DISABLE"))
            qputenv("VK_LOADER_DRIVERS_DISABLE", "*lvp*");
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName(QLatin1String("omarchy-ambient-qml/scenes/") + ModelStore::safe(QFileInfo(resolvedScene).absoluteDir().dirName()));
    trimShaderCache();

    AmbientContext ambient(opt);

    if (setupSignalPipe()) {
        auto *sigNotifier = new QSocketNotifier(g_sigPipe[0], QSocketNotifier::Read, &app);
        QObject::connect(sigNotifier, &QSocketNotifier::activated, &app, [&ambient, &app]() {
            unsigned char buf[64];
            while (true) {
                const ssize_t n = ::read(g_sigPipe[0], buf, sizeof(buf));
                if (n <= 0) break;
                for (ssize_t i = 0; i < n; ++i) {
                    if (buf[i] == 1) {
                        app.quit();
                        return;
                    } else if (buf[i] == 2) {
                        ambient.notifyResumed();
                    }
                }
            }
        });
    }

    // In preview mode, exit cleanly when stdin pipe closes so previews never linger.
    if (opt.previewMode && !posterMode) {
        struct stat st {};
        if (::fstat(STDIN_FILENO, &st) == 0 && (S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode))) {
            auto *stdinNotifier = new QSocketNotifier(STDIN_FILENO, QSocketNotifier::Read, &app);
            QObject::connect(stdinNotifier, &QSocketNotifier::activated, &app, [&app]() {
                char buf[64];
                const ssize_t n = ::read(STDIN_FILENO, buf, sizeof(buf));
                if (n == 0) {
                    app.quit();
                }
            });
        }
    }

    std::unique_ptr<OffscreenGl> gpu;
    // On the offscreen platform the scene graph is always the software one.
    if (posterMode && QGuiApplication::platformName() == QLatin1String("offscreen")) {
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    } else if (posterMode) {
        gpu = std::make_unique<OffscreenGl>();
        if (!gpu->valid()) {
            gpu.reset();
            QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
        }
    }

    // For the shared Flock.qml.
    qmlRegisterType<AmbientFlock>("Omarchy.Ambient.Sim", 1, 0, "FlockSim");
    QQmlEngine engine;
    engine.addImportPath(QFileInfo(resolvedScene).absolutePath());
    const QString sharedModules = sharedModuleDir();
    if (!sharedModules.isEmpty()) engine.addImportPath(sharedModules);
    ambient.openModels(&engine, resolvedScene, sharedModules, opt.modelsMode);
    engine.rootContext()->setContextProperty(QStringLiteral("ambient"), &ambient);

    QQmlComponent component(&engine, QUrl::fromLocalFile(resolvedScene));
    if (component.isError()) {
        for (const QQmlError &err : component.errors()) {
            std::cerr << "omarchy-ambient-qml: " << err.toString().toStdString() << '\n';
        }
        return 1;
    }

    std::unique_ptr<QObject> rootObj(component.create());
    if (!rootObj) {
        for (const QQmlError &err : component.errors()) {
            std::cerr << "omarchy-ambient-qml: " << err.toString().toStdString() << '\n';
        }
        return 1;
    }

    // The scene has asked for its models by now, and nothing is to be drawn: only those
    // of the other qualities are left (GovernedView), for when it steps down.
    if (opt.modelsMode) {
        QList<QObject *> all = rootObj->findChildren<QObject *>();
        all.prepend(rootObj.get());
        for (QObject *view : std::as_const(all)) {
            if (!QByteArrayView(view->metaObject()->className()).startsWith("GovernedView")) continue;
            const int now = view->property("quality").toInt();
            for (int quality = 0; quality < 3; ++quality)
                if (quality != now) view->setProperty("quality", quality);
        }
        return 0;
    }

    // What loading left behind goes back to the system, and what a step in quality does:
    // neither the engine nor the allocator would do it by themselves in a scene that
    // makes little garbage.
    QTimer tidy;
    tidy.setSingleShot(true);
    tidy.setInterval(3000);
    QObject::connect(&tidy, &QTimer::timeout, &engine, [&engine]() {
        engine.collectGarbage();
        ::malloc_trim(0);
    });
    tidy.start();
    QList<QObject *> views = rootObj->findChildren<QObject *>();
    views.prepend(rootObj.get());
    for (QObject *view : std::as_const(views))
        if (QByteArrayView(view->metaObject()->className()).startsWith("GovernedView"))
            QObject::connect(view, SIGNAL(qualityChanged()), &tidy, SLOT(start()));

    std::unique_ptr<QQuickWindow> ownedWindow;
    QQuickWindow *window = qobject_cast<QQuickWindow *>(rootObj.get());
    QQuickItem *rootItem = nullptr;

    if (!window) {
        rootItem = qobject_cast<QQuickItem *>(rootObj.get());
        if (!rootItem) {
            std::cerr << "omarchy-ambient-qml: root QML object must be an Item or Window\n";
            return 1;
        }
        ownedWindow = gpu ? std::make_unique<QQuickWindow>(&gpu->control) : std::make_unique<QQuickWindow>();
        window = ownedWindow.get();
        rootItem->setParentItem(window->contentItem());
        // Ownership transferred to window->contentItem()
        rootObj.release();
    }

    auto syncBackgroundColor = [window, &ambient]() {
        const QColor bg(ambient.theme().value(QStringLiteral("background")).toString());
        if (bg.isValid()) {
            window->setColor(bg);
        }
    };
    syncBackgroundColor();
    QObject::connect(&ambient, &AmbientContext::themeChanged, window, syncBackgroundColor);

    auto syncSize = [window, rootItem, &ambient]() {
        const int w = window->width();
        const int h = window->height();
        if (rootItem && w > 0 && h > 0) {
            rootItem->setX(0);
            rootItem->setY(0);
            rootItem->setWidth(w);
            rootItem->setHeight(h);
        }
        ambient.updateSize(w, h, window->devicePixelRatio());
    };
    QObject::connect(window, &QQuickWindow::widthChanged, window, syncSize);
    QObject::connect(window, &QQuickWindow::heightChanged, window, syncSize);

    QScreen *targetScreen = findScreenByName(opt.output);

    if (posterMode) {
        int w = opt.sizeW > 0 ? opt.sizeW : (opt.hasRect ? opt.rectW : envString("OMARCHY_AMBIENT_WIDTH").toInt());
        int h = opt.sizeH > 0 ? opt.sizeH : (opt.hasRect ? opt.rectH : envString("OMARCHY_AMBIENT_HEIGHT").toInt());
        if (w <= 0) w = 1280;
        if (h <= 0) h = 720;

        window->setGeometry(0, 0, w, h);
        syncSize();
        ambient.setSurface(window, QRect(0, 0, w, h), false);

        if (gpu && ownedWindow) {
            const int code = captureOnGpu(app, ambient, *gpu, window, QSize(w, h), opt);
            // The scene graph goes before the context it was made with.
            gpu->control.invalidate();
            ownedWindow.reset();
            return code;
        }
        if (opt.frames > 0) {
            std::cerr << "omarchy-ambient-qml: --frames needs an Item scene and OpenGL\n";
            return 1;
        }

        int exitCode = 1;
        bool grabbed = false;

        auto doGrab = [&]() {
            if (grabbed) return;
            grabbed = true;
            const QImage img = window->grabWindow();
            if (img.isNull()) {
                std::cerr << "omarchy-ambient-qml: grabWindow() returned null image\n";
                exitCode = 1;
            } else {
                QFileInfo outInfo(opt.posterPath);
                QDir().mkpath(outInfo.absolutePath());
                if (img.save(opt.posterPath, "PNG")) {
                    exitCode = 0;
                } else {
                    std::cerr << "omarchy-ambient-qml: failed to save poster: "
                              << opt.posterPath.toStdString() << '\n';
                    exitCode = 1;
                }
            }
            app.quit();
        };

        QObject::connect(window, &QQuickWindow::sceneGraphError, &app,
                         [&](QQuickWindow::SceneGraphError, const QString &msg) {
            std::cerr << "omarchy-ambient-qml: scene graph error: " << msg.toStdString() << '\n';
            exitCode = 1;
            app.quit();
        });

        window->show();
        window->requestUpdate();

        QTimer::singleShot(std::max(10, opt.posterMs), &app, doGrab);
        // Safety deadline in case offscreen never triggers anything else
        QTimer::singleShot(std::max(5000, opt.posterMs + 3000), &app, [&]() {
            if (!grabbed) {
                std::cerr << "omarchy-ambient-qml: poster capture timed out\n";
                exitCode = 1;
                app.quit();
            }
        });

        app.exec();
        return exitCode;
    }

    const bool isWayland = QGuiApplication::platformName().startsWith(QLatin1String("wayland"));
    if (isWayland) {
        auto *lsWin = LayerShellQt::Window::get(window);
        if (targetScreen) {
            window->setScreen(targetScreen);
            lsWin->setScreen(targetScreen);
        }
        const auto kb = parseKeyboard(opt.keyboard);
        lsWin->setLayer(parseLayer(opt.layer));
        lsWin->setKeyboardInteractivity(kb);
        lsWin->setActivateOnShow(kb != LayerShellQt::Window::KeyboardInteractivityNone);
        lsWin->setScope(opt.scope.isEmpty() ? QStringLiteral("omarchy-ambient-qml") : opt.scope);
        lsWin->setExclusiveZone(-1);
        QObject::connect(&ambient, &AmbientContext::keyboardWanted, window, [lsWin, window](bool on) {
            lsWin->setKeyboardInteractivity(on ? LayerShellQt::Window::KeyboardInteractivityOnDemand
                                               : LayerShellQt::Window::KeyboardInteractivityNone);
            // It takes effect with the next frame.
            window->requestUpdate();
        });

        if (opt.hasRect) {
            lsWin->setAnchors(LayerShellQt::Window::Anchors(
                LayerShellQt::Window::AnchorTop | LayerShellQt::Window::AnchorLeft));
            lsWin->setMargins(QMargins(opt.rectX, opt.rectY, 0, 0));
            lsWin->setDesiredSize(QSize(opt.rectW, opt.rectH));
            window->resize(opt.rectW, opt.rectH);
        } else {
            lsWin->setAnchors(LayerShellQt::Window::Anchors(
                LayerShellQt::Window::AnchorTop |
                LayerShellQt::Window::AnchorBottom |
                LayerShellQt::Window::AnchorLeft |
                LayerShellQt::Window::AnchorRight));
            if (targetScreen) {
                window->resize(targetScreen->size());
            } else {
                const int ew = envString("OMARCHY_AMBIENT_WIDTH").toInt();
                const int eh = envString("OMARCHY_AMBIENT_HEIGHT").toInt();
                window->resize(ew > 0 ? ew : 1920, eh > 0 ? eh : 1080);
            }
        }
    } else {
        if (opt.hasRect) {
            window->setGeometry(opt.rectX, opt.rectY, opt.rectW, opt.rectH);
        } else if (targetScreen) {
            window->resize(targetScreen->size());
        } else {
            window->resize(1280, 720);
        }
    }

    // A driver that is there and does not work: start over with OpenGL.
    if (vulkan) {
        QObject::connect(window, &QQuickWindow::sceneGraphError, window, [given, &ambient](QQuickWindow::SceneGraphError, const QString &msg) {
            std::cerr << "omarchy-ambient-qml: " << msg.toStdString() << "; using OpenGL\n";
            ambient.stopAudio();
            std::vector<char *> args, env;
            for (const std::string &arg : given) args.push_back(const_cast<char *>(arg.c_str()));
            args.push_back(nullptr);
            // Not setenv: other threads may be reading it.
            for (char **var = environ; *var; ++var) env.push_back(*var);
            env.push_back(const_cast<char *>("QSG_RHI_BACKEND=opengl"));
            env.push_back(nullptr);
            ::execve("/proc/self/exe", args.data(), env.data());
            // Updated meanwhile, perhaps.
            ::execvpe(args[0], args.data(), env.data());
            ::_exit(1);
        }, Qt::DirectConnection);
    }

    syncSize();
    const QScreen *shownOn = targetScreen ? targetScreen : window->screen();
    const QPoint origin = shownOn ? shownOn->geometry().topLeft() : QPoint();
    if (!opt.previewMode) new FpsCounter(&engine, window);
    ambient.setSurface(window, opt.hasRect ? QRect(origin + QPoint(opt.rectX, opt.rectY), QSize(opt.rectW, opt.rectH))
                                           : QRect(origin, window->size()),
                       isWayland, isWayland && !opt.hasRect && !opt.previewMode &&
                       parseLayer(opt.layer) == LayerShellQt::Window::LayerBottom &&
                       parseKeyboard(opt.keyboard) == LayerShellQt::Window::KeyboardInteractivityNone);
    window->show();
    ambient.startClock(shownOn ? shownOn->refreshRate() : 60.0);
    return app.exec();
}

#include "omarchy-ambient-qml.moc"
#include "moc_ambient_input.cpp"
#include "moc_flock.cpp"
