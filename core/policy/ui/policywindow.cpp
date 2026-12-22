// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "policywindow.h"

#include "base/dbus.h"
#include "base/event_loop.h"
#include "base/i18n.h"
#include "base/json.h"
#include "ui/application.h"
#include "ui/button.h"
#include "ui/cell_layout.h"
#include "ui/color_mixer.h"
#include "ui/color_id.h"
#include "ui/combo_box.h"
#include "ui/event.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/popup_glass.h"
#include "ui/scroll_view.h"
#include "ui/switch.h"
#include "ui/theme.h"
#include "ui/window_header.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <map>
#include <memory>
#include <optional>
#include <pwd.h>
#include <string>
#include <utility>
#include <vector>

namespace PolicyUI {
namespace {

namespace base = Lingmo::Base;
namespace dbus = Lingmo::Base::dbus;
using namespace Lingmo::ui;
using Lingmo::i18n::format;
using Lingmo::i18n::tr;

constexpr char kPolicyService[] = "org.lingmo.Policy";
constexpr char kPolicyPath[] = "/org/lingmo/Policy";
constexpr char kPolicyInterface[] = "org.lingmo.Policy";
constexpr double kHeaderHeight = 44;
constexpr double kSidebarWidth = 224;
constexpr double kStatusHeight = 32;

std::string lowerAscii(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return text;
}

std::string translate(const std::string &text)
{
    if (text.empty())
        return {};
    return tr(text.c_str());
}

template<typename T>
T valueOf(const dbus::VariantMap &map, const std::string &key, T fallback = T())
{
    const auto it = map.find(key);
    return it == map.end() ? fallback : it->second.value<T>(fallback);
}

std::string activationLabel(const std::string &activation)
{
    if (activation == "relogin")
        return tr("After next sign-in");
    if (activation == "reboot")
        return tr("After restart");
    return tr("Immediate");
}

std::string sourceLabel(const std::string &source)
{
    if (source.empty() || source == "default")
        return tr("Default");
    return source;
}

std::string targetLabel(const std::string &target)
{
    if (target == "computer")
        return tr("Computer");
    if (target == "user" || target == "user:all")
        return tr("All users");
    if (target.rfind("user:", 0) == 0)
        return format(tr("User {uid}"), {{"uid", target.substr(5)}});
    return target;
}

struct FeatureInfo
{
    std::string id;
    std::string component;
    std::string componentName;
    std::string name;
    std::string description;
    std::string configured;
    std::string effective = "enabled";
    std::string source = "default";
    std::string activation = "live";
    std::string blockedBy;
    bool locked = false;
    bool available = true;
};

struct PolicyInfo
{
    std::string key;
    std::string value;
    std::string source = "default";
    std::string scope;
    bool enforced = false;
    bool locked = false;
    bool conflict = false;
};

struct GpoInfo
{
    std::string id;
    std::string name;
    bool enabled = true;
    bool computerEnabled = true;
    bool userEnabled = true;
    uint64_t version = 1;
};

struct ConflictInfo
{
    std::string key;
    std::string winnerValue;
    std::string winnerSource;
    std::string loserValue;
    std::string loserSource;
};

struct ReportData
{
    std::string target;
    uint64_t revision = 0;
    std::vector<PolicyInfo> policies;
    std::vector<FeatureInfo> features;
    std::vector<ConflictInfo> conflicts;
};

bool parseReport(const std::string &text, ReportData &report)
{
    const auto parsed = base::json::Value::parse(text);
    if (!parsed || !parsed->isObject())
        return false;
    ReportData result;
    result.target = (*parsed)["target"].toString();
    result.revision = uint64_t(std::max(0.0, (*parsed)["revision"].toDouble()));

    for (const auto &[key, value] : (*parsed)["policies"].toObject()) {
        PolicyInfo policy;
        policy.key = key;
        policy.value = value["value"].toString();
        policy.source = value["source"].toString("default");
        policy.scope = value["scope"].toString();
        policy.enforced = value["enforced"].toBool();
        policy.locked = value["locked"].toBool();
        policy.conflict = value["conflict"].toBool();
        result.policies.push_back(std::move(policy));
    }

    for (const auto &[id, value] : (*parsed)["features"].toObject()) {
        FeatureInfo feature;
        feature.id = id;
        feature.component = value["component"].toString();
        feature.name = value["name"].toString();
        feature.description = value["description"].toString();
        feature.configured = value["configured"].toString("not-configured");
        feature.effective = value["effective"].toString("enabled");
        feature.source = value["source"].toString("default");
        feature.activation = value["activation"].toString("live");
        feature.available = value["available"].toBool(true);
        feature.blockedBy = value["blockedBy"].toString();
        feature.locked = value["locked"].toBool();
        result.features.push_back(std::move(feature));
    }

    for (const auto &item : (*parsed)["conflicts"].toArray()) {
        ConflictInfo conflict;
        conflict.key = item["key"].toString();
        conflict.winnerValue = item["winnerValue"].toString();
        conflict.winnerSource = item["winnerSource"].toString();
        conflict.loserValue = item["loserValue"].toString();
        conflict.loserSource = item["loserSource"].toString();
        result.conflicts.push_back(std::move(conflict));
    }

    report = std::move(result);
    return true;
}

class PolicyHeader : public WindowHeader
{
public:
    PolicyHeader()
        : WindowHeader(kHeaderHeight)
    {
        m_title = addChild<Label>(tr("Group Policy"));
        m_title->setName("policy:window-title");
        m_title->setTextAlignment(Label::TextAlignment::Center);
        m_title->setVerticallyCentered(true);
    }

    void retranslate()
    {
        m_title->setText(tr("Group Policy"));
    }

protected:
    void layout() override
    {
        WindowHeader::layout();
        m_title->setGeometry({120, 0, std::max(0.0, geometry().width - 240), kHeaderHeight});
    }

private:
    Label *m_title = nullptr;
};

class NavItem : public View
{
public:
    explicit NavItem(std::string text)
    {
        m_label = addChild<Label>(std::move(text));
        m_label->setFontSize(14);
        setLayoutHints({.fillWidth = true, .preferredHeight = 40, .minimumHeight = 40,
                        .maximumHeight = 40});
    }

    void setSelected(bool selected)
    {
        if (m_selected == selected)
            return;
        m_selected = selected;
        m_label->setColor(m_selected ? ColorRecipe(ColorId::Highlight) : ColorRecipe(ColorId::Text));
        requestPaint();
    }

    void setText(std::string text) { m_label->setText(std::move(text)); }
    bool acceptsPointer() const override { return true; }
    std::function<void()> onClicked;

protected:
    void layout() override
    {
        m_label->setGeometry({14, 0, std::max(0.0, geometry().width - 28), geometry().height});
        m_label->setVerticallyCentered(true);
    }

    void paint(Painter &painter) override
    {
        const Theme &theme = Theme::current();
        if (m_selected || m_hovered) {
            painter.fillRoundedRect(localRect(), 8,
                                    theme.highlight.withAlpha(m_selected ? 0.14 : 0.07));
        }
    }

    void pointerEnter() override
    {
        m_hovered = true;
        requestPaint();
    }

    void pointerLeave() override
    {
        m_hovered = false;
        requestPaint();
    }

    void pointerPress(const PointerEvent &) override
    {
        if (onClicked)
            onClicked();
    }

private:
    Label *m_label = nullptr;
    bool m_selected = false;
    bool m_hovered = false;
};

class CardView : public View
{
protected:
    void paint(Painter &painter) override
    {
        const Theme &theme = Theme::current();
        const RectF rect = localRect();
        painter.fillRoundedRect(rect, 12, theme.secondBackground);
        painter.strokeRoundedRect(rect, 12,
                                  theme.text.withAlpha(theme.darkMode ? 0.10 : 0.06), 1);
    }
};

class FeatureCard : public CardView
{
public:
    FeatureCard(const FeatureInfo &info, std::function<void(bool)> onToggle)
    {
        setName("policy:feature:" + info.id);
        const std::string title = translate(info.name.empty() ? info.id : info.name);
        m_title = addChild<Label>(title);
        m_title->setFontSize(14);
        m_title->setWeight(600);
        m_title->setElide(Label::Elide::Right);

        m_description = addChild<Label>(translate(info.description));
        m_description->setFontSize(12);
        m_description->setColor(ColorId::DisabledText);
        m_description->setElide(Label::Elide::Right);

        const std::string state = !info.available
                                          ? tr("Unavailable")
                                          : (info.effective == "enabled" ? tr("Enabled") : tr("Disabled"));
        std::string meta = format(tr("{state} · Source: {source} · Activation: {activation}"),
                                  {{"state", state},
                                   {"source", sourceLabel(info.source)},
                                   {"activation", activationLabel(info.activation)}});
        if (info.locked)
            meta += std::string(" · ") + tr("Managed by policy");
        if (!info.available && !info.blockedBy.empty())
            meta += std::string(" · ") + format(tr("Blocked by {feature}"), {{"feature", info.blockedBy}});
        m_meta = addChild<Label>(meta);
        m_meta->setFontSize(11);
        m_meta->setColor(ColorId::DisabledText);
        m_meta->setElide(Label::Elide::Right);

        m_switch = addChild<Switch>();
        m_switch->setName("policy:feature-switch:" + info.id);
        m_switch->setChecked(info.effective == "enabled");
        m_switch->setEnabled(info.available);
        if (info.available && onToggle)
            m_switch->onToggled = std::move(onToggle);
        setLayoutHints({.fillWidth = true, .preferredHeight = 88, .minimumHeight = 88,
                        .maximumHeight = 88});
    }

protected:
    void layout() override
    {
        const double width = geometry().width;
        m_switch->setGeometry({width - 16 - 38, 18, 38, 20});
        const double textWidth = std::max(0.0, width - 32 - 54);
        m_title->setGeometry({16, 12, textWidth, 20});
        m_description->setGeometry({16, 34, textWidth, 18});
        m_meta->setGeometry({16, 58, textWidth, 16});
    }

private:
    Label *m_title = nullptr;
    Label *m_description = nullptr;
    Label *m_meta = nullptr;
    Switch *m_switch = nullptr;
};

class PolicyCard : public CardView
{
public:
    explicit PolicyCard(const PolicyInfo &info)
    {
        setName("policy:policy:" + info.key);
        m_key = addChild<Label>(info.key);
        m_key->setFontSize(13);
        m_key->setWeight(600);
        m_key->setFontFamily("monospace");
        m_key->setElide(Label::Elide::Right);
        m_value = addChild<Label>(info.value);
        m_value->setFontSize(15);
        m_value->setWeight(600);
        m_value->setElide(Label::Elide::Right);

        std::string meta = format(tr("Source: {source} · Scope: {scope}"),
                                  {{"source", sourceLabel(info.source)},
                                   {"scope", info.scope == "computer" ? tr("Computer") : tr("User")}});
        if (info.enforced)
            meta += std::string(" · ") + tr("Enforced");
        if (info.conflict)
            meta += std::string(" · ") + tr("Conflicts with another scope");
        m_meta = addChild<Label>(meta);
        m_meta->setFontSize(11);
        m_meta->setColor(info.conflict ? ColorRecipe(accent::orange) : ColorRecipe(ColorId::DisabledText));
        m_meta->setElide(Label::Elide::Right);
        setLayoutHints({.fillWidth = true, .preferredHeight = 88, .minimumHeight = 88,
                        .maximumHeight = 88});
    }

protected:
    void layout() override
    {
        const double width = geometry().width;
        const double textWidth = std::max(0.0, width - 32);
        m_key->setGeometry({16, 12, textWidth, 18});
        m_value->setGeometry({16, 33, textWidth, 22});
        m_meta->setGeometry({16, 59, textWidth, 16});
    }

private:
    Label *m_key = nullptr;
    Label *m_value = nullptr;
    Label *m_meta = nullptr;
};

class GpoCard : public CardView
{
public:
    explicit GpoCard(const GpoInfo &info)
    {
        setName("policy:gpo:" + info.id);
        m_name = addChild<Label>(translate(info.name.empty() ? info.id : info.name));
        m_name->setFontSize(14);
        m_name->setWeight(600);
        m_name->setElide(Label::Elide::Right);
        m_description = addChild<Label>(info.id);
        m_description->setFontSize(12);
        m_description->setFontFamily("monospace");
        m_description->setColor(ColorId::DisabledText);
        m_description->setElide(Label::Elide::Right);

        const std::string state = info.enabled ? tr("Enabled") : tr("Disabled");
        std::string meta = format(tr("{state} · Version {version} · Computer: {computer} · User: {user}"),
                                  {{"state", state},
                                   {"version", std::to_string(info.version)},
                                   {"computer", info.computerEnabled ? tr("On") : tr("Off")},
                                   {"user", info.userEnabled ? tr("On") : tr("Off")}});
        m_meta = addChild<Label>(meta);
        m_meta->setFontSize(11);
        m_meta->setColor(ColorId::DisabledText);
        m_meta->setElide(Label::Elide::Right);
        setLayoutHints({.fillWidth = true, .preferredHeight = 88, .minimumHeight = 88,
                        .maximumHeight = 88});
    }

protected:
    void layout() override
    {
        const double width = geometry().width;
        const double textWidth = std::max(0.0, width - 32);
        m_name->setGeometry({16, 12, textWidth, 20});
        m_description->setGeometry({16, 34, textWidth, 18});
        m_meta->setGeometry({16, 58, textWidth, 16});
    }

private:
    Label *m_name = nullptr;
    Label *m_description = nullptr;
    Label *m_meta = nullptr;
};

class ConflictCard : public CardView
{
public:
    explicit ConflictCard(const ConflictInfo &info)
    {
        setName("policy:conflict:" + info.key);
        m_key = addChild<Label>(info.key);
        m_key->setFontSize(13);
        m_key->setWeight(600);
        m_key->setFontFamily("monospace");
        m_key->setElide(Label::Elide::Right);
        m_detail = addChild<Label>(format(
                tr("{winner} from {winnerSource} overrides {loser} from {loserSource}"),
                {{"winner", info.winnerValue},
                 {"winnerSource", info.winnerSource},
                 {"loser", info.loserValue},
                 {"loserSource", info.loserSource}}));
        m_detail->setFontSize(12);
        m_detail->setColor(ColorRecipe(accent::orange));
        m_detail->setElide(Label::Elide::Right);
        setLayoutHints({.fillWidth = true, .preferredHeight = 64, .minimumHeight = 64,
                        .maximumHeight = 64});
    }

protected:
    void layout() override
    {
        const double width = geometry().width;
        const double textWidth = std::max(0.0, width - 32);
        m_key->setGeometry({16, 12, textWidth, 18});
        m_detail->setGeometry({16, 34, textWidth, 18});
    }

private:
    Label *m_key = nullptr;
    Label *m_detail = nullptr;
};

class SummaryCard : public CardView
{
public:
    explicit SummaryCard(std::vector<std::pair<std::string, std::string>> rows)
        : m_rowCount(rows.size())
    {
        for (const auto &[label, value] : rows) {
            auto *left = addChild<Label>(label);
            left->setFontSize(13);
            left->setColor(ColorId::DisabledText);
            left->setElide(Label::Elide::Right);
            auto *right = addChild<Label>(value);
            right->setFontSize(13);
            right->setWeight(600);
            right->setTextAlignment(Label::TextAlignment::Right);
            right->setElide(Label::Elide::Right);
            m_rows.emplace_back(left, right);
        }
        setLayoutHints({.fillWidth = true, .preferredHeight = heightFor(m_rowCount),
                        .minimumHeight = heightFor(m_rowCount), .maximumHeight = heightFor(m_rowCount)});
    }

protected:
    void layout() override
    {
        const double width = geometry().width;
        const double half = std::max(0.0, (width - 48) / 2);
        double y = 10;
        for (auto &[left, right] : m_rows) {
            left->setGeometry({16, y, half, 28});
            left->setVerticallyCentered(true);
            right->setGeometry({24 + half, y, half, 28});
            right->setVerticallyCentered(true);
            y += 28;
        }
    }

private:
    static double heightFor(size_t rows) { return double(rows) * 28 + 20; }

    size_t m_rowCount = 0;
    std::vector<std::pair<Label *, Label *>> m_rows;
};

enum class Page {
    ComputerPolicies,
    UserPolicies,
    Gpos,
    Features,
    Report,
};

} // namespace

class PolicyView : public View
{
public:
    explicit PolicyView(PolicyWindow &owner)
        : m_owner(owner)
        , m_alive(std::make_shared<char>())
    {
        setName("policy:root");
        m_header = addChild<PolicyHeader>();
        m_menuButton = addChild<Button>("⋯");
        m_menuButton->setName("policy:local-menu");
        m_menuButton->setToolTip(tr("Menu"));
        m_menuButton->onClicked = [this] { m_owner.showMenu(m_menuButton); };

        m_sidebar = addChild<View>();
        m_sidebar->setName("policy:sidebar");
        auto *nav = m_sidebar->addChild<ColumnLayout>();
        nav->setPadding(Margins{8, 16, 8, 8});
        nav->setSpacing(4);
        m_sidebarColumn = nav;
        const struct
        {
            Page page;
            const char *id;
            const char *text;
        } entries[] = {
                {Page::ComputerPolicies, "policy:nav:computer", "Computer policies"},
                {Page::UserPolicies, "policy:nav:user", "User policies"},
                {Page::Gpos, "policy:nav:gpos", "GPOs"},
                {Page::Features, "policy:nav:features", "Components & features"},
                {Page::Report, "policy:nav:report", "Policy report"},
        };
        for (const auto &entry : entries) {
            auto *item = nav->addChild<NavItem>(tr(entry.text));
            item->setName(entry.id);
            item->onClicked = [this, page = entry.page] { selectPage(page); };
            m_navItems.push_back(item);
        }

        m_body = addChild<ScrollView>();
        m_body->setName("policy:body");
        m_content = m_body->setContent<ColumnLayout>();
        m_content->setPadding(Margins::all(24));
        m_content->setSpacing(12);

        m_status = addChild<Label>();
        m_status->setName("policy:status");
        m_status->setFontSize(12);
        m_status->setColor(ColorId::DisabledText);
        m_status->setElide(Label::Elide::Right);

        populateLocalUsers();
        updateNavigation();
        rebuild();
        connectToService();
    }

    ~PolicyView() override
    {
        m_alive.reset();
    }

    bool canRefresh() const { return m_available && !m_loadingReport && !m_loadingGpos && !m_mutating; }

    void refresh()
    {
        if (!m_available || !m_policy.isValid())
            return;
        refreshCurrent();
    }

    void selectPage(Page page)
    {
        if (m_page == page)
            return;
        m_page = page;
        updateNavigation();
        rebuild();
        refreshCurrent();
    }

    void retranslate()
    {
        m_header->retranslate();
        m_menuButton->setToolTip(tr("Menu"));
        const char *names[] = {tr("Computer policies"), tr("User policies"), tr("GPOs"),
                               tr("Components & features"), tr("Policy report")};
        for (size_t i = 0; i < m_navItems.size(); ++i)
            m_navItems[i]->setText(names[i]);
        rebuild();
    }

private:
    friend class PolicyWindow;

    void setStatus(std::string text)
    {
        m_status->setText(std::move(text));
        m_owner.updateMenus();
    }

    void updateNavigation()
    {
        const Page pages[] = {Page::ComputerPolicies, Page::UserPolicies, Page::Gpos,
                              Page::Features, Page::Report};
        for (size_t i = 0; i < m_navItems.size() && i < 5; ++i)
            m_navItems[i]->setSelected(m_page == pages[i]);
    }

    std::string currentTarget() const
    {
        switch (m_page) {
        case Page::UserPolicies:
            return m_userTarget;
        case Page::ComputerPolicies:
        case Page::Features:
        case Page::Report:
        case Page::Gpos:
            break;
        }
        return "computer";
    }

    void connectToService()
    {
        Application *application = Application::instance();
        if (!application || application->platform() != Application::Platform::Wayland) {
            setStatus(tr("Open Group Policy in a Lingmo system session to connect to the service."));
            return;
        }

        m_bus = dbus::Connection::system(base::EventLoop::current());
        if (!m_bus) {
            setStatus(tr("The system D-Bus is unavailable."));
            return;
        }
        m_policy = dbus::Proxy(m_bus, kPolicyService, kPolicyPath, kPolicyInterface);
        m_policy.setInteractiveAuthorizationAllowed(true);
        m_policy.setTimeout(std::chrono::seconds(120));

        m_ownerWatch = m_bus->watchName(kPolicyService, [this, alive = std::weak_ptr<char>(m_alive)](
                                                               const std::string &owner) {
            if (alive.expired() || owner == m_serviceOwner)
                return;
            m_serviceOwner = owner;
            if (owner.empty()) {
                serviceLost();
            } else {
                m_available = true;
                m_generation++;
                m_loadingReport = false;
                m_loadingGpos = false;
                m_mutating = false;
                m_gposLoaded = false;
                m_reportLoaded = false;
                m_gpos.clear();
                m_gpoError.clear();
                refreshCurrent();
            }
        });
        // Start the D-Bus activatable service even when it is not running yet;
        // the owner watch reloads once it appears.
        m_available = true;
        refreshCurrent();
    }

    void serviceLost()
    {
        m_generation++;
        m_loadingReport = false;
        m_loadingGpos = false;
        m_mutating = false;
        m_available = false;
        m_reportLoaded = false;
        m_gposLoaded = false;
        m_reportCall = {};
        m_gpoCall = {};
        m_mutateCall = {};
        setStatus(tr("The Policy service is unavailable."));
        rebuild();
    }

    void refreshCurrent()
    {
        if (!m_available || !m_policy.isValid()) {
            rebuild();
            return;
        }
        if (m_page == Page::Gpos) {
            if (!m_gposLoaded)
                loadGpos();
            else
                rebuild();
        } else {
            refreshReport();
        }
    }

    void loadGpos()
    {
        if (!m_available || !m_policy.isValid() || m_loadingGpos)
            return;
        m_loadingGpos = true;
        m_gpoError.clear();
        const uint64_t generation = m_generation;
        setStatus(tr("Loading GPOs…"));
        m_gpoCall = m_policy.callAsync(
                "ListGPOs",
                [this, alive = std::weak_ptr<char>(m_alive), generation](const dbus::Reply &reply) {
                    if (alive.expired() || generation != m_generation)
                        return;
                    m_loadingGpos = false;
                    if (reply.isError()) {
                        m_gpoError = reply.error().message;
                        setStatus(tr("Could not load GPOs: ") + m_gpoError);
                        rebuild();
                        return;
                    }
                    const auto gpos = reply.value<std::map<std::string, dbus::VariantMap>>();
                    if (!gpos) {
                        m_gpoError = tr("The Policy service returned an invalid GPO list.");
                        setStatus(m_gpoError);
                        rebuild();
                        return;
                    }
                    m_gpos.clear();
                    for (const auto &[id, map] : *gpos) {
                        GpoInfo gpo;
                        gpo.id = id;
                        gpo.name = valueOf<std::string>(map, "name", id);
                        gpo.enabled = valueOf<bool>(map, "enabled", true);
                        gpo.computerEnabled = valueOf<bool>(map, "computerEnabled", true);
                        gpo.userEnabled = valueOf<bool>(map, "userEnabled", true);
                        gpo.version = valueOf<uint64_t>(map, "version", 1);
                        m_gpos.push_back(std::move(gpo));
                    }
                    m_gposLoaded = true;
                    setStatus(format(tr("Loaded {count} GPOs."),
                                     {{"count", std::to_string(m_gpos.size())}}));
                    rebuild();
                });
    }

    void refreshReport()
    {
        if (!m_available || !m_policy.isValid() || m_loadingReport)
            return;
        m_loadingReport = true;
        const uint64_t generation = m_generation;
        const std::string target = currentTarget();
        setStatus(tr("Loading policies…"));
        m_reportCall = m_policy.callAsync(
                "GetReport",
                [this, alive = std::weak_ptr<char>(m_alive), generation, target](const dbus::Reply &reply) {
                    if (alive.expired() || generation != m_generation)
                        return;
                    m_loadingReport = false;
                    const auto text = reply.value<std::string>();
                    ReportData report;
                    if (!text || !parseReport(*text, report)) {
                        const std::string detail = reply.isError()
                                                            ? reply.error().message
                                                            : tr("The Policy service returned an invalid report.");
                        setStatus(tr("Could not load policies: ") + detail);
                        rebuild();
                        return;
                    }
                    m_report = std::move(report);
                    m_reportTarget = target;
                    m_reportLoaded = true;
                    setStatus(format(tr("Revision {revision} · {policies} policies · {features} features"),
                                     {{"revision", std::to_string(m_report.revision)},
                                      {"policies", std::to_string(m_report.policies.size())},
                                      {"features", std::to_string(m_report.features.size())}}));
                    rebuild();
                },
                target);
    }

    void setFeatureEnabled(const std::string &id, bool enabled)
    {
        if (!m_available || !m_policy.isValid() || m_mutating) {
            rebuild();
            return;
        }
        m_mutating = true;
        const uint64_t generation = m_generation;
        setStatus(tr("Requesting administrator authorization…"));
        m_mutateCall = m_policy.callAsync(
                "SetFeaturePolicy",
                [this, alive = std::weak_ptr<char>(m_alive), generation, id, enabled](
                        const dbus::Reply &reply) {
                    if (alive.expired() || generation != m_generation)
                        return;
                    m_mutating = false;
                    if (reply.isError()) {
                        setStatus(tr("Could not update feature policy: ") + reply.error().message);
                        rebuild();
                        return;
                    }
                    m_reportLoaded = false;
                    refreshReport();
                },
                id, std::string("computer"), std::string(enabled ? "enabled" : "disabled"));
    }

    void changeUserTarget(const std::string &target)
    {
        if (target == m_userTarget)
            return;
        m_userTarget = target;
        m_reportLoaded = false;
        refreshCurrent();
    }

    void clearContent()
    {
        while (!m_content->children().empty())
            m_content->takeChild(m_content->children().back().get());
        m_userCombo = nullptr;
    }

    void addTitle(const std::string &title, const std::string &subtitle)
    {
        auto *titleLabel = m_content->addChild<Label>(title);
        titleLabel->setFontSize(21);
        titleLabel->setWeight(600);
        titleLabel->setLayoutHints({.fillWidth = true});
        auto *subtitleLabel = m_content->addChild<Label>(subtitle);
        subtitleLabel->setFontSize(13);
        subtitleLabel->setColor(ColorId::DisabledText);
        subtitleLabel->setWrap(true);
        subtitleLabel->setLayoutHints({.fillWidth = true});
    }

    void addSection(const std::string &text)
    {
        auto *label = m_content->addChild<Label>(text);
        label->setFontSize(12);
        label->setWeight(600);
        label->setColor(ColorId::DisabledText);
        label->setLetterSpacing(0.4);
        label->setLayoutHints({.fillWidth = true, .margins = {0, 8, 0, 0}});
    }

    void addEmpty(const std::string &text)
    {
        auto *label = m_content->addChild<Label>(text);
        label->setFontSize(13);
        label->setColor(ColorId::DisabledText);
        label->setWrap(true);
        label->setLayoutHints({.fillWidth = true, .margins = {0, 8, 0, 0}});
    }

    void addUserTargetRow()
    {
        auto *row = m_content->addChild<RowLayout>();
        row->setSpacing(10);
        row->setLayoutHints({.fillWidth = true, .margins = {0, 8, 0, 0}});
        auto *label = row->addChild<Label>(tr("Target"));
        label->setFontSize(13);
        label->setColor(ColorId::DisabledText);
        m_userCombo = row->addChild<ComboBox>(m_userTargets);
        m_userCombo->setName("policy:user-target");
        m_userCombo->setLayoutHints({.preferredWidth = 240, .preferredHeight = 36});
        int index = 0;
        for (size_t i = 0; i < m_userTargetValues.size(); ++i) {
            if (m_userTargetValues[i] == m_userTarget)
                index = int(i);
        }
        m_userCombo->setCurrentIndex(index);
        PolicyView *self = this;
        m_userCombo->onActivated = [self](int selected) {
            if (selected >= 0 && size_t(selected) < self->m_userTargetValues.size())
                self->changeUserTarget(self->m_userTargetValues[size_t(selected)]);
        };
    }

    void addPolicyCards()
    {
        if (m_report.policies.empty()) {
            addEmpty(tr("No policies are in effect for this target yet."));
            return;
        }
        for (const PolicyInfo &policy : m_report.policies)
            m_content->addChild<PolicyCard>(policy);
    }

    void rebuild()
    {
        clearContent();
        switch (m_page) {
        case Page::ComputerPolicies:
            addTitle(tr("Computer policies"), tr("Policies that apply to every user of this computer."));
            addSection(format(tr("Effective policies ({count})"),
                              {{"count", std::to_string(m_report.policies.size())}}));
            addPolicyCards();
            break;
        case Page::UserPolicies:
            addTitle(tr("User policies"), tr("Policies that apply to the selected user or to all users."));
            addUserTargetRow();
            addSection(format(tr("Effective policies ({count})"),
                              {{"count", std::to_string(m_report.policies.size())}}));
            addPolicyCards();
            break;
        case Page::Gpos:
            addTitle(tr("GPO management"), tr("Group Policy Objects and their enabled state. Changes require administrator authorization."));
            if (!m_gpoError.empty()) {
                addEmpty(tr("Could not load GPOs: ") + m_gpoError);
            } else if (m_gpos.empty()) {
                addEmpty(m_gposLoaded ? tr("No GPOs have been created yet.")
                                      : tr("Loading GPOs…"));
            } else {
                addSection(format(tr("GPOs ({count})"), {{"count", std::to_string(m_gpos.size())}}));
                for (const GpoInfo &gpo : m_gpos)
                    m_content->addChild<GpoCard>(gpo);
            }
            break;
        case Page::Features:
            addTitle(tr("Components & features"),
                     tr("Turn system components and features on or off. When a policy manages a feature, components reject local changes in their backend."));
            if (m_report.features.empty()) {
                addEmpty(tr("No components with feature manifests were found."));
            } else {
                std::vector<std::string> groups;
                for (const FeatureInfo &feature : m_report.features) {
                    const std::string group = feature.componentName.empty() ? feature.component
                                                                             : feature.componentName;
                    if (std::find(groups.begin(), groups.end(), group) == groups.end())
                        groups.push_back(group);
                }
                for (const std::string &group : groups) {
                    addSection(translate(group));
                    for (const FeatureInfo &feature : m_report.features) {
                        const std::string featureGroup =
                                feature.componentName.empty() ? feature.component : feature.componentName;
                        if (featureGroup != group)
                            continue;
                        const std::string id = feature.id;
                        m_content->addChild<FeatureCard>(feature, [this, id](bool enabled) {
                            setFeatureEnabled(id, enabled);
                        });
                    }
                }
            }
            break;
        case Page::Report:
            addTitle(tr("Policy report"), tr("Summary of effective policies, feature switches and conflicts for this target."));
            m_content->addChild<SummaryCard>(std::vector<std::pair<std::string, std::string>>{
                    {tr("Target"), targetLabel(m_reportTarget.empty() ? currentTarget() : m_reportTarget)},
                    {tr("Revision"), std::to_string(m_report.revision)},
                    {tr("Effective policies"), std::to_string(m_report.policies.size())},
                    {tr("Features"), std::to_string(m_report.features.size())},
                    {tr("Conflicts"), std::to_string(m_report.conflicts.size())},
            });
            addSection(format(tr("Conflicts ({count})"),
                              {{"count", std::to_string(m_report.conflicts.size())}}));
            if (m_report.conflicts.empty()) {
                addEmpty(tr("No policy conflicts were found."));
            } else {
                for (const ConflictInfo &conflict : m_report.conflicts)
                    m_content->addChild<ConflictCard>(conflict);
            }
            break;
        }
        requestLayout();
        m_owner.updateMenus();
    }

    void populateLocalUsers()
    {
        m_userTargets = {tr("All users")};
        m_userTargetValues = {"user:all"};
        setpwent();
        int count = 0;
        while (passwd *entry = getpwent()) {
            if (entry->pw_uid < 1000 || entry->pw_uid >= 60000 || count >= 20)
                continue;
            m_userTargets.push_back(format(tr("{name} ({uid})"),
                                           {{"name", entry->pw_name},
                                            {"uid", std::to_string(entry->pw_uid)}}));
            m_userTargetValues.push_back("user:" + std::to_string(entry->pw_uid));
            ++count;
        }
        endpwent();
        m_userTarget = "user:all";
        const int current = int(getuid());
        if (current >= 1000 && current < 60000) {
            const std::string own = "user:" + std::to_string(current);
            if (std::find(m_userTargetValues.begin(), m_userTargetValues.end(), own) != m_userTargetValues.end()) {
                m_userTarget = own;

            }
        }
    }

protected:
    void layout() override
    {
        const RectF rect = localRect();
        m_header->setGeometry({0, 0, rect.width, kHeaderHeight});
        m_menuButton->setGeometry({12, 6, 40, 32});
        m_sidebar->setGeometry({0, kHeaderHeight, kSidebarWidth,
                                std::max(0.0, rect.height - kHeaderHeight)});
        if (m_sidebarColumn)
            m_sidebarColumn->setGeometry({0, 0, kSidebarWidth, 240});
        const double contentX = kSidebarWidth;
        const double contentWidth = std::max(0.0, rect.width - kSidebarWidth);
        m_body->setGeometry({contentX, kHeaderHeight, contentWidth,
                             std::max(0.0, rect.height - kHeaderHeight - kStatusHeight)});
        m_status->setGeometry({contentX + 24, rect.height - kStatusHeight + 6,
                               std::max(0.0, contentWidth - 48), 20});
        const double cardWidth = std::max(0.0, contentWidth - 48);
        for (const auto &child : m_content->children()) {
            LayoutHints hints = child->layoutHints();
            if (hints.fillWidth)
                hints.maximumWidth = cardWidth;
            child->setLayoutHints(hints);
        }
        updateSurfaceMaterial();
    }

    void paint(Painter &painter) override
    {
        const RectF rect = localRect();
        const Theme &theme = Theme::current();
        if (!m_glassAvailable)
            painter.fillRect({0, 0, rect.width, kHeaderHeight}, theme.secondBackground);
        else if (window() && !window()->isActive())
            painter.fillRect({0, 0, rect.width, kHeaderHeight}, theme.background.withAlpha(0.12));
        painter.fillRect({0, kHeaderHeight, kSidebarWidth, rect.height - kHeaderHeight},
                         theme.secondBackground);
        painter.fillRect({kSidebarWidth, kHeaderHeight, rect.width - kSidebarWidth,
                          rect.height - kHeaderHeight},
                         theme.background);
        const double line = 1 / painter.scale();
        painter.fillRect({kSidebarWidth - line, kHeaderHeight, line, rect.height - kHeaderHeight},
                         theme.text.withAlpha(theme.darkMode ? 0.10 : 0.07));
        painter.fillRect({0, kHeaderHeight, rect.width, line},
                         theme.text.withAlpha(theme.darkMode ? 0.12 : 0.08));
        painter.fillRect({kSidebarWidth, rect.height - kStatusHeight, rect.width - kSidebarWidth, line},
                         theme.text.withAlpha(theme.darkMode ? 0.10 : 0.07));
    }

private:
    void updateSurfaceMaterial()
    {
        Window *surface = window();
        if (!surface)
            return;
        m_glassAvailable = surface->backgroundGlassAvailable();
        const Theme &theme = Theme::current();
        surface->setBackgroundColor(m_glassAvailable ? Color{0, 0, 0, 0} : theme.background);
        surface->setTranslucentSubpixelText(!m_glassAvailable);
        if (m_glassAvailable) {
            surface->setBackgroundGlass(popupGlass(theme.darkMode));
            surface->setBackgroundBlur(localRect(), theme.windowRadius);
        } else {
            surface->setBackgroundGlass(std::nullopt);
            surface->setBackgroundBlur({}, 0);
        }
    }

    PolicyWindow &m_owner;
    PolicyHeader *m_header = nullptr;
    Button *m_menuButton = nullptr;
    View *m_sidebar = nullptr;
    ColumnLayout *m_sidebarColumn = nullptr;
    ScrollView *m_body = nullptr;
    ColumnLayout *m_content = nullptr;
    Label *m_status = nullptr;
    ComboBox *m_userCombo = nullptr;
    std::vector<NavItem *> m_navItems;
    std::vector<std::string> m_userTargets;
    std::vector<std::string> m_userTargetValues;
    std::string m_userTarget = "user:all";

    dbus::Connection *m_bus = nullptr;
    dbus::Proxy m_policy;
    dbus::NameWatch m_ownerWatch;
    dbus::PendingCall m_reportCall;
    dbus::PendingCall m_gpoCall;
    dbus::PendingCall m_mutateCall;
    std::shared_ptr<char> m_alive;
    std::string m_serviceOwner;
    ReportData m_report;
    std::string m_reportTarget;
    std::vector<GpoInfo> m_gpos;
    std::string m_gpoError;
    Page m_page = Page::ComputerPolicies;

    uint64_t m_generation = 0;
    bool m_available = false;
    bool m_loadingReport = false;
    bool m_loadingGpos = false;
    bool m_mutating = false;
    bool m_reportLoaded = false;
    bool m_gposLoaded = false;
    bool m_glassAvailable = false;
};

PolicyWindow::PolicyWindow()
{
    m_window.setTitle(tr("Group Policy"));
    m_window.setMinimumSize({780, 560});
    m_window.resize({1040, 720});
    m_window.setRestoresSize("lingmo-policy");
    auto view = std::make_unique<PolicyView>(*this);
    m_view = view.get();
    m_window.setContentView(std::move(view));
    m_about = std::make_unique<AboutDialog>(&m_window);
    m_about->setName(tr("Group Policy"));
    m_about->setDescription(tr("Manage system policies and component feature switches."));
    m_about->setIconSource("lingmo-policy");
    if (auto *bus = Application::instance()->sessionBus())
        m_globalMenu = std::make_unique<GlobalMenu>(bus, menuEntries());
    if (m_globalMenu) {
        m_view->m_menuButton->setVisible(!m_globalMenu->isAvailable());
        m_menuAvailability = m_globalMenu->availabilityChanged.connect([this](bool available) {
            m_view->m_menuButton->setVisible(!available);
            m_view->requestLayout();
        });
    }
    m_language = Application::instance()->languageChanged.connect([this] {
        m_window.setTitle(tr("Group Policy"));
        m_about->setName(tr("Group Policy"));
        m_about->setDescription(tr("Manage system policies and component feature switches."));
        m_view->retranslate();
        updateMenus();
    });

    m_window.addShortcut(ControlModifier, key::letter('r'), [this] { m_view->refresh(); });
    m_window.addShortcut(ControlModifier, key::letter('q'), [] { Application::instance()->quit(); });
    m_window.addShortcut(NoModifier, key::F1, [this] { showAbout(); });
}

PolicyWindow::~PolicyWindow() = default;

void PolicyWindow::show()
{
    m_window.show();
}

std::vector<GlobalMenu::Entry> PolicyWindow::menuEntries()
{
    auto item = [](std::string label, std::function<void()> action, bool enabled = true,
                   std::string shortcut = {}) {
        GlobalMenu::Entry entry;
        entry.label = std::move(label);
        entry.action = std::move(action);
        entry.enabled = enabled;
        entry.shortcut = std::move(shortcut);
        return entry;
    };

    GlobalMenu::Entry file;
    file.label = tr("File");
    file.children = {
            item(tr("Refresh"), [this] { m_view->refresh(); }, m_view->canRefresh(), "Ctrl+R"),
            item(tr("Quit"), [] { Application::instance()->quit(); }, true, "Ctrl+Q"),
    };
    GlobalMenu::Entry help;
    help.label = tr("Help");
    help.children = {item(tr("About Group Policy"), [this] { showAbout(); }, true, "F1")};
    return {std::move(file), std::move(help)};
}

void PolicyWindow::showMenu(View *anchor)
{
    m_localMenu = std::make_unique<Menu>();
    auto *file = m_localMenu->addSubmenu(tr("File"));
    const size_t refreshIndex = file->addItem(tr("Refresh"), [this] { m_view->refresh(); }, "Ctrl+R");
    file->setItemEnabled(refreshIndex, m_view->canRefresh());
    file->addItem(tr("Quit"), [] { Application::instance()->quit(); }, "Ctrl+Q");
    auto *help = m_localMenu->addSubmenu(tr("Help"));
    help->addItem(tr("About Group Policy"), [this] { showAbout(); }, "F1");
    m_localMenu->popupFor(anchor);
}

void PolicyWindow::showAbout()
{
    m_about->show();
}

void PolicyWindow::updateMenus()
{
    if (m_globalMenu)
        m_globalMenu->update(menuEntries());
}

} // namespace PolicyUI
