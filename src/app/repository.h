// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/git.h"

#include "tree_watch.h"
#include "worker.h"

#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

#include <map>
#include <memory>

namespace ord {

// The branch of a repository, and the files that differ from its last commit. Follows changes.
class Repository : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the program")
    Q_PROPERTY(bool known READ known NOTIFY changed FINAL)
    // Its name, or the commit without one
    Q_PROPERTY(QString branch READ branch NOTIFY changed FINAL)
    Q_PROPERTY(bool detached READ detached NOTIFY changed FINAL)
    Q_PROPERTY(bool dirty READ dirty NOTIFY changed FINAL)

public:
    explicit Repository(GitPlace place);
    ~Repository() override;

    const std::filesystem::path& root() const { return place_.root; }
    bool known() const { return known_; }
    QString branch() const;
    bool detached() const { return known_ && state_.branch.empty(); }
    bool dirty() const { return state_.dirty; }
    const GitState& state() const { return state_; }

    // Asks git again, but not too often.
    void refresh();

Q_SIGNALS:
    void changed();
    // A commit, a checkout or something else in the repository, or a file
    void touched();

private:
    void start();

    GitPlace place_;
    bool everything_ = true; // also the untracked files
    GitState state_;
    bool known_ = false;
    bool running_ = false;
    bool again_ = false;
    QElapsedTimer since_;
    QDeadlineTimer pause_; // until git can run again
    QTimer delay_;
    std::stop_source stop_;
    TreeWatch watch_;
    Worker worker_;
};

// All repositories of the open files, and the threads that run git.
class Git {
public:
    // Null if the path is in no repository. Lives as long as somebody uses it.
    std::shared_ptr<Repository> repositoryOf(const std::filesystem::path& path);
    void refresh();

    Worker& runner() { return runner_; }
    Worker& differ() { return differ_; }

private:
    std::map<std::filesystem::path, std::weak_ptr<Repository>> repositories_;
    Worker runner_;
    Worker differ_;
};

} // namespace ord
