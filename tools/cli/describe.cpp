/// @file describe.cpp
/// @brief How `sonde tools` and `sonde describe` show a tool.

#include "describe.h"

#include "common.h"

#include <QtCore/QJsonArray>
#include <QtCore/QRegularExpression>

#include <algorithm>
#include <utility>

namespace Sonde::Cli {

namespace {

/// @brief The chunks textwrap breaks lines between: Python's TextWrapper.wordsep_re (words,
///        their hyphenated parts, and runs of white space), in PCRE's syntax.
const QRegularExpression &wordSeparator()
{
    static const QRegularExpression re(QStringLiteral(R"(
        ( [\t\n\x0b\x0c\r ]+
        | (?<=[\w!"'&.,?]) -{2,} (?=\w)
        | [^\t\n\x0b\x0c\r ]+? (?:
              -(?: (?<=[^\d\W]{2}-) | (?<=[^\d\W]-[^\d\W]-))
               (?= [^\d\W] -? [^\d\W])
            | (?=[\t\n\x0b\x0c\r ]|\z)
            | (?<=[\w!"'&.,?]) (?=-{2,}\w)
            )
        ))"),
                                       QRegularExpression::ExtendedPatternSyntaxOption
                                               | QRegularExpression::UseUnicodePropertiesOption);
    return re;
}

/// @brief @p text split into chunks, as TextWrapper._split() does.
QStringList chunksOf(const QString &text)
{
    QStringList chunks;
    qsizetype at = 0;
    auto it = wordSeparator().globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        if (m.capturedStart() > at)
            chunks.append(text.mid(at, m.capturedStart() - at));
        chunks.append(m.captured(1));
        at = m.capturedEnd();
    }
    if (at < text.size())
        chunks.append(text.mid(at));
    chunks.removeAll(QString());
    return chunks;
}

/// @brief Whether @p chunk is only white space.
bool isSpace(const QString &chunk)
{
    return chunk.trimmed().isEmpty();
}

/// @brief Puts as much of the chunk at the end of @p reversed on @p line as fits in
///        @p width after @p used characters, as TextWrapper._handle_long_word() does.
void handleLongWord(QStringList &reversed, QStringList &line, qsizetype used, qsizetype width)
{
    const qsizetype spaceLeft = width < 1 ? 1 : width - used;
    if (spaceLeft <= 0)
        return;
    const QString chunk = reversed.last();
    qsizetype end = spaceLeft;
    if (chunk.size() > spaceLeft) {
        // After the last hyphen, if there is something other than hyphens before it.
        const qsizetype hyphen = chunk.left(spaceLeft).lastIndexOf(u'-');
        if (hyphen > 0 && std::any_of(chunk.begin(), chunk.begin() + hyphen, [](QChar c) {
                return c != u'-';
            })) {
            end = hyphen + 1;
        }
    }
    line.append(chunk.left(end));
    reversed.last() = chunk.mid(end);
}

/// @brief @p values as `sonde describe` lists an enum: each as JSON, between " | ".
QString enumText(const QJsonValue &values)
{
    QStringList out;
    for (const auto &v : values.toArray())
        out.append(pyJson(v));
    return out.join(QStringLiteral(" | "));
}

/// @brief What kind of value argument @p prop takes, as `sonde describe` says it.
QString kindOf(const QJsonObject &prop)
{
    const QJsonValue type = prop.value(QStringLiteral("type"));
    QString kind = type.isUndefined() ? QString() : pyStr(type);
    if (prop.contains(QStringLiteral("enum")))
        return enumText(prop.value(QStringLiteral("enum")));
    if (kind == QLatin1StringView("array") && prop.contains(QStringLiteral("items"))) {
        const QJsonObject items = prop.value(QStringLiteral("items")).toObject();
        if (items.contains(QStringLiteral("enum")))
            return QStringLiteral("array of ") + enumText(items.value(QStringLiteral("enum")));
        const QJsonValue itemType = items.value(QStringLiteral("type"));
        return QStringLiteral("array of ")
                + (itemType.isUndefined() ? QStringLiteral("values") : pyStr(itemType));
    }
    return kind;
}

} // namespace

QString firstSentence(const QString &text)
{
    const QString simple = text.simplified();
    const qsizetype end = simple.indexOf(QStringLiteral(". "));
    return end < 0 ? simple : simple.left(end + 1);
}

QStringList wrap(const QString &text, int width, const QString &initialIndent,
                 const QString &subsequentIndent)
{
    QString munged = text;
    for (const QChar c : { u'\t', u'\n', u'\x0b', u'\x0c', u'\r' })
        munged.replace(c, u' ');
    QStringList reversed = chunksOf(munged);
    std::reverse(reversed.begin(), reversed.end());

    QStringList lines;
    while (!reversed.isEmpty()) {
        QStringList line;
        qsizetype used = 0;
        const QString &indent = lines.isEmpty() ? initialIndent : subsequentIndent;
        const qsizetype room = width - indent.size();
        // White space at the start of a line goes, except at the start of the text.
        if (isSpace(reversed.last()) && !lines.isEmpty())
            reversed.removeLast();
        while (!reversed.isEmpty() && used + reversed.last().size() <= room) {
            used += reversed.last().size();
            line.append(reversed.takeLast());
        }
        if (!reversed.isEmpty() && reversed.last().size() > room)
            handleLongWord(reversed, line, used, room);
        if (!line.isEmpty() && isSpace(line.last()))
            line.removeLast();
        if (!line.isEmpty())
            lines.append(indent + line.join(QString()));
    }
    return lines;
}

QString describeTool(const QJsonObject &tool)
{
    const QString title = tool.value(QStringLiteral("title")).toString();
    QStringList lines{ tool.value(QStringLiteral("name")).toString()
                       + (title.isEmpty() ? QString() : QStringLiteral(": ") + title) };
    lines += wrap(tool.value(QStringLiteral("description")).toString().simplified(), 78,
                  QStringLiteral("  "), QStringLiteral("  "));
    const QJsonObject schema = tool.value(QStringLiteral("inputSchema")).toObject();
    QStringList required;
    for (const auto &r : schema.value(QStringLiteral("required")).toArray())
        required.append(r.toString());
    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    if (!properties.isEmpty())
        lines.append(QStringLiteral("  Arguments:"));
    // The required ones first, otherwise in the server's order.
    QStringList names = properties.keys();
    std::stable_partition(names.begin(), names.end(),
                          [&](const QString &n) { return required.contains(n); });
    for (const QString &name : std::as_const(names)) {
        const QJsonObject prop = properties.value(name).toObject();
        const QString head =
                QStringLiteral("    %1 (%2%3)")
                        .arg(name, kindOf(prop),
                             required.contains(name) ? QStringLiteral(", required") : QString());
        const QString text = prop.value(QStringLiteral("description")).toString().simplified();
        lines += wrap(text.isEmpty() ? head : head + QStringLiteral(": ") + text, 78, QString(),
                      QStringLiteral("        "));
    }
    return lines.join(u'\n');
}

} // namespace Sonde::Cli
