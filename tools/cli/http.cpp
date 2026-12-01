/// @file http.cpp
/// @brief Plain HTTP requests, made one at a time and waited for.

#include "http.h"

#include <QtCore/QBuffer>
#include <QtCore/QEventLoop>
#include <QtNetwork/QNetworkProxy>
#include <QtNetwork/QNetworkRequest>

#include <memory>

namespace Sonde::Cli {

Http::Http()
{
    // As Python's http.client: straight to the server.
    m_manager.setProxy(QNetworkProxy::NoProxy);
}

HttpReply Http::send(const QByteArray &verb, const QUrl &url, const QList<Header> &headers,
                     const QByteArray &body, int timeoutMs)
{
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    request.setTransferTimeout(timeoutMs);
    for (const auto &[name, value] : headers)
        request.setRawHeader(name, value);

    QBuffer data;
    data.setData(body);
    data.open(QIODevice::ReadOnly);
    const std::unique_ptr<QNetworkReply> reply(
            m_manager.sendCustomRequest(request, verb, body.isEmpty() ? nullptr : &data));
    QEventLoop loop;
    QObject::connect(reply.get(), &QNetworkReply::finished, &loop, &QEventLoop::quit);
    if (!reply->isFinished())
        loop.exec();

    HttpReply out;
    const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    out.status = status.isValid() ? status.toInt() : 0;
    out.error = reply->error();
    out.errorString = reply->errorString();
    out.contentType = reply->rawHeader("Content-Type");
    out.sessionId = reply->rawHeader("Mcp-Session-Id");
    out.body = reply->readAll();
    return out;
}

} // namespace Sonde::Cli
