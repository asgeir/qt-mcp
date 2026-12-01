/// @file qmlwindowtools.cpp
/// @brief The ui_open_qml / ui_close tools, and the QML template library tools (design 0023).

#include "instance_p.h"
#include "qmltemplates_p.h"
#include "quickintegration_p.h"

#include <sonde/eventsource.h>
#include <sonde/guiintegration.h>
#include <sonde/objecttree.h>
#include <sonde/qmlwindowtools.h>
#include <sonde/schema.h>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QRegularExpression>
#include <QtCore/QPointer>
#include <QtCore/QSaveFile>
#include <QtCore/QSet>
#include <QtCore/QTimer>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>

namespace Sonde {

using namespace ObjectTree;
using namespace QmlTemplates;

namespace {

/// @brief Most windows ui_open_qml keeps open at once.
constexpr int kMaxWindows = 16;
/// @brief Size of a window whose QML gives none.
constexpr QSize kDefaultSize(400, 300);
/// @brief Smallest and largest window edge the tool accepts, in logical pixels.
constexpr int kMinEdge = 50;
constexpr int kMaxEdge = 4096; ///< See kMinEdge.
/// @brief Dynamic property that marks the windows this tool created (list_windows shows it).
constexpr const char *kMarker = "sondeCreatedWindow";
/// @brief How long ui_open_qml waits for the user to answer a trust request.
constexpr int kTrustAnswerMs = 2 * 60 * 1000;
/// @brief Most trust requests for one call (each can find files the last one hid).
constexpr int kMaxTrustRounds = 8;

/// @brief The `sonde` object of every window's context: re-emits Sonde's events for QML.
///
/// `Connections { target: sonde; function onEvent(e) { ... } }` receives each
/// event as it is emitted, as the same object events_read returns (with
/// sequence 0: the server numbers events after this signal).
class QmlEventBridge : public QObject
{
    Q_OBJECT
public:
    /// @brief Creates the bridge as a child of @p parent.
    explicit QmlEventBridge(QObject *parent) : QObject(parent) { }

    // The event() signal would otherwise hide QObject::event(QEvent *)
    // (-Woverloaded-virtual); QML's onEvent handler needs the signal's name.
    using QObject::event;

    /// @brief Starts re-emitting the events of every source in @p sources not followed yet.
    void follow(const QList<EventSource *> &sources)
    {
        for (EventSource *source : sources) {
            if (m_followed.contains(source))
                continue;
            m_followed.insert(source);
            connect(source, &EventSource::eventOccurred, this,
                    [this](const Sonde::Event &e) { Q_EMIT event(e.toJson().toVariantMap()); });
            connect(source, &QObject::destroyed, this,
                    [this, source] { m_followed.remove(source); });
        }
    }

Q_SIGNALS:
    /// @brief An event happened: {source, level, category, message, data, time, ...}.
    // NOLINTNEXTLINE(readability-inconsistent-declaration-parameter-name): moc names it _t1
    void event(const QVariantMap &event);

private:
    QSet<const QObject *> m_followed; ///< Sources already connected (compared by address only).
};

/// @brief One window opened by ui_open_qml.
struct OpenWindow
{
    QPointer<QQuickWindow> window; ///< The window (for an Item root, one we made around it).
    QPointer<QQmlContext> context; ///< Its context, holding the objects it was given.
    QStringList objects; ///< "name = object" lines, for the reply.
};

/// @brief An object to give a window, and whether its spec is a template's default.
struct WindowObject
{
    ObjectSlot slot; ///< Name, spec and whether it may be missing.
    bool fromTemplate = false; ///< Whether the spec is the template header's default.
};

/// @brief What to create a window from.
struct QmlSource
{
    QString text; ///< QML text (ui_open_qml's 'qml'); null for a file.
    QUrl url; ///< The text's made-up URL, or the template's file.
    QString defaultTitle; ///< Title when neither the call nor the QML gives one.
    QStringList notes; ///< Extra lines for the reply.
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

/// @brief "line:column: message" for each error.
QStringList errorLines(const QList<QQmlError> &errors)
{
    QStringList lines;
    for (const QQmlError &e : errors) {
        const QString file =
                e.url().isLocalFile() ? e.url().fileName() + QLatin1Char(':') : QString();
        lines << QStringLiteral("%1%2:%3: %4")
                         .arg(file)
                         .arg(e.line())
                         .arg(e.column())
                         .arg(e.description());
    }
    return lines;
}

/// @brief Reads template or component @p name of @p library, with its header and trust.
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

/// @brief Every template and component in both libraries, project first.
QList<LibraryFile> scanLibraries(const Locations &where)
{
    QList<LibraryFile> files;
    QSet<QString> projectTemplates;
    for (const Library library : { Library::Project, Library::User }) {
        const QString dir = where.directory(library);
        if (dir.isEmpty())
            continue;
        for (const bool component : { false, true }) {
            const QDir d(component ? dir + QStringLiteral("/components") : dir);
            const QStringList names =
                    d.entryList({ QStringLiteral("*.qml") }, QDir::Files, QDir::Name);
            for (const QString &fileName : names) {
                const QString name = fileName.chopped(4);
                if (component ? !isComponentName(name) : !isTemplateName(name))
                    continue;
                LibraryFile f = readLibraryFile(where, name, library, component);
                if (!component && library == Library::Project)
                    projectTemplates.insert(name);
                f.hidden =
                        !component && library == Library::User && projectTemplates.contains(name);
                files << f;
            }
        }
    }
    return files;
}

/// @brief One line describing @p f, for qml_templates.
QString listLine(const LibraryFile &f)
{
    QString line = QStringLiteral("- %1 (%2").arg(f.name, libraryName(f.library));
    if (f.hidden)
        return line + QStringLiteral(", hidden by the project's %1)").arg(f.name);
    line += f.untrusted.isEmpty() ? QStringLiteral(", trusted here)")
                                  : QStringLiteral(", not trusted here: %1)").arg(f.untrusted);
    if (f.component)
        return line;
    if (!f.header)
        return line + QStringLiteral(": broken header: ") + f.headerError;
    line += QStringLiteral(": ") + f.header->description;
    QStringList objects;
    for (const ObjectSlot &o : std::as_const(f.header->objects)) {
        objects << QStringLiteral("%1%2 = %3")
                           .arg(o.name, o.optional ? QStringLiteral("?") : QString(), o.spec);
    }
    if (!objects.isEmpty())
        line += QStringLiteral(" Objects: ") + objects.join(QStringLiteral("; ")) + u'.';
    if (!f.header->writtenFor.isEmpty())
        line += QStringLiteral(" Written for %1.").arg(f.header->writtenFor);
    if (f.header->oldMarker) {
        line += QStringLiteral(" Its first line is the old '// qtmcp-template', read until Sonde "
                               "0.6: change it to '// sonde-template'.");
    }
    return line;
}

/// @brief @p f as JSON, for qml_templates' structured content.
QJsonObject listJson(const LibraryFile &f)
{
    QJsonObject o{ { QStringLiteral("name"), f.name },
                   { QStringLiteral("library"), libraryName(f.library) },
                   { QStringLiteral("path"), f.path },
                   { QStringLiteral("trusted"), f.untrusted.isEmpty() },
                   { QStringLiteral("hidden"), f.hidden } };
    if (!f.untrusted.isEmpty())
        o.insert(QStringLiteral("untrusted"), f.untrusted);
    if (f.component)
        return o;
    if (!f.header) {
        o.insert(QStringLiteral("headerError"), f.headerError);
        return o;
    }
    QJsonArray objects;
    for (const ObjectSlot &s : std::as_const(f.header->objects)) {
        objects.append(QJsonObject{ { QStringLiteral("name"), s.name },
                                    { QStringLiteral("spec"), s.spec },
                                    { QStringLiteral("optional"), s.optional } });
    }
    o.insert(QStringLiteral("description"), f.header->description);
    o.insert(QStringLiteral("objects"), objects);
    if (!f.header->writtenFor.isEmpty())
        o.insert(QStringLiteral("writtenFor"), f.header->writtenFor);
    return o;
}

/// @brief Where the project library is, or why there is none, for replies.
QString projectLibraryLine(const Locations &where)
{
    if (where.project.isEmpty()) {
        return QStringLiteral("Project library: none (no checkout, a directory with .qtmcp, "
                              ".qtmcp-run.json or .git, above the executable or the working "
                              "directory; set SONDE_QML_LIBRARY)");
    }
    return QStringLiteral("Project library: %1 (%2%3)")
            .arg(where.project, where.projectFoundBy,
                 QFileInfo(where.project).isDir() ? QString()
                                                  : QStringLiteral(", not created yet"));
}

/// @brief The library an argument names ("project" by default), or nothing with @p error set.
std::optional<Library> libraryArgument(const QJsonObject &args, QString *error)
{
    const QString name = args.value(QStringLiteral("library")).toString(QStringLiteral("project"));
    if (name == QLatin1StringView("project"))
        return Library::Project;
    if (name == QLatin1StringView("user"))
        return Library::User;
    *error = QStringLiteral("'library' is 'project' or 'user', not '%1'").arg(name);
    return std::nullopt;
}

/// @brief Checks that @p name suits a template, or a component if @p component.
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

/// @brief The refusal for @p files, with the commands that trust them.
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
        text += QStringLiteral("\n  qtmcp-run trust ") + project.join(u' ');
    if (!user.isEmpty())
        text += QStringLiteral("\n  qtmcp-run trust --user ") + user.join(u' ');
    return text
            + QStringLiteral("\nThen open it again. Files it imports that aren't trusted either "
                             "are named then.");
}

/// @brief The windows ui_open_qml opened, their engine, and the tools' logic.
class QmlWindows : public QObject
{
public:
    /// @brief State for @p server's tools (a child of the server).
    explicit QmlWindows(Server *server)
        : QObject(server),
          m_server(server),
          m_bridge(new QmlEventBridge(this)),
          m_trust(new QmlTemplateTrust(server))
    {
        m_trust->setObjectName(QStringLiteral("sondeTemplateTrust"));
        // Event sources added after a window opened reach `sonde` too: the server has no
        // signal for new sources, so look for them once a second while windows are open.
        m_followTimer.setInterval(1000);
        connect(&m_followTimer, &QTimer::timeout, this, [this] {
            if (m_windows.isEmpty()) {
                m_followTimer.stop();
            } else {
                m_bridge->follow(m_server->eventSources());
            }
        });
    }

    /// @brief Closes every window before the engine (a child) goes.
    ~QmlWindows() override
    {
        for (const OpenWindow &w : std::as_const(m_windows))
            destroy(w);
        if (m_engine)
            m_engine->removeUrlInterceptor(&m_guard);
    }
    Q_DISABLE_COPY_MOVE(QmlWindows)

    /// @brief The object that asks the application's user for trust.
    QmlTemplateTrust *trust() const { return m_trust; }

    /// @brief The ui_open_qml tool.
    void open(const ToolCall &call)
    {
        const QJsonObject args = call.arguments();
        const bool hasQml = args.contains(QStringLiteral("qml"));
        if (hasQml == args.contains(QStringLiteral("template"))) {
            call.fail(QStringLiteral("Give either 'qml' (QML text) or 'template' (a name from "
                                     "qml_templates)"));
            return;
        }
        if (!hasQml) {
            openTemplate(call, 0);
            return;
        }
        QString error;
        const std::optional<QList<WindowObject>> objects =
                windowObjects(args.value(QStringLiteral("objects")).toObject(), { }, &error);
        if (!objects) {
            call.fail(error);
            return;
        }
        QmlSource source;
        source.text = args.value(QStringLiteral("qml")).toString();
        source.url = QUrl(QStringLiteral("ui_open_qml-%1.qml").arg(m_created + 1));
        source.defaultTitle = QStringLiteral("Sonde window %1").arg(m_created + 1);
        // Text can still load library files by path; those are checked like a template's.
        m_guard.begin(locate());
        QList<TrustFile> untrusted;
        const ToolResult result = openWindow(args, source, *objects, &untrusted);
        if (untrusted.isEmpty()) {
            call.finish(result);
        } else {
            call.fail(untrustedReply(QStringLiteral("(QML text)"), untrusted, locate()));
        }
    }

    /// @brief The ui_close tool.
    ToolResult close(const QJsonObject &args)
    {
        if (args.value(QStringLiteral("all")).toBool()) {
            const qsizetype n = m_windows.size();
            for (const OpenWindow &w : std::exchange(m_windows, { }))
                destroy(w);
            return ToolResult::text(QStringLiteral("Closed %1 window(s)").arg(n));
        }
        if (!args.contains(QStringLiteral("window"))) {
            return ToolResult::error(
                    QStringLiteral("Give 'window' (the id ui_open_qml returned) or 'all': true"));
        }
        QString error;
        const qsizetype i = indexOf(args.value(QStringLiteral("window")).toString(), &error);
        if (i < 0)
            return ToolResult::error(error);
        const OpenWindow w = m_windows.takeAt(i);
        const QString what = Gui::describeWindow(w.window);
        destroy(w);
        return ToolResult::text(QStringLiteral("Closed %1").arg(what));
    }

    /// @brief The qml_templates tool.
    ToolResult list(const QJsonObject &args) const
    {
        const Locations where = locate();
        if (args.contains(QStringLiteral("name")))
            return read(args, where);
        const QList<LibraryFile> files = scanLibraries(where);
        QStringList templates;
        QStringList components;
        QJsonArray templatesJson;
        QJsonArray componentsJson;
        for (const LibraryFile &f : files) {
            (f.component ? components : templates) << listLine(f);
            (f.component ? componentsJson : templatesJson).append(listJson(f));
        }
        const QString none = QStringLiteral("- none");
        QString text =
                QStringLiteral("%1\nUser library: %2\nTrust file: %3\n\nTemplates (open one "
                               "with ui_open_qml {\"template\": \"<name>\"}):\n%4\n\nComponents "
                               "(templates import them with `import \"components\"`):\n%5")
                        .arg(projectLibraryLine(where), where.user, where.trustFile,
                             templates.isEmpty() ? none : templates.join(u'\n'),
                             components.isEmpty() ? none : components.join(u'\n'));
        QJsonObject structured{ { QStringLiteral("projectLibrary"), where.project },
                                { QStringLiteral("userLibrary"), where.user },
                                { QStringLiteral("trustFile"), where.trustFile },
                                { QStringLiteral("templates"), templatesJson },
                                { QStringLiteral("components"), componentsJson } };
        if (!where.configNote.isEmpty()) {
            text += QStringLiteral("\n\nNote: ") + where.configNote;
            structured.insert(QStringLiteral("notes"), QJsonArray{ where.configNote });
        }
        return ToolResult::text(text).setStructuredContent(structured);
    }

    /// @brief The qml_template_save tool.
    ToolResult save(const QJsonObject &args)
    {
        const QString name = args.value(QStringLiteral("name")).toString();
        const bool component = args.value(QStringLiteral("component")).toBool();
        const QByteArray data = args.value(QStringLiteral("qml")).toString().toUtf8();
        QString error;
        const std::optional<Library> library = libraryArgument(args, &error);
        if (!library || !checkName(name, component, &error))
            return ToolResult::error(error);
        if (data.size() > kMaxFileBytes) {
            return ToolResult::error(QStringLiteral("The QML is %1 bytes; the most is %2")
                                             .arg(data.size())
                                             .arg(kMaxFileBytes));
        }
        if (!component && !parseHeader(QString::fromUtf8(data), &error))
            return ToolResult::error(QStringLiteral("Not saved. ") + error);
        const Locations where = locate();
        if (where.directory(*library).isEmpty()) {
            return ToolResult::error(projectLibraryLine(where)
                                     + QStringLiteral(". Save to library 'user' instead?"));
        }
        const QString path = filePath(where.directory(*library), name, component);
        if (QFileInfo::exists(path) && !args.value(QStringLiteral("replace")).toBool()) {
            return ToolResult::error(
                    QStringLiteral("%1 exists; pass 'replace': true to overwrite it").arg(path));
        }
        if (!compiles(data, path, &error))
            return ToolResult::error(QStringLiteral("Not saved: the QML has errors:\n") + error);
        if (!write(path, data, &error))
            return ToolResult::error(error);

        TrustFile saved;
        saved.name = component ? QStringLiteral("components/%1.qml").arg(name) : name;
        saved.path = Instance::canonicalPath(path);
        saved.sha256 = sha256(data);
        const bool trusted =
                TrustStore(where.trustFile)
                        .trust({ saved }, false, where.scopeKey(), QStringLiteral("saved"), &error);
        clearCache();
        QString text = QStringLiteral("Saved %1 to %2. It is trusted in this checkout only.")
                               .arg(name, path);
        if (!trusted)
            text = QStringLiteral("Saved %1 to %2, but not trusted: %3").arg(name, path, error);
        text += component
                ? QStringLiteral(" Templates in the same library use it after "
                                 "`import \"components\"`.")
                : QStringLiteral(" Open it with ui_open_qml {\"template\": \"%1\"}.").arg(name);
        return ToolResult::text(text);
    }

    /// @brief The qml_template_delete tool.
    ToolResult remove(const QJsonObject &args)
    {
        const QString name = args.value(QStringLiteral("name")).toString();
        const bool component = args.value(QStringLiteral("component")).toBool();
        QString error;
        const std::optional<Library> library = libraryArgument(args, &error);
        if (!library || !checkName(name, component, &error))
            return ToolResult::error(error);
        const Locations where = locate();
        const QString dir = where.directory(*library);
        const QString path = dir.isEmpty() ? QString() : filePath(dir, name, component);
        if (path.isEmpty() || !QFileInfo::exists(path)) {
            return ToolResult::error(QStringLiteral("No %1 '%2' in the %3 library (see "
                                                    "qml_templates)")
                                             .arg(component ? QStringLiteral("component")
                                                            : QStringLiteral("template"),
                                                  name, libraryName(*library)));
        }
        if (!QFile::remove(path))
            return ToolResult::error(QStringLiteral("Cannot delete %1").arg(path));
        clearCache();
        return ToolResult::text(QStringLiteral("Deleted %1").arg(path));
    }

private:
    /// @brief The engine the windows run in, created on first use, with the library guard.
    QQmlEngine *engine()
    {
        if (!m_engine) {
            m_engine = new QQmlEngine(this);
            m_engine->addUrlInterceptor(&m_guard);
        }
        return m_engine;
    }

    /// @brief Forgets compiled QML, so the next load reads the files (and checks them) again.
    void clearCache()
    {
        if (m_engine)
            m_engine->clearComponentCache();
    }

    /// @brief qml_templates with a name: that file's source.
    static ToolResult read(const QJsonObject &args, const Locations &where)
    {
        const QString name = args.value(QStringLiteral("name")).toString();
        const bool component = args.value(QStringLiteral("component")).toBool();
        QString error;
        if (!checkName(name, component, &error))
            return ToolResult::error(error);
        QList<Library> libraries{ Library::Project, Library::User };
        if (args.contains(QStringLiteral("library"))) {
            const std::optional<Library> library = libraryArgument(args, &error);
            if (!library)
                return ToolResult::error(error);
            libraries = { *library };
        }
        for (const Library library : libraries) {
            const QString dir = where.directory(library);
            if (dir.isEmpty() || !QFileInfo::exists(filePath(dir, name, component)))
                continue;
            const LibraryFile f = readLibraryFile(where, name, library, component);
            return ToolResult::text(listLine(f) + QStringLiteral("\nFile: %1\n\n").arg(f.path)
                                    + QString::fromUtf8(f.data))
                    .setStructuredContent(listJson(f));
        }
        return ToolResult::error(
                QStringLiteral("No %1 '%2' (see qml_templates)")
                        .arg(component ? QStringLiteral("component") : QStringLiteral("template"),
                             name));
    }

    /// @brief Compiles @p data as the file @p path would be, without creating it.
    bool compiles(const QByteArray &data, const QString &path, QString *error)
    {
        // Compiling runs no QML code, so the files it imports needn't be trusted yet.
        m_guard.end();
        clearCache();
        QQmlComponent component(engine());
        component.setData(data, QUrl::fromLocalFile(path));
        m_guard.begin(locate());
        clearCache();
        if (component.isLoading()) {
            *error = QStringLiteral("it loads something asynchronously (a network import?)");
            return false;
        }
        if (component.isError()) {
            *error = errorLines(component.errors()).join(u'\n');
            return false;
        }
        return true;
    }

    /// @brief Writes @p data to @p path, creating its directory.
    static bool write(const QString &path, const QByteArray &data, QString *error)
    {
        QSaveFile out(path);
        if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !out.open(QIODevice::WriteOnly)
            || out.write(data) != data.size() || !out.commit()) {
            *error = QStringLiteral("Cannot write %1: %2").arg(path, out.errorString());
            return false;
        }
        return true;
    }

    /// @brief ui_open_qml with a template; @p round counts the trust requests so far.
    void openTemplate(const ToolCall &call, int round)
    {
        const QJsonObject args = call.arguments();
        const QString name = args.value(QStringLiteral("template")).toString();
        QString error;
        if (!checkName(name, false, &error)) {
            call.fail(error);
            return;
        }
        const Locations where = locate();
        std::optional<LibraryFile> found;
        for (const Library library : { Library::Project, Library::User }) {
            const QString dir = where.directory(library);
            if (!dir.isEmpty() && QFileInfo::exists(filePath(dir, name, false))) {
                found = readLibraryFile(where, name, library, false);
                break;
            }
        }
        if (!found) {
            call.fail(QStringLiteral("No template '%1' (qml_templates lists them)").arg(name));
            return;
        }
        if (!found->header) {
            call.fail(QStringLiteral("Template '%1' has a broken header: %2")
                              .arg(name, found->headerError));
            return;
        }
        const std::optional<QList<WindowObject>> objects = windowObjects(
                args.value(QStringLiteral("objects")).toObject(), found->header->objects, &error);
        if (!objects) {
            call.fail(error);
            return;
        }
        QmlSource source;
        source.url = QUrl::fromLocalFile(found->path);
        source.defaultTitle = name;
        source.notes << QStringLiteral("Template: %1 (%2 library, %3)")
                                .arg(name, libraryName(found->library), found->path);
        if (round > 0)
            source.notes << QStringLiteral("The user trusted it when the application asked.");
        const QString writtenFor = found->header->writtenFor;
        if (!writtenFor.isEmpty() && writtenFor != m_server->serverName()) {
            source.notes << QStringLiteral("It was written for %1, not %2: check that it shows "
                                           "what you expect.")
                                    .arg(writtenFor, m_server->serverName());
        }

        // Check the template itself before the engine reads it; its imports are checked
        // by the guard as the engine loads them.
        m_guard.begin(where);
        QList<TrustFile> untrusted;
        ToolResult result;
        if (m_guard.check(found->path)) {
            result = openWindow(args, source, *objects, &untrusted);
        } else {
            untrusted = m_guard.untrusted();
        }
        if (untrusted.isEmpty()) {
            call.finish(result);
        } else {
            askForTrust(call, untrusted, round);
        }
    }

    /// @brief Asks the application's user to trust @p files, or refuses the call.
    void askForTrust(const ToolCall &call, const QList<TrustFile> &files, int round)
    {
        const QString name = call.arguments().value(QStringLiteral("template")).toString();
        const Locations where = locate();
        if (round >= kMaxTrustRounds || !m_trust->hasHandler()) {
            call.fail(untrustedReply(name, files, where));
            return;
        }
        const QPointer<QmlWindows> self(this);
        const TrustRequest request = TrustRequestPrivate::create(
                name, files, [self, call, files, where, round](bool granted, TrustScope scope) {
                    if (!self || call.isFinished())
                        return;
                    if (!granted) {
                        call.fail(QStringLiteral("The user declined to trust the files of "
                                                 "template '%1'")
                                          .arg(call.arguments()
                                                       .value(QStringLiteral("template"))
                                                       .toString()));
                        return;
                    }
                    QString error;
                    if (!TrustStore(where.trustFile)
                                 .trust(files, scope == TrustScope::Everywhere, where.scopeKey(),
                                        QStringLiteral("app"), &error)) {
                        call.fail(error);
                        return;
                    }
                    self->openTemplate(call, round + 1);
                });
        QTimer::singleShot(kTrustAnswerMs, call.context(), [call, request] {
            TrustRequestPrivate::expire(request);
            call.fail(QStringLiteral("The application asked the user to trust the template, and "
                                     "they didn't answer within %1 minutes")
                              .arg(kTrustAnswerMs / 60000));
        });
        call.onCancelled([request] { TrustRequestPrivate::expire(request); });
        Q_EMIT m_trust->trustRequested(request);
    }

    /// @brief The objects to give a window: @p defaults (a template's), replaced or added
    ///        to by the call's @p objects. Nothing, with @p error set, if one is invalid.
    static std::optional<QList<WindowObject>>
    windowObjects(const QJsonObject &objects, const QList<ObjectSlot> &defaults, QString *error)
    {
        QList<WindowObject> result;
        for (const ObjectSlot &slot : defaults)
            result << WindowObject{ slot, true };
        for (auto it = objects.begin(); it != objects.end(); ++it) {
            if (!isObjectName(it.key())) {
                *error = QStringLiteral("'%1' can't be a name in QML: use a lower-case identifier "
                                        "other than 'sonde' and 'qtmcp'")
                                 .arg(it.key());
                return std::nullopt;
            }
            if (!it.value().isString()) {
                *error = QStringLiteral("objects.%1 must be an object spec (a string)")
                                 .arg(it.key());
                return std::nullopt;
            }
            // A spec the caller gives is meant to be found, even for an optional object.
            const WindowObject given{ ObjectSlot{ it.key(), it.value().toString(), false }, false };
            const auto same = std::find_if(result.begin(), result.end(),
                                           [&](const auto &o) { return o.slot.name == it.key(); });
            if (same == result.end()) {
                result << given;
            } else {
                *same = given;
            }
        }
        return result;
    }

    /// @brief Makes @p objects context properties of @p w; optional ones not found are null
    ///        and listed in @p missing. @return False, with @p error set, if a required one
    ///        isn't found.
    static bool addObjects(const QList<WindowObject> &objects, OpenWindow *w, QStringList *missing,
                           QString *error)
    {
        for (const WindowObject &o : objects) {
            QString findError;
            QObject *found = find(o.slot.spec, &findError);
            if (found) {
                w->context->setContextProperty(o.slot.name, found);
                w->objects << QStringLiteral("%1 = %2").arg(o.slot.name, describe(found));
            } else if (o.slot.optional) {
                w->context->setContextProperty(o.slot.name,
                                               QVariant::fromValue<QObject *>(nullptr));
                *missing << QStringLiteral("%1 (%2)").arg(o.slot.name, o.slot.spec);
            } else {
                *error = QStringLiteral("objects.%1: %2").arg(o.slot.name, findError);
                if (o.fromTemplate) {
                    *error += QStringLiteral(". That is the template's default, which may be "
                                             "out of date: pass objects.%1 to name the object")
                                      .arg(o.slot.name);
                }
                return false;
            }
        }
        return true;
    }

    /// @brief Creates and shows a window from @p source. If a library file it loads isn't
    ///        trusted, creates nothing and returns those files in @p untrusted.
    ToolResult openWindow(const QJsonObject &args, const QmlSource &source,
                          const QList<WindowObject> &objects, QList<TrustFile> *untrusted)
    {
        QString error;
        const qsizetype replaced = replacedIndex(args, &error);
        if (!error.isEmpty())
            return ToolResult::error(error);
        if (replaced < 0 && m_windows.size() >= kMaxWindows) {
            return ToolResult::error(
                    QStringLiteral("Too many windows open (limit %1); close some with ui_close")
                            .arg(kMaxWindows));
        }
        OpenWindow w;
        w.context = new QQmlContext(engine()->rootContext(), this);
        QStringList missing;
        if (!addObjects(objects, &w, &missing, &error)) {
            delete w.context;
            return ToolResult::error(error);
        }
        m_bridge->follow(m_server->eventSources());
        m_followTimer.start();
        w.context->setContextProperty(QStringLiteral("sonde"), m_bridge);
        // Its name before the rename to Sonde, until 0.6 (design 0026).
        w.context->setContextProperty(QStringLiteral("qtmcp"), m_bridge);

        QStringList warnings;
        static const QRegularExpression oldName(QStringLiteral("\\bqtmcp\\b"));
        QString text = source.text;
        if (text.isNull() && source.url.isLocalFile()) {
            QFile file(source.url.toLocalFile());
            if (file.open(QIODevice::ReadOnly))
                text = QString::fromUtf8(file.readAll());
        }
        if (oldName.match(text).hasMatch()) {
            warnings << QStringLiteral("this QML uses `qtmcp`, the old name of `sonde`, which "
                                       "works until Sonde 0.6: write `sonde`");
        }
        const auto collect = connect(
                engine(), &QQmlEngine::warnings, this,
                [&warnings](const QList<QQmlError> &list) { warnings << errorLines(list); });
        QObject *root = create(source, w.context, &error);
        disconnect(collect);
        *untrusted = m_guard.untrusted();
        if (!untrusted->isEmpty() || !root) {
            delete root;
            delete w.context;
            return ToolResult::error(error);
        }
        w.window = windowFor(root);
        if (replaced >= 0)
            destroy(m_windows.takeAt(replaced));
        show(w.window, args, source.defaultTitle);
        m_windows << w;
        QStringList notes = source.notes;
        if (!missing.isEmpty()) {
            notes << QStringLiteral("Not found, so null: ") + missing.join(QStringLiteral("; "));
        }
        return reply(w, notes, warnings);
    }

    /// @brief The index of the window named by @p spec (id, title or objectName) among ours, or -1 with @p error set.
    qsizetype indexOf(const QString &spec, QString *error) const
    {
        // A window id, title or objectName, as the other tools' "window" argument.
        const QObject *o = Gui::findWindow(spec, error);
        if (!o)
            return -1;
        for (qsizetype i = 0; i < m_windows.size(); ++i) {
            if (m_windows.at(i).window == o)
                return i;
        }
        QStringList ours;
        for (const OpenWindow &w : m_windows)
            ours << Gui::describeWindow(w.window);
        *error = QStringLiteral("%1 was not opened by ui_open_qml. Windows it opened: %2")
                         .arg(describe(o),
                              ours.isEmpty() ? QStringLiteral("none")
                                             : ours.join(QStringLiteral("; ")));
        return -1;
    }

    /// @brief The index of the window the "replace" argument names, -1 if none (with @p error set if invalid).
    qsizetype replacedIndex(const QJsonObject &args, QString *error) const
    {
        if (!args.contains(QStringLiteral("replace")))
            return -1;
        return indexOf(args.value(QStringLiteral("replace")).toString(), error);
    }

    /// @brief Compiles and creates @p source in @p context. @return The root object, or nullptr with @p error set.
    QObject *create(const QmlSource &source, QQmlContext *context, QString *error)
    {
        // A template, or a component it imports, may have changed since it was last loaded.
        clearCache();
        ++m_created;
        QQmlComponent component(engine());
        if (source.text.isNull()) {
            component.loadUrl(source.url);
        } else {
            component.setData(source.text.toUtf8(), source.url);
        }
        if (component.isLoading()) {
            *error = QStringLiteral("The QML loads something asynchronously (a network import?), "
                                    "which is not supported");
            return nullptr;
        }
        QObject *root = component.isReady() ? component.create(context) : nullptr;
        if (!root) {
            *error = QStringLiteral("The QML has errors:\n")
                    + errorLines(component.errors()).join(QLatin1Char('\n'));
            return nullptr;
        }
        if (!qobject_cast<QQuickWindow *>(root) && !qobject_cast<QQuickItem *>(root)) {
            *error = QStringLiteral("The root object is a %1; it must be a Window or an Item")
                             .arg(QString::fromLatin1(root->metaObject()->className()));
            delete root;
            return nullptr;
        }
        return root;
    }

    /// @brief The window to show for @p root: root itself, or a new window holding the Item.
    static QQuickWindow *windowFor(QObject *root)
    {
        if (auto *window = qobject_cast<QQuickWindow *>(root))
            return window;
        auto *item = qobject_cast<QQuickItem *>(root);
        auto *window = new QQuickWindow;
        item->setParent(window);
        item->setParentItem(window->contentItem());
        const QSize itemSize(qRound(item->width()), qRound(item->height()));
        window->resize(itemSize.width() > 0 && itemSize.height() > 0 ? itemSize : kDefaultSize);
        const QPointer<QQuickItem> guarded(item);
        const auto fit = [window, guarded] {
            if (guarded)
                guarded->setSize(window->size());
        };
        QObject::connect(window, &QWindow::widthChanged, item, fit);
        QObject::connect(window, &QWindow::heightChanged, item, fit);
        fit();
        return window;
    }

    /// @brief Applies the title, size and flags, sets the transient parent, and shows @p w.
    void show(QQuickWindow *w, const QJsonObject &args, const QString &defaultTitle)
    {
        // Shown here, whatever the QML said, so the flags apply from the start.
        w->setVisible(false);
        w->setProperty(kMarker, true);
        if (args.contains(QStringLiteral("title"))) {
            w->setTitle(args.value(QStringLiteral("title")).toString());
        } else if (w->title().isEmpty()) {
            w->setTitle(defaultTitle);
        }
        QSize size = w->size().isEmpty() ? kDefaultSize : w->size();
        if (args.contains(QStringLiteral("width")))
            size.setWidth(qBound(kMinEdge, args.value(QStringLiteral("width")).toInt(), kMaxEdge));
        if (args.contains(QStringLiteral("height"))) {
            size.setHeight(
                    qBound(kMinEdge, args.value(QStringLiteral("height")).toInt(), kMaxEdge));
        }
        w->resize(size);
        // Not taking focus keeps keyboard tests on the application's own windows.
        w->setFlag(Qt::WindowDoesNotAcceptFocus,
                   !args.value(QStringLiteral("acceptFocus")).toBool());
        // With a transient parent the window is not a "primary" window, so it
        // never keeps the application running after its own windows close.
        QWindow *appWindow = applicationWindow();
        w->setTransientParent(appWindow);
        // QML can refuse a close (onClosing: close.accepted = false), and QQuickCloseEvent is
        // private API, so look on the next turn of the event loop whether the window really went.
        connect(w, &QQuickWindow::closing, this, [this, window = QPointer<QQuickWindow>(w)] {
            QTimer::singleShot(0, this, [this, window] {
                if (window && !window->isVisible())
                    forget(window);
            });
        });
        w->show();
        // Some platforms (offscreen, some window managers) activate a new window
        // regardless of the flag; give focus back to the application's window.
        if (!args.value(QStringLiteral("acceptFocus")).toBool() && appWindow
            && QGuiApplication::focusWindow() == w)
            appWindow->requestActivate();
    }

    /// @brief The application's own main or focused window (not one of ours), or nullptr.
    static QWindow *applicationWindow()
    {
        QWindow *focus = QGuiApplication::focusWindow();
        if (focus && focus->property(kMarker).toBool())
            focus = focus->transientParent();
        if (focus)
            return focus;
        const auto windows = QGuiApplication::topLevelWindows();
        for (QWindow *w : windows) {
            if (w->isVisible() && !w->transientParent() && !w->property(kMarker).toBool())
                return w;
        }
        return nullptr;
    }

    /// @brief The reply to ui_open_qml.
    static ToolResult reply(const OpenWindow &w, const QStringList &notes,
                            const QStringList &warnings)
    {
        const QString id = idFor(w.window);
        QString text =
                QStringLiteral("Opened %1 (%2x%3). Close it with ui_close {\"window\": \"%4\"}; "
                               "screenshot and object_tree work on it too.")
                        .arg(Gui::describeWindow(w.window))
                        .arg(w.window->width())
                        .arg(w.window->height())
                        .arg(id);
        if (!w.objects.isEmpty())
            text += QStringLiteral("\nObjects: ") + w.objects.join(QStringLiteral("; "));
        for (const QString &note : notes)
            text += u'\n' + note;
        if (!warnings.isEmpty()) {
            text += QStringLiteral("\nWarnings while creating it:\n")
                    + warnings.join(QLatin1Char('\n'));
        }
        return ToolResult::text(text).setStructuredContent(
                { { QStringLiteral("window"), id },
                  { QStringLiteral("width"), w.window->width() },
                  { QStringLiteral("height"), w.window->height() },
                  { QStringLiteral("warnings"), QJsonArray::fromStringList(warnings) } });
    }

    /// @brief Forgets the window @p window (closed by the user) and deletes it later.
    void forget(const QQuickWindow *window)
    {
        for (qsizetype i = 0; i < m_windows.size(); ++i) {
            if (m_windows.at(i).window == window) {
                const OpenWindow closed = m_windows.takeAt(i);
                closed.window->deleteLater();
                if (closed.context)
                    closed.context->deleteLater();
                return;
            }
        }
    }

    /// @brief Destroys @p w's window (and with it the QML objects) and context.
    static void destroy(const OpenWindow &w)
    {
        delete w.window.data();
        delete w.context.data();
    }

    Server *m_server; ///< The server whose event sources the windows see.
    QmlEventBridge *m_bridge; ///< The `sonde` context property (a child).
    QmlTemplateTrust *m_trust; ///< Asks the application's user for trust (a child of the server).
    LibraryGuard m_guard; ///< Checks library files as the engine loads them.
    QQmlEngine *m_engine = nullptr; ///< Engine for the windows (a child), created on first use.
    QList<OpenWindow> m_windows; ///< Open windows, oldest first.
    QTimer m_followTimer; ///< Picks up event sources added later, while windows are open.
    int m_created = 0; ///< Windows created so far, for names.
};

/// @brief Registers ui_open_qml on @p server.
void addOpenTool(Server &server, QmlWindows *windows)
{
    ToolDefinition open;
    open.name = QStringLiteral("ui_open_qml");
    open.title = QStringLiteral("Open a QML window");
    open.description =
            QStringLiteral(
                    "Open a window of your own inside the application, written in QML, e.g. to "
                    "visualize live state next to the real UI. Give the QML in 'qml', or the "
                    "name of a saved template in 'template' (see qml_templates; look there "
                    "before writing a new window). The root must be a Window or an Item "
                    "(wrapped in a window). Pass application objects in 'objects' as {name: "
                    "object spec}; the QML can then bind to their properties (`text: "
                    "orders.count`), react to their signals (`Connections { target: orders; "
                    "function onChanged() {} }`), or show their models. A template's header "
                    "gives default specs; 'objects' replaces them by name. A name becomes null "
                    "if its object is destroyed. `sonde` is also available: `Connections { "
                    "target: sonde; function onEvent(e) { ... } }` receives every Sonde event "
                    "(Qt log, signal watches, ...) as {source, level, category, message, data}. "
                    "The window doesn't take focus (unless acceptFocus) and stays above its "
                    "application window. QML errors come back with line and column. Use "
                    "'replace' with a window's id or title to update it in place. At most %1 "
                    "windows. A template opens only if the user trusts its files; if not, the "
                    "reply says what they should run.")
                    .arg(kMaxWindows);
    open.inputSchema = Schema::object({
            { QStringLiteral("qml"),
              Schema::property("string",
                               QStringLiteral("QML document, e.g. \"import QtQuick\\nRectangle { "
                                              "width: 200; height: 80; Text { text: x.count } "
                                              "}\". Give this or 'template'.")) },
            { QStringLiteral("template"),
              Schema::property("string",
                               QStringLiteral("Name of a saved template (qml_templates lists "
                                              "them). Give this or 'qml'.")) },
            { QStringLiteral("objects"),
              Schema::property("object",
                               QStringLiteral("Application objects to pass in: {\"name\": "
                                              "\"object spec\"}. Names are lower-case "
                                              "identifiers.")) },
            { QStringLiteral("title"),
              Schema::property("string",
                               QStringLiteral("Window title (default: the QML's, else the "
                                              "template's name or 'Sonde window N').")) },
            { QStringLiteral("width"),
              Schema::property("integer",
                               QStringLiteral("Window width (default: the QML's, or 400).")) },
            { QStringLiteral("height"),
              Schema::property("integer",
                               QStringLiteral("Window height (default: the QML's, or 300).")) },
            { QStringLiteral("replace"),
              Schema::property("string",
                               QStringLiteral("Id or title of a window opened earlier to replace "
                                              "(kept if the new QML has errors).")) },
            { QStringLiteral("acceptFocus"),
              Schema::property("boolean",
                               QStringLiteral("Let the window take keyboard focus, for "
                                              "interactive controls (default false).")) },
    });
    server.addAsyncTool(open, [windows](const ToolCall &call) { windows->open(call); });
}

/// @brief Registers qml_templates, qml_template_save and qml_template_delete on @p server.
void addLibraryTools(Server &server, QmlWindows *windows)
{
    const auto nameProperty = Schema::property(
            "string",
            QStringLiteral("A template's name (lower case, digits and '-'), or with 'component' "
                           "a component's QML type name (e.g. 'Plot')."));
    const auto componentProperty = Schema::property(
            "boolean",
            QStringLiteral("A component in the library's components/ directory, not a template "
                           "(default false)."));
    const auto libraryProperty = Schema::property(
            "string",
            QStringLiteral("'project' (.qtmcp/qml/ in the checkout, committed with the code) or "
                           "'user' (~/.config/sonde/qml/, for windows that suit any "
                           "application)."));

    ToolDefinition list;
    list.name = QStringLiteral("qml_templates");
    list.title = QStringLiteral("List saved QML windows");
    list.description = QStringLiteral(
            "List the saved QML windows (templates) and components in the project and user "
            "libraries: each template's description, the objects it expects with their default "
            "specs, and whether it is trusted here. With 'name', return that file's source. "
            "Look here before writing a new window for ui_open_qml.");
    list.inputSchema = Schema::object({ { QStringLiteral("name"), nameProperty },
                                        { QStringLiteral("component"), componentProperty },
                                        { QStringLiteral("library"), libraryProperty } });
    server.addTool(list, [windows](const QJsonObject &args) { return windows->list(args); });

    ToolDefinition save;
    save.name = QStringLiteral("qml_template_save");
    save.title = QStringLiteral("Save a QML window");
    save.description = QStringLiteral(
            "Save a QML window as a template, to open later with ui_open_qml {\"template\": "
            "name}, or a component that templates in the same library import with `import "
            "\"components\"`. A template starts with a header of comment lines: '// "
            "sonde-template', '// description: <one line>', then optionally '// object: <name> = "
            "<default object spec>' (name? if it may be missing) and '// written-for: "
            "<application>'. The QML is compiled first and not saved if it has errors. What "
            "you save is trusted in this checkout only; elsewhere the user has to trust it. "
            "Save when the user asks for something reusable.");
    save.inputSchema = Schema::object(
            { { QStringLiteral("name"), nameProperty },
              { QStringLiteral("qml"),
                Schema::property("string", QStringLiteral("The QML, at most 256 KiB.")) },
              { QStringLiteral("library"), libraryProperty },
              { QStringLiteral("component"), componentProperty },
              { QStringLiteral("replace"),
                Schema::property("boolean",
                                 QStringLiteral("Overwrite an existing file (default false).")) } },
            { QStringLiteral("name"), QStringLiteral("qml") });
    server.addTool(save, [windows](const QJsonObject &args) { return windows->save(args); });

    ToolDefinition remove;
    remove.name = QStringLiteral("qml_template_delete");
    remove.title = QStringLiteral("Delete a saved QML window");
    remove.description = QStringLiteral("Delete a template or component from a library.");
    remove.inputSchema = Schema::object({ { QStringLiteral("name"), nameProperty },
                                          { QStringLiteral("library"), libraryProperty },
                                          { QStringLiteral("component"), componentProperty } },
                                        { QStringLiteral("name") });
    server.addTool(remove, [windows](const QJsonObject &args) { return windows->remove(args); });
}

} // namespace

QmlTemplateTrust *installQmlWindowTools(Server &server)
{
    if (server.hasTool(QStringLiteral("ui_open_qml"))) {
        return server.findChild<QmlTemplateTrust *>(QStringLiteral("sondeTemplateTrust"),
                                                    Qt::FindDirectChildrenOnly);
    }
    // The windows are Qt Quick even in a Qt Widgets application, and mouse_click
    // {"object": ...}, object_layout and the like need Quick's item geometry.
    installQuickGuiIntegration();
    auto *windows = new QmlWindows(&server);
    addOpenTool(server, windows);
    addLibraryTools(server, windows);

    ToolDefinition close;
    close.name = QStringLiteral("ui_close");
    close.title = QStringLiteral("Close a QML window");
    close.description = QStringLiteral("Close a window opened with ui_open_qml, or all of them.");
    close.inputSchema = Schema::object({
            { QStringLiteral("window"),
              Schema::property("string",
                               QStringLiteral("Id or title of a window from ui_open_qml.")) },
            { QStringLiteral("all"),
              Schema::property("boolean",
                               QStringLiteral("Close every such window (default false).")) },
    });
    server.addTool(close, [windows](const QJsonObject &args) { return windows->close(args); });
    return windows->trust();
}

} // namespace Sonde

#include "qmlwindowtools.moc"
