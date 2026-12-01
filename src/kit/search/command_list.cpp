#include "kit/search/command_list.h"

#include <QQmlListReference>
#include <QQuickItem>
#include <QSet>

#include <algorithm>
#include <optional>
#include <string>

#include "core/util/fuzzy_match.h"
#include "kit/controls/key_names.h"
#include "kit/search/fuzzy_marks.h"

namespace iv {

namespace {

const QString kPathSeparator = QStringLiteral(" › ");

// "&Open..." as it reads: a single & marks the mnemonic, && is an ampersand.
QString withoutMnemonic(const QString& text) {
    QString plain;
    plain.reserve(text.size());
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text[i] == QLatin1Char('&') && i + 1 < text.size()) {
            ++i;
        }
        plain += text[i];
    }
    return plain;
}

// How every word of the query fits one of the fields, each word within a single field, so that
// the letters of a word cannot run from a menu's name into a command's. None if a word fits none.
std::optional<int> fitsFields(const QStringList& words, const QStringList& fields) {
    int total = 0;
    for (const QString& word : words) {
        std::optional<int> best;
        for (const QString& field : fields) {
            if (const auto match = fuzzyMatch(word.toStdString(), field.toStdString())) {
                best = std::max(best.value_or(match->score), match->score);
            }
        }
        if (!best) {
            return std::nullopt;
        }
        total += *best;
    }
    return total;
}

// How every word of the query starts one of the keywords, as an alias typed: "exit" for Quit.
// None if a word starts none.
std::optional<int> startsKeywords(const QStringList& words, const QStringList& keywords) {
    int total = 0;
    for (const QString& word : words) {
        std::optional<int> best;
        for (const QString& keyword : keywords) {
            if (keyword.startsWith(word, Qt::CaseInsensitive)) {
                if (const auto match = fuzzyMatch(word.toStdString(), keyword.toStdString())) {
                    best = std::max(best.value_or(match->score), match->score);
                }
            }
        }
        if (!best) {
            return std::nullopt;
        }
        total += *best;
    }
    return total;
}

QObject* objectProperty(const QObject* object, const char* name) { return object->property(name).value<QObject*>(); }

void collect(QObject* menu, const QString& path, bool enabled, QList<CommandList::Command>& out, QSet<QObject*>& seen) {
    const int count = menu->property("count").toInt();
    for (int i = 0; i < count; ++i) {
        QQuickItem* item = nullptr;
        if (!QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, i)) || !item) {
            continue;
        }
        if (QObject* subMenu = objectProperty(item, "subMenu")) {
            collect(subMenu, path + kPathSeparator + withoutMnemonic(subMenu->property("title").toString()),
                    enabled && subMenu->property("enabled").toBool(), out, seen);
            continue;
        }
        QObject* action = objectProperty(item, "action");
        if (!action || seen.contains(action)) {
            continue;  // a separator, or a command already listed from another menu
        }
        seen.insert(action);
        CommandList::Command command;
        const QString text = action->property("text").toString();
        command.text = withoutMnemonic(text.isEmpty() ? item->property("text").toString() : text);
        command.path = path;
        command.shortcut = KeyNames::text(action->property("shortcut"));
        command.keywords = action->property("keywords").toString();
        command.enabled = enabled && action->property("enabled").toBool();
        command.checkable = action->property("checkable").toBool();
        command.checked = action->property("checked").toBool();
        command.action = action;
        out.append(command);
    }
}

}  // namespace

CommandList::CommandList(QObject* parent) : QAbstractListModel(parent) {}

void CommandList::setMenuBar(QObject* menuBar) {
    if (menuBar != m_menuBar) {
        m_menuBar = menuBar;
        refresh();
        emit menuBarChanged();
    }
}

void CommandList::setFilter(const QString& filter) {
    if (filter != m_filter) {
        m_filter = filter;
        update();
        emit filterChanged();
    }
}

void CommandList::refresh() { setCommands(m_menuBar ? commandsOf(m_menuBar) : QList<Command>{}); }

QList<CommandList::Command> CommandList::commandsOf(QObject* menuBar) {
    QList<Command> commands;
    QSet<QObject*> seen;
    const QQmlListReference menus(menuBar, "menus");
    for (qsizetype i = 0; i < menus.count(); ++i) {
        if (QObject* menu = menus.at(i)) {
            collect(menu, withoutMnemonic(menu->property("title").toString()), menu->property("enabled").toBool(), commands, seen);
        }
    }
    return commands;
}

void CommandList::setCommands(QList<Command> commands) {
    m_commands = std::move(commands);
    update();
}

bool CommandList::trigger(int row) {
    if (row < 0 || row >= m_rows.size()) {
        return false;
    }
    const Command& command = m_commands[m_rows[row]];
    if (!command.enabled || !command.action) {
        return false;
    }
    return QMetaObject::invokeMethod(command.action, "trigger");
}

void CommandList::update() {
    const qsizetype before = m_rows.size();
    beginResetModel();
    m_rows.clear();
    m_marked.clear();
    const std::string query = m_filter.toStdString();
    const QStringList words = m_filter.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    struct Ranked {
        int index;
        int tier;  // 0 by its name or a keyword typed as such, 1 by letters of its path or keywords
        int score;
        bool byName;
        std::vector<FuzzyRun> runs;
    };
    std::vector<Ranked> ranked;
    for (int i = 0; i < m_commands.size(); ++i) {
        const Command& command = m_commands[i];
        const QStringList keywords = command.keywords.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        const auto byName = fuzzyMatch(query, command.text.toStdString());
        const auto byKeyword = words.isEmpty() ? std::nullopt : startsKeywords(words, keywords);
        if (byName && (!byKeyword || byName->score >= *byKeyword)) {
            ranked.push_back({i, 0, byName->score, true, byName->runs()});
            continue;
        }
        if (byKeyword) {
            ranked.push_back({i, 0, *byKeyword, false, {}});
            continue;
        }
        const QStringList fields = command.path.split(kPathSeparator) + keywords + QStringList{command.text};
        if (const auto byOther = fitsFields(words, fields)) {
            ranked.push_back({i, 1, *byOther, false, {}});
        }
    }
    // Names and keywords typed first; within each, the better fit, a name before a keyword, the
    // shorter name, then the menus' order.
    std::ranges::stable_sort(ranked, [&](const Ranked& a, const Ranked& b) {
        if (a.tier != b.tier) {
            return a.tier < b.tier;
        }
        if (query.empty()) {
            return false;
        }
        if (a.score != b.score) {
            return a.score > b.score;
        }
        if (a.byName != b.byName) {
            return a.byName;
        }
        return m_commands[a.index].text.size() < m_commands[b.index].text.size();
    });
    for (const Ranked& r : ranked) {
        m_rows.append(r.index);
        m_marked.append(markedText(m_commands[r.index].text, r.runs));
    }
    endResetModel();
    if (m_rows.size() != before) {
        emit countChanged();
    }
}

int CommandList::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(m_rows.size()); }

QVariant CommandList::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= m_rows.size()) {
        return {};
    }
    const Command& command = m_commands[m_rows[index.row()]];
    switch (role) {
    case Qt::DisplayRole:
    case TextRole: return command.text;
    case MarkedRole: return m_marked[index.row()];
    case PathRole: return command.path;
    case ShortcutRole: return command.shortcut;
    case EnabledRole: return command.enabled;
    case CheckableRole: return command.checkable;
    case CheckedRole: return command.checked;
    default: return {};
    }
}

QHash<int, QByteArray> CommandList::roleNames() const {
    return {{TextRole, "text"},
            {MarkedRole, "marked"},
            {PathRole, "path"},
            {ShortcutRole, "shortcut"},
            // Not "enabled" or "checked", which a delegate has as properties of its own.
            {EnabledRole, "available"},
            {CheckableRole, "toggles"},
            {CheckedRole, "on"}};
}

}  // namespace iv
