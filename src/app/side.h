// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "document.h"
#include "editor_view.h"
#include "git_file.h"
#include "search.h"

#include <QObject>
#include <QPointer>
#include <QtQmlIntegration/qqmlintegration.h>

namespace ord {

// One of the two places for a tab in a window. Without a split only the left one has a document.
class Side : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the window")
    Q_PROPERTY(ord::Document* document READ document NOTIFY changed FINAL)
    Q_PROPERTY(ord::GitFile* git READ git NOTIFY changed FINAL)
    Q_PROPERTY(ord::Search* search READ search NOTIFY searchChanged FINAL)
    // The commands are for this side.
    Q_PROPERTY(bool active READ active NOTIFY activeChanged FINAL)
    Q_PROPERTY(ord::EditorView* editor READ editor WRITE setEditor NOTIFY editorChanged FINAL)

public:
    using QObject::QObject;

    Document* document() const { return document_; }
    GitFile* git() const { return git_; }
    Search* search() const { return search_; }
    bool active() const { return active_; }
    EditorView* editor() const { return editor_; }
    void setEditor(EditorView* editor) {
        if (editor != editor_) {
            editor_ = editor;
            Q_EMIT editorChanged();
        }
    }
    void show(Document* document, GitFile* git, Search* search) {
        setSearch(search);
        if (document != document_) {
            document_ = document;
            git_ = git;
            Q_EMIT changed();
        }
    }
    void setSearch(Search* search) {
        if (search != search_) {
            search_ = search;
            Q_EMIT searchChanged();
        }
    }
    void setActive(bool active) {
        if (active != active_) {
            active_ = active;
            Q_EMIT activeChanged();
        }
    }
    Q_INVOKABLE void activate() {
        if (!active_ && document_ != nullptr) {
            Q_EMIT wanted();
        }
    }

Q_SIGNALS:
    void changed();
    void searchChanged();
    void activeChanged();
    void editorChanged();
    void wanted(); // by a click in it

private:
    QPointer<Document> document_;
    QPointer<GitFile> git_;
    QPointer<Search> search_;
    QPointer<EditorView> editor_;
    bool active_ = false;
};

} // namespace ord
