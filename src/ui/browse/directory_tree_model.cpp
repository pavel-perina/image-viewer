#include "ui/browse/directory_tree_model.h"

#include <QAbstractFileIconProvider>
#include <QDir>
#include <QIcon>

namespace iv {

namespace {

// Tells the same about every file. The model reads a folder again on each change in it, and would look
// up the icon and the type of every file there, on the UI thread, though the tree shows neither: with
// a folder such as /tmp in it, which changes all the time, that kept a tenth of a core busy.
class NoIcons : public QAbstractFileIconProvider {
public:
    QIcon icon(IconType) const override { return {}; }
    QIcon icon(const QFileInfo&) const override { return {}; }
    // Not empty: the model takes a file without a type for one it knows nothing of, and leaves it out.
    QString type(const QFileInfo&) const override { return QStringLiteral("File"); }
};

}  // namespace

DirectoryTreeModel::DirectoryTreeModel(QObject* parent) : QFileSystemModel(parent) {
    static NoIcons noIcons;  // outlives every model, whose thread may still ask it while the model goes
    setIconProvider(&noIcons);
    setFilter(QDir::AllDirs | QDir::NoDotAndDotDot | QDir::Drives);
    setRootPath(QString());
}

int DirectoryTreeModel::columnCount(const QModelIndex&) const { return 1; }

bool DirectoryTreeModel::showHidden() const { return filter().testFlag(QDir::Hidden); }

void DirectoryTreeModel::setShowHidden(bool show) {
    if (show != showHidden()) {
        setFilter(filter() ^ QDir::Hidden);
        emit showHiddenChanged();
    }
}

QModelIndex DirectoryTreeModel::indexForPath(const QString& path) const { return index(path); }

QString DirectoryTreeModel::pathForIndex(const QModelIndex& index) const { return filePath(index); }

void DirectoryTreeModel::readParentsOf(const QString& path) {
    for (QModelIndex parent = index(path).parent(); parent.isValid(); parent = parent.parent()) {
        if (canFetchMore(parent)) {
            fetchMore(parent);
        }
    }
}

}  // namespace iv
