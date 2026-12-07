#ifndef MESSAGECARDS_H
#define MESSAGECARDS_H

#include <bb/cascades/CustomControl>
#include <bb/cascades/ListItemProvider>
#include <QList>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace bb {
namespace cascades {
class Label;
class ListView;
}
}
class MessageCard;

// Types: "header", "service", "text" (the light card) and "msg".
class MessageCards : public bb::cascades::ListItemProvider
{
    Q_OBJECT
public:
    MessageCards(QObject *parent = 0);

    bb::cascades::VisualNode *createItem(bb::cascades::ListView *list, const QString &type);
    void updateItem(bb::cascades::ListView *list, bb::cascades::VisualNode *listItem,
                    const QString &type, const QVariantList &indexPath, const QVariant &data);

// A card already showing row id reports its height now: a reused card that keeps its size and place is never laid out again (a one-line message missed its slide).
    Q_INVOKABLE void slideRow(const QString &id);

private:
    QPointer<bb::cascades::ListView> m_list;
    QList<QPointer<MessageCard> > m_cards;
};

class ServiceCard : public bb::cascades::CustomControl
{
    Q_OBJECT
public:
    ServiceCard(bb::cascades::ListView *list);

    void show(const QVariantMap &msg);

private:
    bb::cascades::ListView *m_list;
    bb::cascades::Label *m_text;
};

#endif
