#pragma once

#include <QAbstractListModel>
#include <QList>
#include <QPointer>
#include <QString>
#include <QtQml/qqmlregistration.h>

namespace iv {

// Every command of a window's menu bar, found by a few typed letters, for a command palette.
//
// The rows are read from the menu bar's actions when refresh() is called, with the menus they are
// in as their path: "Edit › Rotate and Flip". A command is matched by its name, or by a word of
// its action's optional `keywords` property typed as such (whole or its start), ranked together:
// "exit" finds Quit before Apply EXIF Orientation, whose letters it only scatters over. Only
// then, after all of those, by letters of its path or keywords. An action disabled, or in a
// disabled menu, is listed but not run.
class CommandList : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    // A MenuBar of Qt Quick Controls, read by its properties alone.
    Q_PROPERTY(QObject* menuBar READ menuBar WRITE setMenuBar NOTIFY menuBarChanged)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    // One command, as the palette shows and runs it.
    struct Command {
        QString text;      // without the mnemonic marks
        QString path;      // the menus it is in, outermost first, joined by " › "
        QString shortcut;  // as the system writes it
        QString keywords;  // other words it may be looked for by
        bool enabled = true;
        bool checkable = false;
        bool checked = false;
        QPointer<QObject> action;  // what trigger() runs; none in tests of the ranking
    };

    enum Role {
        TextRole = Qt::UserRole + 1,
        MarkedRole,  // the text as rich text, escaped, with the letters matched marked
        PathRole,
        ShortcutRole,
        EnabledRole,
        CheckableRole,
        CheckedRole,
    };

    explicit CommandList(QObject* parent = nullptr);

    QObject* menuBar() const { return m_menuBar; }
    void setMenuBar(QObject* menuBar);
    QString filter() const { return m_filter; }
    void setFilter(const QString& filter);

    // Reads the menu bar again: what is enabled or checked changes while the palette is closed.
    Q_INVOKABLE void refresh();
    // Runs the command of a row of the filtered list, if it is enabled. Whether it ran.
    Q_INVOKABLE bool trigger(int row);

    // The commands as given, rather than from a menu bar; for tests and other sources.
    void setCommands(QList<Command> commands);
    const QList<Command>& commands() const { return m_commands; }
    // The commands of a menu bar, in the order of its menus.
    static QList<Command> commandsOf(QObject* menuBar);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void menuBarChanged();
    void filterChanged();
    void countChanged();

private:
    void update();

    QPointer<QObject> m_menuBar;
    QString m_filter;
    QList<Command> m_commands;
    QList<int> m_rows;  // indices into m_commands, best first
    QStringList m_marked;
};

}  // namespace iv
