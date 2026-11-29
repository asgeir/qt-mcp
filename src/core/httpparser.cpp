/// @file httpparser.cpp
/// @brief HTTP/1.1 request parsing for the HTTP transport.

#include "httpparser_p.h"

#include <QtCore/QList>

namespace QtMcp::Http {

namespace {

/// @brief Reads a body by Content-Length (no header means an empty body).
ParseStatus readSizedBody(const QByteArray &buffer, qsizetype bodyStart, const ParseLimits &limits,
                          Request *req, qsizetype *consumed, int *errorStatus)
{
    bool ok = true;
    const QByteArray cl = req->header("content-length");
    const qint64 length = cl.isEmpty() ? 0 : cl.trimmed().toLongLong(&ok);
    if (!ok || length < 0 || length > limits.maxBodyBytes) {
        *errorStatus = 413;
        return ParseStatus::Error;
    }
    // bodyStart <= buffer.size() and length <= maxBodyBytes, so this can't overflow.
    if (buffer.size() - bodyStart < length)
        return ParseStatus::Incomplete;
    req->body = buffer.mid(bodyStart, length);
    *consumed = bodyStart + length;
    return ParseStatus::Complete;
}

/// @brief Reads a chunked body.
ParseStatus readChunkedBody(const QByteArray &buffer, qsizetype bodyStart,
                            const ParseLimits &limits, Request *req, qsizetype *consumed,
                            int *errorStatus)
{
    const qsizetype n = decodeChunked(buffer, bodyStart, limits.maxBodyBytes, &req->body);
    if (n < 0) {
        *errorStatus = 400;
        return ParseStatus::Error;
    }
    if (n == 0)
        return ParseStatus::Incomplete;
    *consumed = bodyStart + n;
    return ParseStatus::Complete;
}

/// @brief Skips the trailer section after the last chunk, which starts at @p pos.
/// @return The position after the terminating blank line, or -1 if it hasn't arrived.
qsizetype endOfTrailers(const QByteArray &buffer, qsizetype pos)
{
    if (buffer.mid(pos, 2) == "\r\n")
        return pos + 2;
    const qsizetype end = buffer.indexOf("\r\n\r\n", pos);
    return end < 0 ? -1 : end + 4;
}

} // namespace

bool parseHead(const QByteArray &head, Request *req)
{
    const QList<QByteArray> lines = head.split('\n');
    const QList<QByteArray> requestLine = lines.value(0).trimmed().split(' ');
    if (requestLine.size() != 3)
        return false;
    req->method = requestLine.at(0).toUpper();
    req->target = requestLine.at(1);
    req->version = requestLine.at(2);
    const qsizetype q = req->target.indexOf('?');
    req->path = q >= 0 ? req->target.left(q) : req->target;
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const QByteArray &line = lines.at(i);
        const qsizetype colon = line.indexOf(':');
        if (colon > 0) {
            req->headers.insert(line.left(colon).trimmed().toLower(),
                                line.mid(colon + 1).trimmed());
        }
    }
    const QByteArray connection = req->header("connection").toLower();
    req->keepAlive = req->version == "HTTP/1.0" ? connection.contains("keep-alive")
                                                : !connection.contains("close");
    return true;
}

qsizetype decodeChunked(const QByteArray &buffer, qsizetype from, qsizetype maxBody,
                        QByteArray *out)
{
    qsizetype pos = from;
    out->clear();
    for (;;) {
        const qsizetype lineEnd = buffer.indexOf("\r\n", pos);
        if (lineEnd < 0)
            return 0;
        QByteArray sizeLine = buffer.mid(pos, lineEnd - pos);
        const qsizetype semi = sizeLine.indexOf(';');
        if (semi >= 0)
            sizeLine.truncate(semi);
        bool ok = false;
        const qint64 size = sizeLine.trimmed().toLongLong(&ok, 16);
        // Compare without adding: size can be up to LLONG_MAX, and out->size() + size could overflow.
        if (!ok || size < 0 || size > maxBody - out->size())
            return -1;
        pos = lineEnd + 2;
        if (size == 0) {
            const qsizetype end = endOfTrailers(buffer, pos);
            return end < 0 ? 0 : end - from;
        }
        if (buffer.size() - pos < size + 2)
            return 0;
        if (buffer.mid(pos + size, 2) != "\r\n")
            return -1; // chunk data must end with CRLF
        out->append(buffer.constData() + pos, size);
        pos += size + 2;
    }
}

ParseStatus parseRequest(QByteArray *buffer, const ParseLimits &limits, Request *req,
                         int *errorStatus)
{
    // However the request is framed, a valid one fits in the header limit plus the body
    // limit plus chunk framing (generously, the body limit again). Beyond that the data
    // can never become a valid request, so stop buffering it.
    if (buffer->size() - limits.maxHeaderBytes > 2 * limits.maxBodyBytes + 4096) {
        *errorStatus = 413;
        return ParseStatus::Error;
    }
    const qsizetype headerEnd = buffer->indexOf("\r\n\r\n");
    if (headerEnd < 0 || headerEnd > limits.maxHeaderBytes) {
        *errorStatus = 431;
        const bool tooLong =
                headerEnd > limits.maxHeaderBytes || buffer->size() > limits.maxHeaderBytes;
        return tooLong ? ParseStatus::Error : ParseStatus::Incomplete;
    }
    if (!parseHead(buffer->left(headerEnd), req)) {
        *errorStatus = 400;
        return ParseStatus::Error;
    }
    qsizetype consumed = 0;
    const bool chunked = req->header("transfer-encoding").toLower().contains("chunked");
    const ParseStatus status = chunked
            ? readChunkedBody(*buffer, headerEnd + 4, limits, req, &consumed, errorStatus)
            : readSizedBody(*buffer, headerEnd + 4, limits, req, &consumed, errorStatus);
    if (status == ParseStatus::Complete)
        buffer->remove(0, consumed);
    return status;
}

QByteArray reasonPhrase(int status)
{
    switch (status) {
    case 200:
        return "OK";
    case 202:
        return "Accepted";
    case 204:
        return "No Content";
    case 400:
        return "Bad Request";
    case 401:
        return "Unauthorized";
    case 403:
        return "Forbidden";
    case 404:
        return "Not Found";
    case 405:
        return "Method Not Allowed";
    case 408:
        return "Request Timeout";
    case 413:
        return "Payload Too Large";
    case 431:
        return "Request Header Fields Too Large";
    case 500:
        return "Internal Server Error";
    case 503:
        return "Service Unavailable";
    default:
        return "Unknown";
    }
}

bool bearerTokenMatches(const QByteArray &authorization, const QByteArray &token)
{
    const QByteArray expected = "Bearer " + token;
    // Always look at every byte of the expected value, whatever the input.
    unsigned int diff = authorization.size() == expected.size() ? 0U : 1U;
    for (qsizetype i = 0; i < expected.size(); ++i) {
        const auto given =
                static_cast<unsigned char>(i < authorization.size() ? authorization.at(i) : '\0');
        diff |= static_cast<unsigned int>(given)
                ^ static_cast<unsigned int>(static_cast<unsigned char>(expected.at(i)));
    }
    return diff == 0;
}

} // namespace QtMcp::Http
