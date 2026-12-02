#pragma once

/// @file expected.h
/// @brief Sonde::Expected, Sonde::Unexpected and Sonde::Error: results that are a value or
///        an error (design 0031).
///
/// C++17 has no std::expected, so Sonde has its own, with only the part of std::expected's
/// interface that code is likely to use. Code written against it also compiles against
/// std::expected, which a later major version of Sonde may make it an alias of:
/// @code
/// Sonde::Expected<QWindow *> window = Sonde::Gui::findWindow(u"Settings"_s);
/// if (!window)
///     return Sonde::ToolResult::error(window.error().message);
/// (*window)->resize(800, 600);
/// @endcode

#include <sonde/global.h>

#include <QtCore/QString>

#include <optional>
#include <type_traits>
#include <utility>
#include <variant>

namespace Sonde {

/// @brief What kind of error an Error is.
enum class ErrorKind {
    /// It failed; Error::message says why.
    Failed,
    /// A GuiIntegration hook doesn't handle this object: ask the next integration. Only
    /// hooks return it; the Sonde::Gui functions that ask them never do.
    NotHandled,
};

/// @brief Why something failed.
///
/// A struct rather than a QString, so that it can get more fields, such as a code,
/// without breaking code that uses it.
struct Error
{
    QString message; ///< What went wrong, in a sentence for a person (or a model) to read.
    ErrorKind kind = ErrorKind::Failed; ///< What kind of error it is.
};

/// @brief Whether @p a and @p b are the same error: the same kind and message.
inline bool operator==(const Error &a, const Error &b)
{
    return a.kind == b.kind && a.message == b.message;
}
/// @brief Whether @p a and @p b are different errors.
inline bool operator!=(const Error &a, const Error &b)
{
    return !(a == b);
}

/// @brief An error, to construct an Expected from, as std::unexpected.
template <typename E>
class Unexpected
{
public:
    /// @brief Wraps @p error.
    explicit Unexpected(E error) : m_error(std::move(error)) { }

    /// @brief The error.
    const E &error() const & noexcept { return m_error; }
    /// @brief The error.
    E &error() & noexcept { return m_error; }
    /// @brief The error, moved out.
    E &&error() && noexcept { return std::move(m_error); }

private:
    E m_error; ///< The error.
};

/// @brief Deduces the error type: `Unexpected(Error{ ... })`.
template <typename E>
Unexpected(E) -> Unexpected<E>;

/// @brief A failure with @p message, to return as an Expected<T>.
inline Unexpected<Error> failure(QString message)
{
    return Unexpected(Error{ std::move(message), ErrorKind::Failed });
}

/// @brief "Not handled, ask the next integration", for GuiIntegration hooks to return.
inline Unexpected<Error> notHandled()
{
    return Unexpected(Error{ { }, ErrorKind::NotHandled });
}

namespace Detail {
/// @brief Stops the program: value() or error() was asked of the wrong alternative.
///        @p what is the function, @p problem what was wrong.
[[noreturn]] SONDE_CORE_EXPORT void badExpectedAccess(const char *what, const QString &problem);
} // namespace Detail

/// @brief A value of type @p T, or an error of type @p E, as std::expected.
///
/// Converts to true if it holds a value. value() and operator* on an error, and error() on a
/// value, are mistakes: value() stops the program with the error's message (std::expected
/// throws), and the others assert.
template <typename T, typename E = Error>
class Expected
{
    static_assert(!std::is_reference_v<T> && !std::is_void_v<T>,
                  "Expected<T&> doesn't exist; Expected<void> is specialised");

public:
    using value_type = T; ///< The value's type.
    using error_type = E; ///< The error's type.

    /// @brief A default-constructed value.
    Expected() : m_v(std::in_place_index<0>) { }
    /// @brief Holds @p value.
    // NOLINTNEXTLINE(cppcoreguidelines-explicit-constructor,misc-explicit-constructor): implicit, as std::expected's, so a function can return a value or failure()
    Expected(const T &value) : m_v(std::in_place_index<0>, value) { }
    /// @brief Holds @p value.
    // NOLINTNEXTLINE(cppcoreguidelines-explicit-constructor,misc-explicit-constructor): implicit, as std::expected's, so a function can return a value or failure()
    Expected(T &&value) : m_v(std::in_place_index<0>, std::move(value)) { }
    /// @brief Holds @p error's error.
    template <typename G>
    // NOLINTNEXTLINE(cppcoreguidelines-explicit-constructor,misc-explicit-constructor): implicit, as std::expected's, so a function can return a value or failure()
    Expected(const Unexpected<G> &error) : m_v(std::in_place_index<1>, error.error())
    {
    }
    /// @brief Holds @p error's error.
    template <typename G>
    // NOLINTNEXTLINE(cppcoreguidelines-explicit-constructor,misc-explicit-constructor): implicit, as std::expected's, so a function can return a value or failure()
    Expected(Unexpected<G> &&error) : m_v(std::in_place_index<1>, std::move(error).error())
    {
    }

    /// @brief Whether it holds a value.
    bool has_value() const noexcept { return m_v.index() == 0; }
    /// @brief Whether it holds a value.
    explicit operator bool() const noexcept { return has_value(); }

    /// @brief The value; stops the program if it holds an error.
    const T &value() const &
    {
        check();
        return std::get<0>(m_v);
    }
    /// @brief The value; stops the program if it holds an error.
    T &value() &
    {
        check();
        return std::get<0>(m_v);
    }
    /// @brief The value, moved out; stops the program if it holds an error.
    T &&value() &&
    {
        check();
        return std::get<0>(std::move(m_v));
    }

    /// @brief The error; it must hold one.
    const E &error() const &
    {
        Q_ASSERT_X(!has_value(), "Sonde::Expected::error()", "it holds a value");
        return *std::get_if<1>(&m_v);
    }
    /// @brief The error; it must hold one.
    E &error() &
    {
        Q_ASSERT_X(!has_value(), "Sonde::Expected::error()", "it holds a value");
        return *std::get_if<1>(&m_v);
    }
    /// @brief The error, moved out; it must hold one.
    E &&error() &&
    {
        Q_ASSERT_X(!has_value(), "Sonde::Expected::error()", "it holds a value");
        return std::move(*std::get_if<1>(&m_v));
    }

    /// @brief The value; it must hold one.
    const T &operator*() const & { return *valuePointer(); }
    /// @brief The value; it must hold one.
    T &operator*() & { return *valuePointer(); }
    /// @brief The value, moved out; it must hold one.
    T &&operator*() && { return std::move(*valuePointer()); }
    /// @brief The value's members; it must hold one.
    const T *operator->() const { return valuePointer(); }
    /// @brief The value's members; it must hold one.
    T *operator->() { return valuePointer(); }

    /// @brief The value, or @p fallback if it holds an error.
    template <typename U>
    T value_or(U &&fallback) const &
    {
        return has_value() ? std::get<0>(m_v) : static_cast<T>(std::forward<U>(fallback));
    }
    /// @brief The value moved out, or @p fallback if it holds an error.
    template <typename U>
    T value_or(U &&fallback) &&
    {
        return has_value() ? std::get<0>(std::move(m_v))
                           : static_cast<T>(std::forward<U>(fallback));
    }

private:
    /// @brief Stops the program if it holds an error.
    void check() const
    {
        if (!has_value()) {
            Detail::badExpectedAccess("Sonde::Expected::value()",
                                      QStringLiteral("called on an error: ")
                                              + messageOf(*std::get_if<1>(&m_v)));
        }
    }
    /// @brief The value, asserting that there is one.
    const T *valuePointer() const
    {
        Q_ASSERT_X(has_value(), "Sonde::Expected::operator*", "it holds an error");
        return std::get_if<0>(&m_v);
    }
    /// @brief The value, asserting that there is one.
    T *valuePointer()
    {
        Q_ASSERT_X(has_value(), "Sonde::Expected::operator*", "it holds an error");
        return std::get_if<0>(&m_v);
    }
    /// @brief The message of an Error, for badExpectedAccess(); other error types have none.
    template <typename G>
    static QString messageOf(const G &error)
    {
        if constexpr (std::is_same_v<G, Error>) {
            return error.message;
        } else {
            Q_UNUSED(error);
            return { };
        }
    }

    std::variant<T, E> m_v; ///< The value (index 0) or the error (index 1).
};

/// @brief Success, or an error of type @p E, as std::expected<void, E>.
template <typename E>
class Expected<void, E>
{
public:
    using value_type = void; ///< There is no value.
    using error_type = E; ///< The error's type.

    /// @brief Success.
    Expected() = default;
    /// @brief Holds @p error's error.
    template <typename G>
    // NOLINTNEXTLINE(cppcoreguidelines-explicit-constructor,misc-explicit-constructor): implicit, as std::expected's, so a function can return a value or failure()
    Expected(const Unexpected<G> &error) : m_error(error.error())
    {
    }
    /// @brief Holds @p error's error.
    template <typename G>
    // NOLINTNEXTLINE(cppcoreguidelines-explicit-constructor,misc-explicit-constructor): implicit, as std::expected's, so a function can return a value or failure()
    Expected(Unexpected<G> &&error) : m_error(std::move(error).error())
    {
    }

    /// @brief Whether it succeeded.
    bool has_value() const noexcept { return !m_error.has_value(); }
    /// @brief Whether it succeeded.
    explicit operator bool() const noexcept { return has_value(); }

    /// @brief Nothing; stops the program if it holds an error.
    void value() const
    {
        if (m_error) {
            if constexpr (std::is_same_v<E, Error>) {
                Detail::badExpectedAccess("Sonde::Expected<void>::value()",
                                          QStringLiteral("called on an error: ")
                                                  + m_error->message);
            } else {
                Detail::badExpectedAccess("Sonde::Expected<void>::value()",
                                          QStringLiteral("called on an error"));
            }
        }
    }
    /// @brief Nothing; it must have succeeded.
    void operator*() const noexcept
    {
        Q_ASSERT_X(has_value(), "Sonde::Expected<void>::operator*", "it holds an error");
    }

    /// @brief The error; it must hold one (stops the program if it succeeded).
    const E &error() const &
    {
        if (!m_error) { // asking success for its error is a bug
            Detail::badExpectedAccess("Sonde::Expected<void>::error()",
                                      QStringLiteral("called on success"));
        }
        return *m_error;
    }
    /// @brief The error; it must hold one (stops the program if it succeeded).
    E &error() &
    {
        if (!m_error) { // asking success for its error is a bug
            Detail::badExpectedAccess("Sonde::Expected<void>::error()",
                                      QStringLiteral("called on success"));
        }
        return *m_error;
    }
    /// @brief The error, moved out; it must hold one (stops the program if it succeeded).
    E &&error() &&
    {
        if (!m_error) { // asking success for its error is a bug
            Detail::badExpectedAccess("Sonde::Expected<void>::error()",
                                      QStringLiteral("called on success"));
        }
        return std::move(*m_error);
    }

private:
    std::optional<E> m_error; ///< The error, if it failed.
};

namespace Detail {
/// @brief Whether @p X is an Expected.
template <typename X>
struct IsExpected : std::false_type
{
};
/// @brief An Expected is one.
template <typename T, typename E>
struct IsExpected<Expected<T, E>> : std::true_type
{
};
/// @brief Whether @p X is an Unexpected.
template <typename X>
struct IsUnexpected : std::false_type
{
};
/// @brief An Unexpected is one.
template <typename E>
struct IsUnexpected<Unexpected<E>> : std::true_type
{
};
/// @brief Whether @p U is a plain value to compare an Expected's value with: not an
///        Expected or an Unexpected, which have comparisons of their own.
template <typename U>
inline constexpr bool isPlainValue = !IsExpected<U>::value && !IsUnexpected<U>::value;
} // namespace Detail

// The comparisons std::expected has: with another Expected, with an Unexpected, and with
// a value.

/// @brief Whether @p a and @p b hold equal values, or equal errors.
template <typename T, typename E, typename T2, typename E2>
bool operator==(const Expected<T, E> &a, const Expected<T2, E2> &b)
{
    if (a.has_value() != b.has_value())
        return false;
    if constexpr (std::is_void_v<T> && std::is_void_v<T2>) {
        return a.has_value() || a.error() == b.error();
    } else {
        return a.has_value() ? *a == *b : a.error() == b.error();
    }
}
/// @brief Whether @p a and @p b differ.
template <typename T, typename E, typename T2, typename E2>
bool operator!=(const Expected<T, E> &a, const Expected<T2, E2> &b)
{
    return !(a == b);
}

/// @brief Whether @p e holds an error equal to @p u's.
template <typename T, typename E, typename G>
bool operator==(const Expected<T, E> &e, const Unexpected<G> &u)
{
    return !e.has_value() && e.error() == u.error();
}
/// @brief Whether @p e holds an error equal to @p u's.
template <typename T, typename E, typename G>
bool operator==(const Unexpected<G> &u, const Expected<T, E> &e)
{
    return e == u;
}
/// @brief Whether @p e doesn't hold an error equal to @p u's.
template <typename T, typename E, typename G>
bool operator!=(const Expected<T, E> &e, const Unexpected<G> &u)
{
    return !(e == u);
}
/// @brief Whether @p e doesn't hold an error equal to @p u's.
template <typename T, typename E, typename G>
bool operator!=(const Unexpected<G> &u, const Expected<T, E> &e)
{
    return !(e == u);
}

/// @brief Whether @p e holds a value equal to @p value.
template <typename T, typename E, typename U,
          std::enable_if_t<Detail::isPlainValue<U> && !std::is_void_v<T>, int> = 0>
bool operator==(const Expected<T, E> &e, const U &value)
{
    return e.has_value() && *e == value;
}
/// @brief Whether @p e holds a value equal to @p value.
template <typename T, typename E, typename U,
          std::enable_if_t<Detail::isPlainValue<U> && !std::is_void_v<T>, int> = 0>
bool operator==(const U &value, const Expected<T, E> &e)
{
    return e == value;
}
/// @brief Whether @p e doesn't hold a value equal to @p value.
template <typename T, typename E, typename U,
          std::enable_if_t<Detail::isPlainValue<U> && !std::is_void_v<T>, int> = 0>
bool operator!=(const Expected<T, E> &e, const U &value)
{
    return !(e == value);
}
/// @brief Whether @p e doesn't hold a value equal to @p value.
template <typename T, typename E, typename U,
          std::enable_if_t<Detail::isPlainValue<U> && !std::is_void_v<T>, int> = 0>
bool operator!=(const U &value, const Expected<T, E> &e)
{
    return !(e == value);
}

} // namespace Sonde
