#pragma once

#include "cusstruct.h"


namespace QmlFormatSelection {

class QmlLexer
{
public:
    QmlLexResult tokenize(const QString& source) const;
};

}  // namespace QmlFormatSelection
