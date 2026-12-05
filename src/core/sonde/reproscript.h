#pragma once

/// @file reproscript.h
/// @brief Sonde::reproScript(), which writes recorded steps as a repro script, and
///        Sonde::BugRecording, what saving a recorded bug needs that isn't about windows
///        (designs 0035 and 0055).

#include <sonde/expected.h>
#include <sonde/global.h>
#include <sonde/privateptr.h>
#include <sonde/sonde_core_export.h>

#include <QtCore/QByteArray>
#include <QtCore/QJsonObject>
#include <QtCore/QMap>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVariantMap>

#include <functional>

namespace Sonde {

/// @brief How reproScript() writes a script.
/// @since 1.8
struct SONDE_CORE_EXPORT ReproScriptOptions
{
    /// @brief Comment lines the script starts with, without the "// ". Empty: "Recorded by
    ///        `sonde record` on" #date.
    QStringList header;
    /// @brief The date for the default header, such as "2026-12-05".
    QString date;
    /// @brief Whether the script starts the application first, with `start()`.
    bool startsApplication = false;
};

/// @brief The repro script, for `sonde run`, of @p recording: the steps a recorder gave, as
///        `sonde/recordStop` returns them (`steps`, `secrets`, `loggedAfterLastStep`).
///
/// One line per step, a commented-out wait where the person paused, a wait for an object
/// that appeared, and at the end a note to add a check, with what the application logged
/// after the last step. `sonde record` and Sonde::BugRecorder write their scripts with it.
/// @since 1.8
SONDE_CORE_EXPORT QString reproScript(const QJsonObject &recording,
                                      const ReproScriptOptions &options = { });

/// @brief What the application adds to a recorded bug (design 0055): values for the script's
///        header and the recording's data, and files to keep with it.
/// @since 1.8
struct SONDE_CORE_EXPORT BugContext
{
    /// @brief Such as the loaded exercise and the simulation's time; written in the header
    ///        and kept in the data.
    QVariantMap values;
    /// @brief Paths of files to keep with the recording, such as the loaded exercise: copied
    ///        into its folder, under `files/`.
    QStringList files;
};

/// @brief A finished bug recording, as a save handler gets it instead of a folder being
///        written (design 0055).
/// @since 1.8
struct SONDE_CORE_EXPORT BugReport
{
    QString script; ///< The repro script, `repro.js`.
    QJsonObject data; ///< The steps, the build and the context, `recording.json`.
    QMap<QString, QByteArray> attachments; ///< Other files by name, such as `end.png`.
    QStringList contextFiles; ///< The files the context provider named, by path.
};

class BugRecordingPrivate;

/// @brief Saving a recorded bug: the context the application adds, the folder or the save
///        handler, and saved() (design 0055).
///
/// The part of a bug recorder that isn't about windows. Sonde::BugRecorder (Sonde::Gui)
/// builds on it to record a person's input; an application uses that.
/// @since 1.8
class SONDE_CORE_EXPORT BugRecording : public QObject
{
    Q_OBJECT

public:
    /// @brief When the context provider is called.
    enum class Moment {
        Start, ///< Before the first step: the state the steps start from.
        Stop, ///< After the last step: the state they ended in.
    };

    /// @brief Gives the application's context at a moment of the recording.
    using ContextProvider = std::function<BugContext(Moment)>;
    /// @brief Takes a finished recording instead of a folder being written.
    /// @return What the tester is told, such as "Attached to a new report".
    using SaveHandler = std::function<QString(const BugReport &)>;

    /// @brief Saves into `bug-recordings` in the application's data location, until
    ///        setDirectory() says otherwise.
    explicit BugRecording(QObject *parent = nullptr);
    ~BugRecording() override;
    BugRecording(const BugRecording &) = delete; ///< Not copyable.
    BugRecording &operator=(const BugRecording &) = delete; ///< Not copyable.
    BugRecording(BugRecording &&) = delete; ///< Not movable.
    BugRecording &operator=(BugRecording &&) = delete; ///< Not movable.

    /// @brief Where recordings are saved, a folder each.
    QString directory() const;
    /// @brief Saves recordings in @p directory, created if it doesn't exist.
    void setDirectory(const QString &directory);
    /// @brief Calls @p provider at the start and the stop of each recording, on the GUI
    ///        thread. What it returns is in the header, the data and `files/`.
    void setContextProvider(ContextProvider provider);
    /// @brief Gives each finished recording to @p handler instead of writing a folder.
    void setSaveHandler(SaveHandler handler);

Q_SIGNALS:
    /// @brief A recording was saved: in the folder @p where (empty when a save handler took
    ///        it), with @p data, what `recording.json` holds.
    void saved(const QString &where, const QJsonObject &data);

protected:
    /// @brief A recording starts: asks the context provider for the start.
    void beginContext();
    /// @brief Saves a finished recording.
    /// @param recording The recorder's steps, as reproScript() takes them.
    /// @param note What the tester said went wrong.
    /// @param environment Lines for the header about the screen and the windows.
    /// @param attachments Files to save beside the script, by name, such as `end.png`.
    /// @return What to tell the tester: where it was saved, or the save handler's answer.
    Expected<QString> save(const QJsonObject &recording, const QString &note,
                           const QStringList &environment,
                           const QMap<QString, QByteArray> &attachments);

private:
    friend class BugRecordingPrivate;
    PrivatePtr<BugRecordingPrivate> d; ///< Implementation.
};

} // namespace Sonde
