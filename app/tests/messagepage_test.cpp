// c++ -std=c++11 app/tests/messagepage_test.cpp -lsqlite3 -o /tmp/hb-messagepage-test && /tmp/hb-messagepage-test
#include "../src/MessagePage.h"

#include <sqlite3.h>

#include <cassert>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

struct Cursor {
    sqlite3_int64 rowid;
    sqlite3_int64 ts;
};

struct Page {
    std::vector<Cursor> rows;
    bool more;
};

static void check(sqlite3 *db, int result, int expected = SQLITE_OK)
{
    if (result != expected) {
        std::cerr << sqlite3_errmsg(db) << '\n';
        std::abort();
    }
}

static void exec(sqlite3 *db, const char *sql)
{
    check(db, sqlite3_exec(db, sql, 0, 0, 0));
}

static Page readPage(sqlite3 *db, const Cursor *cursor = 0)
{
    const std::string sql = std::string("SELECT rowid, ts, body FROM messages WHERE chat = ?")
        + (cursor ? MessagePage::kBefore : "")
        + " ORDER BY ts DESC, rowid DESC LIMIT " + std::to_string(MessagePage::kQueryLimit);
    sqlite3_stmt *stmt = 0;
    check(db, sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, 0));
    check(db, sqlite3_bind_int(stmt, 1, 1));
    if (cursor) {
        check(db, sqlite3_bind_int64(stmt, 2, cursor->ts));
        check(db, sqlite3_bind_int64(stmt, 3, cursor->ts));
        check(db, sqlite3_bind_int64(stmt, 4, cursor->rowid));
    }
    Page page;
    page.more = false;
    int lastDay = 0;
    int result;
    while ((result = sqlite3_step(stmt)) == SQLITE_ROW) {
        const sqlite3_int64 ts = sqlite3_column_int64(stmt, 1);
        // The fixture uses UTC day boundaries. The application supplies local calendar days.
        const int day = ts / 86400;
        if (!MessagePage::takeRow(page.rows.size(), lastDay, day)) {
            page.more = true;
            break;
        }
        assert(sqlite3_column_bytes(stmt, 2) == 128);
        page.rows.push_back(Cursor{sqlite3_column_int64(stmt, 0), ts});
        lastDay = day;
    }
    if (!page.more)
        check(db, result, SQLITE_DONE);
    check(db, sqlite3_finalize(stmt));
    return page;
}

static void seed(sqlite3 *db, int older, int newer)
{
    exec(db, "DELETE FROM messages");
    exec(db, "BEGIN");
    sqlite3_stmt *stmt = 0;
    check(db, sqlite3_prepare_v2(db, "INSERT INTO messages VALUES (?, ?, zeroblob(128))", -1, &stmt, 0));
    for (int i = 0; i < older + newer; ++i) {
        // Each target message has another chat's message at the same timestamp.
        const int ts = (i < older ? 1 : 86400) + (i % 3);
        for (int chat = 1; chat <= 2; ++chat) {
            check(db, sqlite3_bind_int(stmt, 1, chat));
            check(db, sqlite3_bind_int(stmt, 2, ts));
            check(db, sqlite3_step(stmt), SQLITE_DONE);
            check(db, sqlite3_reset(stmt));
        }
    }
    check(db, sqlite3_finalize(stmt));
    exec(db, "COMMIT");
}

static void checkFirst(sqlite3 *db, int older, int newer, unsigned count, bool more)
{
    seed(db, older, newer);
    const Page page = readPage(db);
    assert(page.rows.size() == count);
    assert(page.more == more);
}

static void checkTraversal(sqlite3 *db, int older, int newer, bool deleteCursor)
{
    seed(db, older, newer);
    sqlite3_stmt *expected = 0;
    check(db, sqlite3_prepare_v2(db, "SELECT rowid, ts FROM messages WHERE chat = 1"
                                " ORDER BY ts DESC, rowid DESC", -1, &expected, 0));
    std::vector<Cursor> reference;
    int result;
    while ((result = sqlite3_step(expected)) == SQLITE_ROW)
        reference.push_back(Cursor{sqlite3_column_int64(expected, 0), sqlite3_column_int64(expected, 1)});
    check(db, result, SQLITE_DONE);
    check(db, sqlite3_finalize(expected));
    assert(reference.size() == static_cast<unsigned>(older + newer));

    Page page = readPage(db);
    unsigned offset = 0;
    for (;;) {
        assert(!page.rows.empty());
        assert(page.rows.size() <= 50);
        for (const Cursor &row : page.rows) {
            assert(offset < reference.size());
            assert(row.rowid == reference[offset].rowid && row.ts == reference[offset].ts);
            ++offset;
        }
        if (!page.more)
            break;
        const Cursor cursor = page.rows.back();
        if (deleteCursor) {
            const std::string sql = "DELETE FROM messages WHERE rowid = " + std::to_string(cursor.rowid);
            exec(db, sql.c_str());
        }
        page = readPage(db, &cursor);
    }
    assert(offset == reference.size());
}

int main()
{
    sqlite3 *db = 0;
    check(db, sqlite3_open(":memory:", &db));
    exec(db, "CREATE TABLE messages (chat INTEGER, ts INTEGER, body BLOB)");
    exec(db, "CREATE INDEX messages_by_time ON messages(chat, ts)");

    checkFirst(db, 0, 0, 0, false);
    checkFirst(db, 0, 19, 19, false);
    checkFirst(db, 0, 20, 20, false);
    checkFirst(db, 0, 49, 49, false);
    checkFirst(db, 0, 50, 50, false);
    checkFirst(db, 0, 51, 50, true);
    checkFirst(db, 31, 19, 50, false);
    checkFirst(db, 31, 20, 20, true);
    checkFirst(db, 31, 21, 21, true);
    checkTraversal(db, 0, 10000, false);
    checkTraversal(db, 31, 21, false);
    checkTraversal(db, 80, 71, true);

    check(db, sqlite3_close(db));
}
