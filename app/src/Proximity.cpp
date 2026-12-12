#include "Proximity.h"

#include <bb/cascades/Application>
#include <bb/cascades/Window>
#include <bps/bps.h>
#include <bps/screen_input_guard.h>
#include <bps/sensor.h>
#include <audio/audio_manager_device.h>
#include <audio/audio_manager_routing.h>
#include <errno.h>
#include <unistd.h>
#include <QDebug>

Proximity::Proximity(QObject *parent)
    : QObject(parent)
    , m_users(0)
    , m_near(false)
    , m_sensorNear(false)
    , m_guardNear(false)
    , m_ear(0)
{
}

Proximity::~Proximity()
{
    if (!m_guards.isEmpty())
        screen_input_guard_stop_events(0); // which also turns the guard off, whatever its count
    if (m_users > 0) {
        m_users = 1;
        drop();
    }
    dropEar();
}

static void keepAwake(bool on)
{
    bb::cascades::Application *app = bb::cascades::Application::instance();
    if (app && app->mainWindow())
        app->mainWindow()->setScreenIdleMode(on ? bb::cascades::ScreenIdleMode::KeepAwake
                                                : bb::cascades::ScreenIdleMode::Normal);
}

void Proximity::acquire(QObject *holder)
{
    if (!holder || m_holders.contains(holder))
        return;
    m_holders.insert(holder);
    connect(holder, SIGNAL(destroyed(QObject *)), this, SLOT(holderGone(QObject *)));
    if (m_users++ > 0)
        return;
    keepAwake(true);
    // Cascades has started BPS already; the sensor domain is delivered to this handler.
    subscribe(sensor_get_domain());
    if (sensor_request_events(SENSOR_TYPE_PROXIMITY) != BPS_SUCCESS)
        qWarning("proximity: sensor refused, errno %d", errno);
    // The Screen Input Guard switches the screen off at the ear, and a sensor stops for an app that is not active: on the
    // Passport the reading never came while the guard was on (the system saw "close", the note stayed on the speaker).
    if (sensor_set_background(SENSOR_TYPE_PROXIMITY, true) != BPS_SUCCESS)
        qWarning("proximity: no readings in the background, errno %d", errno);
}

void Proximity::release(QObject *holder)
{
    if (!holder || !m_holders.remove(holder))
        return;
    disconnect(holder, SIGNAL(destroyed(QObject *)), this, SLOT(holderGone(QObject *)));
    drop();
}

void Proximity::holderGone(QObject *holder)
{
    if (m_holders.remove(holder))
        drop();
}

void Proximity::drop()
{
    if (m_users <= 0 || --m_users > 0)
        return;
    sensor_stop_events(SENSOR_TYPE_PROXIMITY);
    unsubscribe(sensor_get_domain());
    keepAwake(false);
    m_sensorNear = false;
    setNear(m_guardNear);
}

// The first holder turns the guard on, the last off: request_events starts the face detection and enable lets it turn the
// screen and the touchscreen off; stop_events ends both. Its status counts as near too (event()).
void Proximity::guard(QObject *holder, bool on)
{
    if (!holder || on == m_guards.contains(holder))
        return;
    if (on) {
        m_guards.insert(holder);
        connect(holder, SIGNAL(destroyed(QObject *)), this, SLOT(guardGone(QObject *)));
        if (m_guards.size() > 1)
            return;
        subscribe(screen_input_guard_get_domain());
        if (screen_input_guard_request_events(0) != BPS_SUCCESS || screen_input_guard_enable() != BPS_SUCCESS)
            qWarning("proximity: screen guard refused, errno %d", errno);
        return;
    }
    disconnect(holder, SIGNAL(destroyed(QObject *)), this, SLOT(guardGone(QObject *)));
    m_guards.remove(holder);
    guardGone(0);
}

// A holder left (0), or was destroyed while it asked: with none left the guard goes off.
void Proximity::guardGone(QObject *holder)
{
    if (holder && !m_guards.remove(holder))
        return;
    if (!m_guards.isEmpty())
        return;
    screen_input_guard_disable();
    screen_input_guard_stop_events(0);
    unsubscribe(screen_input_guard_get_domain());
    m_guardNear = false;
    setNear(m_sensorNear);
}

unsigned int Proximity::earHandle()
{
    if (m_ear)
        return m_ear;
    unsigned int h = 0;
    int rc = audio_manager_get_handle(AUDIO_TYPE_VOICE, getpid(), false, &h);
    if (rc == 0)
        rc = audio_manager_set_handle_type(h, AUDIO_TYPE_VOICE, AUDIO_DEVICE_HANDSET, AUDIO_DEVICE_DEFAULT);
    if (rc != 0) {
        qWarning("proximity: ear handle failed, rc %d", rc);
        if (h)
            audio_manager_free_handle(h);
        return 0;
    }
    qDebug("proximity: ear handle %u", h);
    return m_ear = h;
}

// The VOICE handle rules the phone's audio mode for as long as it exists, whichever handle the player has: audioman logged
// "audio mode overridden by type(voice),output(handset)" after the player went back to its own handle, and the note stayed
// on the earpiece. Freed, the mode is the player's again.
void Proximity::dropEar()
{
    if (!m_ear)
        return;
    const int rc = audio_manager_free_handle(m_ear);
    qDebug("proximity: ear handle %u freed, rc %d", m_ear, rc);
    m_ear = 0;
}

void Proximity::event(bps_event_t *event)
{
    // Near is the sensor's reading or the guard's own word, whichever says so: the guard is the system's judgment of a face at
    // the screen, and it came on the Passport when the reading did not.
    if (bps_event_get_domain(event) == screen_input_guard_get_domain()) {
        if (bps_event_get_code(event) == SCREEN_INPUT_GUARD_EVENT_STATUS) {
            m_guardNear = screen_input_guard_event_get_status(event) == SCREEN_INPUT_GUARD_STATUS_ACTIVATED;
            qDebug("proximity: screen guard %s", m_guardNear ? "on: the screen is off" : "off");
            setNear(m_sensorNear || m_guardNear);
        }
        return;
    }
    if (bps_event_get_domain(event) != sensor_get_domain()
        || bps_event_get_code(event) != SENSOR_PROXIMITY_READING)
        return;
    // 0.0 is close, 1.0 far.
    const float reading = sensor_event_get_proximity(event);
    const bool close = reading < 0.5f;
    if (close != m_sensorNear)
        qDebug("proximity: the sensor reads %.2f, %s", reading, close ? "close" : "far");
    m_sensorNear = close;
    setNear(m_sensorNear || m_guardNear);
}

void Proximity::setNear(bool on)
{
    if (m_near == on)
        return;
    m_near = on;
    emit nearChanged();
}
