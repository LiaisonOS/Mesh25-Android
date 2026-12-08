//
// Mesh25 Android — notification helper (channels, DM alert, badge).
// Author: Sylvain Deguire (VA2OPS).
//
package com.liaisonos.mesh25;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.os.Build;
import android.os.PowerManager;
import android.net.Uri;
import android.provider.Settings;

public class Mesh25Notify
{
    // NOTE: channels are immutable once created — bump the id (…_v2) to force a
    // fresh HIGH-importance + badge-enabled channel so heads-up pop AND the icon
    // count work (an older cached channel would ignore these settings).
    public static final String CH_DM    = "mesh25_dm_v3";   // HIGH: heads-up + sound, NO badge
    public static final String CH_SVC   = "mesh25_svc";     // connection notification, NO badge
    public static final String CH_BADGE = "mesh25_badge";   // silent persistent unread count
    public static final int    ID_DM    = 2501;
    public static final int    ID_BADGE = 2502;

    // Each DM gets its OWN notification id so every one alerts and they stack
    // (re-using one id makes later DMs silent "updates" — Samsung won't re-alert).
    private static final java.util.ArrayList<Integer> active = new java.util.ArrayList<>();
    private static int nextId = ID_DM;

    public static void ensureChannels(Context ctx)
    {
        if (Build.VERSION.SDK_INT < 26) return;
        NotificationManager nm =
            (NotificationManager) ctx.getSystemService(Context.NOTIFICATION_SERVICE);
        if (nm == null) return;
        NotificationChannel dm =
            new NotificationChannel(CH_DM, "Messages", NotificationManager.IMPORTANCE_HIGH);
        dm.enableVibration(true);
        dm.setShowBadge(false);          // alerts POP but don't drive the icon count
        nm.createNotificationChannel(dm);
        NotificationChannel svc =
            new NotificationChannel(CH_SVC, "Monitoring", NotificationManager.IMPORTANCE_LOW);
        svc.setShowBadge(false);         // connection notification must NOT count
        nm.createNotificationChannel(svc);
        NotificationChannel badge =
            new NotificationChannel(CH_BADGE, "Unread count", NotificationManager.IMPORTANCE_LOW);
        badge.setShowBadge(true);        // THIS persistent notification carries the icon number
        badge.setSound(null, null);
        nm.createNotificationChannel(badge);
    }

    // Use a guaranteed-valid built-in system icon as the small icon. The adaptive
    // launcher mipmap (and a hand-rolled vector) can fail to inflate on newer
    // Android, which silently drops the whole notification. Branded icon later,
    // once notifications are proven working.
    static int smallIcon(Context ctx)
    {
        return android.R.drawable.stat_notify_chat;
    }

    private static PendingIntent openApp(Context ctx)
    {
        Intent open = ctx.getPackageManager().getLaunchIntentForPackage(ctx.getPackageName());
        int flags = PendingIntent.FLAG_UPDATE_CURRENT
                    | (Build.VERSION.SDK_INT >= 23 ? PendingIntent.FLAG_IMMUTABLE : 0);
        return PendingIntent.getActivity(ctx, 0, open, flags);
    }

    // A new DM arrived while we were in the background: alert (sound/vibrate)
    // and carry the total unread count as the launcher badge number.
    public static void notifyDm(Context ctx, String title, String text, int number)
    {
        ensureChannels(ctx);
        NotificationManager nm =
            (NotificationManager) ctx.getSystemService(Context.NOTIFICATION_SERVICE);
        if (nm == null) return;
        Notification.Builder b = (Build.VERSION.SDK_INT >= 26)
            ? new Notification.Builder(ctx, CH_DM)
            : new Notification.Builder(ctx).setDefaults(Notification.DEFAULT_ALL);
        b.setSmallIcon(smallIcon(ctx))
         .setContentTitle(title)
         .setContentText(text)
         .setStyle(new Notification.BigTextStyle().bigText(text))  // show the full message
         .setTicker(title + ": " + text)
         .setWhen(System.currentTimeMillis())
         .setAutoCancel(true)
         .setContentIntent(openApp(ctx))
         .setPriority(Notification.PRIORITY_HIGH)       // pre-26 heads-up
         .setCategory(Notification.CATEGORY_MESSAGE)
         .setDefaults(Notification.DEFAULT_ALL);        // sound + vibrate
        if (number > 0) b.setNumber(number);
        int id = nextId++;
        active.add(id);
        nm.notify(id, b.build());
    }

    public static void clear(Context ctx)
    {
        NotificationManager nm =
            (NotificationManager) ctx.getSystemService(Context.NOTIFICATION_SERVICE);
        if (nm == null) return;
        for (Integer id : active) nm.cancel(id);
        active.clear();
    }

    // Persistent unread-count badge: one silent notification that stays on the
    // icon (carrying the number) until there is nothing unread. Independent of
    // the pop-up alerts, which get dismissed. count<=0 removes it.
    public static void setBadge(Context ctx, int count)
    {
        ensureChannels(ctx);
        NotificationManager nm =
            (NotificationManager) ctx.getSystemService(Context.NOTIFICATION_SERVICE);
        if (nm == null) return;
        if (count <= 0) { nm.cancel(ID_BADGE); return; }
        Notification.Builder b = (Build.VERSION.SDK_INT >= 26)
            ? new Notification.Builder(ctx, CH_BADGE)
            : new Notification.Builder(ctx).setPriority(Notification.PRIORITY_LOW);
        b.setSmallIcon(smallIcon(ctx))
         .setContentTitle("Mesh25")
         .setContentText(count + (count == 1 ? " unread" : " unread"))
         .setNumber(count)                 // the icon count
         .setOnlyAlertOnce(true)
         .setShowWhen(false)
         .setAutoCancel(false)
         .setContentIntent(openApp(ctx));
        nm.notify(ID_BADGE, b.build());
    }

    public static boolean isIgnoringBattery(Context ctx)
    {
        if (Build.VERSION.SDK_INT < 23) return true;
        PowerManager pm = (PowerManager) ctx.getSystemService(Context.POWER_SERVICE);
        return pm != null && pm.isIgnoringBatteryOptimizations(ctx.getPackageName());
    }

    // Ask Android to exempt Mesh25 from battery optimization so it is not
    // suspended in the background (otherwise Bluetooth DMs arrive late or not at
    // all, especially on Samsung). Shows a one-tap system dialog; no-op if
    // already exempt. Falls back to the battery-optimization settings list.
    public static void requestIgnoreBattery(Activity act)
    {
        if (act == null || Build.VERSION.SDK_INT < 23) return;
        if (isIgnoringBattery(act)) return;
        try {
            Intent i = new Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS);
            i.setData(Uri.parse("package:" + act.getPackageName()));
            act.startActivity(i);
        } catch (Exception e) {
            try {
                act.startActivity(new Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS));
            } catch (Exception e2) { /* give up — operator can set it manually */ }
        }
    }

    // True only while the Activity is actually visible. With the foreground
    // service running, a backgrounded app reports IMPORTANCE_FOREGROUND_SERVICE
    // (125), while a visible one reports IMPORTANCE_FOREGROUND (100) — so this
    // reliably distinguishes "user is looking at the app" from "backgrounded".
    public static boolean isForeground(Context ctx)
    {
        try {
            ActivityManager.RunningAppProcessInfo s = new ActivityManager.RunningAppProcessInfo();
            ActivityManager.getMyMemoryState(s);
            return s.importance <= ActivityManager.RunningAppProcessInfo.IMPORTANCE_FOREGROUND;
        } catch (Exception e) { return false; }
    }

    public static void requestPermission(Activity act)
    {
        if (act != null && Build.VERSION.SDK_INT >= 33) {
            try {
                act.requestPermissions(
                    new String[]{ "android.permission.POST_NOTIFICATIONS" }, 777);
            } catch (Exception e) { /* ignore — notifications just won't show */ }
        }
    }

    // Android drops multicast UDP unless a MulticastLock is held. Needed to
    // receive ATAK's GeoChat on 224.10.10.1:17012.
    private static android.net.wifi.WifiManager.MulticastLock sMcLock = null;
    public static void multicastLock(Context ctx, boolean on)
    {
        try {
            android.net.wifi.WifiManager wifi = (android.net.wifi.WifiManager)
                ctx.getApplicationContext().getSystemService(Context.WIFI_SERVICE);
            if (wifi == null) return;
            if (on) {
                if (sMcLock == null) {
                    sMcLock = wifi.createMulticastLock("mesh25-atak");
                    sMcLock.setReferenceCounted(false);
                }
                if (!sMcLock.isHeld()) sMcLock.acquire();
            } else if (sMcLock != null && sMcLock.isHeld()) {
                sMcLock.release();
            }
        } catch (Exception e) { /* multicast just won't be received */ }
    }
}
