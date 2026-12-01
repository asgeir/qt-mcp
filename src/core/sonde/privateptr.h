#pragma once

/// @file privateptr.h
/// @brief Sonde::PrivatePtr: the owning, const-correct pointer to a class's private part
///        (design 0031).

#include <memory>
#include <utility>

namespace Sonde {

/// @brief Owns a class's private part, like std::unique_ptr, but a const owner only gets a
///        const pointer, like std::experimental::propagate_const (which MSVC lacks). So a
///        const member function can't change the private part by accident.
///
/// Public only because the layouts of public classes use it. The owner must declare its
/// destructor out of line, where @p T is complete.
template <typename T>
class PrivatePtr
{
public:
    /// @brief Takes ownership of @p p.
    explicit PrivatePtr(T *p = nullptr) noexcept : m_p(p) { }
    /// @brief Takes ownership of what @p p owns.
    explicit PrivatePtr(std::unique_ptr<T> p) noexcept : m_p(std::move(p)) { }

    PrivatePtr(PrivatePtr &&) noexcept = default; ///< Moves ownership.
    PrivatePtr &operator=(PrivatePtr &&) noexcept = default; ///< Moves ownership.
    PrivatePtr(const PrivatePtr &) = delete; ///< Not copyable.
    PrivatePtr &operator=(const PrivatePtr &) = delete; ///< Not copyable.
    ~PrivatePtr() = default; ///< Destroys the private part.

    /// @brief The private part.
    T *get() noexcept { return m_p.get(); }
    /// @brief The private part, const.
    const T *get() const noexcept { return m_p.get(); }
    /// @brief The private part.
    T *operator->() noexcept { return m_p.get(); }
    /// @brief The private part, const.
    const T *operator->() const noexcept { return m_p.get(); }
    /// @brief The private part.
    T &operator*() noexcept { return *m_p; }
    /// @brief The private part, const.
    const T &operator*() const noexcept { return *m_p; }
    /// @brief Whether it owns anything.
    explicit operator bool() const noexcept { return m_p != nullptr; }

    /// @brief Destroys what it owns, and owns @p p instead.
    void reset(T *p = nullptr) noexcept { m_p.reset(p); }

private:
    std::unique_ptr<T> m_p; ///< What it owns.
};

} // namespace Sonde
