//
// Author  : Sylvain Deguire (VA2OPS)
// Date    : December 2026
// Purpose : Station bridge implementation (milestone 2a).
//
#include "Station.h"

#include <QCoreApplication>
#include <QBluetoothDeviceDiscoveryAgent>
#include <QBluetoothDeviceInfo>
#include <QBluetoothAddress>
#ifdef Q_OS_ANDROID
#include <QJniObject>
#include <QJniEnvironment>
#endif
#include <QGeoPositionInfoSource>
#include <QGeoPositionInfo>
#include <QGeoCoordinate>
#include <QPermissions>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QDateTime>

#include "KissTnc.h"
#include "UsbSerial.h"
#include "MeshEngine.h"
#include "Keystore.h"
#include "Geo.h"
#include "Notify.h"
#include "CotBridge.h"
#include <QGuiApplication>
#include <QTimer>
#include <QThread>
#include <QJsonDocument>
#include <QJsonArray>
#include <QFile>
#include <QRandomGenerator>

Station::Station(QObject *parent) : QObject(parent)
{
    QSettings s;
    m_callsign = s.value("station/callsign").toString().trimmed().toUpper();
    m_grid = s.value("station/grid").toString().trimmed();
    if (m_callsign.isEmpty()) m_callsign = "N0CALL";
    m_autoBeacon = s.value("beacon/auto", false).toBool();
    m_beaconMin = s.value("beacon/minutes", 10).toInt();
    m_beaconAtStartup = s.value("beacon/atStartup", false).toBool();
    m_notifyDm.store(s.value("notify/dm", true).toBool());
    m_notifyRoom.store(s.value("notify/room", true).toBool());
    m_notifyMail.store(s.value("notify/mail", true).toBool());
    m_notifyBeacon.store(s.value("notify/beacon", true).toBool());
    m_parkingHost = s.value("park/host", false).toBool();
    m_cotEnabled = s.value("CotBridge/enabled", false).toBool();
    m_cotHost    = s.value("CotBridge/outHost", "127.0.0.1").toString();
    m_cotPort    = s.value("CotBridge/outPort", 4242).toInt();
    m_cotInbound = s.value("CotBridge/inEnabled", false).toBool();
    m_cotInPort  = s.value("CotBridge/inBindPort", 4243).toInt();
    m_cotRoom    = s.value("CotBridge/inTargetRoom", "CQ").toString();
    initBackend();
    startGps();
    loadMail();
    updateBadge();                                        // reflect any persisted unread mail
    if (m_autoBeacon) setAutoBeacon(true, m_beaconMin);   // resume auto-beacon

    Notify::requestPermission();                          // ask once (API 33+)
    m_foreground = (qApp->applicationState() == Qt::ApplicationActive);
    connect(qApp, &QGuiApplication::applicationStateChanged, this,
            [this](Qt::ApplicationState s) {
        m_foreground = (s == Qt::ApplicationActive);
        if (m_foreground) {                               // back in view → caught up
            if (m_chan.contains(m_current) && m_chan[m_current].unread) {
                m_chan[m_current].unread = 0; emit channelsChanged();
            }
            m_bgUnread = 0;                               // reset the background counter
            Notify::clear();                              // dismiss pop-ups
            Notify::badge(0);                             // clear the icon count
            Notify::widgetUnread(0);                      // clear the widget count
        }
    });

    // ATAK/TAK CoT bridge. It lives on its OWN worker thread (m_cotWorker), NOT the
    // engine/TNC thread, so its socket churn (TCP contact server, any multicast)
    // never adds latency to the KISS TX/RX timing. Inbound keeps receiving while
    // the app is backgrounded. All traffic across the boundary is queued: the
    // setters/feedCot post with invokeMethod; the RF→ATAK sendChat and ATAK→RF
    // tx are queued at their call sites (onEngineEventBg, CotBridge::handleInboundCot).
    m_cotWorker = new QThread(this);
    m_cot = new CotBridge(nullptr);                 // no parent → movable
    m_cot->moveToThread(m_cotWorker);
    connect(m_cot, &CotBridge::inboundNote, this, [this](const QString &msg) {
        // Post into the chat log (always visible) — the status line is hidden by
        // the callsign while connected. (Queued: cot thread → GUI thread.)
        appendLine(m_cotRoom, "room", "ATAK", "", msg, false, true);
    });
    connect(this, &Station::rosterChanged,   this, &Station::feedCot);
    connect(this, &Station::positionChanged, this, &Station::feedCot);
    connect(this, &Station::identityChanged, this, &Station::feedCot);
    m_cotWorker->start();
    // Initialise the bridge ON its thread (sockets/timers get its affinity).
    const QString host = m_cotHost; const int port = m_cotPort;
    const bool en = m_cotEnabled, inb = m_cotInbound, valid = hasValidIdentity();
    const int inport = m_cotInPort; const QString room = m_cotRoom, call = m_callsign;
    MeshEngine *eng = m_engine;
    QMetaObject::invokeMethod(m_cot, [this, eng, call, valid, host, port, en, inb, inport, room] {
        m_cot->setEngine(eng);
        m_cot->setLocalCall(call, valid);
        m_cot->setTarget(host, port);
        m_cot->setEnabled(en);
        m_cot->setInbound(inb, inport, room);
    }, Qt::QueuedConnection);
    feedCot();
}

Station::~Station()
{
    if (m_cotWorker) {
        if (m_cot) QMetaObject::invokeMethod(m_cot, [c = m_cot]{
            c->setInbound(false, 0, QString());  // close sockets + release multicast lock
            c->setEnabled(false);
        }, Qt::BlockingQueuedConnection);
        m_cotWorker->quit();
        m_cotWorker->wait(3000);
    }
    if (m_worker) {
        if (m_tnc) QMetaObject::invokeMethod(m_tnc, [t = m_tnc]{ t->close(); },
                                             Qt::BlockingQueuedConnection);
        m_worker->quit();
        m_worker->wait(3000);
    }
    delete m_cot;                            // no parent — created for its own thread
    delete m_engine;
    delete m_tnc;
    delete m_ks;
}

// --- post work to the worker thread (engine + TNC live there) ---
void Station::engineCommand(const QVariantMap &cmd)
{
    if (!m_engine) return;
    QMetaObject::invokeMethod(m_engine, [e = m_engine, cmd]{ e->command(cmd); },
                              Qt::QueuedConnection);
}
void Station::tncOpen(const QString &address)
{
    if (!m_tnc) return;
    QMetaObject::invokeMethod(m_tnc, [t = m_tnc, address]{ t->open(address); },
                              Qt::QueuedConnection);
}
void Station::tncClose()
{
    if (!m_tnc) return;
    QMetaObject::invokeMethod(m_tnc, [t = m_tnc]{ t->close(); }, Qt::QueuedConnection);
}

void Station::setStatus(const QString &s)
{
    m_status = s;
    emit statusChanged();
}

void Station::initBackend()
{
    // Keystore in the app-private data dir; generate our identity on first run.
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    const QString ksPath = dir + "/keystore.txt";
    m_ks = new mesh25::Keystore(ksPath.toStdString());

    // The TNC + engine run on a WORKER THREAD. Qt freezes the GUI thread when the
    // Activity is backgrounded; a secondary QThread with its own event loop keeps
    // running (kept alive by the foreground service + wake lock), so Bluetooth RX
    // and the engine — and thus notifications — keep working in the background.
    m_tnc    = new KissTnc(nullptr);            // no parent: movable to another thread
    m_engine = new MeshEngine(m_tnc, m_ks, nullptr);
    m_worker = new QThread(this);
    m_tnc->moveToThread(m_worker);
    m_engine->moveToThread(m_worker);

    // engine → GUI (queued: receiver is on the GUI thread).
    connect(m_engine, &MeshEngine::engineEvent, this, &Station::onEngineEvent);
    // engine → worker-thread notifier (DIRECT: runs on the engine's thread, so
    // notifications + badge fire in the background while the GUI thread is frozen).
    connect(m_engine, &MeshEngine::engineEvent, this, &Station::onEngineEventBg,
            Qt::DirectConnection);
    connect(m_tnc, &KissTnc::statusChanged, this, [this](const QString &msg) {
        if (!connected()) setStatus(msg);
    });
    m_worker->start();

    // start() runs ON the worker thread (queued in order before the commands below).
    QMetaObject::invokeMethod(m_engine, [this] {
        m_engine->start();                      // emits 'ready'; wires TNC signals
    }, Qt::QueuedConnection);

    applyIdentity();                            // queues keygen + setIdentity on worker

    // Default channels: CQ (always joined) + the standard rooms.
    ensureChannel("CQ", "room");
    for (const QString &r : { QStringLiteral("WX"), QStringLiteral("LOUNGE"),
                              QStringLiteral("EMERG") }) {
        engineCommand(QVariantMap{ {"type", "join"}, {"room", r} });
        ensureChannel(r, "room");
    }
    m_current = "CQ";

    if (m_parkingHost) {                         // resume mailbox-host mode
        engineCommand(QVariantMap{ {"type", "parking"}, {"enabled", true} });
        refreshHeld();
    }

    // Reconnect the last TNC automatically (KissTnc retries until in range).
    const QString last = QSettings().value("tnc/address").toString();
    if (!last.isEmpty()) {
        setStatus("reconnecting to the last TNC…");
        tncOpen(last);
    }
}

void Station::applyIdentity()
{
    const int dash = m_callsign.indexOf('-');
    m_base = dash >= 0 ? m_callsign.left(dash) : m_callsign;
    m_ssid = dash >= 0 ? m_callsign.mid(dash + 1).toInt() : 0;
    // Keystore + engine live on the worker thread; do the key-gen and setIdentity
    // THERE (one queued step, in order) so the Keystore is only touched by one
    // thread.
    if (m_engine) {
        const QString base = m_base; const int ssid = m_ssid;
        const bool valid = hasValidIdentity();
        QMetaObject::invokeMethod(m_engine, [e = m_engine, ks = m_ks, base, ssid, valid] {
            if (valid && ks && !ks->hasPrivateKey(base.toStdString()))
                ks->generateIdentity(base.toStdString());   // never mint a N0CALL key
            e->setIdentity(base, ssid);
        }, Qt::QueuedConnection);
    }
    emit identityChanged();
    emit positionChanged();   // a manual grid change moves my map marker
    Notify::widgetState(m_callsign, m_connected);   // reflect the call on the widget
    // Refresh the visible status so the header reflects the NEW call at once
    // (it is baked into strings like "on air — CALL").
    if (hasValidIdentity())
        setStatus(connected() ? ("on air — " + m_callsign) : ("ready as " + m_callsign));
}

bool Station::hasValidIdentity() const
{
    const QString b = m_base.toUpper();
    if (b.isEmpty() || b == "N0CALL" || b == "NOCALL") return false;
    bool hasLetter = false, hasDigit = false;
    for (const QChar &ch : b) {
        if (ch.isLetter()) hasLetter = true;
        else if (ch.isDigit()) hasDigit = true;
    }
    return hasLetter && hasDigit;          // a real callsign has both
}

void Station::setIdentity(const QString &callsign, const QString &grid)
{
    m_callsign = callsign.trimmed().toUpper();
    if (m_callsign.isEmpty()) m_callsign = "N0CALL";
    m_grid = grid.trimmed();
    QSettings s;
    s.setValue("station/callsign", m_callsign);
    s.setValue("station/grid", m_grid);
    applyIdentity();
}

bool Station::connected() const
{
    return m_connected;   // cached; the TNC lives on the worker thread
}

QStringList Station::roster() const
{
    QStringList out;
    for (auto it = m_rosterMap.constBegin(); it != m_rosterMap.constEnd(); ++it)
        out << it.key() + QChar(0x1) + it.value();   // CALL \x01 "grid\x01comment"
    return out;
}

// My own map position: the live GPS fix when we have one, otherwise the centre
// of the manually-entered grid (so the phone still appears on the map indoors).
double Station::myLat() const
{
    if (m_hasFix) return m_lat;
    double la = 0, lo = 0; Geo::posToLatLon(m_grid, la, lo); return la;
}
double Station::myLon() const
{
    if (m_hasFix) return m_lon;
    double la = 0, lo = 0; Geo::posToLatLon(m_grid, la, lo); return lo;
}
bool Station::hasPos() const
{
    if (m_hasFix) return true;
    double la = 0, lo = 0; return Geo::posToLatLon(m_grid, la, lo);
}

int Station::totalUnread() const
{
    int n = 0;
    for (const Chan &c : m_chan) n += c.unread;
    return n;
}
void Station::setNotifyDm(bool v)
{
    if (m_notifyDm.load() == v) return;
    m_notifyDm.store(v); QSettings().setValue("notify/dm", v); emit notifyPrefsChanged();
}
void Station::setNotifyRoom(bool v)
{
    if (m_notifyRoom.load() == v) return;
    m_notifyRoom.store(v); QSettings().setValue("notify/room", v); emit notifyPrefsChanged();
}
void Station::setNotifyMail(bool v)
{
    if (m_notifyMail.load() == v) return;
    m_notifyMail.store(v); QSettings().setValue("notify/mail", v); emit notifyPrefsChanged();
}
void Station::setNotifyBeacon(bool v)
{
    if (m_notifyBeacon.load() == v) return;
    m_notifyBeacon.store(v); QSettings().setValue("notify/beacon", v); emit notifyPrefsChanged();
}

void Station::updateBadge()
{
    // The icon badge is driven by the WORKER thread (onEngineEventBg) while
    // backgrounded, and cleared when the app returns to the foreground. These
    // GUI-side read actions happen while visible, where the badge is already 0,
    // so nothing to do here.
}

// The bridge lives on the worker thread, so every call into it is queued.
void Station::feedCot()
{
    if (!m_cot) return;
    const QVariantList pins = stationPins();      // computed on the GUI thread
    QVariantMap me;
    if (hasValidIdentity()) {
        me.insert("call", m_callsign);
        me.insert("lat", myLat());
        me.insert("lon", myLon());
        me.insert("grid", m_hasFix ? Geo::latLonToGrid(m_lat, m_lon) : m_grid);
        me.insert("hasFix", m_hasFix);
    }
    const QString call = m_callsign; const bool valid = hasValidIdentity();
    QMetaObject::invokeMethod(m_cot, [this, pins, me, call, valid] {
        m_cot->setLocalCall(call, valid);
        m_cot->setStations(pins);
        m_cot->setLocal(me);
    }, Qt::QueuedConnection);
}
void Station::setCotEnabled(bool on)
{
    if (m_cotEnabled == on) return;
    m_cotEnabled = on;
    QSettings().setValue("CotBridge/enabled", on);
    feedCot();
    if (m_cot) QMetaObject::invokeMethod(m_cot, [this, on]{ m_cot->setEnabled(on); },
                                         Qt::QueuedConnection);
    emit cotChanged();
}
void Station::setCotHost(const QString &host)
{
    if (m_cotHost == host) return;
    m_cotHost = host;
    QSettings().setValue("CotBridge/outHost", host);
    const QString h = m_cotHost; const int p = m_cotPort;
    if (m_cot) QMetaObject::invokeMethod(m_cot, [this, h, p]{ m_cot->setTarget(h, p); },
                                         Qt::QueuedConnection);
    emit cotChanged();
}
void Station::setCotPort(int port)
{
    if (m_cotPort == port) return;
    m_cotPort = port;
    QSettings().setValue("CotBridge/outPort", port);
    const QString h = m_cotHost; const int p = m_cotPort;
    if (m_cot) QMetaObject::invokeMethod(m_cot, [this, h, p]{ m_cot->setTarget(h, p); },
                                         Qt::QueuedConnection);
    emit cotChanged();
}
void Station::setCotInbound(bool on)
{
    if (m_cotInbound == on) return;
    m_cotInbound = on;
    QSettings().setValue("CotBridge/inEnabled", on);
    const int p = m_cotInPort; const QString r = m_cotRoom;
    if (m_cot) QMetaObject::invokeMethod(m_cot, [this, on, p, r]{ m_cot->setInbound(on, p, r); },
                                         Qt::QueuedConnection);
    emit cotChanged();
}

// Map markers: every heard station whose beacon grid decodes to a position
// (cell centre). My own marker is drawn from the live GPS fix (see myLat/myLon).
QVariantList Station::stationPins() const
{
    QVariantList out;
    for (auto it = m_rosterMap.constBegin(); it != m_rosterMap.constEnd(); ++it) {
        const QString pos     = it.value().section(QChar(0x1), 0, 0);   // grid OR "lat;lon"
        const QString comment = it.value().section(QChar(0x1), 1);
        double lat = 0, lon = 0;
        if (!Geo::posToLatLon(pos, lat, lon)) continue;      // no position yet
        out << QVariantMap{ {"call", it.key()}, {"lat", lat}, {"lon", lon},
                            {"grid", Geo::latLonToGrid(lat, lon)},    // clean display
                            {"comment", comment} };
    }
    return out;
}

// ---- Bluetooth discovery (unchanged from milestone 1) ----

#ifdef Q_OS_ANDROID
namespace {
// A Bluetooth radio already PAIRED with the phone does not answer an inquiry
// scan, so Qt's discovery never lists it — the operator would have to put the
// HT back into pairing mode every time. Ask Android for the bonded list
// directly (BluetoothAdapter.getBondedDevices) and show those. Needs the
// Bluetooth (CONNECT) permission; yields nothing without it. Entry format
// matches discovery: "name\u0001address".
void appendBondedDevices(QStringList &out)
{
    QJniObject adapter = QJniObject::callStaticObjectMethod(
        "android/bluetooth/BluetoothAdapter", "getDefaultAdapter",
        "()Landroid/bluetooth/BluetoothAdapter;");
    if (!adapter.isValid()) return;
    QJniObject set = adapter.callObjectMethod("getBondedDevices", "()Ljava/util/Set;");
    QJniEnvironment env;
    if (env.checkAndClearExceptions() || !set.isValid()) return;   // e.g. no CONNECT permission
    QJniObject it = set.callObjectMethod("iterator", "()Ljava/util/Iterator;");
    if (!it.isValid()) return;
    while (it.callMethod<jboolean>("hasNext", "()Z")) {
        QJniObject dev = it.callObjectMethod("next", "()Ljava/lang/Object;");
        if (!dev.isValid()) continue;
        if (dev.callMethod<jint>("getType", "()I") == 2 /* DEVICE_TYPE_LE */)
            continue;                                              // SPP TNCs are classic/dual
        QJniObject addr = dev.callObjectMethod("getAddress", "()Ljava/lang/String;");
        if (!addr.isValid()) continue;
        QJniObject nm = dev.callObjectMethod("getName", "()Ljava/lang/String;");
        const QString name = nm.isValid() ? nm.toString() : QStringLiteral("(unnamed)");
        const QString entry = name + QChar(0x1) + addr.toString();
        if (!out.contains(entry)) out << entry;
    }
}
} // namespace
#endif

void Station::scan()
{
    Notify::requestPermission();          // user action → Activity is resumed, prompt shows
    if (m_agent) return;                  // a Bluetooth discovery is already running

    // Wired USB KISS TNCs enumerate instantly and do NOT depend on Bluetooth
    // permission — list them FIRST, so a USB-only radio (e.g. TH-D72) works even
    // when Bluetooth is off or its permission is denied. "usb:<id>".
    m_devices.clear();
    // TNC25: the soft modem app on this phone (KISS over TCP, like
    // direwolf on a LiaisonOS box). Always offered; connecting simply fails
    // with a retry if the app is not running.
    m_devices << (QStringLiteral("TNC25 (this phone)") + QChar(0x1)
                  + QStringLiteral("tcp:127.0.0.1:8001"));
    for (const QString &u : UsbSerial::listDevices()) {
        const QStringList p = u.split(QChar(0x1));
        if (p.size() == 2)
            m_devices << (p[1] + " (USB)" + QChar(0x1) + "usb:" + p[0]);
    }
    emit devicesChanged();

    // Bluetooth discovery is the only part gated by Bluetooth permission.
    QBluetoothPermission perm;
    perm.setCommunicationModes(QBluetoothPermission::Access);
    switch (qApp->checkPermission(perm)) {
    case Qt::PermissionStatus::Undetermined:
        qApp->requestPermission(perm, this, [this](const QPermission &p) {
            if (p.status() == Qt::PermissionStatus::Granted) startScan();
            else setStatus(m_devices.isEmpty()
                ? "Bluetooth permission denied — enable it in Android settings"
                : "tap a USB device to connect (Bluetooth off)");
        });
        return;
    case Qt::PermissionStatus::Denied:
        setStatus(m_devices.isEmpty()
            ? "Bluetooth permission denied — enable it in Android settings"
            : "tap a USB device to connect (Bluetooth off — enable it in Android settings)");
        return;
    case Qt::PermissionStatus::Granted:
        startScan();
        return;
    }
}

void Station::startScan()
{
    // Bluetooth discovery only — USB TNCs are already listed by scan(). Reached
    // only once Bluetooth permission is granted, so it never blocks USB.
    if (m_agent) return;
#ifdef Q_OS_ANDROID
    // Show already-paired radios up front (inquiry won't surface them), so the HT
    // appears without being put back into pairing mode.
    appendBondedDevices(m_devices);
    emit devicesChanged();
#endif
    m_agent = new QBluetoothDeviceDiscoveryAgent(this);
    connect(m_agent, &QBluetoothDeviceDiscoveryAgent::deviceDiscovered, this,
            [this](const QBluetoothDeviceInfo &info) {
        if (!(info.coreConfigurations() & QBluetoothDeviceInfo::BaseRateCoreConfiguration))
            return;                              // classic SPP TNC, not BLE
        const QString entry = info.name() + QChar(0x1) + info.address().toString();
        if (!m_devices.contains(entry)) { m_devices << entry; emit devicesChanged(); }
    });
    connect(m_agent, &QBluetoothDeviceDiscoveryAgent::finished, this, [this]() {
        m_agent->deleteLater(); m_agent = nullptr;
        setStatus(m_devices.isEmpty() ? "no devices — is the TNC on and paired?"
                                      : "tap a device to connect");
    });
    connect(m_agent, QOverload<QBluetoothDeviceDiscoveryAgent::Error>::of(
                &QBluetoothDeviceDiscoveryAgent::errorOccurred), this,
            [this](QBluetoothDeviceDiscoveryAgent::Error) {
        const QString e = m_agent ? m_agent->errorString() : QString("scan error");
        if (m_agent) { m_agent->deleteLater(); m_agent = nullptr; }
        setStatus("scan error: " + e);
    });
    setStatus("scanning…");
    emit statusChanged();                        // scanning() flipped
    m_agent->start(QBluetoothDeviceDiscoveryAgent::ClassicMethod);
}

void Station::connectTo(const QString &address)
{
    setStatus("connecting…");
    Notify::requestIgnoreBattery();                  // keep running in the background
    QSettings().setValue("tnc/address", address);   // remember it for next launch
    tncOpen(address);                                // engine is already wired to the tnc
}

void Station::allowBackground()
{
    Notify::requestIgnoreBattery();
}

// ---- email (mail + parking) ----
QString Station::mailDir() const
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}
void Station::loadMail()
{
    auto read = [](const QString &path) -> QVariantList {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return {};
        const QJsonArray a = QJsonDocument::fromJson(f.readAll()).array();
        return a.toVariantList();
    };
    m_inbox = read(mailDir() + "/inbox.json");
    m_sent  = read(mailDir() + "/sent.json");
    emit mailChanged();
}
void Station::saveMail()
{
    QDir().mkpath(mailDir());
    auto write = [](const QString &path, const QVariantList &v) {
        QFile f(path);
        if (f.open(QIODevice::WriteOnly))
            f.write(QJsonDocument(QJsonArray::fromVariantList(v)).toJson(QJsonDocument::Compact));
    };
    write(mailDir() + "/inbox.json", m_inbox);
    write(mailDir() + "/sent.json",  m_sent);
}
int Station::unreadMail() const
{
    int n = 0;
    for (const QVariant &v : m_inbox) if (!v.toMap().value("read").toBool()) n++;
    return n;
}
void Station::sendMail(const QString &to, const QString &subject, const QString &body, bool mesh)
{
    const QString dest = to.trimmed().toUpper();
    if (!m_engine || dest.isEmpty() || !hasValidIdentity()) {
        if (!hasValidIdentity()) setStatus("set your callsign before transmitting");
        return;
    }
    const QString id = QString::number(QRandomGenerator::global()->generate(), 36).left(8)
                       + QString::number(QDateTime::currentMSecsSinceEpoch() % 46656, 36);
    QVariantMap cmd{ {"type", "mail"}, {"to", dest}, {"id", id},
                    {"subject", subject.left(60)}, {"body", body.left(500)} };
    if (mesh) cmd.insert("mesh", true);
    engineCommand(cmd);
    // 'mail-sent' will echo back and populate the Sent folder.
}
void Station::parkMail(const QString &to, const QString &subject, const QString &body)
{
    const QString dest = to.trimmed().toUpper();
    if (!m_engine || dest.isEmpty() || !hasValidIdentity()) {
        if (!hasValidIdentity()) setStatus("set your callsign before transmitting");
        return;
    }
    const QString id = QString::number(QRandomGenerator::global()->generate(), 36).left(8)
                       + QString::number(QDateTime::currentMSecsSinceEpoch() % 46656, 36);
    // Self-park: WE hold it and deliver automatically when we next hear the
    // recipient (host = our own callsign).
    engineCommand(QVariantMap{ {"type", "park"}, {"host", m_callsign}, {"to", dest},
                               {"id", id}, {"subject", subject.left(60)}, {"body", body.left(500)} });
    // 'park-sent' / 'park-stored' echo back → Sent folder + held list.
}
void Station::markMailRead(const QString &id)
{
    for (int i = 0; i < m_inbox.size(); ++i) {
        QVariantMap m = m_inbox[i].toMap();
        if (m.value("id").toString() == id && !m.value("read").toBool()) {
            m["read"] = true; m_inbox[i] = m; saveMail(); emit mailChanged();
            Notify::clear(); updateBadge();  // reading mail → dismiss alerts, recount
            break;
        }
    }
}
void Station::deleteInbox(const QString &id)
{
    for (int i = 0; i < m_inbox.size(); ++i)
        if (m_inbox[i].toMap().value("id").toString() == id) { m_inbox.removeAt(i); break; }
    saveMail(); emit mailChanged(); updateBadge();
}
void Station::deleteSent(const QString &id)
{
    for (int i = 0; i < m_sent.size(); ++i)
        if (m_sent[i].toMap().value("id").toString() == id) { m_sent.removeAt(i); break; }
    saveMail(); emit mailChanged();
}
void Station::requestParkedMail()
{
    if (m_engine) engineCommand(QVariantMap{ {"type", "park-request"} });  // broadcast
}
void Station::setParkingHost(bool on)
{
    if (m_parkingHost == on) return;
    m_parkingHost = on;
    QSettings().setValue("park/host", on);
    engineCommand(QVariantMap{ {"type", "parking"}, {"enabled", on} });
    if (on) refreshHeld();
    emit parkChanged();
}
void Station::refreshHeld()
{
    engineCommand(QVariantMap{ {"type", "park-list"} });       // → 'park-held' event
}
void Station::parkRemove(const QString &id)
{
    if (!id.isEmpty()) engineCommand(QVariantMap{ {"type", "park-remove"}, {"id", id} });
}
void Station::parkSend(const QString &id)
{
    if (!id.isEmpty()) engineCommand(QVariantMap{ {"type", "park-send"}, {"id", id} });
}
void Station::setMailOpen(bool open)
{
    m_mailOpen = open;
    if (open) Notify::clear();                 // opening mail drops the alert/badge
}

void Station::disconnectTnc()
{
    tncClose();
}

// ---- channels (rooms + DMs) ----

QStringList Station::channels() const
{
    QStringList out;
    for (const QString &key : m_order) {
        const Chan &c = m_chan.value(key);
        out << key + QChar(0x1) + c.display + QChar(0x1) + c.kind + QChar(0x1)
               + QString::number(c.unread);
    }
    return out;
}

QStringList Station::lines() const
{
    return m_chan.value(m_current).lines;
}

void Station::ensureChannel(const QString &key, const QString &kind, const QString &display)
{
    if (m_chan.contains(key)) return;
    Chan c;
    c.kind = kind;
    c.display = display.isEmpty() ? key : display;
    m_chan.insert(key, c);
    m_order << key;
    emit channelsChanged();
}

QString Station::verifyBadge(const QString &v)
{
    if (v == "Valid")   return QStringLiteral("✓");
    if (v == "Seen")    return QStringLiteral("✓ unverified");
    if (v == "Invalid") return QStringLiteral("✗ bad sig");
    return QString();                              // NotSigned / KeyNotFound: nothing
}

void Station::appendLine(const QString &key, const QString &kind, const QString &who,
                         const QString &meta, const QString &text, bool mine, bool system,
                         const QString &qid)
{
    ensureChannel(key, kind);
    Chan &c = m_chan[key];
    const QString flags = system ? QStringLiteral("s") : (mine ? QStringLiteral("m") : QString());
    const QString line = who + QChar(0x1) + meta + QChar(0x1) + text + QChar(0x1) + flags;
    // A sent line already shown when it was queued: update it in place.
    if (!qid.isEmpty() && m_pendLine.contains(qid)) {
        const int i = c.lines.lastIndexOf(m_pendLine.value(qid));
        if (i >= 0) c.lines[i] = line;
        else        c.lines << line;                 // was trimmed away — just add it
    } else {
        c.lines << line;
    }
    if (!qid.isEmpty()) m_pendLine.insert(qid, line); // remember for a later update
    while (c.lines.size() > 500) c.lines.removeFirst();
    if (key == m_current) emit linesChanged();           // keep the view fresh
    // Count as unread unless we're actively looking at it (current + foreground).
    if (!mine && !system && !(key == m_current && m_foreground)) {
        c.unread++;
        emit channelsChanged();
    }
}

void Station::setCurrentChannel(const QString &key)
{
    if (!m_chan.contains(key) || key == m_current) { m_current = key; emit currentChannelChanged(); emit linesChanged(); return; }
    m_current = key;
    if (m_chan[key].unread) { m_chan[key].unread = 0; emit channelsChanged(); }
    Notify::clear();                        // reading → dismiss the pop-up alerts
    updateBadge();                          // recompute icon count
    emit currentChannelChanged();
    emit linesChanged();
}

void Station::sendText(const QString &text)
{
    if (!m_engine || text.trimmed().isEmpty() || m_current.isEmpty()) return;
    if (!hasValidIdentity()) { setStatus("set your callsign before transmitting"); return; }
    // Room → send to the room code. DM → send to the peer's full address
    // (with SSID) so it reaches the exact station, even though the channel is
    // keyed by the base callsign.
    QString to = m_current;
    const Chan &c = m_chan.value(m_current);
    if (c.kind == "dm" && !c.addr.isEmpty()) to = c.addr;
    engineCommand(QVariantMap{ {"type", "tx"}, {"to", to}, {"text", text.trimmed()} });
}

void Station::joinRoom(const QString &code)
{
    const QString c = code.trimmed().toUpper();
    if (c.isEmpty()) return;
    engineCommand(QVariantMap{ {"type", "join"}, {"room", c} });
    ensureChannel(c, "room");
    setCurrentChannel(c);
}

void Station::openDm(const QString &callsign)
{
    const QString full = callsign.trimmed().toUpper();
    if (full.isEmpty() || full == m_callsign) return;
    const QString key = baseCall(full);              // channel keyed by base call
    ensureChannel(key, "dm", full);                  // ...but show the full call (with SSID)
    m_chan[key].addr = full;                          // reply to the exact station
    m_chan[key].display = full;
    emit channelsChanged();
    setCurrentChannel(key);
}

void Station::closeChannel(const QString &key)
{
    if (key == "CQ" || !m_chan.contains(key)) return;        // CQ stays
    if (m_chan[key].kind == "room")
        engineCommand(QVariantMap{ {"type", "leave"}, {"room", key} });
    m_chan.remove(key);
    m_order.removeAll(key);
    if (m_current == key) m_current = "CQ";
    emit channelsChanged();
    emit currentChannelChanged();
    emit linesChanged();
    updateBadge();
}

// ---- key management (engine does the crypto; we just drive/display) ----
void Station::refreshKeys()
{
    if (m_engine) engineCommand(QVariantMap{ {"type", "keys-list"} });
}
void Station::keyVerify(const QString &call)
{
    if (m_engine && !call.isEmpty())
        engineCommand(QVariantMap{ {"type", "key-verify"}, {"call", call} });
}
void Station::keyRequest(const QString &call)
{
    if (m_engine && !call.isEmpty())
        engineCommand(QVariantMap{ {"type", "key-request"}, {"call", call} });
}
void Station::keyRequestAll()
{
    if (m_engine) engineCommand(QVariantMap{ {"type", "key-request-all"} });
}
void Station::keyForget(const QString &call)
{
    if (m_engine && !call.isEmpty())
        engineCommand(QVariantMap{ {"type", "key-forget"}, {"call", call} });
}
void Station::keyAcceptChange()
{
    if (m_engine && !m_keyChgCall.isEmpty() && !m_keyChgNew.isEmpty())
        engineCommand(QVariantMap{ {"type", "key-accept"},
                                       {"call", m_keyChgCall}, {"newkey", m_keyChgNew} });
    m_keyChgCall.clear(); m_keyChgNew.clear(); m_keyChgFp.clear();
    emit keyAlertChanged();
    refreshKeys();
}
void Station::keyDismissChange()
{
    m_keyChgCall.clear(); m_keyChgNew.clear(); m_keyChgFp.clear();
    emit keyAlertChanged();
}

void Station::testNotify()
{
    Notify::requestPermission();                 // make sure we're allowed
    // Unique text each press so Android/Samsung never dedups it as a silent
    // repeat — a fair test of whether a notification actually posts.
    Notify::dm("Mesh25 test",
               "Notifications work — " + QDateTime::currentDateTime().toString("HH:mm:ss"), 1);
}

void Station::clearChannel(const QString &key)
{
    if (!m_chan.contains(key)) return;
    Chan &c = m_chan[key];
    c.lines.clear();
    for (const QString &qid : m_pendLine.keys()) m_pendLine.remove(qid);  // drop stale pend refs
    if (c.unread) { c.unread = 0; emit channelsChanged(); updateBadge(); }
    if (key == m_current) emit linesChanged();
}

// ---- GPS ----

QString Station::position() const
{
    if (!m_hasFix) return m_grid.isEmpty() ? QStringLiteral("no GPS fix")
                                           : (m_grid + "  (manual grid)");
    return Geo::latLonToGrid(m_lat, m_lon) + QString("  ·  %1, %2")
               .arg(m_lat, 0, 'f', 5).arg(m_lon, 0, 'f', 5);
}

void Station::startGps()
{
    QLocationPermission perm;
    perm.setAccuracy(QLocationPermission::Precise);
    switch (qApp->checkPermission(perm)) {
    case Qt::PermissionStatus::Undetermined:
        qApp->requestPermission(perm, this, [this](const QPermission &p) {
            if (p.status() == Qt::PermissionStatus::Granted) startGps();
        });
        return;
    case Qt::PermissionStatus::Denied:
        setStatus("location permission denied — beacons use the manual grid");
        return;
    case Qt::PermissionStatus::Granted:
        break;
    }
    if (m_gps) return;
    m_gps = QGeoPositionInfoSource::createDefaultSource(this);
    if (!m_gps) { setStatus("no GPS source on this device"); return; }
    connect(m_gps, &QGeoPositionInfoSource::positionUpdated, this, &Station::onPosition);
    m_gps->setUpdateInterval(5000);
    m_gps->startUpdates();
}

void Station::onPosition(const QGeoPositionInfo &info)
{
    const QGeoCoordinate c = info.coordinate();
    if (!c.isValid()) return;
    m_lat = c.latitude();
    m_lon = c.longitude();
    m_hasFix = true;
    emit positionChanged();
}

// ---- beacons (driven here so each one carries the CURRENT fix, APRS-style) ----

bool Station::doBeacon()
{
    if (!m_engine) return false;
    if (!hasValidIdentity()) { setStatus("set your callsign before transmitting"); return false; }
    const QString grid = m_hasFix ? Geo::latLonToGrid(m_lat, m_lon) : m_grid;
    const QString pos  = m_hasFix ? Geo::posString(m_lat, m_lon) : QString();
    engineCommand(QVariantMap{ {"type", "beacon"}, {"action", "once"},
                                   {"grid", grid}, {"pos", pos}, {"text", "QRV"} });
    return true;
}

void Station::beaconNow()
{
    // Manual button press: give the operator visible feedback (the auto-beacon
    // timer and the startup beacon call doBeacon() directly and stay silent).
    if (doBeacon()) emit toast(QStringLiteral("Beacon sent"));
}
void Station::setBeaconAtStartup(bool on)
{
    if (m_beaconAtStartup == on) return;
    m_beaconAtStartup = on;
    QSettings().setValue("beacon/atStartup", on);
    emit beaconChanged();
}

void Station::setAutoBeacon(bool on, int minutes)
{
    m_autoBeacon = on;
    if (minutes > 0) m_beaconMin = minutes;
    QSettings s;
    s.setValue("beacon/auto", m_autoBeacon);
    s.setValue("beacon/minutes", m_beaconMin);
    if (!m_beaconTimer) {
        m_beaconTimer = new QTimer(this);
        connect(m_beaconTimer, &QTimer::timeout, this, &Station::doBeacon);
    }
    if (m_autoBeacon) {
        m_beaconTimer->start(m_beaconMin * 60 * 1000);
        doBeacon();                              // one right away
    } else {
        m_beaconTimer->stop();
    }
    emit beaconChanged();
}

// ---- engine → UI ----

// WORKER THREAD. Fires notifications + the icon badge the instant a message
// arrives, so they work while the app is backgrounded (GUI thread frozen). Only
// touches Notify (JNI, thread-safe) and the atomic counter — never GUI data.
void Station::onEngineEventBg(const QString &type, const QVariantMap &d)
{
    // Latest text message on the widget — pushed for ALL incoming text, whether
    // the app is foreground or not (the widget should always reflect the mesh).
    if (type == "rx") {
        Notify::widgetLast(d.value("from").toString().toUpper() + ": "
                           + d.value("message").toString());
        // Echo ROOM chat into ATAK GeoChat (DMs stay private). We're on the engine
        // thread; the bridge lives on its own thread, so queue the call onto it.
        // Works while backgrounded; sendChat self-gates on the bridge being enabled.
        if (m_cot && d.value("kind").toString() != "dm") {
            const QString from = d.value("from").toString().toUpper();
            const QString msg  = d.value("message").toString();
            QMetaObject::invokeMethod(m_cot, [this, from, msg]{ m_cot->sendChat(from, msg); },
                                      Qt::QueuedConnection);
        }
    }

    // Echo our OWN outgoing room chat to ATAK as well, so the ATAK operator sees
    // the whole conversation — not just what we receive. "tx" fires when the line
    // actually leaves the air. DMs stay private, same as the rx path above.
    if (type == "tx" && m_cot && d.value("kind").toString() != "dm") {
        const QString from = m_callsign;        // our full "CALL-SSID" (already upper-cased)
        const QString msg  = d.value("message").toString();
        if (!msg.isEmpty())
            QMetaObject::invokeMethod(m_cot, [this, from, msg]{ m_cot->sendChat(from, msg); },
                                      Qt::QueuedConnection);
    }

    if (type != "rx" && type != "mail" && type != "beacon") return;
    if (Notify::isForeground()) return;        // visible → user sees it live; GUI handles UI

    QString title, body;
    bool counts = true;                        // does it bump the unread badge?
    if (type == "rx") {
        const QString kind = d.value("kind").toString();
        if (kind == "dm"  && !m_notifyDm.load())   return;
        if (kind != "dm"  && !m_notifyRoom.load()) return;
        const QString from = d.value("from").toString().toUpper();
        const QString key  = d.value("channel").toString().toUpper();
        body  = d.value("message").toString();
        title = (kind == "dm") ? from : (key + " · " + from);
    } else if (type == "mail") {
        if (!m_notifyMail.load()) return;
        title = "Mail · " + d.value("from").toString().toUpper();
        body  = d.value("subject").toString();
    } else {                                   // beacon — pops but doesn't badge
        if (!m_notifyBeacon.load()) return;
        const QString t = d.value("text").toString();
        title = d.value("from").toString().toUpper() + " · beacon";
        body  = t.isEmpty() ? QStringLiteral("on air") : t;
        counts = false;
    }
    Notify::dm(title, body, 0);                // pop + sound
    if (counts) {
        Notify::badge(++m_bgUnread);           // persistent icon count
        Notify::widgetUnread(m_bgUnread);      // home-screen widget
    }
}

void Station::onEngineEvent(const QString &type, const QVariantMap &d)
{
    if (type == "ready") {
        setStatus("ready as " + m_callsign);
        refreshKeys();                           // populate the Keys screen
    } else if (type == "status") {
        const QString st = d.value("state").toString();
        if (st == "open") {
            m_connected = true;
            setStatus("on air — " + m_callsign);
            Notify::startService("on air — " + m_callsign);   // keep alive in background
            m_svcRunning = true;
            if (m_beaconAtStartup) doBeacon();                 // one beacon on connect
        } else if (st == "close") {
            m_connected = false;
            setStatus("TNC link closed");
            Notify::stopService();
            m_svcRunning = false;
        } else if (st == "tnc-error") setStatus("TNC error: " + d.value("error").toString());
        Notify::widgetState(m_callsign, m_connected);      // home-screen widget
        emit statusChanged();
    } else if (type == "beacon") {
        const QString from = d.value("from").toString().toUpper();
        if (!from.isEmpty()) {
            const bool isNew = !m_rosterMap.contains(from);
            // Keep a position we already know (e.g. a precise "lat;lon" learned
            // from the 'grid' event) when this beacon's grid field is empty —
            // never clobber a good fix with a blank. Always refresh the comment.
            const QString newGrid = d.value("grid").toString();
            const QString prevPos = m_rosterMap.value(from).section(QChar(0x1), 0, 0);
            const QString pos = newGrid.isEmpty() ? prevPos : newGrid;
            const QString text = d.value("text").toString();
            m_rosterMap.insert(from, pos + QChar(0x1) + text);
            emit rosterChanged();
            Q_UNUSED(isNew);  // beacon notification handled on the worker thread
        }
    } else if (type == "grid") {
        const QString call = d.value("call").toString().toUpper();
        if (!call.isEmpty()) {
            const QString prev = m_rosterMap.value(call);
            const QString comment = prev.section(QChar(0x1), 1);
            m_rosterMap.insert(call, d.value("grid").toString() + QChar(0x1) + comment);
            emit rosterChanged();
        }
    } else if (type == "rx") {
        const QString kind = d.value("kind").toString();
        const QString from = d.value("from").toString();
        QString key = d.value("channel").toString();
        if (key.isEmpty()) key = "CQ";
        if (kind == "dm") {                           // group DMs by base call
            key = baseCall(key);
            ensureChannel(key, "dm", from.toUpper());
            m_chan[key].addr = from.toUpper();        // reply to whoever we heard
            m_chan[key].display = from.toUpper();     // show the full call (with SSID)
            emit channelsChanged();
        }
        const bool late = d.value("late").toBool();
        const qint64 sent = (qint64) d.value("sent").toDouble();
        const QDateTime when = (late && sent > 0) ? QDateTime::fromMSecsSinceEpoch(sent)
                                                   : QDateTime::currentDateTime();
        QString meta = when.toString("HH:mm:ss");
        const int seq = d.value("seq").toInt();
        if (seq > 0) meta += " · #" + QString::number(seq);
        const QString badge = verifyBadge(d.value("verification").toString());
        if (!badge.isEmpty()) meta += " · " + badge;
        const QString via = d.value("via").toString();
        if (!via.isEmpty()) meta += " · via " + via;
        if (late) meta += " · late";
        const QString body = d.value("message").toString();
        appendLine(key, kind.isEmpty() ? "room" : kind, from, meta, body, false, false);
        // Notifications + badge are posted on the WORKER thread (onEngineEventBg)
        // so they fire in the background; here we only keep the in-app UI current.
        // (RF chat → ATAK GeoChat is echoed from onEngineEventBg on the worker
        // thread, so it works while the app is backgrounded behind ATAK.)
    } else if (type == "queued") {
        // Held in the outbox (busy frequency): echo it NOW so the operator sees
        // their line immediately; "tx" will update it in place when it leaves.
        const QString kind = d.value("kind").toString();
        QString key = d.value("channel").toString();
        if (key.isEmpty()) key = "CQ";
        if (kind == "dm") key = baseCall(key);
        const QString meta = QDateTime::currentDateTime().toString("HH:mm:ss") + " · ⏳ sending";
        appendLine(key, kind.isEmpty() ? "room" : kind, m_callsign, meta,
                   d.value("message").toString(), true, false, d.value("qid").toString());
    } else if (type == "unqueued") {
        m_pendLine.remove(d.value("qid").toString());  // taken back before it sent
    } else if (type == "tx") {
        const QString kind = d.value("kind").toString();
        QString key = d.value("channel").toString();
        if (key.isEmpty()) key = "CQ";
        if (kind == "dm") key = baseCall(key);
        QString meta = QDateTime::currentDateTime().toString("HH:mm:ss");
        const int seq = d.value("seq").toInt();
        if (seq > 0) meta += " · #" + QString::number(seq);
        if (d.value("ack").toBool()) meta += " · ⏳";   // DM awaiting its ACK
        const QString qid = d.value("qid").toString();
        appendLine(key, kind.isEmpty() ? "room" : kind, m_callsign, meta,
                   d.value("message").toString(), true, false, qid);
        m_pendLine.remove(qid);                          // done pending
    } else if (type == "dm-acked") {
        // The peer confirmed our DM — turn the ⏳ on that sent line into ✓.
        const QString key = baseCall(d.value("channel").toString());
        const int seq = d.value("seq").toInt();
        if (m_chan.contains(key) && seq > 0) {
            Chan &c = m_chan[key];
            const QString tag = " · #" + QString::number(seq);
            for (int i = c.lines.size() - 1; i >= 0; --i) {
                const QStringList p = c.lines[i].split(QChar(0x1));
                if (p.size() >= 4 && p[3] == "m" && p[1].contains(tag)
                    && p[1].contains(QStringLiteral("⏳"))) {
                    QString meta = p[1];
                    meta.replace(QStringLiteral("⏳"), QStringLiteral("✓"));
                    c.lines[i] = p[0] + QChar(0x1) + meta + QChar(0x1) + p[2] + QChar(0x1) + p[3];
                    if (key == m_current) emit linesChanged();
                    break;
                }
            }
        }
    } else if (type == "mail") {                         // received mail → Inbox
        const QString id = d.value("id").toString();
        bool dup = false;
        for (const QVariant &v : m_inbox)
            if (v.toMap().value("id").toString() == id && !id.isEmpty()) { dup = true; break; }
        if (!dup) {
            m_inbox.prepend(QVariantMap{
                {"id", id}, {"from", d.value("from").toString().toUpper()},
                {"subject", d.value("subject").toString()}, {"body", d.value("body").toString()},
                {"ts", QDateTime::currentSecsSinceEpoch()}, {"read", false},
                {"verification", d.value("verification").toString()},
                {"parked", !d.value("parkedVia").toString().isEmpty()} });
            while (m_inbox.size() > 300) m_inbox.removeLast();
            saveMail(); emit mailChanged();
            // Notification/badge handled on the worker thread (onEngineEventBg).
        }
    } else if (type == "mail-sent") {                    // our outgoing mail → Sent
        m_sent.prepend(QVariantMap{
            {"id", d.value("id").toString()}, {"to", d.value("to").toString().toUpper()},
            {"subject", d.value("subject").toString()}, {"body", d.value("body").toString()},
            {"ts", QDateTime::currentSecsSinceEpoch()}, {"ack", false},
            {"mesh", d.value("mesh").toBool()} });
        while (m_sent.size() > 300) m_sent.removeLast();
        saveMail(); emit mailChanged();
    } else if (type == "mail-ack") {                     // recipient confirmed → Sent ✓
        const QString id = d.value("id").toString();
        for (int i = 0; i < m_sent.size(); ++i) {
            QVariantMap m = m_sent[i].toMap();
            if (m.value("id").toString() == id) { m["ack"] = true; m_sent[i] = m; break; }
        }
        saveMail(); emit mailChanged();
    } else if (type == "park-mode") {
        m_parkingHost = d.value("enabled").toBool();
        emit parkChanged();
        refreshHeld();
    } else if (type == "park-sent") {            // our outgoing parked mail → Sent (parked)
        m_sent.prepend(QVariantMap{
            {"id", d.value("id").toString()}, {"to", d.value("to").toString().toUpper()},
            {"subject", d.value("subject").toString()}, {"body", QString()},
            {"ts", QDateTime::currentSecsSinceEpoch()}, {"ack", false}, {"parked", true} });
        while (m_sent.size() > 300) m_sent.removeLast();
        saveMail(); emit mailChanged();
    } else if (type == "park-held") {
        m_heldMail = d.value("items").toList();
        emit parkChanged();
    } else if (type == "park-stored" || type == "park-purged" || type == "park-served"
               || type == "park-delivered") {
        // Our self-parked mail was picked up → mark it delivered in Sent (⏳ → ✓).
        if (type == "park-purged" || type == "park-delivered") {
            const QString pid = d.value("id").toString();
            for (int i = 0; i < m_sent.size() && !pid.isEmpty(); ++i) {
                QVariantMap m = m_sent[i].toMap();
                if (m.value("id").toString() == pid) { m["ack"] = true; m_sent[i] = m;
                                                       saveMail(); emit mailChanged(); break; }
            }
        }
        refreshHeld();                           // a held item changed → re-pull the list
    } else if (type == "keys") {
        m_keys    = d.value("items").toList();
        m_myFp    = d.value("myfp").toString();
        m_signing = d.value("signing").toBool();
        emit keysChanged();
    } else if (type == "key-changed") {
        // A station is signing with a DIFFERENT key than we trusted — surface
        // it (possible impersonation / legitimate re-key) for the operator.
        m_keyChgCall = d.value("from").toString().toUpper();
        m_keyChgNew  = d.value("newkey").toString();
        m_keyChgFp   = d.value("fingerprint").toString();
        emit keyAlertChanged();
    } else if (type == "key-learned" || type == "key-verified"
               || type == "key-generated") {
        refreshKeys();                                   // list changed → re-pull
    }
}
