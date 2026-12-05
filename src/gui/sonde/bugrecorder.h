#pragma once

/// @file bugrecorder.h
/// @brief Sonde::BugRecorder: a tester records a bug in the application, as a repro script
///        with what went wrong, the build and a screenshot (design 0055).

#include <sonde/reproscript.h>
#include <sonde/sonde_gui_export.h>

class QWindow;

namespace Sonde {

class Server;
class BugRecorderPrivate;

/// @brief Records what a tester does in the application, and saves it as a repro script
///        (design 0055).
///
/// For QA builds: the application offers "Record a bug" (a menu item, a shortcut) and
/// calls start(). The hand-over panel shows that it records, with a field for what went
/// wrong, "Stop and save" and "Discard". Saving writes a folder with `repro.js` (for
/// `sonde run`), `recording.json` and `end.png`, or gives them to the save handler.
///
/// The server needs no tools and never needs to listen: in a QA build, don't call
/// `listen...()` or install the tools. Add a LogEventSource to it, and the script ends with
/// what the application logged after the last step. Install the toolkit's integration
/// (`installWidgetsIntegration()` or `installQuickIntegration()`), which names objects and
/// draws the panel.
///
/// One recording at a time, per server: while `sonde record` or `app_handover` "show"
/// records, start() fails, and they fail while this records.
/// @since 1.8
class SONDE_GUI_EXPORT BugRecorder : public BugRecording
{
    Q_OBJECT

public:
    /// @brief A recorder for @p server, not recording yet.
    explicit BugRecorder(Server &server, QObject *parent = nullptr);
    ~BugRecorder() override;
    BugRecorder(const BugRecorder &) = delete; ///< Not copyable.
    BugRecorder &operator=(const BugRecorder &) = delete; ///< Not copyable.
    BugRecorder(BugRecorder &&) = delete; ///< Not movable.
    BugRecorder &operator=(BugRecorder &&) = delete; ///< Not movable.

    /// @brief Shows the panel in @p window and starts recording.
    /// @return Nothing, or why it can't: another recording runs, or there is no integration to
    ///         draw the panel in @p window.
    Expected<void> start(QWindow *window);
    /// @brief Stops and saves, as "Stop and save" does, with @p note as what went wrong.
    /// @return What the tester is told: where it was saved, or the save handler's answer.
    Expected<QString> stop(const QString &note = { });
    /// @brief Stops and throws the recording away, as "Discard" does.
    void discard();
    /// @brief Whether it records.
    bool isRecording() const;

private:
    friend class BugRecorderPrivate;
    PrivatePtr<BugRecorderPrivate> d; ///< Implementation.
};

} // namespace Sonde
