// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "document.h"
#include "storage.h"

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QEventLoop>

#include <fstream>
#include <thread>

namespace ord {
namespace {

namespace fs = std::filesystem;

class Documents : public testing::Test {
protected:
    void SetUp() override {
        const auto* info = testing::UnitTest::GetInstance()->current_test_info();
        folder = fs::path(testing::TempDir()) / (std::string("ord_document_") + info->name());
        fs::remove_all(folder);
        fs::create_directories(folder);
        path = folder / "file.txt";
        storage = std::make_unique<Storage>(folder / "recovery");
    }
    void TearDown() override {
        storage.reset();
        fs::remove_all(folder);
    }

    template <typename Condition>
    static bool wait(Condition condition) {
        const QDeadlineTimer limit(5000);
        while (!condition() && !limit.hasExpired()) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        }
        return condition();
    }
    static void type(Document& document, std::size_t offset, std::string_view what) {
        const Edit edit{.offset = offset, .removed = 0, .inserted = what};
        document.edit({&edit, 1}, {});
    }
    void put(std::string_view content) const { std::ofstream(path, std::ios::binary) << content; }
    std::string content() const {
        std::ifstream in(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), {}};
    }
    // Opens the file and waits for it.
    void load(Document& document) const {
        document.open(path);
        ASSERT_TRUE(wait([&] { return document.loaded(); }));
    }
    static std::optional<SaveError> save(Document& document,
                                         Document::IfChanged mode = Document::IfChanged::Ask) {
        std::optional<SaveError> error;
        bool done = false;
        const auto context = std::make_unique<QObject>();
        QObject::connect(&document, &Document::saved, context.get(), [&] { done = true; });
        QObject::connect(&document, &Document::saveFailed, context.get(),
                         [&](const SaveError& failure) {
                             error = failure;
                             done = true;
                         });
        document.save(mode);
        EXPECT_TRUE(wait([&] { return done; }));
        return error;
    }

    fs::path folder;
    fs::path path;
    std::unique_ptr<Storage> storage;
};

TEST_F(Documents, FormatsInOneStepAndKeepsTheCaretAtItsLetter) {
    Document document(storage.get());
    document.create(Text("{\"a\":1,\"b\":[1,2]}"));
    QObject context;
    Selections after;
    QObject::connect(&document, &Document::selectionsRestored, &context,
                     [&](const Selections& selections) { after = selections; });
    const Selections before{{.anchor = 7, .caret = 7}}; // after the comma, before "b"
    document.formatText(before, before.front(), {});
    ASSERT_TRUE(wait([&] { return !after.empty(); }));
    EXPECT_EQ(document.text().str(), "{\n  \"a\": 1,\n  \"b\": [1, 2]\n}\n");
    EXPECT_EQ(document.language().id, "json");
    EXPECT_EQ(document.text().substr(after.front().caret, 1), "b");
    document.undo();
    EXPECT_EQ(document.text().str(), "{\"a\":1,\"b\":[1,2]}");
}

TEST_F(Documents, FormatsASelection) {
    Document document(storage.get());
    document.create(Text("{\n    \"a\":   {\"b\":1}\n}"));
    const Selection selection{.anchor = 13, .caret = 20};
    document.formatText({selection}, selection, {});
    ASSERT_TRUE(wait([&] { return document.modified() && document.text().line_count() > 3; }));
    EXPECT_EQ(document.text().str(), "{\n    \"a\":   {\n        \"b\": 1\n    }\n}");
}

TEST_F(Documents, SaysWhyItDoesNotFormat) {
    Document document(storage.get());
    document.create(Text("{\n  \"a\" 1\n}"));
    document.formatText({}, {}, {});
    ASSERT_TRUE(wait([&] { return !document.problem().isEmpty(); }));
    EXPECT_EQ(document.problemLine(), 2);
    EXPECT_EQ(document.problemColumn(), 7);
    type(document, 0, " ");
    EXPECT_TRUE(document.problem().isEmpty());
}

TEST_F(Documents, SavesOnlyWhenAsked) {
    put("one\r\n");
    Document document(storage.get());
    load(document);
    EXPECT_EQ(document.name(), QStringLiteral("file.txt"));
    EXPECT_FALSE(document.modified());
    type(document, 3, "!");
    EXPECT_TRUE(document.modified());
    document.keepRecovery();
    EXPECT_TRUE(wait([&] { return storage->recovery().ids().size() == 1; }));
    EXPECT_EQ(content(), "one\r\n");

    EXPECT_FALSE(save(document));
    EXPECT_FALSE(document.modified());
    EXPECT_EQ(content(), "one!\r\n");
    EXPECT_TRUE(wait([&] { return storage->recovery().ids().empty(); }));

    document.undo();
    EXPECT_TRUE(document.modified());
    document.redo();
    EXPECT_FALSE(document.modified()); // the saved text again
}

TEST_F(Documents, MakesAFileThatDoesNotExist) {
    Document document(storage.get());
    load(document);
    EXPECT_TRUE(document.error().isEmpty());
    EXPECT_FALSE(fs::exists(path));
    type(document, 0, "new");
    EXPECT_FALSE(save(document));
    EXPECT_EQ(content(), "new");
}

TEST_F(Documents, KeepsWhatIsTypedDuringASaveAsUnsaved) {
    put("");
    Document document(storage.get());
    load(document);
    type(document, 0, "a");
    document.save();
    EXPECT_TRUE(document.saving());
    type(document, 1, "b");
    ASSERT_TRUE(wait([&] { return !document.saving(); }));
    EXPECT_EQ(content(), "a");
    EXPECT_TRUE(document.modified());
    document.undo();
    EXPECT_FALSE(document.modified());
}

TEST_F(Documents, AsksBeforeItOverwritesAChange) {
    put("old");
    Document document(storage.get());
    load(document);
    type(document, 0, "my ");
    put("from elsewhere");
    document.checkDisk(); // does nothing with unsaved changes
    const auto error = save(document);
    ASSERT_TRUE(error);
    EXPECT_EQ(error->kind, SaveError::Kind::ChangedOnDisk);
    EXPECT_EQ(content(), "from elsewhere");
    EXPECT_FALSE(save(document, Document::IfChanged::Overwrite));
    EXPECT_EQ(content(), "my old");
}

TEST_F(Documents, ShowsAChangeByAnotherProgram) {
    put("one two three");
    Document document(storage.get());
    load(document);
    Change seen;
    QObject::connect(&document, &Document::edited,
                     [&](const Text&, const Change& change) { seen = change; });
    put("one 2 three");
    document.checkDisk();
    ASSERT_TRUE(wait([&] { return document.text().size() == 11; }));
    EXPECT_EQ(document.text().str(), "one 2 three");
    EXPECT_EQ(seen, (Change{.offset = 4, .removed = 3, .inserted = 1}));
    EXPECT_FALSE(document.modified());
}

TEST_F(Documents, RevertsToTheFile) {
    put("saved");
    Document document(storage.get());
    load(document);
    type(document, 0, "un");
    document.revert();
    ASSERT_TRUE(wait([&] { return !document.modified(); }));
    EXPECT_EQ(document.text().str(), "saved");
    document.undo();
    EXPECT_EQ(document.text().str(), "unsaved");
    EXPECT_TRUE(document.modified());
}

TEST_F(Documents, ComesBackFromARecoveryCopy) {
    put("old");
    {
        Document document(storage.get());
        load(document);
        type(document, 3, " and new");
        document.keepRecovery();
        // The program ends here without a goodbye.
    }
    ASSERT_TRUE(wait([&] { return storage->recovery().ids().size() == 1; }));
    const std::string id = storage->recovery().ids().front();
    const auto copy = storage->recovery().read(id);
    ASSERT_TRUE(copy);
    Document document(storage.get());
    document.recover(id, *copy);
    EXPECT_EQ(document.text().str(), "old and new");
    EXPECT_EQ(document.file(), path);
    EXPECT_TRUE(document.modified());
    EXPECT_FALSE(save(document));
    EXPECT_EQ(content(), "old and new");
    EXPECT_FALSE(document.modified());
    EXPECT_TRUE(wait([&] { return storage->recovery().ids().empty(); }));
}

TEST_F(Documents, ChangesTheFormat) {
    put("a\nb\r\nc");
    Document document(storage.get());
    load(document);
    TextFormat format = document.format();
    format.line_ending = LineEnding::CrLf;
    format.encoding = Encoding::Utf16Le;
    format.bom = true;
    document.setFormat(format);
    EXPECT_TRUE(document.modified());
    EXPECT_FALSE(save(document));
    EXPECT_EQ(content().size(), 2U + (2 * 7));
}

TEST_F(Documents, KnowsThatAnEmptyUntitledTextIsNoLoss) {
    Document document(storage.get());
    document.create();
    EXPECT_FALSE(document.modified());
    type(document, 0, "a");
    EXPECT_TRUE(document.modified());
    const Edit erase{.offset = 0, .removed = 1};
    document.edit({&erase, 1}, {});
    EXPECT_FALSE(document.modified());
}

TEST_F(Documents, LoadsAFileThatArrivesLate) {
    std::promise<LoadedFile> promise;
    Document document(storage.get());
    document.open(path, promise.get_future());
    EXPECT_FALSE(document.loaded());
    promise.set_value(FileContent{.text = Text("late"), .format = {}, .stamp = {}});
    EXPECT_TRUE(wait([&] { return document.loaded(); }));
    EXPECT_EQ(document.text().str(), "late");
}

TEST_F(Documents, ShowsWhyAFileCannotBeRead) {
    Document document(storage.get());
    document.open(folder);
    EXPECT_TRUE(wait([&] { return !document.error().isEmpty(); }));
    EXPECT_FALSE(document.loaded());
}

TEST_F(Documents, FollowsOtherPrograms) {
    put("one");
    Document document(storage.get());
    load(document);
    put("two and"); // writes into the file
    EXPECT_TRUE(wait([&] { return document.text().str() == "two and"; }));
    std::ofstream(folder / "new") << "three"; // replaces it, as git does
    fs::rename(folder / "new", path);
    EXPECT_TRUE(wait([&] { return document.text().str() == "three"; }));
    put("four");
    EXPECT_TRUE(wait([&] { return document.text().str() == "four"; }));
    EXPECT_FALSE(document.modified());

    type(document, 0, "my ");
    put("five");
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    QCoreApplication::processEvents();
    document.checkDisk();
    QCoreApplication::processEvents();
    EXPECT_EQ(document.text().str(), "my four"); // is not lost
}

TEST_F(Documents, OpensWhereItWas) {
    std::string lines;
    for (int i = 1; i <= 50; ++i) {
        lines += "line\n";
    }
    put(lines);
    {
        Document document(storage.get());
        load(document);
        document.view = {.selections = {{.anchor = 151, .caret = 153}}, .top = 100};
        document.rememberPlace();
    }
    Document again(storage.get());
    load(again);
    EXPECT_EQ(again.view.selections, (Selections{{.anchor = 151, .caret = 153}}));
    EXPECT_EQ(again.view.top, 100U);

    Document at_line(storage.get());
    at_line.showPlace(20, 3);
    load(at_line);
    EXPECT_EQ(at_line.view.selections, (Selections{{.anchor = 97, .caret = 97}}));

    put("short");
    Document shorter(storage.get());
    load(shorter);
    EXPECT_EQ(shorter.view.selections, (Selections{{.anchor = 5, .caret = 5}}));
}

} // namespace
} // namespace ord
