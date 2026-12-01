/// @file chorestore.cpp
/// @brief The chores and their file.

#include "chorestore.h"

#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QLoggingCategory>
#include <QtCore/QSaveFile>

#include <utility>

Q_LOGGING_CATEGORY(lcStore, "chores.store")

ChoreStore::ChoreStore(QString path, QObject *parent)
    : QStandardItemModel(parent), m_path(std::move(path))
{
}

bool ChoreStore::load()
{
    clear();
    if (m_path.isEmpty() || !QFile::exists(m_path))
        return true;
    QFile file(m_path);
    if (!file.open(QIODevice::ReadOnly)) {
        qCWarning(lcStore) << "Cannot read" << m_path << file.errorString();
        return false;
    }
    const QJsonArray chores = QJsonDocument::fromJson(file.readAll()).array();
    for (const auto &value : chores) {
        const QJsonObject chore = value.toObject();
        append(chore.value(QStringLiteral("id")).toInt(),
               chore.value(QStringLiteral("title")).toString(),
               chore.value(QStringLiteral("done")).toBool());
    }
    qCInfo(lcStore) << "Loaded" << rowCount() << "chores from" << m_path;
    return true;
}

bool ChoreStore::save() const
{
    if (m_path.isEmpty())
        return true;
    QJsonArray chores;
    for (int row = 0; row < rowCount(); ++row) {
        const QStandardItem *chore = item(row);
        chores.append(QJsonObject{
                { QStringLiteral("id"), chore->data(IdRole).toInt() },
                { QStringLiteral("title"), chore->text() },
                { QStringLiteral("done"), chore->checkState() == Qt::Checked },
        });
    }
    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly)) {
        qCWarning(lcStore) << "Cannot write" << m_path << file.errorString();
        return false;
    }
    file.write(QJsonDocument(chores).toJson());
    return file.commit();
}

int ChoreStore::add(const QString &title)
{
    const int id = m_nextId++;
    append(id, title, false);
    qCInfo(lcStore) << "Added chore" << id << title;
    return id;
}

bool ChoreStore::remove(int id)
{
    const int row = rowOf(id);
    if (row < 0)
        return false;
    qCInfo(lcStore) << "Removed chore" << id << item(row)->text();
    return removeRow(row);
}

int ChoreStore::idAt(int row) const
{
    const QStandardItem *chore = item(row);
    return chore ? chore->data(IdRole).toInt() : -1;
}

int ChoreStore::rowOf(int id) const
{
    for (int row = 0; row < rowCount(); ++row) {
        if (idAt(row) == id)
            return row;
    }
    return -1;
}

int ChoreStore::openCount() const
{
    int open = 0;
    for (int row = 0; row < rowCount(); ++row) {
        if (item(row)->checkState() != Qt::Checked)
            ++open;
    }
    return open;
}

void ChoreStore::append(int id, const QString &title, bool done)
{
    auto *chore = new QStandardItem(title);
    chore->setCheckable(true);
    chore->setCheckState(done ? Qt::Checked : Qt::Unchecked);
    chore->setData(id, IdRole);
    appendRow(chore);
}
