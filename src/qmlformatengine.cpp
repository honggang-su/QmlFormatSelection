#include <QtGlobal>
#include <QHash>
#include <QSet>
#include <QStringList>

#include "qmlformatengine.h"


namespace QmlFormatSelection {

namespace {

constexpr int ImportBlockLibrary = 0;
constexpr int ImportBlockCpp = 1;
constexpr int ImportBlockProjectQml = 2;

// 连续同构单行 Item 的对齐产物（纯局部数据，不改动公共结构体）.
struct HomogeneousItemAlignment
{
    QVector<qint32> mPresetLines;
    QVector<QString> mPresetTexts;
    QVector<qint32> mSkipLines;
};

// 把属性逻辑行提取为 "name: value;" 文本.
QString homogeneousFieldText(
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QmlUnwrappedLine& prop)
{
    if (prop.mFirstToken < 0 || prop.mFirstToken >= tokens.size())
        return QString();

    if (tokens.at(prop.mFirstToken).mKind != QML_TOKEN_IDENTIFIER)
        return QString();

    int colon = -1;

    for (int i = prop.mFirstToken;
         i <= prop.mLastToken && i < tokens.size(); ++i) {

        if (tokens.at(i).mKind == QML_TOKEN_COLON) {
            colon = i;
            break;
        }
    }

    if (colon < 0 || colon + 1 > prop.mLastToken
        || colon >= tokens.size()) {
        return QString();
    }

    int endToken = prop.mLastToken;

    if (endToken < tokens.size()
        && tokens.at(endToken).mKind == QML_TOKEN_SEMICOLON) {
        --endToken;
    }

    if (endToken < colon + 1 || endToken >= tokens.size())
        return QString();

    const int start = tokens.at(colon + 1).mOffset;
    const QmlToken& last = tokens.at(endToken);
    const int end = last.mOffset + last.mLength;

    if (start < 0 || end < start || end > source.size())
        return QString();

    return tokens.at(prop.mFirstToken).text(source)
        + QLatin1String(": ") + source.mid(start, end - start).trimmed()
        + QLatin1Char(';');
}

// 识别连续同构的单行 Item，生成按属性列对齐的单行文本索引.
HomogeneousItemAlignment buildHomogeneousItemAlignment(
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QVector<QmlUnwrappedLine>& lines,
    qint32 indentWidth)
{
    struct SingleLineItem
    {
        int mStart = 0;
        int mEnd = 0;
        QString mType;
        QVector<QString> mFields;
        qint32 mIndent = 0;
    };

    const auto parseItem = [&](int start, SingleLineItem& out) {
        if (start >= lines.size())
            return false;

        const QmlUnwrappedLine& head = lines.at(start);

        if (head.mFirstToken < 0 || head.mLastToken < head.mFirstToken
            || head.mLastToken >= tokens.size()) {
            return false;
        }

        const QmlToken& first = tokens.at(head.mFirstToken);

        if (first.mKind != QML_TOKEN_IDENTIFIER)
            return false;

        const QString type = first.text(source);

        if (type.isEmpty() || !type.at(0).isUpper())
            return false;

        if (tokens.at(head.mLastToken).mKind != QML_TOKEN_LEFT_BRACE)
            return false;

        const int physicalEnd = source.indexOf(QLatin1Char('\n'), head.mEndOffset);

        if (physicalEnd < 0)
            return false;

        int end = start + 1;

        while (end < lines.size() && lines.at(end).mStartOffset <= physicalEnd)
            ++end;

        if (end - start < 3)
            return false;

        const QmlUnwrappedLine& tail = lines.at(end - 1);

        if (tail.mFirstToken < 0 || tail.mLastToken >= tokens.size()
            || tail.mFirstToken != tail.mLastToken
            || tokens.at(tail.mFirstToken).mKind != QML_TOKEN_RIGHT_BRACE) {
            return false;
        }

        out.mStart = start;
        out.mEnd = end;
        out.mType = type;
        out.mIndent = head.mIndentLevel;

        for (int k = start + 1; k < end - 1; ++k) {
            const QString field =
                homogeneousFieldText(source, tokens, lines.at(k));

            if (field.isEmpty())
                return false;

            out.mFields.append(field);
        }

        return !out.mFields.isEmpty();
    };

    HomogeneousItemAlignment result;
    int i = 0;

    while (i < lines.size()) {
        SingleLineItem first;

        if (!parseItem(i, first)) {
            ++i;
            continue;
        }

        QVector<SingleLineItem> group;
        group.append(first);
        int next = first.mEnd;

        while (true) {
            SingleLineItem item;

            if (!parseItem(next, item))
                break;

            if (item.mType != first.mType
                || item.mFields.size() != first.mFields.size()) {
                break;
            }

            bool sameNames = true;

            for (int c = 0; c < first.mFields.size(); ++c) {
                const QString left = first.mFields.at(c).section(QLatin1Char(':'), 0, 0);
                const QString right = item.mFields.at(c).section(QLatin1Char(':'), 0, 0);

                if (left != right) {
                    sameNames = false;
                    break;
                }
            }

            if (!sameNames)
                break;

            group.append(item);
            next = item.mEnd;
        }

        if (group.size() >= 2) {
            QVector<int> widths(first.mFields.size(), 0);

            for (const SingleLineItem& item : group) {
                for (int c = 0; c < item.mFields.size(); ++c)
                    widths[c] = qMax(widths[c], item.mFields.at(c).size());
            }

            for (const SingleLineItem& item : group) {
                const int width = qMax(0, int(item.mIndent) * int(indentWidth));
                QString text(width, QLatin1Char(' '));

                text += item.mType + QLatin1String(" { ");

                for (int c = 0; c < item.mFields.size(); ++c) {
                    const QString& field = item.mFields.at(c);

                    // 花括号内最后一个元素不加分号；列宽仍按含分号计算，
                    // 保证前面各列对齐不受影响.
                    if (c + 1 == item.mFields.size()
                        && field.endsWith(QLatin1Char(';'))) {
                        text += field.chopped(1);
                    } else {
                        text += field;
                    }

                    if (c + 1 < item.mFields.size())
                        text += QString(qMax(1, widths[c] - field.size() + 1),
                                        QLatin1Char(' '));
                }

                text += QLatin1String(" }");

                result.mPresetLines.append(item.mStart);
                result.mPresetTexts.append(text);

                for (int k = item.mStart + 1; k < item.mEnd; ++k)
                    result.mSkipLines.append(k);
            }
        }

        i = group.last().mEnd;
    }

    return result;
}

struct HomogeneousObjectLine
{
    QString indent;
    QStringList fieldTexts;
    QStringList fieldNames;
    QString suffix;
    QString comment;
};

struct ObjectAlignment
{
    QVector<int> widths;
    int commonCount = 0;
};

// 解析单行对象字面量元素(如 `{ "text": "C", "pos": ..., },`).
bool parseHomogeneousObjectLine(const QString& line, HomogeneousObjectLine& out)
{
    out = HomogeneousObjectLine();

    int start = 0;

    while (start < line.size()
           && (line.at(start) == QLatin1Char(' ')
               || line.at(start) == QLatin1Char('\t'))) {
        ++start;
    }

    if (start >= line.size() || line.at(start) != QLatin1Char('{'))
        return false;

    int close = -1;
    int depth = 0;
    bool inString = false;
    QChar quote;
    bool escaped = false;

    for (int i = start; i < line.size(); ++i) {
        const QChar ch = line.at(i);

        if (inString) {
            if (escaped)
                escaped = false;
            else if (ch == QLatin1Char('\\'))
                escaped = true;
            else if (ch == quote)
                inString = false;

            continue;
        }

        if (ch == QLatin1Char('"') || ch == QLatin1Char('\'')
            || ch == QLatin1Char('`')) {
            inString = true;
            quote = ch;
            continue;
        }

        if (ch == QLatin1Char('{') || ch == QLatin1Char('(')
            || ch == QLatin1Char('[')) {
            ++depth;
            continue;
        }

        if (ch == QLatin1Char('}') || ch == QLatin1Char(')')
            || ch == QLatin1Char(']')) {
            if (ch == QLatin1Char('}') && depth == 1) {
                close = i;
                break;
            }

            --depth;
            continue;
        }
    }

    if (close < 0)
        return false;

    int p = close + 1;

    while (p < line.size()
           && (line.at(p) == QLatin1Char(' ')
               || line.at(p) == QLatin1Char('\t'))) {
        ++p;
    }

    if (p < line.size() && line.at(p) == QLatin1Char(',')) {
        out.suffix = QStringLiteral(",");
        ++p;
    }

    while (p < line.size()
           && (line.at(p) == QLatin1Char(' ')
               || line.at(p) == QLatin1Char('\t'))) {
        ++p;
    }

    if (p < line.size()) {
        if (!line.mid(p).startsWith(QLatin1String("//")))
            return false;

        out.comment = line.mid(p);
    }

    const auto appendField = [&](int from, int to, bool trailingComma) -> bool {
        const QString segment = line.mid(from, to - from).trimmed();

        if (segment.isEmpty())
            return true;

        int colon = -1;
        int localDepth = 0;
        bool localInString = false;
        QChar localQuote;
        bool localEscaped = false;

        for (int i = 0; i < segment.size(); ++i) {
            const QChar ch = segment.at(i);

            if (localInString) {
                if (localEscaped)
                    localEscaped = false;
                else if (ch == QLatin1Char('\\'))
                    localEscaped = true;
                else if (ch == localQuote)
                    localInString = false;

                continue;
            }

            if (ch == QLatin1Char('"') || ch == QLatin1Char('\'')
                || ch == QLatin1Char('`')) {
                localInString = true;
                localQuote = ch;
                continue;
            }

            if (ch == QLatin1Char('(') || ch == QLatin1Char('[')
                || ch == QLatin1Char('{')) {
                ++localDepth;
                continue;
            }

            if (ch == QLatin1Char(')') || ch == QLatin1Char(']')
                || ch == QLatin1Char('}')) {
                --localDepth;
                continue;
            }

            if (ch == QLatin1Char(':') && localDepth == 0) {
                colon = i;
                break;
            }
        }

        if (colon <= 0 || colon + 1 >= segment.size())
            return false;

        const QString key = segment.left(colon).trimmed();

        if (key.isEmpty())
            return false;

        out.fieldNames.append(key);
        // 字段间的逗号必须保留(与分号一样作为列内容的一部分).
        out.fieldTexts.append(trailingComma
                                  ? segment + QLatin1Char(',')
                                  : segment);

        return true;
    };

    const int contentStart = start + 1;
    int fieldStart = contentStart;
    depth = 0;
    inString = false;
    escaped = false;

    for (int i = contentStart; i < close; ++i) {
        const QChar ch = line.at(i);

        if (inString) {
            if (escaped)
                escaped = false;
            else if (ch == QLatin1Char('\\'))
                escaped = true;
            else if (ch == quote)
                inString = false;

            continue;
        }

        if (ch == QLatin1Char('"') || ch == QLatin1Char('\'')
            || ch == QLatin1Char('`')) {
            inString = true;
            quote = ch;
            continue;
        }

        if (ch == QLatin1Char('(') || ch == QLatin1Char('[')
            || ch == QLatin1Char('{')) {
            ++depth;
            continue;
        }

        if (ch == QLatin1Char(')') || ch == QLatin1Char(']')
            || ch == QLatin1Char('}')) {
            --depth;
            continue;
        }

        if (ch == QLatin1Char(',') && depth == 0) {
            if (!appendField(fieldStart, i, true))
                return false;

            fieldStart = i + 1;
        }
    }

    if (!appendField(fieldStart, close, false))
        return false;

    if (out.fieldTexts.isEmpty())
        return false;

    out.indent = line.left(start);

    return true;
}

// 两个对象行的字段名序列是否前缀兼容(较短者必须是较长者的前缀).
bool objectFieldNamesCompatible(const QStringList& left, const QStringList& right)
{
    const int common = qMin(left.size(), right.size());

    for (int i = 0; i < common; ++i) {
        if (left.at(i) != right.at(i))
            return false;
    }

    return true;
}

QStringList shorterFieldNames(const QStringList& left, const QStringList& right)
{
    return left.size() <= right.size() ? left : right;
}

QString alignedObjectLineText(const HomogeneousObjectLine& item,
                              const QVector<int>& widths,
                              int commonCount)
{
    QString text = item.indent + QLatin1String("{ ");

    for (int c = 0; c < item.fieldTexts.size(); ++c) {
        const QString& field = item.fieldTexts.at(c);
        text += field;

        if (c + 1 < item.fieldTexts.size()) {
            int spaces = 1;

            if (c < commonCount && c < widths.size())
                spaces = qMax(1, widths.at(c) - field.size() + 1);

            text += QString(spaces, QLatin1Char(' '));
        }
    }

    text += QLatin1String(" }") + item.suffix;

    if (!item.comment.isEmpty())
        text += QLatin1String("  ") + item.comment;

    return text;
}

// 连续同构的对象字面量元素行(数组元素)按字段列宽对齐.
void alignHomogeneousObjectLines(QStringList& lines)
{
    int i = 0;

    while (i < lines.size()) {
        HomogeneousObjectLine first;

        if (!parseHomogeneousObjectLine(lines.at(i), first)) {
            ++i;
            continue;
        }

        QVector<HomogeneousObjectLine> group;
        group.append(first);
        QStringList commonNames = first.fieldNames;

        int j = i + 1;

        while (j < lines.size()) {
            HomogeneousObjectLine next;

            if (!parseHomogeneousObjectLine(lines.at(j), next)
                || !objectFieldNamesCompatible(commonNames, next.fieldNames)) {
                break;
            }

            commonNames = shorterFieldNames(commonNames, next.fieldNames);
            group.append(next);
            ++j;
        }

        if (group.size() >= 2) {
            const int commonCount = commonNames.size();
            QVector<int> widths(commonCount, 0);

            for (const HomogeneousObjectLine& item : group) {
                for (int c = 0; c < commonCount && c < item.fieldTexts.size(); ++c)
                    widths[c] = qMax(widths[c], item.fieldTexts.at(c).size());
            }

            for (int g = 0; g < group.size(); ++g)
                lines[i + g] = alignedObjectLineText(group.at(g), widths, commonCount);
        }

        i = j;
    }
}

// 统计一行内尚未闭合的三目 '?' 数量.
int pendingTernaryCount(
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QmlUnwrappedLine& line)
{
    int pending = 0;

    for (int i = line.mFirstToken;
         i <= line.mLastToken && i < tokens.size(); ++i) {

        const QmlToken& token = tokens.at(i);

        if (token.mKind == QML_TOKEN_NEWLINE
            || token.mKind == QML_TOKEN_COMMENT) {
            continue;
        }

        const QString text = token.text(source);

        if (token.mKind == QML_TOKEN_OPERATOR
            && text == QLatin1String("?")) {
            ++pending;
        } else if (token.mKind == QML_TOKEN_COLON && pending > 0) {
            --pending;
        }
    }

    return pending;
}

bool isArithmeticOperator(const QString& text)
{
    return text == QLatin1String("+")
        || text == QLatin1String("-")
        || text == QLatin1String("*")
        || text == QLatin1String("/")
        || text == QLatin1String("%")
        || text == QLatin1String("**");
}

// 判断一行是否以三目冒号结尾(形如 "cond ? val :").
// 这种行的下一行是链式三目的继续, 需合并回同一逻辑行以保证幂等.
bool lineEndsWithTernaryColon(
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QmlUnwrappedLine& line)
{
    int last = -1;

    for (int i = line.mLastToken; i >= line.mFirstToken && i >= 0; --i) {
        const QML_TOKEN_KIND kind = tokens.at(i).mKind;

        if (kind == QML_TOKEN_NEWLINE || kind == QML_TOKEN_COMMENT)
            continue;

        last = i;
        break;
    }

    if (last < 0 || tokens.at(last).mKind != QML_TOKEN_COLON)
        return false;

    int depth = 0;
    bool hasQuestion = false;

    for (int i = line.mFirstToken; i <= last && i < tokens.size(); ++i) {
        const QmlToken& token = tokens.at(i);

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
}

// 判断一行是否是赋值语句(顶层含 '=')或以 return 开头,
// 这类行后跟 '?' 续行时属于同一三目表达式.
bool lineEndsWithAssignment(
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QmlUnwrappedLine& line)
{
    int depth = 0;
    bool firstSignificant = true;

    for (int i = line.mFirstToken;
         i <= line.mLastToken && i < tokens.size(); ++i) {

        const QmlToken& token = tokens.at(i);

        if (token.mKind == QML_TOKEN_NEWLINE
            || token.mKind == QML_TOKEN_COMMENT) {
            continue;
        }

        if (token.mKind == QML_TOKEN_LEFT_PAREN
            || token.mKind == QML_TOKEN_LEFT_BRACKET
            || token.mKind == QML_TOKEN_LEFT_BRACE) {
            ++depth;
        } else if (token.mKind == QML_TOKEN_RIGHT_PAREN
                   || token.mKind == QML_TOKEN_RIGHT_BRACKET
                   || token.mKind == QML_TOKEN_RIGHT_BRACE) {
            --depth;
        }

        const QString text = token.text(source);

        if (firstSignificant
            && token.mKind == QML_TOKEN_IDENTIFIER
            && text == QLatin1String("return")) {
            return true;
        }

        firstSignificant = false;

        if (depth == 0
            && token.mKind == QML_TOKEN_OPERATOR
            && text == QLatin1String("=")) {
            return true;
        }
    }

    return false;
}

bool isValueLikeKind(QML_TOKEN_KIND kind)
{
    return kind == QML_TOKEN_IDENTIFIER
        || kind == QML_TOKEN_NUMBER
        || kind == QML_TOKEN_STRING
        || kind == QML_TOKEN_TEMPLATE_STRING
        || kind == QML_TOKEN_REGEX_LITERAL
        || kind == QML_TOKEN_RIGHT_PAREN
        || kind == QML_TOKEN_RIGHT_BRACKET
        || kind == QML_TOKEN_RIGHT_BRACE;
}

// 相等/不等判定强制使用类型检查: == -> ===, != -> !== (规则暂时停用, 取消下面注释即可恢复).
QString strictEqualityOperator(const QString& text)
{
    //// if (text == QLatin1String("=="))
    ////     return QStringLiteral("===");

    //// if (text == QLatin1String("!="))
    ////     return QStringLiteral("!==");

    return text;
}

struct RenderEntry
{
    QML_TOKEN_KIND mKind = QML_TOKEN_UNKNOWN;
    QString text;
};

QVector<RenderEntry> buildEntries(
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QVector<int>& sig,
    int fromPos,
    int toPos)
{
    QVector<RenderEntry> entries;

    for (int p = fromPos; p <= toPos && p >= 0 && p < sig.size(); ++p) {
        const QmlToken& token = tokens.at(sig.at(p));

        RenderEntry entry;
        entry.mKind = token.mKind;
        entry.text = strictEqualityOperator(token.text(source));
        entries.append(entry);
    }

    return entries;
}

// 把 entries 渲染为逐 token 的片段(每个片段含可选的前导空格), 供按列宽断行使用.
QStringList renderEntryPieces(const QVector<RenderEntry>& entries)
{
    QStringList pieces;
    QString previousText;
    QString beforePreviousText;
    QML_TOKEN_KIND beforePreviousKind = QML_TOKEN_UNKNOWN;
    QML_TOKEN_KIND previousKind = QML_TOKEN_UNKNOWN;
    bool first = true;
    int pendingQuestions = 0;

    for (const RenderEntry& entry : entries) {
        const QString& text = entry.text;
        bool needSpace = true;

        if (first) {
            needSpace = false;
        } else if (text == QLatin1String(".")
                   || previousText == QLatin1String(".")) {
            needSpace = false;
        } else if (entry.mKind == QML_TOKEN_COLON
                   && pendingQuestions > 0) {
            // 嵌套三目的冒号: 两侧各 1 空格.
            needSpace = true;
        } else if (entry.mKind == QML_TOKEN_COLON) {
            // 属性/对象键冒号贴前.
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
            // 前缀 ++/-- 与操作数之间不留空格.
            needSpace = false;
        } else if (text == QLatin1String("(")
                   || text == QLatin1String("[")) {
            // 函数调用/下标访问贴前; 其余(数组字面量等)留空格.
            needSpace = !(previousKind == QML_TOKEN_IDENTIFIER
                          || previousText == QLatin1String(")")
                          || previousText == QLatin1String("]")
                          || previousText == QLatin1String("!")
                          || previousText == QLatin1String("~"));
        } else if ((text == QLatin1String("++")
                    || text == QLatin1String("--"))
                   && isValueLikeKind(previousKind)) {
            needSpace = false;
        }

        QString piece;

        if (needSpace)
            piece += QLatin1Char(' ');

        piece += text;
        pieces.append(piece);

        if (entry.mKind == QML_TOKEN_OPERATOR
            && text == QLatin1String("?")) {
            ++pendingQuestions;
        } else if (entry.mKind == QML_TOKEN_COLON
                   && pendingQuestions > 0) {
            --pendingQuestions;
        }

        beforePreviousKind = previousKind;
        beforePreviousText = previousText;
        previousText = text;
        previousKind = entry.mKind;
        first = false;
    }

    return pieces;
}

QString renderEntries(const QVector<RenderEntry>& entries)
{
    return renderEntryPieces(entries).join(QString());
}

bool isSplitOperator(const QString& text)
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

bool segmentIsParenthesized(const QVector<RenderEntry>& entries)
{
    if (entries.isEmpty()
        || entries.first().mKind != QML_TOKEN_LEFT_PAREN
        || entries.last().mKind != QML_TOKEN_RIGHT_PAREN) {
        return false;
    }

    int depth = 0;

    for (int i = 0; i < entries.size(); ++i) {
        const QML_TOKEN_KIND kind = entries.at(i).mKind;

        if (kind == QML_TOKEN_LEFT_PAREN)
            ++depth;
        else if (kind == QML_TOKEN_RIGHT_PAREN)
            --depth;

        if (depth == 0 && i < entries.size() - 1)
            return false;
    }

    return depth == 0;
}

bool segmentHasArithmetic(const QVector<RenderEntry>& entries)
{
    int depth = 0;
    QML_TOKEN_KIND previousKind = QML_TOKEN_UNKNOWN;

    for (const RenderEntry& entry : entries) {
        if (entry.mKind == QML_TOKEN_OPERATOR
            && (entry.text == QLatin1String("++")
                || entry.text == QLatin1String("--"))
            && isValueLikeKind(previousKind)) {
            continue;
        }

        if (entry.mKind == QML_TOKEN_LEFT_PAREN
            || entry.mKind == QML_TOKEN_LEFT_BRACKET
            || entry.mKind == QML_TOKEN_LEFT_BRACE) {
            ++depth;
        } else if (entry.mKind == QML_TOKEN_RIGHT_PAREN
                   || entry.mKind == QML_TOKEN_RIGHT_BRACKET
                   || entry.mKind == QML_TOKEN_RIGHT_BRACE) {
            --depth;
        }

        if (depth == 0
            && entry.mKind == QML_TOKEN_OPERATOR
            && isArithmeticOperator(entry.text)
            && isValueLikeKind(previousKind)) {
            return true;
        }

        previousKind = entry.mKind;
    }

    return false;
}

// 在操作数内按顶层比较/逻辑运算符切段,
// 给含顶层算术运算的段包上圆括号; 已整体带括号的段不重复包裹.
QVector<RenderEntry> wrapArithmeticEntries(
    const QVector<RenderEntry>& entries)
{
    // 三目不再插入括号: 计算式段保持原样(取消下面 return 即可恢复).
    return entries;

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
            open.mKind = QML_TOKEN_LEFT_PAREN;
            open.text = QStringLiteral("(");
            result.append(open);
        }

        for (const RenderEntry& entry : segment)
            result.append(entry);

        if (wrap) {
            RenderEntry close;
            close.mKind = QML_TOKEN_RIGHT_PAREN;
            close.text = QStringLiteral(")");
            result.append(close);
        }

        segment.clear();
    };

    for (const RenderEntry& entry : entries) {
        if (entry.mKind == QML_TOKEN_LEFT_PAREN
            || entry.mKind == QML_TOKEN_LEFT_BRACKET
            || entry.mKind == QML_TOKEN_LEFT_BRACE) {
            ++depth;
        } else if (entry.mKind == QML_TOKEN_RIGHT_PAREN
                   || entry.mKind == QML_TOKEN_RIGHT_BRACKET
                   || entry.mKind == QML_TOKEN_RIGHT_BRACE) {
            --depth;
        }

        if (depth == 0
            && entry.mKind == QML_TOKEN_OPERATOR
            && (isSplitOperator(entry.text)
                || entry.text == QLatin1String("?"))) {
            flushSegment();
            result.append(entry);
        } else if (depth == 0 && entry.mKind == QML_TOKEN_COLON) {
            // 嵌套三目的冒号也作为分段边界, 保证各分支内的计算式都能被包裹.
            flushSegment();
            result.append(entry);
        } else {
            segment.append(entry);
        }
    }

    flushSegment();

    return result;
}

// 在 sig 的 [from, to] 区间内找第一个顶层 '?' 及与其配对的 ':'.
bool findTopLevelTernary(
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QVector<int>& sig,
    int from,
    int to,
    int* questionPos,
    int* colonPos)
{
    int depth = 0;
    int question = -1;

    for (int p = from; p <= to && p < sig.size(); ++p) {
        const QmlToken& token = tokens.at(sig.at(p));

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
            question = p;
            break;
        }
    }

    if (question < 0)
        return false;

    if (questionPos)
        *questionPos = question;

    depth = 0;
    int pendingQuestions = 1;
    int colon = -1;

    for (int p = question + 1; p <= to && p < sig.size(); ++p) {
        const QmlToken& token = tokens.at(sig.at(p));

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
            ++pendingQuestions;
        } else if (depth == 0 && token.mKind == QML_TOKEN_COLON) {
            --pendingQuestions;

            if (pendingQuestions == 0) {
                colon = p;
                break;
            }
        }
    }

    if (colon < 0)
        return false;

    if (colonPos)
        *colonPos = colon;

    return true;
}

// 每行最大列宽(含缩进). 超过时在合适断点换行.
constexpr int kMaxColumnWidth = 130;

// 判断 text 从下标 pos 起是否为二元运算符, 返回其长度(0 表示不是).
// 不含 '=' / '=>' / 一元 '!' '~' / '++' '--'.
int binaryOperatorLengthAt(const QString& text, int pos)
{
    static const char* three[] = { "===", "!==" };
    static const char* two[] = { "&&", "||", "??", "==", "!=", "<=", ">=" };
    static const char* one[] = { "+", "-", "*", "/", "%", "<", ">" };

    for (const char* op : three) {
        if (text.mid(pos, 3) == QLatin1String(op))
            return 3;
    }

    for (const char* op : two) {
        if (text.mid(pos, 2) == QLatin1String(op))
            return 2;
    }

    for (const char* op : one) {
        if (text.mid(pos, 1) == QLatin1String(op))
            return 1;
    }

    return 0;
}

// 判断 token 文本是否为"换行续接"运算符(运算符留在上一行行尾).
bool isContinuationOperatorText(const QString& text)
{
    return text == QLatin1String("+")
        || text == QLatin1String("-")
        || text == QLatin1String("*")
        || text == QLatin1String("/")
        || text == QLatin1String("%")
        || text == QLatin1String("&&")
        || text == QLatin1String("||")
        || text == QLatin1String("??")
        || text == QLatin1String("==")
        || text == QLatin1String("!=")
        || text == QLatin1String("===")
        || text == QLatin1String("!==")
        || text == QLatin1String("<")
        || text == QLatin1String(">")
        || text == QLatin1String("<=")
        || text == QLatin1String(">=");
}

// 求一行的"断行头"列: 续行对齐到主表达式起始处(相对于行首文本).
int wrapHeadColumn(const QString& text)
{
    auto starts = [&](const char* s) {
        return text.startsWith(QLatin1String(s));
    };

    if (starts("property ") || starts("readonly property ")) {
        const int colon = text.indexOf(QLatin1Char(':'));

        if (colon >= 0) {
            int head = colon + 1;

            while (head < text.size() && text.at(head) == QLatin1Char(' '))
                ++head;

            return head;
        }
    }

    if (starts("return "))
        return 7;

    static const char* keywords[] = { "if (", "while (", "for (", "switch (", "catch (" };

    for (const char* keyword : keywords) {
        if (starts(keyword))
            return int(qstrlen(keyword));
    }

    if (starts("function ") || starts("signal ")) {
        const int paren = text.indexOf(QLatin1Char('('));

        if (paren >= 0)
            return paren + 1;
    }

    // 顶层 ' = ' 之后的赋值右值.
    int depth = 0;

    for (int i = 0; i + 2 < text.size(); ++i) {
        const QChar c = text.at(i);

        if (c == QLatin1Char('(') || c == QLatin1Char('[')
            || c == QLatin1Char('{')) {
            ++depth;
        } else if (c == QLatin1Char(')') || c == QLatin1Char(']')
                   || c == QLatin1Char('}')) {
            --depth;
        } else if (depth == 0
                   && c == QLatin1Char('=')
                   && text.at(i + 1) == QLatin1Char(' ')
                   && i > 0 && text.at(i - 1) == QLatin1Char(' ')) {
            // 右值若是对单个函数的调用 (ident.ident(...)), 断行头对齐到该函数 '(' 之后.
            int p = i + 2;

            while (p < text.size()
                   && (text.at(p).isLetterOrNumber()
                       || text.at(p) == QLatin1Char('_')
                       || text.at(p) == QLatin1Char('$')
                       || text.at(p) == QLatin1Char('.'))) {
                ++p;
            }

            if (p < text.size() && text.at(p) == QLatin1Char('(')) {
                int callDepth = 0;
                int close = p;
                bool inString = false;
                bool inChar = false;
                bool escaped = false;

                for (; close < text.size(); ++close) {
                    const QChar ch = text.at(close);

                    if (inString) {
                        if (escaped)
                            escaped = false;
                        else if (ch == QLatin1Char('\\'))
                            escaped = true;
                        else if (ch == QLatin1Char('"'))
                            inString = false;

                        continue;
                    }

                    if (inChar) {
                        if (escaped)
                            escaped = false;
                        else if (ch == QLatin1Char('\\'))
                            escaped = true;
                        else if (ch == QLatin1Char('\''))
                            inChar = false;

                        continue;
                    }

                    if (ch == QLatin1Char('"')) {
                        inString = true;
                        continue;
                    }

                    if (ch == QLatin1Char('\'')) {
                        inChar = true;
                        continue;
                    }

                    if (ch == QLatin1Char('(')) {
                        ++callDepth;
                    } else if (ch == QLatin1Char(')')) {
                        --callDepth;

                        if (callDepth == 0)
                            break;
                    }
                }

                int tail = close + 1;

                while (tail < text.size() && text.at(tail) == QLatin1Char(' '))
                    ++tail;

                // 配对 ')' 位于表达式末尾(允许分号): 单个函数调用.
                if (close < text.size()
                    && (tail >= text.size() || text.at(tail) == QLatin1Char(';'))) {
                    return p + 1;
                }
            }

            return i + 2;
        }
    }

    // 函数调用: 第一个 '(' 之后.
    const int paren = text.indexOf(QLatin1Char('('));

    if (paren > 0)
        return paren + 1;

    return 0;
}

// 渲染后的单行超宽时按断点换行. text 不含行首缩进.
// 返回的多行均含完整缩进(首行 indent, 续行对齐到断行头).
QStringList wrapTextLine(const QString& text, const QString& indent)
{
    const int baseIndent = indent.size();

    if (baseIndent + text.size() <= kMaxColumnWidth)
        return QStringList{indent + text};

    // 不拆: 模板字符串 / 行尾注释 / 内联对象(带内容的 '{').
    if (text.contains(QLatin1Char('`')))
        return QStringList{indent + text};

    for (int i = 0; i + 1 < text.size(); ++i) {
        if (text.at(i) == QLatin1Char('/')
            && (text.at(i + 1) == QLatin1Char('/')
                || text.at(i + 1) == QLatin1Char('*'))) {
            return QStringList{indent + text};
        }

        if (text.at(i) == QLatin1Char('{')
            && text.mid(i + 1).trimmed().size() > 1) {
            return QStringList{indent + text};
        }
    }

    const int head = wrapHeadColumn(text);
    const int continuationPrefix = baseIndent + head;

    // 可断行位置(字符下标, 新行从该下标开始).
    QVector<int> breaks;
    bool inString = false;
    bool inChar = false;
    bool escaped = false;
    int depth = 0;

    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);

        if (inString) {
            if (escaped)
                escaped = false;
            else if (c == QLatin1Char('\\'))
                escaped = true;
            else if (c == QLatin1Char('"'))
                inString = false;

            continue;
        }

        if (inChar) {
            if (escaped)
                escaped = false;
            else if (c == QLatin1Char('\\'))
                escaped = true;
            else if (c == QLatin1Char('\''))
                inChar = false;

            continue;
        }

        if (c == QLatin1Char('"')) {
            inString = true;
            continue;
        }

        if (c == QLatin1Char('\'')) {
            inChar = true;
            continue;
        }

        if (c == QLatin1Char('.')) {
            // 点号留在下一行行首. 仅当点号出现在 ')'/']' 之后(真正的链式调用)时才作为断点;
            // 对象.方法( 的首个点号不作为断点, 否则会把方法名单独甩到下一行.
            int p = i - 1;

            while (p >= 0 && text.at(p) == QLatin1Char(' '))
                --p;

            if (p >= 0
                && (text.at(p) == QLatin1Char(')')
                    || text.at(p) == QLatin1Char(']'))) {
                breaks.append(i);
            }

            continue;
        }

        if (c == QLatin1Char(',') || c == QLatin1Char(';')) {
            // 逗号/分号留在上一行行尾.
            int j = i + 1;

            while (j < text.size() && text.at(j) == QLatin1Char(' '))
                ++j;

            breaks.append(j);
            continue;
        }

        if (c == QLatin1Char('(') || c == QLatin1Char('[')
            || c == QLatin1Char('{')) {
            ++depth;
            continue;
        }

        if (c == QLatin1Char(')') || c == QLatin1Char(']')
            || c == QLatin1Char('}')) {
            --depth;
            continue;
        }

        // 二元运算符: 留在上一行行尾.
        const int opLen = binaryOperatorLengthAt(text, i);

        if (opLen > 0) {
            int j = i + opLen;

            while (j < text.size() && text.at(j) == QLatin1Char(' '))
                ++j;

            breaks.append(j);
            i += opLen - 1;
        }
    }

    // 贪心换行: 每行尽量填满, 超过列宽时回退到最近的断点.
    QStringList result;
    int start = 0;

    while (start < text.size()) {
        const int prefix = result.isEmpty() ? baseIndent : continuationPrefix;
        const int budget = kMaxColumnWidth - prefix;

        if (start + budget >= text.size()) {
            result.append(QString(prefix, QLatin1Char(' '))
                          + text.mid(start).trimmed());
            break;
        }

        int cut = -1;
        int fallbackCut = -1;

        for (int b : breaks) {
            if (b > start && b - start <= budget)
                cut = b;
            else if (b - start > budget) {
                if (fallbackCut < 0)
                    fallbackCut = b;

                break;
            }
        }

        if (cut < 0) {
            // 预算内无断点: 若存在更靠后的断点(如超宽字符串后的逗号), 用它换行;
            // 否则整段作为一行.
            if (fallbackCut > start)
                cut = fallbackCut;
            else {
                result.append(QString(prefix, QLatin1Char(' '))
                              + text.mid(start).trimmed());
                break;
            }
        }

        result.append(QString(prefix, QLatin1Char(' '))
                      + text.mid(start, cut - start).trimmed());
        start = cut;

        while (start < text.size() && text.at(start) == QLatin1Char(' '))
            ++start;
    }

    return result;
}

} // namespace

QString QmlFormatEngine::detectNewline(const QString& source) const
{
    if (source.contains(QLatin1String("\r\n")))
        return QStringLiteral("\r\n");

    return QStringLiteral("\n");
}

QString QmlFormatEngine::makeIndent(
    int indentLevel,
    const QmlFormatOptions& options) const
{
    indentLevel = qMax(0, indentLevel);
    const int width = qMax(0, options.mIndentWidth);

    if (options.mUseTabs)
        return QString(indentLevel, QLatin1Char('\t'));

    return QString(indentLevel * width, QLatin1Char(' '));
}

QString QmlFormatEngine::extractLineText(
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QmlUnwrappedLine& line) const
{
    if (line.mFirstToken < 0
        || line.mLastToken < line.mFirstToken
        || line.mLastToken >= tokens.size()) {
        return QString();
    }

    const QmlToken& first = tokens.at(line.mFirstToken);
    const QmlToken& last = tokens.at(line.mLastToken);

    const int start = first.mOffset;
    const int end = last.mOffset + last.mLength;

    if (start < 0 || end < start || end > source.size())
        return QString();

    QString text = source.mid(start, end - start);

    // 只删除逻辑行两端的水平空白.
    // 不使用 trimmed(), 避免修改多行注释中的换行和内容.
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
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QmlUnwrappedLineResult& lineResult,
    const QmlFormatOptions& options,
    const QmlUnwrappedLineResult* contextLines) const
{
    QmlFormatResult result;

    if (source.isEmpty()) {
        result.mFormattedText = source;
        result.mSuccess = true;

        return result;
    }

    const QString newline = detectNewline(source);

    /**
     * --------------------------------------------------
     * 1. 收集文件开头连续的 import 行
     * --------------------------------------------------
     */
    struct ImportEntry
    {
        int block = 0;
        QString text;
    };

    QVector<ImportEntry> importEntries;
    int firstNonImport = 0;

    for (; firstNonImport < lineResult.mLines.size(); ++firstNonImport) {
        const QmlUnwrappedLine& line = lineResult.mLines.at(firstNonImport);

        if (!isImportLine(source, tokens, line))
            break;

        ImportEntry entry;
        entry.block = importBlockIndex(source, tokens, line);
        entry.text = rebuildImportLine(source, tokens, line);
        importEntries.append(entry);
    }

    /**
     * --------------------------------------------------
     * 2. import 分块: 库模块 / C++ 自定义模块 / 项目 QML, 块间空一行
     * --------------------------------------------------
     */
    QString importBlock;

    for (int block = ImportBlockLibrary;
         block <= ImportBlockProjectQml; ++block) {

        QStringList blockLines;

        for (const ImportEntry& entry : importEntries) {
            if (entry.block == block)
                blockLines.append(entry.text);
        }

        if (blockLines.isEmpty())
            continue;

        if (!importBlock.isEmpty())
            importBlock += newline + newline;  // 块间 1 个空行

        importBlock += blockLines.join(newline);
    }

    // 末尾两个空行属于 import 段自身, 即使选区没有正文行也生成.
    if (!importBlock.isEmpty())
        importBlock += newline + newline + newline;

    /**
     * --------------------------------------------------
     * 3. 格式化其余逻辑行(缩进 + 断行, 原逻辑)
     * --------------------------------------------------
     */
    QStringList formattedLines;

    // 按 QML 规范重排正文内的属性声明顺序(稳定排序, 块作为整体).
    QVector<QmlUnwrappedLine> bodyLines;

    for (int i = firstNonImport; i < lineResult.mLines.size(); ++i)
        bodyLines.append(lineResult.mLines.at(i));

    // 三目表达式被手工拆成多行(':' 或 '?' 开头)时先合并回逻辑行,
    // 再由 formatTernaryLine 统一重排.
    bodyLines = mergeTernaryContinuationLines(source, tokens, bodyLines);

    // 通用换行产生的续行(运算符/逗号/点号收尾或续接开头)也合并回逻辑行,
    // 保证二次格式化幂等.
    bodyLines = mergeWrapContinuationLines(source, tokens, bodyLines);

    const QVector<QmlUnwrappedLine> orderedLines =
        reorderLines(source, tokens, bodyLines);

    // 同构单行 Item 的对齐产物仅保存在局部变量，QmlUnwrappedLine 不受影响.
    const HomogeneousItemAlignment alignment =
        buildHomogeneousItemAlignment(source, tokens, orderedLines,
                                      options.mIndentWidth);

    // 上下文(整份文档)中同构单行 Item 的对齐产物: 按行首偏移索引,
    // 只用于选中的行, 不改动选区外的 Item.
    QHash<qint32, QString> contextItemPresets;
    QSet<qint32> contextItemSkips;

    if (contextLines) {
        const HomogeneousItemAlignment contextAlignment =
            buildHomogeneousItemAlignment(source, tokens, contextLines->mLines,
                                          options.mIndentWidth);

        for (int k = 0; k < contextAlignment.mPresetLines.size(); ++k) {
            const int lineIndex = contextAlignment.mPresetLines.at(k);

            if (lineIndex >= 0 && lineIndex < contextLines->mLines.size()) {
                contextItemPresets.insert(
                    contextLines->mLines.at(lineIndex).mStartOffset,
                    contextAlignment.mPresetTexts.at(k));
            }
        }

        for (qint32 lineIndex : contextAlignment.mSkipLines) {
            if (lineIndex >= 0 && lineIndex < contextLines->mLines.size())
                contextItemSkips.insert(contextLines->mLines.at(lineIndex).mStartOffset);
        }
    }

    // 对象字面量元素行的对齐列宽: 从整份文档上下文(选区内外)的连续同构对象行计算,
    // 但只应用到当前选中的行, 不改动选区外的行.
    QHash<qint32, ObjectAlignment> objectAlignments;

    if (contextLines) {
        const auto normalizedObjectLine = [&](const QmlUnwrappedLine& ln,
                                              HomogeneousObjectLine& info) -> bool {
            if (ln.mFirstToken < 0 || ln.mFirstToken >= tokens.size()
                || tokens.at(ln.mFirstToken).mKind != QML_TOKEN_LEFT_BRACE) {
                return false;
            }

            QString text = extractLineText(source, tokens, ln);

            if (text.isEmpty() || text.contains(QLatin1Char('\n')))
                return false;

            text = normalizeBraceLine(source, tokens, ln);

            return parseHomogeneousObjectLine(
                makeIndent(ln.mIndentLevel, options) + text, info);
        };

        const QVector<QmlUnwrappedLine>& context = contextLines->mLines;
        QVector<HomogeneousObjectLine> group;
        QVector<qint32> groupOffsets;
        QStringList groupCommonNames;

        const auto flushGroup = [&]() {
            if (group.size() >= 2) {
                const int commonCount = groupCommonNames.size();
                QVector<int> widths(commonCount, 0);

                for (const HomogeneousObjectLine& item : group) {
                    for (int c = 0; c < commonCount && c < item.fieldTexts.size(); ++c)
                        widths[c] = qMax(widths[c], item.fieldTexts.at(c).size());
                }

                ObjectAlignment align;
                align.widths = widths;
                align.commonCount = commonCount;

                for (qint32 offset : groupOffsets)
                    objectAlignments.insert(offset, align);
            }

            group.clear();
            groupOffsets.clear();
            groupCommonNames.clear();
        };

        for (const QmlUnwrappedLine& ln : context) {
            HomogeneousObjectLine info;

            if (!normalizedObjectLine(ln, info)) {
                flushGroup();
                continue;
            }

            if (!group.isEmpty()
                && !objectFieldNamesCompatible(groupCommonNames, info.fieldNames)) {
                flushGroup();
            }

            if (group.isEmpty())
                groupCommonNames = info.fieldNames;
            else
                groupCommonNames = shorterFieldNames(groupCommonNames, info.fieldNames);

            group.append(info);
            groupOffsets.append(ln.mStartOffset);
        }

        flushGroup();
    }

    // 多行函数调用中以 function 开头的 lambda 参数: 与调用首参对齐,
    // 函数体相对 +indentWidth 缩进, 末尾 '}' 与 ')' 合并为 '})'.
    struct LambdaArgumentContext
    {
        int mBaseLevel = 0;
        int mBaseColumn = 0;
    };

    QVector<LambdaArgumentContext> lambdaContexts;
    int lastClosedLambdaColumn = -1;

    const auto isLambdaArgumentLine = [&](const QmlUnwrappedLine& ln) -> bool {
        if (ln.mFirstToken < 0 || ln.mFirstToken >= tokens.size())
            return false;

        const QmlToken& first = tokens.at(ln.mFirstToken);

        if (first.mKind != QML_TOKEN_IDENTIFIER
            || first.text(source) != QLatin1String("function"))
            return false;

        for (int t = ln.mLastToken; t >= ln.mFirstToken && t >= 0 && t < tokens.size(); --t) {
            const QML_TOKEN_KIND kind = tokens.at(t).mKind;

            if (kind == QML_TOKEN_NEWLINE || kind == QML_TOKEN_COMMENT)
                continue;

            return kind == QML_TOKEN_LEFT_BRACE;
        }

        return false;
    };

    const auto isClosingBraceOnlyLine = [&](const QmlUnwrappedLine& ln) -> bool {
        if (ln.mFirstToken < 0 || ln.mFirstToken >= tokens.size())
            return false;

        bool sawBrace = false;
        bool sawCommaAfterBrace = false;

        for (int t = ln.mFirstToken; t <= ln.mLastToken && t < tokens.size(); ++t) {
            const QML_TOKEN_KIND kind = tokens.at(t).mKind;

            if (kind == QML_TOKEN_NEWLINE || kind == QML_TOKEN_COMMENT)
                continue;

            if (sawBrace) {
                // 闭合花括号后允许单个逗号(如 lambda 参数结束的 '},').
                if (kind == QML_TOKEN_COMMA && !sawCommaAfterBrace) {
                    sawCommaAfterBrace = true;
                    continue;
                }

                return false;
            }

            if (kind != QML_TOKEN_RIGHT_BRACE)
                return false;

            sawBrace = true;
        }

        return sawBrace;
    };

    const auto rightParensOnlyText = [&](const QmlUnwrappedLine& ln, QString& out) -> bool {
        out.clear();

        if (ln.mFirstToken < 0 || ln.mFirstToken >= tokens.size())
            return false;

        for (int t = ln.mFirstToken; t <= ln.mLastToken && t < tokens.size(); ++t) {
            const QmlToken& token = tokens.at(t);

            if (token.mKind == QML_TOKEN_NEWLINE || token.mKind == QML_TOKEN_COMMENT)
                continue;

            if (token.mKind != QML_TOKEN_RIGHT_PAREN)
                return false;

            out += token.text(source);
        }

        return !out.isEmpty();
    };

    const auto findOpenParenColumn = [&]() -> int {
        int balance = 0;

        for (int li = formattedLines.size() - 1; li >= 0; --li) {
            const QString& text = formattedLines.at(li);

            if (text.trimmed().isEmpty())
                continue;

            QVector<int> parenPositions;
            bool inString = false;
            QChar quote;
            bool escaped = false;

            for (int p = 0; p < text.size(); ++p) {
                const QChar ch = text.at(p);

                if (inString) {
                    if (escaped)
                        escaped = false;
                    else if (ch == QLatin1Char('\\'))
                        escaped = true;
                    else if (ch == quote)
                        inString = false;

                    continue;
                }

                if (ch == QLatin1Char('"') || ch == QLatin1Char('\'')
                    || ch == QLatin1Char('`')) {
                    inString = true;
                    quote = ch;
                    continue;
                }

                if (ch == QLatin1Char('/') && p + 1 < text.size()
                    && text.at(p + 1) == QLatin1Char('/'))
                    break;

                if (ch == QLatin1Char('(') || ch == QLatin1Char(')'))
                    parenPositions.append(p);
            }

            for (int k = parenPositions.size() - 1; k >= 0; --k) {
                const int pos = parenPositions.at(k);

                if (text.at(pos) == QLatin1Char(')')) {
                    ++balance;
                } else if (balance > 0) {
                    --balance;
                } else {
                    return pos + 1;
                }
            }
        }

        return -1;
    };

    // 基于完整文档上下文预计算 lambda 相关行的对齐列(按行首偏移索引),
    // 使选中任意一行(函数体/闭合行)都能拿到与调用首参一致的对齐列,
    // 既不依赖选区内渲染顺序, 也不改动选区外的行.
    QHash<qint32, int> lambdaAlignColumns;
    QSet<qint32> lambdaCloseLines;

    if (contextLines) {
        const QVector<QmlUnwrappedLine>& ctxLines = contextLines->mLines;
        int bracketDepth = 0;

        for (int k = 0; k < ctxLines.size(); ++k) {
            const QmlUnwrappedLine& ctxLine = ctxLines.at(k);

            int sourceColumn = 0;

            for (int p = ctxLine.mStartOffset - 1;
                 p >= 0 && source.at(p) != QLatin1Char('\n'); --p) {
                if (source.at(p) != QLatin1Char(' ')
                    && source.at(p) != QLatin1Char('\t')) {
                    break;
                }

                ++sourceColumn;
            }

            // 处于未闭合圆括号内的行(跨行函数调用的参数/函数体/闭合行),
            // 其源码缩进已按调用首参列对齐, 直接沿用可保证幂等与选中任意行一致.
            if (bracketDepth > 0) {
                lambdaAlignColumns.insert(ctxLine.mStartOffset, sourceColumn);
            }

            // 统计本行圆括号/方括号的净变化(忽略字符串与注释).
            bool inString = false;
            QChar quote;
            bool escaped = false;

            for (int t = ctxLine.mFirstToken;
                 t <= ctxLine.mLastToken && t < tokens.size(); ++t) {
                const QmlToken& token = tokens.at(t);

                if (token.mKind == QML_TOKEN_COMMENT)
                    continue;

                const QString text = token.text(source);

                for (int c = 0; c < text.size(); ++c) {
                    const QChar ch = text.at(c);

                    if (inString) {
                        if (escaped)
                            escaped = false;
                        else if (ch == QLatin1Char('\\'))
                            escaped = true;
                        else if (ch == quote)
                            inString = false;

                        continue;
                    }

                    if (ch == QLatin1Char('"') || ch == QLatin1Char('\'')
                        || ch == QLatin1Char('`')) {
                        inString = true;
                        quote = ch;
                        continue;
                    }

                    if (ch == QLatin1Char('(') || ch == QLatin1Char('['))
                        ++bracketDepth;
                    else if (ch == QLatin1Char(')') || ch == QLatin1Char(']'))
                        bracketDepth = qMax(0, bracketDepth - 1);
                }
            }

            // 闭合行(如 '})' 或 '},' 结尾)标记其下一行纯 ')' 需要合并.
            if (isClosingBraceOnlyLine(ctxLine) && k + 1 < ctxLines.size()) {
                QString parensText;

                if (rightParensOnlyText(ctxLines.at(k + 1), parensText))
                    lambdaCloseLines.insert(ctxLine.mStartOffset);
            }
        }
    }

    for (int i = 0; i < orderedLines.size(); ++i) {
        const QmlUnwrappedLine& line = orderedLines.at(i);

        if (contextLines) {
            if (contextItemSkips.contains(line.mStartOffset))
                continue;

            const auto presetIt = contextItemPresets.constFind(line.mStartOffset);

            if (presetIt != contextItemPresets.constEnd()) {
                formattedLines.append(presetIt.value());
                continue;
            }
        } else {
            if (alignment.mSkipLines.contains(i))
                continue;

            const int presetIndex = alignment.mPresetLines.indexOf(i);

            if (presetIndex >= 0) {
                formattedLines.append(alignment.mPresetTexts.at(presetIndex));
                continue;
            }
        }

        QString lineText =
            extractLineText(source, tokens, line);

        if (lineText.isEmpty())
            continue;

        // 紧跟 lambda 结束 '}' 的 ')' 行合并为 '})'.
        if (lastClosedLambdaColumn >= 0) {
            QString parensText;

            if (rightParensOnlyText(line, parensText)
                && !formattedLines.isEmpty()
                && formattedLines.last().trimmed() == QLatin1String("}")) {
                formattedLines.last() += parensText;
                lastClosedLambdaColumn = -1;
                continue;
            }

            lastClosedLambdaColumn = -1;
        }

        // 独立的 // 注释若与上一个逻辑行处于同一物理行(典型: '{' 后的
        // flushLine 把 "Item {  // 注释" 拆成两行), 应作为行尾注释并回上一行.
        if (i > 0
            && !formattedLines.isEmpty()
            && !formattedLines.last().isEmpty()
            && line.mFirstToken >= 0
            && line.mFirstToken < tokens.size()
            && tokens.at(line.mFirstToken).mKind == QML_TOKEN_COMMENT
            && lineText.startsWith(QLatin1String("//"))) {
            const QmlUnwrappedLine& prevLine = orderedLines.at(i - 1);

            if (prevLine.mEndOffset <= line.mStartOffset
                && !source.mid(prevLine.mEndOffset,
                               line.mStartOffset - prevLine.mEndOffset)
                        .contains(QLatin1Char('\n'))) {
                formattedLines.last() += QLatin1String("  ")
                    + normalizeCommentText(lineText);
                continue;
            }
        }

        // 属性绑定行的第一个冒号 token 下标; 非属性绑定行为 -1.
        const int colonIndex =
            propertyColonIndex(source, tokens, line);

        // 判断当前逻辑行是否以 else, catch, finally 开始.
        bool isContinuation = false;

        if (line.mFirstToken >= 0
            && line.mFirstToken < tokens.size()) {
            const QmlToken& firstToken = tokens.at(line.mFirstToken);

            if (firstToken.mKind == QML_TOKEN_IDENTIFIER) {
                const QString firstText = firstToken.text(source);

                isContinuation =
                    firstText == QLatin1String("else")
                    || firstText == QLatin1String("catch")
                    || firstText == QLatin1String("finally");
            }
        }

        // 如果上一行以 } 结束, 则合并到上一行.
        if (isContinuation
            && !formattedLines.isEmpty()
            && formattedLines.last().endsWith(QLatin1Char('}'))) {
            // else/catch/finally 无花括号: 展开为带 {} 的块.
            bool hasBrace = false;
            for (int t = line.mFirstToken;
                 t <= line.mLastToken && t < tokens.size(); ++t) {

                if (tokens.at(t).mKind == QML_TOKEN_LEFT_BRACE) {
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
                        makeIndent(line.mIndentLevel + 1, options);
                    formattedLines.append(inner + rest);
                }

                formattedLines.append(
                    makeIndent(line.mIndentLevel, options)
                    + QLatin1String("}"));
            } else {
                // 带 '{' 的续行: 先按标点/运算符规则规范化再拼接.
                const QString normalized =
                    colonIndex >= 0
                        ? rebuildPropertyLine(source, tokens, line)
                        : normalizeBraceLine(source, tokens, line);
                formattedLines.last() +=
                    QLatin1Char(' ') + normalized;
            }

            continue;
        }

        // 属性绑定行: token 间固定 1 空格, 冒号贴属性名, 冒号后 1 空格, 行末去分号.
        if (colonIndex >= 0) {
            lineText = rebuildPropertyLine(source, tokens, line);
        } else {
            bool hasBrace = false;
            for (int t = line.mFirstToken;
                 t <= line.mLastToken && t < tokens.size(); ++t) {
                if (tokens.at(t).mKind == QML_TOKEN_LEFT_BRACE) {
                    hasBrace = true;
                    break;
                }
            }

            if (hasBrace) {
                // 带 '{' 的行: 规范化 '{' 左边 1 格空格, 括号贴附.
                lineText = normalizeBraceLine(source, tokens, line);
            } else {
                // 普通语句行: 运算符两侧固定 1 空格.
                lineText = normalizeOperators(source, tokens, line);
            }
        }

        QString indent = makeIndent(line.mIndentLevel, options);

        // 用上下文预计算的对齐列覆盖 lambda 相关行的缩进;
        // 未预计算到时(如无上下文)回退到 findOpenParenColumn 的旧逻辑.
        const auto lambdaColumnIt = lambdaAlignColumns.constFind(line.mStartOffset);

        if (lambdaColumnIt != lambdaAlignColumns.constEnd()) {
            indent = QString(lambdaColumnIt.value(), QLatin1Char(' '));

            if (lambdaCloseLines.contains(line.mStartOffset))
                lastClosedLambdaColumn = lambdaColumnIt.value();
        } else if (contextLines == nullptr && isLambdaArgumentLine(line)) {
            const int column = findOpenParenColumn();

            if (column > 0) {
                LambdaArgumentContext context;
                context.mBaseLevel = line.mIndentLevel;
                context.mBaseColumn = column;
                lambdaContexts.append(context);
                indent = QString(column, QLatin1Char(' '));
            }
        } else if (contextLines == nullptr && !lambdaContexts.isEmpty()) {
            const LambdaArgumentContext& context = lambdaContexts.last();

            if (line.mIndentLevel > context.mBaseLevel) {
                indent = QString(context.mBaseColumn
                                 + (line.mIndentLevel - context.mBaseLevel)
                                       * options.mIndentWidth,
                                 QLatin1Char(' '));
            } else if (line.mIndentLevel == context.mBaseLevel
                       && isClosingBraceOnlyLine(line)) {
                indent = QString(context.mBaseColumn, QLatin1Char(' '));
                lastClosedLambdaColumn = context.mBaseColumn;
                lambdaContexts.removeLast();
            }
        }

        /**
         * 行首注释与上方代码之间固定空一行(代码块首行除外):
         * 当前逻辑行是独立注释行, 上一输出行是代码(非空, 非 '{')时补空行.
         * 若注释是块内第一行(上一逻辑行是 '{'), 则不补.
         */
        const bool currentIsStandaloneComment =
            line.mFirstToken >= 0
            && line.mFirstToken < tokens.size()
            && tokens.at(line.mFirstToken).mKind == QML_TOKEN_COMMENT;

        const bool prevIsComment =
            i > 0
            && orderedLines.at(i - 1).mFirstToken >= 0
            && orderedLines.at(i - 1).mFirstToken < tokens.size()
            && tokens.at(orderedLines.at(i - 1).mFirstToken).mKind
                   == QML_TOKEN_COMMENT;

        if (currentIsStandaloneComment
            && !prevIsComment
            && i > 0
            && !formattedLines.isEmpty()) {
            const QmlUnwrappedLine& prevLine = orderedLines.at(i - 1);
            // 上一逻辑行的最后一个有效 token 是 '{'(如 "Item {"),
            // 说明注释是块内第一行, 不加空行.
            bool prevEndsWithBrace = false;

            for (int t = prevLine.mLastToken;
                 t >= prevLine.mFirstToken && t >= 0; --t) {
                if (t >= tokens.size())
                    continue;

                const QML_TOKEN_KIND kind = tokens.at(t).mKind;

                if (kind == QML_TOKEN_NEWLINE
                    || kind == QML_TOKEN_COMMENT) {
                    continue;
                }

                prevEndsWithBrace = (kind == QML_TOKEN_LEFT_BRACE);
                break;
            }

            const QString& lastOut = formattedLines.last();

            // 块首(上一逻辑行以 '{' 结束)不加空行.
            if (!prevEndsWithBrace
                && !lastOut.trimmed().isEmpty()
                && lastOut.trimmed() != QLatin1String("{")
                && lastOut.trimmed() != QLatin1String("}")) {
                formattedLines.append(QString());
            }
        }

        // 信号处理器(onXxx / Component.onXxx)与普通属性之间空一行.
        if (isHandlerLine(source, tokens, line)
            && !formattedLines.isEmpty()) {
            const QString& prev = formattedLines.last();

            if (!prev.trimmed().isEmpty()
                && prev.trimmed() != QLatin1String("{")
                && prev.trimmed() != QLatin1String("}")) {
                formattedLines.append(QString());
            }
        }

        // 块之间空一行: Item 声明或函数声明前, 若上一输出行是块结束的 '}',
        // 则插入一个空行. 放在遍历循环内, 全选与局部选区都生效.
        const bool startsNewBlock =
            isItemDeclaration(source, tokens, line)
            || isFunctionDeclaration(source, tokens, line);

        // 上一逻辑行是信号处理器(可能是已折叠成单行的 handler)时,
        // 与下方新块之间也要空一行, 保证二次格式化结果稳定.
        const bool previousLineWasHandler =
            i > 0
            && isHandlerLine(source, tokens, orderedLines.at(i - 1));

        if (startsNewBlock
            && !formattedLines.isEmpty()
            && (formattedLines.last().trimmed() == QLatin1String("}")
                || previousLineWasHandler)) {
            formattedLines.append(QString());
        }

        // 保留源码中相邻逻辑行之间已有的空行.
        // 空行不产生逻辑行, 需按源码偏移补回, 避免选区格式化后空行丢失.
        if (i > 0
            && !formattedLines.isEmpty()
            && !formattedLines.last().isEmpty()) {
            const QmlUnwrappedLine& prevLine = orderedLines.at(i - 1);

            if (prevLine.mEndOffset >= 0
                && prevLine.mEndOffset <= line.mStartOffset
                && line.mStartOffset <= source.size()) {
                int newlineCount = 0;

                for (int p = prevLine.mEndOffset;
                     p < line.mStartOffset; ++p) {
                    if (source.at(p) == QLatin1Char('\n'))
                        ++newlineCount;
                }

                if (newlineCount >= 2)
                    formattedLines.append(QString());
            }
        }

        // if/for/while 单行无花括号: 展开为带 {} 的多行.
        if (isBracelessControlLine(source, tokens, line)) {
            formattedLines.append(
                expandControlLine(lineText, indent, options));
        } else {
            // 对象字面量元素行: 有上下文列宽时按同构组的列宽对齐(仅改选中行).
            QString alignedObjectLine;
            const ObjectAlignment objectAlign =
                objectAlignments.value(line.mStartOffset);

            if (objectAlign.commonCount > 0) {
                HomogeneousObjectLine info;

                if (parseHomogeneousObjectLine(indent + lineText, info)
                    && info.fieldTexts.size() >= objectAlign.commonCount) {
                    alignedObjectLine = alignedObjectLineText(
                        info, objectAlign.widths, objectAlign.commonCount);
                }
            }

            if (!alignedObjectLine.isEmpty()) {
                formattedLines.append(alignedObjectLine);
            } else {
                // 三目表达式: 统一处理 '?' / ':' 的对齐, 断行与计算式括号.
                const QStringList ternaryLines =
                    formatTernaryLine(source, tokens, line, options);

                if (!ternaryLines.isEmpty()) {
                    for (const QString& ternaryLine : ternaryLines)
                        formattedLines.append(ternaryLine);
                } else {
                    // 通用按列宽换行: 超宽时在合适断点拆行.
                    for (const QString& wrappedLine : wrapTextLine(lineText, indent))
                        formattedLines.append(wrappedLine);
                }
            }
        }

        // id 属性行后确保空一行(空行不产生逻辑行, 直接补空条目).
        const bool isIdLine =
            colonIndex >= 0
            && line.mFirstToken >= 0
            && tokens.at(line.mFirstToken).mKind == QML_TOKEN_IDENTIFIER
            && tokens.at(line.mFirstToken).text(source) == QLatin1String("id");

        // 下一逻辑行是独占 '}' 时说明 id 是块内最后一项, 空行会落到 '}' 前面.
        bool nextIsCloseBrace = false;

        if (i + 1 < orderedLines.size()) {
            const QmlUnwrappedLine& nextLine = orderedLines.at(i + 1);

            nextIsCloseBrace =
                nextLine.mFirstToken >= 0
                && nextLine.mFirstToken == nextLine.mLastToken
                && nextLine.mFirstToken < tokens.size()
                && tokens.at(nextLine.mFirstToken).mKind
                       == QML_TOKEN_RIGHT_BRACE;
        }

        // 仅当下方还有实质代码行时补空行, join 后 id 行下恰好一个空行;
        // 原空行由 qmlformat.cpp 的 rangeEnd 延伸纳入替换后被覆盖, 不会叠加.
        if (isIdLine && i + 1 < orderedLines.size() && !nextIsCloseBrace)
            formattedLines.append(QString());

        // 最后一个 property 声明与下方代码之间空一行.
        const bool isPropertyLine =
            propertyOrder(source, tokens, line) == 1;

        if (isPropertyLine && i + 1 < orderedLines.size()) {
            const int nextOrder =
                propertyOrder(source, tokens, orderedLines.at(i + 1));

            if (nextOrder > 1)
                formattedLines.append(QString());
        }
    }

    // 无上下文时(整段独立格式化), 连续同构对象元素行按字段列宽对齐;
    // 有上下文时已在逐行渲染时按上下文列宽对齐(仅改选中行).
    if (!contextLines)
        alignHomogeneousObjectLines(formattedLines);

    // 单行 body 的信号处理器去掉花括号, body 直接跟在 ':' 后.
    collapseSingleLineHandlers(formattedLines);

    // 注释统一规范: 3 种格式, 正文固定 1 空格, 行尾 2 空格,
    // 连续 3 行及以上行注释转块注释并置于代码行行首.
    hoistTrailingBlockComments(formattedLines);
    normalizeStandaloneComments(formattedLines, options);

    /**
     * --------------------------------------------------
     * 4. 拼接: import 段(含末尾两空行)+ 正文
     * --------------------------------------------------
     */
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

    result.mFormattedText = output;

    // 保留原文件末尾是否存在换行符.
    const bool hasTrailingNewline =
        source.endsWith(QLatin1Char('\n'))
        || source.endsWith(QLatin1Char('\r'));

    if (hasTrailingNewline
        && !result.mFormattedText.endsWith(newline)) {
        result.mFormattedText += newline;
    }

    result.mSuccess = true;

    return result;
}

bool QmlFormatEngine::isImportLine(
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QmlUnwrappedLine& line) const
{
    if (line.mFirstToken < 0 || line.mFirstToken >= tokens.size())
        return false;

    const QmlToken& first = tokens.at(line.mFirstToken);

    return first.mKind == QML_TOKEN_IDENTIFIER
        && first.text(source) == QLatin1String("import");
}

int QmlFormatEngine::propertyColonIndex(
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QmlUnwrappedLine& line) const
{
    if (line.mFirstToken < 0 || line.mFirstToken >= tokens.size())
        return -1;

    // 首 token 必须是标识符(属性名, 允许后续点链).
    if (tokens.at(line.mFirstToken).mKind != QML_TOKEN_IDENTIFIER)
        return -1;

    for (int i = line.mFirstToken + 1;
         i <= line.mLastToken && i < tokens.size(); ++i) {

        const QmlToken& token = tokens.at(i);

        switch (token.mKind) {
        case QML_TOKEN_IDENTIFIER:
        case QML_TOKEN_DOT:
            continue;

        case QML_TOKEN_COLON:
            return i;

        default:
            return -1;
        }
    }

    return -1;
}

bool QmlFormatEngine::isItemDeclaration(
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QmlUnwrappedLine& line) const
{
    if (line.mFirstToken < 0 || line.mFirstToken >= tokens.size())
        return false;

    const QmlToken& first = tokens.at(line.mFirstToken);

    if (first.mKind != QML_TOKEN_IDENTIFIER)
        return false;

    const QString name = first.text(source);

    if (name.isEmpty() || !name.at(0).isUpper())
        return false;

    // 排除属性绑定与处理器: Component.onCompleted / Xxx.onYyy: 不是 Item 声明;
    // Item 声明行必须带 '{', 排除 UpgradeService.upgradeParamsExit0()
    // 这类大写开头的单例调用.
    bool hasBrace = false;

    for (int i = line.mFirstToken + 1;
         i <= line.mLastToken && i < tokens.size(); ++i) {

        const QML_TOKEN_KIND kind = tokens.at(i).mKind;

        if (kind == QML_TOKEN_COLON || kind == QML_TOKEN_DOT)
            return false;

        if (kind == QML_TOKEN_LEFT_BRACE)
            hasBrace = true;
    }

    return hasBrace;
}

bool QmlFormatEngine::isFunctionDeclaration(
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QmlUnwrappedLine& line) const
{
    if (line.mFirstToken < 0 || line.mFirstToken >= tokens.size())
        return false;

    const QmlToken& first = tokens.at(line.mFirstToken);

    return first.mKind == QML_TOKEN_IDENTIFIER
        && first.text(source) == QLatin1String("function");
}

bool QmlFormatEngine::isHandlerLine(
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QmlUnwrappedLine& line) const
{
    if (line.mFirstToken < 0 || line.mFirstToken >= tokens.size())
        return false;

    const QmlToken& first = tokens.at(line.mFirstToken);

    if (first.mKind != QML_TOKEN_IDENTIFIER)
        return false;

    const QString name = first.text(source);

    // Component.onCompleted / onXxxChanged 等信号处理器行.
    if (name == QLatin1String("Component"))
        return true;

    return name.startsWith(QLatin1String("on"))
        && name.size() > 2
        && name.at(2).isUpper();
}

int QmlFormatEngine::propertyOrder(
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QmlUnwrappedLine& line) const
{
    if (line.mFirstToken < 0 || line.mFirstToken >= tokens.size())
        return 3;

    const QmlToken& first = tokens.at(line.mFirstToken);

    if (first.mKind != QML_TOKEN_IDENTIFIER)
        return 3;

    const QString name = first.text(source);

    if (name == QLatin1String("id"))
        return 0;

    if (name == QLatin1String("property"))
        return 1;

    if (name == QLatin1String("readonly")) {
        for (int i = line.mFirstToken + 1;
             i <= line.mLastToken && i < tokens.size(); ++i) {

            if (tokens.at(i).mKind == QML_TOKEN_IDENTIFIER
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
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QmlUnwrappedLine& line) const
{
    if (line.mFirstToken < 0 || line.mFirstToken >= tokens.size())
        return false;

    const QmlToken& first = tokens.at(line.mFirstToken);

    if (first.mKind != QML_TOKEN_IDENTIFIER)
        return false;

    const QString name = first.text(source);

    if (name != QLatin1String("if")
        && name != QLatin1String("for")
        && name != QLatin1String("while")
        && name != QLatin1String("else")) {
        return false;
    }

    // 已有 '{' 的不处理.
    for (int i = line.mFirstToken;
         i <= line.mLastToken && i < tokens.size(); ++i) {

        if (tokens.at(i).mKind == QML_TOKEN_LEFT_BRACE)
            return false;
    }

    // else if (...) 语句保持单行, 交给后续 if 处理.
    const QmlToken& second = tokens.at(line.mFirstToken + 1 <= line.mLastToken
                                           ? line.mFirstToken + 1
                                           : line.mFirstToken);

    if (name == QLatin1String("else")
        && second.mKind == QML_TOKEN_IDENTIFIER
        && second.text(source) == QLatin1String("if")) {
        return false;
    }

    return true;
}

QStringList QmlFormatEngine::expandControlLine(
    const QString& lineText,
    const QString& indent,
    const QmlFormatOptions& options) const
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

    // 控制头超宽时按列宽换行, 花括号跟在最后一行.
    const QStringList headLines = wrapTextLine(head, indent);

    for (int i = 0; i < headLines.size(); ++i) {
        if (i == headLines.size() - 1)
            result.append(headLines.at(i) + QLatin1String(" {"));
        else
            result.append(headLines.at(i));
    }

    if (!body.isEmpty())
        result.append(innerIndent + body);

    result.append(indent + QLatin1String("}"));

    return result;
}

QString QmlFormatEngine::normalizeCommentPunctuation(
    const QString& text) const
{
    QString result = text;

    // 常见中文标点映射到英文半角.
    struct PunctPair
    {
        QChar source;
        QChar target;
    };

    static const PunctPair pairs[] = {
        { QChar(0xFF0C), QLatin1Char(',') },  // ，
        { QChar(0x3002), QLatin1Char('.') },  // 。
        { QChar(0xFF1A), QLatin1Char(':') },  // ：
        { QChar(0xFF1B), QLatin1Char(';') },  // ；
        { QChar(0xFF01), QLatin1Char('!') },  // ！
        { QChar(0xFF1F), QLatin1Char('?') },  // ？
        { QChar(0xFF08), QLatin1Char('(') },  // （
        { QChar(0xFF09), QLatin1Char(')') },  // ）
        { QChar(0x3010), QLatin1Char('[') },  // 【
        { QChar(0x3011), QLatin1Char(']') },  // 】
        { QChar(0x3001), QLatin1Char(',') },  // 、
        { QChar(0xFF0D), QLatin1Char('-') },  // －
        { QChar(0xFF05), QLatin1Char('%') },  // ％
        { QChar(0xFF03), QLatin1Char('#') },  // ＃
        { QChar(0xFF0B), QLatin1Char('+') },  // ＋
        { QChar(0xFF1D), QLatin1Char('=') },  // ＝
        { QChar(0xFF0F), QLatin1Char('/') },  // ／
        { QChar(0xFF5C), QLatin1Char('|') }  // ｜
    };

    for (const PunctPair& pair : pairs)
        result.replace(pair.source, pair.target);

    // 中文引号成对映射到英文引号.
    result.replace(QChar(0x201C), QLatin1Char('"'));  // “
    result.replace(QChar(0x201D), QLatin1Char('"'));  // ”
    result.replace(QChar(0x2018), QLatin1Char('\'')); // ‘
    result.replace(QChar(0x2019), QLatin1Char('\'')); // ’

    return result;
}

QString QmlFormatEngine::normalizeCommentText(const QString& text) const
{
    // 行尾注释只允许格式 1(// 正文): 去掉全部前导 '/', 固定 1 空格接正文.
    QString body = text;
    while (body.startsWith(QLatin1Char('/')))
        body.remove(0, 1);

    return QLatin1String("// ")
        + normalizeCommentPunctuation(body.trimmed());
}

QString QmlFormatEngine::normalizeBlockSegment(
    const QString& segment,
    int markerLength) const
{
    const QString marker = segment.left(markerLength);
    QString content = segment.mid(markerLength).trimmed();

    // 只有本段本身就带闭合 '*/' 时才算单行块注释; 多行块注释的 '*/'
    // 在后面的段里, 此处不能补 "]*/", 否则会凭空多出一个结束符.
    const bool closed = content.endsWith(QLatin1String("*/"));

    if (closed)
        content = content.chopped(2).trimmed();

    content = normalizeCommentPunctuation(content);

    QString result = marker;

    if (!content.isEmpty())
        result += QLatin1Char(' ') + content;

    if (closed)
        result += QLatin1String(" */");

    return result;
}

QString QmlFormatEngine::normalizeBlockComment(const QString& text) const
{
    // 按换行拆段, 逐段规范; 后续段保留其原始前导空白.
    QStringList segments = text.split(QLatin1Char('\n'));
    bool first = true;

    for (int i = 0; i < segments.size(); ++i) {
        QString segment = segments.at(i);

        while (segment.endsWith(QLatin1Char('\r')))
            segment.chop(1);

        const int indent = segment.size() - segment.trimmed().size();
        const QString lead = segment.left(indent);
        const QString body = segment.mid(indent).trimmed();
        QString normalized;

        if (first && body.startsWith(QLatin1String("/**"))) {
            normalized = normalizeBlockSegment(body, 3);
        } else if (first && body.startsWith(QLatin1String("/*"))) {
            // 统一为 /** 格式; 仅当本段自带闭合 '*/' 时才补结束符.
            QString content = body.mid(2).trimmed();
            const bool closed = content.endsWith(QLatin1String("*/"));

            if (closed)
                content = content.chopped(2).trimmed();

            content = normalizeCommentPunctuation(content);
            normalized = QLatin1String("/**") + (content.isEmpty() ? QString() : QLatin1String(" ") + content);

            if (closed)
                normalized += QLatin1String(" */");
        } else if (body.startsWith(QLatin1String("*/"))) {
            normalized = QLatin1String("*/");
        } else if (body.startsWith(QLatin1Char('*'))) {
            const QString content = normalizeCommentPunctuation(
                body.mid(1).trimmed());

            normalized = content.isEmpty()
                ? QString(QLatin1String("*"))
                : QLatin1String("* ") + content;
        } else {
            normalized = normalizeCommentPunctuation(body);
        }

        segments[i] = lead + normalized;
        first = false;
    }

    return segments.join(QLatin1Char('\n'));
}

void QmlFormatEngine::hoistTrailingBlockComments(QStringList& lines) const
{
    // 块注释只有 /** ... */ 一种格式, 且必须置于代码行行首(上方).
    // 这里找出 "代码  /* ... */" 形式(含跨行的块注释), 转换为 /** ... */
    // 并提升到代码行上方.
    QStringList result;

    for (int i = 0; i < lines.size(); ++i) {
        const QString line = lines.at(i);

        // 独立块注释(行首即 /*)交给 normalizeStandaloneComments 的 Pass 1b
        // 整体处理; 此处若先按 \n 拆开会破坏多行块的结构, 导致 '*/' 残留.
        if (line.trimmed().startsWith(QLatin1String("/*"))) {
            result.append(line);
            continue;
        }

        const QStringList parts = line.split(QLatin1Char('\n'));
        const int indent = line.size() - line.trimmed().size();
        const QString pad(indent, QLatin1Char(' '));

        int cursor = 0;

        while (cursor < parts.size()) {
            const QString part = parts.at(cursor);
            const int open = part.indexOf(QLatin1String("/*"));

            // 仅提升行尾块注释: 注释起始前有非注释代码.
            // 独立的 /** ... */ 文档注释(前面无代码)不会被提升.
            const bool trailing =
                open >= 0
                && !part.left(open).trimmed().isEmpty()
                && !part.left(open).trimmed().startsWith(QLatin1String("//"));

            if (!trailing) {
                result.append(part);
                ++cursor;
                continue;
            }

            const QString codeBefore = part.left(open).trimmed();
            QStringList body;
            int closePos = -1;
            int p = cursor;
            QString closeLineRaw;
            int closeLineOffset = 0;

            for (; p < parts.size(); ++p) {
                QString seg = parts.at(p);
                int offset = 0;

                if (p == cursor) {
                    // 跳过 /** 或 /*, 两者正文起点不同.
                    const int skip =
                        part.mid(open).startsWith(QLatin1String("/**")) ? 3 : 2;
                    offset = open + skip;
                } else {
                    offset = seg.size() - seg.trimmed().size();
                }

                closePos = seg.indexOf(QLatin1String("*/"), offset);

                if (closePos >= 0)
                    seg = seg.left(closePos);

                seg = seg.mid(offset).trimmed();
                body.append(normalizeCommentPunctuation(seg));

                if (parts.at(p).contains(QLatin1String("*/"))) {
                    closeLineRaw = parts.at(p);
                    closeLineOffset = closeLineRaw.indexOf(QLatin1String("*/")) + 2;
                    break;
                }
            }

            const QString codeAfter =
                !closeLineRaw.isEmpty() && closeLineOffset < closeLineRaw.size()
                    ? closeLineRaw.mid(closeLineOffset).trimmed()
                    : QString();

            // 注释置于代码行上方, 先输出为 // 行; 连续 3 行及以上时
            // normalizeStandaloneComments 的 Pass 2 会合并为 /** */ 块注释.
            for (const QString& text : body) {
                if (!text.isEmpty())
                    result.append(pad + QLatin1String("// ") + text);
            }

            QString codeLine = codeBefore;

            if (!codeAfter.isEmpty())
                codeLine += QLatin1String(" ") + codeAfter;

            result.append(pad + codeLine);
            cursor = p + 1;
        }
    }

    lines = result;
}

void QmlFormatEngine::normalizeStandaloneComments(
    QStringList& lines,
    const QmlFormatOptions& options) const
{
    Q_UNUSED(options)

    const auto indentOf = [](const QString& line) {
        int n = 0;
        while (n < line.size()
               && (line.at(n) == QLatin1Char(' ')
                   || line.at(n) == QLatin1Char('\t'))) {
            ++n;
        }

        return n;
    };

    // Pass 1: 独立注释行与块注释各段的符号和正文之间固定 1 空格.
    for (int i = 0; i < lines.size(); ++i) {
        const int indent = indentOf(lines.at(i));
        const QString body = lines.at(i).mid(indent);

        if (body.startsWith(QLatin1String("////"))) {
            const QString text =
                normalizeCommentPunctuation(body.mid(4).trimmed());

            lines[i] = lines.at(i).left(indent)
                + QLatin1String("//// ") + text;
        } else if (body.startsWith(QLatin1String("//"))) {
            const QString text =
                normalizeCommentPunctuation(body.mid(2).trimmed());

            lines[i] = lines.at(i).left(indent)
                + QLatin1String("// ") + text;
        }
    }

    // Pass 1b: 所有块注释(/* */ 或 /** */)先拆成 // 行; 随后 Pass 2 会把
    // 连续 3 行及以上的行注释再合并回 /** */ 块注释. 这样 ≤2 行的注释用
    // // 行, ≥3 行的注释用块注释的规则自然成立.
    for (int i = 0; i < lines.size();) {
        const int indent = indentOf(lines.at(i));
        const QString body = lines.at(i).mid(indent);

        if (!body.startsWith(QLatin1String("/*"))) {
            ++i;
            continue;
        }

        const QStringList segments = lines.at(i).split(QLatin1Char('\n'));
        QStringList commentLines;

        for (int s = 0; s < segments.size(); ++s) {
            QString seg = segments.at(s);

            while (seg.endsWith(QLatin1Char('\r')))
                seg.chop(1);

            const int segIndent = indentOf(seg);
            QString text = seg.mid(segIndent).trimmed();

            // 首段去掉 /* 或 /** 开头.
            if (s == 0) {
                if (text.startsWith(QLatin1String("/**")))
                    text = text.mid(3).trimmed();
                else
                    text = text.mid(2).trimmed();
            }

            // 任意段都可能带闭合符(多行块注释的 */ 在末段),
            // 必须先去闭合符再去行首装饰 *, 否则 "*/" 会被拆成 "/".
            while (text.endsWith(QLatin1String("*/")))
                text = text.chopped(2).trimmed();

            // 去掉正文行行首的 * 装饰("/**" 首段已处理; 中间段为 " * xxx").
            if (s > 0 && text.startsWith(QLatin1Char('*')))
                text = text.mid(1).trimmed();

            if (!text.isEmpty()) {
                // 所有行统一用块注释整体缩进, 不保留各段原有前导空白.
                commentLines.append(
                    QString(indent, QLatin1Char(' '))
                    + QLatin1String("// ")
                    + normalizeCommentPunctuation(text));
            }
        }

        lines.removeAt(i);

        for (int k = 0; k < commentLines.size(); ++k)
            lines.insert(i + k, commentLines.at(k));

        i += commentLines.size();
    }

    // Pass 2: 连续 3 行及以上行注释转为块注释(格式 3), 置于代码行行首.
    for (int i = 0; i < lines.size();) {
        const QString trimmed = lines.at(i).trimmed();

        if (!trimmed.startsWith(QLatin1String("//"))) {
            ++i;
            continue;
        }

        int j = i;

        while (j < lines.size()
               && lines.at(j).trimmed().startsWith(QLatin1String("//"))) {
            ++j;
        }

        const int run = j - i;

        if (run < 3) {
            i = j;
            continue;
        }

        const int indent = indentOf(lines.at(i));
        const QString pad(indent, QLatin1Char(' '));

        QStringList block;
        block.append(pad + QLatin1String("/**"));

        for (int k = i; k < j; ++k) {
            QString content = lines.at(k).trimmed();

            while (content.startsWith(QLatin1Char('/')))
                content.remove(0, 1);

            content = normalizeCommentPunctuation(content.trimmed());
            block.append(pad + QLatin1String(" * ")
                + (content.isEmpty() ? QString() : content));
        }

        block.append(pad + QLatin1String(" */"));

        for (int k = 0; k < block.size(); ++k) {
            if (k < run)
                lines[i + k] = block.at(k);
            else
                lines.insert(i + k, block.at(k));
        }

        i += block.size();
    }
}

void QmlFormatEngine::collapseSingleLineHandlers(
    QStringList& lines) const
{
    const auto isHandlerHeader = [&](const QString& text) {
        const QString trimmed = text.trimmed();

        if (!trimmed.endsWith(QLatin1String(": {")))
            return false;

        const QString head = trimmed.chopped(2);  // 去掉 " {"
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
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QmlUnwrappedLine& line) const
{
    QString result;
    bool first = true;
    bool spaceBefore = false;  // 上一 token 要求下一 token 前留空格
    bool previousIsOperator = false;
    bool previousIsPrefixIncDec = false;  // 上一 token 是前缀 ++/--, 操作数前不留空格
    bool previousIsUnarySign = false;  // 上一 token 是一元 +/-, 操作数前不留空格
    QML_TOKEN_KIND previousKind = QML_TOKEN_UNKNOWN;
    QString previousText;
    bool seenQuestion = false;

    for (int i = line.mFirstToken;
         i <= line.mLastToken && i < tokens.size(); ++i) {

        const QmlToken& token = tokens.at(i);

        if (token.mKind == QML_TOKEN_NEWLINE)
            continue;

        const QString text = strictEqualityOperator(token.text(source));
        if (text.isEmpty())
            continue;

        // 行末 // 注释: 前 2 空格, 后 1 空格接正文.
        if (token.mKind == QML_TOKEN_COMMENT
            && text.startsWith(QLatin1String("//")) && !first) {
            while (result.endsWith(QLatin1Char(' ')))
                result.chop(1);

            result += QLatin1String("  ")
                + normalizeCommentText(text);
            first = false;
            spaceBefore = false;
            previousIsOperator = false;
            continue;
        }

        // 独立注释行(// 或 /* */): 仅替换中文标点, 正文原样.
        if (token.mKind == QML_TOKEN_COMMENT) {
            result = normalizeCommentPunctuation(text);
            first = false;
            spaceBefore = false;
            previousIsOperator = false;
            continue;
        }

        // case 标签冒号贴前.
        const bool isCaseColon =
            token.mKind == QML_TOKEN_COLON
            && line.mFirstToken >= 0
            && line.mFirstToken < tokens.size()
            && tokens.at(line.mFirstToken).mKind == QML_TOKEN_IDENTIFIER
            && tokens.at(line.mFirstToken).text(source) == QLatin1String("case");

        // 三目冒号两侧空格; 其余冒号(对象字面量键)贴前.
        const bool isColon = token.mKind == QML_TOKEN_COLON;
        const bool isTernaryColon = isColon && seenQuestion && !isCaseColon;

        bool isOperator =
            token.mKind == QML_TOKEN_OPERATOR || isTernaryColon;

        // 后置 ++ --: 前一个是标识符/数字/右括号时贴前, 不当二元运算符.
        const bool isPostfixIncDec =
            (text == QLatin1String("++") || text == QLatin1String("--"))
            && (previousKind == QML_TOKEN_IDENTIFIER
                || previousKind == QML_TOKEN_NUMBER
                || previousKind == QML_TOKEN_RIGHT_PAREN
                || previousKind == QML_TOKEN_RIGHT_BRACKET);

        if (isPostfixIncDec)
            isOperator = false;

        // 一元 +/-: 行首或前一 token 是运算符/左括号/逗号/冒号/赋值时,
        // 与操作数之间不留空格(如 x = -1, foo(-2)).
        const bool isUnarySign =
            (text == QLatin1String("-") || text == QLatin1String("+"))
            && !isValueLikeKind(previousKind)
            && previousKind != QML_TOKEN_RIGHT_PAREN
            && previousKind != QML_TOKEN_RIGHT_BRACKET;

        if (isUnarySign)
            isOperator = false;

        // 贴前一个 token, 当前 token 前不加空格的类型.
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

        // 控制关键字后跟 '(' 留空格: if (x), for (...).
        const bool controlParen =
            text == QLatin1String("(")
            && previousKind == QML_TOKEN_IDENTIFIER
            && (previousText == QLatin1String("if")
                || previousText == QLatin1String("for")
                || previousText == QLatin1String("while")
                || previousText == QLatin1String("switch")
                || previousText == QLatin1String("catch"));

        // 'return' 后跟 '['/ '{' 留空格(数组/对象字面量, 非下标访问).
        const bool returnLiteral =
            (text == QLatin1String("[") || text == QLatin1String("{"))
            && previousText == QLatin1String("return");

        const bool isCloseOrComma =
            text == QLatin1String(")")
            || text == QLatin1String("]")
            || text == QLatin1String(",")
            || text == QLatin1String(";");

        if (first) {
            result = text;
            first = false;
        } else {
            if (!previousIsPrefixIncDec
                && !previousIsUnarySign
                && (previousIsOperator || controlParen || returnLiteral
                    || (spaceBefore && !attachBefore))) {
                result += QLatin1Char(' ');
            }

            result += text;
        }

        // 决定下一 token 前是否留空格.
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
        previousIsPrefixIncDec =
            (text == QLatin1String("++") || text == QLatin1String("--"))
            && !isPostfixIncDec;
        previousIsUnarySign = isUnarySign;
        previousKind = token.mKind;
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
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QVector<QmlUnwrappedLine>& lines) const
{
    QVector<QmlUnwrappedLine> result;

    for (const QmlUnwrappedLine& line : lines) {
        bool merged = false;

        if (!result.isEmpty()
            && !result.last().mContainsComment
            && !line.mContainsComment
            && line.mFirstToken >= 0
            && line.mFirstToken < tokens.size()) {

            const QmlToken& first = tokens.at(line.mFirstToken);
            const QString text = first.text(source);
            const int pending =
                pendingTernaryCount(source, tokens, result.last());

            const bool startsWithQuestion =
                first.mKind == QML_TOKEN_OPERATOR
                && text == QLatin1String("?");

            // ':' 续行必须落在尚未闭合的 '?' 之后;
            // '?' 续行允许接在属性绑定 / 赋值 / return 行(条件已写完)之后.
            bool continuation = false;

            if (first.mKind == QML_TOKEN_COLON && pending > 0)
                continuation = true;
            else if (startsWithQuestion
                     && (pending > 0
                         || propertyColonIndex(source, tokens,
                                               result.last()) >= 0
                         || lineEndsWithAssignment(source, tokens,
                                                   result.last())))
                continuation = true;
            else if (lineEndsWithTernaryColon(source, tokens, result.last()))
                continuation = true;

            if (continuation) {
                QmlUnwrappedLine& target = result.last();
                target.mLastToken = line.mLastToken;
                target.mEndOffset = line.mEndOffset;
                target.mContainsComment =
                    target.mContainsComment || line.mContainsComment;
                merged = true;
            }
        }

        if (!merged)
            result.append(line);
    }

    return result;
}

QVector<QmlUnwrappedLine> QmlFormatEngine::mergeWrapContinuationLines(
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QVector<QmlUnwrappedLine>& lines) const
{
    QVector<QmlUnwrappedLine> result;

    for (const QmlUnwrappedLine& line : lines) {
        bool merged = false;

        if (!result.isEmpty()
            && line.mFirstToken >= 0
            && line.mFirstToken < tokens.size()) {
            const QmlToken& first = tokens.at(line.mFirstToken);
            const QString firstText = first.text(source);
            QmlUnwrappedLine& target = result.last();
            bool canMerge = true;

            // 集合字面量(数组/对象)的多元素结构不合并: 上一行有未闭合的 '['/'{',
            // 或当前行以 '{'/'}' 开头(元素行), 或任一行含注释.
            if (target.mContainsComment || line.mContainsComment)
                canMerge = false;

            if (first.mKind == QML_TOKEN_LEFT_BRACE
                || first.mKind == QML_TOKEN_RIGHT_BRACE) {
                canMerge = false;
            }

            // 以 function 开头的 lambda 参数行保持独立, 不与调用首行合并.
            if (first.mKind == QML_TOKEN_IDENTIFIER
                && firstText == QLatin1String("function")) {
                canMerge = false;
            }

            // 上一行以 '}' 或 '},' 结尾(如 lambda 参数结束)时不合并后续行:
            // 后续参数本就是源码中的独立行, 合并不符合源码排版且破坏对齐.
            {
                int lastIndex = -1;

                for (int i = target.mLastToken;
                     i >= target.mFirstToken && i >= 0 && i < tokens.size(); --i) {
                    const QML_TOKEN_KIND kind = tokens.at(i).mKind;

                    if (kind == QML_TOKEN_NEWLINE || kind == QML_TOKEN_COMMENT)
                        continue;

                    lastIndex = i;
                    break;
                }

                if (lastIndex >= 0) {
                    if (tokens.at(lastIndex).mKind == QML_TOKEN_COMMA) {
                        for (int i = lastIndex - 1;
                             i >= target.mFirstToken && i >= 0 && i < tokens.size(); --i) {
                            const QML_TOKEN_KIND kind = tokens.at(i).mKind;

                            if (kind == QML_TOKEN_NEWLINE || kind == QML_TOKEN_COMMENT)
                                continue;

                            lastIndex = i;
                            break;
                        }
                    }

                    if (tokens.at(lastIndex).mKind == QML_TOKEN_RIGHT_BRACE)
                        canMerge = false;
                }
            }

            // 以 '{' 开头的完整对象字面量行(如数组对象元素)不并入其它行.
            if (target.mFirstToken >= 0 && target.mFirstToken < tokens.size()
                && tokens.at(target.mFirstToken).mKind == QML_TOKEN_LEFT_BRACE) {
                canMerge = false;
            }

            int collectionDepth = 0;

            for (int i = target.mFirstToken;
                 i <= target.mLastToken && i < tokens.size(); ++i) {
                const QML_TOKEN_KIND kind = tokens.at(i).mKind;

                if (kind == QML_TOKEN_LEFT_BRACKET
                    || kind == QML_TOKEN_LEFT_BRACE) {
                    ++collectionDepth;
                } else if (kind == QML_TOKEN_RIGHT_BRACKET
                           || kind == QML_TOKEN_RIGHT_BRACE) {
                    --collectionDepth;
                }
            }

            if (collectionDepth > 0)
                canMerge = false;

            // 续行以 '.' / ',' / ';' / 二元运算符 / '?' / ':' 开头.
            const bool startsWithContinuation =
                first.mKind == QML_TOKEN_DOT
                || first.mKind == QML_TOKEN_COMMA
                || first.mKind == QML_TOKEN_SEMICOLON
                || first.mKind == QML_TOKEN_COLON
                || (first.mKind == QML_TOKEN_OPERATOR
                    && (isContinuationOperatorText(firstText)
                        || firstText == QLatin1String("?")));

            // 上一行是否"未闭合"(括号未配对, 或以续接运算符结尾).
            // 注意: 不用分号/冒号判定, 避免误合并普通语句与 case 标签.
            bool previousIsIncomplete = false;
            int parenDepth = 0;

            for (int i = target.mFirstToken;
                 i <= target.mLastToken && i < tokens.size(); ++i) {
                const QML_TOKEN_KIND kind = tokens.at(i).mKind;

                if (kind == QML_TOKEN_LEFT_PAREN
                    || kind == QML_TOKEN_LEFT_BRACKET) {
                    ++parenDepth;
                } else if (kind == QML_TOKEN_RIGHT_PAREN
                           || kind == QML_TOKEN_RIGHT_BRACKET) {
                    --parenDepth;
                }
            }

            if (parenDepth > 0) {
                previousIsIncomplete = true;
            } else if (target.mLastToken >= 0
                       && target.mLastToken < tokens.size()) {
                const QmlToken& last = tokens.at(target.mLastToken);

                previousIsIncomplete =
                    last.mKind == QML_TOKEN_COMMA
                    || (last.mKind == QML_TOKEN_OPERATOR
                        && (isContinuationOperatorText(last.text(source))
                            || last.text(source) == QLatin1String("?")));
            }

            if (canMerge && (startsWithContinuation || previousIsIncomplete)) {
                target.mLastToken = line.mLastToken;
                target.mEndOffset = line.mEndOffset;
                target.mContainsComment =
                    target.mContainsComment || line.mContainsComment;
                merged = true;
            }
        }

        if (!merged)
            result.append(line);
    }

    return result;
}

QStringList QmlFormatEngine::formatTernaryLine(
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QmlUnwrappedLine& line,
    const QmlFormatOptions& options) const
{
    QVector<int> sig;
    QString trailingComment;
    bool sawSignificantAfterComment = false;
    int lastCommentToken = -1;

    for (int i = line.mFirstToken;
         i <= line.mLastToken && i < tokens.size(); ++i) {

        const QmlToken& token = tokens.at(i);

        if (token.mKind == QML_TOKEN_NEWLINE)
            continue;

        if (token.mKind == QML_TOKEN_COMMENT) {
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

    // 注释夹在表达式中间时交给原有逐行逻辑, 避免丢失.
    if (lastCommentToken >= 0 && sawSignificantAfterComment)
        return QStringList();

    // 行末 // 注释保留, 统一为"前 2 空格, // 后 1 空格接正文".
    if (lastCommentToken >= 0) {
        const QString commentText =
            tokens.at(lastCommentToken).text(source);

        if (commentText.startsWith(QLatin1String("//"))) {
            trailingComment = QLatin1String("  ")
                + normalizeCommentText(commentText);
        } else {
            // 块注释不在三目行内重排, 交给原有逻辑.
            return QStringList();
        }
    }

    // 行末分号去掉(与 rebuildPropertyLine 一致).
    while (!sig.isEmpty()
           && tokens.at(sig.last()).mKind == QML_TOKEN_SEMICOLON) {
        sig.removeLast();
    }

    if (sig.isEmpty())
        return QStringList();

    // 含顶层 '{' 的行不按三目拆(对象/块声明交给原有逻辑).
    {
        int depth = 0;

        for (int p = 0; p < sig.size(); ++p) {
            const QML_TOKEN_KIND kind = tokens.at(sig.at(p)).mKind;

            if (kind == QML_TOKEN_LEFT_BRACE) {
                if (depth == 0)
                    return QStringList();
                ++depth;
            } else if (kind == QML_TOKEN_LEFT_PAREN
                       || kind == QML_TOKEN_LEFT_BRACKET) {
                ++depth;
            } else if (kind == QML_TOKEN_RIGHT_PAREN
                       || kind == QML_TOKEN_RIGHT_BRACKET
                       || kind == QML_TOKEN_RIGHT_BRACE) {
                --depth;
            }
        }
    }

    // 找顶层 '?'.
    int questionPos = -1;
    {
        int depth = 0;

        for (int p = 0; p < sig.size(); ++p) {
            const QmlToken& token = tokens.at(sig.at(p));

            if (token.mKind == QML_TOKEN_LEFT_PAREN
                || token.mKind == QML_TOKEN_LEFT_BRACKET) {
                ++depth;
            } else if (token.mKind == QML_TOKEN_RIGHT_PAREN
                       || token.mKind == QML_TOKEN_RIGHT_BRACKET) {
                --depth;
            } else if (depth == 0
                       && token.mKind == QML_TOKEN_OPERATOR
                       && token.text(source) == QLatin1String("?")) {
                questionPos = p;
                break;
            }
        }
    }

    if (questionPos < 0)
        return QStringList();

    // 找与 '?' 配对的顶层 ':'(支持嵌套三目).
    int colonPos = -1;
    {
        int depth = 0;
        int pendingQuestions = 1;

        for (int p = questionPos + 1; p < sig.size(); ++p) {
            const QmlToken& token = tokens.at(sig.at(p));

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
                ++pendingQuestions;
            } else if (depth == 0 && token.mKind == QML_TOKEN_COLON) {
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

    // 条件段之前的前缀: 属性冒号(text: ...), 赋值(var x = ...)或 return.
    int prefixEndPos = -1;
    {
        int depth = 0;

        for (int p = 0; p < questionPos; ++p) {
            const QmlToken& token = tokens.at(sig.at(p));

            if (token.mKind == QML_TOKEN_LEFT_PAREN
                || token.mKind == QML_TOKEN_LEFT_BRACKET) {
                ++depth;
            } else if (token.mKind == QML_TOKEN_RIGHT_PAREN
                       || token.mKind == QML_TOKEN_RIGHT_BRACKET) {
                --depth;
            } else if (depth == 0) {
                if (token.mKind == QML_TOKEN_COLON
                    || (token.mKind == QML_TOKEN_OPERATOR
                        && token.text(source) == QLatin1String("="))) {
                    prefixEndPos = p;
                } else if (token.mKind == QML_TOKEN_IDENTIFIER
                           && token.text(source) == QLatin1String("return")) {
                    prefixEndPos = p;
                }
            }
        }
    }

    QString bindingPrefix;
    int conditionStartPos = 0;

    if (prefixEndPos >= 0) {
        bindingPrefix = renderEntries(
            buildEntries(source, tokens, sig, 0, prefixEndPos));
        bindingPrefix += QLatin1Char(' ');
        conditionStartPos = prefixEndPos + 1;
    }

    const QString indent = makeIndent(line.mIndentLevel, options);

    struct SegmentResult
    {
        QString text;
        bool hasArithmetic = false;
    };

    // 把一段(已确定不含顶层 '?'/':')渲染为字符串, 含顶层计算式则加括号.
    const auto renderSegment = [&](int from, int to) -> SegmentResult {
        if (from > to)
            return SegmentResult();

        const QVector<RenderEntry> entries =
            buildEntries(source, tokens, sig, from, to);

        SegmentResult result;
        result.hasArithmetic = segmentHasArithmetic(entries);
        result.text = renderEntries(wrapArithmeticEntries(entries));

        return result;
    };

    // 条件段加括号: 条件自身或任一分支含计算式时都需要,
    // 若条件段已被 wrapArithmeticEntries 包过括号则不重复包裹.
    const auto parenthesizeCondition = [&](const SegmentResult& condition,
                                           const QString& rawCondition) -> QString {
        Q_UNUSED(rawCondition)

        // 三目不再插入括号: 条件段保持原样(取消注释即可恢复).
        //// if (condition.hasArithmetic
        ////     || rawCondition.startsWith(QLatin1String("(")))
        ////     return condition.text;
        //// return QLatin1String("(") + condition.text
        ////     + QLatin1Char(')');

        return condition.text;
    };

    // 找 sig 中 [from, to] 的顶层 '?'(链式三目用).
    const auto findTopQuestion = [&](int from, int to) {
        int depth = 0;

        for (int p = from; p <= to && p < sig.size(); ++p) {
            const QmlToken& token = tokens.at(sig.at(p));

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
                return p;
            }
        }

        return -1;
    };

    QStringList result;
    int falseStart = colonPos + 1;
    QString linePrefix = indent + bindingPrefix;

    while (true) {
        const SegmentResult condition =
            renderSegment(conditionStartPos, questionPos - 1);
        const SegmentResult trueBranch =
            renderSegment(questionPos + 1, colonPos - 1);

        // 假分支本身是三目时, 新三目另起一行; 此处先探明边界.
        int nestedQuestion = findTopQuestion(falseStart, sig.size() - 1);
        int nestedColon = -1;
        const bool hasNested = nestedQuestion >= 0
            && findTopLevelTernary(source, tokens, sig,
                                   falseStart, sig.size() - 1,
                                   &nestedQuestion, &nestedColon);

        // 末级假分支文本(链式时 falseStart..末尾即为最后一段).
        const SegmentResult falseBranch = renderSegment(
            falseStart,
            hasNested ? nestedQuestion - 1 : sig.size() - 1);

        // 判断整个三目表达式(所有分支)是否含计算式,
        // 任一部分含计算式时条件判定都需要加括号.
        const bool anyArithmetic = condition.hasArithmetic
            || trueBranch.hasArithmetic
            || falseBranch.hasArithmetic;

        QString rawCondition = renderEntries(
            buildEntries(source, tokens, sig,
                         conditionStartPos, questionPos - 1));

        QString conditionText = condition.text;

        if (anyArithmetic)
            conditionText = parenthesizeCondition(condition, rawCondition);

        // 本级 '?' 所在列; 末级换行时 ':' 对齐到该列.
        const int questionColumn =
            linePrefix.size() + conditionText.size() + 1;

        QString line = linePrefix + conditionText + QLatin1String(" ? ")
            + trueBranch.text;

        if (hasNested) {
            // 含子三目: ':' 后的子三目无条件换行, 换行的 ':' 作行首
            // 与本级 '?' 对齐, 子三目紧跟其后.
            result.append(line);

            linePrefix = QString(questionColumn, QLatin1Char(' '))
                + QLatin1String(": ");
            conditionStartPos = falseStart;
            questionPos = nestedQuestion;
            colonPos = nestedColon;
            falseStart = colonPos + 1;
            continue;
        }

        // 不含子三目: 按每行最大列数判定是否换行; 换行时 ':' 作行首
        // 与本级 '?' 对齐, 假分支跟在 ':' 后.
        const QString falseText = falseBranch.text;

        const int singleLineWidth =
            line.size() + 3 + falseText.size();  // " : " + falseText
        const bool wrapToNextLine =
            singleLineWidth > kMaxColumnWidth;

        if (wrapToNextLine) {
            result.append(line);
            result.append(QString(questionColumn, QLatin1Char(' '))
                          + QLatin1String(": ") + falseText);
        } else {
            result.append(line + QLatin1String(" : ") + falseText);
        }
        break;
    }

    if (!trailingComment.isEmpty())
        result.last() += trailingComment;

    return result;
}

QVector<QmlUnwrappedLine> QmlFormatEngine::reorderLines(
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QVector<QmlUnwrappedLine>& lines) const
{
    const auto isCommentLine = [&](const QmlUnwrappedLine& ln) {
        return ln.mFirstToken >= 0
            && ln.mFirstToken < tokens.size()
            && tokens.at(ln.mFirstToken).mKind == QML_TOKEN_COMMENT;
    };

    const auto isCloseBraceLine = [&](const QmlUnwrappedLine& ln) {
        return ln.mFirstToken >= 0
            && ln.mFirstToken == ln.mLastToken
            && tokens.at(ln.mFirstToken).mKind == QML_TOKEN_RIGHT_BRACE;
    };

    const auto opensBlock = [&](const QmlUnwrappedLine& ln) {
        for (int i = ln.mLastToken; i >= ln.mFirstToken; --i) {
            if (i < 0 || i >= tokens.size())
                return false;

            const QML_TOKEN_KIND kind = tokens.at(i).mKind;

            if (kind == QML_TOKEN_NEWLINE
                || kind == QML_TOKEN_COMMENT) {
                continue;
            }

            return kind == QML_TOKEN_LEFT_BRACE;
        }

        return false;
    };

    struct LineUnit
    {
        qint32 mKey = 3;
        qint32 mSeq = 0;
        QVector<QmlUnwrappedLine> mLines;
    };

    QVector<LineUnit> units;
    int i = 0;

    while (i < lines.size()) {
        const int indent = lines.at(i).mIndentLevel;
        int j = i + 1;

        while (j < lines.size() && lines.at(j).mIndentLevel > indent)
            ++j;

        if (opensBlock(lines.at(i))
            && j < lines.size()
            && lines.at(j).mIndentLevel == indent
            && isCloseBraceLine(lines.at(j))) {
            ++j;
        }

        // 注释行粘到紧随其后的单元, 避免与所注释的属性分离.
        if (isCommentLine(lines.at(i)) && j == i + 1
            && j < lines.size()) {
            int k = j + 1;
            while (k < lines.size() && lines.at(k).mIndentLevel > indent)
                ++k;

            if (opensBlock(lines.at(j))
                && k < lines.size()
                && lines.at(k).mIndentLevel == indent
                && isCloseBraceLine(lines.at(k))) {
                ++k;
            }

            j = k;
        }

        LineUnit unit;
        unit.mKey = propertyOrder(source, tokens, lines.at(i));
        unit.mSeq = units.size();

        for (int p = i; p < j && p < lines.size(); ++p)
            unit.mLines.append(lines.at(p));

        units.append(unit);
        i = j;
    }

    /**
     * 多行块(lines.size() > 1)作为屏障: 块本身不移动,
     * 只在相邻块之间的单行属性段内按类别稳定排序,
     * 避免 Item/handler/function 块被重排进别的块内部.
     */
    int segStart = 0;

    for (int a = 0; a <= units.size(); ++a) {
        const bool barrier =
            a == units.size() || units.at(a).mLines.size() > 1;

        if (!barrier)
            continue;

        for (int x = segStart + 1; x < a; ++x) {
            LineUnit current = units.at(x);
            int y = x - 1;

            while (y >= segStart && units.at(y).mKey > current.mKey) {
                units[y + 1] = units.at(y);
                --y;
            }

            units[y + 1] = current;
        }

        segStart = a + 1;
    }

    QVector<QmlUnwrappedLine> result;

    for (const LineUnit& unit : units) {
        for (const QmlUnwrappedLine& ln : unit.mLines)
            result.append(ln);
    }

    return result;
}

QString QmlFormatEngine::rebuildPropertyLine(
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QmlUnwrappedLine& line) const
{
    QString result;
    QString previous;
    bool first = true;
    bool seenFirstColon = false;
    bool seenQuestion = false;
    bool previousIsPrefixIncDec = false;
    QML_TOKEN_KIND previousKind = QML_TOKEN_UNKNOWN;

    for (int i = line.mFirstToken;
         i <= line.mLastToken && i < tokens.size(); ++i) {

        const QmlToken& token = tokens.at(i);

        if (token.mKind == QML_TOKEN_NEWLINE)
            continue;

        const QString text = strictEqualityOperator(token.text(source));
        if (text.isEmpty())
            continue;

        // 行尾 // 注释: 前 2 空格, // 后 1 空格接正文.
        if (token.mKind == QML_TOKEN_COMMENT
            && text.startsWith(QLatin1String("//"))) {
            while (result.endsWith(QLatin1Char(' ')))
                result.chop(1);

            result += QLatin1String("  ")
                + normalizeCommentText(text);

            return result;
        }

        // 行尾 /* */ 块注释: 与代码间隔 2 空格, 符号与正文固定 1 空格.
        // 多行块注释按段逐个规范, 保留内部换行与后续行的原始缩进.
        if (token.mKind == QML_TOKEN_COMMENT) {
            while (result.endsWith(QLatin1Char(' ')))
                result.chop(1);

            result += QLatin1String("  ");
            result += normalizeBlockComment(text);

            return result;
        }

        if (first) {
            result = text;
            first = false;
        } else if (previousIsPrefixIncDec) {
            // 前缀 ++/-- 与操作数之间不留空格.
            result += text;
        } else if (text == QLatin1String(".")
                   || previous == QLatin1String(".")) {
            // 点链两侧不加空格
            result += text;
        } else if (text == QLatin1String(":")) {
            if (!seenFirstColon) {
                // 属性名冒号贴前.
                result += text;
                seenFirstColon = true;
            } else if (seenQuestion) {
                // 三目冒号: 前 1 空格, 后由下一 token 补.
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
            // 括号, 逗号, 分号贴前一个 token
            result += text;
        } else if (previous == QLatin1String("(")
                   || previous == QLatin1String("[")
                   || previous == QLatin1String(",")) {
            // 逗号后固定 1 空格; '(' '[' 内侧不加空格.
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

        previousIsPrefixIncDec =
            (text == QLatin1String("++") || text == QLatin1String("--"))
            && !isValueLikeKind(previousKind);
        previousKind = token.mKind;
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
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QmlUnwrappedLine& line) const
{
    // 复用 normalizeOperators 的标点/运算符规则, 花括号单独处理.
    int firstBrace = -1;

    for (int i = line.mFirstToken;
         i <= line.mLastToken && i < tokens.size(); ++i) {

        if (tokens.at(i).mKind == QML_TOKEN_LEFT_BRACE) {
            firstBrace = i;
            break;
        }
    }

    if (firstBrace < 0)
        return normalizeOperators(source, tokens, line);

    QString result;

    if (firstBrace == line.mFirstToken) {
        // 行首即为 '{'(如对象字面量元素行), 不加前导空格.
        result = QLatin1String("{");
    } else {
        QmlUnwrappedLine beforeBrace = line;
        beforeBrace.mLastToken = firstBrace - 1;
        result = normalizeOperators(source, tokens, beforeBrace)
            + QLatin1String(" {");
    }

    QmlUnwrappedLine afterBrace = line;
    afterBrace.mFirstToken = firstBrace + 1;
    QString tail = normalizeOperators(source, tokens, afterBrace);

    if (!tail.isEmpty())
        result += QLatin1Char(' ') + tail;

    // 空对象 '{}' 保持贴附; 其余 '}' 前与代码之间保留 1 空格.
    if (result.endsWith(QLatin1String("{ }")))
        result.chop(1);

    return result;
}

int QmlFormatEngine::importBlockIndex(
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QmlUnwrappedLine& line) const
{
    for (int i = line.mFirstToken + 1;
         i <= line.mLastToken && i < tokens.size(); ++i) {

        const QmlToken& token = tokens.at(i);

        if (token.mKind == QML_TOKEN_NEWLINE
            || token.mKind == QML_TOKEN_COMMENT) {
            continue;
        }

        // 字符串形式的路径 import → 项目 QML 文件夹
        if (token.mKind == QML_TOKEN_STRING
            || token.mKind == QML_TOKEN_TEMPLATE_STRING) {
            return ImportBlockProjectQml;
        }

        if (token.mKind == QML_TOKEN_IDENTIFIER) {
            return token.text(source).startsWith(QLatin1String("Qt"))
                     ? ImportBlockLibrary  // Qt 开头的库模块
                     : ImportBlockCpp;  // C++ 自定义模块
        }

        return ImportBlockCpp;
    }

    return ImportBlockCpp;
}

QString QmlFormatEngine::rebuildImportLine(
    const QString& source,
    const QVector<QmlToken>& tokens,
    const QmlUnwrappedLine& line) const
{
    QString result;
    QString previous;
    bool first = true;

    for (int i = line.mFirstToken;
         i <= line.mLastToken && i < tokens.size(); ++i) {

        const QmlToken& token = tokens.at(i);

        if (token.mKind == QML_TOKEN_NEWLINE)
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

}  // namespace QmlFormatSelection
