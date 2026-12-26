#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <memory>

class QAbstractItemModel;
Q_MOC_INCLUDE(<QAbstractItemModel>)

namespace iv {

// One browsing context: a directory, its images, the current one and the selection. Everything
// a tab or file panel owns lives here, so several can exist side by side.
class BrowseContext : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString directory READ directory NOTIFY directoryChanged)
    Q_PROPERTY(QVariantList breadcrumbs READ breadcrumbs NOTIFY directoryChanged)
    Q_PROPERTY(QAbstractItemModel* files READ files CONSTANT)
    Q_PROPERTY(QString currentPath READ currentPath NOTIFY currentChanged)
    Q_PROPERTY(QString currentName READ currentName NOTIFY currentChanged)
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY currentChanged)
    Q_PROPERTY(int fileCount READ fileCount NOTIFY filesChanged)
    // A fuzzy filter typed over the files (core/fuzzy_match.h): only those it fits are listed,
    // in their order, with what matched marked, and moving, selecting and the viewer's next and
    // previous go through them alone. Setting it makes the best fit current. Opening another
    // folder clears it.
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    // The images of the directory, the filter aside.
    Q_PROPERTY(int totalFileCount READ totalFileCount NOTIFY filesChanged)
    Q_PROPERTY(bool hasNext READ hasNext NOTIFY currentChanged)
    Q_PROPERTY(bool hasPrevious READ hasPrevious NOTIFY currentChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    Q_PROPERTY(QStringList selectedPaths READ selectedPaths NOTIFY selectionChanged)
    Q_PROPERTY(SortKey sortKey READ sortKey WRITE setSortKey NOTIFY sortChanged)
    Q_PROPERTY(bool sortDescending READ sortDescending WRITE setSortDescending NOTIFY sortChanged)
    // Hidden folders are counted in the summary too.
    Q_PROPERTY(bool showHiddenFolders READ showHiddenFolders WRITE setShowHiddenFolders NOTIFY showHiddenFoldersChanged)
    // Whether a RAW and its JPEG are one entry of the list, or one each.
    Q_PROPERTY(bool joinRawAndJpeg READ joinRawAndJpeg WRITE setJoinRawAndJpeg NOTIFY joinRawAndJpegChanged)
    // The current image has edits not saved, so a save that ends must not move on from it.
    Q_PROPERTY(bool keepCurrent READ keepCurrent WRITE setKeepCurrent NOTIFY keepCurrentChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY jobChanged)
    Q_PROPERTY(QString jobName READ jobName NOTIFY jobChanged)
    Q_PROPERTY(int jobDone READ jobDone NOTIFY jobChanged)
    Q_PROPERTY(int jobTotal READ jobTotal NOTIFY jobChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY historyChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY historyChanged)
    Q_PROPERTY(bool canGoUp READ canGoUp NOTIFY directoryChanged)
    // "13 directories  ·  311 files (500 MB)  ·  1 selected (780 kB)"
    Q_PROPERTY(QString summary READ summary NOTIFY summaryChanged)
    Q_PROPERTY(bool canConvertToJxl READ canConvertToJxl CONSTANT)
    // The extensions of every format this build reads, without dots, for choosers of files.
    Q_PROPERTY(QStringList imageExtensions READ imageExtensions CONSTANT)

public:
    enum SortKey { SortByName, SortByDate, SortBySize, SortByType, SortByTaken };
    Q_ENUM(SortKey)
    enum Conflict { SkipExisting, ReplaceExisting, KeepBoth };
    Q_ENUM(Conflict)
    // Lossless edits of JPEG files, applied to the image as shown.
    enum JpegOperation { RotateClockwise, RotateCounterclockwise, Rotate180, FlipHorizontal, FlipVertical, ApplyOrientation };
    Q_ENUM(JpegOperation)
    enum MetadataAction { ChangeTimeZone, FixTimeDrift, RemoveGeolocation, RemoveMetadata, AddLocation, SetFileTime };
    Q_ENUM(MetadataAction)

    explicit BrowseContext(QObject* parent = nullptr);
    ~BrowseContext() override;

    QString directory() const;
    // One {name, path} map per level of the directory, starting at the root.
    QVariantList breadcrumbs() const;
    // Images of the directory, with the roles name, path, thumbnail and selected.
    QAbstractItemModel* files() const;
    QString currentPath() const;
    QString currentName() const;
    int currentIndex() const;
    int fileCount() const;
    QString filter() const;
    void setFilter(const QString& filter);
    int totalFileCount() const;
    bool hasNext() const;
    bool hasPrevious() const;
    int selectedCount() const;
    QStringList selectedPaths() const;  // in the order of the file list
    SortKey sortKey() const;
    void setSortKey(SortKey key);
    bool sortDescending() const;
    bool showHiddenFolders() const;
    void setShowHiddenFolders(bool show);
    void setSortDescending(bool descending);
    bool joinRawAndJpeg() const;
    void setJoinRawAndJpeg(bool join);
    bool keepCurrent() const;
    void setKeepCurrent(bool keep);
    bool busy() const;  // while a file job runs; another cannot start until it ends, but a save waits
    QString jobName() const;
    int jobDone() const;
    int jobTotal() const;
    bool canGoBack() const;
    bool canGoForward() const;
    bool canGoUp() const;
    QString summary() const;

    // Opens an image file and scans its directory, or scans a directory and opens its
    // first image. Scanning happens in the background.
    Q_INVOKABLE void openPath(const QString& path);
    Q_INVOKABLE void openUrl(const QUrl& url);
    // Moving to another image selects only that image.
    Q_INVOKABLE void setCurrentIndex(int index);
    // Makes a file of the list current and leaves the selection as it is, as when comparing the
    // selected files one by one. False if the file is not listed.
    Q_INVOKABLE bool showKeepingSelection(const QString& path);
    // A click on a file. Plain selects only it, Ctrl toggles it, and Shift selects the range
    // from the anchor, the file last clicked without Shift. Ctrl and Shift adds that range.
    // Other modifiers are ignored.
    Q_INVOKABLE void clickFile(int index, Qt::KeyboardModifiers modifiers = Qt::NoModifier);
    // Moves the current image and selects from the anchor to it, as shift and an arrow key do.
    Q_INVOKABLE void extendSelectionTo(int index);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();  // the current image stays current
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    // Through the folders visited, returning to the image that was current in each. Folders
    // that no longer exist are passed over.
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void goForward();
    Q_INVOKABLE void goUp();
    // The folders goBack would pass through that still exist, the nearest first, and going to one
    // of them at once: 1 is the same as goBack.
    Q_INVOKABLE QStringList backFolders() const;
    Q_INVOKABLE void goBackBy(int steps);
    // Opens what the user typed or pasted: a folder or file, absolute or relative to the
    // directory, with ~, quotes and file:// URLs understood. Returns why it cannot be opened,
    // or an empty string if it was.
    Q_INVOKABLE QString openTyped(const QString& text);
    // Scans the directory again, keeping the current image and selection by name. If the
    // current image is gone, the one that took its place becomes current. Changes on disk also
    // do this by themselves where the file system reports them.
    Q_INVOKABLE void refresh();

    // The files with the rest of each photo after its picture: the RAW beside a JPEG, and sidecars.
    // As the last scan found them, so that what is asked about is what is then acted on. The jobs
    // below take the files they are given; only rename looks for the rest itself.
    Q_INVOKABLE QStringList photoFiles(const QStringList& paths) const;
    // Whether any of the photos has both a RAW and a JPEG.
    Q_INVOKABLE bool hasRawAndJpeg(const QStringList& paths) const;
    // Only the RAWs of the photos, or only the other pictures, each with the sidecars named after it
    // in full; those of the photo as a whole are left out. With onlyFromPairs, photos that do not
    // have both are passed over, so that removing one part never removes a photo.
    Q_INVOKABLE QStringList photoPart(const QStringList& paths, bool raw, bool onlyFromPairs) const;

    // File jobs run in the background and end with operationFinished. The folder is scanned
    // afterwards, and new files in it become the selection.
    Q_INVOKABLE void trash(const QStringList& paths);
    Q_INVOKABLE void deletePermanently(const QStringList& paths);  // the caller confirms first
    Q_INVOKABLE void copyTo(const QStringList& paths, const QString& folder, BrowseContext::Conflict conflict);
    Q_INVOKABLE void moveTo(const QStringList& paths, const QString& folder, BrowseContext::Conflict conflict);
    Q_INVOKABLE int conflictCount(const QStringList& paths, const QString& folder) const;
    // These return why the name cannot be used, or an empty string if the job has started.
    Q_INVOKABLE QString rename(const QString& path, const QString& newName);
    // Why a new file of that name cannot be made in the folder, or empty.
    Q_INVOKABLE QString newFileProblem(const QString& folder, const QString& name) const;
    Q_INVOKABLE QString createFolder(const QString& parent, const QString& name);
    Q_INVOKABLE void trashFolder(const QString& path);
    // Whether every path names a JPEG file, judging by the extension. False for none.
    Q_INVOKABLE bool allJpeg(const QStringList& paths) const;
    // Changes the files in place; the caller confirms first.
    Q_INVOKABLE void editJpegs(const QStringList& paths, BrowseContext::JpegOperation operation, bool trimEdges,
                               bool keepOriginals = false);
    Q_INVOKABLE void convertToJxl(const QStringList& paths, bool trashOriginals);
    Q_INVOKABLE bool canEditMetadata(const QStringList& paths) const;
    // Reads the files once, in a file job, and shows the edit the settings give.
    Q_INVOKABLE void previewMetadataEdit(const QStringList& paths, int page, MetadataAction action, const QVariantMap& options);
    // New settings for the files already read: recomputed at once, without reading them again.
    Q_INVOKABLE void updateMetadataPreview(const QVariantMap& options);
    // With keepOriginals, each file as it was stays beside it, as photo.jpg_original.
    Q_INVOKABLE void applyMetadataEdit(bool keepOriginals = false);
    // Forgets the files read and the tracks added.
    Q_INVOKABLE void clearMetadataPreview();
    // Adds a GPX file's recording to the track that AddLocation places the photos on, read in a
    // file job; the files already read are matched again when it is in.
    Q_INVOKABLE void addMetadataTrack(const QString& path);
    // The track added so far, for a TrackView; empty before one.
    Q_INVOKABLE QVariant metadataTrack() const;
    // The zones the time fields suggest (timeZoneChoices in metadata_jobs.h): the names, and
    // the same with their country, as shown and matched. In the same order.
    Q_INVOKABLE QStringList timeZoneNames() const;
    Q_INVOKABLE QStringList timeZoneLabels() const;
    // "jpeg", "png", "tiff", "webp", "avif" or "jxl" for a file name to save as, or empty if
    // its extension names nothing this build can write.
    Q_INVOKABLE QString saveFormat(const QString& path) const;
    // One {label, extensions} per format this build can write, for the file chooser; the first
    // extension is the one a new name gets.
    Q_INVOKABLE QVariantList saveTypes() const;
    // Writes a page of an image to a file in the format of its extension; the options are
    // those saveImageAs takes. The new file becomes the current one.
    // The page of the source file, or the edited image from ImageView::editedImage if valid.
    // It waits for a job running. It becomes the current one only if the current one is still
    // that of the start and keepCurrent is not set.
    Q_INVOKABLE void saveAs(const QString& source, int page, const QString& target, const QVariantMap& options,
                            const QVariant& edited = {});
    // Writes a copy of each file into the folder, made if missing, by the rules batchRecipeFrom
    // takes and the options of saveAs. The files are {source, name}, as BatchPlan gives them.
    // Nothing is replaced, and the current image and the selection stay.
    Q_INVOKABLE void convert(const QVariantList& files, const QString& folder, const QVariantMap& recipe, const QVariantMap& options);
    // Whether a save running or waiting holds this edited image, just as it is.
    Q_INVOKABLE bool isSaving(const QVariant& edited) const;
    // The user moves on from an edited image being saved: if that fails, editedImageNotSaved says
    // that nothing else holds it.
    Q_INVOKABLE void leaveWhileSaving(const QVariant& edited);
    bool canConvertToJxl() const;
    static QStringList imageExtensions();
    Q_INVOKABLE void cancelJob();  // stops before the next file

    Q_INVOKABLE bool isFolder(const QString& path) const;
    // A thumbnail of a file in the directory could not be made, perhaps because the file is still
    // being written: scans again once it has changed and then been left alone for a while.
    Q_INVOKABLE void retryWhenChanged(const QString& name);

    // Saves the image on the clipboard as a new file in the directory.
    Q_INVOKABLE void pasteImage();

    Q_INVOKABLE QString pathFromUrl(const QUrl& url) const;
    Q_INVOKABLE QUrl urlFromPath(const QString& path) const;
    Q_INVOKABLE QString nativePath(const QString& path) const;
    Q_INVOKABLE QString dataSizeText(double bytes) const;  // "780 kB", "1.5 MB"

signals:
    void directoryChanged();
    void currentChanged();
    void filesChanged();
    void filterChanged();
    void selectionChanged();
    void sortChanged();
    void showHiddenFoldersChanged();
    void joinRawAndJpegChanged();
    void jobChanged();
    void historyChanged();
    void summaryChanged();
    // The last image of the directory went away (not hidden by the filter).
    void emptied();
    void operationFinished(const QStringList& problems);
    // Files of photos just copied or moved that were not among those given, and stayed where they
    // are. Comes after operationFinished.
    void filesLeftBehind(const QStringList& paths);
    // A folder from createFolder now exists. Comes just before its operationFinished.
    void folderCreated(const QString& path);
    // These files have new contents, so whatever shows them should load them again.
    void filesEdited(const QStringList& paths);
    void metadataPreviewReady(const QVariantList& rows, int changedCount);
    // The tracks added: a line on what they hold, and what could not be read, one per line.
    void metadataTrackChanged(const QString& summary, const QString& problems);
    // An edited image from saveAs was written.
    void editedImageSaved(const QVariant& edited);
    // It was not, because of the problem, or because the save was stopped if there is none. Comes
    // before operationFinished, which tells the same problem.
    void editedImageNotSaved(const QVariant& edited, const QString& source, const QString& problem, bool left);
    void keepCurrentChanged();
    // So many copies from convert were written. Comes before operationFinished.
    void converted(int count, const QString& folder);

private:
    void showMetadataPreview();  // proposes from the kept rows and settings, and emits them
    void emitMetadataTrack();

    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

}  // namespace iv
