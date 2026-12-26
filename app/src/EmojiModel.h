#ifndef EMOJIMODEL_H
#define EMOJIMODEL_H

#include "EmojiSearch.h"

#include <bb/cascades/DataModel>
#include <QList>
#include <QStringList>
#include <QVariantList>

// The emoji picker's data: the groups of emojiTable.h behind a "Recent" group, as the top level ([g]); an emoji is its child
// ([g, i]): a map of emoji and image, the PNG cell scripts/build-emoji-font.py exports, so a cell is never text.
class EmojiModel : public bb::cascades::DataModel
{
    Q_OBJECT
public:
    // language: the phone's, as main.cpp picks the translation ("it").
    explicit EmojiModel(const QString &language, QObject *parent = 0);

    int childCount(const QVariantList &indexPath);
    bool hasChildren(const QVariantList &indexPath);
    QString itemType(const QVariantList &indexPath);
    QVariant data(const QVariantList &indexPath);

    // Puts the emoji first in the saved recents. The model stays as it is, so the grid doesn't
    // move under the finger; refresh() shows them.
    Q_INVOKABLE void use(const QString &emoji);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE QVariantList groups();
    // The emoji a typed name or shortcode finds, in English or the phone's language (EmojiSearch.h): {emoji, image}.
    Q_INVOKABLE QVariantList search(const QString &typed, int limit);
    // "heart" (of ":heart:") -> the emoji, "" for none.
    Q_INVOKABLE QString byCode(const QString &code);
    // drawable.h, for a QML Label in the emoji style.
    Q_INVOKABLE QString drawable(const QString &text);

private:
    QStringList m_titles;
    QStringList m_icons;
    QList<QStringList> m_emoji; // by group; [0] is Recent as of the last refresh()
    QStringList m_recent;
    QString m_language;
    std::vector<EmojiSearch::Local> m_local; // read at the first search; empty in English
    bool m_localRead;
};

#endif
