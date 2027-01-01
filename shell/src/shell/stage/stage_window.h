// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <map>
#include <set>
#include <vector>

#include "base/file_watcher.h"
#include "base/settings.h"
#include "base/signal.h"
#include "base/timer.h"
#include "shell/shell.h"
#include "wm/stage/stage_manager.h"
#include "shell/screenshot/screen_grabber.h"

namespace Lingmo::ui {
class Button;
class Animation;
class ThemeIcon;
}

namespace Lingmo::Shell {

class ShellWindow;

// The compositor-owned recent-groups strip. It deliberately has no Desk
// controls: Desk remains a separate workspace feature. One strip belongs to
// one logical output and only shows that output's background groups.
class StageWindow final : public Component
{
public:
    StageWindow(Shell *shell, std::unique_ptr<ScreenGrabber> grabber,
                const Shell::Output &output);
    ~StageWindow() override;

    bool isShown() const;
    ShellWindow *window() const { return m_window.get(); }
    const std::string &outputName() const { return m_output.name; }
    void setUserVisible(bool visible);

private:
    class View;

    void sync(const wm::StageManager::Snapshot &snapshot);
    void place();
    void updateVisibility();
    void refreshThumbnails();
    void pruneThumbnails();
    std::string outputIdFor(const Shell::Output &output) const;

    Shell *m_shell;
    std::unique_ptr<ShellWindow> m_window;
    View *m_view = nullptr;
    std::vector<base::Subscription> m_subscriptions;
    wm::StageManager::Snapshot m_snapshot;
    Shell::Output m_output;
    bool m_userVisible = true;
    std::unique_ptr<ScreenGrabber> m_grabber;
    std::unique_ptr<ui::Animation> m_visibilityAnimation;
    double m_visibilityProgress = 0;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    struct Thumbnail {
        uint64_t revision = 0;
        ui::Bitmap bitmap;
    };
    struct FailedCapture {
        uint64_t revision = 0;
        std::chrono::steady_clock::time_point at;
    };
    std::map<wm::StageManager::Id, uint64_t> m_captured;
    std::map<wm::StageManager::Id, Thumbnail> m_thumbnails;
    std::map<wm::StageManager::Id, FailedCapture> m_failed;
    base::Timer m_retryTimer;
    std::chrono::steady_clock::time_point m_lastCaptureAt {};
    bool m_capturePending = false;
};

// One StageWindow per logical output: a strip on one screen shows only that
// screen's background groups. Replaces strips as outputs come and go and
// follows the StageManager/StripVisible setting.
class StageStrips final : public Component
{
public:
    StageStrips(Shell *shell, std::function<std::unique_ptr<ScreenGrabber>()> makeGrabber);
    ~StageStrips() override;

private:
    void rebuild();
    void applyVisible();

    Shell *m_shell;
    std::function<std::unique_ptr<ScreenGrabber>()> m_makeGrabber;
    base::Subscription m_outputsChanged;
    base::Settings m_settings;
    base::FileWatch m_settingsWatch;
    bool m_userVisible = true;
    std::vector<std::unique_ptr<StageWindow>> m_strips;
};

} // namespace Lingmo::Shell
