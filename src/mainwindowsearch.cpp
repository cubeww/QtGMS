#include "mainwindow.h"
#include "scriptsearchwindow.h"
#include "actionxml.h"
#include "codeactioneditorwindow.h"
#include "codeeditor.h"
#include "codeeditorpanel.h"
#include "editorstandarddialogs.h"
#include "extensionpropertieswindow.h"
#include "macrodocument.h"
#include "macroeditorwindow.h"
#include "objectdocument.h"
#include "objecteventdialog.h"
#include "objectpropertieswindow.h"
#include "roomdocument.h"
#include "roompropertieswindow.h"
#include "shaderdocument.h"
#include "shadereditorwindow.h"
#include "scripteditorwindow.h"
#include "scriptsource.h"
#include "textfiledocument.h"
#include "timelinedocument.h"
#include "timelinepropertieswindow.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QProgressDialog>
#include <QTextDocument>
#include <QTimer>
#include <algorithm>

static void appendSearchSource(QVector<ScriptSearchSource> &sources, ScriptSearchSource source,
                               const QString &text, const QString &field)
{
    source.text = text;
    source.text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    source.text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    source.identity += QLatin1Char('/') + field;
    if (!source.text.isEmpty()) sources.append(source);
}

static void appendActionSearchSources(QVector<ScriptSearchSource> &sources, const ScriptSearchSource &owner,
                                      const QDomElement &container)
{
    const auto actions = ActionXml::elements(container, QStringLiteral("action"));
    for (int row = 0; row < actions.size(); ++row) {
        auto source = owner;
        const auto &action = actions.at(row);
        source.actionIndex = row;
        source.identity += QStringLiteral("/action%1").arg(row);
        source.description += QObject::tr(", action %1").arg(row + 1);
        if (ActionXml::text(action, QStringLiteral("useapplyto")).toInt()) {
            source.code = false;
            appendSearchSource(sources, source, ActionXml::text(action, QStringLiteral("whoName")), QStringLiteral("who"));
        }
        const auto arguments = ActionXml::elements(action.firstChildElement(QStringLiteral("arguments")), QStringLiteral("argument"));
        const bool codeAction = ActionXml::text(action, QStringLiteral("kind")).toInt() == 7;
        for (int argument = 0; argument < arguments.size(); ++argument) {
            source.argumentIndex = argument;
            const auto &value = arguments.at(argument);
            const int kind = ActionXml::text(value, QStringLiteral("kind")).toInt();
            source.code = codeAction || kind == 0;
            source.literalString = !codeAction && (kind == 1 || kind == 2);
            appendSearchSource(sources, source, ActionXml::text(value, ActionXml::argumentTag(kind)),
                               QStringLiteral("argument%1").arg(argument));
        }
    }
}

// Read each open document's live snapshot. Closed resources use the same loaders
// as their editors, so encodings and shader separators stay consistent.
static QVector<ScriptSearchSource> resourceSearchSources(Project &project, ResourceType type,
    const QString &path, const QString &name, ResourceEditorWindow *editor, QString &error)
{
    QVector<ScriptSearchSource> sources;
    ScriptSearchSource source;
    source.type = type;
    source.path = path;
    source.name = name;
    if (type == ResourceType::Script) {
        TextFileDocument file;
        auto *document = editor ? editor->findChild<TextFileDocument *>() : nullptr;
        if (!document) { if (!file.load(path, error)) return sources; document = &file; }
        source.scope = ScriptSearchScope::Script;
        source.description = QObject::tr("script \"%1\"").arg(name);
        appendSearchSource(sources, source, document->textDocument()->toPlainText(), QStringLiteral("script"));
    } else if (type == ResourceType::Shader) {
        ShaderDocument file;
        auto *document = editor ? editor->findChild<ShaderDocument *>() : nullptr;
        if (!document) { if (!file.load(path, error)) return sources; document = &file; }
        source.scope = ScriptSearchScope::Shader;
        for (int stage = 0; stage < 2; ++stage) {
            source.stage = stage;
            source.description = QObject::tr("shader \"%1\", %2").arg(name, stage == 0 ? QObject::tr("vertex") : QObject::tr("fragment"));
            appendSearchSource(sources, source, document->stageDocument(stage)->toPlainText(), QString::number(stage));
        }
    } else if (type == ResourceType::Object) {
        ObjectDocument file;
        auto *document = editor ? editor->findChild<ObjectDocument *>() : nullptr;
        if (!document) { if (!file.load(path, error)) return sources; document = &file; }
        auto *objectEditor = qobject_cast<ObjectPropertiesWindow *>(editor);
        const auto xml = objectEditor ? objectEditor->editingXml() : document->xml();
        const auto events = ActionXml::elements(xml.documentElement().firstChildElement(QStringLiteral("events")), QStringLiteral("event"));
        source.scope = ScriptSearchScope::Object;
        for (int row = 0; row < events.size(); ++row) {
            const auto &event = events.at(row);
            source.eventIndex = row;
            source.identity = event.attribute(QStringLiteral("eventtype")) + QLatin1Char(':')
                + event.attribute(QStringLiteral("enumb")) + QLatin1Char(':') + event.attribute(QStringLiteral("ename"));
            source.description = QObject::tr("object \"%1\", event \"%2\"").arg(name, ObjectEventDialog::eventName(event));
            appendActionSearchSources(sources, source, event);
        }
    } else if (type == ResourceType::Timeline) {
        TimelineDocument file;
        auto *document = editor ? editor->findChild<TimelineDocument *>() : nullptr;
        if (!document) { if (!file.load(path, error)) return sources; document = &file; }
        auto *timeline = qobject_cast<TimelinePropertiesWindow *>(editor);
        auto xml = timeline ? timeline->editingXml() : document->xml();
        source.scope = ScriptSearchScope::Timeline;
        for (const auto &moment : TimelineDocument::moments(xml)) {
            source.step = ActionXml::text(moment, QStringLiteral("step")).toInt();
            source.identity = QString::number(source.step);
            source.description = QObject::tr("time line \"%1\", moment %2").arg(name).arg(source.step);
            appendActionSearchSources(sources, source, moment.firstChildElement(QStringLiteral("event")));
        }
    } else if (type == ResourceType::Room) {
        RoomDocument file;
        auto *document = editor ? editor->findChild<RoomDocument *>() : nullptr;
        if (!document) { if (!file.load(path, error)) return sources; document = &file; }
        source.scope = ScriptSearchScope::Room;
        source.description = QObject::tr("room \"%1\", creation code").arg(name);
        auto *room = qobject_cast<RoomPropertiesWindow *>(editor);
        auto *draft = room ? room->codeEditor(QString()) : nullptr;
        appendSearchSource(sources, source, draft ? draft->code() : ActionXml::text(document->settings().documentElement(), QStringLiteral("code")), QStringLiteral("room"));
        source.scope = ScriptSearchScope::Instance;
        for (const auto &entity : document->entities()) {
            if (entity.tile) continue;
            source.instanceId = entity.id;
            source.description = QObject::tr("room \"%1\", instance \"%2\" (%3), creation code")
                .arg(name, entity.id.mid(2), entity.xml.attribute(QStringLiteral("objName")));
            draft = room ? room->codeEditor(entity.id) : nullptr;
            appendSearchSource(sources, source, draft ? draft->code() : entity.xml.attribute(QStringLiteral("code")), entity.id);
        }
    } else if (type == ResourceType::Extension) {
        ExtensionDocument file;
        auto *document = editor ? editor->findChild<ExtensionDocument *>() : nullptr;
        if (!document) { if (!file.load(path, error)) return sources; document = &file; }
        auto *extension = qobject_cast<ExtensionPropertiesWindow *>(editor);
        const auto files = document->state().xml.documentElement().firstChildElement(QStringLiteral("files"));
        source.scope = ScriptSearchScope::Extension;
        for (const auto &entry : ActionXml::elements(files, QStringLiteral("file"))) {
            if (ActionXml::text(entry, QStringLiteral("kind")).toInt() != 2) continue;
            source.extensionFile = ActionXml::text(entry, QStringLiteral("filename"));
            auto *draft = extension ? extension->codeEditor(source.extensionFile) : nullptr;
            QString code, fileError;
            if (draft) code = draft->code();
            else if (!document->readCode(source.extensionFile, code, fileError)) {
                if (!error.isEmpty()) error += QLatin1Char('\n');
                error += fileError;
                continue;
            }
            source.description = name + QLatin1Char('/') + source.extensionFile;
            appendSearchSource(sources, source, code, source.extensionFile);
        }
    } else if (type == ResourceType::Macro) {
        MacroDocument file(&project);
        auto *document = editor ? editor->findChild<MacroDocument *>() : nullptr;
        if (!document) { if (!file.load(path, error)) return sources; document = &file; }
        source.scope = ScriptSearchScope::Macro;
        for (const auto &macro : ActionXml::elements(document->xml().documentElement(), QStringLiteral("constant"))) {
            source.macroName = macro.attribute(QStringLiteral("name"));
            source.identity = source.macroName;
            source.description = QObject::tr("macro \"%1\", %2").arg(source.macroName, document->scopeName());
            source.code = false;
            source.macroColumn = 0;
            appendSearchSource(sources, source, source.macroName, QStringLiteral("name"));
            source.code = true;
            source.macroColumn = 1;
            appendSearchSource(sources, source, macro.text(), QStringLiteral("value"));
        }
    }
    return sources;
}

static ResourceEditorWindow *searchResourceEditor(const QHash<QString, QPointer<ResourceEditorWindow>> &editors,
                                                 ResourceType type, const QString &path)
{
    for (const auto &editor : editors)
        if (editor && editor->property("resourceType").toInt() == int(type)
            && editor->filePath().compare(path, Qt::CaseInsensitive) == 0) return editor;
    return nullptr;
}

bool MainWindow::collectFontCharacters(QString &characters, QString &error)
{
    characters.clear();
    error.clear();
    QSet<uint> unique;
    const auto collect = [&](ResourceType type, const QString &path, const QString &name) {
        const auto sources = resourceSearchSources(m_project, type, path, name,
            searchResourceEditor(m_resourceEditors, type, path), error);
        if (!error.isEmpty()) { error = path + QStringLiteral(": ") + error; return false; }
        for (const auto &source : sources) {
            QStringList strings;
            if (source.code || (source.literalString
                && (source.text.startsWith(QLatin1Char('"')) || source.text.startsWith(QLatin1Char('\'')))))
                strings = ScriptSource::stringLiterals(source.text);
            else if (source.literalString)
                strings.append(source.text);
            for (const auto &text : strings)
                for (uint character : text.toUcs4()) unique.insert(character);
        }
        return true;
    };
    for (ResourceType type : {ResourceType::Script, ResourceType::Object, ResourceType::Room, ResourceType::Timeline})
        for (const auto &resource : ActionXml::resourceList(m_project, type))
            if (!collect(type, resource.filePath, resource.name)) return false;
    if (!collect(ResourceType::Macro, m_project.filePath(), QString())) return false;
    for (const auto &configuration : m_project.configurations())
        if (!collect(ResourceType::Macro, configuration.filePath, QString())) return false;
    auto values = unique.values();
    std::sort(values.begin(), values.end());
    for (uint character : values) characters += QString::fromUcs4(&character, 1);
    return true;
}

void MainWindow::searchScripts()
{
    if (!m_project.isOpen()) return;
    auto initial = m_scriptSearchOptions;
    if (auto *code = qobject_cast<CodeEditor *>(QApplication::focusWidget())) {
        const QString selection = code->textCursor().selectedText();
        if (!selection.isEmpty() && !selection.contains(QChar::ParagraphSeparator)) initial.text = selection;
    }
    QWidget *parent = projectDialogParent();
    ScriptSearchDialog dialog(initial, parent);
    if (dialog.exec() != QDialog::Accepted) return;
    m_scriptSearchOptions = dialog.options();
    const auto options = m_scriptSearchOptions;
    const QString projectPath = m_project.filePath();
    ScriptSearch search(m_project);
    QVector<ScriptSearchSource> sources;
    QStringList warnings;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    // Collect macros even if their scope is excluded: they still classify code tokens.
    QStringList scopes = {m_project.filePath()};
    for (const auto &configuration : m_project.configurations()) scopes.append(configuration.filePath);
    for (const auto &path : scopes) {
        QString error;
        const auto macros = resourceSearchSources(m_project, ResourceType::Macro, path, QString(),
            searchResourceEditor(m_resourceEditors, ResourceType::Macro, path), error);
        for (const auto &source : macros) search.addConstant(source.macroName);
        if (options.scopes & (1u << int(ScriptSearchScope::Macro))) {
            sources += macros;
            if (!error.isEmpty()) warnings.append(path + QStringLiteral(": ") + error);
        }
    }
    struct SearchGroup { ResourceType type; ScriptSearchScope scope; };
    const SearchGroup groups[] = {
        {ResourceType::Shader, ScriptSearchScope::Shader}, {ResourceType::Script, ScriptSearchScope::Script},
        {ResourceType::Object, ScriptSearchScope::Object}, {ResourceType::Room, ScriptSearchScope::Room},
        {ResourceType::Timeline, ScriptSearchScope::Timeline}, {ResourceType::Extension, ScriptSearchScope::Extension}
    };
    for (const auto &group : groups) {
        quint32 mask = 1u << int(group.scope);
        if (group.type == ResourceType::Room) mask |= 1u << int(ScriptSearchScope::Instance);
        if (!(options.scopes & mask)) continue;
        for (const auto &resource : ActionXml::resourceList(m_project, group.type)) {
            QString error;
            sources += resourceSearchSources(m_project, group.type, resource.filePath, resource.name,
                searchResourceEditor(m_resourceEditors, group.type, resource.filePath), error);
            if (!error.isEmpty()) warnings.append(resource.name + QStringLiteral(": ") + error);
        }
    }
    QApplication::restoreOverrideCursor();
    QVector<ScriptSearchMatch> matches;
    // Yield between batches through a local modal event loop. Editor interaction
    // remains blocked while snapshots are searched; Cancel discards partial results.
    QProgressDialog progress(tr("Searching scripts..."), tr("Cancel"), 0, qMax(1, sources.size()), parent);
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setMinimumDuration(250);
    progress.setAutoClose(false);
    progress.setAutoReset(false);
    int index = 0;
    QTimer timer;
    connect(&timer, &QTimer::timeout, &progress, [&] {
        QElapsedTimer elapsed;
        elapsed.start();
        while (index < sources.size()) {
            search.search(sources.at(index++), options, matches);
            if (elapsed.elapsed() >= 12) break;
        }
        progress.setValue(index);
        if (index == sources.size()) progress.accept();
    });
    timer.start(0);
    const bool completed = progress.exec() == QDialog::Accepted;
    timer.stop();
    if (!completed) return;
    auto *window = new ScriptSearchWindow(options.text, matches, warnings, parent);
    connect(window, &ScriptSearchWindow::matchActivated, this, [this, window, projectPath](const ScriptSearchMatch &match) {
        if (projectPath != m_project.filePath()) {
            EditorMessageBox::information(window, tr("Search Results"), tr("The active project has changed. Search again in the current project."));
            return;
        }
        openSearchMatch(match);
    });
    window->show();
}

void MainWindow::openSearchMatch(const ScriptSearchMatch &match)
{
    const auto &source = match.source;
    QString error;
    auto *owner = searchResourceEditor(m_resourceEditors, source.type, source.path);
    const auto current = resourceSearchSources(m_project, source.type, source.path, source.name, owner, error);
    ScriptSearchSource target;
    bool found = false;
    for (const auto &candidate : current) {
        if (candidate.identity == source.identity && candidate.text == source.text) {
            target = candidate;
            found = true;
            break;
        }
    }
    if (!found) {
        EditorMessageBox::information(projectDialogParent(), tr("Search Results"), error.isEmpty()
            ? tr("This source has changed or was removed. Search again to update the results.") : error);
        return;
    }
    if (auto *modal = qobject_cast<CodeSnippetEditorWindow *>(QApplication::activeModalWidget())) {
        CodeSnippetEditorWindow *draft = nullptr;
        if (auto *extension = qobject_cast<ExtensionPropertiesWindow *>(owner)) draft = extension->codeEditor(target.extensionFile);
        if (auto *room = qobject_cast<RoomPropertiesWindow *>(owner)) draft = room->codeEditor(target.instanceId);
        if (auto *timeline = qobject_cast<TimelinePropertiesWindow *>(owner))
            if (target.argumentIndex == 0) draft = timeline->codeEditor(target.step, target.actionIndex);
        if (draft == modal) {
            draft->raise();
            draft->activateWindow();
            draft->selectRange(match.offset, match.length);
        } else if (modal->close()) {
            // Finish the editing transaction before navigating to another resource.
            QTimer::singleShot(0, this, [this, match] { openSearchMatch(match); });
        }
        return;
    }
    openResource(source.type, source.path);
    auto *editor = searchResourceEditor(m_resourceEditors, source.type, source.path);
    if (!editor) return;
    if (source.type == ResourceType::Script) {
        if (auto *script = qobject_cast<ScriptEditorWindow *>(editor)) script->selectCode(match.offset, match.length);
    } else if (auto *shader = qobject_cast<ShaderEditorWindow *>(editor)) {
        shader->selectCode(target.stage, match.offset, match.length);
    } else if (auto *object = qobject_cast<ObjectPropertiesWindow *>(editor)) {
        object->showAction(target.eventIndex, target.actionIndex, match.offset, match.length, target.argumentIndex);
    } else if (auto *timeline = qobject_cast<TimelinePropertiesWindow *>(editor)) {
        timeline->showAction(target.step, target.actionIndex, match.offset, match.length, target.argumentIndex);
    } else if (auto *room = qobject_cast<RoomPropertiesWindow *>(editor)) {
        room->showCode(target.instanceId, match.offset, match.length);
    } else if (auto *extension = qobject_cast<ExtensionPropertiesWindow *>(editor)) {
        extension->showCode(target.extensionFile, match.offset, match.length);
    } else if (auto *macro = qobject_cast<MacroEditorWindow *>(editor)) {
        macro->selectMacro(target.macroName, target.macroColumn);
    }
}
