//
// Author : Sylvain Deguire (VA2OPS)
//
#include "CotBridge.h"
#include "Notify.h"
#include "MeshEngine.h"

#include <QDebug>
// Temporary field diagnostic → `adb logcat | grep MESH25COT`. Remove once solid.
#define COTLOG(...) qWarning().noquote() << "MESH25COT" << __VA_ARGS__

#include <QUdpSocket>
#include <QTcpServer>
#include <QTcpSocket>
#include <QSslServer>
#include <QSslConfiguration>
#include <QSslCertificate>
#include <QSslKey>
#include <QSslSocket>
#include <QSslError>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QTimer>
#include <QXmlStreamWriter>
#include <QXmlStreamReader>
#include <QDateTime>
#include <QHostAddress>
#include <QUuid>
#include "TakIdentity.h"

CotBridge::CotBridge(QObject *parent) : QObject(parent)
{
    m_sock  = new QUdpSocket(this);
    m_timer = new QTimer(this);
    connect(m_timer, &QTimer::timeout, this, &CotBridge::refresh);
}

void CotBridge::setEnabled(bool on)
{
    if (m_enabled == on) return;
    m_enabled = on;
    if (on) {
        m_timer->start(m_refreshS * 1000);
        refresh();                                  // publish everyone now
        emit statusChanged("ATAK bridge on → " + m_host + ":" + QString::number(m_port));
    } else {
        m_timer->stop();
        emit statusChanged("ATAK bridge off");
    }
}

void CotBridge::setTarget(const QString &host, int port)
{
    m_host = host.trimmed().isEmpty() ? QStringLiteral("127.0.0.1") : host.trimmed();
    m_port = (port > 0 && port < 65536) ? port : 4242;
    if (m_enabled) emit statusChanged("ATAK bridge → " + m_host + ":" + QString::number(m_port));
}

void CotBridge::setStations(const QVariantList &stations)
{
    m_stations = stations;
    if (m_enabled) refresh();                       // a station appeared / moved → push
}

void CotBridge::setLocal(const QVariantMap &me)
{
    m_local = me;
}

int CotBridge::ceForGrid(const QString &grid)
{
    switch (grid.trimmed().size()) {
        case 4:  return 100000;     // 2° × 1°
        case 8:  return 400;        // ~650 × 460 m
        case 6:  default: return 4000;   // ~6.5 × 4.6 km
    }
}

void CotBridge::refresh()
{
    if (!m_enabled && m_takClients.isEmpty()) return;   // nothing listening either way
    // Heard stations (locator-grade position → estimated, larger ce).
    for (const QVariant &v : m_stations) {
        const QVariantMap s = v.toMap();
        const QString call = s.value("call").toString();
        if (call.isEmpty()) continue;
        const QString grid = s.value("grid").toString();
        const QString comment = s.value("comment").toString();
        QString remarks = "Mesh25 · " + grid;
        if (!comment.isEmpty()) remarks += " · " + comment;
        sendEvent(call, s.value("lat").toDouble(), s.value("lon").toDouble(),
                  ceForGrid(grid), /*gps=*/false, remarks);
    }
    // Local station.
    if (m_sendLocal && !m_local.isEmpty()) {
        const QString call = m_local.value("call").toString();
        if (!call.isEmpty() && call.toUpper() != "N0CALL") {
            const bool gps = m_local.value("hasFix").toBool();
            const QString grid = m_local.value("grid").toString();
            sendEvent(call, m_local.value("lat").toDouble(), m_local.value("lon").toDouble(),
                      gps ? 50 : ceForGrid(grid), gps,
                      gps ? QStringLiteral("Mesh25 · this station · GPS")
                          : ("Mesh25 · this station · " + grid));
        }
    }
    // Heartbeat to connected ATAK so it ALWAYS receives bytes — even with no GPS/
    // marker to send — and never declares a "data reception timeout". t-x-c-t = CoT ping.
    if (!m_takClients.isEmpty()) {
        const QString now = QDateTime::currentDateTimeUtc().toString("yyyy-MM-ddThh:mm:ss.zzzZ");
        const QString stale = QDateTime::currentDateTimeUtc().addSecs(60)
                                  .toString("yyyy-MM-ddThh:mm:ss.zzzZ");
        writeToTak(("<event version=\"2.0\" uid=\"MESH25-keepalive\" type=\"t-x-c-t\" how=\"m-g\""
                    " time=\"" + now + "\" start=\"" + now + "\" stale=\"" + stale + "\">"
                    "<point lat=\"0\" lon=\"0\" hae=\"9999999\" ce=\"9999999\" le=\"9999999\"/>"
                    "<detail/></event>").toUtf8());
    }
}

void CotBridge::sendEvent(const QString &call, double lat, double lon, int ce,
                          bool gps, const QString &remarks)
{
    if (lat == 0.0 && lon == 0.0) return;           // no position → no marker
    const QString now   = QDateTime::currentDateTimeUtc().toString("yyyy-MM-ddThh:mm:ss.zzzZ");
    const QString stale = QDateTime::currentDateTimeUtc().addSecs(m_staleMin * 60)
                              .toString("yyyy-MM-ddThh:mm:ss.zzzZ");

    QByteArray xml;
    QXmlStreamWriter w(&xml);                        // escapes every value properly
    w.writeStartDocument();
    w.writeStartElement("event");
    w.writeAttribute("version", "2.0");
    w.writeAttribute("uid", m_uidPrefix + call.toUpper());
    w.writeAttribute("type", m_cotType);
    w.writeAttribute("how", gps ? "m-g" : "h-e");   // GPS vs estimated-from-locator
    w.writeAttribute("time", now);
    w.writeAttribute("start", now);
    w.writeAttribute("stale", stale);
    w.writeEmptyElement("point");
    w.writeAttribute("lat", QString::number(lat, 'f', 6));
    w.writeAttribute("lon", QString::number(lon, 'f', 6));
    w.writeAttribute("hae", "9999999.0");
    w.writeAttribute("ce", QString::number(ce));
    w.writeAttribute("le", "9999999.0");
    w.writeStartElement("detail");
    w.writeEmptyElement("contact");
    w.writeAttribute("callsign", call);
    // When inbound is on, tell ATAK how to reach this station directly: localhost
    // UDP to our listener. A direct GeoChat to the station then unicasts here —
    // the only path that works ATAK→app on a single phone (multicast loop is off).
    if (m_inEnabled)
        w.writeAttribute("endpoint", "127.0.0.1:" + QString::number(m_inPort) + ":tcp");
    w.writeEmptyElement("__group");
    w.writeAttribute("name", m_team);
    w.writeAttribute("role", "Team Member");
    w.writeTextElement("remarks", remarks);
    w.writeEndElement();                            // detail
    w.writeEndElement();                            // event
    w.writeEndDocument();

    if (m_enabled)                                  // legacy UDP path to a separate ATAK
        m_sock->writeDatagram(xml, QHostAddress(m_host), quint16(m_port));
    writeToTak(xml);                                // live stream to a connected TAK client
}

// ─── Inbound: TAK GeoChat → Mesh25 (opt-in, §6) ───────────────────────────────
void CotBridge::setInbound(bool on, int bindPort, const QString &targetRoom)
{
    m_inRoom = targetRoom.trimmed().isEmpty() ? QStringLiteral("CQ") : targetRoom.trimmed();
    m_inPort = (bindPort > 0 && bindPort < 65536) ? bindPort : 4243;
    m_inEnabled = on;
    m_notedPorts.clear();
    m_warnedProtobuf = false;

    // Tear down whatever is open, then rebuild from scratch. Destroy the sockets
    // SYNCHRONOUSLY (not deleteLater) so their ports are freed before we rebind —
    // otherwise a quick off→on leaves the old socket holding the port ("in use").
    if (m_inSock) { m_inSock->close(); delete m_inSock; m_inSock = nullptr; }
    for (QUdpSocket *s : m_mcastSocks) { s->close(); delete s; }
    m_mcastSocks.clear();
    if (m_tcpServer) { m_tcpServer->close(); delete m_tcpServer; m_tcpServer = nullptr; }
    if (m_takServer) { m_takServer->close(); delete m_takServer; m_takServer = nullptr; }
    for (QTcpSocket *c : m_takClients) c->abort();
    m_takClients.clear();
    Notify::multicastLock(false);

    if (!on) { emit inboundNote("ATAK inbound OFF"); return; }

    QStringList opened;
    // 0) TCP endpoint — the path that works ATAK→app on ONE phone. We advertise
    //    our stations' contact endpoint as 127.0.0.1:<inPort>:tcp; a direct GeoChat
    //    to a station makes ATAK CONNECT here and stream the CoT. (UDP fails same-
    //    phone: ATAK binds the UDP endpoint port itself.)
    m_tcpServer = new QTcpServer(this);
    connect(m_tcpServer, &QTcpServer::newConnection, this, &CotBridge::onTcpConnection);
    if (m_tcpServer->listen(QHostAddress::LocalHost, quint16(m_inPort)))
        opened << ("tcp :" + QString::number(m_inPort));
    else
        emit inboundNote("TCP :" + QString::number(m_inPort) + " busy — "
                         + m_tcpServer->errorString());

    // 0b) Local TAK SERVER — the clean path. ATAK plugs in here and streams the chat
    //     you type (All Chat Rooms) to us over ONE TCP link, which works same-phone.
    //     Any = localhost and a separate ATAK tablet on the LAN both reach it.
    m_takServer = new QSslServer(this);
    {   // present this phone's own Mesh25 server cert (generated by TakIdentity on
        // first run — no key ships in the APK or repo; ATAK trusts it by importing
        // the mesh25-truststore.p12 we export to Downloads). ATAK FORCES SSL on
        // TAK-server connections, so this TLS identity is what lets ATAK connect —
        // fully offline, no server.
        QString idErr;
        if (TakIdentity::ensure(&idErr)) {
            QSslConfiguration cfg = QSslConfiguration::defaultConfiguration();
            // Serve the full chain (leaf + Mesh25-CA): ATAK validates the leaf
            // against the CA it imported from the truststore.
            cfg.setLocalCertificateChain(
                QSslCertificate::fromData(TakIdentity::certChainPem(), QSsl::Pem));
            cfg.setPrivateKey(QSslKey(TakIdentity::keyPem(), QSsl::Rsa, QSsl::Pem));
            cfg.setPeerVerifyMode(QSslSocket::VerifyNone);   // accept ATAK's client cert without checking
            m_takServer->setSslConfiguration(cfg);
            QString expErr;
            const QString where = TakIdentity::exportTruststore(&expErr);
            if (!where.isEmpty())
                emit inboundNote("ATAK truststore: " + where + " (pw atakatak) — import it in ATAK once");
            else
                emit inboundNote("ATAK truststore export: " + expErr);
            QString cliErr;
            const QString cli = TakIdentity::exportClientCert(&cliErr);
            if (!cli.isEmpty())
                emit inboundNote("ATAK client cert: " + cli + " (pw atakatak)");
            else
                emit inboundNote("ATAK client cert export: " + cliErr);
        } else {
            emit inboundNote("TAK TLS identity: " + idErr);
        }
    }
    connect(m_takServer, &QTcpServer::newConnection, this, &CotBridge::onTakConnection);
    // QSslServer may surface the (post-handshake) socket via pendingConnectionAvailable
    // rather than newConnection depending on Qt build — catch both so onTakConnection
    // always runs and the keepalive actually starts.
    connect(m_takServer, &QTcpServer::pendingConnectionAvailable, this, &CotBridge::onTakConnection);
    connect(m_takServer, &QSslServer::startedEncryptionHandshake, this,
            [this](QSslSocket *){ emit inboundNote("ATAK: TLS handshake…"); });
    connect(m_takServer, &QSslServer::errorOccurred, this,
            [this](QSslSocket *, QAbstractSocket::SocketError e){
                emit inboundNote("TAK TLS socket error " + QString::number(int(e))); });
    connect(m_takServer, &QSslServer::sslErrors, this,
            [this](QSslSocket *, const QList<QSslError> &errs){
                for (const QSslError &er : errs) emit inboundNote("TAK TLS: " + er.errorString()); });
    if (m_takServer->listen(QHostAddress::Any, quint16(m_takPort)))
        opened << ("TAK-server(TLS) :" + QString::number(m_takPort));
    else
        emit inboundNote("TAK server :" + QString::number(m_takPort) + " busy — "
                         + m_takServer->errorString());

    // 1) Unicast — ATAK "Manage Outputs" UDP feed (AnyIPv4 = loopback + LAN).
    m_inSock = new QUdpSocket(this);
    connect(m_inSock, &QUdpSocket::readyRead, this, &CotBridge::onInboundReadyRead);
    if (m_inSock->bind(QHostAddress::AnyIPv4, quint16(m_inPort),
                       QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint))
        opened << QString::number(m_inPort);
    else
        emit inboundNote("UDP :" + QString::number(m_inPort) + " busy ("
                         + m_inSock->errorString() + ") — optional; chat uses multicast");

    // 2) ATAK multicast groups. GeoChat goes to 224.10.10.1:17012. ATAK also
    //    beacons its own position to the SA group 239.2.3.1:6969 automatically —
    //    we join that purely as a diagnostic: if SA arrives, multicast works.
    //    Which interface ATAK uses depends on the network, so join on EVERY
    //    multicast-capable interface that is up.
    Notify::multicastLock(true);                    // Android: else multicast is dropped
    struct Grp { const char *addr; quint16 port; };
    const Grp groups[] = { {"224.10.10.1", 17012}, {"239.2.3.1", 6969} };
    for (const Grp &g : groups) {
        QUdpSocket *s = new QUdpSocket(this);
        connect(s, &QUdpSocket::readyRead, this, &CotBridge::onInboundReadyRead);
        const QHostAddress group(QString::fromLatin1(g.addr));
        QStringList ifs;
        if (s->bind(QHostAddress::AnyIPv4, g.port,
                    QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)) {
            for (const QNetworkInterface &nif : QNetworkInterface::allInterfaces()) {
                const auto f = nif.flags();
                if (!(f & QNetworkInterface::IsUp) || !(f & QNetworkInterface::CanMulticast))
                    continue;
                if (s->joinMulticastGroup(group, nif)) ifs << nif.humanReadableName();
            }
            if (ifs.isEmpty() && s->joinMulticastGroup(group)) ifs << "default";
        }
        if (!ifs.isEmpty()) {
            m_mcastSocks << s;
            opened << (QString::fromLatin1(g.addr) + ":" + QString::number(g.port)
                       + "[" + ifs.join(",") + "]");
        } else {
            emit inboundNote(QString("No multicast iface for %1:%2 (Wi-Fi ON?) — %3")
                             .arg(g.addr).arg(g.port).arg(s->errorString()));
            delete s;
        }
    }

    COTLOG("inbound ON listening" << opened.join(" + ") << "room" << m_inRoom);
    emit inboundNote("ATAK inbound ON — listening " + opened.join(" + ")
                     + " → room " + m_inRoom);
    refresh();      // re-publish markers now so ATAK learns our localhost endpoint
}

void CotBridge::onInboundReadyRead()
{
    drain(qobject_cast<QUdpSocket *>(sender()));
}

void CotBridge::drain(QUdpSocket *sock)
{
    while (sock && sock->hasPendingDatagrams()) {
        QByteArray buf(int(sock->pendingDatagramSize()), Qt::Uninitialized);
        sock->readDatagram(buf.data(), buf.size());
        if (buf.isEmpty()) continue;
        // Diagnostic: announce the FIRST packet seen on each local port, so we can
        // tell whether the chat multicast (:17012) is actually reaching us.
        const quint16 lp = sock->localPort();
        COTLOG("rx port" << lp << "size" << buf.size());
        if (!m_notedPorts.contains(lp)) {
            m_notedPorts.insert(lp);
            emit inboundNote("ATAK packets arriving on :" + QString::number(lp)
                             + " (" + QString::number(buf.size()) + " B)");
        }
        handleInboundCot(buf);
    }
}

// ATAK connected to our TCP contact endpoint. It streams CoT (XML, "protocol
// version 0"); read it and extract complete <event>…</event> blocks.
void CotBridge::onTcpConnection()
{
    while (m_tcpServer && m_tcpServer->hasPendingConnections()) {
        QTcpSocket *c = m_tcpServer->nextPendingConnection();
        COTLOG("tcp connect from" << c->peerAddress().toString());
        auto *buf = new QByteArray();
        connect(c, &QTcpSocket::readyRead, this, [this, c, buf] {
            buf->append(c->readAll());
            int end;
            while ((end = buf->indexOf("</event>")) >= 0) {
                const QByteArray ev = buf->left(end + 8);
                buf->remove(0, end + 8);
                COTLOG("tcp cot" << ev.size() << "B");
                handleInboundCot(ev);
            }
        });
        connect(c, &QTcpSocket::disconnected, this, [c, buf] { delete buf; c->deleteLater(); });
    }
}

// ATAK plugged into our LOCAL TAK SERVER. One TCP link carries the chat the operator
// types in ATAK. That chat goes on the air as OUR OWN identity (asSelf) — a normal
// VA2OPS-7 message, no "[TAK]" tag, no messaging yourself.
void CotBridge::onTakConnection()
{
    while (m_takServer && m_takServer->hasPendingConnections()) {
        QTcpSocket *c = m_takServer->nextPendingConnection();
        m_takClients << c;
        COTLOG("TAK connect from" << c->peerAddress().toString());
        emit inboundNote("✓ ATAK connected (TAK server :" + QString::number(m_takPort) + ")");
        if (m_timer) m_timer->start(5000);          // keepalive: feed ATAK so it won't time out
        refresh();                                  // push our station(s) immediately
        auto *buf = new QByteArray();
        auto *lastType = new QString();             // de-dup repeated SA so we don't spam
        connect(c, &QTcpSocket::readyRead, this, [this, c, buf, lastType] {
            buf->append(c->readAll());
            // TLS ClientHello starts with 0x16: ATAK has SSL ON, but our server is
            // plain TCP — this is the #1 cause of the green/red flapping + timeout.
            if (!buf->isEmpty() && quint8(buf->at(0)) == 0x16) {
                if (!m_warnedProtobuf) { m_warnedProtobuf = true;
                    emit inboundNote("⚠ ATAK is using SSL — turn SSL/TLS OFF for the :"
                                     + QString::number(m_takPort) + " server (we use plain TCP)."); }
                buf->clear(); c->abort(); return;
            }
            // ATAK speaking TAK Protocol (protobuf) starts with 0xBF; we read XML.
            if (!buf->isEmpty() && quint8(buf->at(0)) == 0xBF) {
                if (!m_warnedProtobuf) { m_warnedProtobuf = true;
                    emit inboundNote("ATAK is streaming protobuf, not XML — set its server "
                                     "pref to CoT/XML (or we add protobuf later)."); }
                buf->clear();
                return;
            }
            int end;
            while ((end = buf->indexOf("</event>")) >= 0) {
                const QByteArray ev = buf->left(end + 8);
                buf->remove(0, end + 8);
                // VISIBLE: show what ATAK actually streams, so we can see chat arrive.
                const int tp = ev.indexOf("type=\"");
                QString type = QStringLiteral("?");
                if (tp >= 0) { const int q = ev.indexOf('"', tp + 6);
                               if (q > tp + 6) type = QString::fromUtf8(ev.mid(tp + 6, q - tp - 6)); }
                if (type != *lastType) { *lastType = type;
                    emit inboundNote("ATAK event: " + type + " (" + QString::number(ev.size()) + " B)"); }
                handleInboundCot(ev, /*asSelf=*/true);
            }
        });
        connect(c, &QTcpSocket::disconnected, this, [this, c, buf, lastType] {
            m_takClients.removeAll(c); delete buf; delete lastType; c->deleteLater();
            if (m_takClients.isEmpty() && !m_enabled && m_timer) m_timer->stop();
            emit inboundNote("ATAK disconnected from TAK server");
        });
    }
}

// Shared inbound path for one CoT event (from UDP or TCP): filter + relay to RF.
void CotBridge::handleInboundCot(const QByteArray &xml, bool asSelf)
{
    if (xml.isEmpty()) return;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();

    // §6.4 TAK Protocol (protobuf) — magic 0xBF. Do not decode; hint once.
    if (quint8(xml.at(0)) == 0xBF) {
        if (!m_warnedProtobuf) {
            m_warnedProtobuf = true;
            emit inboundNote("ATAK is sending TAK Protocol. Set its output to XML (CoT).");
        }
        return;
    }

    QString sender, text, uid;
    if (!parseGeoChat(xml, &sender, &text, &uid)) {              // not GeoChat / malformed
        COTLOG("not-geochat, dropped");
        return;
    }
    COTLOG("geochat from" << sender << "uid" << uid << "text" << text);
    if (asSelf && !sender.isEmpty()) m_atakCall = sender;   // learn the ATAK callsign

    // §6.3 loop guard: never re-send our own echoes (uid "GeoChat.MESH25-…").
    if (uid.contains("GeoChat." + m_uidPrefix)) return;
    // de-dup (10-minute window).
    for (auto it = m_seenUids.begin(); it != m_seenUids.end(); ) {
        if (nowMs - it.value() > 600000) it = m_seenUids.erase(it); else ++it;
    }
    if (!uid.isEmpty()) {
        if (m_seenUids.contains(uid)) return;
        m_seenUids.insert(uid, nowMs);
    }
    text = text.simplified();
    if (text.isEmpty()) return;
    if (text.size() > m_inMaxChars) text = text.left(m_inMaxChars - 1) + QStringLiteral("…");
    if (sender.isEmpty()) sender = QStringLiteral("TAK");

    // Rate-limit only a FOREIGN relay; the operator's own chat (asSelf) is paced by
    // the engine's own outbox, so don't throttle what they type in ATAK.
    if (!asSelf && nowMs - m_lastInboundToRf < qint64(m_inMinIntervalSec) * 1000) {
        emit inboundNote("TAK message dropped (rate limit): " + sender + ": " + text);
        return;
    }
    // Send on RF through the engine (queued onto its thread — works backgrounded).
    if (!m_identityValid || !m_engine) {
        emit inboundNote("TAK msg blocked: set your callsign first");
        return;
    }
    m_lastInboundToRf = nowMs;
    // asSelf → the operator typed it in ATAK: put it on RF as OUR OWN chat (VA2OPS-7),
    // plain, to CQ. Remember it briefly so our RF→ATAK echo doesn't bounce it back.
    const QString line = asSelf ? text : (m_inPrefix + sender + ": " + text);
    const QString room = asSelf ? QStringLiteral("CQ") : m_inRoom;
    if (asSelf) m_recentSelf.insert(text.trimmed(), nowMs);
    QMetaObject::invokeMethod(m_engine, [eng = m_engine, room, line]{
        eng->command(QVariantMap{ {"type", "tx"}, {"to", room}, {"text", line} });
    }, Qt::QueuedConnection);
    emit inboundNote(asSelf ? ("↑ ATAK → air: " + line)
                            : ("↑ TAK → " + m_inRoom + ": " + line));
}

// Accept ONLY CoT GeoChat (type b-t-f). Returns false on anything else.
bool CotBridge::parseGeoChat(const QByteArray &xml, QString *sender,
                             QString *text, QString *uid) const
{
    QXmlStreamReader r(xml);
    bool isChat = false, inRemarks = false;
    QString evUid, chatSender, linkUid, remarks;
    while (!r.atEnd() && !r.hasError()) {
        const auto t = r.readNext();
        if (t == QXmlStreamReader::StartElement) {
            const QStringView name = r.name();
            if (name == u"event") {
                const auto a = r.attributes();
                if (a.value("type").toString() != QLatin1String("b-t-f")) return false;
                isChat = true;
                evUid = a.value("uid").toString();
            } else if (name == u"__chat") {
                chatSender = r.attributes().value("senderCallsign").toString();
            } else if (name == u"link") {
                linkUid = r.attributes().value("uid").toString();
            } else if (name == u"remarks") {
                inRemarks = true;
            }
        } else if (t == QXmlStreamReader::Characters && inRemarks) {
            remarks += r.text().toString();
        } else if (t == QXmlStreamReader::EndElement && r.name() == u"remarks") {
            inRemarks = false;
        }
    }
    if (r.hasError() || !isChat) return false;
    *sender = (chatSender.isEmpty() ? linkUid : chatSender).trimmed().toUpper();
    *text   = remarks.trimmed();
    *uid    = evUid;
    return true;
}

// RF chat heard → a GeoChat CoT event so TAK users see it in "All Chat Rooms".
// Outbound only; the UID carries the MESH25- prefix so a future inbound loop
// guard never sends it back to RF.
void CotBridge::sendChat(const QString &sender, const QString &text)
{
    if ((!m_enabled && m_takClients.isEmpty()) || sender.isEmpty() || text.trimmed().isEmpty()) return;
    // Loop guard: if this is the echo of a line the operator just typed in ATAK (we
    // already TX'd it asSelf), don't send it back to ATAK — they already see it.
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    for (auto it = m_recentSelf.begin(); it != m_recentSelf.end(); )
        if (nowMs - it.value() > 20000) it = m_recentSelf.erase(it); else ++it;
    if (m_recentSelf.contains(text.trimmed())) { m_recentSelf.remove(text.trimmed()); return; }

    // Place the chat at the sender's known position, else our own (else nowhere).
    double lat = 0, lon = 0; bool havePos = false;
    for (const QVariant &v : m_stations) {
        const QVariantMap s = v.toMap();
        if (s.value("call").toString().compare(sender, Qt::CaseInsensitive) == 0) {
            lat = s.value("lat").toDouble(); lon = s.value("lon").toDouble(); havePos = true; break;
        }
    }
    if (!havePos && !m_local.isEmpty()) {
        lat = m_local.value("lat").toDouble(); lon = m_local.value("lon").toDouble();
        havePos = (lat != 0.0 || lon != 0.0);
    }

    const QString now   = QDateTime::currentDateTimeUtc().toString("yyyy-MM-ddThh:mm:ss.zzzZ");
    const QString stale = QDateTime::currentDateTimeUtc().addSecs(300)
                              .toString("yyyy-MM-ddThh:mm:ss.zzzZ");
    const QString uid   = "GeoChat." + m_uidPrefix + sender.toUpper() + ".All Chat Rooms."
                          + QUuid::createUuid().toString(QUuid::WithoutBraces);

    QByteArray xml;
    QXmlStreamWriter w(&xml);
    w.writeStartDocument();
    w.writeStartElement("event");
    w.writeAttribute("version", "2.0");
    w.writeAttribute("uid", uid);
    w.writeAttribute("type", "b-t-f");              // GeoChat
    w.writeAttribute("how", "h-g-i-g-o");
    w.writeAttribute("time", now);
    w.writeAttribute("start", now);
    w.writeAttribute("stale", stale);
    w.writeEmptyElement("point");
    w.writeAttribute("lat", QString::number(lat, 'f', 6));
    w.writeAttribute("lon", QString::number(lon, 'f', 6));
    w.writeAttribute("hae", "9999999.0");
    w.writeAttribute("ce", havePos ? "4000" : "9999999.0");
    w.writeAttribute("le", "9999999.0");
    w.writeStartElement("detail");
    w.writeStartElement("__chat");
    w.writeAttribute("parent", "RootContactGroup");
    w.writeAttribute("groupOwner", "false");
    w.writeAttribute("chatroom", "All Chat Rooms");
    w.writeAttribute("id", "All Chat Rooms");
    w.writeAttribute("senderCallsign", sender);
    w.writeEmptyElement("chatgrp");
    w.writeAttribute("uid0", sender);
    w.writeAttribute("uid1", "All Chat Rooms");
    w.writeAttribute("id", "All Chat Rooms");
    w.writeEndElement();                            // __chat
    w.writeEmptyElement("link");
    w.writeAttribute("uid", m_uidPrefix + sender.toUpper());
    w.writeAttribute("type", m_cotType);
    w.writeAttribute("relation", "p-p");
    w.writeStartElement("remarks");
    w.writeAttribute("source", "Mesh25");
    w.writeAttribute("to", "All Chat Rooms");
    w.writeAttribute("time", now);
    w.writeCharacters(text);
    w.writeEndElement();                            // remarks
    w.writeEndElement();                            // detail
    w.writeEndElement();                            // event
    w.writeEndDocument();

    if (m_enabled) m_sock->writeDatagram(xml, QHostAddress(m_host), quint16(m_port));
    writeToTak(xml);
}

// Push one CoT event to every connected ATAK (TAK-server) client. A stream is
// concatenated <event>…</event>, so strip the XML prolog and newline-terminate.
void CotBridge::writeToTak(const QByteArray &xml)
{
    if (m_takClients.isEmpty()) return;
    QByteArray ev = xml;
    const int p = ev.indexOf("?>");
    if (ev.startsWith("<?xml") && p >= 0) ev = ev.mid(p + 2);
    ev = ev.trimmed();
    ev.append('\n');
    for (QTcpSocket *c : m_takClients)
        if (c->state() == QAbstractSocket::ConnectedState) c->write(ev);
}
