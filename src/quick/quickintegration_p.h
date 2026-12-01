#pragma once

/// @file quickintegration_p.h
/// @brief The part of installQuickIntegration() that other Sonde::Quick code needs.

#include <sonde/sonde_quick_export.h>

namespace Sonde {

/// @brief Registers the GUI integration for QQuickWindow and QQuickItem (screenshots,
///        item geometry, hit-testing, the visual item tree), without QML debugging.
///
/// installQmlWindowTools() calls it, so the agent's QML windows work with the
/// input and window tools in a Qt Widgets application too. Safe to call more
/// than once.
void installQuickGuiIntegration();

/// @brief Whether a QML engine exists that installQuickIntegration() can find: a child of
///        the application object, or the engine of a Qt Quick window's QML items. (An
///        engine with no parent and no window yet can't be found.)
SONDE_QUICK_EXPORT bool qmlEngineExists();

} // namespace Sonde
