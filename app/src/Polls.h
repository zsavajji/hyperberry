#ifndef POLLS_H
#define POLLS_H

#include <QString>
#include <QVariantList>
#include <QVariantMap>

class QSqlDatabase;

namespace Polls {
// Sets in data from the poll_votes of poll `id` in `chat`: max (as given: 0 any number, 1 one), mine (our
// chosen option indices), voted (how many voted) and options, a list of {name, count, voters}: voters one
// per line ("You" for us, else the voter's name, else the part of their key before "@"). A vote's index
// outside names is left out. A pending poll has no votes. Returns false if the query fails.
bool fill(QSqlDatabase &db, bool pending, const QString &chat, const QString &id, const QVariantList &names, int max,
          QVariantMap &data);
}

#endif
