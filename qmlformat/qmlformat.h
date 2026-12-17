#pragma once

#include <QString>
#include <QList>

namespace QmlFormatSelection {

struct QmlFormatEdit
{
    int start = 0;
    int length = 0;
    QString replacement;
};

class QmlFormat
{
public:
    QList<QmlFormatEdit> formatToEdits(
        const QString &source,
        int selectionStart,
        int selectionEnd);
};

} // namespace QmlFormatSelection