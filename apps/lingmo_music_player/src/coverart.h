// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Embedded album-art extraction. Reads the cover picture out of an audio
// file's own tags — ID3v2 APIC, FLAC PICTURE, Ogg METADATA_BLOCK_PICTURE and
// MP4 covr — writes it into the cache and hands back the file's path, so the
// UI shows it with ImageView. No third-party tag library: the formats are
// small, well-known containers around a JPEG or PNG blob.

#pragma once

#include <string>

namespace music {

namespace coverart {

// The cover for `path`: the embedded picture written as a JPEG or PNG file
// under the covers cache, else a cover.jpg / front.png / folder.png beside
// the audio file. Empty when there is none. Safe to call from any thread.
std::string findCover(const std::string& path);

// The directory covers are written into (~/.cache/lingmo-music-player/covers).
std::string cacheDirectory();

} // namespace coverart

} // namespace music
