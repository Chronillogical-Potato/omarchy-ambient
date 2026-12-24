// The models a scene works out in JavaScript, worked out once and kept.
//
// Building a car point by point leaves the JavaScript engine with hundreds of
// megabytes it never gives back, and takes seconds. So a scene asks for its models
// with `ambient.kept(name, make)`: the first time another process loads the scene,
// makes them all and leaves them in the cache; from then on they are read from there
// straight into lists of vectors, and `make` is never called.
#pragma once

#include <QByteArray>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJSEngine>
#include <QJSValue>
#include <QJSValueIterator>
#include <QList>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QString>
#include <QVector2D>
#include <QVector3D>
#include <QVector4D>
#include <QtEndian>

#include <cmath>
#include <cstring>
#include <iostream>

// Any value a model may hold, as bytes. What a mesh is made of (positions, normals,
// uv0s, uv1s, indexes) comes back as lists of vectors, which JavaScript can read like
// arrays; everything else as it was.
class ModelBytes {
public:
    static QByteArray pack(const QJSValue &value) {
        QByteArray out;
        put(out, value, false);
        return out;
    }

    static bool unpack(const QByteArray &bytes, QJSEngine *engine, QJSValue &value) {
        ModelBytes in{bytes, engine};
        value = in.get(0);
        return in.m_ok && in.m_at == bytes.size();
    }

private:
    ModelBytes(const QByteArray &bytes, QJSEngine *engine) : m_bytes(bytes), m_engine(engine) {}

    static constexpr int DEEPEST = 32;

    static bool ofMesh(const QString &key) {
        return key == QLatin1String("positions") || key == QLatin1String("normals") || key == QLatin1String("uv0s") ||
               key == QLatin1String("uv1s") || key == QLatin1String("indexes");
    }

    static void putSize(QByteArray &out, quint32 n) {
        char b[4];
        qToLittleEndian(n, b);
        out.append(b, 4);
    }
    // The first byte of every number, then the second...: alike bytes lie together and
    // pack to half of what they would.
    static void putPlanes(QByteArray &out, const QList<quint32> &words) {
        for (int shift = 0; shift < 32; shift += 8)
            for (const quint32 w : words) out.append(char(w >> shift));
    }
    static quint32 bits(float f) {
        quint32 w;
        std::memcpy(&w, &f, 4);
        return w;
    }
    template <int N, typename V> static bool putVectors(QByteArray &out, const QJSValue &value, quint32 n) {
        QList<quint32> words(qsizetype(n) * N);
        for (quint32 i = 0; i < n; ++i) {
            const QVariant item = value.property(i).toVariant();
            if (item.metaType() != QMetaType::fromType<V>()) return false;
            const V v = item.value<V>();
            // One coordinate after the other, for the same reason.
            for (int c = 0; c < N; ++c) words[qsizetype(c) * n + i] = bits(v[c]);
        }
        out.append(char('0' + N));
        putSize(out, n);
        putPlanes(out, words);
        return true;
    }
    static bool putIndexes(QByteArray &out, const QJSValue &value, quint32 n) {
        QList<quint32> words(n);
        quint32 before = 0;
        for (quint32 i = 0; i < n; ++i) {
            const double d = value.property(i).toNumber();
            if (!(d >= 0 && d <= 4294967295.0) || d != std::floor(d)) return false;
            const quint32 w = quint32(d);
            // The step from the one before, small whichever way it goes.
            const qint32 step = qint32(w - before);
            words[i] = (quint32(step) << 1) ^ quint32(step >> 31);
            before = w;
        }
        out.append('i');
        putSize(out, n);
        putPlanes(out, words);
        return true;
    }
    static void putNumbers(QByteArray &out, std::initializer_list<double> values) {
        for (const double d : values) {
            char b[8];
            quint64 w;
            std::memcpy(&w, &d, 8);
            qToLittleEndian(w, b);
            out.append(b, 8);
        }
    }

    static void put(QByteArray &out, const QJSValue &value, bool mesh, int depth = 0) {
        if (depth > DEEPEST || value.isUndefined() || value.isNull() || value.isCallable()) {
            out.append('n');
        } else if (value.isBool()) {
            out.append(value.toBool() ? 't' : 'f');
        } else if (value.isNumber()) {
            out.append('d');
            putNumbers(out, {value.toNumber()});
        } else if (value.isString()) {
            const QByteArray text = value.toString().toUtf8();
            out.append('s');
            putSize(out, quint32(text.size()));
            out.append(text);
        } else if (value.isArray()) {
            const quint32 n = value.property(QStringLiteral("length")).toUInt();
            if (mesh) {
                const qsizetype from = out.size();
                if (n == 0 || putVectors<3, QVector3D>(out, value, n) || putVectors<2, QVector2D>(out, value, n) || putIndexes(out, value, n)) {
                    if (n == 0) out.append('e');
                    return;
                }
                out.truncate(from);
            }
            out.append('a');
            putSize(out, n);
            for (quint32 i = 0; i < n; ++i) put(out, value.property(i), false, depth + 1);
        } else {
            const QVariant item = value.toVariant();
            if (item.metaType() == QMetaType::fromType<QVector2D>()) {
                const QVector2D v = item.value<QVector2D>();
                out.append('x');
                putNumbers(out, {v.x(), v.y()});
            } else if (item.metaType() == QMetaType::fromType<QVector3D>()) {
                const QVector3D v = item.value<QVector3D>();
                out.append('y');
                putNumbers(out, {v.x(), v.y(), v.z()});
            } else if (item.metaType() == QMetaType::fromType<QVector4D>()) {
                const QVector4D v = item.value<QVector4D>();
                out.append('z');
                putNumbers(out, {v.x(), v.y(), v.z(), v.w()});
            } else {
                QList<std::pair<QString, QJSValue>> fields;
                QJSValueIterator it(value);
                while (it.hasNext()) {
                    it.next();
                    fields.append({it.name(), it.value()});
                }
                out.append('o');
                putSize(out, quint32(fields.size()));
                for (const auto &[name, field] : fields) {
                    const QByteArray text = name.toUtf8();
                    putSize(out, quint32(text.size()));
                    out.append(text);
                    put(out, field, ofMesh(name), depth + 1);
                }
            }
        }
    }

    const uchar *take(qsizetype n) {
        if (!m_ok || n < 0 || n > m_bytes.size() - m_at) {
            m_ok = false;
            return nullptr;
        }
        const uchar *at = reinterpret_cast<const uchar *>(m_bytes.constData()) + m_at;
        m_at += n;
        return at;
    }
    quint32 size() {
        const uchar *b = take(4);
        return b ? qFromLittleEndian<quint32>(b) : 0;
    }
    double number() {
        const uchar *b = take(8);
        if (!b) return 0;
        const quint64 w = qFromLittleEndian<quint64>(b);
        double d;
        std::memcpy(&d, &w, 8);
        return d;
    }
    QString text() {
        const quint32 n = size();
        const uchar *b = take(n);
        return b ? QString::fromUtf8(reinterpret_cast<const char *>(b), n) : QString();
    }
    template <int N, typename V> QJSValue vectors() {
        const qsizetype n = size(), all = n * N;
        const uchar *b = take(all * 4);
        if (!b) return {};
        QList<V> out(n);
        for (int c = 0; c < N; ++c)
            for (qsizetype i = 0; i < n; ++i) {
                const uchar *p = b + c * n + i;
                const quint32 w = p[0] | quint32(p[all]) << 8 | quint32(p[all * 2]) << 16 | quint32(p[all * 3]) << 24;
                float f;
                std::memcpy(&f, &w, 4);
                out[i][c] = f;
            }
        return m_engine->toScriptValue(out);
    }
    QJSValue indexes() {
        const qsizetype n = size();
        const uchar *b = take(n * 4);
        if (!b) return {};
        QList<unsigned int> out(n);
        quint32 before = 0;
        for (qsizetype i = 0; i < n; ++i) {
            const uchar *p = b + i;
            const quint32 w = p[0] | quint32(p[n]) << 8 | quint32(p[n * 2]) << 16 | quint32(p[n * 3]) << 24;
            before += (w >> 1) ^ (~(w & 1) + 1);
            out[i] = before;
        }
        return m_engine->toScriptValue(out);
    }

    QJSValue get(int depth) {
        const uchar *tag = depth > DEEPEST ? nullptr : take(1);
        if (!tag) {
            m_ok = false;
            return {};
        }
        switch (*tag) {
        case 'n': return QJSValue(QJSValue::NullValue);
        case 't': return QJSValue(true);
        case 'f': return QJSValue(false);
        case 'd': return QJSValue(number());
        case 's': return QJSValue(text());
        case 'e': return m_engine->newArray();
        case '2': return vectors<2, QVector2D>();
        case '3': return vectors<3, QVector3D>();
        case 'i': return indexes();
        case 'x': {
            const double x = number(), y = number();
            return m_engine->toScriptValue(QVector2D(x, y));
        }
        case 'y': {
            const double x = number(), y = number(), z = number();
            return m_engine->toScriptValue(QVector3D(x, y, z));
        }
        case 'z': {
            const double x = number(), y = number(), z = number(), w = number();
            return m_engine->toScriptValue(QVector4D(x, y, z, w));
        }
        case 'a': {
            const quint32 n = size();
            if (n > m_bytes.size() - m_at) m_ok = false;
            QJSValue out = m_engine->newArray(m_ok ? n : 0);
            for (quint32 i = 0; m_ok && i < n; ++i) out.setProperty(i, get(depth + 1));
            return out;
        }
        case 'o': {
            const quint32 n = size();
            QJSValue out = m_engine->newObject();
            for (quint32 i = 0; m_ok && i < n; ++i) {
                const QString name = text();
                out.setProperty(name, get(depth + 1));
            }
            return out;
        }
        default: m_ok = false; return {};
        }
    }

    const QByteArray &m_bytes;
    QJSEngine *m_engine;
    qsizetype m_at = 0;
    bool m_ok = true;
};

class ModelStore {
public:
    // `modules` holds the shared scripts. With `making` this is the other process.
    void open(const QString &scene, const QString &modules, bool making) {
        m_scene = scene;
        m_making = making;
        const QDir folder = QFileInfo(scene).absoluteDir();
        const QString cache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
        if (cache.isEmpty()) return;
        m_dir = cache + QLatin1String("/omarchy-ambient-qml/models/") + safe(folder.dirName());
        // Whatever could change a model: every script of the scene and the shared ones.
        QCryptographicHash hash(QCryptographicHash::Sha256);
        hash.addData(QByteArrayLiteral("models 1"));
        for (const QDir &dir : {folder, QDir(modules + QLatin1String("/Omarchy/Ambient"))}) {
            const QStringList files = dir.entryList({QStringLiteral("*.js"), QStringLiteral("*.qml")}, QDir::Files, QDir::Name);
            for (const QString &name : files) {
                QFile f(dir.filePath(name));
                if (!f.open(QIODevice::ReadOnly)) continue;
                hash.addData(name.toUtf8() + '\n' + QByteArray::number(f.size()) + '\n');
                hash.addData(&f);
            }
        }
        m_version = QString::fromLatin1(hash.result().toHex().left(16));
    }

    QJSValue kept(QJSEngine *engine, const QString &name, const QJSValue &make) {
        QJSValue value;
        if (read(engine, name, value)) return value;
        if (!m_making && !m_asked && !m_dir.isEmpty()) {
            m_asked = true;
            makeElsewhere();
            if (read(engine, name, value)) return value;
        }
        value = make.call();
        if (value.isError()) {
            std::cerr << "omarchy-ambient-qml: " << name.toStdString() << ": " << value.toString().toStdString() << '\n';
            return {};
        }
        // As it will be from now on, or a scene could look different the first time.
        const QByteArray bytes = ModelBytes::pack(value);
        write(name, bytes);
        QJSValue same;
        return ModelBytes::unpack(bytes, engine, same) ? same : value;
    }

    // A name that can be a file's.
    static QString safe(QString name) {
        static const QRegularExpression odd(QStringLiteral("[^A-Za-z0-9_.-]"));
        name.replace(odd, QStringLiteral("_"));
        return name.startsWith(QLatin1Char('.')) ? QLatin1Char('_') + name : name;
    }

private:
    QString file(const QString &name) const { return m_dir + QLatin1Char('/') + safe(name) + QLatin1Char('.') + m_version + QLatin1String(".model"); }

    bool read(QJSEngine *engine, const QString &name, QJSValue &value) const {
        if (m_dir.isEmpty()) return false;
        QFile f(file(name));
        if (!f.open(QIODevice::ReadOnly)) return false;
        const QByteArray all = f.readAll();
        const QByteArray body = all.mid(32);
        if (all.size() <= 32 || QCryptographicHash::hash(body, QCryptographicHash::Sha256) != all.left(32)) return false;
        return ModelBytes::unpack(qUncompress(body), engine, value);
    }
    void write(const QString &name, const QByteArray &bytes) const {
        if (m_dir.isEmpty() || !QDir().mkpath(m_dir)) return;
        const QByteArray body = qCompress(bytes, 9);
        QSaveFile f(file(name));
        if (!f.open(QIODevice::WriteOnly)) return;
        f.write(QCryptographicHash::hash(body, QCryptographicHash::Sha256));
        f.write(body);
        if (!f.commit()) return;
        // The same model of an older version of the scene.
        const QRegularExpression mine(QLatin1Char('^') + QRegularExpression::escape(safe(name)) + QLatin1String("\\.[0-9a-f]{16}\\.model$"));
        const QDir dir(m_dir);
        for (const QString &other : dir.entryList({QStringLiteral("*.model")}, QDir::Files | QDir::NoSymLinks))
            if (mine.match(other).hasMatch() && dir.filePath(other) != file(name)) QFile::remove(dir.filePath(other));
    }

    // What it takes to make them goes away with the process that made them.
    void makeElsewhere() const {
        // Nowhere to leave them.
        if (!QDir().mkpath(m_dir) || !QFileInfo(m_dir).isWritable()) return;
        QProcess other;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
        other.setProcessEnvironment(env);
        other.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        other.setStandardInputFile(QProcess::nullDevice());
        other.setStandardOutputFile(QProcess::nullDevice());
        other.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--models"), m_scene});
        if (!other.waitForFinished(60000)) {
            other.kill();
            other.waitForFinished(2000);
        }
    }

    QString m_scene;
    QString m_dir;
    QString m_version;
    bool m_making = false;
    bool m_asked = false;
};
