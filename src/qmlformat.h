#pragma once

#include <QList>
#include <QString>

#include "cusstruct.h"


namespace QmlFormatSelection {

class QmlFormat
{
public:
    QList<QmlFormatEdit> formatToEdits(const QString& source, qint32 selectionStart, qint32 selectionEnd);
};

}  // namespace QmlFormatSelection
