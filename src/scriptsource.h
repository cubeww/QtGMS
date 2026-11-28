#ifndef QTGMS_SCRIPTSOURCE_H
#define QTGMS_SCRIPTSOURCE_H

#include <QString>
#include <QStringList>
#include <QVector>

struct ScriptSection
{
    QString name;
    QString code;
    int headerOffset = 0;
    int offset = 0;
};

class ScriptSource
{
public:
    static bool hasDefinitions(const QString &source);
    static QVector<ScriptSection> sections(const QString &source, const QString &resourceName);
    static QVector<ScriptSection> extensionSections(const QString &source);
    static QString combine(const QVector<ScriptSection> &sections, bool definitions);
    static QStringList stringLiterals(const QString &source);
};

#endif
