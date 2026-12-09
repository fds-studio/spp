/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

#include "SppHighlighter.hpp"

SppHighlighter::SppHighlighter(QTextDocument *parent)
    : QSyntaxHighlighter(parent) {
    QTextCharFormat keywordFmt;
    keywordFmt.setForeground(QColor("#569CD6"));
    keywordFmt.setFontWeight(QFont::Bold);

    const QStringList keywords = {
        "declare", "export", "function", "struct", "global", "overwrite",
        "if", "elseif", "else", "while", "for", "break", "continue",
        "return", "attempt", "catch", "sabotage", "exit", "using",
        "package", "import", "run", "inquire", "and", "or", "not"
    };
    for (const QString &kw : keywords) {
        m_rules.append({QRegularExpression(QString("\\b%1\\b").arg(kw)), keywordFmt});
    }

    QTextCharFormat typeFmt;
    typeFmt.setForeground(QColor("#4EC9B0"));
    const QStringList types = {
        "var", "int", "float", "str", "string", "bool", "array", "path", "undef"
    };
    for (const QString &ty : types) {
        m_rules.append({QRegularExpression(QString("\\b%1\\b").arg(ty)), typeFmt});
    }

    QTextCharFormat litFmt;
    litFmt.setForeground(QColor("#B5CEA8"));
    m_rules.append({QRegularExpression("\\b(true|false|nil|EOF)\\b"), litFmt});
    m_rules.append({QRegularExpression("\\b[0-9]+(\\.[0-9]+)?\\b"), litFmt});

    QTextCharFormat fnFmt;
    fnFmt.setForeground(QColor("#DCDCAA"));
    m_rules.append({QRegularExpression("\\b[A-Za-z_][A-Za-z0-9_]*(?=\\s*\\()"), fnFmt});

    QTextCharFormat interpFmt;
    interpFmt.setForeground(QColor("#9CDCFE"));

    QTextCharFormat strFmt;
    strFmt.setForeground(QColor("#CE9178"));
    m_rules.append({QRegularExpression("r?\"(\\\\.|[^\"\\\\])*\""), strFmt});

    QTextCharFormat commentFmt;
    commentFmt.setForeground(QColor("#6A9955"));
    m_rules.append({QRegularExpression("//[^\n]*"), commentFmt});

    m_multiLineCommentFormat = commentFmt;
    m_commentStart = QRegularExpression("/\\*");
    m_commentEnd = QRegularExpression("\\*/");
}

void SppHighlighter::highlightBlock(const QString &text) {
    for (const HighlightRule &rule : m_rules) {
        QRegularExpressionMatchIterator it = rule.pattern.globalMatch(text);
        while (it.hasNext()) {
            QRegularExpressionMatch match = it.next();
            setFormat(match.capturedStart(), match.capturedLength(), rule.format);
        }
    }

    setCurrentBlockState(0);
    int startIndex = 0;
    if (previousBlockState() != 1) {
        startIndex = text.indexOf(m_commentStart);
    }

    while (startIndex >= 0) {
        QRegularExpressionMatch endMatch = m_commentEnd.match(text, startIndex);
        int endIndex = endMatch.hasMatch() ? endMatch.capturedStart() : -1;
        int commentLen = 0;
        if (endIndex == -1) {
            setCurrentBlockState(1);
            commentLen = text.length() - startIndex;
        } else {
            commentLen = endIndex - startIndex + endMatch.capturedLength();
        }
        setFormat(startIndex, commentLen, m_multiLineCommentFormat);
        startIndex = text.indexOf(m_commentStart, startIndex + commentLen);
    }
}