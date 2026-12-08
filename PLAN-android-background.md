# Mesh25 Android — background mode + notifications

Goal: keep receiving while the app is backgrounded/screen-off, make a sound on a
new DM, and show an unread badge on the launcher icon — like a normal messenger.

## Android reality (honest)
- A normal app process is paused/killed when backgrounded. To keep the Bluetooth
  KISS link + engine alive we run a **foreground service** (an ongoing, non-
  dismissable notification). Android does not kill a process that hosts a
  foreground service. We do NOT move the engine into the service — the service
  is a keep-alive; the engine keeps running in the same process.
- Android 14+ requires a foreground-service **type**; a BT TNC is
  `connectedDevice` (perm FOREGROUND_SERVICE_CONNECTED_DEVICE).
- Android 13+ requires the **POST_NOTIFICATIONS** runtime permission.
- **Battery optimization / Doze** can still suspend the app. For truly reliable
  long background, the operator must exempt Mesh25 from battery optimization
  (Settings ▸ Apps ▸ Mesh25 ▸ Battery ▸ Unrestricted). We note this; we can add
  a prompt later.
- Launcher **badges**: Android has no universal numeric badge API. We set
  `Notification.setNumber(unread)`; launchers that support numbers show it,
  others show a dot. That is the platform ceiling.

## Pieces
- `android/src/.../Mesh25Service.java` — foreground service (ongoing "monitoring"
  notification); `start(ctx, info)` / `stop(ctx)`.
- `android/src/.../Mesh25Notify.java` — notification channels (DM = high + sound,
  Monitoring = low/silent), `notifyDm(ctx,title,text,number)`, `clear(ctx)`,
  `requestPermission(activity)`.
- `src/Notify.{h,cpp}` — C++/JNI wrapper (QJniObject): requestPermission, dm,
  clear, startService, stopService. No-op off-Android.
- `Station`: track foreground/background (QGuiApplication::applicationState);
  start the service on TNC connect, stop on disconnect; on a **DM** received
  while backgrounded → `Notify::dm(from, text, totalUnread)` (sound + badge);
  on return to foreground → `Notify::clear()`.
- `main.cpp`: request POST_NOTIFICATIONS at startup.
- Manifest: + POST_NOTIFICATIONS, FOREGROUND_SERVICE,
  FOREGROUND_SERVICE_CONNECTED_DEVICE; declare the service.

## v1 scope / limits
- Sound alert is for **DMs**. The badge number is **total unread** (DMs + rooms)
  carried on the DM notification. A background room message with no DM does not
  itself raise a notification/badge in v1 (refinement later).
- No re-key etc. — unrelated.

## Later
- Battery-optimization prompt; per-room notification toggle; room-message badge
  without a DM; tap-notification deep-link to the DM.
