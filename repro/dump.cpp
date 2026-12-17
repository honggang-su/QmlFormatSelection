#include "qmlselectionformatter.h"

#include <QCoreApplication>
#include <QFile>
#include <QTextStream>


int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);

    QFile file(QString::fromLocal8Bit(argv[1]));

    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return 1;

    QString source = QString::fromUtf8(file.readAll());

    //// 走 formatter 的整文档路径，输出选区结果便于比对
    QmlFormatSelection::QmlSelectionFormatter formatter;
    int replaceStart = 0;
    int replaceEnd = 0;

    QString result = formatter.format(source, 0, source.size(), 4,
                                      &replaceStart, &replaceEnd);

    QTextStream(stderr) << "sourceLen=" << source.size()
                        << " replace=" << replaceStart << ".." << replaceEnd
                        << " resultLen=" << result.size() << "\n";

    return 0;
}
