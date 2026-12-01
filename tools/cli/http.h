#pragma once

/// @file http.h
/// @brief Plain HTTP requests, made one at a time and waited for, as `sonde` makes them.

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QUrl>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>

#include <utility>

namespace Sonde::Cli {

/// @brief The answer to a request, or why there was none.
struct HttpReply
{
    int status = 0; ///< The HTTP status, or 0 if no answer came.
    QNetworkReply::NetworkError error = QNetworkReply::NoError; ///< Why none came.
    QString errorString; ///< Why none came, in words.
    QByteArray contentType; ///< The Content-Type header.
    QByteArray sessionId; ///< The Mcp-Session-Id header.
    QByteArray body; ///< The body.
};

/// @brief A header's name and value.
using Header = std::pair<QByteArray, QByteArray>;

/// @brief Makes HTTP requests and waits for each answer, with no proxy and no redirects.
class Http
{
public:
    Http();

    /// @brief Sends @p verb to @p url with @p headers and @p body, and waits at most
    ///        @p timeoutMs for the whole answer.
    HttpReply send(const QByteArray &verb, const QUrl &url, const QList<Header> &headers,
                   const QByteArray &body, int timeoutMs);

private:
    QNetworkAccessManager m_manager; ///< Makes the requests.
};

} // namespace Sonde::Cli
