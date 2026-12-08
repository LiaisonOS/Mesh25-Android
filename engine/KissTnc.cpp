//
// Mesh25 — KissTnc.cpp  (ANDROID COPY — Bluetooth RFCOMM transport)
// Author : Sylvain Deguire (VA2OPS)
//
#include "KissTnc.h"
#include "Ax25.h"

#include <QBluetoothSocket>
#include <QBluetoothAddress>
#include <QBluetoothUuid>
#include <QTcpSocket>
#include <QTimer>
#include <QDebug>

KissTnc::KissTnc(QObject *parent) : QObject(parent) {}

KissTnc::~KissTnc()
{
    if (m_sock) m_sock->close();
    if (m_usb)  m_usb->close();
}

void KissTnc::setStatus(const QString &s)
{
    m_status = s;
    emit statusChanged(s);
}

void KissTnc::open(const QString &device, int baud)
{
    m_device = device.trimmed();
    m_want = true;
    if (m_device.isEmpty()) return;
    close();                                  // drop any previous link (keeps m_want)
    m_want = true;
    m_decoder.reset();
    // "usb:<deviceId>" selects the USB-serial transport, "tcp:host:port" the
    // TCP KISS transport (LiaisonTNC soft modem, direwolf-style); anything
    // else is a Bluetooth address (classic SPP).
    m_isUsb = m_device.startsWith(QLatin1String("usb:"));
    m_isTcp = m_device.startsWith(QLatin1String("tcp:"));
    if (m_isUsb) { openUsb(baud); return; }
    if (m_isTcp) { openTcp(); return; }
    m_sock = new QBluetoothSocket(QBluetoothServiceInfo::RfcommProtocol, this);
    connect(m_sock, &QBluetoothSocket::connected,    this, &KissTnc::onConnected);
    connect(m_sock, &QBluetoothSocket::disconnected, this, &KissTnc::onDisconnected);
    connect(m_sock, &QBluetoothSocket::readyRead,    this, &KissTnc::onReadyRead);
    connect(m_sock, QOverload<QBluetoothSocket::SocketError>::of(
                &QBluetoothSocket::errorOccurred), this,
            [this](QBluetoothSocket::SocketError) {
        setStatus(m_sock ? m_sock->errorString() : QStringLiteral("link error"));
        if (m_up) { m_up = false; emit closed(); }
        retryConnect();
    });
    setStatus(QStringLiteral("connecting to %1…").arg(m_device));
    // Serial Port Profile — the service a KISS TNC exposes over Bluetooth.
    m_sock->connectToService(QBluetoothAddress(m_device),
                             QBluetoothUuid(QBluetoothUuid::ServiceClassUuid::SerialPort));
}

void KissTnc::openUsb(int baud)
{
    if (!m_usb) {
        m_usb = new UsbSerial(this);
        connect(m_usb, &UsbSerial::opened,        this, &KissTnc::onConnected);
        connect(m_usb, &UsbSerial::closed,        this, &KissTnc::onDisconnected);
        connect(m_usb, &UsbSerial::statusChanged, this, [this](const QString &s) { setStatus(s); });
        connect(m_usb, &UsbSerial::bytesReceived, this, &KissTnc::handleIncoming);
    }
    const int id = m_device.mid(4).toInt();   // after "usb:"
    setStatus(QStringLiteral("opening USB TNC…"));
    m_usb->open(id, baud > 0 ? baud : 9600);
}

void KissTnc::openTcp()
{
    // "tcp:host:port" — bare "tcp:" means LiaisonTNC on this phone.
    QString hostport = m_device.mid(4);
    if (hostport.isEmpty()) hostport = QStringLiteral("127.0.0.1:8001");
    const int colon = hostport.lastIndexOf(QChar(':'));
    const QString host = (colon > 0) ? hostport.left(colon) : hostport;
    const quint16 port = (colon > 0) ? quint16(hostport.mid(colon + 1).toUInt()) : 8001;

    m_tcp = new QTcpSocket(this);
    connect(m_tcp, &QTcpSocket::connected,    this, &KissTnc::onConnected);
    connect(m_tcp, &QTcpSocket::disconnected, this, &KissTnc::onDisconnected);
    connect(m_tcp, &QTcpSocket::readyRead,    this, &KissTnc::onReadyRead);
    connect(m_tcp, &QTcpSocket::errorOccurred, this,
            [this](QAbstractSocket::SocketError) {
        setStatus(m_tcp ? m_tcp->errorString() : QStringLiteral("link error"));
        if (m_up) { m_up = false; emit closed(); }
        retryConnect();
    });
    setStatus(QStringLiteral("connecting to %1:%2…").arg(host).arg(port));
    m_tcp->connectToHost(host, port);
}

void KissTnc::close()
{
    m_want = false;
    if (m_retry) m_retry->stop();
    if (m_sock) {
        QBluetoothSocket *s = m_sock;
        m_sock = nullptr;
        s->close();
        s->deleteLater();
    }
    if (m_tcp) {
        QTcpSocket *t = m_tcp;
        m_tcp = nullptr;
        t->close();
        t->deleteLater();
    }
    if (m_usb) m_usb->close();                 // reused across reconnects (kept)
    if (m_up) { m_up = false; emit closed(); }
}

void KissTnc::reconnect()
{
    const QString d = m_device;
    close();
    if (!d.isEmpty()) open(d);
}

void KissTnc::retryConnect()
{
    if (!m_want || m_device.isEmpty()) return;
    if (!m_retry) {
        m_retry = new QTimer(this);
        m_retry->setSingleShot(true);
        connect(m_retry, &QTimer::timeout, this, [this]() {
            if (m_want && !m_device.isEmpty() && !isConnected())
                open(m_device);
        });
    }
    if (!m_retry->isActive()) m_retry->start(5000);
}

bool KissTnc::isConnected() const
{
    if (m_isUsb) return m_usb && m_usb->isConnected();
    if (m_isTcp) return m_tcp && m_tcp->state() == QAbstractSocket::ConnectedState;
    return m_sock && m_sock->state() == QBluetoothSocket::SocketState::ConnectedState;
}

qint64 KissTnc::pendingBytes() const
{
    if (m_isUsb) return 0;                      // Java write is fire-and-forget
    if (m_isTcp) return m_tcp ? m_tcp->bytesToWrite() : 0;
    return m_sock ? m_sock->bytesToWrite() : 0;
}

void KissTnc::onConnected()
{
    m_up = true;
    setStatus(QStringLiteral("connected to %1").arg(m_device));
    emit kissState(true, m_isUsb ? QStringLiteral("USB serial up")
                   : m_isTcp   ? QStringLiteral("TCP KISS up")
                                : QStringLiteral("Bluetooth SPP up"));
    emit opened();
}

void KissTnc::onDisconnected()
{
    if (m_up) { m_up = false; emit closed(); }
    setStatus(QStringLiteral("disconnected"));
    retryConnect();
}

void KissTnc::onReadyRead()
{
    if (m_tcp)  { handleIncoming(m_tcp->readAll());  return; }
    if (!m_sock) return;
    handleIncoming(m_sock->readAll());
}

void KissTnc::handleIncoming(const QByteArray &chunk)
{
    std::vector<std::vector<uint8_t>> frames;
    m_decoder.feed(reinterpret_cast<const uint8_t *>(chunk.constData()),
                   static_cast<size_t>(chunk.size()), frames);
    for (const auto &ax : frames) {
        mesh25::Ax25Frame f;
        const bool ok = mesh25::ax25DecodeUi(ax, f);
        emit rawFrame(false, QByteArray(reinterpret_cast<const char *>(ax.data()),
                                        int(ax.size())), ok);
        if (!ok) continue;
        emit frameReceived(QString::fromStdString(f.source), QString::fromStdString(f.dest),
                           [&f]{ QStringList p; for (auto &d : f.path) p << QString::fromStdString(d); return p; }(),
                           QByteArray(reinterpret_cast<const char *>(f.info.data()), int(f.info.size())));
    }
}

bool KissTnc::send(const QString &source, const QString &dest, const QByteArray &info,
                   const QStringList &path)
{
    if (!isConnected()) return false;
    std::vector<std::string> digis;
    for (const QString &d : path) digis.push_back(d.toStdString());
    const std::vector<uint8_t> ax = mesh25::ax25EncodeUi(
        source.toStdString(), dest.toStdString(), digis,
        std::vector<uint8_t>(info.begin(), info.end()));
    const std::vector<uint8_t> kiss = mesh25::kissWrap(ax);
    const QByteArray kb(reinterpret_cast<const char *>(kiss.data()), int(kiss.size()));
    const qint64 n = writeRaw(kb);
    emit rawFrame(true, QByteArray(reinterpret_cast<const char *>(ax.data()), int(ax.size())), true);
    return n == qint64(kiss.size());
}

qint64 KissTnc::writeRaw(const QByteArray &kiss)
{
    if (m_isUsb) {
        if (!m_usb) return -1;
        m_usb->write(kiss);
        return kiss.size();                     // Java write is fire-and-forget
    }
    if (m_isTcp) {
        if (!m_tcp) return -1;
        return m_tcp->write(kiss.constData(), kiss.size());
    }
    if (!m_sock) return -1;
    return m_sock->write(kiss.constData(), kiss.size());
}
