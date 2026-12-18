#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

#include "cusstruct.h"
#include "qmllexer.h"
#include "qmlunwrappedlinebuilder.h"


namespace QmlFormatSelection {

class QmlFormatEngine
{
public:
    QmlFormatResult format(const QString& source,
                           const QVector<QmlToken>& tokens,
                           const QmlUnwrappedLineResult& lineResult,
                           const QmlFormatOptions& options = QmlFormatOptions(),
                           const QmlUnwrappedLineResult* contextLines = nullptr) const;

private:
    QString detectNewline(const QString& source) const;

    QString makeIndent(int indentLevel, const QmlFormatOptions& options) const;

    QString extractLineText(const QString& source, const QVector<QmlToken>& tokens, const QmlUnwrappedLine& line) const;

    int propertyColonIndex(const QString& source, const QVector<QmlToken>& tokens, const QmlUnwrappedLine& line) const;

    QString rebuildPropertyLine(const QString& source, const QVector<QmlToken>& tokens, const QmlUnwrappedLine& line) const;

    QString normalizeBraceLine(const QString& source, const QVector<QmlToken>& tokens, const QmlUnwrappedLine& line) const;

    bool isItemDeclaration(const QString& source, const QVector<QmlToken>& tokens, const QmlUnwrappedLine& line) const;

    bool isFunctionDeclaration(const QString& source, const QVector<QmlToken>& tokens, const QmlUnwrappedLine& line) const;

    bool isHandlerLine(const QString& source, const QVector<QmlToken>& tokens, const QmlUnwrappedLine& line) const;

    int propertyOrder(const QString& source, const QVector<QmlToken>& tokens, const QmlUnwrappedLine& line) const;

    bool isBracelessControlLine(const QString& source, const QVector<QmlToken>& tokens, const QmlUnwrappedLine& line) const;

    QStringList expandControlLine(const QString& lineText, const QString& indent, const QmlFormatOptions& options) const;

    QString normalizeOperators(const QString& source, const QVector<QmlToken>& tokens, const QmlUnwrappedLine& line) const;

    QStringList formatTernaryLine(const QString& source,
                                  const QVector<QmlToken>& tokens,
                                  const QmlUnwrappedLine& line,
                                  const QmlFormatOptions& options) const;

    QVector<QmlUnwrappedLine> mergeTernaryContinuationLines(const QString& source,
                                                             const QVector<QmlToken>& tokens,
                                                             const QVector<QmlUnwrappedLine>& lines) const;

    QVector<QmlUnwrappedLine> mergeWrapContinuationLines(const QString& source,
                                                          const QVector<QmlToken>& tokens,
                                                          const QVector<QmlUnwrappedLine>& lines) const;

    QString normalizeCommentPunctuation(const QString& text) const;

    QString normalizeCommentText(const QString& text) const;

    QString normalizeBlockSegment(const QString& segment, int markerLength) const;

    QString normalizeBlockComment(const QString& text) const;

    void hoistTrailingBlockComments(QStringList& lines) const;

    void normalizeStandaloneComments(QStringList& lines, const QmlFormatOptions& options) const;

    void collapseSingleLineHandlers(QStringList& lines) const;

    QVector<QmlUnwrappedLine> reorderLines(const QString& source, const QVector<QmlToken>& tokens, const QVector<QmlUnwrappedLine>& lines) const;

    bool isImportLine(const QString& source, const QVector<QmlToken>& tokens, const QmlUnwrappedLine& line) const;

    int importBlockIndex(const QString& source, const QVector<QmlToken>& tokens, const QmlUnwrappedLine& line) const;

    QString rebuildImportLine(const QString& source, const QVector<QmlToken>& tokens, const QmlUnwrappedLine& line) const;
};

}  // namespace QmlFormatSelection
