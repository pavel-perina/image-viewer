#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

namespace iv {

// The pictures being compared, two or more: a favourite, shown left of the line, and the candidate
// against it, right of it. The candidates are the rest, in the order given, and are stepped
// through in a ring. Knows nothing of views; the page shows what it says.
class CompareSet : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(QString favourite READ favourite NOTIFY changed)
    Q_PROPERTY(QString candidate READ candidate NOTIFY changed)
    Q_PROPERTY(int candidateNumber READ candidateNumber NOTIFY changed)  // from 1
    Q_PROPERTY(int candidateCount READ candidateCount NOTIFY changed)

public:
    explicit CompareSet(QObject* parent = nullptr);

    bool active() const { return !m_paths.isEmpty(); }
    QString favourite() const;
    QString candidate() const;
    int candidateNumber() const;
    int candidateCount() const { return active() ? static_cast<int>(m_paths.size()) - 1 : 0; }

    // Starts on the paths, repeats left out. The one shown is the first candidate and the first of
    // the others the favourite, so that the picture on screen stays where it is. False, and
    // nothing to compare, with fewer than two.
    Q_INVOKABLE bool start(const QStringList& paths, const QString& shown);
    Q_INVOKABLE void clear();
    // To the next candidate, or with -1 the previous one, round the ring.
    Q_INVOKABLE void step(int by);
    // The candidate is the better one: it becomes the favourite, and the favourite the candidate.
    Q_INVOKABLE void makeFavourite();
    // Leaves the candidate out, and the next one takes its place. Not the last candidate, as there
    // would be nothing to compare.
    Q_INVOKABLE void drop();

signals:
    void changed();

private:
    QStringList m_paths;
    qsizetype m_favourite = 0;
    qsizetype m_candidate = 0;
};

}  // namespace iv
