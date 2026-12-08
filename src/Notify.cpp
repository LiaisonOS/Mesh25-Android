//
// Author : Sylvain Deguire (VA2OPS)
//
#include "Notify.h"

#ifdef Q_OS_ANDROID
#include <QJniObject>
#include <QCoreApplication>

static const char *kNotify  = "com/liaisonos/mesh25/Mesh25Notify";
static const char *kService = "com/liaisonos/mesh25/Mesh25Service";
static const char *kWidget  = "com/liaisonos/mesh25/Mesh25Widget";

// The Android context (the QtActivity) for the current app.
static QJniObject ctx() { return QNativeInterface::QAndroidApplication::context(); }

void Notify::requestPermission()
{
    // requestPermissions() MUST run on the Android UI thread (not Qt's thread),
    // or it throws and no prompt ever appears.
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([]() -> QVariant {
        QJniObject c = ctx();
        if (c.isValid())
            QJniObject::callStaticMethod<void>(
                kNotify, "requestPermission", "(Landroid/app/Activity;)V", c.object());
        return QVariant();
    });
}

void Notify::requestIgnoreBattery()
{
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([]() -> QVariant {
        QJniObject c = ctx();
        if (c.isValid())
            QJniObject::callStaticMethod<void>(
                kNotify, "requestIgnoreBattery", "(Landroid/app/Activity;)V", c.object());
        return QVariant();
    });
}

void Notify::dm(const QString &title, const QString &text, int unread)
{
    QJniObject c = ctx();
    if (!c.isValid()) return;
    QJniObject jTitle = QJniObject::fromString(title);
    QJniObject jText  = QJniObject::fromString(text);
    QJniObject::callStaticMethod<void>(
        kNotify, "notifyDm",
        "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;I)V",
        c.object(), jTitle.object<jstring>(), jText.object<jstring>(), (jint)unread);
}

bool Notify::isForeground()
{
    QJniObject c = ctx();
    if (!c.isValid()) return true;    // assume visible if unknown (don't double-notify)
    return QJniObject::callStaticMethod<jboolean>(
        kNotify, "isForeground", "(Landroid/content/Context;)Z", c.object());
}

void Notify::badge(int count)
{
    QJniObject c = ctx();
    if (!c.isValid()) return;
    QJniObject::callStaticMethod<void>(
        kNotify, "setBadge", "(Landroid/content/Context;I)V", c.object(), (jint)count);
}

void Notify::clear()
{
    QJniObject c = ctx();
    if (!c.isValid()) return;
    QJniObject::callStaticMethod<void>(
        kNotify, "clear", "(Landroid/content/Context;)V", c.object());
}

void Notify::widgetState(const QString &call, bool connected)
{
    QJniObject c = ctx();
    if (!c.isValid()) return;
    QJniObject jCall = QJniObject::fromString(call);
    QJniObject::callStaticMethod<void>(
        kWidget, "setState", "(Landroid/content/Context;Ljava/lang/String;Z)V",
        c.object(), jCall.object<jstring>(), (jboolean)connected);
}

void Notify::widgetUnread(int unread)
{
    QJniObject c = ctx();
    if (!c.isValid()) return;
    QJniObject::callStaticMethod<void>(
        kWidget, "setUnread", "(Landroid/content/Context;I)V", c.object(), (jint)unread);
}

void Notify::widgetLast(const QString &text)
{
    QJniObject c = ctx();
    if (!c.isValid()) return;
    QJniObject jt = QJniObject::fromString(text);
    QJniObject::callStaticMethod<void>(
        kWidget, "setLast", "(Landroid/content/Context;Ljava/lang/String;)V",
        c.object(), jt.object<jstring>());
}

void Notify::startService(const QString &info)
{
    QJniObject c = ctx();
    if (!c.isValid()) return;
    QJniObject jInfo = QJniObject::fromString(info);
    QJniObject::callStaticMethod<void>(
        kService, "start", "(Landroid/content/Context;Ljava/lang/String;)V",
        c.object(), jInfo.object<jstring>());
}

void Notify::stopService()
{
    QJniObject c = ctx();
    if (!c.isValid()) return;
    QJniObject::callStaticMethod<void>(
        kService, "stop", "(Landroid/content/Context;)V", c.object());
}

void Notify::multicastLock(bool acquire)
{
    QJniObject c = ctx();
    if (!c.isValid()) return;
    QJniObject::callStaticMethod<void>(
        kNotify, "multicastLock", "(Landroid/content/Context;Z)V",
        c.object(), (jboolean)acquire);
}

#else   // ---- non-Android: no-ops ----
void Notify::requestPermission() {}
void Notify::requestIgnoreBattery() {}
bool Notify::isForeground() { return true; }
void Notify::badge(int) {}
void Notify::widgetState(const QString &, bool) {}
void Notify::widgetUnread(int) {}
void Notify::widgetLast(const QString &) {}
void Notify::dm(const QString &, const QString &, int) {}
void Notify::clear() {}
void Notify::startService(const QString &) {}
void Notify::stopService() {}
void Notify::multicastLock(bool) {}
#endif
