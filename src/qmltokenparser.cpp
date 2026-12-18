#include "qmltokenparser.h"


namespace QmlFormatSelection {

namespace {

struct OpenToken
{
    int index = -1;
    QML_TOKEN_KIND mKind = QML_TOKEN_UNKNOWN;
    QML_BRACE_KIND braceKind = UNKNOW;
};

bool isOpenToken(QML_TOKEN_KIND kind)
{
    return kind == QML_TOKEN_LEFT_BRACE ||
           kind == QML_TOKEN_LEFT_BRACKET ||
           kind == QML_TOKEN_LEFT_PAREN;
}

bool isCloseToken(QML_TOKEN_KIND kind)
{
    return kind == QML_TOKEN_RIGHT_BRACE ||
           kind == QML_TOKEN_RIGHT_BRACKET ||
           kind == QML_TOKEN_RIGHT_PAREN;
}

QML_TOKEN_KIND matchingOpen(QML_TOKEN_KIND kind)
{
    switch (kind) {
    case QML_TOKEN_RIGHT_BRACE:
        return QML_TOKEN_LEFT_BRACE;

    case QML_TOKEN_RIGHT_BRACKET:
        return QML_TOKEN_LEFT_BRACKET;

    case QML_TOKEN_RIGHT_PAREN:
        return QML_TOKEN_LEFT_PAREN;

    default:
        return QML_TOKEN_UNKNOWN;
    }
}

int previousSignificantToken(
    const QVector<QmlToken>& tokens,
    int index)
{
    for (int i = index - 1; i >= 0; --i) {
        const QML_TOKEN_KIND kind = tokens.at(i).mKind;

        if (kind == QML_TOKEN_NEWLINE ||
            kind == QML_TOKEN_COMMENT) {
            continue;
        }

        return i;
    }

    return -1;
}

QString tokenText(
    const QString& source,
    const QVector<QmlToken>& tokens,
    int index)
{
    if (index < 0 || index >= tokens.size())
        return QString();

    return tokens.at(index).text(source);
}

}  // namespace

QmlParseResult QmlTokenParser::parse(
    const QString& source,
    const QVector<QmlToken>& tokens) const
{
    QmlParseResult result;

    const int count = tokens.size();

    result.mMatchingPairs.fill(-1, count);
    result.mBraceKinds.fill(UNKNOW, count);

    QVector<OpenToken> stack;

    for (int i = 0; i < count; ++i) {
        const QML_TOKEN_KIND kind = tokens.at(i).mKind;

        if (kind == QML_TOKEN_END_OF_FILE)
            break;

        if (isOpenToken(kind)) {
            OpenToken open;
            open.index = i;
            open.mKind = kind;

            if (kind == QML_TOKEN_LEFT_BRACE) {
                const QML_BRACE_KIND parentKind = stack.isEmpty() ?
                    UNKNOW : stack.last().braceKind;

                open.braceKind = classifyBrace(
                    source, tokens, i, parentKind);

                result.mBraceKinds[i] = open.braceKind;
            }

            stack.append(open);
            continue;
        }

        if (!isCloseToken(kind))
            continue;

        const QML_TOKEN_KIND expected = matchingOpen(kind);

        if (stack.isEmpty()) {
            QmlParseError error;
            error.mTokenIndex = i;
            error.mMessage = QStringLiteral("Unexpected closing delimiter");
            result.mErrors.append(error);
            continue;
        }

        if (stack.last().mKind != expected) {
            QmlParseError error;
            error.mTokenIndex = i;
            error.mMessage = QStringLiteral("Mismatched closing delimiter");
            result.mErrors.append(error);
            continue;
        }

        const OpenToken open = stack.takeLast();

        result.mMatchingPairs[open.index] = i;
        result.mMatchingPairs[i] = open.index;
    }

    for (const OpenToken& open : stack) {
        QmlParseError error;
        error.mTokenIndex = open.index;
        error.mMessage = QStringLiteral("Unclosed delimiter");
        result.mErrors.append(error);
    }

    return result;
}

bool isQmlSignalHandlerName(const QString& name)
{
    return name.size() > 2 &&
           name.startsWith(QLatin1String("on")) &&
           name.at(2).isUpper();
}

QML_BRACE_KIND QmlTokenParser::classifyBrace(
    const QString& source,
    const QVector<QmlToken>& tokens,
    int tokenIndex,
    QML_BRACE_KIND parentKind) const
{
    const int previous = previousSignificantToken(
        tokens, tokenIndex);

    if (previous < 0)
        return UNKNOW;

    const QML_TOKEN_KIND previousKind = tokens.at(previous).mKind;
    const QString previousText = tokenText(
        source, tokens, previous);

    // 三元表达式 ? 后面的对象字面量
    if (previousKind == QML_TOKEN_OPERATOR &&
        previousText == QLatin1String("?")) {
        return JAVA_SCRIPT_OBJECT;
    }

    // return, throw, yield 后面的对象字面量
    if (previousKind == QML_TOKEN_IDENTIFIER) {
        if (previousText == QLatin1String("return") ||
            previousText == QLatin1String("throw") ||
            previousText == QLatin1String("yield")) {
            return JAVA_SCRIPT_OBJECT;
        }
    }

    // 箭头函数代码块
    if (previousKind == QML_TOKEN_OPERATOR &&
        previousText == QLatin1String("=>")) {
        return JAVA_SCRIPT_BLOCK;
    }

    // function, if, for, while 等结构的代码块
    if (previousKind == QML_TOKEN_RIGHT_PAREN) {
        return JAVA_SCRIPT_BLOCK;
    }

    // else, try, finally, do 等代码块
    if (previousKind == QML_TOKEN_IDENTIFIER) {
        if (previousText == QLatin1String("else") ||
            previousText == QLatin1String("try") ||
            previousText == QLatin1String("finally") ||
            previousText == QLatin1String("do")) {
            return JAVA_SCRIPT_BLOCK;
        }
    }

    // JavaScript 对象字面量的常见起始位置
    if (previousKind == QML_TOKEN_OPERATOR &&
        previousText == QLatin1String("=")) {
        return JAVA_SCRIPT_OBJECT;
    }

    if (previousKind == QML_TOKEN_LEFT_PAREN ||
        previousKind == QML_TOKEN_LEFT_BRACKET ||
        previousKind == QML_TOKEN_COMMA) {
        return JAVA_SCRIPT_OBJECT;
    }

    // 冒号后面的 QML 信号处理器或 JavaScript 对象
    if (previousKind == QML_TOKEN_COLON) {
        const int propertyIndex = previousSignificantToken(
            tokens, previous);

        if (propertyIndex >= 0) {
            const QString propertyName = tokenText(
                source, tokens, propertyIndex);

            if (tokens.at(propertyIndex).mKind ==
                QML_TOKEN_IDENTIFIER &&
                isQmlSignalHandlerName(propertyName)) {
                return JAVA_SCRIPT_BLOCK;
            }
        }

        return JAVA_SCRIPT_OBJECT;
    }

    // QML 对象或分组属性块
    if (previousKind == QML_TOKEN_IDENTIFIER) {
        if (parentKind == JAVA_SCRIPT_BLOCK ||
            parentKind == JAVA_SCRIPT_OBJECT) {
            return UNKNOW;
        }

        if (!previousText.isEmpty()) {
            if (previousText.at(0).isLower())
                return QML_BINDING;

            if (previousText.at(0).isUpper())
                return QML_OBJECT;
        }
    }

    if (previousKind == QML_TOKEN_RIGHT_BRACKET) {
        if (parentKind == JAVA_SCRIPT_BLOCK ||
            parentKind == JAVA_SCRIPT_OBJECT) {
            return UNKNOW;
        }

        return QML_OBJECT;
    }

    return UNKNOW;
}

}  // namespace QmlFormatSelection
