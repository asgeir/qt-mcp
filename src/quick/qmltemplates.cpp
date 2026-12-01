/// @file qmltemplates.cpp
/// @brief The QML template libraries, their headers, and the trust store (design 0023).

#include "instance_p.h"
#include "qmltemplates_p.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QMetaMethod>
#include <QtCore/QRegularExpression>
#include <QtCore/QSaveFile>
#include <QtCore/QStandardPaths>

namespace Sonde {

// --- TrustRequest -----------------------------------------------------------

TrustRequest TrustRequestPrivate::create(const QString &templateName, const QList<TrustFile> &files,
                                         Answer answer)
{
    auto state = std::make_shared<TrustRequestPrivate>();
    state->templateName = templateName;
    state->files = files;
    state->answer = std::move(answer);
    return TrustRequest(std::move(state));
}

void TrustRequestPrivate::expire(const TrustRequest &request)
{
    if (request.d)
        request.d->answer = { };
}

QString TrustRequest::templateName() const
{
    return d ? d->templateName : QString();
}

QList<TrustFile> TrustRequest::files() const
{
    return d ? d->files : QList<TrustFile>();
}

bool TrustRequest::isAnswered() const
{
    return !d || !d->answer;
}

void TrustRequest::grant(TrustScope scope) const
{
    if (!d || !d->answer)
        return;
    const TrustRequestPrivate::Answer answer = std::exchange(d->answer, { });
    answer(true, scope);
}

void TrustRequest::deny() const
{
    if (!d || !d->answer)
        return;
    const TrustRequestPrivate::Answer answer = std::exchange(d->answer, { });
    answer(false, TrustScope::Everywhere);
}

QmlTemplateTrust::QmlTemplateTrust(QObject *parent) : QObject(parent) { }

bool QmlTemplateTrust::hasHandler() const
{
    return isSignalConnected(QMetaMethod::fromSignal(&QmlTemplateTrust::trustRequested));
}

namespace QmlTemplates {

namespace {

/// @brief The first line of every template.
constexpr QStringView kMarker = u"// sonde-template";
/// @brief Longest template or component name.
constexpr qsizetype kMaxNameLength = 64;
/// @brief The "where" of a grant that applies in every checkout.
constexpr QStringView kEverywhere = u"everywhere";

/// @brief Sonde's configuration directory: `$XDG_CONFIG_HOME/sonde` if that is set to an
///        absolute path (on every platform), otherwise `~/.config/sonde` (Linux and macOS
///        alike) or `%LOCALAPPDATA%/sonde` (Windows).
QString configDirectory()
{
    const QString xdg = qEnvironmentVariable("XDG_CONFIG_HOME");
    QString base;
    if (QDir::isAbsolutePath(xdg)) {
        base = xdg;
    } else {
#ifdef Q_OS_WIN
        base = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
#else
        base = QDir::homePath() + QStringLiteral("/.config");
#endif
    }
    return QDir::cleanPath(base + QStringLiteral("/sonde"));
}

/// @brief @p path made canonical if it exists, otherwise only absolute and clean.
QString canonicalOrClean(const QString &path)
{
    const QString canonical = Instance::canonicalPath(path);
    return canonical.isEmpty() ? QDir::cleanPath(QDir(path).absolutePath()) : canonical;
}

/// @brief The first directory from @p start upwards for which @p matches holds, or empty.
QString searchUp(const QString &start, const std::function<bool(const QDir &)> &matches)
{
    QDir dir(start);
    while (true) {
        if (matches(dir))
            return dir.absolutePath();
        if (!dir.cdUp())
            return { };
    }
}

/// @brief Parses an `object:` header value, "name[?] = spec", into @p slot.
bool parseObjectSlot(const QString &value, ObjectSlot *slot, QString *error)
{
    const qsizetype equals = value.indexOf(QLatin1Char('='));
    if (equals < 0) {
        *error = QStringLiteral("'object: %1' needs the form 'object: name = object spec'")
                         .arg(value);
        return false;
    }
    slot->name = value.left(equals).trimmed();
    slot->spec = value.mid(equals + 1).trimmed();
    slot->optional = slot->name.endsWith(QLatin1Char('?'));
    if (slot->optional)
        slot->name.chop(1);
    if (!isObjectName(slot->name)) {
        *error = QStringLiteral("'%1' can't be an object's name: use a lower-case identifier "
                                "other than 'sonde'")
                         .arg(slot->name);
        return false;
    }
    if (slot->spec.isEmpty()) {
        *error = QStringLiteral("object %1 has no object spec after '='").arg(slot->name);
        return false;
    }
    return true;
}

/// @brief Adds the header line `key: value` to @p header.
bool addHeaderLine(const QString &key, const QString &value, Header *header, QString *error)
{
    if (key == QLatin1StringView("description")) {
        header->description = value;
    } else if (key == QLatin1StringView("written-for")) {
        header->writtenFor = value;
    } else if (key == QLatin1StringView("object")) {
        ObjectSlot slot;
        if (!parseObjectSlot(value, &slot, error))
            return false;
        for (const ObjectSlot &other : std::as_const(header->objects)) {
            if (other.name == slot.name) {
                *error = QStringLiteral("object %1 is named twice").arg(slot.name);
                return false;
            }
        }
        header->objects << slot;
    } else {
        *error = QStringLiteral("unknown header line '%1:' (known: description, object, "
                                "written-for)")
                         .arg(key);
        return false;
    }
    return true;
}

/// @brief The entries of the trust store in @p file (none if it doesn't exist); nothing,
///        with @p error set, if it can't be read.
std::optional<QJsonArray> readStore(const QString &file, QString *error)
{
    QFile f(file);
    if (!f.exists())
        return QJsonArray();
    if (!f.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("cannot read %1: %2").arg(file, f.errorString());
        return std::nullopt;
    }
    QJsonParseError parseError{ };
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        *error = QStringLiteral("%1 is not a trust file Sonde wrote: %2")
                         .arg(file, parseError.errorString());
        return std::nullopt;
    }
    return doc.object().value(QStringLiteral("files")).toArray();
}

/// @brief Whether @p path is @p directory or inside it (both canonical).
bool isInside(const QString &path, const QString &directory)
{
    return !directory.isEmpty() && path.startsWith(directory + QLatin1Char('/'));
}

} // namespace

QString libraryName(Library library)
{
    return library == Library::Project ? QStringLiteral("project") : QStringLiteral("user");
}

std::optional<Header> parseHeader(const QString &qml, QString *error)
{
    const QStringList lines = qml.split(QLatin1Char('\n'));
    const QStringView first =
            lines.isEmpty() ? QStringView() : QStringView(lines.first()).trimmed();
    if (first != kMarker) {
        *error = QStringLiteral("A template starts with the line '// sonde-template', then "
                                "'// description: <one line>', then optionally '// object: "
                                "<name> = <object spec>' lines (name? for an optional one) "
                                "and '// written-for: <application>'");
        return std::nullopt;
    }
    Header header;
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const QString line = lines.at(i).trimmed();
        if (!line.startsWith(QLatin1StringView("//")))
            break;
        const QString body = line.mid(2).trimmed();
        if (body.isEmpty())
            continue;
        const qsizetype colon = body.indexOf(QLatin1Char(':'));
        if (colon < 0) {
            *error = QStringLiteral("Header line %1 has no 'key:': %2").arg(i + 1).arg(line);
            return std::nullopt;
        }
        if (!addHeaderLine(body.left(colon).trimmed(), body.mid(colon + 1).trimmed(), &header,
                           error)) {
            *error = QStringLiteral("Header line %1: %2").arg(i + 1).arg(*error);
            return std::nullopt;
        }
    }
    if (header.description.isEmpty()) {
        *error = QStringLiteral("The header needs a '// description: <one line>' line");
        return std::nullopt;
    }
    return header;
}

bool isTemplateName(const QString &name)
{
    static const QRegularExpression pattern(QStringLiteral("^[a-z0-9][a-z0-9-]*$"));
    return name.size() <= kMaxNameLength && pattern.match(name).hasMatch();
}

bool isComponentName(const QString &name)
{
    static const QRegularExpression pattern(QStringLiteral("^[A-Z][A-Za-z0-9_]*$"));
    return name.size() <= kMaxNameLength && pattern.match(name).hasMatch();
}

bool isObjectName(const QString &name)
{
    static const QRegularExpression pattern(QStringLiteral("^[a-z_][A-Za-z0-9_]*$"));
    // `sonde` is the name the window gives its bridge object.
    return name != QLatin1StringView("sonde") && pattern.match(name).hasMatch();
}

QString Locations::scopeKey() const
{
    return checkoutRoot.isEmpty() ? canonicalOrClean(QCoreApplication::applicationFilePath())
                                  : checkoutRoot;
}

Locations locate()
{
    Locations where;
    const QString config = configDirectory();
    where.user = config + QStringLiteral("/qml");
    const QString trustFile = qEnvironmentVariable("SONDE_TRUST_FILE");
    where.trustFile = trustFile.isEmpty() ? config + QStringLiteral("/trust.json")
                                          : QDir::cleanPath(QDir(trustFile).absolutePath());

    const QString explicitLibrary = qEnvironmentVariable("SONDE_QML_LIBRARY");
    if (!explicitLibrary.isEmpty()) {
        where.project = canonicalOrClean(explicitLibrary);
        where.checkoutRoot = where.project;
        where.projectFoundBy = QStringLiteral("SONDE_QML_LIBRARY");
        return where;
    }

    const QList<std::pair<QString, QString>> starts{
        { QCoreApplication::applicationDirPath(), QStringLiteral("above the executable") },
        { QDir::currentPath(), QStringLiteral("above the working directory") },
    };
    // An existing library first, then the checkout's root, where a new library goes.
    const auto hasLibrary = [](const QDir &d) {
        return QFileInfo(d.filePath(QStringLiteral(".sonde/qml"))).isDir();
    };
    const auto isCheckout = [](const QDir &d) {
        return d.exists(QStringLiteral(".sonde")) || d.exists(QStringLiteral(".git"));
    };
    for (const auto &matches : { std::function<bool(const QDir &)>(hasLibrary),
                                 std::function<bool(const QDir &)>(isCheckout) }) {
        for (const auto &[start, how] : starts) {
            const QString root = searchUp(start, matches);
            if (root.isEmpty())
                continue;
            where.checkoutRoot = canonicalOrClean(root);
            where.project = where.checkoutRoot + QStringLiteral("/.sonde/qml");
            where.projectFoundBy = how;
            return where;
        }
    }
    return where;
}

QString filePath(const QString &directory, const QString &name, bool component)
{
    return component ? QStringLiteral("%1/components/%2.qml").arg(directory, name)
                     : QStringLiteral("%1/%2.qml").arg(directory, name);
}

QString sha256(const QByteArray &data)
{
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

// --- TrustStore -------------------------------------------------------------

QString TrustStore::untrustedReason(const QString &path, const QString &hash,
                                    const QString &scopeKey) const
{
    QString error;
    const std::optional<QJsonArray> entries = readStore(m_file, &error);
    if (!entries)
        return QStringLiteral("new (%1)").arg(error);
    bool elsewhere = false;
    bool changed = false;
    for (const auto &v : *entries) {
        const QJsonObject e = v.toObject();
        const QString where = e.value(QStringLiteral("where")).toString();
        if (e.value(QStringLiteral("sha256")).toString() == hash) {
            if (where == kEverywhere || where == scopeKey)
                return { };
            elsewhere = true;
        } else if (e.value(QStringLiteral("path")).toString() == path) {
            changed = true;
        }
    }
    if (elsewhere)
        return QStringLiteral("saved in another checkout");
    return changed ? QStringLiteral("changed since you trusted it") : QStringLiteral("new");
}

bool TrustStore::trust(const QList<TrustFile> &files, bool everywhere, const QString &scopeKey,
                       const QString &how, QString *error) const
{
    std::optional<QJsonArray> entries = readStore(m_file, error);
    if (!entries)
        return false;
    const QString where = everywhere ? kEverywhere.toString() : scopeKey;
    const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    for (const TrustFile &f : files) {
        const bool known = std::any_of(entries->begin(), entries->end(), [&](const QJsonValue &v) {
            const QJsonObject e = v.toObject();
            return e.value(QStringLiteral("sha256")).toString() == f.sha256
                    && e.value(QStringLiteral("where")).toString() == where;
        });
        if (known)
            continue;
        entries->append(QJsonObject{ { QStringLiteral("sha256"), f.sha256 },
                                     { QStringLiteral("where"), where },
                                     { QStringLiteral("how"), how },
                                     { QStringLiteral("date"), now },
                                     { QStringLiteral("path"), f.path },
                                     { QStringLiteral("name"), f.name } });
    }
    if (!QDir().mkpath(QFileInfo(m_file).absolutePath())) {
        *error = QStringLiteral("cannot create the directory of %1").arg(m_file);
        return false;
    }
    QSaveFile out(m_file);
    const QJsonObject store{ { QStringLiteral("version"), 1 },
                             { QStringLiteral("files"), *entries } };
    if (!out.open(QIODevice::WriteOnly)
        || out.write(QJsonDocument(store).toJson(QJsonDocument::Indented)) < 0 || !out.commit()) {
        *error = QStringLiteral("cannot write %1: %2").arg(m_file, out.errorString());
        return false;
    }
    return true;
}

// --- LibraryGuard -----------------------------------------------------------

void LibraryGuard::begin(const Locations &where)
{
    const QMutexLocker lock(&m_mutex);
    m_active = true;
    m_where = where;
    m_where.project = where.project.isEmpty() ? QString() : canonicalOrClean(where.project);
    m_where.user = canonicalOrClean(where.user);
    m_untrusted.clear();
}

void LibraryGuard::end()
{
    const QMutexLocker lock(&m_mutex);
    m_active = false;
}

QList<TrustFile> LibraryGuard::untrusted() const
{
    const QMutexLocker lock(&m_mutex);
    return m_untrusted;
}

bool LibraryGuard::check(const QString &path)
{
    Locations where;
    {
        const QMutexLocker lock(&m_mutex);
        if (!m_active)
            return true;
        where = m_where;
    }
    const QFileInfo info(path);
    if (!info.isFile())
        return true;
    const QString canonical = Instance::canonicalPath(info.filePath());
    QString library;
    if (isInside(canonical, where.project)) {
        library = where.project;
    } else if (isInside(canonical, where.user)) {
        library = where.user;
    } else {
        return true;
    }
    QFile file(canonical);
    if (!file.open(QIODevice::ReadOnly))
        return true; // the engine will report it can't read it
    const QByteArray data = file.readAll();
    TrustFile f;
    f.path = canonical;
    f.sha256 = sha256(data);
    f.reason = TrustStore(where.trustFile).untrustedReason(canonical, f.sha256, where.scopeKey());
    if (f.reason.isEmpty())
        return true;
    f.name = QDir(library).relativeFilePath(canonical);
    if (!f.name.contains(QLatin1Char('/')) && f.name.endsWith(QLatin1StringView(".qml")))
        f.name.chop(4);
    f.source = QString::fromUtf8(data);
    const QMutexLocker lock(&m_mutex);
    const bool recorded = std::any_of(m_untrusted.cbegin(), m_untrusted.cend(),
                                      [&](const TrustFile &u) { return u.path == f.path; });
    if (!recorded)
        m_untrusted << f;
    return false;
}

QUrl LibraryGuard::intercept(const QUrl &path, DataType type)
{
    if (type == UrlString || !path.isLocalFile())
        return path;
    const QString file = path.toLocalFile();
    if (check(file))
        return path;
    // A local file that doesn't exist: fails at once, where an unknown scheme
    // might be tried over the network, asynchronously.
    return QUrl::fromLocalFile(file + QStringLiteral(".untrusted-by-sonde"));
}

LibraryFile readLibraryFile(const Locations &where, const QString &name, Library library,
                            bool component)
{
    LibraryFile f;
    f.name = name;
    f.library = library;
    f.component = component;
    f.path = filePath(where.directory(library), name, component);
    QFile file(f.path);
    if (file.open(QIODevice::ReadOnly))
        f.data = file.readAll();
    if (!component) {
        f.header = parseHeader(QString::fromUtf8(f.data), &f.headerError);
    }
    const QString canonical = Instance::canonicalPath(f.path);
    f.untrusted = TrustStore(where.trustFile)
                          .untrustedReason(canonical, sha256(f.data), where.scopeKey());
    return f;
}

bool checkName(const QString &name, bool component, QString *error)
{
    if (component ? isComponentName(name) : isTemplateName(name))
        return true;
    *error = component
            ? QStringLiteral("'%1' can't be a component's name: use a QML type name, a capital "
                             "letter then letters, digits or _ (at most 64), e.g. 'Plot'")
                      .arg(name)
            : QStringLiteral("'%1' can't be a template's name: use lower-case letters, digits "
                             "and '-' (at most 64), e.g. 'frame-times'")
                      .arg(name);
    return false;
}

QString untrustedReply(const QString &templateName, const QList<TrustFile> &files,
                       const Locations &where)
{
    QString text = QStringLiteral("Template '%1' can't open: these files aren't trusted here "
                                  "(design 0023):\n")
                           .arg(templateName);
    QStringList project;
    QStringList user;
    const QString userDir = Instance::canonicalPath(where.user);
    for (const TrustFile &f : files) {
        text += QStringLiteral("- %1: %2\n").arg(f.path, f.reason);
        (!userDir.isEmpty() && f.path.startsWith(userDir + u'/') ? user : project) << f.name;
    }
    text += QStringLiteral("Trusting them is the user's decision: ask them to read the files, "
                           "then to run");
    if (!project.isEmpty())
        text += QStringLiteral("\n  sonde trust ") + project.join(u' ');
    if (!user.isEmpty())
        text += QStringLiteral("\n  sonde trust --user ") + user.join(u' ');
    return text
            + QStringLiteral("\nThen open it again. Files it imports that aren't trusted either "
                             "are named then.");
}

} // namespace QmlTemplates

} // namespace Sonde
