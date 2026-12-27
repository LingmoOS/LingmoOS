// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "coverart.h"
#include "library.h"

#include "base/event_loop.h"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

using namespace music;

namespace {

void check(bool ok, const char* message)
{
    if (!ok) {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(1);
    }
}

// A one-second silent mono 16-bit WAV; mpv reads it headless.
std::string writeWav(const std::string& path)
{
    std::ofstream file(path, std::ios::binary);
    const uint32_t sampleRate = 8000;
    const uint32_t samples = sampleRate; // one second
    const uint32_t dataSize = samples * 2;
    const uint32_t chunkSize = 36 + dataSize;
    auto u32 = [&file](uint32_t value) {
        for (int i = 0; i < 4; ++i)
            file.put(char((value >> (8 * i)) & 0xFF));
    };
    auto u16 = [&file](uint32_t value) {
        file.put(char(value & 0xFF));
        file.put(char((value >> 8) & 0xFF));
    };
    file.write("RIFF", 4);
    u32(chunkSize);
    file.write("WAVEfmt ", 8);
    u32(16);
    u16(1); // PCM
    u16(1); // mono
    u32(sampleRate);
    u32(sampleRate * 2); // byte rate
    u16(2);              // block align
    u16(16);             // bits
    file.write("data", 4);
    u32(dataSize);
    for (uint32_t i = 0; i < samples; ++i)
        u16(0);
    return path;
}

// A tiny but valid 1x1 grey PNG.
std::vector<uint8_t> tinyPng()
{
    // PNG signature + IHDR + IDAT(zlib stored) + IEND, built by hand.
    const uint8_t crcIgnored[] = {0x00, 0x00, 0x00, 0x00};
    (void)crcIgnored;
    // A real minimal PNG (89 50 4E 47 ...) with a 1x1 pixel, CRCs valid.
    // Generated once; the CRCs are precomputed constants.
    const uint8_t png[] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D,
                           0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01,
                           0x08, 0x02, 0x00, 0x00, 0x00, 0x90, 0x77, 0x53, 0xDE, 0x00, 0x00, 0x00,
                           0x0C, 0x49, 0x44, 0x41, 0x54, 0x08, 0xD7, 0x63, 0xF8, 0xCF, 0xC0, 0x00,
                           0x00, 0x03, 0x01, 0x01, 0x00, 0x18, 0xDD, 0x8D, 0xB0, 0x00, 0x00, 0x00,
                           0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82};
    return {std::begin(png), std::end(png)};
}

// An mp3-shaped file: an ID3v2.3 tag carrying APIC with the PNG.
std::string writeMp3WithCover(const std::string& path)
{
    const std::vector<uint8_t> png = tinyPng();
    std::vector<uint8_t> tag;
    tag.insert(tag.end(), {'I', 'D', '3', 0x03, 0x00, 0x00});
    // Frame APIC: encoding 0, "image/png", 0, description "", data.
    std::vector<uint8_t> frame;
    frame.insert(frame.end(), {'A', 'P', 'I', 'C'});
    uint32_t frameSize = uint32_t(1 + 9 + 1 + 1 + 1 + png.size()); // enc+mime(9)+0+type+desc(1)+data
    for (int shift = 24; shift >= 0; shift -= 8)
        frame.push_back(char((frameSize >> shift) & 0xFF));
    frame.push_back(0x00);
    frame.push_back(0x00); // flags
    frame.push_back(0x00); // encoding
    const char mime[] = "image/png";
    frame.insert(frame.end(), mime, mime + sizeof(mime) - 1);
    frame.push_back(0x00);
    frame.push_back(0x03); // front cover
    frame.push_back(0x00); // empty description
    frame.insert(frame.end(), png.begin(), png.end());
    // Tag size, syncsafe.
    const uint32_t body = uint32_t(frame.size());
    tag.push_back(char((body >> 21) & 0x7F));
    tag.push_back(char((body >> 14) & 0x7F));
    tag.push_back(char((body >> 7) & 0x7F));
    tag.push_back(char(body & 0x7F));
    tag.insert(tag.end(), frame.begin(), frame.end());
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(tag.data()), std::streamsize(tag.size()));
    file.write("\xFF\xFB\x90\x64", 4); // an mpeg frame header, so mpv sees audio
    return path;
}

} // namespace

int main()
{
    Lingmo::base::EventLoop loop;
    const std::string dir = std::filesystem::temp_directory_path() / "lingmo-music-library-test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);

    // Cover extraction from a hand-built ID3v2 tag.
    const std::string mp3 = writeMp3WithCover((std::filesystem::path(dir) / "song.mp3").string());
    const std::string cover = coverart::findCover(mp3);
    check(!cover.empty(), "embedded cover found");
    check(std::filesystem::exists(cover), "cover written to the cache");
    check(cover.find(".png") != std::string::npos, "png kept as png");
    // Stable: a second call returns the same cached file.
    check(coverart::findCover(mp3) == cover, "cover cache stable");
    // No cover where there is none.
    const std::string wav = writeWav((std::filesystem::path(dir) / "quiet.wav").string());
    check(coverart::findCover(wav).empty(), "no invented cover");

    // The library: import, scan through mpv, dedupe, persistence.
    MusicLibrary library;
    library.setStateDirectory((std::filesystem::path(dir) / "state").string());
    std::vector<uint64_t> added;
    library.onTrackAdded = [&added](const Track& track) { added.push_back(track.id); };
    int progressSeen = 0;
    library.onScanProgress = [&progressSeen](int imported, int total) {
        if (imported == total && total == 2)
            ++progressSeen;
    };
    bool finished = false;
    library.onScanFinished = [&finished] { finished = true; };
    library.addFiles({mp3, wav});
    check(library.tracks().size() == 2, "two tracks queued");
    check(library.tracks()[0].duration == 0, "duration arrives with the scan");
    library.addFiles({wav}); // dedupe by path
    check(library.tracks().size() == 2, "duplicate import skipped");
    // The scan reports on the loop; quit once it finished.
    loop.startTimer(std::chrono::seconds(30), false, [&loop] { loop.quit(1); }); // guard
    library.onScanFinished = [&finished, &loop] {
        finished = true;
        loop.quit(0);
    };
    const int exitCode = loop.run();
    check(exitCode == 0, "scan finished before the guard");
    check(finished && progressSeen == 1, "scan progress reached the end");
    check(added.size() == 2, "both tracks announced");
    check(library.tracks()[1].duration >= 1, "wav duration scanned");

    // Likes, recents and the default list.
    library.setLiked(library.tracks()[0].id, true);
    check(library.favorites().size() == 1, "favourite tracked");
    library.markPlayed(library.tracks()[1].id);
    check(library.recents().size() == 1 && library.recents()[0].id == library.tracks()[1].id,
          "recents ordered by play");
    const uint64_t listId = library.createPlaylist("我的列表");
    library.addToPlaylist(listId, library.tracks()[0].id);
    check(library.playlist(listId) && library.playlist(listId)->trackIds.size() == 1, "playlist filled");
    check(library.defaultQueue().size() == 2, "default queue falls back to all tracks");

    // Persistence roundtrip into a second library.
    check(library.save(), "library saved");
    MusicLibrary reloaded;
    reloaded.setStateDirectory((std::filesystem::path(dir) / "state").string());
    check(reloaded.load(), "library loaded");
    check(reloaded.tracks().size() == 2, "tracks persisted");
    check(reloaded.tracks()[0].liked, "like persisted");
    check(reloaded.playlist(listId) && reloaded.playlist(listId)->name == "我的列表", "playlist persisted");
    check(reloaded.stateFilePath() == library.stateFilePath(), "same state file");

    std::filesystem::remove_all(dir);
    std::cout << "Library import, scan, cover cache and persistence passed\n";
}
