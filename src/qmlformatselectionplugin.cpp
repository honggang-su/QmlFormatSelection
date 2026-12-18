#include <QAbstractTextDocumentLayout>
#include <QAction>
#include <QDebug>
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
#include <texteditor/tabsettings.h>
#include <texteditor/textdocument.h>
#include <texteditor/texteditor.h>

#include "qmlformat.h"
#include "qmlformatselectionplugin.h"


using namespace Core;

namespace QmlFormatSelection::Constants {

const char ACTION_ID[] = "QmlFormatSelection.Action";
const char MENU_ID[] = "QmlFormatSelection.Menu";

}  // namespace QmlFormatSelection::Constants

namespace QmlFormatSelection::Internal {

void QmlFormatSelectionPlugin::initialize(void)
{
    ActionContainer* menu = ActionManager::createMenu(Constants::MENU_ID);

    menu->menu()->setTitle(QObject::tr("QmlFormatSelection"));

    ActionManager::actionContainer(Core::Constants::M_TOOLS)->addMenu(menu);

    ActionBuilder(this, Constants::ACTION_ID)
        .setContext(Context("QmlJSEditor.QMLJSEditor"))
        .addToContainer(Constants::MENU_ID)
        .setText(QObject::tr("Format QML Selection"))
        .setDefaultKeySequence(QKeySequence("Ctrl+Alt+A"))
        .addOnTriggered(this, &QmlFormatSelectionPlugin::formatSelection);
}

void QmlFormatSelectionPlugin::extensionsInitialized(void)
{
}

ExtensionSystem::IPlugin::ShutdownFlag QmlFormatSelectionPlugin::aboutToShutdown(void)
{
    return SynchronousShutdown;
}

void QmlFormatSelectionPlugin::formatSelection(void)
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
        // 没有选区时, 格式化光标所在行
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

    // 获取完整源码, 保留全文语法上下文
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

    // 一个撤销事务, 所有修改一次撤销
    QTextCursor editCursor(document);
    // 新建的 QTextCursor 默认停在位置 0, 撤销时 Qt 会把光标恢复到编辑块起始
    // 位置(即文档开头). 先把游标移到选区起点, 撤销后光标才会回到原处.
    editCursor.setPosition(selectionStart);
    editCursor.beginEditBlock();

    // 记录所有受影响编辑在新文档中的覆盖范围(编辑从后往前应用, 各 mStart 不变).
    int affectedStart = -1;
    int affectedEnd = -1;

    // 必须从后往前应用, 避免前面的修改影响后面的 offset
    for (int i = edits.size() - 1; i >= 0; i--) {
        const QmlFormatEdit& edit = edits.at(i);

        if (edit.mStart < 0 || edit.mLength < 0 || edit.mStart + edit.mLength > source.size()) {
            qDebug("invalid edit: start=%d length=%d", edit.mStart, edit.mLength);
            continue;
        }

        editCursor.setPosition(edit.mStart);
        editCursor.setPosition(edit.mStart + edit.mLength, QTextCursor::KeepAnchor);

        editCursor.insertText(edit.mReplacement);

        const int editEnd = edit.mStart + edit.mReplacement.size();

        if (affectedStart < 0 || edit.mStart < affectedStart)
            affectedStart = edit.mStart;

        if (editEnd > affectedEnd)
            affectedEnd = editEnd;
    }

    editCursor.endEditBlock();

    // 回写后选中所有受影响的内容(按文本变化后的长度钳制).
    QTextCursor afterEdit = editor->textCursor();
    const int maxPos = qMax(0, document->characterCount() - 1);
    const int anchor = qMin(qMax(affectedStart, 0), maxPos);
    const int position = qMin(qMax(affectedEnd, anchor), maxPos);
    afterEdit.setPosition(anchor);
    afterEdit.setPosition(position, QTextCursor::KeepAnchor);
    editor->setTextCursor(afterEdit);

    qDebug("apply %d edits done", edits.size());
    qDebug("formatSelection done");
}

}  // namespace QmlFormatSelection::Internal
