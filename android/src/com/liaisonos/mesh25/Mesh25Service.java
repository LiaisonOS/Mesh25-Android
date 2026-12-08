//
// Mesh25 Android — foreground keep-alive service. It does NOT run the engine;
// it exists so Android keeps the app PROCESS alive while backgrounded, so the
// Bluetooth KISS link + engine (living in the activity process) keep receiving.
// Author: Sylvain Deguire (VA2OPS).
//
package com.liaisonos.mesh25;

import android.app.Notification;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.IBinder;
import android.os.PowerManager;

public class Mesh25Service extends Service
{
    public static final int ID = 2500;
    private PowerManager.WakeLock wake;

    public static void start(Context ctx, String info)
    {
        Intent i = new Intent(ctx, Mesh25Service.class);
        i.putExtra("info", info);
        if (Build.VERSION.SDK_INT >= 26) ctx.startForegroundService(i);
        else                             ctx.startService(i);
    }

    public static void stop(Context ctx)
    {
        ctx.stopService(new Intent(ctx, Mesh25Service.class));
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId)
    {
        Mesh25Notify.ensureChannels(this);
        String info = (intent != null) ? intent.getStringExtra("info") : "";
        if (info == null) info = "";

        Intent open = getPackageManager().getLaunchIntentForPackage(getPackageName());
        int pf = PendingIntent.FLAG_UPDATE_CURRENT
                 | (Build.VERSION.SDK_INT >= 23 ? PendingIntent.FLAG_IMMUTABLE : 0);
        PendingIntent pi = PendingIntent.getActivity(this, 0, open, pf);

        Notification.Builder b = (Build.VERSION.SDK_INT >= 26)
            ? new Notification.Builder(this, Mesh25Notify.CH_SVC)
            : new Notification.Builder(this);
        b.setSmallIcon(Mesh25Notify.smallIcon(this))
         .setContentTitle("Mesh25 monitoring")
         .setContentText(info)
         .setOngoing(true)
         .setColor(0xFFEF4444)          // red accent → red active dot on launchers that tint it
         .setContentIntent(pi);
        if (Build.VERSION.SDK_INT >= 26) b.setColorized(false);
        Notification n = b.build();

        if (Build.VERSION.SDK_INT >= 34)
            startForeground(ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE);
        else
            startForeground(ID, n);

        // Keep the CPU running so Bluetooth RX + the engine keep working while
        // the screen is off / the app is backgrounded (Doze still applies; the
        // operator should also exempt Mesh25 from battery optimization).
        if (wake == null) {
            PowerManager pm = (PowerManager) getSystemService(Context.POWER_SERVICE);
            if (pm != null) {
                wake = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "mesh25:rx");
                wake.setReferenceCounted(false);
            }
        }
        if (wake != null && !wake.isHeld()) wake.acquire();
        return START_STICKY;
    }

    @Override public IBinder onBind(Intent i) { return null; }

    @Override
    public void onDestroy()
    {
        if (wake != null && wake.isHeld()) wake.release();
        if (Build.VERSION.SDK_INT >= 24) stopForeground(Service.STOP_FOREGROUND_REMOVE);
        else                             stopForeground(true);
        super.onDestroy();
    }
}
