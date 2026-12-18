#include "MessageRead.h"

#include "BigEmoji.h"
#include "MessageKinds.h"
#include "Outbox.h"
#include "Pins.h"
#include "Polls.h"
#include "colors.h"
#include "dates.h"

#include <bb/data/JsonDataAccess>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QtEndian>

static const int kColumnCount = 34;

static bool prepare(const MessageRequest &request, const QVariantList &q,
                    QSqlDatabase &db, bool pending, MessageRow &row)
{
    row.columns = q;
    row.rowid = q.value(0).toLongLong();
    row.id = q.value(1).toString();
    row.ts = q.value(2).toLongLong();
    const QDateTime when = QDateTime::fromTime_t(row.ts);
    row.day = when.date().toJulianDay();
    const bool out = q.value(3).toInt() != 0;
    const int kind = q.value(7).toInt();
    row.kind = kind;
    row.who = q.value(5).isNull() ? q.value(6).toString() : q.value(5).toString();
    row.data["readOnly"] = request.chat.endsWith("@newsletter");  // a channel: no reply, reaction, delete or vote
    row.data["album"] = QVariantList();  // MessageModel::albumData fills it for an album
    row.data["outbox"] = pending;
    const QString text = q.value(8).toString();
    const bool deleted = q.value(11).toInt() != 0;
    const QLocale &locale = request.locale;
    const QString time = locale.toString(when.time(), request.clock);
    QString label, shown = text;
    const QVariantMap extra = MessageKinds::parse(q.value(26).toString());
    row.service = MessageKinds::fill(kind, request.chat, text, extra, out,
                                     q.value(6).toString(), time, locale, request.clock, row.data, label, shown);
    if (row.service) {
        row.data["text"] = shown;
        row.data["bigEmoji"] = 0;
        row.data["html"] = QString();
        return true;
    }
    if (kind == 11 && !Polls::fill(db, pending, request.chat, row.id, extra.value("options").toList(),
                                   extra.value("max").toInt(), row.data))
        return false;
    if (!deleted && (kind == 4 || kind == 8))
        shown.clear();
    if (deleted) {
        label = QString();
        shown = QCoreApplication::translate("MessageModel", "This message was deleted");
    }
    QString sender;
    if (request.group && !out)
        sender = q.value(6).toString();

    row.data["id"] = row.id;
    row.data["out"] = out;
    row.data["state"] = q.value(4).toInt();
    row.data["edited"] = q.value(10).toInt() != 0;
    row.data["starred"] = q.value(27).toInt() != 0;
    row.data["sticker"] = q.value(32).toString();
    row.data["fave"] = q.value(33).toInt() != 0;
    row.data["deleted"] = deleted;
    // An incoming text in a chat with a language shows its translation once the engine has written it; until then it wants one (wantTr).
    const QString trLang = q.value(30).toString();
    const bool canTranslate = !deleted && (kind == 0 || kind == 1 || kind == 2) && !text.isEmpty();
    const bool translated = canTranslate && !out && !request.translate.isEmpty() && trLang == request.translate
                            && !q.value(29).toString().isEmpty();
    row.data["wantTr"] = canTranslate && !out && !request.translate.isEmpty() && trLang != request.translate;
    row.data["canTranslate"] = canTranslate;
    row.data["translated"] = translated;
    row.data["original"] = translated ? text : QString();
    if (translated)
        shown = q.value(29).toString();
    const QStringList all = deleted ? QStringList() : q.value(24).toString().split(' ', QString::SkipEmptyParts);
    QStringList kinds;
    foreach (const QString &e, all) {
        if (kinds.size() < 3 && !kinds.contains(e))
            kinds << e;
    }
    row.data["reactions"] = kinds.join(QString());
    row.data["reactionCount"] = all.size();
    row.data["myReaction"] = deleted ? QString() : q.value(25).toString();
    // Delete for everyone: ours, sent, and inside WhatsApp's limit of about 2.5 days.
    // ponytail: read when the row is read, so a page left open for days can offer it a little late.
    const int state = q.value(4).toInt();
    row.data["revocable"] = out && !deleted && state >= 1 && state <= 3
                          && request.now - row.ts < 60 * 3600;
    // Edit: our own sent text or caption, inside WhatsApp's 15 minutes (the server allows 20).
    row.data["editable"] = out && !deleted && (kind == 0 || ((kind == 1 || kind == 2) && !text.isEmpty())) && state >= 1 && state <= 3
                         && request.now - row.ts < 15 * 60;
    const bool media = kind == 1 || kind == 2 || kind == 3 || kind == 4 || kind == 5 || kind == 8;
    row.data["forwardable"] = !deleted && (kind == 0 || media) && !(out && media && (state == 0 || state == 4));
    row.data["time"] = time;
    row.data["stamp"] = capitalized(locale.toString(when.date(), QLocale::LongFormat)) + ", " + time;
    row.data["label"] = label;
    const bool voice = kind == 3 && !deleted;
    row.data["voice"] = voice;
    if (voice) {
        row.data["duration"] = q.value(15).toInt();
        row.data["mediaState"] = q.value(17).toInt();
        row.data["played"] = q.value(18).toInt() != 0;
        // As numbers: bytes could reach QML as a string, cut at the first 0 (a silent bar).
        QVariantList wave;
        foreach (char v, q.value(16).toByteArray())
            wave << int(v);
        row.data["waveData"] = wave;
    }
    row.data["text"] = shown;
    row.data["bigEmoji"] = kind == 0 && !deleted ? bigEmoji(shown) : 0; // 1 to 3 emoji alone: MessageCard draws them big
    row.data["html"] = MessageKinds::html(shown, extra, out);
    row.data["quote"] = q.value(9).toString();
    row.data["quoteId"] = q.value(28).toString();
    row.data["sender"] = sender;
    QString color;
    if (!sender.isEmpty()) {
        const QString key = q.value(5).isNull() ? sender : q.value(5).toString();
        color = pickColor(key, kSenders, kSenderCount);
    }
    row.data["senderColor"] = color;
    // In groups a quote says whose message it was, in that person's colour; ours is "You", in the primary
    // colour (quoteColor ""). ponytail: only when the quoted message is in chats.db; store ContextInfo's
    // participant (a quote_sender column) if older quotes need it.
    QString quoteName, quoteColor;
    if (request.group && !q.value(9).toString().isEmpty() && !q.value(12).isNull()) {
        if (q.value(12).toInt() != 0) {
            quoteName = QCoreApplication::translate("MessageModel", "You");
        } else if (!q.value(14).toString().isEmpty()) {
            quoteName = q.value(14).toString();
            const QString key = q.value(13).isNull() ? quoteName : q.value(13).toString();
            quoteColor = pickColor(key, kSenders, kSenderCount);
        }
    }
    row.data["quoteName"] = quoteName;
    row.data["quoteColor"] = quoteColor;
    bool storyQuote = false;
    QString storyPoster;
    QByteArray storyThumb;
    if (!q.value(9).toString().isEmpty() && extra.value("story").toBool()) {
        storyQuote = true;
        storyPoster = extra.value("sposter").toString();
        storyThumb = QByteArray::fromBase64(extra.value("qthumb").toString().toLatin1());
    }
    row.data["quoteStory"] = storyQuote;
    row.data["storyPoster"] = storyPoster;
    row.data["hasQuoteThumb"] = !storyThumb.isEmpty();
    row.storyThumb = storyThumb;
    return true;
}

bool prepareMessage(const MessageRequest &request, const QVariantList &columns, QSqlDatabase &db, MessageRow &row)
{
    return prepare(request, columns, db, false, row);
}

// A WAV's length in seconds: its size over the byte rate in its header (the 44 bytes' own count is neglected).
static int wavSeconds(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return 0;
    const QByteArray head = file.read(44);
    const quint32 rate = head.size() < 44 ? 0 : qFromLittleEndian<quint32>(
        reinterpret_cast<const uchar *>(head.constData()) + 28);
    return rate ? int(file.size() / rate) : 0;
}

static QString stickerFile(QSqlDatabase &db, const QString &hash)
{
    QStringList paths;
    if (db.isOpen()) {
        QSqlQuery q(db);
        q.prepare("SELECT path FROM messages WHERE sticker = ? AND media_state = 2 AND path IS NOT NULL ORDER BY ts DESC");
        q.addBindValue(hash);
        if (q.exec()) {
            while (q.next())
                paths << q.value(0).toString();
        }
    }
    const QString copy = QDir::homePath() + "/stickers/" + QString::fromLatin1(QByteArray::fromBase64(hash.toLatin1()).toHex());
    paths << copy + ".webp" << copy + ".was";
    foreach (const QString &path, paths) {
        if (QFile::exists(path))
            return path;
    }
    return QString();
}

bool prepareOutgoing(const MessageRequest &request, const QVariantMap &e, QSqlDatabase &db, MessageRow &row)
{
    const QString cmd = e["cmd"].toString();
    const QVariantMap a = e["args"].toMap();
    int kind = 0;
    QString text;
    QVariantList v;
    if (cmd == "msg.forward") {
        if (db.isOpen() && !messageColumns(db, a["chat"].toString(), a["id"].toString(), v))
            return false;
    } else {
        Outbox::row(e, &kind, &text);
    }
    if (!v.isEmpty()) {
        // The source's, as the engine copies it (forwardCopy): not its sender, quote, reactions, star or translation.
        static const int others[] = { 5, 6, 9, 10, 11, 12, 13, 14, 18, 24, 25, 27, 28, 29, 30, 31, 33 };
        for (uint i = 0; i < sizeof others / sizeof *others; ++i)
            v[others[i]] = QVariant();
        v[26] = QString("{\"forwarded\":\"1\"}");
    } else {
        for (int i = 0; i < kColumnCount; ++i)
            v << QVariant();
        v[7] = kind;
        v[8] = cmd == "msg.forward" ? Pins::summary(0, QString()) : text; // a forward's source isn't in chats.db
        const QString path = a["path"].toString();
        if (cmd == "media.send") {
            v[17] = 2; // media_state: the file is here
            v[22] = QFileInfo(path).size();
            v[23] = path;
            if (kind == 1) {
                v[19] = QByteArray::fromBase64(a["thumb"].toString().toLatin1());
                v[20] = a["width"].toInt();
                v[21] = a["height"].toInt();
            }
        } else if (cmd == "voice.send") {
            v[15] = wavSeconds(path);
            v[17] = 2;
            v[23] = path;
        } else if (cmd == "sticker.send") {
            const QString file = stickerFile(db, a["hash"].toString());
            if (file.isEmpty()) {
                v[7] = 0;
                v[8] = Pins::summary(5, QString());
            } else {
                v[17] = 2;
                v[23] = file;
                v[32] = a["hash"].toString();
            }
        } else if (cmd == "poll.create") {
            QVariantMap extra;
            extra["options"] = a["options"];
            extra["max"] = a["multiple"].toBool() ? 0 : 1;
            QByteArray json;
            bb::data::JsonDataAccess().saveToBuffer(extra, &json);
            v[26] = QString::fromUtf8(json);
        }
        const QString quote = a["quote"].toString();
        if (!quote.isEmpty() && db.isOpen()) {
            QVariantList quoted;
            if (!messageColumns(db, request.chat, quote, quoted))
                return false;
            if (!quoted.isEmpty()) {
                MessageRow source;
                if (!prepareMessage(request, quoted, db, source))
                    return false;
                v[9] = Pins::summary(source.kind, source.data.value("text").toString());
                v[12] = source.data.value("out").toBool() ? 1 : 0;
                v[13] = source.who;
                v[14] = source.data.value("sender").toString();
                v[28] = quote;
            }
        }
    }
    v[1] = e["id"].toString();
    v[2] = e["ts"].toLongLong();
    v[3] = 1;
    v[4] = 0;
    return prepare(request, v, db, true, row);
}
