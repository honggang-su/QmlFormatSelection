#include <qmljs/qmljsscanner.h>

#include <QCoreApplication>
#include <QFile>
#include <QTextStream>


//// 复刻 needsSpaceBefore 的判断，逐步打印
int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);

    QFile file(QString::fromLocal8Bit(argv[1]));

    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return 1;

    QString source = QString::fromUtf8(file.readAll());

    QmlJS::Scanner scanner;
    scanner.setScanComments(true);

    const QList<QmlJS::Token> tokens = scanner(source);
    QTextStream out(stdout);

    int previous = -1;

    for (int i = 0; i < tokens.size(); i++) {
        const QmlJS::Token& token = tokens.at(i);
        QString text = source.mid(token.offset, token.length);

        out << i << " kind=" << int(token.kind) << " [" << text << "]";

        if (previous >= 0) {
            out << " prevKind=" << int(tokens.at(previous).kind)
                << " prevText=[" << source.mid(tokens.at(previous).offset,
                                               tokens.at(previous).length) << "]";
        }

        out << "\n";
        previous = i;
    }

    return 0;
}
