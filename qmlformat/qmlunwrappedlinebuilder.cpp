
#include "qmlunwrappedlinebuilder.h"

#include <QtGlobal>

namespace {

QmlBraceKind braceKindAt(
    const QmlParseResult &parseResult,
    int tokenIndex)
{
    if (tokenIndex < 0
        || tokenIndex >= parseResult.braceKinds.size()) {
        return QmlBraceKind::Unknown;
    }

    return parseResult.braceKinds.at(tokenIndex);
}

int matchingPairAt(
    const QmlParseResult &parseResult,
    int tokenIndex)
{
    if (tokenIndex < 0
        || tokenIndex >= parseResult.matchingPairs.size()) {
        return -1;
    }

    return parseResult.matchingPairs.at(tokenIndex);
}

QString tokenText(
    const QString &source,
    const QVector<QmlToken> &tokens,
    int index)
{
    if (index < 0 || index >= tokens.size())
        return QString();

    const QmlToken &token = tokens.at(index);

    return source.mid(token.offset, token.length);
}

int previousTokenIndex(
    const QVector<QmlToken> &tokens,
    int index)
{
    for (int i = index - 1; i >= 0; --i) {
        if (tokens.at(i).kind != QmlTokenKind::Newline)
            return i;
    }

    return -1;
}

bool isKeyword(
    const QString &source,
    const QVector<QmlToken> &tokens,
    int index,
    const QString &keyword)
{
    return index >= 0
        && tokens.at(index).kind == QmlTokenKind::Identifier
        && tokenText(source, tokens, index) == keyword;
}

// 判断左花括号是否属于 switch 代码块。
bool isSwitchBrace(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QmlParseResult &parseResult,
    int braceIndex)
{
    const int rightParen = previousTokenIndex(tokens, braceIndex);

    if (rightParen < 0
        || tokens.at(rightParen).kind != QmlTokenKind::RightParen) {
        return false;
    }

    const int leftParen = matchingPairAt(parseResult, rightParen);

    if (leftParen < 0)
        return false;

    const int switchIndex = previousTokenIndex(tokens, leftParen);

    return isKeyword(source, tokens, switchIndex,
                     QStringLiteral("switch"));
}

// 简单判断左方括号是否为数组字面量，而不是下标访问。
bool isArrayLiteralOpen(
    const QString &source,
    const QVector<QmlToken> &tokens,
    int bracketIndex)
{
    const int previous = previousTokenIndex(tokens, bracketIndex);

    if (previous < 0)
        return true;

    const QmlTokenKind kind = tokens.at(previous).kind;

    if (kind == QmlTokenKind::Operator
        || kind == QmlTokenKind::Colon
        || kind == QmlTokenKind::Comma
        || kind == QmlTokenKind::LeftParen
        || kind == QmlTokenKind::LeftBracket) {
        return true;
    }

    if (isKeyword(source, tokens, previous, QStringLiteral("return")))
        return true;

    return false;
}

struct SwitchContext
{
    int braceToken = -1;
    int baseIndent = 0;
    bool waitingForCaseColon = false;
};

} // namespace

QmlUnwrappedLineResult QmlUnwrappedLineBuilder::build(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QmlParseResult &parseResult) const
{
    QmlUnwrappedLineResult result;

    if (tokens.isEmpty())
        return result;

    QmlUnwrappedLine currentLine;

    int indentLevel = 0;
    int parenDepth = 0;

    QVector<int> arrayPairs;
    QVector<SwitchContext> switchStack;

    const auto flushLine = [&]() {
        if (currentLine.firstToken < 0)
            return;

        result.lines.append(currentLine);
        currentLine = QmlUnwrappedLine();
    };

    const auto appendToken = [&](int tokenIndex) {
        const QmlToken &token = tokens.at(tokenIndex);

        if (currentLine.firstToken < 0) {
            currentLine.firstToken = tokenIndex;
            currentLine.indentLevel = qMax(0, indentLevel);
            currentLine.startOffset = token.offset;
        }

        currentLine.lastToken = tokenIndex;
        currentLine.endOffset = token.offset + token.length;

        if (token.kind == QmlTokenKind::Comment)
            currentLine.containsComment = true;
    };

    for (int i = 0; i < tokens.size(); ++i) {
        const QmlToken &token = tokens.at(i);

        if (token.kind == QmlTokenKind::EndOfFile) {
            flushLine();
            break;
        }

        // 原始换行结束当前逻辑行。
        // 数组字面量内部的换行不拆行，保持数组为一行。
        if (token.kind == QmlTokenKind::Newline) {
            if (arrayPairs.isEmpty())
                flushLine();

            continue;
        }

        // switch 中的 case/default 标签。
        if (token.kind == QmlTokenKind::Identifier
            && currentLine.firstToken < 0
            && !switchStack.isEmpty()
            && (tokenText(source, tokens, i) == QStringLiteral("case")
                || tokenText(source, tokens, i) == QStringLiteral("default"))) {

            const SwitchContext &context = switchStack.last();

            indentLevel = context.baseIndent + 1;
            switchStack.last().waitingForCaseColon = true;
        }

        // 左圆括号。
        if (token.kind == QmlTokenKind::LeftParen) {
            appendToken(i);
            ++parenDepth;
            continue;
        }

        // 右圆括号。
        if (token.kind == QmlTokenKind::RightParen) {
            appendToken(i);
            parenDepth = qMax(0, parenDepth - 1);
            continue;
        }

        // 左方括号：只对数组字面量增加续行缩进。
        if (token.kind == QmlTokenKind::LeftBracket) {
            const int pair = matchingPairAt(parseResult, i);

            if (pair == i + 1) {
                appendToken(i);
                appendToken(pair);
                ++i;
                continue;
            }

            appendToken(i);

            if (pair > i && isArrayLiteralOpen(source, tokens, i)) {
                arrayPairs.append(i);
                ++indentLevel;
            }

            continue;
        }

        // 右方括号。
        if (token.kind == QmlTokenKind::RightBracket) {
            const int pair = matchingPairAt(parseResult, i);

            if (arrayPairs.contains(pair)) {
                if (currentLine.lastToken >= 0
                    && token.line > tokens.at(currentLine.lastToken).line) {
                    flushLine();
                }

                --indentLevel;
                arrayPairs.removeOne(pair);
                appendToken(i);
            } else {
                appendToken(i);
            }

            continue;
        }

        // 左花括号。
        if (token.kind == QmlTokenKind::LeftBrace) {
            const int pair = matchingPairAt(parseResult, i);

            // 空对象或空代码块保持在同一行。
            if (pair == i + 1
                && pair < tokens.size()
                && tokens.at(pair).kind == QmlTokenKind::RightBrace) {
                appendToken(i);
                appendToken(pair);
                ++i;
                continue;
            }

            appendToken(i);

            const QmlBraceKind kind = braceKindAt(parseResult, i);

            const bool switchBrace =
                isSwitchBrace(source, tokens, parseResult, i);

            if (kind != QmlBraceKind::JavaScriptObject)
                flushLine();

            if (switchBrace) {
                SwitchContext context;
                context.braceToken = i;
                context.baseIndent = indentLevel;
                switchStack.append(context);
            }

            if (pair > i)
                ++indentLevel;

            continue;
        }

        // 右花括号。
        if (token.kind == QmlTokenKind::RightBrace) {
            const int pair = matchingPairAt(parseResult, i);

            const QmlBraceKind kind = braceKindAt(parseResult, pair);

            // 关闭 switch 时，先恢复到 switch 内部的基础缩进。
            if (!switchStack.isEmpty()
                && switchStack.last().braceToken == pair) {
                indentLevel = switchStack.last().baseIndent + 1;
                switchStack.removeLast();
            }

            if (pair >= 0 && indentLevel > 0) {
                if (kind == QmlBraceKind::JavaScriptObject) {
                    if (currentLine.lastToken >= 0
                        && token.line > tokens.at(currentLine.lastToken).line) {
                        flushLine();
                    }

                    --indentLevel;
                    appendToken(i);
                    continue;
                }

                flushLine();
                --indentLevel;
                appendToken(i);
                flushLine();
                continue;
            }

            flushLine();
            appendToken(i);
            flushLine();
            continue;
        }

        appendToken(i);

        // switch 的 case/default 标签冒号。
        if (token.kind == QmlTokenKind::Colon
            && !switchStack.isEmpty()
            && switchStack.last().waitingForCaseColon) {
            indentLevel = switchStack.last().baseIndent + 2;
            switchStack.last().waitingForCaseColon = false;
            continue;
        }

        // 分号只有在圆括号外才结束逻辑行。
        if (token.kind == QmlTokenKind::Semicolon
            && parenDepth == 0) {
            flushLine();
        }
    }

    flushLine();

    return result;
}
