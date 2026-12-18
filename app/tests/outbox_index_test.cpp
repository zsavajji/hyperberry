#include "../src/OutboxIndex.h"

#include <cassert>

static QVariantMap entry(const QString &id, const QString &chat)
{
    QVariantMap result;
    result["id"] = id;
    result["chat"] = chat;
    return result;
}

int main()
{
    const QVariantMap first = entry("first", "a");
    const QVariantMap second = entry("second", "b");
    const QVariantMap third = entry("third", "a");
    QVariantList ordered;
    ordered << first << second << third;

    OutboxIndex index;
    index.rebuild(ordered);
    assert(index.position("second") == 1);
    assert(index.position("missing") == -1);
    assert(index.entries(ordered, "a") == (QVariantList() << first << third));
    assert(index.latest(ordered, "b") == second);
    assert(index.latest(ordered, "a") == third);

    QVariantMap media = entry("media", "a");
    QVariantMap args;
    args["path"] = QString("picked.jpg");
    media["args"] = args;
    index.append(media, ordered.size());
    ordered << media;
    assert(index.latest(ordered, "a") == media);

    args["path"] = QString("outbox/media/picked.jpg");
    media["args"] = args;
    ordered[index.position("media")] = media;
    assert(index.latest(ordered, "a") == media);
    assert(index.entries(ordered, "a") == (QVariantList() << first << third << media));

    ordered.removeAt(index.position("second"));
    index.rebuild(ordered);
    assert(index.position("second") == -1);
    assert(index.position("third") == 1);
    assert(index.latest(ordered, "b").isEmpty());
    assert(index.entries(ordered, "b").isEmpty());

    ordered.removeAt(index.position("media"));
    index.rebuild(ordered);
    assert(index.latest(ordered, "a") == third);

    ordered.clear();
    index.rebuild(ordered);
    assert(index.position("first") == -1);
    assert(index.latest(ordered, "a").isEmpty());
    assert(index.entries(ordered, "a").isEmpty());
}
