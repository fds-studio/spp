/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

#ifndef SPP_HIGHLIGHTER_HPP
#define SPP_HIGHLIGHTER_HPP

#include <QRegularExpression>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>
#include <QVector>

class SppHighlighter : public QSyntaxHighlighter {
    Q_OBJECT
public:
    explicit SppHighlighter(QTextDocument *parent = nullptr);

protected:
    void highlightBlock(const QString &text) override;

private:
    struct HighlightRule {
        QRegularExpression pattern;
        QTextCharFormat format;
    };

    QVector<HighlightRule> m_rules;
    QRegularExpression m_commentStart;
    QRegularExpression m_commentEnd;
    QTextCharFormat m_multiLineCommentFormat;
};

#endif