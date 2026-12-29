// Copyright 2018 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Upstream: chromium/src/ash/display/cros_display_config.cc
// Revision: 7acd40ddefff49c9d36144999aafdbb674dbd07a
//
// Adapted for Cutefish: built on the compositor's native display requests.

#include "lingmo/display/output_model.h"

#include <algorithm>
#include <charconv>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <map>
#include <set>

#include "framework_i18n.h"

using Lingmo::framework::tr;
using Lingmo::i18n::format;

namespace Lingmo::Display {

namespace {

struct Rect
{
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    bool isEmpty() const { return width <= 0 || height <= 0; }
    // At least one pixel in common; an empty rectangle intersects nothing.
    bool intersects(const Rect& other) const
    {
        return !isEmpty() && !other.isEmpty() && x < other.x + other.width && other.x < x + width
               && y < other.y + other.height && other.y < y + height;
    }
};

} // namespace

OutputModel::OutputModel() = default;

std::string OutputModel::name(const Entry& entry) const
{
    const auto plainName = [](const Entry& candidate) -> std::string {
        if (candidate.physical.connectionType == 1)
            return tr("Built-in Display");
        // The compositor falls back to the connector when the EDID has no name.
        return candidate.physical.model.empty() ? candidate.physical.connectorName : candidate.physical.model;
    };
    const std::string plain = plainName(entry);
    for (const Entry& other : m_entries) {
        // Two of the same monitor are told apart by where they are plugged in.
        if (other.physical.sessionId != entry.physical.sessionId && plainName(other) == plain
            && !entry.physical.connectorName.empty() && plain != entry.physical.connectorName)
            // TRANSLATORS: a monitor and the port it is plugged into, such as "DELL U2720Q (DP-1)".
            return format(tr("{name} ({connector})"), {{"name", plain}, {"connector", entry.physical.connectorName}});
    }
    return plain;
}

const Mode* OutputModel::selectedMode(const Entry& entry) const
{
    return entry.modeIndex >= 0 && entry.modeIndex < int(entry.physical.modes.size())
               ? &entry.physical.modes[entry.modeIndex]
               : nullptr;
}

std::vector<int> OutputModel::resolutionModes(const Entry& entry) const
{
    std::vector<int> result;
    std::vector<Size> seen;
    for (int i = 0; i < int(entry.physical.modes.size()); ++i) {
        const Mode& mode = entry.physical.modes[i];
        const Size size{mode.width, mode.height};
        if (std::find(seen.begin(), seen.end(), size) == seen.end()) {
            seen.push_back(size);
            result.push_back(i);
        }
    }
    std::stable_sort(result.begin(), result.end(), [&entry](int a, int b) {
        const Mode& x = entry.physical.modes[a];
        const Mode& y = entry.physical.modes[b];
        return int64_t(x.width) * x.height > int64_t(y.width) * y.height;
    });
    return result;
}

std::vector<int> OutputModel::refreshModes(const Entry& entry) const
{
    std::vector<int> result;
    const Mode* selected = selectedMode(entry);
    if (!selected)
        return result;
    for (int i = 0; i < int(entry.physical.modes.size()); ++i) {
        const Mode& mode = entry.physical.modes[i];
        if (mode.width == selected->width && mode.height == selected->height)
            result.push_back(i);
    }
    std::stable_sort(result.begin(), result.end(), [&entry](int a, int b) {
        return entry.physical.modes[a].refreshMilliHz < entry.physical.modes[b].refreshMilliHz;
    });
    return result;
}

std::string OutputModel::name(int row) const
{
    return isRow(row) ? name(m_entries[row]) : std::string();
}

std::string OutputModel::id(int row) const
{
    return isRow(row) ? m_entries[row].physical.sessionId : std::string();
}

bool OutputModel::isEnabled(int row) const
{
    return isRow(row) && m_entries[row].enabled;
}

bool OutputModel::isInternal(int row) const
{
    return isRow(row) && m_entries[row].physical.connectionType == 1;
}

bool OutputModel::isPrimary(int row) const
{
    return isRow(row) && m_entries[row].primary;
}

OutputModel::Point OutputModel::position(int row) const
{
    return isRow(row) ? m_entries[row].position : Point();
}

int OutputModel::rotation(int row) const
{
    if (!isRow(row))
        return None;
    const uint32_t rotation = m_entries[row].rotation;
    return rotation == 0 ? None : rotation == 1 ? Left : rotation == 2 ? Inverted : Right;
}

double OutputModel::scale(int row) const
{
    return isRow(row) ? m_entries[row].scale120 / 120.0 : 1.0;
}

std::vector<std::string> OutputModel::resolutions(int row) const
{
    std::vector<std::string> result;
    if (!isRow(row))
        return result;
    const Entry& entry = m_entries[row];
    for (int index : resolutionModes(entry)) {
        const Mode& mode = entry.physical.modes[index];
        // TRANSLATORS: a screen resolution in pixels, such as "1920 × 1080".
        result.push_back(format(tr("{width} × {height}"),
                                {{"width", std::to_string(mode.width)}, {"height", std::to_string(mode.height)}}));
    }
    return result;
}

int OutputModel::resolutionIndex(int row) const
{
    if (!isRow(row))
        return 0;
    const Entry& entry = m_entries[row];
    const Mode* mode = selectedMode(entry);
    const std::vector<int> resolutions = resolutionModes(entry);
    for (int i = 0; i < int(resolutions.size()); ++i) {
        const Mode& candidate = entry.physical.modes[resolutions[i]];
        if (mode && candidate.width == mode->width && candidate.height == mode->height)
            return i;
    }
    return 0;
}

int OutputModel::recommendedResolutionIndex(int row) const
{
    if (!isRow(row))
        return -1;
    // The display's preferred mode, the one the compositor starts it in.
    const Entry& entry = m_entries[row];
    const std::vector<int> resolutions = resolutionModes(entry);
    for (int i = 0; i < int(resolutions.size()); ++i) {
        const Mode& mode = entry.physical.modes[resolutions[i]];
        for (const Mode& preferred : entry.physical.modes) {
            if (preferred.preferred && mode.width == preferred.width && mode.height == preferred.height)
                return i;
        }
    }
    return -1;
}

double OutputModel::recommendedScale(int row) const
{
    return isRow(row) ? m_entries[row].physical.recommendedScale120 / 120.0 : 1.0;
}

std::vector<std::string> OutputModel::refreshRates(int row) const
{
    std::vector<std::string> result;
    if (!isRow(row))
        return result;
    const Entry& entry = m_entries[row];
    for (int index : refreshModes(entry)) {
        char text[32];
        const auto end = std::to_chars(text, text + sizeof(text), entry.physical.modes[index].refreshMilliHz / 1000.0,
                                       std::chars_format::fixed, 2);
        // TRANSLATORS: a refresh rate, such as "60.00 Hz".
        result.push_back(format(tr("{rate} Hz"), {{"rate", std::string(text, end.ptr)}}));
    }
    return result;
}

int OutputModel::refreshRateIndex(int row) const
{
    if (!isRow(row))
        return -1;
    const std::vector<int> modes = refreshModes(m_entries[row]);
    const auto found = std::find(modes.begin(), modes.end(), m_entries[row].modeIndex);
    return found == modes.end() ? -1 : int(found - modes.begin());
}

std::vector<std::string> OutputModel::replicationSources(int row) const
{
    // TRANSLATORS: the choice that shows other content on this display instead of mirroring another one.
    std::vector<std::string> result{tr("Extend")};
    if (!isRow(row))
        return result;
    for (const Entry& other : m_entries) {
        if (other.physical.sessionId != m_entries[row].physical.sessionId)
            result.push_back(name(other));
    }
    return result;
}

int OutputModel::replicationSourceIndex(int row) const
{
    if (!isRow(row) || m_entries[row].mirrorSource.empty())
        return 0;
    const Entry& entry = m_entries[row];
    int index = 1;
    for (const Entry& other : m_entries) {
        if (other.physical.sessionId == entry.physical.sessionId)
            continue;
        if (other.physical.sessionId == entry.mirrorSource)
            return index;
        ++index;
    }
    return 0;
}

uint32_t OutputModel::capabilities(int row) const
{
    return isRow(row) ? m_entries[row].physical.capabilities : 0;
}

std::vector<double> OutputModel::supportedScales() const
{
    return {1.0, 1.25, 1.5, 1.75, 2.0, 2.5, 3.0, 4.0};
}

std::string OutputModel::drmConnector(int row) const
{
    if (!isRow(row))
        return {};
    const Entry& entry = m_entries[row];
    std::error_code error;
    const std::filesystem::path device = std::filesystem::canonical(entry.physical.devicePath, error);
    if (error || !device.string().starts_with("/dev/dri/card") || entry.physical.connectorName.empty())
        return {};
    return device.filename().string() + "-" + entry.physical.connectorName;
}

void OutputModel::markDirty()
{
    changed.emit();
    if (!m_dirty) {
        m_dirty = true;
        dirtyChanged.emit();
    }
}

bool OutputModel::setEnabled(int row, bool enabled)
{
    if (!isRow(row))
        return false;
    Entry& entry = m_entries[row];
    if (!enabled) {
        const auto count = std::count_if(m_entries.begin(), m_entries.end(), [](const Entry& e) { return e.enabled; });
        if (count <= 1)
            return false;
    }
    if (entry.enabled == enabled)
        return false;
    entry.enabled = enabled;
    m_layoutDirty = true;
    if (!entry.enabled) {
        // A display that showed this one's picture extends the desktop instead.
        for (Entry& mirror : m_entries) {
            if (mirror.mirrorSource == entry.physical.sessionId)
                mirror.mirrorSource.clear();
        }
    }
    if (!entry.enabled && entry.primary) {
        entry.primary = false;
        for (Entry& candidate : m_entries) {
            if (candidate.enabled && candidate.mirrorSource.empty()) {
                candidate.primary = true;
                break;
            }
        }
    }
    markDirty();
    return true;
}

bool OutputModel::setPrimary(int row)
{
    if (!isRow(row))
        return false;
    Entry& entry = m_entries[row];
    if (!entry.enabled || entry.primary)
        return false;
    for (Entry& other : m_entries)
        other.primary = false;
    entry.primary = true;
    markDirty();
    return true;
}

bool OutputModel::setPosition(int row, Point position)
{
    if (!isRow(row) || m_entries[row].position == position)
        return false;
    m_entries[row].position = position;
    m_layoutDirty = true;
    markDirty();
    return true;
}

bool OutputModel::setPositions(const std::vector<Point>& positions)
{
    if (positions.size() != m_entries.size())
        return false;
    bool moved = false;
    for (int row = 0; row < count(); ++row) {
        Entry& entry = m_entries[row];
        if (entry.enabled && entry.mirrorSource.empty() && entry.position != positions[row]) {
            entry.position = positions[row];
            moved = true;
        }
    }
    if (!moved)
        return false;
    m_layoutDirty = true;
    markDirty();
    return true;
}

bool OutputModel::setRotation(int row, int rotation)
{
    if (!isRow(row))
        return false;
    const uint32_t value = rotation == None       ? 0
                           : rotation == Left     ? 1
                           : rotation == Inverted ? 2
                           : rotation == Right    ? 3
                                                  : 99;
    if (value > 3 || m_entries[row].rotation == value)
        return false;
    m_entries[row].rotation = value;
    markDirty();
    return true;
}

bool OutputModel::setScale(int row, double scale)
{
    if (!isRow(row))
        return false;
    const int scale120 = int(std::lround(scale * 120));
    if (scale120 < 120 || scale120 > 480 || m_entries[row].scale120 == uint32_t(scale120))
        return false;
    m_entries[row].scale120 = uint32_t(scale120);
    markDirty();
    return true;
}

bool OutputModel::setResolutionIndex(int row, int index)
{
    if (!isRow(row))
        return false;
    Entry& entry = m_entries[row];
    const std::vector<int> choices = resolutionModes(entry);
    if (index < 0 || index >= int(choices.size()))
        return false;
    const Mode& target = entry.physical.modes[choices[index]];
    const Mode* current = selectedMode(entry);
    const int currentRefresh = current ? current->refreshMilliHz : 0;
    int best = choices[index];
    int difference = INT_MAX;
    for (int i = 0; i < int(entry.physical.modes.size()); ++i) {
        const Mode& candidate = entry.physical.modes[i];
        if (candidate.width == target.width && candidate.height == target.height) {
            const int distance = std::abs(candidate.refreshMilliHz - currentRefresh);
            if (distance < difference) {
                best = i;
                difference = distance;
            }
        }
    }
    if (entry.modeIndex == best)
        return false;
    entry.modeIndex = best;
    markDirty();
    return true;
}

bool OutputModel::setRefreshRateIndex(int row, int index)
{
    if (!isRow(row))
        return false;
    Entry& entry = m_entries[row];
    const std::vector<int> choices = refreshModes(entry);
    if (index < 0 || index >= int(choices.size()) || entry.modeIndex == choices[index])
        return false;
    entry.modeIndex = choices[index];
    markDirty();
    return true;
}

bool OutputModel::setReplicationSourceIndex(int row, int index)
{
    if (!isRow(row))
        return false;
    Entry& entry = m_entries[row];
    std::string source;
    int n = 1;
    for (const Entry& other : m_entries) {
        if (other.physical.sessionId == entry.physical.sessionId)
            continue;
        if (n++ == index) {
            source = other.physical.sessionId;
            break;
        }
    }
    if (entry.mirrorSource == source)
        return false;
    entry.mirrorSource = source;
    m_layoutDirty = true;
    if (!entry.mirrorSource.empty()) {
        // The displays that mirrored this one follow it to its source; a mirror
        // cannot be the source of another.
        for (Entry& mirror : m_entries) {
            if (mirror.mirrorSource == entry.physical.sessionId)
                mirror.mirrorSource = mirror.physical.sessionId == source ? std::string() : source;
        }
    }
    if (entry.primary && !entry.mirrorSource.empty()) {
        // The compositor takes the primary only from a mirror source.
        for (Entry& candidate : m_entries) {
            if (candidate.physical.sessionId == entry.mirrorSource && candidate.enabled
                && candidate.mirrorSource.empty()) {
                entry.primary = false;
                candidate.primary = true;
                break;
            }
        }
    }
    markDirty();
    return true;
}

void OutputModel::setState(const DisplayClient::State& state)
{
    m_applied = state;
    m_dirty = false;
    m_layoutDirty = false;
    std::set<std::string> connected;
    for (const PhysicalDisplay& physical : state.physical)
        connected.insert(physical.sessionId);
    const size_t oldCount = m_entries.size();
    std::erase_if(m_entries, [&connected](const Entry& entry) { return !connected.contains(entry.physical.sessionId); });
    bool rowsAdded = false;
    for (const PhysicalDisplay& physical : state.physical) {
        auto found = std::find_if(m_entries.begin(), m_entries.end(), [&physical](const Entry& entry) {
            return entry.physical.sessionId == physical.sessionId;
        });
        Entry entry = found == m_entries.end() ? Entry() : *found;
        entry.physical = physical;
        entry.enabled = false;
        entry.primary = false;
        entry.mirrorSource.clear();
        for (int i = 0; i < int(physical.modes.size()); ++i) {
            if (physical.modes[i].current) {
                entry.modeIndex = i;
                break;
            }
        }
        for (const LogicalDisplay& logical : state.logical) {
            if (std::find(logical.destinations.begin(), logical.destinations.end(), physical.sessionId)
                == logical.destinations.end())
                continue;
            entry.enabled = true;
            entry.primary = logical.primary && logical.destinations.front() == physical.sessionId;
            entry.position = {logical.x, logical.y};
            entry.scale120 = logical.scale120;
            entry.rotation = logical.rotation;
            if (logical.destinations.front() != physical.sessionId)
                entry.mirrorSource = logical.destinations.front();
            break;
        }
        if (found == m_entries.end()) {
            m_entries.push_back(std::move(entry));
            rowsAdded = true;
        } else {
            *found = std::move(entry);
        }
    }
    if (rowsAdded || m_entries.size() != oldCount)
        rowsChanged.emit();
    changed.emit();
    dirtyChanged.emit();
}

void OutputModel::discard()
{
    const DisplayClient::State applied = m_applied;
    setState(applied);
}

bool OutputModel::needsConfirmation() const
{
    for (const Entry& entry : m_entries) {
        const Mode* mode = selectedMode(entry);
        if (!entry.enabled || !mode || mode->current)
            continue;
        // A display being switched on has no current mode to leave behind.
        for (const Mode& applied : entry.physical.modes) {
            if (applied.current)
                return true;
        }
    }
    return false;
}

std::vector<DisplayRequest> OutputModel::requests() const
{
    std::vector<DisplayRequest> result;
    for (const Entry& entry : m_entries) {
        const Mode* mode = selectedMode(entry);
        if (!mode)
            continue;
        result.push_back({entry.physical.sessionId,
                          entry.enabled,
                          {mode->width, mode->height, mode->refreshMilliHz, mode->pixelClockKHz,
                           mode->horizontalTotal, mode->verticalTotal, mode->flags, mode->preferred, mode->name},
                          entry.scale120,
                          entry.rotation});
    }
    return result;
}

std::string OutputModel::primary() const
{
    for (const Entry& entry : m_entries) {
        if (entry.primary)
            return entry.physical.sessionId;
    }
    return {};
}

OutputModel::Size OutputModel::logicalSize(int row) const
{
    if (!isRow(row))
        return {};
    const Entry& entry = m_entries[row];
    const Mode* mode = selectedMode(entry);
    if (!mode || !entry.scale120)
        return {};
    Size size{mode->width, mode->height};
    if (entry.rotation % 2)
        std::swap(size.width, size.height);
    const int scale = int(entry.scale120);
    return {(size.width * 120 + scale - 1) / scale, (size.height * 120 + scale - 1) / scale};
}

std::vector<Placement> OutputModel::placements() const
{
    if (!m_layoutDirty)
        return m_applied.placements;
    std::vector<Point> positions;
    for (const Entry& entry : m_entries)
        positions.push_back(entry.position);
    return resolve(positions, -1, 0, Snap::Nearest);
}

std::vector<OutputModel::Point> OutputModel::snapPositions(std::vector<Point> positions, int movingRow,
                                                           int tolerance, Snap snap) const
{
    if (positions.size() != m_entries.size() || !isEnabled(movingRow) || !m_entries[movingRow].mirrorSource.empty())
        return {};
    resolve(positions, movingRow, tolerance, snap);
    return positions;
}

static int alignedOffset(int cross, int difference, int tolerance)
{
    int best = cross;
    for (int offset : {0, difference / 2, difference}) {
        const int distance = std::abs(cross - offset);
        if (distance <= tolerance) {
            best = offset;
            tolerance = distance;
        }
    }
    return best;
}

static int edgeCoordinate(const Rect& bounds, OutputModel::Snap snap)
{
    switch (snap) {
    case OutputModel::Snap::Top:
        return bounds.y;
    case OutputModel::Snap::Right:
        return -bounds.x - bounds.width;
    case OutputModel::Snap::Bottom:
        return -bounds.y - bounds.height;
    case OutputModel::Snap::Left:
        return bounds.x;
    case OutputModel::Snap::Nearest:
        return 0;
    }
    return 0;
}

std::vector<Placement> OutputModel::resolve(std::vector<Point>& positions, int movingRow, int tolerance,
                                            Snap snap) const
{
    std::vector<int> remaining;
    std::vector<Rect> bounds(count());
    int primaryRow = -1;
    for (int row = 0; row < count(); ++row) {
        if (!isEnabled(row) || !m_entries[row].mirrorSource.empty())
            continue;
        if (isPrimary(row))
            primaryRow = row;
        const Size size = logicalSize(row);
        bounds[row] = {positions[row].x, positions[row].y, std::max(1, size.width), std::max(1, size.height)};
        remaining.push_back(row);
    }
    if (primaryRow < 0 || remaining.size() < 2)
        return {};
    int root = primaryRow;
    if (root == movingRow)
        root = remaining.front() == movingRow ? remaining[1] : remaining.front();
    std::erase(remaining, root);
    if (movingRow >= 0) {
        std::erase(remaining, movingRow);
        remaining.push_back(movingRow);
    }
    std::vector<int> placed{root};
    std::vector<Placement> result;
    // A monitor further down a chain can precede its neighbor in connector order.
    while (!remaining.empty()) {
        double bestDistance = std::numeric_limits<double>::infinity();
        Placement best;
        Rect bestBounds;
        int next = -1;
        for (int row : remaining) {
            const bool directional = row == movingRow && snap != Snap::Nearest;
            if (directional && remaining.size() > 1)
                continue;
            const Rect& child = bounds[row];
            for (int parentRow : placed) {
                const Rect& parent = bounds[parentRow];
                for (uint32_t edge = 0; edge < 4; ++edge) {
                    if (directional && edge != uint32_t(snap))
                        continue;
                    const bool beside = edge % 2;
                    const int childExtent = beside ? child.height : child.width;
                    const int parentExtent = beside ? parent.height : parent.width;
                    const int overlap = std::min({32, childExtent, parentExtent});
                    int cross = beside ? child.y - parent.y : child.x - parent.x;
                    if (directional)
                        cross = (parentExtent - childExtent) / 2;
                    else if (row == movingRow)
                        cross = alignedOffset(cross, parentExtent - childExtent, tolerance);
                    const int offset = std::clamp(cross, -childExtent + overlap, parentExtent - overlap);
                    const int normal = edge == 0   ? -child.height
                                       : edge == 1 ? parent.width
                                       : edge == 2 ? parent.height
                                                   : -child.width;
                    const Rect candidate{parent.x + (beside ? normal : offset),
                                         parent.y + (beside ? offset : normal), child.width, child.height};
                    const double dx = double(candidate.x) - child.x;
                    const double dy = double(candidate.y) - child.y;
                    const double distance = directional ? edgeCoordinate(parent, snap) : dx * dx + dy * dy;
                    if (distance >= bestDistance)
                        continue;
                    if (std::any_of(placed.begin(), placed.end(), [&](int other) {
                            return candidate.intersects(bounds[other]);
                        }))
                        continue;
                    next = row;
                    bestDistance = distance;
                    best = {id(row), id(parentRow), edge, offset};
                    bestBounds = candidate;
                }
            }
            if (bestDistance == 0)
                break;
        }
        result.push_back(best);
        bounds[next] = bestBounds;
        placed.push_back(next);
        std::erase(remaining, next);
    }
    for (int row : placed)
        positions[row] = {bounds[row].x - bounds[primaryRow].x, bounds[row].y - bounds[primaryRow].y};
    return result;
}

MirrorGroups OutputModel::mirrorGroups() const
{
    MirrorGroups result;
    for (const Entry& entry : m_entries) {
        if (!entry.enabled || entry.mirrorSource.empty())
            continue;
        auto group = std::find_if(result.begin(), result.end(), [&entry](const std::vector<std::string>& members) {
            return members.front() == entry.mirrorSource;
        });
        if (group == result.end())
            result.push_back({entry.mirrorSource, entry.physical.sessionId});
        else
            group->push_back(entry.physical.sessionId);
    }
    return result;
}

} // namespace Lingmo::Display
