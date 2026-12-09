// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "desktop/widgets/weatherwidget.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <mutex>
#include <numbers>
#include <optional>
#include <sstream>
#include <string>

#include <curl/curl.h>

#include "base/event_loop.h"
#include "base/i18n.h"
#include "base/json.h"
#include "base/locale.h"
#include "base/settings.h"
#include "base/thread_pool.h"
#include "core/config.h"
#include "desktop/widgets/widgetstyle.h"
#include "ui/icon.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/path.h"
#include "ui/theme.h"

using Lingmo::base::json::Value;
using Lingmo::i18n::format;
static const char* tr(const char* text) { return Lingmo::i18n::dtr("lingmo-filemanager", text); }

namespace fm {

namespace {

constexpr const char* kGeocoding = "https://geocoding-api.open-meteo.com/v1/search";
constexpr const char* kForecast = "https://api.open-meteo.com/v1/forecast";
constexpr auto kRefreshInterval = std::chrono::minutes(15);
constexpr auto kCacheExpiry = std::chrono::minutes(15);
constexpr size_t kMaxCacheEntries = 10;

// Weather cache: shared across all WeatherWidget instances
struct CachedWeather
{
    WeatherData data;
    std::chrono::steady_clock::time_point fetchTime;
};

static std::map<std::string, CachedWeather> s_weatherCache;
static std::mutex s_cacheMutex;

std::optional<WeatherData> getCachedWeather(const std::string& city)
{
    std::lock_guard lock(s_cacheMutex);
    auto it = s_weatherCache.find(city);
    if (it == s_weatherCache.end())
        return std::nullopt;

    const auto age = std::chrono::steady_clock::now() - it->second.fetchTime;
    if (age > kCacheExpiry) {
        s_weatherCache.erase(it);
        return std::nullopt;
    }
    return it->second.data;
}

void setCachedWeather(const std::string& city, const WeatherData& data)
{
    std::lock_guard lock(s_cacheMutex);
    // LRU eviction: remove oldest entry if cache is full
    if (s_weatherCache.size() >= kMaxCacheEntries) {
        auto oldest = std::min_element(s_weatherCache.begin(), s_weatherCache.end(),
            [](const auto& a, const auto& b) { return a.second.fetchTime < b.second.fetchTime; });
        s_weatherCache.erase(oldest);
    }
    s_weatherCache[city] = {data, std::chrono::steady_clock::now()};
}

struct HttpResponse
{
    bool ok = false;
    std::string body;
};

size_t appendBody(char* data, size_t size, size_t count, void* user)
{
    auto* body = static_cast<std::string*>(user);
    body->append(data, size * count);
    return size * count;
}

std::optional<std::string> urlEncode(CURL* curl, const std::string& value)
{
    char* escaped = curl_easy_escape(curl, value.c_str(), int(value.size()));
    if (!escaped)
        return std::nullopt;
    std::string result = escaped;
    curl_free(escaped);
    return result;
}

std::optional<HttpResponse> get(const std::string& url)
{
    CURL* curl = curl_easy_init();
    if (!curl)
        return std::nullopt;
    HttpResponse response;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 8L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "lingmo-filemanager/5.0");
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, appendBody);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response.body);
    const CURLcode result = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(curl);
    if (result != CURLE_OK || status < 200 || status >= 300)
        return std::nullopt;
    response.ok = true;
    return response;
}

bool fetchWeather(const std::string& city, WeatherData& data)
{
    CURL* escape = curl_easy_init();
    if (!escape)
        return false;
    const std::optional<std::string> encoded = urlEncode(escape, city);
    curl_easy_cleanup(escape);
    if (!encoded)
        return false;

    const std::optional<HttpResponse> search = get(
            std::string(kGeocoding) + "?name=" + *encoded + "&count=1&format=json&language=en");
    if (!search || !search->ok)
        return false;
    const std::optional<Value> searchJson = Value::parse(search->body);
    if (!searchJson || !searchJson->isObject())
        return false;
    const Value& results = (*searchJson)["results"];
    if (!results.isArray() || results.size() == 0)
        return false;
    const Value& place = results[0];
    const double latitude = place["latitude"].toDouble();
    const double longitude = place["longitude"].toDouble();
    if (!std::isfinite(latitude) || !std::isfinite(longitude))
        return false;

    std::ostringstream url;
    url << kForecast << "?latitude=" << latitude << "&longitude=" << longitude
        << "&current=temperature_2m,relative_humidity_2m,weather_code"
        << "&daily=weather_code,temperature_2m_max,temperature_2m_min"
        << "&hourly=temperature_2m,weather_code&forecast_days=7&timezone=auto";
    const std::optional<HttpResponse> forecast = get(url.str());
    if (!forecast || !forecast->ok)
        return false;
    const std::optional<Value> json = Value::parse(forecast->body);
    if (!json || !json->isObject())
        return false;
    const Value& current = (*json)["current"];
    if (!current.isObject())
        return false;

    data.valid = true;
    data.city = place["name"].toString(city);
    data.temperature = current["temperature_2m"].toDouble();
    data.humidity = int(current["relative_humidity_2m"].toDouble(-1));
    data.code = int(current["weather_code"].toDouble(-1));

    const Value& daily = (*json)["daily"];
    if (daily.isObject()) {
        const Value& dates = daily["time"];
        const Value& codes = daily["weather_code"];
        const Value& highs = daily["temperature_2m_max"];
        const Value& lows = daily["temperature_2m_min"];
        if (highs.isArray() && highs.size() > 0)
            data.high = highs[0].toDouble(-1);
        if (lows.isArray() && lows.size() > 0)
            data.low = lows[0].toDouble(-1);
        if (dates.isArray() && codes.isArray() && highs.isArray() && lows.isArray()) {
            const size_t count = std::min({dates.size(), codes.size(), highs.size(), lows.size()});
            data.daily.reserve(count);
            for (size_t i = 0; i < count; ++i) {
                WeatherDay day;
                day.date = dates[i].toString();
                day.code = int(codes[i].toDouble(-1));
                day.high = highs[i].toDouble(-1);
                day.low = lows[i].toDouble(-1);
                data.daily.push_back(std::move(day));
            }
        }
    }

    const Value& hourly = (*json)["hourly"];
    if (hourly.isObject() && hourly["time"].isArray()
        && hourly["temperature_2m"].isArray() && hourly["weather_code"].isArray()) {
        const Value& times = hourly["time"];
        const Value& temperatures = hourly["temperature_2m"];
        const Value& codes = hourly["weather_code"];
        const size_t count = std::min({times.size(), temperatures.size(), codes.size()});
        size_t first = 0;
        const std::string currentTime = current["time"].toString();
        for (size_t i = 0; i < count; ++i) {
            if (times[i].toString() <= currentTime)
                first = i;
            else
                break;
        }
        const size_t end = std::min(count, first + 6);
        data.hourly.reserve(end - first);
        for (size_t i = first; i < end; ++i) {
            WeatherHour hour;
            hour.time = times[i].toString();
            hour.temperature = temperatures[i].toDouble();
            hour.code = int(codes[i].toDouble(-1));
            data.hourly.push_back(std::move(hour));
        }
    }
    return true;
}

std::string conditionText(int code)
{
    if (code == 0)
        return tr("Clear");
    if (code == 1)
        return tr("Mostly clear");
    if (code == 2)
        return tr("Partly cloudy");
    if (code == 3)
        return tr("Cloudy");
    if (code == 45 || code == 48)
        return tr("Fog");
    if (code >= 51 && code <= 57)
        return tr("Drizzle");
    if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82))
        return tr("Rain");
    if ((code >= 71 && code <= 77) || code == 85 || code == 86)
        return tr("Snow");
    if (code >= 95)
        return tr("Thunderstorm");
    return tr("Weather");
}

bool isRain(int code)
{
    return (code >= 51 && code <= 67) || (code >= 80 && code <= 82) || code >= 95;
}

bool isSnow(int code)
{
    return (code >= 71 && code <= 77) || code == 85 || code == 86;
}

const char* weatherIconName(int code)
{
    if (code == 0)
        return "weather-clear";
    if (code <= 2)
        return "weather-few-clouds";
    if (code == 3)
        return "weather-overcast";
    if (code == 45 || code == 48)
        return "weather-fog";
    if (code >= 51 && code <= 55)
        return "weather-showers-scattered";
    if (code == 56 || code == 57)
        return "weather-freezing-rain";
    if (code >= 61 && code <= 65)
        return "weather-showers";
    if (code == 66 || code == 67)
        return "weather-freezing-rain";
    if (code >= 71 && code <= 75)
        return "weather-snow";
    if (code == 77)
        return "weather-snow-scattered";
    if (code >= 80 && code <= 82)
        return "weather-showers";
    if (code == 85 || code == 86)
        return "weather-snow";
    if (code >= 95 && code <= 99)
        return "weather-storm";
    return "weather-none-available";
}

std::string hourText(const std::string& isoTime)
{
    const size_t separator = isoTime.find('T');
    if (separator == std::string::npos || separator + 3 > isoTime.size())
        return {};
    int hour = 0;
    try {
        hour = std::stoi(isoTime.substr(separator + 1, 2));
    } catch (...) {
        return {};
    }
    if (hour < 0 || hour > 23)
        return {};
    base::ClockTime time;
    time.hour = hour;
    return base::Locale::system().toString(time, "h AP");
}

// The weekday an ISO date names, abbreviated as the system's calendar does.
std::string weekdayName(const std::string& date)
{
    int year = 0, month = 0, day = 0;
    if (std::sscanf(date.c_str(), "%d-%d-%d", &year, &month, &day) != 3)
        return {};
    if (month < 1 || month > 12 || day < 1 || day > 31)
        return {};
    // strftime gives the weekday in the user's language; no mktime, so the
    // local time zone cannot shift the date.
    std::tm value {};
    value.tm_year = year - 1900;
    value.tm_mon = month - 1;
    value.tm_mday = day;
    // strftime takes tm_wday as given, so compute it without mktime and its
    // local time zone.
    static const int offsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    int shifted = year;
    if (month < 3)
        --shifted;
    value.tm_wday =
            (shifted + shifted / 4 - shifted / 100 + shifted / 400 + offsets[month - 1] + day) % 7;
    char buffer[32];
    if (std::strftime(buffer, sizeof buffer, "%a", &value) == 0)
        return {};
    return buffer;
}

ui::Color weatherInk(double alpha = 1.0)
{
    return {255, 255, 255, uint8_t(std::clamp(alpha, 0.0, 1.0) * 255)};
}

// Apple's weather glyphs are white and yellow on the coloured card.
void drawWeatherGlyph(ui::Painter& painter, const ui::RectF& rect, int code, const ui::Theme&)
{
    const double size = std::min(rect.width, rect.height);
    const double cx = rect.x + rect.width / 2;
    const double cy = rect.y + rect.height / 2;
    const ui::Color white = weatherInk(0.95);
    const ui::Color soft = weatherInk(0.72);
    const ui::Color sun {255, 214, 10, 255};

    const auto cloud = [&painter](double x, double y, double s, ui::Color color) {
        painter.fillEllipse({x - s * 0.34, y + s * 0.02, s * 0.44, s * 0.34}, color);
        painter.fillEllipse({x - s * 0.06, y - s * 0.16, s * 0.50, s * 0.40}, color);
        painter.fillEllipse({x + s * 0.20, y + s * 0.04, s * 0.36, s * 0.30}, color);
        painter.fillRoundedRect({x - s * 0.36, y + s * 0.12, s * 0.76, s * 0.20}, s * 0.10, color);
    };
    const auto sunShape = [&painter, sun](double x, double y, double s) {
        const double r = s * 0.18;
        painter.fillEllipse({x - r, y - r, r * 2, r * 2}, sun);
        for (int i = 0; i < 8; ++i) {
            const double angle = i * std::numbers::pi / 4;
            painter.drawLine({x + std::cos(angle) * r * 1.45, y + std::sin(angle) * r * 1.45},
                             {x + std::cos(angle) * r * 1.95, y + std::sin(angle) * r * 1.95}, sun,
                             std::max(1.0, s * 0.035));
        }
    };

    if (code == 0) {
        sunShape(cx, cy, size);
        return;
    }
    if (code <= 2) {
        sunShape(cx - size * 0.12, cy - size * 0.14, size * 0.72);
        cloud(cx + size * 0.06, cy + size * 0.10, size * 0.80, white);
        return;
    }
    if (code == 3 || code == 45 || code == 48) {
        cloud(cx, cy, size * 0.92, code == 3 ? white : soft);
        if (code == 45 || code == 48) {
            for (int i = -1; i <= 1; ++i)
                painter.drawHorizontalLine(cx - size * 0.34, cy + size * 0.22 + i * size * 0.12,
                                           size * 0.68, soft, std::max(1.0, size * 0.035));
        }
        return;
    }
    cloud(cx, cy - size * 0.06, size * 0.92, white);
    if (code >= 95) {
        ui::Path bolt;
        bolt.moveTo(cx + size * 0.04, cy + size * 0.10);
        bolt.lineTo(cx - size * 0.10, cy + size * 0.34);
        bolt.lineTo(cx + size * 0.02, cy + size * 0.34);
        bolt.lineTo(cx - size * 0.06, cy + size * 0.56);
        bolt.lineTo(cx + size * 0.20, cy + size * 0.24);
        bolt.lineTo(cx + size * 0.06, cy + size * 0.24);
        bolt.close();
        painter.fillPath(bolt, sun);
    } else if (isSnow(code)) {
        for (int i = 0; i < 3; ++i)
            painter.fillEllipse(
                    {cx - size * 0.24 + i * size * 0.22, cy + size * 0.26, size * 0.07, size * 0.07}, white);
    } else {
        for (int i = 0; i < 3; ++i)
            painter.drawLine({cx - size * 0.22 + i * size * 0.20, cy + size * 0.22},
                             {cx - size * 0.28 + i * size * 0.20, cy + size * 0.42}, soft,
                             std::max(1.0, size * 0.04));
    }
}

} // namespace

WeatherWidget::WeatherWidget(WidgetLayer& layer, WidgetSize size)
    : DesktopWidget(layer, WidgetKind::Weather, size)
{
    setName("weather-widget");
    m_city = addChild<ui::Label>();
    m_city->setFontSize(15);
    m_city->setWeight(600);
    m_city->setColor(ui::ColorRecipe(weatherInk(1.0)));
    m_city->setElide(ui::Label::Elide::Right);
    m_temperature = addChild<ui::Label>();
    m_temperature->setWeight(300);
    m_temperature->setColor(ui::ColorRecipe(weatherInk(1.0)));
    m_condition = addChild<ui::Label>();
    m_condition->setFontSize(13);
    m_condition->setWeight(500);
    m_condition->setColor(ui::ColorRecipe(weatherInk(0.96)));
    m_condition->setElide(ui::Label::Elide::Right);
    m_humidity = addChild<ui::Label>();
    m_humidity->setVisible(false);
    m_highLow = addChild<ui::Label>();
    m_highLow->setFontSize(11.5);
    m_highLow->setWeight(500);
    m_highLow->setWrap(true);
    m_highLow->setMaximumLineCount(2);
    m_highLow->setColor(ui::ColorRecipe(weatherInk(0.86)));
    m_highLow->setElide(ui::Label::Elide::Right);

    m_weatherIcon = addChild<ui::ThemeIcon>();
    m_weatherIcon->setVisible(false);

    for (size_t i = 0; i < m_hourTimes.size(); ++i) {
        m_hourTimes[i] = addChild<ui::Label>();
        m_hourTimes[i]->setFontSize(10.5);
        m_hourTimes[i]->setTextAlignment(ui::Label::TextAlignment::Center);
        m_hourTimes[i]->setColor(ui::ColorRecipe(weatherInk(0.88)));
        m_hourTimes[i]->setVisible(false);
        m_hourIcons[i] = addChild<ui::ThemeIcon>();
        m_hourIcons[i]->setSize(22);
        m_hourIcons[i]->setVisible(false);
        m_hourTemperatures[i] = addChild<ui::Label>();
        m_hourTemperatures[i]->setFontSize(11);
        m_hourTemperatures[i]->setWeight(500);
        m_hourTemperatures[i]->setTextAlignment(ui::Label::TextAlignment::Center);
        m_hourTemperatures[i]->setColor(ui::ColorRecipe(weatherInk(0.96)));
        m_hourTemperatures[i]->setVisible(false);
    }

    for (size_t i = 0; i < m_dayNames.size(); ++i) {
        m_dayNames[i] = addChild<ui::Label>();
        m_dayNames[i]->setFontSize(13);
        m_dayNames[i]->setWeight(500);
        m_dayNames[i]->setVerticallyCentered(true);
        m_dayNames[i]->setColor(ui::ColorRecipe(weatherInk(0.92)));
        m_dayNames[i]->setVisible(false);
        m_dayTemperatures[i] = addChild<ui::Label>();
        m_dayTemperatures[i]->setFontSize(13);
        m_dayTemperatures[i]->setWeight(500);
        m_dayTemperatures[i]->setVerticallyCentered(true);
        m_dayTemperatures[i]->setTextAlignment(ui::Label::TextAlignment::Right);
        m_dayTemperatures[i]->setColor(ui::ColorRecipe(weatherInk(0.96)));
        m_dayTemperatures[i]->setVisible(false);
    }

    m_timer.setInterval(kRefreshInterval);
    m_timer.setSingleShot(false);
    m_timer.onTimeout = [this] { refresh(); };
    m_timer.start();
    refresh();
}

WeatherWidget::~WeatherWidget()
{
    *m_alive = false;
    m_timer.stop();
}

void WeatherWidget::refresh()
{
    const base::Settings settings(settingsFile());
    const std::string city = settings.stringValue("Weather/City");
    if (city.empty()) {
        m_requestedCity.clear();
        m_data = {};
        updateLabels();
        return;
    }

    // Check cache first: avoid network request if fresh data exists
    if (city == m_requestedCity) {
        const auto cached = getCachedWeather(city);
        if (cached) {
            m_data = *cached;
            m_lastFetch = std::chrono::steady_clock::now();
            updateLabels();
            return;
        }
    }

    const auto now = std::chrono::steady_clock::now();
    const bool stale = !m_data.valid || m_lastFetch.time_since_epoch().count() == 0
            || now - m_lastFetch >= kRefreshInterval;
    if (city != m_requestedCity || (stale && !m_fetching)) {
        m_requestedCity = city;
        if (!m_fetching)
            fetch(city);
        else
            updateLabels();
        return;
    }
    updateLabels();
}

void WeatherWidget::fetch(const std::string& city)
{
    base::EventLoop* loop = base::EventLoop::current();
    if (!loop)
        return;
    m_fetching = true;
    updateLabels();
    base::ThreadPool::global().post([this, alive = m_alive, loop, city] {
        WeatherData result;
        if (!fetchWeather(city, result))
            result.error = "unavailable";
        loop->post([this, alive, result, city] {
            if (!*alive)
                return;
            m_fetching = false;
            m_lastFetch = std::chrono::steady_clock::now();
            if (city != m_requestedCity) {
                // The city changed while this was in flight; the next refresh
                // fetches the new one.
                refresh();
                return;
            }
            if (result.valid)
                apply(result);
            else {
                m_data = {};
                m_data.error = result.error;
                updateLabels();
            }
        });
    });
}

void WeatherWidget::apply(const WeatherData& data)
{
    m_data = data;
    setCachedWeather(m_requestedCity, data);
    updateLabels();
}

void WeatherWidget::updateLabels()
{
    const bool valid = m_data.valid;
    m_city->setText(m_requestedCity.empty() ? tr("Weather") : m_requestedCity);
    m_temperature->setText(valid ? base::Locale::system().toString(std::lround(m_data.temperature), 0) + "°"
                                : "--");
    if (valid)
        m_condition->setText(conditionText(m_data.code));
    else if (m_requestedCity.empty())
        m_condition->setText(tr("Set a city in Settings"));
    else if (m_fetching)
        m_condition->setText(tr("Updating…"));
    else
        m_condition->setText(tr("Weather unavailable"));
    m_humidity->setText({});
    m_humidity->setVisible(false);
    if (valid && m_data.high >= 0 && m_data.low >= 0) {
        m_highLow->setText(format(tr("H:{high}° L:{low}°"),
                                   {{"high", base::Locale::system().toString(std::lround(m_data.high), 0)},
                                    {"low", base::Locale::system().toString(std::lround(m_data.low), 0)}}));
    } else {
        m_highLow->setText({});
    }

    for (size_t i = 0; i < m_hourTimes.size(); ++i) {
        const bool show = valid && i < m_data.hourly.size() && size() != WidgetSize::Small;
        m_hourTimes[i]->setVisible(show);
        m_hourIcons[i]->setVisible(false);
        m_hourTemperatures[i]->setVisible(show);
        if (show) {
            const WeatherHour& hour = m_data.hourly[i];
            m_hourTimes[i]->setText(hourText(hour.time));
            m_hourIcons[i]->setIconName(weatherIconName(hour.code));
            m_hourTemperatures[i]->setText(base::Locale::system().toString(std::lround(hour.temperature), 0) + "°");
        }
    }

    for (size_t i = 0; i < m_dayNames.size(); ++i) {
        // Today's high and low already sit in the header, so the list starts
        // with tomorrow.
        const size_t index = i + 1;
        if (!valid || index >= m_data.daily.size())
            continue;
        const WeatherDay& day = m_data.daily[index];
        m_dayNames[i]->setText(i == 0 ? tr("Tomorrow") : weekdayName(day.date));
        if (day.high >= 0 && day.low >= 0) {
            m_dayTemperatures[i]->setText(
                    format(tr("{high}°  {low}°"),
                           {{"high", base::Locale::system().toString(std::lround(day.high), 0)},
                            {"low", base::Locale::system().toString(std::lround(day.low), 0)}}));
        } else {
            m_dayTemperatures[i]->setText({});
        }
    }

    // The card draws its own white/yellow glyphs; theme icons would not read
    // on the coloured background.
    if (m_weatherIcon)
        m_weatherIcon->setVisible(false);

    requestLayout();
    requestPaint();
}

void WeatherWidget::layoutContent()
{
    const ui::RectF content = contentRect();
    if (content.width <= 0 || content.height <= 0)
        return;
    const bool small = size() == WidgetSize::Small;
    const bool large = size() == WidgetSize::Large;

    m_humidity->setVisible(false);
    if (m_weatherIcon)
        m_weatherIcon->setVisible(false);

    const double cityHeight = std::max(18.0, m_city->sizeHint().height);
    const double conditionHeight = std::max(16.0, m_condition->sizeHint().height);
    const double highLowHeight = std::max(16.0, m_highLow->sizeHint().height);
    const double glyph = small ? 38.0 : large ? 64.0 : 48.0;

    m_city->setFontSize(small ? 14 : 15);
    m_city->setWeight(600);
    m_city->setColor(weatherInk(1.0));
    m_city->setGeometry({content.x, content.y, std::max(0.0, content.width - glyph - 10), cityHeight});

    m_temperature->setFontSize(small ? 50 : large ? 60 : 46);
    m_temperature->setWeight(300);
    m_temperature->setColor(weatherInk(1.0));

    m_condition->setFontSize(small ? 12 : 13);
    m_condition->setColor(weatherInk(0.96));
    m_highLow->setFontSize(small ? 10.5 : 11.5);
    m_highLow->setColor(weatherInk(0.86));

    if (small) {
        m_temperature->setGeometry({content.x, content.y + cityHeight + 2,
                                    std::max(0.0, content.width * 0.62),
                                    std::max(0.0, content.height - cityHeight - 8)});
        const double sideX = content.right() - content.width * 0.42;
        const double sideW = content.right() - sideX;
        m_condition->setTextAlignment(ui::Label::TextAlignment::Right);
        m_highLow->setTextAlignment(ui::Label::TextAlignment::Right);
        m_condition->setGeometry({sideX, content.y + glyph + 4, sideW, conditionHeight});
        m_highLow->setGeometry({sideX, content.y + glyph + conditionHeight + 6, sideW,
                                std::max(highLowHeight * 2, 28.0)});
        for (size_t i = 0; i < m_hourTimes.size(); ++i) {
            m_hourTimes[i]->setVisible(false);
            m_hourIcons[i]->setVisible(false);
            m_hourTemperatures[i]->setVisible(false);
        }
        for (size_t i = 0; i < m_dayNames.size(); ++i) {
            m_dayNames[i]->setVisible(false);
            m_dayTemperatures[i]->setVisible(false);
        }
        return;
    }

    m_temperature->setGeometry({content.x, content.y + cityHeight + 2,
                                std::max(0.0, content.width * 0.55),
                                large ? 96.0 : 66.0});
    const double sideWidth = large ? std::max(150.0, content.width * 0.40)
                                   : std::max(112.0, content.width * 0.32);
    const double sideX = content.right() - sideWidth;
    const double sideW = sideWidth;
    m_condition->setTextAlignment(ui::Label::TextAlignment::Right);
    m_highLow->setTextAlignment(ui::Label::TextAlignment::Right);
    m_condition->setGeometry({sideX, content.y + glyph + 4, sideW, conditionHeight});
    m_highLow->setGeometry({sideX, content.y + glyph + conditionHeight + 6, sideW, highLowHeight});

    // Large keeps the hourly strip high, leaving the lower half for the
    // multi-day forecast.
    const double hourlyHeight = large ? 56.0 : 54.0;
    const double rowTop = large ? content.y + 136.0 : content.bottom() - hourlyHeight;
    const double rowHeight = large ? hourlyHeight : std::max(42.0, content.bottom() - rowTop);
    const double cellWidth = content.width / double(m_hourTimes.size());
    for (size_t i = 0; i < m_hourTimes.size(); ++i) {
        const bool show = m_data.valid && i < m_data.hourly.size();
        m_hourTimes[i]->setVisible(show);
        m_hourIcons[i]->setVisible(false);
        m_hourTemperatures[i]->setVisible(show);
        const double x = content.x + cellWidth * double(i);
        m_hourTimes[i]->setGeometry({x, rowTop, cellWidth, 16});
        m_hourTemperatures[i]->setGeometry({x, rowTop + rowHeight - 16, cellWidth, 16});
    }

    const double dailyTop = content.y + 200.0;
    const double dailyHeight =
            std::max(1.0, (content.bottom() - dailyTop) / double(m_dayNames.size()));
    for (size_t i = 0; i < m_dayNames.size(); ++i) {
        const bool show = large && m_data.valid && (i + 1) < m_data.daily.size();
        m_dayNames[i]->setVisible(show);
        m_dayTemperatures[i]->setVisible(show);
        if (!show)
            continue;
        const double y = dailyTop + dailyHeight * double(i);
        m_dayNames[i]->setGeometry({content.x, y, content.width * 0.46, dailyHeight});
        m_dayTemperatures[i]->setGeometry(
                {content.x + content.width * 0.52, y, content.width * 0.48, dailyHeight});
    }
}

void WeatherWidget::paintContent(ui::Painter& painter)
{
    const ui::RectF card = localRect();
    const ui::RectF content = contentRect();
    if (card.width <= 0 || card.height <= 0)
        return;

    const bool small = size() == WidgetSize::Small;
    const bool large = size() == WidgetSize::Large;
    const int code = m_data.valid ? m_data.code : 3;

    // Apple's weather widget is a full-colour gradient card, not glass.
    ui::Color top {111, 177, 217, 255};
    ui::Color bottom {46, 125, 166, 255};
    if (isRain(code)) {
        top = {92, 122, 140, 255};
        bottom = {47, 74, 90, 255};
    } else if (isSnow(code)) {
        top = {159, 182, 201, 255};
        bottom = {94, 125, 149, 255};
    } else if (code == 0) {
        top = {124, 192, 232, 255};
        bottom = {44, 127, 184, 255};
    } else if (code == 3 || code == 45 || code == 48) {
        top = {132, 156, 176, 255};
        bottom = {74, 101, 122, 255};
    }
    painter.fillRoundedRect(card, kWidgetRadius, ui::LinearGradient::vertical(card, top, bottom),
                            ui::Corners::Continuous);
    painter.strokeRoundedRect(card, kWidgetRadius, weatherInk(0.22), 1, ui::Corners::Continuous);
    painter.drawHorizontalLine(card.x + kWidgetRadius, card.y + 0.5,
                               std::max(0.0, card.width - kWidgetRadius * 2), weatherInk(0.30), 1);

    const double glyph = small ? 38.0 : large ? 64.0 : 48.0;
    drawWeatherGlyph(painter, {content.right() - glyph, content.y + 2, glyph, glyph}, code,
                     widgetTheme(this));

    // The navigation arrow beside the city, as in the system widget.
    const double cityWidth =
            std::min(m_city->sizeHint().width, std::max(0.0, content.width - glyph - 12));
    const double ax = content.x + cityWidth + 5;
    const double ay = content.y + std::max(18.0, m_city->sizeHint().height) / 2;
    painter.drawLine({ax, ay + 3}, {ax + 5, ay - 3}, weatherInk(0.95), 1.6);
    painter.drawLine({ax + 5, ay - 3}, {ax + 1, ay - 3}, weatherInk(0.95), 1.6);
    painter.drawLine({ax + 5, ay - 3}, {ax + 5, ay + 1}, weatherInk(0.95), 1.6);

    if (small || !m_data.valid)
        return;
    const double hourlyHeight = large ? 56.0 : 54.0;
    const double rowTop = large ? content.y + 136.0 : content.bottom() - hourlyHeight;
    const double cellWidth = content.width / double(m_hourIcons.size());
    for (size_t i = 0; i < m_hourIcons.size() && i < m_data.hourly.size(); ++i) {
        if (!m_hourTimes[i]->isVisible())
            continue;
        drawWeatherGlyph(painter,
                         {content.x + cellWidth * double(i) + (cellWidth - 22) / 2, rowTop + 16, 22,
                          22},
                         m_data.hourly[i].code, widgetTheme(this));
    }

    if (!large)
        return;
    const double dailyTop = content.y + 200.0;
    const double dailyHeight =
            std::max(1.0, (content.bottom() - dailyTop) / double(m_dayNames.size()));
    painter.drawHorizontalLine(content.x, dailyTop - 6, content.width, weatherInk(0.22), 1);
    for (size_t i = 0; i < m_dayNames.size(); ++i) {
        if (!m_dayNames[i]->isVisible())
            continue;
        const size_t index = i + 1;
        if (index >= m_data.daily.size())
            continue;
        const double y = dailyTop + dailyHeight * double(i);
        const double glyph = 20;
        drawWeatherGlyph(painter,
                         {content.x + content.width * 0.49 + (content.width * 0.03 - glyph) / 2,
                          y + (dailyHeight - glyph) / 2, glyph, glyph},
                         m_data.daily[index].code, widgetTheme(this));
    }
}

void WeatherWidget::retranslateContent()
{
    m_city->setColor(ui::ColorRecipe(weatherInk(1.0)));
    m_condition->setColor(ui::ColorRecipe(weatherInk(0.96)));
    m_humidity->setColor(ui::ColorRecipe(weatherInk(0.80)));
    m_highLow->setColor(ui::ColorRecipe(weatherInk(0.86)));
    for (size_t i = 0; i < m_hourTimes.size(); ++i) {
        m_hourTimes[i]->setColor(ui::ColorRecipe(weatherInk(0.88)));
        m_hourTemperatures[i]->setColor(ui::ColorRecipe(weatherInk(0.96)));
    }
    for (size_t i = 0; i < m_dayNames.size(); ++i) {
        m_dayNames[i]->setColor(ui::ColorRecipe(weatherInk(0.92)));
        m_dayTemperatures[i]->setColor(ui::ColorRecipe(weatherInk(0.96)));
    }
    refresh();
}

} // namespace fm
