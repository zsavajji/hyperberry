#include "MessageCard.h"

#include <bb/cascades/ActionItem>
#include <bb/cascades/ActionSet>
#include <bb/cascades/ActiveTextTriggeredEvent>
#include <bb/cascades/Container>
#include <bb/cascades/DeleteActionItem>
#include <bb/cascades/ListView>
#include <bb/cascades/Shortcut>
#include <bb/cascades/TouchEvent>

#include "AlbumBubble.h"
#include "CardStyle.h"
#include "Invites.h"
#include "VoiceBubble.h"

using namespace bb::cascades;

namespace {
// The QML file's name: the translations of MessageItem.qml's strings apply.
const char *const kContext = "MessageItem";
}

// The menu's title is when the message was sent, the day in full; ours have their state under it, in words, since the title
// cannot hold the ticks' pictures.
void MessageCard::fillMenu()
{
    m_menu->setTitle(str("stamp"));
    QString state;
    if (flag("out")) {
        switch (m_msg.value("state").toInt()) {
        case 0: state = Card::tr(kContext, "Sending"); break;
        case 1: state = Card::tr(kContext, "Sent"); break;
        case 2: state = Card::tr(kContext, "Delivered"); break;
        case 3: state = Card::tr(kContext, "Read"); break;
        default: state = Card::tr(kContext, "Not sent"); break;
        }
    }
    if (flag("edited"))
        state = state.isEmpty() ? Card::tr(kContext, "Edited") : state + QString::fromUtf8(" \xC2\xB7 ") + Card::tr(kContext, "Edited");
    m_menu->setSubtitle(state);
}

// The album member the menu was opened on; the message itself (an album's is its first) when there is none.
QVariantMap MessageCard::picked() const
{
    foreach (const QVariant &member, m_msg.value("album").toList()) {
        if (member.toMap().value("id").toString() == m_picked)
            return member.toMap();
    }
    return m_msg;
}

void MessageCard::onPopulating()
{
    // A touch that moved (a scroll, m_swipe) pressed no picture.
    m_picked = m_album && m_swipe == 0 ? m_album->pressedId() : QString();
    if (!m_reply)
        makeActions();
    setKeys(true);
    const bool deleted = flag("deleted");
    const bool readOnly = flag("readOnly");
    // A bubble of the outbox has no row in the engine yet (it answers not_found to a reply, reaction, star, forward, translation
    // or favourite of it): its menu is a sent message's, with those actions disabled.
    const bool outbox = flag("outbox");
    m_reply->setEnabled(!deleted && !readOnly && !outbox);
    m_react->setEnabled(!deleted && !readOnly && !outbox);
    const QVariantMap one = picked();
    m_forward->setEnabled(one.value("forwardable").toBool() && !one.value("outbox").toBool());
    if (m_votes)
        m_votes->setEnabled(flag("poll") && !deleted);
    m_copy->setEnabled(!deleted && !str("text").isEmpty());
    m_translate->setEnabled(flag("canTranslate") && !outbox);
    m_translate->setTitle(Card::tr(kContext, flag("translated") ? "Show original" : "Translate"));
    const bool starred = flag("starred");
    m_star->setTitle(Card::tr(kContext, starred ? "Unstar" : "Star"));
    m_star->setImageSource(Card::url(starred ? "asset:///images/unstar_action.png" : "asset:///images/star_action.png"));
    m_star->setEnabled(!deleted && !outbox);
    // A sticker row (a name, not deleted) offers its favourite action.
    const bool sticker = !deleted && !str("sticker").isEmpty();
    if (sticker != m_faveIn) {
        if (sticker)
            m_menu->insert(m_faveAt, m_fave);
        else
            m_menu->remove(m_fave);
        m_faveIn = sticker;
    }
    m_fave->setTitle(Card::tr(kContext, flag("fave") ? "Remove from favourites" : "Add to favourites"));
    m_fave->setEnabled(sticker && !outbox); // out of the menu, its letter stays off too
    m_info->setEnabled(flag("out") && !deleted && !readOnly && !outbox);
    m_edit->setEnabled(flag("editable") && !outbox);
    m_revoke->setEnabled(flag("revocable"));
    m_cancel->setEnabled(flag("out") && !deleted && m_msg.value("state").toInt() == 0);
    m_retry->setEnabled(flag("out") && !deleted && m_msg.value("state").toInt() == 4);
    m_deleteMe->setEnabled(!readOnly);
}

// The menu's letters, as the Hub's: on from populating, which the menu reads them at, until it hides. Left on, they ate the
// letters typed into the page.
void MessageCard::setKeys(bool on)
{
    foreach (AbstractShortcut *key, m_keys)
        key->setEnabled(on);
}

void MessageCard::onMenuState(ContextMenuVisualState::Type state)
{
    if (state != ContextMenuVisualState::Hidden)
        return;
    setKeys(false);
    if (m_album)
        m_album->release();
}

ActionItem *MessageCard::action(const char *title, const char *icon, const char *slot, const char *key)
{
    ActionItem *item = new ActionItem();
    item->setTitle(Card::tr(kContext, title));
    item->setImageSource(Card::url(icon));
    connect(item, SIGNAL(triggered()), this, slot);
    Shortcut *shortcut = Shortcut::create().key(key);
    shortcut->setEnabled(false);
    item->addShortcut(shortcut);
    m_keys << shortcut;
    m_menu->add(item);
    return item;
}

void MessageCard::makeActions()
{
    m_reply = action("Reply", "file:///usr/share/icons/bb_action_reply.png", SLOT(onReply()), "r");
    m_react = action("React", "asset:///images/emoji.png", SLOT(onReact()), "a");
    m_forward = action("Forward", "file:///usr/share/icons/bb_action_forward.png", SLOT(onForward()), "f");
    if (m_rich)
        m_votes = action("View votes", "file:///usr/share/icons/ic_accept.png", SLOT(onVotes()), "v");
    // /usr/share/icons has no copy icon: this one is the stock Text Messages app's.
    m_copy = action("Copy", "asset:///images/copy.png", SLOT(onCopy()), "c");
    m_translate = action("Translate", "asset:///images/translate_action.png", SLOT(onTranslate()), "t");
    m_star = action("Star", "asset:///images/star_action.png", SLOT(onStar()), "s");
    // A sticker's: out of the menu until onPopulating finds a sticker.
    m_faveAt = m_menu->count();
    m_fave = action("Add to favourites", "asset:///images/heart.png", SLOT(onFave()), "o");
    m_menu->remove(m_fave);
    m_info = action("Message info", "asset:///images/tick_action.png", SLOT(onInfo()), "i");
    m_edit = action("Edit", "file:///usr/share/icons/ic_edit.png", SLOT(onEdit()), "e");
    m_revoke = action("Delete for everyone", "file:///usr/share/icons/bb_action_delete.png",
                      SLOT(onRevoke()), "x");
    m_cancel = action("Cancel sending", "file:///usr/share/icons/bb_action_delete.png", SLOT(onCancel()), "n");
    m_retry = action("Retry", "asset:///images/retry.png", SLOT(onRetry()), "y");
    // "Delete for me" is a DeleteActionItem, which the system puts last.
    m_deleteMe = new DeleteActionItem();
    m_deleteMe->setTitle(Card::tr(kContext, "Delete for me"));
    connect(m_deleteMe, SIGNAL(triggered()), this, SLOT(onDeleteMe()));
    Shortcut *key = Shortcut::create().key("d");
    key->setEnabled(false);
    m_deleteMe->addShortcut(key);
    m_keys << key;
    m_menu->add(m_deleteMe);
}

void MessageCard::onReply() { Card::call(m_list, "reply", m_msg); }

// A tap on a quote that is a story: the page plays it. Any other quote: the page goes to the message it quotes.
void MessageCard::onQuote()
{
    if (flag("quoteStory"))
        Card::call(m_list, "openStory", m_msg);
    else if (!str("quoteId").isEmpty())
        Card::call(m_list, "openQuote", m_msg);
}

// Swipe left to reply: the card follows the finger up to 56 px left; let go past 36 px and it replies. Either way it slides
// back. A touch that moves up or down first is the list's scroll, and the card stays put. The release counts where the finger
// left, not the card's last move: a quick flick's last move is short of where it ends.
void MessageCard::onTouch(TouchEvent *event)
{
    const float full = 56;
    const float enough = 36;
    if (event->isDown()) {
        m_downX = event->windowX(); // the window's: the card's own coordinates move with it
        m_downY = event->windowY();
        m_swipe = 0;
        return;
    }
    const float dx = event->windowX() - m_downX;
    const float dy = event->windowY() - m_downY;
    if (event->isMove()) {
        if (m_swipe == 0 && qMax(qAbs(dx), qAbs(dy)) > Card::du(m_ui, 2)) {
            // A drag along a voice note's waveform is its seek, which has taken the touch already.
            m_swipe = (dx < 0 && qAbs(dx) > qAbs(dy) && !flag("deleted") && !flag("readOnly")
                       && !(m_voice && m_voice->scrubbing())) ? 1 : -1;
            if (m_swipe == 1)
                m_slide = ImplicitAnimationController::create(m_root, "translationX").enabled(false);
        }
        if (m_swipe == 1)
            m_root->setTranslationX(qBound(-full, dx, 0.0f));
        return;
    }
    if (m_swipe != 1) // up or cancel
        return;
    m_swipe = 0;
    // A cancel counts as a let-go: it is the list taking the touch once a long swipe drifts up or down.
    const bool reply = qMin(dx, m_root->translationX()) <= -enough;
    m_slide = ImplicitAnimationController();
    m_root->setTranslationX(0);
    if (reply)
        onReply();
}
void MessageCard::onReact() { Card::call(m_list, "react", m_msg); }
void MessageCard::onForward() { Card::call(m_list, "forward", m_msg, m_picked); }
void MessageCard::onVotes() { Card::call(m_list, "showVoters", str("votesText")); }
void MessageCard::onCopy() { Card::call(m_list, "copy", str("text")); }
void MessageCard::onTranslate() { Card::call(m_list, "translate", m_msg); }
void MessageCard::onStar() { Card::call(m_list, "star", m_msg); }
void MessageCard::onFave() { Card::call(m_list, "fave", m_msg); }
void MessageCard::onEdit() { Card::call(m_list, "edit", m_msg); }
void MessageCard::onRevoke() { Card::call(m_list, "deleteForEveryone", str("id")); }
void MessageCard::onCancel() { Card::call(m_list, "cancelSending", str("id")); }
void MessageCard::onRetry() { Card::call(m_list, "retrySending", str("id")); }
void MessageCard::onDeleteMe() { Card::call(m_list, "deleteForMe", str("id")); }
void MessageCard::onInfo() { Card::call(m_list, "showInfo", str("id")); }
void MessageCard::onWho() { Card::call(m_list, "whoReacted", str("id")); }

Invites *MessageCard::joiner() const
{
    return qobject_cast<Invites *>(qvariant_cast<QObject *>(m_list->property("joiner")));
}

void MessageCard::onJoin()
{
    Invites *invites = joiner();
    if (invites)
        invites->openCard(str("invite"), str("id"), str("text").split("\n").first());
    else
        Card::call(m_list, "openApp"); // the Hub card has no invites: the app joins
}

void MessageCard::onLink(ActiveTextTriggeredEvent *event)
{
    const QString href = event->href().toString();
    if (href.startsWith("hbmention:")) {
        event->abort(); // ours: the system can't open it
        Card::call(m_list, "openPerson", href.mid(10), event->text());
        return;
    }
    Invites *invites = joiner();
    if (invites && invites->openLink(href))
        event->abort(); // a group or channel invite: it's asked here, not in the browser
}
