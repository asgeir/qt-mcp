#pragma once

/// @file jsvalues_p.h
/// @brief Private: how variantToJson() reads a JavaScript value (design 0042).
///        Sonde::Core doesn't link QtQml, where QJSValue lives, so the Quick
///        library says how to unwrap one.

#include <sonde/global.h>

#include <QtCore/QVariant>

#include <functional>
#include <optional>

namespace Sonde::JsValues {

/// @brief What a JavaScript value held in @p value holds, as a plain QVariant
///        (a list, a map, a number, a string...); std::nullopt if @p value
///        holds no JavaScript value.
using Unwrapper = std::function<std::optional<QVariant>(const QVariant &value)>;

/// @brief Sets how variantToJson() unwraps JavaScript values. Call it on the
///        GUI thread, before the server answers.
SONDE_CORE_EXPORT void setUnwrapper(Unwrapper unwrapper);

/// @brief What @p value holds if it holds a JavaScript value, by the unwrapper
///        set; else std::nullopt.
std::optional<QVariant> unwrap(const QVariant &value);

} // namespace Sonde::JsValues
