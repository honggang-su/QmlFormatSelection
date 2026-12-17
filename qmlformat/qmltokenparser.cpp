#include "qmltokenparser.h"

namespace {

struct OpenToken
{
    int index = -1;
    QmlTokenKind kind = QmlTokenKind::Unknown;
    QmlBraceKind braceKind = QmlBraceKind::Unknown;
};

bool isOpenToken(QmlTokenKind kind)
{
    return kind == QmlTokenKind::LeftBrace
        || kind == QmlTokenKind::LeftBracket
        || kind == QmlTokenKind::LeftParen;
}

bool isCloseToken(QmlTokenKind kind)
{
    return kind == QmlTokenKind::RightBrace
        || kind == QmlTokenKind::RightBracket
        || kind == QmlTokenKind::RightParen;
}

QmlTokenKind matchingOpen(QmlTokenKind kind)
{
    switch (kind) {
        case QmlTokenKind::RightBrace:
            return QmlTokenKind::LeftBrace;

        case QmlTokenKind::RightBracket:
            return QmlTokenKind::LeftBracket;

        case QmlTokenKind::RightParen:
            return QmlTokenKind::LeftParen;

        default:
            return QmlTokenKind::Unknown;
    }
}

int previousSignificantToken(
    const QVector<QmlToken> &tokens,
    int index)
{
    for (int i = index - 1; i >= 0; --i) {
        const QmlTokenKind kind = tokens.at(i).kind;

        if (kind == QmlTokenKind::Newline
            || kind == QmlTokenKind::Comment) {
            continue;
        }

        return i;
    }

    return -1;
}

QString tokenText(
    const QString &source,
    const QVector<QmlToken> &tokens,
    int index)
{
    if (index < 0 || index >= tokens.size())
        return QString();

    return tokens.at(index).text(source);
}

} // namespace

QmlParseResult QmlTokenParser::parse(
    const QString &source,
    const QVector<QmlToken> &tokens) const
{
    QmlParseResult result;

    const int count = tokens.size();

    result.matchingPairs.fill(-1, count);
    result.braceKinds.fill(QmlBraceKind::Unknown, count);

    QVector<OpenToken> stack;

    for (int i = 0; i < count; ++i) {
        const QmlTokenKind kind = tokens.at(i).kind;

        if (kind == QmlTokenKind::EndOfFile)
            break;

        if (isOpenToken(kind)) {
            OpenToken open;
            open.index = i;
            open.kind = kind;

            if (kind == QmlTokenKind::LeftBrace) {
                const QmlBraceKind parentKind =
                    stack.isEmpty()
                        ? QmlBraceKind::Unknown
                        : stack.last().braceKind;

                open.braceKind = classifyBrace(
                    source, tokens, i, parentKind);

                result.braceKinds[i] = open.braceKind;
            }

            stack.append(open);
            continue;
        }

        if (!isCloseToken(kind))
            continue;

        const QmlTokenKind expected = matchingOpen(kind);

        if (stack.isEmpty()) {
            QmlParseError error;
            error.tokenIndex = i;
            error.message = QStringLiteral("Unexpected closing delimiter");
            result.errors.append(error);
            continue;
        }

        if (stack.last().kind != expected) {
            QmlParseError error;
            error.tokenIndex = i;
            error.message = QStringLiteral("Mismatched closing delimiter");
            result.errors.append(error);
            continue;
        }

        const OpenToken open = stack.takeLast();

        result.matchingPairs[open.index] = i;
        result.matchingPairs[i] = open.index;
    }

    for (const OpenToken &open : stack) {
        QmlParseError error;
        error.tokenIndex = open.index;
        error.message = QStringLiteral("Unclosed delimiter");
        result.errors.append(error);
    }

    return result;
}

bool isQmlSignalHandlerName(const QString &name)
{
    return name.size() > 2
        && name.startsWith(QLatin1String("on"))
        && name.at(2).isUpper();
}

QmlBraceKind QmlTokenParser::classifyBrace(
    const QString &source,
    const QVector<QmlToken> &tokens,
    int tokenIndex,
    QmlBraceKind parentKind) const
{
    const int previous = previousSignificantToken(
        tokens, tokenIndex);

    if (previous < 0)
        return QmlBraceKind::Unknown;

    const QmlTokenKind previousKind = tokens.at(previous).kind;
    const QString previousText = tokenText(
        source, tokens, previous);

    // 三元表达式 ? 后面的对象字面量
    if (previousKind == QmlTokenKind::Operator
        && previousText == QLatin1String("?")) {
        return QmlBraceKind::JavaScriptObject;
    }

    // return、throw、yield 后面的对象字面量
    if (previousKind == QmlTokenKind::Identifier) {
        if (previousText == QLatin1String("return")
            || previousText == QLatin1String("throw")
            || previousText == QLatin1String("yield")) {
            return QmlBraceKind::JavaScriptObject;
        }
    }

    // 箭头函数代码块
    if (previousKind == QmlTokenKind::Operator
        && previousText == QLatin1String("=>")) {
        return QmlBraceKind::JavaScriptBlock;
    }

    // function、if、for、while 等结构的代码块
    if (previousKind == QmlTokenKind::RightParen) {
        return QmlBraceKind::JavaScriptBlock;
    }

    // else、try、finally、do 等代码块
    if (previousKind == QmlTokenKind::Identifier) {
        if (previousText == QLatin1String("else")
            || previousText == QLatin1String("try")
            || previousText == QLatin1String("finally")
            || previousText == QLatin1String("do")) {
            return QmlBraceKind::JavaScriptBlock;
        }
    }

    // JavaScript 对象字面量的常见起始位置
    if (previousKind == QmlTokenKind::Operator
        && previousText == QLatin1String("=")) {
        return QmlBraceKind::JavaScriptObject;
    }

    if (previousKind == QmlTokenKind::LeftParen
        || previousKind == QmlTokenKind::LeftBracket
        || previousKind == QmlTokenKind::Comma) {
        return QmlBraceKind::JavaScriptObject;
    }

    // 冒号后面的 QML 信号处理器或 JavaScript 对象
    if (previousKind == QmlTokenKind::Colon) {
        const int propertyIndex = previousSignificantToken(
            tokens, previous);

        if (propertyIndex >= 0) {
            const QString propertyName = tokenText(
                source, tokens, propertyIndex);

            if (tokens.at(propertyIndex).kind
                    == QmlTokenKind::Identifier
                && isQmlSignalHandlerName(propertyName)) {
                return QmlBraceKind::JavaScriptBlock;
            }
        }

        return QmlBraceKind::JavaScriptObject;
    }

    // QML 对象或分组属性块
    if (previousKind == QmlTokenKind::Identifier) {
        if (parentKind == QmlBraceKind::JavaScriptBlock
            || parentKind == QmlBraceKind::JavaScriptObject) {
            return QmlBraceKind::Unknown;
        }

        if (!previousText.isEmpty()) {
            if (previousText.at(0).isLower())
                return QmlBraceKind::QmlBinding;

            if (previousText.at(0).isUpper())
                return QmlBraceKind::QmlObject;
        }
    }

    if (previousKind == QmlTokenKind::RightBracket) {
        if (parentKind == QmlBraceKind::JavaScriptBlock
            || parentKind == QmlBraceKind::JavaScriptObject) {
            return QmlBraceKind::Unknown;
        }

        return QmlBraceKind::QmlObject;
    }

    return QmlBraceKind::Unknown;
}