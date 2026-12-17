
#include "qmlformatengine.h"

#include <QtGlobal>
#include <QStringList>

namespace {

constexpr int ImportBlockLibrary = 0;
constexpr int ImportBlockCpp = 1;
constexpr int ImportBlockProjectQml = 2;

// 统计一行内尚未闭合的三目 '?' 数量。
int pendingTernaryCount(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QmlUnwrappedLine &line)
{
    int pending = 0;

    for (int i = line.firstToken;
         i <= line.lastToken && i < tokens.size(); ++i) {

        const QmlToken &token = tokens.at(i);

        if (token.kind == QmlTokenKind::Newline
            || token.kind == QmlTokenKind::Comment) {
            continue;
        }

        const QString text = token.text(source);

        if (token.kind == QmlTokenKind::Operator
            && text == QLatin1String("?")) {
            ++pending;
        } else if (token.kind == QmlTokenKind::Colon && pending > 0) {
            --pending;
        }
    }

    return pending;
}

bool isArithmeticOperator(const QString &text)
{
    return text == QLatin1String("+")
        || text == QLatin1String("-")
        || text == QLatin1String("*")
        || text == QLatin1String("/")
        || text == QLatin1String("%")
        || text == QLatin1String("**");
}

// 判断一行是否是赋值语句（顶层含 '='）或以 return 开头，
// 这类行后跟 '?' 续行时属于同一三目表达式。
bool lineEndsWithAssignment(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QmlUnwrappedLine &line)
{
    int depth = 0;
    bool firstSignificant = true;

    for (int i = line.firstToken;
         i <= line.lastToken && i < tokens.size(); ++i) {

        const QmlToken &token = tokens.at(i);

        if (token.kind == QmlTokenKind::Newline
            || token.kind == QmlTokenKind::Comment) {
            continue;
        }

        if (token.kind == QmlTokenKind::LeftParen
            || token.kind == QmlTokenKind::LeftBracket
            || token.kind == QmlTokenKind::LeftBrace) {
            ++depth;
        } else if (token.kind == QmlTokenKind::RightParen
                   || token.kind == QmlTokenKind::RightBracket
                   || token.kind == QmlTokenKind::RightBrace) {
            --depth;
        }

        const QString text = token.text(source);

        if (firstSignificant
            && token.kind == QmlTokenKind::Identifier
            && text == QLatin1String("return")) {
            return true;
        }

        firstSignificant = false;

        if (depth == 0
            && token.kind == QmlTokenKind::Operator
            && text == QLatin1String("=")) {
            return true;
        }
    }

    return false;
}

bool isValueLikeKind(QmlTokenKind kind)
{
    return kind == QmlTokenKind::Identifier
        || kind == QmlTokenKind::Number
        || kind == QmlTokenKind::String
        || kind == QmlTokenKind::TemplateString
        || kind == QmlTokenKind::RegexLiteral
        || kind == QmlTokenKind::RightParen
        || kind == QmlTokenKind::RightBracket
        || kind == QmlTokenKind::RightBrace;
}

struct RenderEntry
{
    QmlTokenKind kind = QmlTokenKind::Unknown;
    QString text;
};

QVector<RenderEntry> buildEntries(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QVector<int> &sig,
    int fromPos,
    int toPos)
{
    QVector<RenderEntry> entries;

    for (int p = fromPos; p <= toPos && p >= 0 && p < sig.size(); ++p) {
        const QmlToken &token = tokens.at(sig.at(p));

        RenderEntry entry;
        entry.kind = token.kind;
        entry.text = token.text(source);
        entries.append(entry);
    }

    return entries;
}

QString renderEntries(const QVector<RenderEntry> &entries)
{
    QString result;
    QString previousText;
    QString beforePreviousText;
    QmlTokenKind beforePreviousKind = QmlTokenKind::Unknown;
    QmlTokenKind previousKind = QmlTokenKind::Unknown;
    bool first = true;
    int pendingQuestions = 0;

    for (const RenderEntry &entry : entries) {
        const QString &text = entry.text;

        if (first) {
            result = text;
            first = false;
        } else {
            bool needSpace = true;

            if (text == QLatin1String(".")
                || previousText == QLatin1String(".")) {
                needSpace = false;
            } else if (entry.kind == QmlTokenKind::Colon
                       && pendingQuestions > 0) {
                // 嵌套三目的冒号：两侧各 1 空格。
                needSpace = true;
            } else if (entry.kind == QmlTokenKind::Colon) {
                // 属性/对象键冒号贴前。
                needSpace = false;
            } else if (text == QLatin1String(")")
                       || text == QLatin1String("]")
                       || text == QLatin1String(",")
                       || text == QLatin1String(";")) {
                needSpace = false;
            } else if (previousText == QLatin1String("(")
                       || previousText == QLatin1String("[")) {
                needSpace = false;
            } else if (previousText == QLatin1String("!")
                       || previousText == QLatin1String("~")) {
                needSpace = false;
            } else if ((previousText == QLatin1String("-")
                        || previousText == QLatin1String("+"))
                       && !isValueLikeKind(beforePreviousKind)
                       && beforePreviousText != QLatin1String("++")
                       && beforePreviousText != QLatin1String("--")) {
                needSpace = false;
            } else if ((previousText == QLatin1String("++")
                        || previousText == QLatin1String("--"))
                       && !isValueLikeKind(beforePreviousKind)) {
                // 前缀 ++/-- 与操作数之间不留空格。
                needSpace = false;
            } else if (text == QLatin1String("(")
                       || text == QLatin1String("[")) {
                // 函数调用/下标访问贴前；其余（数组字面量等）留空格。
                needSpace = !(previousKind == QmlTokenKind::Identifier
                              || previousText == QLatin1String(")")
                              || previousText == QLatin1String("]")
                              || previousText == QLatin1String("!")
                              || previousText == QLatin1String("~"));
            } else if ((text == QLatin1String("++")
                        || text == QLatin1String("--"))
                       && isValueLikeKind(previousKind)) {
                needSpace = false;
            }

            if (needSpace)
                result += QLatin1Char(' ');

            result += text;
        }

        if (entry.kind == QmlTokenKind::Operator
            && text == QLatin1String("?")) {
            ++pendingQuestions;
        } else if (entry.kind == QmlTokenKind::Colon
                   && pendingQuestions > 0) {
            --pendingQuestions;
        }

        beforePreviousKind = previousKind;
        beforePreviousText = previousText;
        previousText = text;
        previousKind = entry.kind;
    }

    return result;
}

bool isSplitOperator(const QString &text)
{
    return text == QLatin1String("===")
        || text == QLatin1String("!==")
        || text == QLatin1String("==")
        || text == QLatin1String("!=")
        || text == QLatin1String("<")
        || text == QLatin1String(">")
        || text == QLatin1String("<=")
        || text == QLatin1String(">=")
        || text == QLatin1String("&&")
        || text == QLatin1String("||")
        || text == QLatin1String("??");
}

bool segmentIsParenthesized(const QVector<RenderEntry> &entries)
{
    if (entries.isEmpty()
        || entries.first().kind != QmlTokenKind::LeftParen
        || entries.last().kind != QmlTokenKind::RightParen) {
        return false;
    }

    int depth = 0;

    for (int i = 0; i < entries.size(); ++i) {
        const QmlTokenKind kind = entries.at(i).kind;

        if (kind == QmlTokenKind::LeftParen)
            ++depth;
        else if (kind == QmlTokenKind::RightParen)
            --depth;

        if (depth == 0 && i < entries.size() - 1)
            return false;
    }

    return depth == 0;
}

bool segmentHasArithmetic(const QVector<RenderEntry> &entries)
{
    int depth = 0;
    QmlTokenKind previousKind = QmlTokenKind::Unknown;

    for (const RenderEntry &entry : entries) {
        if (entry.kind == QmlTokenKind::Operator
            && (entry.text == QLatin1String("++")
                || entry.text == QLatin1String("--"))
            && isValueLikeKind(previousKind)) {
            continue;
        }

        if (entry.kind == QmlTokenKind::LeftParen
            || entry.kind == QmlTokenKind::LeftBracket
            || entry.kind == QmlTokenKind::LeftBrace) {
            ++depth;
        } else if (entry.kind == QmlTokenKind::RightParen
                   || entry.kind == QmlTokenKind::RightBracket
                   || entry.kind == QmlTokenKind::RightBrace) {
            --depth;
        }

        if (depth == 0
            && entry.kind == QmlTokenKind::Operator
            && isArithmeticOperator(entry.text)
            && isValueLikeKind(previousKind)) {
            return true;
        }

        previousKind = entry.kind;
    }

    return false;
}

// 在操作数内按顶层比较/逻辑运算符切段，
// 给含顶层算术运算的段包上圆括号；已整体带括号的段不重复包裹。
QVector<RenderEntry> wrapArithmeticEntries(
    const QVector<RenderEntry> &entries)
{
    QVector<RenderEntry> result;
    QVector<RenderEntry> segment;
    int depth = 0;

    const auto flushSegment = [&]() {
        if (segment.isEmpty())
            return;

        const bool wrap = segmentHasArithmetic(segment)
            && !segmentIsParenthesized(segment);

        if (wrap) {
            RenderEntry open;
            open.kind = QmlTokenKind::LeftParen;
            open.text = QStringLiteral("(");
            result.append(open);
        }

        for (const RenderEntry &entry : segment)
            result.append(entry);

        if (wrap) {
            RenderEntry close;
            close.kind = QmlTokenKind::RightParen;
            close.text = QStringLiteral(")");
            result.append(close);
        }

        segment.clear();
    };

    for (const RenderEntry &entry : entries) {
        if (entry.kind == QmlTokenKind::LeftParen
            || entry.kind == QmlTokenKind::LeftBracket
            || entry.kind == QmlTokenKind::LeftBrace) {
            ++depth;
        } else if (entry.kind == QmlTokenKind::RightParen
                   || entry.kind == QmlTokenKind::RightBracket
                   || entry.kind == QmlTokenKind::RightBrace) {
            --depth;
        }

        if (depth == 0
            && entry.kind == QmlTokenKind::Operator
            && (isSplitOperator(entry.text)
                || entry.text == QLatin1String("?"))) {
            flushSegment();
            result.append(entry);
        } else if (depth == 0 && entry.kind == QmlTokenKind::Colon) {
            // 嵌套三目的冒号也作为分段边界，保证各分支内的计算式都能被包裹。
            flushSegment();
            result.append(entry);
        } else {
            segment.append(entry);
        }
    }

    flushSegment();

    return result;
}

} // namespace

QString QmlFormatEngine::detectNewline(const QString &source) const
{
    if (source.contains(QLatin1String("\r\n")))
        return QStringLiteral("\r\n");

    return QStringLiteral("\n");
}

QString QmlFormatEngine::makeIndent(
    int indentLevel,
    const QmlFormatOptions &options) const
{
    indentLevel = qMax(0, indentLevel);
    const int width = qMax(0, options.indentWidth);

    if (options.useTabs)
        return QString(indentLevel, QLatin1Char('\t'));

    return QString(indentLevel * width, QLatin1Char(' '));
}

QString QmlFormatEngine::extractLineText(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QmlUnwrappedLine &line) const
{
    if (line.firstToken < 0
        || line.lastToken < line.firstToken
        || line.lastToken >= tokens.size()) {
        return QString();
    }

    const QmlToken &first = tokens.at(line.firstToken);
    const QmlToken &last = tokens.at(line.lastToken);

    const int start = first.offset;
    const int end = last.offset + last.length;

    if (start < 0 || end < start || end > source.size())
        return QString();

    QString text = source.mid(start, end - start);

    // 只删除逻辑行两端的水平空白。
    // 不使用 trimmed()，避免修改多行注释中的换行和内容。
    while (!text.isEmpty()
           && (text.front() == QLatin1Char(' ')
               || text.front() == QLatin1Char('\t'))) {
        text.remove(0, 1);
    }

    while (!text.isEmpty()
           && (text.back() == QLatin1Char(' ')
               || text.back() == QLatin1Char('\t'))) {
        text.chop(1);
    }

    return text;
}

QmlFormatResult QmlFormatEngine::format(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QmlUnwrappedLineResult &lineResult,
    const QmlFormatOptions &options) const
{
    QmlFormatResult result;

    if (source.isEmpty()) {
        result.formattedText = source;
        result.success = true;
        return result;
    }

    const QString newline = detectNewline(source);

    // --------------------------------------------------
    // 1. 收集文件开头连续的 import 行
    // --------------------------------------------------
    struct ImportEntry
    {
        int block = 0;
        QString text;
    };

    QVector<ImportEntry> importEntries;
    int firstNonImport = 0;

    for (; firstNonImport < lineResult.lines.size(); ++firstNonImport) {
        const QmlUnwrappedLine &line = lineResult.lines.at(firstNonImport);

        if (!isImportLine(source, tokens, line))
            break;

        ImportEntry entry;
        entry.block = importBlockIndex(source, tokens, line);
        entry.text = rebuildImportLine(source, tokens, line);
        importEntries.append(entry);
    }

    // --------------------------------------------------
    // 2. import 分块：库模块 / C++ 自定义模块 / 项目 QML，块间空一行
    // --------------------------------------------------
    QString importBlock;

    for (int block = ImportBlockLibrary;
         block <= ImportBlockProjectQml; ++block) {

        QStringList blockLines;

        for (const ImportEntry &entry : importEntries) {
            if (entry.block == block)
                blockLines.append(entry.text);
        }

        if (blockLines.isEmpty())
            continue;

        if (!importBlock.isEmpty())
            importBlock += newline + newline;   // 块间 1 个空行

        importBlock += blockLines.join(newline);
    }

    // 末尾两个空行属于 import 段自身，即使选区没有正文行也生成。
    if (!importBlock.isEmpty())
        importBlock += newline + newline + newline;

    // --------------------------------------------------
    // 3. 格式化其余逻辑行（缩进 + 断行，原逻辑）
    // --------------------------------------------------
    QStringList formattedLines;

    // 按 QML 规范重排正文内的属性声明顺序（稳定排序，块作为整体）。
    QVector<QmlUnwrappedLine> bodyLines;

    for (int i = firstNonImport; i < lineResult.lines.size(); ++i)
        bodyLines.append(lineResult.lines.at(i));

    // 三目表达式被手工拆成多行（':' 或 '?' 开头）时先合并回逻辑行，
    // 再由 formatTernaryLine 统一重排。
    bodyLines = mergeTernaryContinuationLines(source, tokens, bodyLines);

    const QVector<QmlUnwrappedLine> orderedLines =
        reorderLines(source, tokens, bodyLines);

    for (int i = 0; i < orderedLines.size(); ++i) {
        const QmlUnwrappedLine &line = orderedLines.at(i);
        QString lineText =
            extractLineText(source, tokens, line);

        if (lineText.isEmpty())
            continue;

        // 属性绑定行的第一个冒号 token 下标；非属性绑定行为 -1。
        const int colonIndex =
            propertyColonIndex(source, tokens, line);

        // 判断当前逻辑行是否以 else、catch、finally 开始。
        bool isContinuation = false;

        if (line.firstToken >= 0
            && line.firstToken < tokens.size()) {
            const QmlToken &firstToken = tokens.at(line.firstToken);

            if (firstToken.kind == QmlTokenKind::Identifier) {
                const QString firstText = firstToken.text(source);

                isContinuation =
                    firstText == QLatin1String("else")
                    || firstText == QLatin1String("catch")
                    || firstText == QLatin1String("finally");
            }
        }

        // 如果上一行以 } 结束，则合并到上一行。
        if (isContinuation
            && !formattedLines.isEmpty()
            && formattedLines.last().endsWith(QLatin1Char('}'))) {
            // else/catch/finally 无花括号：展开为带 {} 的块。
            bool hasBrace = false;
            for (int t = line.firstToken;
                 t <= line.lastToken && t < tokens.size(); ++t) {

                if (tokens.at(t).kind == QmlTokenKind::LeftBrace) {
                    hasBrace = true;
                    break;
                }
            }

            if (!hasBrace) {
                const QString body = lineText.trimmed();
                const int space = body.indexOf(QLatin1Char(' '));
                const QString head = space > 0 ? body.left(space) : body;
                const QString rest =
                    space > 0 ? body.mid(space).trimmed() : QString();

                formattedLines.last() +=
                    QLatin1String(" ") + head + QLatin1String(" {");

                if (!rest.isEmpty()) {
                    const QString inner =
                        makeIndent(line.indentLevel + 1, options);
                    formattedLines.append(inner + rest);
                }

                formattedLines.append(
                    makeIndent(line.indentLevel, options)
                    + QLatin1String("}"));
            } else {
                // 带 '{' 的续行：先按标点/运算符规则规范化再拼接。
                const QString normalized =
                    colonIndex >= 0
                        ? rebuildPropertyLine(source, tokens, line)
                        : normalizeBraceLine(source, tokens, line);
                formattedLines.last() +=
                    QLatin1Char(' ') + normalized;
            }

            continue;
        }

        // 属性绑定行：token 间固定 1 空格、冒号贴属性名、冒号后 1 空格、行末去分号。
        if (colonIndex >= 0) {
            lineText = rebuildPropertyLine(source, tokens, line);
        } else {
            bool hasBrace = false;
            for (int t = line.firstToken;
                 t <= line.lastToken && t < tokens.size(); ++t) {
                if (tokens.at(t).kind == QmlTokenKind::LeftBrace) {
                    hasBrace = true;
                    break;
                }
            }

            if (hasBrace) {
                // 带 '{' 的行：规范化 '{' 左边 1 格空格、括号贴附。
                lineText = normalizeBraceLine(source, tokens, line);
            } else {
                // 普通语句行：运算符两侧固定 1 空格。
                lineText = normalizeOperators(source, tokens, line);
            }
        }

        const QString indent =
            makeIndent(line.indentLevel, options);

        // 信号处理器（onXxx / Component.onXxx）与普通属性之间空一行。
        if (isHandlerLine(source, tokens, line)
            && !formattedLines.isEmpty()) {
            const QString &prev = formattedLines.last();

            if (!prev.trimmed().isEmpty()
                && prev.trimmed() != QLatin1String("{")
                && prev.trimmed() != QLatin1String("}")) {
                formattedLines.append(QString());
            }
        }

        // 块之间空一行：Item 声明或函数声明前，若上一输出行是块结束的 '}'，
        // 则插入一个空行。放在遍历循环内，全选与局部选区都生效。
        const bool startsNewBlock =
            isItemDeclaration(source, tokens, line)
            || isFunctionDeclaration(source, tokens, line);

        // 上一逻辑行是信号处理器（可能是已折叠成单行的 handler）时，
        // 与下方新块之间也要空一行，保证二次格式化结果稳定。
        const bool previousLineWasHandler =
            i > 0
            && isHandlerLine(source, tokens, orderedLines.at(i - 1));

        if (startsNewBlock
            && !formattedLines.isEmpty()
            && (formattedLines.last().trimmed() == QLatin1String("}")
                || previousLineWasHandler)) {
            formattedLines.append(QString());
        }

        // if/for/while 单行无花括号：展开为带 {} 的多行。
        if (isBracelessControlLine(source, tokens, line)) {
            formattedLines.append(
                expandControlLine(lineText, indent, options));
        } else {
            // 三目表达式：统一处理 '?' / ':' 的对齐、断行与计算式括号。
            const QStringList ternaryLines =
                formatTernaryLine(source, tokens, line, options);

            if (!ternaryLines.isEmpty()) {
                for (const QString &ternaryLine : ternaryLines)
                    formattedLines.append(ternaryLine);
            } else {
                formattedLines.append(indent + lineText);
            }
        }

        // id 属性行后确保空一行（空行不产生逻辑行，直接补空条目）。
        const bool isIdLine =
            colonIndex >= 0
            && line.firstToken >= 0
            && tokens.at(line.firstToken).kind == QmlTokenKind::Identifier
            && tokens.at(line.firstToken).text(source) == QLatin1String("id");

        // 固定补一个空条目，join 后 id 行下恰好一个空行；
        // 原空行由 qmlformat.cpp 的 rangeEnd 延伸纳入替换后被覆盖，不会叠加。
        if (isIdLine)
            formattedLines.append(QString());

        // 最后一个 property 声明与下方代码之间空一行。
        const bool isPropertyLine =
            propertyOrder(source, tokens, line) == 1;

        if (isPropertyLine && i + 1 < orderedLines.size()) {
            const int nextOrder =
                propertyOrder(source, tokens, orderedLines.at(i + 1));

            if (nextOrder > 1)
                formattedLines.append(QString());
        }
    }

    // 单行 body 的信号处理器去掉花括号，body 直接跟在 ':' 后。
    collapseSingleLineHandlers(formattedLines);

    // --------------------------------------------------
    // 4. 拼接：import 段（含末尾两空行）+ 正文
    // --------------------------------------------------
    QString output;

    output = importBlock;

    if (!formattedLines.isEmpty()) {
        if (!output.isEmpty())
            output += formattedLines.join(newline);
        else
            output = formattedLines.join(newline);
    }

    if (output.isEmpty())
        output = source;

    result.formattedText = output;

    // 保留原文件末尾是否存在换行符。
    const bool hasTrailingNewline =
        source.endsWith(QLatin1Char('\n'))
        || source.endsWith(QLatin1Char('\r'));

    if (hasTrailingNewline
        && !result.formattedText.endsWith(newline)) {
        result.formattedText += newline;
    }

    result.success = true;
    return result;
}

bool QmlFormatEngine::isImportLine(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QmlUnwrappedLine &line) const
{
    if (line.firstToken < 0 || line.firstToken >= tokens.size())
        return false;

    const QmlToken &first = tokens.at(line.firstToken);

    return first.kind == QmlTokenKind::Identifier
        && first.text(source) == QLatin1String("import");
}

int QmlFormatEngine::propertyColonIndex(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QmlUnwrappedLine &line) const
{
    if (line.firstToken < 0 || line.firstToken >= tokens.size())
        return -1;

    // 首 token 必须是标识符（属性名，允许后续点链）。
    if (tokens.at(line.firstToken).kind != QmlTokenKind::Identifier)
        return -1;

    for (int i = line.firstToken + 1;
         i <= line.lastToken && i < tokens.size(); ++i) {

        const QmlToken &token = tokens.at(i);

        switch (token.kind) {
            case QmlTokenKind::Identifier:
            case QmlTokenKind::Dot:
                continue;

            case QmlTokenKind::Colon:
                return i;

            default:
                return -1;
        }
    }

    return -1;
}

bool QmlFormatEngine::isItemDeclaration(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QmlUnwrappedLine &line) const
{
    if (line.firstToken < 0 || line.firstToken >= tokens.size())
        return false;

    const QmlToken &first = tokens.at(line.firstToken);

    if (first.kind != QmlTokenKind::Identifier)
        return false;

    const QString name = first.text(source);

    if (name.isEmpty() || !name.at(0).isUpper())
        return false;

    // 排除属性绑定与处理器：Component.onCompleted / Xxx.onYyy: 不是 Item 声明。
    for (int i = line.firstToken + 1;
         i <= line.lastToken && i < tokens.size(); ++i) {

        const QmlTokenKind kind = tokens.at(i).kind;

        if (kind == QmlTokenKind::Colon || kind == QmlTokenKind::Dot)
            return false;
    }

    return true;
}

bool QmlFormatEngine::isFunctionDeclaration(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QmlUnwrappedLine &line) const
{
    if (line.firstToken < 0 || line.firstToken >= tokens.size())
        return false;

    const QmlToken &first = tokens.at(line.firstToken);

    return first.kind == QmlTokenKind::Identifier
        && first.text(source) == QLatin1String("function");
}

bool QmlFormatEngine::isHandlerLine(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QmlUnwrappedLine &line) const
{
    if (line.firstToken < 0 || line.firstToken >= tokens.size())
        return false;

    const QmlToken &first = tokens.at(line.firstToken);

    if (first.kind != QmlTokenKind::Identifier)
        return false;

    const QString name = first.text(source);

    // Component.onCompleted / onXxxChanged 等信号处理器行。
    if (name == QLatin1String("Component"))
        return true;

    return name.startsWith(QLatin1String("on"))
        && name.size() > 2
        && name.at(2).isUpper();
}

int QmlFormatEngine::propertyOrder(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QmlUnwrappedLine &line) const
{
    if (line.firstToken < 0 || line.firstToken >= tokens.size())
        return 3;

    const QmlToken &first = tokens.at(line.firstToken);

    if (first.kind != QmlTokenKind::Identifier)
        return 3;

    const QString name = first.text(source);

    if (name == QLatin1String("id"))
        return 0;

    if (name == QLatin1String("property"))
        return 1;

    if (name == QLatin1String("readonly")) {
        for (int i = line.firstToken + 1;
             i <= line.lastToken && i < tokens.size(); ++i) {

            if (tokens.at(i).kind == QmlTokenKind::Identifier
                && tokens.at(i).text(source) == QLatin1String("property")) {
                return 1;
            }
        }
    }

    if (name == QLatin1String("signal"))
        return 2;

    if (name == QLatin1String("Component"))
        return 5;

    if (name == QLatin1String("function"))
        return 7;

    if (name.startsWith(QLatin1String("on"))
        && name.size() > 2
        && name.at(2).isUpper()) {
        return 6;
    }

    if (isItemDeclaration(source, tokens, line))
        return 4;

    return 3;
}

bool QmlFormatEngine::isBracelessControlLine(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QmlUnwrappedLine &line) const
{
    if (line.firstToken < 0 || line.firstToken >= tokens.size())
        return false;

    const QmlToken &first = tokens.at(line.firstToken);

    if (first.kind != QmlTokenKind::Identifier)
        return false;

    const QString name = first.text(source);

    if (name != QLatin1String("if")
        && name != QLatin1String("for")
        && name != QLatin1String("while")
        && name != QLatin1String("else")) {
        return false;
    }

    // 已有 '{' 的不处理。
    for (int i = line.firstToken;
         i <= line.lastToken && i < tokens.size(); ++i) {

        if (tokens.at(i).kind == QmlTokenKind::LeftBrace)
            return false;
    }

    // else if (...) 语句保持单行，交给后续 if 处理。
    const QmlToken &second = tokens.at(line.firstToken + 1 <= line.lastToken
                                           ? line.firstToken + 1
                                           : line.firstToken);

    if (name == QLatin1String("else")
        && second.kind == QmlTokenKind::Identifier
        && second.text(source) == QLatin1String("if")) {
        return false;
    }

    return true;
}

QStringList QmlFormatEngine::expandControlLine(
    const QString &lineText,
    const QString &indent,
    const QmlFormatOptions &options) const
{
    QStringList result;
    const QString innerIndent =
        indent + makeIndent(1, options);

    const int openParen = lineText.indexOf(QLatin1Char('('));
    const int closeParen = lineText.lastIndexOf(QLatin1Char(')'));

    if (openParen < 0 || closeParen <= openParen) {
        result.append(indent + lineText);
        return result;
    }

    QString head = lineText.left(closeParen + 1);
    QString body = lineText.mid(closeParen + 1).trimmed();

    result.append(indent + head + QLatin1String(" {"));

    if (!body.isEmpty())
        result.append(innerIndent + body);

    result.append(indent + QLatin1String("}"));
    return result;
}

QString QmlFormatEngine::normalizeCommentPunctuation(
    const QString &text) const
{
    QString result = text;

    // 常见中文标点映射到英文半角。
    struct PunctPair
    {
        QChar source;
        QChar target;
    };

    static const PunctPair pairs[] = {
        { QChar(0xFF0C), QLatin1Char(',') },   // ，
        { QChar(0x3002), QLatin1Char('.') },   // 。
        { QChar(0xFF1A), QLatin1Char(':') },   // ：
        { QChar(0xFF1B), QLatin1Char(';') },   // ；
        { QChar(0xFF01), QLatin1Char('!') },   // ！
        { QChar(0xFF1F), QLatin1Char('?') },   // ？
        { QChar(0xFF08), QLatin1Char('(') },   // （
        { QChar(0xFF09), QLatin1Char(')') },   // ）
        { QChar(0x3010), QLatin1Char('[') },   // 【
        { QChar(0x3011), QLatin1Char(']') },   // 】
        { QChar(0x3001), QLatin1Char(',') },   // 、
        { QChar(0xFF0D), QLatin1Char('-') },   // －
        { QChar(0xFF05), QLatin1Char('%') },   // ％
        { QChar(0xFF03), QLatin1Char('#') },   // ＃
        { QChar(0xFF0B), QLatin1Char('+') },   // ＋
        { QChar(0xFF1D), QLatin1Char('=') },   // ＝
        { QChar(0xFF0F), QLatin1Char('/') },   // ／
        { QChar(0xFF5C), QLatin1Char('|') }    // ｜
    };

    for (const PunctPair &pair : pairs)
        result.replace(pair.source, pair.target);

    // 中文引号成对映射到英文引号。
    result.replace(QChar(0x201C), QLatin1Char('"'));  // “
    result.replace(QChar(0x201D), QLatin1Char('"'));  // ”
    result.replace(QChar(0x2018), QLatin1Char('\'')); // ‘
    result.replace(QChar(0x2019), QLatin1Char('\'')); // ’

    return result;
}

void QmlFormatEngine::collapseSingleLineHandlers(
    QStringList &lines) const
{
    const auto isHandlerHeader = [&](const QString &text) {
        const QString trimmed = text.trimmed();

        if (!trimmed.endsWith(QLatin1String(": {")))
            return false;

        const QString head = trimmed.chopped(2);   // 去掉 " {"
        const int colon = head.lastIndexOf(QLatin1Char(':'));

        if (colon < 0)
            return false;

        const QString name = head.left(colon).trimmed();
        const int dot = name.lastIndexOf(QLatin1Char('.'));
        const QString handler = dot >= 0 ? name.mid(dot + 1) : name;

        return handler.size() > 2
            && handler.startsWith(QLatin1String("on"))
            && handler.at(2).isUpper();
    };

    for (int i = 0; i + 2 < lines.size();) {
        const QString header = lines.at(i);
        const QString body = lines.at(i + 1);
        const QString closing = lines.at(i + 2);

        const bool bodyIsSingle =
            !body.trimmed().isEmpty()
            && !body.trimmed().endsWith(QLatin1String("{"))
            && body.trimmed() != QLatin1String("}");

        const int headerIndent =
            header.size() - header.trimmed().size();
        const int closingIndent =
            closing.size() - closing.trimmed().size();

        if (isHandlerHeader(header)
            && bodyIsSingle
            && closing.trimmed() == QLatin1String("}")
            && closingIndent == headerIndent) {

            const QString head = header.trimmed().chopped(2);  // 去掉 " {"
            const QString indent = header.left(headerIndent);
            lines[i] = indent + head + QLatin1Char(' ')
                + body.trimmed();
            lines.removeAt(i + 1);
            lines.removeAt(i + 1);
            continue;
        }

        ++i;
    }
}

QString QmlFormatEngine::normalizeOperators(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QmlUnwrappedLine &line) const
{
    QString result;
    bool first = true;
    bool spaceBefore = false;       // 上一 token 要求下一 token 前留空格
    bool previousIsOperator = false;
    QmlTokenKind previousKind = QmlTokenKind::Unknown;
    QString previousText;
    bool seenQuestion = false;

    for (int i = line.firstToken;
         i <= line.lastToken && i < tokens.size(); ++i) {

        const QmlToken &token = tokens.at(i);

        if (token.kind == QmlTokenKind::Newline)
            continue;

        const QString text = token.text(source);
        if (text.isEmpty())
            continue;

        // 行末 // 注释：前 2 空格，后 1 空格接正文。
        if (token.kind == QmlTokenKind::Comment
            && text.startsWith(QLatin1String("//")) && !first) {
            while (result.endsWith(QLatin1Char(' ')))
                result.chop(1);

            result += QLatin1String("  // ");
            result += normalizeCommentPunctuation(
                text.mid(2).trimmed());
            first = false;
            spaceBefore = false;
            previousIsOperator = false;
            continue;
        }

        // 独立注释行（// 或 /* */）：仅替换中文标点，正文原样。
        if (token.kind == QmlTokenKind::Comment) {
            result = normalizeCommentPunctuation(text);
            first = false;
            spaceBefore = false;
            previousIsOperator = false;
            continue;
        }

        // case 标签冒号贴前。
        const bool isCaseColon =
            token.kind == QmlTokenKind::Colon
            && line.firstToken >= 0
            && line.firstToken < tokens.size()
            && tokens.at(line.firstToken).kind == QmlTokenKind::Identifier
            && tokens.at(line.firstToken).text(source) == QLatin1String("case");

        // 三目冒号两侧空格；其余冒号（对象字面量键）贴前。
        const bool isColon = token.kind == QmlTokenKind::Colon;
        const bool isTernaryColon = isColon && seenQuestion && !isCaseColon;

        bool isOperator =
            token.kind == QmlTokenKind::Operator || isTernaryColon;

        // 后置 ++ --：前一个是标识符/数字/右括号时贴前，不当二元运算符。
        const bool isPostfixIncDec =
            (text == QLatin1String("++") || text == QLatin1String("--"))
            && (previousKind == QmlTokenKind::Identifier
                || previousKind == QmlTokenKind::Number
                || previousKind == QmlTokenKind::RightParen
                || previousKind == QmlTokenKind::RightBracket);

        if (isPostfixIncDec)
            isOperator = false;

        // 贴前一个 token、当前 token 前不加空格的类型。
        const bool attachBefore =
            text == QLatin1String(".")
            || text == QLatin1String("(")
            || text == QLatin1String("[")
            || text == QLatin1String(")")
            || text == QLatin1String("]")
            || text == QLatin1String(",")
            || text == QLatin1String(";")
            || isPostfixIncDec
            || isCaseColon
            || (isColon && !isTernaryColon);

        // 控制关键字后跟 '(' 留空格：if (x)、for (...)。
        const bool controlParen =
            text == QLatin1String("(")
            && previousKind == QmlTokenKind::Identifier
            && (previousText == QLatin1String("if")
                || previousText == QLatin1String("for")
                || previousText == QLatin1String("while")
                || previousText == QLatin1String("switch")
                || previousText == QLatin1String("catch"));

        const bool isCloseOrComma =
            text == QLatin1String(")")
            || text == QLatin1String("]")
            || text == QLatin1String(",")
            || text == QLatin1String(";");

        if (first) {
            result = text;
            first = false;
        } else {
            if (previousIsOperator || controlParen
                || (spaceBefore && !attachBefore)) {
                result += QLatin1Char(' ');
            }

            result += text;
        }

        // 决定下一 token 前是否留空格。
        if (isCaseColon || (isColon && !isTernaryColon)
            || isPostfixIncDec) {
            while (result.endsWith(QLatin1Char(' ')))
                result.chop(1);

            spaceBefore = !isPostfixIncDec;
        } else if (isOperator || isCloseOrComma) {
            spaceBefore = true;
        } else if (text == QLatin1String("(")
                   || text == QLatin1String("[")
                   || text == QLatin1String(".")) {
            spaceBefore = false;
        } else {
            spaceBefore = true;
        }

        previousIsOperator = isOperator;
        previousKind = token.kind;
        previousText = text;

        if (text == QLatin1String("?"))
            seenQuestion = true;
    }

    result = result.trimmed();

    while (result.endsWith(QLatin1Char(';'))) {
        result.chop(1);
        result = result.trimmed();
    }

    return result;
}

QVector<QmlUnwrappedLine> QmlFormatEngine::mergeTernaryContinuationLines(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QVector<QmlUnwrappedLine> &lines) const
{
    QVector<QmlUnwrappedLine> result;

    for (const QmlUnwrappedLine &line : lines) {
        bool merged = false;

        if (!result.isEmpty()
            && !result.last().containsComment
            && !line.containsComment
            && line.firstToken >= 0
            && line.firstToken < tokens.size()) {

            const QmlToken &first = tokens.at(line.firstToken);
            const QString text = first.text(source);
            const int pending =
                pendingTernaryCount(source, tokens, result.last());

            const bool startsWithQuestion =
                first.kind == QmlTokenKind::Operator
                && text == QLatin1String("?");

            // ':' 续行必须落在尚未闭合的 '?' 之后；
            // '?' 续行允许接在属性绑定 / 赋值 / return 行（条件已写完）之后。
            bool continuation = false;

            if (first.kind == QmlTokenKind::Colon && pending > 0)
                continuation = true;
            else if (startsWithQuestion
                     && (pending > 0
                         || propertyColonIndex(source, tokens,
                                               result.last()) >= 0
                         || lineEndsWithAssignment(source, tokens,
                                                   result.last())))
                continuation = true;

            if (continuation) {
                QmlUnwrappedLine &target = result.last();
                target.lastToken = line.lastToken;
                target.endOffset = line.endOffset;
                target.containsComment =
                    target.containsComment || line.containsComment;
                merged = true;
            }
        }

        if (!merged)
            result.append(line);
    }

    return result;
}

QStringList QmlFormatEngine::formatTernaryLine(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QmlUnwrappedLine &line,
    const QmlFormatOptions &options) const
{
    QVector<int> sig;
    QString trailingComment;
    bool sawSignificantAfterComment = false;
    int lastCommentToken = -1;

    for (int i = line.firstToken;
         i <= line.lastToken && i < tokens.size(); ++i) {

        const QmlToken &token = tokens.at(i);

        if (token.kind == QmlTokenKind::Newline)
            continue;

        if (token.kind == QmlTokenKind::Comment) {
            lastCommentToken = i;
            sawSignificantAfterComment = false;
            continue;
        }

        if (lastCommentToken >= 0)
            sawSignificantAfterComment = true;

        sig.append(i);
    }

    if (sig.isEmpty())
        return QStringList();

    // 注释夹在表达式中间时交给原有逐行逻辑，避免丢失。
    if (lastCommentToken >= 0 && sawSignificantAfterComment)
        return QStringList();

    // 行末 // 注释保留，统一为"前 2 空格、// 后 1 空格接正文"。
    if (lastCommentToken >= 0) {
        const QString commentText =
            tokens.at(lastCommentToken).text(source);

        if (commentText.startsWith(QLatin1String("//"))) {
            trailingComment = QLatin1String("  // ")
                + normalizeCommentPunctuation(
                    commentText.mid(2).trimmed());
        } else {
            // 块注释不在三目行内重排，交给原有逻辑。
            return QStringList();
        }
    }

    // 行末分号去掉（与 rebuildPropertyLine 一致）。
    while (!sig.isEmpty()
           && tokens.at(sig.last()).kind == QmlTokenKind::Semicolon) {
        sig.removeLast();
    }

    if (sig.isEmpty())
        return QStringList();

    // 含顶层 '{' 的行不按三目拆（对象/块声明交给原有逻辑）。
    {
        int depth = 0;

        for (int p = 0; p < sig.size(); ++p) {
            const QmlTokenKind kind = tokens.at(sig.at(p)).kind;

            if (kind == QmlTokenKind::LeftBrace) {
                if (depth == 0)
                    return QStringList();
                ++depth;
            } else if (kind == QmlTokenKind::LeftParen
                       || kind == QmlTokenKind::LeftBracket) {
                ++depth;
            } else if (kind == QmlTokenKind::RightParen
                       || kind == QmlTokenKind::RightBracket
                       || kind == QmlTokenKind::RightBrace) {
                --depth;
            }
        }
    }

    // 找顶层 '?'。
    int questionPos = -1;
    {
        int depth = 0;

        for (int p = 0; p < sig.size(); ++p) {
            const QmlToken &token = tokens.at(sig.at(p));

            if (token.kind == QmlTokenKind::LeftParen
                || token.kind == QmlTokenKind::LeftBracket) {
                ++depth;
            } else if (token.kind == QmlTokenKind::RightParen
                       || token.kind == QmlTokenKind::RightBracket) {
                --depth;
            } else if (depth == 0
                       && token.kind == QmlTokenKind::Operator
                       && token.text(source) == QLatin1String("?")) {
                questionPos = p;
                break;
            }
        }
    }

    if (questionPos < 0)
        return QStringList();

    // 找与 '?' 配对的顶层 ':'（支持嵌套三目）。
    int colonPos = -1;
    {
        int depth = 0;
        int pendingQuestions = 1;

        for (int p = questionPos + 1; p < sig.size(); ++p) {
            const QmlToken &token = tokens.at(sig.at(p));

            if (token.kind == QmlTokenKind::LeftParen
                || token.kind == QmlTokenKind::LeftBracket
                || token.kind == QmlTokenKind::LeftBrace) {
                ++depth;
            } else if (token.kind == QmlTokenKind::RightParen
                       || token.kind == QmlTokenKind::RightBracket
                       || token.kind == QmlTokenKind::RightBrace) {
                --depth;
            } else if (depth == 0
                       && token.kind == QmlTokenKind::Operator
                       && token.text(source) == QLatin1String("?")) {
                ++pendingQuestions;
            } else if (depth == 0 && token.kind == QmlTokenKind::Colon) {
                --pendingQuestions;

                if (pendingQuestions == 0) {
                    colonPos = p;
                    break;
                }
            }
        }
    }

    if (colonPos < 0)
        return QStringList();

    // 条件段之前的前缀：属性冒号（text: ...）、赋值（var x = ...）或 return。
    int prefixEndPos = -1;
    {
        int depth = 0;

        for (int p = 0; p < questionPos; ++p) {
            const QmlToken &token = tokens.at(sig.at(p));

            if (token.kind == QmlTokenKind::LeftParen
                || token.kind == QmlTokenKind::LeftBracket) {
                ++depth;
            } else if (token.kind == QmlTokenKind::RightParen
                       || token.kind == QmlTokenKind::RightBracket) {
                --depth;
            } else if (depth == 0) {
                if (token.kind == QmlTokenKind::Colon
                    || (token.kind == QmlTokenKind::Operator
                        && token.text(source) == QLatin1String("="))) {
                    prefixEndPos = p;
                } else if (token.kind == QmlTokenKind::Identifier
                           && token.text(source) == QLatin1String("return")) {
                    prefixEndPos = p;
                }
            }
        }
    }

    QString prefix;
    QVector<RenderEntry> conditionEntries;

    if (prefixEndPos >= 0) {
        prefix = renderEntries(
            buildEntries(source, tokens, sig, 0, prefixEndPos));
        prefix += QLatin1Char(' ');

        conditionEntries = wrapArithmeticEntries(
            buildEntries(source, tokens, sig,
                         prefixEndPos + 1, questionPos - 1));
    } else {
        conditionEntries = wrapArithmeticEntries(
            buildEntries(source, tokens, sig, 0, questionPos - 1));
    }

    prefix += renderEntries(conditionEntries);

    const QString trueStr = renderEntries(wrapArithmeticEntries(
        buildEntries(source, tokens, sig, questionPos + 1, colonPos - 1)));

    const QString falseStr = renderEntries(wrapArithmeticEntries(
        buildEntries(source, tokens, sig, colonPos + 1, sig.size() - 1)));

    const QString indent = makeIndent(line.indentLevel, options);

    // 任意一侧达到 20 字符就换行，否则保持在同一行。
    constexpr int kTernaryWrapLength = 20;
    const bool wrapToNextLine =
        trueStr.size() >= kTernaryWrapLength
        || falseStr.size() >= kTernaryWrapLength;

    QStringList result;

    if (!wrapToNextLine) {
        result.append(indent + prefix + QLatin1String(" ? ")
                      + trueStr + QLatin1String(" : ") + falseStr);
    } else {
        result.append(indent + prefix + QLatin1String(" ? ") + trueStr);

        // ':' 对齐到上一行 '?' 所在的列。
        const int questionColumn = indent.size() + prefix.size() + 1;
        result.append(QString(questionColumn, QLatin1Char(' '))
                      + QLatin1String(": ") + falseStr);
    }

    if (!trailingComment.isEmpty())
        result.last() += trailingComment;

    return result;
}

QVector<QmlUnwrappedLine> QmlFormatEngine::reorderLines(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QVector<QmlUnwrappedLine> &lines) const
{
    const auto isCommentLine = [&](const QmlUnwrappedLine &ln) {
        return ln.firstToken >= 0
            && ln.firstToken < tokens.size()
            && tokens.at(ln.firstToken).kind == QmlTokenKind::Comment;
    };

    const auto isCloseBraceLine = [&](const QmlUnwrappedLine &ln) {
        return ln.firstToken >= 0
            && ln.firstToken == ln.lastToken
            && tokens.at(ln.firstToken).kind == QmlTokenKind::RightBrace;
    };

    const auto opensBlock = [&](const QmlUnwrappedLine &ln) {
        for (int i = ln.lastToken; i >= ln.firstToken; --i) {
            if (i < 0 || i >= tokens.size())
                return false;

            const QmlTokenKind kind = tokens.at(i).kind;

            if (kind == QmlTokenKind::Newline
                || kind == QmlTokenKind::Comment) {
                continue;
            }

            return kind == QmlTokenKind::LeftBrace;
        }

        return false;
    };

    struct LineUnit
    {
        int key = 3;
        int seq = 0;
        QVector<QmlUnwrappedLine> lines;
    };

    QVector<LineUnit> units;
    int i = 0;

    while (i < lines.size()) {
        const int indent = lines.at(i).indentLevel;
        int j = i + 1;

        while (j < lines.size() && lines.at(j).indentLevel > indent)
            ++j;

        if (opensBlock(lines.at(i))
            && j < lines.size()
            && lines.at(j).indentLevel == indent
            && isCloseBraceLine(lines.at(j))) {
            ++j;
        }

        // 注释行粘到紧随其后的单元，避免与所注释的属性分离。
        if (isCommentLine(lines.at(i)) && j == i + 1
            && j < lines.size()) {
            int k = j + 1;
            while (k < lines.size() && lines.at(k).indentLevel > indent)
                ++k;

            if (opensBlock(lines.at(j))
                && k < lines.size()
                && lines.at(k).indentLevel == indent
                && isCloseBraceLine(lines.at(k))) {
                ++k;
            }

            j = k;
        }

        LineUnit unit;
        unit.key = propertyOrder(source, tokens, lines.at(i));
        unit.seq = units.size();

        for (int p = i; p < j && p < lines.size(); ++p)
            unit.lines.append(lines.at(p));

        units.append(unit);
        i = j;
    }

    // 多行块（lines.size() > 1）作为屏障：块本身不移动，
    // 只在相邻块之间的单行属性段内按类别稳定排序，
    // 避免 Item/handler/function 块被重排进别的块内部。
    int segStart = 0;

    for (int a = 0; a <= units.size(); ++a) {
        const bool barrier =
            a == units.size() || units.at(a).lines.size() > 1;

        if (!barrier)
            continue;

        for (int x = segStart + 1; x < a; ++x) {
            LineUnit current = units.at(x);
            int y = x - 1;

            while (y >= segStart && units.at(y).key > current.key) {
                units[y + 1] = units.at(y);
                --y;
            }

            units[y + 1] = current;
        }

        segStart = a + 1;
    }

    QVector<QmlUnwrappedLine> result;

    for (const LineUnit &unit : units) {
        for (const QmlUnwrappedLine &ln : unit.lines)
            result.append(ln);
    }

    return result;
}

QString QmlFormatEngine::rebuildPropertyLine(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QmlUnwrappedLine &line) const
{
    QString result;
    QString previous;
    bool first = true;
    bool seenFirstColon = false;
    bool seenQuestion = false;

    for (int i = line.firstToken;
         i <= line.lastToken && i < tokens.size(); ++i) {

        const QmlToken &token = tokens.at(i);

        if (token.kind == QmlTokenKind::Newline)
            continue;

        const QString text = token.text(source);
        if (text.isEmpty())
            continue;

        // 行尾 // 注释：前 2 空格、// 后 1 空格接正文。
        if (token.kind == QmlTokenKind::Comment
            && text.startsWith(QLatin1String("//"))) {
            while (result.endsWith(QLatin1Char(' ')))
                result.chop(1);

            result += QLatin1String("  // ");
            result += normalizeCommentPunctuation(
                text.mid(2).trimmed());
            return result;
        }

        // 块注释：仅替换中文标点。
        if (token.kind == QmlTokenKind::Comment) {
            result += QLatin1Char(' ')
                + normalizeCommentPunctuation(text);
            return result;
        }

        if (first) {
            result = text;
            first = false;
        } else if (text == QLatin1String(".")
                   || previous == QLatin1String(".")) {
            // 点链两侧不加空格
            result += text;
        } else if (text == QLatin1String(":")) {
            if (!seenFirstColon) {
                // 属性名冒号贴前。
                result += text;
                seenFirstColon = true;
            } else if (seenQuestion) {
                // 三目冒号：前 1 空格，后由下一 token 补。
                while (result.endsWith(QLatin1Char(' ')))
                    result.chop(1);
                result += QLatin1String(" :");
            } else {
                result += text;
            }
        } else if (previous == QLatin1String(":") && !seenQuestion) {
            // 属性名冒号后固定 1 空格
            result += QLatin1Char(' ') + text;
        } else if (text == QLatin1String("(")
                   || text == QLatin1String("[")
                   || text == QLatin1String(")")
                   || text == QLatin1String("]")
                   || text == QLatin1String(",")
                   || text == QLatin1String(";")) {
            // 括号、逗号、分号贴前一个 token
            result += text;
        } else if (previous == QLatin1String("(")
                   || previous == QLatin1String("[")
                   || previous == QLatin1String(",")) {
            // 逗号后固定 1 空格；'(' '[' 内侧不加空格。
            if (previous == QLatin1String("(")
                || previous == QLatin1String("[")) {
                result += text;
            } else {
                result += QLatin1Char(' ') + text;
            }
        } else {
            result += QLatin1Char(' ') + text;
        }

        if (text == QLatin1String("?"))
            seenQuestion = true;

        previous = text;
    }

    // 行末去分号及尾部空白
    while (!result.isEmpty()
           && (result.back() == QLatin1Char(' ')
               || result.back() == QLatin1Char('\t'))) {
        result.chop(1);
    }

    if (result.endsWith(QLatin1Char(';'))) {
        result.chop(1);

        while (!result.isEmpty()
               && (result.back() == QLatin1Char(' ')
                   || result.back() == QLatin1Char('\t'))) {
            result.chop(1);
        }
    }

    return result;
}

QString QmlFormatEngine::normalizeBraceLine(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QmlUnwrappedLine &line) const
{
    // 复用 normalizeOperators 的标点/运算符规则，花括号单独处理。
    int firstBrace = -1;

    for (int i = line.firstToken;
         i <= line.lastToken && i < tokens.size(); ++i) {

        if (tokens.at(i).kind == QmlTokenKind::LeftBrace) {
            firstBrace = i;
            break;
        }
    }

    if (firstBrace < 0)
        return normalizeOperators(source, tokens, line);

    QmlUnwrappedLine beforeBrace = line;
    beforeBrace.lastToken = firstBrace - 1;
    QString result = normalizeOperators(source, tokens, beforeBrace);

    result += QLatin1String(" {");

    QmlUnwrappedLine afterBrace = line;
    afterBrace.firstToken = firstBrace + 1;
    QString tail = normalizeOperators(source, tokens, afterBrace);

    if (!tail.isEmpty())
        result += QLatin1Char(' ') + tail;

    // '}' 紧贴前一个 token。
    while (result.endsWith(QLatin1String(" }"))) {
        result.chop(2);
        result += QLatin1Char('}');
    }

    return result;
}

int QmlFormatEngine::importBlockIndex(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QmlUnwrappedLine &line) const
{
    for (int i = line.firstToken + 1;
         i <= line.lastToken && i < tokens.size(); ++i) {

        const QmlToken &token = tokens.at(i);

        if (token.kind == QmlTokenKind::Newline
            || token.kind == QmlTokenKind::Comment) {
            continue;
        }

        // 字符串形式的路径 import → 项目 QML 文件夹
        if (token.kind == QmlTokenKind::String
            || token.kind == QmlTokenKind::TemplateString) {
            return ImportBlockProjectQml;
        }

        if (token.kind == QmlTokenKind::Identifier) {
            return token.text(source).startsWith(QLatin1String("Qt"))
                     ? ImportBlockLibrary     // Qt 开头的库模块
                     : ImportBlockCpp;        // C++ 自定义模块
        }

        return ImportBlockCpp;
    }

    return ImportBlockCpp;
}

QString QmlFormatEngine::rebuildImportLine(
    const QString &source,
    const QVector<QmlToken> &tokens,
    const QmlUnwrappedLine &line) const
{
    QString result;
    QString previous;
    bool first = true;

    for (int i = line.firstToken;
         i <= line.lastToken && i < tokens.size(); ++i) {

        const QmlToken &token = tokens.at(i);

        if (token.kind == QmlTokenKind::Newline)
            continue;

        const QString text = token.text(source);
        if (text.isEmpty())
            continue;

        if (first) {
            result = text;
            first = false;
        } else if (text == QLatin1String(".")
                   || previous == QLatin1String(".")) {
            // 模块名的点号两侧不加空格
            result += text;
        } else {
            result += QLatin1Char(' ') + text;
        }

        previous = text;
    }

    return result;
}
