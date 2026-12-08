//
// Author : Sylvain Deguire (VA2OPS)
//
package com.liaisonos.mesh25;

import android.content.ContentResolver;
import android.content.ContentUris;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.provider.MediaStore;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;

// Puts app files where the user (and ATAK's import browser) can reach them.
public class Mesh25Files {

    // Copies srcPath into the public Downloads folder as displayName.
    // Returns the user-visible location ("Download/<name>" or a full path),
    // or "" on failure. Overwrites a previous copy made by this app.
    public static String saveToDownloads(Context ctx, String srcPath,
                                         String displayName, String mime) {
        try {
            if (Build.VERSION.SDK_INT >= 29) {
                ContentResolver cr = ctx.getContentResolver();
                Uri coll = MediaStore.Downloads.EXTERNAL_CONTENT_URI;

                // Reuse the row from a previous export (query only sees rows
                // this app owns), so Downloads never fills with "(1)" copies.
                Uri item = null;
                Cursor c = cr.query(coll,
                        new String[]{ MediaStore.MediaColumns._ID },
                        MediaStore.MediaColumns.DISPLAY_NAME + "=?",
                        new String[]{ displayName }, null);
                if (c != null) {
                    if (c.moveToFirst())
                        item = ContentUris.withAppendedId(coll, c.getLong(0));
                    c.close();
                }
                if (item == null) {
                    ContentValues v = new ContentValues();
                    v.put(MediaStore.MediaColumns.DISPLAY_NAME, displayName);
                    v.put(MediaStore.MediaColumns.MIME_TYPE, mime);
                    item = cr.insert(coll, v);
                }
                if (item == null) return "";

                OutputStream os = cr.openOutputStream(item, "wt");
                if (os == null) return "";
                copy(new FileInputStream(srcPath), os);
                return "Download/" + displayName;
            } else {
                File dir = Environment.getExternalStoragePublicDirectory(
                        Environment.DIRECTORY_DOWNLOADS);
                dir.mkdirs();
                File f = new File(dir, displayName);
                copy(new FileInputStream(srcPath), new FileOutputStream(f));
                return f.getAbsolutePath();
            }
        } catch (Exception e) {
            return "";
        }
    }

    private static void copy(InputStream in, OutputStream out) throws Exception {
        try {
            byte[] buf = new byte[8192];
            int n;
            while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
        } finally {
            try { in.close(); } catch (Exception ignored) {}
            try { out.close(); } catch (Exception ignored) {}
        }
    }
}
