#pragma once

/// @file qmltemplatetrust.h
/// @brief Asking the application's user to trust a QML template (design 0023).

#include <sonde/global.h>
#include <sonde/sonde_quick_export.h>

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QString>

#include <functional>
#include <memory>

namespace Sonde {

/// @brief Where a grant of trust applies.
enum class TrustScope {
    /// The file's content is trusted in every checkout and project, as
    /// `sonde trust` records it.
    Everywhere,
    /// Only in this application's checkout (the directory that holds `.sonde/`).
    ThisCheckout,
};

/// @brief One file that needs the user's trust before a template can open, and why.
struct SONDE_QUICK_EXPORT TrustFile
{
    /// @brief The template's name ("frame-times"), or the file's path in its
    ///        library ("components/Plot.qml").
    QString name;
    /// @brief The full path on disk.
    QString path;
    /// @brief Why it isn't trusted: "new", "changed since you trusted it" or
    ///        "saved in another checkout".
    QString reason;
    /// @brief The SHA-256 of its content, in hex: what a grant records.
    QString sha256;
    /// @brief Its content, for showing to the user.
    QString source;
};

class TrustRequestPrivate;

/// @brief A pending request for trust, from ui_open.
///
/// A value type: copies share the request. The first grant() or deny() on any
/// copy answers it; later ones, and those after the tool call ended (it was
/// cancelled, or the user took longer than two minutes), do nothing. Call
/// them on the thread of the server's tools (normally the GUI thread).
class SONDE_QUICK_EXPORT TrustRequest
{
public:
    /// @brief An invalid request; every operation on it does nothing.
    TrustRequest() = default;

    /// @brief Whether this refers to a request.
    bool isValid() const { return d != nullptr; }
    /// @brief The template the client asked to open.
    QString templateName() const;
    /// @brief The files that need trust: the template, or a component it imports.
    QList<TrustFile> files() const;
    /// @brief Whether it was answered, or can no longer be.
    bool isAnswered() const;

    /// @brief Trusts every file in files() and opens the template. Other untrusted
    ///        files it imports lead to another request.
    void grant(TrustScope scope = TrustScope::Everywhere) const;
    /// @brief Refuses: the tool call fails, saying the user declined.
    void deny() const;

private:
    friend class TrustRequestPrivate;
    /// @brief Wraps the shared state (created by the QML window tools).
    explicit TrustRequest(std::shared_ptr<TrustRequestPrivate> state) : d(std::move(state)) { }
    std::shared_ptr<TrustRequestPrivate> d; ///< Shared request state.
};

/// @brief Decides about a request for trust: calls grant() or deny() on @p request, at
///        once or later (after asking the user, say).
using TrustApproval = std::function<void(const TrustRequest &request)>;

/// @brief Lets the application ask its own user to trust a QML template.
///
/// installQmlWindowTools() returns it. When ui_open is asked to open a
/// template whose files aren't trusted, and an approval is set (setTrustApproval()),
/// the call waits (up to two minutes) for the request to be answered. Without one,
/// the call fails at once and tells the client to have the user run `sonde trust`.
///
/// How to ask is the application's choice: a dialog, a banner. Show the files'
/// sources, or their paths, so the user can read what they trust. The agent
/// can see and click such a dialog like any other window (design 0023 says why
/// that is not guarded against). Debug builds only, like the rest of the QML
/// window tools.
///
/// @code
/// auto *trust = Sonde::installQmlWindowTools(server);
/// trust->setTrustApproval([window](const Sonde::TrustRequest &request) {
///     QStringList lines;
///     for (const Sonde::TrustFile &f : request.files())
///         lines << f.path + " (" + f.reason + ")";
///     const auto answer = QMessageBox::question(window, "Trust this QML?", lines.join('\n'));
///     answer == QMessageBox::Yes ? request.grant() : request.deny();
/// });
/// @endcode
class SONDE_QUICK_EXPORT QmlTemplateTrust : public QObject
{
    Q_OBJECT
public:
    /// @brief Created by installQmlWindowTools(), as a child of the server.
    explicit QmlTemplateTrust(QObject *parent = nullptr);
    /// @brief Destroys it.
    ~QmlTemplateTrust() override;

    /// @brief Asks @p approval, on the server's thread, when a template needs the user's
    ///        trust before it can open (design 0033 made this a handler: exactly one
    ///        decides). An empty one removes it.
    void setTrustApproval(TrustApproval approval);
    /// @brief Whether an approval is set, so a request would reach the user.
    bool hasApproval() const;

private:
    friend class TrustRequestPrivate;
    TrustApproval m_approval; ///< Asked for each request; empty if none.
};

} // namespace Sonde
