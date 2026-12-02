#pragma once

/// @file global.h
/// @brief What every Sonde header includes: the version, and the deprecation macros
///        (design 0031).

#include <sonde/sonde_core_export.h>
#include <sonde/version.h>

#ifndef SONDE_DISABLE_DEPRECATED_BEFORE
/// @brief Define as a SONDE_VERSION_CHECK() value to remove what was deprecated in that
///        version or earlier from the headers, e.g. `-DSONDE_DISABLE_DEPRECATED_BEFORE=0x010200`
///        for what 1.2 or earlier deprecated, to check that code uses none of it. As Qt's macro
///        of the same name. By default nothing is removed.
#  define SONDE_DISABLE_DEPRECATED_BEFORE 0
#endif

/// @brief Whether what was deprecated in @p major.@p minor is still declared (see
///        SONDE_DISABLE_DEPRECATED_BEFORE).
#define SONDE_DEPRECATED_SINCE(major, minor) \
    (SONDE_VERSION_CHECK(major, minor, 0) > SONDE_DISABLE_DEPRECATED_BEFORE)

/// @brief Marks a declaration deprecated, with @p text saying what to use instead.
#define SONDE_DEPRECATED(text) [[deprecated(text)]]
