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

// Pressed: the page's pressColor. A search match: the primary colour at 20 % over the page, so it reads in both themes. Else,
// on Bright, the list's ownColor and theirColor, else the page's own colour; a sticker has none, it sits on the page.
void MessageCard::paintBackground()
{
    const QString found = Card::foundId(m_list);
    const bool match = !found.isEmpty() && found == str("id");
    const QString own = flag("out") ? Card::ownColor(m_list) : Card::theirColor(m_list);
    const bool shown = m_pressed || match || str("media") != "sticker";
    const QString key = (m_pressed ? "p" + Card::pressColor(m_list) : match ? QString("m")
                         : own.isEmpty() ? "t" + QString::number(m_styleGen) : own) + (shown ? "1" : "0");
    if (key == m_bgKey)
        return;
    m_bgKey = key;
    const Color c = m_pressed ? Card::color(Card::pressColor(m_list))
                  : match ? Card::color("#331bd862")
                  : !own.isEmpty() ? Card::color(own) : m_ui->palette()->plain();
    m_bg->setVisible(shown);
    m_bg->setFilterColor(c);
    m_tailL->setFilterColor(c);
    m_tailR->setFilterColor(c);
}

// Everything the text size and the theme's colours decide, set again only when one of them changed or a part was made. The gap
// goes above each card: in the bottom-to-top list that also spaces the first card from its day's header.
void MessageCard::restyle()
{
    const float scale = Card::textScale(m_list);
    const int body = Card::bodySize(m_list);
    const int small = Card::smallSize(m_list);
    const Color plain = m_ui->palette()->plain();
    if (m_styled && scale == m_scale && body == m_body && small == m_small && plain == m_plain)
        return;
    m_styled = true;
    ++m_styleGen;
    m_scale = scale;
    m_body = body;
    m_small = small;
    m_plain = plain;

    const Color quiet = Card::quiet(m_list, m_ui);
    const QString theirs = Card::theirBar(m_list);
    m_barL->setFilterColor(theirs.isEmpty() ? quiet : Card::color(theirs));
    m_barR->setFilterColor(m_ui->palette()->primary());
    const float side = Card::side(m_ui, scale);
    m_root->setTopPadding(Card::du(m_ui, 1.5 * scale));
    m_card->setLeftPadding(side);
    m_card->setRightPadding(side);
    m_card->setTopPadding(Card::du(m_ui, 1 * scale));
    m_card->setBottomPadding(Card::du(m_ui, 1 * scale) + m_ui->px(2));
    if (m_head) {
        m_head->setLeftPadding(side);
        m_head->setRightPadding(side);
        m_head->setTopPadding(Card::du(m_ui, 1 * scale));
        m_head->setBottomPadding(Card::du(m_ui, 1 * scale) + m_ui->px(2));
    }
    Card::style(m_text, m_list, body);
    // 72 % of SmallText, about two thirds of the body text.
    m_time->textStyle()->setFontSizeValue(qRound(72 * scale * (Card::zoom() > 1 ? 1.1f : 1))); // the text's 1.1 on the Passport
    m_tick = -1;
    if (m_sender)
        Card::style(m_sender, m_list, small);
    if (m_fwd) {
        Card::style(m_fwdText, m_list, small);
        m_fwdText->textStyle()->setFontStyle(FontStyle::Italic);
        m_fwdText->textStyle()->setColor(quiet);
        m_fwdIcon->setFilterColor(quiet);
        m_fwdIcon->setPreferredSize(Card::du(m_ui, 2.2 * scale), Card::du(m_ui, 2.2 * scale));
    }
    if (m_quote) {
        m_bar->setBackground(m_ui->palette()->primary());
        Card::style(m_quoteName, m_list, small);
        Card::style(m_quoteText, m_list, small);
        m_quoteText->textStyle()->setColor(quiet);
    }
    if (m_label) {
        Card::style(m_label, m_list, body);
        m_label->textStyle()->setColor(quiet);
    }
    if (m_chip) {
        m_chip->setBackground(plain);
        m_chip->setLeftPadding(side);
        Card::style(m_reactions, m_list, body);
    }
}

void MessageCard::makeForwarded()
{
    m_fwd = new Container();
    m_fwd->setLayout(Card::across());
    m_fwd->setTopMargin(0);
    m_fwd->setBottomMargin(Card::du(m_ui, 0.5));
    m_fwdIcon = new ImageView();
    m_fwdIcon->setVerticalAlignment(VerticalAlignment::Center);
    m_fwdIcon->setScalingMethod(ScalingMethod::AspectFit);
    m_fwdIcon->setLoadEffect(ImageViewLoadEffect::None);
    m_fwdIcon->setRightMargin(Card::du(m_ui, 0.5));
    m_fwdText = new Label();
    m_fwdText->setVerticalAlignment(VerticalAlignment::Center);
    m_fwd->add(m_fwdIcon);
    m_fwd->add(m_fwdText);
    (m_head ? m_head : m_col)->insert(m_sender ? 1 : 0, m_fwd);
    m_styled = false;
}

void MessageCard::makeQuote()
{
    m_quote = new Container();
    m_quote->setHorizontalAlignment(HorizontalAlignment::Fill);
    m_quote->setTopMargin(0);
    m_quote->setBottomMargin(Card::du(m_ui, 0.5));
    m_quote->setLayout(Card::across());

    m_bar = new Container();
    m_bar->setVerticalAlignment(VerticalAlignment::Fill);
    m_bar->setMinWidth(Card::du(m_ui, 0.5));
    m_bar->setMaxWidth(Card::du(m_ui, 0.5));

    // No quota: it stretched the card to its widest, and the quote is as wide as its words or the card. The bar's least width
    // keeps it: a two-line quote squeezed it to nothing while it had only a preferred one.
    Container *words = new Container();
    words->setLeftMargin(Card::du(m_ui, 1));
    words->setRightPadding(Card::du(m_ui, 1));
    words->setTopPadding(Card::du(m_ui, 0.5));
    words->setBottomPadding(Card::du(m_ui, 0.5));

    m_quoteName = new Label();
    m_quoteName->setBottomMargin(0);
    m_quoteName->textStyle()->setFontWeight(FontWeight::Bold);
    m_quoteText = new Label();
    m_quoteText->setTopMargin(0);
    m_quoteText->setMultiline(true);
    m_quoteText->autoSize()->setMaxLineCount(2);

    words->add(m_quoteName);
    words->add(m_quoteText);
    m_quote->add(m_bar);
    m_quote->add(words);
    m_quoteThumb = new ImageView();
    m_quoteThumb->setVerticalAlignment(VerticalAlignment::Center);
    m_quoteThumb->setPreferredWidth(Card::du(m_ui, 8));
    m_quoteThumb->setPreferredHeight(Card::du(m_ui, 8));
    m_quoteThumb->setMinWidth(Card::du(m_ui, 8));
    m_quoteThumb->setScalingMethod(ScalingMethod::AspectFill);
    m_quoteThumb->setLoadEffect(ImageViewLoadEffect::None);
    m_quoteThumb->setVisible(false);
    m_quote->add(m_quoteThumb);
    TapHandler *tap = new TapHandler(m_quote);
    m_quote->addGestureHandler(tap);
    connect(tap, SIGNAL(tapped(bb::cascades::TapEvent *)), this, SLOT(onQuote()));
    (m_head ? m_head : m_col)->insert((m_sender ? 1 : 0) + (m_fwd ? 1 : 0), m_quote);
    m_styled = false;
}

// The reactions, under the card at its outer edge, with the card's own left padding so theirs line up with its text.
void MessageCard::makeChip()
{
    m_chip = new Container();
    m_chip->setHorizontalAlignment(HorizontalAlignment::Left);
    m_chip->setTopMargin(Card::du(m_ui, 0.5));
    m_chip->setRightPadding(Card::du(m_ui, 1));
    m_chip->setTopPadding(Card::du(m_ui, 0.5));
    m_chip->setBottomPadding(Card::du(m_ui, 0.5));
    TapHandler *tap = new TapHandler(m_chip);
    m_chip->addGestureHandler(tap);
    connect(tap, SIGNAL(tapped(bb::cascades::TapEvent *)), this, SLOT(onWho()));

    m_reactions = new Label();
    m_reactions->setTopMargin(0);
    m_reactions->setBottomMargin(0);
    m_chip->add(m_reactions);
    m_root->add(m_chip);
    m_styled = false;
}

void MessageCard::fillFoot()
{
    const bool out = flag("out");
    const int state = m_msg.value("state").toInt();
    const QString timeText = timeLead() + str("time");
    if (timeText != m_timeText) {
        m_timeText = timeText;
        m_time->setText(timeText);
    }
    // Top-aligned boxes put the time's baseline above the first line's: 7 px under a name or quote (small), 12 px under body
    // text, measured on the Q10 at 85 % and 105 % and scaled with the text size setting; 4 px more since the time is at 72 %,
    // reckoned, not measured.
    // ponytail: linear in the scale, not measured at 90-140 %.
    const bool small = !m_head && (!str("sender").isEmpty() || (!flag("deleted") && m_msg.value("forwarded").toInt() > 0) || !str("quote").isEmpty());
    const bool onPicture = m_head && !m_card->isVisible();
    const int place = onPicture ? 2 : m_words->isVisible() ? 1 : m_voice && flag("voice") ? 3 : 0;
    placeTime(place);
    const float top = onPicture ? Card::du(m_ui, 0.5) : place == 0 ? m_ui->px((small ? 11 : 16) * m_scale * Card::pxZoom()) : 0;
    if (top != m_timeTop) {
        m_timeTop = top;
        m_timeBox->setTopPadding(top);
    }
    const bool bright = Card::bright(m_list);
    const int tint = (onPicture ? 1 : 0) | (bright ? 2 : 0) | (m_styleGen << 3);
    if (tint != m_timeTint) {
        m_timeTint = tint;
        m_time->textStyle()->setColor(onPicture ? Color::White : Card::quiet(m_list, m_ui));
    }

    const bool ticked = out && state < 4;
    m_ticks->setVisible(ticked);
    if (ticked) {
        const int tick = state == 0 ? 0 : state == 1 ? 1 : 2;
        if (tick != m_tick) {
            m_tick = tick;
            // 2.8 du tall at 100 %, 25 px on the Q10, under the images' 27 px so they aren't blown up; the two ticks are wider.
            m_ticks->setPreferredSize(Card::du(m_ui, (tick == 2 ? 3.6 : 2.8) * m_scale), Card::du(m_ui, 2.8 * m_scale));
            m_ticks->setImageSource(Card::url(tick == 0 ? "asset:///images/clock.png"
                                        : tick == 1 ? "asset:///images/tick.png" : "asset:///images/ticks.png"));
        }
        // Read: a green that stands out on our green card: #007a33 on Bright's #d9fdd2 (4.9:1), #3df07f on Dark's #1D5C43 (5.2:1) and
        // on a picture's dark chip.
        const int tickTint = tint | (state == 3 ? 4 : 0);
        if (tickTint != m_tickTint) {
            m_tickTint = tickTint;
            m_ticks->setFilterColor(state == 3 ? Color::fromARGB(bright && !onPicture ? 0xff007a33 : 0xff3df07f)
                                    : onPicture ? Color::White : Card::quiet(m_list, m_ui));
        }
    }
    if (m_bang)
        m_bang->setVisible(out && state == 4);

    // The column's width at most: the card's less its paddings, and less the time when that is beside it. Without it a long text
    // asks for the whole row and the stack takes the excess from both, so the time is cut.
    if (!m_head) {
        const float most = Card::width(m_ui) - 2 * Card::side(m_ui, m_scale)
                           - (place == 0 ? Card::du(m_ui, 1) + timeWidth() : 0);
        if (most != m_colMax) {
            m_colMax = most;
            m_col->setMaxWidth(most);
        }
    }

    m_barL->setVisible(!out);
    m_barR->setVisible(out);
    m_foot->setVisible(str("media") != "sticker");
    m_tailL->setVisible(!out);
    m_tailR->setVisible(out);

    const int count = m_msg.value("reactionCount").toInt();
    if (m_chip) {
        m_chip->setVisible(count > 0);
        m_chip->setHorizontalAlignment(out ? HorizontalAlignment::Right : HorizontalAlignment::Left);
        if (count > 0)
            m_reactions->setText(drawable(str("reactions")) + (count > 1 ? QString(" %1").arg(count) : QString()));
    }
}

void MessageCard::placeTime(int place)
{
    if (place == m_timePlace)
        return;
    Container *const homes[] = { m_card, m_words, m_media ? m_media->stamp() : 0, m_voice ? m_voice->stamp() : 0 };
    if (m_timePlace >= 0)
        homes[m_timePlace]->remove(m_timeBox);
    homes[place]->add(m_timeBox);
    m_timePlace = place;

    const bool onPicture = place == 2;
    const float chip = onPicture ? Card::du(m_ui, 1) : 0;
    m_timeBox->setHorizontalAlignment(place == 1 ? HorizontalAlignment::Right : HorizontalAlignment::Left);
    m_timeBox->setVerticalAlignment(place == 1 ? VerticalAlignment::Bottom : VerticalAlignment::Top);
    m_timeBox->setLeftMargin(place == 0 ? Card::du(m_ui, 1) : 0);
    m_timeBox->setLeftPadding(chip);
    m_timeBox->setRightPadding(chip);
    m_timeBox->setBottomPadding(onPicture ? Card::du(m_ui, 0.5) : 0);
    if (onPicture)
        m_timeBox->setBackground(Card::color("#80000000"));
    else
        m_timeBox->resetBackground();
}
