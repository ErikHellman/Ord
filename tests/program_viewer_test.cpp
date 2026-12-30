// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "program_viewer.h"

#include <QClipboard>
#include <QDeadlineTimer>
#include <QGuiApplication>

#include <gtest/gtest.h>

using namespace ord;
using namespace Qt::StringLiterals;

namespace {

QStringList names(const SymbolModel& model) {
    QStringList all;
    for (int row = 0; row < model.count(); ++row) {
        all += model.data(model.index(row), SymbolModel::NameRole).toString();
    }
    return all;
}

class ProgramViewers : public testing::Test {
protected:
    void SetUp() override {
        QObject::connect(&model, &SymbolModel::modelReset, &model, [this] { ++resets; });
        settle();
    }
    void settle() {
        const QDeadlineTimer end(5000);
        const int before = resets;
        while (resets == before && !end.hasExpired()) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        }
        ASSERT_NE(resets, before);
    }
    int resets = 0;
    ProgramViewer viewer{std::filesystem::path(ORD_SAMPLES) / "programs" / "sample-stripped.so"};
    SymbolModel& model = *viewer.model();
};

} // namespace

TEST_F(ProgramViewers, SortsAndFilters) {
    EXPECT_EQ(names(model), (QStringList{u"from_outside"_s, u"plain_function"_s,
                                         u"shapes::area(int, int)"_s, u"shown_number"_s}));
    model.sortBy(SymbolModel::Name);
    settle();
    EXPECT_EQ(names(model).first(), "shown_number"_L1);
    model.sortBy(SymbolModel::Address);
    settle();
    EXPECT_EQ(names(model).last(), "from_outside"_L1); // it has none
    model.sortBy(SymbolModel::Address);
    settle();
    EXPECT_EQ(names(model).last(), "from_outside"_L1);
    EXPECT_EQ(names(model).first(), "shown_number"_L1);
    model.setFilter(u"SH"_s);
    settle();
    EXPECT_EQ(model.count(), 2);
    model.setFilter(u"_ZN6shapes"_s); // the name in the file
    settle();
    EXPECT_EQ(model.count(), 1);
    model.setFilter({});
    model.setScope(2);
    settle();
    EXPECT_EQ(names(model), QStringList{u"from_outside"_s});
    model.setScope(3);
    settle();
    EXPECT_EQ(model.count(), 0);
    EXPECT_FALSE(viewer.missing().isEmpty());
    EXPECT_EQ(viewer.type(), u"Library · ELF"_s);
}

TEST_F(ProgramViewers, CopiesSelectedNames) {
    model.select(1, false, false);
    model.select(3, false, true);
    EXPECT_EQ(model.selectedNames(), "plain_function\nshown_number"_L1);
    model.select(2, true, false);
    EXPECT_EQ(model.selectedNames(), "shapes::area(int, int)\nshown_number"_L1);
    viewer.run(CommandId::SelectAll);
    viewer.run(CommandId::Copy);
    EXPECT_EQ(QGuiApplication::clipboard()->text().count(u'\n'), 3);
}

TEST_F(ProgramViewers, ShowsTheBytesOfASymbol) {
    std::vector<quint64> counts;
    QObject::connect(&viewer, &Viewer::bytesWanted, &viewer,
                     [&counts](quint64, quint64 count) { counts.push_back(count); });
    viewer.showBytes(0); // in another library
    EXPECT_TRUE(counts.empty());
    viewer.showBytes(3);
    EXPECT_EQ(counts, std::vector<quint64>{4});
}
