//
// Mesh25 — KissTnc.h  (ANDROID COPY — Bluetooth transport)
// Author : Sylvain Deguire (VA2OPS)
// Purpose: Qt transport to a KISS TNC over Bluetooth RFCOMM (classic SPP).
//          This is the Android fork of the desktop KissTnc (which spoke
//          TCP/serial) — SAME public interface, so MeshEngine is unchanged.
//          `device` is the TNC's Bluetooth address (e.g. "AA:BB:CC:DD:EE:FF").
//          Divergence from ~/LiaisonOS/apps/Mesh25 is intended here (plain copy,
//          never shared) — see feedback_mesh25_android_copy_not_share.
//
#pragma once
#include <QObject>
#include <QByteArray>
#include <QString>
#include <QStringList>
#include "KissFraming.h"
#include "UsbSerial.h"

class QBluetoothSocket;
class QTcpSocket;
class QTimer;

class KissTnc : public QObject {
    Q_OBJECT
public:
    explicit KissTnc(QObject *parent = nullptr);
    ~KissTnc() override;

    // device: a Bluetooth address string. baud is ignored (kept for interface
    // compatibility with the desktop KissTnc).
    void open(const QString &device, int baud = 9600);
    void close();
    void reconnect();
    bool isConnected() const;
    QString device() const { return m_device; }
    qint64 pendingBytes() const;
    QString status() const { return m_status; }

    bool send(const QString &source, const QString &dest, const QByteArray &info,
              const QStringList &path = QStringList());

signals:
    void opened();
    void closed();
    void statusChanged(const QString &msg);
    void kissState(bool ok, const QString &msg);
    void frameReceived(const QString &source, const QString &dest,
                       const QStringList &path, const QByteArray &info);
    void rawFrame(bool tx, const QByteArray &ax25, bool decodedOk);

private slots:
    void onReadyRead();
    void onConnected();
    void onDisconnected();
    void retryConnect();

private:
    void setStatus(const QString &s);
    void openUsb(int baud);                  // "usb:<id>" transport path
    void openTcp();                          // "tcp:host:port" transport path (LiaisonTNC)
    void handleIncoming(const QByteArray &chunk);  // KISS decode (all transports)
    qint64 writeRaw(const QByteArray &kiss);       // to whichever transport is active

    QString           m_device;
    QBluetoothSocket *m_sock  = nullptr;
    QTcpSocket       *m_tcp   = nullptr;      // TCP KISS transport (LiaisonTNC soft modem)
    UsbSerial        *m_usb   = nullptr;      // USB-serial transport (Android JNI bridge)
    bool              m_isUsb = false;        // current transport is USB
    bool              m_isTcp = false;        // current transport is TCP KISS
    QTimer           *m_retry = nullptr;
    QString           m_status;
    bool              m_up = false;          // told the engine "opened" and not "closed" since
    bool              m_want = false;        // operator wants to stay connected (auto-reconnect)
    mesh25::KissDecoder m_decoder;           // stateful RX reassembly (split-frame safe)
};
