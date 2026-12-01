/// @file notesstore.cpp
/// @brief The notes and their undoable commands.

#include "notesstore.h"

#include <QtGui/QUndoCommand>

#include <algorithm>

/// @brief Adds a note, or appends to an existing one.
class AppendCommand : public QUndoCommand
{
public:
    /// @brief Appends @p text to note @p title of @p store, adding the note if needed.
    AppendCommand(NotesStore *store, QString title, QString text)
        : m_store(store), m_title(std::move(title)), m_text(std::move(text))
    {
        setText(QObject::tr("Append to \"%1\"").arg(m_title));
    }

    /// @brief Appends (or adds).
    void redo() override
    {
        const qsizetype at = m_store->indexOf(m_title);
        m_added = at < 0;
        if (m_added) {
            m_store->m_notes.append({ m_title, m_text });
        } else {
            QString &text = (m_store->m_notes.begin() + at)->text;
            m_before = text;
            text += (text.isEmpty() ? QString() : QStringLiteral("\n")) + m_text;
        }
        Q_EMIT m_store->changed();
    }

    /// @brief Takes it back.
    void undo() override
    {
        const qsizetype at = m_store->indexOf(m_title);
        if (at < 0)
            return;
        if (m_added) {
            m_store->m_notes.removeAt(at);
        } else {
            (m_store->m_notes.begin() + at)->text = m_before;
        }
        Q_EMIT m_store->changed();
    }

private:
    NotesStore *m_store; ///< The notes.
    QString m_title; ///< Which note.
    QString m_text; ///< What to append.
    QString m_before; ///< Its text before, if it existed.
    bool m_added = false; ///< Whether redo() added the note.
};

/// @brief Deletes a note.
class RemoveCommand : public QUndoCommand
{
public:
    /// @brief Deletes note @p title of @p store.
    RemoveCommand(NotesStore *store, QString title) : m_store(store), m_title(std::move(title))
    {
        setText(QObject::tr("Delete \"%1\"").arg(m_title));
    }

    /// @brief Deletes it, remembering where it was.
    void redo() override
    {
        m_at = m_store->indexOf(m_title);
        if (m_at < 0)
            return;
        m_note = m_store->m_notes.takeAt(m_at);
        Q_EMIT m_store->changed();
    }

    /// @brief Puts it back where it was.
    void undo() override
    {
        if (m_at < 0)
            return;
        m_store->m_notes.insert(m_at, m_note);
        Q_EMIT m_store->changed();
    }

private:
    NotesStore *m_store; ///< The notes.
    QString m_title; ///< Which note.
    Note m_note; ///< The note, once deleted.
    qsizetype m_at = -1; ///< Where it was.
};

NotesStore::NotesStore(QObject *parent) : QObject(parent) { }

qsizetype NotesStore::indexOf(const QString &title) const
{
    const auto it = std::find_if(m_notes.cbegin(), m_notes.cend(),
                                 [&title](const Note &n) { return n.title == title; });
    return it == m_notes.cend() ? -1 : it - m_notes.cbegin();
}

void NotesStore::append(const QString &title, const QString &text)
{
    m_undo.push(new AppendCommand(this, title, text));
}

bool NotesStore::remove(const QString &title)
{
    if (indexOf(title) < 0)
        return false;
    m_undo.push(new RemoveCommand(this, title));
    return true;
}
