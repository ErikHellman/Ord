// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "office_viewer.h"

#include "core/office.h"

#include <QDeadlineTimer>
#include <QGuiApplication>

#include <gtest/gtest.h>

using namespace ord;
using namespace Qt::StringLiterals;

TEST(OfficeViewers, ShowADocumentWithAPassword) {
    if (find_libreoffice().empty() || !std::filesystem::exists(ORD_PDFIUM)) {
        GTEST_SKIP() << "without LibreOffice or PDFium";
    }
    Pdf::set_library(ORD_PDFIUM);
    set_office_tools({.program = ORD_OFFICE,
                      .libreoffice = {},
                      .profile = std::filesystem::path(testing::TempDir()) / "ord-office-view"});
    OfficeViewer viewer(ORD_SAMPLES "/office/locked.docx", u"Word"_s);
    const auto wait = [&] {
        const QDeadlineTimer end(60'000);
        while (viewer.isBusy() && !end.hasExpired()) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        }
    };
    wait();
    EXPECT_TRUE(viewer.isLocked());
    viewer.unlock(u"sesame"_s);
    wait();
    EXPECT_TRUE(viewer.isReady());
    EXPECT_EQ(viewer.format(), "Word"_L1);
    EXPECT_EQ(viewer.pages(), 1);
}
