// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "default_app_list.h"

#include "settings.h"

#include "core/default_apps.h"

#include <QCoreApplication>

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace ord {

using namespace Qt::StringLiterals;

namespace {

constexpr auto own_id = "ord.desktop";

struct Type {
    const char* title;
    std::vector<const char*> names;
};
struct Group {
    const char* title;
    std::vector<Type> types;
};

const std::vector<Group>& all_groups() {
    static const std::vector<Group> groups{
        {QT_TRANSLATE_NOOP("DefaultApps", "Text and Markdown"),
         {{QT_TRANSLATE_NOOP("DefaultApps", "Plain text"), {"text/plain"}},
          {"Markdown", {"text/markdown"}},
          {QT_TRANSLATE_NOOP("DefaultApps", "Logs"), {"text/x-log"}}}},
        {QT_TRANSLATE_NOOP("DefaultApps", "Data files"),
         {{"CSV, TSV", {"text/csv", "text/tab-separated-values"}},
          {"JSON", {"application/json"}},
          {"YAML", {"application/yaml", "application/x-yaml"}},
          {"TOML", {"application/toml"}},
          {"XML", {"application/xml", "text/xml"}}}},
        {QT_TRANSLATE_NOOP("DefaultApps", "Source code"),
         {{"C, C++", {"text/x-csrc", "text/x-chdr", "text/x-c++src", "text/x-c++hdr"}},
          {"C#", {"text/x-csharp"}},
          {"CMake, Make", {"text/x-cmake", "text/x-makefile"}},
          {"CSS", {"text/css"}},
          {"Diff", {"text/x-patch"}},
          {"Go", {"text/x-go"}},
          {"Java, Kotlin", {"text/x-java", "text/x-kotlin"}},
          {"JavaScript", {"text/javascript"}},
          {"Lua", {"text/x-lua"}},
          {"Objective-C", {"text/x-objcsrc"}},
          {"Python", {"text/x-python", "text/x-python3"}},
          {"Ruby", {"application/x-ruby"}},
          {"Rust", {"text/rust"}},
          {"Shell", {"text/x-shellscript", "application/x-shellscript"}},
          {"SQL", {"application/sql"}}}}};
    return groups;
}

QString translated(const char* text) {
    return QCoreApplication::translate("DefaultApps", text);
}

std::vector<std::string> names_of(int group, int type) {
    std::vector<std::string> names;
    const std::vector<Type>& types = all_groups().at(static_cast<std::size_t>(group)).types;
    for (std::size_t i = 0; i < types.size(); ++i) {
        if (type < 0 || std::cmp_equal(i, type)) {
            names.insert(names.end(), types[i].names.begin(), types[i].names.end());
        }
    }
    return names;
}

} // namespace

DefaultAppList::DefaultAppList(QObject* parent) : QObject(parent) {
    refresh();
}

void DefaultAppList::refresh() {
    const DefaultApps apps(DefaultApps::places());
    const QVariantMap before = Settings::instance()->appsBefore();
    installed_ = apps.is_installed(own_id);
    groups_.clear();
    for (const Group& group : all_groups()) {
        QVariantList types;
        QStringList all;
        bool all_ord = true;
        bool any_undo = false;
        for (const Type& type : group.types) {
            QStringList names;
            bool is_ord = true;
            bool can_undo = false;
            for (const char* name : type.names) {
                const std::string id = apps.app_of(name);
                is_ord = is_ord && id == own_id;
                can_undo = can_undo || (id == own_id && before.contains(QLatin1StringView(name)));
                const QString app = QString::fromStdString(apps.name_of(id));
                if (!id.empty() && !names.contains(app)) {
                    names.append(app);
                }
            }
            for (const QString& name : names) {
                if (!all.contains(name)) {
                    all.append(name);
                }
            }
            all_ord = all_ord && is_ord;
            any_undo = any_undo || can_undo;
            types.append(
                QVariantMap{{u"title"_s, translated(type.title)},
                            {u"app"_s, names.isEmpty() ? tr("No app") : names.join(u", "_s)},
                            {u"isOrd"_s, is_ord},
                            {u"canUndo"_s, can_undo}});
        }
        groups_.append(QVariantMap{{u"title"_s, translated(group.title)},
                                   {u"types"_s, types},
                                   {u"apps"_s, all.isEmpty() ? tr("No app") : all.join(u", "_s)},
                                   {u"isOrd"_s, all_ord},
                                   {u"canUndo"_s, any_undo}});
    }
    Q_EMIT changed();
}

void DefaultAppList::useOrd(int group, int type) {
    DefaultApps apps(DefaultApps::places());
    QVariantMap before = Settings::instance()->appsBefore();
    std::map<std::string, std::string> wanted;
    for (const std::string& name : names_of(group, type)) {
        if (apps.app_of(name) != own_id) {
            wanted[name] = own_id;
            before[QString::fromStdString(name)] = QString::fromStdString(apps.choice_for(name));
        }
    }
    failed_ = !apps.choose(wanted);
    if (!failed_) {
        Settings::instance()->setAppsBefore(before);
    }
    refresh();
}

void DefaultAppList::undo(int group, int type) {
    DefaultApps apps(DefaultApps::places());
    QVariantMap before = Settings::instance()->appsBefore();
    std::map<std::string, std::string> wanted;
    for (const std::string& name : names_of(group, type)) {
        const QString key = QString::fromStdString(name);
        // Another app that the user has chosen since then stays.
        if (before.contains(key) && apps.app_of(name) == own_id) {
            wanted[name] = before.value(key).toString().toStdString();
        }
        before.remove(key);
    }
    failed_ = !apps.choose(wanted);
    if (!failed_) {
        Settings::instance()->setAppsBefore(before);
    }
    refresh();
}

} // namespace ord
