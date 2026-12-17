#pragma once

#include "qmllexer.h"

#include <QVector>

enum class QmlBraceKind
{
    Unknown,

    // QML 对象，例如 Rectangle { }
    QmlObject,

    // QML 分组属性块，例如 anchors { }
    QmlBinding,

    // JavaScript 代码块，例如 function() { }
    JavaScriptBlock,

    // JavaScript 对象字面量，例如 ({ x: 10 })
    JavaScriptObject
};

struct QmlParseError
{
    int tokenIndex = -1;
    QString message;
};

struct QmlParseResult
{
    // 与 Lexer 的 Token 一一对应。
    // matchingPairs[i] 是与第 i 个 Token 配对的 Token 下标。
    // -1 表示没有配对。
    QVector<int> matchingPairs;

    // 只有大括号 Token 才有实际分类。
    QVector<QmlBraceKind> braceKinds;

    QVector<QmlParseError> errors;
};

class QmlTokenParser
{
public:
    QmlParseResult parse(
        const QString &source,
        const QVector<QmlToken> &tokens) const;

private:
    QmlBraceKind classifyBrace(
        const QString &source,
        const QVector<QmlToken> &tokens,
        int tokenIndex,
        QmlBraceKind parentKind) const;
};