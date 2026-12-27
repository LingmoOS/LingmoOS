// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lyrics.h"

#include "coverart.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace music {
namespace lyrics {

namespace {

std::string readFile(const std::string& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return {};
    std::string text;
    file.seekg(0, std::ios::end);
    const auto size = file.tellg();
    if (size <= 0)
        return {};
    text.resize(size_t(size));
    file.seekg(0);
    file.read(text.data(), size);
    return text;
}

// UTF-8, or UTF-16LE with the byte order mark.
std::string decodeMaybeUtf16(const std::string& raw)
{
    if (raw.size() >= 2 && uint8_t(raw[0]) == 0xFF && uint8_t(raw[1]) == 0xFE) {
        std::string out;
        out.reserve(raw.size() / 2);
        for (size_t i = 2; i + 1 < raw.size(); i += 2) {
            const uint32_t unit = uint32_t(uint8_t(raw[i])) | (uint32_t(uint8_t(raw[i + 1])) << 8);
            if (unit < 0x80) {
                out.push_back(char(unit));
            } else if (unit < 0x800) {
                out.push_back(char(0xC0 | (unit >> 6)));
                out.push_back(char(0x80 | (unit & 0x3F)));
            } else {
                out.push_back(char(0xE0 | (unit >> 12)));
                out.push_back(char(0x80 | ((unit >> 6) & 0x3F)));
                out.push_back(char(0x80 | (unit & 0x3F)));
            }
        }
        return out;
    }
    return raw;
}

// Trims spaces and carriage returns from both ends.
std::string trim(const std::string& text)
{
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && (text[begin] == ' ' || text[begin] == '\t' || text[begin] == '\r'))
        ++begin;
    while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r'))
        --end;
    return text.substr(begin, end - begin);
}

// The ID3v2 tag's bytes, when the file begins with one.
std::vector<uint8_t> id3Tag(const std::string& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return {};
    std::array<uint8_t, 10> header{};
    file.read(reinterpret_cast<char*>(header.data()), 10);
    if (file.gcount() != 10 || std::memcmp(header.data(), "ID3", 3) != 0)
        return {};
    const uint32_t size = ((uint32_t(header[6]) & 0x7F) << 21) | ((uint32_t(header[7]) & 0x7F) << 14)
                        | ((uint32_t(header[8]) & 0x7F) << 7) | (uint32_t(header[9]) & 0x7F);
    if (size == 0 || size > 16 * 1024 * 1024)
        return {};
    std::vector<uint8_t> tag(10 + size);
    file.seekg(0);
    file.read(reinterpret_cast<char*>(tag.data()), std::streamsize(tag.size()));
    if (size_t(file.gcount()) < tag.size())
        tag.resize(size_t(std::max<std::streamsize>(0, file.gcount())));
    return tag;
}

// The text of the USLT/ULT frame, decoded; empty when there is none.
std::string usltText(const std::vector<uint8_t>& tag)
{
    if (tag.size() < 10)
        return {};
    const uint8_t version = tag[3];
    if (version < 2 || version > 4)
        return {};
    const uint32_t tagSize = ((uint32_t(tag[6]) & 0x7F) << 21) | ((uint32_t(tag[7]) & 0x7F) << 14)
                           | ((uint32_t(tag[8]) & 0x7F) << 7) | (uint32_t(tag[9]) & 0x7F);
    const size_t tagEnd = std::min(tag.size(), size_t(10) + tagSize);
    size_t pos = 10;
    const size_t idLength = version == 2 ? 3 : 4;
    const size_t headerLength = version == 2 ? 6 : 10;
    while (pos + headerLength <= tagEnd) {
        const std::string id(reinterpret_cast<const char*>(tag.data()) + pos, idLength);
        if (id[0] == '\0')
            break;
        uint32_t frameSize = 0;
        if (version == 2)
            frameSize = (uint32_t(tag[pos + 3]) << 16) | (uint32_t(tag[pos + 4]) << 8) | uint32_t(tag[pos + 5]);
        else if (version == 4)
            frameSize = ((uint32_t(tag[pos + 4]) & 0x7F) << 21) | ((uint32_t(tag[pos + 5]) & 0x7F) << 14)
                      | ((uint32_t(tag[pos + 6]) & 0x7F) << 7) | (uint32_t(tag[pos + 7]) & 0x7F);
        else
            frameSize = (uint32_t(tag[pos + 4]) << 24) | (uint32_t(tag[pos + 5]) << 16)
                      | (uint32_t(tag[pos + 6]) << 8) | uint32_t(tag[pos + 7]);
        pos += headerLength;
        if (frameSize == 0 || pos + frameSize > tagEnd) {
            break;
        }
        if ((id == "USLT" && version >= 3) || (id == "ULT" && version == 2)) {
            const uint8_t* frame = tag.data() + pos;
            const size_t size = frameSize;
            const uint8_t encoding = frame[0];
            size_t p = 4; // encoding + 3-byte language
            // The content descriptor ends in a terminator by the encoding.
            if (encoding == 1 || encoding == 2) { // UTF-16 with BOM
                while (p + 1 < size && !(frame[p] == '\0' && frame[p + 1] == '\0'))
                    p += 2;
                p += 2;
            } else {
                while (p < size && frame[p] != '\0')
                    ++p;
                ++p;
            }
            if (p >= size)
                return {};
            const std::string raw(reinterpret_cast<const char*>(frame) + p, size - p);
            std::string text = decodeMaybeUtf16(raw);
            if (encoding == 1 || encoding == 2)
                ; // already decoded
            return text;
        }
        pos += frameSize;
    }
    return {};
}

} // namespace

Lyrics parseLrc(const std::string& text)
{
    Lyrics result;
    double offsetSeconds = 0;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t lineEnd = text.find('\n', pos);
        if (lineEnd == std::string::npos)
            lineEnd = text.size();
        std::string line = trim(text.substr(pos, lineEnd - pos));
        pos = lineEnd + 1;
        if (line.empty())
            continue;

        // Timestamp tags at the line's head, one or more: [mm:ss], [mm:ss.xx].
        std::vector<double> times;
        size_t p = 0;
        while (p < line.size() && line[p] == '[') {
            const size_t close = line.find(']', p);
            if (close == std::string::npos)
                break;
            const std::string tag = line.substr(p + 1, close - p - 1);
            p = close + 1;
            int minutes = 0;
            double seconds = 0;
            double offset = 0;
            if (std::sscanf(tag.c_str(), "%d:%lf", &minutes, &seconds) == 2 && minutes >= 0
                && seconds >= 0.0 && seconds < 60.5) {
                times.push_back(minutes * 60 + seconds);
            } else if (std::sscanf(tag.c_str(), "offset:%lf", &offset) == 1) {
                offsetSeconds = offset / 1000.0;
            }
            // Other tags (ar:, ti:, ...) are dropped.
        }
        std::string content = trim(line.substr(p));
        // Multiline content after one stamp still gets that stamp per line.
        for (const double time : times)
            result.lines.push_back({time, content});
        if (times.empty() && !content.empty()) {
            // An untimed line amid timed ones keeps its text, shown as is.
            result.lines.push_back({-1.0, content});
        }
    }
    if (!result.lines.empty()) {
        for (LyricLine& lyricLine : result.lines) {
            if (lyricLine.time >= 0)
                lyricLine.time = std::max(0.0, lyricLine.time - offsetSeconds);
        }
        std::stable_sort(result.lines.begin(), result.lines.end(),
                         [](const LyricLine& a, const LyricLine& b) { return a.time < b.time; });
        result.timed = result.lines.front().time >= 0;
        if (!result.timed)
            result.lines.erase(std::remove_if(result.lines.begin(), result.lines.end(),
                                              [](const LyricLine& l) { return l.text.empty(); }),
                               result.lines.end());
    }
    return result;
}

Lyrics fromPlainText(const std::string& text)
{
    Lyrics result;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t lineEnd = text.find('\n', pos);
        if (lineEnd == std::string::npos)
            lineEnd = text.size();
        const std::string line = trim(text.substr(pos, lineEnd - pos));
        pos = lineEnd + 1;
        if (!line.empty())
            result.lines.push_back({-1.0, line});
    }
    result.timed = false;
    return result;
}

Lyrics findFor(const std::string& audioPath)
{
    std::filesystem::path stem = std::filesystem::path(audioPath);
    stem.replace_extension(".lrc");
    {
        const std::string text = readFile(stem.string());
        if (!text.empty()) {
            Lyrics parsed = parseLrc(decodeMaybeUtf16(text));
            if (!parsed.empty())
                return parsed;
        }
    }
    // A same-named .lrc beside a FLAC-style stem, e.g. track.flac.lrc.
    {
        std::filesystem::path doubled = std::filesystem::path(audioPath);
        doubled += ".lrc";
        const std::string text = readFile(doubled.string());
        if (!text.empty()) {
            Lyrics parsed = parseLrc(decodeMaybeUtf16(text));
            if (!parsed.empty())
                return parsed;
        }
    }
    const std::string embedded = usltText(id3Tag(audioPath));
    if (!embedded.empty())
        return fromPlainText(embedded);
    return {};
}

} // namespace lyrics

int Lyrics::lineAt(double position) const
{
    if (!timed || lines.empty() || position < 0)
        return -1;
    // The last line that has begun.
    int found = -1;
    size_t low = 0;
    size_t high = lines.size();
    while (low < high) {
        const size_t mid = (low + high) / 2;
        if (lines[mid].time <= position) {
            found = int(mid);
            low = mid + 1;
        } else {
            high = mid;
        }
    }
    return found;
}

} // namespace music
