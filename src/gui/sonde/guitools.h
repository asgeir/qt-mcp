#pragma once

/// @file guitools.h
/// @brief Installers for the GUI tool sets (windows, screenshots, input).

#include <sonde/global.h>
#include <sonde/sonde_gui_export.h>
#include <sonde/server.h>

namespace Sonde {

/// @brief Registers app_info, window_list, window_resize, screenshot, object_at,
///        layout_explain and layout_overflow.
SONDE_GUI_EXPORT void installWindowTools(Server &server);

/// @brief Registers input_click, input_move, input_drag, input_scroll,
///        input_keys and input_text.
///
/// Input goes through the QPA entry points QtTest uses, so it gets normal
/// QGuiApplication processing (double clicks, enter/leave, popups, modality,
/// shortcuts).
SONDE_GUI_EXPORT void installInputTools(Server &server);

/// @brief Registers action_list: the application's QActions (and Qt Quick
///        Controls Actions) with their menu paths, shortcuts and state.
SONDE_GUI_EXPORT void installActionTools(Server &server);

/// @brief Registers model_read and model_locate: the data in item models (through
///        their views), and where a cell is on screen.
SONDE_GUI_EXPORT void installModelTools(Server &server);

/// @brief Registers everything above, the QObject introspection tools, a
///        LogEventSource that feeds Qt log output to the events tools, and a
///        StallEventSource that reports when the main thread was blocked.
///
/// With the environment variable SONDE_NON_NATIVE_DIALOGS=1, it also sets
/// Qt::AA_DontUseNativeDialogs, so file and colour dialogs are Qt's own, which
/// the tools can see and drive, instead of the platform's.
///
/// Also call installWidgetsIntegration() and/or installQuickIntegration() if
/// the application uses those modules. Safe to call more than once.
SONDE_GUI_EXPORT void installStandardTools(Server &server);

} // namespace Sonde
