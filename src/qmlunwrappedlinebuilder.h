#pragma once

#include <QString>
#include <QVector>

#include "cusstruct.h"


namespace QmlFormatSelection {

class QmlUnwrappedLineBuilder
{
public:
    QmlUnwrappedLineResult build(const QString& source, const QVector<QmlToken>& tokens, const QmlParseResult& parseResult) const;
};

}  // namespace QmlFormatSelection
