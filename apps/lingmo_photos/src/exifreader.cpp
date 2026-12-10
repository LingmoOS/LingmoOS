// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include "exifreader.h"

#include <base/event_loop.h>

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>

namespace Photos {
namespace {

std::string runPythonScript(const std::string& scriptPath, const std::string& imagePath,
                            std::chrono::milliseconds timeout = std::chrono::milliseconds(2000))
{
    // Escape single quotes in path for shell safety.
    std::string safePath = imagePath;
    std::string escaped;
    escaped.reserve(safePath.size() + 8);
    for (char c : safePath) {
        if (c == '\'')
            escaped += "'\\''";
        else
            escaped += c;
    }

    const std::string command = "python3 -c '" + scriptPath + "' '" + escaped + "' 2>/dev/null";

    std::array<char, 16384> buffer{};
    std::string result;
    FILE* pipe = popen(command.c_str(), "r");
    if (!pipe)
        return {};

    auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        if (fgets(buffer.data(), buffer.size(), pipe) != nullptr)
            result += buffer.data();
        else
            break;
        if (result.size() > 8192) // safety cap
            break;
    }
    pclose(pipe);
    return result;
}

// Tiny JSON parser that handles the subset Pillow produces for us:
// flat object with string / number / null values.
class SimpleJson {
public:
    explicit SimpleJson(const std::string& text) : m_text(text), m_pos(0) {}

    struct Value {
        std::string key;
        std::string value; // stringified (including numbers as strings, "null" as empty)
    };

    std::vector<Value> parseObject() {
        skipWhitespace();
        if (peek() != '{') return {};
        advance(); // consume {
        std::vector<Value> result;
        skipWhitespace();
        if (peek() == '}') { advance(); return result; }
        while (m_pos < m_text.size()) {
            skipWhitespace();
            if (peek() == '"') {
                auto key = readString();
                skipWhitespace();
                if (peek() == ':') advance();
                skipWhitespace();
                Value v;
                v.key = std::move(key);
                v.value = readValue();
                result.push_back(std::move(v));
                skipWhitespace();
                if (peek() == ',') advance();
                if (peek() == '}') { advance(); break; }
            } else {
                advance();
            }
        }
        return result;
    }

private:
    char peek() const { return m_pos < m_text.size() ? m_text[m_pos] : '\0'; }
    void advance() { ++m_pos; }
    void skipWhitespace() {
        while (m_pos < m_text.size() && std::isspace(static_cast<unsigned char>(m_text[m_pos])))
            ++m_pos;
    }
    std::string readString() {
        if (peek() != '"') return {};
        advance();
        std::string s;
        while (m_pos < m_text.size()) {
            char c = m_text[m_pos++];
            if (c == '"') return s;
            if (c == '\\' && m_pos < m_text.size()) {
                char e = m_text[m_pos++];
                switch (e) {
                case 'n': s += '\n'; break;
                case 't': s += '\t'; break;
                case 'r': s += '\r'; break;
                case '\\': s += '\\'; break;
                case '"': s += '"'; break;
                default: s += e;
                }
            } else {
                s += c;
            }
        }
        return s;
    }
    std::string readValue() {
        skipWhitespace();
        if (peek() == '"') return readString();
        if (peek() == 'n') { // null
            std::string r = m_text.substr(m_pos, 4);
            if (r == "null") { m_pos += 4; return {}; }
        }
        // number or boolean
        size_t start = m_pos;
        while (m_pos < m_text.size() && m_text[m_pos] != ',' && m_text[m_pos] != '}')
            ++m_pos;
        return m_text.substr(start, m_pos - start);
    }

    const std::string& m_text;
    size_t m_pos;
};

std::string getOr(const std::vector<SimpleJson::Value>& values, const std::string& key) {
    for (const auto& v : values)
        if (v.key == key) return v.value;
    return {};
}

bool tryParseDouble(const std::string& s, double& out) {
    if (s.empty()) return false;
    try {
        size_t p = 0;
        out = std::stod(s, &p);
        return p == s.size();
    } catch (...) {
        return false;
    }
}
bool tryParseInt(const std::string& s, int& out) {
    if (s.empty()) return false;
    try {
        size_t p = 0;
        out = std::stoi(s, &p);
        return p == s.size();
    } catch (...) {
        return false;
    }
}

std::string gpsDmsToDecimal(const std::string& dmsStr, const std::string& ref) {
    // PIL returns DMS as "('25, 43, 12.00', 'N')" sometimes or "25.7200, N"
    // We only handle numeric "ddd, mmm, ss.sss" comma-separated text.
    std::istringstream iss(dmsStr);
    std::string part;
    std::vector<double> values;
    while (std::getline(iss, part, ',')) {
        try { values.push_back(std::stod(part)); } catch (...) {}
    }
    if (values.size() < 2) return {};
    double decimal = values[0] + values[1] / 60.0;
    if (values.size() >= 3) decimal += values[2] / 3600.0;
    if (!ref.empty() && (ref[0] == 'S' || ref[0] == 'W')) decimal = -decimal;
    return std::to_string(decimal);
}

// Parses either a plain number ("1.8") or an EXIF rational ("18/10").
std::optional<double> parseRational(const std::string& s) {
    if (s.empty()) return std::nullopt;
    if (auto slash = s.find('/'); slash != std::string::npos) {
        try {
            const double n = std::stod(s.substr(0, slash));
            const double d = std::stod(s.substr(slash + 1));
            if (d != 0)
                return n / d;
        } catch (...) {
        }
        return std::nullopt;
    }
    double value = 0;
    if (tryParseDouble(s, value))
        return value;
    return std::nullopt;
}

} // namespace

std::optional<PhotoMetadata> parseMetadataJson(const std::string& json) {
    if (json.empty()) return std::nullopt;
    SimpleJson parser(json);
    const auto kv = parser.parseObject();
    if (kv.empty()) return std::nullopt;

    PhotoMetadata md;
    auto s = [&](const std::string& key) { return getOr(kv, key); };

    if (auto v = s("Make"); !v.empty()) md.make = v;
    if (auto v = s("Model"); !v.empty()) md.model = v;
    if (auto make = md.make, model = md.model; make.has_value() || model.has_value()) {
        std::string combined;
        if (make) combined += *make + " ";
        if (model) combined += *model;
        if (!combined.empty()) md.camera = combined;
    }
    if (auto v = s("LensModel"); !v.empty()) md.lens = v;
    else if (auto v = s("LensSpecification"); !v.empty()) md.lens = v;

    if (auto v = s("DateTimeOriginal"); !v.empty()) md.timestamp = v;
    else if (auto v = s("DateTimeDigitized"); !v.empty()) md.timestamp = v;
    else if (auto v = s("DateTime"); !v.empty()) md.timestamp = v;

    // Aperture / shutter / focal may arrive as floats or as EXIF rationals.
    if (auto v = s("FNumber"); !v.empty()) {
        if (const auto parsed = parseRational(v))
            md.aperture = *parsed;
    }

    if (auto v = s("ExposureTime"); !v.empty()) {
        if (const auto parsed = parseRational(v))
            md.shutterSpeed = *parsed;
    }

    if (auto v = s("ISOSpeedRatings"); !v.empty()) {
        int iso = 0;
        if (tryParseInt(v, iso)) md.iso = iso;
        else {
            std::istringstream iss(v);
            std::string part;
            while (std::getline(iss, part, ',')) {
                if (tryParseInt(part, iso)) { md.iso = iso; break; }
            }
        }
    }

    if (auto v = s("FocalLength"); !v.empty()) {
        if (const auto parsed = parseRational(v))
            md.focalLength = *parsed;
    }

    if (auto v = s("Flash"); !v.empty()) {
        int flash = 0;
        if (tryParseInt(v, flash)) {
            // Common flash values:
            // 0 = No flash, 1 = Fired, 5 = Fired but no return (unknown),
            // 7 = Fired but no return (used), 8 = On, 9 = Fired on,
            // 16 = No flash function, 24 = Auto, 25 = Fired auto, 32 = Flash off
            if (flash == 0 || flash == 16 || flash == 32) md.flash = "Off";
            else if (flash & 1) md.flash = "On";
            else md.flash = "Auto";
        }
    }

    if (auto lat = s("GPSLatitude"), latRef = s("GPSLatitudeRef"); !lat.empty()) {
        std::string dec = gpsDmsToDecimal(lat, latRef);
        if (!dec.empty()) { try { md.gpsLatitude = std::stod(dec); } catch (...) {} }
    }
    if (auto lon = s("GPSLongitude"), lonRef = s("GPSLongitudeRef"); !lon.empty()) {
        std::string dec = gpsDmsToDecimal(lon, lonRef);
        if (!dec.empty()) { try { md.gpsLongitude = std::stod(dec); } catch (...) {} }
    }
    if (auto v = s("GPSDateStamp"); !v.empty()) md.gpsDatestamp = v;

    if (auto v = s("Orientation"); !v.empty()) {
        int orient = 0;
        if (tryParseInt(v, orient)) md.orientation = orient;
    }

    if (auto v = s("Software"); !v.empty()) md.software = v;
    if (auto v = s("Copyright"); !v.empty()) md.copyright = v;
    if (auto v = s("Artist"); !v.empty()) md.artist = v;
    if (auto v = s("ImageDescription"); !v.empty()) md.description = v;
    if (auto v = s("XPTitle"); !v.empty()) md.title = v;

    return md;
}

// The embedded Pillow script: accepts one image path, prints a flat JSON object.
static const char* kPillowScript = R"(
import sys, json
try:
    from PIL import Image, ExifTags
except ImportError:
    print("{}")
    sys.exit(0)

tags = {v: k for k, v in ExifTags.TAGS.items()}
want = ["Make", "Model", "LensModel", "LensSpecification", "DateTime", "DateTimeOriginal",
        "DateTimeDigitized", "FNumber", "ExposureTime", "ISOSpeedRatings", "FocalLength",
        "Flash", "GPSLatitude", "GPSLatitudeRef", "GPSLongitude", "GPSLongitudeRef",
        "GPSDateStamp", "Orientation", "Software", "Copyright", "Artist", "ImageDescription", "XPTitle"]

out = {}
img = None
try:
    img = Image.open(sys.argv[1])
    exif = img.getexif()
except Exception:
    print("{}")
    sys.exit(0)

for exif_id, tag_name in tags.items():
    if tag_name not in want:
        continue
    if exif_id not in exif:
        continue
    value = exif[exif_id]
    try:
        if hasattr(value, 'num') and hasattr(value, 'den'):
            value = float(value.num) / float(value.den)
        if isinstance(value, bytes):
            try:
                value = value.decode('utf-8', errors='replace').strip('\x00').strip()
            except Exception:
                value = ""
        if isinstance(value, tuple):
            value = ", ".join(str(v) for v in value)
        if isinstance(value, float) and (value != value):  # NaN
            continue
        if isinstance(value, (int, float)):
            out[tag_name] = value
        else:
            out[tag_name] = str(value)[:500]
    except Exception:
        pass

print(json.dumps(out))
)";

std::optional<PhotoMetadata> readPhotoMetadata(const std::string& path) {
    if (path.empty()) return std::nullopt;
    if (!isMetadataReaderAvailable()) return std::nullopt;
    std::ifstream f(path);
    if (!f.good()) return std::nullopt;

    std::string json = runPythonScript(kPillowScript, path);
    if (json.empty()) return std::nullopt;
    // Strip trailing whitespace/newline
    while (!json.empty() && (json.back() == '\n' || json.back() == '\r' || json.back() == ' '))
        json.pop_back();
    return parseMetadataJson(json);
}

bool isMetadataReaderAvailable() {
    // Ask python3 once whether Pillow imports; the answer cannot change while
    // the app runs, so cache it.
    static const bool available = [] {
        FILE* pipe = popen("python3 -c 'import PIL' 2>/dev/null", "r");
        if (!pipe) return false;
        // pclose returns the exit status; we only care that it was 0.
        const int status = pclose(pipe);
        return status == 0;
    }();
    return available;
}

} // namespace Photos
