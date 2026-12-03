// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include "clockcore.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace Clock {
void Stopwatch::start() {
    if (!m_running) {
        m_started = std::chrono::steady_clock::now();
        m_running = true;
    }
}
void Stopwatch::pause() {
    if (m_running) {
        m_accumulated += std::chrono::steady_clock::now() - m_started;
        m_running = false;
    }
}
void Stopwatch::reset() {
    m_running = false;
    m_accumulated = {};
    m_laps.clear();
}
std::chrono::nanoseconds Stopwatch::elapsed() const {
    return m_accumulated +
           (m_running ? std::chrono::steady_clock::now() - m_started : std::chrono::steady_clock::duration{});
}
std::chrono::nanoseconds Stopwatch::lap() {
    auto value = elapsed();
    m_laps.push_back(value);
    return value;
}

std::string formatDuration(std::chrono::nanoseconds value, bool centiseconds) {
    const auto total = std::max<int64_t>(0, value.count());
    const int64_t cs = total / 10'000'000;
    std::ostringstream out;
    out << std::setfill('0') << std::setw(2) << (cs / 360000) << ':' << std::setw(2) << ((cs / 6000) % 60) << ':'
        << std::setw(2) << ((cs / 100) % 60);
    if (centiseconds)
        out << '.' << std::setw(2) << (cs % 100);
    return out.str();
}

std::string localTime(const std::string& zone, std::chrono::system_clock::time_point now) {
    const auto parts = localTimeParts(zone, now);
    std::ostringstream out;
    out << std::setfill('0') << std::setw(2) << parts[0] << ':' << std::setw(2) << parts[1];
    return out.str();
}

static long offsetSeconds(const std::string& zone, std::chrono::system_clock::time_point now) {
    const char* previous = std::getenv("TZ");
    const std::string saved = previous ? previous : "";
    if (!zone.empty()) {
        setenv("TZ", zone.c_str(), 1);
        tzset();
    }
    const auto raw = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
    localtime_r(&raw, &tm);
    const long offset = tm.tm_gmtoff;
    if (!zone.empty()) {
        if (previous)
            setenv("TZ", saved.c_str(), 1);
        else
            unsetenv("TZ");
        tzset();
    }
    return offset;
}

std::string utcOffset(const std::string& zone, std::chrono::system_clock::time_point now) {
    const long offset = offsetSeconds(zone, now);
    const char sign = offset < 0 ? '-' : '+';
    const long absolute = std::labs(offset);
    std::ostringstream out;
    out << "UTC" << sign << std::setfill('0') << std::setw(2) << absolute / 3600 << ':' << std::setw(2)
        << (absolute % 3600) / 60;
    return out.str();
}
std::string timeDifference(const std::string& zone, std::chrono::system_clock::time_point now) {
    const long minutes = (offsetSeconds(zone, now) - offsetSeconds("", now)) / 60;
    const char sign = minutes < 0 ? '-' : '+';
    const long absolute = std::labs(minutes);
    std::ostringstream out;
    out << sign << absolute / 60;
    if (absolute % 60)
        out << ':' << std::setfill('0') << std::setw(2) << absolute % 60;
    out << ' ' << "h";
    return out.str();
}

std::string dayOffsetLine(const std::string& zone, std::chrono::system_clock::time_point now) {
    const long minutes = (offsetSeconds(zone, now) - offsetSeconds("", now)) / 60;
    const auto zoneParts = localTimeParts(zone, now);
    const auto localParts = localTimeParts("", now);
    // Where the zone's wall clock stands against the local day: past midnight
    // is tomorrow, before it yesterday.
    const long localMinutes = long(localParts[0]) * 60 + localParts[1];
    const long zoneMinutes = localMinutes + minutes;
    const char* day = "Today";
    if (zoneMinutes >= 24 * 60)
        day = "Tomorrow";
    else if (zoneMinutes < 0)
        day = "Yesterday";

    const char sign = minutes < 0 ? '-' : '+';
    const long absolute = std::labs(minutes);
    std::ostringstream out;
    out << day << ", " << sign << absolute / 60;
    if (absolute % 60)
        out << ':' << std::setfill('0') << std::setw(2) << absolute % 60;
    out << (absolute / 60 == 1 && absolute % 60 == 0 ? "HR" : "HRS");
    return out.str();
}

std::array<int, 3> localTimeParts(const std::string& zone, std::chrono::system_clock::time_point now) {
    const char* previous = std::getenv("TZ");
    const std::string saved = previous ? previous : "";
    if (!zone.empty()) {
        setenv("TZ", zone.c_str(), 1);
        tzset();
    }
    const std::time_t raw = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
    localtime_r(&raw, &tm);
    if (!zone.empty()) {
        if (previous)
            setenv("TZ", saved.c_str(), 1);
        else
            unsetenv("TZ");
        tzset();
    }
    return {tm.tm_hour, tm.tm_min, tm.tm_sec};
}

std::string cityTime(const std::string& zone, std::chrono::system_clock::time_point now, bool twentyFourHour) {
    const auto parts = localTimeParts(zone, now);
    std::ostringstream out;
    if (twentyFourHour) {
        out << std::setfill('0') << std::setw(2) << parts[0] << ':' << std::setw(2) << parts[1];
        return out.str();
    }
    int hour = parts[0] % 12;
    if (hour == 0)
        hour = 12;
    out << hour << ':' << std::setfill('0') << std::setw(2) << parts[1] << (parts[0] < 12 ? " AM" : " PM");
    return out.str();
}

namespace {

constexpr double kPi = 3.14159265358979323846;
double degrees(double radians) { return radians * 180.0 / kPi; }
double radians(double degrees) { return degrees * kPi / 180.0; }

// zone1970.tab's coordinates: "+404251-0740023", degrees, minutes and
// seconds with the sign on each half.
bool parseTabCoordinate(const std::string& text, double& latitude, double& longitude) {
    const auto split = text.find_first_of("+-", 1);
    if (split == std::string::npos)
        return false;
    auto part = [](const std::string& value, double& out) {
        if (value.size() < 5 || (value[0] != '+' && value[0] != '-'))
            return false;
        const double sign = value[0] == '-' ? -1.0 : 1.0;
        const std::string digits = value.substr(1);
        const size_t length = digits.size();
        if (length != 4 && length != 5 && length != 6 && length != 7)
            return false;
        const bool hasSeconds = length == 6 || length == 7;
        const size_t degreeDigits = length - (hasSeconds ? 4 : 2);
        const double deg = std::stod(digits.substr(0, degreeDigits));
        const double minutes = std::stod(digits.substr(degreeDigits, 2));
        const double seconds = hasSeconds ? std::stod(digits.substr(degreeDigits + 2, 2)) : 0.0;
        out = sign * (deg + minutes / 60.0 + seconds / 3600.0);
        return true;
    };
    return part(text.substr(0, split), latitude) && part(text.substr(split), longitude);
}

// The same table searchTimeZones() reads; the zone's representative place.
bool coordinatesFromTable(const std::string& zone, double& latitude, double& longitude) {
    std::ifstream table("/usr/share/zoneinfo/zone1970.tab");
    if (!table)
        table.open("/usr/share/zoneinfo/zone.tab");
    std::string line;
    while (std::getline(table, line)) {
        if (line.empty() || line[0] == '#')
            continue;
        const auto first = line.find('\t');
        if (first == std::string::npos)
            continue;
        const auto second = line.find('\t', first + 1);
        if (second == std::string::npos)
            continue;
        const auto third = line.find('\t', second + 1);
        if (third == std::string::npos)
            continue;
        if (line.substr(second + 1, third - second - 1) != zone)
            continue;
        return parseTabCoordinate(line.substr(first + 1, second - first - 1), latitude, longitude);
    }
    return false;
}

} // namespace

bool zoneCoordinates(const std::string& zone, double& latitude, double& longitude) {
    if (zone.empty() || !std::filesystem::exists("/usr/share/zoneinfo/" + zone))
        return false;
    return coordinatesFromTable(zone, latitude, longitude);
}

namespace {
struct SolarPosition {
    double declination = 0;
    double equationOfTime = 0;
    double utcHours = 0;
};

SolarPosition solarPosition(std::chrono::system_clock::time_point now) {
    const std::time_t raw = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
    gmtime_r(&raw, &utc);
    SolarPosition result;
    result.utcHours = utc.tm_hour + utc.tm_min / 60.0 + utc.tm_sec / 3600.0;
    const double gamma =
        2.0 * kPi / 365.0 * (utc.tm_yday + (result.utcHours - 12) / 24.0);
    result.equationOfTime =
        229.18 * (0.000075 + 0.001868 * std::cos(gamma) - 0.032077 * std::sin(gamma) -
                  0.014615 * std::cos(2 * gamma) - 0.040849 * std::sin(2 * gamma));
    result.declination = 0.006918 - 0.399912 * std::cos(gamma) + 0.070257 * std::sin(gamma) -
                         0.006758 * std::cos(2 * gamma) + 0.000907 * std::sin(2 * gamma) -
                         0.002697 * std::cos(3 * gamma) + 0.00148 * std::sin(3 * gamma);
    return result;
}
} // namespace

double solarDeclination(std::chrono::system_clock::time_point now) {
    return solarPosition(now).declination;
}

double equationOfTime(std::chrono::system_clock::time_point now) {
    return solarPosition(now).equationOfTime;
}

std::pair<double, double> subsolarPoint(std::chrono::system_clock::time_point now) {
    const SolarPosition sun = solarPosition(now);
    double longitude = -15.0 * (sun.utcHours + sun.equationOfTime / 60.0 - 12.0);
    while (longitude > 180.0)
        longitude -= 360.0;
    while (longitude < -180.0)
        longitude += 360.0;
    return {degrees(sun.declination), longitude};
}

bool sunIsUp(double latitude, double longitude, std::chrono::system_clock::time_point now) {
    const SolarPosition sun = solarPosition(now);
    double sunLongitude = -15.0 * (sun.utcHours + sun.equationOfTime / 60.0 - 12.0);
    while (sunLongitude > 180.0)
        sunLongitude -= 360.0;
    while (sunLongitude < -180.0)
        sunLongitude += 360.0;
    const double hourAngle = radians(longitude - sunLongitude);
    const double altitude = std::asin(std::sin(radians(latitude)) * std::sin(sun.declination) +
                                      std::cos(radians(latitude)) * std::cos(sun.declination) * std::cos(hourAngle));
    return altitude > radians(-0.833);
}

std::string sunriseTime(const std::string& zone, std::chrono::system_clock::time_point now, bool twentyFourHour) {
    double latitude = 0, longitude = 0;
    if (!zoneCoordinates(zone, latitude, longitude))
        return {};
    const auto raw = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
    localtime_r(&raw, &tm);
    const int day = tm.tm_yday + 1;
    // NOAA's sunrise approximation, in UTC, then moved into the zone.
    const double lngHour = longitude / 15.0;
    const double t = day + ((6.0 - lngHour) / 24.0);
    const double mean = (0.9856 * t) - 3.289;
    double trueLongitude = mean + (1.916 * std::sin(radians(mean))) +
                           (0.020 * std::sin(radians(2 * mean))) + 282.634;
    trueLongitude = std::fmod(trueLongitude + 360.0, 360.0);
    double rightAscension = degrees(std::atan(0.91764 * std::tan(radians(trueLongitude))));
    rightAscension = std::fmod(rightAscension + 360.0, 360.0);
    rightAscension += std::floor(trueLongitude / 90.0) * 90.0 - std::floor(rightAscension / 90.0) * 90.0;
    rightAscension /= 15.0;
    const double sinDeclination = 0.39782 * std::sin(radians(trueLongitude));
    const double cosDeclination = std::cos(std::asin(sinDeclination));
    const double cosHourAngle =
        (std::cos(radians(90.833)) - sinDeclination * std::sin(radians(latitude))) /
        (cosDeclination * std::cos(radians(latitude)));
    if (cosHourAngle > 1.0 || cosHourAngle < -1.0)
        return {};
    const double hourAngle = (360.0 - degrees(std::acos(cosHourAngle))) / 15.0;
    const double localMean = hourAngle + rightAscension - (0.06571 * t) - 6.622;
    const double offsetHours = offsetSeconds(zone, now) / 3600.0;
    double local = std::fmod(localMean - lngHour + offsetHours + 24.0, 24.0);
    int hour = int(local);
    int minute = int(std::lround((local - hour) * 60.0));
    if (minute == 60) {
        minute = 0;
        hour = (hour + 1) % 24;
    }
    std::ostringstream out;
    if (twentyFourHour) {
        out << std::setfill('0') << std::setw(2) << hour << ':' << std::setw(2) << minute;
        return out.str();
    }
    int shown = hour % 12;
    if (shown == 0)
        shown = 12;
    out << shown << ':' << std::setfill('0') << std::setw(2) << minute << (hour < 12 ? " AM" : " PM");
    return out.str();
}

std::vector<ZoneMatch> searchTimeZones(const std::string& query) {
    std::vector<ZoneMatch> matches;
    if (query.empty())
        return matches;
    std::string needle = query;
    std::transform(needle.begin(), needle.end(), needle.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    std::ifstream table("/usr/share/zoneinfo/zone1970.tab");
    if (!table)
        table.open("/usr/share/zoneinfo/zone.tab");
    std::string line;
    while (std::getline(table, line)) {
        if (line.empty() || line[0] == '#')
            continue;
        const auto first = line.find('\t');
        if (first == std::string::npos)
            continue;
        const auto second = line.find('\t', first + 1);
        if (second == std::string::npos)
            continue;
        const auto third = line.find('\t', second + 1);
        if (third == std::string::npos)
            continue;
        const auto fourth = line.find('\t', third + 1);
        const std::string coordinates = line.substr(first + 1, second - first - 1);
        const std::string zone = line.substr(second + 1, third - second - 1);
        const std::string comment = fourth == std::string::npos ? std::string() : line.substr(fourth + 1);
        std::string city = zone.substr(zone.find_last_of('/') == std::string::npos ? 0 : zone.find_last_of('/') + 1);
        std::replace(city.begin(), city.end(), '_', ' ');
        std::string haystack = city + " " + zone + " " + comment;
        std::transform(haystack.begin(), haystack.end(), haystack.begin(),
                       [](unsigned char c) { return char(std::tolower(c)); });
        if (haystack.find(needle) != std::string::npos) {
            double latitude = 0, longitude = 0;
            parseTabCoordinate(coordinates, latitude, longitude);
            matches.push_back({city, zone, latitude, longitude});
        }
        if (matches.size() >= 12)
            break;
    }
    const std::string local = std::getenv("TZ") ? std::getenv("TZ") : "";
    if (local.find(query) != std::string::npos && std::filesystem::exists("/usr/share/zoneinfo/" + local)) {
        double latitude = 0, longitude = 0;
        zoneCoordinates(local, latitude, longitude);
        matches.insert(matches.begin(), {"Local time", local, latitude, longitude});
    }
    return matches;
}

int64_t nextAlarmOccurrenceUtc(int hour, int minute, uint8_t weekdays, std::chrono::system_clock::time_point after,
                               const std::string& zone) {
    const char* old = std::getenv("TZ");
    const std::string saved = old ? old : "";
    if (!zone.empty()) {
        setenv("TZ", zone.c_str(), 1);
        tzset();
    }
    const std::time_t start = std::chrono::system_clock::to_time_t(after);
    std::tm day{};
    localtime_r(&start, &day);
    day.tm_hour = 0;
    day.tm_min = 0;
    day.tm_sec = 0;
    std::time_t candidate = 0;
    for (int offset = 0; offset < 9; ++offset) {
        std::tm local = day;
        local.tm_mday += offset;
        local.tm_isdst = -1;
        local.tm_hour = hour;
        local.tm_min = minute;
        local.tm_sec = 0;
        candidate = std::mktime(&local);
        const int weekdayBit = (local.tm_wday + 6) % 7;
        if ((weekdays & (1u << weekdayBit)) && candidate > start)
            break;
        candidate = 0;
    }
    if (!zone.empty()) {
        if (old)
            setenv("TZ", saved.c_str(), 1);
        else
            unsetenv("TZ");
        tzset();
    }
    return static_cast<int64_t>(candidate);
}
} // namespace Clock
