// Fish for QML scenes, each one swimming on its own: it keeps its place in the
// school, turns no faster than a fish can, beats its tail to speed up and glides
// in between. A hand that comes at them fast frightens the ones it comes at, who
// frighten their neighbors; one that rests makes the curious come and look.
//
// The scene steps it from its clock and draws it from one texture, see
// `poses`. Nothing here knows about Qt Quick 3D.
#pragma once

#include <QByteArray>
#include <QObject>
#include <QVariant>
#include <QVector3D>
#include <QVector4D>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

class AmbientFlock : public QObject {
    Q_OBJECT
    // One map per kind of fish, in the order they are numbered:
    //   count    how many
    //   size     length of the body, which every distance follows
    //   speed    what it cruises at, in units per second
    //   schools  how many groups it keeps to; 0 for loners
    //   unity    0..1, how tight those are
    //   bold     0..1, how curious and how hard to frighten
    //   low high the heights it stays between, the whole box by default
    //   circle   -1..1, how much it goes around the middle and which way
    Q_PROPERTY(QVariantList groups READ groups WRITE setGroups NOTIFY groupsChanged)
    // The water they have.
    Q_PROPERTY(QVector3D low MEMBER m_low NOTIFY shapeChanged)
    Q_PROPERTY(QVector3D high MEMBER m_high NOTIFY shapeChanged)
    // What they swim around: balls, as vector4d(x, y, z, radius).
    Q_PROPERTY(QVariantList obstacles READ obstacles WRITE setObstacles NOTIFY shapeChanged)
    // Where the hand is, where it is seen from, and how much it is there, 0..1.
    Q_PROPERTY(QVector3D finger MEMBER m_finger NOTIFY handChanged)
    Q_PROPERTY(QVector3D eye MEMBER m_eye NOTIFY handChanged)
    Q_PROPERTY(qreal presence MEMBER m_presence NOTIFY handChanged)
    // How far from the hand they mind it.
    Q_PROPERTY(qreal reach MEMBER m_reach NOTIFY handChanged)
    Q_PROPERTY(int seed MEMBER m_seed NOTIFY shapeChanged)
    Q_PROPERTY(int count READ count NOTIFY groupsChanged)
    // Texels per row of `poses`.
    Q_PROPERTY(int columns READ columns NOTIFY groupsChanged)
    // Four rows of RGBA32F, one column per fish:
    //   0  place, and the phase of the tail in radians
    //   1  heading, and how hard it turns, -1..1
    //   2  speed over its cruising speed, effort of the tail 0..1, fright 0..1, size
    //   3  not fish but food: place, and how much is left
    Q_PROPERTY(QByteArray poses READ poses NOTIFY stepped)

public:
    explicit AmbientFlock(QObject *parent = nullptr) : QObject(parent) {}

    QVariantList groups() const { return m_groups; }
    QVariantList obstacles() const { return m_obstacles; }
    int count() const { return static_cast<int>(m_fish.size()); }
    int columns() const { return std::max<int>(MORSELS, count()); }
    QByteArray poses() const { return m_poses; }

    void setObstacles(const QVariantList &list) {
        m_obstacles = list;
        m_balls.clear();
        for (const QVariant &v : list) {
            const QVector4D b = v.value<QVector4D>();
            m_balls.push_back({{b.x(), b.y(), b.z()}, b.w()});
        }
        emit shapeChanged();
    }

    void setGroups(const QVariantList &list) {
        m_groups = list;
        std::vector<Kind> kinds;
        for (const QVariant &v : list) {
            const QVariantMap m = v.toMap();
            Kind k;
            k.count = std::clamp(m.value(QStringLiteral("count"), 1).toInt(), 0, 8000);
            k.size = std::max(0.01f, m.value(QStringLiteral("size"), 1.0).toFloat());
            k.speed = std::max(0.01f, m.value(QStringLiteral("speed"), 3.0).toFloat());
            k.schools = std::max(0, m.value(QStringLiteral("schools"), 0).toInt());
            k.unity = m.value(QStringLiteral("unity"), 0.6).toFloat();
            k.bold = m.value(QStringLiteral("bold"), 0.4).toFloat();
            k.circle = m.value(QStringLiteral("circle"), 0.0).toFloat();
            k.low = m.value(QStringLiteral("low"), -1e6).toFloat();
            k.high = m.value(QStringLiteral("high"), 1e6).toFloat();
            kinds.push_back(k);
        }
        // More or fewer of the same kinds, as when the quality changes: those
        // who stay keep their place.
        const bool same = kinds.size() == m_kinds.size();
        std::vector<std::vector<Fish>> old(m_kinds.size());
        for (const Fish &f : m_fish) old[f.kind].push_back(f);
        m_kinds = std::move(kinds);
        float least = 1e9f;
        for (const Kind &k : m_kinds) least = std::min(least, k.size);
        for (Kind &k : m_kinds) k.big = k.count <= 12 && k.size > least * 3.0f;
        m_giants.clear();
        m_fish.clear();
        m_schools.clear();
        for (size_t k = 0; k < m_kinds.size(); ++k) {
            Kind &kind = m_kinds[k];
            kind.first = static_cast<int>(m_schools.size());
            const int schools = kind.schools > 0 ? kind.schools : kind.count;
            for (int s = 0; s < schools; ++s) {
                School g;
                g.kind = static_cast<int>(k);
                m_schools.push_back(g);
            }
            for (int n = 0; n < kind.count; ++n) {
                if (same && n < static_cast<int>(old[k].size())) {
                    Fish f = old[k][n];
                    f.school = kind.first + n % schools;
                    f.size = kind.size * f.build;
                    m_fish.push_back(f);
                    continue;
                }
                Fish f;
                f.kind = static_cast<int>(k);
                f.school = kind.first + n % schools;
                f.build = uniform(0.78f, 1.18f);
                f.size = kind.size * f.build;
                f.nerve = std::clamp(kind.bold + uniform(-0.3f, 0.3f), 0.0f, 1.0f);
                f.place = {uniform(-1, 1), uniform(-1, 1), uniform(-1, 1)};
                const float a = uniform(-3.1416f, 3.1416f);
                f.h = {std::cos(a), 0, std::sin(a)};
                f.wish = f.h;
                f.v = kind.speed;
                f.phase = uniform(0, 6.28f);
                f.rest = uniform(-1, 1);
                m_fish.push_back(f);
            }
        }
        for (size_t i = 0; i < m_fish.size(); ++i)
            if (m_kinds[m_fish[i].kind].big) m_giants.push_back(static_cast<int>(i));
        m_fresh = true;
        write();
        emit groupsChanged();
        emit stepped();
    }

    Q_INVOKABLE void step(double seconds) {
        const float dt = static_cast<float>(std::clamp(seconds, 0.0, 0.05));
        if (dt <= 0.0f || m_fish.empty()) return;
        ++m_tick;
        if (m_fresh) settle();
        watch(dt);
        sink(dt);
        for (School &g : m_schools) wander(g, dt);
        sort();
        // Half of them think at a time, all of them swim.
        for (size_t i = m_tick & 1; i < m_fish.size(); i += 2) think(m_fish[i], static_cast<int>(i), dt * 2);
        for (Fish &f : m_fish) swim(f, dt);
        write();
        emit stepped();
    }

    // Something happens at a point: they dart away from it.
    Q_INVOKABLE void scare(const QVector3D &where, double reach, double strength = 1.0) {
        const V at{where.x(), where.y(), where.z()};
        for (Fish &f : m_fish) {
            const V away = f.p - at;
            const float d = away.length();
            if (d < reach) dart(f, away, static_cast<float>(strength) * (1.0f - 0.6f * d / static_cast<float>(reach)));
        }
    }
    // A sound: some of them start, wherever they are.
    Q_INVOKABLE void startle(double strength) {
        for (Fish &f : m_fish)
            if (uniform(0, 1) < 0.5f * strength) f.v = std::max(f.v, m_kinds[f.kind].speed * (1.0f + 1.4f * static_cast<float>(strength)));
    }
    // Flakes of food from here, which sink.
    Q_INVOKABLE void feed(const QVector3D &where, int flakes = 6) {
        for (int n = 0; n < flakes; ++n) {
            Morsel &m = m_food[m_next];
            m_next = (m_next + 1) % MORSELS;
            const float wide = m_kinds.empty() ? 1.0f : m_kinds.front().size * 2.5f;
            m.p = {where.x() + uniform(-1, 1) * wide, where.y() + uniform(-0.4f, 0.4f) * wide, where.z() + uniform(-1, 1) * wide};
            m.p.x = std::clamp(m.p.x, m_low.x(), m_high.x());
            m.p.z = std::clamp(m.p.z, m_low.z(), m_high.z());
            m.left = 1.0f;
            m.sway = uniform(0, 6.28f);
        }
    }
    Q_INVOKABLE QVector3D at(int i) const {
        if (i < 0 || i >= count()) return {};
        return {m_fish[i].p.x, m_fish[i].p.y, m_fish[i].p.z};
    }

signals:
    void groupsChanged();
    void shapeChanged();
    void handChanged();
    void stepped();

private:
    static constexpr int MORSELS = 48;

    struct V {
        float x = 0, y = 0, z = 0;
        V operator+(const V &o) const { return {x + o.x, y + o.y, z + o.z}; }
        V operator-(const V &o) const { return {x - o.x, y - o.y, z - o.z}; }
        V operator*(float k) const { return {x * k, y * k, z * k}; }
        V &operator+=(const V &o) { x += o.x; y += o.y; z += o.z; return *this; }
        float dot(const V &o) const { return x * o.x + y * o.y + z * o.z; }
        float length() const { return std::sqrt(dot(*this)); }
        V unit() const { const float l = length(); return l > 1e-6f ? *this * (1.0f / l) : V{1, 0, 0}; }
    };
    struct Ball { V p; float r; };
    struct Kind {
        int count = 0, schools = 0, first = 0;
        // So much bigger than the rest that they count one by one.
        bool big = false;
        float size = 1, speed = 3, unity = 0.6f, bold = 0.4f, circle = 0, low = -1e6f, high = 1e6f;
    };
    struct School { int kind = 0; V at, goal; float left = 0; bool settled = false; };
    struct Fish {
        V p, h, wish, place;
        float v = 1, turn = 0, spin = 0, phase = 0, effort = 0, rest = 0, fright = 0, size = 1, build = 1, nerve = 0.5f, calm = 0, haste = 1;
        int kind = 0, school = 0;
        bool settled = false;
    };
    struct Morsel { V p; float left = 0, sway = 0; };

    float uniform(float a, float b) {
        m_random = m_random * 1664525u + 1013904223u + static_cast<uint32_t>(m_seed) * 2u;
        return a + (b - a) * static_cast<float>(m_random >> 8) / 16777216.0f;
    }

    float floorOf(const Kind &k) const { return std::max(m_low.y(), k.low); }
    float roofOf(const Kind &k) const { return std::min(m_high.y(), k.high); }

    // -1..1 on every axis to a point in the water that kind has.
    V within(const Kind &k, const V &u) const {
        const float lo = floorOf(k), hi = std::max(lo, roofOf(k)), pad = 0.86f;
        return {(m_low.x() + m_high.x()) / 2 + u.x * pad * (m_high.x() - m_low.x()) / 2, (lo + hi) / 2 + u.y * pad * (hi - lo) / 2,
                (m_low.z() + m_high.z()) / 2 + u.z * pad * (m_high.z() - m_low.z()) / 2};
    }

    // Gives the new ones a place, once the shape of the water is known.
    void settle() {
        m_fresh = false;
        for (School &g : m_schools) {
            if (g.settled) continue;
            g.settled = true;
            g.at = within(m_kinds[g.kind], {uniform(-1, 1), uniform(-1, 1), uniform(-1, 1)});
            g.goal = g.at;
        }
        for (Fish &f : m_fish) {
            if (f.settled) continue;
            f.settled = true;
            const Kind &k = m_kinds[f.kind];
            f.p = m_schools[f.school].at + f.place * (k.size * std::cbrt(static_cast<float>(k.count) / std::max(1, k.schools)) * 1.4f);
            f.p.y = std::clamp(f.p.y, floorOf(k), std::max(floorOf(k), roofOf(k)));
        }
    }

    // How the hand moves: slow is interesting, fast is a threat.
    void watch(float dt) {
        const V finger{m_finger.x(), m_finger.y(), m_finger.z()}, eye{m_eye.x(), m_eye.y(), m_eye.z()};
        if (!m_seen) { m_seen = true; m_last = finger; }
        const V moved = (finger - m_last) * (1.0f / dt);
        m_last = finger;
        const float k = 1.0f - std::exp(-dt * 9.0f);
        m_hand += (moved - m_hand) * k;
        const float across = std::max(1.0f, m_high.x() - m_low.x());
        const float pace = m_hand.length() / across;
        const float rush = std::clamp((pace - 0.22f) / 0.6f, 0.0f, 1.0f) * static_cast<float>(m_presence);
        // Fear comes at once and leaves slowly.
        m_rush = std::max(rush, m_rush * std::exp(-dt * 1.6f));
        m_still += (((pace < 0.10f ? 1.0f : 0.0f) * static_cast<float>(m_presence)) - m_still) * (1.0f - std::exp(-dt * (pace < 0.10f ? 0.9f : 4.0f)));
        m_ray = (finger - eye).unit();
        m_from = eye;
    }

    void sink(float dt) {
        for (Morsel &m : m_food) {
            if (m.left <= 0.0f) continue;
            m.sway += dt;
            const bool down = m.p.y <= m_low.y();
            if (down) { m.left -= dt / 8.0f; continue; }
            m.p.y -= dt * (m_high.y() - m_low.y()) * 0.055f;
            m.p.x += std::sin(m.sway * 2.3f) * dt * 0.5f;
            m.p.z += std::cos(m.sway * 1.7f) * dt * 0.4f;
        }
    }

    void wander(School &g, float dt) {
        const Kind &k = m_kinds[g.kind];
        const V way = g.goal - g.at;
        g.left -= dt;
        const float far = way.length();
        if (g.left < 0.0f || far < k.size * 3.0f) {
            V u;
            if (std::abs(k.circle) > 0.05f && uniform(0, 1) < std::abs(k.circle)) {
                // On around the middle.
                const V mid = within(k, {0, 0, 0});
                const float rx = (m_high.x() - m_low.x()) / 2, rz = (m_high.z() - m_low.z()) / 2;
                const float a = std::atan2((g.at.z - mid.z) / rz, (g.at.x - mid.x) / rx) + (k.circle > 0 ? 1.0f : -1.0f) * uniform(0.7f, 1.2f);
                const float r = uniform(0.45f, 0.95f);
                u = {std::cos(a) * r, uniform(-1, 1), std::sin(a) * r};
            } else {
                u = {uniform(-1, 1), uniform(-1, 1), uniform(-1, 1)};
            }
            g.goal = within(k, u);
            for (const Ball &b : m_balls) {
                const V off = g.goal - b.p;
                if (off.length() < b.r + k.size * 2) g.goal = b.p + off.unit() * (b.r + k.size * 4);
            }
            g.left = 4.0f + (g.goal - g.at).length() / k.speed * uniform(0.8f, 1.3f);
        }
        // The place they follow goes a little slower than they can.
        g.at += way.unit() * std::min(far, k.speed * 0.82f * dt);
    }

    // Sorted into boxes as wide as the furthest a fish looks for its neighbors.
    void sort() {
        float widest = 0.01f;
        for (const Kind &k : m_kinds)
            if (!k.big) widest = std::max(widest, k.size * 1.18f);
        m_cell = std::max(widest * 3.0f, (m_high - m_low).length() / 90.0f);
        const auto along = [this](float a, float b) { return std::clamp(static_cast<int>((b - a) / m_cell) + 3, 1, 96); };
        m_nx = along(m_low.x(), m_high.x());
        m_ny = along(m_low.y(), m_high.y());
        m_nz = along(m_low.z(), m_high.z());
        m_start.assign(static_cast<size_t>(m_nx) * m_ny * m_nz + 1, 0);
        m_box.resize(m_fish.size());
        for (size_t i = 0; i < m_fish.size(); ++i) {
            m_box[i] = m_kinds[m_fish[i].kind].big ? -1 : boxOf(m_fish[i].p);
            if (m_box[i] >= 0) ++m_start[m_box[i] + 1];
        }
        for (size_t b = 1; b < m_start.size(); ++b) m_start[b] += m_start[b - 1];
        m_order.resize(m_fish.size());
        m_fill.assign(m_start.begin(), m_start.end() - 1);
        for (size_t i = 0; i < m_fish.size(); ++i)
            if (m_box[i] >= 0) m_order[m_fill[m_box[i]]++] = static_cast<int>(i);
    }
    int slot(float v, float low, int n) const { return std::clamp(static_cast<int>(std::floor((v - low) / m_cell)) + 1, 0, n - 1); }
    int boxOf(const V &p) const {
        return (slot(p.y, m_low.y(), m_ny) * m_nz + slot(p.z, m_low.z(), m_nz)) * m_nx + slot(p.x, m_low.x(), m_nx);
    }

    void dart(Fish &f, const V &away, float strength) {
        if (strength <= f.fright) return;
        f.fright = std::min(1.0f, strength);
        V to = away.unit();
        to.y *= 0.5f;
        // Not all the same way.
        to = (to + V{uniform(-1, 1), uniform(-0.5f, 0.5f), uniform(-1, 1)} * 0.45f + f.h * 0.35f).unit();
        f.wish = to;
        f.calm = 0.35f;
    }

    void think(Fish &f, int self, float dt) {
        const Kind &k = m_kinds[f.kind];
        const School &g = m_schools[f.school];
        const float s = f.size;
        V away, along, middle;
        int seen = 0;
        float spread = 0;
        V spreadFrom;
        const float near_ = s * 1.45f, look = std::min(m_cell, s * 3.4f);
        for (const int other : m_giants) {
            if (other == self) continue;
            const Fish &o = m_fish[other];
            const V d = f.p - o.p;
            const float r = d.length() + 1e-4f, room = s + o.size * 0.85f;
            if (r < room) away += d * (1.6f * (room - r) / (room * r) / std::max(0.2f, r / room));
        }
        const int bx = slot(f.p.x, m_low.x(), m_nx), by = slot(f.p.y, m_low.y(), m_ny), bz = slot(f.p.z, m_low.z(), m_nz);
        int left = k.big ? 0 : 70;
        for (int y = std::max(0, by - 1); y <= std::min(m_ny - 1, by + 1); ++y)
        for (int z = std::max(0, bz - 1); z <= std::min(m_nz - 1, bz + 1); ++z)
        for (int x = std::max(0, bx - 1); x <= std::min(m_nx - 1, bx + 1); ++x) {
            const int box = (y * m_nz + z) * m_nx + x;
            for (int n = m_start[box]; n < m_start[box + 1] && left > 0; ++n) {
                const int other = m_order[n];
                if (other == self) continue;
                const Fish &o = m_fish[other];
                const V d = f.p - o.p;
                const float dd = d.dot(d), room = near_ * 0.5f + o.size * 0.72f;
                if (dd > look * look && dd > room * room) continue;
                --left;
                const float r = std::sqrt(dd) + 1e-4f;
                if (r < room) away += d * ((room - r) / (room * r));
                if (o.kind != f.kind) continue;
                if (o.fright > spread) { spread = o.fright; spreadFrom = o.h; }
                if (o.school == f.school && f.h.dot(d) < r * 0.6f) { along += o.h; middle += o.p; ++seen; }
            }
        }
        // Fear is catching, and fades as it goes from one to the next.
        if (spread > 0.45f && f.fright < spread * 0.5f && uniform(0, 1) < dt * 14.0f) dart(f, spreadFrom, spread * 0.8f);

        f.fright *= std::exp(-dt * 0.9f);
        f.calm -= dt;

        V want = f.h * 0.6f;
        float haste = 1.0f;
        const V seat = g.at + f.place * (s * std::cbrt(static_cast<float>(k.count) / std::max(1, k.schools)) * (1.9f - k.unity));
        if (k.schools > 0) {
            if (seen > 0) {
                want += along.unit() * (1.1f * k.unity);
                const V in = middle * (1.0f / seen) - f.p;
                want += in * (0.35f * k.unity / s);
            }
            const V to = seat - f.p;
            const float far = to.length();
            want += to.unit() * std::min(1.6f, far / (s * 7.0f));
            haste = std::clamp(0.75f + far / (s * 16.0f), 0.75f, 1.7f);
        } else {
            const V to = g.at - f.p;
            want += to.unit() * std::min(0.9f, to.length() / (s * 5.0f));
            haste = 0.55f + 0.45f * std::min(1.0f, to.length() / (s * 6.0f));
        }
        want += away * 2.6f;

        // Food is worth hurrying for.
        const Morsel *bite = nullptr;
        float best = s * 26.0f;
        for (const Morsel &m : m_food) {
            if (m.left <= 0.0f || m.p.y > m_high.y()) continue;
            const float d = (m.p - f.p).length() * (1.3f - 0.6f * f.nerve);
            if (d < best) { best = d; bite = &m; }
        }
        if (bite && f.fright < 0.4f) {
            const V to = bite->p - f.p;
            want = to.unit() * 2.4f + away * 1.2f;
            haste = 2.3f;
            if ((f.p + f.h * (s * 0.5f) - bite->p).length() < s * 0.55f) const_cast<Morsel *>(bite)->left = 0.0f;
        }

        // The hand. What counts is where it is seen, so distance is to the line of sight.
        if (m_presence > 0.02) {
            const float reach = static_cast<float>(m_reach);
            const V from = f.p - m_from;
            const V off = from - m_ray * from.dot(m_ray);
            const float d = off.length();
            const float minds = reach * (0.45f + 1.0f * m_rush);
            if (m_rush > 0.12f + 0.4f * f.nerve && d < minds && f.calm < 0.0f)
                dart(f, off + m_hand * (reach * 0.35f / (m_hand.length() + 1.0f)), std::min(1.0f, 0.55f + m_rush * (1.0f - 0.5f * d / minds)));
            const float skin = s * 1.7f + reach * 0.12f;
            // Never through the finger.
            if (d < skin) want += off.unit() * (3.0f * (1.0f - d / skin) * static_cast<float>(m_presence));
            const float keen = m_still * std::clamp(f.nerve * 2.0f - 0.55f, 0.0f, 1.0f);
            if (!bite && keen > 0.05f && f.fright < 0.25f) {
                const V finger{m_finger.x(), m_finger.y(), m_finger.z()};
                const V spot = finger + f.place * (reach * 0.45f + s * 2.0f);
                const V to = spot - f.p;
                const float far = to.length();
                if (far < reach * 5.0f) {
                    want = want * (1.0f - 0.8f * keen) + to.unit() * (std::min(2.2f, far / (s * 2.0f)) * keen);
                    // There, it hangs in the water and looks.
                    if (far < s * 3.0f) want += (finger - f.p).unit() * (1.6f * keen);
                    haste = haste * (1 - keen) + keen * std::clamp(far / (s * 5.0f), 0.18f, 1.6f);
                }
            }
        }

        // Things in the way, seen in time.
        for (const Ball &b : m_balls) {
            const V to = f.p - b.p;
            const float d = to.length(), gap = d - b.r, care = s * 2.2f + f.v * 0.45f;
            if (gap > care) continue;
            const V out = to.unit();
            const float push = 1.0f - std::max(0.0f, gap) / care;
            want += out * (push * push * 5.0f);
            // Around it, not back.
            const float into = want.dot(out);
            if (into < 0.0f) want += out * (-into * push);
        }
        const float lo = floorOf(k), hi = roofOf(k), pad = s * 2.0f + f.v * 0.35f;
        want.x += wall(f.p.x, m_low.x(), m_high.x(), pad);
        want.y += wall(f.p.y, lo, hi, std::min(pad, (hi - lo) * 0.3f));
        want.z += wall(f.p.z, m_low.z(), m_high.z(), pad);

        if (f.fright > 0.35f) {
            // Mostly the way it first jumped.
            want = f.wish * 2.0f + want * 0.5f;
            haste = 1.0f + 3.2f * f.fright;
        }
        f.haste = haste;
        // Fish swim nearly level.
        V to = want.unit();
        const float steep = f.fright > 0.35f ? 0.7f : 0.42f;
        to.y = std::clamp(to.y, -steep, steep);
        to = to.unit();
        const float k_ = 1.0f - std::exp(-dt * (f.fright > 0.35f ? 14.0f : 4.5f));
        f.wish = (f.wish + (to - f.wish) * k_).unit();
    }

    static float wall(float at, float low, float high, float pad) {
        if (at < low + pad) return std::min(3.0f, (low + pad - at) / pad * 2.2f);
        if (at > high - pad) return -std::min(3.0f, (at - high + pad) / pad * 2.2f);
        return 0.0f;
    }

    void swim(Fish &f, float dt) {
        const Kind &k = m_kinds[f.kind];
        // Yaw and pitch on their own, with a body that takes time to turn.
        const float yaw = std::atan2(f.h.z, f.h.x), pitch = std::asin(std::clamp(f.h.y, -1.0f, 1.0f));
        const float toYaw = std::atan2(f.wish.z, f.wish.x), toPitch = std::asin(std::clamp(f.wish.y, -1.0f, 1.0f));
        float left = toYaw - yaw;
        left -= 6.2831853f * std::round(left / 6.2831853f);
        const float quick = 1.0f + 3.0f * f.fright, most = (2.4f + 0.9f * k.speed / k.size * 0.3f) * quick;
        const float spin = std::clamp(left * 3.6f * quick, -most, most);
        f.spin += (spin - f.spin) * (1.0f - std::exp(-dt * 7.0f * quick));
        const float a = yaw + f.spin * dt, b = pitch + (toPitch - pitch) * (1.0f - std::exp(-dt * 2.6f * quick));
        f.h = {std::cos(a) * std::cos(b), std::sin(b), std::sin(a) * std::cos(b)};
        f.turn += (std::clamp(f.spin / 3.2f, -1.0f, 1.0f) - f.turn) * (1.0f - std::exp(-dt * 9.0f));

        // A few beats of the tail, then a glide.
        f.rest -= dt;
        const float cruise = k.speed * f.haste * (0.9f + 0.2f * f.build);
        if (f.rest < -0.9f - 0.7f * f.nerve) f.rest = uniform(0.25f, 0.85f);
        const bool beating = f.rest < 0.0f || f.fright > 0.3f || f.v < cruise * 0.62f || std::abs(f.spin) > 1.6f;
        const float effort = beating ? std::clamp(0.45f + (cruise * 1.12f - f.v) / (k.speed * 0.9f) + 0.35f * std::abs(f.turn), 0.25f, 1.0f) : 0.06f;
        f.effort += (effort - f.effort) * (1.0f - std::exp(-dt * (f.fright > 0.3f ? 16.0f : 5.0f)));
        if (beating) f.v += (cruise * 1.12f - f.v) * (1.0f - std::exp(-dt * (f.fright > 0.35f ? 9.0f : 2.2f)));
        else f.v *= std::exp(-dt * 0.55f);
        // Turning costs speed.
        f.v *= std::exp(-dt * 0.35f * std::abs(f.spin));
        f.phase = std::fmod(f.phase + dt * (2.0f + 6.2831853f * f.v / (f.size * 0.85f)) * (0.25f + 0.75f * f.effort), 6283.1853f);
        f.p += f.h * (f.v * dt);

        for (const Ball &o : m_balls) {
            const V off = f.p - o.p;
            const float d = off.length(), least = o.r + f.size * 0.3f;
            if (d < least) f.p += off.unit() * ((least - d) * std::min(1.0f, dt * 12.0f));
        }
        const float lo = floorOf(k), hi = std::max(lo, roofOf(k)), slack = f.size;
        f.p.x = std::clamp(f.p.x, m_low.x() - slack, m_high.x() + slack);
        f.p.y = std::clamp(f.p.y, lo, hi);
        f.p.z = std::clamp(f.p.z, m_low.z() - slack, m_high.z() + slack);
    }

    void write() {
        const size_t wide = static_cast<size_t>(columns());
        QByteArray next(static_cast<qsizetype>(wide * 4 * 4 * sizeof(float)), '\0');
        float *out = reinterpret_cast<float *>(next.data());
        const auto put = [&](size_t row, size_t i, float a, float b, float c, float d) {
            float *t = out + (row * wide + i) * 4;
            t[0] = a; t[1] = b; t[2] = c; t[3] = d;
        };
        for (size_t i = 0; i < m_fish.size(); ++i) {
            const Fish &f = m_fish[i];
            put(0, i, f.p.x, f.p.y, f.p.z, f.phase);
            put(1, i, f.h.x, f.h.y, f.h.z, f.turn);
            put(2, i, f.v / m_kinds[f.kind].speed, f.effort, f.fright, f.size);
        }
        for (size_t i = 0; i < MORSELS; ++i) put(3, i, m_food[i].p.x, m_food[i].p.y, m_food[i].p.z, std::max(0.0f, m_food[i].left));
        m_poses = next;
    }

    QVariantList m_groups, m_obstacles;
    QVector3D m_low{-10, -10, -10}, m_high{10, 10, 10}, m_finger, m_eye{0, 0, 100};
    qreal m_presence = 0, m_reach = 6;
    int m_seed = 7;
    uint32_t m_random = 20240917u;
    unsigned m_tick = 0;
    bool m_seen = false, m_fresh = false;
    V m_last, m_hand, m_ray, m_from;
    float m_rush = 0, m_still = 0, m_cell = 1;
    int m_nx = 1, m_ny = 1, m_nz = 1, m_next = 0;
    std::vector<Kind> m_kinds;
    std::vector<School> m_schools;
    std::vector<Fish> m_fish;
    std::vector<Ball> m_balls;
    std::vector<int> m_giants, m_start, m_fill, m_order, m_box;
    Morsel m_food[MORSELS];
    QByteArray m_poses;
};
