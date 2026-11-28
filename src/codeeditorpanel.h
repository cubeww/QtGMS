#ifndef QTGMS_CODEEDITORPANEL_H
#define QTGMS_CODEEDITORPANEL_H

#include <QWidget>
#include <QHash>

class CodeEditor;
class CodeFindPanel;
class QToolBar;
class QLabel;
class QTextDocument;
class QHBoxLayout;
class QTabBar;
class QTimer;

// Embeddable editor surface: no resource type, project or file-system knowledge.
class CodeEditorPanel : public QWidget
{
    Q_OBJECT
public:
    explicit CodeEditorPanel(QTextDocument *document, QWidget *parent = nullptr);
    CodeEditor *editor() const;
    QToolBar *toolBar() const;
    void setTextDocument(QTextDocument *document);
    void setHeaderWidget(QWidget *widget);
    void setFooterWidget(QWidget *widget);
    void setLineCommentPrefix(const QString &prefix);
    void setFormatDescription(const QString &description);
    void setCodeTab(const QString &name);
    void addSyntaxCheckAction();
    void setExtensionSource() { m_extensionSource = true; }
    void setSyntaxMacros(const QHash<QString, QString> &macros);
    QTabBar *codeTabs() const { return m_codeTabs; }
    void selectRange(int offset, int length);
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
private:
    void setCompactStatus();
    void updateFontDescription();
    void updatePosition();
    void checkSyntax();
    CodeEditor *m_editor;
    CodeFindPanel *m_findPanel;
    QToolBar *m_toolBar;
    QLabel *m_positionLabel;
    QLabel *m_formatLabel;
    QLabel *m_modeLabel;
    QLabel *m_signatureLabel;
    QWidget *m_statusWidget;
    QHBoxLayout *m_statusLayout;
    QTabBar *m_codeTabs = nullptr;
    QLabel *m_syntaxMessage = nullptr;
    QTimer *m_syntaxTimer = nullptr;
    QAction *m_syntaxAction = nullptr;
    QHash<QString, QString> m_syntaxMacros;
    bool m_extensionSource = false;
    bool m_compactStatus = false;
    QString m_lineCommentPrefix;
};

#endif
