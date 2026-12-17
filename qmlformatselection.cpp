#include <QAbstractTextDocumentLayout>
#include <QAction>
#include <QMainWindow>
#include <QMenu>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <coreplugin/actionmanager/actioncontainer.h>
#include <coreplugin/actionmanager/actionmanager.h>
#include <coreplugin/actionmanager/command.h>
#include <coreplugin/coreconstants.h>
#include <coreplugin/icontext.h>
#include <extensionsystem/iplugin.h>
#include <texteditor/tabsettings.h>
#include <texteditor/textdocument.h>
#include <texteditor/texteditor.h>
#include <QDebug>

#include "qmlformatselectionconstants.h"
#include "qmlformatselectiontr.h"
#include "qmlformat.h"

using namespace Core;

namespace QmlFormatSelection::Internal {

class QmlFormatSelectionPlugin final : public ExtensionSystem::IPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "org.qt-project.Qt.QtCreatorPlugin" FILE "QmlFormatSelection.json")

public:
    QmlFormatSelectionPlugin() = default;

    ~QmlFormatSelectionPlugin() final = default;

    void initialize() final
    {
        ActionContainer* menu = ActionManager::createMenu(Constants::MENU_ID);

        menu->menu()->setTitle(Tr::tr("QmlFormatSelection"));

        ActionManager::actionContainer(Core::Constants::M_TOOLS)->addMenu(menu);

        ActionBuilder(this, Constants::ACTION_ID)
            .setContext(Context("QmlJSEditor.QMLJSEditor"))
            .addToContainer(Constants::MENU_ID)
            .setText(Tr::tr("Format QML Selection"))
            .setDefaultKeySequence(QKeySequence("Ctrl+Alt+A"))
            .addOnTriggered(this, &QmlFormatSelectionPlugin::formatSelection);
    }

    void extensionsInitialized() final
    {
    }

    ShutdownFlag aboutToShutdown() final
    {
        return SynchronousShutdown;
    }

private:
    void formatSelection()
    {
        qDebug() << "formatSelection begin";

        TextEditor::BaseTextEditor* editor = TextEditor::BaseTextEditor::currentTextEditor();

        if (!editor) {
            qDebug() << "no current editor, abort";
            return;
        }

        TextEditor::TextDocument* textDocument = editor->textDocument();
        if (!textDocument || !textDocument->document()) {
            qDebug() << "no text document, abort";
            return;
        }

        QTextDocument* document = textDocument->document();
        QTextCursor cursor = editor->textCursor();

        int selectionStart = 0;
        int selectionEnd = 0;

        if (cursor.hasSelection()) {
            selectionStart = cursor.selectionStart();
            selectionEnd = cursor.selectionEnd();
        } else {
            // 没有选区时，格式化光标所在行
            QTextBlock block = document->findBlock(cursor.position());

            if (!block.isValid()) {
                qDebug() << "invalid text block, abort";
                return;
            }

            selectionStart = block.position();
            selectionEnd = block.position() + block.text().size();
        }

        if (selectionStart >= selectionEnd) {
            qDebug() << "empty range, abort";
            return;
        }

        // 获取完整源码，保留全文语法上下文
        QString source = document->toPlainText();
        source.replace(QChar::ParagraphSeparator, QLatin1Char('\n'));

        qDebug("source len=%d range=%d..%d", int(source.size()), selectionStart, selectionEnd);

        // 新的格式化引擎
        QmlFormat formatter;

        QList<QmlFormatEdit> edits = formatter.formatToEdits(source, selectionStart, selectionEnd);

        qDebug("format returned, edits=%d", edits.size());

        if (edits.isEmpty()) {
            qDebug("no edits, abort");
            return;
        }

        // 一个撤销事务，所有修改一次撤销
        QTextCursor editCursor(document);
        editCursor.beginEditBlock();

        // 必须从后往前应用，避免前面的修改影响后面的 offset
        for (int i = edits.size() - 1; i >= 0; --i) {
            const QmlFormatEdit& edit = edits.at(i);

            if (edit.start < 0 || edit.length < 0 || edit.start + edit.length > source.size()) {
                qDebug("invalid edit: start=%d length=%d", edit.start, edit.length);
                continue;
            }

            editCursor.setPosition(edit.start);
            editCursor.setPosition(edit.start + edit.length, QTextCursor::KeepAnchor);

            editCursor.insertText(edit.replacement);
        }

        editCursor.endEditBlock();

        qDebug("apply %d edits done", edits.size());
        qDebug("formatSelection done");
    }
};

}  // namespace QmlFormatSelection::Internal

#include <qmlformatselection.moc>
