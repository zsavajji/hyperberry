#include "MessageCard.h"

#include <QtCore/qmath.h>

#include <bb/cascades/ActionSet>
#include <bb/cascades/ActiveTextHandler>
#include <bb/cascades/ActiveTextTriggeredEvent>
#include <bb/cascades/Button>
#include <bb/cascades/Container>
#include <bb/cascades/DockLayout>
#include <bb/cascades/ContextMenuHandler>
#include <bb/cascades/FontStyle>
#include <bb/cascades/FontWeight>
#include <bb/cascades/HorizontalAlignment>
#include <bb/cascades/ImageView>
#include <bb/cascades/Label>
#include <bb/cascades/LabelAutoSizeProperties>
#include <bb/cascades/LayoutUpdateHandler>
#include <bb/cascades/ListView>
#include <bb/cascades/ScalingMethod>
#include <bb/cascades/SystemDefaults>
#include <bb/cascades/TapHandler>
#include <bb/cascades/TextContentFlag>
#include <bb/cascades/TextContentProperties>
#include <bb/cascades/TextFormat>
#include <bb/cascades/TextStyleDefinition>
#include <bb/cascades/UIConfig>
#include <bb/cascades/UIPalette>
#include <bb/cascades/VerticalAlignment>

#include "CardStyle.h"
#include "colors.h"
#include "MediaBubble.h"
#include "PollBubble.h"
#include "VoiceBubble.h"

using namespace bb::cascades;

namespace {
// The QML file's name: the translations of MessageItem.qml's strings apply.
const char *const kContext = "MessageItem";
}

MessageCard::MessageCard(ListView *list, bool rich, bool picture)
    : m_list(list)
    , m_ui(list->ui())
    , m_rich(rich)
    , m_pressed(false)
    , m_timePlace(-1)
    , m_timeTop(-1)
    , m_colMax(-1)
    , m_tick(-1)
    , m_downX(0)
    , m_downY(0)
    , m_swipe(0)
    , m_styled(false)
    , m_scale(0)
    , m_body(0)
    , m_small(0)
    , m_sender(0)
    , m_fwd(0)
    , m_fwdIcon(0)
    , m_fwdText(0)
    , m_quote(0)
    , m_bar(0)
    , m_quoteName(0)
    , m_quoteText(0)
    , m_quoteThumb(0)
    , m_label(0)
    , m_join(0)
    , m_voice(0)
    , m_media(0)
    , m_album(0)
    , m_link(0)
    , m_poll(0)
    , m_bang(0)
    , m_chip(0)
    , m_reactions(0)
    , m_edited(Card::tr(kContext, "edited") + " ")
    , m_starMark(QString::fromUtf8("\xE2\x98\x85 "))
    , m_trMark(QString::fromUtf8("\xE2\x87\x84 "))
    , m_reply(0)
    , m_react(0)
    , m_forward(0)
    , m_votes(0)
    , m_copy(0)
    , m_translate(0)
    , m_star(0)
    , m_fave(0)
    , m_faveAt(0)
    , m_faveIn(false)
    , m_info(0)
    , m_edit(0)
    , m_revoke(0)
    , m_cancel(0)
    , m_retry(0)
    , m_deleteMe(0)
{
    // A list item is as wide as its content unless it fills.
    setHorizontalAlignment(HorizontalAlignment::Fill);
    m_root = new Container();
    m_root->setHorizontalAlignment(HorizontalAlignment::Fill);
    m_root->setLeftPadding(Card::du(m_ui, 1.5));
    m_root->setRightPadding(Card::du(m_ui, 1.5));

    // The card: the text column, and the time and ticks where placeTime() puts them, never on a row of their own, so a one-line
    // message is one line tall. The labels in the card set their margins: unset, Cascades puts about 20 px between them.
    m_card = new Container();
    m_card->setHorizontalAlignment(HorizontalAlignment::Fill);
    m_card->setLayout(Card::across());

    // As wide as what it holds, up to the width fillFoot() allows: with a quota it took the whole row. The picture card is the
    // picture's width, so there the column takes what the time leaves.
    m_col = new Container();
    if (picture)
        Card::quota(m_col, 1);

    // The text, and over its last line's end the time: fillColumn() ends the text with blanks as wide as the time, so the line
    // stops short of it, or the blanks wrap and the time has a line to itself, as in Telegram. Filled, so the time is at the
    // column's right edge.
    m_words = new Container();
    m_words->setHorizontalAlignment(HorizontalAlignment::Fill);
    m_words->setTopMargin(0);
    m_words->setLayout(new DockLayout());
    m_text = new Label();
    m_text->setMultiline(true);
    // A mention's link is ours: the system can't open it, so the page does.
    ActiveTextHandler *links = new ActiveTextHandler(m_text);
    m_text->setActiveTextHandler(links);
    connect(links, SIGNAL(triggered(bb::cascades::ActiveTextTriggeredEvent *)), this,
            SLOT(onLink(bb::cascades::ActiveTextTriggeredEvent *)));
    m_words->add(m_text);
    m_col->add(m_words);

    m_timeBox = new Container();
    m_timeBox->setLayout(Card::across());

    // One label for "edited" and the time: a separate one never showed.
    m_time = new Label();
    m_time->setVerticalAlignment(VerticalAlignment::Center);
    m_time->setTextFormat(TextFormat::Plain);
    m_time->textStyle()->setBase(SystemDefaults::TextStyles::smallText());
    m_time->textStyle()->setFontSize(FontSize::PercentageValue);
    m_ticks = new ImageView();
    m_ticks->setVerticalAlignment(VerticalAlignment::Center);
    // 1 du from the time, not the 20 px Cascades puts there.
    m_ticks->setScalingMethod(ScalingMethod::AspectFit);
    m_ticks->setLeftMargin(Card::du(m_ui, 1));
    m_timeBox->add(m_time);
    m_timeBox->add(m_ticks);

    m_card->add(m_col);

    // The foot, BBM's: the accent bar, and over its outer end the tail; the bar runs under the tail, so the tail's slant cuts its
    // end, and its other end has the card's rounded corner (bar_l/bar_r, nine-sliced and tinted).
    m_foot = new Container();
    m_foot->setHorizontalAlignment(HorizontalAlignment::Fill);
    m_foot->setLayout(new DockLayout());
    m_barL = new ImageView();
    m_barL->setHorizontalAlignment(HorizontalAlignment::Fill);
    m_barL->setVerticalAlignment(VerticalAlignment::Top);
    m_barL->setPreferredHeight(Card::du(m_ui, 1));
    m_barL->setImageSource(Card::url("asset:///images/bar_l.amd"));
    m_barR = new ImageView();
    m_barR->setHorizontalAlignment(HorizontalAlignment::Fill);
    m_barR->setVerticalAlignment(VerticalAlignment::Top);
    m_barR->setPreferredHeight(Card::du(m_ui, 1));
    m_barR->setImageSource(Card::url("asset:///images/bar_r.amd"));
    m_tailL = makeTail("asset:///images/tail_l.png");
    m_tailL->setHorizontalAlignment(HorizontalAlignment::Left);
    m_tailR = makeTail("asset:///images/tail_r.png");
    m_tailR->setHorizontalAlignment(HorizontalAlignment::Right);
    m_foot->add(m_barL);
    m_foot->add(m_barR);
    m_foot->add(m_tailL);
    m_foot->add(m_tailR);

    // Cascades has no corner radius: a white nine-slice under the card, tinted as the tail is.
    Container *body = new Container();
    body->setHorizontalAlignment(HorizontalAlignment::Fill);
    body->setLayout(new DockLayout());
    m_bg = new ImageView();
    m_bg->setImageSource(Card::url("asset:///images/card.amd"));
    m_bg->setHorizontalAlignment(HorizontalAlignment::Fill);
    m_bg->setVerticalAlignment(VerticalAlignment::Fill);
    body->add(m_bg);

    if (picture) {
        m_frame = new Container();
        m_frame->setHorizontalAlignment(HorizontalAlignment::Fill);
        m_head = new Container();
        m_head->setHorizontalAlignment(HorizontalAlignment::Fill);
        m_head->setBottomMargin(0);
        m_card->setTopMargin(0);
        m_frame->add(m_head);
        m_frame->add(m_card);
    } else {
        m_frame = m_card;
        m_head = 0;
    }
    body->add(m_frame);

    // A spacer's quota stretches the row across the list and pushes ours right.
    Container *row = new Container();
    row->setHorizontalAlignment(HorizontalAlignment::Fill);
    row->setLayout(Card::across());
    m_gapL = new Container();
    Card::quota(m_gapL, 1);
    m_gapR = new Container();
    Card::quota(m_gapR, 1);
    Container *box = new Container();
    if (picture)
        box->setMaxWidth(Card::width(m_ui));
    box->add(body);
    box->add(m_foot);
    row->add(m_gapL);
    row->add(box);
    row->add(m_gapR);
    m_root->add(row);
    setRoot(m_root);

    // The actions are made at the first populating, which comes just before the menu opens, and their enabled states set at
    // each. The set is the same on every row, with items disabled rather than left out: ActionItem has no visible, and rows are
    // recycled.
    m_menu = new ActionSet();
    addActionSet(m_menu);
    ContextMenuHandler *handler = new ContextMenuHandler(this);
    setContextMenuHandler(handler);
    connect(handler, SIGNAL(populating(bb::cascades::ContextMenuShowingEvent *)), this,
            SLOT(onPopulating()));
    connect(handler, SIGNAL(visualStateChanged(bb::cascades::ContextMenuVisualState::Type)), this,
            SLOT(onMenuState(bb::cascades::ContextMenuVisualState::Type)));
    connect(this, SIGNAL(touch(bb::cascades::TouchEvent *)), this, SLOT(onTouch(bb::cascades::TouchEvent *)));

    if (!connect(list, SIGNAL(foundIdChanged()), this, SLOT(paintBackground())))
        qWarning("cards: the list has no foundIdChanged");

    m_laidHeight = 0;
    m_styleGen = 0;
    m_timeTint = m_tickTint = -1;
    LayoutUpdateHandler *laid = new LayoutUpdateHandler(this);
    connect(laid, SIGNAL(layoutFrameChanged(QRectF)), this, SLOT(onLaidOut(QRectF)));
}

ImageView *MessageCard::makeTail(const char *source)
{
    ImageView *tail = new ImageView();
    tail->setImageSource(Card::url(source));
    tail->setPreferredSize(Card::du(m_ui, 2), Card::du(m_ui, 2));
    tail->setScalingMethod(ScalingMethod::Fill);
    tail->setLeftMargin(0);
    tail->setRightMargin(0);
    return tail;
}

void MessageCard::show(const QVariantMap &msg)
{
    m_msg = msg;
    reportSlide(m_list->property("slideId").toString()); // a reused card that won't be laid out again
    const bool out = flag("out");
    const bool deleted = flag("deleted");

    if (!str("sender").isEmpty() && !m_sender)
        makeSender();
    if (m_msg.value("forwarded").toInt() > 0 && !m_fwd)
        makeForwarded();
    if (!str("quote").isEmpty() && !m_quote)
        makeQuote();
    if (m_rich && !str("label").isEmpty() && !m_label)
        makeLabel();
    if (m_rich && !str("invite").isEmpty() && !deleted && !m_join)
        makeJoin();
    if (m_rich)
        makeBubbles();
    if (out && m_msg.value("state").toInt() == 4 && !m_bang)
        makeBang();
    if (m_msg.value("reactionCount").toInt() > 0 && !m_chip)
        makeChip();
    restyle();

    m_gapL->setVisible(out);
    m_gapR->setVisible(!out);
    fillColumn();
    if (m_rich)
        fillBubbles();
    fillFoot();
    fillMenu();
    paintBackground();
}

void MessageCard::select(bool)
{
}

void MessageCard::activate(bool activated)
{
    m_pressed = activated;
    paintBackground();
}

void MessageCard::reset(bool, bool activated)
{
    m_pressed = activated;
    paintBackground();
}

void MessageCard::makeSender()
{
    m_sender = new Label();
    m_sender->setBottomMargin(Card::du(m_ui, 0.5) + m_ui->px(2));
    m_sender->textStyle()->setFontWeight(FontWeight::Bold);
    (m_head ? m_head : m_col)->insert(0, m_sender);
    m_styled = false;
}

// After the voice, media and album bubbles, before the text.
void MessageCard::makeLabel()
{
    m_label = new Label();
    m_label->setTopMargin(0);
    m_label->setBottomMargin(0);
    m_label->textStyle()->setFontStyle(FontStyle::Italic);
    m_col->insert(m_col->indexOf(m_words), m_label);
    m_styled = false;
}

void MessageCard::makeJoin()
{
    m_join = new Button();
    m_join->setTopMargin(Card::du(m_ui, 1));
    m_join->setHorizontalAlignment(HorizontalAlignment::Fill);
    m_join->setText(Card::tr(kContext, "Join group"));
    connect(m_join, SIGNAL(clicked()), this, SLOT(onJoin()));
    place(m_join, m_poll);
}

void MessageCard::makeBang()
{
    m_bang = new Label();
    m_bang->setVerticalAlignment(VerticalAlignment::Center);
    m_bang->setText("!");
    m_bang->textStyle()->setBase(SystemDefaults::TextStyles::subtitleText());
    m_bang->textStyle()->setFontWeight(FontWeight::Bold);
    m_bang->textStyle()->setColor(Card::color("#FF3333"));
    m_timeBox->add(m_bang);
}

void MessageCard::fillColumn()
{
    const bool deleted = flag("deleted");
    const QString sender = str("sender");
    if (m_sender) {
        m_sender->setVisible(!sender.isEmpty());
        if (!sender.isEmpty()) {
            const QString tint = Card::bright(m_list) ? onBright(str("senderColor")) : str("senderColor");
            m_sender->setText(drawable(sender));
            m_sender->textStyle()->setColor(Card::color(tint.isEmpty() ? QString("#FFFFFF") : tint));
        }
    }

    // WhatsApp's "many times" is a score of 5 and up.
    const int fwd = deleted ? 0 : m_msg.value("forwarded").toInt();
    if (m_fwd) {
        m_fwd->setVisible(fwd > 0);
        if (fwd > 0) {
            m_fwdText->setText(fwd >= 5 ? Card::tr(kContext, "Forwarded many times") : Card::tr(kContext, "Forwarded"));
            m_fwdIcon->setImageSource(Card::url(fwd >= 5 ? "asset:///images/forward_many.png" : "asset:///images/forward.png"));
        }
    }

    const QString quote = str("quote");
    if (m_quote) {
        m_quote->setVisible(!quote.isEmpty());
        if (!quote.isEmpty()) {
            const QString name = str("quoteName");
            const QString tint = Card::bright(m_list) ? onBright(str("quoteColor")) : str("quoteColor");
            m_quote->setBackground(Card::color(Card::quoteTint(m_list)));
            const bool story = flag("quoteStory");
            m_quoteName->setVisible(story || !name.isEmpty());
            m_quoteName->setText(story ? Card::tr(kContext, "Story") : drawable(name));
            m_quoteName->textStyle()->setColor(tint.isEmpty() || story ? m_ui->palette()->primary() : Card::color(tint));
            m_quoteText->setText(drawable(quote));
            const bool thumb = story && flag("hasQuoteThumb");
            m_quoteThumb->setVisible(thumb);
            if (thumb)
                m_quoteThumb->setImage(m_msg.value("quoteThumb").value<Image>());
        }
    }

    if (m_label) {
        const QString label = str("label");
        m_label->setVisible(!label.isEmpty());
        if (!label.isEmpty())
            m_label->setText(label);
    }

    // With mentions or WhatsApp's styles the html has them linked or styled (MessageKinds::html, which drops the keycaps too);
    // else the plain text. Links, numbers and addresses are tappable, opened by the system, but not on a deleted message's note.
    // Our links in WhatsApp's link blue for the theme: ActiveText's primary colour is green on our green bubble.
    QString html = str("html");
    if (flag("out"))
        html.replace("<a href=", Card::bright(m_list) ? "<a style=\"color:#027eb5\" href=" : "<a style=\"color:#53bdeb\" href=");
    const QString text = str("text");
    if (m_rich)
        m_words->setVisible(!text.isEmpty());
    // Room for the time at the last line's end: U+2800, the blank Braille cell, which only the phone's fallback font has (DejaVu
    // Sans, 0.73 em: 3.2 du at 100 % on the Q10). It isn't a space, so the line keeps it, and the run wraps as a word does.
    // Right-to-left text ends at the left, so there the blanks take a line of their own.
    // One to three emoji alone (bigEmoji) are drawn big: 3 times the body size for one, 2.5 for two, 2 for three. Set on every
    // fill, since restyle() sets the body size only when it changed. The blanks grow with it.
    const int big = m_msg.value("bigEmoji").toInt();
    const float grow = big > 0 ? 3.5f - 0.5f * big : 1;
    m_text->textStyle()->setFontSizeValue(qRound(m_body * grow));
    QString room = text.section('\n', -1).isRightToLeft() ? QString(html.isEmpty() ? "\n" : "<br/>") : QString(" ");
    room += QString(qCeil((timeWidth() + Card::du(m_ui, 0.5)) / Card::du(m_ui, 3.1 * m_scale * grow)), QChar(0x2800));
    m_text->setTextFormat(html.isEmpty() ? TextFormat::Plain : TextFormat::Html);
    m_text->setText((html.isEmpty() ? drawable(text) : html) + room);
    m_text->content()->setFlags(deleted ? TextContentFlag::Default : TextContentFlag::ActiveText);
    m_text->textStyle()->setFontStyle(deleted ? FontStyle::Italic : FontStyle::Default);
    m_text->textStyle()->setColor(deleted ? Card::quiet(m_list, m_ui) : Card::text(m_list, m_ui));

    if (m_join)
        m_join->setVisible(!str("invite").isEmpty() && !deleted);

    if (m_head) {
        m_head->setVisible(!sender.isEmpty() || fwd > 0 || !quote.isEmpty());
        m_card->setVisible(!text.isEmpty() || !str("label").isEmpty() || str("media").isEmpty());
    }
}

QString MessageCard::timeLead() const
{
    return (flag("starred") ? m_starMark : QString()) + (flag("translated") ? m_trMark : QString()) + (flag("edited") ? m_edited : QString());
}

// The time and ticks' width, which can't be asked, reckoned a little over: 1.55 du a character at 100 % (117 px for "11:16 PM"
// on the Q10 at 85 %), the two ticks' 3.6 du and their 1 du margin, and the "!" with the 2.5 du before it.
// ponytail: a reckoning; a time wider than it (a script with wide digits) touches the text's end.
float MessageCard::timeWidth() const
{
    const bool out = flag("out");
    const int state = m_msg.value("state").toInt();
    const int chars = str("time").size() + timeLead().size();
    return chars * Card::du(m_ui, 1.55 * m_scale) + (out && state < 4 ? Card::du(m_ui, 1 + 3.6 * m_scale) : 0)
           + (out && state == 4 ? Card::du(m_ui, 4) : 0);
}

// A new message at the bottom: the page names its row in slideId when it goes in, and the card that shows it reports each
// height it is laid out at (slideMeasured): a text's first layout can come before its lines wrap, so the page slides once the
// height has held. Read here rather than in show(): the list may make the card before the page has named the row.
void MessageCard::onLaidOut(const QRectF &frame)
{
    m_laidHeight = frame.height();
    reportSlide(m_list->property("slideId").toString());
}

// Also from show() and MessageCards::slideRow: a card reused at the same size and place isn't laid out again, so it says its
// last height itself; a layout that follows with another height reports again, and the page slides by the latest.
void MessageCard::reportSlide(const QString &id)
{
    if (id.isEmpty() || id != str("id") || m_laidHeight <= 0)
        return;
    Card::call(m_list, "slideMeasured", m_laidHeight);
}
