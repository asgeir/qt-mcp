#pragma once

/// @file qmlwindowtools.h
/// @brief The ui_open / ui_close tools: windows written in QML by the client.

#include <sonde/expected.h>
#include <sonde/qmltemplatetrust.h>
#include <sonde/sonde_quick_export.h>
#include <sonde/server.h>

namespace Sonde {

/// @brief Registers ui_open, ui_close and the template library tools
///        (ui_template_list, ui_template_save, ui_template_delete) on @p server.
///
/// ui_open lets a client (typically an AI agent) open a window of its own
/// inside the application, written in QML, to visualize what is happening:
/// application objects named by object spec are passed in as context
/// properties, so the QML binds to their live properties and signals, and a
/// `sonde` object re-emits Sonde's events as a QML signal. ui_close closes such
/// a window. The windows are ordinary top-level windows, so the other tools
/// (screenshot, object_tree, ...) work on them too.
///
/// The QML runs in an engine of its own, so the windows' lifetime doesn't
/// depend on the application's engines. Works in Qt Widgets applications as
/// well, as long as they link Sonde::Quick: it registers the Qt Quick part of
/// installQuickIntegration() (item geometry, hit-testing, the item tree) so the
/// other tools work on the windows' items, but not QML debugging.
///
/// Windows can also be saved as named templates, in the project library
/// (`.sonde/qml/` in the checkout) or the user library (`~/.config/sonde/qml/`),
/// and opened again by name. A template opens only if the user trusts its
/// files' content: see QmlTemplateTrust and design 0023.
///
/// This executes client-supplied code with the application's privileges, like
/// object_invoke: install it in debug builds only.
///
/// @return The object that lets the application ask its user to trust a
///         template (owned by @p server). Calling it again returns the same one.
SONDE_QUICK_EXPORT QmlTemplateTrust *installQmlWindowTools(Server &server);

/// @brief Registers a library of templates compiled into the application, under @p name,
///        from the Qt resource directory @p resourcePath (such as ":/myapp/instruments").
///
/// Templates in it are opened by name with ui_open and listed by ui_template_list, like the
/// project and user libraries' (design 0034). Being part of the application, they need no
/// trust, and they can't be changed or deleted through the tools. Its `components/` folder is
/// what its templates import with `import "components"`, and `components/values/<Type>.qml`
/// draws values of that type in the instruments.
///
/// Libraries are searched in this order: the project library, the user library, the
/// application's libraries in the order they were added, then Sonde's own (`sonde`, the
/// instruments). A template hides one of the same name further down.
///
/// Call it on the GUI thread. A @p resourcePath that isn't a resource directory (a directory
/// on disk would skip trust), or a @p name that is taken, reserved ("project", "user",
/// "sonde") or not lower-case letters, digits and '-', is refused, with qCritical().
SONDE_QUICK_EXPORT Expected<void> addTemplateLibrary(const QString &name,
                                                     const QString &resourcePath);

} // namespace Sonde
