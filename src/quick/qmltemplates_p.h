#pragma once

/// @file qmltemplates_p.h
/// @brief The QML template libraries, their headers, and the trust store (design 0023).

#include <sonde/qmltemplatetrust.h>
#include <sonde/server.h>

#include <QtCore/QDateTime>
#include <QtCore/QList>
#include <QtCore/QMutex>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtQml/QQmlAbstractUrlInterceptor>

#include <functional>
#include <optional>

namespace Sonde {

/// @brief A request's shared state; TrustRequest is a handle to it.
class TrustRequestPrivate
{
public:
    /// @brief The answer: whether the user granted, and where.
    using Answer = std::function<void(bool granted, TrustScope scope)>;

    /// @brief Creates a request for @p files of @p templateName, answered through @p answer.
    static TrustRequest create(const QString &templateName, const QList<TrustFile> &files,
                               Answer answer);
    /// @brief Answers @p request (if it wasn't yet), without calling its answer function.
    static void expire(const TrustRequest &request);

    QString templateName; ///< See TrustRequest::templateName().
    QList<TrustFile> files; ///< See TrustRequest::files().
    Answer answer; ///< Called once, by the first grant() or deny(); empty once answered.
};

namespace QmlTemplates {

/// @brief Most bytes in one template or component.
constexpr qsizetype kMaxFileBytes = qsizetype{ 256 } * 1024;

/// @brief The two libraries.
enum class Library {
    Project, ///< `.sonde/qml/` in the checkout.
    User, ///< `sonde/qml/` in the user's configuration directory.
};

/// @brief "project" or "user".
QString libraryName(Library library);

/// @brief An object a template expects, from its header.
struct ObjectSlot
{
    QString name; ///< The context property's name.
    QString spec; ///< The default object spec.
    bool optional = false; ///< Whether it may be missing (then it is null).
};

/// @brief A template's header.
struct Header
{
    QString description; ///< One line, required.
    QList<ObjectSlot> objects; ///< The objects it expects.
    QString writtenFor; ///< The application it was written for, if given.
};

/// @brief Reads the header at the top of @p qml.
/// @return The header, or nothing with @p error set.
std::optional<Header> parseHeader(const QString &qml, QString *error);

/// @brief Whether @p name can be a template's name: `[a-z0-9][a-z0-9-]*`, at most 64.
bool isTemplateName(const QString &name);
/// @brief Whether @p name can be a component's name: a QML type name, at most 64.
bool isComponentName(const QString &name);
/// @brief Whether @p name can be the name of an object a template is given.
bool isObjectName(const QString &name);

/// @brief Where the libraries and the trust file are, for this process.
struct Locations
{
    QString project; ///< The project library's directory (may not exist yet), or empty.
    QString checkoutRoot; ///< The checkout's directory (canonical), or empty if none was found.
    QString projectFoundBy; ///< How the project library was found, for the reply.
    QString user; ///< The user library's directory (may not exist yet).
    QString trustFile; ///< The trust store's file (may not exist yet).

    /// @brief The directory of @p library (empty for a project library that wasn't found).
    QString directory(Library library) const
    {
        return library == Library::Project ? project : user;
    }
    /// @brief Where a grant for "this checkout" applies: the checkout, or else the executable.
    QString scopeKey() const;
};

/// @brief Finds the libraries and the trust file now (the environment may change).
Locations locate();

/// @brief The file of template or component @p name in @p directory.
QString filePath(const QString &directory, const QString &name, bool component);

/// @brief The SHA-256 of @p data, in hex.
QString sha256(const QByteArray &data);

/// @brief The trust store: which file contents the user trusts, and where.
class TrustStore
{
public:
    /// @brief The store in @p file (read on every call: other processes write it too).
    explicit TrustStore(QString file) : m_file(std::move(file)) { }

    /// @brief Why a file at @p path with content @p hash isn't trusted for @p scopeKey,
    ///        or an empty string if it is.
    QString untrustedReason(const QString &path, const QString &hash,
                            const QString &scopeKey) const;

    /// @brief Records @p files as trusted, @p everywhere or for @p scopeKey only.
    /// @param how "user", "app" or "saved".
    /// @return Whether the store was written; otherwise @p error says why.
    bool trust(const QList<TrustFile> &files, bool everywhere, const QString &scopeKey,
               const QString &how, QString *error) const;

private:
    QString m_file; ///< The store's file.
};

/// @brief Checks every file the QML engine loads from a library against the trust store.
///
/// An untrusted file is redirected to a URL that can't load, and recorded, so
/// the caller can say which files need trust instead of passing on the QML
/// error. The engine may call intercept() from its loader thread.
class LibraryGuard : public QQmlAbstractUrlInterceptor
{
public:
    /// @brief Starts checking, for the libraries and store in @p where; clears the record.
    void begin(const Locations &where);
    /// @brief Stops checking (for compiling a template before it is saved).
    void end();
    /// @brief The untrusted files recorded since begin().
    QList<TrustFile> untrusted() const;

    /// @brief Checks @p path now, as intercept() would. @return Whether it is trusted.
    bool check(const QString &path);

    /// @brief See QQmlAbstractUrlInterceptor.
    QUrl intercept(const QUrl &path, DataType type) override;

private:
    mutable QMutex m_mutex; ///< Guards everything below.
    bool m_active = false; ///< Whether files are checked.
    Locations m_where; ///< The libraries and store being checked against.
    QList<TrustFile> m_untrusted; ///< What was refused since begin().
};

/// @brief A template or component found in a library.
struct LibraryFile
{
    QString name; ///< Template name, or component type name.
    Library library = Library::Project; ///< Which library it is in.
    QString path; ///< Its file.
    bool component = false; ///< Whether it is a component.
    QByteArray data; ///< Its content.
    std::optional<Header> header; ///< A template's header, if it parses.
    QString headerError; ///< Why a template's header doesn't parse.
    QString untrusted; ///< Why it isn't trusted here; empty if it is.
    bool hidden = false; ///< A user template hidden by a project one of the same name.
};

/// @brief Reads template or component @p name of @p library, with its header and trust.
LibraryFile readLibraryFile(const Locations &where, const QString &name, Library library,
                            bool component);

/// @brief Checks that @p name suits a template, or a component if @p component.
bool checkName(const QString &name, bool component, QString *error);

/// @brief The refusal for @p files, with the commands that trust them.
QString untrustedReply(const QString &templateName, const QList<TrustFile> &files,
                       const Locations &where);

/// @brief What the template tools need from ui_open's windows (qmlwindowtools.cpp).
struct TemplateEngine
{
    /// @brief Whether QML compiles as the file at a path would; if not, why, in the third argument.
    std::function<bool(const QByteArray &, const QString &, QString *)> compiles;
    /// @brief Forgets compiled QML, so the next load reads the files again.
    std::function<void()> clearCache;
};

/// @brief Registers ui_template_list, ui_template_save and ui_template_delete
///        (qmltemplatetools.cpp).
void installTemplateTools(Server &server, const TemplateEngine &engine);

} // namespace QmlTemplates

} // namespace Sonde
