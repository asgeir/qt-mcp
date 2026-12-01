#pragma once

/// @file notesstore.h
/// @brief The notebook's notes, with undo: the one place both the window and the
///        automation interface change them.

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtGui/QUndoStack>

/// @brief One note.
struct Note
{
    QString title; ///< Its title, unique in the notebook.
    QString text; ///< Its text.
};

/// @brief The notes, in order, changed only through undoable commands, so a change made by
///        an AI assistant can be undone like one made by hand.
class NotesStore : public QObject
{
    Q_OBJECT
public:
    /// @brief An empty notebook.
    explicit NotesStore(QObject *parent = nullptr);

    /// @brief The notes, in order.
    const QList<Note> &notes() const { return m_notes; }
    /// @brief The index of the note titled @p title, or -1.
    qsizetype indexOf(const QString &title) const;
    /// @brief The undo stack (for the Edit menu).
    QUndoStack *undoStack() { return &m_undo; }

    /// @brief Adds a note, or appends @p text to the note titled @p title. Undoable.
    void append(const QString &title, const QString &text);
    /// @brief Deletes the note titled @p title. Undoable. @return Whether there was one.
    bool remove(const QString &title);

Q_SIGNALS:
    /// @brief The notes changed.
    void changed();

private:
    friend class AppendCommand;
    friend class RemoveCommand;

    QList<Note> m_notes; ///< The notes, in order.
    QUndoStack m_undo; ///< Every change, for undo.
};
