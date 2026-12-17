#pragma once

#include <QString>
#include <QVector>

enum class QmlTokenKind {
    Unknown,

    Identifier,
    Number,
    String,
    TemplateString,
    RegexLiteral,

    Operator,

    LeftBrace,
    RightBrace,

    LeftBracket,
    RightBracket,

    LeftParen,
    RightParen,

    Colon,
    Semicolon,
    Comma,
    Dot,

    Comment,
    Newline,

    EndOfFile
};

struct QmlToken
{
    QmlTokenKind kind = QmlTokenKind::Unknown;

    // Token 在原始源码中的位置
    int offset = 0;
    int length = 0;

    // 从 1 开始的行列号
    int line = 1;
    int column = 1;

    // 根据 offset 和 length 获取原始文本
    QString text(const QString& source) const
    {
        return source.mid(offset, length);
    }
};

struct QmlLexError
{
    int offset = 0;
    int line = 1;
    int column = 1;

    QString message;
};

struct QmlLexResult
{
    QVector<QmlToken> tokens;
    QVector<QmlLexError> errors;
};

class QmlLexer
{
public:
    QmlLexResult tokenize(const QString& source) const;
};
