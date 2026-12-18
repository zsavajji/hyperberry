#include "MessageModel.h"

#include "EngineLink.h"
#include "MediaTask.h"

#include <bb/cascades/Image>
#include <QDateTime>
#include <QUrl>

using bb::cascades::Image;
using MediaPreview::Source;

// Neither the queue nor a decoder keeps a chat page or its source alive.
// The worker deals only in copied values. The model resolves the current row on return.
class MessagePreviewTask : public MediaTask
{
public:
    MessagePreviewTask(MessageModel *owner, const QSharedPointer<Source> &source)
        : m_owner(owner), m_source(source) {}

    bool wanted() const { return m_owner && !m_source.isNull(); }
    void run() { m_result = MediaPreview::make(m_source); }
    void finish()
    {
        const QSharedPointer<Source> source = m_source.toStrongRef();
        if (source)
            m_owner->applyPreview(source, m_result);
    }

private:
    QPointer<MessageModel> m_owner;
    QWeakPointer<Source> m_source;
    MediaPreview::Result m_result;
};

void MessageModel::invalidatePreviews()
{
    if (!m_stopped && m_engine && m_engine->linked())
        return;
    for (int i = 0; i < m_all.size(); ++i)
        m_all[i].preview.clear();
}

void MessageModel::requestPreview(int index)
{
    Msg &m = m_all[index];
    if (m_stopped || !m.preview || !m_engine || !m_engine->linked())
        return;
    // File-backed images can be evicted by the engine. Recheck on a later
    // bind, without doing file I/O here or requeueing on our own itemUpdated.
    if (m.previewRequested && (!m.previewCheckAfter || QDateTime::currentMSecsSinceEpoch() < m.previewCheckAfter))
        return;
    m.previewRequested = true;
    m.previewCheckAfter = 0;
    MediaTask::submit(new MessagePreviewTask(this, m.preview));
}

// The grid can open while the album's first four images are still being made.
QVariantMap MessageModel::albumMember(const QString &id)
{
    const int at = entryOf(id);
    const int row = m_index.rowOf(id);
    if (row < 0 || at < 0 || m_entries.at(at).members.isEmpty())
        return QVariantMap();
    requestPreview(row);
    return m_all.at(row).data;
}

void MessageModel::applyPreview(const QSharedPointer<Source> &source, const MediaPreview::Result &result)
{
    if (!m_engine || !m_engine->linked() || source->chat != m_chat)
        return;
    const int index = m_index.rowOf(source->id);
    if (index < 0 || m_all.at(index).preview != source)
        return;
    const int at = entryOf(source->id);
    if (at < 0) {
        // A hidden row can return via Undo. Allow it to ask again on its next bind.
        m_all[index].previewRequested = false;
        return;
    }
    Msg &m = m_all[index];
    if ((result.file.isEmpty() && result.bytes.isEmpty()) || (source->covered && !result.file.isEmpty())) {
        m.previewRequested = false;
        if (!m.previewFile.isEmpty()) {
            m.previewFile.clear();
            m.data["thumb"] = QVariant::fromValue(source->thumb.isEmpty() || source->covered ? Image() : Image(source->thumb));
            m.data["hasThumb"] = !source->covered && !source->thumb.isEmpty();
        } else
            return;
    } else {
        if (!result.file.isEmpty()) {
            m.previewCheckAfter = QDateTime::currentMSecsSinceEpoch() + 30000;
            if (!result.published && m.previewFile == result.file)
                return;
            m.previewFile = result.file;
        }
        const Image image = result.file.isEmpty() ? Image(result.bytes) : Image(QUrl::fromLocalFile(result.file));
        m.data["thumb"] = QVariant::fromValue(image);
        m.data["hasThumb"] = true;
        m.data["animated"] = result.animated;
        if (!result.dimensions.isEmpty())
            m.data["ratio"] = double(result.dimensions.height()) / result.dimensions.width();
    }

    const int tile = m_entries.at(at).members.indexOf(index);
    const QVariantMap member = m.data;
    if (tile < 4)
        emit itemUpdated(QVariantList() << at);
    if (tile >= 0)
        emit albumPreview(member);
}
