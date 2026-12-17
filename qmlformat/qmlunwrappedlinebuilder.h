
#pragma once

#include "qmllexer.h"
#include "qmltokenparser.h"

#include <QString>
#include <QVector>

struct QmlUnwrappedLine
{
    int firstToken = -1;
    int lastToken = -1;

    int startOffset = 0;
    int endOffset = 0;

    int indentLevel = 0;

    bool containsComment = false;
};

struct QmlUnwrappedLineResult
{
    QVector<QmlUnwrappedLine> lines;
};

class QmlUnwrappedLineBuilder
{
public:
    QmlUnwrappedLineResult build(
        const QString &source,
        const QVector<QmlToken> &tokens,
        const QmlParseResult &parseResult) const;
};
