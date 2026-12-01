#pragma once

/// @file toolrenames_p.h
/// @brief Private: the tools renamed in Sonde 0.5 (design 0027), whose old names are still
///        accepted, unlisted, until 0.6.

#include <QtCore/QStringView>

#include <array>
#include <utility>

namespace Sonde {

/// @brief Old name, new name.
inline constexpr std::array<std::pair<QStringView, QStringView>, 19> kRenamedTools{ {
        { u"list_windows", u"window_list" },
        { u"screenshot", u"window_screenshot" },
        { u"object_set_property", u"object_set" },
        { u"object_layout", u"layout_explain" },
        { u"list_actions", u"action_list" },
        { u"mouse_click", u"input_click" },
        { u"mouse_move", u"input_move" },
        { u"mouse_drag", u"input_drag" },
        { u"mouse_scroll", u"input_scroll" },
        { u"key_press", u"input_keys" },
        { u"type_text", u"input_text" },
        { u"wait_until", u"state_wait" },
        { u"signal_trace", u"signal_trace_start" },
        { u"events_read", u"event_read" },
        { u"events_wait", u"event_wait" },
        { u"ui_open_qml", u"ui_open" },
        { u"qml_templates", u"ui_template_list" },
        { u"qml_template_save", u"ui_template_save" },
        { u"qml_template_delete", u"ui_template_delete" },
} };

/// @brief The new name of tool @p oldName, or an empty view if it wasn't renamed.
constexpr QStringView renamedTool(QStringView oldName)
{
    for (const auto &[from, to] : kRenamedTools) {
        if (from == oldName)
            return to;
    }
    return { };
}

} // namespace Sonde
