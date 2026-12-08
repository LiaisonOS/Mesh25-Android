//
// Mesh25 — UsbSerial.cpp
// Author : Sylvain Deguire (VA2OPS)
//
#include "UsbSerial.h"

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniObject>
#include <QJniEnvironment>
#include <QMetaObject>
#include <jni.h>

static const char *kClass = "com/liaisonos/mesh25/Mesh25Usb";
static UsbSerial *s_active = nullptr;     // one TNC at a time

// Android app context (QJniObject in Qt 6.7+).
static QJniObject androidContext()
{
    return QNativeInterface::QAndroidApplication::context();
}

UsbSerial::UsbSerial(QObject *parent) : QObject(parent)
{
    registerNatives();
    s_active = this;
}

UsbSerial::~UsbSerial()
{
    close();
    if (s_active == this) s_active = nullptr;
}

void UsbSerial::registerNatives()
{
    static bool done = false;
    if (done) return;
    JNINativeMethod methods[] = {
        { const_cast<char *>("nativeData"),   const_cast<char *>("([B)V"),
          reinterpret_cast<void *>(&UsbSerial::jniData) },
        { const_cast<char *>("nativeOpened"), const_cast<char *>("(ZLjava/lang/String;)V"),
          reinterpret_cast<void *>(&UsbSerial::jniOpened) },
        { const_cast<char *>("nativeClosed"), const_cast<char *>("(Ljava/lang/String;)V"),
          reinterpret_cast<void *>(&UsbSerial::jniClosed) },
    };
    QJniEnvironment env;
    env.registerNativeMethods(kClass, methods, 3);
    done = true;
}

QStringList UsbSerial::listDevices()
{
    QStringList out;
    QJniObject ctx = androidContext();
    if (!ctx.isValid()) return out;
    QJniObject arr = QJniObject::callStaticObjectMethod(
        kClass, "listDevices",
        "(Landroid/content/Context;)[Ljava/lang/String;", ctx.object());
    if (!arr.isValid()) return out;
    QJniEnvironment env;
    auto jarr = static_cast<jobjectArray>(arr.object());
    const jsize n = env->GetArrayLength(jarr);
    for (jsize i = 0; i < n; ++i) {
        QJniObject s = QJniObject::fromLocalRef(env->GetObjectArrayElement(jarr, i));
        if (s.isValid()) out << s.toString();
    }
    return out;
}

void UsbSerial::open(int deviceId, int baud)
{
    s_active = this;
    QJniObject ctx = androidContext();
    if (!ctx.isValid()) { emit statusChanged(QStringLiteral("no Android context")); return; }
    emit statusChanged(QStringLiteral("opening USB TNC…"));
    QJniObject::callStaticMethod<jboolean>(
        kClass, "requestOpen", "(Landroid/content/Context;II)Z",
        ctx.object(), jint(deviceId), jint(baud));
    // Result arrives via jniOpened(...).
}

void UsbSerial::close()
{
    m_open = false;
    QJniObject::callStaticMethod<void>(kClass, "closePort", "()V");
}

void UsbSerial::write(const QByteArray &data)
{
    if (data.isEmpty()) return;
    QJniEnvironment env;
    jbyteArray arr = env->NewByteArray(data.size());
    env->SetByteArrayRegion(arr, 0, data.size(),
                            reinterpret_cast<const jbyte *>(data.constData()));
    QJniObject::callStaticMethod<void>(kClass, "writeBytes", "([B)V", arr);
    env->DeleteLocalRef(arr);
}

// ---- JNI callbacks (run on the Java IO/broadcast thread) -------------------
// Marshal onto the active instance's own thread before touching Qt state.

void UsbSerial::jniData(void *vEnv, void * /*clazz*/, void *vData)
{
    if (!s_active) return;
    auto *env = static_cast<JNIEnv *>(vEnv);
    auto data = static_cast<jbyteArray>(vData);
    const jsize n = env->GetArrayLength(data);
    QByteArray b;
    b.resize(int(n));
    env->GetByteArrayRegion(data, 0, n, reinterpret_cast<jbyte *>(b.data()));
    UsbSerial *self = s_active;
    QMetaObject::invokeMethod(self, [self, b]() { emit self->bytesReceived(b); },
                              Qt::QueuedConnection);
}

void UsbSerial::jniOpened(void *vEnv, void * /*clazz*/, bool ok, void *vMsg)
{
    if (!s_active) return;
    auto *env = static_cast<JNIEnv *>(vEnv);
    QString msg = QJniObject(static_cast<jstring>(vMsg)).toString();
    UsbSerial *self = s_active;
    QMetaObject::invokeMethod(self, [self, ok, msg]() {
        self->m_open = ok;
        self->statusChanged(msg);
        if (ok) emit self->opened();
        else    emit self->closed();
    }, Qt::QueuedConnection);
    Q_UNUSED(env);
}

void UsbSerial::jniClosed(void * /*vEnv*/, void * /*clazz*/, void *vMsg)
{
    if (!s_active) return;
    QString msg = QJniObject(static_cast<jstring>(vMsg)).toString();
    UsbSerial *self = s_active;
    QMetaObject::invokeMethod(self, [self, msg]() {
        self->m_open = false;
        self->statusChanged(msg);
        emit self->closed();
    }, Qt::QueuedConnection);
}

#else  // not Android — harmless stubs

UsbSerial::UsbSerial(QObject *parent) : QObject(parent) {}
UsbSerial::~UsbSerial() {}
QStringList UsbSerial::listDevices() { return {}; }
void UsbSerial::open(int, int) { emit statusChanged(QStringLiteral("USB serial: Android only")); }
void UsbSerial::close() { m_open = false; }
void UsbSerial::write(const QByteArray &) {}
void UsbSerial::registerNatives() {}
void UsbSerial::jniData(void *, void *, void *) {}
void UsbSerial::jniOpened(void *, void *, bool, void *) {}
void UsbSerial::jniClosed(void *, void *, void *) {}

#endif
