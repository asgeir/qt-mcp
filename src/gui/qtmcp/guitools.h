#pragma once

/// @file guitools.h
/// @brief Installers for the GUI tool sets (windows, screenshots, input).

#include <qtmcp/qtmcp_gui_export.h>
#include <qtmcp/server.h>

namespace QtMcp {

/// @brief Registers app_info, list_windows, window_resize, screenshot, object_at,
///        object_layout and layout_overflow.
QTMCP_GUI_EXPORT void installWindowTools(Server &server);

/// @brief Registers mouse_click, mouse_move, mouse_drag, mouse_scroll,
///        key_press and type_text.
///
/// Input goes through the QPA entry points QtTest uses, so it gets normal
/// QGuiApplication processing (double clicks, enter/leave, popups, modality,
/// shortcuts).
QTMCP_GUI_EXPORT void installInputTools(Server &server);

/// @brief Registers list_actions: the application's QActions (and Qt Quick
///        Controls Actions) with their menu paths, shortcuts and state.
QTMCP_GUI_EXPORT void installActionTools(Server &server);

/// @brief Registers model_read and model_locate: the data in item models (through
///        their views), and where a cell is on screen.
QTMCP_GUI_EXPORT void installModelTools(Server &server);

/// @brief Registers everything above, the QObject introspection tools, a
///        LogEventSource that feeds Qt log output to the events tools, and a
///        StallEventSource that reports when the main thread was blocked.
///
/// With the environment variable QTMCP_NON_NATIVE_DIALOGS=1, it also sets
/// Qt::AA_DontUseNativeDialogs, so file and colour dialogs are Qt's own, which
/// the tools can see and drive, instead of the platform's.
///
/// Also call installWidgetsIntegration() and/or installQuickIntegration() if
/// the application uses those modules. Safe to call more than once.
QTMCP_GUI_EXPORT void installStandardTools(Server &server);

} // namespace QtMcp
