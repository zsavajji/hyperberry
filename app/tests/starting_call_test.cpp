#include "../src/StartingCall.h"

#include <cassert>

static QVariantMap call(const char *state, bool out)
{
    QVariantMap m;
    m["state"] = QString(state);
    m["out"] = out;
    return m;
}

int main()
{
    QVariantMap args;
    args["chat"] = QString("1@s.whatsapp.net");
    StartingCall s;

    // Placed as usual: the engine's events show.
    QVariantMap shown = s.begin("7", args);
    assert(shown["state"] == "calling" && shown["out"].toBool() && shown["id"] == "" && !shown["group"].toBool());
    assert(s.event(call("calling", true)) == StartingCall::Show);
    assert(!s.answered("7", true));
    assert(s.event(call("ended", true)) == StartingCall::Show);

    // Hung up first: the call is hung up when it comes, and its end stays unseen. One coming in still shows.
    s.begin("8", args);
    s.drop();
    assert(s.dropped());
    assert(s.event(call("ringing", false)) == StartingCall::Show);
    assert(s.event(call("calling", true)) == StartingCall::HangUp);
    assert(!s.answered("8", true));
    assert(s.dropped());
    assert(s.event(call("ended", true)) == StartingCall::Hide);
    assert(!s.dropped());

    // Hung up, then it couldn't be placed: no word of it. A failure not hung up is told.
    s.begin("9", args);
    s.drop();
    assert(!s.answered("5", false));
    assert(s.answered("9", false));
    assert(!s.dropped());
    s.begin("10", args);
    assert(!s.answered("10", false));

    // Nothing starting: nothing to drop.
    s.drop();
    assert(!s.dropped());
    return 0;
}
