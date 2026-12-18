#include <QDebug>
#include <QtGlobal>

#include "qmlformat.h"
#include "qmlformatengine.h"
#include "qmllexer.h"
#include "qmltokenparser.h"
#include "qmlunwrappedlinebuilder.h"


namespace QmlFormatSelection {

QList<QmlFormatEdit> QmlFormat::formatToEdits(const QString& source, int selectionStart, int selectionEnd)
{
    QList<QmlFormatEdit> edits;

    if (source.isEmpty()) {
        return edits;
    }

    if (selectionStart < 0 || selectionEnd > source.size() || selectionStart >= selectionEnd) {
        return edits;
    }

    QmlLexer lexer;
    QmlLexResult lexResult = lexer.tokenize(source);

    qDebug() << "QmlFormat:"
             << "tokens =" << lexResult.mTokens.size() << "errors =" << lexResult.mErrors.size() << "range =" << selectionStart
             << selectionEnd;

    QmlTokenParser parser;

    QmlParseResult parseResult = parser.parse(source, lexResult.mTokens);

    qDebug() << "QmlParser:"
             << "errors =" << parseResult.mErrors.size();

    for (int i = 0; i < lexResult.mTokens.size(); ++i) {
        const QmlToken& token = lexResult.mTokens.at(i);

        if (token.mKind != QML_TOKEN_LEFT_BRACE) {
            continue;
        }

        const int pair = parseResult.mMatchingPairs.at(i);

        QString snippet;

        if (pair >= 0) {
            const int start = token.mOffset;
            const int end = lexResult.mTokens.at(pair).mOffset;

            snippet = source.mid(start, end - start + 1);
            snippet = snippet.left(80);
        }

        qDebug().noquote() << "Brace:"
                           << "offset =" << token.mOffset << "kind =" << int(parseResult.mBraceKinds.at(i)) << "pair =" << pair
                           << "text =" << snippet;
    }

    QmlUnwrappedLineBuilder builder;

    QmlUnwrappedLineResult lineResult = builder.build(source, lexResult.mTokens, parseResult);

    qDebug() << "QmlUnwrappedLine:"
             << "lines =" << lineResult.mLines.size();

    for (const QmlUnwrappedLine& line : lineResult.mLines) {
        qDebug() << "Line:"
                 << "tokens =" << line.mFirstToken << "to" << line.mLastToken << "offset =" << line.mStartOffset << "to"
                 << line.mEndOffset << "indent =" << line.mIndentLevel << "comment =" << line.mContainsComment;
    }

    for (const QmlUnwrappedLine& line : lineResult.mLines) {
        qDebug().noquote() << QString("Line: indent=%1, tokens=%2..%3, text=[%4]")
                                  .arg(line.mIndentLevel)
                                  .arg(line.mFirstToken)
                                  .arg(line.mLastToken)
                                  .arg(source.mid(line.mStartOffset, line.mEndOffset - line.mStartOffset));
    }

    // --------------------------------------------------
    // 1. 筛选选区涉及的逻辑行
    // --------------------------------------------------

    QmlUnwrappedLineResult selectedLineResult;

    int firstLine = -1;
    int lastLine = -1;

    for (int i = 0; i < lineResult.mLines.size(); ++i) {
        const QmlUnwrappedLine& line = lineResult.mLines.at(i);

        if (line.mStartOffset < selectionEnd && line.mEndOffset > selectionStart) {
            if (firstLine < 0) {
                firstLine = i;
            }

            lastLine = i;
            selectedLineResult.mLines.append(line);
        }
    }

    // 判断指定逻辑行是否为 id: 属性行。
    const auto isIdLineAt = [&](int lineIndex) {
        if (lineIndex < 0 || lineIndex >= lineResult.mLines.size()) {
            return false;
        }

        const QmlUnwrappedLine& line = lineResult.mLines.at(lineIndex);

        if (line.mFirstToken < 0 || line.mFirstToken >= lexResult.mTokens.size()) {
            return false;
        }

        const QmlToken& first = lexResult.mTokens.at(line.mFirstToken);

        return first.mKind == QML_TOKEN_IDENTIFIER && first.text(source) == QLatin1String("id");
    };

    // 独占一行的 '}'，用于判断 id 行下方是否还有实质代码。
    const auto isStandaloneCloseBraceAt = [&](int lineIndex) {
        if (lineIndex < 0 || lineIndex >= lineResult.mLines.size()) {
            return false;
        }

        const QmlUnwrappedLine& line = lineResult.mLines.at(lineIndex);

        return line.mFirstToken >= 0 && line.mFirstToken == line.mLastToken
            && lexResult.mTokens.at(line.mFirstToken).mKind == QML_TOKEN_RIGHT_BRACE;
    };

    // 独立行首注释行（首个 token 就是 // 或 /* 注释）。
    const auto isCommentLineAt = [&](int lineIndex) {
        if (lineIndex < 0 || lineIndex >= lineResult.mLines.size()) {
            return false;
        }

        const QmlUnwrappedLine& line = lineResult.mLines.at(lineIndex);

        return line.mFirstToken >= 0 && line.mFirstToken < lexResult.mTokens.size()
            && lexResult.mTokens.at(line.mFirstToken).mKind == QML_TOKEN_COMMENT;
    };

    const auto rebuildSelectedLines = [&]() {
        selectedLineResult.mLines.clear();

        for (int i = firstLine; i <= lastLine; ++i) {
            selectedLineResult.mLines.append(lineResult.mLines.at(i));
        }
    };

    // 下一逻辑行是同一物理行上的内联块首行时（如 "ListElement {Text: ...}"
    // 被拆成 '{' / 'Text:' / '}' 三个逻辑行），不能把它纳入 id 选区：
    // 同物理行的其余逻辑行会被一起卷入，重新渲染时展开成多行块。
    const auto startsInlineBlockOnSamePhysicalLine = [&](int lineIndex) {
        if (lineIndex < 0 || lineIndex >= lineResult.mLines.size()) {
            return false;
        }

        const QmlUnwrappedLine& ln = lineResult.mLines.at(lineIndex);

        if (ln.mFirstToken < 0 || ln.mLastToken < 0 || ln.mLastToken >= lexResult.mTokens.size()) {
            return false;
        }

        if (lexResult.mTokens.at(ln.mLastToken).mKind != QML_TOKEN_LEFT_BRACE) {
            return false;
        }

        const int physicalEnd = source.indexOf(QLatin1Char('\n'), ln.mEndOffset);

        return physicalEnd >= 0 && lineIndex + 1 < lineResult.mLines.size()
            && lineResult.mLines.at(lineIndex + 1).mStartOffset <= physicalEnd;
    };

    // 单行 Item 的形状：声明行 '{' 收尾，属性行与 '}' 都在同一物理行。
    struct SingleItemShape
    {
        int mHead = -1;
        int mEnd = -1;
        QString mType;
        QStringList mFields;
    };

    const auto parseSingleItemAt = [&](int headIndex) {
        SingleItemShape shape;

        if (headIndex < 0 || headIndex >= lineResult.mLines.size())
            return shape;

        const QmlUnwrappedLine& head = lineResult.mLines.at(headIndex);

        if (head.mFirstToken < 0 || head.mLastToken < head.mFirstToken
            || head.mLastToken >= lexResult.mTokens.size()) {
            return shape;
        }

        const QmlToken& first = lexResult.mTokens.at(head.mFirstToken);

        if (first.mKind != QML_TOKEN_IDENTIFIER)
            return shape;

        const QString type = first.text(source);

        if (type.isEmpty() || !type.at(0).isUpper())
            return shape;

        if (lexResult.mTokens.at(head.mLastToken).mKind != QML_TOKEN_LEFT_BRACE)
            return shape;

        const int physicalEnd = source.indexOf(QLatin1Char('\n'), head.mEndOffset);

        if (physicalEnd < 0)
            return shape;

        int end = headIndex + 1;

        while (end < lineResult.mLines.size() && lineResult.mLines.at(end).mStartOffset <= physicalEnd)
            ++end;

        if (end - headIndex < 3)
            return shape;

        const QmlUnwrappedLine& tail = lineResult.mLines.at(end - 1);

        if (tail.mFirstToken < 0 || tail.mLastToken >= lexResult.mTokens.size()
            || tail.mFirstToken != tail.mLastToken
            || lexResult.mTokens.at(tail.mFirstToken).mKind != QML_TOKEN_RIGHT_BRACE) {
            return shape;
        }

        shape.mHead = headIndex;
        shape.mEnd = end - 1;
        shape.mType = type;

        for (int k = headIndex + 1; k < end - 1; ++k) {
            const QmlUnwrappedLine& prop = lineResult.mLines.at(k);

            if (prop.mFirstToken < 0 || prop.mFirstToken + 1 > prop.mLastToken
                || prop.mLastToken >= lexResult.mTokens.size()) {
                return SingleItemShape();
            }

            if (lexResult.mTokens.at(prop.mFirstToken).mKind != QML_TOKEN_IDENTIFIER
                || lexResult.mTokens.at(prop.mFirstToken + 1).mKind != QML_TOKEN_COLON) {
                return SingleItemShape();
            }

            shape.mFields.append(lexResult.mTokens.at(prop.mFirstToken).text(source));
        }

        return shape;
    };

    /**
     * id 行与下方代码行之间固定 1 个空行：
     * 引擎只在 id 与后续逻辑行同时进入选区时才补空行，因此这里把相邻代码行
     * 纳入选区。若下方是独占 '}'（块结束）则不加空行，保持原状。
     */
    if (isIdLineAt(lastLine) && lastLine + 1 < lineResult.mLines.size() && !isStandaloneCloseBraceAt(lastLine + 1)
        && !startsInlineBlockOnSamePhysicalLine(lastLine + 1)) {
        ++lastLine;
        rebuildSelectedLines();
    }

    // 格式化行上方紧邻 id 行时，把 id 行纳入选区，
    // 由引擎在 id 行后补 1 个空行与下方内容隔开。
    if (firstLine > 0 && isIdLineAt(firstLine - 1)) {
        --firstLine;
        rebuildSelectedLines();
    }

    // 选区触及文件开头的 import 段时，扩展到覆盖整个 import 段。
    // 否则只选一行 import 看不到分块空行的效果。
    const auto isImportLine = [&](int lineIndex) {
        const QmlUnwrappedLine& line = lineResult.mLines.at(lineIndex);

        if (line.mFirstToken < 0 || line.mFirstToken >= lexResult.mTokens.size()) {
            return false;
        }

        const QmlToken& first = lexResult.mTokens.at(line.mFirstToken);

        return first.mKind == QML_TOKEN_IDENTIFIER && first.text(source) == QLatin1String("import");
    };

    int lastImportLine = -1;
    while (lastImportLine + 1 < lineResult.mLines.size() && isImportLine(lastImportLine + 1)) {
        ++lastImportLine;
    }

    if (firstLine >= 0 && firstLine <= lastImportLine) {
        firstLine = 0;
        lastLine = qMax(lastLine, lastImportLine);

        selectedLineResult.mLines.clear();
        for (int i = firstLine; i <= lastLine; ++i) {
            selectedLineResult.mLines.append(lineResult.mLines.at(i));
        }
    }

    // 选区触及信号处理器块时，扩展到覆盖整个块（声明行 + body + '}'），
    // 这样选任意部分都能压成单行，而不用精确选中三行。
    const auto isHandlerDeclLine = [&](int lineIndex) {
        const QmlUnwrappedLine& ln = lineResult.mLines.at(lineIndex);

        if (ln.mFirstToken < 0 || ln.mFirstToken >= lexResult.mTokens.size()) {
            return false;
        }

        const QmlToken& token = lexResult.mTokens.at(ln.mFirstToken);

        if (token.mKind != QML_TOKEN_IDENTIFIER) {
            return false;
        }

        const QString name = token.text(source);

        return name == QLatin1String("Component")
            || (name.startsWith(QLatin1String("on")) && name.size() > 2 && name.at(2).isUpper());
    };

    /**
     * 从选区首行向上找 handler 声明行。
     * 严禁跨越其他块：遇到独占 '}' 或另一个块声明立即停止，
     * 否则光标在兄弟 Item 上会误把前面的 handler 卷进选区。
     */
    const auto isCloseBraceLineAt = [&](int k) {
        const QmlUnwrappedLine& ln = lineResult.mLines.at(k);

        return ln.mFirstToken >= 0 && ln.mFirstToken == ln.mLastToken &&
               lexResult.mTokens.at(ln.mFirstToken).mKind == QML_TOKEN_RIGHT_BRACE;
    };

    int handlerStart = -1;

    for (int k = firstLine; k >= 0 && k >= firstLine - 2; --k) {
        if (isHandlerDeclLine(k)) {
            handlerStart = k;
            break;
        }

        if (k != firstLine && isCloseBraceLineAt(k)) {
            break;
        }
    }

    if (handlerStart >= 0) {
        // 从 handlerStart 找匹配的结束 '}'（同级缩进的独占 '}'）。
        const int baseIndent = lineResult.mLines.at(handlerStart).mIndentLevel;
        int handlerEnd = -1;

        for (int k = handlerStart + 1; k < lineResult.mLines.size(); ++k) {
            const QmlUnwrappedLine& ln = lineResult.mLines.at(k);

            if (ln.mIndentLevel == baseIndent && ln.mFirstToken >= 0 && ln.mFirstToken == ln.mLastToken
                && lexResult.mTokens.at(ln.mFirstToken).mKind == QML_TOKEN_RIGHT_BRACE) {
                handlerEnd = k;
                break;
            }
        }

        if (handlerEnd >= firstLine && firstLine >= handlerStart) {
            firstLine = qMin(firstLine, handlerStart);
            lastLine = qMax(lastLine, handlerEnd);

            selectedLineResult.mLines.clear();
            for (int i = firstLine; i <= lastLine; ++i) {
                selectedLineResult.mLines.append(lineResult.mLines.at(i));
            }
        }
    }

    // 选区触及三目表达式时，扩展到覆盖整个表达式（含跨行的 ? / : 续行），
    // 否则只选首行时 '?' / ':' 续行不会进入替换范围，格式化结果会断裂。
    {
        const auto linePendingQuestions = [&](int lineIndex) {
            const QmlUnwrappedLine& ln = lineResult.mLines.at(lineIndex);
            int pending = 0;

            for (int i = ln.mFirstToken; i <= ln.mLastToken && i < lexResult.mTokens.size(); ++i) {
                const QmlToken& t = lexResult.mTokens.at(i);

                if (t.mKind == QML_TOKEN_NEWLINE || t.mKind == QML_TOKEN_COMMENT) {
                    continue;
                }

                const QString text = t.text(source);

                if (t.mKind == QML_TOKEN_OPERATOR && text == QLatin1String("?")) {
                    ++pending;
                } else if (t.mKind == QML_TOKEN_COLON && pending > 0) {
                    --pending;
                }
            }

            return pending;
        };

        const auto startsWithTernaryContinuation = [&](int lineIndex) {
            const QmlUnwrappedLine& ln = lineResult.mLines.at(lineIndex);

            if (ln.mFirstToken < 0 || ln.mFirstToken >= lexResult.mTokens.size()) {
                return false;
            }

            const QmlToken& t = lexResult.mTokens.at(ln.mFirstToken);

            if (t.mKind == QML_TOKEN_COLON) {
                return true;
            }

            return t.mKind == QML_TOKEN_OPERATOR && t.text(source) == QLatin1String("?");
        };

        // 判断一行是否以三目冒号结尾(形如 "cond ? val :"):
        // 链式三目的下一级条件写在下一行, 行尾 ':' 表示表达式尚未结束.
        const auto lineEndsWithTernaryColon = [&](int lineIndex) {
            const QmlUnwrappedLine& ln = lineResult.mLines.at(lineIndex);
            int last = -1;

            for (int i = ln.mLastToken; i >= ln.mFirstToken && i >= 0; --i) {
                const QML_TOKEN_KIND kind = lexResult.mTokens.at(i).mKind;

                if (kind == QML_TOKEN_NEWLINE || kind == QML_TOKEN_COMMENT)
                    continue;

                last = i;
                break;
            }

            if (last < 0 || lexResult.mTokens.at(last).mKind != QML_TOKEN_COLON)
                return false;

            int depth = 0;
            bool hasQuestion = false;

            for (int i = ln.mFirstToken; i <= last && i < lexResult.mTokens.size(); ++i) {
                const QmlToken& token = lexResult.mTokens.at(i);

                if (token.mKind == QML_TOKEN_LEFT_PAREN
                    || token.mKind == QML_TOKEN_LEFT_BRACKET
                    || token.mKind == QML_TOKEN_LEFT_BRACE) {
                    ++depth;
                } else if (token.mKind == QML_TOKEN_RIGHT_PAREN
                           || token.mKind == QML_TOKEN_RIGHT_BRACKET
                           || token.mKind == QML_TOKEN_RIGHT_BRACE) {
                    --depth;
                } else if (depth == 0
                           && token.mKind == QML_TOKEN_OPERATOR
                           && token.text(source) == QLatin1String("?")) {
                    hasQuestion = true;
                }
            }

            return hasQuestion;
        };

        const auto isPropertyBindingLine = [&](int lineIndex) {
            const QmlUnwrappedLine& ln = lineResult.mLines.at(lineIndex);

            if (ln.mFirstToken < 0 || ln.mFirstToken >= lexResult.mTokens.size()
                || lexResult.mTokens.at(ln.mFirstToken).mKind != QML_TOKEN_IDENTIFIER) {
                return false;
            }

            for (int i = ln.mFirstToken + 1; i <= ln.mLastToken && i < lexResult.mTokens.size(); ++i) {
                const QML_TOKEN_KIND kind = lexResult.mTokens.at(i).mKind;

                if (kind == QML_TOKEN_IDENTIFIER || kind == QML_TOKEN_DOT) {
                    continue;
                }

                return kind == QML_TOKEN_COLON;
            }

            return false;
        };

        // 赋值语句或以 return 开头的行，后面跟 '?' 续行属于同一三目表达式。
        const auto isAssignmentOrReturnLine = [&](int lineIndex) {
            const QmlUnwrappedLine& ln = lineResult.mLines.at(lineIndex);

            if (ln.mFirstToken < 0 || ln.mFirstToken >= lexResult.mTokens.size()) {
                return false;
            }

            if (lexResult.mTokens.at(ln.mFirstToken).mKind == QML_TOKEN_IDENTIFIER
                && lexResult.mTokens.at(ln.mFirstToken).text(source) == QLatin1String("return")) {
                return true;
            }

            int depth = 0;

            for (int i = ln.mFirstToken; i <= ln.mLastToken && i < lexResult.mTokens.size(); ++i) {
                const QmlToken& t = lexResult.mTokens.at(i);

                if (t.mKind == QML_TOKEN_LEFT_PAREN || t.mKind == QML_TOKEN_LEFT_BRACKET) {
                    ++depth;
                } else if (t.mKind == QML_TOKEN_RIGHT_PAREN || t.mKind == QML_TOKEN_RIGHT_BRACKET) {
                    --depth;
                } else if (depth == 0 && t.mKind == QML_TOKEN_OPERATOR && t.text(source) == QLatin1String("=")) {
                    return true;
                }
            }

            return false;
        };

        // 向后扩展：当前行有未闭合的 '?'，或下一行以 '?' 开头且当前行是属性绑定。
        while (lastLine + 1 < lineResult.mLines.size()) {
            const bool pending = linePendingQuestions(lastLine) > 0;
            const bool nextContinues = startsWithTernaryContinuation(lastLine + 1);
            const bool nextIsQuestion = nextContinues
                                     && lexResult.mTokens.at(lineResult.mLines.at(lastLine + 1).mFirstToken).mKind
                                            == QML_TOKEN_OPERATOR;

            if (pending || (nextIsQuestion && (isPropertyBindingLine(lastLine) || isAssignmentOrReturnLine(lastLine)))) {
                ++lastLine;
            } else {
                break;
            }
        }

        // 向前扩展：选区从 ':' 或 '?' 续行开始时，回溯到三目首行。
        while (firstLine > 0 && startsWithTernaryContinuation(firstLine)
               && (linePendingQuestions(firstLine - 1) > 0 || isPropertyBindingLine(firstLine - 1)
                   || isAssignmentOrReturnLine(firstLine - 1))) {
            --firstLine;
        }

        // 行尾 ':' 的链式三目: 继续向下扩展, 覆盖后续各级条件行.
        while (lastLine + 1 < lineResult.mLines.size()
               && lineEndsWithTernaryColon(lastLine)) {
            ++lastLine;
        }

        // 选区落在链式三目的中间/末级行时, 向上回溯到表达式首行.
        while (firstLine > 0 && lineEndsWithTernaryColon(firstLine - 1)) {
            --firstLine;
        }

        selectedLineResult.mLines.clear();
        for (int i = firstLine; i <= lastLine; ++i) {
            selectedLineResult.mLines.append(lineResult.mLines.at(i));
        }
    }

    /**
     * 通用列宽换行产生的续行单独被选中时, 必须向上扩展到语句首行,
     * 否则续行按基础缩进渲染, 丢失对齐. 判定依据: 首行以续接 token
     * ('.' / ',' / 运算符 / ';' / '?' / ':') 开头, 或上一行括号未闭合、
     * 以续接 token 结尾.
     */
    {
        const auto isContinuationOperator = [&](const QString& text) {
            static const QStringList ops = {
                QStringLiteral("+"), QStringLiteral("-"), QStringLiteral("*"),
                QStringLiteral("/"), QStringLiteral("%"), QStringLiteral("&&"),
                QStringLiteral("||"), QStringLiteral("??"), QStringLiteral("=="),
                QStringLiteral("!="), QStringLiteral("==="), QStringLiteral("!=="),
                QStringLiteral("<"), QStringLiteral(">"), QStringLiteral("<="),
                QStringLiteral(">="), QStringLiteral("?")
            };

            return ops.contains(text);
        };

        const auto lineStartsWithContinuation = [&](int index) {
            const QmlUnwrappedLine& ln = lineResult.mLines.at(index);

            if (ln.mFirstToken < 0 || ln.mFirstToken >= lexResult.mTokens.size()) {
                return false;
            }

            const QmlToken& first = lexResult.mTokens.at(ln.mFirstToken);

            return first.mKind == QML_TOKEN_DOT
                || first.mKind == QML_TOKEN_COMMA
                || first.mKind == QML_TOKEN_SEMICOLON
                || first.mKind == QML_TOKEN_COLON
                || (first.mKind == QML_TOKEN_OPERATOR
                    && isContinuationOperator(first.text(source)));
        };

        const auto lineLeavesContinuation = [&](int index) {
            const QmlUnwrappedLine& ln = lineResult.mLines.at(index);
            int parenDepth = 0;

            for (int i = ln.mFirstToken; i <= ln.mLastToken && i < lexResult.mTokens.size(); ++i) {
                const QmlToken& t = lexResult.mTokens.at(i);

                if (t.mKind == QML_TOKEN_LEFT_PAREN || t.mKind == QML_TOKEN_LEFT_BRACKET) {
                    ++parenDepth;
                } else if (t.mKind == QML_TOKEN_RIGHT_PAREN || t.mKind == QML_TOKEN_RIGHT_BRACKET) {
                    --parenDepth;
                }
            }

            if (parenDepth > 0) {
                return true;
            }

            if (ln.mLastToken < 0 || ln.mLastToken >= lexResult.mTokens.size()) {
                return false;
            }

            const QmlToken& last = lexResult.mTokens.at(ln.mLastToken);

            return last.mKind == QML_TOKEN_COMMA
                || (last.mKind == QML_TOKEN_OPERATOR
                    && isContinuationOperator(last.text(source)));
        };

        // 完整对象字面量元素行(如数组中的 `{ ... },`): 不按续行扩展.
        const auto isObjectElementLine = [&](int index) {
            if (index < 0 || index >= lineResult.mLines.size())
                return false;

            const QmlUnwrappedLine& ln = lineResult.mLines.at(index);

            if (ln.mFirstToken < 0 || ln.mFirstToken >= lexResult.mTokens.size()
                || lexResult.mTokens.at(ln.mFirstToken).mKind != QML_TOKEN_LEFT_BRACE) {
                return false;
            }

            int depth = 0;

            for (int i = ln.mFirstToken; i <= ln.mLastToken && i < lexResult.mTokens.size(); ++i) {
                const QML_TOKEN_KIND kind = lexResult.mTokens.at(i).mKind;

                if (kind == QML_TOKEN_LEFT_BRACE || kind == QML_TOKEN_LEFT_PAREN
                    || kind == QML_TOKEN_LEFT_BRACKET) {
                    ++depth;
                } else if (kind == QML_TOKEN_RIGHT_BRACE || kind == QML_TOKEN_RIGHT_PAREN
                           || kind == QML_TOKEN_RIGHT_BRACKET) {
                    --depth;

                    if (depth == 0 && kind == QML_TOKEN_RIGHT_BRACE)
                        return true;
                }
            }

            return false;
        };

        while (firstLine > 0
               && !isObjectElementLine(firstLine)
               && (lineStartsWithContinuation(firstLine)
                   || lineLeavesContinuation(firstLine - 1))) {
            --firstLine;
        }

        // 选区末行以续接 token 结尾(如 "else if (... &&") 时, 向下扩展
        // 覆盖续行(如 "result <= ... ) {"), 避免条件被拆断.
        while (lastLine + 1 < lineResult.mLines.size()
               && !isObjectElementLine(lastLine)
               && lineLeavesContinuation(lastLine)) {
            ++lastLine;
        }

        rebuildSelectedLines();
    }

    /**
     * 分号会把一个物理行拆成多个逻辑行。选区首尾只覆盖到某个逻辑行时，
     * 替换范围按物理行计算会把同一物理行上的兄弟逻辑行纳入却未格式化，
     * 导致内容被吞（如 "width: 1280; height: 800" 只纳入 width 时丢失 height）。
     * 因此把选区首尾扩展到所在物理行的全部逻辑行。
     */
    {
        if (lastLine + 1 < lineResult.mLines.size()) {
            const int physicalEnd = source.indexOf(QLatin1Char('\n'), lineResult.mLines.at(lastLine).mEndOffset);

            if (physicalEnd >= 0) {
                while (lastLine + 1 < lineResult.mLines.size() && lineResult.mLines.at(lastLine + 1).mStartOffset <= physicalEnd) {
                    ++lastLine;
                }
            }
        }

        if (firstLine > 0) {
            const int prevPhysicalStart = lineResult.mLines.at(firstLine).mStartOffset;

            int p = prevPhysicalStart - 1;
            while (p >= 0 && source.at(p) != QLatin1Char('\n')) {
                --p;
            }
            const int physicalStart = p + 1;

            while (firstLine > 0 && lineResult.mLines.at(firstLine - 1).mEndOffset > physicalStart) {
                --firstLine;
            }
        }

        selectedLineResult.mLines.clear();
        for (int i = firstLine; i <= lastLine; ++i) {
            selectedLineResult.mLines.append(lineResult.mLines.at(i));
        }
    }

    // 行首注释格式化：把选区向上/下扩展到覆盖整段连续的行首注释行，
    // 这样多行注释（≥3 行）才能被整体识别并转成块注释，不会只处理其中一行。
    if (isCommentLineAt(firstLine) || isCommentLineAt(lastLine)) {
        while (firstLine > 0 && isCommentLineAt(firstLine - 1)) {
            --firstLine;
        }

        while (lastLine + 1 < lineResult.mLines.size() && isCommentLineAt(lastLine + 1)) {
            ++lastLine;
        }

        rebuildSelectedLines();
    }

    if (selectedLineResult.mLines.isEmpty()) {
        qDebug() << "QmlFormat: no lines in selection";

        return edits;
    }

    // --------------------------------------------------
    // 2. 确定实际替换范围
    // --------------------------------------------------

    const QmlUnwrappedLine& firstSelectedLine = lineResult.mLines.at(firstLine);

    const QmlUnwrappedLine& lastSelectedLine = lineResult.mLines.at(lastLine);

    /**
     * 向前找到第一行的物理行首。
     * startOffset 为 0 时不能用 -1 作为 lastIndexOf 的 from，
     * 否则 Qt 会从字符串末尾开始搜索，导致 rangeStart 落到文末。
     */
    int rangeStart = 0;
    if (firstSelectedLine.mStartOffset > 0) {
        rangeStart = source.lastIndexOf(QLatin1Char('\n'), firstSelectedLine.mStartOffset - 1) + 1;
    }

    // 向后找到最后一行的物理行尾
    int rangeEnd = source.indexOf(QLatin1Char('\n'), lastSelectedLine.mEndOffset);

    if (rangeEnd < 0) {
        rangeEnd = source.size();
    } else {
        ++rangeEnd;  // 包含换行符
    }

    /**
     * 选区只覆盖 import 段（不含正文）时，把范围延伸到正文第一行的物理行首，
     * 让原文中 import 段与正文之间的空行进入替换范围，由 engine 统一规范为 2 行。
     * 正文第一行可能是注释，也可能是根 Item，取逻辑行即可覆盖两种情况。
     */
    if (lastLine == lastImportLine && lastImportLine + 1 < lineResult.mLines.size()) {
        const int bodyStart = lineResult.mLines.at(lastImportLine + 1).mStartOffset;

        if (bodyStart > 0 && bodyStart <= source.size()) {
            const int bodyLineStart = source.lastIndexOf(QLatin1Char('\n'), bodyStart - 1) + 1;

            if (bodyLineStart >= rangeEnd && bodyLineStart <= source.size()) {
                rangeEnd = bodyLineStart;
            }
        }
    }

    /**
     * 选区最后一行是 id 行时，把范围延伸到下一逻辑行行首（或文件末尾），
     * 让 id 行下已有空行进入替换范围，由 engine 统一规范为 1 行，
     * 避免反复格式化时空行无限叠加。
     */
    if (isIdLineAt(lastLine) && !startsInlineBlockOnSamePhysicalLine(lastLine + 1)) {
        if (lastLine + 1 < lineResult.mLines.size()) {
            const int nextStart = lineResult.mLines.at(lastLine + 1).mStartOffset;

            if (nextStart > 0 && nextStart <= source.size()) {
                const int nextLineStart = source.lastIndexOf(QLatin1Char('\n'), nextStart - 1) + 1;

                if (nextLineStart >= rangeEnd && nextLineStart <= source.size()) {
                    rangeEnd = nextLineStart;
                }
            }
        } else {
            rangeEnd = source.size();
        }
    }

    if (rangeStart < 0 || rangeEnd < rangeStart || rangeEnd > source.size()) {
        qDebug() << "QmlFormat: invalid selection range";

        return edits;
    }

    const QString originalSegment = source.mid(rangeStart, rangeEnd - rangeStart);

    // --------------------------------------------------
    // 3. 只格式化选中的逻辑行
    // --------------------------------------------------

    QmlFormatEngine engine;

    QmlFormatOptions options;
    options.mIndentWidth = 4;
    options.mUseTabs = false;

    const QmlFormatResult formatResult =
        engine.format(source, lexResult.mTokens, selectedLineResult, options, &lineResult);

    if (!formatResult.mSuccess) {
        qDebug() << "QmlFormatEngine error:" << formatResult.mError;

        return edits;
    }

    QString formattedSegment = formatResult.mFormattedText;

    // Engine 使用完整 source 判断末尾换行。
    // 这里修正为当前选区片段自己的换行状态。
    const bool segmentHasTrailingNewline = originalSegment.endsWith(QLatin1Char('\n'));

    const QString newline = source.contains(QLatin1String("\r\n")) ? QStringLiteral("\r\n") : QStringLiteral("\n");

    const bool formattedHasTrailingNewline = formattedSegment.endsWith(newline);

    if (segmentHasTrailingNewline && !formattedHasTrailingNewline) {
        formattedSegment += newline;
    } else if (!segmentHasTrailingNewline && formattedHasTrailingNewline) {
        formattedSegment.chop(newline.size());
    }

    // --------------------------------------------------
    // Item 间隔空行：检查选区上下相邻的 Item 边界，缺空行则补。
    // 判定：Item 声明=大写标识符开头；Item 结束=独占一行的 '}'；
    // 无空行=两逻辑行之间只有 1 个换行符。
    // --------------------------------------------------
    {
        const auto isItemDeclaration = [&](int lineIndex) {
            const QmlUnwrappedLine& ln = lineResult.mLines.at(lineIndex);

            if (ln.mFirstToken < 0 || ln.mFirstToken >= lexResult.mTokens.size()) {
                return false;
            }

            const QmlToken& token = lexResult.mTokens.at(ln.mFirstToken);

            if (token.mKind != QML_TOKEN_IDENTIFIER) {
                return false;
            }

            const QString name = token.text(source);

            if (name.isEmpty() || !name.at(0).isUpper()) {
                return false;
            }

            // Item 声明行必须带 '{', 排除 UpgradeService.upgradeParamsExit0()
            // 这类大写开头的单例调用; 同时排除属性绑定与处理器.
            bool hasBrace = false;

            for (int i = ln.mFirstToken + 1; i <= ln.mLastToken && i < lexResult.mTokens.size(); ++i) {
                const QML_TOKEN_KIND kind = lexResult.mTokens.at(i).mKind;

                if (kind == QML_TOKEN_COLON || kind == QML_TOKEN_DOT)
                    return false;

                if (kind == QML_TOKEN_LEFT_BRACE)
                    hasBrace = true;
            }

            return hasBrace;
        };

        const auto isClosingBraceLine = [&](int lineIndex) {
            const QmlUnwrappedLine& ln = lineResult.mLines.at(lineIndex);

            if (ln.mFirstToken < 0 || ln.mFirstToken >= lexResult.mTokens.size()) {
                return false;
            }

            return ln.mFirstToken == ln.mLastToken && lexResult.mTokens.at(ln.mFirstToken).mKind == QML_TOKEN_RIGHT_BRACE;
        };

        // 独立注释行（其首个 token 就是注释）。注释紧贴它所描述的对象，
        // 不能被当成普通 Item 边界而在其与下方 Item 之间插入空行。
        const auto isStandaloneCommentLine = [&](int lineIndex) {
            const QmlUnwrappedLine& ln = lineResult.mLines.at(lineIndex);

            return ln.mFirstToken >= 0 && ln.mFirstToken < lexResult.mTokens.size()
                && lexResult.mTokens.at(ln.mFirstToken).mKind == QML_TOKEN_COMMENT;
        };

        const auto hasBlankLineBetween = [&](int endOffset, int startOffset) {
            int newlines = 0;

            for (int p = endOffset; p < startOffset && p < source.size(); ++p) {
                if (source.at(p) == QLatin1Char('\n')) {
                    ++newlines;
                }
            }

            return newlines >= 2;
        };

        // 下方紧邻 Item 声明且无空行 → 末尾补一个空行。
        // 排除同构单行 Item 组内部相邻成员：它们属于同一数组，不应互相隔开。
        const bool nextIsSameSingleItem =
            lastLine + 1 < lineResult.mLines.size()
            && parseSingleItemAt(lastLine + 1).mHead == lastLine + 1;

        if (lastLine + 1 < lineResult.mLines.size() && isItemDeclaration(lastLine + 1) && !isStandaloneCommentLine(lastLine)
            && !nextIsSameSingleItem
            && !hasBlankLineBetween(lineResult.mLines.at(lastLine).mEndOffset, lineResult.mLines.at(lastLine + 1).mStartOffset)) {
            formattedSegment += newline;
        }

        // 上方紧邻 Item 的 '}' 且无空行 → 开头补一个空行。
        const auto startsNewBlock = [&](int lineIndex) {
            const QmlUnwrappedLine& ln = lineResult.mLines.at(lineIndex);

            if (ln.mFirstToken < 0 || ln.mFirstToken >= lexResult.mTokens.size()) {
                return false;
            }

            const QmlToken& token = lexResult.mTokens.at(ln.mFirstToken);

            if (token.mKind != QML_TOKEN_IDENTIFIER) {
                return false;
            }

            const QString name = token.text(source);

            return name == QLatin1String("function") || isItemDeclaration(lineIndex) || name == QLatin1String("Component")
                || (name.startsWith(QLatin1String("on")) && name.size() > 2 && name.at(2).isUpper());
        };

        // 上方紧邻同构单行 Item 的结束 '}' 时, 不在其前补空行
        // (同一组单行 Item 属于同一数组, 不应互相隔开).
        bool prevIsSameSingleItem = false;

        if (firstLine > 0 && parseSingleItemAt(firstLine).mHead == firstLine) {
            for (int h = 0; h < firstLine; ++h) {
                const SingleItemShape prev = parseSingleItemAt(h);

                if (prev.mHead >= 0 && prev.mEnd == firstLine - 1) {
                    prevIsSameSingleItem = true;
                    break;
                }
            }
        }

        if (firstLine > 0 && startsNewBlock(firstLine) && !prevIsSameSingleItem
            && isClosingBraceLine(firstLine - 1)
            && !hasBlankLineBetween(lineResult.mLines.at(firstLine - 1).mEndOffset,
                                    lineResult.mLines.at(firstLine).mStartOffset)) {
            formattedSegment.prepend(newline);
        }

        // 选区首行是行首注释、上方紧邻代码行（非块首 '{' 结尾）且无空行时，
        // 开头补一个空行与上方代码隔开。
        if (firstLine > 0 && isStandaloneCommentLine(firstLine)) {
            const QmlUnwrappedLine& prev = lineResult.mLines.at(firstLine - 1);

            bool prevEndsWithBrace = false;

            for (int t = prev.mLastToken; t >= prev.mFirstToken && t >= 0; --t) {
                if (t >= lexResult.mTokens.size()) {
                    continue;
                }

                const QML_TOKEN_KIND kind = lexResult.mTokens.at(t).mKind;

                if (kind == QML_TOKEN_NEWLINE || kind == QML_TOKEN_COMMENT) {
                    continue;
                }

                prevEndsWithBrace = (kind == QML_TOKEN_LEFT_BRACE);
                break;
            }

            if (!prevEndsWithBrace && !hasBlankLineBetween(prev.mEndOffset, lineResult.mLines.at(firstLine).mStartOffset)) {
                formattedSegment.prepend(newline);
            }
        }
    }

    // --------------------------------------------------
    // 4. 计算局部差异
    // --------------------------------------------------

    if (originalSegment == formattedSegment) {
        qDebug() << "QmlFormat: selection unchanged";

        return edits;
    }

    int prefixLength = 0;

    const int minLength = qMin(originalSegment.size(), formattedSegment.size());

    while (prefixLength < minLength && originalSegment.at(prefixLength) == formattedSegment.at(prefixLength)) {
        ++prefixLength;
    }

    int originalEnd = originalSegment.size();
    int formattedEnd = formattedSegment.size();

    while (originalEnd > prefixLength && formattedEnd > prefixLength
           && originalSegment.at(originalEnd - 1) == formattedSegment.at(formattedEnd - 1)) {
        --originalEnd;
        --formattedEnd;
    }

    QmlFormatEdit edit;

    edit.mStart = rangeStart + prefixLength;
    edit.mLength = originalEnd - prefixLength;
    edit.mReplacement = formattedSegment.mid(prefixLength, formattedEnd - prefixLength);

    edits.append(edit);

    qDebug() << "QmlFormat Selection Diff:"
             << "range =" << rangeStart << rangeEnd << "start =" << edit.mStart << "length =" << edit.mLength
             << "replacement length =" << edit.mReplacement.size();

    return edits;
}

}  // namespace QmlFormatSelection
