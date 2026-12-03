/// @file toolcall.cpp
/// @brief ToolCall and ToolCallPrivate: one tool call, its result, progress and cancellation.

#include "server_p.h"

namespace Sonde {

// ---------------------------------------------------------------------------
// ToolCall
// ---------------------------------------------------------------------------

ToolCallPrivate::~ToolCallPrivate()
{
    if (!finished) {
        finish(ToolResult::error(QStringLiteral("Internal error: the tool handler for '%1' "
                                                "did not produce a result.")
                                         .arg(toolName)));
    }
}

void ToolCallPrivate::finish(const ToolResult &result)
{
    complete(result, false);
}

bool ToolCallPrivate::expire(const ToolResult &result)
{
    return complete(result, true);
}

bool ToolCallPrivate::complete(const ToolResult &result, bool onlyIfNotStarted)
{
    ReplyFunction deliver;
    QObject *ctx = nullptr;
    bool send = false;
    QStringList notes;
    {
        const std::scoped_lock lock(mutex);
        if (finished || (onlyIfNotStarted && started))
            return false;
        finished = true;
        send = !cancelled;
        deliver = std::exchange(reply, nullptr);
        cancelHandlers.clear();
        ctx = std::exchange(context, nullptr);
        notes = std::exchange(matchNotes, { });
    }
    // The bookkeeping and the reply belong to the server's thread: done right
    // away when finishing there (as always), posted when a handler finishes
    // from another thread.
    ToolResult withNotes = result;
    if (!notes.isEmpty())
        withNotes.addText(notes.join(QLatin1Char('\n')));
    const QJsonObject response =
            send ? JsonRpc::result(requestId, withNotes.toJson()) : QJsonObject();
    if (link) {
        link->run([weak = session, key = requestKey, deliver = std::move(deliver), send, response] {
            if (const auto s = weak.lock())
                s->activeCalls.remove(key);
            if (send && deliver)
                deliver(response);
        });
    }
    if (ctx)
        ctx->deleteLater(); // safe from any thread; deleted on its own thread
    return true;
}

void ToolCallPrivate::cancel()
{
    QList<std::function<void()>> handlers;
    {
        const std::scoped_lock lock(mutex);
        if (finished || cancelled)
            return;
        cancelled = true;
        handlers = std::exchange(cancelHandlers, { });
    }
    // Outside the lock: a handler may call ToolCall functions. A cancelled call
    // gets no reply, so a finish() from another thread meanwhile sends nothing.
    // The callbacks belong to the server's thread, like the handler: run there
    // (inline if already there, posted from the worker in WorkerThread mode).
    const auto runHandlers = [handlers] {
        for (const auto &h : handlers)
            h();
    };
    if (guiLink) {
        guiLink->run(runHandlers);
    } else {
        runHandlers();
    }
    finish(ToolResult::error(QStringLiteral("Cancelled")));
}

QString ToolCall::toolName() const
{
    return d ? d->toolName : QString();
}
QJsonObject ToolCall::arguments() const
{
    return d ? d->arguments : QJsonObject();
}
QString ToolCall::sessionId() const
{
    return d ? d->sessionId : QString();
}
bool ToolCall::isFinished() const
{
    return !d || d->finished;
}
bool ToolCall::isCancelled() const
{
    return d && d->cancelled;
}
QObject *ToolCall::context() const
{
    if (!d)
        return nullptr;
    const std::scoped_lock lock(d->mutex);
    return d->context;
}

void ToolCall::finish(const ToolResult &result) const
{
    if (d)
        d->finish(result);
}

void ToolCall::reportProgress(double progress, double total, const QString &message) const
{
    if (!d || d->finished || d->progressToken.isUndefined() || d->progressToken.isNull()
        || !d->link)
        return;
    QJsonObject params{ { QStringLiteral("progressToken"), d->progressToken },
                        { QStringLiteral("progress"), progress } };
    if (total >= 0)
        params.insert(QStringLiteral("total"), total);
    if (!message.isEmpty())
        params.insert(QStringLiteral("message"), message);
    // Sessions belong to the server's thread.
    d->link->run([server = d->server, weak = d->session, params] {
        const auto s = weak.lock();
        if (server && s) {
            ServerPrivate::get(server)->notify(*s, QStringLiteral("notifications/progress"),
                                               params);
        }
    });
}

void ToolCall::onCancelled(std::function<void()> callback) const
{
    if (!d)
        return;
    const std::scoped_lock lock(d->mutex);
    if (d->finished || d->cancelled)
        return;
    d->cancelHandlers.append(std::move(callback));
}

} // namespace Sonde
