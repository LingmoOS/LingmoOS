// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#pragma once

#include <functional>
#include <memory>
#include <string>

namespace Lingmo::Shell {

class AboutCardView;
class Shell;
class ShellWindow;

// A macOS-style "About this computer" card the status bar's user menu opens
// instead of the Settings About page: the system logo, name and version over
// a few key facts (machine, memory, disk), with a "More information" link
// that still leads to Settings. A toplevel kept above applications and
// centred by the window manager, like PowerDialog.
class AboutDialog
{
public:
    explicit AboutDialog(Shell *shell);
    ~AboutDialog();

    AboutDialog(const AboutDialog &) = delete;
    AboutDialog &operator=(const AboutDialog &) = delete;

    // Shows the dialog, or raises it when it is shown already.
    void show();
    // Hides it.
    void close();
    bool isOpen() const;

    ShellWindow *window() const { return m_window.get(); }

private:
    Shell *m_shell;
    std::unique_ptr<ShellWindow> m_window;
    AboutCardView *m_content = nullptr;
};

} // namespace Lingmo::Shell
