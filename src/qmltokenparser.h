#pragma once

#include <QVector>

#include "cusstruct.h"


namespace QmlFormatSelection {

class QmlTokenParser
{
public:
    QmlParseResult parse(const QString& source, const QVector<QmlToken>& tokens) const;

private:
    QML_BRACE_KIND classifyBrace(const QString& source, const QVector<QmlToken>& tokens, int tokenIndex, QML_BRACE_KIND parentKind) const;
};

}  // namespace QmlFormatSelection
