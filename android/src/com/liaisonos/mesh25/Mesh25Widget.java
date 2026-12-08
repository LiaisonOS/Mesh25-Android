//
// Mesh25 Android — home-screen widget: callsign · connection · unread. Updated
// from the app (GUI pushes call/connection, the worker thread pushes unread) via
// SharedPreferences so either side can refresh it without racing the other.
// Author: Sylvain Deguire (VA2OPS).
//
package com.liaisonos.mesh25;

import android.app.PendingIntent;
import android.appwidget.AppWidgetManager;
import android.appwidget.AppWidgetProvider;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.os.Build;
import android.widget.RemoteViews;

public class Mesh25Widget extends AppWidgetProvider
{
    private static final String PREFS = "mesh25_widget";

    // Called from the GUI thread when callsign / connection changes.
    public static void setState(Context ctx, String call, boolean connected)
    {
        SharedPreferences p = ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        p.edit().putString("call", call).putBoolean("conn", connected).apply();
        renderAll(ctx);
    }

    // Called from the worker thread when the unread count changes.
    public static void setUnread(Context ctx, int unread)
    {
        SharedPreferences p = ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        p.edit().putInt("unread", unread).apply();
        renderAll(ctx);
    }

    // Called when a text message arrives — shows the latest one on the widget.
    public static void setLast(Context ctx, String last)
    {
        SharedPreferences p = ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        p.edit().putString("last", last).apply();
        renderAll(ctx);
    }

    private static int id(Context ctx, String name)
    {
        return ctx.getResources().getIdentifier(name, "id", ctx.getPackageName());
    }

    private static void renderAll(Context ctx)
    {
        AppWidgetManager mgr = AppWidgetManager.getInstance(ctx);
        int[] ids = mgr.getAppWidgetIds(new ComponentName(ctx, Mesh25Widget.class));
        for (int widgetId : ids) render(ctx, mgr, widgetId);
    }

    private static void render(Context ctx, AppWidgetManager mgr, int widgetId)
    {
        SharedPreferences p = ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        String call     = p.getString("call", "");
        boolean conn    = p.getBoolean("conn", false);
        int unread      = p.getInt("unread", 0);
        String last     = p.getString("last", "");

        String pkg = ctx.getPackageName();
        RemoteViews v = new RemoteViews(pkg,
            ctx.getResources().getIdentifier("widget_mesh25", "layout", pkg));
        v.setTextViewText(id(ctx, "w_call"),
            (call == null || call.isEmpty() || call.equals("N0CALL")) ? "Mesh25" : call);
        v.setTextViewText(id(ctx, "w_status"), conn ? "● on air" : "○ offline");
        v.setTextViewText(id(ctx, "w_unread"),
            unread > 0 ? (unread + (unread == 1 ? " unread" : " unread")) : "no new messages");
        v.setTextViewText(id(ctx, "w_last"), last == null ? "" : last);

        Intent open = ctx.getPackageManager().getLaunchIntentForPackage(pkg);
        int flags = PendingIntent.FLAG_UPDATE_CURRENT
                    | (Build.VERSION.SDK_INT >= 23 ? PendingIntent.FLAG_IMMUTABLE : 0);
        v.setOnClickPendingIntent(id(ctx, "w_root"),
            PendingIntent.getActivity(ctx, 0, open, flags));

        mgr.updateAppWidget(widgetId, v);
    }

    @Override
    public void onUpdate(Context ctx, AppWidgetManager mgr, int[] ids)
    {
        for (int widgetId : ids) render(ctx, mgr, widgetId);   // redraw from stored state
    }
}
