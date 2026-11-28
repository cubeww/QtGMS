#ifndef QTGMS_GMLSYMBOLS_H
#define QTGMS_GMLSYMBOLS_H

#include "codecompletionitem.h"
#include <QSet>
#include <QVector>
#include <QObject>
#include <QHash>
#include <QDateTime>

class Project;
class TextFileDocument;

// One embedded catalogue shared by syntax colouring and completion.
class GmlSymbols : public QObject
{
    Q_OBJECT
public:
    static GmlSymbols &instance();
    static QVector<CodeCompletionItem> completionItems(const Project &project);
    void watchScript(TextFileDocument *document);
    QVector<CodeCompletionItem> scriptItems(const QString &name, const QString &path);
    QSet<QString> scriptConstants(const QString &path);
    QHash<QString, QString> syntaxMacros(const Project &project, int configuration);
    QSet<QString> keywords;
    QSet<QString> constants;
    QSet<QString> variables;
    QSet<QString> functions;
    QVector<CodeCompletionItem> items;
signals:
    void scriptSignaturesChanged();
private:
    GmlSymbols();
    struct ScriptInfo {
        QVector<QPair<QString, QString>> signatures;
        QSet<QString> constants;
        QHash<QString, QString> macros;
    };
    static ScriptInfo readScript(const QString &source);
    const ScriptInfo &scriptInfo(const QString &path);
    struct CachedScript {
        QDateTime modified;
        qint64 size = -1;
        ScriptInfo info;
    };
    QHash<QString, CachedScript> m_cachedScripts;
    QHash<TextFileDocument *, ScriptInfo> m_openScripts;
};

#endif
