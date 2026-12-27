// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "testutil.h"

#include "preview/imageinfo.h"
#include "preview/pdfpreview.h"
#include "preview/previewcontroller.h"
#include "preview/previewwindow.h"

#include "base/url.h"
#include "ui/application.h"
#include "ui/keys.h"
#include "ui/view.h"
#include "ui/window.h"

#include <gtest/gtest.h>
#include <unicode/ucnv.h>

#include <memory>
#include <vector>

using fm::PreviewFile;
using fmtest::TemporaryDir;

extern Lingmo::ui::Application* s_app;

namespace {

std::string pdfStream(const std::string& contents)
{
    return "<< /Length " + std::to_string(contents.size()) + " >>\nstream\n" + contents + "\nendstream";
}

// A PDF of these objects, numbered from 1, the first the catalog.
std::string pdfOf(const std::vector<std::string>& objects)
{
    std::string out = "%PDF-1.7\n";
    std::vector<size_t> offsets;
    for (size_t i = 0; i < objects.size(); ++i) {
        offsets.push_back(out.size());
        out += std::to_string(i + 1) + " 0 obj\n" + objects[i] + "\nendobj\n";
    }
    const size_t xref = out.size();
    out += "xref\n0 " + std::to_string(objects.size() + 1) + "\n0000000000 65535 f \n";
    for (const size_t offset : offsets) {
        char line[21];
        std::snprintf(line, sizeof(line), "%010zu 00000 n \n", offset);
        out += line;
    }
    out += "trailer\n<< /Size " + std::to_string(objects.size() + 1) + " /Root 1 0 R >>\nstartxref\n"
            + std::to_string(xref) + "\n%%EOF\n";
    return out;
}

// Two pages: 300 x 200, then 200 x 400 turned a quarter.
std::string twoPagePdf()
{
    return pdfOf({
            "<< /Type /Catalog /Pages 2 0 R >>",
            "<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 200] /Contents 5 0 R >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 400] /Rotate 90 /Contents 5 0 R >>",
            pdfStream("1 0 0 rg 0 0 300 200 re f"),
    });
}

} // namespace

static PreviewFile describe(const TemporaryDir& directory, const std::string& name, const std::string& contents)
{
    const std::string path = directory.filePath(name);
    fmtest::writeFile(path, contents);
    return fm::describeFile(Lingmo::base::url::fromLocalFile(path));
}

static std::string encode(const std::string& utf8, const char* encoding)
{
    UErrorCode status = U_ZERO_ERROR;
    std::string out(utf8.size() * 4 + 16, '\0');
    const int32_t length = ucnv_convert(encoding, "UTF-8", out.data(), int32_t(out.size()), utf8.data(),
                                        int32_t(utf8.size()), &status);
    out.resize(U_SUCCESS(status) ? size_t(length) : 0);
    return out;
}

TEST(PreviewTest, TextIsDecoded)
{
    TemporaryDir directory;
    const std::string sample = "\u7B2C\u4E00\u884C first\n\tsecond\n";
    std::string crlf;
    for (char c : sample)
        crlf += c == '\n' ? std::string("\r\n") : std::string(1, c);
    const struct
    {
        const char* name;
        std::string contents;
        std::string text;
    } cases[] = {
        {"notes.txt", sample, sample},
        {"notes.txt", crlf, sample},
        {"notes.txt", "\xff\xfe" + encode(sample, "UTF-16LE"), sample},
        {"main.cpp", "int main() {}\n", "int main() {}\n"},
        {"README", "Plain words.\n", "Plain words.\n"},
        {"notes.txt", encode("\u8FD9\u662F\u4E00\u4E2A\u7528 GBK \u7F16\u7801\u4FDD\u5B58\u7684\u4E2D\u6587\u6587\u672C\u6587\u4EF6\u3002\n", "GB18030"),
         "\u8FD9\u662F\u4E00\u4E2A\u7528 GBK \u7F16\u7801\u4FDD\u5B58\u7684\u4E2D\u6587\u6587\u672C\u6587\u4EF6\u3002\n"},
        {"notes.txt", encode("\u9019\u662F\u4E00\u500B\u7528\u7E41\u9AD4\u4E2D\u6587\u5BEB\u7684\u6587\u4EF6\uFF0C\u4F7F\u7528 Big5 \u7DE8\u78BC\u4FDD\u5B58\u3002\n", "Big5"),
         "\u9019\u662F\u4E00\u500B\u7528\u7E41\u9AD4\u4E2D\u6587\u5BEB\u7684\u6587\u4EF6\uFF0C\u4F7F\u7528 Big5 \u7DE8\u78BC\u4FDD\u5B58\u3002\n"},
        {"notes.txt", encode("\u3053\u308C\u306F Shift_JIS \u3067\u4FDD\u5B58\u3055\u308C\u305F\u65E5\u672C\u8A9E\u306E\u30C6\u30AD\u30B9\u30C8\u3067\u3059\u3002\n", "Shift_JIS"),
         "\u3053\u308C\u306F Shift_JIS \u3067\u4FDD\u5B58\u3055\u308C\u305F\u65E5\u672C\u8A9E\u306E\u30C6\u30AD\u30B9\u30C8\u3067\u3059\u3002\n"},
        {"notes.txt", encode("\uC774 \uD30C\uC77C\uC740 EUC-KR \uC778\uCF54\uB529\uC73C\uB85C \uC800\uC7A5\uB41C \uD55C\uAD6D\uC5B4 \uD14D\uC2A4\uD2B8\uC785\uB2C8\uB2E4.\n", "EUC-KR"),
         "\uC774 \uD30C\uC77C\uC740 EUC-KR \uC778\uCF54\uB529\uC73C\uB85C \uC800\uC7A5\uB41C \uD55C\uAD6D\uC5B4 \uD14D\uC2A4\uD2B8\uC785\uB2C8\uB2E4.\n"},
        {"notes.txt", encode("Привет, это текст в кодировке Windows-1251.\n", "windows-1251"),
         "Привет, это текст в кодировке Windows-1251.\n"},
        {"notes.txt", encode("Café, naïve façade, résumé.\n", "windows-1252"), "Café, naïve façade, résumé.\n"},
    };
    for (const auto& entry : cases) {
        const PreviewFile file = describe(directory, entry.name, entry.contents);
        EXPECT_EQ(file.kind, PreviewFile::Kind::Text) << entry.text;
        EXPECT_EQ(file.text, entry.text);
        EXPECT_FALSE(file.truncated);
    }
}

TEST(PreviewTest, BinaryContentIsNotText)
{
    TemporaryDir directory;
    const PreviewFile file = describe(directory, "data.txt", std::string("abc\0def\n", 8));
    EXPECT_EQ(file.kind, PreviewFile::Kind::Generic);
    EXPECT_TRUE(file.text.empty());
}

TEST(PreviewTest, LongTextEndsOnAWholeLine)
{
    TemporaryDir directory;
    const std::string line = std::string(99, 'x') + '\n';
    std::string contents;
    for (int i = 0; i < 4000; ++i)
        contents += line;
    const PreviewFile file = describe(directory, "long.txt", contents);
    EXPECT_EQ(file.kind, PreviewFile::Kind::Text);
    EXPECT_TRUE(file.truncated);
    EXPECT_LE(file.text.size(), 256u * 1024);
    EXPECT_GT(file.text.size(), 250u * 1024);
    EXPECT_TRUE(file.text.ends_with(line));
}

TEST(PreviewTest, FoldersCountTheirItems)
{
    TemporaryDir directory;
    fmtest::writeFile(directory.filePath("a"));
    fmtest::writeFile(directory.filePath(".hidden"));
    const PreviewFile file = fm::describeFile(Lingmo::base::url::fromLocalFile(directory.path()));
    EXPECT_TRUE(file.folder);
    EXPECT_EQ(file.itemCount, 2u);
    EXPECT_EQ(file.icon, "folder");
}

TEST(PreviewTest, MissingAndRemoteFilesSayWhy)
{
    TemporaryDir directory;
    EXPECT_FALSE(fm::describeFile(Lingmo::base::url::fromLocalFile(directory.filePath("gone"))).message.empty());
    EXPECT_FALSE(fm::describeFile("sftp://host/file").message.empty());
}

TEST(PreviewTest, ImageHeadersGiveSizeAndMotion)
{
    TemporaryDir directory;
    // A 3x2 PNG header; only the IHDR is read.
    const std::string png = std::string("\x89PNG\r\n\x1a\n", 8) + std::string("\0\0\0\x0dIHDR", 8)
            + std::string("\0\0\0\x03\0\0\0\x02\x08\x06\0\0\0", 13) + std::string(4, '\0')
            + std::string("\0\0\0\0IEND", 8);
    fmtest::writeFile(directory.filePath("a.png"), png);
    fm::ImageInfo info = fm::readImageInfo(directory.filePath("a.png"), "image/png");
    EXPECT_TRUE(info.readable);
    EXPECT_EQ(info.width, 3);
    EXPECT_EQ(info.height, 2);
    EXPECT_FALSE(info.animated);

    fmtest::writeFile(directory.filePath("a.svg"), "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 40 30\"/>");
    info = fm::readImageInfo(directory.filePath("a.svg"), "image/svg+xml");
    EXPECT_TRUE(info.vector);
    EXPECT_EQ(info.width, 40);
    EXPECT_EQ(info.height, 30);

    // Two image descriptors make a GIF move.
    std::string gif = std::string("GIF89a", 6) + std::string("\x05\0\x04\0\0\0\0", 7);
    for (int frame = 0; frame < 2; ++frame)
        gif += std::string("\x2c\0\0\0\0\x05\0\x04\0\0", 10) + std::string("\x02\x02\x44\x01\0", 5);
    gif += ";";
    fmtest::writeFile(directory.filePath("a.gif"), gif);
    info = fm::readImageInfo(directory.filePath("a.gif"), "image/gif");
    EXPECT_EQ(info.width, 5);
    EXPECT_EQ(info.height, 4);
    EXPECT_TRUE(info.animated);
}

TEST(PreviewTest, PdfPagesAreDescribed)
{
    TemporaryDir directory;
    const PreviewFile file = describe(directory, "report.pdf", twoPagePdf());
    EXPECT_EQ(file.kind, PreviewFile::Kind::Pdf);
    EXPECT_EQ(file.pageCount, 2);
    ASSERT_EQ(file.pageSizes.size(), 2u);
    EXPECT_DOUBLE_EQ(file.pageSizes[0].width, 300);
    EXPECT_DOUBLE_EQ(file.pageSizes[0].height, 200);
    // The rotation is applied to the size the page is shown at.
    EXPECT_DOUBLE_EQ(file.pageSizes[1].width, 400);
    EXPECT_DOUBLE_EQ(file.pageSizes[1].height, 200);
    EXPECT_TRUE(file.message.empty());
}

TEST(PreviewTest, BrokenPdfSaysWhy)
{
    TemporaryDir directory;
    const PreviewFile file = describe(directory, "broken.pdf", "%PDF-1.7\nnot really a pdf\n");
    EXPECT_EQ(file.kind, PreviewFile::Kind::Generic);
    EXPECT_FALSE(file.message.empty());
}

TEST(PreviewTest, PdfPreviewRendersPagesOnAWorker)
{
    Lingmo::base::EventLoop& loop = s_app->loop();
    TemporaryDir directory;
    const std::string path = directory.filePath("report.pdf");
    fmtest::writeFile(path, twoPagePdf());
    const PreviewFile file = fm::describeFile(Lingmo::base::url::fromLocalFile(path));
    ASSERT_EQ(file.kind, PreviewFile::Kind::Pdf);

    auto window = std::make_unique<Lingmo::ui::Window>();
    window->resize({400, 320});
    auto root = std::make_unique<Lingmo::ui::View>();
    auto* viewer = root->addChild<fm::PdfPreview>();
    window->setContentView(std::move(root));
    window->show();
    viewer->setGeometry({0, 0, 400, 320});

    int notifications = 0;
    viewer->onStatusChanged = [&] { ++notifications; };
    viewer->setFile(file, 1);
    window->grab();
    ASSERT_TRUE(fmtest::runUntil(loop, [&] { return notifications >= 2 && !viewer->isLoading(); }, 5000));
    EXPECT_FALSE(viewer->hasFailed());
    EXPECT_EQ(viewer->pageCount(), 2);
    EXPECT_EQ(viewer->page(), 0);

    int pageChanges = 0;
    viewer->onPageChanged = [&] { ++pageChanges; };
    viewer->nextPage();
    EXPECT_EQ(viewer->page(), 1);
    EXPECT_EQ(pageChanges, 1);
    window->grab();
    ASSERT_TRUE(fmtest::runUntil(loop, [&] { return !viewer->isLoading() && !viewer->hasFailed(); }, 5000));
}

TEST(PreviewTest, PdfOpensInTheQuickLookWindow)
{
    Lingmo::base::EventLoop& loop = s_app->loop();
    TemporaryDir directory;
    const std::string path = directory.filePath("report.pdf");
    fmtest::writeFile(path, twoPagePdf());
    const std::string url = Lingmo::base::url::fromLocalFile(path);

    fm::PreviewController controller;
    fm::PreviewWindow preview(controller);
    controller.present({{url, "report.pdf", "", ""}}, 0, true, 1);
    ASSERT_TRUE(fmtest::runUntil(loop, [&] { return preview.isShown() && !controller.isLoading(); }, 5000));
    EXPECT_EQ(controller.file().kind, PreviewFile::Kind::Pdf);
    EXPECT_EQ(controller.file().pageCount, 2);

    Lingmo::ui::Window* shown = nullptr;
    for (Lingmo::ui::Window* window : s_app->windows()) {
        if (window->title() == "report.pdf")
            shown = window;
    }
    ASSERT_NE(shown, nullptr);
    // The first page's 300 x 200, its margins and the header, at least the minimum width.
    EXPECT_DOUBLE_EQ(shown->size().width, 400);
    EXPECT_DOUBLE_EQ(shown->size().height, 200 + 2 * fm::PdfPreview::kMargin + 40);

    preview.sendKey(Lingmo::ui::key::Escape, Lingmo::ui::NoModifier);
    EXPECT_FALSE(preview.isShown());
}
