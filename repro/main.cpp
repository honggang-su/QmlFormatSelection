#include "qmlselectionformatter.h"

#include <QCoreApplication>
#include <QFile>
#include <QTextStream>


static QString readAll(const QString& path)
{
    QFile file(path);

    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();

    return QString::fromUtf8(file.readAll());
}

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);

    if (argc < 2) {
        QTextStream(stderr) << "usage: repro <qmlfile> [selStart] [selEnd]\n";

        return 1;
    }

    QString source = readAll(QString::fromLocal8Bit(argv[1]));

    if (source.isEmpty()) {
        QTextStream(stderr) << "empty input\n";

        return 1;
    }

    int selStart = 0;
    int selEnd = source.size();

    if (argc >= 3)
        selStart = QString::fromLocal8Bit(argv[2]).toInt();

    if (argc >= 4)
        selEnd = QString::fromLocal8Bit(argv[3]).toInt();

    QmlFormatSelection::QmlSelectionFormatter formatter;
    int replaceStart = selStart;
    int replaceEnd = selEnd;

    QString result = formatter.format(source, selStart, selEnd, 4,
                                      &replaceStart, &replaceEnd);

    QTextStream(stderr) << "replace " << replaceStart << ".." << replaceEnd << "\n";
    QTextStream(stdout) << result << "\n";

    return 0;
}
