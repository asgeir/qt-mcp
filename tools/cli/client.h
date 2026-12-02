#pragma once

/// @file client.h
/// @brief Calling tools from the command line over HTTP: `sonde tools`, `describe`, `call`
///        (and `sonde TOOL`) and `session --reset`.

#include "http.h"

#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include <optional>

namespace Sonde::Cli {

/// @brief The options given before the command.
struct Options
{
    QString config; ///< `--config`, or empty.
    std::optional<QString> url; ///< `--url`, if given.
    std::optional<QString> token; ///< `--token`, if given.
    QString image; ///< `--image`, or empty.
};

/// @brief An MCP client of the server at a URL, whose session is remembered between runs
///        in a per-user directory, so consecutive commands share it (sequence numbers, log
///        levels).
class Client
{
public:
    /// @brief A client of @p url, sending @p token if it isn't empty. With
    ///        @p expectedExecutable, a new session first checks that the server is that
    ///        executable's.
    Client(QString url, QString token, std::optional<QString> expectedExecutable);

    /// @brief The server's URL.
    QString url() const { return m_url; }

    /// @brief Gives up on an answer after @p ms (default: a little over five minutes, for tool
    ///        calls that wait); shell completion uses a second (design 0036).
    void setTimeoutMs(int ms) { m_timeoutMs = ms; }

    /// @brief The file the session's id is kept in (its directory created).
    QString sessionFile() const;

    /// @brief Sends JSON-RPC @p method with @p params in the remembered session, or a new
    ///        one; fails on an error.
    /// @return The result.
    QJsonObject request(const QString &method, const QJsonObject &params);

private:
    /// @brief An answer to a POST: its status, session and body (JSON, text or nothing).
    struct Answer
    {
        int status = 0; ///< The HTTP status.
        QByteArray session; ///< The Mcp-Session-Id header.
        std::optional<QJsonValue> body; ///< The body: an object, a string, or nothing.
    };

    /// @brief POSTs @p message in @p session (if any); fails if there was no answer, or the
    ///        server wants a token.
    Answer post(const QJsonObject &message, const QByteArray &session = { });

    /// @brief Starts a session, and remembers it.
    QByteArray newSession();

    /// @brief Fails if the server is another build's copy than the expected one.
    void checkExecutable(const QByteArray &session);

    QString m_url; ///< See url().
    QString m_token; ///< The bearer token, or empty.
    int m_timeoutMs = 330'000; ///< See setTimeoutMs().
    std::optional<QString> m_expectedExecutable; ///< The executable the server must be.
    Http m_http; ///< Makes the requests.
};

/// @brief The client `sonde` uses with @p options: --url, $SONDE_URL, this checkout's
///        endpoint.json, or the default.
Client clientFrom(const Options &options);

/// @brief What a tool result gave, once its images are saved.
struct ToolOutput
{
    QStringList lines; ///< The text blocks and "[image saved to ...]" lines, in order.
    QString text; ///< The text blocks, joined by newlines.
    QStringList images; ///< The files the images were saved to.
};

/// @brief Saves the images of tool result @p result to files (the first to @p image, if
///        given, else each to sonde-N with the lowest N not taken), and collects its text.
ToolOutput saveToolOutput(const QJsonObject &result, const QString &image);

/// @brief Whether tool result @p result says a condition was not met: `"met": false` in its
///        structured content (design 0035).
bool notMet(const QJsonObject &result);

/// @brief `sonde tools`, `describe`, `call` and `session`, with the arguments after the
///        command in @p rest.
void toolsCommand(const Options &options, const QString &command, const QStringList &rest);

} // namespace Sonde::Cli
