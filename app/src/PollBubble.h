#ifndef POLLBUBBLE_H
#define POLLBUBBLE_H

#include <bb/cascades/CustomControl>
#include <QList>
#include <QString>
#include <QVariantMap>

namespace bb {
namespace cascades {
class Container;
class Label;
class ListView;
class UIConfig;
}
}

// Per option a mark (● ○ for one choice, ☑ ☐ for several), the name, the count, and a bar of the share of the
// voters who chose it. A tap on an option votes, a tap on its count says who chose it. Cascades has no
// Repeater: the rows are made again whenever the vote changes, since list items are recycled.
class PollBubble : public bb::cascades::CustomControl
{
    Q_OBJECT
public:
    explicit PollBubble(bb::cascades::ListView *list);

    // msg is a "msg" row of MessageModel (max, mine, voted, options, readOnly, id: see Polls.h).
    void show(const QVariantMap &msg);

private slots:
    void onChoose();
    void onWho();
    void settle();

private:
    struct Row {
        bool picked;
        bb::cascades::Container *row;
        bb::cascades::Label *mark;
        bb::cascades::Label *name;
        bb::cascades::Label *count;
        bb::cascades::Container *have;
        bb::cascades::Container *rest;
    };

    void rebuild();
    void makeRow(int index, const QVariantMap &option);
    void restyle();
    bool chosen(int i) const;
    void choose(int i);

    bb::cascades::ListView *m_list;
    bb::cascades::UIConfig *m_ui;
    bb::cascades::Container *m_root;
    QVariantMap m_msg;
    bool m_built;
    // The tap being settled: the option a row tap chose, and whether it landed on a count.
    int m_vote;
    bool m_who;
    QList<Row> m_rows;
};

#endif
