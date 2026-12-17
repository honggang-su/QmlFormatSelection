#include "qmlformat.h"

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
        QTextStream(stderr) << "usage: QfsTernaryTest <qmlfile>\n";

        return 1;
    }

    const QString source = readAll(QString::fromLocal8Bit(argv[1]));

    if (source.isEmpty()) {
        QTextStream(stderr) << "empty input\n";

        return 1;
    }

    QmlFormatSelection::QmlFormat formatter;
    int selStart = 0;
    int selEnd = source.size();

    if (argc >= 4) {
        selStart = QString::fromLocal8Bit(argv[2]).toInt();
        selEnd = QString::fromLocal8Bit(argv[3]).toInt();
    }

    const QList<QmlFormatSelection::QmlFormatEdit> edits =
        formatter.formatToEdits(source, selStart, selEnd);

    QString output = source;

    // 从后往前应用编辑，避免偏移失效。
    for (int i = edits.size() - 1; i >= 0; --i) {
        const QmlFormatSelection::QmlFormatEdit& edit = edits.at(i);
        output.replace(edit.start, edit.length, edit.replacement);
    }

    QTextStream(stdout) << output;

    return 0;
}
