#include "scriptsource.h"
#include <QRegularExpression>

QStringList ScriptSource::stringLiterals(const QString &source)
{
    QStringList result;
    for (int position = 0; position < source.size();) {
        if (source.midRef(position, 2) == QLatin1String("//")) {
            const int end = source.indexOf(QLatin1Char('\n'), position + 2);
            position = end < 0 ? source.size() : end + 1;
        } else if (source.midRef(position, 2) == QLatin1String("/*")) {
            const int end = source.indexOf(QStringLiteral("*/"), position + 2);
            position = end < 0 ? source.size() : end + 2;
        } else if (source.at(position) == QLatin1Char('"') || source.at(position) == QLatin1Char('\'')) {
            // GML 1.4 strings can span lines and do not interpret backslash escapes.
            const QChar quote = source.at(position++);
            const int end = source.indexOf(quote, position);
            if (end < 0) break;
            result.append(source.mid(position, end - position));
            position = end + 1;
        } else {
            ++position;
        }
    }
    return result;
}

bool ScriptSource::hasDefinitions(const QString &source)
{
    // GMS 1.4 enables multi-script files when the first line is #define.
    return source.startsWith(QStringLiteral("#define"));
}

static QVector<ScriptSection> splitDefinitions(const QString &source, const QRegularExpression &definition)
{
    QVector<ScriptSection> result;
    auto matches = definition.globalMatch(source);
    while (matches.hasNext()) {
        const auto match = matches.next();
        if (!result.isEmpty())
            result.last().code = source.mid(result.last().offset, match.capturedStart() - result.last().offset);
        ScriptSection section;
        section.name = match.captured(1);
        section.headerOffset = match.capturedStart();
        section.offset = match.capturedEnd();
        result.append(section);
    }
    if (!result.isEmpty()) result.last().code = source.mid(result.last().offset);
    return result;
}

QVector<ScriptSection> ScriptSource::extensionSections(const QString &source)
{
    static const QRegularExpression Definition(QStringLiteral("^\\s*#define\\s+([A-Za-z_][A-Za-z0-9_]*)[^\\r\\n]*"),
                                               QRegularExpression::MultilineOption);
    return splitDefinitions(source, Definition);
}

QVector<ScriptSection> ScriptSource::sections(const QString &source, const QString &resourceName)
{
    static const QRegularExpression Definition(QStringLiteral("^[\\t ]*#define[\\t ]+([^\\s]+)[^\\r\\n]*(?:\\r?\\n|$)"),
                                               QRegularExpression::MultilineOption);
    QVector<ScriptSection> result;
    if (hasDefinitions(source)) result = splitDefinitions(source, Definition);
    if (result.isEmpty()) {
        ScriptSection section;
        section.name = resourceName;
        section.code = source;
        result.append(section);
    }
    return result;
}

QString ScriptSource::combine(const QVector<ScriptSection> &sections, bool definitions)
{
    QString result;
    for (const auto &section : sections) {
        if (definitions) {
            if (!result.isEmpty() && !result.endsWith(QLatin1Char('\n'))) result += QLatin1Char('\n');
            result += QStringLiteral("#define ") + section.name + QLatin1Char('\n');
        }
        result += section.code;
    }
    return result;
}
