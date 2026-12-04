#pragma once

/// @file handoverpanel_p.h
/// @brief Private: the hand-over panel in a Qt Quick window (design 0048).

#include <sonde/expected.h>

#include <QtCore/QObject>

class QQuickWindow;

namespace Sonde {

/// @brief A hand-over panel over a corner of @p window's contents, following @p state
///        (a HandoverState): a QML item above the window's other items.
/// @return The panel, or a failure if it couldn't be made.
Expected<QObject *> createHandoverPanelItem(QQuickWindow *window, QObject *state);

} // namespace Sonde
