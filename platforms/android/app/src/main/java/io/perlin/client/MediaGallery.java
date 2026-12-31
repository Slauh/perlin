package io.perlin.client;

import android.Manifest;
import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.media.MediaScannerConnection;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.provider.MediaStore;
import android.util.Log;
import android.widget.Toast;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;

// Copies finished videos and pictures to where the gallery finds them. The files of Perlin are private.
final class MediaGallery {
    private static final String FOLDER = "Perlin";
    private static final int PERMISSION_REQUEST = 7001;

    private final Activity activity;
    private final Map<String, Uri> published = new ConcurrentHashMap<>();

    MediaGallery(Activity activity) {
        this.activity = activity;
    }

    static String typeOf(String path) {
        String name = path.toLowerCase(java.util.Locale.ROOT);
        if (name.endsWith(".mp4")) return "video/mp4";
        if (name.endsWith(".mov")) return "video/quicktime";
        if (name.endsWith(".mkv")) return "video/x-matroska";
        if (name.endsWith(".webm")) return "video/webm";
        if (name.endsWith(".gif")) return "image/gif";
        if (name.endsWith(".png")) return "image/png";
        return null;
    }

    boolean publish(final String path) {
        final String type = typeOf(path);
        if (type == null || !new File(path).isFile()) return false;
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q
                && activity.checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE)
                != PackageManager.PERMISSION_GRANTED) {
            activity.runOnUiThread(() -> activity.requestPermissions(
                    new String[] {Manifest.permission.WRITE_EXTERNAL_STORAGE}, PERMISSION_REQUEST));
            return false;
        }
        new Thread(() -> {
            try {
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) insert(path, type);
                else copy(path, type);
            } catch (IOException | RuntimeException e) {
                Log.w("Perlin", "could not add " + path + " to the gallery", e);
                say("Perlin could not add the file to your gallery");
            }
        }, "Perlin gallery").start();
        return true;
    }

    private void insert(String path, String type) throws IOException {
        boolean video = type.startsWith("video/");
        ContentValues values = new ContentValues();
        values.put(MediaStore.MediaColumns.DISPLAY_NAME, new File(path).getName());
        values.put(MediaStore.MediaColumns.MIME_TYPE, type);
        values.put(MediaStore.MediaColumns.RELATIVE_PATH,
                (video ? Environment.DIRECTORY_MOVIES : Environment.DIRECTORY_PICTURES) + "/" + FOLDER);
        values.put(MediaStore.MediaColumns.IS_PENDING, 1);
        ContentResolver resolver = activity.getContentResolver();
        Uri uri = resolver.insert(video
                ? MediaStore.Video.Media.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY)
                : MediaStore.Images.Media.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY), values);
        if (uri == null) throw new IOException("the gallery refused the file");
        try (InputStream in = new FileInputStream(path); OutputStream out = resolver.openOutputStream(uri)) {
            if (out == null) throw new IOException("the gallery gave no place for the file");
            transfer(in, out);
        } catch (IOException | RuntimeException e) {
            resolver.delete(uri, null, null);
            throw e;
        }
        values.clear();
        values.put(MediaStore.MediaColumns.IS_PENDING, 0);
        resolver.update(uri, values, null, null);
        published.put(path, uri);
    }

    @SuppressWarnings("deprecation")
    private void copy(final String path, String type) throws IOException {
        File dir = new File(Environment.getExternalStoragePublicDirectory(type.startsWith("video/")
                ? Environment.DIRECTORY_MOVIES : Environment.DIRECTORY_PICTURES), FOLDER);
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("could not create " + dir);
        File target = new File(dir, new File(path).getName());
        try (InputStream in = new FileInputStream(path); OutputStream out = new FileOutputStream(target)) {
            transfer(in, out);
        }
        MediaScannerConnection.scanFile(activity, new String[] {target.getAbsolutePath()},
                new String[] {type}, (file, uri) -> {
                    if (uri != null) published.put(path, uri);
                });
    }

    private static void transfer(InputStream in, OutputStream out) throws IOException {
        byte[] buffer = new byte[1 << 18];
        for (int n; (n = in.read(buffer)) > 0;) out.write(buffer, 0, n);
    }

    void show(final String path) {
        final Uri uri = published.get(path);
        if (uri == null) {
            say("The file is still being added to your gallery");
            return;
        }
        activity.runOnUiThread(() -> {
            Intent view = new Intent(Intent.ACTION_VIEW);
            view.setDataAndType(uri, typeOf(path));
            view.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            try {
                activity.startActivity(view);
            } catch (ActivityNotFoundException e) {
                Toast.makeText(activity, "You find it in your gallery", Toast.LENGTH_LONG).show();
            }
        });
    }

    private void say(final String text) {
        activity.runOnUiThread(() -> Toast.makeText(activity, text, Toast.LENGTH_LONG).show());
    }
}
