#include "ui/browse/browse_context.h"
#include "ui/browse/browse_context_p.h"

#include <QCollator>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QList>
#include <QSet>
#include <QStringList>
#include <QTimeZone>
#include <QVariantMap>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <ranges>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

#include "core/metadata/image_details.h"
#include "core/background/thumbnail.h"
#include "core/background/thumbnail_cache.h"
#include "ui/viewer/color_settings.h"
#include "kit/search/fuzzy_marks.h"
#include "ui/browse/hidden_folders.h"
#include "ui/files/file_operations.h"
#include "ui/browse/thumbnail_provider.h"

namespace iv {

namespace {

constexpr int kScanPriority = 100;
constexpr int kRefreshDelayMs = 200;  // copying many files changes the directory many times
constexpr int kRetryDelayMs = 5000;   // a program writing a file may pause, and nothing is in a hurry
constexpr qsizetype kMaxWatchedFiles = 100;  // a folder may be full of damaged files

struct Listing {
    QList<FileEntry> entries;
    int notShown = 0;  // files that are no picture and belong to none, such as videos; hidden ones are left out
};

// One entry per photo: the picture shown, and the names of what belongs to it.
Listing listDirectory(const QString& directory, bool joinRawAndJpeg) {
    const QFileInfoList infos = QDir(directory).entryInfoList(QDir::Files);
    std::vector<std::string> names;
    names.reserve(static_cast<std::size_t>(infos.size()));
    for (const QFileInfo& info : infos) {
        names.push_back(info.fileName().toStdString());
    }
    Listing listing;
    listing.notShown = static_cast<int>(infos.size());
    for (const FileGroup& group : groupFiles(names, photoGrouping(joinRawAndJpeg))) {
        const QFileInfo& info = infos[static_cast<qsizetype>(group.pictures.front())];
        FileEntry entry{info.fileName(), info.size(), info.lastModified(QTimeZone::UTC).toMSecsSinceEpoch()};
        const auto add = [&](std::size_t file) {
            const QFileInfo& other = infos[static_cast<qsizetype>(file)];
            entry.others << other.fileName();
            entry.othersSize += other.size();
        };
        for (const std::size_t picture : group.pictures | std::views::drop(1)) {
            add(picture);
        }
        for (const FileGroup::Companion& companion : group.companions) {
            add(companion.file);
        }
        listing.notShown -= 1 + static_cast<int>(entry.others.size());
        listing.entries.append(entry);
    }
    return listing;
}

// The time sorted by: when the photo was taken, as the camera's clock said, or else when the file
// was modified, as this computer's says. Clocks are not turned into one zone, as most cameras
// do not write theirs, while phones do, and a trip's photos would come apart.
QString timeOf(const FileEntry& entry) {
    return entry.taken && !entry.taken->isEmpty()
               ? *entry.taken
               : QDateTime::fromMSecsSinceEpoch(entry.modified).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
}

// Fills in when the photos were taken, from the cache alone or also from the files. False if some
// are missing still.
bool readTimes(const QString& directory, QList<FileEntry>& entries, bool fromFiles, const std::stop_token& stop) {
    ThumbnailCache* cache = ThumbnailProvider::diskCache();
    bool complete = true;
    for (FileEntry& entry : entries) {
        if (stop.stop_requested()) {
            return false;
        }
        if (entry.taken) {
            continue;
        }
        const QFileInfo info(QDir(directory).filePath(entry.name));
        const auto path = info.filesystemFilePath();
        std::optional<std::string> taken;
        if (fromFiles) {
            taken = cachedCaptureTime(cache, path, stop);
        } else if (cache) {
            std::error_code error;
            const auto modified = std::filesystem::last_write_time(path, error);
            if (!error) {
                taken = cache->captureTime(thumbnailCachePath(path), thumbnailCacheTime(modified), static_cast<std::uint64_t>(entry.size));
            }
        }
        if (taken) {
            entry.taken = QString::fromStdString(*taken);
        } else {
            complete = false;
        }
    }
    return complete;
}

void sortEntries(QList<FileEntry>& entries, BrowseContext::SortKey key, bool descending) {
    QHash<QString, QString> times;  // by name
    if (key == BrowseContext::SortByTaken) {
        for (const FileEntry& entry : std::as_const(entries)) {
            times.insert(entry.name, timeOf(entry));
        }
    }
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    const auto byName = [&](const FileEntry& a, const FileEntry& b) { return collator.compare(a.name, b.name) < 0; };
    const auto suffix = [](const FileEntry& entry) { return entry.name.mid(entry.name.lastIndexOf(QLatin1Char('.')) + 1).toLower(); };
    std::ranges::sort(entries, [&](const FileEntry& a, const FileEntry& b) {
        switch (key) {
        case BrowseContext::SortByDate:
            if (a.modified != b.modified) {
                return a.modified < b.modified;
            }
            break;
        case BrowseContext::SortByTaken:
            if (const int order = times.value(a.name).compare(times.value(b.name)); order != 0) {
                return order < 0;
            }
            break;
        case BrowseContext::SortBySize:
            if (a.size != b.size) {
                return a.size < b.size;
            }
            break;
        case BrowseContext::SortByType: {
            const int order = suffix(a).compare(suffix(b));
            if (order != 0) {
                return order < 0;
            }
            break;
        }
        case BrowseContext::SortByName:
            break;
        }
        return byName(a, b);
    });
    if (descending) {
        std::ranges::reverse(entries);
    }
}

}  // namespace

void BrowseContext::Impl::selectOnly(BrowseContext* owner, int index) {
    std::vector<char> selected(rowCount(), 0);
    if (index >= 0) {
        selected[static_cast<std::size_t>(index)] = 1;
    }
    anchor = index;
    apply(owner, selected);
}

void BrowseContext::Impl::apply(BrowseContext* owner, const std::vector<char>& selected) {
    if (files.setSelected(selected)) {
        emit owner->selectionChanged();
    }
}

void BrowseContext::Impl::moveCurrent(BrowseContext* owner, int index) {
    if (index != currentIndex) {
        currentIndex = index;
        currentName = files.name(index);
        emit owner->currentChanged();
    }
}

std::vector<char> BrowseContext::Impl::withRange(std::vector<char> base, int index) const {
    const int start = anchor >= 0 ? anchor : index;
    for (int row = std::min(start, index); row <= std::max(start, index); ++row) {
        base[static_cast<std::size_t>(row)] = 1;
    }
    return base;
}

void BrowseContext::Impl::open(BrowseContext* owner, const QString& path) {
    const QFileInfo info(path);
    const bool isDirectory = info.isDir();
    const QString newDirectory = isDirectory ? info.absoluteFilePath() : info.absolutePath();

    if (!directory.isEmpty()) {
        watcher.removePath(directory);
    }
    if (const QStringList failed = watcher.files(); !failed.isEmpty()) {
        watcher.removePaths(failed);
    }
    refreshTimer.stop();
    retryTimer.stop();
    directory = newDirectory;
    watcher.addPath(directory);
    files.reset(directory, {});
    allEntries.clear();
    if (!filter.isEmpty()) {
        filter.clear();  // it is for the folder it was typed in
        emit owner->filterChanged();
    }
    currentIndex = -1;
    anchor = -1;
    subfolderCount = 0;
    notShownCount = 0;
    // A file shows immediately; the rest of the directory arrives when the scan finishes.
    currentName = isDirectory ? QString() : info.fileName();
    emit owner->directoryChanged();
    emit owner->filesChanged();
    emit owner->currentChanged();
    emit owner->selectionChanged();

    scan(owner);
}

void BrowseContext::Impl::travel(BrowseContext* owner, QList<HistoryEntry>& from, QList<HistoryEntry>& to, int steps) {
    QList<HistoryEntry> passed;
    while (!from.isEmpty()) {
        const HistoryEntry entry = from.takeLast();
        if (!QFileInfo(entry.directory).isDir()) {
            continue;
        }
        if (--steps > 0 && !from.isEmpty()) {
            passed.append(entry);
            continue;
        }
        to.append({directory, currentName});
        to.append(passed);
        const QString file = QDir(entry.directory).filePath(entry.currentName);
        open(owner, !entry.currentName.isEmpty() && QFileInfo::exists(file) ? file : entry.directory);
        break;
    }
    emit owner->historyChanged();
}

void BrowseContext::Impl::scan(BrowseContext* owner, const QStringList& toSelect) {
    queue.cancelGroup(group);
    const std::uint64_t generation = ++scanGeneration;
    queue.submit(group, kScanPriority, [owner, this, generation, toSelect, dir = directory, key = sortKey, down = sortDescending,
                                        hidden = showHiddenFolders, join = joinRawAndJpeg, empty = allEntries.isEmpty()](std::stop_token stop) {
        // Not a structured binding, which MSVC cannot capture in the lambda within a lambda below.
        Listing listing = listDirectory(dir, join);
        QList<FileEntry>& entries = listing.entries;
        const int subfolders = static_cast<int>(QDir(dir).entryList(subfolderFilters(hidden)).size());
        const auto show = [&](const QStringList& select) {
            sortEntries(entries, key, down);
            QMetaObject::invokeMethod(owner, [owner, this, generation, select, subfolders, others = listing.notShown, entries = listing.entries] {
                if (generation == scanGeneration) {
                    subfolderCount = subfolders;
                    notShownCount = others;
                    applyScan(owner, entries, select);
                    emit owner->summaryChanged();  // the folders can change on their own
                }
            });
        };
        if (key == SortByTaken && !readTimes(dir, entries, false, stop)) {
            // Reading the photos may take a while the first time. A folder just opened is shown
            // meanwhile, by what is known; one shown already keeps its order. Either way the
            // rows move once, when every time is known.
            if (empty) {
                show(toSelect);
            }
            readTimes(dir, entries, true, stop);
            if (stop.stop_requested()) {
                return;
            }
            show(empty ? QStringList() : toSelect);
            return;
        }
        show(toSelect);
    });
}

int BrowseContext::Impl::applyScan(BrowseContext* owner, const QList<FileEntry>& scanned, const QStringList& toSelect) {
    allEntries = scanned;
    QStringList names;
    names.reserve(scanned.size());
    for (const FileEntry& entry : scanned) {
        names.append(entry.name);
    }
    const FilteredNames kept = filterNames(filter, names);
    QList<FileEntry> entries;
    entries.reserve(static_cast<qsizetype>(kept.rows.size()));
    QHash<QString, QString> marks;
    for (std::size_t i = 0; i < kept.rows.size(); ++i) {
        const FileEntry& entry = scanned[kept.rows[i]];
        entries.append(entry);
        if (!kept.marked[static_cast<qsizetype>(i)].isEmpty()) {
            marks.insert(entry.name, kept.marked[static_cast<qsizetype>(i)]);
        }
    }

    const int previousIndex = currentIndex;
    const QString previousName = currentName;
    const bool hadFiles = rowCount() > 0;
    const bool hadSelection = owner->selectedCount() > 0;
    const QString anchorName = anchor >= 0 ? files.name(anchor) : QString();

    const bool changed = files.update(entries);
    files.setMarks(marks);

    const int rows = static_cast<int>(rowCount());
    const auto selectable = [&] {
        QStringList present;
        for (const QString& name : toSelect) {
            if (files.find(name) >= 0) {
                present << name;
            }
        }
        return present;
    }();

    if (!selectable.isEmpty()) {
        currentName = selectable.front();
    } else if (currentName.isEmpty()) {
        currentName = rows > 0 ? files.name(0) : QString();
    } else if (previousIndex >= 0 && files.find(currentName) < 0) {
        // It is gone, so the next one has moved into its place.
        currentName = rows > 0 ? files.name(std::min(previousIndex, rows - 1)) : QString();
    }
    currentIndex = files.find(currentName);
    anchor = anchorName.isEmpty() ? -1 : files.find(anchorName);

    if (changed || !hadFiles) {
        emit owner->filesChanged();
    }
    if (currentIndex != previousIndex || currentName != previousName || !hadFiles) {
        emit owner->currentChanged();
    }

    if (!selectable.isEmpty()) {
        std::vector<char> selected(rowCount(), 0);
        for (const QString& name : selectable) {
            selected[static_cast<std::size_t>(files.find(name))] = 1;
        }
        anchor = currentIndex;
        apply(owner, selected);
    } else if (!hadFiles || (hadSelection && owner->selectedCount() == 0)) {
        selectOnly(owner, currentIndex);
    }
    if (changed) {
        emit owner->selectionChanged();  // the rows may have moved under it
    }

    if (hadFiles && rows == 0 && allEntries.isEmpty()) {
        emit owner->emptied();
    }
    return kept.best < 0 ? -1 : files.find(entries[kept.best].name);
}

void BrowseContext::Impl::startJob(BrowseContext* owner, const QString& name, int total, FileJobRunner::Work work, Done done, bool wait) {
    auto finished = [owner, this, done = std::move(done)](const FileJobResult& result) {
        if (done) {
            done(result);
        } else {
            QStringList toSelect;
            for (const QString& path : result.created) {
                const QFileInfo info(path);
                if (info.dir() == QDir(directory)) {
                    toSelect << info.fileName();
                }
            }
            scan(owner, toSelect);
        }
        emit owner->operationFinished(result.problems);
        if (!result.created.isEmpty() && !result.leftBehind.isEmpty()) {
            emit owner->filesLeftBehind(result.leftBehind);
        }
    };
    if (wait) {
        jobs.startOrWait(name, total, std::move(work), std::move(finished));
    } else {
        jobs.start(name, total, std::move(work), std::move(finished));
    }
}


BrowseContext::BrowseContext(QObject* parent) : QObject(parent), m_impl(std::make_unique<Impl>(this)) {
    connect(ColorSettings::instance(), &ColorSettings::changed, this, [this] { m_impl->files.thumbnailsChanged(); });
    m_impl->refreshTimer.setSingleShot(true);
    m_impl->refreshTimer.setInterval(kRefreshDelayMs);
    connect(&m_impl->refreshTimer, &QTimer::timeout, this, [this] { refresh(); });
    connect(&m_impl->watcher, &QFileSystemWatcher::directoryChanged, &m_impl->refreshTimer, qOverload<>(&QTimer::start));
    m_impl->retryTimer.setSingleShot(true);
    m_impl->retryTimer.setInterval(kRetryDelayMs);
    connect(&m_impl->retryTimer, &QTimer::timeout, this, [this] { refresh(); });
    connect(&m_impl->watcher, &QFileSystemWatcher::fileChanged, &m_impl->retryTimer, qOverload<>(&QTimer::start));
    connect(&m_impl->jobs, &FileJobRunner::changed, this, &BrowseContext::jobChanged);
    connect(this, &BrowseContext::filesChanged, this, &BrowseContext::summaryChanged);
    connect(this, &BrowseContext::selectionChanged, this, &BrowseContext::summaryChanged);
}

BrowseContext::~BrowseContext() {
    // A running scan posts its result to this object, so it must finish first. The job runner
    // waits for its own.
    m_impl->queue.cancelGroup(m_impl->group);
    m_impl->queue.waitGroup(m_impl->group);
}

QString BrowseContext::directory() const { return m_impl->directory; }

QVariantList BrowseContext::breadcrumbs() const {
    QVariantList crumbs;
    if (m_impl->directory.isEmpty()) {
        return crumbs;
    }
    const auto addCrumb = [&](const QString& name, const QString& path) {
        crumbs.append(QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("path"), path}});
    };

    const QString clean = QDir::cleanPath(m_impl->directory);
    QString path = QDir(clean).isRoot() ? clean : clean.left(clean.indexOf(QLatin1Char('/')) + 1);
    addCrumb(path, path);
    for (const QString& part : clean.mid(path.size()).split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        path = QDir(path).filePath(part);
        addCrumb(part, path);
    }
    return crumbs;
}

QAbstractItemModel* BrowseContext::files() const { return &m_impl->files; }

QString BrowseContext::currentPath() const {
    return m_impl->currentName.isEmpty() ? QString() : QDir(m_impl->directory).filePath(m_impl->currentName);
}

QString BrowseContext::currentName() const { return m_impl->currentName; }
int BrowseContext::currentIndex() const { return m_impl->currentIndex; }
int BrowseContext::fileCount() const { return m_impl->files.rowCount(); }
QString BrowseContext::filter() const { return m_impl->filter; }
int BrowseContext::totalFileCount() const { return static_cast<int>(m_impl->allEntries.size()); }

void BrowseContext::setFilter(const QString& filter) {
    if (filter == m_impl->filter) {
        return;
    }
    m_impl->filter = filter;
    const int best = m_impl->applyScan(this, m_impl->allEntries, {});
    if (best >= 0) {
        setCurrentIndex(best);
    }
    emit filterChanged();
    emit summaryChanged();
}
bool BrowseContext::hasNext() const { return m_impl->currentIndex + 1 < fileCount(); }
bool BrowseContext::hasPrevious() const { return m_impl->currentIndex > 0; }

void BrowseContext::openPath(const QString& path) {
    const QFileInfo info(path);
    const QString target = info.isDir() ? info.absoluteFilePath() : info.absolutePath();
    if (!m_impl->directory.isEmpty() && target != m_impl->directory) {
        m_impl->backStack.append({m_impl->directory, m_impl->currentName});
        m_impl->forwardStack.clear();
        emit historyChanged();
    }
    m_impl->open(this, path);
}

bool BrowseContext::canGoBack() const { return !m_impl->backStack.isEmpty(); }
bool BrowseContext::canGoForward() const { return !m_impl->forwardStack.isEmpty(); }
bool BrowseContext::canGoUp() const { return !m_impl->directory.isEmpty() && !QDir(m_impl->directory).isRoot(); }

void BrowseContext::goBack() { m_impl->travel(this, m_impl->backStack, m_impl->forwardStack); }

QStringList BrowseContext::backFolders() const {
    QStringList folders;
    for (const HistoryEntry& entry : std::views::reverse(m_impl->backStack)) {
        if (QFileInfo(entry.directory).isDir()) {
            folders << entry.directory;
        }
    }
    return folders;
}

void BrowseContext::goBackBy(int steps) { m_impl->travel(this, m_impl->backStack, m_impl->forwardStack, steps); }
void BrowseContext::goForward() { m_impl->travel(this, m_impl->forwardStack, m_impl->backStack); }

void BrowseContext::goUp() {
    if (canGoUp()) {
        openPath(QFileInfo(m_impl->directory).absolutePath());
    }
}

QString BrowseContext::dataSizeText(double bytes) const {
    return QString::fromStdString(shortDataSize(bytes > 0 ? static_cast<std::uint64_t>(bytes) : 0));
}

QString BrowseContext::summary() const {
    if (m_impl->directory.isEmpty()) {
        return {};
    }
    const auto sizeText = [](qint64 bytes) { return QString::fromStdString(shortDataSize(static_cast<std::uint64_t>(bytes))); };
    const FileListModel& files = m_impl->files;
    qint64 total = 0;
    qint64 selectedBytes = 0;
    int selected = 0;
    for (int row = 0; row < files.rowCount(); ++row) {
        total += files.size(row);
        if (files.selected()[static_cast<std::size_t>(row)] != 0) {
            selectedBytes += files.size(row);
            ++selected;
        }
    }
    const int folders = m_impl->subfolderCount;
    const int all = totalFileCount();
    // Filtered: "12 of 311 files", the size of those shown.
    const QString count = m_impl->filter.isEmpty() ? QString::number(files.rowCount())
                                                   : tr("%1 of %2").arg(files.rowCount()).arg(all);
    const int counted = m_impl->filter.isEmpty() ? files.rowCount() : all;
    const int onDisk = files.photoFileCount();
    QString kind = counted == 1 ? tr("file") : tr("files");
    if (onDisk > files.rowCount()) {  // RAWs and sidecars are there too: "12 photos, 31 files"
        kind = (counted == 1 ? tr("photo, %1 files") : tr("photos, %1 files")).arg(onDisk);
    }
    QString text = tr("%1 %2  ·  %3 %4 (%5)")
                       .arg(folders)
                       .arg(folders == 1 ? tr("directory") : tr("directories"))
                       .arg(count)
                       .arg(kind, sizeText(total));
    // Else a card full of videos looks empty.
    if (const int others = m_impl->notShownCount; others > 0) {
        text += (others == 1 ? tr("  ·  %1 other file not shown") : tr("  ·  %1 other files not shown")).arg(others);
    }
    if (selected > 0) {
        text += tr("  ·  %1 selected (%2)").arg(selected).arg(sizeText(selectedBytes));
    }
    return text;
}

QString BrowseContext::openTyped(const QString& text) {
    QString typed = text.section(QLatin1Char('\n'), 0, 0).trimmed();
    if (typed.size() >= 2 && (typed.front() == QLatin1Char('"') || typed.front() == QLatin1Char('\'')) && typed.back() == typed.front()) {
        typed = typed.mid(1, typed.size() - 2);
    }
    if (typed.isEmpty()) {
        return tr("Enter a folder or file.");
    }
    if (typed.startsWith(QStringLiteral("file:"))) {
        const QUrl url(typed);
        if (!url.isLocalFile()) {
            return tr("Only local folders can be opened.");
        }
        typed = url.toLocalFile();
    } else if (typed.contains(QStringLiteral("://"))) {
        return tr("Only local folders can be opened.");
    }
    typed = QDir::fromNativeSeparators(typed);
    if (typed == QStringLiteral("~") || typed.startsWith(QStringLiteral("~/"))) {
        typed = QDir::homePath() + typed.mid(1);
    }
    const QFileInfo info(QDir(m_impl->directory).absoluteFilePath(typed));
    if (!info.exists()) {
        return tr("%1 does not exist.").arg(QDir::toNativeSeparators(info.absoluteFilePath()));
    }
    openPath(QDir::cleanPath(info.absoluteFilePath()));
    return {};
}

void BrowseContext::openUrl(const QUrl& url) { openPath(url.toLocalFile()); }

void BrowseContext::setCurrentIndex(int index) {
    if (index < 0 || index >= fileCount() || index == m_impl->currentIndex) {
        return;
    }
    m_impl->moveCurrent(this, index);
    m_impl->selectOnly(this, index);
}

bool BrowseContext::showKeepingSelection(const QString& path) {
    const QFileInfo file(path);
    if (QDir(file.absolutePath()) != QDir(m_impl->directory)) {
        return false;
    }
    const int index = m_impl->files.find(file.fileName());
    if (index < 0) {
        return false;
    }
    m_impl->moveCurrent(this, index);
    return true;
}

void BrowseContext::clickFile(int index, Qt::KeyboardModifiers modifiers) {
    if (index < 0 || index >= fileCount()) {
        return;
    }
    const bool ctrl = modifiers.testFlag(Qt::ControlModifier);
    const bool shift = modifiers.testFlag(Qt::ShiftModifier);
    if (shift) {
        m_impl->apply(this, m_impl->withRange(ctrl ? m_impl->files.selected() : std::vector<char>(m_impl->rowCount(), 0), index));
    } else if (ctrl) {
        std::vector<char> selected = m_impl->files.selected();
        char& row = selected[static_cast<std::size_t>(index)];
        row = row != 0 ? 0 : 1;
        m_impl->anchor = index;
        m_impl->apply(this, selected);
    } else {
        m_impl->selectOnly(this, index);
    }
    m_impl->moveCurrent(this, index);
}

void BrowseContext::extendSelectionTo(int index) {
    if (index < 0 || index >= fileCount()) {
        return;
    }
    if (m_impl->anchor < 0) {
        m_impl->anchor = m_impl->currentIndex;
    }
    m_impl->apply(this, m_impl->withRange(std::vector<char>(m_impl->rowCount(), 0), index));
    m_impl->moveCurrent(this, index);
}

void BrowseContext::selectAll() { m_impl->apply(this, std::vector<char>(m_impl->rowCount(), 1)); }

void BrowseContext::clearSelection() { m_impl->apply(this, std::vector<char>(m_impl->rowCount(), 0)); }

int BrowseContext::selectedCount() const {
    const auto& selected = m_impl->files.selected();
    return static_cast<int>(std::ranges::count_if(selected, [](char value) { return value != 0; }));
}

QStringList BrowseContext::selectedPaths() const {
    QStringList paths;
    const auto& selected = m_impl->files.selected();
    const QDir directory(m_impl->directory);
    for (std::size_t row = 0; row < selected.size(); ++row) {
        if (selected[row] != 0) {
            paths << directory.filePath(m_impl->files.name(static_cast<int>(row)));
        }
    }
    return paths;
}

QList<std::pair<QString, const FileEntry*>> BrowseContext::Impl::photosAt(const QStringList& paths) const {
    const QString folder = directory.endsWith(QLatin1Char('/')) ? directory : directory + QLatin1Char('/');  // "/" has one
    QSet<QString> names;
    for (const QString& path : paths) {
        if (path.startsWith(folder)) {
            names.insert(path.sliced(folder.size()));
        }
    }
    QHash<QString, const FileEntry*> found;
    for (const FileEntry& entry : allEntries) {
        if (names.contains(entry.name)) {
            found.insert(folder + entry.name, &entry);
        }
    }
    QList<std::pair<QString, const FileEntry*>> result;
    for (const QString& path : paths) {
        result.emplace_back(path, found.value(path));
    }
    return result;
}

QStringList BrowseContext::photoFiles(const QStringList& paths) const {
    const QDir directory(m_impl->directory);
    QStringList files;
    for (const auto& [path, entry] : m_impl->photosAt(paths)) {
        files << path;
        if (entry) {
            for (const QString& name : entry->others) {
                files << directory.filePath(name);
            }
        }
    }
    files.removeDuplicates();
    return files;
}

bool BrowseContext::hasRawAndJpeg(const QStringList& paths) const {
    return std::ranges::any_of(m_impl->photosAt(paths), [](const auto& photo) {
        const auto isRaw = [](const QString& name) { return isRawFileName(name.toStdString()); };
        return photo.second && !isRaw(photo.second->name) && std::ranges::any_of(photo.second->others, isRaw);
    });
}

QStringList BrowseContext::photoPart(const QStringList& paths, bool raw, bool onlyFromPairs) const {
    const QDir directory(m_impl->directory);
    QStringList files;
    for (const auto& [path, entry] : m_impl->photosAt(paths)) {
        if (!entry || (onlyFromPairs && !hasRawAndJpeg({path}))) {
            continue;
        }
        std::vector<std::string> names{entry->name.toStdString()};
        for (const QString& name : entry->others) {
            names.push_back(name.toStdString());
        }
        for (const FileGroup& group : groupFiles(names, photoGrouping())) {
            for (const std::size_t picture : group.pictures) {
                if (isRawFileName(names[picture]) != raw) {
                    continue;
                }
                files << directory.filePath(QString::fromStdString(names[picture]));
                for (const FileGroup::Companion& companion : group.companions) {
                    if (companion.picture == picture) {
                        files << directory.filePath(QString::fromStdString(names[companion.file]));
                    }
                }
            }
        }
    }
    return files;
}

void BrowseContext::next() {
    if (hasNext()) {
        setCurrentIndex(m_impl->currentIndex + 1);
    }
}

void BrowseContext::previous() {
    if (hasPrevious()) {
        setCurrentIndex(m_impl->currentIndex - 1);
    }
}

void BrowseContext::refresh() {
    if (!m_impl->directory.isEmpty()) {
        m_impl->scan(this);
    }
}

void BrowseContext::retryWhenChanged(const QString& name) {
    Impl& d = *m_impl;
    const auto entry = std::ranges::find(d.allEntries, name, &FileEntry::name);
    const QString path = QDir(d.directory).filePath(name);
    if (entry == d.allEntries.end() || d.watcher.files().contains(path) || d.watcher.files().size() >= kMaxWatchedFiles) {
        return;
    }
    d.watcher.addPath(path);
    // It may have changed between the scan and now, unseen.
    const QFileInfo info(path);
    if (info.lastModified().toMSecsSinceEpoch() != entry->modified || info.size() != entry->size) {
        d.retryTimer.start();
    }
}

BrowseContext::SortKey BrowseContext::sortKey() const { return m_impl->sortKey; }

void BrowseContext::setSortKey(SortKey key) {
    if (key != m_impl->sortKey) {
        m_impl->sortKey = key;
        emit sortChanged();
        refresh();
    }
}

bool BrowseContext::sortDescending() const { return m_impl->sortDescending; }

void BrowseContext::setSortDescending(bool descending) {
    if (descending != m_impl->sortDescending) {
        m_impl->sortDescending = descending;
        emit sortChanged();
        refresh();
    }
}

bool BrowseContext::showHiddenFolders() const { return m_impl->showHiddenFolders; }

void BrowseContext::setShowHiddenFolders(bool show) {
    if (show != m_impl->showHiddenFolders) {
        m_impl->showHiddenFolders = show;
        emit showHiddenFoldersChanged();
        refresh();
    }
}

bool BrowseContext::joinRawAndJpeg() const { return m_impl->joinRawAndJpeg; }

void BrowseContext::setJoinRawAndJpeg(bool join) {
    if (join != m_impl->joinRawAndJpeg) {
        m_impl->joinRawAndJpeg = join;
        emit joinRawAndJpegChanged();
        refresh();
    }
}

bool BrowseContext::busy() const { return m_impl->jobs.busy(); }
QString BrowseContext::jobName() const { return m_impl->jobs.name(); }
int BrowseContext::jobDone() const { return m_impl->jobs.done(); }
int BrowseContext::jobTotal() const { return m_impl->jobs.total(); }


bool BrowseContext::isFolder(const QString& path) const {
    return QFileInfo(path).isDir();
}


QString BrowseContext::nativePath(const QString& path) const { return QDir::toNativeSeparators(path); }

QString BrowseContext::pathFromUrl(const QUrl& url) const { return url.toLocalFile(); }
QUrl BrowseContext::urlFromPath(const QString& path) const { return QUrl::fromLocalFile(path); }

}  // namespace iv
