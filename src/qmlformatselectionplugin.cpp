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
#include "qmllexer.h"


using namespace Core;

namespace QmlFormatSelection::Constants {

const char ACTION_ID[] = "QmlFormatSelection.Action";
const char MENU_ID[] = "QmlFormatSelection.Menu";

}  // namespace QmlFormatSelection::Constants

namespace QmlFormatSelection::Internal {

namespace {

// 返回文本中的有效 token(忽略换行与文件结束).
QVector<QmlToken> significantTokens(const QString& text)
{
    QVector<QmlToken> tokens;
    QmlLexer lexer;
    const QmlLexResult result = lexer.tokenize(text);

    for (const QmlToken& token : result.mTokens) {
        if (token.mKind == QML_TOKEN_NEWLINE || token.mKind == QML_TOKEN_END_OF_FILE)
            continue;

        tokens.append(token);
    }

    return tokens;
}

// 在编辑的原文与替换文本之间按 token(kind+text) 做 LCS 对齐,
// 返回原文 token 对应的替换 token 下标(未对齐为 -1).
QVector<int> alignEditTokens(const QString& original, const QString& replacement)
{
    const QVector<QmlToken> sourceTokens = significantTokens(original);
    const QVector<QmlToken> targetTokens = significantTokens(replacement);
    const int sourceCount = sourceTokens.size();
    const int targetCount = targetTokens.size();
    QVector<int> mapping(sourceCount, -1);

    if (sourceCount == 0 || targetCount == 0)
        return mapping;

    QVector<QVector<int>> lcs(sourceCount + 1, QVector<int>(targetCount + 1, 0));

    for (int i = sourceCount - 1; i >= 0; --i) {
        for (int j = targetCount - 1; j >= 0; --j) {
            const QmlToken& sourceToken = sourceTokens.at(i);
            const QmlToken& targetToken = targetTokens.at(j);

            if (sourceToken.mKind == targetToken.mKind
                && sourceToken.text(original) == targetToken.text(replacement)) {
                lcs[i][j] = lcs[i + 1][j + 1] + 1;
            } else {
                lcs[i][j] = qMax(lcs[i + 1][j], lcs[i][j + 1]);
            }
        }
    }

    int i = 0;
    int j = 0;

    while (i < sourceCount && j < targetCount) {
        const QmlToken& sourceToken = sourceTokens.at(i);
        const QmlToken& targetToken = targetTokens.at(j);

        if (sourceToken.mKind == targetToken.mKind
            && sourceToken.text(original) == targetToken.text(replacement)) {
            mapping[i] = j;
            ++i;
            ++j;
        } else if (lcs[i + 1][j] >= lcs[i][j + 1]) {
            ++i;
        } else {
            ++j;
        }
    }

    return mapping;
}

// 把编辑原文中的位置映射到替换文本中的位置.
int mapPositionInsideEdit(const QString& original, const QString& replacement, int position)
{
    const QVector<QmlToken> sourceTokens = significantTokens(original);
    const QVector<QmlToken> targetTokens = significantTokens(replacement);
    const QVector<int> mapping = alignEditTokens(original, replacement);

    // 定位 position 所在或之后的第一个原文 token.
    int tokenIndex = -1;

    for (int i = 0; i < sourceTokens.size(); ++i) {
        const QmlToken& token = sourceTokens.at(i);

        if (position < token.mOffset + token.mLength) {
            tokenIndex = i;
            break;
        }
    }

    if (tokenIndex < 0)
        return replacement.size();

    const int mapped = mapping.at(tokenIndex);

    if (mapped >= 0) {
        const QmlToken& sourceToken = sourceTokens.at(tokenIndex);
        const QmlToken& targetToken = targetTokens.at(mapped);

        if (position < sourceToken.mOffset)
            return targetToken.mOffset;

        const int offset = position - sourceToken.mOffset;
        return targetToken.mOffset + qMin(offset, targetToken.mLength);
    }

    // 未对齐 token: 落到前一个已对齐 token 末尾, 否则后一个已对齐 token 开头.
    for (int i = tokenIndex - 1; i >= 0; --i) {
        if (mapping.at(i) >= 0) {
            const QmlToken& target = targetTokens.at(mapping.at(i));
            return target.mOffset + target.mLength;
        }
    }

    for (int i = tokenIndex + 1; i < sourceTokens.size(); ++i) {
        if (mapping.at(i) >= 0)
            return targetTokens.at(mapping.at(i)).mOffset;
    }

    return replacement.size();
}

// 把原文档位置按编辑映射到回写后的文档位置.
int mapPositionThroughEdits(const QString& source, const QList<QmlFormatEdit>& edits, int position)
{
    int delta = 0;

    for (const QmlFormatEdit& edit : edits) {
        const int editEnd = edit.mStart + edit.mLength;

        if (position <= edit.mStart)
            break;

        if (position >= editEnd) {
            delta += edit.mReplacement.size() - edit.mLength;
            continue;
        }

        const QString original = source.mid(edit.mStart, edit.mLength);
        const int mapped = mapPositionInsideEdit(original, edit.mReplacement,
                                                 position - edit.mStart);

        return edit.mStart + delta + mapped;
    }

    return position + delta;
}

// 将选区边界向外扩展到完整 token, 保证选中 token 不被截断.
void snapSelectionToTokens(const QString& text, int& start, int& end)
{
    const QVector<QmlToken> tokens = significantTokens(text);

    for (const QmlToken& token : tokens) {
        const int tokenStart = token.mOffset;
        const int tokenEnd = token.mOffset + token.mLength;

        if (tokenStart < start && start < tokenEnd)
            start = tokenStart;

        if (tokenStart < end && end < tokenEnd)
            end = tokenEnd;
    }
}

}  // namespace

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

    // 记录格式化前的光标/选区, 回写后原样恢复.
    const int originalAnchor = cursor.anchor();
    const int originalPosition = cursor.position();
    const bool hadSelection = cursor.hasSelection();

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
    }

    editCursor.endEditBlock();

    // 回写后按 token 内容恢复格式化之前的选区: 位置先按编辑映射到新文本,
    // 再把选区边界扩展到完整 token, 保证选中 token 不被截断.
    QString formattedSource = document->toPlainText();
    formattedSource.replace(QChar::ParagraphSeparator, QLatin1Char('\n'));

    int newAnchor = mapPositionThroughEdits(source, edits, originalAnchor);
    int newPosition = mapPositionThroughEdits(source, edits, originalPosition);

    if (hadSelection) {
        int selStart = qMin(newAnchor, newPosition);
        int selEnd = qMax(newAnchor, newPosition);
        snapSelectionToTokens(formattedSource, selStart, selEnd);

        if (newAnchor <= newPosition) {
            newAnchor = selStart;
            newPosition = selEnd;
        } else {
            newAnchor = selEnd;
            newPosition = selStart;
        }
    }

    QTextCursor afterEdit = editor->textCursor();
    const int maxPos = qMax(0, document->characterCount() - 1);
    newAnchor = qBound(0, newAnchor, maxPos);
    newPosition = qBound(0, newPosition, maxPos);
    afterEdit.setPosition(newAnchor);
    afterEdit.setPosition(newPosition, QTextCursor::KeepAnchor);
    editor->setTextCursor(afterEdit);

    qDebug("apply %d edits done", edits.size());
    qDebug("formatSelection done");
}

}  // namespace QmlFormatSelection::Internal
