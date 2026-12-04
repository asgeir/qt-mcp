#pragma once

/// @file handoverpanel_p.h
/// @brief Private: the hand-over panel in a Qt Widgets window (design 0048).

#include <QtCore/QObject>

class QWidget;

namespace Sonde {

/// @brief A hand-over panel over a corner of @p top, following @p state (a HandoverState).
/// @return The panel, or nullptr if @p state isn't a HandoverState.
QObject *createHandoverPanelWidget(QWidget *top, QObject *state);

} // namespace Sonde
