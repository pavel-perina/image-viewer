#pragma once

#include <QImage>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include "core/background/work_queue.h"

namespace iv {

// Files and text on the system clipboard, and files dragged out, as other applications take
// them. One for the whole application, as the clipboard is.
class FileClipboard : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Files or an image are there for pasting. Kept from when the clipboard last changed, as
    // asking it is a round trip to the application that owns it (on X11, and it may hang), and
    // the bindings ask often. The first look is taken once the program has started.
    Q_PROPERTY(bool canPaste READ canPaste NOTIFY changed)

public:
    explicit FileClipboard(QObject* parent = nullptr);
    ~FileClipboard() override;

    bool canPaste() const;

    // Puts the files on the clipboard for other applications. A single file, or the picture named
    // when they are one photo, is there also as an image, which arrives a moment later as it has
    // to be decoded.
    Q_INVOKABLE void copyFiles(const QStringList& paths, const QString& picture = {});
    // Only the RAWs or JPEGs of photos, chosen so: pasting them says nothing of the rest.
    Q_INVOKABLE void copyPart(const QStringList& paths);
    Q_INVOKABLE bool isChosenPart() const;
    // Files marked as cut, as file managers mark them: the one that pastes moves them. Without
    // an image, as the files are to go rather than be copied.
    Q_INVOKABLE void cutFiles(const QStringList& paths);
    Q_INVOKABLE void copyPaths(const QStringList& paths);  // as text, with the system's separators
    Q_INVOKABLE void copyText(const QString& text);
    // Local files on the clipboard, which take precedence over an image there.
    Q_INVOKABLE QStringList files() const;
    Q_INVOKABLE bool isCut() const;
    Q_INVOKABLE QString text() const;
    Q_INVOKABLE void clear();

    // Drags the files out, to another application or a folder of the tree, until the button is
    // released. A copy unless Ctrl, Shift or the other side asks for a move, as in file managers;
    // Qt Quick's own drag would make a move the default. A moved file is never deleted here: the
    // other side moves it, or it stays a copy. The image, when not null, is shown by the pointer.
    Q_INVOKABLE void dragFiles(const QStringList& paths, const QImage& image);

signals:
    void changed();

private:
    void copy(const QStringList& paths, const QString& picture, bool part);
    void look();  // asks the clipboard whether something can be pasted

    bool m_canPaste = false;
    WorkQueue& m_queue = WorkQueue::global();
    WorkQueue::GroupId m_group = m_queue.createGroup();
};

}  // namespace iv
