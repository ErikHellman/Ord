// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "script_driver.h"

#include "application.h"
#include "editor_view.h"
#include "workspace.h"

#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuickWindow>
#include <QTimer>
#include <qpa/qwindowsysteminterface.h>

#include <chrono>
#include <csignal>
#include <cstdio>
#include <thread>

namespace ord {
namespace {

using namespace Qt::StringLiterals;

constexpr int pause_ms = 20;

void press(QWindow* window, int key, Qt::KeyboardModifiers modifiers, const QString& text) {
    for (const QEvent::Type type : {QEvent::KeyPress, QEvent::KeyRelease}) {
        QWindowSystemInterface::handleKeyEvent(window, type, key, modifiers, text);
    }
}

void mouse(QWindow* window, QPointF at, Qt::MouseButtons held, Qt::MouseButton button,
           QEvent::Type type, Qt::KeyboardModifiers modifiers = {}) {
    QWindowSystemInterface::handleMouseEvent(window, at, window->mapToGlobal(at), held, button,
                                             type, modifiers);
}

} // namespace

ScriptDriver* ScriptDriver::create(QObject* parent) {
    QFile file(qEnvironmentVariable("ORD_SCRIPT"));
    if (file.fileName().isEmpty() || !file.open(QIODevice::ReadOnly)) {
        return nullptr;
    }
    return new ScriptDriver(QString::fromUtf8(file.readAll()).split(u'\n', Qt::SkipEmptyParts),
                            parent);
}

ScriptDriver::ScriptDriver(const QStringList& steps, QObject* parent)
    : QObject(parent), steps_(steps) {
    QTimer::singleShot(200, this, &ScriptDriver::next);
}

void ScriptDriver::next() {
    if (!steps_.isEmpty()) {
        const int wait = run(steps_.takeFirst());
        QTimer::singleShot(wait, this, &ScriptDriver::next);
    }
}

QQuickWindow* ScriptDriver::window() {
    QWindow* found = QGuiApplication::focusWindow();
    for (QWindow* window : QGuiApplication::topLevelWindows()) {
        if (found == nullptr && window->isVisible()) {
            found = window;
        }
    }
    return qobject_cast<QQuickWindow*>(found);
}

int ScriptDriver::run(const QString& step) {
    const QString name = step.section(u' ', 0, 0);
    const QString rest = step.section(u' ', 1);
    const QStringList words = rest.split(u' ', Qt::SkipEmptyParts);
    const auto number = [&](int index) { return words.value(index).toDouble(); };
    QQuickWindow* window = ScriptDriver::window();
    if (window == nullptr || name.startsWith(u'#')) {
        return pause_ms;
    }
    if (QGuiApplication::focusWindow() == nullptr) { // a headless compositor has no keyboard
        QWindowSystemInterface::handleFocusWindowChanged(window, Qt::ActiveWindowFocusReason);
        QCoreApplication::processEvents();
    }
    if (name == "wait"_L1) {
        return words.value(0).toInt();
    }
    if (name == "exit"_L1) {
        QCoreApplication::exit(); // without the question about unsaved text
    } else if (name == "key"_L1) {
        const QKeySequence sequence(rest, QKeySequence::PortableText);
        const QKeyCombination key = sequence[0];
        press(window, key.key(), key.keyboardModifiers(), {});
    } else if (name == "text"_L1) {
        for (const QChar character : rest) {
            press(window, character.toUpper().unicode(), {}, character);
        }
    } else if (name == "click"_L1) {
        const QPointF at(number(0), number(1));
        const QString kind = words.value(2);
        const Qt::MouseButton button = kind == "right"_L1    ? Qt::RightButton
                                       : kind == "middle"_L1 ? Qt::MiddleButton
                                                             : Qt::LeftButton;
        const Qt::KeyboardModifiers modifiers = kind == "alt"_L1 ? Qt::AltModifier : Qt::NoModifier;
        mouse(window, at, {}, Qt::NoButton, QEvent::MouseMove);
        for (int i = 0; i < (kind == "double"_L1 ? 2 : 1); ++i) {
            mouse(window, at, button, button, QEvent::MouseButtonPress, modifiers);
            mouse(window, at, {}, button, QEvent::MouseButtonRelease, modifiers);
        }
    } else if (name == "move"_L1) {
        mouse(window, {number(0), number(1)}, {}, Qt::NoButton, QEvent::MouseMove);
    } else if (name == "drag"_L1) {
        const QPointF from(number(0), number(1));
        const QPointF to(number(2), number(3));
        constexpr int moves = 20;
        mouse(window, from, Qt::LeftButton, Qt::LeftButton, QEvent::MouseButtonPress);
        for (int i = 1; i <= moves; ++i) {
            mouse(window, from + ((to - from) * i / moves), Qt::LeftButton, Qt::NoButton,
                  QEvent::MouseMove);
        }
        mouse(window, to, {}, Qt::LeftButton, QEvent::MouseButtonRelease);
    } else if (name == "window"_L1) { // gives the keyboard to the window with this title
        for (QWindow* other : QGuiApplication::topLevelWindows()) {
            if (other->isVisible() && other->title().contains(rest)) {
                QWindowSystemInterface::handleFocusWindowChanged(other,
                                                                 Qt::ActiveWindowFocusReason);
            }
        }
    } else if (name == "shot"_L1) {
        window->grabWindow().save(rest);
    } else if (name == "run"_L1) { // a command by its name
        window->property("workspace").value<Workspace*>()->runCommand(rest);
    } else if (name == "crash"_L1) { // for the tests of the crash reports
        ::raise(SIGSEGV);
    } else if (name == "freeze"_L1) {
        std::this_thread::sleep_for(std::chrono::milliseconds(words.value(0).toInt()));
    } else if (name == "print"_L1) {
        const auto* workspace = window->property("workspace").value<Workspace*>();
        const EditorView* editor = Application::editorOf(window);
        QJsonArray tabs;
        for (int i = 0; i < workspace->count(); ++i) {
            const Document* document = workspace->documentAt(i);
            tabs.append(document->name() + (document->modified() ? u"*"_s : QString()));
        }
        const QJsonObject state{{u"tabs"_s, tabs},
                                {u"current"_s, workspace->current()},
                                {u"question"_s, workspace->question().value(u"title"_s).toString()},
                                {u"text"_s, QString::fromStdString(editor->text().substr(0, 200))},
                                {u"caret"_s, static_cast<qint64>(editor->caret())},
                                {u"anchor"_s, static_cast<qint64>(editor->anchor())},
                                {u"scroll"_s, editor->scrollY()},
                                {u"focus"_s, editor->hasActiveFocus()},
                                {u"windows"_s, QGuiApplication::topLevelWindows().size()}};
        std::puts(QJsonDocument(state).toJson(QJsonDocument::Compact).constData());
        std::fflush(stdout);
    } else {
        qCritical("Unknown step: %s", qPrintable(step));
    }
    return pause_ms;
}

} // namespace ord
