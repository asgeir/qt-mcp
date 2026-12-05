/// @file bugrecorder.cpp
/// @brief Sonde::BugRecorder: a tester records a bug with the hand-over panel (design 0055).

#include <sonde/bugrecorder.h>

#include "handover_p.h"
#include "inputtools_p.h"

#include <sonde/guiintegration.h>
#include <sonde/server.h>

#include <QtCore/QBuffer>
#include <QtCore/QPointer>
#include <QtCore/QUrl>
#include <QtGui/QDesktopServices>
#include <QtGui/QImage>
#include <QtGui/QScreen>
#include <QtGui/QWindow>

namespace Sonde {

namespace {

/// @brief The longest edge of the end screenshot, in logical pixels.
constexpr int kScreenshotEdge = 1024;

/// @brief The header's line about the screen and @p window: "Screen 1512 x 982 at 2x;
///        "Acme Orders" was 900 x 640."
QString environmentOf(const QWindow *window)
{
    const QString name = window->title().isEmpty() ? window->objectName() : window->title();
    QString line = QStringLiteral("\"%1\" was %2 x %3.")
                           .arg(name)
                           .arg(window->width())
                           .arg(window->height());
    if (const QScreen *screen = window->screen()) {
        line = QStringLiteral("Screen %1 x %2 at %3x; ")
                        .arg(screen->size().width())
                        .arg(screen->size().height())
                        .arg(screen->devicePixelRatio())
                + line;
    }
    return line;
}

/// @brief @p window as it is, without the panel, as PNG: logical resolution, at most
///        kScreenshotEdge pixels on the long edge. Empty if it can't be grabbed.
QByteArray endScreenshot(QWindow *window, QObject *panel)
{
    if (!window)
        return { };
    const bool shown = panel && panel->property("visible").toBool();
    if (shown)
        panel->setProperty("visible", false);
    const auto grabbed = Gui::grabWindow(window);
    if (shown)
        panel->setProperty("visible", true);
    if (!grabbed || grabbed->isNull())
        return { };
    QSize size = window->size();
    if (size.isEmpty())
        size = grabbed->size();
    if (qMax(size.width(), size.height()) > kScreenshotEdge)
        size.scale(kScreenshotEdge, kScreenshotEdge, Qt::KeepAspectRatio);
    const QImage image = grabbed->scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return png;
}

} // namespace

/// @brief BugRecorder's private part.
class BugRecorderPrivate
{
public:
    Server *server = nullptr; ///< The server whose recorder and panel it uses.
    QPointer<QWindow> window; ///< The window recorded in.
    QStringList environment; ///< The screen and window, when recording started.
    QString folder; ///< Where the last recording was saved.
    bool on = false; ///< Whether it records.
    bool panelIsMine = false; ///< Whether the panel shows this recorder's recording or result.
};

BugRecorder::BugRecorder(Server &server, QObject *parent)
    : BugRecording(parent), d(std::make_unique<BugRecorderPrivate>())
{
    d->server = &server;
    Recording::ensureInstalled(server);
    connect(this, &BugRecording::saved, this, [this](const QString &where) { d->folder = where; });
    HandoverState *state = HandoverState::of(&server);
    connect(state, &HandoverState::bugAction, this,
            [this, state](const QString &action, const QString &note) {
                if (!d->panelIsMine)
                    return;
                if (action == QLatin1StringView("save")) {
                    stop(note);
                } else if (action == QLatin1StringView("discard")) {
                    discard();
                } else if (action == QLatin1StringView("showFolder")) {
                    QDesktopServices::openUrl(QUrl::fromLocalFile(state->bugFolder()));
                } else if (action == QLatin1StringView("close")) {
                    d->panelIsMine = false;
                    state->close();
                }
            });
}

BugRecorder::~BugRecorder()
{
    if (d->on)
        discard();
}

Expected<void> BugRecorder::start(QWindow *window)
{
    if (d->on)
        return failure(QStringLiteral("A bug is being recorded already"));
    if (!window)
        return failure(QStringLiteral("No window to record in"));
    if (const QString why = Recording::start(*d->server, Recording::Owner::Bug); !why.isEmpty())
        return failure(why);
    HandoverState *state = HandoverState::of(d->server);
    if (const QString why = state->showIn(window); !why.isEmpty()) {
        Recording::stop(*d->server, Recording::Owner::Bug);
        return failure(why);
    }
    d->on = true;
    d->panelIsMine = true;
    d->window = window;
    d->folder.clear();
    d->environment = { environmentOf(window) };
    beginContext();
    state->startBug();
    return { };
}

Expected<QString> BugRecorder::stop(const QString &note)
{
    if (!d->on)
        return failure(QStringLiteral("No bug is being recorded"));
    d->on = false;
    const QJsonObject recording = Recording::stop(*d->server, Recording::Owner::Bug);
    HandoverState *state = HandoverState::of(d->server);
    const QByteArray png = endScreenshot(d->window, state->panel());
    QMap<QString, QByteArray> attachments;
    if (!png.isEmpty())
        attachments.insert(QStringLiteral("end.png"), png);
    const auto result = save(recording, note, d->environment, attachments);
    if (d->panelIsMine) {
        state->endBug(result.has_value(), result ? *result : result.error().message,
                      result ? d->folder : QString());
    }
    return result;
}

void BugRecorder::discard()
{
    if (!d->on)
        return;
    d->on = false;
    Recording::stop(*d->server, Recording::Owner::Bug);
    if (d->panelIsMine)
        HandoverState::of(d->server)->endBug(false, QString(), QString());
}

bool BugRecorder::isRecording() const
{
    return d->on;
}

} // namespace Sonde
