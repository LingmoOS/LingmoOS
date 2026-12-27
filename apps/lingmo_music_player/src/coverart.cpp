// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "coverart.h"

#include "base/paths.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace music {
namespace coverart {

namespace {

constexpr size_t kMaxFileBytes = 48 * 1024 * 1024; // cap what we read into memory

bool isJpeg(const uint8_t* data, size_t size)
{
    return size >= 3 && data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF;
}

bool isPng(const uint8_t* data, size_t size)
{
    return size >= 8 && data[0] == 0x89 && data[1] == 'P' && data[2] == 'N' && data[3] == 'G';
}

bool isPicture(const uint8_t* data, size_t size)
{
    return isJpeg(data, size) || isPng(data, size);
}

std::vector<uint8_t> readFileBytes(const std::string& path)
{
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || size == 0 || size > kMaxFileBytes)
        return {};
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return {};
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    file.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size()));
    if (file.gcount() != std::streamsize(bytes.size()))
        bytes.resize(size_t(std::max<std::streamsize>(0, file.gcount())));
    return bytes;
}

uint32_t readBig32(const uint8_t* data, size_t offset)
{
    return (uint32_t(data[offset]) << 24) | (uint32_t(data[offset + 1]) << 16)
         | (uint32_t(data[offset + 2]) << 8) | uint32_t(data[offset + 3]);
}

uint32_t readBig24(const uint8_t* data, size_t offset)
{
    return (uint32_t(data[offset]) << 16) | (uint32_t(data[offset + 1]) << 8) | uint32_t(data[offset + 2]);
}

uint64_t readBig64(const uint8_t* data, size_t offset)
{
    return (uint64_t(readBig32(data, offset)) << 32) | readBig32(data, offset + 4);
}

// A four-character code as text.
std::string tag4(const uint8_t* data, size_t offset)
{
    return {reinterpret_cast<const char*>(data + offset), 4};
}

// The first JPEG or PNG blob among the candidates, front cover first.
std::vector<uint8_t> pickPicture(std::vector<std::vector<uint8_t>> candidates)
{
    for (auto it = candidates.begin(); it != candidates.end();) {
        if (!isPicture(it->data(), it->size()))
            it = candidates.erase(it);
        else
            ++it;
    }
    for (const auto& picture : candidates) {
        // The front cover: the JPEG starts with the usual JFIF header.
        if (picture.size() > 6 && picture[3] == 0xE0)
            return picture;
    }
    return candidates.empty() ? std::vector<uint8_t> {} : candidates.front();
}

// ---- ID3v2 (mp3, also AAC/WAV wrappers) ---------------------------------

// A syncsafe integer: four 7-bit chunks.
uint32_t syncsafe(const uint8_t* data)
{
    return (uint32_t(data[0] & 0x7F) << 21) | (uint32_t(data[1] & 0x7F) << 14)
         | (uint32_t(data[2] & 0x7F) << 7) | uint32_t(data[3] & 0x7F);
}

std::vector<uint8_t> id3Pictures(const uint8_t* data, size_t size)
{
    std::vector<std::vector<uint8_t>> found;
    if (size < 10 || std::memcmp(data, "ID3", 3) != 0)
        return {};
    const uint8_t version = data[3];
    if (version < 2 || version > 4)
        return {};
    const uint32_t tagSize = syncsafe(data + 6);
    const size_t tagEnd = std::min<size_t>(size, 10 + tagSize);
    size_t pos = 10;
    // Skip the extended header when there is one.
    if ((data[5] & 0x40) && pos + 4 <= tagEnd) {
        const uint32_t extSize = version >= 4 ? syncsafe(data + pos) : readBig32(data, pos);
        pos += extSize;
    }
    const size_t idLength = version == 2 ? 3 : 4;
    const size_t headerLength = version == 2 ? 6 : 10;
    while (pos + headerLength <= tagEnd) {
        const std::string id = tag4(data, pos).substr(0, idLength);
        if (id[0] == '\0')
            break; // padding
        uint32_t frameSize = 0;
        if (version == 2)
            frameSize = readBig24(data, pos + 3);
        else if (version == 4)
            frameSize = syncsafe(data + pos + 4);
        else
            frameSize = readBig32(data, pos + 4);
        pos += headerLength;
        if (frameSize == 0 || pos + frameSize > tagEnd)
            break;
        const uint8_t* frame = data + pos;
        const size_t frameSizeT = frameSize;
        if ((id == "APIC" && version >= 3) || (id == "PIC" && version == 2)) {
            // <encoding> <mime (or 3-char format)> <type> <description> <data>
            size_t p = 1; // the encoding byte
            if (version == 2) {
                p += 3; // "JPG"/"PNG"
            } else {
                while (p < frameSizeT && frame[p] != '\0')
                    ++p;
                ++p; // the mime's terminator
            }
            ++p; // the picture type
            // The description ends with one or two nulls by the encoding.
            const uint8_t encoding = frame[0];
            if (encoding == 1 || encoding == 2) { // UTF-16
                while (p + 1 < frameSizeT && !(frame[p] == '\0' && frame[p + 1] == '\0'))
                    p += 2;
                p += 2;
            } else {
                while (p < frameSizeT && frame[p] != '\0')
                    ++p;
                ++p;
            }
            if (p < frameSizeT)
                found.emplace_back(frame + p, frame + frameSizeT);
        } else if ((id == "USLT" || id == "ULT") && version >= 2) {
            // Lyrics: not a picture; parsed by lyrics.cpp on demand.
        }
        pos += frameSize;
    }
    return pickPicture(std::move(found));
}

// ---- FLAC ---------------------------------------------------------------

std::vector<uint8_t> flacPictures(const uint8_t* data, size_t size)
{
    std::vector<std::vector<uint8_t>> found;
    if (size < 8 || std::memcmp(data, "fLaC", 4) != 0)
        return {};
    size_t pos = 4;
    while (pos + 4 <= size) {
        const bool last = data[pos] & 0x80;
        const uint8_t type = data[pos] & 0x7F;
        const uint32_t blockLength = readBig24(data, pos + 1);
        pos += 4;
        if (pos + blockLength > size)
            break;
        if (type == 6) { // PICTURE
            const uint8_t* block = data + pos;
            size_t p = 4; // the picture type
            const uint32_t mimeLength = readBig32(block, p);
            p += 4 + mimeLength;
            if (p + 4 > blockLength)
                break;
            const uint32_t descriptionLength = readBig32(block, p);
            p += 4 + descriptionLength + 16; // width, height, depth, colours
            if (p + 4 > blockLength)
                break;
            const uint32_t dataLength = readBig32(block, p);
            p += 4;
            if (p + dataLength <= blockLength)
                found.emplace_back(block + p, block + p + dataLength);
        }
        if (last)
            break;
        pos += blockLength;
    }
    return pickPicture(std::move(found));
}

// ---- Ogg (Vorbis/Opus/FLAC-in-Ogg) --------------------------------------

std::vector<uint8_t> oggPictures(const uint8_t* data, size_t size)
{
    if (size < 4 || std::memcmp(data, "OggS", 4) != 0)
        return {};
    // The vorbis comment holds METADATA_BLOCK_PICTURE= base64. Find it and
    // decode until a character that is not base64.
    const std::string key = "METADATA_BLOCK_PICTURE=";
    std::vector<uint8_t> bytes(size);
    std::memcpy(bytes.data(), data, size);
    // Search raw, then decode what follows.
    size_t pos = 0;
    while (true) {
        auto it = std::search(bytes.begin() + pos, bytes.end(), key.begin(), key.end());
        if (it == bytes.end())
            return {};
        size_t start = size_t(it - bytes.begin()) + key.size();
        static const std::string alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string encoded;
        while (start < bytes.size()) {
            const char c = char(bytes[start]);
            if (c == '=' || alphabet.find(c) == std::string::npos)
                break;
            encoded.push_back(c);
            ++start;
        }
        if (encoded.size() < 8)
            return {};
        // Decode base64.
        std::vector<uint8_t> decoded;
        decoded.reserve(encoded.size() / 4 * 3);
        int value = 0;
        int bits = 0;
        for (const char c : encoded) {
            const size_t index = alphabet.find(c);
            value = (value << 6) | int(index);
            bits += 6;
            if (bits >= 8) {
                bits -= 8;
                decoded.push_back(uint8_t((value >> bits) & 0xFF));
            }
        }
        // The base64 payload is a METADATA_BLOCK_PICTURE structure.
        if (decoded.size() > 32) {
            size_t p = 4; // picture type
            const uint32_t mimeLength = readBig32(decoded.data(), p);
            p += 4 + mimeLength;
            if (p + 4 <= decoded.size()) {
                const uint32_t descriptionLength = readBig32(decoded.data(), p);
                p += 4 + descriptionLength + 16;
                if (p + 4 <= decoded.size()) {
                    const uint32_t dataLength = readBig32(decoded.data(), p);
                    p += 4;
                    if (p + dataLength <= decoded.size()) {
                        std::vector<uint8_t> picture(decoded.begin() + p, decoded.begin() + p + dataLength);
                        if (isPicture(picture.data(), picture.size()))
                            return picture;
                    }
                }
            }
        }
        pos = start;
    }
}

// ---- MP4 / M4A ----------------------------------------------------------

bool atomIs(const uint8_t* data, size_t offset, const char* name)
{
    return tag4(data, offset) == name;
}

// Walks into the atoms along `path` ("moov.udta.meta.ilst"), skipping mdat.
const uint8_t* findAtom(const uint8_t* data, size_t size, const std::vector<std::string>& path, size_t& outSize)
{
    if (path.empty()) {
        outSize = size;
        return data;
    }
    size_t pos = 0;
    while (pos + 8 <= size) {
        uint64_t atomSize = readBig32(data, pos);
        const std::string name = tag4(data, pos + 4);
        size_t header = 8;
        if (atomSize == 1) { // 64-bit size
            if (pos + 16 > size)
                break;
            atomSize = readBig64(data, pos + 8);
            header = 16;
        } else if (atomSize == 0) {
            atomSize = size - pos;
        }
        if (atomSize < header || pos + atomSize > size)
            break;
        if (name == path.front()) {
            // meta carries a 4-byte version/flags before its children.
            size_t inner = header;
            if (name == "meta")
                inner += 4;
            if (inner < atomSize) {
                size_t childSize = 0;
                const uint8_t* child = findAtom(data + pos + inner, atomSize - inner,
                                                std::vector<std::string>(path.begin() + 1, path.end()), childSize);
                if (child) {
                    outSize = childSize;
                    return child;
                }
            }
        }
        pos += atomSize;
    }
    return nullptr;
}

std::vector<uint8_t> mp4Pictures(const uint8_t* data, size_t size)
{
    size_t ilstSize = 0;
    const uint8_t* ilst = findAtom(data, size, {"moov", "udta", "meta", "ilst"}, ilstSize);
    if (!ilst)
        return {};
    std::vector<std::vector<uint8_t>> found;
    size_t pos = 0;
    while (pos + 8 <= ilstSize) {
        const uint32_t itemSize = readBig32(ilst, pos);
        if (itemSize < 8 || pos + itemSize > ilstSize)
            break;
        if (atomIs(ilst, pos + 4, "covr")) {
            // The item's children: a 'data' atom with the picture.
            size_t child = pos + 8;
            while (child + 8 <= pos + itemSize) {
                const uint32_t dataSize = readBig32(ilst, child);
                if (dataSize < 16 || child + dataSize > pos + itemSize)
                    break;
                if (atomIs(ilst, child + 4, "data")) {
                    const uint32_t kind = readBig32(ilst, child + 8) & 0xFFFFFF;
                    const size_t payload = child + 16;
                    const size_t payloadSize = dataSize - 16;
                    if (kind == 13 || kind == 14) // JPEG, PNG
                        found.emplace_back(ilst + payload, ilst + payload + payloadSize);
                }
                child += dataSize;
            }
        }
        pos += itemSize;
    }
    return pickPicture(std::move(found));
}

// ---- cache --------------------------------------------------------------

std::string hashPath(const std::string& path)
{
    // FNV-1a 64, as a hex string; stable across runs.
    uint64_t hash = 14695981039346656037ull;
    for (const char c : path) {
        hash ^= uint8_t(c);
        hash *= 1099511628211ull;
    }
    char buffer[20];
    std::snprintf(buffer, sizeof(buffer), "%016llx", (unsigned long long)hash);
    return buffer;
}

std::vector<std::string> folderCovers(const std::string& path)
{
    std::filesystem::path folder = std::filesystem::path(path).parent_path();
    for (const char* name : {"cover.jpg", "cover.png", "front.jpg", "front.png", "folder.jpg", "folder.png",
                             "album.jpg", "album.png", "art.jpg", "art.png"}) {
        std::error_code ec;
        const std::filesystem::path candidate = folder / name;
        if (std::filesystem::exists(candidate, ec) && std::filesystem::is_regular_file(candidate, ec))
            return {candidate.string()};
    }
    return {};
}

} // namespace

std::string cacheDirectory()
{
    std::filesystem::path dir = std::filesystem::path(Lingmo::base::paths::cacheHome()) / "lingmo-music-player"
                              / "covers";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir.string();
}

std::string findCover(const std::string& path)
{
    const std::vector<uint8_t> bytes = readFileBytes(path);
    std::vector<uint8_t> picture;
    if (!bytes.empty()) {
        picture = id3Pictures(bytes.data(), bytes.size());
        if (picture.empty())
            picture = flacPictures(bytes.data(), bytes.size());
        if (picture.empty())
            picture = oggPictures(bytes.data(), bytes.size());
        if (picture.empty())
            picture = mp4Pictures(bytes.data(), bytes.size());
    }

    if (!picture.empty()) {
        const char* extension = isPng(picture.data(), picture.size()) ? "png" : "jpg";
        const std::string target = cacheDirectory() + "/" + hashPath(path) + "." + extension;
        // Written once; the hash of the path is the key, so a rewrite is a
        // no-op for the same picture.
        std::error_code ec;
        if (!std::filesystem::exists(target, ec)) {
            std::ofstream file(target, std::ios::binary);
            if (!file)
                return {};
            file.write(reinterpret_cast<const char*>(picture.data()), std::streamsize(picture.size()));
            if (!file)
                return {};
        }
        return target;
    }

    for (const std::string& candidate : folderCovers(path)) {
        std::error_code ec;
        if (std::filesystem::exists(candidate, ec))
            return candidate;
    }
    return {};
}

} // namespace coverart

} // namespace music
