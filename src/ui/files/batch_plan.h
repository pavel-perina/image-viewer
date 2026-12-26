#pragma once

#include <QAbstractListModel>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <memory>

namespace iv {

// What a batch would write, shown before anything is: a row for each photo with its new name, and
// what is wrong with it. The names follow every setting at once; the dates of the photos and what
// is in the folder are read in the background.
class BatchPlan : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    // Absolute, from ~, or relative to the folder of the originals.
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY settingsChanged)
    Q_PROPERTY(QString pattern READ pattern WRITE setPattern NOTIFY settingsChanged)  // see NamingRule
    Q_PROPERTY(int counterStart READ counterStart WRITE setCounterStart NOTIFY settingsChanged)
    Q_PROPERTY(int counterDigits READ counterDigits WRITE setCounterDigits NOTIFY settingsChanged)
    Q_PROPERTY(bool numberTaken READ numberTaken WRITE setNumberTaken NOTIFY settingsChanged)
    Q_PROPERTY(QString extension READ extension WRITE setExtension NOTIFY settingsChanged)  // without the dot

    Q_PROPERTY(QString outputFolder READ outputFolder NOTIFY planChanged)  // in full
    Q_PROPERTY(bool newFolder READ newFolder NOTIFY planChanged)           // it will be made
    Q_PROPERTY(int count READ count NOTIFY planChanged)
    Q_PROPERTY(int clashes READ clashes NOTIFY planChanged)  // rows with a problem
    Q_PROPERTY(bool usesCounter READ usesCounter NOTIFY planChanged)
    // Some of the photos are of a kind that may hold several pages, of which the first is taken.
    Q_PROPERTY(bool mayHavePages READ mayHavePages NOTIFY planChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY planChanged)  // of the pattern or the folder
    Q_PROPERTY(QString status READ status NOTIFY planChanged)    // one line on all of it
    Q_PROPERTY(bool ready READ ready NOTIFY planChanged)         // everything is known and nothing wrong

public:
    // fileTime: whether the date in the name is the file's, as the photo has none.
    enum Role { NameRole = Qt::UserRole + 1, ThumbnailRole, NewNameRole, ProblemRole, FileTimeRole };

    explicit BatchPlan(QObject* parent = nullptr);
    ~BatchPlan() override;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // The photos, in the order of the counter. None to forget them.
    Q_INVOKABLE void start(const QStringList& paths);
    // One {source, name} for each photo, for BrowseContext::convert. Empty unless ready.
    Q_INVOKABLE QVariantList files() const;
    // The parts a pattern may use, with their braces.
    Q_INVOKABLE static QStringList parts();

    QString folder() const;
    void setFolder(const QString& folder);
    QString pattern() const;
    void setPattern(const QString& pattern);
    int counterStart() const;
    void setCounterStart(int start);
    int counterDigits() const;
    void setCounterDigits(int digits);
    bool numberTaken() const;
    void setNumberTaken(bool number);
    QString extension() const;
    void setExtension(const QString& extension);

    QString outputFolder() const;
    bool newFolder() const;
    int count() const { return rowCount(); }
    int clashes() const;
    bool usesCounter() const;
    bool mayHavePages() const;
    QString problem() const;
    QString status() const;
    bool ready() const;

signals:
    void settingsChanged();
    void planChanged();

private:
    void settingChanged();
    void readTimes();
    void readFolder();
    void update();

    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

}  // namespace iv
