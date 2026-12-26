#include "ui/files/batch_plan.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHash>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "core/background/thumbnail_cache.h"
#include "core/background/work_queue.h"
#include "core/util/output_names.h"
#include "ui/browse/thumbnail_provider.h"

namespace iv {

namespace {

constexpr int kReadPriority = 5;

// As Windows and macOS compare names, for every letter.
std::string nameKey(std::string_view name) {
    return QString::fromUtf8(name).normalized(QString::NormalizationForm_C).toCaseFolded().toStdString();
}

QString problemText(NameProblem problem) {
    switch (problem) {
    case NameProblem::None: return {};
    case NameProblem::Shared: return QObject::tr("Another photo gets the same name");
    case NameProblem::Exists: return QObject::tr("There is a file of this name in the folder");
    case NameProblem::Original: return QObject::tr("This is one of the originals");
    case NameProblem::NoTime: return QObject::tr("Its date cannot be read");
    case NameProblem::Unusable: return QObject::tr("Windows cannot use this name");
    }
    return {};
}

struct Photo {
    QString path;
    QString time;  // as NamedSource has it
    bool fileTime = false;
};

struct Folder {
    bool exists = false;
    bool isFile = false;
    std::vector<std::string> names;
    std::vector<std::string> originals;  // of the photos, those that are in it
};

Folder listFolder(const QString& path, const QStringList& photos, const std::stop_token& stop) {
    Folder folder;
    const QFileInfo info(path);
    folder.exists = info.isDir();
    folder.isFile = info.exists() && !info.isDir();
    if (!folder.exists) {
        return folder;
    }
    for (const QString& name : QDir(path).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::Unsorted)) {
        folder.names.push_back(name.toStdString());
    }
    const QString canonical = info.canonicalFilePath();
    QHash<QString, bool> same;  // by the folder of the photo
    for (const QString& photo : photos) {
        if (stop.stop_requested()) {
            break;
        }
        const QFileInfo file(photo);
        auto found = same.find(file.path());
        if (found == same.end()) {
            found = same.insert(file.path(), file.canonicalPath() == canonical);
        }
        if (*found) {
            folder.originals.push_back(file.fileName().toStdString());
        }
    }
    return folder;
}

}  // namespace

struct BatchPlan::Impl {
    QString folder;
    NamingRule rule;
    QString extension = QStringLiteral("jpg");

    std::vector<Photo> photos;
    std::vector<OutputName> names;  // none while they cannot be worked out
    bool timesKnown = false;        // or being read
    bool readingTimes = false;
    bool readingFolder = false;
    QString listed;  // the folder in full, as last read or being read
    Folder content;
    QString problem;
    int clashes = 0;

    WorkQueue& queue = WorkQueue::global();
    WorkQueue::GroupId times = queue.createGroup();
    WorkQueue::GroupId listing = queue.createGroup();
    std::uint64_t timesGeneration = 0;
    std::uint64_t listingGeneration = 0;

    QStringList paths() const {
        QStringList result;
        for (const Photo& photo : photos) {
            result << photo.path;
        }
        return result;
    }

    QString outputFolder() const {
        if (photos.empty()) {
            return {};
        }
        QString path = QDir::fromNativeSeparators(folder.trimmed());
        if (path == QLatin1String("~") || path.startsWith(QLatin1String("~/"))) {
            path = QDir::homePath() + path.mid(1);
        }
        return QDir::cleanPath(QDir(QFileInfo(photos.front().path).path()).absoluteFilePath(path));
    }
};

BatchPlan::BatchPlan(QObject* parent) : QAbstractListModel(parent), m_impl(std::make_unique<Impl>()) {}

BatchPlan::~BatchPlan() {
    // A running task posts its result to this object, so it must finish first.
    for (const auto group : {m_impl->times, m_impl->listing}) {
        m_impl->queue.cancelGroup(group);
        m_impl->queue.waitGroup(group);
    }
}

int BatchPlan::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_impl->photos.size());
}

QVariant BatchPlan::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= rowCount()) {
        return {};
    }
    const auto row = static_cast<std::size_t>(index.row());
    const Photo& photo = m_impl->photos[row];
    const OutputName* name = row < m_impl->names.size() ? &m_impl->names[row] : nullptr;
    switch (role) {
    case NameRole: return QFileInfo(photo.path).fileName();
    case ThumbnailRole: return ThumbnailProvider::urlForPath(photo.path, QFileInfo(photo.path).lastModified().toMSecsSinceEpoch());
    case NewNameRole: return name ? QString::fromStdString(name->name) : QString();
    case ProblemRole: return name ? problemText(name->problem) : QString();
    case FileTimeRole: return name && photo.fileTime && patternUsesTime(m_impl->rule.pattern);
    default: return {};
    }
}

QHash<int, QByteArray> BatchPlan::roleNames() const {
    return {{NameRole, "name"}, {ThumbnailRole, "thumbnail"}, {NewNameRole, "newName"}, {ProblemRole, "problem"}, {FileTimeRole, "fileTime"}};
}

void BatchPlan::start(const QStringList& paths) {
    Impl& d = *m_impl;
    d.queue.cancelGroup(d.times);
    ++d.timesGeneration;
    beginResetModel();
    d.photos.clear();
    d.names.clear();
    for (const QString& path : paths) {
        d.photos.push_back({path, {}, false});
    }
    d.timesKnown = false;
    d.readingTimes = false;
    d.listed.clear();  // read again, as files may have come and gone
    endResetModel();
    update();
}

QVariantList BatchPlan::files() const {
    QVariantList files;
    if (ready()) {
        for (std::size_t i = 0; i < m_impl->photos.size(); ++i) {
            files << QVariantMap{{QStringLiteral("source"), m_impl->photos[i].path},
                                 {QStringLiteral("name"), QString::fromStdString(m_impl->names[i].name)}};
        }
    }
    return files;
}

QStringList BatchPlan::parts() {
    QStringList parts;
    for (const std::string_view part : namingParts()) {
        parts << u'{' + QString::fromUtf8(part) + u'}';
    }
    return parts;
}

void BatchPlan::readTimes() {
    Impl& d = *m_impl;
    d.timesKnown = true;
    d.readingTimes = true;
    d.queue.submit(d.times, kReadPriority, [this, generation = d.timesGeneration, paths = d.paths()](std::stop_token stop) {
        ThumbnailCache* const cache = ThumbnailProvider::diskCache();
        std::vector<Photo> photos;
        for (const QString& path : paths) {
            const QFileInfo info(path);
            const auto taken = cachedCaptureTime(cache, info.filesystemFilePath(), stop);
            if (stop.stop_requested()) {
                return;
            }
            Photo photo{path, taken ? QString::fromStdString(*taken) : QString(), false};
            if (photo.time.isEmpty()) {
                photo.time = info.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
                photo.fileTime = true;
            }
            photos.push_back(std::move(photo));
        }
        QMetaObject::invokeMethod(this, [this, generation, photos = std::move(photos)]() mutable {
            if (generation == m_impl->timesGeneration) {
                m_impl->photos = std::move(photos);
                m_impl->readingTimes = false;
                update();
            }
        });
    });
}

void BatchPlan::readFolder() {
    Impl& d = *m_impl;
    d.listed = d.outputFolder();
    d.readingFolder = true;
    d.content = {};
    d.queue.cancelGroup(d.listing);
    d.queue.submit(d.listing, kReadPriority, [this, generation = ++d.listingGeneration, path = d.listed, paths = d.paths()](std::stop_token stop) {
        Folder folder = listFolder(path, paths, stop);
        if (stop.stop_requested()) {
            return;
        }
        QMetaObject::invokeMethod(this, [this, generation, folder = std::move(folder)]() mutable {
            if (generation == m_impl->listingGeneration) {
                m_impl->content = std::move(folder);
                m_impl->readingFolder = false;
                update();
            }
        });
    });
}

// Works out the names from what is known, and has read what is not.
void BatchPlan::update() {
    Impl& d = *m_impl;
    d.names.clear();
    d.clashes = 0;
    d.problem.clear();
    if (!d.photos.empty()) {
        const bool usesTime = patternUsesTime(d.rule.pattern);
        if (usesTime && !d.timesKnown) {
            readTimes();
        }
        if (d.listed != d.outputFolder()) {
            readFolder();
        }
        if (const auto wrong = patternProblem(d.rule.pattern)) {
            d.problem = QString::fromStdString(*wrong);
        } else if (d.content.isFile) {
            d.problem = tr("The folder cannot be made, as there is a file of its name.");
        }
        if (d.problem.isEmpty() && !(usesTime && d.readingTimes)) {
            std::vector<NamedSource> sources;
            for (const Photo& photo : d.photos) {
                sources.push_back({QFileInfo(photo.path).completeBaseName().toStdString(), photo.time.toStdString(), d.extension.toStdString()});
            }
            d.names = outputNames(sources, d.rule, d.content.names, d.content.originals, nameKey);
            d.clashes = static_cast<int>(std::ranges::count_if(d.names, [](const OutputName& name) { return name.problem != NameProblem::None; }));
        }
        emit dataChanged(index(0), index(rowCount() - 1), {NewNameRole, ProblemRole, FileTimeRole});
    }
    emit planChanged();
}

void BatchPlan::settingChanged() {
    emit settingsChanged();
    update();
}

QString BatchPlan::folder() const { return m_impl->folder; }

void BatchPlan::setFolder(const QString& folder) {
    if (folder != m_impl->folder) {
        m_impl->folder = folder;
        settingChanged();
    }
}

QString BatchPlan::pattern() const { return QString::fromStdString(m_impl->rule.pattern); }

void BatchPlan::setPattern(const QString& pattern) {
    if (std::string text = pattern.toStdString(); text != m_impl->rule.pattern) {
        m_impl->rule.pattern = std::move(text);
        settingChanged();
    }
}

int BatchPlan::counterStart() const { return m_impl->rule.counterStart; }

void BatchPlan::setCounterStart(int start) {
    if (start != m_impl->rule.counterStart) {
        m_impl->rule.counterStart = start;
        settingChanged();
    }
}

int BatchPlan::counterDigits() const { return m_impl->rule.counterDigits; }

void BatchPlan::setCounterDigits(int digits) {
    if (digits != m_impl->rule.counterDigits) {
        m_impl->rule.counterDigits = digits;
        settingChanged();
    }
}

bool BatchPlan::numberTaken() const { return m_impl->rule.numberTaken; }

void BatchPlan::setNumberTaken(bool number) {
    if (number != m_impl->rule.numberTaken) {
        m_impl->rule.numberTaken = number;
        settingChanged();
    }
}

QString BatchPlan::extension() const { return m_impl->extension; }

void BatchPlan::setExtension(const QString& extension) {
    if (extension != m_impl->extension) {
        m_impl->extension = extension;
        settingChanged();
    }
}

QString BatchPlan::outputFolder() const { return m_impl->outputFolder(); }

bool BatchPlan::newFolder() const { return count() > 0 && !m_impl->readingFolder && !m_impl->content.exists && !m_impl->content.isFile; }

int BatchPlan::clashes() const { return m_impl->clashes; }

bool BatchPlan::usesCounter() const { return m_impl->rule.pattern.find("{counter}") != std::string::npos; }

bool BatchPlan::mayHavePages() const {
    return std::ranges::any_of(m_impl->photos, [](const Photo& photo) {
        return photo.path.endsWith(QLatin1String(".tif"), Qt::CaseInsensitive) || photo.path.endsWith(QLatin1String(".tiff"), Qt::CaseInsensitive);
    });
}

QString BatchPlan::problem() const { return m_impl->problem; }

QString BatchPlan::status() const {
    const Impl& d = *m_impl;
    if (!d.problem.isEmpty() || d.photos.empty()) {
        return d.problem;
    }
    if (d.names.empty()) {
        return tr("Reading the dates…");
    }
    if (d.clashes > 0) {
        return count() == 1 ? tr("The name cannot be used") : tr("%1 of %2 names cannot be used").arg(d.clashes).arg(count());
    }
    return count() == 1 ? tr("1 photo") : tr("%1 photos").arg(count());
}

bool BatchPlan::ready() const {
    const Impl& d = *m_impl;
    return !d.photos.empty() && d.names.size() == d.photos.size() && !d.readingFolder && d.problem.isEmpty() && d.clashes == 0;
}

}  // namespace iv
