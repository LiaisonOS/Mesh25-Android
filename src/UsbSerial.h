//
// Mesh25 — UsbSerial.h
// Author : Sylvain Deguire (VA2OPS)
// Purpose: C++ face of the USB-serial KISS transport. Wraps the Java bridge
//          (Mesh25Usb) over JNI and exposes a byte stream to KissTnc with the
//          same opened/closed/bytesReceived shape as the Bluetooth socket, so
//          KissTnc's KISS framing is transport-agnostic. Android-only; no-op
//          elsewhere. See feedback_mesh25_android_copy_not_share.
//
#pragma once
#include <QObject>
#include <QByteArray>
#include <QString>
#include <QStringList>

class UsbSerial : public QObject {
    Q_OBJECT
public:
    explicit UsbSerial(QObject *parent = nullptr);
    ~UsbSerial() override;

    // Attached USB serial devices: "deviceId\u0001displayName" each. Safe on any
    // thread; returns empty off-Android or with no host support.
    static QStringList listDevices();

    void open(int deviceId, int baud);   // async; emits opened()/statusChanged()
    void close();
    void write(const QByteArray &data);
    bool isConnected() const { return m_open; }

signals:
    void opened();
    void closed();
    void statusChanged(const QString &msg);
    void bytesReceived(const QByteArray &data);

private:
    bool m_open = false;

    // JNI callbacks (Java thread) → routed to the active instance's thread.
    static void jniData(void *env, void *clazz, void *data);
    static void jniOpened(void *env, void *clazz, bool ok, void *msg);
    static void jniClosed(void *env, void *clazz, void *msg);
    static void registerNatives();
};
