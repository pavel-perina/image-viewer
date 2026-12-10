#include "ui/viewer/compare_set.h"

#include <algorithm>
#include <utility>

namespace iv {

CompareSet::CompareSet(QObject* parent) : QObject(parent) {}

QString CompareSet::favourite() const { return active() ? m_paths[m_favourite] : QString(); }
QString CompareSet::candidate() const { return active() ? m_paths[m_candidate] : QString(); }

int CompareSet::candidateNumber() const {
    if (!active()) {
        return 0;
    }
    return static_cast<int>(m_candidate < m_favourite ? m_candidate + 1 : m_candidate);
}

bool CompareSet::start(const QStringList& paths, const QString& shown) {
    QStringList unique = paths;
    unique.removeDuplicates();
    unique.removeAll(QString());
    if (unique.size() < 2) {
        clear();
        return false;
    }
    m_paths = unique;
    m_candidate = std::max<qsizetype>(m_paths.indexOf(shown), 0);
    m_favourite = m_candidate == 0 ? 1 : 0;
    emit changed();
    return true;
}

void CompareSet::clear() {
    if (active()) {
        m_paths.clear();
        emit changed();
    }
}

void CompareSet::step(int by) {
    if (candidateCount() < 2 || by == 0) {
        return;
    }
    const qsizetype size = m_paths.size();
    const qsizetype direction = by > 0 ? 1 : size - 1;
    do {
        m_candidate = (m_candidate + direction) % size;
    } while (m_candidate == m_favourite);
    emit changed();
}

void CompareSet::makeFavourite() {
    if (active()) {
        std::swap(m_favourite, m_candidate);
        emit changed();
    }
}

void CompareSet::drop() {
    if (candidateCount() < 2) {
        return;
    }
    m_paths.removeAt(m_candidate);
    if (m_favourite > m_candidate) {
        --m_favourite;
    }
    // The one after takes its place, round the ring, passing over the favourite.
    if (m_candidate >= m_paths.size()) {
        m_candidate = 0;
    }
    if (m_candidate == m_favourite) {
        m_candidate = (m_candidate + 1) % m_paths.size();
    }
    emit changed();
}

}  // namespace iv
