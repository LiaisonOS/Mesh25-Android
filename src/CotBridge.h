//
// Mesh25 ↔ ATAK CoT bridge — PHASE 1: outbound only (Mesh25 → TAK).
// Turns every heard Mesh25 station (+ the local station) into a Cursor-on-Target
// marker sent over LOCAL IP (UDP) to ATAK/WinTAK. Pure IP adapter: it never
// touches RF, never sends CoT over the air. See Mesh25_ATAK_CoT_Bridge_Spec.md.
// Author: Sylvain Deguire (VA2OPS).
//
#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QHash>
#include <QSet>

class QUdpSocket;
class QTcpServer;
class QTcpSocket;
class QSslServer;
class QTimer;
class MeshEngine;

class CotBridge : public QObject
{
    Q_OBJECT
public:
    explicit CotBridge(QObject *parent = nullptr);

    void setEnabled(bool on);                       // master switch (starts/stops the socket+timer)
    void setTarget(const QString &host, int port);  // ATAK UDP input (default 127.0.0.1:4242)
    void setStations(const QVariantList &stations); // [{call,lat,lon,grid,comment}] heard stations
    void setLocal(const QVariantMap &me);           // {call,lat,lon,grid,hasFix} — the local station
    void sendChat(const QString &sender, const QString &text);  // RF chat → ATAK GeoChat (§6.6)
    // Inbound: TAK GeoChat → Mesh25 (opt-in). Accepted messages are sent on RF
    // directly through the engine (this object shares the engine's thread).
    void setInbound(bool on, int bindPort, const QString &targetRoom);
    // Lives on the engine's worker thread so inbound keeps running while the app
    // is backgrounded (behind ATAK). Accepted TAK chat is sent straight through
    // the engine (same thread), not via the GUI.
    void setEngine(MeshEngine *e) { m_engine = e; }
    void setLocalCall(const QString &call, bool valid) { m_myCall = call; m_identityValid = valid; }
    bool enabled() const { return m_enabled; }

signals:
    void statusChanged(const QString &s);
    void inboundNote(const QString &msg);           // UI hint (rejections, relays, …)

private slots:
    void refresh();                                 // re-send all markers (periodic + on change)
    void onInboundReadyRead();                       // inbound CoT datagrams (UDP)
    void onTcpConnection();                          // ATAK connected to our TCP endpoint
    void onTakConnection();                          // ATAK connected to our local TAK SERVER

private:
    void sendEvent(const QString &call, double lat, double lon, int ce,
                   bool gps, const QString &remarks);
    static int ceForGrid(const QString &grid);      // locator length → CoT horizontal error (m)
    bool parseGeoChat(const QByteArray &xml, QString *sender, QString *text, QString *uid) const;
    void handleInboundCot(const QByteArray &xml, bool asSelf = false);  // filter + relay one CoT event
    void writeToTak(const QByteArray &xml);         // push a CoT event to connected ATAK client(s)

    QUdpSocket *m_sock    = nullptr;
    QTimer     *m_timer   = nullptr;
    bool        m_enabled = false;
    QString     m_host    = QStringLiteral("127.0.0.1");
    int         m_port    = 4242;
    QVariantList m_stations;
    QVariantMap  m_local;
    MeshEngine  *m_engine = nullptr;                // same thread → inbound tx is direct
    QString      m_myCall;
    bool         m_identityValid = false;           // no TX under N0CALL

    // Inbound (TAK → Mesh25).
    QUdpSocket *m_inSock   = nullptr;               // unicast (Manage Outputs)
    QList<QUdpSocket *> m_mcastSocks;               // ATAK chat + SA multicast groups
    QTcpServer *m_tcpServer = nullptr;              // ATAK contact endpoint (tcp) connects here
    void drain(QUdpSocket *s);                      // process datagrams from one socket
    bool        m_inEnabled = false;
    int         m_inPort    = 4243;
    QString     m_inRoom    = QStringLiteral("CQ");
    int         m_inMaxChars = 200;
    int         m_inMinIntervalSec = 30;
    QString     m_inPrefix  = QStringLiteral("[TAK] ");
    QHash<QString, qint64> m_seenUids;              // uid → epoch ms (de-dup, 10 min)
    qint64      m_lastInboundToRf = 0;              // rate limit
    bool        m_warnedProtobuf = false;
    QSet<quint16> m_notedPorts;                     // diag: first packet seen per local port

    // Local TAK server — the clean same-phone path. ATAK plugs in here over TCP and
    // streams ALL its traffic (All Chat Rooms chat + position) to us. A message the
    // operator types in ATAK goes on RF as OUR OWN signed chat (asSelf) — no "[TAK]"
    // tag, no messaging yourself. Bind Any so a separate ATAK tablet can also connect.
    QSslServer *m_takServer = nullptr;              // TLS: ATAK forces SSL for TAK servers
    QList<QTcpSocket *> m_takClients;
    int         m_takPort = 18087;                  // non-standard: avoids ATAK's own 8087/8089
    QHash<QString, qint64> m_recentSelf;            // text→ms: don't echo the operator's own line back
    QString     m_atakCall;                         // learned ATAK callsign (for later self-labelling)

    // Defaults per the spec (not yet surfaced in the phase-1 UI).
    int     m_staleMin  = 30;
    int     m_refreshS  = 60;
    QString m_cotType   = QStringLiteral("a-f-G-U-C");
    QString m_team      = QStringLiteral("Cyan");
    QString m_uidPrefix = QStringLiteral("MESH25-");
    bool    m_sendLocal = true;
};
