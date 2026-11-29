#include "kit/search/fuzzy_list_model.h"

#include <string>
#include <string_view>
#include <vector>

#include "core/util/fuzzy_match.h"
#include "kit/search/fuzzy_marks.h"

namespace iv {

FuzzyListModel::FuzzyListModel(QObject* parent) : QAbstractListModel(parent) {}

void FuzzyListModel::setItems(const QStringList& items) {
    if (items != m_items) {
        m_items = items;
        update();
        emit itemsChanged();
    }
}

void FuzzyListModel::setValues(const QStringList& values) {
    if (values != m_values) {
        m_values = values;  // the rows stay: values are neither shown nor matched
        emit valuesChanged();
    }
}

void FuzzyListModel::setFilter(const QString& filter) {
    if (filter != m_filter) {
        m_filter = filter;
        update();
        emit filterChanged();
    }
}

void FuzzyListModel::update() {
    const int before = static_cast<int>(m_rows.size());
    beginResetModel();
    const std::string query = m_filter.toStdString();
    std::vector<std::string> utf8;
    utf8.reserve(static_cast<std::size_t>(m_items.size()));
    for (const QString& item : m_items) {
        utf8.push_back(item.toStdString());
    }
    const std::vector<std::string_view> views(utf8.begin(), utf8.end());
    m_rows.clear();
    m_marked.clear();
    for (const std::size_t index : fuzzyRank(query, views)) {
        m_rows.append(static_cast<int>(index));
        const auto match = fuzzyMatch(query, views[index]);
        m_marked.append(markedText(m_items[static_cast<qsizetype>(index)], match ? match->runs() : std::vector<FuzzyRun>{}));
    }
    endResetModel();
    if (m_rows.size() != before) {
        emit countChanged();
    }
}

int FuzzyListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant FuzzyListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= m_rows.size()) {
        return {};
    }
    switch (role) {
    case TextRole:
    case Qt::DisplayRole:
        return m_items[m_rows[index.row()]];
    case MarkedRole:
        return m_marked[index.row()];
    default:
        return {};
    }
}

QHash<int, QByteArray> FuzzyListModel::roleNames() const {
    return {{TextRole, "text"}, {MarkedRole, "marked"}};
}

QString FuzzyListModel::textAt(int row) const {
    return row >= 0 && row < m_rows.size() ? m_items[m_rows[row]] : QString();
}

QString FuzzyListModel::valueAt(int row) const {
    if (row < 0 || row >= m_rows.size()) {
        return {};
    }
    const int item = m_rows[row];
    return m_values.size() == m_items.size() ? m_values[item] : m_items[item];
}

int FuzzyListModel::rowOf(const QString& text) const {
    for (qsizetype row = 0; row < m_rows.size(); ++row) {
        if (m_items[m_rows[row]] == text) {
            return static_cast<int>(row);
        }
    }
    return -1;
}

}  // namespace iv
