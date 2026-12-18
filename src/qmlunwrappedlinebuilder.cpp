#include <QtGlobal>

#include "qmlunwrappedlinebuilder.h"


namespace QmlFormatSelection {

namespace {

QML_BRACE_KIND braceKindAt(const QmlParseResult& parseResult, int tokenIndex)
{
    if (tokenIndex < 0 || tokenIndex >= parseResult.mBraceKinds.size()) {
        return UNKNOW;
    }

    return parseResult.mBraceKinds.at(tokenIndex);
}

int matchingPairAt(const QmlParseResult& parseResult, int tokenIndex)
{
    if (tokenIndex < 0 || tokenIndex >= parseResult.mMatchingPairs.size()) {
        return -1;
    }

    return parseResult.mMatchingPairs.at(tokenIndex);
}

QString tokenText(const QString& source, const QVector<QmlToken>& tokens, int index)
{
    if (index < 0 || index >= tokens.size()) {
        return QString();
    }

    const QmlToken& token = tokens.at(index);

    return source.mid(token.mOffset, token.mLength);
}

int previousTokenIndex(const QVector<QmlToken>& tokens, int index)
{
    for (int i = index - 1; i >= 0; --i) {
        if (tokens.at(i).mKind != QML_TOKEN_NEWLINE) {
            return i;
        }
    }

    return -1;
}

bool isKeyword(const QString& source, const QVector<QmlToken>& tokens, int index, const QString& keyword)
{
    return index >= 0 && tokens.at(index).mKind == QML_TOKEN_IDENTIFIER && tokenText(source, tokens, index) == keyword;
}

// 判断左花括号是否属于 switch 代码块.
bool isSwitchBrace(const QString& source, const QVector<QmlToken>& tokens, const QmlParseResult& parseResult, int braceIndex)
{
    const int rightParen = previousTokenIndex(tokens, braceIndex);

    if (rightParen < 0 || tokens.at(rightParen).mKind != QML_TOKEN_RIGHT_PAREN) {
        return false;
    }

    const int leftParen = matchingPairAt(parseResult, rightParen);

    if (leftParen < 0) {
        return false;
    }

    const int switchIndex = previousTokenIndex(tokens, leftParen);

    return isKeyword(source, tokens, switchIndex, QStringLiteral("switch"));
}

// 简单判断左方括号是否为数组字面量, 而不是下标访问.
bool isArrayLiteralOpen(const QString& source, const QVector<QmlToken>& tokens, int bracketIndex)
{
    const int previous = previousTokenIndex(tokens, bracketIndex);

    if (previous < 0) {
        return true;
    }

    const QML_TOKEN_KIND kind = tokens.at(previous).mKind;

    if (kind == QML_TOKEN_OPERATOR || kind == QML_TOKEN_COLON || kind == QML_TOKEN_COMMA || kind == QML_TOKEN_LEFT_PAREN ||
        kind == QML_TOKEN_LEFT_BRACKET) {
        return true;
    }

    if (isKeyword(source, tokens, previous, QStringLiteral("return"))) {
        return true;
    }

    return false;
}

// 判断数组字面量是否为"跨行的对象字面量数组":
// 数组内有换行, 且顶层元素全部是对象字面量, 每个元素各占一行.
// 这类数组保持多行结构(每个对象一行), 不做合并成一行的处理.
bool isMultilineObjectArray(const QVector<QmlToken>& tokens,
                            const QmlParseResult& parseResult,
                            int bracketIndex)
{
    const int closeIndex = matchingPairAt(parseResult, bracketIndex);

    if (closeIndex <= bracketIndex)
        return false;

    bool hasNewline = false;
    bool expectElementStart = true;
    int elementCount = 0;
    int depth = 0;

    for (int i = bracketIndex + 1; i < closeIndex; ++i) {
        const QmlToken& token = tokens.at(i);

        if (token.mKind == QML_TOKEN_NEWLINE) {
            hasNewline = true;
            continue;
        }

        if (token.mKind == QML_TOKEN_COMMENT)
            continue;

        if (depth == 0 && expectElementStart) {
            if (token.mKind != QML_TOKEN_LEFT_BRACE
                || braceKindAt(parseResult, i) != JAVA_SCRIPT_OBJECT) {
                return false;
            }

            expectElementStart = false;
            ++elementCount;
        }

        if (token.mKind == QML_TOKEN_LEFT_BRACE
            || token.mKind == QML_TOKEN_LEFT_PAREN
            || token.mKind == QML_TOKEN_LEFT_BRACKET) {
            ++depth;
        } else if (token.mKind == QML_TOKEN_RIGHT_BRACE
                   || token.mKind == QML_TOKEN_RIGHT_PAREN
                   || token.mKind == QML_TOKEN_RIGHT_BRACKET) {
            --depth;
        } else if (depth == 0 && token.mKind == QML_TOKEN_COMMA) {
            expectElementStart = true;
        }
    }

    return hasNewline && elementCount >= 2;
}

struct SwitchContext {
    int braceToken = -1;
    int baseIndent = 0;
    bool waitingForCaseColon = false;
};

}  // namespace

QmlUnwrappedLineResult QmlUnwrappedLineBuilder::build(const QString& source,
                                                      const QVector<QmlToken>& tokens,
                                                      const QmlParseResult& parseResult) const
{
    QmlUnwrappedLineResult result;

    if (tokens.isEmpty()) {
        return result;
    }

    QmlUnwrappedLine currentLine;

    int indentLevel = 0;
    int parenDepth = 0;
    int delimiterDepth = 0;

    QVector<int> arrayPairs;
    QVector<int> objectArrayDepths;
    QVector<SwitchContext> switchStack;

    const auto flushLine = [&]() {
        if (currentLine.mFirstToken < 0) {
            return;
        }

        result.mLines.append(currentLine);
        currentLine = QmlUnwrappedLine();
    };

    const auto appendToken = [&](int tokenIndex) {
        const QmlToken& token = tokens.at(tokenIndex);

        if (currentLine.mFirstToken < 0) {
            currentLine.mFirstToken = tokenIndex;
            currentLine.mIndentLevel = qMax(0, indentLevel);
            currentLine.mStartOffset = token.mOffset;
        }

        currentLine.mLastToken = tokenIndex;
        currentLine.mEndOffset = token.mOffset + token.mLength;

        if (token.mKind == QML_TOKEN_COMMENT) {
            currentLine.mContainsComment = true;
        }
    };

    for (int i = 0; i < tokens.size(); ++i) {
        const QmlToken& token = tokens.at(i);

        if (token.mKind == QML_TOKEN_END_OF_FILE) {
            flushLine();
            break;
        }

        // 原始换行结束当前逻辑行.
        // 数组字面量内部的换行不拆行, 保持数组为一行.
        // 但含行尾注释的数组元素必须各自成行, 否则注释会把后续元素吞掉.
        if (token.mKind == QML_TOKEN_NEWLINE) {
            if (arrayPairs.isEmpty() || currentLine.mContainsComment) {
                flushLine();
            } else if (!objectArrayDepths.isEmpty()
                       && delimiterDepth == objectArrayDepths.last()) {
                // 跨行对象数组: 顶层元素各自成行.
                flushLine();
            }

            continue;
        }

        // switch 中的 case/default 标签.
        if (token.mKind == QML_TOKEN_IDENTIFIER && currentLine.mFirstToken < 0 && !switchStack.isEmpty() &&
            (tokenText(source, tokens, i) == QStringLiteral("case") ||
             tokenText(source, tokens, i) == QStringLiteral("default"))) {
            const SwitchContext& context = switchStack.last();

            indentLevel = context.baseIndent + 1;
            switchStack.last().waitingForCaseColon = true;
        }

        // 左圆括号.
        if (token.mKind == QML_TOKEN_LEFT_PAREN) {
            appendToken(i);
            ++parenDepth;
            ++delimiterDepth;
            continue;
        }

        // 右圆括号.
        if (token.mKind == QML_TOKEN_RIGHT_PAREN) {
            appendToken(i);
            parenDepth = qMax(0, parenDepth - 1);
            delimiterDepth = qMax(0, delimiterDepth - 1);
            continue;
        }

        // 左方括号: 只对数组字面量增加续行缩进.
        if (token.mKind == QML_TOKEN_LEFT_BRACKET) {
            const int pair = matchingPairAt(parseResult, i);

            if (pair == i + 1) {
                appendToken(i);
                appendToken(pair);
                ++i;
                continue;
            }

            appendToken(i);
            ++delimiterDepth;

            if (pair > i && isArrayLiteralOpen(source, tokens, i)) {
                arrayPairs.append(i);
                ++indentLevel;

                if (isMultilineObjectArray(tokens, parseResult, i))
                    objectArrayDepths.append(delimiterDepth);
            }

            continue;
        }

        // 右方括号.
        if (token.mKind == QML_TOKEN_RIGHT_BRACKET) {
            const int pair = matchingPairAt(parseResult, i);

            if (arrayPairs.contains(pair)) {
                if (currentLine.mLastToken >= 0 && token.mLine > tokens.at(currentLine.mLastToken).mLine) {
                    flushLine();
                }

                if (!objectArrayDepths.isEmpty()
                    && objectArrayDepths.last() == delimiterDepth) {
                    objectArrayDepths.removeLast();
                }

                --indentLevel;
                arrayPairs.removeOne(pair);
                delimiterDepth = qMax(0, delimiterDepth - 1);
                appendToken(i);
            } else {
                appendToken(i);
                delimiterDepth = qMax(0, delimiterDepth - 1);
            }

            continue;
        }

        // 左花括号.
        if (token.mKind == QML_TOKEN_LEFT_BRACE) {
            const int pair = matchingPairAt(parseResult, i);

            // 空对象或空代码块保持在同一行.
            if (pair == i + 1 && pair < tokens.size() && tokens.at(pair).mKind == QML_TOKEN_RIGHT_BRACE) {
                appendToken(i);
                appendToken(pair);
                ++i;
                continue;
            }

            appendToken(i);
            ++delimiterDepth;

            const QML_BRACE_KIND kind = braceKindAt(parseResult, i);

            const bool switchBrace = isSwitchBrace(source, tokens, parseResult, i);

            if (kind != JAVA_SCRIPT_OBJECT) {
                flushLine();
            }

            if (switchBrace) {
                SwitchContext context;
                context.braceToken = i;
                context.baseIndent = indentLevel;
                switchStack.append(context);
            }

            if (pair > i) {
                ++indentLevel;
            }

            continue;
        }

        // 右花括号.
        if (token.mKind == QML_TOKEN_RIGHT_BRACE) {
            const int pair = matchingPairAt(parseResult, i);

            const QML_BRACE_KIND kind = braceKindAt(parseResult, pair);

            // 关闭 switch 时, 先恢复到 switch 内部的基础缩进.
            if (!switchStack.isEmpty() && switchStack.last().braceToken == pair) {
                indentLevel = switchStack.last().baseIndent + 1;
                switchStack.removeLast();
            }

            if (pair >= 0 && indentLevel > 0) {
                if (kind == JAVA_SCRIPT_OBJECT) {
                    if (currentLine.mLastToken >= 0 && token.mLine > tokens.at(currentLine.mLastToken).mLine) {
                        flushLine();
                    }

                    --indentLevel;
                    delimiterDepth = qMax(0, delimiterDepth - 1);
                    appendToken(i);
                    continue;
                }

                flushLine();
                --indentLevel;
                delimiterDepth = qMax(0, delimiterDepth - 1);
                appendToken(i);
                flushLine();
                continue;
            }

            flushLine();
            appendToken(i);
            flushLine();
            delimiterDepth = qMax(0, delimiterDepth - 1);
            continue;
        }

        appendToken(i);

        // switch 的 case/default 标签冒号.
        if (token.mKind == QML_TOKEN_COLON && !switchStack.isEmpty() && switchStack.last().waitingForCaseColon) {
            indentLevel = switchStack.last().baseIndent + 2;
            switchStack.last().waitingForCaseColon = false;
            continue;
        }

        // 分号只有在圆括号外才结束逻辑行.
        if (token.mKind == QML_TOKEN_SEMICOLON && parenDepth == 0) {
            flushLine();
        }
    }

    flushLine();

    return result;
}

}  // namespace QmlFormatSelection
