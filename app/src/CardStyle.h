#ifndef CARDSTYLE_H
#define CARDSTYLE_H

#include <bb/cascades/Color>
#include <bb/cascades/Control>
#include <bb/cascades/FontSize>
#include <bb/cascades/Label>
#include <bb/cascades/LayoutOrientation>
#include <bb/cascades/ListView>
#include <bb/cascades/StackLayout>
#include <bb/cascades/StackLayoutProperties>
#include <bb/cascades/TextFormat>
#include <bb/cascades/TextStyle>
#include <bb/cascades/TextStyleDefinition>
#include <bb/cascades/UIConfig>
#include <bb/cascades/UIPalette>
#include <bb/device/DisplayInfo>
#include <QCoreApplication>
#include <QMetaObject>
#include <QString>
#include <QUrl>
#include <QVariant>

// Reads the chat page's list (ChatPage.qml) for the C++ cards, and the few setters every card repeats.
namespace Card {

// The list's properties: text sizes in percent of the emoji style, the scale they come from, colours as strings.
inline int bodySize(bb::cascades::ListView *list) { return list->property("bodySize").toInt(); }
inline int smallSize(bb::cascades::ListView *list) { return list->property("smallSize").toInt(); }
inline float textScale(bb::cascades::ListView *list) { return list->property("textScale").toFloat(); }
inline QString quoteTint(bb::cascades::ListView *list) { return list->property("quoteTint").toString(); }
inline QString pressColor(bb::cascades::ListView *list) { return list->property("pressColor").toString(); }
// "" for the page's own.
inline QString ownColor(bb::cascades::ListView *list) { return list->property("ownColor").toString(); }
// "" for the theme's quiet grey.
inline QString theirBar(bb::cascades::ListView *list) { return list->property("theirBar").toString(); }
inline bool bright(bb::cascades::ListView *list) { return list->property("bright").toBool(); }
// The text and the quiet text (times, previews, quotes): on Bright darker than the theme's, on Dark the theme's.
inline bb::cascades::Color text(bb::cascades::ListView *list, bb::cascades::UIConfig *ui)
{
    return bright(list) ? bb::cascades::Color::fromARGB(0xff111111) : ui->palette()->textOnPlain();
}
inline bb::cascades::Color quiet(bb::cascades::ListView *list, bb::cascades::UIConfig *ui)
{
    return bright(list) ? bb::cascades::Color::fromARGB(0xff5e5e5e) : ui->palette()->secondaryTextOnPlain();
}
// "" for the page's own.
inline QString theirColor(bb::cascades::ListView *list) { return list->property("theirColor").toString(); }
// "" for the theme's.
inline QString pageColor(bb::cascades::ListView *list) { return list->property("pageColor").toString(); }
inline QString foundId(bb::cascades::ListView *list) { return list->property("foundId").toString(); }
inline bb::cascades::TextStyle emojiStyle(bb::cascades::ListView *list)
{
    return list->property("emojiStyle").value<bb::cascades::TextStyle>();
}

// "#RRGGBB", or "#AARRGGBB" as QML's Color.create takes it; six digits are opaque.
inline bb::cascades::Color color(const QString &hex)
{
    bool ok = false;
    unsigned int argb = hex.mid(1).toUInt(&ok, 16);
    if (!ok)
        return bb::cascades::Color();
    if (hex.size() == 7)
        argb |= 0xFF000000u;
    return bb::cascades::Color::fromARGB(argb);
}

// What a picture's empty box and an album's tile are painted with: the page's colour as the chat page has it.
inline bb::cascades::Color page(bb::cascades::ListView *list, bb::cascades::UIConfig *ui)
{
    const QString hex = pageColor(list);
    return hex.isEmpty() ? ui->palette()->background() : color(hex);
}

inline void style(bb::cascades::Label *label, bb::cascades::ListView *list, int percent)
{
    bb::cascades::TextStyleDefinition *s = label->textStyle();
    s->setBase(emojiStyle(list));
    s->setFontSize(bb::cascades::FontSize::PercentageValue);
    s->setFontSizeValue(percent);
    label->setTextFormat(bb::cascades::TextFormat::Plain);
}

// Without U+20E3, a keycap's frame: the renderer draws a digit and its marks from one font, and none has both, so a keycap
// lost its "1". Only the shown text: Copy keeps it.
inline QString noKeycaps(QString text)
{
    text.remove(QChar(0x20E3));
    return text;
}

// QML functions take and return a QVariant; pass none, one or two arguments.
inline QVariant call(bb::cascades::ListView *list, const char *fn, const QVariant &a = QVariant(),
                     const QVariant &b = QVariant())
{
    QVariant result;
    if (b.isValid())
        QMetaObject::invokeMethod(list, fn, Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, a),
                                  Q_ARG(QVariant, b));
    else if (a.isValid())
        QMetaObject::invokeMethod(list, fn, Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, a));
    else
        QMetaObject::invokeMethod(list, fn, Q_RETURN_ARG(QVariant, result));
    return result;
}

// The context is the QML file's name, so its .ts entries still apply.
inline QString tr(const char *context, const char *source)
{
    return QCoreApplication::translate(context, source);
}

inline QUrl url(const char *source)
{
    return QUrl(QString::fromLatin1(source));
}

inline void quota(bb::cascades::Control *control, float share)
{
    bb::cascades::StackLayoutProperties *p = new bb::cascades::StackLayoutProperties();
    p->setSpaceQuota(share);
    control->setLayoutProperties(p);
}

inline bb::cascades::StackLayout *across()
{
    bb::cascades::StackLayout *layout = new bb::cascades::StackLayout();
    layout->setOrientation(bb::cascades::LayoutOrientation::LeftToRight);
    return layout;
}

// ponytail: the width at start; a phone that rotates would want the list's.
inline int screen()
{
    static const int width = bb::device::DisplayInfo().pixelSize().width();
    return width;
}

// The Passport draws everything a fifth bigger: at 12 px a du its 1440 px are 120 du, where the Q10 has 80. QML gets the same
// numbers as "zoom" and "pxZoom" (main.cpp).
inline float zoom() { return screen() == 1440 ? 1.2f : 1.0f; }
inline float du(bb::cascades::UIConfig *ui, float n) { return ui->du(zoom() * n); }
// The zoom for sizes measured on the Q10 in pixels (9 to a du): on the Passport 12 / 9 times the zoom, elsewhere 1.
inline float pxZoom() { return screen() == 1440 ? zoom() * 12 / 9 : 1.0f; }

// A card's width at most, and a picture's: 80 % of the screen.
inline float width(bb::cascades::UIConfig *) { return 0.8f * screen(); }

inline float side(bb::cascades::UIConfig *ui, float scale) { return du(ui, 1.5 * scale) + ui->px(2); }

}

#endif
