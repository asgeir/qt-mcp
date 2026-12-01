/// @file chorestore.h
/// @brief The chores and their file, for the Chores application.

#pragma once

#include <QtCore/QString>
#include <QtGui/QStandardItemModel>

/// @brief The list of chores: a model for the view, with ids, saved to a JSON file.
///
/// Each chore is one checkable item. Its id (ChoreStore::IdRole) stays the same
/// when the list is filtered or reordered, so actions find their chore by id.
class ChoreStore : public QStandardItemModel
{
public:
    /// @brief Item data roles of the model, beyond Qt's own.
    enum Role {
        IdRole = Qt::UserRole + 1, ///< The chore's id, an int.
    };

    /// @brief An empty store that saves to path; an empty path saves nowhere.
    explicit ChoreStore(QString path, QObject *parent = nullptr);

    /// @brief Reads the file, replacing the chores in the store. False if it can't be read;
    ///        a missing file is an empty list.
    bool load();
    /// @brief Writes the chores to the file. False if it can't be written.
    bool save() const;

    /// @brief Adds a chore at the end and returns its id.
    int add(const QString &title);
    /// @brief Removes the chore with this id. False if there is none.
    bool remove(int id);
    /// @brief The id of the chore in row, or -1.
    int idAt(int row) const;
    /// @brief The row of the chore with this id, or -1.
    int rowOf(int id) const;
    /// @brief Chores not yet done.
    int openCount() const;

private:
    /// @brief Appends an item for a chore.
    void append(int id, const QString &title, bool done);

    QString m_path; ///< The JSON file the chores are saved to.
    int m_nextId = 1; ///< The id the next new chore gets.
};
