// Pure C++17 zero-Python background & theme selector for omarchy-ambient.
// 1:1 drop-in replacement for background_selector.py and run-preview.py.

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

extern char** environ;

namespace fs = std::filesystem;

namespace {

// -----------------------------------------------------------------------------
// Error handling & constants
// -----------------------------------------------------------------------------

struct SelectorError : public std::runtime_error {
    using std::runtime_error::runtime_error;
};

constexpr const char* PLUGIN_ID = "avillagran.ambient-selector";
constexpr int MAX_RESOLUTION_STEPS = 4;
constexpr int MIN_FPS = 20;
constexpr int MAX_FPS = 240;
constexpr int AUTO_FPS = 0;
constexpr int MAX_LEARNED_DENSITY = 2;

constexpr int THEME_THUMB_W = 768;
constexpr int THEME_THUMB_H = 432;
constexpr int THEME_THUMB_HIDPI_W = 1536;
constexpr int THEME_THUMB_HIDPI_H = 864;
constexpr int THEME_THUMB_QUALITY = 84;
constexpr int THEME_THUMB_HIDPI_QUALITY = 88;
constexpr long long LOW_MEM_THRESHOLD_KB = 2621440LL;

const std::vector<std::string> GL_SCENES = {"crystal-drift", "signal-field"};
const std::vector<std::string> INTERNAL_META_SOURCES = {
    "video", "vibes", "amiga", "ttfx", "screensaver"
};
const std::vector<std::string> BG_CATEGORIES = {
    "images", "native", "parallax", "videos", "animated", "web", "amiga", "vibes"
};
const std::vector<std::string> SHADER_EXTS = {".frag", ".glsl"};
const std::vector<std::string> LOOSE_EXTS = {".html", ".svg", ".qml", ".frag", ".glsl"};

const std::vector<std::string> IMAGE_EXTS = {
    ".png", ".jpg", ".jpeg", ".webp", ".avif", ".bmp"
};
const std::vector<std::string> VIDEO_EXTS = {
    ".mp4", ".m4v", ".mov", ".webm", ".mkv", ".avi", ".mpeg", ".mpg",
    ".ts", ".m2ts", ".mts", ".wmv", ".asf", ".flv", ".f4v", ".ogv",
    ".3gp", ".3g2", ".apng", ".gif"
};
const std::vector<std::string> PREVIEW_IMAGE_EXTS = {
    ".png", ".jpg", ".jpeg", ".webp", ".gif", ".bmp", ".avif"
};
const std::vector<std::string> PREVIEW_VIDEO_EXTS = {
    ".mp4", ".m4v", ".mov", ".webm", ".mkv", ".avi"
};
const std::vector<std::string> THEME_BG_FALLBACK_IMAGE_EXTS = {
    ".jpg", ".jpeg", ".png", ".gif", ".bmp", ".webp", ".avif"
};

// -----------------------------------------------------------------------------
// String & Path helpers
// -----------------------------------------------------------------------------

inline bool is_ascii_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

inline bool is_ascii_alpha(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

inline bool is_ascii_alnum(unsigned char c) {
    return is_ascii_alpha(c) || (c >= '0' && c <= '9');
}

inline bool is_hex_digit(unsigned char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

std::string_view trim_sv(std::string_view s) {
    size_t start = 0;
    while (start < s.size() && is_ascii_space(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && is_ascii_space(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string trim(std::string_view s) {
    return std::string(trim_sv(s));
}

std::string to_lower(std::string_view s) {
    std::string out(s);
    for (char& ch : out) {
        unsigned char u = static_cast<unsigned char>(ch);
        if (u >= 'A' && u <= 'Z') {
            ch = static_cast<char>(u - 'A' + 'a');
        }
    }
    return out;
}

std::string title_word(std::string_view s) {
    if (s.empty()) return "";
    std::string out = to_lower(s);
    unsigned char u = static_cast<unsigned char>(out[0]);
    if (u >= 'a' && u <= 'z') {
        out[0] = static_cast<char>(u - 'a' + 'A');
    }
    return out;
}

bool starts_with(std::string_view s, std::string_view prefix) {
    return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
}

bool ends_with(std::string_view s, std::string_view suffix) {
    return s.size() >= suffix.size() && s.substr(s.size() - suffix.size()) == suffix;
}

bool ends_with_ci(std::string_view s, std::string_view suffix) {
    if (s.size() < suffix.size()) return false;
    size_t off = s.size() - suffix.size();
    for (size_t i = 0; i < suffix.size(); ++i) {
        unsigned char a = static_cast<unsigned char>(s[off + i]);
        unsigned char b = static_cast<unsigned char>(suffix[i]);
        if (a >= 'A' && a <= 'Z') a = static_cast<unsigned char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = static_cast<unsigned char>(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

bool has_ext_ci(std::string_view s, const std::vector<std::string>& exts) {
    for (const auto& e : exts) {
        if (ends_with_ci(s, e)) return true;
    }
    return false;
}

bool contains_str(const std::vector<std::string>& vec, std::string_view target) {
    for (const auto& v : vec) {
        if (v == target) return true;
    }
    return false;
}

std::vector<std::string> split_ws(std::string_view s) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && is_ascii_space(static_cast<unsigned char>(s[i]))) ++i;
        if (i >= s.size()) break;
        size_t j = i;
        while (j < s.size() && !is_ascii_space(static_cast<unsigned char>(s[j]))) ++j;
        out.emplace_back(s.substr(i, j - i));
        i = j;
    }
    return out;
}

std::pair<std::string, std::string> split_first_ws(std::string_view s) {
    s = trim_sv(s);
    if (s.empty()) return {"", ""};
    size_t i = 0;
    while (i < s.size() && !is_ascii_space(static_cast<unsigned char>(s[i]))) ++i;
    std::string first(s.substr(0, i));
    while (i < s.size() && is_ascii_space(static_cast<unsigned char>(s[i]))) ++i;
    std::string second(s.substr(i));
    return {first, second};
}

std::vector<std::string> split_lines(std::string_view s) {
    std::vector<std::string> lines;
    size_t i = 0;
    while (i < s.size()) {
        size_t nl = s.find('\n', i);
        if (nl == std::string_view::npos) {
            std::string_view rem = s.substr(i);
            if (!rem.empty() && rem.back() == '\r') rem.remove_suffix(1);
            lines.emplace_back(rem);
            break;
        }
        std::string_view line = s.substr(i, nl - i);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        lines.emplace_back(line);
        i = nl + 1;
    }
    return lines;
}

int parse_int_strict(std::string_view raw) {
    std::string_view s = trim_sv(raw);
    if (s.empty()) throw SelectorError("invalid integer: " + std::string(raw));
    if (s.front() == '+') {
        s.remove_prefix(1);
        if (s.empty() || s.front() == '-' || s.front() == '+') {
            throw SelectorError("invalid integer: " + std::string(raw));
        }
    }
    int val = 0;
    auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), val);
    if (ec != std::errc() || ptr != s.data() + s.size()) {
        throw SelectorError("invalid integer: " + std::string(raw));
    }
    return val;
}

std::optional<int> try_parse_int(std::string_view raw) {
    try {
        return parse_int_strict(raw);
    } catch (...) {
        return std::nullopt;
    }
}

std::string clean_tsv(std::string_view text) {
    std::string out(text);
    for (char& ch : out) {
        if (ch == '\t' || ch == '\n' || ch == '\r') ch = ' ';
    }
    return trim(out);
}

std::string human_label(std::string_view stem) {
    std::string collapsed;
    collapsed.reserve(stem.size());
    bool in_sep = false;
    for (char ch : stem) {
        if (ch == '-' || ch == '_') {
            if (!in_sep) {
                collapsed.push_back(' ');
                in_sep = true;
            }
        } else {
            collapsed.push_back(ch);
            in_sep = false;
        }
    }
    std::string spaced = trim(collapsed);
    if (spaced.empty()) {
        return std::string(stem);
    }
    // Match Python re.sub(r'\b[a-z]', lambda m: m.group(0).upper(), spaced):
    // word chars in ASCII are [A-Za-z0-9_], plus UTF-8 non-ASCII letters/digits (>= 0x80).
    auto is_word_byte = [](unsigned char c) {
        return is_ascii_alnum(c) || c == '_' || c >= 0x80;
    };
    for (size_t i = 0; i < spaced.size(); ++i) {
        unsigned char cur = static_cast<unsigned char>(spaced[i]);
        if (cur >= 'a' && cur <= 'z') {
            bool prev_is_word = (i > 0) && is_word_byte(static_cast<unsigned char>(spaced[i - 1]));
            if (!prev_is_word) {
                spaced[i] = static_cast<char>(cur - 'a' + 'A');
            }
        }
    }
    return spaced;
}

void append_utf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        append_utf8(out, 0xFFFD);
    }
}

std::string html_unescape(std::string_view raw) {
    if (raw.find('&') == std::string_view::npos) return std::string(raw);
    std::string out;
    out.reserve(raw.size());
    size_t i = 0;
    while (i < raw.size()) {
        if (raw[i] != '&') {
            out.push_back(raw[i++]);
            continue;
        }
        size_t semi = raw.find(';', i + 1);
        if (semi == std::string_view::npos || semi - i > 16) {
            out.push_back(raw[i++]);
            continue;
        }
        std::string_view ent = raw.substr(i + 1, semi - i - 1);
        bool matched = false;
        if (!ent.empty() && ent[0] == '#') {
            uint32_t cp = 0;
            if (ent.size() > 2 && (ent[1] == 'x' || ent[1] == 'X')) {
                std::string_view hex = ent.substr(2);
                auto [p, ec] = std::from_chars(hex.data(), hex.data() + hex.size(), cp, 16);
                if (ec == std::errc() && p == hex.data() + hex.size()) {
                    append_utf8(out, cp);
                    matched = true;
                }
            } else if (ent.size() > 1) {
                std::string_view dec = ent.substr(1);
                auto [p, ec] = std::from_chars(dec.data(), dec.data() + dec.size(), cp, 10);
                if (ec == std::errc() && p == dec.data() + dec.size()) {
                    append_utf8(out, cp);
                    matched = true;
                }
            }
        } else {
            static const std::unordered_map<std::string_view, std::string_view> named = {
                {"amp", "&"}, {"lt", "<"}, {"gt", ">"}, {"quot", "\""}, {"apos", "'"},
                {"nbsp", "\xC2\xA0"}, {"ndash", "\xE2\x80\x93"}, {"mdash", "\xE2\x80\x94"},
                {"copy", "\xC2\xA9"}, {"reg", "\xC2\xAE"}, {"trade", "\xE2\x84\xA2"},
                {"hellip", "\xE2\x80\xA6"}, {"rsquo", "\xE2\x80\x99"}, {"lsquo", "\xE2\x80\x98"},
                {"rdquo", "\xE2\x80\x9D"}, {"ldquo", "\xE2\x80\x9C"}, {"bull", "\xE2\x80\xA2"},
                {"middot", "\xC2\xB7"}
            };
            auto it = named.find(ent);
            if (it != named.end()) {
                out.append(it->second);
                matched = true;
            }
        }
        if (matched) {
            i = semi + 1;
        } else {
            out.push_back(raw[i++]);
        }
    }
    return out;
}

// Strip trailing slashes (except "/") so .filename()/.parent_path() match Python pathlib.Path.
fs::path norm_path(const fs::path& p) {
    std::string s = p.string();
    while (s.size() > 1 && s.back() == '/') {
        s.pop_back();
    }
    return fs::path(s);
}

std::string path_name(const fs::path& p) {
    return norm_path(p).filename().string();
}

std::string path_stem(const fs::path& p) {
    std::string name = path_name(p);
    size_t dot = name.rfind('.');
    if (dot == std::string::npos || dot == 0) return name;
    return name.substr(0, dot);
}

fs::path path_parent(const fs::path& p) {
    return norm_path(p).parent_path();
}

std::optional<std::string> realpath_opt(const fs::path& p) {
    char* resolved = ::realpath(p.c_str(), nullptr);
    if (!resolved) return std::nullopt;
    std::string out(resolved);
    std::free(resolved);
    return out;
}

bool is_reg_file(const fs::path& p) {
    struct stat st{};
    return ::stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

bool is_dir_follow(const fs::path& p) {
    struct stat st{};
    return ::stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool path_exists_follow(const fs::path& p) {
    struct stat st{};
    return ::stat(p.c_str(), &st) == 0;
}

bool same_file_inode(const fs::path& a, const fs::path& b) {
    struct stat sa{}, sb{};
    if (::stat(a.c_str(), &sa) != 0 || ::stat(b.c_str(), &sb) != 0) return false;
    return sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
}

int64_t stat_mtime_ns(const struct stat& st) {
    return static_cast<int64_t>(st.st_mtim.tv_sec) * 1000000000LL +
           static_cast<int64_t>(st.st_mtim.tv_nsec);
}

// Match CPython int(os.stat(p).st_mtime) IEEE-754 double conversion exactly.
long long python_int_mtime(const struct stat& st) {
    double secs = static_cast<double>(st.st_mtim.tv_sec) +
                  1e-9 * static_cast<double>(st.st_mtim.tv_nsec);
    return static_cast<long long>(secs);
}

std::optional<std::string> read_file_opt(const fs::path& p, size_t max_bytes = 0) {
    int fd = ::open(p.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return std::nullopt;
    std::string out;
    char buf[8192];
    while (true) {
        size_t want = sizeof(buf);
        if (max_bytes > 0 && out.size() + want > max_bytes) {
            want = max_bytes - out.size();
            if (want == 0) break;
        }
        ssize_t n = ::read(fd, buf, want);
        if (n < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            return std::nullopt;
        }
        if (n == 0) break;
        out.append(buf, static_cast<size_t>(n));
    }
    ::close(fd);
    return out;
}

void ensure_dirs(const fs::path& p) {
    if (p.empty()) return;
    std::error_code ec;
    fs::create_directories(p, ec);
}

void write_file_text(const fs::path& p, std::string_view content) {
    ensure_dirs(path_parent(p));
    int fd = ::open(p.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) {
        throw SelectorError("cannot open " + p.string() + ": " + std::strerror(errno));
    }
    size_t off = 0;
    while (off < content.size()) {
        ssize_t n = ::write(fd, content.data() + off, content.size() - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            int e = errno;
            ::close(fd);
            throw SelectorError("cannot write " + p.string() + ": " + std::strerror(e));
        }
        off += static_cast<size_t>(n);
    }
    ::close(fd);
}

void touch_file(const fs::path& p) {
    ensure_dirs(path_parent(p));
    int fd = ::open(p.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
    if (fd >= 0) ::close(fd);
}

void unlink_quiet(const fs::path& p) {
    ::unlink(p.c_str());
}

void atomic_write_text(const fs::path& dest, std::string_view content) {
    static std::atomic<uint64_t> seq{0};
    uint64_t n = ++seq;
    fs::path parent = path_parent(dest);
    ensure_dirs(parent);
    fs::path tmp = parent / ("." + path_name(dest) + "." + std::to_string(::getpid()) + "." + std::to_string(n) + ".tmp");
    int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) {
        throw SelectorError("cannot create temp file " + tmp.string() + ": " + std::strerror(errno));
    }
    size_t off = 0;
    while (off < content.size()) {
        ssize_t w = ::write(fd, content.data() + off, content.size() - off);
        if (w < 0) {
            if (errno == EINTR) continue;
            int e = errno;
            ::close(fd);
            ::unlink(tmp.c_str());
            throw SelectorError("cannot write temp file " + tmp.string() + ": " + std::strerror(e));
        }
        off += static_cast<size_t>(w);
    }
    ::close(fd);
    ::chmod(tmp.c_str(), 0644);
    if (::rename(tmp.c_str(), dest.c_str()) != 0) {
        int e = errno;
        ::unlink(tmp.c_str());
        throw SelectorError("cannot replace " + dest.string() + ": " + std::strerror(e));
    }
}

// -----------------------------------------------------------------------------
// RFC 1321 MD5 & RFC 3174 SHA1 (Pure C++17, zero OpenSSL dependency)
// -----------------------------------------------------------------------------

std::string bytes_to_hex(const uint8_t* data, size_t len) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.resize(len * 2);
    for (size_t i = 0; i < len; ++i) {
        out[2 * i] = kHex[(data[i] >> 4) & 0xF];
        out[2 * i + 1] = kHex[data[i] & 0xF];
    }
    return out;
}

std::string md5_hex(std::string_view input) {
    static constexpr uint32_t kS[64] = {
        7,12,17,22, 7,12,17,22, 7,12,17,22, 7,12,17,22,
        5, 9,14,20, 5, 9,14,20, 5, 9,14,20, 5, 9,14,20,
        4,11,16,23, 4,11,16,23, 4,11,16,23, 4,11,16,23,
        6,10,15,21, 6,10,15,21, 6,10,15,21, 6,10,15,21
    };
    static constexpr uint32_t kK[64] = {
        0xd76aa478u,0xe8c7b756u,0x242070dbu,0xc1bdceeeu,
        0xf57c0fafu,0x4787c62au,0xa8304613u,0xfd469501u,
        0x698098d8u,0x8b44f7afu,0xffff5bb1u,0x895cd7beu,
        0x6b901122u,0xfd987193u,0xa679438eu,0x49b40821u,
        0xf61e2562u,0xc040b340u,0x265e5a51u,0xe9b6c7aau,
        0xd62f105du,0x02441453u,0xd8a1e681u,0xe7d3fbc8u,
        0x21e1cde6u,0xc33707d6u,0xf4d50d87u,0x455a14edu,
        0xa9e3e905u,0xfcefa3f8u,0x676f02d9u,0x8d2a4c8au,
        0xfffa3942u,0x8771f681u,0x6d9d6122u,0xfde5380cu,
        0xa4beea44u,0x4bdecfa9u,0xf6bb4b60u,0xbebfbc70u,
        0x289b7ec6u,0xeaa127fau,0xd4ef3085u,0x04881d05u,
        0xd9d4d039u,0xe6db99e5u,0x1fa27cf8u,0xc4ac5665u,
        0xf4292244u,0x432aff97u,0xab9423a7u,0xfc93a039u,
        0x655b59c3u,0x8f0ccc92u,0xffeff47du,0x85845dd1u,
        0x6fa87e4fu,0xfe2ce6e0u,0xa3014314u,0x4e0811a1u,
        0xf7537e82u,0xbd3af235u,0x2ad7d2bbu,0xeb86d391u
    };

    uint32_t a0 = 0x67452301u;
    uint32_t b0 = 0xefcdab89u;
    uint32_t c0 = 0x98badcfeu;
    uint32_t d0 = 0x10325476u;

    uint64_t bit_len = static_cast<uint64_t>(input.size()) * 8u;
    size_t padded_len = ((input.size() + 8u) / 64u + 1u) * 64u;
    std::vector<uint8_t> msg(padded_len, 0);
    if (!input.empty()) {
        std::memcpy(msg.data(), input.data(), input.size());
    }
    msg[input.size()] = 0x80u;
    for (int i = 0; i < 8; ++i) {
        msg[padded_len - 8 + i] = static_cast<uint8_t>((bit_len >> (8 * i)) & 0xFFu);
    }

    auto rotl = [](uint32_t x, uint32_t c) {
        return (x << c) | (x >> (32u - c));
    };

    for (size_t offset = 0; offset < padded_len; offset += 64) {
        uint32_t M[16];
        for (int i = 0; i < 16; ++i) {
            const uint8_t* p = msg.data() + offset + i * 4;
            M[i] = static_cast<uint32_t>(p[0]) |
                   (static_cast<uint32_t>(p[1]) << 8) |
                   (static_cast<uint32_t>(p[2]) << 16) |
                   (static_cast<uint32_t>(p[3]) << 24);
        }
        uint32_t A = a0, B = b0, C = c0, D = d0;
        for (uint32_t i = 0; i < 64; ++i) {
            uint32_t F = 0, g = 0;
            if (i < 16) {
                F = (B & C) | ((~B) & D);
                g = i;
            } else if (i < 32) {
                F = (D & B) | ((~D) & C);
                g = (5u * i + 1u) % 16u;
            } else if (i < 48) {
                F = B ^ C ^ D;
                g = (3u * i + 5u) % 16u;
            } else {
                F = C ^ (B | (~D));
                g = (7u * i) % 16u;
            }
            F = F + A + kK[i] + M[g];
            A = D;
            D = C;
            C = B;
            B = B + rotl(F, kS[i]);
        }
        a0 += A;
        b0 += B;
        c0 += C;
        d0 += D;
    }

    uint8_t digest[16];
    uint32_t words[4] = {a0, b0, c0, d0};
    for (int i = 0; i < 4; ++i) {
        digest[i * 4 + 0] = static_cast<uint8_t>(words[i] & 0xFFu);
        digest[i * 4 + 1] = static_cast<uint8_t>((words[i] >> 8) & 0xFFu);
        digest[i * 4 + 2] = static_cast<uint8_t>((words[i] >> 16) & 0xFFu);
        digest[i * 4 + 3] = static_cast<uint8_t>((words[i] >> 24) & 0xFFu);
    }
    return bytes_to_hex(digest, 16);
}

std::string sha1_hex(std::string_view input) {
    uint32_t h0 = 0x67452301u;
    uint32_t h1 = 0xEFCDAB89u;
    uint32_t h2 = 0x98BADCFEu;
    uint32_t h3 = 0x10325476u;
    uint32_t h4 = 0xC3D2E1F0u;

    uint64_t bit_len = static_cast<uint64_t>(input.size()) * 8u;
    size_t padded_len = ((input.size() + 8u) / 64u + 1u) * 64u;
    std::vector<uint8_t> msg(padded_len, 0);
    if (!input.empty()) {
        std::memcpy(msg.data(), input.data(), input.size());
    }
    msg[input.size()] = 0x80u;
    for (int i = 0; i < 8; ++i) {
        msg[padded_len - 1 - i] = static_cast<uint8_t>((bit_len >> (8 * i)) & 0xFFu);
    }

    auto rotl = [](uint32_t x, uint32_t n) {
        return (x << n) | (x >> (32u - n));
    };

    for (size_t offset = 0; offset < padded_len; offset += 64) {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i) {
            const uint8_t* p = msg.data() + offset + i * 4;
            w[i] = (static_cast<uint32_t>(p[0]) << 24) |
                   (static_cast<uint32_t>(p[1]) << 16) |
                   (static_cast<uint32_t>(p[2]) << 8) |
                   static_cast<uint32_t>(p[3]);
        }
        for (int i = 16; i < 80; ++i) {
            w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        }
        uint32_t a = h0, b = h1, c = h2, d = h3, e = h4;
        for (int i = 0; i < 80; ++i) {
            uint32_t f = 0, k = 0;
            if (i < 20) {
                f = (b & c) | ((~b) & d);
                k = 0x5A827999u;
            } else if (i < 40) {
                f = b ^ c ^ d;
                k = 0x6ED9EBA1u;
            } else if (i < 60) {
                f = (b & c) | (b & d) | (c & d);
                k = 0x8F1BBCDCu;
            } else {
                f = b ^ c ^ d;
                k = 0xCA62C1D6u;
            }
            uint32_t temp = rotl(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = rotl(b, 30);
            b = a;
            a = temp;
        }
        h0 += a;
        h1 += b;
        h2 += c;
        h3 += d;
        h4 += e;
    }

    uint8_t digest[20];
    uint32_t words[5] = {h0, h1, h2, h3, h4};
    for (int i = 0; i < 5; ++i) {
        digest[i * 4 + 0] = static_cast<uint8_t>((words[i] >> 24) & 0xFFu);
        digest[i * 4 + 1] = static_cast<uint8_t>((words[i] >> 16) & 0xFFu);
        digest[i * 4 + 2] = static_cast<uint8_t>((words[i] >> 8) & 0xFFu);
        digest[i * 4 + 3] = static_cast<uint8_t>(words[i] & 0xFFu);
    }
    return bytes_to_hex(digest, 20);
}

// -----------------------------------------------------------------------------
// Minimal RFC 8259 JSON parser & serializer (preserves key order)
// -----------------------------------------------------------------------------

struct JsonValue {
    enum class Kind { Null, Bool, Int, Double, String, Array, Object };
    Kind kind = Kind::Null;
    bool b_val = false;
    int64_t i_val = 0;
    double d_val = 0.0;
    std::string s_val;
    std::vector<JsonValue> arr_val;
    std::vector<std::pair<std::string, JsonValue>> obj_val;

    static JsonValue make_null() { return JsonValue{}; }
    static JsonValue make_bool(bool b) { JsonValue v; v.kind = Kind::Bool; v.b_val = b; return v; }
    static JsonValue make_int(int64_t n) { JsonValue v; v.kind = Kind::Int; v.i_val = n; return v; }
    static JsonValue make_str(std::string s) { JsonValue v; v.kind = Kind::String; v.s_val = std::move(s); return v; }
    static JsonValue make_array() { JsonValue v; v.kind = Kind::Array; return v; }
    static JsonValue make_object() { JsonValue v; v.kind = Kind::Object; return v; }

    bool is_object() const { return kind == Kind::Object; }
    bool is_array() const { return kind == Kind::Array; }
    bool is_string() const { return kind == Kind::String; }
    bool is_null() const { return kind == Kind::Null; }

    const JsonValue* find(std::string_view key) const {
        if (kind != Kind::Object) return nullptr;
        for (const auto& kv : obj_val) {
            if (kv.first == key) return &kv.second;
        }
        return nullptr;
    }

    std::string get_str(std::string_view key, std::string_view def = "") const {
        const JsonValue* v = find(key);
        if (v && v->kind == Kind::String) return v->s_val;
        return std::string(def);
    }

    int64_t as_int_or(int64_t def = 0) const {
        if (kind == Kind::Int) return i_val;
        if (kind == Kind::Double) return static_cast<int64_t>(d_val);
        if (kind == Kind::Bool) return b_val ? 1 : 0;
        if (kind == Kind::String) {
            auto n = try_parse_int(s_val);
            return n ? static_cast<int64_t>(*n) : def;
        }
        return def;
    }

    void set_field(std::string key, JsonValue val) {
        for (auto& kv : obj_val) {
            if (kv.first == key) {
                kv.second = std::move(val);
                return;
            }
        }
        obj_val.emplace_back(std::move(key), std::move(val));
    }
};

class JsonParser {
public:
    explicit JsonParser(std::string_view src) : src_(src) {}

    JsonValue parse() {
        skip_ws();
        JsonValue val = parse_value();
        skip_ws();
        if (pos_ != src_.size()) throw std::runtime_error("trailing JSON data");
        return val;
    }

private:
    std::string_view src_;
    size_t pos_ = 0;

    void skip_ws() {
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') ++pos_;
            else break;
        }
    }

    char peek() const {
        if (pos_ >= src_.size()) throw std::runtime_error("unexpected end of JSON");
        return src_[pos_];
    }

    JsonValue parse_value() {
        char c = peek();
        if (c == '{') return parse_object();
        if (c == '[') return parse_array();
        if (c == '"') return JsonValue::make_str(parse_string());
        if (c == 't') { expect("true"); return JsonValue::make_bool(true); }
        if (c == 'f') { expect("false"); return JsonValue::make_bool(false); }
        if (c == 'n') { expect("null"); return JsonValue::make_null(); }
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number();
        throw std::runtime_error("invalid JSON token");
    }

    void expect(std::string_view lit) {
        if (src_.substr(pos_, lit.size()) != lit) {
            throw std::runtime_error("expected literal");
        }
        pos_ += lit.size();
    }

    uint16_t parse_hex4() {
        if (pos_ + 4 > src_.size()) throw std::runtime_error("short \\u escape");
        uint16_t v = 0;
        for (int i = 0; i < 4; ++i) {
            char c = src_[pos_++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<uint16_t>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<uint16_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<uint16_t>(c - 'A' + 10);
            else throw std::runtime_error("bad hex in \\u escape");
        }
        return v;
    }

    std::string parse_string() {
        if (peek() != '"') throw std::runtime_error("expected '\"'");
        ++pos_;
        std::string out;
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '"') return out;
            if (static_cast<unsigned char>(c) < 0x20) {
                throw std::runtime_error("raw control char in JSON string");
            }
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (pos_ >= src_.size()) throw std::runtime_error("unterminated escape");
            char esc = src_[pos_++];
            switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp = parse_hex4();
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        if (pos_ + 2 <= src_.size() && src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                            pos_ += 2;
                            uint32_t lo = parse_hex4();
                            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                                cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
                            }
                        }
                    }
                    append_utf8(out, cp);
                    break;
                }
                default:
                    throw std::runtime_error("invalid JSON escape");
            }
        }
        throw std::runtime_error("unterminated JSON string");
    }

    JsonValue parse_number() {
        size_t start = pos_;
        if (src_[pos_] == '-') ++pos_;
        if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') {
            throw std::runtime_error("invalid number");
        }
        if (src_[pos_] == '0') {
            ++pos_;
        } else {
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }
        bool is_float = false;
        if (pos_ < src_.size() && src_[pos_] == '.') {
            is_float = true;
            ++pos_;
            if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') {
                throw std::runtime_error("invalid fraction");
            }
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            is_float = true;
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') {
                throw std::runtime_error("invalid exponent");
            }
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }
        std::string token(src_.substr(start, pos_ - start));
        if (!is_float) {
            int64_t iv = 0;
            auto [p, ec] = std::from_chars(token.data(), token.data() + token.size(), iv);
            if (ec == std::errc() && p == token.data() + token.size()) {
                return JsonValue::make_int(iv);
            }
        }
        JsonValue v;
        v.kind = JsonValue::Kind::Double;
        v.d_val = std::stod(token);
        return v;
    }

    JsonValue parse_array() {
        ++pos_; // '['
        JsonValue arr = JsonValue::make_array();
        skip_ws();
        if (peek() == ']') {
            ++pos_;
            return arr;
        }
        while (true) {
            skip_ws();
            arr.arr_val.push_back(parse_value());
            skip_ws();
            char c = peek();
            if (c == ']') { ++pos_; break; }
            if (c != ',') throw std::runtime_error("expected ',' in array");
            ++pos_;
        }
        return arr;
    }

    JsonValue parse_object() {
        ++pos_; // '{'
        JsonValue obj = JsonValue::make_object();
        skip_ws();
        if (peek() == '}') {
            ++pos_;
            return obj;
        }
        while (true) {
            skip_ws();
            std::string key = parse_string();
            skip_ws();
            if (peek() != ':') throw std::runtime_error("expected ':' in object");
            ++pos_;
            skip_ws();
            obj.set_field(std::move(key), parse_value());
            skip_ws();
            char c = peek();
            if (c == '}') { ++pos_; break; }
            if (c != ',') throw std::runtime_error("expected ',' in object");
            ++pos_;
        }
        return obj;
    }
};

std::optional<JsonValue> json_parse_opt(std::string_view text) {
    try {
        return JsonParser(text).parse();
    } catch (...) {
        return std::nullopt;
    }
}

void json_escape_str(std::string& out, std::string_view s) {
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out.append("\\\""); break;
            case '\\': out.append("\\\\"); break;
            case '\b': out.append("\\b"); break;
            case '\f': out.append("\\f"); break;
            case '\n': out.append("\\n"); break;
            case '\r': out.append("\\r"); break;
            case '\t': out.append("\\t"); break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                    out.append(buf);
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
}

void json_dump_impl(std::string& out, const JsonValue& v, int indent, int depth) {
    auto pad = [&](int d) {
        if (indent > 0) out.append(static_cast<size_t>(indent * d), ' ');
    };
    switch (v.kind) {
        case JsonValue::Kind::Null:
            out.append("null");
            break;
        case JsonValue::Kind::Bool:
            out.append(v.b_val ? "true" : "false");
            break;
        case JsonValue::Kind::Int:
            out.append(std::to_string(v.i_val));
            break;
        case JsonValue::Kind::Double: {
            std::ostringstream oss;
            oss << v.d_val;
            out.append(oss.str());
            break;
        }
        case JsonValue::Kind::String:
            json_escape_str(out, v.s_val);
            break;
        case JsonValue::Kind::Array:
            if (v.arr_val.empty()) {
                out.append("[]");
                break;
            }
            out.push_back('[');
            if (indent > 0) out.push_back('\n');
            for (size_t i = 0; i < v.arr_val.size(); ++i) {
                if (indent > 0) pad(depth + 1);
                json_dump_impl(out, v.arr_val[i], indent, depth + 1);
                if (i + 1 < v.arr_val.size()) {
                    out.push_back(',');
                    if (indent == 0) out.push_back(' ');
                }
                if (indent > 0) out.push_back('\n');
            }
            if (indent > 0) pad(depth);
            out.push_back(']');
            break;
        case JsonValue::Kind::Object:
            if (v.obj_val.empty()) {
                out.append("{}");
                break;
            }
            out.push_back('{');
            if (indent > 0) out.push_back('\n');
            for (size_t i = 0; i < v.obj_val.size(); ++i) {
                if (indent > 0) pad(depth + 1);
                json_escape_str(out, v.obj_val[i].first);
                out.append(": ");
                json_dump_impl(out, v.obj_val[i].second, indent, depth + 1);
                if (i + 1 < v.obj_val.size()) {
                    out.push_back(',');
                    if (indent == 0) out.push_back(' ');
                }
                if (indent > 0) out.push_back('\n');
            }
            if (indent > 0) pad(depth);
            out.push_back('}');
            break;
    }
}

std::string json_dump(const JsonValue& v, int indent = 0) {
    std::string out;
    json_dump_impl(out, v, indent, 0);
    return out;
}

// -----------------------------------------------------------------------------
// POSIX Process Execution & Preview Daemon
// -----------------------------------------------------------------------------

std::string which_bin(std::string_view name) {
    if (name.empty()) return "";
    if (name.find('/') != std::string_view::npos) {
        std::string s(name);
        return (is_reg_file(s) && ::access(s.c_str(), X_OK) == 0) ? s : "";
    }
    const char* path_env = std::getenv("PATH");
    if (!path_env || !*path_env) return "";
    std::string_view psv(path_env);
    size_t i = 0;
    while (i <= psv.size()) {
        size_t col = psv.find(':', i);
        std::string_view dir = (col == std::string_view::npos) ? psv.substr(i) : psv.substr(i, col - i);
        if (!dir.empty()) {
            fs::path cand = fs::path(dir) / name;
            if (is_reg_file(cand) && ::access(cand.c_str(), X_OK) == 0) {
                return cand.string();
            }
        }
        if (col == std::string_view::npos) break;
        i = col + 1;
    }
    return "";
}

int wait_child_blocking(pid_t pid) {
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno == EINTR) continue;
        return -1;
    }
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return 1;
}

int spawn_and_wait(
    const std::vector<std::string>& args,
    bool check,
    bool quiet_stdout,
    bool quiet_stderr,
    const std::vector<std::pair<std::string, std::string>>& extra_env = {})
{
    if (args.empty()) throw SelectorError("empty command");
    pid_t pid = ::fork();
    if (pid < 0) {
        throw SelectorError(std::string("fork failed: ") + std::strerror(errno));
    }
    if (pid == 0) {
        if (quiet_stdout || quiet_stderr) {
            int devnull = ::open("/dev/null", O_WRONLY);
            if (devnull >= 0) {
                if (quiet_stdout) ::dup2(devnull, STDOUT_FILENO);
                if (quiet_stderr) ::dup2(devnull, STDERR_FILENO);
                if (devnull > STDERR_FILENO) ::close(devnull);
            }
        }
        for (const auto& kv : extra_env) {
            ::setenv(kv.first.c_str(), kv.second.c_str(), 1);
        }
        std::vector<char*> argv;
        argv.reserve(args.size() + 1);
        for (const auto& a : args) {
            argv.push_back(const_cast<char*>(a.c_str()));
        }
        argv.push_back(nullptr);
        ::execvp(argv[0], argv.data());
        ::_exit(127);
    }
    int rc = wait_child_blocking(pid);
    if (check && rc != 0) {
        throw SelectorError("command failed (" + std::to_string(rc) + "): " + args[0]);
    }
    return rc;
}

void run_cmd(
    const std::vector<std::string>& args,
    const std::vector<std::pair<std::string, std::string>>& extra_env = {})
{
    spawn_and_wait(args, true, false, false, extra_env);
}

std::string capture_cmd(const std::vector<std::string>& args) {
    if (args.empty()) return "";
    int pipefd[2];
    if (::pipe(pipefd) != 0) return "";
    pid_t pid = ::fork();
    if (pid < 0) {
        ::close(pipefd[0]);
        ::close(pipefd[1]);
        return "";
    }
    if (pid == 0) {
        ::close(pipefd[0]);
        ::dup2(pipefd[1], STDOUT_FILENO);
        ::close(pipefd[1]);
        std::vector<char*> argv;
        argv.reserve(args.size() + 1);
        for (const auto& a : args) {
            argv.push_back(const_cast<char*>(a.c_str()));
        }
        argv.push_back(nullptr);
        ::execvp(argv[0], argv.data());
        ::_exit(127);
    }
    ::close(pipefd[1]);
    std::string out;
    char buf[4096];
    while (true) {
        ssize_t n = ::read(pipefd[0], buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (n == 0) break;
        out.append(buf, static_cast<size_t>(n));
    }
    ::close(pipefd[0]);
    int rc = wait_child_blocking(pid);
    return (rc == 0) ? trim(out) : "";
}

int run_cmd_timeout(const std::vector<std::string>& args, int timeout_ms, bool& timed_out) {
    timed_out = false;
    if (args.empty()) return -1;
    pid_t pid = ::fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        ::setpgid(0, 0);
        int devnull = ::open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            ::dup2(devnull, STDIN_FILENO);
            ::dup2(devnull, STDOUT_FILENO);
            ::dup2(devnull, STDERR_FILENO);
            if (devnull > STDERR_FILENO) ::close(devnull);
        }
        std::vector<char*> argv;
        argv.reserve(args.size() + 1);
        for (const auto& a : args) {
            argv.push_back(const_cast<char*>(a.c_str()));
        }
        argv.push_back(nullptr);
        ::execvp(argv[0], argv.data());
        ::_exit(127);
    }
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    int status = 0;
    while (true) {
        pid_t w = ::waitpid(pid, &status, WNOHANG);
        if (w == pid) {
            if (WIFEXITED(status)) return WEXITSTATUS(status);
            if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
            return 1;
        }
        if (w < 0 && errno != EINTR) {
            return -1;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            timed_out = true;
            ::killpg(pid, SIGKILL);
            ::kill(pid, SIGKILL);
            wait_child_blocking(pid);
            return -1;
        }
        struct timespec ts{0, 10 * 1000 * 1000}; // 10 ms
        ::nanosleep(&ts, nullptr);
    }
}

[[noreturn]] void exec_replace(const std::vector<std::string>& args) {
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (const auto& a : args) {
        argv.push_back(const_cast<char*>(a.c_str()));
    }
    argv.push_back(nullptr);
    ::execvp(argv[0], argv.data());
    throw SelectorError("cannot exec " + args[0] + ": " + std::strerror(errno));
}

// Signal pipe for race-free --preview-daemon shutdown on SIGTERM / SIGINT.
int g_daemon_sig_pipe_w = -1;
volatile sig_atomic_t g_daemon_stop = 0;

void preview_daemon_sig_handler(int) {
    g_daemon_stop = 1;
    int saved = errno;
    if (g_daemon_sig_pipe_w >= 0) {
        char b = 1;
        if (::write(g_daemon_sig_pipe_w, &b, 1) < 0) {
            // Best-effort wakeup byte.
        }
    }
    errno = saved;
}

int run_preview_daemon(const fs::path& preview_bin) {
    int in_pipe[2];
    if (::pipe(in_pipe) != 0) {
        throw SelectorError(std::string("pipe failed: ") + std::strerror(errno));
    }
    int sig_pipe[2];
    if (::pipe(sig_pipe) != 0) {
        ::close(in_pipe[0]);
        ::close(in_pipe[1]);
        throw SelectorError(std::string("signal pipe failed: ") + std::strerror(errno));
    }
    ::fcntl(sig_pipe[0], F_SETFL, O_NONBLOCK);
    ::fcntl(sig_pipe[1], F_SETFL, O_NONBLOCK);
    ::fcntl(sig_pipe[0], F_SETFD, FD_CLOEXEC);
    ::fcntl(sig_pipe[1], F_SETFD, FD_CLOEXEC);

    g_daemon_sig_pipe_w = sig_pipe[1];
    g_daemon_stop = 0;

    struct sigaction sa_ign{};
    sa_ign.sa_handler = SIG_IGN;
    ::sigemptyset(&sa_ign.sa_mask);
    ::sigaction(SIGPIPE, &sa_ign, nullptr);

    struct sigaction sa{};
    sa.sa_handler = preview_daemon_sig_handler;
    ::sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    ::sigaction(SIGTERM, &sa, nullptr);
    ::sigaction(SIGINT, &sa, nullptr);
    ::sigaction(SIGHUP, &sa, nullptr);

    if (::access(preview_bin.c_str(), X_OK) != 0) {
        int e = errno;
        ::close(in_pipe[0]);
        ::close(in_pipe[1]);
        ::close(sig_pipe[0]);
        ::close(sig_pipe[1]);
        throw SelectorError(preview_bin.string() + ": " + std::strerror(e));
    }

    pid_t child = ::fork();
    if (child < 0) {
        int e = errno;
        ::close(in_pipe[0]);
        ::close(in_pipe[1]);
        ::close(sig_pipe[0]);
        ::close(sig_pipe[1]);
        throw SelectorError(std::string("fork failed: ") + std::strerror(e));
    }
    if (child == 0) {
        struct sigaction sa_dfl{};
        sa_dfl.sa_handler = SIG_DFL;
        ::sigemptyset(&sa_dfl.sa_mask);
        ::sigaction(SIGTERM, &sa_dfl, nullptr);
        ::sigaction(SIGINT, &sa_dfl, nullptr);
        ::sigaction(SIGHUP, &sa_dfl, nullptr);
        ::sigaction(SIGPIPE, &sa_dfl, nullptr);

        ::setsid();
        ::dup2(in_pipe[0], STDIN_FILENO);
        ::close_range(3, ~0U, 0);

        std::string bin_str = preview_bin.string();
        char arg1[] = "--preview-daemon";
        char arg2[] = "--ambient-preview";
        char* argv[] = {const_cast<char*>(bin_str.c_str()), arg1, arg2, nullptr};
        ::execvp(argv[0], argv);
        ::_exit(127);
    }

    ::close(in_pipe[0]);

    char buf[4096];
    while (!g_daemon_stop) {
        struct pollfd pfds[3]{};
        pfds[0].fd = STDIN_FILENO;
        pfds[0].events = POLLIN | POLLHUP;
        pfds[1].fd = sig_pipe[0];
        pfds[1].events = POLLIN;
        pfds[2].fd = in_pipe[1];
        pfds[2].events = POLLERR | POLLHUP;

        int pr = ::poll(pfds, 3, -1);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (g_daemon_stop || (pfds[1].revents & POLLIN)) {
            break;
        }
        if (pfds[2].revents & (POLLERR | POLLHUP)) {
            break;
        }
        if (pfds[0].revents & POLLNVAL) {
            break;
        }
        if (pfds[0].revents & (POLLIN | POLLHUP | POLLERR)) {
            ssize_t n = ::read(STDIN_FILENO, buf, sizeof(buf));
            if (n < 0) {
                if (errno == EINTR) continue;
                break;
            }
            if (n == 0) break; // EOF on stdin
            size_t off = 0;
            bool broken = false;
            while (off < static_cast<size_t>(n)) {
                ssize_t w = ::write(in_pipe[1], buf + off, static_cast<size_t>(n) - off);
                if (w < 0) {
                    if (errno == EINTR) continue;
                    broken = true; // BrokenPipeError
                    break;
                }
                off += static_cast<size_t>(w);
            }
            if (broken) break;
        }
    }

    ::close(in_pipe[1]);

    // Child has not been reaped yet, so its PID and process group cannot be reused.
    if (::killpg(child, SIGTERM) < 0 && errno == ESRCH) {
        ::kill(child, SIGTERM);
    }

    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    int status = 0;
    bool reaped = false;
    while (std::chrono::steady_clock::now() < deadline) {
        pid_t w = ::waitpid(child, &status, WNOHANG);
        if (w == child || (w < 0 && errno == ECHILD)) {
            reaped = true;
            break;
        }
        struct timespec ts{0, 10 * 1000 * 1000};
        ::nanosleep(&ts, nullptr);
    }
    if (!reaped) {
        if (::killpg(child, SIGKILL) < 0 && errno == ESRCH) {
            ::kill(child, SIGKILL);
        }
        wait_child_blocking(child);
    }

    g_daemon_sig_pipe_w = -1;
    ::close(sig_pipe[0]);
    ::close(sig_pipe[1]);
    return 0;
}

// -----------------------------------------------------------------------------
// Environment, Paths & Per-Call Scan Cache
// -----------------------------------------------------------------------------

std::string env_str(const char* name, std::string_view fallback = "") {
    const char* v = std::getenv(name);
    if (v && *v) return std::string(v);
    return std::string(fallback);
}

fs::path home_dir() {
    const char* h = std::getenv("HOME");
    if (h && *h) return norm_path(fs::path(h));
    struct passwd* pw = ::getpwuid(::getuid());
    if (pw && pw->pw_dir && *pw->pw_dir) return norm_path(fs::path(pw->pw_dir));
    return fs::path("/");
}

fs::path executable_path() {
    char buf[4096];
    ssize_t n = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n > 0) {
        buf[n] = '\0';
        return norm_path(fs::path(buf));
    }
    return fs::current_path() / "omarchy-ambient-select";
}

struct DirListing {
    std::unordered_set<std::string> files;
    std::unordered_set<std::string> dirs;
    std::unordered_set<std::string> exists;
};

struct SelectorEnv {
    fs::path home;
    fs::path exe_path;
    fs::path exe_dir;
    fs::path data;
    fs::path cache;
    fs::path catalog;
    std::string ambient;
    fs::path posters;
    std::vector<fs::path> source_dirs;
    fs::path parallax_dir;
    fs::path qml_dir;
    fs::path images_dir;
    fs::path videos_dir;
    fs::path web_dir;
    fs::path state_dir;
    fs::path omarchy_config;
    fs::path user_themes_dir;
    fs::path system_themes_dir;
    fs::path image_selector_cache;
    fs::path theme_selector_cache;
    fs::path video_posters_dir;
    fs::path theme_thumbs_dir;
    fs::path meminfo_path;
    fs::path target;
    fs::path resolution_undo;
    fs::path config;
    fs::path layer_cache;
    fs::path fps_counter;
    fs::path web_cache;
    fs::path web_posters;
    fs::path qml_posters;

    // Optional overrides for deterministic self-tests:
    std::optional<std::optional<fs::path>> gl_bin_override;
    std::optional<std::optional<fs::path>> qml_bin_override;
    std::optional<std::unordered_set<std::string>> dt_compat_override;

    // Per-operation memoization caches:
    std::unordered_map<std::string, DirListing> dir_cache;
    std::unordered_map<std::string, std::optional<std::pair<fs::path, bool>>> locate_cache;
    std::unordered_map<std::string, std::map<std::string, std::string>> base_settings_cache;
    std::unordered_map<std::string, std::map<std::string, std::string>> user_conf_cache;
    std::unordered_map<std::string, std::vector<std::string>> raw_conf_lines_cache;
    std::unordered_map<std::string, std::string> scene_name_cache;
    std::optional<std::optional<fs::path>> gl_bin_cached;
    std::optional<std::optional<fs::path>> qml_bin_cached;
    std::optional<bool> has_layer_learned_cached;
    std::optional<std::string> theme_name_cached;
    std::optional<JsonValue> catalog_cached;

    void clear_caches() {
        dir_cache.clear();
        locate_cache.clear();
        base_settings_cache.clear();
        user_conf_cache.clear();
        raw_conf_lines_cache.clear();
        scene_name_cache.clear();
        gl_bin_cached.reset();
        qml_bin_cached.reset();
        has_layer_learned_cached.reset();
        theme_name_cached.reset();
        catalog_cached.reset();
    }

    static SelectorEnv from_process_env() {
        ::setenv("OMARCHY_PATH", "/usr/share/omarchy", 0);
        SelectorEnv e;
        e.home = home_dir();
        e.exe_path = executable_path();
        e.exe_dir = path_parent(e.exe_path);

        fs::path xdg_data = env_str("XDG_DATA_HOME").empty()
            ? (e.home / ".local/share")
            : norm_path(fs::path(env_str("XDG_DATA_HOME")));
        fs::path xdg_cache = env_str("XDG_CACHE_HOME").empty()
            ? (e.home / ".cache")
            : norm_path(fs::path(env_str("XDG_CACHE_HOME")));
        fs::path xdg_config = env_str("XDG_CONFIG_HOME").empty()
            ? (e.home / ".config")
            : norm_path(fs::path(env_str("XDG_CONFIG_HOME")));

        e.data = xdg_data / "omarchy-ambient";
        e.cache = xdg_cache / "omarchy/ambient-selector";
        e.ambient = env_str("OMARCHY_AMBIENT_BIN", "omarchy-ambient");
        e.posters = env_str("OMARCHY_AMBIENT_POSTERS").empty()
            ? e.cache
            : norm_path(fs::path(env_str("OMARCHY_AMBIENT_POSTERS")));

        std::string sources_raw = env_str(
            "OMARCHY_AMBIENT_SOURCES",
            (e.data / "sources").string() + ":/usr/share/omarchy-ambient/sources");
        size_t i = 0;
        while (i <= sources_raw.size()) {
            size_t col = sources_raw.find(':', i);
            std::string seg = (col == std::string::npos)
                ? sources_raw.substr(i)
                : sources_raw.substr(i, col - i);
            if (!seg.empty()) e.source_dirs.push_back(norm_path(fs::path(seg)));
            if (col == std::string::npos) break;
            i = col + 1;
        }

        e.parallax_dir = env_str("OMARCHY_AMBIENT_PARALLAX_DIR").empty()
            ? (e.home / "Wallpapers/Parallax")
            : norm_path(fs::path(env_str("OMARCHY_AMBIENT_PARALLAX_DIR")));
        e.qml_dir = env_str("OMARCHY_AMBIENT_QML_DIR").empty()
            ? (e.home / "Wallpapers/QML")
            : norm_path(fs::path(env_str("OMARCHY_AMBIENT_QML_DIR")));
        e.images_dir = env_str("OMARCHY_AMBIENT_IMAGES_DIR").empty()
            ? (e.home / "Wallpapers/Images")
            : norm_path(fs::path(env_str("OMARCHY_AMBIENT_IMAGES_DIR")));
        e.videos_dir = env_str("OMARCHY_AMBIENT_VIDEOS_DIR").empty()
            ? (e.home / "Wallpapers/Videos")
            : norm_path(fs::path(env_str("OMARCHY_AMBIENT_VIDEOS_DIR")));
        e.web_dir = env_str("OMARCHY_AMBIENT_WEB_DIR").empty()
            ? (e.home / "Wallpapers/Web")
            : norm_path(fs::path(env_str("OMARCHY_AMBIENT_WEB_DIR")));

        e.state_dir = e.home / ".local/state/omarchy";
        e.omarchy_config = xdg_config / "omarchy";
        e.user_themes_dir = e.omarchy_config / "themes";
        e.system_themes_dir = norm_path(fs::path(env_str("OMARCHY_PATH", "/usr/share/omarchy"))) / "themes";
        e.image_selector_cache = xdg_cache / "omarchy/image-selector";
        e.theme_selector_cache = xdg_cache / "omarchy/theme-selector";
        e.video_posters_dir = e.cache / "video-posters";
        e.theme_thumbs_dir = e.cache / "themes";
        e.meminfo_path = "/proc/meminfo";
        e.target = e.cache / "target";
        e.resolution_undo = e.cache / "resolution-undo.json";
        e.config = xdg_config / "omarchy/ambient";
        e.layer_cache = xdg_cache / "omarchy-ttfx-layer";
        e.fps_counter = e.layer_cache / "show-fps";
        e.web_cache = xdg_cache / "omarchy-ambient/web";
        e.web_posters = e.web_cache / "posters";
        e.qml_posters = xdg_cache / "omarchy-ambient/qml/posters";

        // Resolve catalog.json across sibling, repo build/, and installed layouts.
        std::vector<fs::path> cat_candidates;
        if (!env_str("OMARCHY_AMBIENT_CATALOG").empty()) {
            cat_candidates.push_back(norm_path(fs::path(env_str("OMARCHY_AMBIENT_CATALOG"))));
        }
        cat_candidates.push_back(e.exe_dir / "catalog.json");
        cat_candidates.push_back(path_parent(e.exe_dir) / "contrib/background-selector/catalog.json");
        cat_candidates.push_back(path_parent(e.exe_dir) / "lib/omarchy-ambient/selector/catalog.json");
        cat_candidates.push_back(path_parent(e.exe_dir) / "share/omarchy-ambient/selector/catalog.json");
        cat_candidates.push_back(e.data / "selector/catalog.json");
        cat_candidates.push_back("/usr/lib/omarchy-ambient/selector/catalog.json");
        cat_candidates.push_back("/usr/local/lib/omarchy-ambient/selector/catalog.json");

        e.catalog = e.exe_dir / "catalog.json";
        for (const auto& c : cat_candidates) {
            if (is_reg_file(c)) {
                e.catalog = c;
                break;
            }
        }
        return e;
    }

    fs::path resolve_preview_daemon_bin() const {
        std::vector<fs::path> cands = {
            exe_dir / "ttfx-ambient-preview",
            path_parent(exe_dir) / "lib/omarchy-ambient/selector/ttfx-ambient-preview",
            path_parent(exe_dir) / "share/omarchy-ambient/selector/ttfx-ambient-preview",
            data / "selector/ttfx-ambient-preview",
            path_parent(exe_dir) / "contrib/background-selector/ttfx-ambient-preview"
        };
        for (const auto& c : cands) {
            if (::access(c.c_str(), X_OK) == 0) return c;
        }
        return exe_dir / "ttfx-ambient-preview";
    }
};

const DirListing& dir_listing(SelectorEnv& env, const fs::path& dir_path) {
    std::string key = norm_path(dir_path).string();
    auto it = env.dir_cache.find(key);
    if (it != env.dir_cache.end()) return it->second;

    DirListing res;
    DIR* dp = ::opendir(key.c_str());
    if (dp) {
        while (struct dirent* ent = ::readdir(dp)) {
            const char* nm = ent->d_name;
            if (nm[0] == '.' && (nm[1] == '\0' || (nm[1] == '.' && nm[2] == '\0'))) {
                continue;
            }
            std::string name(nm);
            std::string full = key + "/" + name;
            struct stat st{};
            if (::stat(full.c_str(), &st) == 0) {
                if (S_ISREG(st.st_mode)) {
                    res.files.insert(name);
                    res.exists.insert(name);
                } else if (S_ISDIR(st.st_mode)) {
                    res.dirs.insert(name);
                    res.exists.insert(name);
                } else {
                    res.exists.insert(name);
                }
            }
        }
        ::closedir(dp);
    }
    auto [ins, _] = env.dir_cache.emplace(std::move(key), std::move(res));
    return ins->second;
}

std::optional<fs::path> find_gl_bin(SelectorEnv& env) {
    if (env.gl_bin_override.has_value()) return *env.gl_bin_override;
    if (env.gl_bin_cached.has_value()) return *env.gl_bin_cached;

    const char* env_gl = std::getenv("OMARCHY_AMBIENT_GL_BIN");
    if (env_gl != nullptr) {
        std::optional<fs::path> out;
        if (*env_gl && ::access(env_gl, X_OK) == 0) {
            out = norm_path(fs::path(env_gl));
        }
        env.gl_bin_cached = out;
        return out;
    }

    std::vector<fs::path> candidates;
    std::string lib_env = env_str("OMARCHY_AMBIENT_LIB");
    if (!lib_env.empty()) {
        candidates.push_back(norm_path(fs::path(lib_env)) / "gl/omarchy-ambient-gl");
    }
    fs::path p1 = path_parent(env.exe_dir);
    fs::path p2 = path_parent(p1);
    fs::path p3 = path_parent(p2);
    candidates.push_back(env.exe_dir / "omarchy-ambient-gl");
    candidates.push_back(p1 / "build/omarchy-ambient-gl");
    candidates.push_back(p1 / "lib/omarchy-ambient/gl/omarchy-ambient-gl");
    candidates.push_back(p1 / "gl/omarchy-ambient-gl");
    candidates.push_back(p2 / "build/omarchy-ambient-gl");
    candidates.push_back(p2 / "lib/omarchy-ambient/gl/omarchy-ambient-gl");
    candidates.push_back(p3 / "lib/omarchy-ambient/gl/omarchy-ambient-gl");
    candidates.push_back(env.home / ".local/lib/omarchy-ambient/gl/omarchy-ambient-gl");
    candidates.push_back("/usr/lib/omarchy-ambient/gl/omarchy-ambient-gl");
    candidates.push_back("/usr/local/lib/omarchy-ambient/gl/omarchy-ambient-gl");

    for (const auto& c : candidates) {
        if (is_reg_file(c) && ::access(c.c_str(), X_OK) == 0) {
            env.gl_bin_cached = c;
            return c;
        }
    }
    env.gl_bin_cached = std::nullopt;
    return std::nullopt;
}

bool have_gl_bin(SelectorEnv& env) {
    return find_gl_bin(env).has_value();
}

std::optional<fs::path> find_qml_bin(SelectorEnv& env) {
    if (env.qml_bin_override.has_value()) return *env.qml_bin_override;
    if (env.qml_bin_cached.has_value()) return *env.qml_bin_cached;

    const char* env_qml = std::getenv("OMARCHY_AMBIENT_QML_BIN");
    if (env_qml != nullptr) {
        std::optional<fs::path> out;
        if (*env_qml && ::access(env_qml, X_OK) == 0) {
            out = norm_path(fs::path(env_qml));
        }
        env.qml_bin_cached = out;
        return out;
    }

    std::vector<fs::path> candidates;
    std::string lib_env = env_str("OMARCHY_AMBIENT_LIB");
    if (!lib_env.empty()) {
        candidates.push_back(norm_path(fs::path(lib_env)) / "omarchy-ambient-qml");
    }
    fs::path p1 = path_parent(env.exe_dir);
    fs::path p2 = path_parent(p1);
    fs::path p3 = path_parent(p2);
    candidates.push_back(env.exe_dir / "omarchy-ambient-qml");
    candidates.push_back(p1 / "omarchy-ambient-qml");
    candidates.push_back(p1 / "build/omarchy-ambient-qml");
    candidates.push_back(p1 / "lib/omarchy-ambient/omarchy-ambient-qml");
    candidates.push_back(p2 / "build/omarchy-ambient-qml");
    candidates.push_back(p2 / "lib/omarchy-ambient/omarchy-ambient-qml");
    candidates.push_back(p3 / "lib/omarchy-ambient/omarchy-ambient-qml");
    candidates.push_back(env.home / ".local/lib/omarchy-ambient/omarchy-ambient-qml");
    candidates.push_back("/usr/lib/omarchy-ambient/omarchy-ambient-qml");
    candidates.push_back("/usr/local/lib/omarchy-ambient/omarchy-ambient-qml");

    for (const auto& c : candidates) {
        if (is_reg_file(c) && ::access(c.c_str(), X_OK) == 0) {
            env.qml_bin_cached = c;
            return c;
        }
    }
    env.qml_bin_cached = std::nullopt;
    return std::nullopt;
}

const JsonValue& load_catalog_json(SelectorEnv& env) {
    if (env.catalog_cached.has_value()) return *env.catalog_cached;
    auto text = read_file_opt(env.catalog);
    if (!text) {
        throw SelectorError("cannot read catalog: " + env.catalog.string());
    }
    auto parsed = json_parse_opt(*text);
    if (!parsed || !parsed->is_array()) {
        throw SelectorError("invalid catalog JSON: " + env.catalog.string());
    }
    env.catalog_cached = std::move(*parsed);
    return *env.catalog_cached;
}

// -----------------------------------------------------------------------------
// Scene & Source Engine
// -----------------------------------------------------------------------------

bool is_valid_source_id(std::string_view s) {
    if (s.empty()) return false;
    if (!is_ascii_alnum(static_cast<unsigned char>(s[0]))) return false;
    for (size_t i = 1; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (!is_ascii_alnum(c) && c != '.' && c != '_' && c != '-') return false;
    }
    return true;
}

// Exact zero-backtracking equivalent of SVG_WEB_RE:
// <script|<animate|<set[\s/>]|@keyframes|animation(?:-name)?\s*:|<foreignObject|<\?xml-stylesheet|\son(?:load|click|begin|end|repeat|mouse[a-z]+)=
bool svg_text_is_web(std::string_view text) {
    std::string low = to_lower(text);
    std::string_view sv(low);

    if (sv.find("<script") != std::string_view::npos) return true;
    if (sv.find("<animate") != std::string_view::npos) return true;
    if (sv.find("@keyframes") != std::string_view::npos) return true;
    if (sv.find("<foreignobject") != std::string_view::npos) return true;
    if (sv.find("<?xml-stylesheet") != std::string_view::npos) return true;

    for (size_t pos = sv.find("<set"); pos != std::string_view::npos; pos = sv.find("<set", pos + 4)) {
        if (pos + 4 < sv.size()) {
            char next = sv[pos + 4];
            if (is_ascii_space(static_cast<unsigned char>(next)) || next == '/' || next == '>') {
                return true;
            }
        }
    }

    for (size_t pos = sv.find("animation"); pos != std::string_view::npos; pos = sv.find("animation", pos + 9)) {
        size_t p = pos + 9;
        if (starts_with(sv.substr(p), "-name")) {
            size_t p2 = p + 5;
            while (p2 < sv.size() && is_ascii_space(static_cast<unsigned char>(sv[p2]))) ++p2;
            if (p2 < sv.size() && sv[p2] == ':') return true;
        }
        while (p < sv.size() && is_ascii_space(static_cast<unsigned char>(sv[p]))) ++p;
        if (p < sv.size() && sv[p] == ':') return true;
    }

    for (size_t pos = sv.find("on", 1); pos != std::string_view::npos; pos = sv.find("on", pos + 2)) {
        if (!is_ascii_space(static_cast<unsigned char>(sv[pos - 1]))) continue;
        std::string_view rest = sv.substr(pos + 2);
        if (starts_with(rest, "load=") ||
            starts_with(rest, "click=") ||
            starts_with(rest, "begin=") ||
            starts_with(rest, "end=") ||
            starts_with(rest, "repeat=")) {
            return true;
        }
        if (starts_with(rest, "mouse")) {
            size_t k = 5;
            while (k < rest.size() && rest[k] >= 'a' && rest[k] <= 'z') ++k;
            if (k > 5 && k < rest.size() && rest[k] == '=') return true;
        }
    }
    return false;
}

bool svg_is_web(const fs::path& svg_path) {
    auto text = read_file_opt(svg_path);
    if (!text) return false;
    return svg_text_is_web(*text);
}

std::map<std::string, std::string> conf_lines(const fs::path& p) {
    std::map<std::string, std::string> values;
    auto text = read_file_opt(p);
    if (!text) return values;
    for (const auto& raw_line : split_lines(*text)) {
        std::string_view line = trim_sv(raw_line);
        if (line.empty() || line[0] == '#') continue;
        size_t eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        std::string key = trim(line.substr(0, eq));
        std::string val = trim(line.substr(eq + 1));
        values[std::move(key)] = std::move(val);
    }
    return values;
}

const std::map<std::string, std::string>& user_conf_lines(SelectorEnv& env, const std::string& source) {
    auto it = env.user_conf_cache.find(source);
    if (it != env.user_conf_cache.end()) return it->second;
    const auto& cfiles = dir_listing(env, env.config).files;
    std::string fname = source + ".conf";
    std::map<std::string, std::string> res = cfiles.count(fname)
        ? conf_lines(env.config / fname)
        : std::map<std::string, std::string>{};
    auto [ins, _] = env.user_conf_cache.emplace(source, std::move(res));
    return ins->second;
}

std::vector<fs::path> source_roots(const SelectorEnv& env) {
    std::vector<fs::path> roots;
    roots.reserve(4 + env.source_dirs.size());
    roots.push_back(env.config / "sources");
    roots.push_back(env.parallax_dir);
    roots.push_back(env.qml_dir);
    roots.push_back(env.web_dir);
    for (const auto& d : env.source_dirs) roots.push_back(d);
    return roots;
}

std::string dir_shader(const std::unordered_set<std::string>& sfiles) {
    if (sfiles.count("shader.frag")) return "shader.frag";
    if (sfiles.count("shader.glsl")) return "shader.glsl";
    for (const auto& n : sfiles) {
        if (!starts_with(n, ".") && (ends_with(n, ".html") || ends_with(n, ".svg") || ends_with(n, ".qml"))) {
            return "";
        }
    }
    std::vector<std::string> found;
    for (const auto& n : sfiles) {
        if (!starts_with(n, ".") && (ends_with(n, ".frag") || ends_with(n, ".glsl"))) {
            found.push_back(n);
        }
    }
    return (found.size() == 1) ? found[0] : "";
}

bool has_scene_files(const std::unordered_set<std::string>& sfiles) {
    return sfiles.count("index.html") > 0 ||
           sfiles.count("scene.svg") > 0 ||
           sfiles.count("scene.qml") > 0 ||
           sfiles.count("main.qml") > 0 ||
           !dir_shader(sfiles).empty();
}

bool has_loose_files(const std::string& source, const std::unordered_set<std::string>& rfiles) {
    for (const auto& ext : LOOSE_EXTS) {
        if (rfiles.count(source + ext) > 0) return true;
    }
    return false;
}

bool plain_scene(SelectorEnv& env, const fs::path& directory) {
    const auto& dl = dir_listing(env, directory);
    return dl.files.count("source.conf") == 0 &&
           dl.exists.count("run") == 0 &&
           has_scene_files(dl.files);
}

bool loose_scene(SelectorEnv& env, const std::string& source, const fs::path& root) {
    const auto& dl = dir_listing(env, root);
    return path_name(root) != source &&
           dl.exists.count(source) == 0 &&
           has_loose_files(source, dl.files);
}

std::optional<std::pair<fs::path, bool>> locate(SelectorEnv& env, const std::string& source) {
    auto it = env.locate_cache.find(source);
    if (it != env.locate_cache.end()) return it->second;
    if (!is_valid_source_id(source)) {
        env.locate_cache.emplace(source, std::nullopt);
        return std::nullopt;
    }
    std::optional<std::pair<fs::path, bool>> found;
    for (const auto& root : source_roots(env)) {
        const auto& rl = dir_listing(env, root);
        if (rl.dirs.count(source)) {
            fs::path sub = root / source;
            const auto& sl = dir_listing(env, sub);
            if (sl.files.count("source.conf") ||
                (sl.exists.count("run") == 0 && has_scene_files(sl.files))) {
                found = std::make_pair(norm_path(sub), false);
                break;
            }
        }
        if (path_name(root) != source &&
            rl.exists.count(source) == 0 &&
            has_loose_files(source, rl.files)) {
            found = std::make_pair(norm_path(root), true);
            break;
        }
    }
    env.locate_cache.emplace(source, found);
    return found;
}

std::string page_title(const fs::path& p) {
    auto text_opt = read_file_opt(p, 131072);
    if (!text_opt) return "";
    std::string_view text(*text_opt);
    std::string low = to_lower(text);
    std::string_view lsv(low);

    size_t search_from = 0;
    while (search_from < lsv.size()) {
        size_t open_pos = lsv.find("<title>", search_from);
        if (open_pos == std::string_view::npos) return "";
        size_t after = open_pos + 7;
        // r'<title>\s*([^<]*?)\s*</title>': inner text cannot contain '<'.
        size_t next_lt = lsv.find('<', after);
        if (next_lt == std::string_view::npos) return "";
        if (starts_with(lsv.substr(next_lt), "</title>")) {
            std::string_view raw = trim_sv(text.substr(after, next_lt - after));
            return html_unescape(raw);
        }
        search_from = next_lt;
    }
    return "";
}

std::map<std::string, std::string> scene_settings(SelectorEnv& env, const std::string& source, bool user = true) {
    const std::map<std::string, std::string>* base_ptr = nullptr;
    auto it = env.base_settings_cache.find(source);
    if (it != env.base_settings_cache.end()) {
        base_ptr = &it->second;
    } else {
        auto where = locate(env, source);
        if (!where) return {};
        const auto& [directory, loose] = *where;
        const auto& dl = dir_listing(env, directory);
        std::map<std::string, std::string> base;
        std::string page;
        bool plain = false;
        if (loose) {
            if (dl.files.count(source + ".html")) page = source + ".html";
            else if (dl.files.count(source + ".svg")) page = source + ".svg";
            else if (dl.files.count(source + ".qml")) page = source + ".qml";
            plain = true;
        } else if (dl.files.count("source.conf") == 0 &&
                   dl.exists.count("run") == 0 &&
                   has_scene_files(dl.files)) {
            if (dl.files.count("index.html")) page = "index.html";
            else if (dl.files.count("scene.svg")) page = "scene.svg";
            else if (dl.files.count("scene.qml")) page = "scene.qml";
            else if (dl.files.count("main.qml")) page = "main.qml";
            plain = true;
        }
        if (plain) {
            std::string title = (!page.empty() && !ends_with_ci(page, ".qml"))
                ? page_title(directory / page)
                : "";
            base["name"] = title.empty() ? source : title;
            base["fps"] = "30";
            base["placements"] = "background screensaver";
            if (!page.empty()) base["page"] = page;
        }
        if (!loose && dl.files.count("source.conf")) {
            for (auto& kv : conf_lines(directory / "source.conf")) {
                base[kv.first] = std::move(kv.second);
            }
        }
        auto [ins, _] = env.base_settings_cache.emplace(source, std::move(base));
        base_ptr = &ins->second;
    }

    std::map<std::string, std::string> values = *base_ptr;
    if (user) {
        for (const auto& kv : user_conf_lines(env, source)) {
            values[kv.first] = kv.second;
        }
    }
    return values;
}

std::string map_get(const std::map<std::string, std::string>& m, const std::string& k, std::string_view def = "") {
    auto it = m.find(k);
    return (it != m.end()) ? it->second : std::string(def);
}

std::string resolved_scene_page(
    SelectorEnv& env,
    const std::string& source,
    const fs::path& directory,
    bool loose,
    const std::map<std::string, std::string>* conf_opt = nullptr)
{
    const auto& dfiles = dir_listing(env, directory).files;
    if (loose) {
        if (dfiles.count(source + ".html")) return source + ".html";
        if (dfiles.count(source + ".svg")) return source + ".svg";
        if (dfiles.count(source + ".qml")) return source + ".qml";
        return source + ".html";
    }
    std::map<std::string, std::string> local_conf;
    if (!conf_opt) {
        local_conf = scene_settings(env, source);
        conf_opt = &local_conf;
    }
    std::string page = map_get(*conf_opt, "page");
    if (!page.empty()) return page;
    if (dfiles.count("index.html")) return "index.html";
    if (dfiles.count("scene.svg")) return "scene.svg";
    if (dfiles.count("scene.qml")) return "scene.qml";
    if (dfiles.count("main.qml")) return "main.qml";
    return "index.html";
}

bool has_page(SelectorEnv& env, const std::string& source) {
    auto where = locate(env, source);
    if (!where) return false;
    const auto& [directory, loose] = *where;
    const auto& dl = dir_listing(env, directory);
    if (loose) {
        return dl.files.count(source + ".html") > 0 ||
               dl.files.count(source + ".svg") > 0 ||
               dl.files.count(source + ".qml") > 0;
    }
    if (dl.exists.count("run") > 0) return false;
    auto conf = scene_settings(env, source);
    if (!map_get(conf, "url").empty()) return true;
    std::string page = map_get(conf, "page");
    if (!page.empty()) {
        return (page.find('/') == std::string::npos)
            ? (dl.files.count(page) > 0)
            : is_reg_file(directory / page);
    }
    return dl.files.count("index.html") > 0 ||
           dl.files.count("scene.svg") > 0 ||
           dl.files.count("scene.qml") > 0 ||
           dl.files.count("main.qml") > 0;
}

std::optional<fs::path> scene_qml(SelectorEnv& env, const std::string& source) {
    auto where = locate(env, source);
    if (!where) return std::nullopt;
    const auto& [directory, loose] = *where;
    const auto& dl = dir_listing(env, directory);
    if (loose) {
        if (dl.files.count(source + ".qml")) return directory / (source + ".qml");
        return std::nullopt;
    }
    if (dl.exists.count("run") > 0) return std::nullopt;
    auto conf = scene_settings(env, source);
    if (!map_get(conf, "url").empty()) return std::nullopt;
    std::string page = resolved_scene_page(env, source, directory, false, &conf);
    if (!ends_with_ci(page, ".qml")) return std::nullopt;
    fs::path qml_file = directory / page;
    bool exists = (page.find('/') == std::string::npos)
        ? (dl.files.count(page) > 0)
        : is_reg_file(qml_file);
    if (!exists) return std::nullopt;
    return qml_file;
}

bool is_qml_scene(SelectorEnv& env, const std::string& source) {
    return scene_qml(env, source).has_value();
}

bool is_hidden_in_selector(const std::map<std::string, std::string>& conf) {
    std::string hidden = to_lower(map_get(conf, "hidden"));
    if (hidden == "1" || hidden == "true" || hidden == "yes" || hidden == "on") {
        return true;
    }
    auto it = conf.find("selector");
    if (it != conf.end()) {
        std::string sel = to_lower(it->second);
        if (sel == "0" || sel == "false" || sel == "no" || sel == "off") {
            return true;
        }
    }
    return false;
}

bool is_custom_run_source(SelectorEnv& env, const std::string& source) {
    if (contains_str(INTERNAL_META_SOURCES, source)) return false;
    auto where = locate(env, source);
    if (!where || where->second) return false;
    const fs::path& directory = where->first;
    const auto& dl = dir_listing(env, directory);
    if (dl.files.count("source.conf") == 0) return false;
    if (dl.exists.count("run") == 0) return false;
    fs::path run_path = directory / "run";
    return !is_dir_follow(run_path) && ::access(run_path.c_str(), X_OK) == 0;
}

std::optional<fs::path> scene_shader(SelectorEnv& env, const std::string& source) {
    auto where = locate(env, source);
    if (!where) return std::nullopt;
    const auto& [directory, loose] = *where;
    const auto& dl = dir_listing(env, directory);
    std::string name;
    if (loose) {
        for (const auto& ext : SHADER_EXTS) {
            if (dl.files.count(source + ext)) {
                name = source + ext;
                break;
            }
        }
    } else if (dl.exists.count("run") == 0) {
        name = dir_shader(dl.files);
    }
    if (name.empty()) return std::nullopt;
    return directory / name;
}

bool is_web(SelectorEnv& env, const std::string& source) {
    return has_page(env, source) || scene_shader(env, source).has_value();
}

bool is_shader_scene(SelectorEnv& env, const std::string& source) {
    if (!scene_shader(env, source).has_value()) return false;
    if (has_page(env, source)) {
        auto conf = scene_settings(env, source);
        std::string engine = to_lower(map_get(conf, "engine"));
        if (!map_get(conf, "url").empty() || engine == "web" || engine == "webkitgtk") {
            return false;
        }
        if (env_str("OMARCHY_AMBIENT_FORCE_WEB", "0") == "1") {
            return false;
        }
    }
    return have_gl_bin(env);
}

bool matches_bundled_gl_source(SelectorEnv& env, const std::string& source, const fs::path& directory) {
    fs::path local_js = directory / "scene.js";
    std::optional<std::string> local_bytes;
    for (const auto& broot : env.source_dirs) {
        fs::path bdir = broot / source;
        if (!is_dir_follow(bdir)) continue;
        if (same_file_inode(directory, bdir)) return true;
        fs::path bundled_js = bdir / "scene.js";
        if (is_reg_file(local_js) && is_reg_file(bundled_js)) {
            if (!local_bytes.has_value()) {
                local_bytes = read_file_opt(local_js);
                if (!local_bytes.has_value()) continue;
            }
            auto b_bytes = read_file_opt(bundled_js);
            if (b_bytes.has_value() && *local_bytes == *b_bytes) {
                return true;
            }
        }
    }
    return false;
}

bool is_gl_scene(SelectorEnv& env, const std::string& source) {
    if (!contains_str(GL_SCENES, source)) return false;
    if (env_str("OMARCHY_AMBIENT_FORCE_WEB", "0") == "1") return false;
    auto where = locate(env, source);
    if (!where || where->second) return false;
    const fs::path& directory = where->first;
    const auto& dl = dir_listing(env, directory);
    if (dl.exists.count("run") > 0) return false;
    auto conf = scene_settings(env, source);
    std::string engine = to_lower(map_get(conf, "engine"));
    if (engine == "web" || engine == "webkitgtk" || !map_get(conf, "url").empty()) {
        return false;
    }
    std::string page = resolved_scene_page(env, source, directory, false, &conf);
    bool page_ok = (page.find('/') == std::string::npos)
        ? (dl.files.count(page) > 0)
        : is_reg_file(directory / page);
    if (!ends_with_ci(page, ".html") || !page_ok) return false;
    if (!matches_bundled_gl_source(env, source, directory)) return false;
    return have_gl_bin(env);
}

bool is_parallax_scene(SelectorEnv& env, const std::string& source) {
    auto where = locate(env, source);
    if (!where) return false;
    const auto& [directory, loose] = *where;
    const auto& dl = dir_listing(env, directory);
    if (!loose && dl.exists.count("run") > 0) return false;
    auto conf = scene_settings(env, source);
    if (!map_get(conf, "url").empty()) return false;
    std::string engine = to_lower(map_get(conf, "engine"));
    if (engine == "web" || engine == "webkitgtk") return false;
    std::string page = resolved_scene_page(env, source, directory, loose, &conf);
    if (!ends_with_ci(page, ".svg")) return false;
    fs::path svg_file = directory / page;
    bool has_svg = (page.find('/') == std::string::npos)
        ? (dl.files.count(page) > 0)
        : is_reg_file(svg_file);
    if (!has_svg) return false;
    if (engine == "native") return true;
    return !svg_is_web(svg_file);
}

std::vector<std::string> source_ids(SelectorEnv& env) {
    std::vector<std::string> seen;
    std::unordered_set<std::string> seen_set;
    for (const auto& root : source_roots(env)) {
        const auto& rl = dir_listing(env, root);
        if (rl.files.empty() && rl.dirs.empty()) continue;
        std::set<std::string> names;
        for (const auto& d : rl.dirs) names.insert(d);
        for (const auto& f : rl.files) names.insert(f);
        std::string rname = path_name(root);
        for (const auto& name : names) {
            std::string source;
            if (rl.dirs.count(name)) {
                fs::path sub = root / name;
                const auto& sl = dir_listing(env, sub);
                if (sl.files.count("source.conf") ||
                    (sl.exists.count("run") == 0 && has_scene_files(sl.files))) {
                    source = name;
                } else {
                    continue;
                }
            } else {
                size_t dot = name.rfind('.');
                if (dot == std::string::npos || dot == 0) continue;
                std::string ext = name.substr(dot);
                if (!contains_str(LOOSE_EXTS, ext)) continue;
                std::string stem = name.substr(0, dot);
                if (rname != stem && rl.exists.count(stem) == 0) {
                    source = stem;
                } else {
                    continue;
                }
            }
            if (!seen_set.count(source) && is_valid_source_id(source)) {
                seen_set.insert(source);
                seen.push_back(source);
            }
        }
    }
    return seen;
}

std::string poster_of(SelectorEnv& env, const std::string& source) {
    auto where = locate(env, source);
    if (!where) return "";
    const auto& [directory, loose] = *where;
    std::string stem = loose ? source : "poster";
    const auto& dfiles = dir_listing(env, directory).files;
    for (const char* ext : {".jpg", ".png", ".webp"}) {
        std::string fname = stem + ext;
        if (dfiles.count(fname)) {
            return (directory / fname).string();
        }
    }
    std::string wp_name = source + ".png";
    if (dir_listing(env, env.qml_posters).files.count(wp_name)) {
        return (env.qml_posters / wp_name).string();
    }
    if (dir_listing(env, env.web_posters).files.count(wp_name)) {
        return (env.web_posters / wp_name).string();
    }
    return "";
}

bool for_screensaver(const SelectorEnv& env) {
    return path_exists_follow(env.target);
}

// -----------------------------------------------------------------------------
// Background Items, Video Poster Tiers & 6-Category Discovery
// -----------------------------------------------------------------------------

struct ChoiceItem {
    std::string id;
    std::string label;
    std::string path;
    std::string source;
    std::string choice;
    std::string kind;
    std::string poster;
    std::string has_raw_poster_key; // for screensaver catalog items
    bool raw_catalog_entry = false;
    std::string media;
    std::string applied;
    bool has_applied = false;
    int order = 50;
    bool has_order = false;
    std::string category;
    bool theme_only_shape = false; // choices('theme'): {id, label, path}

    JsonValue to_json() const {
        JsonValue o = JsonValue::make_object();
        if (theme_only_shape) {
            o.set_field("id", JsonValue::make_str(id));
            o.set_field("label", JsonValue::make_str(label));
            o.set_field("path", JsonValue::make_str(path));
            return o;
        }
        if (raw_catalog_entry) {
            o.set_field("id", JsonValue::make_str(id));
            o.set_field("label", JsonValue::make_str(label));
            o.set_field("source", JsonValue::make_str(source));
            o.set_field("choice", JsonValue::make_str(choice));
            if (!has_raw_poster_key.empty()) {
                o.set_field("poster", JsonValue::make_str(has_raw_poster_key));
            }
            return o;
        }
        o.set_field("id", JsonValue::make_str(id));
        o.set_field("label", JsonValue::make_str(label));
        if (!path.empty()) o.set_field("path", JsonValue::make_str(path));
        if (!source.empty() || kind != "image") {
            if (kind != "image") o.set_field("source", JsonValue::make_str(source));
        }
        if (kind != "image") o.set_field("choice", JsonValue::make_str(choice));
        o.set_field("kind", JsonValue::make_str(kind));
        o.set_field("poster", JsonValue::make_str(poster));
        o.set_field("media", JsonValue::make_str(media));
        if (has_applied) o.set_field("applied", JsonValue::make_str(applied));
        if (has_order) o.set_field("order", JsonValue::make_int(order));
        if (!category.empty()) o.set_field("category", JsonValue::make_str(category));
        return o;
    }
};

std::string current_theme_name(const SelectorEnv& env) {
    fs::path theme_file = env.state_dir / "current/theme.name";
    if (is_reg_file(theme_file)) {
        auto txt = read_file_opt(theme_file);
        if (txt) {
            std::string name = trim(*txt);
            if (!name.empty()) return name;
        }
    }
    fs::path theme_link = env.state_dir / "current/theme";
    if (path_exists_follow(theme_link)) {
        auto rp = realpath_opt(theme_link);
        if (rp) return path_name(fs::path(*rp));
    }
    return "";
}

fs::path video_poster_cache_path(const SelectorEnv& env, const fs::path& video_path, const struct stat* st_opt = nullptr) {
    auto rp = realpath_opt(video_path);
    std::string real = rp ? *rp : norm_path(video_path).string();
    struct stat local_st{};
    if (!st_opt) {
        if (::stat(real.c_str(), &local_st) != 0) {
            throw SelectorError("cannot stat video: " + real);
        }
        st_opt = &local_st;
    }
    std::string payload = real + "\t" + std::to_string(st_opt->st_size) + ":" +
                          std::to_string(python_int_mtime(*st_opt));
    std::string key = sha1_hex(payload);
    return env.video_posters_dir / (key + ".jpg");
}

struct ImageSelectorCache {
    fs::path cdir;
    std::unordered_set<std::string> cached_jpgs;
    std::map<std::pair<std::string, std::string>, std::string> indexed;
};

ImageSelectorCache load_image_selector_cache(const SelectorEnv& env) {
    ImageSelectorCache out;
    out.cdir = env.image_selector_cache;
    DIR* dp = ::opendir(out.cdir.c_str());
    if (!dp) return out;
    while (struct dirent* ent = ::readdir(dp)) {
        std::string name(ent->d_name);
        if (ends_with(name, ".jpg") && is_reg_file(out.cdir / name)) {
            out.cached_jpgs.insert(name);
        }
    }
    ::closedir(dp);

    auto idx_text = read_file_opt(out.cdir / "index.tsv");
    if (idx_text) {
        for (const auto& line : split_lines(*idx_text)) {
            size_t t1 = line.find('\t');
            if (t1 == std::string::npos) continue;
            size_t t2 = line.find('\t', t1 + 1);
            if (t2 == std::string::npos) continue;
            size_t t3 = line.find('\t', t2 + 1);
            std::string p0 = line.substr(0, t1);
            std::string p1 = line.substr(t1 + 1, t2 - t1 - 1);
            std::string p2 = (t3 == std::string::npos) ? line.substr(t2 + 1) : line.substr(t2 + 1, t3 - t2 - 1);
            if (!p2.empty()) {
                out.indexed.emplace(std::make_pair(std::move(p0), std::move(p1)), std::move(p2));
            }
        }
    }
    return out;
}

struct AmbientVideoPosterCache {
    fs::path pdir;
    std::unordered_set<std::string> cached;
};

AmbientVideoPosterCache load_ambient_video_posters(const SelectorEnv& env) {
    AmbientVideoPosterCache out;
    out.pdir = env.video_posters_dir;
    DIR* dp = ::opendir(out.pdir.c_str());
    if (!dp) return out;
    while (struct dirent* ent = ::readdir(dp)) {
        std::string name(ent->d_name);
        if (!ends_with(name, ".jpg")) continue;
        struct stat st{};
        if (::stat((out.pdir / name).c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0) {
            out.cached.insert(name);
        }
    }
    ::closedir(dp);
    return out;
}

std::string resolve_video_poster(
    const SelectorEnv& env,
    const fs::path& video_path,
    const std::string* real_path_opt = nullptr,
    const ImageSelectorCache* img_cache_opt = nullptr,
    const AmbientVideoPosterCache* ambient_cache_opt = nullptr)
{
    fs::path p = norm_path(video_path);
    std::string real;
    if (real_path_opt && !real_path_opt->empty()) {
        real = *real_path_opt;
    } else {
        auto rp_opt = realpath_opt(p);
        real = rp_opt ? *rp_opt : p.string();
    }
    fs::path rp = norm_path(fs::path(real));

    // Tier 0: companion still lookup
    std::vector<fs::path> search_dirs;
    auto add_sdir = [&](const fs::path& d) {
        for (const auto& existing : search_dirs) {
            if (existing == d) return;
        }
        search_dirs.push_back(d);
    };
    for (const fs::path& base : {path_parent(p), path_parent(rp)}) {
        add_sdir(base);
        std::string bname = path_name(base);
        if (bname == "loops" || bname == "intros") {
            add_sdir(path_parent(base));
        }
    }
    std::vector<std::string> stems = {path_stem(p)};
    std::string rstem = path_stem(rp);
    if (rstem != stems[0]) stems.push_back(rstem);

    for (const auto& stem : stems) {
        for (const auto& d : search_dirs) {
            for (const auto& ext : IMAGE_EXTS) {
                fs::path candidate = d / (stem + ext);
                if (is_reg_file(candidate)) {
                    auto cr = realpath_opt(candidate);
                    return cr ? *cr : candidate.string();
                }
            }
        }
    }

    struct stat st{};
    if (::stat(real.c_str(), &st) != 0) return "";
    std::string sig = std::to_string(st.st_size) + ":" + std::to_string(python_int_mtime(st));

    // Tier 1a: stock Omarchy image-selector MD5 cache
    ImageSelectorCache local_img_cache;
    if (!img_cache_opt) {
        local_img_cache = load_image_selector_cache(env);
        img_cache_opt = &local_img_cache;
    }
    if (!img_cache_opt->cached_jpgs.empty()) {
        std::vector<std::string> variants = {p.string()};
        if (real != variants[0]) variants.push_back(real);
        for (const auto& pv : variants) {
            std::string h;
            auto it = img_cache_opt->indexed.find({pv, sig});
            if (it != img_cache_opt->indexed.end() && !it->second.empty()) {
                h = it->second;
            } else {
                h = md5_hex(pv + "\t" + sig);
            }
            if (img_cache_opt->cached_jpgs.count(h + ".jpg")) {
                return (img_cache_opt->cdir / (h + ".jpg")).string();
            }
            std::string h_plain = md5_hex(pv);
            if (img_cache_opt->cached_jpgs.count(h_plain + ".jpg")) {
                return (img_cache_opt->cdir / (h_plain + ".jpg")).string();
            }
        }
    }

    // Tier 1b: Ambient video-posters SHA1 cache
    fs::path dest = video_poster_cache_path(env, real, &st);
    if (ambient_cache_opt) {
        std::string dname = path_name(dest);
        if (ambient_cache_opt->cached.count(dname)) {
            return (ambient_cache_opt->pdir / dname).string();
        }
    } else {
        struct stat dst{};
        if (::stat(dest.c_str(), &dst) == 0 && S_ISREG(dst.st_mode) && dst.st_size > 0) {
            return dest.string();
        }
    }

    return "";
}

std::vector<fs::path> theme_background_roots(SelectorEnv& env) {
    if (!env.theme_name_cached.has_value()) {
        env.theme_name_cached = current_theme_name(env);
    }
    std::vector<fs::path> roots = {env.state_dir / "current/theme/backgrounds"};
    if (!env.theme_name_cached->empty()) {
        roots.push_back(env.omarchy_config / "backgrounds" / *env.theme_name_cached);
    }
    return roots;
}

struct DirFileEntry {
    std::string fname;
    std::string stem;
    fs::path path;
};

std::vector<DirFileEntry> sorted_dir_files(const fs::path& dir_path, const std::vector<std::string>& allowed_exts) {
    std::vector<DirFileEntry> files;
    fs::path ndir = norm_path(dir_path);
    DIR* dp = ::opendir(ndir.c_str());
    if (!dp) return files;
    while (struct dirent* ent = ::readdir(dp)) {
        const char* nm = ent->d_name;
        if (nm[0] == '.' && (nm[1] == '\0' || (nm[1] == '.' && nm[2] == '\0'))) continue;
        std::string name(nm);
        size_t dot = name.rfind('.');
        if (dot == std::string::npos || dot == 0) continue;
        std::string ext = to_lower(name.substr(dot));
        if (!contains_str(allowed_exts, ext)) continue;
        fs::path full = ndir / name;
        if (is_reg_file(full)) {
            files.push_back({name, name.substr(0, dot), full});
        }
    }
    ::closedir(dp);
    std::sort(files.begin(), files.end(), [](const DirFileEntry& a, const DirFileEntry& b) {
        return a.fname < b.fname;
    });
    return files;
}

std::vector<ChoiceItem> discover_images(SelectorEnv& env) {
    std::vector<fs::path> roots = theme_background_roots(env);
    roots.push_back(env.images_dir);
    std::vector<ChoiceItem> out;
    std::unordered_set<std::string> seen;
    for (const auto& root : roots) {
        for (const auto& entry : sorted_dir_files(root, IMAGE_EXTS)) {
            auto rp = realpath_opt(entry.path);
            if (!rp || seen.count(*rp)) continue;
            seen.insert(*rp);
            ChoiceItem item;
            item.id = *rp;
            item.label = human_label(entry.stem);
            item.path = *rp;
            item.kind = "image";
            item.poster = *rp;
            item.media = "";
            item.applied = *rp;
            item.has_applied = true;
            item.category = "images";
            out.push_back(std::move(item));
        }
    }
    return out;
}

std::vector<ChoiceItem> discover_videos(SelectorEnv& env) {
    ImageSelectorCache img_cache = load_image_selector_cache(env);
    AmbientVideoPosterCache ambient_cache = load_ambient_video_posters(env);
    std::vector<ChoiceItem> out;
    std::unordered_set<std::string> seen_real;
    std::set<std::pair<std::string, std::string>> seen_theme_stem;

    auto add_video = [&](const fs::path& p, const std::string& stem, const std::string* theme_root_key) {
        auto rp = realpath_opt(p);
        if (!rp || seen_real.count(*rp)) return;
        if (theme_root_key && seen_theme_stem.count({*theme_root_key, stem})) return;
        seen_real.insert(*rp);
        if (theme_root_key) seen_theme_stem.insert({*theme_root_key, stem});
        std::string poster = resolve_video_poster(env, p, &(*rp), &img_cache, &ambient_cache);
        ChoiceItem item;
        item.id = *rp;
        item.label = human_label(stem);
        item.path = *rp;
        item.source = "video";
        item.choice = *rp;
        item.kind = "video";
        item.poster = std::move(poster);
        item.media = *rp;
        item.applied = *rp;
        item.has_applied = true;
        item.category = "videos";
        out.push_back(std::move(item));
    };

    std::vector<std::string> theme_exts = IMAGE_EXTS;
    theme_exts.insert(theme_exts.end(), VIDEO_EXTS.begin(), VIDEO_EXTS.end());

    for (const auto& troot : theme_background_roots(env)) {
        if (!is_dir_follow(troot)) continue;
        auto rroot = realpath_opt(troot);
        if (!rroot) continue;
        auto top_media = sorted_dir_files(troot, theme_exts);
        std::unordered_set<std::string> still_stems;
        for (const auto& e : top_media) {
            std::string ext = to_lower(e.fname.substr(e.fname.rfind('.')));
            if (contains_str(IMAGE_EXTS, ext)) {
                still_stems.insert(e.stem);
            }
        }
        for (const auto& e : sorted_dir_files(troot / "loops", VIDEO_EXTS)) {
            add_video(e.path, e.stem, &(*rroot));
        }
        for (const auto& e : top_media) {
            std::string ext = to_lower(e.fname.substr(e.fname.rfind('.')));
            if (contains_str(VIDEO_EXTS, ext)) {
                add_video(e.path, e.stem, &(*rroot));
            }
        }
        for (const auto& e : sorted_dir_files(troot / "intros", VIDEO_EXTS)) {
            if (still_stems.count(e.stem) || seen_theme_stem.count({*rroot, e.stem})) {
                continue;
            }
            add_video(e.path, e.stem, &(*rroot));
        }
    }

    for (const auto& e : sorted_dir_files(env.videos_dir, VIDEO_EXTS)) {
        add_video(e.path, e.stem, nullptr);
    }
    return out;
}

ChoiceItem make_scene_item(
    SelectorEnv& env,
    const std::string& source,
    const std::string& kind,
    const std::map<std::string, std::string>& conf)
{
    auto where = locate(env, source);
    const fs::path& directory = where->first;
    bool loose = where->second;
    const auto& dfiles = dir_listing(env, directory).files;
    std::string media;
    if (!loose) {
        if (dfiles.count("preview.webm")) media = (directory / "preview.webm").string();
        else if (dfiles.count("preview.mp4")) media = (directory / "preview.mp4").string();
    }
    int order = try_parse_int(map_get(conf, "order", "50")).value_or(50);
    std::string poster = poster_of(env, source);
    if (poster.empty() && kind == "parallax") {
        std::string page = resolved_scene_page(env, source, directory, loose, &conf);
        fs::path svg_file = directory / page;
        bool ok = (page.find('/') == std::string::npos)
            ? (dfiles.count(page) > 0)
            : is_reg_file(svg_file);
        if (ok) poster = svg_file.string();
    }
    std::string name = map_get(conf, "name");
    ChoiceItem item;
    item.id = source;
    item.label = name.empty() ? source : name;
    item.source = source;
    item.choice = "";
    item.kind = kind;
    item.poster = std::move(poster);
    item.media = std::move(media);
    item.applied = source;
    item.has_applied = true;
    item.order = order;
    item.has_order = true;
    return item;
}

struct PartitionedScenes {
    /// Qt Quick and Qt Quick 3D scenes, drawn by omarchy-ambient-qml.
    std::vector<ChoiceItem> native_items;
    std::vector<ChoiceItem> parallax;
    std::vector<ChoiceItem> gl_items;
    std::vector<ChoiceItem> web_items;
};

PartitionedScenes partition_custom_scenes(SelectorEnv& env, const JsonValue& catalog) {
    std::unordered_set<std::string> listed;
    for (const auto& entry : catalog.arr_val) {
        listed.insert(entry.get_str("source"));
    }
    std::string wanted = for_screensaver(env) ? "screensaver" : "background";
    PartitionedScenes out;

    for (const auto& source : source_ids(env)) {
        if (listed.count(source)) continue;
        const bool qml = is_qml_scene(env, source);
        const bool web = !qml && is_web(env, source);
        const bool custom_run = !qml && !web && is_custom_run_source(env, source);
        if (!qml && !web && !custom_run) continue;

        auto conf = scene_settings(env, source);
        if (is_hidden_in_selector(conf)) continue;
        auto placements = split_ws(map_get(conf, "placements", "background"));
        if (!contains_str(placements, wanted)) continue;

        if (qml) {
            ChoiceItem item = make_scene_item(env, source, "qml", conf);
            item.category = "native";
            out.native_items.push_back(std::move(item));
        } else if (custom_run) {
            ChoiceItem item = make_scene_item(env, source, "custom", conf);
            item.category = "animated";
            out.gl_items.push_back(std::move(item));
        } else if (is_gl_scene(env, source)) {
            ChoiceItem item = make_scene_item(env, source, "gl", conf);
            item.category = "animated";
            out.gl_items.push_back(std::move(item));
        } else if (is_parallax_scene(env, source)) {
            ChoiceItem item = make_scene_item(env, source, "parallax", conf);
            item.category = "parallax";
            out.parallax.push_back(std::move(item));
        } else if (is_shader_scene(env, source)) {
            ChoiceItem item = make_scene_item(env, source, "gl", conf);
            item.category = "web";
            out.web_items.push_back(std::move(item));
        } else {
            ChoiceItem item = make_scene_item(env, source, "web", conf);
            item.category = "web";
            out.web_items.push_back(std::move(item));
        }
    }

    auto cmp = [](const ChoiceItem& a, const ChoiceItem& b) {
        if (a.order != b.order) return a.order < b.order;
        return a.label < b.label;
    };
    std::sort(out.native_items.begin(), out.native_items.end(), cmp);
    std::sort(out.parallax.begin(), out.parallax.end(), cmp);
    std::sort(out.gl_items.begin(), out.gl_items.end(), cmp);
    std::sort(out.web_items.begin(), out.web_items.end(), cmp);
    return out;
}

std::vector<ChoiceItem> web_scenes(SelectorEnv& env, const JsonValue& catalog) {
    std::unordered_set<std::string> listed;
    for (const auto& entry : catalog.arr_val) {
        listed.insert(entry.get_str("source"));
    }
    std::string wanted = for_screensaver(env) ? "screensaver" : "background";
    std::vector<ChoiceItem> out;
    for (const auto& source : source_ids(env)) {
        if (listed.count(source)) continue;
        const bool qml = is_qml_scene(env, source);
        const bool web = !qml && is_web(env, source);
        const bool custom_run = !qml && !web && is_custom_run_source(env, source);
        if (!qml && !web && !custom_run) continue;
        auto conf = scene_settings(env, source);
        if (is_hidden_in_selector(conf)) continue;
        auto placements = split_ws(map_get(conf, "placements", "background"));
        if (!contains_str(placements, wanted)) continue;
        std::string kind = qml ? "qml" : (custom_run ? "custom" : "web");
        out.push_back(make_scene_item(env, source, kind, conf));
    }
    std::sort(out.begin(), out.end(), [](const ChoiceItem& a, const ChoiceItem& b) {
        if (a.order != b.order) return a.order < b.order;
        return a.label < b.label;
    });
    return out;
}

std::vector<ChoiceItem> discover_animated(
    const SelectorEnv& env,
    const JsonValue& catalog,
    const std::vector<ChoiceItem>& gl_items)
{
    std::vector<ChoiceItem> out = gl_items;
    out.reserve(gl_items.size() + catalog.arr_val.size());
    for (const auto& entry : catalog.arr_val) {
        std::string id = entry.get_str("id");
        std::string poster_name = entry.get_str("poster", id + ".jpg");
        ChoiceItem item;
        item.id = id;
        item.label = entry.get_str("label");
        item.source = entry.get_str("source");
        item.choice = entry.get_str("choice");
        item.kind = "audio";
        item.poster = (env.posters / poster_name).string();
        item.media = "";
        item.applied = id;
        item.has_applied = true;
        item.category = "animated";
        out.push_back(std::move(item));
    }
    return out;
}

std::vector<ChoiceItem> discover_amiga(SelectorEnv& env) {
    std::vector<ChoiceItem> out;
    fs::path demos_root = env.data / "amiga/demos";
    if (!is_dir_follow(demos_root)) return out;

    std::vector<std::string> subdirs;
    const auto& rl = dir_listing(env, demos_root);
    for (const auto& d : rl.dirs) {
        if (is_reg_file(demos_root / d / "config.json")) {
            subdirs.push_back(d);
        }
    }
    std::sort(subdirs.begin(), subdirs.end());

    for (const auto& dname : subdirs) {
        fs::path demo_dir = demos_root / dname;
        auto cfg_text = read_file_opt(demo_dir / "config.json");
        if (!cfg_text) continue;
        auto parsed = json_parse_opt(*cfg_text);
        if (!parsed || !parsed->is_object()) continue;
        std::string title = parsed->get_str("title", dname);
        const auto& dfiles = dir_listing(env, demo_dir).files;
        std::string demo_poster;
        for (const char* n : {"preview.png", "preview.jpg", "poster.png", "poster.jpg", "preview.webp"}) {
            if (dfiles.count(n)) {
                demo_poster = (demo_dir / n).string();
                break;
            }
        }
        ChoiceItem item;
        item.id = dname;
        item.label = std::move(title);
        item.source = "amiga";
        item.choice = dname;
        item.kind = "amiga";
        item.poster = std::move(demo_poster);
        item.media = "";
        item.applied = dname;
        item.has_applied = true;
        item.category = "amiga";
        out.push_back(std::move(item));
    }
    return out;
}

std::string extract_html_title_fast(const fs::path& html_path, const std::string& fallback) {
    auto text = read_file_opt(html_path);
    if (!text) return fallback;
    std::string low = to_lower(*text);
    auto open = low.find("<title>");
    if (open == std::string::npos) return fallback;
    auto close = low.find("</title>", open + 7);
    if (close == std::string::npos || close <= open + 7) return fallback;
    std::string raw = trim(text->substr(open + 7, close - (open + 7)));
    return raw.empty() ? fallback : raw;
}

std::vector<ChoiceItem> discover_vibes(SelectorEnv& env) {
    std::vector<ChoiceItem> out;
    std::unordered_set<std::string> seen;

    auto add_game = [&](const fs::path& game_dir, const std::string& slug) {
        if (slug.empty() || seen.count(slug)) return;
        if (!is_reg_file(game_dir / "index.html")) return;
        seen.insert(slug);

        std::string title;
        if (is_reg_file(game_dir / "game.json")) {
            auto txt = read_file_opt(game_dir / "game.json");
            if (txt) {
                auto parsed = json_parse_opt(*txt);
                if (parsed && parsed->is_object()) {
                    title = trim(parsed->get_str("title", ""));
                }
            }
        }
        if (title.empty()) {
            title = extract_html_title_fast(game_dir / "index.html", title_word(slug));
        }

        const auto& gfiles = dir_listing(env, game_dir).files;
        std::string poster;
        for (const char* n : {"poster.png", "poster.jpg", "poster.webp", "preview.png", "preview.jpg", "preview.webp", "icon.svg"}) {
            if (gfiles.count(n)) {
                poster = (game_dir / n).string();
                break;
            }
        }
        if (poster.empty()) {
            fs::path cached = env.posters / ("vibes-" + slug + ".png");
            if (is_reg_file(cached)) poster = cached.string();
        }

        ChoiceItem item;
        item.id = "vibes:" + slug;
        item.label = std::move(title);
        item.source = "vibes";
        item.choice = slug;
        item.kind = "vibes";
        item.poster = std::move(poster);
        item.media = "";
        item.applied = "vibes:" + slug;
        item.has_applied = true;
        item.category = "vibes";
        out.push_back(std::move(item));
    };

    auto scan_root = [&](const fs::path& root) {
        if (!is_dir_follow(root)) return;
        const auto& rdirs = dir_listing(env, root).dirs;
        std::vector<std::string> dirs(rdirs.begin(), rdirs.end());
        std::sort(dirs.begin(), dirs.end());
        for (const auto& dname : dirs) {
            if (dname.empty() || dname[0] == '.') continue;
            fs::path d = root / dname;
            bool has_sub = false;
            fs::path games_sub = d / "games";
            if (is_dir_follow(games_sub)) {
                const auto& sdirs = dir_listing(env, games_sub).dirs;
                std::vector<std::string> subs(sdirs.begin(), sdirs.end());
                std::sort(subs.begin(), subs.end());
                for (const auto& sub : subs) {
                    if (sub.empty() || sub[0] == '.') continue;
                    if (is_reg_file(games_sub / sub / "index.html")) {
                        has_sub = true;
                        add_game(games_sub / sub, sub);
                    }
                }
            }
            if (!has_sub && is_reg_file(d / "index.html")) {
                add_game(d, dname);
            }
        }
    };

    if (const char* custom = std::getenv("OMARCHY_AMBIENT_VIBES_DIRS"); custom && *custom) {
        std::string s(custom);
        size_t start = 0;
        while (start <= s.size()) {
            size_t pos = s.find(':', start);
            std::string part = (pos == std::string::npos) ? s.substr(start) : s.substr(start, pos - start);
            if (!part.empty()) scan_root(fs::path(part));
            if (pos == std::string::npos) break;
            start = pos + 1;
        }
        return out;
    }

    fs::path xdg_data = env.data.parent_path();
    scan_root(xdg_data / "omarchy-arcade-screensavers/games");
    scan_root(env.home / "Games/vibes");
    const char* op = std::getenv("OMARCHY_PATH");
    fs::path omarchy_root = (op && *op) ? fs::path(op) : fs::path("/usr/share/omarchy");
    scan_root(omarchy_root / "default/games/vibes");
    return out;
}

std::vector<ChoiceItem> choices(SelectorEnv& env, const std::string& category) {
    if (category == "screensaver") {
        const JsonValue& cat = load_catalog_json(env);
        std::vector<ChoiceItem> out;
        for (const auto& entry : cat.arr_val) {
            ChoiceItem item;
            item.id = entry.get_str("id");
            item.label = entry.get_str("label");
            item.source = entry.get_str("source");
            item.choice = entry.get_str("choice");
            const JsonValue* pv = entry.find("poster");
            if (pv && pv->is_string()) {
                item.has_raw_poster_key = pv->s_val;
            }
            std::string pname = item.has_raw_poster_key.empty() ? (item.id + ".jpg") : item.has_raw_poster_key;
            item.poster = (env.posters / pname).string();
            item.kind = "audio";
            item.raw_catalog_entry = true;
            out.push_back(std::move(item));
        }
        auto ws = web_scenes(env, cat);
        out.insert(out.end(), ws.begin(), ws.end());
        return out;
    }
    if (category == "amiga") {
        return discover_amiga(env);
    }
    if (category == "vibes") {
        return discover_vibes(env);
    }
    if (category == "theme") {
        fs::path theme_file = env.state_dir / "current/theme.name";
        std::string theme;
        if (is_reg_file(theme_file)) {
            auto t = read_file_opt(theme_file);
            if (t) theme = trim(*t);
        }
        std::vector<fs::path> roots = {
            env.state_dir / "current/theme/backgrounds",
            theme.empty() ? (env.omarchy_config / "backgrounds") : (env.omarchy_config / "backgrounds" / theme),
            env.videos_dir
        };
        std::vector<std::string> theme_exts = IMAGE_EXTS;
        theme_exts.insert(theme_exts.end(), VIDEO_EXTS.begin(), VIDEO_EXTS.end());
        std::vector<ChoiceItem> out;
        std::unordered_set<std::string> seen;
        for (const auto& root : roots) {
            for (const auto& e : sorted_dir_files(root, theme_exts)) {
                auto rp = realpath_opt(e.path);
                if (!rp || seen.count(*rp)) continue;
                seen.insert(*rp);
                ChoiceItem item;
                item.id = *rp;
                item.label = e.stem;
                item.path = *rp;
                item.theme_only_shape = true;
                out.push_back(std::move(item));
            }
        }
        return out;
    }
    if (category == "images") return discover_images(env);
    if (category == "videos") return discover_videos(env);
    if (category == "native" || category == "parallax" || category == "animated" || category == "web") {
        const JsonValue& cat = load_catalog_json(env);
        auto part = partition_custom_scenes(env, cat);
        if (category == "native") return part.native_items;
        if (category == "parallax") return part.parallax;
        if (category == "web") return part.web_items;
        return discover_animated(env, cat, part.gl_items);
    }
    if (category == "all") {
        const JsonValue& cat = load_catalog_json(env);
        auto part = partition_custom_scenes(env, cat);
        auto imgs = discover_images(env);
        auto vids = discover_videos(env);
        auto anim = discover_animated(env, cat, part.gl_items);
        auto amig = discover_amiga(env);
        auto vibs = discover_vibes(env);

        std::vector<ChoiceItem> out;
        out.reserve(imgs.size() + part.native_items.size() + part.parallax.size() + vids.size() + anim.size() + part.web_items.size() + amig.size() + vibs.size());
        auto append_vec = [&](std::vector<ChoiceItem>& v) {
            for (auto& x : v) out.push_back(std::move(x));
        };
        append_vec(imgs);
        append_vec(part.native_items);
        append_vec(part.parallax);
        append_vec(vids);
        append_vec(anim);
        append_vec(part.web_items);
        append_vec(amig);
        append_vec(vibs);
        return out;
    }
    throw SelectorError("unknown category");
}

// -----------------------------------------------------------------------------
// Theme Indexer & Lifecycle
// -----------------------------------------------------------------------------

std::optional<std::string> normalize_hex(std::string_view raw) {
    // Fast path for standard Omarchy "#rrggbb" / '#rrggbb' tokens.
    if (raw.size() == 9 &&
        (raw[0] == '"' || raw[0] == '\'') &&
        raw[8] == raw[0] &&
        raw[1] == '#') {
        bool all_hex = true;
        for (size_t i = 2; i < 8; ++i) {
            if (!is_hex_digit(static_cast<unsigned char>(raw[i]))) {
                all_hex = false;
                break;
            }
        }
        if (all_hex) {
            return "#" + to_lower(raw.substr(2, 6));
        }
    }

    // Match: ^(?:["']\s*(?:0[xX]|#)?([0-9a-fA-F]{6}|[0-9a-fA-F]{3})\s*["']|(?:0[xX]|#)([0-9a-fA-F]{6}|[0-9a-fA-F]{3}))(?:\s*#.*)?$
    if (raw.empty()) return std::nullopt;
    size_t i = 0;
    std::string_view hex_part;

    if (raw[0] == '"' || raw[0] == '\'') {
        ++i;
        while (i < raw.size() && is_ascii_space(static_cast<unsigned char>(raw[i]))) ++i;
        if (i < raw.size() && raw[i] == '#') {
            ++i;
        } else if (i + 1 < raw.size() && raw[i] == '0' && (raw[i + 1] == 'x' || raw[i + 1] == 'X')) {
            i += 2;
        }
        size_t hstart = i;
        while (i < raw.size() && is_hex_digit(static_cast<unsigned char>(raw[i]))) ++i;
        size_t hlen = i - hstart;
        if (hlen != 6 && hlen != 3) return std::nullopt;
        hex_part = raw.substr(hstart, hlen);
        while (i < raw.size() && is_ascii_space(static_cast<unsigned char>(raw[i]))) ++i;
        if (i >= raw.size() || (raw[i] != '"' && raw[i] != '\'')) return std::nullopt;
        ++i;
    } else {
        if (raw[0] == '#') {
            ++i;
        } else if (raw.size() >= 2 && raw[0] == '0' && (raw[1] == 'x' || raw[1] == 'X')) {
            i += 2;
        } else {
            return std::nullopt;
        }
        size_t hstart = i;
        while (i < raw.size() && is_hex_digit(static_cast<unsigned char>(raw[i]))) ++i;
        size_t hlen = i - hstart;
        if (hlen != 6 && hlen != 3) return std::nullopt;
        hex_part = raw.substr(hstart, hlen);
    }

    // Optional trailing (?:\s*#.*)?$
    while (i < raw.size() && is_ascii_space(static_cast<unsigned char>(raw[i]))) ++i;
    if (i < raw.size() && raw[i] != '#') return std::nullopt;

    std::string h = to_lower(hex_part);
    if (h.size() == 3) {
        std::string expanded;
        expanded.reserve(6);
        for (char c : h) {
            expanded.push_back(c);
            expanded.push_back(c);
        }
        h = std::move(expanded);
    }
    return "#" + h;
}

double hex_luminance(std::string_view hex_color) {
    if (hex_color.size() != 7 || hex_color[0] != '#') return 0.0;
    unsigned r = 0, g = 0, b = 0;
    auto parse2 = [](std::string_view sv, unsigned& out) {
        auto [p, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), out, 16);
        return ec == std::errc() && p == sv.data() + sv.size();
    };
    if (!parse2(hex_color.substr(1, 2), r) ||
        !parse2(hex_color.substr(3, 2), g) ||
        !parse2(hex_color.substr(5, 2), b)) {
        return 0.0;
    }
    return (0.2126 * r + 0.7152 * g + 0.0722 * b) / 255.0;
}

std::optional<std::string> parse_quoted_toml_str(std::string_view val) {
    // ^["']([^"']*)["'](?:\s*#.*)?$
    if (val.size() < 2 || (val[0] != '"' && val[0] != '\'')) return std::nullopt;
    size_t i = 1;
    while (i < val.size() && val[i] != '"' && val[i] != '\'') ++i;
    if (i >= val.size()) return std::nullopt;
    std::string_view inner = val.substr(1, i - 1);
    ++i; // closing quote
    while (i < val.size() && is_ascii_space(static_cast<unsigned char>(val[i]))) ++i;
    if (i < val.size() && val[i] != '#') return std::nullopt;
    return trim(inner);
}

std::map<std::string, std::string> parse_toml_flat(const fs::path& p) {
    std::map<std::string, std::string> data;
    auto text = read_file_opt(p);
    if (!text) return data;
    std::string section;
    for (const auto& raw_line : split_lines(*text)) {
        std::string_view line = trim_sv(raw_line);
        if (line.empty() || line[0] == '#') continue;
        if (line[0] == '[') {
            size_t end = line.find(']');
            section = (end != std::string_view::npos) ? trim(line.substr(1, end - 1)) : "";
            continue;
        }
        size_t eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        std::string key = trim(line.substr(0, eq));
        if (key.empty() || key[0] == '#') continue;
        std::string_view val = trim_sv(line.substr(eq + 1));
        std::string full_key = section.empty() ? key : (section + "." + key);
        auto hex_val = normalize_hex(val);
        if (hex_val.has_value()) {
            if (!data.count(full_key)) {
                data[full_key] = *hex_val;
            }
            if (section.empty()) {
                data[key] = *hex_val;
            }
        } else {
            auto sm = parse_quoted_toml_str(val);
            if (sm.has_value()) {
                data[full_key] = *sm;
            }
        }
    }
    return data;
}

struct ThemePalette {
    std::string mode;
    std::string bg;
    std::string fg;
    std::string accent;
    std::string sw1;
    std::string sw2;
    std::string sw3;
    std::string sw4;
};

ThemePalette extract_theme_palette(const std::vector<std::optional<fs::path>>& theme_dirs) {
    std::map<std::string, std::string> tokens;
    std::vector<fs::path> visited;
    for (const auto& d_opt : theme_dirs) {
        if (!d_opt.has_value()) continue;
        visited.push_back(*d_opt);
        tokens = parse_toml_flat(*d_opt / "colors.toml");
        if (!tokens.empty()) break;
        tokens = parse_toml_flat(*d_opt / "alacritty.toml");
        if (!tokens.empty()) break;
    }

    auto pick = [&](std::initializer_list<const char*> keys, const std::string& def) -> std::string {
        for (const char* k : keys) {
            auto it = tokens.find(k);
            if (it != tokens.end() && it->second.size() == 7 && it->second[0] == '#') {
                return it->second;
            }
        }
        return def;
    };

    ThemePalette p;
    p.bg = pick({"background", "colors.primary.background", "color0", "colors.normal.black"}, "#1a1b26");
    p.fg = pick({"foreground", "colors.primary.foreground", "color7", "colors.normal.white"}, "#c0caf5");
    p.accent = pick({"accent", "blue", "color4", "colors.normal.blue", "cyan", "color6"}, p.fg);
    p.sw1 = pick({"red", "color1", "colors.normal.red", "bright_red", "color9", "colors.bright.red"}, p.accent);
    p.sw2 = pick({"green", "color2", "colors.normal.green", "bright_green", "color10", "colors.bright.green"}, p.accent);
    p.sw3 = pick({"yellow", "color3", "colors.normal.yellow", "orange", "bright_yellow", "color11", "colors.bright.yellow"}, p.accent);
    p.sw4 = pick({"magenta", "color5", "colors.normal.magenta", "cyan", "color6", "colors.normal.cyan", "blue", "color4", "colors.normal.blue", "icon_mark"}, p.fg);

    std::string raw_mode = to_lower(map_get(tokens, "mode"));
    if (raw_mode == "light" || raw_mode == "dark") {
        p.mode = raw_mode;
    } else {
        bool has_light_file = false;
        for (const auto& d : visited) {
            if (path_exists_follow(d / "light.mode")) {
                has_light_file = true;
                break;
            }
        }
        if (has_light_file) {
            p.mode = "light";
        } else {
            p.mode = (hex_luminance(p.bg) > 0.5) ? "light" : "dark";
        }
    }
    return p;
}

std::unordered_set<std::string> device_tree_compatibles(const SelectorEnv& env) {
    if (env.dt_compat_override.has_value()) return *env.dt_compat_override;
    std::vector<fs::path> sources;
    if (::geteuid() != 0 &&
        (!env_str("OMARCHY_PROC_ROOT").empty() ||
         !env_str("OMARCHY_SYS_ROOT").empty() ||
         !env_str("OMARCHY_IMAGE_ROOT").empty())) {
        if (!env_str("OMARCHY_PROC_ROOT").empty()) {
            sources.push_back(norm_path(fs::path(env_str("OMARCHY_PROC_ROOT"))) / "device-tree/compatible");
        }
        if (!env_str("OMARCHY_SYS_ROOT").empty()) {
            sources.push_back(norm_path(fs::path(env_str("OMARCHY_SYS_ROOT"))) / "firmware/devicetree/base/compatible");
        }
    } else {
        sources = {"/proc/device-tree/compatible", "/sys/firmware/devicetree/base/compatible"};
    }
    for (const auto& src : sources) {
        auto raw = read_file_opt(src);
        if (!raw) continue;
        std::unordered_set<std::string> out;
        size_t i = 0;
        while (i < raw->size()) {
            size_t z = raw->find('\0', i);
            std::string_view seg = (z == std::string::npos)
                ? std::string_view(*raw).substr(i)
                : std::string_view(*raw).substr(i, z - i);
            if (!seg.empty()) out.insert(to_lower(seg));
            if (z == std::string::npos) break;
            i = z + 1;
        }
        return out;
    }
    return {};
}

bool stock_theme_available(const fs::path& theme_dir, const std::unordered_set<std::string>& dt_compat) {
    fs::path hw = theme_dir / "hardware";
    if (!is_reg_file(hw)) return true;
    auto txt = read_file_opt(hw);
    if (!txt) return false;
    for (const auto& line : split_lines(*txt)) {
        std::string w = to_lower(trim(line));
        if (!w.empty() && dt_compat.count(w)) return true;
    }
    return false;
}

std::unordered_map<std::string, std::string> load_cached_theme_previews(const SelectorEnv& env) {
    fs::path pdir = env.theme_selector_cache / "previews";
    std::vector<std::string> all_exts = PREVIEW_IMAGE_EXTS;
    all_exts.insert(all_exts.end(), PREVIEW_VIDEO_EXTS.begin(), PREVIEW_VIDEO_EXTS.end());

    std::unordered_map<std::string, size_t> ext_rank;
    for (size_t i = 0; i < all_exts.size(); ++i) ext_rank[all_exts[i]] = i;

    std::unordered_map<std::string, std::pair<size_t, std::string>> best;
    DIR* dp = ::opendir(pdir.c_str());
    if (dp) {
        while (struct dirent* ent = ::readdir(dp)) {
            std::string name(ent->d_name);
            size_t dot = name.rfind('.');
            if (dot == std::string::npos || dot == 0) continue;
            std::string stem = name.substr(0, dot);
            std::string ext = to_lower(name.substr(dot));
            auto rit = ext_rank.find(ext);
            if (rit == ext_rank.end()) continue;
            fs::path full = pdir / name;
            if (!path_exists_follow(full)) continue; // skip dangling symlinks
            auto bit = best.find(stem);
            if (bit == best.end() || rit->second < bit->second.first) {
                best[stem] = {rit->second, full.string()};
            }
        }
        ::closedir(dp);
    }

    std::unordered_map<std::string, std::string> out;
    for (auto& kv : best) out.emplace(kv.first, std::move(kv.second.second));
    return out;
}

std::unordered_map<std::string, std::pair<std::string, int64_t>> load_cached_theme_thumbs(const SelectorEnv& env) {
    std::unordered_map<std::string, std::pair<std::string, int64_t>> thumbs;
    DIR* dp = ::opendir(env.theme_thumbs_dir.c_str());
    if (!dp) return thumbs;
    while (struct dirent* ent = ::readdir(dp)) {
        std::string name(ent->d_name);
        if (starts_with(name, ".") || !ends_with(name, ".jpg") || name.size() <= 4) continue;
        fs::path full = env.theme_thumbs_dir / name;
        struct stat st{};
        if (::stat(full.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0) {
            thumbs[name.substr(0, name.size() - 4)] = {full.string(), stat_mtime_ns(st)};
        }
    }
    ::closedir(dp);
    return thumbs;
}

std::string find_theme_preview(const std::optional<fs::path>& theme_dir_opt) {
    if (!theme_dir_opt.has_value()) return "";
    const fs::path& theme_dir = *theme_dir_opt;
    DIR* dp = ::opendir(theme_dir.c_str());
    if (!dp) return "";
    std::unordered_map<std::string, std::string> by_lower;
    bool has_bg_dir = false;
    while (struct dirent* ent = ::readdir(dp)) {
        std::string name(ent->d_name);
        if (name == "." || name == "..") continue;
        fs::path full = theme_dir / name;
        struct stat st{};
        if (::stat(full.c_str(), &st) != 0) continue;
        if (S_ISREG(st.st_mode)) {
            by_lower[to_lower(name)] = full.string();
        } else if (name == "backgrounds" && S_ISDIR(st.st_mode)) {
            has_bg_dir = true;
        }
    }
    ::closedir(dp);

    for (const auto& ext : PREVIEW_IMAGE_EXTS) {
        auto it = by_lower.find("preview" + ext);
        if (it != by_lower.end()) return it->second;
    }
    for (const auto& ext : PREVIEW_VIDEO_EXTS) {
        auto it = by_lower.find("preview" + ext);
        if (it != by_lower.end()) return it->second;
    }

    if (has_bg_dir) {
        fs::path bg_dir = theme_dir / "backgrounds";
        std::vector<std::string> bg_files;
        if (DIR* bdp = ::opendir(bg_dir.c_str())) {
            while (struct dirent* ent = ::readdir(bdp)) {
                std::string name(ent->d_name);
                if (name == "." || name == "..") continue;
                fs::path full = bg_dir / name;
                if (is_reg_file(full)) bg_files.push_back(full.string());
            }
            ::closedir(bdp);
        }
        std::sort(bg_files.begin(), bg_files.end());
        std::vector<std::string> bg_exts = THEME_BG_FALLBACK_IMAGE_EXTS;
        bg_exts.insert(bg_exts.end(), PREVIEW_VIDEO_EXTS.begin(), PREVIEW_VIDEO_EXTS.end());
        for (const auto& ext : bg_exts) {
            for (const auto& fpath : bg_files) {
                if (ends_with_ci(fpath, ext)) return fpath;
            }
        }
    }
    return "";
}

struct ThemeEntry {
    std::string id;
    std::string label;
    std::string preview;
    bool active = false;
    bool deletable = false;
    ThemePalette pal;

    JsonValue to_json() const {
        JsonValue o = JsonValue::make_object();
        o.set_field("id", JsonValue::make_str(id));
        o.set_field("label", JsonValue::make_str(label));
        o.set_field("preview", JsonValue::make_str(preview));
        o.set_field("active", JsonValue::make_bool(active));
        o.set_field("deletable", JsonValue::make_bool(deletable));
        o.set_field("mode", JsonValue::make_str(pal.mode));
        o.set_field("bg", JsonValue::make_str(pal.bg));
        o.set_field("fg", JsonValue::make_str(pal.fg));
        o.set_field("accent", JsonValue::make_str(pal.accent));
        o.set_field("sw1", JsonValue::make_str(pal.sw1));
        o.set_field("sw2", JsonValue::make_str(pal.sw2));
        o.set_field("sw3", JsonValue::make_str(pal.sw3));
        o.set_field("sw4", JsonValue::make_str(pal.sw4));
        return o;
    }
};

std::vector<ThemeEntry> list_themes(const SelectorEnv& env, bool use_thumbs = true) {
    std::unordered_set<std::string> user_all;
    std::unordered_set<std::string> user_real_dirs;
    if (DIR* dp = ::opendir(env.user_themes_dir.c_str())) {
        while (struct dirent* ent = ::readdir(dp)) {
            std::string name(ent->d_name);
            if (starts_with(name, ".")) continue;
            fs::path full = env.user_themes_dir / name;
            struct stat st{}, lst{};
            if (::stat(full.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
                user_all.insert(name);
                if (::lstat(full.c_str(), &lst) == 0 && !S_ISLNK(lst.st_mode)) {
                    user_real_dirs.insert(name);
                }
            }
        }
        ::closedir(dp);
    }

    std::unordered_set<std::string> stock_all;
    std::unordered_set<std::string> stock_offered;
    std::optional<std::unordered_set<std::string>> dt_compat;
    if (DIR* dp = ::opendir(env.system_themes_dir.c_str())) {
        while (struct dirent* ent = ::readdir(dp)) {
            std::string name(ent->d_name);
            if (starts_with(name, ".")) continue;
            fs::path full = env.system_themes_dir / name;
            if (!is_dir_follow(full)) continue;
            stock_all.insert(name);
            if (is_reg_file(full / "hardware")) {
                if (!dt_compat.has_value()) {
                    dt_compat = device_tree_compatibles(env);
                }
                if (!stock_theme_available(full, *dt_compat)) continue;
            }
            stock_offered.insert(name);
        }
        ::closedir(dp);
    }

    std::set<std::string> all_ids;
    for (const auto& u : user_all) all_ids.insert(u);
    for (const auto& s : stock_offered) all_ids.insert(s);

    std::string active_name = current_theme_name(env);
    auto cached_previews = load_cached_theme_previews(env);
    auto cached_thumbs = use_thumbs
        ? load_cached_theme_thumbs(env)
        : std::unordered_map<std::string, std::pair<std::string, int64_t>>{};

    std::vector<ThemeEntry> out;
    out.reserve(all_ids.size());

    for (const auto& tid : all_ids) {
        std::optional<fs::path> u_tdir = user_all.count(tid)
            ? std::optional<fs::path>(env.user_themes_dir / tid)
            : std::nullopt;
        std::optional<fs::path> s_tdir = stock_all.count(tid)
            ? std::optional<fs::path>(env.system_themes_dir / tid)
            : std::nullopt;

        std::string preview;
        auto pit = cached_previews.find(tid);
        if (pit != cached_previews.end()) preview = pit->second;
        if (preview.empty()) {
            preview = find_theme_preview(u_tdir);
            if (preview.empty()) preview = find_theme_preview(s_tdir);
        }
        if (!preview.empty() && has_ext_ci(preview, PREVIEW_VIDEO_EXTS)) {
            std::string poster = resolve_video_poster(env, preview);
            if (!poster.empty()) preview = std::move(poster);
        }
        if (use_thumbs && !preview.empty()) {
            auto tit = cached_thumbs.find(tid);
            if (tit != cached_thumbs.end()) {
                struct stat pst{};
                if (::stat(preview.c_str(), &pst) == 0 && tit->second.second >= stat_mtime_ns(pst)) {
                    preview = tit->second.first;
                }
            }
        }

        ThemeEntry te;
        te.id = tid;
        te.label = human_label(tid);
        te.preview = std::move(preview);
        te.active = (tid == active_name);
        te.deletable = (user_real_dirs.count(tid) > 0) && (stock_all.count(tid) == 0);
        te.pal = extract_theme_palette({u_tdir, s_tdir});
        out.push_back(std::move(te));
    }
    return out;
}

std::string format_themes_tsv(const SelectorEnv& env, const std::vector<ThemeEntry>* themes_opt = nullptr) {
    std::vector<ThemeEntry> local_themes;
    if (!themes_opt) {
        local_themes = list_themes(env);
        themes_opt = &local_themes;
    }
    std::string out;
    for (size_t i = 0; i < themes_opt->size(); ++i) {
        const auto& t = (*themes_opt)[i];
        if (i > 0) out.push_back('\n');
        out.append(clean_tsv(t.id)); out.push_back('\t');
        out.append(clean_tsv(t.label)); out.push_back('\t');
        out.append(clean_tsv(t.preview)); out.push_back('\t');
        out.append(t.active ? "1" : "0"); out.push_back('\t');
        out.append(t.deletable ? "1" : "0"); out.push_back('\t');
        out.append(clean_tsv(t.pal.mode)); out.push_back('\t');
        out.append(clean_tsv(t.pal.bg)); out.push_back('\t');
        out.append(clean_tsv(t.pal.fg)); out.push_back('\t');
        out.append(clean_tsv(t.pal.accent)); out.push_back('\t');
        out.append(clean_tsv(t.pal.sw1)); out.push_back('\t');
        out.append(clean_tsv(t.pal.sw2)); out.push_back('\t');
        out.append(clean_tsv(t.pal.sw3)); out.push_back('\t');
        out.append(clean_tsv(t.pal.sw4));
    }
    return out;
}

const ThemeEntry* match_theme_by_name(const std::vector<ThemeEntry>& themes, const std::string& name) {
    for (const auto& t : themes) {
        if (t.id == name) return &t;
    }
    std::string lowered = to_lower(trim(name));
    for (const auto& t : themes) {
        if (to_lower(t.label) == lowered) return &t;
    }
    return nullptr;
}

// "off" in theme-background: a theme picked here leaves the background alone.
bool theme_changes_background(const SelectorEnv& env) {
    auto txt = read_file_opt(env.config / "theme-background");
    return !txt || trim(*txt) != "off";
}

void apply_theme(const SelectorEnv& env, const std::string& name, bool change_background) {
    auto themes = list_themes(env);
    const ThemeEntry* hit = match_theme_by_name(themes, name);
    if (!hit) throw SelectorError("unknown theme: " + name);
    if (!change_background) {
        run_cmd({env.ambient, "theme-set", "--keep-background", hit->id});
        return;
    }
    if (path_exists_follow(env.state_dir / "ambient")) {
        spawn_and_wait({env.ambient, "stop"}, false, true, true);
    }
    run_cmd({env.ambient, "theme-set", hit->id});
}

void delete_theme(const SelectorEnv& env, const std::string& name) {
    if (name.empty() || name[0] == '.' ||
        name.find('/') != std::string::npos ||
        name.find('\\') != std::string::npos) {
        throw SelectorError("invalid theme: " + name);
    }
    auto themes = list_themes(env);
    const ThemeEntry* hit = match_theme_by_name(themes, name);
    if (!hit) throw SelectorError("unknown theme: " + name);
    if (!hit->deletable) {
        throw SelectorError("theme '" + hit->id + "' comes with Omarchy or is linked and cannot be removed");
    }
    std::string tid = hit->id;
    fs::path pdir = env.theme_selector_cache / "previews";
    if (DIR* dp = ::opendir(pdir.c_str())) {
        while (struct dirent* ent = ::readdir(dp)) {
            std::string ename(ent->d_name);
            size_t dot = ename.rfind('.');
            if (dot != std::string::npos && dot > 0 && ename.substr(0, dot) == tid) {
                unlink_quiet(pdir / ename);
            }
        }
        ::closedir(dp);
    }
    unlink_quiet(env.theme_thumbs_dir / (tid + ".jpg"));
    unlink_quiet(env.cache / "snapshot-themes.tsv");
    run_cmd({"omarchy-theme-remove", tid});
}

// -----------------------------------------------------------------------------
// Tuning & Active State
// -----------------------------------------------------------------------------

fs::path resolution_conf(const SelectorEnv& env, const std::string& source) {
    return env.config / (source + ".conf");
}

std::optional<std::string> conf_key(std::string_view line) {
    size_t eq = line.find('=');
    if (eq == std::string_view::npos) return std::nullopt;
    return trim(line.substr(0, eq));
}

std::string conf_value(SelectorEnv& env, const std::string& source, const std::string& key) {
    auto it = env.raw_conf_lines_cache.find(source);
    if (it == env.raw_conf_lines_cache.end()) {
        fs::path p = resolution_conf(env, source);
        auto txt = read_file_opt(p);
        std::vector<std::string> lines = txt ? split_lines(*txt) : std::vector<std::string>{};
        it = env.raw_conf_lines_cache.emplace(source, std::move(lines)).first;
    }
    std::string last;
    for (const auto& l : it->second) {
        auto ck = conf_key(l);
        if (ck && *ck == key) {
            size_t eq = l.find('=');
            last = trim(std::string_view(l).substr(eq + 1));
        }
    }
    return last;
}

void set_conf_value(SelectorEnv& env, const std::string& source, const std::string& key, const std::string& value) {
    fs::path p = resolution_conf(env, source);
    auto txt = read_file_opt(p);
    std::vector<std::string> lines = txt ? split_lines(*txt) : std::vector<std::string>{};
    std::vector<std::string> kept;
    kept.reserve(lines.size() + 1);
    for (const auto& l : lines) {
        auto ck = conf_key(l);
        if (!ck || *ck != key) kept.push_back(l);
    }
    if (!value.empty()) {
        kept.push_back(key + "=" + value);
    }
    if (!kept.empty()) {
        std::string content;
        for (const auto& l : kept) {
            content.append(l);
            content.push_back('\n');
        }
        write_file_text(p, content);
    } else {
        unlink_quiet(p);
    }
    env.raw_conf_lines_cache.erase(source);
    env.user_conf_cache.erase(source);
    env.dir_cache.erase(norm_path(env.config).string());
}

int resolution_steps(SelectorEnv& env, const std::string& source) {
    std::string val = conf_value(env, source, "resolution");
    if (!starts_with(val, "auto")) return 0;
    return try_parse_int(std::string_view(val).substr(4)).value_or(0);
}

void set_resolution_steps(SelectorEnv& env, const std::string& source, int steps) {
    std::string val;
    if (steps != 0) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "auto%+d", steps);
        val = buf;
    }
    set_conf_value(env, source, "resolution", val);
}

std::optional<int> parse_fps(std::string_view value) {
    if (value == "auto") return AUTO_FPS;
    if (value.empty()) return std::nullopt;
    for (char c : value) {
        if (c < '0' || c > '9') return std::nullopt;
    }
    auto n = try_parse_int(value);
    if (n && *n >= MIN_FPS && *n <= MAX_FPS) return *n;
    return std::nullopt;
}

int default_fps(SelectorEnv& env, const std::string& source) {
    auto base = scene_settings(env, source, false);
    auto it = base.find("fps");
    if (it == base.end()) return MIN_FPS;
    return parse_fps(it->second).value_or(MIN_FPS);
}

int fps_limit(SelectorEnv& env, const std::string& source) {
    auto parsed = parse_fps(conf_value(env, source, "fps"));
    return parsed.has_value() ? *parsed : default_fps(env, source);
}

void set_fps_limit(SelectorEnv& env, const std::string& source, int fps) {
    std::string val;
    if (fps != default_fps(env, source)) {
        val = (fps == AUTO_FPS) ? "auto" : std::to_string(fps);
    }
    set_conf_value(env, source, "fps", val);
}

std::string scene_name(SelectorEnv& env, const std::string& source) {
    auto it = env.scene_name_cache.find(source);
    if (it != env.scene_name_cache.end()) return it->second;

    std::optional<fs::path> run_path;
    auto where = locate(env, source);
    if (where && !where->second) {
        if (dir_listing(env, where->first).files.count("run")) {
            run_path = where->first / "run";
        }
    } else {
        fs::path cdir = env.config / "sources" / source;
        if (dir_listing(env, cdir).files.count("run")) {
            run_path = cdir / "run";
        }
    }

    std::string res;
    if (run_path.has_value()) {
        auto txt = read_file_opt(*run_path);
        if (txt) {
            auto words = split_ws(*txt);
            for (size_t i = 0; i + 1 < words.size(); ++i) {
                if (words[i] == "--neon-scene") {
                    res = words[i + 1];
                    break;
                }
            }
            if (res.empty()) {
                for (const char* kind : {"eye", "matrix", "tunnel"}) {
                    std::string flag = std::string("--interactive-") + kind;
                    if (contains_str(words, flag)) {
                        res = std::string("interactive-") + kind;
                        break;
                    }
                }
            }
        }
    }
    env.scene_name_cache.emplace(source, res);
    return res;
}

std::array<int, 2> learned(SelectorEnv& env, const std::string& source) {
    if (is_web(env, source)) {
        std::string wname = source + ".json";
        if (!dir_listing(env, env.web_cache).files.count(wname)) {
            return {0, 0};
        }
        auto txt = read_file_opt(env.web_cache / wname);
        int fps = 0;
        if (txt) {
            auto j = json_parse_opt(*txt);
            if (j && j->is_object()) {
                const JsonValue* fv = j->find("fps");
                if (fv) fps = static_cast<int>(fv->as_int_or(0));
            }
        }
        return {std::max(0, fps), 0};
    }

    const auto& lfiles = dir_listing(env, env.layer_cache).files;
    if (!env.has_layer_learned_cached.has_value()) {
        bool any = false;
        for (const auto& n : lfiles) {
            if (starts_with(n, "fps-") || starts_with(n, "density-")) {
                any = true;
                break;
            }
        }
        env.has_layer_learned_cached = any;
    }
    if (!*env.has_layer_learned_cached) return {0, 0};

    std::string sc = scene_name(env, source);
    if (sc.empty()) return {0, 0};

    auto read_metric = [&](const char* kind) -> int {
        std::string fname = std::string(kind) + "-" + sc;
        if (!lfiles.count(fname)) return 0;
        auto txt = read_file_opt(env.layer_cache / fname);
        if (!txt) return 0;
        std::string s = trim(*txt);
        if (s.empty()) return 0;
        try {
            size_t idx = 0;
            double d = std::stod(s, &idx);
            if (idx != s.size()) return 0;
            return static_cast<int>(d);
        } catch (...) {
            return 0;
        }
    };

    int l_fps = read_metric("fps");
    int l_dens = std::max(0, std::min(read_metric("density"), MAX_LEARNED_DENSITY));
    return {l_fps, l_dens};
}

ChoiceItem catalog_item(SelectorEnv& env, const std::string& item_id) {
    for (const auto& i : choices(env, "screensaver")) {
        if (i.id == item_id) return i;
    }
    throw SelectorError("unknown ASCII effect");
}

void apply_item(const SelectorEnv& env, const std::string& category, const ChoiceItem& item) {
    if (category == "theme") {
        if (!is_reg_file(item.path)) throw SelectorError("background no longer available");
        run_cmd({env.ambient, "set-background", item.path});
    } else if (category == "images") {
        if (!is_reg_file(item.path)) throw SelectorError("background no longer available");
        run_cmd({env.ambient, "set-background", item.path}, {{"OMARCHY_AMBIENT_NO_LOOP", "1"}});
    } else if (category == "videos") {
        if (!is_reg_file(item.path)) throw SelectorError("background no longer available");
        run_cmd({env.ambient, "set-background", item.path});
    } else {
        run_cmd({env.ambient, "start", item.source, item.choice});
    }
}

void remember_for_undo(const SelectorEnv& env, const std::string& source) {
    JsonValue undo = JsonValue::make_object();
    bool loaded = false;
    if (is_reg_file(env.resolution_undo)) {
        auto txt = read_file_opt(env.resolution_undo);
        if (txt) {
            auto j = json_parse_opt(*txt);
            if (j && j->is_object()) {
                undo = std::move(*j);
                loaded = true;
            }
        }
    }
    if (!loaded) {
        undo.set_field("status", JsonValue::make_str(capture_cmd({env.ambient, "status"})));
        undo.set_field("confs", JsonValue::make_object());
    }
    JsonValue confs = JsonValue::make_object();
    if (const JsonValue* existing = undo.find("confs"); existing && existing->is_object()) {
        confs = *existing;
    }
    if (!confs.find(source)) {
        fs::path p = resolution_conf(env, source);
        if (is_reg_file(p)) {
            auto txt = read_file_opt(p);
            confs.set_field(source, txt ? JsonValue::make_str(*txt) : JsonValue::make_null());
        } else {
            confs.set_field(source, JsonValue::make_null());
        }
    }
    undo.set_field("confs", std::move(confs));
    ensure_dirs(env.cache);
    write_file_text(env.resolution_undo, json_dump(undo));
}

void store_tuning(SelectorEnv& env, const ChoiceItem& item, int steps, int fps) {
    int clamped_steps = std::max(-MAX_RESOLUTION_STEPS, std::min(MAX_RESOLUTION_STEPS, steps));
    int clamped_fps = (fps == AUTO_FPS) ? AUTO_FPS : std::max(MIN_FPS, std::min(MAX_FPS, fps));
    set_resolution_steps(env, item.source, clamped_steps);
    set_fps_limit(env, item.source, clamped_fps);
}

void tune(SelectorEnv& env, const ChoiceItem& item, int steps, int fps) {
    remember_for_undo(env, item.source);
    store_tuning(env, item, steps, fps);
    if (!for_screensaver(env)) {
        apply_item(env, "screensaver", item);
    }
}

void revert_tuning(SelectorEnv& env) {
    if (!path_exists_follow(env.resolution_undo)) return;
    auto txt = read_file_opt(env.resolution_undo);
    unlink_quiet(env.resolution_undo);
    if (!txt) return;
    auto undo = json_parse_opt(*txt);
    if (!undo || !undo->is_object()) return;

    if (const JsonValue* confs = undo->find("confs"); confs && confs->is_object()) {
        for (const auto& kv : confs->obj_val) {
            fs::path p = resolution_conf(env, kv.first);
            if (kv.second.is_null()) {
                unlink_quiet(p);
            } else if (kv.second.is_string()) {
                write_file_text(p, kv.second.s_val);
            }
        }
    }
    env.clear_caches();
    if (for_screensaver(env)) return;

    auto [s0, s1] = split_first_ws(undo->get_str("status"));
    if (s0.empty() || s0 == "none") {
        run_cmd({env.ambient, "stop"});
    } else {
        run_cmd({env.ambient, "start", s0, s1});
    }
}

void toggle_fps_counter(const SelectorEnv& env) {
    if (path_exists_follow(env.fps_counter)) {
        unlink_quiet(env.fps_counter);
    } else {
        touch_file(env.fps_counter);
    }
}

bool energy_saver_enabled(const SelectorEnv& env) {
    auto txt = read_file_opt(env.config / "energy-saver");
    if (!txt) return true;
    std::string v = to_lower(trim(*txt));
    return !(v == "off" || v == "0" || v == "false" || v == "no");
}

bool freeze_enabled(const SelectorEnv& env) {
    auto txt = read_file_opt(env.config / "freeze");
    if (!txt) return false;
    std::string v = to_lower(trim(*txt));
    return v == "on" || v == "1" || v == "true" || v == "yes";
}

std::string quality_choice(const SelectorEnv& env) {
    auto txt = read_file_opt(env.config / "quality");
    std::string v = txt ? to_lower(trim(*txt)) : "";
    return v == "high" || v == "medium" || v == "low" ? v : "auto";
}

void open_carousel(const SelectorEnv& env, const std::string& method = "toggle", const std::string& arg = "") {
    // Probe without `-q` (and capture stdout so version isn't printed):
    // `omarchy-shell -q` exits 0 even on "Target not found.", which would
    // make auto-enable unreachable on fresh package installs.
    bool loaded = !trim(capture_cmd({"omarchy-shell", PLUGIN_ID, "version"})).empty();
    if (!loaded) {
        run_cmd({env.ambient, "selector", "enable"});
    }
    std::vector<std::string> cmd = {"omarchy-shell", PLUGIN_ID, method};
    if (!arg.empty() || method == "openBackgrounds" || method == "openScreensaver") {
        cmd.push_back(arg);
    }
    run_cmd(cmd);
}

std::string active_category(SelectorEnv& env) {
    auto [source, _] = split_first_ws(capture_cmd({env.ambient, "status"}));
    if (source.empty()) source = "none";
    if (source == "amiga") return "amiga";
    if (source == "vibes") return "vibes";
    if (source == "screensaver" || source == "ttfx") return "background";
    for (const auto& i : choices(env, "screensaver")) {
        if (i.source == source) return "background";
    }
    return "theme";
}

std::string current_tab_for(SelectorEnv& env, bool screensaver_target) {
    if (screensaver_target) {
        std::string source = trim(capture_cmd({env.ambient, "screensaver", "--get"}));
        if (source.empty() || source == "text" || source == "ttfx" || source == "screensaver") {
            return "animated";
        }
        if (source == "amiga") return "amiga";
        if (source == "vibes") return "vibes";
        if (source == "video") return "videos";
        if (is_qml_scene(env, source)) return "native";
        if (is_gl_scene(env, source)) return "animated";
        if (is_parallax_scene(env, source)) return "parallax";
        if (is_web(env, source)) return "web";
        return "animated";
    }

    auto [source, _] = split_first_ws(capture_cmd({env.ambient, "status"}));
    if (source.empty()) source = "none";
    if (source == "video") return "videos";
    if (source == "amiga") return "amiga";
    if (source == "vibes") return "vibes";
    if (source == "screensaver" || source == "ttfx") return "animated";
    if (!source.empty() && source != "none") {
        const JsonValue& cat = load_catalog_json(env);
        for (const auto& entry : cat.arr_val) {
            if (entry.get_str("source") == source) return "animated";
        }
        if (is_qml_scene(env, source)) return "native";
        if (is_gl_scene(env, source)) return "animated";
        if (is_parallax_scene(env, source)) return "parallax";
        if (is_web(env, source)) return "web";
        return "animated";
    }

    fs::path cur_bg = env.state_dir / "current/background";
    if (!path_exists_follow(cur_bg)) cur_bg = env.omarchy_config / "current/background";
    if (path_exists_follow(cur_bg)) {
        auto rp = realpath_opt(cur_bg);
        if (rp && has_ext_ci(*rp, VIDEO_EXTS)) {
            return "videos";
        }
    }
    return "images";
}

std::string current_tab(SelectorEnv& env) {
    return current_tab_for(env, for_screensaver(env));
}

std::string current_choice_for(const SelectorEnv& env, bool screensaver_target) {
    if (screensaver_target) {
        std::string sc = trim(capture_cmd({env.ambient, "screensaver", "--get"}));
        auto cl = conf_lines(env.config / "screensaver.conf");
        std::string ch = trim(map_get(cl, "choice"));
        if ((sc == "ttfx" || sc == "screensaver") && !ch.empty()) {
            return starts_with(ch, "fx:") ? ch.substr(3) : ch;
        }
        if (sc == "vibes" && !ch.empty()) return "vibes:" + ch;
        if (sc == "amiga" && !ch.empty()) return ch;
        if (sc == "video" && !ch.empty()) {
            if (path_exists_follow(ch)) {
                auto rp = realpath_opt(ch);
                if (rp) return *rp;
            }
            return ch;
        }
        return sc;
    }
    auto [source, raw_choice] = split_first_ws(capture_cmd({env.ambient, "status"}));
    if (source.empty()) source = "none";
    std::string choice = trim(raw_choice);
    if (starts_with(choice, "fx:")) return choice.substr(3);
    if ((source == "ttfx" || source == "screensaver") && !choice.empty()) return choice;
    if (source == "video" && !choice.empty()) {
        if (path_exists_follow(choice)) {
            auto rp = realpath_opt(choice);
            if (rp) return *rp;
        }
        return choice;
    }
    if (source == "amiga" && !choice.empty()) return choice;
    if (source == "vibes" && !choice.empty()) return "vibes:" + choice;
    if (source.empty() || source == "none") {
        fs::path cur_bg = env.state_dir / "current/background";
        if (!path_exists_follow(cur_bg)) cur_bg = env.omarchy_config / "current/background";
        if (path_exists_follow(cur_bg)) {
            auto rp = realpath_opt(cur_bg);
            if (rp) return *rp;
        }
        return "none";
    }
    return source;
}

std::string current_choice_value(const SelectorEnv& env) {
    return current_choice_for(env, for_screensaver(env));
}

std::string format_preview_list_11(SelectorEnv& env, const std::string& category) {
    std::unordered_map<std::string, std::array<std::string, 4>> tuning_cache;
    auto tuning_fields = [&](const std::string& source) -> std::array<std::string, 4> {
        if (source.empty()) return {"0", "0", "0", "0"};
        auto it = tuning_cache.find(source);
        if (it != tuning_cache.end()) return it->second;
        auto lrn = learned(env, source);
        std::array<std::string, 4> tf = {
            std::to_string(resolution_steps(env, source)),
            std::to_string(fps_limit(env, source)),
            std::to_string(lrn[0]),
            std::to_string(lrn[1])
        };
        tuning_cache.emplace(source, tf);
        return tf;
    };

    auto items = choices(env, category);
    std::string out;
    for (size_t idx = 0; idx < items.size(); ++idx) {
        const auto& item = items[idx];
        if (idx > 0) out.push_back('\n');
        bool tunable = (item.kind == "parallax" || item.kind == "gl" ||
                        item.kind == "audio" || item.kind == "web");
        auto tf = tunable ? tuning_fields(item.source) : std::array<std::string, 4>{"0", "0", "0", "0"};
        std::string raw_applied = clean_tsv(item.has_applied ? item.applied : item.id);
        std::string low_app = to_lower(raw_applied);
        std::string applied_col = (low_app == "1" || low_app == "true" || low_app == "yes" || low_app == "on")
            ? ""
            : raw_applied;
        std::string cat_col = item.category.empty() ? category : item.category;

        out.append(clean_tsv(item.kind)); out.push_back('\t');
        out.append(clean_tsv(item.id)); out.push_back('\t');
        out.append(clean_tsv(item.label)); out.push_back('\t');
        out.append(clean_tsv(item.poster)); out.push_back('\t');
        out.append(clean_tsv(item.media)); out.push_back('\t');
        out.append(applied_col); out.push_back('\t');
        out.append(tf[0]); out.push_back('\t');
        out.append(tf[1]); out.push_back('\t');
        out.append(tf[2]); out.push_back('\t');
        out.append(tf[3]); out.push_back('\t');
        out.append(clean_tsv(cat_col));
    }
    return out;
}

void apply_category_item(
    SelectorEnv& env,
    const std::string& category,
    const std::string& item_id,
    std::optional<std::pair<int, int>> tuning = std::nullopt,
    std::optional<bool> explicit_screensaver = std::nullopt)
{
    bool as_screensaver = explicit_screensaver.has_value() ? *explicit_screensaver : for_screensaver(env);
    unlink_quiet(env.resolution_undo);
    if (category == "images" || category == "image") {
        if (as_screensaver) {
            throw SelectorError("still images cannot be set as a live screensaver");
        }
        ChoiceItem it; it.path = item_id;
        apply_item(env, "images", it);
        return;
    }
    if (category == "videos" || category == "video") {
        if (as_screensaver) {
            if (!explicit_screensaver.has_value()) unlink_quiet(env.target);
            run_cmd({env.ambient, "screensaver", "--set", "video", item_id});
            return;
        }
        ChoiceItem it; it.path = item_id;
        apply_item(env, "videos", it);
        return;
    }
    if (category != "native" && category != "parallax" && category != "animated" &&
        category != "web" && category != "amiga" && category != "vibes" && category != "all") {
        throw SelectorError("unknown category: " + category);
    }
    auto list = choices(env, category);
    const ChoiceItem* hit = nullptr;
    for (const auto& i : list) {
        if (i.id == item_id) { hit = &i; break; }
    }
    if (!hit) {
        throw SelectorError("unknown " + category + " item: " + item_id);
    }
    if (hit->kind == "image") {
        if (as_screensaver) {
            throw SelectorError("still images cannot be set as a live screensaver");
        }
        ChoiceItem it; it.path = hit->id;
        apply_item(env, "images", it);
        return;
    }
    if (hit->kind == "video") {
        if (as_screensaver) {
            if (!explicit_screensaver.has_value()) unlink_quiet(env.target);
            run_cmd({env.ambient, "screensaver", "--set", "video", hit->id});
            return;
        }
        ChoiceItem it; it.path = hit->id;
        apply_item(env, "videos", it);
        return;
    }
    if (tuning.has_value() &&
        (hit->kind == "gl" || hit->kind == "audio" || hit->kind == "parallax" || hit->kind == "web")) {
        store_tuning(env, *hit, tuning->first, tuning->second);
    }
    if (as_screensaver) {
        if (!explicit_screensaver.has_value()) unlink_quiet(env.target);
        run_cmd({env.ambient, "screensaver", "--set", hit->source, hit->choice});
    } else {
        apply_item(env, "screensaver", *hit);
    }
}

void test_category_item(SelectorEnv& env, const std::string& category, const std::string& item_id) {
    if (category == "images" || category == "image") return;
    if (category == "videos" || category == "video") {
        exec_replace({env.ambient, "screensaver", "video", item_id});
    }
    if (category != "native" && category != "parallax" && category != "animated" &&
        category != "web" && category != "amiga" && category != "vibes" && category != "all") {
        throw SelectorError("unknown category: " + category);
    }
    auto list = choices(env, category);
    const ChoiceItem* hit = nullptr;
    for (const auto& i : list) {
        if (i.id == item_id) { hit = &i; break; }
    }
    if (!hit || hit->kind == "image") return;
    if (hit->kind == "video") {
        exec_replace({env.ambient, "screensaver", "video", hit->id});
    }
    if (hit->choice.empty()) {
        exec_replace({env.ambient, "screensaver", hit->source});
    }
    exec_replace({env.ambient, "screensaver", hit->source, hit->choice});
}

void test_configured_screensaver(const SelectorEnv& env) {
    fs::path launcher = env.data / "omarchy/omarchy-launch-screensaver";
    if (is_reg_file(launcher) && ::access(launcher.c_str(), X_OK) == 0) {
        exec_replace({launcher.string(), "force"});
    }
    std::string sc = trim(capture_cmd({env.ambient, "screensaver", "--get"}));
    if (sc.empty() || sc == "text") {
        exec_replace({"omarchy-launch-screensaver", "force"});
    }
    exec_replace({env.ambient, "screensaver"});
}

// -----------------------------------------------------------------------------
// Tier 2 Parallel Poster Cache & Snapshots
// -----------------------------------------------------------------------------

long long mem_total_kb(const SelectorEnv& env) {
    auto txt = read_file_opt(env.meminfo_path);
    if (!txt) return 0;
    for (const auto& line : split_lines(*txt)) {
        auto parts = split_ws(line);
        if (parts.size() >= 2 && parts[0] == "MemTotal:") {
            bool all_digits = !parts[1].empty();
            for (char c : parts[1]) {
                if (c < '0' || c > '9') { all_digits = false; break; }
            }
            if (all_digits) {
                try { return std::stoll(parts[1]); } catch (...) {}
            }
        }
    }
    return 0;
}

int poster_worker_concurrency(const SelectorEnv& env) {
    return (mem_total_kb(env) <= LOW_MEM_THRESHOLD_KB) ? 1 : 2;
}

struct ThemeThumbSpec {
    int w;
    int h;
    int quality;
    std::string ffq;
};

ThemeThumbSpec theme_thumb_spec(const SelectorEnv& env) {
    long long kb = mem_total_kb(env);
    if (kb > 0 && kb <= LOW_MEM_THRESHOLD_KB) {
        return {THEME_THUMB_W, THEME_THUMB_H, THEME_THUMB_QUALITY, "5"};
    }
    return {THEME_THUMB_HIDPI_W, THEME_THUMB_HIDPI_H, THEME_THUMB_HIDPI_QUALITY, "3"};
}

void lower_process_priority() {
    if (::nice(19) == -1) {
        // Ignore permission/OS error.
    }
}

std::string extract_single_video_poster(const SelectorEnv& env, const std::string& video_id, size_t worker_seq) {
    fs::path dest;
    try {
        dest = video_poster_cache_path(env, video_id);
    } catch (...) {
        return "";
    }
    struct stat dst{};
    if (::stat(dest.c_str(), &dst) == 0 && S_ISREG(dst.st_mode) && dst.st_size > 0) {
        return dest.string();
    }
    fs::path failed = dest.string() + ".failed";
    if (path_exists_follow(failed)) return "";

    std::string thumb_bin = which_bin("ffmpegthumbnailer");
    std::string ffmpeg_bin = thumb_bin.empty() ? which_bin("ffmpeg") : "";
    if (thumb_bin.empty() && ffmpeg_bin.empty()) {
        return "";
    }

    ensure_dirs(path_parent(dest));
    fs::path tmp = path_parent(dest) /
        ("." + path_stem(dest) + "." + std::to_string(::getpid()) + "." + std::to_string(worker_seq) + ".jpg");

    bool timed_out = false;
    if (!thumb_bin.empty()) {
        run_cmd_timeout({thumb_bin, "-i", video_id, "-o", tmp.string(), "-s", "768", "-q", "8"}, 15000, timed_out);
    } else if (!ffmpeg_bin.empty()) {
        for (const char* seek : {"0.5", "0"}) {
            bool to = false;
            run_cmd_timeout({
                ffmpeg_bin, "-hide_banner", "-loglevel", "error", "-y", "-threads", "1",
                "-ss", seek, "-i", video_id, "-frames:v", "1",
                "-vf", "scale='min(768,iw)':-2", "-q:v", "5", tmp.string()
            }, 15000, to);
            if (to) { timed_out = true; break; }
            struct stat tst{};
            if (::stat(tmp.c_str(), &tst) == 0 && S_ISREG(tst.st_mode) && tst.st_size > 0) {
                break;
            }
        }
    }

    struct stat tst{};
    if (::stat(tmp.c_str(), &tst) == 0 && S_ISREG(tst.st_mode) && tst.st_size > 0) {
        if (::rename(tmp.c_str(), dest.c_str()) == 0) {
            return dest.string();
        }
    }
    unlink_quiet(tmp);
    if (!timed_out) {
        touch_file(failed);
    }
    return "";
}

struct PendingThemeThumb {
    std::string tid;
    std::string src;
    int64_t src_mtime_ns;
    fs::path dest;
};

std::string generate_single_theme_thumb(
    const SelectorEnv& env,
    const PendingThemeThumb& item,
    const std::string& ffmpeg_bin,
    const std::string& vips_bin,
    const std::string& magick_bin,
    size_t worker_seq)
{
    struct stat dst{};
    if (::stat(item.dest.c_str(), &dst) == 0 &&
        S_ISREG(dst.st_mode) &&
        dst.st_size > 0 &&
        stat_mtime_ns(dst) >= item.src_mtime_ns) {
        return "";
    }

    ThemeThumbSpec spec = theme_thumb_spec(env);
    ensure_dirs(path_parent(item.dest));
    fs::path tmp = path_parent(item.dest) /
        ("." + path_name(item.dest) + "." + std::to_string(::getpid()) + "." + std::to_string(worker_seq) + ".tmp");

    bool is_vid = has_ext_ci(item.src, PREVIEW_VIDEO_EXTS);
    bool wrote = false;

    if (!ffmpeg_bin.empty()) {
        std::string vf = "scale=" + std::to_string(spec.w) + ":" + std::to_string(spec.h) +
                         ":force_original_aspect_ratio=increase,crop=" +
                         std::to_string(spec.w) + ":" + std::to_string(spec.h) +
                         ":exact=1,format=yuvj420p";
        bool timed_out = false;
        run_cmd_timeout({
            ffmpeg_bin, "-hide_banner", "-loglevel", "error", "-y", "-threads", "1",
            "-i", item.src, "-frames:v", "1", "-vf", vf,
            "-f", "image2", "-c:v", "mjpeg", "-q:v", spec.ffq, tmp.string()
        }, 15000, timed_out);
        struct stat tst{};
        if (::stat(tmp.c_str(), &tst) == 0 && S_ISREG(tst.st_mode) && tst.st_size > 0) {
            wrote = true;
        }
    }

    if (!wrote && !is_vid && !vips_bin.empty()) {
        fs::path tmp_jpg = tmp.string() + ".jpg";
        bool timed_out = false;
        run_cmd_timeout({
            vips_bin, item.src,
            "-s", std::to_string(spec.w) + "x" + std::to_string(spec.h),
            "-c", "centre",
            "-o", tmp_jpg.string() + "[Q=" + std::to_string(spec.quality) + ",strip]"
        }, 15000, timed_out);
        struct stat tst{};
        if (::stat(tmp_jpg.c_str(), &tst) == 0 && S_ISREG(tst.st_mode) && tst.st_size > 0) {
            if (::rename(tmp_jpg.c_str(), tmp.c_str()) == 0) wrote = true;
            else unlink_quiet(tmp_jpg);
        } else {
            unlink_quiet(tmp_jpg);
        }
    }

    if (!wrote && !is_vid && !magick_bin.empty()) {
        std::string dims = std::to_string(spec.w) + "x" + std::to_string(spec.h);
        bool timed_out = false;
        run_cmd_timeout({
            magick_bin, item.src + "[0]",
            "-background", "#1a1b26", "-alpha", "remove", "-alpha", "off",
            "-resize", dims + "^", "-gravity", "center", "-extent", dims,
            "-quality", std::to_string(spec.quality), "jpeg:" + tmp.string()
        }, 15000, timed_out);
    }

    struct stat tst{};
    if (::stat(tmp.c_str(), &tst) == 0 && S_ISREG(tst.st_mode) && tst.st_size > 0) {
        if (stat_mtime_ns(tst) < item.src_mtime_ns) {
            struct timespec times[2];
            times[0].tv_sec = static_cast<time_t>(item.src_mtime_ns / 1000000000LL);
            times[0].tv_nsec = static_cast<long>(item.src_mtime_ns % 1000000000LL);
            times[1] = times[0];
            ::utimensat(AT_FDCWD, tmp.c_str(), times, 0);
        }
        if (::rename(tmp.c_str(), item.dest.c_str()) == 0) {
            return item.dest.string();
        }
    }
    unlink_quiet(tmp);
    return "";
}

int cache_theme_thumbs(const SelectorEnv& env, bool emit) {
    auto existing = load_cached_theme_thumbs(env);
    std::vector<PendingThemeThumb> pending;
    for (const auto& t : list_themes(env, false)) {
        if (t.preview.empty()) continue;
        struct stat sst{};
        if (::stat(t.preview.c_str(), &sst) != 0) continue;
        int64_t smtime = stat_mtime_ns(sst);
        auto it = existing.find(t.id);
        if (it != existing.end() && it->second.second >= smtime) continue;
        pending.push_back({t.id, t.preview, smtime, env.theme_thumbs_dir / (t.id + ".jpg")});
    }
    if (pending.empty()) return 0;

    std::string ffmpeg_bin = which_bin("ffmpeg");
    std::string vips_bin = which_bin("vipsthumbnail");
    std::string magick_bin = which_bin("magick");
    if (magick_bin.empty()) magick_bin = which_bin("convert");
    if (ffmpeg_bin.empty() && vips_bin.empty() && magick_bin.empty()) return 0;

    lower_process_priority();

    int workers = poster_worker_concurrency(env);
    std::atomic<size_t> next_idx{0};
    std::atomic<int> generated{0};
    std::mutex out_mu;

    auto worker_fn = [&]() {
        while (true) {
            size_t idx = next_idx.fetch_add(1);
            if (idx >= pending.size()) break;
            const auto& item = pending[idx];
            std::string thumb = generate_single_theme_thumb(env, item, ffmpeg_bin, vips_bin, magick_bin, idx);
            if (!thumb.empty()) {
                generated.fetch_add(1);
                if (emit) {
                    std::lock_guard<std::mutex> lk(out_mu);
                    std::cout << item.tid << '\t' << thumb << std::endl;
                }
            }
        }
    };

    if (workers <= 1 || pending.size() == 1) {
        worker_fn();
    } else {
        std::vector<std::thread> pool;
        pool.reserve(static_cast<size_t>(workers));
        for (int w = 0; w < workers; ++w) pool.emplace_back(worker_fn);
        for (auto& th : pool) th.join();
    }

    int gen = generated.load();
    if (gen > 0 && emit && is_reg_file(env.cache / "snapshot-themes.tsv")) {
        std::string th_tsv = format_themes_tsv(env);
        atomic_write_text(env.cache / "snapshot-themes.tsv", th_tsv.empty() ? "" : (th_tsv + "\n"));
    }
    return gen;
}

void cache_video_posters(SelectorEnv& env) {
    lower_process_priority();
    std::vector<std::string> pending;
    for (const auto& i : choices(env, "videos")) {
        if (i.poster.empty()) pending.push_back(i.id);
    }
    if (pending.empty()) return;

    int workers = poster_worker_concurrency(env);
    std::atomic<size_t> next_idx{0};
    std::mutex out_mu;

    auto worker_fn = [&]() {
        while (true) {
            size_t idx = next_idx.fetch_add(1);
            if (idx >= pending.size()) break;
            const std::string& vid = pending[idx];
            std::string poster = extract_single_video_poster(env, vid, idx);
            if (!poster.empty()) {
                std::lock_guard<std::mutex> lk(out_mu);
                std::cout << vid << '\t' << poster << std::endl;
            }
        }
    };

    if (workers <= 1 || pending.size() == 1) {
        worker_fn();
    } else {
        std::vector<std::thread> pool;
        pool.reserve(static_cast<size_t>(workers));
        for (int w = 0; w < workers; ++w) pool.emplace_back(worker_fn);
        for (auto& th : pool) th.join();
    }
}

void cache_qml_posters(SelectorEnv& env) {
    auto qbin = find_qml_bin(env);
    if (!qbin) return;
    // Qt's offscreen platform has no GPU, so a View3D comes out blank there. The
    // runner draws a poster on the session's GPU without opening a window;
    // offscreen stands in where there is no session to reach.
    std::vector<std::string> platforms = {"offscreen"};
    if (!env_str("WAYLAND_DISPLAY").empty()) platforms.insert(platforms.begin(), "wayland");
    for (const auto& i : choices(env, "native")) {
        if (i.kind != "qml" || !i.poster.empty()) continue;
        auto qfile = scene_qml(env, i.source);
        if (!qfile) continue;
        ensure_dirs(env.qml_posters);
        fs::path dest = env.qml_posters / (i.source + ".png");
        fs::path tmp = env.qml_posters / (i.source + ".tmp." + std::to_string(::getpid()) + ".png");
        int rc = 1;
        for (const auto& platform : platforms) {
            rc = spawn_and_wait(
                {qbin->string(), "--scene", qfile->string(), "--poster", tmp.string(), "--size", "768x432"},
                false, true, true, {{"QT_QPA_PLATFORM", platform}});
            if (rc == 0 && is_reg_file(tmp)) break;
        }
        if (rc == 0 && is_reg_file(tmp)) {
            std::error_code ec;
            fs::rename(tmp, dest, ec);
            if (!ec) {
                std::cout << i.id << '\t' << dest.string() << std::endl;
            } else {
                unlink_quiet(tmp);
            }
        } else {
            unlink_quiet(tmp);
        }
    }
}

void cache_posters(SelectorEnv& env) {
    cache_theme_thumbs(env, true);
    cache_video_posters(env);
    cache_qml_posters(env);
}

void warm_cache(SelectorEnv& env) {
    cache_theme_thumbs(env, false);
    env.clear_caches();
    std::string bg_tsv = format_preview_list_11(env, "all");
    std::string th_tsv = format_themes_tsv(env);
    atomic_write_text(env.cache / "snapshot-backgrounds.tsv", bg_tsv.empty() ? "" : (bg_tsv + "\n"));
    atomic_write_text(env.cache / "snapshot-themes.tsv", th_tsv.empty() ? "" : (th_tsv + "\n"));
}

// -----------------------------------------------------------------------------
// Built-in Pure C++17 Self-Test Suite (--self-test)
// -----------------------------------------------------------------------------

void check_eq(std::string_view got, std::string_view expected, const char* label) {
    if (got != expected) {
        throw SelectorError(
            std::string("self-test failed [") + label + "]: expected '" +
            std::string(expected) + "', got '" + std::string(got) + "'");
    }
}

void check_true(bool cond, const char* label) {
    if (!cond) {
        throw SelectorError(std::string("self-test failed [") + label + "]");
    }
}

void run_self_tests() {
    // 1. TSV formatting & human_label
    check_eq(clean_tsv("  a\tb\nc\r  "), "a b c", "clean_tsv");
    check_eq(human_label("0-liftoff"), "0 Liftoff", "human_label_0");
    check_eq(human_label("1a-test_case"), "1a Test Case", "human_label_word_boundary");
    check_eq(human_label("tokyo-night"), "Tokyo Night", "human_label_theme");
    check_eq(human_label("---"), "---", "human_label_seps_only");

    // 2. Cryptographic hashes (RFC 1321 MD5 & RFC 3174 SHA1)
    check_eq(md5_hex(""), "d41d8cd98f00b204e9800998ecf8427e", "md5_empty");
    check_eq(md5_hex("abc"), "900150983cd24fb0d6963f7d28e17f72", "md5_abc");
    check_eq(sha1_hex(""), "da39a3ee5e6b4b0d3255bfef95601890afd80709", "sha1_empty");
    check_eq(sha1_hex("abc"), "a9993e364706816aba3e25717850c26c9cd0d89d", "sha1_abc");

    // 3. Hex normalization, luminance & TOML flat parser
    check_eq(normalize_hex("\"#7AA2F7\"").value_or(""), "#7aa2f7", "hex_std");
    check_eq(normalize_hex("'0xfffcf0' # comment").value_or(""), "#fffcf0", "hex_0x");
    check_eq(normalize_hex("#AbC").value_or(""), "#aabbcc", "hex_3digit");
    check_true(!normalize_hex("1a1b26").has_value(), "hex_unprefixed_rejected");
    check_true(hex_luminance("#ffffff") > 0.99, "lum_white");
    check_true(hex_luminance("#1a1b26") < 0.2, "lum_dark");

    // 4. SVG_WEB_RE equivalence
    const char* webkit_samples[] = {
        "<svg><script>alert(1)</script></svg>",
        "<svg><circle><animate attributeName=\"r\"/></circle></svg>",
        "<svg><rect><set attributeName=\"opacity\" to=\"0\"/></rect></svg>",
        "<svg><style>@keyframes spin { to { opacity: 0; } }</style></svg>",
        "<svg><style>.ring { animation: pulse 3s infinite; }</style></svg>",
        "<svg><style>.ring { animation-name: pulse; }</style></svg>",
        "<svg><foreignObject width=\"10\" height=\"10\"></foreignObject></svg>",
        "<?xml-stylesheet type=\"text/css\" href=\"x.css\"?><svg></svg>",
        "<svg onload=\"init()\"></svg>",
        "<svg><g onclick=\"tap()\"></g></svg>",
        "<svg><g onmouseover=\"hover()\"></g></svg>"
    };
    for (const char* s : webkit_samples) {
        check_true(svg_text_is_web(s), "svg_webkit_sample");
    }
    check_true(
        !svg_text_is_web("<svg viewBox=\"0 0 1920 1080\"><style>.set-fill{fill:#1a1b26}</style><g id=\"layer-1\"/></svg>"),
        "svg_static_layer");

    // 5. Filesystem sandbox tests
    char tmpl[] = "/tmp/omarchy-selector-selftest-XXXXXX";
    char* tmp_raw = ::mkdtemp(tmpl);
    if (!tmp_raw) throw SelectorError("mkdtemp failed");
    fs::path d(tmp_raw);

    struct Cleanup {
        fs::path root;
        ~Cleanup() {
            std::error_code ec;
            fs::remove_all(root, ec);
        }
    } cleanup{d};

    SelectorEnv env = SelectorEnv::from_process_env();
    env.home = d / "home";
    env.state_dir = d / "state";
    env.omarchy_config = d / "omarchy_cfg";
    env.config = d / "ambient_cfg";
    env.source_dirs = {d / "bundled"};
    env.parallax_dir = d / "parallax";
    env.qml_dir = d / "qml";
    env.images_dir = d / "images";
    env.videos_dir = d / "videos";
    env.web_dir = d / "web";
    env.data = d / "data";
    env.cache = d / "cache";
    env.posters = d / "posters";
    env.user_themes_dir = d / "user_themes";
    env.system_themes_dir = d / "stock_themes";
    env.theme_selector_cache = d / "theme_cache";
    env.image_selector_cache = d / "img_cache";
    env.video_posters_dir = env.cache / "video-posters";
    env.theme_thumbs_dir = env.cache / "themes";
    env.target = env.cache / "target";
    env.resolution_undo = env.cache / "undo.json";
    env.layer_cache = d / "layer_cache";
    env.fps_counter = env.layer_cache / "show-fps";
    env.web_cache = d / "web_cache";
    env.web_posters = env.web_cache / "posters";
    env.qml_posters = d / "qml_posters";
    env.gl_bin_override = std::optional<fs::path>(fs::path("/bin/true"));
    env.qml_bin_override = std::optional<fs::path>(std::nullopt);
    env.dt_compat_override = std::unordered_set<std::string>{};
    env.catalog = d / "catalog.json";

    write_file_text(env.catalog,
        "[{\"id\":\"neon-city\",\"label\":\"Neon City\",\"source\":\"neon-city\",\"choice\":\"\",\"poster\":\"neon-city-v1.jpg\"},"
        "{\"id\":\"bars\",\"label\":\"Bars\",\"source\":\"ttfx\",\"choice\":\"fx:bars\"}]\n");
    write_file_text(env.state_dir / "current/theme.name", "tokyo-night\n");

    // dir_shader, plain_scene, loose_scene, scene_settings
    check_eq(dir_shader({"shader.frag", "other.glsl"}), "shader.frag", "dir_shader_named");
    check_eq(dir_shader({"nebula.glsl"}), "nebula.glsl", "dir_shader_single");
    check_eq(dir_shader({"nebula.glsl", "index.html"}), "", "dir_shader_beside_page");
    check_eq(dir_shader({"a.frag", "b.frag"}), "", "dir_shader_ambiguous");

    write_file_text(env.web_dir / "aurora/index.html", "<html><title> Aurora &amp; Sky </title></html>");
    write_file_text(env.web_dir / "wave.html", "<canvas></canvas>");
    write_file_text(env.web_dir / "wave.jpg", "jpg");
    write_file_text(env.web_dir / "custom.frag", "void main(){}");
    env.clear_caches();
    check_true(plain_scene(env, env.web_dir / "aurora"), "plain_scene_dir");
    check_true(loose_scene(env, "wave", env.web_dir), "loose_scene_html");
    check_true(loose_scene(env, "custom", env.web_dir), "loose_scene_shader");
    auto aurora_cfg = scene_settings(env, "aurora");
    check_eq(aurora_cfg["name"], "Aurora & Sky", "page_title_unescape");
    check_eq(aurora_cfg["fps"], "30", "plain_default_fps");

    // resolution_steps & fps_limit
    write_file_text(env.config / "neon-city.conf", "fps_note=keep\nresolution_hint=auto+3\nfps = 40\nresolution=auto+2\n");
    env.clear_caches();
    check_eq(std::to_string(resolution_steps(env, "neon-city")), "2", "res_steps_get");
    check_eq(std::to_string(fps_limit(env, "neon-city")), "40", "fps_limit_get");
    set_resolution_steps(env, "neon-city", -1);
    set_fps_limit(env, "neon-city", 60);
    check_eq(std::to_string(resolution_steps(env, "neon-city")), "-1", "res_steps_set");
    check_eq(std::to_string(fps_limit(env, "neon-city")), "60", "fps_limit_set");
    set_resolution_steps(env, "neon-city", 0);
    set_fps_limit(env, "neon-city", 20); // default_fps without source.conf is 20 -> removes key
    check_eq(*read_file_opt(env.config / "neon-city.conf"), "fps_note=keep\nresolution_hint=auto+3\n", "conf_preserves_other_keys");

    // Disjoint categories & --preview-list all --tuning 11-column TSV
    write_file_text(env.state_dir / "current/theme/backgrounds/1-tokyo.png", "png");
    write_file_text(env.parallax_dir / "fuji-mist.svg", "<svg><title>Fuji Mist</title><rect/></svg>");
    write_file_text(env.videos_dir / "rain.mp4", "mp4");
    write_file_text(env.source_dirs[0] / "crystal-drift/source.conf", "name=Crystal Drift\norder=35\nplacements=background screensaver\n");
    write_file_text(env.source_dirs[0] / "crystal-drift/index.html", "<!doctype html>");
    write_file_text(env.source_dirs[0] / "crystal-drift/scene.js", "// gl\n");
    write_file_text(env.data / "amiga/demos/14651-Demo/config.json", "{\"title\":\"Faster Than Hell\"}");
    write_file_text(env.data / "amiga/demos/14651-Demo/preview.png", "png");

    env.clear_caches();
    std::string bg_tsv = format_preview_list_11(env, "all");
    auto bg_rows = split_lines(bg_tsv);
    check_true(bg_rows.size() >= 7, "preview_list_row_count");
    for (const auto& row : bg_rows) {
        size_t tabs = static_cast<size_t>(std::count(row.begin(), row.end(), '\t'));
        check_eq(std::to_string(tabs + 1), "11", "preview_list_11_cols");
    }

    // 6. Custom native `run` sources and drop-in QML scenes
    {
        auto make_exec = [](const fs::path& p, std::string_view body) {
            write_file_text(p, body);
            ::chmod(p.c_str(), 0755);
        };

        // Custom native run source (background + screensaver, poster + preview.webm)
        fs::path native_dir = env.config / "sources/my-cube";
        write_file_text(native_dir / "source.conf",
            "name=My 3D Cube\norder=15\nplacements=background screensaver\n");
        make_exec(native_dir / "run", "#!/bin/sh\nexit 0\n");
        write_file_text(native_dir / "poster.png", "png");
        write_file_text(native_dir / "preview.webm", "webm");

        // Screensaver-only custom run source
        fs::path ss_dir = env.config / "sources/ss-only";
        write_file_text(ss_dir / "source.conf",
            "name=Screensaver Only\norder=25\nplacements=screensaver\n");
        make_exec(ss_dir / "run", "#!/bin/sh\nexit 0\n");
        write_file_text(ss_dir / "poster.jpg", "jpg");

        // Non-executable run must be skipped
        fs::path nonexec_dir = env.config / "sources/not-exec";
        write_file_text(nonexec_dir / "source.conf", "name=Not Exec\n");
        write_file_text(nonexec_dir / "run", "#!/bin/sh\nexit 0\n");
        ::chmod((nonexec_dir / "run").c_str(), 0644);

        // Hidden sources must be skipped (hidden=1 and selector=false)
        fs::path hid1 = env.config / "sources/hidden-one";
        write_file_text(hid1 / "source.conf", "name=Hidden One\nhidden=1\n");
        make_exec(hid1 / "run", "#!/bin/sh\nexit 0\n");
        fs::path hid2 = env.config / "sources/hidden-two";
        write_file_text(hid2 / "source.conf", "name=Hidden Two\nselector=false\n");
        make_exec(hid2 / "run", "#!/bin/sh\nexit 0\n");

        // Internal/meta sources must always be excluded
        for (const char* meta : {"video", "vibes", "amiga", "ttfx", "screensaver"}) {
            fs::path mdir = env.source_dirs[0] / meta;
            write_file_text(mdir / "source.conf", std::string("name=") + meta + "\nplacements=background screensaver\n");
            make_exec(mdir / "run", "#!/bin/sh\nexit 0\n");
        }

        // Drop-in QML scenes: directory (scene.qml + source.conf) & loose in env.qml_dir
        fs::path qml_sub = env.config / "sources/orbit-qml";
        write_file_text(qml_sub / "source.conf", "name=Orbit QML\norder=12\nplacements=background screensaver\n");
        write_file_text(qml_sub / "scene.qml", "import QtQuick\nItem {}\n");
        write_file_text(qml_sub / "poster.webp", "webp");
        write_file_text(env.qml_dir / "minimal-qml.qml", "import QtQuick\nRectangle {}\n");
        write_file_text(env.qml_dir / "minimal-qml.png", "png");

        env.clear_caches();
        unlink_quiet(env.target); // background mode
        auto anim_bg = choices(env, "animated");
        auto find_by_id = [](const std::vector<ChoiceItem>& list, std::string_view id) -> const ChoiceItem* {
            for (const auto& it : list) {
                if (it.id == id) return &it;
            }
            return nullptr;
        };

        const ChoiceItem* cube = find_by_id(anim_bg, "my-cube");
        check_true(cube != nullptr, "custom_run_discovered");
        check_eq(cube->kind, "custom", "custom_run_kind");
        check_eq(cube->category, "animated", "custom_run_category");
        check_eq(cube->label, "My 3D Cube", "custom_run_label");
        check_eq(cube->source, "my-cube", "custom_run_source");
        check_eq(cube->choice, "", "custom_run_choice");
        check_eq(cube->applied, "my-cube", "custom_run_applied");
        check_eq(cube->poster, (native_dir / "poster.png").string(), "custom_run_poster");
        check_eq(cube->media, (native_dir / "preview.webm").string(), "custom_run_preview");

        check_true(find_by_id(anim_bg, "ss-only") == nullptr, "custom_run_placements_bg_filter");
        check_true(find_by_id(anim_bg, "not-exec") == nullptr, "custom_run_nonexec_excluded");
        check_true(find_by_id(anim_bg, "hidden-one") == nullptr, "custom_run_hidden_excluded");
        check_true(find_by_id(anim_bg, "hidden-two") == nullptr, "custom_run_selector_false_excluded");
        for (const char* meta : {"video", "vibes", "amiga", "ttfx", "screensaver"}) {
            check_true(find_by_id(anim_bg, meta) == nullptr, "internal_meta_excluded");
        }

        auto native_bg = choices(env, "native");
        check_true(find_by_id(anim_bg, "orbit-qml") == nullptr, "qml_not_among_animated");
        const ChoiceItem* oqml = find_by_id(native_bg, "orbit-qml");
        check_true(oqml != nullptr, "qml_dir_discovered");
        check_eq(oqml->kind, "qml", "qml_dir_kind");
        check_eq(oqml->category, "native", "qml_dir_category");
        check_eq(oqml->applied, "orbit-qml", "qml_dir_applied");
        check_eq(oqml->poster, (qml_sub / "poster.webp").string(), "qml_dir_poster");

        const ChoiceItem* lqml = find_by_id(native_bg, "minimal-qml");
        check_true(lqml != nullptr, "qml_loose_discovered");
        check_eq(lqml->kind, "qml", "qml_loose_kind");
        check_eq(lqml->poster, (env.qml_dir / "minimal-qml.png").string(), "qml_loose_poster");

        // Verify order sorting: my-cube (15) before crystal-drift (35)
        auto idx_of = [&](std::string_view id) -> int {
            for (size_t i = 0; i < anim_bg.size(); ++i) {
                if (anim_bg[i].id == id) return static_cast<int>(i);
            }
            return -1;
        };
        check_true(idx_of("my-cube") < idx_of("crystal-drift"), "order_custom_before_gl");

        // Verify custom `run` is NOT tunable in 11-column TSV even with user conf
        write_file_text(env.config / "my-cube.conf", "fps=60\nresolution=auto+2\n");
        env.clear_caches();
        std::string anim_tsv = format_preview_list_11(env, "animated");
        bool saw_cube_row = false;
        for (const auto& r : split_lines(anim_tsv)) {
            if (starts_with(r, "custom\tmy-cube\t")) {
                saw_cube_row = true;
                check_true(r.find("\t0\t0\t0\t0\tanimated") != std::string::npos, "custom_run_not_tunable");
            }
        }
        check_true(saw_cube_row, "custom_run_in_tsv");

        // Screensaver placement mode picks up ss-only and my-cube
        ensure_dirs(env.cache);
        write_file_text(env.target, "screensaver");
        env.clear_caches();
        auto anim_ss = choices(env, "animated");
        check_true(find_by_id(anim_ss, "ss-only") != nullptr, "custom_run_ss_included");
        check_true(find_by_id(anim_ss, "my-cube") != nullptr, "custom_run_both_in_ss");
        unlink_quiet(env.target);

        // Verify apply_category_item invokes `ambient start my-cube` (and screensaver --set)
        fs::path fake_amb = d / "fake-ambient.sh";
        fs::path amb_log = d / "ambient.log";
        make_exec(fake_amb, std::string("#!/bin/sh\nprintf '%s\\n' \"$*\" >> '") + amb_log.string() + "'\n");
        env.ambient = fake_amb.string();
        env.clear_caches();
        apply_category_item(env, "animated", "my-cube", std::nullopt, false);
        apply_category_item(env, "native", "orbit-qml", std::nullopt, true);
        auto log_txt = read_file_opt(amb_log);
        check_true(log_txt.has_value(), "apply_log_written");
        auto log_lines = split_lines(*log_txt);
        check_eq(std::to_string(log_lines.size()), "2", "apply_log_count");
        check_eq(trim(log_lines[0]), "start my-cube", "apply_custom_bg_cmd");
        check_eq(trim(log_lines[1]), "screensaver --set orbit-qml", "apply_qml_ss_cmd");
    }

    // Theme indexer & 13-column TSV
    write_file_text(env.system_themes_dir / "tokyo-night/colors.toml",
        "mode = \"dark\"\naccent = \"#7aa2f7\"\nbackground = \"#1a1b26\"\nforeground = \"#a9b1d6\"\n"
        "red = \"#f7768e\"\ngreen = \"#9ece6a\"\nyellow = \"#e0af68\"\nmagenta = \"#ad8ee6\"\n");
    write_file_text(env.system_themes_dir / "tokyo-night/preview.png", "png");
    write_file_text(env.system_themes_dir / "hw-gated/hardware", "vendor,board\n");
    write_file_text(env.system_themes_dir / "hw-gated/colors.toml", "background = \"#000000\"\n");
    write_file_text(env.user_themes_dir / "solar-paper/alacritty.toml",
        "[colors.primary]\nbackground = \"0xfffcf0\"\nforeground = \"#100f0f\"\n"
        "[colors.normal]\nred = \"#d14d41\"\ngreen = \"#879a39\"\nyellow = \"#d0a215\"\nblue = \"#205ea6\"\nmagenta = \"#ce5d97\"\n");
    write_file_text(env.user_themes_dir / "solar-paper/backgrounds/01-paper.jpg", "jpg");

    auto themes = list_themes(env);
    check_eq(std::to_string(themes.size()), "2", "themes_hw_filtered");
    check_eq(themes[0].id, "solar-paper", "theme_sorted_0");
    check_eq(themes[0].pal.mode, "light", "theme_luminance_light");
    check_true(themes[0].deletable, "user_theme_deletable");
    check_eq(themes[1].id, "tokyo-night", "theme_sorted_1");
    check_true(themes[1].active, "active_theme_flag");
    check_true(!themes[1].deletable, "stock_theme_not_deletable");

    std::string th_tsv = format_themes_tsv(env, &themes);
    for (const auto& row : split_lines(th_tsv)) {
        size_t tabs = static_cast<size_t>(std::count(row.begin(), row.end(), '\t'));
        check_eq(std::to_string(tabs + 1), "13", "themes_13_cols");
    }

    std::cout << "self-test: ok" << std::endl;
}

// -----------------------------------------------------------------------------
// CLI Dispatcher (1:1 parity with background_selector.py::main)
// -----------------------------------------------------------------------------

void run_cli(SelectorEnv& env, std::vector<std::string> args) {
    if (args.size() == 1 && args[0] == "--self-test") {
        run_self_tests();
        return;
    }

    if (!args.empty() && args[0] == "--preview-list") {
        bool with_tuning = false;
        std::vector<std::string> rest;
        for (size_t i = 1; i < args.size(); ++i) {
            if (args[i] == "--tuning") with_tuning = true;
            else if (args[i] == "--for-background") unlink_quiet(env.target);
            else if (args[i] == "--for-screensaver") {
                ensure_dirs(env.cache);
                write_file_text(env.target, "screensaver");
            }
            else rest.push_back(args[i]);
        }
        if (rest.empty() || (rest.size() == 1 && rest[0] == "screensaver")) {
            std::unordered_map<std::string, std::array<std::string, 4>> tuning_cache;
            auto tuning_fields = [&](const std::string& source) -> std::array<std::string, 4> {
                auto it = tuning_cache.find(source);
                if (it != tuning_cache.end()) return it->second;
                auto lrn = learned(env, source);
                std::array<std::string, 4> tf = {
                    std::to_string(resolution_steps(env, source)),
                    std::to_string(fps_limit(env, source)),
                    std::to_string(lrn[0]),
                    std::to_string(lrn[1])
                };
                tuning_cache.emplace(source, tf);
                return tf;
            };
            for (const auto& i : choices(env, "screensaver")) {
                std::string row;
                if (i.kind == "web" || i.kind == "qml" || i.kind == "custom") {
                    row = i.kind + "\t" + i.id + "\t" + i.label + "\t" + i.poster + "\t" + i.media + "\t" + i.id;
                } else {
                    row = "audio\t" + i.id + "\t" + i.label + "\t" + i.poster + "\t\t" + i.id;
                }
                if (with_tuning) {
                    auto tf = tuning_fields(i.source);
                    row += "\t" + tf[0] + "\t" + tf[1] + "\t" + tf[2] + "\t" + tf[3];
                }
                std::cout << row << '\n';
            }
            return;
        }
        if (rest.size() != 1 || (rest[0] != "all" && !contains_str(BG_CATEGORIES, rest[0]))) {
            throw SelectorError("usage: omarchy-ambient-select --preview-list [all|images|native|parallax|videos|animated|web|amiga] [--tuning]");
        }
        std::string tsv = format_preview_list_11(env, rest[0]);
        if (!tsv.empty()) {
            std::cout << tsv << '\n';
        }
        return;
    }

    if ((args.size() == 1 && args[0] == "--list-themes") ||
        (args.size() == 2 && args[0] == "--list-themes" && args[1] == "--tsv")) {
        if (args.size() == 2) {
            std::string tsv = format_themes_tsv(env);
            if (!tsv.empty()) std::cout << tsv << '\n';
        } else {
            JsonValue arr = JsonValue::make_array();
            for (const auto& t : list_themes(env)) arr.arr_val.push_back(t.to_json());
            std::cout << json_dump(arr, 2) << '\n';
        }
        return;
    }

    if ((args.size() == 3 || args.size() == 5) &&
        (args[0] == "--apply" || args[0] == "--apply-bg" || args[0] == "--apply-ss")) {
        std::optional<std::pair<int, int>> tuning;
        if (args.size() == 5) {
            tuning = std::make_pair(parse_int_strict(args[3]), parse_int_strict(args[4]));
        }
        std::optional<bool> explicit_ss;
        if (args[0] == "--apply-bg") explicit_ss = false;
        else if (args[0] == "--apply-ss") explicit_ss = true;
        apply_category_item(env, args[1], args[2], tuning, explicit_ss);
        return;
    }

    if (args.size() == 3 && args[0] == "--test-item") {
        test_category_item(env, args[1], args[2]);
        return;
    }

    if (args.size() == 1 && args[0] == "--test-screensaver") {
        test_configured_screensaver(env);
        return;
    }

    // The selector names its choice: the setting it just wrote may still be on its way.
    if ((args.size() == 2 && args[0] == "--apply-theme") ||
        (args.size() == 3 && args[0] == "--apply-theme" && (args[2] == "on" || args[2] == "off"))) {
        apply_theme(env, args[1], args.size() == 3 ? args[2] == "on" : theme_changes_background(env));
        return;
    }

    if (args.size() == 2 && args[0] == "--theme-background") {
        run_cmd({env.ambient, "theme-background", args[1]});
        return;
    }

    if (args.size() == 1 && args[0] == "--theme-background-get") {
        std::cout << (theme_changes_background(env) ? "1\n" : "0\n");
        return;
    }

    if (args.size() == 2 && args[0] == "--delete-theme") {
        delete_theme(env, args[1]);
        return;
    }

    if ((args.size() == 4 || args.size() == 5) && args[0] == "--preview-web") {
        std::vector<std::string> cmd = {env.ambient, "preview"};
        for (size_t i = 1; i < args.size(); ++i) cmd.push_back(args[i]);
        exec_replace(cmd);
    }

    if ((args.size() == 4 || args.size() == 5) && args[0] == "--preview-video") {
        const std::string& media_path = args[1];
        const std::string& output = args[2];
        const std::string& rect = args[3];
        std::string skew = (args.size() == 5) ? args[4] : "0";
        exec_replace({env.ambient, "preview", "video", output, rect, skew, media_path});
    }

    if (args.size() == 1 && args[0] == "--restore") {
        exec_replace({env.ambient, "restore"});
    }

    if (args.size() == 1 && args[0] == "--preview-daemon") {
        run_preview_daemon(env.resolve_preview_daemon_bin());
        return;
    }

    if (args.size() == 1 && args[0] == "--current-choice") {
        std::cout << current_choice_value(env) << '\n';
        return;
    }

    if (args.size() == 1 && args[0] == "--current-tab") {
        std::cout << current_tab(env) << '\n';
        return;
    }

    if (args.size() == 1 && args[0] == "--current-both") {
        std::string out = clean_tsv(current_choice_for(env, false)) + "\t" +
                          clean_tsv(current_tab_for(env, false)) + "\n" +
                          clean_tsv(current_choice_for(env, true)) + "\t" +
                          clean_tsv(current_tab_for(env, true)) + "\n";
        try {
            ensure_dirs(env.cache);
            write_file_text(env.cache / "current-state.tsv", out);
        } catch (...) {}
        std::cout << out;
        return;
    }

    if (args.size() == 1 && args[0] == "--cache-posters") {
        cache_posters(env);
        return;
    }

    if (args.size() == 2 && args[0] == "--cache-posters" && args[1] == "videos") {
        cache_video_posters(env);
        return;
    }

    if ((args.size() == 1 && args[0] == "--cache-theme-thumbs") ||
        (args.size() == 2 && args[0] == "--cache-posters" && args[1] == "themes")) {
        cache_theme_thumbs(env, true);
        return;
    }

    if (args.size() == 1 && args[0] == "--warm-cache") {
        warm_cache(env);
        return;
    }

    if (args.size() == 2 && args[0] == "--tune-get") {
        std::string source = catalog_item(env, args[1]).source;
        auto lrn = learned(env, source);
        std::cout << resolution_steps(env, source) << ' '
                  << fps_limit(env, source) << ' '
                  << lrn[0] << ' '
                  << lrn[1] << '\n';
        return;
    }

    if (args.size() == 4 && args[0] == "--tune") {
        tune(env, catalog_item(env, args[1]), parse_int_strict(args[2]), parse_int_strict(args[3]));
        return;
    }

    if (args.size() == 1 && args[0] == "--fps-counter") {
        toggle_fps_counter(env);
        return;
    }

    if (args.size() == 1 && args[0] == "--fps-counter-get") {
        std::cout << (path_exists_follow(env.fps_counter) ? "1\n" : "0\n");
        return;
    }

    if ((args.size() == 1 || args.size() == 2) && args[0] == "--energy-saver") {
        run_cmd({env.ambient, "energy-saver", (args.size() == 2) ? args[1] : "toggle"});
        return;
    }

    if ((args.size() == 1 || args.size() == 2) && args[0] == "--freeze") {
        run_cmd({env.ambient, "freeze", (args.size() == 2) ? args[1] : "toggle"});
        return;
    }

    if (args.size() == 1 && args[0] == "--freeze-get") {
        std::cout << (freeze_enabled(env) ? "1\n" : "0\n");
        return;
    }

    if (args.size() == 2 && args[0] == "--quality") {
        run_cmd({env.ambient, "quality", args[1]});
        return;
    }

    if (args.size() == 1 && args[0] == "--quality-get") {
        std::cout << quality_choice(env) << '\n';
        return;
    }

    if (args.size() == 2 && args[0] == "--newer") {
        run_cmd({env.ambient, "update", "check", args[1]});
        return;
    }

    if (args.size() == 1 && args[0] == "--models") {
        run_cmd({env.ambient, "models"});
        return;
    }

    if (args.size() == 1 && args[0] == "--energy-saver-get") {
        std::cout << (energy_saver_enabled(env) ? "1\n" : "0\n");
        return;
    }

    if (args.size() == 1 && args[0] == "--tune-revert") {
        revert_tuning(env);
        return;
    }

    if ((args.size() == 2 || args.size() == 4) && args[0] == "--apply-ascii") {
        ChoiceItem item = catalog_item(env, args[1]);
        unlink_quiet(env.resolution_undo);
        if (args.size() == 4) {
            store_tuning(env, item, parse_int_strict(args[2]), parse_int_strict(args[3]));
        }
        if (for_screensaver(env)) {
            unlink_quiet(env.target);
            run_cmd({env.ambient, "screensaver", "--set", item.source, item.choice});
        } else {
            apply_item(env, "screensaver", item);
        }
        return;
    }

    if (args.size() == 1 && args[0] == "--picking-for") {
        std::cout << (for_screensaver(env) ? "screensaver\n" : "background\n");
        return;
    }

    if (args.size() == 1 && args[0] == "--current-category") {
        std::cout << active_category(env) << '\n';
        return;
    }

    if (args.size() == 1 && args[0] == "current") {
        args = {active_category(env)};
    }

    if (args.size() == 2 && args[0] == "--list") {
        JsonValue arr = JsonValue::make_array();
        for (const auto& c : choices(env, args[1])) arr.arr_val.push_back(c.to_json());
        std::cout << json_dump(arr, 2) << '\n';
        return;
    }

    static const std::vector<std::string> kModes = {
        "background", "backgrounds", "screensaver", "saver",
        "theme", "themes", "amiga", "vibes", "random"
    };
    if ((args.size() != 1 && args.size() != 2) || !contains_str(kModes, args[0])) {
        throw SelectorError("usage: omarchy-ambient-select background|screensaver [tab]|theme|themes|amiga|vibes|random|current");
    }

    std::string category = (args[0] == "saver") ? "screensaver" : args[0];
    std::string requested_tab = (args.size() == 2) ? args[1] : "";
    if (requested_tab == "theme") requested_tab = "images";
    if (category == "themes") {
        open_carousel(env, "toggleThemes");
        return;
    }
    if (category == "backgrounds" || category == "background") {
        ensure_dirs(env.cache);
        unlink_quiet(env.resolution_undo);
        unlink_quiet(env.target);
        if (!requested_tab.empty()) {
            open_carousel(env, "openBackgrounds", requested_tab);
        } else {
            open_carousel(env, "toggleBackgrounds");
        }
        return;
    }
    if (category == "screensaver") {
        ensure_dirs(env.cache);
        unlink_quiet(env.resolution_undo);
        write_file_text(env.target, "screensaver");
        if (!requested_tab.empty()) {
            open_carousel(env, "openScreensaver", requested_tab);
        } else {
            open_carousel(env, "toggleScreensaver");
        }
        return;
    }
    if (category == "random") {
        std::vector<std::pair<std::string, std::vector<ChoiceItem>>> available;
        for (const char* k : {"theme", "screensaver", "amiga", "vibes"}) {
            auto list = choices(env, k);
            if (!list.empty()) available.emplace_back(k, std::move(list));
        }
        if (available.empty()) {
            throw SelectorError("no backgrounds available");
        }
        std::random_device rd;
        std::uniform_int_distribution<size_t> cat_dist(0, available.size() - 1);
        const auto& picked_cat = available[cat_dist(rd)];
        std::uniform_int_distribution<size_t> item_dist(0, picked_cat.second.size() - 1);
        const ChoiceItem& picked_item = picked_cat.second[item_dist(rd)];
        apply_item(env, picked_cat.first, picked_item);
        spawn_and_wait({
            "notify-send", "-a", "omarchy-ambient",
            "Random background",
            title_word(picked_cat.first) + ": " + picked_item.label
        }, false, false, false);
        return;
    }
    if (category == "theme") {
        ensure_dirs(env.cache);
        unlink_quiet(env.resolution_undo);
        unlink_quiet(env.target);
        open_carousel(env, "openBackgrounds", "images");
        return;
    }
    if (category == "amiga") {
        ensure_dirs(env.cache);
        unlink_quiet(env.resolution_undo);
        unlink_quiet(env.target);
        open_carousel(env, "openBackgrounds", "amiga");
        return;
    }
    if (category == "vibes") {
        ensure_dirs(env.cache);
        unlink_quiet(env.resolution_undo);
        unlink_quiet(env.target);
        open_carousel(env, "openBackgrounds", "vibes");
        return;
    }
}

} // namespace

int main(int argc, char** argv) {
    std::ios::sync_with_stdio(false);
    try {
        std::vector<std::string> args;
        args.reserve(argc > 1 ? static_cast<size_t>(argc - 1) : 0);
        for (int i = 1; i < argc; ++i) {
            args.emplace_back(argv[i]);
        }
        SelectorEnv env = SelectorEnv::from_process_env();
        run_cli(env, std::move(args));
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Background selector: " << e.what() << '\n';
        return 1;
    }
}
