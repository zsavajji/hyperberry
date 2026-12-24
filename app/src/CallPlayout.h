#ifndef CALLPLAYOUT_H
#define CALLPLAYOUT_H

// When a call's playback needs silence, in ms; no Qt and no audio device, for tests/call_playout_test.cpp.
// Playback must not run dry: the phone's voice driver may then stop the microphone with it, and in the call of 2026-12-24 it
// stopped for good. So silence is written while no frame comes, and a frame that comes after some gets a lead again.
class CallPlayout
{
public:
    // Playback starts, and goes on after a pause, with Lead of silence ahead: what a packet may then be late by.
    // A hole in speech adds Frame to it, up to LeadMost; CalmMs without one takes Frame off again.
    enum { Frame = 60, Lead = 120, LeadMost = 240, CalmMs = 10000 };
    // Silence is written once this little is left to play: two of the device's fragments.
    enum { Margin = 64 };
    // The last frame this recent, it was a hole in speech; longer, the peer was silent and sent nothing.
    enum { HoleMs = 400 };

    CallPlayout() : m_endsAt(0), m_frameAt(-1), m_calmAt(0), m_lead(Lead), m_top(Lead), m_holes(0), m_filled(true) {}

    // How long a frame can be waited for before silence is due.
    int waitMs(long long now) const { return m_endsAt - Margin > now ? int(m_endsAt - Margin - now) : 0; }
    // ponytail: the phone's clock stands in for the device's; ask the device if a long call's delay ever grows.
    void wrote(long long now, int ms) { m_endsAt = (m_endsAt > now ? m_endsAt : now) + ms; }
    void filled() { m_filled = true; }
    // The device stopped all the same: nothing is queued any more.
    void dried(long long now) { m_endsAt = now; m_filled = true; }

    // A frame came: the silence to write ahead of it.
    int frame(long long now)
    {
        const long long waited = m_frameAt < 0 ? HoleMs : now - m_frameAt;
        m_frameAt = now;
        if (!m_filled)
            return 0;
        m_filled = false;
        if (waited < HoleMs) {
            m_holes++;
            m_lead = m_lead + Frame < LeadMost ? m_lead + Frame : int(LeadMost);
            m_top = m_lead > m_top ? m_lead : m_top;
            m_calmAt = now;
        } else if (m_lead > Lead && now - m_calmAt > CalmMs) {
            m_lead -= Frame;
            m_calmAt = now;
        }
        const long long queued = m_endsAt > now ? m_endsAt - now : 0;
        return queued < m_lead ? int(m_lead - queued) : 0;
    }

    int holes() const { return m_holes; }
    int leadTop() const { return m_top; }

private:
    long long m_endsAt, m_frameAt, m_calmAt;
    int m_lead, m_top, m_holes;
    bool m_filled;
};

#endif
