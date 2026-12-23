// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Full-screen blue error screen shown while the desktop compositor is being
// restarted after an unexpected exit. It takes the DRM displays directly: the
// compositor that would own them is gone, and the session has started this
// helper in its place. It stays alive until the session stops it and starts
// the new compositor, so the DRM master is released at exactly that point.

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <string_view>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <unistd.h>
#include <utility>
#include <vector>

#include <ft2build.h>
#include FT_FREETYPE_H
#include <fontconfig/fontconfig.h>

#include <drm_fourcc.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

// libseat.h ships without extern "C" guards.
extern "C" {
#include <libseat.h>
}

namespace {

struct Rgb {
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

constexpr Rgb kBackground {0x00, 0x78, 0xD7};
constexpr Rgb kForeground {0xFF, 0xFF, 0xFF};

uint32_t pixelOf(Rgb color)
{
    return (0xFFu << 24) | (uint32_t(color.r) << 16) | (uint32_t(color.g) << 8)
            | uint32_t(color.b);
}

void blendPixel(uint32_t &pixel, Rgb color, uint32_t coverage)
{
    if (coverage == 0)
        return;
    if (coverage > 255)
        coverage = 255;
    const uint32_t inverse = 255 - coverage;
    const uint32_t r = (pixel >> 16) & 0xFF;
    const uint32_t g = (pixel >> 8) & 0xFF;
    const uint32_t b = pixel & 0xFF;
    const uint32_t outR = (r * inverse + color.r * coverage + 127) / 255;
    const uint32_t outG = (g * inverse + color.g * coverage + 127) / 255;
    const uint32_t outB = (b * inverse + color.b * coverage + 127) / 255;
    pixel = (pixel & 0xFF000000u) | (outR << 16) | (outG << 8) | outB;
}

void fillRect(uint32_t *pixels, int width, int height, int stride,
              int x, int y, int rectWidth, int rectHeight, Rgb color, uint32_t alpha)
{
    const int x0 = std::max(0, x);
    const int y0 = std::max(0, y);
    const int x1 = std::min(width, x + rectWidth);
    const int y1 = std::min(height, y + rectHeight);
    for (int row = y0; row < y1; ++row) {
        uint32_t *line = pixels + size_t(row) * size_t(stride);
        for (int col = x0; col < x1; ++col)
            blendPixel(line[col], color, alpha);
    }
}

template<typename Function>
void forEachCodepoint(std::string_view text, Function &&function)
{
    size_t index = 0;
    while (index < text.size()) {
        const unsigned char lead = static_cast<unsigned char>(text[index]);
        uint32_t codepoint = 0xFFFD;
        size_t extra = 0;
        if (lead < 0x80) {
            codepoint = lead;
        } else if ((lead & 0xE0) == 0xC0) {
            codepoint = lead & 0x1F;
            extra = 1;
        } else if ((lead & 0xF0) == 0xE0) {
            codepoint = lead & 0x0F;
            extra = 2;
        } else if ((lead & 0xF8) == 0xF0) {
            codepoint = lead & 0x07;
            extra = 3;
        }
        if (extra > 0) {
            if (index + extra >= text.size()) {
                codepoint = 0xFFFD;
                extra = 0;
            } else {
                for (size_t offset = 1; offset <= extra; ++offset) {
                    const unsigned char next = static_cast<unsigned char>(text[index + offset]);
                    if ((next & 0xC0) != 0x80) {
                        codepoint = 0xFFFD;
                        extra = 0;
                        break;
                    }
                    codepoint = (codepoint << 6) | (next & 0x3F);
                }
            }
        }
        index += extra + 1;
        if (codepoint != '\r')
            function(codepoint);
    }
}

std::string encodeUtf8(uint32_t codepoint)
{
    std::string out;
    if (codepoint < 0x80) {
        out += char(codepoint);
    } else if (codepoint < 0x800) {
        out += char(0xC0 | (codepoint >> 6));
        out += char(0x80 | (codepoint & 0x3F));
    } else if (codepoint < 0x10000) {
        out += char(0xE0 | (codepoint >> 12));
        out += char(0x80 | ((codepoint >> 6) & 0x3F));
        out += char(0x80 | (codepoint & 0x3F));
    } else {
        out += char(0xF0 | (codepoint >> 18));
        out += char(0x80 | ((codepoint >> 12) & 0x3F));
        out += char(0x80 | ((codepoint >> 6) & 0x3F));
        out += char(0x80 | (codepoint & 0x3F));
    }
    return out;
}

std::string readTextFile(const std::string &path, size_t limit = 64 * 1024)
{
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return {};
    std::string content;
    char buffer[4096];
    for (;;) {
        const ssize_t count = ::read(fd, buffer, sizeof(buffer));
        if (count > 0) {
            content.append(buffer, size_t(count));
            if (content.size() >= limit) {
                content.resize(limit);
                break;
            }
            continue;
        }
        if (count < 0 && errno == EINTR)
            continue;
        break;
    }
    ::close(fd);
    return content;
}

class Face
{
public:
    ~Face()
    {
        if (m_face)
            FT_Done_Face(m_face);
        if (m_library)
            FT_Done_FreeType(m_library);
    }

    bool load(const char *family)
    {
        if (!FcInit())
            return false;
        FcPattern *pattern = FcNameParse(reinterpret_cast<const FcChar8 *>(family));
        if (!pattern)
            return false;
        FcConfigSubstitute(nullptr, pattern, FcMatchPattern);
        FcDefaultSubstitute(pattern);
        FcResult result = FcResultNoMatch;
        FcPattern *match = FcFontMatch(nullptr, pattern, &result);
        FcPatternDestroy(pattern);

        FcChar8 *file = nullptr;
        int index = 0;
        if (match) {
            FcPatternGetString(match, FC_FILE, 0, &file);
            FcPatternGetInteger(match, FC_INDEX, 0, &index);
        }
        if (!file) {
            if (match)
                FcPatternDestroy(match);
            return false;
        }
        const bool loaded = FT_Init_FreeType(&m_library) == 0
                && FT_New_Face(m_library, reinterpret_cast<const char *>(file), index, &m_face) == 0;
        if (match)
            FcPatternDestroy(match);
        return loaded && m_face;
    }

    void setSize(int pixels)
    {
        if (m_face && m_size != pixels) {
            FT_Set_Pixel_Sizes(m_face, 0, static_cast<FT_UInt>(pixels));
            m_size = pixels;
        }
    }

    int ascent(int pixels)
    {
        setSize(pixels);
        return int(m_face->size->metrics.ascender >> 6);
    }

    int lineHeight(int pixels)
    {
        setSize(pixels);
        return int((m_face->size->metrics.height + 63) >> 6);
    }

    int width(std::string_view text, int pixels)
    {
        if (!m_face)
            return 0;
        setSize(pixels);
        int total = 0;
        forEachCodepoint(text, [&](uint32_t codepoint) {
            const FT_UInt glyph = glyphIndex(codepoint);
            if (FT_Load_Glyph(m_face, glyph, FT_LOAD_DEFAULT) != 0)
                return;
            total += int(m_face->glyph->advance.x >> 6);
        });
        return total;
    }

    void draw(uint32_t *pixels, int canvasWidth, int canvasHeight, int stride,
              int x, int baseline, std::string_view text, Rgb color, uint32_t alpha,
              int pixelsSize)
    {
        if (!m_face)
            return;
        setSize(pixelsSize);
        int penX = x;
        forEachCodepoint(text, [&](uint32_t codepoint) {
            const FT_UInt glyph = glyphIndex(codepoint);
            if (FT_Load_Glyph(m_face, glyph, FT_LOAD_RENDER) != 0)
                return;
            const FT_GlyphSlot slot = m_face->glyph;
            const FT_Bitmap &bitmap = slot->bitmap;
            if (bitmap.width > 0 && bitmap.rows > 0 && bitmap.buffer) {
                const int left = penX + slot->bitmap_left;
                const int top = baseline - slot->bitmap_top;
                const int pitch = bitmap.pitch;
                for (int row = 0; row < int(bitmap.rows); ++row) {
                    const int y = top + row;
                    if (y < 0 || y >= canvasHeight)
                        continue;
                    const uint8_t *source = bitmap.buffer + row * pitch;
                    for (int column = 0; column < int(bitmap.width); ++column) {
                        const int destX = left + column;
                        if (destX < 0 || destX >= canvasWidth)
                            continue;
                        const uint32_t coverage = uint32_t(source[column]) * alpha / 255;
                        blendPixel(pixels[size_t(y) * size_t(stride) + size_t(destX)],
                                   color, coverage);
                    }
                }
            }
            penX += int(slot->advance.x >> 6);
        });
    }

private:
    FT_UInt glyphIndex(uint32_t codepoint) const
    {
        FT_UInt glyph = FT_Get_Char_Index(m_face, codepoint);
        if (!glyph)
            glyph = FT_Get_Char_Index(m_face, '?');
        return glyph;
    }

    FT_Library m_library = nullptr;
    FT_Face m_face = nullptr;
    int m_size = 0;
};

struct Strings {
    const char *message;
    const char *section;
    const char *footer;
    const char *truncated;
};

bool chineseLocale()
{
    for (const char *name : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        const char *value = std::getenv(name);
        if (value && *value)
            return std::strncmp(value, "zh", 2) == 0;
    }
    return false;
}

Strings uiStrings(bool systemIntegrity)
{
    if (chineseLocale()) {
        if (systemIntegrity) {
            return {
                "你的系统遇到问题，需要重新启动。我们正在检查系统完整性并尝试自动修复。",
                "错误信息",
                "更多信息：journalctl -b",
                "……（更多信息请查看系统日志）",
            };
        }
        return {
            "你的桌面遇到问题，需要重新启动。我们正在收集一些错误信息，随后会为你重新启动。",
            "错误信息",
            "更多信息：journalctl --user -b",
            "……（更多信息请查看系统日志）",
        };
    }
    if (systemIntegrity) {
        return {
            "Your system ran into a problem and needs to restart. We're checking system integrity "
            "and trying to repair it automatically.",
            "Error information",
            "More information: journalctl -b",
            "... (more in the system log)",
        };
    }
    return {
        "Your desktop ran into a problem and needs to restart. We're collecting some error "
        "information, and then we'll restart it for you.",
        "Error information",
        "More information: journalctl --user -b",
        "... (more in the system log)",
    };
}

std::vector<std::string> splitLines(const std::string &text)
{
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t end = text.find('\n', start);
        std::string line = end == std::string::npos ? text.substr(start)
                                                    : text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        lines.push_back(std::move(line));
        if (end == std::string::npos)
            break;
        start = end + 1;
    }
    return lines;
}

bool isBlank(std::string_view text)
{
    for (const char c : text) {
        if (c != ' ' && c != '\t')
            return false;
    }
    return true;
}

std::string cleanLine(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (const char raw : text) {
        const unsigned char c = static_cast<unsigned char>(raw);
        if (c == '\t')
            out += "    ";
        else if (c < 0x20 || c == 0x7F)
            out += ' ';
        else
            out += raw;
    }
    while (!out.empty() && out.back() == ' ')
        out.pop_back();
    if (out.size() > 300)
        out.resize(300);
    return out;
}

std::vector<std::string> wrapParagraph(Face &face, std::string_view paragraph, int pixels,
                                       int maxWidth)
{
    std::vector<std::string> lines;
    std::string line;

    const auto appendWord = [&](const std::string &word) {
        if (word.empty())
            return;
        std::string candidate = line;
        if (!candidate.empty())
            candidate += ' ';
        candidate += word;
        if (face.width(candidate, pixels) <= maxWidth) {
            line = std::move(candidate);
            return;
        }
        if (!line.empty()) {
            lines.push_back(line);
            line.clear();
        }
        if (face.width(word, pixels) <= maxWidth) {
            line = word;
            return;
        }
        // A single word longer than the block: split it between characters.
        std::string piece;
        forEachCodepoint(word, [&](uint32_t codepoint) {
            const std::string bytes = encodeUtf8(codepoint);
            const std::string next = piece + bytes;
            if (!piece.empty() && face.width(next, pixels) > maxWidth) {
                lines.push_back(piece);
                piece = bytes;
            } else {
                piece = next;
            }
        });
        if (!piece.empty())
            line = std::move(piece);
    };

    size_t index = 0;
    while (index < paragraph.size()) {
        while (index < paragraph.size() && paragraph[index] == ' ')
            ++index;
        if (index >= paragraph.size())
            break;
        const size_t start = index;
        while (index < paragraph.size() && paragraph[index] != ' ')
            ++index;
        appendWord(std::string(paragraph.substr(start, index - start)));
    }
    if (!line.empty())
        lines.push_back(line);
    if (lines.empty())
        lines.emplace_back();
    return lines;
}

std::vector<std::string> wrapText(Face &face, std::string_view text, int pixels, int maxWidth)
{
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t end = text.find('\n', start);
        const std::string_view paragraph = end == std::string_view::npos
                ? text.substr(start) : text.substr(start, end - start);
        for (std::string &line : wrapParagraph(face, paragraph, pixels, maxWidth))
            lines.push_back(std::move(line));
        if (end == std::string_view::npos)
            break;
        start = end + 1;
    }
    if (lines.empty())
        lines.emplace_back();
    return lines;
}

std::vector<std::string> prepareReport(const std::string &content)
{
    std::vector<std::string> lines;
    bool previousBlank = false;
    bool anyContent = false;
    for (const std::string &raw : splitLines(content)) {
        std::string line = cleanLine(raw);
        if (isBlank(line)) {
            if (!anyContent || previousBlank)
                continue;
            previousBlank = true;
            lines.emplace_back();
            continue;
        }
        previousBlank = false;
        anyContent = true;
        lines.push_back(std::move(line));
        if (lines.size() >= 200)
            break;
    }
    while (!lines.empty() && lines.back().empty())
        lines.pop_back();
    if (lines.empty())
        lines.emplace_back("The compositor stopped unexpectedly.");
    return lines;
}

void paintScreen(uint32_t *pixels, int width, int height, int stride, Face &face,
                 const std::vector<std::string> &reportLines, bool systemIntegrity)
{
    for (int row = 0; row < height; ++row)
        std::fill_n(pixels + size_t(row) * size_t(stride), width, pixelOf(kBackground));

    const Strings strings = uiStrings(systemIntegrity);
    const double scale = std::clamp(height / 1080.0, 0.55, 4.0);
    const int marginX = std::max(40, int(std::lround(width * 0.12)));
    const int top = std::max(32, int(std::lround(height * 0.09)));
    const int contentWidth = std::max(80, width - 2 * marginX);

    int y = top;
    const int faceSize = std::max(30, int(std::lround(128 * scale)));
    face.draw(pixels, width, height, stride, marginX,
              y + face.ascent(faceSize), ":(", kForeground, 255, faceSize);
    y += int(std::lround(faceSize * 1.03));
    y += int(std::lround(30 * scale));

    const int messageSize = std::max(14, int(std::lround(31 * scale)));
    const int messageLine = std::max(messageSize + 4, int(std::lround(messageSize * 1.46)));
    for (const std::string &line : wrapText(face, strings.message, messageSize, contentWidth)) {
        face.draw(pixels, width, height, stride, marginX,
                  y + face.ascent(messageSize), line, kForeground, 255, messageSize);
        y += messageLine;
    }

    y += int(std::lround(38 * scale));
    fillRect(pixels, width, height, stride, marginX, y, contentWidth,
             std::max(1, int(std::lround(2 * scale))), kForeground, 110);
    y += int(std::lround(26 * scale));

    const int sectionSize = std::max(11, int(std::lround(19 * scale)));
    face.draw(pixels, width, height, stride, marginX,
              y + face.ascent(sectionSize), strings.section, kForeground, 210, sectionSize);
    y += face.lineHeight(sectionSize) + int(std::lround(8 * scale));

    const int footerSize = std::max(10, int(std::lround(17 * scale)));
    const int footerBaseline = height - std::max(24, int(std::lround(height * 0.055)));
    const int detailBottom = footerBaseline - face.ascent(footerSize)
            - int(std::lround(22 * scale));

    const int detailSize = std::max(11, int(std::lround(21 * scale)));
    const int detailLine = std::max(detailSize + 4, int(std::lround(detailSize * 1.42)));
    std::vector<std::string> detailLines;
    for (const std::string &raw : reportLines) {
        if (raw.empty()) {
            detailLines.emplace_back();
            continue;
        }
        for (std::string &line : wrapText(face, raw, detailSize, contentWidth))
            detailLines.push_back(std::move(line));
    }

    const int maxDetailLines = std::max(0, (detailBottom - y) / detailLine);
    const bool truncated = detailLines.size() > size_t(maxDetailLines);
    if (truncated && maxDetailLines > 0) {
        detailLines.resize(size_t(maxDetailLines));
        detailLines.back() = strings.truncated;
    }
    for (const std::string &line : detailLines) {
        if (y + detailLine > detailBottom + detailLine)
            break;
        if (!line.empty()) {
            face.draw(pixels, width, height, stride, marginX,
                      y + face.ascent(detailSize), line, kForeground, 240, detailSize);
        }
        y += detailLine;
    }

    face.draw(pixels, width, height, stride, marginX,
              footerBaseline, strings.footer, kForeground, 200, footerSize);
}

bool savePpm(const std::string &path, const std::vector<uint32_t> &pixels, int width, int height)
{
    FILE *file = std::fopen(path.c_str(), "wb");
    if (!file)
        return false;
    std::fprintf(file, "P6\n%d %d\n255\n", width, height);
    std::vector<uint8_t> row(size_t(width) * 3);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const uint32_t value = pixels[size_t(y) * size_t(width) + size_t(x)];
            row[size_t(x) * 3] = uint8_t((value >> 16) & 0xFF);
            row[size_t(x) * 3 + 1] = uint8_t((value >> 8) & 0xFF);
            row[size_t(x) * 3 + 2] = uint8_t(value & 0xFF);
        }
        if (std::fwrite(row.data(), 1, row.size(), file) != row.size()) {
            std::fclose(file);
            return false;
        }
    }
    return std::fclose(file) == 0;
}

struct Seat
{
    libseat *handle = nullptr;
    bool active = false;
    std::vector<std::pair<int, int>> devices;
};

void enableSeat(libseat *, void *userData)
{
    static_cast<Seat *>(userData)->active = true;
}

void disableSeat(libseat *seat, void *)
{
    libseat_disable_seat(seat);
}

bool openSeat(Seat &seat)
{
    static const libseat_seat_listener listener = {
        &enableSeat,
        &disableSeat,
    };
    seat.handle = libseat_open_seat(&listener, &seat);
    if (!seat.handle)
        return false;
    for (int attempt = 0; attempt < 20 && !seat.active; ++attempt) {
        if (libseat_dispatch(seat.handle, 25) < 0)
            break;
    }
    if (!seat.active) {
        libseat_close_seat(seat.handle);
        seat.handle = nullptr;
        return false;
    }
    return true;
}

bool acquireDevice(Seat &seat, const char *path, int &fd)
{
    fd = -1;
    if (seat.handle && seat.active) {
        int deviceId = libseat_open_device(seat.handle, path, &fd);
        if (deviceId >= 0 && fd >= 0) {
            seat.devices.emplace_back(deviceId, fd);
            if (!drmIsMaster(fd) && drmSetMaster(fd) != 0)
                std::fprintf(stderr, "lingmo-crash-screen: cannot become DRM master on %s: %s\n",
                             path, std::strerror(errno));
            return true;
        }
        fd = -1;
    }
    fd = ::open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0)
        return false;
    if (!drmIsMaster(fd) && drmSetMaster(fd) != 0)
        std::fprintf(stderr, "lingmo-crash-screen: cannot become DRM master on %s: %s\n",
                     path, std::strerror(errno));
    return true;
}

bool selectMode(drmModeConnector *connector, drmModeModeInfo &out)
{
    const drmModeModeInfo *best = nullptr;
    for (int index = 0; index < connector->count_modes; ++index) {
        const drmModeModeInfo &mode = connector->modes[index];
        if (mode.type & DRM_MODE_TYPE_PREFERRED) {
            out = mode;
            return true;
        }
        if (!best) {
            best = &mode;
            continue;
        }
        const int64_t area = int64_t(mode.hdisplay) * mode.vdisplay;
        const int64_t bestArea = int64_t(best->hdisplay) * best->vdisplay;
        if (area > bestArea || (area == bestArea && mode.vrefresh > best->vrefresh))
            best = &mode;
    }
    if (!best)
        return false;
    out = *best;
    return true;
}

bool selectCrtc(int fd, drmModeRes *resources, drmModeConnector *connector,
                uint32_t usedCrtcs, uint32_t &crtcId, uint32_t &crtcBit)
{
    std::vector<uint32_t> encoderIds;
    if (connector->encoder_id)
        encoderIds.push_back(connector->encoder_id);
    for (int index = 0; index < connector->count_encoders; ++index) {
        if (std::find(encoderIds.begin(), encoderIds.end(), connector->encoders[index])
            == encoderIds.end())
            encoderIds.push_back(connector->encoders[index]);
    }
    for (const uint32_t encoderId : encoderIds) {
        drmModeEncoder *encoder = drmModeGetEncoder(fd, encoderId);
        if (!encoder)
            continue;
        for (int index = 0; index < resources->count_crtcs; ++index) {
            const uint32_t bit = 1u << index;
            if (!(encoder->possible_crtcs & bit) || (usedCrtcs & bit))
                continue;
            crtcId = resources->crtcs[index];
            crtcBit = bit;
            drmModeFreeEncoder(encoder);
            return true;
        }
        drmModeFreeEncoder(encoder);
    }
    return false;
}

bool createBuffer(int fd, uint32_t width, uint32_t height, uint32_t &handle,
                  uint32_t &stride, uint64_t &size, void *&mapped)
{
    drm_mode_create_dumb create {};
    create.width = width;
    create.height = height;
    create.bpp = 32;
    if (ioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &create) != 0)
        return false;
    handle = create.handle;
    stride = create.pitch;
    size = create.size;

    drm_mode_map_dumb mapRequest {};
    mapRequest.handle = handle;
    if (ioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &mapRequest) != 0) {
        drm_mode_destroy_dumb destroy {};
        destroy.handle = handle;
        ioctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &destroy);
        return false;
    }
    mapped = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, mapRequest.offset);
    if (mapped == MAP_FAILED) {
        mapped = nullptr;
        drm_mode_destroy_dumb destroy {};
        destroy.handle = handle;
        ioctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &destroy);
        return false;
    }
    return true;
}

bool addFramebuffer(int fd, uint32_t width, uint32_t height, uint32_t stride,
                    uint32_t handle, uint32_t &framebufferId)
{
    uint32_t handles[4] = { handle, 0, 0, 0 };
    uint32_t strides[4] = { stride, 0, 0, 0 };
    uint32_t offsets[4] = { 0, 0, 0, 0 };
    if (drmModeAddFB2(fd, width, height, DRM_FORMAT_XRGB8888, handles, strides, offsets,
                      &framebufferId, 0) == 0)
        return true;
    return drmModeAddFB(fd, width, height, 24, 32, stride, handle, &framebufferId) == 0;
}

struct Buffer
{
    int fd = -1;
    uint32_t framebuffer = 0;
    uint32_t handle = 0;
    void *mapped = nullptr;
};

bool presentOnDevice(int fd, Face &face, const std::vector<std::string> &reportLines,
                     bool systemIntegrity, std::vector<Buffer> &kept)
{
    drmModeRes *resources = drmModeGetResources(fd);
    if (!resources)
        return false;
    if (resources->count_crtcs <= 0 || resources->count_connectors <= 0) {
        drmModeFreeResources(resources);
        return false;
    }

    uint32_t usedCrtcs = 0;
    bool presented = false;
    for (int index = 0; index < resources->count_connectors; ++index) {
        drmModeConnector *connector = drmModeGetConnector(fd, resources->connectors[index]);
        if (!connector)
            continue;
        if (connector->connection != DRM_MODE_CONNECTED
            || connector->count_modes <= 0 || connector->count_encoders <= 0) {
            drmModeFreeConnector(connector);
            continue;
        }
        drmModeModeInfo mode {};
        uint32_t crtcId = 0;
        uint32_t crtcBit = 0;
        if (!selectMode(connector, mode)
            || !selectCrtc(fd, resources, connector, usedCrtcs, crtcId, crtcBit)) {
            drmModeFreeConnector(connector);
            continue;
        }

        uint32_t handle = 0;
        uint32_t stride = 0;
        uint64_t size = 0;
        void *mapped = nullptr;
        if (!createBuffer(fd, mode.hdisplay, mode.vdisplay, handle, stride, size, mapped)) {
            std::fprintf(stderr, "lingmo-crash-screen: cannot allocate a %ux%u buffer: %s\n",
                         mode.hdisplay, mode.vdisplay, std::strerror(errno));
            drmModeFreeConnector(connector);
            continue;
        }
        if (stride < uint64_t(mode.hdisplay) * 4) {
            std::fprintf(stderr, "lingmo-crash-screen: unexpected stride %u\n", stride);
            drmModeFreeConnector(connector);
            continue;
        }

        paintScreen(static_cast<uint32_t *>(mapped), int(mode.hdisplay), int(mode.vdisplay),
                    int(stride / 4), face, reportLines, systemIntegrity);

        uint32_t framebufferId = 0;
        if (!addFramebuffer(fd, mode.hdisplay, mode.vdisplay, stride, handle, framebufferId)) {
            std::fprintf(stderr, "lingmo-crash-screen: cannot add a framebuffer: %s\n",
                         std::strerror(errno));
            drmModeFreeConnector(connector);
            continue;
        }

        const int result = drmModeSetCrtc(fd, crtcId, framebufferId, 0, 0,
                                          &connector->connector_id, 1, &mode);
        if (result != 0) {
            std::fprintf(stderr, "lingmo-crash-screen: cannot set mode on connector %u: %s\n",
                         connector->connector_id, std::strerror(errno));
            drmModeFreeConnector(connector);
            continue;
        }

        usedCrtcs |= crtcBit;
        presented = true;
        Buffer buffer;
        buffer.fd = fd;
        buffer.framebuffer = framebufferId;
        buffer.handle = handle;
        buffer.mapped = mapped;
        kept.push_back(buffer);
        drmModeFreeConnector(connector);
    }
    drmModeFreeResources(resources);
    return presented;
}

struct Options {
    std::string reportPath;
    std::string previewPath;
    int previewWidth = 1920;
    int previewHeight = 1080;
};

bool parseOptions(int argc, char **argv, Options &options)
{
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument = argv[index];
        if (argument == "--report" && index + 1 < argc) {
            options.reportPath = argv[++index];
        } else if (argument == "--preview" && index + 1 < argc) {
            options.previewPath = argv[++index];
        } else if (argument == "--size" && index + 1 < argc) {
            const std::string value = argv[++index];
            const size_t x = value.find('x');
            if (x == std::string::npos)
                return false;
            try {
                options.previewWidth = std::stoi(value.substr(0, x));
                options.previewHeight = std::stoi(value.substr(x + 1));
            } catch (...) {
                return false;
            }
            if (options.previewWidth < 320 || options.previewHeight < 240)
                return false;
        } else {
            return false;
        }
    }
    return !options.reportPath.empty();
}

void printUsage(const char *program)
{
    std::fprintf(stderr,
                 "Usage: %s --report <file> [--preview <out.ppm> --size <width>x<height>]\n",
                 program);
}

} // namespace

int main(int argc, char **argv)
{
    ::signal(SIGPIPE, SIG_IGN);

    // Do not outlive the session that shows us: if it goes away without
    // stopping us, release the DRM master at once for the next session.
    const pid_t parent = ::getppid();
    ::prctl(PR_SET_PDEATHSIG, SIGTERM);
    if (::getppid() != parent)
        return 0;

    Options options;
    if (!parseOptions(argc, argv, options)) {
        printUsage(argv[0]);
        return 2;
    }

    std::string report = readTextFile(options.reportPath);
    if (report.empty())
        report = "The desktop compositor stopped unexpectedly.\n";
    const std::vector<std::string> reportLines = prepareReport(report);
    const bool systemIntegrity = report.find("SYSTEM_INTEGRITY_FAILED") != std::string::npos;

    Face face;
    if (!face.load("sans-serif")) {
        std::fprintf(stderr, "lingmo-crash-screen: cannot load a font\n");
        return 1;
    }

    if (!options.previewPath.empty()) {
        const int height = options.previewHeight;
        const int width = options.previewWidth;
        std::vector<uint32_t> pixels(size_t(width) * size_t(height));
        paintScreen(pixels.data(), width, height, width, face, reportLines, systemIntegrity);
        if (!savePpm(options.previewPath, pixels, width, height)) {
            std::fprintf(stderr, "lingmo-crash-screen: cannot write %s\n",
                         options.previewPath.c_str());
            return 1;
        }
        return 0;
    }

    Seat seat;
    if (!openSeat(seat))
        std::fprintf(stderr, "lingmo-crash-screen: no seat; trying direct DRM access\n");

    drmDevicePtr devices[32] = {};
    const int deviceCount = drmGetDevices2(0, devices, 32);
    if (deviceCount < 0) {
        std::fprintf(stderr, "lingmo-crash-screen: cannot enumerate DRM devices\n");
        return 1;
    }

    std::vector<Buffer> kept;
    bool presented = false;
    for (int index = 0; index < deviceCount; ++index) {
        drmDevicePtr device = devices[index];
        if (!(device->available_nodes & (1 << DRM_NODE_PRIMARY)))
            continue;
        const char *path = device->nodes[DRM_NODE_PRIMARY];
        if (!path)
            continue;
        int fd = -1;
        if (!acquireDevice(seat, path, fd))
            continue;
        if (presentOnDevice(fd, face, reportLines, systemIntegrity, kept))
            presented = true;
        else
            ::close(fd);
    }
    drmFreeDevices(devices, deviceCount);

    if (!presented) {
        std::fprintf(stderr, "lingmo-crash-screen: no usable DRM output\n");
        return 1;
    }

    // Hold the blue frame until the session stops us for the new compositor.
    for (;;)
        pause();
}
