#ifndef QTGMS_EXTENSIONPROPERTIESWINDOW_H
#define QTGMS_EXTENSIONPROPERTIESWINDOW_H
#include "resourceeditorwindow.h"
#include "extensiondocument.h"
class QTreeWidget;
class QTreeWidgetItem;
class QLabel;
class QAction;
class CodeSnippetEditorWindow;
class ExtensionPropertiesWindow : public ResourceEditorWindow
{
    Q_OBJECT
public:
    ExtensionPropertiesWindow(ExtensionDocument *document, const Project &project, QWidget *parent = nullptr);
    ~ExtensionPropertiesWindow() override;
    bool save() override;
    void showCode(const QString &fileName, int offset = -1, int length = 0);
    CodeSnippetEditorWindow *codeEditor(const QString &fileName) const { return m_editingFile == fileName ? m_codeEditor : nullptr; }
    QString filePath() const override;
    void relocate(const QString &oldDirectory, const QString &newDirectory) override;
protected:
    void closeEvent(QCloseEvent *event) override;
private:
    void refresh();
    void updateActions();
    void addFile(bool placeholder);
    void addMember(bool function);
    void editSelected();
    void removeSelected();
    void editSource();
    QDomElement selectedFile(ExtensionState &state) const;
    ExtensionDocument *m_document;
    const Project &m_project;
    QString m_editingFile;
    CodeSnippetEditorWindow *m_codeEditor = nullptr;
    QTreeWidget *m_tree;
    QLabel *m_description;
    QAction *m_addFunction, *m_addConstant, *m_edit, *m_delete, *m_editSource;
    bool m_refreshing = false;
};
#endif
