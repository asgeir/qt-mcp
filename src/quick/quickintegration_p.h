#pragma once

/// @file quickintegration_p.h
/// @brief The part of installQuickIntegration() that other QtMcp::Quick code needs.

namespace QtMcp {

/// @brief Registers the GUI integration for QQuickWindow and QQuickItem (screenshots,
///        item geometry, hit-testing, the visual item tree), without QML debugging.
///
/// installQmlWindowTools() calls it, so the agent's QML windows work with the
/// input and window tools in a Qt Widgets application too. Safe to call more
/// than once.
void installQuickGuiIntegration();

} // namespace QtMcp
