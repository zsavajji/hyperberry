#include "MediaBubble.h"

#include <bb/cascades/ActivityIndicator>
#include <bb/cascades/Container>
#include <bb/cascades/DockLayout>
#include <bb/cascades/FontSize>
#include <bb/cascades/FontStyle>
#include <bb/cascades/FontWeight>
#include <bb/cascades/HorizontalAlignment>
#include <bb/cascades/Image>
#include <bb/cascades/ImageView>
#include <bb/cascades/ImageViewLoadEffect>
#include <bb/cascades/Label>
#include <bb/cascades/ListView>
#include <bb/cascades/ScalingMethod>
#include <bb/cascades/SystemDefaults>
#include <bb/cascades/TapHandler>
#include <bb/cascades/TextFormat>
#include <bb/cascades/TextStyleDefinition>
#include <bb/cascades/UIConfig>
#include <bb/cascades/UIPalette>
#include <bb/cascades/VerticalAlignment>
#include <QStringList>
#include <QUrl>

#include "CardStyle.h"
#include "MessageModel.h"
#include "Settings.h"
#include "StickerPlayer.h"

using namespace bb::cascades;

namespace {

// The QML file's name: the translations of MediaBubble.qml's strings apply.
const char *const kContext = "MediaBubble";

Label *docked(HorizontalAlignment::Type horizontal, VerticalAlignment::Type vertical)
{
    Label *label = new Label();
    label->setHorizontalAlignment(horizontal);
    label->setVerticalAlignment(vertical);
    label->setTextFormat(TextFormat::Plain);
    return label;
}

Container *cover()
{
    Container *box = new Container();
    box->setHorizontalAlignment(HorizontalAlignment::Fill);
    box->setVerticalAlignment(VerticalAlignment::Fill);
    box->setLayout(new DockLayout());
    return box;
}

ActivityIndicator *spinner()
{
    ActivityIndicator *spin = new ActivityIndicator();
    spin->setHorizontalAlignment(HorizontalAlignment::Center);
    spin->setVerticalAlignment(VerticalAlignment::Center);
    return spin;
}

ImageView *ring(float size)
{
    ImageView *image = new ImageView();
    image->setHorizontalAlignment(HorizontalAlignment::Center);
    image->setVerticalAlignment(VerticalAlignment::Center);
    image->setPreferredSize(size, size);
    image->setVisible(false);
    return image;
}

}

MediaBubble::MediaBubble(ListView *list, bool wide)
    : m_list(list)
    , m_ui(list->ui())
    , m_picture(false)
    , m_sticker(false)
    , m_wide(0)
    , m_styled(false)
    , m_body(0)
    , m_small(0)
{
    setTopMargin(0);
    m_root = new Container();
    TapHandler *tap = new TapHandler(m_root);
    m_root->addGestureHandler(tap);
    connect(tap, SIGNAL(tapped(bb::cascades::TapEvent *)), this, SLOT(onTap()));

    m_photo = new Container();
    m_photo->setLayout(new DockLayout());
    if (wide) {
        m_wide = Card::width(m_ui);
        m_photo->setHorizontalAlignment(HorizontalAlignment::Fill);
    }
    m_photo->setPreferredWidth(wide ? m_wide : Card::du(m_ui, 40));
    m_thumb = new ImageView();
    m_thumb->setHorizontalAlignment(HorizontalAlignment::Fill);
    m_thumb->setVerticalAlignment(VerticalAlignment::Fill);
    m_thumb->setScalingMethod(ScalingMethod::AspectFill);
    m_thumb->setLoadEffect(ImageViewLoadEffect::None);

    m_none = cover();
    m_noneText = docked(HorizontalAlignment::Center, VerticalAlignment::Center);
    m_none->add(m_noneText);

    // Not the U+25B6 glyph: it renders as an emoji.
    m_play = new ImageView();
    m_play->setHorizontalAlignment(HorizontalAlignment::Center);
    m_play->setVerticalAlignment(VerticalAlignment::Center);
    m_play->setPreferredSize(Card::du(m_ui, 12), Card::du(m_ui, 12));
    m_play->setImageSource(Card::url("asset:///images/play.png"));
    m_play->setOpacity(0.85f);
    // The length as the time on a picture (MessageCard::placeTime): a chip of black at 50 %, 1 du in from its corner (padding:
    // a docked label's margins are ignored), the time's text size. At the left in the picture card: the time takes the right.
    m_lengthBox = new Container();
    m_lengthBox->setHorizontalAlignment(wide ? HorizontalAlignment::Left : HorizontalAlignment::Right);
    m_lengthBox->setVerticalAlignment(VerticalAlignment::Bottom);
    m_lengthBox->setLeftPadding(Card::du(m_ui, 1));
    m_lengthBox->setRightPadding(Card::du(m_ui, 1));
    m_lengthBox->setBottomPadding(Card::du(m_ui, 1));
    Container *lengthChip = new Container();
    lengthChip->setBackground(Card::color("#80000000"));
    lengthChip->setLeftPadding(Card::du(m_ui, 1));
    lengthChip->setRightPadding(Card::du(m_ui, 1));
    lengthChip->setTopPadding(0);
    lengthChip->setBottomPadding(Card::du(m_ui, 0.5));
    m_length = new Label();
    m_length->setTextFormat(TextFormat::Plain);
    m_length->textStyle()->setBase(SystemDefaults::TextStyles::smallText());
    m_length->textStyle()->setFontSize(FontSize::PercentageValue);
    m_length->textStyle()->setColor(Color::White);
    lengthChip->add(m_length);
    m_lengthBox->add(lengthChip);

    m_cover = cover();
    m_cover->setBackground(Card::color("#66000000"));
    Label *spoiler = docked(HorizontalAlignment::Center, VerticalAlignment::Center);
    spoiler->setText(Card::tr(kContext, "Spoiler"));
    spoiler->textStyle()->setFontWeight(FontWeight::Bold);
    spoiler->textStyle()->setColor(Color::White);
    m_cover->add(spoiler);
    // A picture or video being fetched: the preview is dimmed so the spinner shows, and the play mark gives way to it.
    m_dim = cover();
    m_dim->setBackground(Card::color("#99000000"));
    m_dim->setVisible(false);
    m_photoSpin = spinner();
    m_photoSpin->setPreferredSize(Card::du(m_ui, 9), Card::du(m_ui, 9));
    m_photoRing = ring(Card::du(m_ui, 9));

    m_photo->add(m_thumb);
    m_photo->add(m_none);
    m_photo->add(m_play);
    m_photo->add(m_cover);
    m_photo->add(m_dim);
    // The time's corner, 1 du in from the edges; empty unless the card puts the time in it.
    m_stamp = new Container();
    m_stamp->setHorizontalAlignment(HorizontalAlignment::Right);
    m_stamp->setVerticalAlignment(VerticalAlignment::Bottom);
    m_stamp->setRightPadding(Card::du(m_ui, 1));
    m_stamp->setBottomPadding(Card::du(m_ui, 1));
    m_photo->add(m_lengthBox);
    m_photo->add(m_stamp);
    m_photo->add(m_photoSpin);
    m_photo->add(m_photoRing);

    // The sticker's picture, fit in a square; always an Image in thumb, an empty one without a
    // picture, as for a photo, so a recycled card never keeps the previous row's.
    m_stickerImage = new ImageView();
    m_stickerImage->setTopMargin(0);
    m_stickerImage->setPreferredWidth(Card::du(m_ui, 30));
    m_stickerImage->setPreferredHeight(Card::du(m_ui, 30));
    m_stickerImage->setScalingMethod(ScalingMethod::AspectFit);
    m_stickerImage->setLoadEffect(ImageViewLoadEffect::None);
    m_stickerText = new Label();
    // Reserve the same square while the worker is preparing the still.
    m_stickerText->setPreferredSize(Card::du(m_ui, 30), Card::du(m_ui, 30));
    m_stickerText->setTopMargin(0);
    m_stickerText->setBottomMargin(0);
    m_stickerText->setText(Card::tr(kContext, "Sticker"));

    // It fills the card, so a long name is cut by the column and the spinner is at the right.
    m_file = new Container();
    m_file->setHorizontalAlignment(HorizontalAlignment::Fill);
    m_file->setLayout(Card::across());
    m_icon = new ImageView();
    m_icon->setVerticalAlignment(VerticalAlignment::Center);
    m_icon->setPreferredWidth(Card::du(m_ui, 5));
    m_icon->setPreferredHeight(Card::du(m_ui, 5));
    m_icon->setScalingMethod(ScalingMethod::AspectFit);
    m_emoji = new Label();
    m_emoji->setVerticalAlignment(VerticalAlignment::Center);

    Container *words = new Container();
    words->setVerticalAlignment(VerticalAlignment::Center);
    words->setLeftMargin(Card::du(m_ui, 1));
    Card::quota(words, 1);
    m_name = new Label();
    m_name->setBottomMargin(0);
    m_name->setMultiline(false);
    m_info = new Label();
    m_info->setTopMargin(0);
    m_info->setBottomMargin(0);
    m_info->setMultiline(false);
    words->add(m_name);
    words->add(m_info);

    m_fileSpin = new ActivityIndicator();
    m_fileSpin->setVerticalAlignment(VerticalAlignment::Center);
    m_fileSpin->setLeftMargin(Card::du(m_ui, 1));
    m_fileRing = ring(Card::du(m_ui, 6));
    m_fileRing->setLeftMargin(Card::du(m_ui, 1));
    m_file->add(m_icon);
    m_file->add(m_emoji);
    m_file->add(words);
    m_file->add(m_fileSpin);
    m_file->add(m_fileRing);

    m_root->add(m_photo);
    m_root->add(m_stickerImage);
    m_root->add(m_stickerText);
    m_root->add(m_file);
    setRoot(m_root);

    if (!connect(list, SIGNAL(mediaLoadingIdChanged()), this, SLOT(refresh())))
        qWarning("cards: the list has no mediaLoadingIdChanged");
    if (!connect(list, SIGNAL(mediaProgressChanged()), this, SLOT(refresh()))
        || !connect(list, SIGNAL(mediaProgressTextChanged()), this, SLOT(refresh())))
        qWarning("cards: the list has no mediaProgressChanged");
}

void MediaBubble::restyle()
{
    const int body = Card::bodySize(m_list);
    const int small = Card::smallSize(m_list);
    const Color plain = m_ui->palette()->plain();
    const QString page = Card::pageColor(m_list);
    if (m_styled && body == m_body && small == m_small && plain == m_plain && page == m_page)
        return;
    m_styled = true;
    m_body = body;
    m_small = small;
    m_plain = plain;
    m_page = page;

    // 72 % of small text at the list's text size, as the card's time.
    m_length->textStyle()->setFontSizeValue(qRound(72 * Card::textScale(m_list) * Card::zoom()));
    const Color quiet = m_ui->palette()->secondaryTextOnPlain();
    m_none->setBackground(Card::page(m_list, m_ui));
    Card::style(m_noneText, m_list, body);
    m_noneText->textStyle()->setFontStyle(FontStyle::Italic);
    m_noneText->textStyle()->setColor(quiet);
    Card::style(m_stickerText, m_list, body);
    m_stickerText->textStyle()->setFontStyle(FontStyle::Italic);
    m_stickerText->textStyle()->setColor(quiet);
    Card::style(m_emoji, m_list, qRound(200 * Card::zoom()));
    Card::style(m_name, m_list, body);
    Card::style(m_info, m_list, small);
    m_info->textStyle()->setColor(quiet);
    m_fileRing->setFilterColor(m_ui->palette()->textOnPlain()); // white would vanish on the light theme
}

void MediaBubble::show(const QVariantMap &msg)
{
    const bool wasPicture = m_picture;
    const bool wasSticker = m_sticker;
    m_msg = msg;
    const QString media = str("media");
    const bool location = media == "location";
    const bool contact = media == "contact";
    const bool video = media == "video";
    const bool spoiler = flag("spoiler");
    const bool hasThumb = flag("hasThumb");
    m_picture = media == "photo" || video || (location && hasThumb);
    m_sticker = media == "sticker";
    restyle();

    // A caption follows a picture, with no margin of its own.
    setBottomMargin(str("text").isEmpty() || m_wide ? 0 : Card::du(m_ui, 0.5));
    // Air above and below a picture, so it doesn't touch the card's name line or caption; none in the picture card.
    const float air = (m_picture || m_sticker) && !m_wide ? Card::du(m_ui, 1) : 0;
    m_root->setTopPadding(air);
    m_root->setBottomPadding(air);

    m_photo->setVisible(m_picture);
    if (m_picture) {
        // A tall photo is cut at 50 du; AspectFill crops it. In the picture card it is square, cropped the same way, and seen
        // whole when opened.
        m_photo->setPreferredHeight(m_wide ? m_wide
                                           : qMin(Card::du(m_ui, 50), Card::du(m_ui, 40) * float(m_msg.value("ratio").toDouble())));
        m_thumb->setVisible(hasThumb);
        m_thumb->setImage(m_msg.value("thumb").value<Image>());
        m_none->setVisible(!hasThumb);
        m_noneText->setText(video ? Card::tr(kContext, "Video") : Card::tr(kContext, "Photo"));
        m_play->setVisible(video && !spoiler);
        m_cover->setVisible(spoiler);
    } else if (wasPicture)
        m_thumb->setImage(Image());

    m_stickerImage->setVisible(m_sticker && hasThumb);
    m_stickerText->setVisible(m_sticker && !hasThumb);
    const bool animated = m_sticker && flag("animated");
    const QString stickerId = animated ? str("id") : QString();
    StickerPlayer *player = StickerPlayer::instance();
    // A new row in this card (a re-read of the same row happens at every update): the other row's sticker stops first.
    const bool newRow = stickerId != m_stickerId;
    if (newRow) {
        player->release(m_stickerImage);
        m_stickerId = stickerId;
    }
    const Image still = m_msg.value("thumb").value<Image>();
    if (m_sticker && !player->playing(m_stickerImage))
        m_stickerImage->setImage(still);
    else if (!m_sticker && wasSticker)
        m_stickerImage->setImage(Image());
    if (newRow && animated && Settings::stickerPlayMode() != 2)
        player->play(m_stickerImage, still, str("path"), Settings::stickerPlayMode() == 0);

    const bool file = !m_picture && !m_sticker;
    m_file->setVisible(file);
    if (file) {
        const char *icon = contact ? "file:///usr/share/icons/ic_add_contact.png"
                           : location ? "file:///usr/share/icons/ic_map_all.png" : "";
        m_icon->setVisible(*icon != 0);
        if (*icon)
            m_icon->setImageSource(Card::url(icon));
        m_emoji->setVisible(*icon == 0);
        m_emoji->setText(QString::fromUtf8(media == "audio" ? "\xF0\x9F\x8E\xB5" : "\xF0\x9F\x93\x84"));

        const QString fileName = str("fileName");
        m_name->setText(contact ? drawable(str("summary"))
                        : location ? Card::tr(kContext, "Show on map")
                        : media == "audio" ? Card::tr(kContext, "Audio file")
                        : (fileName.isEmpty() ? Card::tr(kContext, "Document") : drawable(fileName)));

        const QString contactInfo = str("contactInfo");
        m_info->setVisible(!location && (!contact || !contactInfo.isEmpty()));
        QStringList parts;
        if (!str("sizeText").isEmpty())
            parts << str("sizeText");
        if (!str("durationText").isEmpty())
            parts << str("durationText");
        m_infoText = contact ? contactInfo : parts.join(QString::fromUtf8(" \xC2\xB7 "));
    }
    refresh();
}

void MediaBubble::clear()
{
    if (m_msg.isEmpty())
        return;
    if (m_picture)
        m_thumb->setImage(Image());
    if (m_sticker) {
        StickerPlayer::instance()->release(m_stickerImage);
        m_stickerImage->setImage(Image());
    }
    m_stickerId.clear();
    m_photoSpin->setRunning(false);
    m_fileSpin->setRunning(false);
    m_msg.clear();
    m_picture = false;
    m_sticker = false;
}

void MediaBubble::refresh()
{
    if (m_msg.isEmpty())
        return;
    const bool loading = m_list->property("mediaLoadingId").toString() == str("id");
    const qreal progress = loading ? m_list->property("mediaProgress").toReal() : 0;
    const bool filling = progress > 0;
    const QString words = loading ? m_list->property("mediaProgressText").toString() : QString();
    const bool video = str("media") == "video" && !flag("spoiler");
    const bool file = !m_picture && !m_sticker;
    m_photoSpin->setRunning(loading && m_picture && !filling);
    m_photoRing->setVisible(loading && m_picture && filling);
    m_dim->setVisible(loading && m_picture);
    // The "Photo" / "Video" of a picture with no thumbnail sits where the spinner and the ring do: it gives way to them.
    m_noneText->setVisible(!loading);
    m_play->setVisible(video && !loading);
    const QString length = words.isEmpty() ? str("durationText") : words;
    m_lengthBox->setVisible(video && !length.isEmpty());
    m_length->setText(length);
    m_fileSpin->setRunning(loading && file && !filling);
    m_fileSpin->setVisible(!(loading && file && filling));
    m_fileRing->setVisible(loading && file && filling);
    m_info->setText(words.isEmpty() ? m_infoText : words);
    if (filling) {
        const QString frame = QString("asset:///images/ring/ring_%1.png")
                                  .arg(qRound(progress * 24), 2, 10, QLatin1Char('0'));
        (m_picture ? m_photoRing : m_fileRing)->setImageSource(QUrl(frame));
    }
}

void MediaBubble::onTap()
{
    if (flag("spoiler")) {
        MessageModel *model = qobject_cast<MessageModel *>(m_list->dataModel());
        if (model)
            model->unspoil(str("id"));
    } else if (!m_sticker) {
        Card::call(m_list, "openMedia", m_msg);
    } else if (flag("animated") && Settings::stickerPlayMode() != 2) {
        StickerPlayer::instance()->play(m_stickerImage, m_msg.value("thumb").value<Image>(), str("path"),
                                        Settings::stickerPlayMode() == 0);
    }
}
