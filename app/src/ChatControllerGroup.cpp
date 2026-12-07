#include "ChatController.h"

#include "colors.h"

void ChatController::takeGroupInfo(QVariantMap info)
{
    QVariantList people;
    foreach (const QVariant &v, info["participants"].toList()) {
        QVariantMap p = v.toMap();
        p["initials"] = initials(p["name"].toString());
        p["color"] = pickColor(p["jid"].toString(), kSenders, kSenderCount);
        people << p;
    }
    info["participants"] = people;
    m_groupInfo = info;
    emit groupInfoChanged();
    const int n = people.size();
    m_participants = n == 1 ? tr("1 participant") : tr("%1 participants").arg(n);
    emit statusChanged();
}

void ChatController::onPhoto(const QString &jid, const QString &path)
{
    if (m_groupInfo.isEmpty())
        return;
    QVariantList people = m_groupInfo["participants"].toList();
    for (int i = 0; i < people.size(); ++i) {
        QVariantMap p = people.at(i).toMap();
        if (p["jid"].toString() != jid)
            continue;
        p["photo"] = path;
        people.replace(i, p);
        m_groupInfo["participants"] = people;
        emit groupInfoChanged();
        return;
    }
}
