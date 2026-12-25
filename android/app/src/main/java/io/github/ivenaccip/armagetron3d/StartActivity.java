/*
3D fork, Android: what the icon opens. It goes straight on to the game, unless the game
closed on its own the last time: then it shows a report that can be sent to somebody.
The report is also in the menu of the icon (long press).

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.
*/
package io.github.ivenaccip.armagetron3d;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.os.Build;
import android.os.Bundle;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Date;

public class StartActivity extends Activity {
    static final String REPORT = "io.github.ivenaccip.armagetron3d.REPORT";

    // there while the game is on the screen; still there at the next start if it crashed
    static File runningMark(Context context) { return new File(context.getFilesDir(), "running"); }

    // what the game prints
    static File output(Context context) { return new File(context.getFilesDir(), "output.txt"); }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        boolean crashed = runningMark(this).exists();
        if (!crashed && !REPORT.equals(getIntent().getAction())) {
            play();
            return;
        }
        final String report = report();

        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setFitsSystemWindows(true);
        int gap = (int) (12 * getResources().getDisplayMetrics().density);
        page.setPadding(gap, gap, gap, gap);

        TextView title = new TextView(this);
        title.setText(crashed ? R.string.report_crashed : R.string.report_title);
        title.setTextSize(18);
        page.addView(title);
        button(page, R.string.report_share, new Runnable() { public void run() {
            Intent send = new Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, report);
            startActivity(Intent.createChooser(send, null));
        } });
        button(page, R.string.report_copy, new Runnable() { public void run() {
            ((ClipboardManager) getSystemService(CLIPBOARD_SERVICE)).setPrimaryClip(ClipData.newPlainText("Armagetron 3D", report));
        } });
        button(page, R.string.report_play, new Runnable() { public void run() { play(); } });

        TextView text = new TextView(this);
        text.setText(report);
        text.setTextSize(11);
        text.setTextIsSelectable(true);
        ScrollView scroll = new ScrollView(this);
        scroll.addView(text);
        page.addView(scroll);
        setContentView(page);
    }

    private void button(LinearLayout page, int label, final Runnable action) {
        Button button = new Button(this);
        button.setText(label);
        button.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View view) { action.run(); }
        });
        page.addView(button);
    }

    private void play() {
        runningMark(this).delete();
        startActivity(new Intent(this, GameActivity.class));
        finish();
    }

    private String report() {
        StringBuilder s = new StringBuilder();
        String version = "?";
        try { version = getPackageManager().getPackageInfo(getPackageName(), 0).versionName; } catch (Exception e) { }
        s.append("Armagetron 3D ").append(version).append("\n");
        s.append(Build.MANUFACTURER).append(' ').append(Build.MODEL).append(", ").append(Build.HARDWARE);
        s.append(", Android ").append(Build.VERSION.RELEASE).append(" (").append(Build.VERSION.SDK_INT).append(")\n");

        if (Build.VERSION.SDK_INT >= 30) {
            ActivityManager manager = (ActivityManager) getSystemService(ACTIVITY_SERVICE);
            for (ApplicationExitInfo info : manager.getHistoricalProcessExitReasons(null, 0, 3)) {
                s.append("\n== ").append(new Date(info.getTimestamp())).append(" pid ").append(info.getPid());
                s.append(" reason ").append(info.getReason()).append(" status ").append(info.getStatus());
                s.append(' ').append(info.getDescription()).append('\n');
                try (InputStream trace = info.getTraceInputStream()) {
                    if (trace != null) s.append(head(printable(read(trace)), 6000)).append('\n');
                } catch (IOException e) { s.append(e).append('\n'); }
            }
        }
        s.append("\n== output\n");
        try (InputStream in = new FileInputStream(output(this))) {
            s.append(tail(printable(read(in)), 6000));
        } catch (IOException e) { s.append(e); }
        s.append("\n== log\n");
        try {
            Process logcat = new ProcessBuilder("logcat", "-d", "-v", "time", "-b", "main", "-b", "system", "-b", "crash", "-t", "500")
                .redirectErrorStream(true).start();
            s.append(tail(printable(read(logcat.getInputStream())), 30000));
        } catch (IOException e) { s.append(e); }
        return s.toString();
    }

    private static byte[] read(InputStream in) throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] block = new byte[65536];
        for (int n; (n = in.read(block)) > 0; ) out.write(block, 0, n);
        return out.toByteArray();
    }

    // native crash traces are binary, but their texts say enough; the call stack comes first
    private static String printable(byte[] bytes) {
        StringBuilder all = new StringBuilder(), word = new StringBuilder();
        for (int i = 0; i <= bytes.length; ++i) {
            int c = i < bytes.length ? bytes[i] : 0;
            if (c >= 32 || c == '\t') { word.append((char) c); continue; }
            if (word.length() >= 4) all.append(word).append('\n');
            word.setLength(0);
        }
        return all.toString();
    }

    private static String head(String s, int length) {
        return s.length() <= length ? s : s.substring(0, length);
    }

    private static String tail(String s, int length) {
        return s.length() <= length ? s : s.substring(s.length() - length);
    }
}
