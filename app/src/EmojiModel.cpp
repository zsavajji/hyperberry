#include "EmojiModel.h"

#include "drawable.h"
#include "emojiTable.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QVariantMap>
#include <QVector>

static const int kRecent = 27; // three rows of the grid's nine

// A QSettings can't be copied, so only the file's name is shared.
static QString settingsFile()
{
    return QDir::homePath() + "/settings.ini";
}

// The PNG of an emoji, named by its first code point in lowercase hex.
static QString image(const QString &emoji)
{
    const QVector<uint> cps = ::drawable(emoji).toUcs4(); // a flag's PNG has its private code point's name
    return "asset:///emoji/" + QString::number(cps.value(0), 16) + ".png";
}

EmojiModel::EmojiModel(const QString &language, QObject *parent)
    : DataModel(parent)
    , m_language(language)
    , m_localRead(false)
{
    m_titles << tr("Recent");
    m_icons << QString::fromUtf8("\xF0\x9F\x95\x98");
    m_emoji << QStringList();
    for (unsigned i = 0; i < sizeof(kEmojiTable) / sizeof(kEmojiTable[0]); ++i) {
        m_titles << QString::fromUtf8(kEmojiTable[i].title);
        m_icons << QString::fromUtf8(kEmojiTable[i].icon);
        m_emoji << QString::fromUtf8(kEmojiTable[i].emoji).split(' ');
    }
    m_recent = QSettings(settingsFile(), QSettings::IniFormat).value("emojiRecent").toString().split(' ', QString::SkipEmptyParts);
    m_emoji[0] = m_recent;
}

int EmojiModel::childCount(const QVariantList &indexPath)
{
    if (indexPath.isEmpty())
        return m_emoji.size();
    if (indexPath.size() == 1)
        return m_emoji.value(indexPath[0].toInt()).size();
    return 0;
}

bool EmojiModel::hasChildren(const QVariantList &indexPath)
{
    return indexPath.size() < 2 && childCount(indexPath) > 0;
}

QString EmojiModel::itemType(const QVariantList &indexPath)
{
    return indexPath.size() == 1 ? "header" : "item";
}

QVariant EmojiModel::data(const QVariantList &indexPath)
{
    const int g = indexPath.value(0).toInt();
    if (indexPath.size() == 1)
        return m_titles.value(g);
    const QString emoji = m_emoji.value(g).value(indexPath.value(1).toInt());
    QVariantMap row;
    row["emoji"] = emoji;
    row["image"] = image(emoji);
    return row;
}

void EmojiModel::use(const QString &emoji)
{
    m_recent.removeAll(emoji);
    m_recent.prepend(emoji);
    while (m_recent.size() > kRecent)
        m_recent.removeLast();
    QSettings(settingsFile(), QSettings::IniFormat).setValue("emojiRecent", m_recent.join(" "));
}

void EmojiModel::refresh()
{
    m_emoji[0] = m_recent;
    emit itemsChanged(bb::cascades::DataModelChangeType::Init);
}

QVariantList EmojiModel::groups()
{
    QVariantList list;
    for (int g = 0; g < m_titles.size(); ++g) {
        QVariantMap row;
        row["title"] = m_titles[g];
        row["image"] = image(m_icons[g]);
        list << row;
    }
    return list;
}

// None in English, which has no file.
static std::vector<EmojiSearch::Local> readLocal(const QString &language)
{
    std::vector<EmojiSearch::Local> names;
    QFile file(QDir::currentPath() + "/app/native/assets/emoji-names/" + language + ".txt");
    if (!file.open(QIODevice::ReadOnly))
        return names;
    foreach (const QByteArray &line, file.readAll().split('\n')) {
        const int tab = line.indexOf('\t');
        EmojiSearch::Local one;
        one.name = line.left(tab).constData();
        one.words = tab < 0 ? "" : line.mid(tab + 1).constData();
        names.push_back(one);
    }
    qDebug() << "emoji: names in" << language << int(names.size());
    return names;
}

QVariantList EmojiModel::search(const QString &typed, int limit)
{
    if (!m_localRead) {
        m_localRead = true;
        m_local = readLocal(m_language);
    }
    QVariantList list;
    const std::vector<int> found = EmojiSearch::find(EmojiSearch::fold(typed).toUtf8().constData(), limit, m_local);
    for (std::vector<int>::size_type i = 0; i < found.size(); ++i) {
        const QString emoji = QString::fromUtf8(kEmojiNames[found[i]].emoji);
        QVariantMap row;
        row["emoji"] = emoji;
        row["image"] = image(emoji);
        list << row;
    }
    return list;
}

QString EmojiModel::byCode(const QString &code)
{
    return QString::fromUtf8(EmojiSearch::byCode(code.toUtf8().constData()));
}

QString EmojiModel::drawable(const QString &text)
{
    return ::drawable(text);
}
