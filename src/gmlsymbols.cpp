#include "gmlsymbols.h"
#include "project.h"
#include "textfiledocument.h"
#include "scriptsource.h"
#include "gmldeclarations.h"
#include "compiler/gmlparser.h"
#include "actionxml.h"
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextDocument>
#include <QMap>
#include <QRegularExpression>
#include <QStringList>

GmlSymbols &GmlSymbols::instance()
{
    static GmlSymbols Symbols;
    return Symbols;
}

static void addCompilerSymbols(QMap<QString, CodeCompletionItem> &catalogue,
                               const QString &path, CodeCompletionItem::Kind kind)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) qFatal("Cannot load built-in GML symbols");
    const auto symbols = QJsonDocument::fromJson(file.readAll()).object();
    for (auto it = symbols.begin(); it != symbols.end(); ++it) {
        const QString name = it.key();
        if (catalogue.contains(name)) continue;
        QString alternate = name;
        if (alternate.contains(QLatin1String("colour"))) alternate.replace(QLatin1String("colour"), QLatin1String("color"));
        else alternate.replace(QLatin1String("color"), QLatin1String("colour"));
        CodeCompletionItem item;
        const auto documented = catalogue.constFind(alternate);
        if (documented != catalogue.constEnd() && documented->kind == kind) {
            item = documented.value();
            item.detail.replace(alternate, name);
        } else if (kind == CodeCompletionItem::Kind::Function) {
            const int count = it.value().toObject().value(QStringLiteral("arguments")).toInt();
            QStringList parameters;
            for (int i = 0; i < count; ++i) parameters.append(QStringLiteral("argument%1").arg(i));
            if (count < 0) parameters.append(QStringLiteral("..."));
            item.detail = name + QLatin1Char('(') + parameters.join(QStringLiteral(", ")) + QLatin1Char(')');
        } else {
            item.detail = name;
            item.readOnly = kind == CodeCompletionItem::Kind::Variable
                && !it.value().toObject().value(QStringLiteral("writable")).toBool();
        }
        item.name = name;
        item.kind = kind;
        catalogue.insert(name, item);
    }
}

GmlSymbols::GmlSymbols()
{
    QFile file(QStringLiteral(":/gmlbuiltins.txt"));
    if (!file.open(QIODevice::ReadOnly)) qFatal("Cannot load built-in GML symbols");
    const QRegularExpression entry(QStringLiteral("^([A-Za-z_][A-Za-z_0-9]*)(.*)$"));
    QMap<QString, CodeCompletionItem> catalogue;
    for (const QString &line : QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'))) {
        const auto match = entry.match(line.trimmed());
        if (!match.hasMatch()) continue;
        CodeCompletionItem item;
        item.name = match.captured(1);
        QString suffix = match.captured(2).trimmed();
        while (!suffix.isEmpty() && QStringLiteral("&*#;").contains(suffix.right(1))) {
            const QChar marker = suffix.at(suffix.size() - 1);
            if (marker == QLatin1Char('&')) item.obsolete = true;
            if (marker == QLatin1Char('*')) item.readOnly = true;
            if (marker == QLatin1Char('#')) item.kind = CodeCompletionItem::Kind::Constant;
            suffix.chop(1); suffix = suffix.trimmed();
        }
        if (suffix.startsWith(QLatin1Char('('))) item.kind = CodeCompletionItem::Kind::Function;
        else if (!suffix.isEmpty() && !suffix.startsWith(QLatin1Char('['))) continue;
        item.detail = item.name + suffix;
        if (catalogue.contains(item.name)) {
            auto &existing = catalogue[item.name];
            if (!existing.detail.split(QLatin1Char('\n')).contains(item.detail)) existing.detail += QLatin1Char('\n') + item.detail;
            existing.obsolete = existing.obsolete && item.obsolete;
        } else catalogue.insert(item.name, item);
    }
    addCompilerSymbols(catalogue, QStringLiteral(":/gmlfunctions.json"), CodeCompletionItem::Kind::Function);
    addCompilerSymbols(catalogue, QStringLiteral(":/gmlconstants.json"), CodeCompletionItem::Kind::Constant);
    addCompilerSymbols(catalogue, QStringLiteral(":/gmlvariables.json"), CodeCompletionItem::Kind::Variable);
    for (const QString &word : QStringLiteral("if then else begin end while do for repeat until with switch case default break continue exit return var globalvar div mod and or xor not enum").split(QLatin1Char(' '))) {
        CodeCompletionItem item; item.name = word; item.kind = CodeCompletionItem::Kind::Keyword;
        catalogue.insert(word, item);
    }
    for (const QString &word : QStringLiteral("undefined pointer_null pointer_invalid").split(QLatin1Char(' '))) {
        CodeCompletionItem item; item.name = word; item.kind = CodeCompletionItem::Kind::Constant;
        catalogue.insert(word, item);
    }
    for (const CodeCompletionItem &item : catalogue) {
        items.append(item);
        switch (item.kind) {
        case CodeCompletionItem::Kind::Keyword: keywords.insert(item.name); break;
        case CodeCompletionItem::Kind::Function: functions.insert(item.name); break;
        case CodeCompletionItem::Kind::Constant: constants.insert(item.name); break;
        default: variables.insert(item.name); break;
        }
    }
}

GmlSymbols::ScriptInfo GmlSymbols::readScript(const QString &source)
{
    ScriptInfo result;
    for (auto section : ScriptSource::sections(source, QString())) {
        result.signatures.append(qMakePair(section.name, GmlDeclarations::scriptParameters(section.code)));
        preprocessGml(section.code, result.macros);
    }
    result.constants = GmlDeclarations::fromCode(source).names;
    return result;
}

void GmlSymbols::watchScript(TextFileDocument *document)
{
    if (m_openScripts.contains(document)) return;
    m_openScripts.insert(document, readScript(document->textDocument()->toPlainText()));
    connect(document, &TextFileDocument::saved, document, [this, document] {
        m_cachedScripts.remove(document->filePath());
    });
    // The QTextDocument is a child of the file document. Stop observing it
    // before that child is torn down, rather than keeping its owner captured
    // by a connection whose context is the application-wide symbol catalogue.
    connect(document->textDocument(), &QTextDocument::contentsChanged, document, [this, document] {
        const auto info = readScript(document->textDocument()->toPlainText());
        auto &previous = m_openScripts[document];
        if (previous.signatures == info.signatures && previous.constants == info.constants && previous.macros == info.macros) return;
        previous = info;
        emit scriptSignaturesChanged();
    });
    connect(document, &QObject::destroyed, this, [this, document] {
        m_openScripts.remove(document);
        emit scriptSignaturesChanged();
    });
    emit scriptSignaturesChanged();
}

const GmlSymbols::ScriptInfo &GmlSymbols::scriptInfo(const QString &path)
{
    for (auto it = m_openScripts.constBegin(); it != m_openScripts.constEnd(); ++it)
        if (it.key()->filePath() == path) return it.value();
    const QFileInfo info(path);
    auto &cached = m_cachedScripts[path];
    if (cached.size != info.size() || cached.modified != info.lastModified()) {
        cached.size = info.size();
        cached.modified = info.lastModified();
        QFile file(path);
        QString source;
        if (file.open(QIODevice::ReadOnly)) {
            QTextStream stream(&file); stream.setCodec("UTF-8"); stream.setAutoDetectUnicode(true);
            source = stream.readAll();
        }
        cached.info = readScript(source);
    }
    return cached.info;
}

QSet<QString> GmlSymbols::scriptConstants(const QString &path)
{
    return scriptInfo(path).constants;
}

QHash<QString, QString> GmlSymbols::syntaxMacros(const Project &project, int configuration)
{
    QHash<QString, QString> macros;
    for (const auto &macro : project.resources(ResourceType::Macro)) macros.insert(macro.name, macro.value);
    if (configuration >= 0 && configuration < project.configurations().size())
        for (const auto &macro : project.configurations().at(configuration).macros) macros.insert(macro.name, macro.value);
    for (const auto &script : ActionXml::resourceList(project, ResourceType::Script)) {
        const auto &definitions = scriptInfo(script.filePath).macros;
        for (auto it = definitions.cbegin(); it != definitions.cend(); ++it) macros.insert(it.key(), it.value());
    }
    return macros;
}

QVector<CodeCompletionItem> GmlSymbols::scriptItems(const QString &name, const QString &path)
{
    QVector<CodeCompletionItem> result;
    for (const auto &signature : scriptInfo(path).signatures) {
        CodeCompletionItem item;
        item.name = signature.first.isEmpty() ? name : signature.first;
        item.kind = CodeCompletionItem::Kind::Script;
        item.detail = item.name + signature.second;
        result.append(item);
    }
    return result;
}

static void appendCompletionResources(const QList<ResourceNode> &nodes, QVector<CodeCompletionItem> &items)
{
    for (const auto &node : nodes) {
        if (node.isGroup) { appendCompletionResources(node.children, items); continue; }
        if (node.type == ResourceType::Script) {
            items += GmlSymbols::instance().scriptItems(node.name, node.filePath);
            QStringList names = GmlSymbols::instance().scriptConstants(node.filePath).toList();
            names.sort();
            for (const auto &name : names) {
                CodeCompletionItem item; item.name = name; item.detail = name;
                item.kind = CodeCompletionItem::Kind::Constant; items.append(item);
            }
            continue;
        }
        CodeCompletionItem item; item.name = node.name;
        item.kind = node.type == ResourceType::Script ? CodeCompletionItem::Kind::Script
                  : node.type == ResourceType::Macro ? CodeCompletionItem::Kind::Constant : CodeCompletionItem::Kind::Resource;
        item.detail = node.type == ResourceType::Macro ? node.value : node.name;
        items.append(item);
    }
}

QVector<CodeCompletionItem> GmlSymbols::completionItems(const Project &project)
{
    QVector<CodeCompletionItem> items = instance().items;
    for (ResourceType type : {ResourceType::Sprite, ResourceType::Sound, ResourceType::Background,
                             ResourceType::Path, ResourceType::Script, ResourceType::Shader, ResourceType::Font,
                             ResourceType::Timeline, ResourceType::Object, ResourceType::Room, ResourceType::Macro})
        appendCompletionResources(project.resources(type), items);
    for (const auto &configuration : project.configurations())
        appendCompletionResources(configuration.macros, items);
    return items;
}
