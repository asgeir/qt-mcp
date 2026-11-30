#pragma once

/// @file logeventsource.h
/// @brief QtMcp::LogEventSource, which turns Qt log output into events.

#include <qtmcp/eventsource.h>

namespace QtMcp {

/// @brief Captures Qt log output (qDebug, qInfo, qWarning, qCritical,
///        qCDebug, ...) as events named "log".
///
/// It installs a Qt message handler. The previously installed handler keeps
/// receiving every message, so normal console output is unaffected, and it is
/// restored when the source is destroyed. If another handler was installed
/// after this one, that handler is left in place (this one then just passes
/// messages on). Only one instance can be active at a time; further instances
/// are inactive (see isActive()).
///
/// Category filtering follows the normal Qt logging rules (QT_LOGGING_RULES,
/// QLoggingCategory::setFilterRules), since disabled categories never reach the
/// message handler. Messages are queued to the source's thread, so they appear
/// once the event loop runs.
class QTMCP_CORE_EXPORT LogEventSource : public EventSource
{
    Q_OBJECT
public:
    /// @brief Installs the message handler unless another instance already did.
    explicit LogEventSource(QObject *parent = nullptr);
    /// @brief Restores the previous message handler (if this instance is active).
    ~LogEventSource() override;

    /// @brief Whether this instance installed the message handler.
    bool isActive() const { return m_active; }

    /// @brief Turns on @p category, at @p lowest and above, for QtMcp's log capture only.
    ///
    /// Its messages become events like any other, but they reach the
    /// application's previous message handler (the console, usually) only at
    /// the levels the application's own logging rules enable. So QtMcp can
    /// listen to a category that is off by default, such as
    /// "qt.qml.binding.removal", without changing the application's output.
    ///
    /// It works through a category filter (QLoggingCategory::installFilter())
    /// that asks the previous filter first, so the application's rules
    /// (QT_LOGGING_RULES, qtlogging.ini, setFilterRules()) and its own filter
    /// stay in force. The category is only turned on while a LogEventSource is
    /// active. Process-wide; calling it again for the same category changes
    /// @p lowest.
    static void captureCategory(const QByteArray &category, QtMsgType lowest = QtDebugMsg);

private:
    bool m_active = false; ///< Whether this instance owns the message handler.
};

} // namespace QtMcp
