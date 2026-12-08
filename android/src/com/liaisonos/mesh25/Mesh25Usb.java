//
// Mesh25 — Mesh25Usb.java
// Author : Sylvain Deguire (VA2OPS)
// Purpose: USB-serial KISS bridge for the Android station. Qt has no USB-serial
//          on Android, so the raw byte transport lives here (usb-serial-for-
//          android) and is driven from the native KissTnc over JNI. Covers the
//          Kenwood TH-D72 (CP210x bridge), TH-D74/D75 (CDC-ACM), and any other
//          usb-serial-for-android device (FTDI / CH34x / PL2303).
//
package com.liaisonos.mesh25;

import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbDeviceConnection;
import android.hardware.usb.UsbManager;
import android.os.Build;

import com.hoho.android.usbserial.driver.UsbSerialDriver;
import com.hoho.android.usbserial.driver.UsbSerialPort;
import com.hoho.android.usbserial.driver.UsbSerialProber;
import com.hoho.android.usbserial.util.SerialInputOutputManager;

import java.util.ArrayList;
import java.util.List;

public final class Mesh25Usb {
    private static final String ACTION_PERM = "com.liaisonos.mesh25.USB_PERM";

    private static UsbSerialPort sPort;
    private static SerialInputOutputManager sIo;
    private static BroadcastReceiver sReceiver;

    private Mesh25Usb() {}

    // One entry "deviceId\u0001displayName" per attached USB serial device.
    // Called on the GUI thread (quick); never throws out.
    public static String[] listDevices(Context ctx) {
        ArrayList<String> out = new ArrayList<>();
        try {
            UsbManager um = (UsbManager) ctx.getSystemService(Context.USB_SERVICE);
            List<UsbSerialDriver> drivers =
                UsbSerialProber.getDefaultProber().findAllDrivers(um);
            for (UsbSerialDriver d : drivers) {
                UsbDevice dev = d.getDevice();
                String name = null;
                try { name = dev.getProductName(); } catch (Throwable ignore) {}
                if (name == null || name.isEmpty())
                    name = String.format("USB %04x:%04x", dev.getVendorId(), dev.getProductId());
                out.add(dev.getDeviceId() + "\u0001" + name);
            }
        } catch (Throwable t) { /* no devices / no host support */ }
        return out.toArray(new String[0]);
    }

    // Begin opening deviceId at baud. Permission + open are asynchronous; the
    // outcome is reported through nativeOpened(ok,msg). Returns false only if the
    // device is already gone.
    public static synchronized boolean requestOpen(Context ctx, int deviceId, int baud) {
        try {
            closePort();
            final UsbManager um = (UsbManager) ctx.getSystemService(Context.USB_SERVICE);
            UsbSerialDriver target = null;
            for (UsbSerialDriver d : UsbSerialProber.getDefaultProber().findAllDrivers(um))
                if (d.getDevice().getDeviceId() == deviceId) { target = d; break; }
            if (target == null) { nativeOpened(false, "device not found"); return false; }

            final UsbSerialDriver driver = target;
            if (um.hasPermission(driver.getDevice())) {
                doOpen(um, driver, baud);
            } else {
                int flags = (Build.VERSION.SDK_INT >= 31) ? PendingIntent.FLAG_MUTABLE : 0;
                PendingIntent pi = PendingIntent.getBroadcast(
                    ctx, 0, new Intent(ACTION_PERM).setPackage(ctx.getPackageName()), flags);
                sReceiver = new BroadcastReceiver() {
                    @Override public void onReceive(Context c, Intent i) {
                        try { c.unregisterReceiver(this); } catch (Throwable ignore) {}
                        sReceiver = null;
                        boolean granted =
                            i.getBooleanExtra(UsbManager.EXTRA_PERMISSION_GRANTED, false);
                        if (granted) doOpen(um, driver, baud);
                        else nativeOpened(false, "USB permission denied");
                    }
                };
                IntentFilter f = new IntentFilter(ACTION_PERM);
                if (Build.VERSION.SDK_INT >= 33)
                    ctx.registerReceiver(sReceiver, f, Context.RECEIVER_NOT_EXPORTED);
                else
                    ctx.registerReceiver(sReceiver, f);
                um.requestPermission(driver.getDevice(), pi);
            }
            return true;
        } catch (Throwable t) {
            nativeOpened(false, "open error: " + t.getMessage());
            return false;
        }
    }

    private static synchronized void doOpen(UsbManager um, UsbSerialDriver driver, int baud) {
        try {
            UsbDeviceConnection conn = um.openDevice(driver.getDevice());
            if (conn == null) { nativeOpened(false, "cannot open USB device"); return; }
            UsbSerialPort port = driver.getPorts().get(0);
            port.open(conn);
            port.setParameters(baud, 8, UsbSerialPort.STOPBITS_1, UsbSerialPort.PARITY_NONE);
            // Hold DTR/RTS asserted: dropping DTR kicks a Kenwood TNC back to the
            // cmd: prompt (looks connected, actually dead). Only a deliberate
            // close() releases them.
            try { port.setDTR(true); } catch (Throwable ignore) {}
            try { port.setRTS(true); } catch (Throwable ignore) {}
            sPort = port;
            sIo = new SerialInputOutputManager(port, new SerialInputOutputManager.Listener() {
                @Override public void onNewData(byte[] data) { nativeData(data); }
                @Override public void onRunError(Exception e) {
                    closePort(); nativeClosed("USB read error");
                }
            });
            sIo.start();
            nativeOpened(true, "USB serial up");
        } catch (Throwable t) {
            closePort();
            nativeOpened(false, "open failed: " + t.getMessage());
        }
    }

    public static synchronized void writeBytes(byte[] data) {
        try { if (sPort != null) sPort.write(data, 2000); } catch (Throwable ignore) {}
    }

    public static synchronized boolean isOpen() { return sPort != null; }

    public static synchronized void closePort() {
        if (sIo != null)   { try { sIo.stop();    } catch (Throwable ignore) {} sIo = null; }
        if (sPort != null) { try { sPort.close(); } catch (Throwable ignore) {} sPort = null; }
    }

    // Implemented in C++ (UsbSerial.cpp), registered via QJniEnvironment.
    private static native void nativeData(byte[] data);
    private static native void nativeOpened(boolean ok, String msg);
    private static native void nativeClosed(String msg);
}
