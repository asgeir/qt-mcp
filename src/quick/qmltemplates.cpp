/// @file qmltemplates.cpp
/// @brief The QML template libraries, their headers, and the trust store (design 0023).

#include "instance_p.h"
#include "qmltemplates_p.h"
#include "threadcheck_p.h"
#include "trust_p.h"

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

QmlTemplateTrust::~QmlTemplateTrust() = default;

void QmlTemplateTrust::setTrustApproval(TrustApproval approval)
{
    SONDE_CHECK_THREAD(this);
    m_approval = std::move(approval);
}

bool QmlTemplateTrust::hasApproval() const
{
    return static_cast<bool>(m_approval);
}

void TrustRequestPrivate::ask(const QmlTemplateTrust *trust, const TrustRequest &request)
{
    if (trust && trust->m_approval)
        trust->m_approval(request);
}

namespace QmlTemplates {

namespace {

/// @brief The first line of every template.
constexpr QStringView kMarker = u"// sonde-template";
/// @brief Longest template or component name.
constexpr qsizetype kMaxNameLength = 64;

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

/// @brief Whether @p path is @p directory or inside it (both canonical).
bool isInside(const QString &path, const QString &directory)
{
    return !directory.isEmpty() && path.startsWith(directory + QLatin1Char('/'));
}

} // namespace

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

// --- TrustStore -------------------------------------------------------------

Locations locate()
{
    return Trust::locate(
            { { QCoreApplication::applicationDirPath(), QStringLiteral("above the executable") },
              { QDir::currentPath(), QStringLiteral("above the working directory") } });
}

QList<Trust::TrustedFile> trusted(const QList<TrustFile> &files)
{
    QList<Trust::TrustedFile> out;
    for (const TrustFile &f : files)
        out.append({ f.name, f.path, f.sha256 });
    return out;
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
