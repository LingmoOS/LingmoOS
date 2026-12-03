// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace Clock {

struct WorldClock {
    std::string id;
    std::string city;
    std::string zone;
};

struct ZoneMatch {
    std::string city;
    std::string zone;
    double latitude = 0;
    double longitude = 0;
};

struct Alarm {
    int64_t id = 0;
    std::string name;
    int hour = 7;
    int minute = 0;
    uint8_t weekdays = 0x7f;
    bool recurring = true;
    bool enabled = true;
    // Snooze offered by the alarm's notification, and for how long.
    bool snoozeEnabled = true;
    int snoozeMinutes = 5;
    std::string sound;
    int64_t nextOccurrenceUtc = 0;
};

// Elapsed tasks use steady_clock; wall clock is only used for civil-time events.
class Stopwatch {
  public:
    void start();
    void pause();
    void reset();
    bool running() const {
        return m_running;
    }
    std::chrono::nanoseconds elapsed() const;
    std::chrono::nanoseconds lap();
    const std::vector<std::chrono::nanoseconds>& laps() const {
        return m_laps;
    }

  private:
    std::chrono::steady_clock::time_point m_started{};
    std::chrono::nanoseconds m_accumulated{};
    std::vector<std::chrono::nanoseconds> m_laps;
    bool m_running = false;
};

std::string formatDuration(std::chrono::nanoseconds value, bool centiseconds = true);
std::array<int, 3> localTimeParts(const std::string& zone, std::chrono::system_clock::time_point now);
std::string localTime(const std::string& zone, std::chrono::system_clock::time_point now);
std::string utcOffset(const std::string& zone, std::chrono::system_clock::time_point now);
std::string timeDifference(const std::string& zone, std::chrono::system_clock::time_point now);
// The zone's clock as a world clock card shows it: "9:41 AM" or "21:41".
std::string cityTime(const std::string& zone, std::chrono::system_clock::time_point now,
                     bool twentyFourHour = false);
// The zone's own sunrise for the day, "6:39 AM" or "06:39"; empty near the
// poles where the sun does not rise.
std::string sunriseTime(const std::string& zone, std::chrono::system_clock::time_point now,
                        bool twentyFourHour = false);
// Where a zone sits: its representative coordinates from the time zone table.
bool zoneCoordinates(const std::string& zone, double& latitude, double& longitude);
// The sun's declination in radians and the equation of time in minutes.
double solarDeclination(std::chrono::system_clock::time_point now);
double equationOfTime(std::chrono::system_clock::time_point now);
// The point with the sun overhead, latitude and longitude in degrees.
std::pair<double, double> subsolarPoint(std::chrono::system_clock::time_point now);
// Whether the sun stands above the horizon at a place; drives the map's
// night side and the dark face of a world clock.
bool sunIsUp(double latitude, double longitude, std::chrono::system_clock::time_point now);
// The zone's day and distance from local time, as a world clock card shows it:
// "Today, +1HR", "Tomorrow, +10HRS", "Yesterday, -13HRS".
std::string dayOffsetLine(const std::string& zone, std::chrono::system_clock::time_point now);
std::vector<ZoneMatch> searchTimeZones(const std::string& query);
int64_t nextAlarmOccurrenceUtc(int hour, int minute, uint8_t weekdays, std::chrono::system_clock::time_point after,
                               const std::string& zone = "");

} // namespace Clock
