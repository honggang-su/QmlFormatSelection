#ifndef CUSSTRUCT_H
#define CUSSTRUCT_H

#include <QString>
#include <QVector>

#include "cusenum.h"


namespace QmlFormatSelection {

struct QmlLexError {
    qint32 mOffset = 0;
    qint32 mLine = 1;
    qint32 mColumn = 1;

    QString mMessage;
};

struct QmlParseError {
    qint32 mTokenIndex = -1;

    QString mMessage;
};

struct QmlToken {
    QML_TOKEN_KIND mKind = QML_TOKEN_UNKNOWN;

    // Token 在原始源码中的位置
    qint32 mOffset = 0;
    qint32 mLength = 0;

    // 从 1 开始的行列号
    qint32 mLine = 1;
    qint32 mColumn = 1;

    // 根据 mOffset 和 mLength 获取原始文本
    QString text(const QString& source) const
    {
        return source.mid(mOffset, mLength);
    }
};

struct QmlLexResult {
    QVector<QmlToken> mTokens;
    QVector<QmlLexError> mErrors;
};

struct QmlParseResult {
    /**
     * 与 Lexer 的 Token 一一对应.
     * mMatchingPairs[i] 是与第 i 个 Token 配对的 Token 下标.
     * -1 表示没有配对.
     */
    QVector<qint32> mMatchingPairs;

    // 只有大括号 Token 才有实际分类.
    QVector<QML_BRACE_KIND> mBraceKinds;

    QVector<QmlParseError> mErrors;
};

struct QmlUnwrappedLine {
    qint32 mFirstToken = -1;
    qint32 mLastToken = -1;

    qint32 mStartOffset = 0;
    qint32 mEndOffset = 0;

    qint32 mIndentLevel = 0;

    bool mContainsComment = false;
};

struct QmlUnwrappedLineResult {
    QVector<QmlUnwrappedLine> mLines;
};

struct QmlFormatEdit {
    qint32 mStart = 0;
    qint32 mLength = 0;

    QString mReplacement;
};

struct QmlFormatOptions {
    qint32 mIndentWidth = 4;

    bool mUseTabs = false;
};

struct QmlFormatResult {
    QString mFormattedText;
    QString mError;

    bool mSuccess = false;
};

}  // namespace QmlFormatSelection

#endif  // CUSSTRUCT_H
