//
// Mesh25 Android — thin C++ wrapper over the Java notification/service helpers
// (JNI). No-op when not built for Android. Author: Sylvain Deguire (VA2OPS).
//
#pragma once
#include <QString>

namespace Notify {
    void requestPermission();                     // POST_NOTIFICATIONS (API 33+)
    void requestIgnoreBattery();                  // exempt from battery optimization
    bool isForeground();                          // is the Activity actually visible?
    void dm(const QString &title, const QString &text, int unread);  // pop-up alert (sound)
    void badge(int count);                        // persistent unread-count on the icon
    void clear();                                 // dismiss the pop-up alerts
    void widgetState(const QString &call, bool connected);  // home-screen widget (GUI thread)
    void widgetUnread(int unread);                          // home-screen widget (worker thread)
    void widgetLast(const QString &text);                   // latest message on the widget
    void startService(const QString &info);       // foreground keep-alive
    void stopService();
    void multicastLock(bool acquire);             // allow receiving multicast UDP (ATAK chat)
}
