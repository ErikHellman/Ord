// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "file_chooser.h"
#include "settings.h"
#include "storage.h"
#include "workspace.h"

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QKeyEvent>

#include <fstream>

namespace ord {
namespace {

namespace fs = std::filesystem;

// Gives the answers that a test has prepared.
class PreparedChooser : public FileChooser {
public:
    void open(QWindow*, const QString&, Then then) override { then(answer, paths); }
    void openFolder(QWindow*, const QString&, Then then) override { then(answer, paths); }
    void save(QWindow*, const QString&, const QString& name, Then then) override {
        offered = name;
        then(answer, paths);
    }
    Answer answer = Answer::Cancelled;
    QStringList paths;
    QString offered;
};

class Tabs : public testing::Test {
protected:
    void SetUp() override {
        const auto* info = testing::UnitTest::GetInstance()->current_test_info();
        folder = fs::path(testing::TempDir()) / (std::string("ord_tabs_") + info->name());
        fs::remove_all(folder);
        fs::create_directories(folder / "sub");
        storage = std::make_unique<Storage>(folder / "recovery");
        settings =
            std::make_unique<Settings>(QString::fromStdString((folder / "ord.conf").string()));
        workspace = std::make_unique<Workspace>(
            Services{.storage = *storage, .settings = *settings, .chooser = chooser, .git = git});
        QObject::connect(workspace.get(), &Workspace::closeWindow, [this] { closed = true; });
    }
    void TearDown() override {
        workspace.reset();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        storage.reset();
        settings.reset();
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
    static void type(Document* document, std::string_view what) {
        const Edit edit{.offset = 0, .removed = 0, .inserted = what};
        document->edit({&edit, 1}, {});
    }
    fs::path put(const fs::path& name, std::string_view content) const {
        std::ofstream(folder / name) << content;
        return folder / name;
    }
    std::string content(const fs::path& name) const {
        std::ifstream in(folder / name);
        return {std::istreambuf_iterator<char>(in), {}};
    }
    Document* open(const fs::path& file) const {
        Document* document = workspace->openFile(file);
        EXPECT_TRUE(wait([&] { return document->loaded(); }));
        return document;
    }
    QString names() const {
        QStringList all;
        for (int i = 0; i < workspace->count(); ++i) {
            all.append(workspace->documentAt(i)->name());
        }
        return all.join(u' ');
    }
    bool asks() const { return !workspace->question().isEmpty(); }

    fs::path folder;
    PreparedChooser chooser;
    Git git;
    std::unique_ptr<Storage> storage;
    std::unique_ptr<Settings> settings;
    std::unique_ptr<Workspace> workspace;
    bool closed = false;
};

constexpr int save = 0;
constexpr int discard = 1;
constexpr int cancel = 2;

TEST_F(Tabs, ComeBackAtTheNextLaunch) {
    open(put("a", "1"));
    Document* b = open(put("b.txt", "{}"));
    b->setLanguage(*language_by_id("json"));
    Document* c = open(put("c", "3"));
    type(c, "new ");
    Document* untitled = workspace->newTab();
    type(untitled, "no file yet");
    workspace->newTab(); // unused, so it does not come back
    workspace->select(1);
    workspace->showAside(2);
    workspace->setSplitPart(0.3);
    int kept = 0;
    for (Document* document : {c, untitled}) {
        document->keepForNextLaunch([&](bool good) { kept += good ? 1 : 0; });
    }
    ASSERT_TRUE(wait([&] { return kept == 2; }));
    const Session::Window window = workspace->sessionWindow();
    EXPECT_EQ(window.tabs.size(), 4U);
    EXPECT_EQ(Session::decode(Session{.windows = {window}}.encode())->windows[0], window);
    EXPECT_TRUE(workspace->requestClose()); // without a question
    EXPECT_FALSE(asks());

    // The next launch
    workspace.reset();
    storage.reset();
    storage = std::make_unique<Storage>(folder / "recovery");
    workspace = std::make_unique<Workspace>(
        Services{.storage = *storage, .settings = *settings, .chooser = chooser, .git = git});
    workspace->restore(window, nullptr);
    EXPECT_EQ(names(), u"a b.txt c Untitled");
    EXPECT_EQ(workspace->current(), window.current);
    EXPECT_TRUE(workspace->isSplit());
    EXPECT_NEAR(workspace->splitPart(), 0.3, 0.001);
    EXPECT_FALSE(workspace->documentAt(0)->loaded()); // nobody looks at it
    for (const std::string& id : storage->recovery().abandoned()) {
        const auto copy = storage->recovery().read(id);
        EXPECT_TRUE(workspace->recoverTab(id, *storage->recovery().adopt(id), *copy));
    }
    workspace->endRestore();
    EXPECT_EQ(workspace->count(), 4);
    EXPECT_EQ(workspace->documentAt(1)->language().id, "json");
    EXPECT_EQ(workspace->documentAt(2)->text().substr(0, 9), "new 3");
    EXPECT_TRUE(workspace->documentAt(2)->modified());
    EXPECT_EQ(workspace->documentAt(3)->text().substr(0, 99), "no file yet");
    workspace->run(CommandId::SplitEditor); // ends it
    workspace->select(0);
    EXPECT_TRUE(wait([&] { return workspace->document()->loaded(); }));
    EXPECT_EQ(workspace->document()->text().substr(0, 9), "1");
}

TEST_F(Tabs, TheFileOfTheCommandIsInFrontOfTheOldTabs) {
    const Session::Window window{.tabs = {{.file = put("a", "1")}, {.file = put("b", "2")}},
                                 .current = 1};
    auto front = std::make_unique<Document>(storage.get());
    front->open(put("c", "3"));
    workspace->restore(window, std::move(front));
    EXPECT_EQ(names(), u"a b c");
    EXPECT_EQ(workspace->current(), 2);
}

TEST_F(Tabs, AnUntitledTabWithoutItsTextGoesAway) {
    workspace->restore({.tabs = {{.file = put("a", "1")}, {.copy = "gone"}}, .current = 1},
                       nullptr);
    EXPECT_EQ(workspace->count(), 2);
    workspace->endRestore();
    EXPECT_EQ(names(), u"a");
}

TEST_F(Tabs, ALargeFileThatIsNoTextOpensInHexAtOnce) {
    const fs::path file = put("disk.img", "one\ntwo\n");
    fs::resize_file(file, 60'000'000);
    Document* document = workspace->openFile(file);
    EXPECT_FALSE(asks());
    EXPECT_TRUE(document->showsHex());
}

TEST_F(Tabs, LinksOfAPreview) {
    const fs::path file = put("a.md", "text\n");
    const fs::path other = put("other file.txt", "one\n");
    put("data.bin", std::string("a\0b", 3));
    open(file);
    const int tabs = workspace->rowCount();
    workspace->followLink(QStringLiteral("javascript:alert(1)"));
    workspace->followLink(QStringLiteral("data:text/html,x"));
    EXPECT_FALSE(asks());
    for (const char* target : {"mailto:a@a.example", "data.bin", ".", "none.txt"}) {
        workspace->followLink(QString::fromUtf8(target));
        ASSERT_TRUE(asks()) << target;
        workspace->answer(1);
    }
    EXPECT_EQ(workspace->rowCount(), tabs);
    workspace->followLink(QStringLiteral("other%20file.txt#part"));
    ASSERT_TRUE(wait([&] { return workspace->document()->file() == other; }));
    EXPECT_FALSE(asks());
}

TEST_F(Tabs, HexAsksToSaveFirst) {
    const fs::path file = put("a.txt", "one\n");
    Document* document = open(file);
    type(document, "two ");
    workspace->run(CommandId::HexView);
    ASSERT_TRUE(asks());
    EXPECT_FALSE(document->showsHex());
    workspace->answer(1);
    EXPECT_FALSE(document->showsHex());
    workspace->run(CommandId::HexView);
    workspace->answer(0);
    ASSERT_TRUE(wait([&] { return document->showsHex(); }));
    EXPECT_FALSE(document->modified());

    workspace->run(CommandId::HexEditing);
    ASSERT_TRUE(asks()); // the warning
    workspace->answer(0);
    workspace->run(CommandId::HexView);
    ASSERT_TRUE(wait([&] { return document->loaded(); }));
    EXPECT_FALSE(document->showsHex());
}

TEST_F(Tabs, AsksHowALargeFileOpens) {
    std::string text(60'000'000, 'a');
    for (std::size_t i = 99; i < text.size(); i += 100) {
        text[i] = '\n';
    }
    const fs::path file = put("large.log", text);
    Document* document = workspace->openFile(file);
    EXPECT_TRUE(asks());
    EXPECT_FALSE(document->loaded());
    workspace->answer(0);
    ASSERT_NE(document->viewer(), nullptr);
    workspace->run(CommandId::Save); // has no effect
    workspace->run(CommandId::FormatDocument);
    EXPECT_FALSE(document->modified());
    EXPECT_EQ(workspace->choices(QStringLiteral("edit")).size(), 4);

    workspace->newTab();
    workspace->close(0);
    workspace->openFile(file);
    workspace->answer(1);
    ASSERT_TRUE(wait([&] { return workspace->document()->loaded(); }));
    EXPECT_EQ(workspace->document()->viewer(), nullptr);
    EXPECT_EQ(workspace->document()->text().size(), 60'000'000U);

    workspace->newTab();
    workspace->close(0);
    open(put("a", "1"));
    workspace->openFile(file);
    workspace->answer(2);
    EXPECT_EQ(names(), u"a");
    EXPECT_EQ(workspace->find(file), -1);

    workspace->preview(file); // only to look at it
    EXPECT_FALSE(asks());
    EXPECT_NE(workspace->document()->viewer(), nullptr);
}

TEST_F(Tabs, OpensSelectsMovesAndCloses) {
    workspace->newTab();
    open(put("a", "1")); // takes the place of the unused tab
    EXPECT_EQ(names(), QStringLiteral("a"));
    Document* b = open(put("b", "2"));
    open(put("c", "3"));
    EXPECT_EQ(names(), QStringLiteral("a b c"));
    EXPECT_EQ(workspace->current(), 2);
    EXPECT_EQ(open(folder / "sub" / ".." / "b"), b); // open already
    EXPECT_EQ(workspace->current(), 1);
    workspace->move(1, 0);
    EXPECT_EQ(names(), QStringLiteral("b a c"));
    EXPECT_EQ(workspace->document(), b);
    workspace->move(0, 2);
    EXPECT_EQ(names(), QStringLiteral("a c b"));
    EXPECT_EQ(workspace->current(), 2);
    workspace->run(CommandId::NextTab);
    EXPECT_EQ(workspace->current(), 0);
    workspace->run(CommandId::PreviousTab);
    EXPECT_EQ(workspace->current(), 2);
    workspace->close(2);
    EXPECT_EQ(names(), QStringLiteral("a c"));
    EXPECT_EQ(workspace->current(), 1);
    workspace->close(0);
    EXPECT_EQ(names(), QStringLiteral("c"));
    EXPECT_EQ(workspace->current(), 0);
    EXPECT_FALSE(closed);
    workspace->close(0); // the last tab closes the window
    EXPECT_TRUE(closed);
    EXPECT_TRUE(workspace->requestClose());
}

TEST_F(Tabs, ShowsTheFolderOfSameNames) {
    open(put("same", ""));
    open(put("other", ""));
    const auto hint = [this](int row) {
        return workspace->data(workspace->index(row), Workspace::FolderRole).toString();
    };
    EXPECT_EQ(hint(0), QString());
    open(put("sub/same", ""));
    EXPECT_EQ(hint(2), QStringLiteral("sub"));
    EXPECT_EQ(hint(1), QString());
}

TEST_F(Tabs, AsksBeforeUnsavedTextIsLost) {
    open(put("a", "1"));
    Document* b = open(put("b", "2"));
    type(b, "new ");
    workspace->select(0);

    workspace->close(1);
    EXPECT_TRUE(asks());
    EXPECT_EQ(workspace->current(), 1); // shows what the question is about
    workspace->answer(cancel);
    EXPECT_FALSE(asks());
    EXPECT_EQ(workspace->count(), 2);

    workspace->close(1);
    workspace->answer(save);
    EXPECT_TRUE(wait([&] { return workspace->count() == 1; }));
    EXPECT_EQ(content("b"), "new 2");

    type(workspace->document(), "gone");
    workspace->close(0);
    workspace->answer(discard);
    EXPECT_TRUE(closed);
    EXPECT_EQ(content("a"), "1");
}

TEST_F(Tabs, AsksAboutEachTabWhenTheWindowCloses) {
    Document* a = open(put("a", "1"));
    open(put("b", "2"));
    Document* c = open(put("c", "3"));
    type(a, "x");
    type(c, "x");
    EXPECT_FALSE(workspace->requestClose());
    EXPECT_EQ(workspace->document(), a);
    workspace->answer(discard);
    EXPECT_EQ(workspace->document(), c);
    workspace->answer(cancel); // nothing is closed or lost
    EXPECT_EQ(workspace->count(), 3);
    EXPECT_TRUE(a->modified());
    EXPECT_FALSE(closed);

    EXPECT_FALSE(workspace->requestClose());
    workspace->answer(save);
    EXPECT_TRUE(wait([&] { return asks(); }));
    EXPECT_FALSE(closed);
    workspace->answer(discard);
    EXPECT_TRUE(closed);
    EXPECT_EQ(content("a"), "x1");
    EXPECT_EQ(content("c"), "3");
}

TEST_F(Tabs, SavesAnUntitledTextWhereTheUserWants) {
    Document* document = workspace->newTab();
    type(document, "text");
    workspace->run(CommandId::Save); // the dialog is cancelled
    EXPECT_TRUE(document->modified());

    chooser.answer = FileChooser::Answer::Chosen;
    chooser.paths = {QString::fromStdString((folder / "new.md").string())};
    workspace->run(CommandId::Save);
    EXPECT_TRUE(wait([&] { return !document->modified(); }));
    EXPECT_EQ(content("new.md"), "text");
    EXPECT_EQ(document->name(), QStringLiteral("new.md"));
    EXPECT_EQ(settings->recentFiles(), chooser.paths);
}

TEST_F(Tabs, AsksForAPathWithoutAFileDialog) {
    chooser.answer = FileChooser::Answer::NoDialog;
    Document* document = workspace->newTab();
    type(document, "text");
    workspace->run(CommandId::Save);
    ASSERT_TRUE(asks());
    EXPECT_TRUE(workspace->question().value(QStringLiteral("input")).toBool());
    workspace->answer(0, QString::fromStdString((folder / "typed").string()));
    EXPECT_TRUE(wait([&] { return !document->modified(); }));
    EXPECT_EQ(content("typed"), "text");
}

TEST_F(Tabs, AsksBeforeItOverwritesAnotherProgram) {
    Document* document = open(put("a", "1"));
    type(document, "my ");
    put("a", "theirs");
    workspace->run(CommandId::Save);
    EXPECT_TRUE(wait([&] { return asks(); }));
    EXPECT_EQ(content("a"), "theirs");
    workspace->answer(0);
    EXPECT_TRUE(wait([&] { return !document->modified(); }));
    EXPECT_EQ(content("a"), "my 1");
}

TEST_F(Tabs, OffersUtf8ForACharacterWithoutACode) {
    Document* document = open(put("latin", "caf\xE9"));
    EXPECT_EQ(document->format().encoding, Encoding::Windows1252);
    type(document, "🍯 ");
    workspace->run(CommandId::Save);
    EXPECT_TRUE(wait([&] { return asks(); }));
    EXPECT_EQ(content("latin"), "caf\xE9");
    workspace->answer(0);
    EXPECT_TRUE(wait([&] { return !document->modified(); }));
    EXPECT_EQ(content("latin"), "🍯 café");
}

TEST_F(Tabs, KeepsTheTabWhenTheSaveFails) {
    Document* document = open(folder / "missing" / "file");
    type(document, "text");
    workspace->close(0);
    workspace->answer(save);
    EXPECT_TRUE(wait([&] { return asks(); })); // says why
    workspace->answer(0);
    EXPECT_FALSE(closed);
    EXPECT_EQ(workspace->count(), 1);
    EXPECT_TRUE(document->modified());
}

TEST_F(Tabs, RunsCommandsWithKeys) {
    workspace->newTab();
    const auto press = [this](int key, Qt::KeyboardModifiers modifiers) {
        return workspace->handleKey(QKeyEvent(QEvent::KeyPress, key, modifiers));
    };
    EXPECT_TRUE(press(Qt::Key_T, Qt::ControlModifier));
    EXPECT_TRUE(press(Qt::Key_N, Qt::ControlModifier));
    EXPECT_EQ(workspace->count(), 3);
    EXPECT_TRUE(press(Qt::Key_1, Qt::AltModifier));
    EXPECT_EQ(workspace->current(), 0);
    EXPECT_TRUE(press(Qt::Key_9, Qt::AltModifier)); // the last one
    EXPECT_EQ(workspace->current(), 2);
    EXPECT_FALSE(press(Qt::Key_X, Qt::NoModifier));
    const bool wrap = settings->wrap();
    EXPECT_TRUE(press(Qt::Key_Z, Qt::AltModifier));
    EXPECT_NE(settings->wrap(), wrap);
    EXPECT_TRUE(press(Qt::Key_Plus, Qt::ControlModifier | Qt::KeypadModifier));
    EXPECT_GT(settings->zoom(), 1);
}

TEST_F(Tabs, PicksALanguageAndKeepsTheOldOneOnCancel) {
    Document* document = workspace->newTab();
    workspace->run(CommandId::PickLanguage);
    Picker* picker = workspace->picker();
    ASSERT_NE(picker, nullptr);
    picker->setText(QStringLiteral("py"));
    picker->step(false);
    picker->step(true);
    EXPECT_EQ(document->language().id, "python");
    workspace->run(CommandId::PickLanguage); // the same key closes it
    EXPECT_EQ(workspace->picker(), nullptr);
    EXPECT_EQ(document->language().id, "text");
    EXPECT_FALSE(document->languageChosen());

    workspace->pickLanguage();
    workspace->picker()->setText(QStringLiteral("rs"));
    workspace->picker()->choose(0);
    EXPECT_EQ(document->language().id, "rust");
    EXPECT_EQ(workspace->picker(), nullptr);
}

TEST_F(Tabs, FindsTabsFilesAndCommands) {
    put("alpha.txt", "a");
    put("beta.txt", "b");
    workspace->openFile(folder / "alpha.txt");
    workspace->openFile(folder / "beta.txt");
    workspace->run(CommandId::Palette);
    workspace->picker()->setText(QStringLiteral("alpha"));
    workspace->picker()->choose(0);
    EXPECT_EQ(workspace->document()->name(), QStringLiteral("alpha.txt"));

    workspace->run(CommandId::Palette);
    workspace->picker()->setText(QStringLiteral("new tab"));
    workspace->picker()->choose(0);
    EXPECT_TRUE(wait([&] { return workspace->count() == 3; }));
}

TEST_F(Tabs, TheMenuOfTheTextRunsCommands) {
    workspace->newTab();
    const QVariantList choices = workspace->choices(QStringLiteral("edit"));
    ASSERT_EQ(choices.size(), 7);
    EXPECT_EQ(choices.at(5).toMap().value(QStringLiteral("keys")).toString(),
              QStringLiteral("Ctrl+F"));
    workspace->choose(QStringLiteral("edit"), 5);
    ASSERT_NE(workspace->search(), nullptr);
    EXPECT_TRUE(workspace->search()->isOpen());
    workspace->choose(QStringLiteral("edit"), 7); // nothing
}

TEST_F(Tabs, ChangesTheFormatWithTheMenus) {
    Document* document = workspace->newTab();
    const QVariantList encodings = workspace->choices(QStringLiteral("encoding"));
    EXPECT_TRUE(encodings.first().toMap().value(QStringLiteral("checked")).toBool());
    workspace->choose(QStringLiteral("encoding"), 1);
    EXPECT_TRUE(document->format().bom);
    workspace->choose(QStringLiteral("line-ending"), 1);
    EXPECT_EQ(document->format().line_ending, LineEnding::CrLf);
    workspace->choose(QStringLiteral("indentation"), 0);
    EXPECT_EQ(document->indentation(), (Indentation{.width = 2}));
    workspace->choose(QStringLiteral("encoding"), 99); // nothing
    EXPECT_TRUE(document->format().bom);
}

TEST_F(Tabs, GoToAnotherWindow) {
    Document* a = open(put("a", "1"));
    Document* b = open(put("b", "2"));
    type(b, "unsaved ");
    b->keepRecovery();
    workspace->run(CommandId::Find);
    Search* search = workspace->search();
    ASSERT_NE(search, nullptr);

    Workspace other(
        Services{.storage = *storage, .settings = *settings, .chooser = chooser, .git = git});
    other.newTab();
    bool emptied = false;
    QObject::connect(workspace.get(), &Workspace::emptied, [&] { emptied = true; });
    other.add(workspace->take(1));
    EXPECT_EQ(names(), QStringLiteral("a"));
    EXPECT_EQ(other.count(), 1); // the unused tab is gone
    EXPECT_EQ(other.document(), b);
    EXPECT_EQ(other.search(), search);
    EXPECT_TRUE(b->modified());
    EXPECT_TRUE(wait([&] { return storage->recovery().ids().size() == 1; }));
    EXPECT_FALSE(emptied);

    other.add(workspace->take(0), 0);
    EXPECT_TRUE(emptied);
    EXPECT_EQ(other.documentAt(0), a);
    EXPECT_TRUE(workspace->requestClose()); // nothing to ask about
    workspace.reset();
    settings->setIndentation({.tabs = true, .width = 8}); // does not reach the old window
    EXPECT_TRUE(a->indentation().tabs);
    b->undo();
}

TEST_F(Tabs, OpensDroppedFilesInOrder) {
    workspace->newTab();
    workspace->openUrls({QUrl::fromLocalFile(QString::fromStdString(put("x", "1").string())),
                         QUrl(QStringLiteral("https://example.org/y")),
                         QUrl::fromLocalFile(QString::fromStdString(put("z", "2").string()))});
    EXPECT_EQ(names(), QStringLiteral("x z"));
    EXPECT_EQ(workspace->current(), 0);
}

TEST_F(Tabs, PreviewTakesOverTheSameTab) {
    put("a.txt", "a");
    put("b.txt", "b");
    put("c.txt", "c");
    workspace->newTab();
    workspace->setFolder(folder);
    workspace->preview(folder / "a.txt"); // in place of the unused tab
    EXPECT_EQ(workspace->count(), 1);
    workspace->preview(folder / "b.txt");
    EXPECT_EQ(workspace->count(), 1);
    EXPECT_EQ(workspace->document()->name(), QStringLiteral("b.txt"));
    EXPECT_TRUE(settings->recentFiles().filter(QStringLiteral("b.txt")).isEmpty());

    ASSERT_TRUE(wait([&] { return workspace->document()->loaded(); }));
    type(workspace->document(), "x"); // an edit keeps it
    workspace->preview(folder / "c.txt");
    EXPECT_EQ(workspace->count(), 2);
    workspace->openFile(folder / "c.txt"); // so does opening it by name
    workspace->preview(folder / "a.txt");
    EXPECT_EQ(workspace->count(), 3);
    EXPECT_FALSE(settings->recentFiles().filter(QStringLiteral("c.txt")).isEmpty());
}

TEST_F(Tabs, FolderShowsItsTabsAndRenamesFiles) {
    put("a.txt", "a");
    workspace->newTab();
    workspace->setFolder(folder);
    FolderModel* model = workspace->folder();
    ASSERT_TRUE(wait([&] { return model->rowOf(folder / "a.txt") >= 0; }));
    workspace->openRow(model->rowOf(folder / "a.txt"));
    const auto tab = [&](const char* name) {
        return model->data(model->index(model->rowOf(folder / name), 0), FolderModel::TabRole)
            .toInt();
    };
    EXPECT_EQ(tab("a.txt"), FolderModel::OpenTab);
    QObject::connect(workspace.get(), &Workspace::fileRenamed, workspace.get(),
                     &Workspace::followRename);
    workspace->renameRow(model->rowOf(folder / "a.txt"), QStringLiteral("z.txt"));
    ASSERT_TRUE(wait([&] { return model->rowOf(folder / "z.txt") >= 0; }));
    EXPECT_EQ(workspace->document()->name(), QStringLiteral("z.txt"));
    EXPECT_EQ(tab("z.txt"), FolderModel::OpenTab);
    workspace->newFile(-1, QStringLiteral("new.txt"));
    EXPECT_TRUE(wait([&] { return workspace->document()->name() == QStringLiteral("new.txt"); }));
    EXPECT_TRUE(fs::exists(folder / "new.txt"));
}

TEST_F(Tabs, FolderOpensInItsOwnWindow) {
    workspace->newTab();
    fs::path wanted;
    QObject::connect(workspace.get(), &Workspace::folderWanted, workspace.get(),
                     [&](const fs::path& path) { wanted = path; });
    workspace->open({{.file = folder / "sub"}});
    EXPECT_EQ(wanted, folder / "sub");
    EXPECT_EQ(workspace->count(), 1);
}

TEST_F(Tabs, KnowsAnUnusedDocument) {
    Document* document = workspace->newTab();
    EXPECT_TRUE(document->unused());
    type(document, "a");
    document->undo();
    EXPECT_TRUE(document->text().empty());
    EXPECT_FALSE(document->unused());
}

// "a|*b" is a split with the keyboard on the right.
QString sides(Workspace& workspace) {
    const auto name = [](const Side& side) {
        return side.document() == nullptr
                   ? QString()
                   : (side.active() ? QStringLiteral("*") : QString()) + side.document()->name();
    };
    return name(*workspace.left()) + u'|' + name(*workspace.right());
}

TEST_F(Tabs, ShowsTwoTabsNextToEachOther) {
    Document* a = open(put("a", "1"));
    Document* b = open(put("b", "2"));
    open(put("c", "3"));
    workspace->select(0);
    workspace->select(2);
    EXPECT_EQ(sides(*workspace), QStringLiteral("*c|"));
    workspace->run(CommandId::SplitEditor); // with the tab before
    EXPECT_EQ(sides(*workspace), QStringLiteral("*c|a"));
    workspace->run(CommandId::FocusRight);
    EXPECT_EQ(sides(*workspace), QStringLiteral("c|*a"));
    EXPECT_EQ(workspace->document(), a);
    workspace->run(CommandId::FocusRight); // is there already
    EXPECT_EQ(sides(*workspace), QStringLiteral("c|*a"));
    workspace->run(CommandId::NextTab);
    EXPECT_EQ(sides(*workspace), QStringLiteral("c|*b"));
    workspace->run(CommandId::NextTab); // not the tab on the left
    EXPECT_EQ(sides(*workspace), QStringLiteral("c|*a"));
    workspace->select(2);
    EXPECT_EQ(sides(*workspace), QStringLiteral("*c|a"));
    workspace->run(CommandId::SwapSides);
    EXPECT_EQ(sides(*workspace), QStringLiteral("a|*c"));
    workspace->showAside(1);
    EXPECT_EQ(sides(*workspace), QStringLiteral("*b|c"));
    EXPECT_EQ(workspace->document(), b);
    workspace->run(CommandId::SplitEditor);
    EXPECT_EQ(sides(*workspace), QStringLiteral("*b|"));
}

TEST_F(Tabs, ClosingATabInASplitShowsItsNeighbour) {
    open(put("a", "1"));
    open(put("b", "2"));
    open(put("c", "3"));
    workspace->showAside(1);
    EXPECT_EQ(sides(*workspace), QStringLiteral("c|*b"));
    workspace->close(workspace->current());
    EXPECT_EQ(sides(*workspace), QStringLiteral("c|*a"));
    workspace->close(workspace->current()); // the last one beside it
    EXPECT_EQ(sides(*workspace), QStringLiteral("*c|"));
    EXPECT_EQ(workspace->current(), 0);
}

TEST_F(Tabs, OpensFilesOnTheOtherSide) {
    open(put("a", "1"));
    workspace->openAside(put("b", "2"));
    EXPECT_EQ(sides(*workspace), QStringLiteral("a|*b"));
    workspace->openAside(put("c", "3"));
    EXPECT_EQ(sides(*workspace), QStringLiteral("*c|b"));
    workspace->openAside(folder / "b"); // shows already
    EXPECT_EQ(sides(*workspace), QStringLiteral("c|*b"));
    workspace->showOn(workspace->document(), true); // the user drags it to the left
    EXPECT_EQ(sides(*workspace), QStringLiteral("*b|c"));
    workspace->showOn(workspace->documentAt(0), false);
    EXPECT_EQ(sides(*workspace), QStringLiteral("b|*a"));
}

TEST_F(Tabs, ATabThatLeavesTheWindowEndsTheSplit) {
    open(put("a", "1"));
    open(put("b", "2"));
    open(put("c", "3"));
    workspace->showAside(0);
    EXPECT_EQ(sides(*workspace), QStringLiteral("c|*a"));
    const Workspace::Tab tab = workspace->take(0);
    EXPECT_EQ(tab.document->name(), QStringLiteral("a"));
    EXPECT_EQ(sides(*workspace), QStringLiteral("*c|"));
}

TEST_F(Tabs, APreviewShowsOnTheSideWithTheKeyboard) {
    open(put("a", "1"));
    workspace->preview(put("b", "2"));
    workspace->run(CommandId::SplitEditor);
    workspace->run(CommandId::FocusRight);
    EXPECT_EQ(sides(*workspace), QStringLiteral("b|*a"));
    workspace->preview(put("c", "3")); // takes the preview tab from the other side
    EXPECT_EQ(sides(*workspace), QStringLiteral("a|*c"));
    EXPECT_EQ(workspace->count(), 2);
}

TEST_F(Tabs, HasAMenu) {
    open(put("a", "1"));
    open(put("b", "2"));
    open(put("c", "3"));
    workspace->setMenuTab(1);
    const auto label = [&](int index) {
        return workspace->choices(QStringLiteral("tab"))
            .at(index)
            .toMap()
            .value(QStringLiteral("label"))
            .toString();
    };
    EXPECT_EQ(label(0), QStringLiteral("Open to the Side"));
    EXPECT_EQ(label(2), QStringLiteral("Close Other Tabs"));
    workspace->choose(QStringLiteral("tab"), 2);
    EXPECT_EQ(names(), QStringLiteral("b"));
}

} // namespace
} // namespace ord
