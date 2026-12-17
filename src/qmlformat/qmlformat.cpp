#include "qmlformat.h"
#include "qmllexer.h"
#include "qmltokenparser.h"
#include "qmlunwrappedlinebuilder.h"
#include "qmlformatengine.h"

#include <QDebug>
#include <QtGlobal>

namespace QmlFormatSelection {

QList<QmlFormatEdit> QmlFormat::formatToEdits(
    const QString &source,
    int selectionStart,
    int selectionEnd)
{
    QList<QmlFormatEdit> edits;

    if (source.isEmpty())
        return edits;

    if (selectionStart < 0
        || selectionEnd > source.size()
        || selectionStart >= selectionEnd) {
        return edits;
    }

    QmlLexer lexer;
    QmlLexResult lexResult = lexer.tokenize(source);

    qDebug() << "QmlFormat:"
             << "tokens =" << lexResult.tokens.size()
             << "errors =" << lexResult.errors.size()
             << "range =" << selectionStart << selectionEnd;

    QmlTokenParser parser;

    QmlParseResult parseResult =
        parser.parse(source, lexResult.tokens);

    qDebug() << "QmlParser:"
             << "errors =" << parseResult.errors.size();

    for (int i = 0; i < lexResult.tokens.size(); ++i) {
        const QmlToken &token = lexResult.tokens.at(i);

        if (token.kind != QmlTokenKind::LeftBrace)
            continue;

        const int pair = parseResult.matchingPairs.at(i);

        QString snippet;

        if (pair >= 0) {
            const int start = token.offset;
            const int end = lexResult.tokens.at(pair).offset;

            snippet = source.mid(start, end - start + 1);
            snippet = snippet.left(80);
        }

        qDebug().noquote()
            << "Brace:"
            << "offset =" << token.offset
            << "kind =" << int(parseResult.braceKinds.at(i))
            << "pair =" << pair
            << "text =" << snippet;
    }

    QmlUnwrappedLineBuilder builder;

    QmlUnwrappedLineResult lineResult = builder.build(
        source,
        lexResult.tokens,
        parseResult);

    qDebug() << "QmlUnwrappedLine:"
             << "lines =" << lineResult.lines.size();

    for (const QmlUnwrappedLine &line : lineResult.lines) {
        qDebug() << "Line:"
                 << "tokens =" << line.firstToken
                 << "to" << line.lastToken
                 << "offset =" << line.startOffset
                 << "to" << line.endOffset
                 << "indent =" << line.indentLevel
                 << "comment =" << line.containsComment;
    }

    for (const QmlUnwrappedLine &line : lineResult.lines) {
        qDebug().noquote()
        << QString("Line: indent=%1, tokens=%2..%3, text=[%4]")
                .arg(line.indentLevel)
                .arg(line.firstToken)
                .arg(line.lastToken)
                .arg(source.mid(
                    line.startOffset,
                    line.endOffset - line.startOffset));
    }










    // --------------------------------------------------
    // 1. 筛选选区涉及的逻辑行
    // --------------------------------------------------

    QmlUnwrappedLineResult selectedLineResult;

    int firstLine = -1;
    int lastLine = -1;

    for (int i = 0; i < lineResult.lines.size(); ++i) {
        const QmlUnwrappedLine &line = lineResult.lines.at(i);

        if (line.startOffset < selectionEnd
            && line.endOffset > selectionStart) {
            if (firstLine < 0)
                firstLine = i;

            lastLine = i;
            selectedLineResult.lines.append(line);
        }
    }

    // 判断指定逻辑行是否为 id: 属性行。
    const auto isIdLineAt = [&](int lineIndex) {
        if (lineIndex < 0 || lineIndex >= lineResult.lines.size())
            return false;

        const QmlUnwrappedLine &line = lineResult.lines.at(lineIndex);

        if (line.firstToken < 0
            || line.firstToken >= lexResult.tokens.size()) {
            return false;
        }

        const QmlToken &first = lexResult.tokens.at(line.firstToken);

        return first.kind == QmlTokenKind::Identifier
            && first.text(source) == QLatin1String("id");
    };

    // 独占一行的 '}'，用于判断 id 行下方是否还有实质代码。
    const auto isStandaloneCloseBraceAt = [&](int lineIndex) {
        if (lineIndex < 0 || lineIndex >= lineResult.lines.size())
            return false;

        const QmlUnwrappedLine &line = lineResult.lines.at(lineIndex);

        return line.firstToken >= 0
            && line.firstToken == line.lastToken
            && lexResult.tokens.at(line.firstToken).kind
                   == QmlTokenKind::RightBrace;
    };

    // 独立行首注释行（首个 token 就是 // 或 /* 注释）。
    const auto isCommentLineAt = [&](int lineIndex) {
        if (lineIndex < 0 || lineIndex >= lineResult.lines.size())
            return false;

        const QmlUnwrappedLine &line = lineResult.lines.at(lineIndex);

        return line.firstToken >= 0
            && line.firstToken < lexResult.tokens.size()
            && lexResult.tokens.at(line.firstToken).kind
                   == QmlTokenKind::Comment;
    };

    const auto rebuildSelectedLines = [&]() {
        selectedLineResult.lines.clear();

        for (int i = firstLine; i <= lastLine; ++i)
            selectedLineResult.lines.append(lineResult.lines.at(i));
    };

    // id 行与下方代码行之间固定 1 个空行：
    // 引擎只在 id 与后续逻辑行同时进入选区时才补空行，因此这里把相邻代码行
    // 纳入选区。若下方是独占 '}'（块结束）则不加空行，保持原状。
    if (isIdLineAt(lastLine)
        && lastLine + 1 < lineResult.lines.size()
        && !isStandaloneCloseBraceAt(lastLine + 1)) {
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
        const QmlUnwrappedLine &line = lineResult.lines.at(lineIndex);

        if (line.firstToken < 0
            || line.firstToken >= lexResult.tokens.size()) {
            return false;
        }

        const QmlToken &first = lexResult.tokens.at(line.firstToken);

        return first.kind == QmlTokenKind::Identifier
            && first.text(source) == QLatin1String("import");
    };

    int lastImportLine = -1;
    while (lastImportLine + 1 < lineResult.lines.size()
           && isImportLine(lastImportLine + 1)) {
        ++lastImportLine;
    }

    if (firstLine >= 0 && firstLine <= lastImportLine) {
        firstLine = 0;
        lastLine = qMax(lastLine, lastImportLine);

        selectedLineResult.lines.clear();
        for (int i = firstLine; i <= lastLine; ++i)
            selectedLineResult.lines.append(lineResult.lines.at(i));
    }

    // 选区触及信号处理器块时，扩展到覆盖整个块（声明行 + body + '}'），
    // 这样选任意部分都能压成单行，而不用精确选中三行。
    const auto isHandlerDeclLine = [&](int lineIndex) {
        const QmlUnwrappedLine &ln = lineResult.lines.at(lineIndex);

        if (ln.firstToken < 0
            || ln.firstToken >= lexResult.tokens.size()) {
            return false;
        }

        const QmlToken &token = lexResult.tokens.at(ln.firstToken);

        if (token.kind != QmlTokenKind::Identifier)
            return false;

        const QString name = token.text(source);
        return name == QLatin1String("Component")
            || (name.startsWith(QLatin1String("on"))
                && name.size() > 2
                && name.at(2).isUpper());
    };

    // 从选区首行向上找 handler 声明行。
    // 严禁跨越其他块：遇到独占 '}' 或另一个块声明立即停止，
    // 否则光标在兄弟 Item 上会误把前面的 handler 卷进选区。
    const auto isCloseBraceLineAt = [&](int k) {
        const QmlUnwrappedLine &ln = lineResult.lines.at(k);

        return ln.firstToken >= 0
            && ln.firstToken == ln.lastToken
            && lexResult.tokens.at(ln.firstToken).kind
                   == QmlTokenKind::RightBrace;
    };

    int handlerStart = -1;

    for (int k = firstLine; k >= 0 && k >= firstLine - 2; --k) {
        if (isHandlerDeclLine(k)) {
            handlerStart = k;
            break;
        }

        if (k != firstLine && isCloseBraceLineAt(k))
            break;
    }

    if (handlerStart >= 0) {
        // 从 handlerStart 找匹配的结束 '}'（同级缩进的独占 '}'）。
        const int baseIndent = lineResult.lines.at(handlerStart).indentLevel;
        int handlerEnd = -1;

        for (int k = handlerStart + 1; k < lineResult.lines.size(); ++k) {
            const QmlUnwrappedLine &ln = lineResult.lines.at(k);

            if (ln.indentLevel == baseIndent
                && ln.firstToken >= 0
                && ln.firstToken == ln.lastToken
                && lexResult.tokens.at(ln.firstToken).kind
                       == QmlTokenKind::RightBrace) {
                handlerEnd = k;
                break;
            }
        }

        if (handlerEnd >= firstLine && firstLine >= handlerStart) {
            firstLine = qMin(firstLine, handlerStart);
            lastLine = qMax(lastLine, handlerEnd);

            selectedLineResult.lines.clear();
            for (int i = firstLine; i <= lastLine; ++i)
                selectedLineResult.lines.append(lineResult.lines.at(i));
        }
    }

    // 选区触及三目表达式时，扩展到覆盖整个表达式（含跨行的 ? / : 续行），
    // 否则只选首行时 '?' / ':' 续行不会进入替换范围，格式化结果会断裂。
    {
        const auto linePendingQuestions = [&](int lineIndex) {
            const QmlUnwrappedLine &ln = lineResult.lines.at(lineIndex);
            int pending = 0;

            for (int i = ln.firstToken;
                 i <= ln.lastToken && i < lexResult.tokens.size(); ++i) {
                const QmlToken &t = lexResult.tokens.at(i);

                if (t.kind == QmlTokenKind::Newline
                    || t.kind == QmlTokenKind::Comment) {
                    continue;
                }

                const QString text = t.text(source);

                if (t.kind == QmlTokenKind::Operator
                    && text == QLatin1String("?")) {
                    ++pending;
                } else if (t.kind == QmlTokenKind::Colon && pending > 0) {
                    --pending;
                }
            }

            return pending;
        };

        const auto startsWithTernaryContinuation = [&](int lineIndex) {
            const QmlUnwrappedLine &ln = lineResult.lines.at(lineIndex);

            if (ln.firstToken < 0
                || ln.firstToken >= lexResult.tokens.size()) {
                return false;
            }

            const QmlToken &t = lexResult.tokens.at(ln.firstToken);

            if (t.kind == QmlTokenKind::Colon)
                return true;

            return t.kind == QmlTokenKind::Operator
                && t.text(source) == QLatin1String("?");
        };

        const auto isPropertyBindingLine = [&](int lineIndex) {
            const QmlUnwrappedLine &ln = lineResult.lines.at(lineIndex);

            if (ln.firstToken < 0
                || ln.firstToken >= lexResult.tokens.size()
                || lexResult.tokens.at(ln.firstToken).kind
                       != QmlTokenKind::Identifier) {
                return false;
            }

            for (int i = ln.firstToken + 1;
                 i <= ln.lastToken && i < lexResult.tokens.size(); ++i) {
                const QmlTokenKind kind = lexResult.tokens.at(i).kind;

                if (kind == QmlTokenKind::Identifier
                    || kind == QmlTokenKind::Dot) {
                    continue;
                }

                return kind == QmlTokenKind::Colon;
            }

            return false;
        };

        // 赋值语句或以 return 开头的行，后面跟 '?' 续行属于同一三目表达式。
        const auto isAssignmentOrReturnLine = [&](int lineIndex) {
            const QmlUnwrappedLine &ln = lineResult.lines.at(lineIndex);

            if (ln.firstToken < 0
                || ln.firstToken >= lexResult.tokens.size()) {
                return false;
            }

            if (lexResult.tokens.at(ln.firstToken).kind
                    == QmlTokenKind::Identifier
                && lexResult.tokens.at(ln.firstToken).text(source)
                       == QLatin1String("return")) {
                return true;
            }

            int depth = 0;

            for (int i = ln.firstToken;
                 i <= ln.lastToken && i < lexResult.tokens.size(); ++i) {
                const QmlToken &t = lexResult.tokens.at(i);

                if (t.kind == QmlTokenKind::LeftParen
                    || t.kind == QmlTokenKind::LeftBracket) {
                    ++depth;
                } else if (t.kind == QmlTokenKind::RightParen
                           || t.kind == QmlTokenKind::RightBracket) {
                    --depth;
                } else if (depth == 0
                           && t.kind == QmlTokenKind::Operator
                           && t.text(source) == QLatin1String("=")) {
                    return true;
                }
            }

            return false;
        };

        // 向后扩展：当前行有未闭合的 '?'，或下一行以 '?' 开头且当前行是属性绑定。
        while (lastLine + 1 < lineResult.lines.size()) {
            const bool pending = linePendingQuestions(lastLine) > 0;
            const bool nextContinues =
                startsWithTernaryContinuation(lastLine + 1);
            const bool nextIsQuestion =
                nextContinues
                && lexResult.tokens.at(
                       lineResult.lines.at(lastLine + 1).firstToken).kind
                       == QmlTokenKind::Operator;

            if (pending
                || (nextIsQuestion
                    && (isPropertyBindingLine(lastLine)
                        || isAssignmentOrReturnLine(lastLine)))) {
                ++lastLine;
            } else {
                break;
            }
        }

        // 向前扩展：选区从 ':' 或 '?' 续行开始时，回溯到三目首行。
        while (firstLine > 0
               && startsWithTernaryContinuation(firstLine)
               && (linePendingQuestions(firstLine - 1) > 0
                   || isPropertyBindingLine(firstLine - 1)
                   || isAssignmentOrReturnLine(firstLine - 1))) {
            --firstLine;
        }

        selectedLineResult.lines.clear();
        for (int i = firstLine; i <= lastLine; ++i)
            selectedLineResult.lines.append(lineResult.lines.at(i));
    }

    // 分号会把一个物理行拆成多个逻辑行。选区首尾只覆盖到某个逻辑行时，
    // 替换范围按物理行计算会把同一物理行上的兄弟逻辑行纳入却未格式化，
    // 导致内容被吞（如 "width: 1280; height: 800" 只纳入 width 时丢失 height）。
    // 因此把选区首尾扩展到所在物理行的全部逻辑行。
    {
        if (lastLine + 1 < lineResult.lines.size()) {
            const int physicalEnd = source.indexOf(
                QLatin1Char('\n'),
                lineResult.lines.at(lastLine).endOffset);

            if (physicalEnd >= 0) {
                while (lastLine + 1 < lineResult.lines.size()
                       && lineResult.lines.at(lastLine + 1).startOffset
                              <= physicalEnd) {
                    ++lastLine;
                }
            }
        }

        if (firstLine > 0) {
            const int prevPhysicalStart =
                lineResult.lines.at(firstLine).startOffset;

            int p = prevPhysicalStart - 1;
            while (p >= 0 && source.at(p) != QLatin1Char('\n'))
                --p;
            const int physicalStart = p + 1;

            while (firstLine > 0
                   && lineResult.lines.at(firstLine - 1).endOffset
                          > physicalStart) {
                --firstLine;
            }
        }

        selectedLineResult.lines.clear();
        for (int i = firstLine; i <= lastLine; ++i)
            selectedLineResult.lines.append(lineResult.lines.at(i));
    }

    // 行首注释格式化：把选区向上/下扩展到覆盖整段连续的行首注释行，
    // 这样多行注释（≥3 行）才能被整体识别并转成块注释，不会只处理其中一行。
    if (isCommentLineAt(firstLine) || isCommentLineAt(lastLine)) {
        while (firstLine > 0 && isCommentLineAt(firstLine - 1))
            --firstLine;

        while (lastLine + 1 < lineResult.lines.size()
               && isCommentLineAt(lastLine + 1)) {
            ++lastLine;
        }

        rebuildSelectedLines();
    }

    if (selectedLineResult.lines.isEmpty()) {
        qDebug() << "QmlFormat: no lines in selection";
        return edits;
    }

    // --------------------------------------------------
    // 2. 确定实际替换范围
    // --------------------------------------------------

    const QmlUnwrappedLine &firstSelectedLine =
        lineResult.lines.at(firstLine);

    const QmlUnwrappedLine &lastSelectedLine =
        lineResult.lines.at(lastLine);

    // 向前找到第一行的物理行首。
    // startOffset 为 0 时不能用 -1 作为 lastIndexOf 的 from，
    // 否则 Qt 会从字符串末尾开始搜索，导致 rangeStart 落到文末。
    int rangeStart = 0;
    if (firstSelectedLine.startOffset > 0)
        rangeStart = source.lastIndexOf(
                         QLatin1Char('\n'),
                         firstSelectedLine.startOffset - 1) + 1;

    // 向后找到最后一行的物理行尾
    int rangeEnd = source.indexOf(
        QLatin1Char('\n'),
        lastSelectedLine.endOffset);

    if (rangeEnd < 0) {
        rangeEnd = source.size();
    } else
        ++rangeEnd; // 包含换行符

    // 选区只覆盖 import 段（不含正文）时，把范围延伸到正文第一行的物理行首，
    // 让原文中 import 段与正文之间的空行进入替换范围，由 engine 统一规范为 2 行。
    // 正文第一行可能是注释，也可能是根 Item，取逻辑行即可覆盖两种情况。
    if (lastLine == lastImportLine
        && lastImportLine + 1 < lineResult.lines.size()) {

        const int bodyStart =
            lineResult.lines.at(lastImportLine + 1).startOffset;

        if (bodyStart > 0 && bodyStart <= source.size()) {
            const int bodyLineStart =
                source.lastIndexOf(QLatin1Char('\n'), bodyStart - 1) + 1;

            if (bodyLineStart >= rangeEnd && bodyLineStart <= source.size())
                rangeEnd = bodyLineStart;
        }
    }

    // 选区最后一行是 id 行时，把范围延伸到下一逻辑行行首（或文件末尾），
    // 让 id 行下已有空行进入替换范围，由 engine 统一规范为 1 行，
    // 避免反复格式化时空行无限叠加。
    if (isIdLineAt(lastLine)) {
        if (lastLine + 1 < lineResult.lines.size()) {
            const int nextStart =
                lineResult.lines.at(lastLine + 1).startOffset;

            if (nextStart > 0 && nextStart <= source.size()) {
                const int nextLineStart =
                    source.lastIndexOf(QLatin1Char('\n'), nextStart - 1) + 1;

                if (nextLineStart >= rangeEnd
                    && nextLineStart <= source.size()) {
                    rangeEnd = nextLineStart;
                }
            }
        } else {
            rangeEnd = source.size();
        }
    }

    if (rangeStart < 0
        || rangeEnd < rangeStart
        || rangeEnd > source.size()) {
        qDebug() << "QmlFormat: invalid selection range";
        return edits;
    }

    const QString originalSegment =
        source.mid(rangeStart, rangeEnd - rangeStart);

    // --------------------------------------------------
    // 3. 只格式化选中的逻辑行
    // --------------------------------------------------

    QmlFormatEngine engine;

    QmlFormatOptions options;
    options.indentWidth = 4;
    options.useTabs = false;

    const QmlFormatResult formatResult =
        engine.format(source, lexResult.tokens,
                      selectedLineResult, options);

    if (!formatResult.success) {
        qDebug() << "QmlFormatEngine error:"
                 << formatResult.error;
        return edits;
    }

    QString formattedSegment = formatResult.formattedText;

    // Engine 使用完整 source 判断末尾换行。
    // 这里修正为当前选区片段自己的换行状态。
    const bool segmentHasTrailingNewline =
        originalSegment.endsWith(QLatin1Char('\n'));

    const QString newline = source.contains(QLatin1String("\r\n"))
                              ? QStringLiteral("\r\n")
                              : QStringLiteral("\n");

    const bool formattedHasTrailingNewline =
        formattedSegment.endsWith(newline);

    if (segmentHasTrailingNewline && !formattedHasTrailingNewline) {
        formattedSegment += newline;
    } else if (!segmentHasTrailingNewline && formattedHasTrailingNewline) {
        formattedSegment.chop(newline.size());
    }

    // --------------------------------------------------
    // Item 间隔空行：检查选区上下相邻的 Item 边界，缺空行则补。
    // 判定：Item 声明=大写标识符开头；Item 结束=独占一行的 '}'；
    //       无空行=两逻辑行之间只有 1 个换行符。
    // --------------------------------------------------
    {
        const auto isItemDeclaration = [&](int lineIndex) {
            const QmlUnwrappedLine &ln = lineResult.lines.at(lineIndex);

            if (ln.firstToken < 0
                || ln.firstToken >= lexResult.tokens.size()) {
                return false;
            }

            const QmlToken &token = lexResult.tokens.at(ln.firstToken);

            if (token.kind != QmlTokenKind::Identifier)
                return false;

            const QString name = token.text(source);
            return !name.isEmpty() && name.at(0).isUpper();
        };

        const auto isClosingBraceLine = [&](int lineIndex) {
            const QmlUnwrappedLine &ln = lineResult.lines.at(lineIndex);

            if (ln.firstToken < 0
                || ln.firstToken >= lexResult.tokens.size()) {
                return false;
            }

            return ln.firstToken == ln.lastToken
                && lexResult.tokens.at(ln.firstToken).kind
                       == QmlTokenKind::RightBrace;
        };

        // 独立注释行（其首个 token 就是注释）。注释紧贴它所描述的对象，
        // 不能被当成普通 Item 边界而在其与下方 Item 之间插入空行。
        const auto isStandaloneCommentLine = [&](int lineIndex) {
            const QmlUnwrappedLine &ln = lineResult.lines.at(lineIndex);

            return ln.firstToken >= 0
                && ln.firstToken < lexResult.tokens.size()
                && lexResult.tokens.at(ln.firstToken).kind
                       == QmlTokenKind::Comment;
        };

        const auto hasBlankLineBetween = [&](int endOffset, int startOffset) {
            int newlines = 0;

            for (int p = endOffset; p < startOffset && p < source.size(); ++p) {
                if (source.at(p) == QLatin1Char('\n'))
                    ++newlines;
            }

            return newlines >= 2;
        };

        // 下方紧邻 Item 声明且无空行 → 末尾补一个空行。
        if (lastLine + 1 < lineResult.lines.size()
            && isItemDeclaration(lastLine + 1)
            && !isStandaloneCommentLine(lastLine)
            && !hasBlankLineBetween(
                   lineResult.lines.at(lastLine).endOffset,
                   lineResult.lines.at(lastLine + 1).startOffset)) {
            formattedSegment += newline;
        }

        // 上方紧邻 Item 的 '}' 且无空行 → 开头补一个空行。
        const auto startsNewBlock = [&](int lineIndex) {
            const QmlUnwrappedLine &ln = lineResult.lines.at(lineIndex);

            if (ln.firstToken < 0
                || ln.firstToken >= lexResult.tokens.size()) {
                return false;
            }

            const QmlToken &token = lexResult.tokens.at(ln.firstToken);

            if (token.kind != QmlTokenKind::Identifier)
                return false;

            const QString name = token.text(source);
            return name == QLatin1String("function")
                || isItemDeclaration(lineIndex)
                || name == QLatin1String("Component")
                || (name.startsWith(QLatin1String("on"))
                    && name.size() > 2
                    && name.at(2).isUpper());
        };

        if (firstLine > 0
            && startsNewBlock(firstLine)
            && isClosingBraceLine(firstLine - 1)
            && !hasBlankLineBetween(
                   lineResult.lines.at(firstLine - 1).endOffset,
                   lineResult.lines.at(firstLine).startOffset)) {
            formattedSegment.prepend(newline);
        }

        // 选区首行是行首注释、上方紧邻代码行（非块首 '{' 结尾）且无空行时，
        // 开头补一个空行与上方代码隔开。
        if (firstLine > 0
            && isStandaloneCommentLine(firstLine)) {
            const QmlUnwrappedLine &prev =
                lineResult.lines.at(firstLine - 1);

            bool prevEndsWithBrace = false;

            for (int t = prev.lastToken;
                 t >= prev.firstToken && t >= 0; --t) {
                if (t >= lexResult.tokens.size())
                    continue;

                const QmlTokenKind kind = lexResult.tokens.at(t).kind;

                if (kind == QmlTokenKind::Newline
                    || kind == QmlTokenKind::Comment) {
                    continue;
                }

                prevEndsWithBrace = (kind == QmlTokenKind::LeftBrace);
                break;
            }

            if (!prevEndsWithBrace
                && !hasBlankLineBetween(
                       prev.endOffset,
                       lineResult.lines.at(firstLine).startOffset)) {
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

    const int minLength = qMin(
        originalSegment.size(),
        formattedSegment.size());

    while (prefixLength < minLength
           && originalSegment.at(prefixLength)
                  == formattedSegment.at(prefixLength)) {
        ++prefixLength;
    }

    int originalEnd = originalSegment.size();
    int formattedEnd = formattedSegment.size();

    while (originalEnd > prefixLength
           && formattedEnd > prefixLength
           && originalSegment.at(originalEnd - 1)
                  == formattedSegment.at(formattedEnd - 1)) {
        --originalEnd;
        --formattedEnd;
    }

    QmlFormatEdit edit;

    edit.start = rangeStart + prefixLength;
    edit.length = originalEnd - prefixLength;
    edit.replacement = formattedSegment.mid(
        prefixLength,
        formattedEnd - prefixLength);

    edits.append(edit);

    qDebug() << "QmlFormat Selection Diff:"
             << "range =" << rangeStart << rangeEnd
             << "start =" << edit.start
             << "length =" << edit.length
             << "replacement length =" << edit.replacement.size();

    return edits;
}

} // namespace QmlFormatSelection
