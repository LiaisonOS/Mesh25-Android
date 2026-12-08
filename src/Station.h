//
// Author  : Sylvain Deguire (VA2OPS)
// Date    : December 2026
// Purpose : Mesh25 Android station bridge (milestone 2a) — owns the reused
//           MeshEngine + Keystore + the Bluetooth KissTnc, and exposes the
//           station to QML: scan/connect a TNC, set identity, see the roster
//           and CQ traffic, send a line, beacon. The engine is the SAME C++
//           as the desktop (plain copy).
//
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QMap>
#include <QHash>
#include <QVariantMap>
#include <QVariantList>
#include <atomic>
#include <QtQml/qqmlregistration.h>

class QBluetoothDeviceDiscoveryAgent;
class QGeoPositionInfoSource;
class QGeoPositionInfo;
class QTimer;
class QThread;
class KissTnc;
class MeshEngine;
class CotBridge;
namespace mesh25 { class Keystore; }

class Station : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QStringList devices READ devices NOTIFY devicesChanged)
    Q_PROPERTY(QStringList roster READ roster NOTIFY rosterChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString callsign READ callsign NOTIFY identityChanged)
    Q_PROPERTY(QString grid READ grid NOTIFY identityChanged)
    Q_PROPERTY(bool txAllowed READ txAllowed NOTIFY identityChanged)  // false while call is unset / N0CALL
    Q_PROPERTY(bool connected READ connected NOTIFY statusChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY statusChanged)
    Q_PROPERTY(QString position READ position NOTIFY positionChanged)  // "grid · lat,lon" or "no fix"
    Q_PROPERTY(bool hasFix READ hasFix NOTIFY positionChanged)
    Q_PROPERTY(double myLat READ myLat NOTIFY positionChanged)
    Q_PROPERTY(double myLon READ myLon NOTIFY positionChanged)
    Q_PROPERTY(bool hasPos READ hasPos NOTIFY positionChanged)   // GPS fix OR a usable manual grid
    Q_PROPERTY(QVariantList stationPins READ stationPins NOTIFY rosterChanged)  // heard stations on the map
    Q_PROPERTY(bool cotEnabled READ cotEnabled WRITE setCotEnabled NOTIFY cotChanged)  // ATAK/TAK bridge
    Q_PROPERTY(QString cotHost READ cotHost WRITE setCotHost NOTIFY cotChanged)
    Q_PROPERTY(int cotPort READ cotPort WRITE setCotPort NOTIFY cotChanged)
    Q_PROPERTY(bool cotInbound READ cotInbound WRITE setCotInbound NOTIFY cotChanged)  // TAK→RF (opt-in)
    Q_PROPERTY(QVariantList keys READ keys NOTIFY keysChanged)        // known signing keys
    Q_PROPERTY(QString myFingerprint READ myFingerprint NOTIFY keysChanged)
    Q_PROPERTY(bool signing READ signing NOTIFY keysChanged)          // we have a private key to sign with
    Q_PROPERTY(QString keyChangedCall READ keyChangedCall NOTIFY keyAlertChanged)  // "" = no alert
    Q_PROPERTY(QString keyChangedFp READ keyChangedFp NOTIFY keyAlertChanged)
    Q_PROPERTY(bool notifyDm     READ notifyDm     WRITE setNotifyDm     NOTIFY notifyPrefsChanged)
    Q_PROPERTY(bool notifyRoom   READ notifyRoom   WRITE setNotifyRoom   NOTIFY notifyPrefsChanged)
    Q_PROPERTY(bool notifyMail   READ notifyMail   WRITE setNotifyMail   NOTIFY notifyPrefsChanged)
    Q_PROPERTY(bool notifyBeacon READ notifyBeacon WRITE setNotifyBeacon NOTIFY notifyPrefsChanged)
    Q_PROPERTY(QVariantList inbox READ inbox NOTIFY mailChanged)       // received mail
    Q_PROPERTY(QVariantList sent READ sent NOTIFY mailChanged)         // sent mail (+ ack)
    Q_PROPERTY(int unreadMail READ unreadMail NOTIFY mailChanged)
    Q_PROPERTY(bool parkingHost READ parkingHost WRITE setParkingHost NOTIFY parkChanged) // hold others' mail
    Q_PROPERTY(QVariantList heldMail READ heldMail NOTIFY parkChanged) // mail we hold for offline stations
    Q_PROPERTY(bool autoBeacon READ autoBeacon NOTIFY beaconChanged)
    Q_PROPERTY(int beaconMinutes READ beaconMinutes NOTIFY beaconChanged)
    Q_PROPERTY(bool beaconAtStartup READ beaconAtStartup WRITE setBeaconAtStartup NOTIFY beaconChanged)
    Q_PROPERTY(QStringList channels READ channels NOTIFY channelsChanged)   // "key\u0001display\u0001kind\u0001unread"
    Q_PROPERTY(QString currentChannel READ currentChannel NOTIFY currentChannelChanged)
    Q_PROPERTY(QString currentKind READ currentKind NOTIFY currentChannelChanged)  // room | dm
    Q_PROPERTY(QStringList lines READ lines NOTIFY linesChanged)            // current channel's rendered lines

public:
    explicit Station(QObject *parent = nullptr);
    ~Station() override;

    QStringList devices() const { return m_devices; }     // "Name\u0001address"
    QStringList roster() const;                           // "CALL\u0001grid\u0001comment"
    QString status() const { return m_status; }
    QString callsign() const { return m_callsign; }
    QString grid() const { return m_grid; }
    bool txAllowed() const { return hasValidIdentity(); }
    bool connected() const;
    bool scanning() const { return m_agent != nullptr; }
    QString position() const;
    bool hasFix() const { return m_hasFix; }
    double myLat() const;                                 // GPS fix, else manual-grid centre
    double myLon() const;
    bool hasPos() const;                                  // a position we can map (fix or grid)
    QVariantList stationPins() const;                     // {call,lat,lon,grid,comment}
    bool cotEnabled() const { return m_cotEnabled; }
    QString cotHost() const { return m_cotHost; }
    int cotPort() const { return m_cotPort; }
    bool cotInbound() const { return m_cotInbound; }
    void setCotEnabled(bool on);
    void setCotHost(const QString &host);
    void setCotPort(int port);
    void setCotInbound(bool on);
    QVariantList keys() const { return m_keys; }          // {call,fingerprint,verified,me}
    QString myFingerprint() const { return m_myFp; }
    bool signing() const { return m_signing; }
    QString keyChangedCall() const { return m_keyChgCall; }
    QString keyChangedFp() const { return m_keyChgFp; }
    bool notifyDm()     const { return m_notifyDm.load(); }
    bool notifyRoom()   const { return m_notifyRoom.load(); }
    bool notifyMail()   const { return m_notifyMail.load(); }
    bool notifyBeacon() const { return m_notifyBeacon.load(); }
    void setNotifyDm(bool v);
    void setNotifyRoom(bool v);
    void setNotifyMail(bool v);
    void setNotifyBeacon(bool v);
    QVariantList inbox() const { return m_inbox; }
    QVariantList sent() const { return m_sent; }
    int unreadMail() const;
    bool parkingHost() const { return m_parkingHost; }
    QVariantList heldMail() const { return m_heldMail; }
    void setParkingHost(bool on);
    bool autoBeacon() const { return m_autoBeacon; }
    int beaconMinutes() const { return m_beaconMin; }
    bool beaconAtStartup() const { return m_beaconAtStartup; }
    void setBeaconAtStartup(bool on);
    QStringList channels() const;
    QString currentChannel() const { return m_current; }
    QString currentKind() const { return m_chan.value(m_current).kind; }
    QStringList lines() const;

    Q_INVOKABLE void scan();
    Q_INVOKABLE void connectTo(const QString &address);
    Q_INVOKABLE void disconnectTnc();
    Q_INVOKABLE void setIdentity(const QString &callsign, const QString &grid);
    Q_INVOKABLE void beaconNow();
    Q_INVOKABLE void startGps();                          // ask permission + start the source
    Q_INVOKABLE void setAutoBeacon(bool on, int minutes);
    // Channels (rooms + DMs; a DM is a private channel keyed by the peer call).
    Q_INVOKABLE void setCurrentChannel(const QString &key);
    Q_INVOKABLE void sendText(const QString &text);      // to the current channel
    Q_INVOKABLE void joinRoom(const QString &code);
    Q_INVOKABLE void openDm(const QString &callsign);
    Q_INVOKABLE void closeChannel(const QString &key);   // leave a room / close a DM
    Q_INVOKABLE void clearChannel(const QString &key);   // wipe a channel's messages (keep it)
    // Key management.
    Q_INVOKABLE void refreshKeys();                      // ask the engine for the key list
    Q_INVOKABLE void keyVerify(const QString &call);     // mark a seen key as verified
    Q_INVOKABLE void keyRequest(const QString &call);    // (re)fetch one station's key
    Q_INVOKABLE void keyRequestAll();                    // net-wide "send me your key"
    Q_INVOKABLE void keyForget(const QString &call);     // drop a key from the store
    Q_INVOKABLE void keyAcceptChange();                  // accept the pending changed key
    Q_INVOKABLE void keyDismissChange();                 // dismiss the change alert (keep old key)
    Q_INVOKABLE void testNotify();                       // fire a test notification now (diagnostic)
    Q_INVOKABLE void allowBackground();                  // battery-optimization exemption dialog
    // Email (mail + parking store-and-forward).
    Q_INVOKABLE void sendMail(const QString &to, const QString &subject,
                              const QString &body, bool mesh);
    Q_INVOKABLE void parkMail(const QString &to, const QString &subject,
                              const QString &body);   // hold for an offline station
    Q_INVOKABLE void markMailRead(const QString &id);
    Q_INVOKABLE void deleteInbox(const QString &id);
    Q_INVOKABLE void deleteSent(const QString &id);
    Q_INVOKABLE void requestParkedMail();                // "any station holding my mail, send it"
    Q_INVOKABLE void refreshHeld();                      // refresh the held-mail list (host)
    Q_INVOKABLE void parkRemove(const QString &id);      // drop a held message
    Q_INVOKABLE void parkSend(const QString &id);        // force-deliver a held message now
    Q_INVOKABLE void setMailOpen(bool open);             // QML: the Mail screen is showing

signals:
    void devicesChanged();
    void rosterChanged();
    void statusChanged();
    void identityChanged();
    void positionChanged();
    void beaconChanged();
    void toast(const QString &text);           // transient in-app message (manual actions only)
    void channelsChanged();
    void currentChannelChanged();
    void linesChanged();
    void keysChanged();
    void keyAlertChanged();
    void mailChanged();
    void cotChanged();
    void notifyPrefsChanged();
    void parkChanged();

private:
    void initBackend();
    // The engine + TNC live on a worker thread (so they keep running when Qt
    // freezes the GUI thread in the background); these post work to that thread.
    void engineCommand(const QVariantMap &cmd);
    void tncOpen(const QString &address);
    void tncClose();
    void applyIdentity();                      // push m_callsign/m_ssid to engine + keystore
    void setStatus(const QString &s);
    void startScan();
    void onEngineEvent(const QString &type, const QVariantMap &d);
    // Runs on the WORKER thread (direct connection) so notifications + the badge
    // fire in the background, where the GUI thread is frozen. Touches only
    // thread-safe things (Notify JNI + the atomic counter).
    void onEngineEventBg(const QString &type, const QVariantMap &d);
    void onPosition(const QGeoPositionInfo &info);
    bool doBeacon();                           // send one beacon with the CURRENT fix; true if it went out
    // Channel helpers.
    // A DM channel is keyed by the peer's BASE callsign (matching how the
    // engine tags incoming DMs); `addr` is the full address (with SSID) to
    // send replies to — the exact station last heard.
    struct Chan { QString display; QString kind; QStringList lines; int unread = 0; QString addr; };
    static QString baseCall(const QString &c) { return c.section('-', 0, 0).toUpper(); }
    void ensureChannel(const QString &key, const QString &kind, const QString &display = QString());
    // A rendered line is encoded "who\u0001meta\u0001text\u0001flags" (flags:
    // "m"=mine, "s"=system) so the QML delegate can style it like the desktop.
    // `qid` (optional): a message we sent. When it is already pending (echoed
    // on "queued"), the matching line is updated in place instead of duplicated.
    void appendLine(const QString &key, const QString &kind, const QString &who,
                    const QString &meta, const QString &text, bool mine, bool system,
                    const QString &qid = QString());
    static QString verifyBadge(const QString &verification);
    // TX is forbidden until a real callsign is set: empty, "N0CALL"/"NOCALL",
    // or a call without both a letter and a digit never goes on air.
    bool hasValidIdentity() const;

    QBluetoothDeviceDiscoveryAgent *m_agent = nullptr;
    QGeoPositionInfoSource *m_gps = nullptr;
    QTimer           *m_beaconTimer = nullptr;
    QThread          *m_worker  = nullptr;     // runs the TNC + engine off the GUI thread
    QThread          *m_cotWorker = nullptr;   // runs the ATAK bridge off the RF timing thread
    KissTnc          *m_tnc    = nullptr;
    MeshEngine       *m_engine = nullptr;
    mesh25::Keystore *m_ks     = nullptr;
    CotBridge        *m_cot    = nullptr;      // ATAK/TAK CoT bridge (GUI-thread, outbound)
    void feedCot();                            // push roster + local station to the bridge
    bool    m_cotEnabled = false;
    QString m_cotHost = QStringLiteral("127.0.0.1");
    int     m_cotPort = 4242;
    bool    m_cotInbound = false;
    int     m_cotInPort = 4243;
    QString m_cotRoom = QStringLiteral("CQ");
    bool              m_connected = false;     // cached (TNC lives on the worker thread)
    std::atomic<int>  m_bgUnread{0};           // background unread count (worker-owned, for the icon badge)
    // Per-type notification toggles (read on the worker thread → atomic).
    std::atomic<bool> m_notifyDm{true};
    std::atomic<bool> m_notifyRoom{true};
    std::atomic<bool> m_notifyMail{true};
    std::atomic<bool> m_notifyBeacon{true};

    QStringList m_devices;
    QMap<QString, QString> m_rosterMap;        // CALL -> "grid\u0001comment"
    QString m_status = "idle";
    QString m_callsign;                        // full "CALL" or "CALL-SSID"
    QString m_base;
    int     m_ssid = 0;
    QString m_grid;                            // manual grid fallback (no fix)
    double  m_lat = 0, m_lon = 0;
    bool    m_hasFix = false;
    bool    m_autoBeacon = false;
    int     m_beaconMin = 10;
    bool    m_beaconAtStartup = false;         // send one beacon when the TNC connects

    QMap<QString, Chan> m_chan;                // channel key -> messages/unread
    QStringList m_order;                       // channel display order
    QString m_current = "CQ";
    QHash<QString, QString> m_pendLine;        // sent-msg qid -> its line, for in-place update

    bool    m_foreground = true;               // app visible? (notify only when not)
    bool    m_svcRunning = false;              // foreground keep-alive service up?
    int     totalUnread() const;               // across all channels (for the badge)
    void    updateBadge();                     // push total unread → launcher icon count

    QVariantList m_keys;                       // known keys {call,fingerprint,verified,me}
    QString m_myFp;                            // our own key fingerprint
    bool    m_signing = false;
    QString m_keyChgCall, m_keyChgNew, m_keyChgFp;  // pending "key changed" alert

    bool    m_mailOpen = false;                // Mail screen visible?
    bool    m_parkingHost = false;             // acting as a mailbox (hold offline stations' mail)
    QVariantList m_heldMail;                   // {id,from,to,subject,body,ts} we are holding
    QVariantList m_inbox, m_sent;              // mail {id,from/to,subject,body,ts,read/ack,...}
    void loadMail();
    void saveMail();
    QString mailDir() const;
};
