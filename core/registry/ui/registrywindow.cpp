// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "registrywindow.h"

#include "base/dbus.h"
#include "base/event_loop.h"
#include "base/i18n.h"
#include "registrycontent.h"
#include "ui/application.h"
#include "ui/button.h"
#include "ui/cell_layout.h"
#include "ui/event.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/list_view.h"
#include "ui/painter.h"
#include "ui/popup_glass.h"
#include "ui/scroll_view.h"
#include "ui/text_area.h"
#include "ui/theme.h"
#include "ui/window_header.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <memory>
#include <string>
#include <vector>

namespace Registry {
namespace {

namespace base = Lingmo::Base;
namespace dbus = Lingmo::Base::dbus;
using namespace Lingmo::ui;
using Lingmo::i18n::format;
using Lingmo::i18n::tr;

constexpr char kRegistryService[] = "org.lingmo.Registry";
constexpr char kRegistryPath[] = "/org/lingmo/Registry";
constexpr char kRegistryInterface[] = "org.lingmo.Registry";
constexpr double kHeaderHeight = 44;

std::string lowerAscii(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return text;
}

void setMaximumWidth(View* view, double width)
{
    LayoutHints hints = view->layoutHints();
    hints.maximumWidth = width;
    view->setLayoutHints(hints);
}

class RegistryHeader : public WindowHeader
{
public:
    RegistryHeader()
        : WindowHeader(kHeaderHeight)
    {
        m_title = addChild<Label>(tr("Registry"));
        m_title->setName("registry:window-title");
        m_title->setTextAlignment(Label::TextAlignment::Center);
        m_title->setVerticallyCentered(true);
    }

    void retranslate()
    {
        m_title->setText(tr("Registry"));
    }

protected:
    void layout() override
    {
        WindowHeader::layout();
        m_title->setGeometry({80, 0, std::max(0.0, geometry().width - 160), kHeaderHeight});
    }

private:
    Label* m_title = nullptr;
};

} // namespace

class RegistryView : public View
{
public:
    explicit RegistryView(RegistryWindow& owner)
        : m_owner(owner)
        , m_alive(std::make_shared<char>())
    {
        setName("registry:root");
        m_header = addChild<RegistryHeader>();
        m_menuButton = addChild<Button>("⋯");
        m_menuButton->setName("registry:local-menu");
        m_menuButton->setToolTip(tr("Menu"));
        m_menuButton->onClicked = [this] { m_owner.showMenu(m_menuButton); };

        m_body = addChild<ScrollView>();
        m_body->setName("registry:body");
        m_content = m_body->setContent<ColumnLayout>();
        m_content->setPadding(Margins::all(24));
        m_content->setSpacing(18);

        auto* filesTitle = m_content->addChild<Label>(tr("Configuration files"));
        filesTitle->setFontSize(18);

        RowLayout* filterRow = m_content->addChild<RowLayout>();
        filterRow->setSpacing(10);
        m_filter = filterRow->addChild<TextArea>();
        m_filter->setName("registry:filter");
        m_filter->setPlaceholder(tr("Filter paths under /etc"));
        m_filter->setWrapMode(TextArea::WrapMode::NoWrap);
        m_filter->setFrameVisible(true);
        m_filter->setLayoutHints({.fillWidth = true, .preferredWidth = 320, .preferredHeight = 36,
                                  .minimumWidth = 120, .minimumHeight = 36,
                                  .maximumHeight = 36});
        m_filter->onTextChanged = [this] { updateFileList(); };
        m_refreshFiles = filterRow->addChild<Button>(tr("Refresh"));
        m_refreshFiles->setName("registry:refresh");
        m_refreshFiles->onClicked = [this] { refreshFiles(); };

        m_fileCount = m_content->addChild<Label>();
        m_fileCount->setName("registry:file-count");

        m_fileList = m_content->addChild<ListView>();
        m_fileList->setName("registry:file-list");
        m_fileList->setRowHeight(44);
        m_fileList->setSpacing(0);
        m_fileList->setLayoutHints({.fillWidth = true, .minimumHeight = 120, .maximumHeight = 240});
        m_fileList->createItem = [] { return std::make_unique<Button>(); };
        m_fileList->bindItem = [this](View* item, size_t index) {
            auto* row = static_cast<Button*>(item);
            if (index >= m_filteredFiles.size())
                return;
            const std::string path = m_filteredFiles[index];
            row->setName("registry:file:" + path);
            row->setText(path);
            row->onClicked = [this, path] { selectFile(path); };
        };
        m_noFiles = m_content->addChild<Label>();
        m_noFiles->setName("registry:no-files");
        m_noFiles->setWrap(true);
        m_noFiles->setLayoutHints({.fillWidth = true});

        auto* selectedTitle = m_content->addChild<Label>(tr("Selected file"));
        selectedTitle->setFontSize(18);
        m_path = m_content->addChild<Label>();
        m_path->setName("registry:path");
        m_path->setWrap(true);
        m_resolvedPath = m_content->addChild<Label>();
        m_resolvedPath->setName("registry:resolved-path");
        m_resolvedPath->setWrap(true);
        m_format = m_content->addChild<Label>();
        m_format->setName("registry:format");
        m_format->setWrap(true);
        m_editor = m_content->addChild<TextArea>();
        m_editor->setName("registry:editor");
        m_editor->setFont("monospace", 13, 400);
        m_editor->setWrapMode(TextArea::WrapMode::Wrap);
        m_editor->setPadding(Margins::all(10));
        m_editor->setFrameVisible(true);
        m_editor->setReadOnly(true);
        m_editor->setLayoutHints({.fillWidth = true, .preferredHeight = 340, .minimumHeight = 280});
        m_editor->onTextChanged = [this] { editorChanged(); };

        m_noSelection = m_content->addChild<Label>(
                tr("Select a file to inspect or edit its original contents."));
        m_noSelection->setName("registry:no-selection");
        m_noSelection->setWrap(true);
        m_noSelection->setLayoutHints({.fillWidth = true, .minimumHeight = 120});
        m_validation = m_content->addChild<Label>();
        m_validation->setName("registry:validation");
        m_validation->setWrap(true);
        m_validation->setLayoutHints({.fillWidth = true});

        RowLayout* actions = m_content->addChild<RowLayout>();
        actions->setSpacing(10);
        m_discard = actions->addChild<Button>(tr("Discard edits"));
        m_discard->setName("registry:discard");
        m_discard->onClicked = [this] { discardEdits(); };
        m_rollback = actions->addChild<Button>(tr("Roll back last save"));
        m_rollback->setName("registry:rollback");
        m_rollback->onClicked = [this] { rollback(); };
        View* stretch = actions->addChild<View>();
        stretch->setLayoutHints({.fillWidth = true});
        m_save = actions->addChild<Button>(tr("Save changes"));
        m_save->setName("registry:save");
        m_save->onClicked = [this] { save(); };

        m_status = m_content->addChild<Label>();
        m_status->setName("registry:status");
        m_status->setWrap(true);
        m_status->setLayoutHints({.fillWidth = true});
        auto* note = m_content->addChild<Label>(
                tr("Listing, reading, saving and rolling back require administrator authorization. "
                   "Text files are edited as-is; binary files use a hexadecimal view."));
        note->setName("registry:authorization-note");
        note->setWrap(true);
        note->setLayoutHints({.fillWidth = true});
        m_note = note;

        updateFileList();
        connectToRegistry();
    }

    ~RegistryView() override
    {
        m_alive.reset();
    }

    bool canSave() const
    {
        return m_hasFile && m_available && !busy() && m_dirty
               && bool(parseEditorText(m_editor->text(), m_hexadecimal));
    }

    bool canDiscard() const
    {
        return m_hasFile && !busy() && m_dirty;
    }

    bool canRollback() const
    {
        return m_hasFile && m_available && !busy() && !m_dirty
               && !m_lastTransactionId.empty() && m_lastTransactionPath == m_selectedPath;
    }

    void setMenuAvailable(bool available)
    {
        m_menuButton->setVisible(!available);
        requestLayout();
    }

    void retranslate()
    {
        m_header->retranslate();
        m_menuButton->setToolTip(tr("Menu"));
        m_refreshFiles->setText(tr("Refresh"));
        m_filter->setPlaceholder(tr("Filter paths under /etc"));
        m_noSelection->setText(tr("Select a file to inspect or edit its original contents."));
        m_discard->setText(tr("Discard edits"));
        m_rollback->setText(tr("Roll back last save"));
        m_save->setText(tr("Save changes"));
        updateFileList();
        updateControls();
    }

private:
    friend class RegistryWindow;

    bool busy() const { return m_loadingFiles || m_loadingFile || m_saving || m_rollingBack; }

    void setStatus(std::string text)
    {
        m_status->setText(std::move(text));
        m_owner.updateMenus();
    }

    void connectToRegistry()
    {
        Application* application = Application::instance();
        if (!application || application->platform() != Application::Platform::Wayland) {
            setStatus(tr("Open Registry in a Lingmo system session to connect to the service."));
            return;
        }

        m_bus = dbus::Connection::system(base::EventLoop::current());
        if (!m_bus) {
            setStatus(tr("The system D-Bus is unavailable."));
            updateFileList();
            return;
        }
        m_registry = dbus::Proxy(m_bus, kRegistryService, kRegistryPath, kRegistryInterface);
        m_registry.setInteractiveAuthorizationAllowed(true);
        m_registry.setTimeout(std::chrono::seconds(120));

        m_ownerWatch = m_bus->watchName(kRegistryService, [this, alive = std::weak_ptr<char>(m_alive)](
                                                               const std::string& owner) {
            if (alive.expired() || owner == m_serviceOwner)
                return;
            const bool replaced = !m_serviceOwner.empty() && !owner.empty();
            m_serviceOwner = owner;
            if (owner.empty()) {
                registryOwnerLost();
            } else {
                if (replaced) {
                    const bool interrupted = m_saving || m_rollingBack;
                    ++m_serviceGeneration;
                    ++m_listGeneration;
                    ++m_readGeneration;
                    ++m_saveGeneration;
                    ++m_rollbackGeneration;
                    m_listCall = {};
                    m_readCall = {};
                    m_saveCall = {};
                    m_rollbackCall = {};
                    m_loadingFiles = false;
                    m_loadingFile = false;
                    m_saving = false;
                    m_rollingBack = false;
                    if (interrupted)
                        m_interruptedOperation = true;
                    m_paths.clear();
                    m_listLoaded = false;
                }
                m_available = true;
                if (!m_loadingFiles && !m_listLoaded)
                    loadFiles();
                updateFileList();
                updateControls();
            }
        });
        refreshFiles();
    }

    void refreshFiles()
    {
        if (!m_registry.isValid() || busy())
            return;
        m_available = true;
        updateFileList();
        loadFiles();
    }

    void loadFiles()
    {
        if (!m_available || !m_registry.isValid() || busy())
            return;
        m_loadingFiles = true;
        setStatus(tr("Loading configuration files…"));
        updateControls();
        const uint64_t serviceGeneration = m_serviceGeneration;
        const uint64_t requestGeneration = ++m_listGeneration;
        m_listCall = m_registry.callAsync("ListFiles",
                                          [this, alive = std::weak_ptr<char>(m_alive), serviceGeneration,
                                           requestGeneration](const dbus::Reply& reply) {
            if (alive.expired() || serviceGeneration != m_serviceGeneration
                || requestGeneration != m_listGeneration)
                return;
            m_loadingFiles = false;
            std::vector<std::string> paths;
            if (!reply.read(paths)) {
                const std::string detail = reply.isError() ? reply.error().message
                                                           : tr("The Registry service returned an invalid file list.");
                if (m_serviceOwner.empty()) {
                    m_available = false;
                    updateFileList();
                }
                setStatus(tr("Could not load /etc files: ") + detail);
                updateControls();
                return;
            }
            std::sort(paths.begin(), paths.end());
            m_paths = std::move(paths);
            m_listLoaded = true;
            updateFileList();
            if (m_interruptedOperation) {
                m_interruptedOperation = false;
                setStatus(tr("The Registry service restarted; the previous operation result is unknown. "
                             "Reopen the file to verify its contents."));
            } else {
                setStatus(format(tr("Loaded {count} configuration files."),
                                 {{"count", std::to_string(m_paths.size())}}));
            }
            updateControls();
        });
    }

    void registryOwnerLost()
    {
        const bool interrupted = m_saving || m_rollingBack;
        ++m_serviceGeneration;
        ++m_listGeneration;
        ++m_readGeneration;
        ++m_saveGeneration;
        ++m_rollbackGeneration;
        m_listCall = {};
        m_readCall = {};
        m_saveCall = {};
        m_rollbackCall = {};
        m_loadingFiles = false;
        m_loadingFile = false;
        m_saving = false;
        m_rollingBack = false;
        if (interrupted)
            m_interruptedOperation = true;
        m_available = false;
        m_paths.clear();
        m_listLoaded = false;
        updateFileList();
        setStatus(interrupted
                          ? tr("The Registry service disconnected; the previous operation result is unknown. "
                               "Reopen the file to verify its contents.")
                          : tr("The Registry service is unavailable."));
        updateControls();
    }

    void updateFileList()
    {
        const std::string query = lowerAscii(m_filter->text());
        m_filteredFiles.clear();
        for (const std::string& path : m_paths) {
            if (query.empty() || lowerAscii(path).find(query) != std::string::npos)
                m_filteredFiles.push_back(path);
        }
        m_fileList->setRowCount(m_filteredFiles.size());
        m_fileList->setScrollPosition({});
        m_fileList->reload();
        m_fileCount->setText(m_listLoaded
                                     ? format(tr("{count} matching files"),
                                              {{"count", std::to_string(m_filteredFiles.size())}})
                                     : std::string());
        m_noFiles->setText(!m_available ? tr("Connect to the Registry service to browse /etc.")
                                       : m_listLoaded && m_filteredFiles.empty()
                                           ? tr("No files match this filter.")
                                           : std::string());
        m_noFiles->setVisible((m_listLoaded && m_filteredFiles.empty()) || !m_available);
        m_fileList->setVisible(m_available && !m_filteredFiles.empty());
        updateControls();
    }

    void selectFile(const std::string& path)
    {
        if (busy() || !m_available)
            return;
        if (m_dirty) {
            setStatus(tr("Save or discard your unsaved edits before selecting another file."));
            return;
        }
        m_selectedPath = path;
        m_hasFile = false;
        m_loadingFile = true;
        m_resolvedTarget.clear();
        m_path->setText("/etc/" + path);
        m_resolvedPath->setText({});
        m_format->setText({});
        m_editor->setText({});
        m_original.clear();
        m_originalText.clear();
        setStatus(tr("Reading /etc/") + path + "…");
        updateControls();

        const uint64_t serviceGeneration = m_serviceGeneration;
        const uint64_t requestGeneration = ++m_readGeneration;
        m_readCall = m_registry.callAsync("ReadFile",
                                          [this, alive = std::weak_ptr<char>(m_alive), serviceGeneration,
                                           requestGeneration, path](const dbus::Reply& reply) {
            if (alive.expired() || serviceGeneration != m_serviceGeneration
                || requestGeneration != m_readGeneration)
                return;
            m_loadingFile = false;
            std::vector<uint8_t> contents;
            std::string resolvedPath;
            if (!reply.read(contents, resolvedPath)) {
                const std::string detail = reply.isError() ? reply.error().message
                                                           : tr("The Registry service returned invalid file data.");
                m_selectedPath.clear();
                m_resolvedTarget.clear();
                m_path->setText({});
                m_resolvedPath->setText({});
                m_format->setText({});
                setStatus(tr("Could not read /etc/") + path + ": " + detail);
                updateControls();
                return;
            }
            m_original = std::move(contents);
            m_resolvedTarget = std::move(resolvedPath);
            const EditorText editorText = formatForEditor(m_original);
            m_originalText = editorText.text;
            m_hexadecimal = editorText.hexadecimal;
            m_suppressChanges = true;
            m_editor->setText(m_originalText);
            m_suppressChanges = false;
            m_hasFile = true;
            m_dirty = false;
            m_resolvedPath->setText(format(tr("Resolved target: {path}"), {{"path", m_resolvedTarget}}));
            m_format->setText(m_hexadecimal ? tr("Hexadecimal bytes — whitespace is ignored.")
                                             : tr("Text (UTF-8) — contents are not format-transformed."));
            setStatus(tr("Loaded /etc/") + path + ".");
            updateControls();
        }, path);
    }

    void editorChanged()
    {
        if (m_suppressChanges || !m_hasFile)
            return;
        m_dirty = m_editor->text() != m_originalText;
        const auto contents = parseEditorText(m_editor->text(), m_hexadecimal);
        m_validation->setText(m_hexadecimal && !contents
                                      ? tr("Enter complete hexadecimal byte pairs; spaces and line breaks are optional.")
                                      : std::string());
        updateControls();
    }

    void discardEdits()
    {
        if (!m_dirty || busy())
            return;
        m_suppressChanges = true;
        m_editor->setText(m_originalText);
        m_suppressChanges = false;
        m_dirty = false;
        m_validation->setText({});
        setStatus(tr("Unsaved edits discarded."));
        updateControls();
    }

    void save()
    {
        if (!canSave())
            return;
        const auto updated = parseEditorText(m_editor->text(), m_hexadecimal);
        if (!updated) {
            setStatus(tr("The hexadecimal content is incomplete or invalid."));
            return;
        }
        if (*updated == m_original) {
            m_originalText = m_editor->text();
            m_dirty = false;
            setStatus(tr("There are no content changes to save."));
            updateControls();
            return;
        }

        m_saving = true;
        const std::string path = m_selectedPath;
        const std::vector<uint8_t> expected = m_original;
        const uint64_t serviceGeneration = m_serviceGeneration;
        const uint64_t requestGeneration = ++m_saveGeneration;
        setStatus(tr("Requesting administrator authorization…"));
        updateControls();
        m_saveCall = m_registry.callAsync("WriteFile",
                                          [this, alive = std::weak_ptr<char>(m_alive), path, updated = *updated,
                                           serviceGeneration, requestGeneration](const dbus::Reply& reply) {
            if (alive.expired() || serviceGeneration != m_serviceGeneration
                || requestGeneration != m_saveGeneration)
                return;
            m_saving = false;
            const auto transaction = reply.value<std::string>();
            if (!transaction || transaction->empty()) {
                const std::string detail = reply.isError() ? reply.error().message
                                                           : tr("The Registry service returned no transaction ID.");
                setStatus(tr("Could not save /etc/") + path + ": " + detail);
                updateControls();
                return;
            }
            m_original = updated;
            m_originalText = m_editor->text();
            m_dirty = false;
            m_lastTransactionId = *transaction;
            m_lastTransactionPath = path;
            setStatus(format(tr("Saved /etc/{path}. Rollback ID: {id}"),
                             {{"path", path}, {"id", *transaction}}));
            updateControls();
        }, path, m_resolvedTarget, expected, *updated);
    }

    void rollback()
    {
        if (!canRollback())
            return;
        const std::string transaction = m_lastTransactionId;
        const std::string path = m_selectedPath;
        const uint64_t serviceGeneration = m_serviceGeneration;
        const uint64_t requestGeneration = ++m_rollbackGeneration;
        m_rollingBack = true;
        setStatus(tr("Requesting administrator authorization…"));
        updateControls();
        m_rollbackCall = m_registry.callAsync("Rollback",
                                              [this, alive = std::weak_ptr<char>(m_alive), transaction, path,
                                               serviceGeneration, requestGeneration](const dbus::Reply& reply) {
            if (alive.expired() || serviceGeneration != m_serviceGeneration
                || requestGeneration != m_rollbackGeneration)
                return;
            m_rollingBack = false;
            if (reply.isError()) {
                setStatus(tr("Could not roll back /etc/") + path + ": " + reply.error().message);
                updateControls();
                return;
            }
            m_lastTransactionId.clear();
            m_lastTransactionPath.clear();
            setStatus(tr("Rolled back /etc/") + path + "; reloading the file…");
            updateControls();
            selectFile(path);
        }, transaction);
    }

    void updateControls()
    {
        const bool hasFile = m_hasFile && !m_loadingFile;
        const bool operationBusy = busy();
        m_refreshFiles->setEnabled(m_registry.isValid() && !operationBusy);
        m_filter->setEnabled(m_available && !m_loadingFiles && !m_saving && !m_rollingBack);
        m_fileList->setEnabled(m_available && !operationBusy);
        m_path->setVisible(!m_selectedPath.empty());
        m_resolvedPath->setVisible(hasFile && !m_resolvedTarget.empty());
        m_format->setVisible(hasFile);
        m_editor->setVisible(hasFile);
        m_editor->setEnabled(hasFile && !m_saving && !m_rollingBack);
        m_editor->setReadOnly(!hasFile || m_saving || m_rollingBack);
        m_noSelection->setVisible(!hasFile);
        m_validation->setVisible(hasFile && !m_validation->text().empty());
        m_save->setEnabled(canSave());
        m_discard->setEnabled(canDiscard());
        m_rollback->setEnabled(canRollback());
        m_owner.updateMenus();
    }

protected:
    void layout() override
    {
        const RectF rect = localRect();
        const double contentWidth = std::max(0.0, rect.width - 48);
        setMaximumWidth(m_filter, std::max(120.0, contentWidth - 77));
        View* fullWidthChildren[] = {m_fileCount, m_fileList, m_noFiles, m_path, m_resolvedPath,
                                     m_format,    m_editor,   m_noSelection, m_validation, m_status,
                                     m_note};
        for (View* child : fullWidthChildren)
            setMaximumWidth(child, contentWidth);
        m_header->setGeometry({0, 0, rect.width, kHeaderHeight});
        m_menuButton->setGeometry({12, 6, 40, 32});
        m_body->setGeometry({0, kHeaderHeight, rect.width, std::max(0.0, rect.height - kHeaderHeight)});
        updateSurfaceMaterial();
    }

    void paint(Painter& painter) override
    {
        const RectF rect = localRect();
        const auto& theme = Theme::current();
        if (!m_glassAvailable)
            painter.fillRect({0, 0, rect.width, kHeaderHeight}, theme.secondBackground);
        else if (window() && !window()->isActive())
            painter.fillRect({0, 0, rect.width, kHeaderHeight}, theme.background.withAlpha(0.12));
        painter.fillRect({0, kHeaderHeight, rect.width, rect.height - kHeaderHeight}, theme.background);
        painter.fillRect({0, kHeaderHeight, rect.width, 1 / painter.scale()},
                         theme.text.withAlpha(theme.darkMode ? 0.12 : 0.08));
    }

private:
    void updateSurfaceMaterial()
    {
        Window* surface = window();
        if (!surface)
            return;
        m_glassAvailable = surface->backgroundGlassAvailable();
        const auto& theme = Theme::current();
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

    RegistryWindow& m_owner;
    RegistryHeader* m_header = nullptr;
    Button* m_menuButton = nullptr;
    ScrollView* m_body = nullptr;
    ColumnLayout* m_content = nullptr;
    TextArea* m_filter = nullptr;
    Button* m_refreshFiles = nullptr;
    Label* m_fileCount = nullptr;
    ListView* m_fileList = nullptr;
    Label* m_noFiles = nullptr;
    Label* m_path = nullptr;
    Label* m_resolvedPath = nullptr;
    Label* m_format = nullptr;
    TextArea* m_editor = nullptr;
    Label* m_noSelection = nullptr;
    Label* m_validation = nullptr;
    Button* m_discard = nullptr;
    Button* m_rollback = nullptr;
    Button* m_save = nullptr;
    Label* m_status = nullptr;
    Label* m_note = nullptr;
    dbus::Connection* m_bus = nullptr;
    dbus::Proxy m_registry;
    dbus::NameWatch m_ownerWatch;
    dbus::PendingCall m_listCall;
    dbus::PendingCall m_readCall;
    dbus::PendingCall m_saveCall;
    dbus::PendingCall m_rollbackCall;
    std::shared_ptr<char> m_alive;
    std::string m_serviceOwner;
    std::vector<std::string> m_paths;
    std::vector<std::string> m_filteredFiles;
    std::vector<uint8_t> m_original;
    std::string m_originalText;
    std::string m_selectedPath;
    std::string m_resolvedTarget;
    std::string m_lastTransactionId;
    std::string m_lastTransactionPath;
    uint64_t m_serviceGeneration = 0;
    uint64_t m_listGeneration = 0;
    uint64_t m_readGeneration = 0;
    uint64_t m_saveGeneration = 0;
    uint64_t m_rollbackGeneration = 0;
    bool m_available = false;
    bool m_interruptedOperation = false;
    bool m_listLoaded = false;
    bool m_loadingFiles = false;
    bool m_loadingFile = false;
    bool m_hasFile = false;
    bool m_hexadecimal = false;
    bool m_suppressChanges = false;
    bool m_dirty = false;
    bool m_saving = false;
    bool m_rollingBack = false;
    bool m_glassAvailable = false;
};

RegistryWindow::RegistryWindow()
{
    m_window.setTitle(tr("Registry"));
    m_window.setMinimumSize({640, 600});
    m_window.resize({960, 760});
    m_window.setRestoresSize("registry");
    auto view = std::make_unique<RegistryView>(*this);
    m_view = view.get();
    m_window.setContentView(std::move(view));
    m_about = std::make_unique<AboutDialog>(&m_window);
    m_about->setName(tr("Registry"));
    m_about->setDescription(tr("Browse and edit system configuration files."));
    m_about->setIconSource("lingmo-registry");
    if (auto* bus = Application::instance()->sessionBus())
        m_globalMenu = std::make_unique<GlobalMenu>(bus, menuEntries());
    if (m_globalMenu) {
        m_view->setMenuAvailable(m_globalMenu->isAvailable());
        m_menuAvailability = m_globalMenu->availabilityChanged.connect([this](bool available) {
            m_view->setMenuAvailable(available);
        });
    }
    m_language = Application::instance()->languageChanged.connect([this] {
        m_window.setTitle(tr("Registry"));
        m_about->setName(tr("Registry"));
        m_about->setDescription(tr("Browse and edit system configuration files."));
        m_view->retranslate();
        updateMenus();
    });

    m_window.addShortcut(ControlModifier, key::letter('s'), [this] { m_view->save(); });
    m_window.addShortcut(ControlModifier, key::letter('r'), [this] { m_view->refreshFiles(); });
    m_window.addShortcut(ControlModifier, key::letter('q'), [] { Application::instance()->quit(); });
    m_window.addShortcut(NoModifier, key::F1, [this] { showAbout(); });
}

RegistryWindow::~RegistryWindow() = default;

void RegistryWindow::show()
{
    m_window.show();
}

std::vector<GlobalMenu::Entry> RegistryWindow::menuEntries()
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
        item(tr("Refresh"), [this] { m_view->refreshFiles(); }, true, "Ctrl+R"),
        item(tr("Quit"), [] { Application::instance()->quit(); }, true, "Ctrl+Q"),
    };
    GlobalMenu::Entry edit;
    edit.label = tr("Edit");
    edit.children = {
        item(tr("Save changes"), [this] { m_view->save(); }, m_view->canSave(), "Ctrl+S"),
        item(tr("Discard edits"), [this] { m_view->discardEdits(); }, m_view->canDiscard()),
        item(tr("Roll back last save"), [this] { m_view->rollback(); }, m_view->canRollback()),
    };
    GlobalMenu::Entry help;
    help.label = tr("Help");
    help.children = {item(tr("About Registry"), [this] { showAbout(); }, true, "F1")};
    return {std::move(file), std::move(edit), std::move(help)};
}

void RegistryWindow::showMenu(View* anchor)
{
    m_localMenu = std::make_unique<Menu>();
    auto* file = m_localMenu->addSubmenu(tr("File"));
    file->addItem(tr("Refresh"), [this] { m_view->refreshFiles(); }, "Ctrl+R");
    file->addItem(tr("Quit"), [] { Application::instance()->quit(); }, "Ctrl+Q");
    auto* edit = m_localMenu->addSubmenu(tr("Edit"));
    const size_t saveIndex = edit->addItem(tr("Save changes"), [this] { m_view->save(); }, "Ctrl+S");
    edit->setItemEnabled(saveIndex, m_view->canSave());
    const size_t discardIndex = edit->addItem(tr("Discard edits"), [this] { m_view->discardEdits(); });
    edit->setItemEnabled(discardIndex, m_view->canDiscard());
    const size_t rollbackIndex = edit->addItem(tr("Roll back last save"), [this] { m_view->rollback(); });
    edit->setItemEnabled(rollbackIndex, m_view->canRollback());
    auto* help = m_localMenu->addSubmenu(tr("Help"));
    help->addItem(tr("About Registry"), [this] { showAbout(); }, "F1");
    m_localMenu->popupFor(anchor);
}

void RegistryWindow::showAbout()
{
    m_about->show();
}

void RegistryWindow::updateMenus()
{
    if (m_globalMenu)
        m_globalMenu->update(menuEntries());
}

} // namespace Registry
