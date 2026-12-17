#include <QStringList>

#include "qmllexer.h"

namespace {

class Scanner
{
public:
    explicit Scanner(const QString& source)
        : m_source(source)
    {
    }

    QmlLexResult run()
    {
        while (!atEnd()) {
            const QChar ch = current();

            // 忽略普通空白字符
            if (isWhitespace(ch)) {
                advance();
                continue;
            }

            const int start = m_index;
            const int startLine = m_line;
            const int startColumn = m_column;

            // 换行
            if (isNewline(ch)) {
                advance();
                addToken(QmlTokenKind::Newline, start, startLine, startColumn);
                continue;
            }

            // 注释
            if (ch == QLatin1Char('/') && peek(1) == QLatin1Char('/')) {
                scanLineComment(start, startLine, startColumn);
                continue;
            }

            if (ch == QLatin1Char('/') && peek(1) == QLatin1Char('*')) {
                scanBlockComment(start, startLine, startColumn);
                continue;
            }

            // 标识符
            if (isIdentifierStart(ch)) {
                scanIdentifier(start, startLine, startColumn);
                continue;
            }

            // 数字
            if (ch.isDigit() || (ch == QLatin1Char('.') && peek(1).isDigit())) {
                scanNumber(start, startLine, startColumn);
                continue;
            }

            // 字符串
            if (ch == QLatin1Char('"') || ch == QLatin1Char('\'')) {
                scanString(start, startLine, startColumn);
                continue;
            }

            // 模板字符串
            if (ch == QLatin1Char('`')) {
                scanTemplateString(start, startLine, startColumn);
                continue;
            }

            // JavaScript 正则表达式
            if (ch == QLatin1Char('/') && canStartRegex() && peek(1) != QLatin1Char('=')) {
                if (scanRegex(start, startLine, startColumn)) {
                    continue;
                }
            }

            // 运算符
            if (scanOperator(start, startLine, startColumn)) {
                continue;
            }

            // 标点符号
            if (scanPunctuation(start, startLine, startColumn)) {
                continue;
            }

            // 未识别字符
            advance();

            addToken(QmlTokenKind::Unknown, start, startLine, startColumn);
        }

        addToken(QmlTokenKind::EndOfFile, m_index, m_line, m_column);

        return m_result;
    }

private:
    bool atEnd() const
    {
        return m_index >= m_source.size();
    }

    QChar current() const
    {
        return atEnd() ? QChar() : m_source.at(m_index);
    }

    QChar peek(int offset) const
    {
        const int pos = m_index + offset;

        return pos >= 0 && pos < m_source.size() ? m_source.at(pos) : QChar();
    }

    bool isNewline(QChar ch) const
    {
        return ch == QLatin1Char('\n') || ch == QLatin1Char('\r');
    }

    bool isWhitespace(QChar ch) const
    {
        if (isNewline(ch)) {
            return false;
        }

        return ch.isSpace() || ch == QChar::ByteOrderMark;
    }

    bool isIdentifierStart(QChar ch) const
    {
        return ch == QLatin1Char('_') || ch == QLatin1Char('$') || ch.isLetter();
    }

    bool isIdentifierPart(QChar ch) const
    {
        return isIdentifierStart(ch) || ch.isDigit();
    }

    void advance()
    {
        if (atEnd()) {
            return;
        }

        const QChar ch = current();

        if (ch == QLatin1Char('\r')) {
            ++m_index;

            if (!atEnd() && current() == QLatin1Char('\n')) {
                ++m_index;
            }

            ++m_line;
            m_column = 1;
            return;
        }

        if (ch == QLatin1Char('\n')) {
            ++m_index;
            ++m_line;
            m_column = 1;
            return;
        }

        ++m_index;
        ++m_column;
    }

    void addToken(QmlTokenKind kind, int start, int line, int column)
    {
        QmlToken token;

        token.kind = kind;
        token.offset = start;
        token.length = m_index - start;
        token.line = line;
        token.column = column;

        m_result.tokens.append(token);
    }

    void addError(int offset, int line, int column, const QString& message)
    {
        QmlLexError error;

        error.offset = offset;
        error.line = line;
        error.column = column;
        error.message = message;

        m_result.errors.append(error);
    }

    void scanIdentifier(int start, int line, int column)
    {
        advance();

        while (!atEnd() && isIdentifierPart(current())) {
            advance();
        }

        addToken(QmlTokenKind::Identifier, start, line, column);
    }

    void scanNumber(int start, int line, int column)
    {
        // 十六进制、二进制、八进制
        if (current() == QLatin1Char('0')) {
            const QChar prefix = peek(1);

            if (prefix == QLatin1Char('x') || prefix == QLatin1Char('X')) {
                advance();
                advance();

                while (!atEnd()
                       && (current().isDigit()
                           || (current().toLower() >= QLatin1Char('a') && current().toLower() <= QLatin1Char('f'))
                           || current() == QLatin1Char('_'))) {
                    advance();
                }

                addToken(QmlTokenKind::Number, start, line, column);
                return;
            }

            if (prefix == QLatin1Char('b') || prefix == QLatin1Char('B')) {
                advance();
                advance();

                while (!atEnd()
                       && (current() == QLatin1Char('0') || current() == QLatin1Char('1') || current() == QLatin1Char('_'))) {
                    advance();
                }

                addToken(QmlTokenKind::Number, start, line, column);
                return;
            }

            if (prefix == QLatin1Char('o') || prefix == QLatin1Char('O')) {
                advance();
                advance();

                while (!atEnd()
                       && ((current() >= QLatin1Char('0') && current() <= QLatin1Char('7')) || current() == QLatin1Char('_'))) {
                    advance();
                }

                addToken(QmlTokenKind::Number, start, line, column);
                return;
            }
        }

        // 十进制整数部分
        while (!atEnd() && (current().isDigit() || current() == QLatin1Char('_'))) {
            advance();
        }

        // 小数部分
        if (current() == QLatin1Char('.') && peek(1) != QLatin1Char('.')) {
            advance();

            while (!atEnd() && (current().isDigit() || current() == QLatin1Char('_'))) {
                advance();
            }
        }

        // 指数部分
        if (current() == QLatin1Char('e') || current() == QLatin1Char('E')) {
            advance();

            if (current() == QLatin1Char('+') || current() == QLatin1Char('-')) {
                advance();
            }

            while (!atEnd() && (current().isDigit() || current() == QLatin1Char('_'))) {
                advance();
            }
        }

        // BigInt 后缀
        if (current() == QLatin1Char('n')) {
            advance();
        }

        addToken(QmlTokenKind::Number, start, line, column);
    }

    void scanString(int start, int line, int column)
    {
        const QChar quote = current();

        advance();

        bool closed = false;

        while (!atEnd()) {
            const QChar ch = current();

            if (ch == QLatin1Char('\\')) {
                advance();

                if (!atEnd()) {
                    advance();
                }

                continue;
            }

            if (ch == quote) {
                advance();
                closed = true;
                break;
            }

            if (isNewline(ch)) {
                break;
            }

            advance();
        }

        addToken(QmlTokenKind::String, start, line, column);

        if (!closed) {
            addError(start, line, column, QStringLiteral("Unterminated string literal"));
        }
    }

    void scanTemplateString(int start, int line, int column)
    {
        advance();

        bool closed = false;

        while (!atEnd()) {
            const QChar ch = current();

            if (ch == QLatin1Char('\\')) {
                advance();

                if (!atEnd()) {
                    advance();
                }

                continue;
            }

            if (ch == QLatin1Char('`')) {
                advance();
                closed = true;
                break;
            }

            advance();
        }

        addToken(QmlTokenKind::TemplateString, start, line, column);

        if (!closed) {
            addError(start, line, column, QStringLiteral("Unterminated template string"));
        }
    }

    void scanLineComment(int start, int line, int column)
    {
        advance();
        advance();

        while (!atEnd() && !isNewline(current())) {
            advance();
        }

        addToken(QmlTokenKind::Comment, start, line, column);
    }

    void scanBlockComment(int start, int line, int column)
    {
        advance();
        advance();

        bool closed = false;

        while (!atEnd()) {
            if (current() == QLatin1Char('*') && peek(1) == QLatin1Char('/')) {
                advance();
                advance();
                closed = true;
                break;
            }

            advance();
        }

        addToken(QmlTokenKind::Comment, start, line, column);

        if (!closed) {
            addError(start, line, column, QStringLiteral("Unterminated block comment"));
        }
    }

    bool canStartRegex() const
    {
        if (m_result.tokens.isEmpty()) {
            return true;
        }

        const QmlToken& previous = m_result.tokens.last();

        if (previous.kind == QmlTokenKind::Identifier) {
            const QString word = previous.text(m_source);

            static const QStringList keywords = { QStringLiteral("return"),     QStringLiteral("throw"), QStringLiteral("case"),
                                                  QStringLiteral("delete"),     QStringLiteral("void"),  QStringLiteral("typeof"),
                                                  QStringLiteral("instanceof"), QStringLiteral("in"),    QStringLiteral("of"),
                                                  QStringLiteral("yield"),      QStringLiteral("await"), QStringLiteral("else"),
                                                  QStringLiteral("do") };

            return keywords.contains(word);
        }

        switch (previous.kind) {
            case QmlTokenKind::Number:
            case QmlTokenKind::String:
            case QmlTokenKind::TemplateString:
            case QmlTokenKind::RegexLiteral:
            case QmlTokenKind::RightParen:
            case QmlTokenKind::RightBracket:
            case QmlTokenKind::RightBrace:
            case QmlTokenKind::Dot:
                return false;

            case QmlTokenKind::Operator: {
                const QString op = previous.text(m_source);
                return op != QStringLiteral("++") && op != QStringLiteral("--");
            }

            default:
                return true;
        }
    }

    bool scanRegex(int start, int line, int column)
    {
        int pos = m_index + 1;
        bool escaped = false;
        bool inCharacterClass = false;
        bool closed = false;

        while (pos < m_source.size()) {
            const QChar ch = m_source.at(pos);

            if (isNewline(ch)) {
                return false;
            }

            if (escaped) {
                escaped = false;
                ++pos;
                continue;
            }

            if (ch == QLatin1Char('\\')) {
                escaped = true;
                ++pos;
                continue;
            }

            if (ch == QLatin1Char('[')) {
                inCharacterClass = true;
                ++pos;
                continue;
            }

            if (ch == QLatin1Char(']')) {
                inCharacterClass = false;
                ++pos;
                continue;
            }

            if (ch == QLatin1Char('/') && !inCharacterClass) {
                ++pos;
                closed = true;
                break;
            }

            ++pos;
        }

        if (!closed) {
            return false;
        }

        // 正则表达式 flags
        while (pos < m_source.size() && isIdentifierPart(m_source.at(pos))) {
            ++pos;
        }

        while (m_index < pos) {
            advance();
        }

        addToken(QmlTokenKind::RegexLiteral, start, line, column);

        return true;
    }

    bool scanPunctuation(int start, int line, int column)
    {
        QmlTokenKind kind;

        switch (current().unicode()) {
            case '{':
                kind = QmlTokenKind::LeftBrace;
                break;
            case '}':
                kind = QmlTokenKind::RightBrace;
                break;
            case '[':
                kind = QmlTokenKind::LeftBracket;
                break;
            case ']':
                kind = QmlTokenKind::RightBracket;
                break;
            case '(':
                kind = QmlTokenKind::LeftParen;
                break;
            case ')':
                kind = QmlTokenKind::RightParen;
                break;
            case ':':
                kind = QmlTokenKind::Colon;
                break;
            case ';':
                kind = QmlTokenKind::Semicolon;
                break;
            case ',':
                kind = QmlTokenKind::Comma;
                break;
            case '.':
                kind = QmlTokenKind::Dot;
                break;
            default:
                return false;
        }

        advance();

        addToken(kind, start, line, column);
        return true;
    }

    bool scanOperator(int start, int line, int column)
    {
        // 按最长匹配优先
        static const char* operators[] = { ">>>=", "===", "!==", "**=", ">>>", "<<=", ">>=", "??=", "&&=", "||=", "...", "=>",
                                           "==",   "!=",  "<=",  ">=",  "++",  "--",  "&&",  "||",  "??",  "?.",  "**",  "<<",
                                           ">>",   "+=",  "-=",  "*=",  "/=",  "%=",  "&=",  "|=",  "^=",  "+",   "-",   "*",
                                           "/",    "%",   "=",   "!",   "~",   "<",   ">",   "&",   "|",   "^",   "?" };

        for (const char* op : operators) {
            const int length = int(qstrlen(op));

            if (m_source.mid(m_index, length) == QLatin1StringView(op)) {
                for (int i = 0; i < length; ++i) {
                    advance();
                }

                addToken(QmlTokenKind::Operator, start, line, column);

                return true;
            }
        }

        return false;
    }

private:
    const QString& m_source;

    int m_index = 0;
    int m_line = 1;
    int m_column = 1;

    QmlLexResult m_result;
};

}  // namespace

QmlLexResult QmlLexer::tokenize(const QString& source) const
{
    Scanner scanner(source);
    return scanner.run();
}
