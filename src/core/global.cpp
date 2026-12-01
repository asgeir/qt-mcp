/// @file global.cpp
/// @brief Sonde::version(), and what Sonde::Expected calls when it is misused.

#include <sonde/expected.h>
#include <sonde/version.h>

namespace Sonde {

const char *version()
{
    return SONDE_VERSION_STR;
}

namespace Detail {

void badExpectedAccess(const char *what, const QString &message)
{
    // std::expected throws bad_expected_access here. Sonde is built without relying on
    // exceptions, and asking an error for its value is a bug in the caller, so stop
    // loudly, with the error that was ignored (design 0031).
    qFatal("%s called on an error%s%s", what, message.isEmpty() ? "" : ": ",
           qUtf8Printable(message));
}

} // namespace Detail

} // namespace Sonde
