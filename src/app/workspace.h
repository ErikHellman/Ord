// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "commands.h"
#include "document.h"
#include "folder_model.h"
#include "git_file.h"
#include "picker.h"
#include "remotes.h"
#include "repository.h"
#include "search.h"
#include "side.h"

#include "core/command_line.h"
#include "core/recovery.h"
#include "core/session.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QQuickItem>
#include <QUrl>
#include <QVariantMap>
#include <QWindow>
#include <QtQmlIntegration/qqmlintegration.h>

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <unordered_map>
#include <vector>

class QKeyEvent;

namespace ord {

struct HelpArticle;
class EditorView;
class FileChooser;
class Settings;

// What all windows share.
struct Services {
    Storage& storage;
    Settings& settings;
    FileChooser& chooser;
    Git& git;
};

// The tabs of one window, the commands that work on them, and the questions to the user.
class Workspace : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the program")
    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)
    Q_PROPERTY(int current READ current NOTIFY currentChanged FINAL)
    Q_PROPERTY(ord::Document* document READ document NOTIFY currentChanged FINAL)
    // The search in the current document, or null if there was none.
    Q_PROPERTY(ord::Search* search READ search NOTIFY searchChanged FINAL)
    Q_PROPERTY(ord::GitFile* git READ git NOTIFY currentChanged FINAL)
    // That of the current file, or of the folder without a file. Null outside of a repository.
    Q_PROPERTY(ord::Repository* repository READ repository NOTIFY repositoryChanged FINAL)
    // The places for tabs. Without a split, only the left one has a document.
    Q_PROPERTY(ord::Side* left READ left CONSTANT FINAL)
    Q_PROPERTY(ord::Side* right READ right CONSTANT FINAL)
    Q_PROPERTY(bool isSplit READ isSplit NOTIFY splitChanged FINAL)
    // The width of the left side, as a part of both
    Q_PROPERTY(double splitPart READ splitPart WRITE setSplitPart NOTIFY splitPartChanged FINAL)
    // Finds commands, files, languages or keys. Null while it is closed.
    Q_PROPERTY(ord::Picker* picker READ picker NOTIFY pickerChanged FINAL)
    // The files of the window, or null if it has no folder
    Q_PROPERTY(ord::FolderModel* folder READ folder NOTIFY folderChanged FINAL)
    Q_PROPERTY(bool sidebarShown READ sidebarShown WRITE setSidebarShown NOTIFY folderChanged FINAL)
    // The sidebar has the keyboard.
    Q_PROPERTY(bool sidebarActive READ sidebarActive WRITE setSidebarActive NOTIFY
                   sidebarActiveChanged FINAL)
    // What the window asks now, or an empty map: title, text, buttons, and for a question that
    // needs text, input. The first button is the default, and the last one cancels.
    Q_PROPERTY(QVariantMap question READ question NOTIFY questionChanged FINAL)

public:
    enum Role : std::uint16_t { DocumentRole = Qt::UserRole, FolderRole, PreviewRole, BesideRole };

    explicit Workspace(Services services, QObject* parent = nullptr);
    ~Workspace() override;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return static_cast<int>(tabs_.size()); }
    int current() const { return current_; }
    Document* document() const;
    Search* search() const;
    GitFile* git() const { return git_; }
    Repository* repository() const { return repository_.get(); }
    Picker* picker() const { return picker_.get(); }
    Document* documentAt(int index) const {
        return tabs_.at(static_cast<std::size_t>(index)).get();
    }

    Side* left() { return &left_; }
    Side* right() { return &right_; }
    bool isSplit() const { return beside_ != nullptr; }
    double splitPart() const { return split_part_; }
    void setSplitPart(double part);
    // The tab beside the current one, or null
    Document* beside() const { return beside_; }
    bool besideIsLeft() const { return beside_left_; }
    // Shows a tab or a file on the side without the keyboard, which follows.
    Q_INVOKABLE void showAside(int index);
    void openAside(const std::filesystem::path& file);
    void showOn(Document* wanted, bool left);
    // The user drops a tab or files on this half.
    Q_INVOKABLE void dropOnSide(bool left);
    Q_INVOKABLE void openUrlsOnSide(const QList<QUrl>& urls, bool left);
    Q_INVOKABLE void openRowAside(int row);
    // The menu "tab" is for this one.
    Q_INVOKABLE void setMenuTab(int index) { menu_tab_ = documentAt(index); }

    // Adds a document after the current one and shows it. It takes the place of an untitled
    // document that was never used.
    Document* add(std::unique_ptr<Document> document);
    Document* newTab();
    // Shows the file, in the tab that has it already or in a new one.
    Document* openFile(const std::filesystem::path& file);

    // Shows the files, each at its place. The first one is in front. `until_closed` lives as long
    // as one of the tabs.
    void open(const std::vector<Target>& targets,
              const std::shared_ptr<const void>& until_closed = {});
    // One on a host waits for the user if it does not connect at once.
    void setFolder(const std::filesystem::path& folder, bool connect = true);
    FolderModel* folder() const { return folder_.get(); }
    bool sidebarShown() const { return sidebar_shown_; }
    void setSidebarShown(bool shown);
    bool sidebarActive() const { return sidebar_active_; }
    void setSidebarActive(bool active);
    // Shows a file in the one tab for files that the user only looks at. It stays when the user
    // changes the text or opens the file in another way.
    void preview(const std::filesystem::path& file);
    Q_INVOKABLE void keep(int index);
    // A row of the sidebar. A folder opens or closes. -1 is the folder of the window.
    Q_INVOKABLE void showRow(int row);
    Q_INVOKABLE void openRow(int row); // the keyboard goes to the text
    Q_INVOKABLE void newFile(int folder_row, const QString& name);
    Q_INVOKABLE void renameRow(int row, const QString& name);
    // The menu "row" is for this one.
    Q_INVOKABLE void setMenuRow(int row) { menu_row_ = row; }
    void followRename(const std::filesystem::path& from, const std::filesystem::path& to);

    // The tabs of the last time. Their files open when they show. The document in front is one that
    // is loaded already, or null for the tab that was in front.
    void restore(const Session::Window& window, std::unique_ptr<Document> front);
    // The unsaved text of one of these tabs. False if no tab waits for this copy.
    bool recoverTab(const std::string& copy, const std::string& own_id, const RecoveryCopy& text);
    bool waitsFor(const std::string& copy) const { return restored_.contains(copy); }
    // The tabs whose text did not come go away.
    void endRestore();
    Session::Window sessionWindow() const;
    // While the program works before it ends. The user can cancel.
    void showProgress(const QString& title, const QString& text,
                      const std::function<void()>& cancel);
    void endProgress();
    bool mayClose() const { return may_close_; }

    // For the next time that the files open.
    void rememberPlaces();

    // Files that the user drops on the window
    // The file of the shown document, in its own app
    Q_INVOKABLE void openInOtherApp();
    Q_INVOKABLE void openUrls(const QList<QUrl>& urls);
    // The user drags a tab out of the strip. Ends when the user drops it.
    Q_INVOKABLE void dragTab(int index, QQuickItem* strip);
    // True while a tab of any window is dragged.
    Q_INVOKABLE static bool isTab(const QStringList& formats);
    // The user drops this tab here, before the tab with this index, or at the end for -1.
    Q_INVOKABLE void dropTab(int before);

    // A tab that goes to another window, with its search
    struct Tab {
        std::unique_ptr<Document> document;
        std::unique_ptr<Search> search;
    };
    Tab take(int index);
    void add(Tab tab, int before = -1);

    // The tab of this file, or -1
    int find(const std::filesystem::path& file) const;

    Q_INVOKABLE void select(int index);
    Q_INVOKABLE void move(int from, int to);
    // Closes a tab. Asks first if it has unsaved changes.
    Q_INVOKABLE void close(int index);
    // True if the window can close now. If not, it asks, and may emit closeWindow() later.
    Q_INVOKABLE bool requestClose();
    // Of a signed PDF. The copy has no signature.
    Q_INVOKABLE void annotateCopy();
    Q_INVOKABLE void save() { run(CommandId::Save); }
    Q_INVOKABLE void runCommand(const QString& name);
    Q_INVOKABLE QStringList keysOf(const QString& name) const;
    Q_INVOKABLE QStringList recentFiles() const;
    Q_INVOKABLE static QString nameOfRecent(const QString& path);
    Q_INVOKABLE void openRecent(const QString& path);
    // `remember` is the box for a password.
    Q_INVOKABLE void answer(int button, const QString& input = {}, bool remember = false);
    // A connection to a host needs the user.
    void askRemote(const std::shared_ptr<RemoteQuestion>& remote);

    void run(CommandId command);
    // True if a command has this key.
    bool handleKey(const QKeyEvent& event);
    void setWindow(QWindow* window) { window_ = window; }
    // The view that gets the commands for text.
    void setEditor(EditorView* editor) { left_.setEditor(editor); }

    // "edit" is the menu of the text.
    // The menus of the status bar: "indentation", "encoding" and "line-ending". Each choice is
    // a map with label and checked.
    Q_INVOKABLE QVariantList choices(const QString& menu) const;
    Q_INVOKABLE void choose(const QString& menu, int index);
    Q_INVOKABLE void pickLanguage() { run(CommandId::PickLanguage); }
    Q_INVOKABLE void goToLine() { run(CommandId::GoToLine); }
    Q_INVOKABLE void toggleHexEditing();
    // The place in the text stays.
    Q_INVOKABLE static void countSidebarFind();
    // The same as showAside(), from the strip of the tabs
    Q_INVOKABLE void showTabAside(int index);
    Q_INVOKABLE void showPreview(ord::Document::PreviewMode mode);
    // From a preview. Web pages open in the browser, and texts and pictures here. Ord asks before
    // another program gets something.
    Q_INVOKABLE void followLink(const QString& target);
    // The output of a program that goes on
    Document* follow(const std::filesystem::path& stream);
    void checkDisk() const;

    QVariantMap question() const;

Q_SIGNALS:
    void countChanged();
    void currentChanged();
    void searchChanged();
    void repositoryChanged();
    void splitChanged();
    void splitPartChanged();
    void sideChanged(); // the keyboard goes to the other one
    void pickerChanged();
    void questionChanged();
    void folderChanged();
    void sessionChanged(); // something that sessionWindow() has
    void sidebarActiveChanged();
    void folderWanted(const std::filesystem::path& folder);
    void fileInNewWindowWanted(const std::filesystem::path& file);
    void fileRenamed(const std::filesystem::path& from, const std::filesystem::path& to);
    // The keyboard goes to the text, the rows of the sidebar, or its search.
    void editorWanted();
    void sidebarWanted();
    void folderSearchWanted();
    // The user types a name in this row, for the file or for a new one in this folder.
    void nameWanted(int row, bool new_file);
    void closeWindow(); // ends in requestClose() again
    void closeCancelled();
    void newWindowWanted();
    void moveToNewWindow(int index);
    void mergeWanted();
    void emptied(); // the last tab went to another window
    void arrived(); // a file is loaded in a new tab, and shows
    void quitWanted();
    void helpWanted(const QString& article); // empty for the start
    void settingsWanted();
    void privacyWanted(); // the switches in the settings
    void fullScreenWanted();

private:
    // Does it, and counts if the window has two sides after that and had one before.
    void countSplit(const char* source, const std::function<void()>& open);
    void countHelpSearch(const QString& query, const HelpArticle* article, int position);
    void countCommand(CommandId command);
    using Answered = std::function<void(int button, const QString& input)>;
    using Saved = std::function<void(bool saved)>;
    struct Question {
        QString title;
        QString text;
        QStringList buttons;
        bool input = false;
        QString value;
        Answered then;
        QString symbol;
        QString box;           // a fingerprint to compare
        bool secret = false;   // The input shows as dots.
        bool remember = false; // offers to keep the input
        bool careful = false;  // Return alone does not accept it.
        std::shared_ptr<RemoteQuestion> remote;
    };

    int indexOf(const Document* document) const;
    void rememberPlace(Document* document);
    EditorView* editor() const { return (right_.active() ? right_ : left_).editor(); }
    GitFile* gitOf(Document* document) const;
    Search* searchOf(const Document* document) const;
    void updateSides();
    Document* previousTab() const;
    void activateOther();
    void split();
    void endSplit();
    void swapSides();
    void stepTab(int by);
    bool takeDragged(int before);
    QList<int> tabActions() const;
    QVariantList tabChoices() const;
    void chooseForTab(int index);
    void show(int index);
    std::unique_ptr<Document> extract(int index);
    void prepare(Document* document);
    void insert(std::unique_ptr<Document> document, int place);
    void replace(int index, std::unique_ptr<Document> document);
    void keepTab(const Document* document);
    void updateFolderTabs();
    void findRepository();
    void updateFolderMarks();
    void openFolderWithDialog();
    QVariantList rowChoices() const;
    void chooseForRow(int index);
    void tell(const QString& title, const std::error_code& error);
    void tell(const QString& title, const QString& text);
    template <typename Work, typename Then>
    void inBackground(Work work, Then then);
    void remove(int index);
    void ask(Question question);
    // Asks how a large file opens.
    void openLarge(Document* document, const std::filesystem::path& file);
    void toggleHex();
    void withdraw(const RemoteQuestion* remote);
    void openAsFolder(Document* document);
    bool followRemoteLink(const Document& document, const QString& target);
    void toggleFollowing();
    std::vector<Picker::Entry> remoteEntries();
    void prepareRemotePicker();
    void browse(const RemotePlace& place);
    void showRemoteFolder(const RemotePlace& folder, const std::vector<FolderEntry>& files);
    void saveDocument(Document* document, const Saved& then);
    void saveAs(Document* document, const Saved& then);
    void write(Document* document, const Saved& then, const std::function<void()>& start);
    Search* makeSearch();
    void openPicker(Picker::Mode mode);
    std::vector<Picker::Entry> everything();
    std::vector<Picker::Entry> themeEntries();
    std::vector<Picker::Entry> folderEntries();
    std::vector<Picker::Entry> languageEntries();
    std::vector<Picker::Entry> shortcutEntries();
    std::vector<Picker::Entry> commandEntries(bool shortcuts);
    bool isOn(CommandId command) const;
    void explain(Document* document, const SaveError& error, const Saved& then);
    void openWithDialog();
    void closeAll(const std::vector<Document*>& documents, bool window);
    void continueClosing();
    void cancelClosing();
    QString folderOf(const Document* document) const;
    QString folderHint(int index) const;
    void namesChanged();

    Services services_;
    std::vector<std::unique_ptr<Document>> tabs_;
    std::unordered_map<const Document*, std::unique_ptr<Search>> searches_;
    int current_ = -1;
    Side left_;
    Side right_;
    QPointer<Document> beside_; // the tab on the other side
    bool beside_left_ = false;
    QPointer<Document> shown_beside_;
    double split_part_ = 0.5;
    std::vector<QPointer<Document>> history_; // the tab that showed last is at the end
    QPointer<Document> menu_tab_;
    std::map<std::string, QPointer<Document>> restored_; // by their copies, until they come
    bool shows_progress_ = false;
    QPointer<Document> dropped_; // a tab from another window
    std::unique_ptr<FolderModel> folder_;
    std::shared_ptr<Repository> folder_repository_;
    std::shared_ptr<Repository> repository_;
    QPointer<GitFile> git_; // a child of the current document
    QPointer<Document> preview_;
    bool sidebar_shown_ = true;
    bool sidebar_active_ = false;
    int menu_row_ = -1;
    QPointer<QWindow> window_;
    std::deque<Question> questions_;
    bool remember_ = false; // of the answer now
    std::string browsed_;   // the host that the panel waits for
    std::unique_ptr<Picker, void (*)(Picker*)> picker_{nullptr,
                                                       [](Picker* old) { old->deleteLater(); }};

    // While tabs or the window close: what is still to ask about.
    struct Closing {
        std::vector<QPointer<Document>> all;
        std::size_t next = 0;
        bool window = false;
    };
    std::optional<Closing> closing_;
    bool may_close_ = false;
};

} // namespace ord
