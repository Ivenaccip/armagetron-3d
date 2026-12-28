/*
3D fork, Android: starts the game.

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.
*/
package io.github.ivenaccip.armagetron3d;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.res.AssetManager;
import android.media.AudioAttributes;
import android.os.Build;
import android.os.Bundle;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.system.ErrnoException;
import android.system.Os;
import android.util.Log;
import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.LinkedHashMap;
import java.util.Map;
import org.libsdl.app.SDLActivity;

public class GameActivity extends SDLActivity {
    private File data;

    @Override
    protected void onCreate(Bundle state) {
        data = new File(getFilesDir(), "data");
        try {
            unpackData();
        } catch (IOException e) {
            Log.e("Armagetron3D", "Could not unpack the game data", e);
        }
        try {
            turnOn3D();
        } catch (IOException e) {
            Log.e("Armagetron3D", "Could not change the settings", e);
        }
        redirectOutput();
        super.onCreate(state);
    }

    // SDL 2.30.9 registers its USB receiver without saying whether other apps may reach it.
    // Android 14 and newer throw a SecurityException for that; SDL survives it, without USB gamepads.
    @Override
    public Intent registerReceiver(BroadcastReceiver receiver, IntentFilter filter) {
        if (Build.VERSION.SDK_INT >= 33)
            return registerReceiver(receiver, filter, Context.RECEIVER_NOT_EXPORTED);
        return super.registerReceiver(receiver, filter);
    }

    // Vibration, from gFeel3D::Vibrate: strength (1 to 255) << 16 | milliseconds
    @Override
    protected boolean onUnhandledMessage(int command, Object param) {
        if (command != COMMAND_USER + 1 || !(param instanceof Integer)) return super.onUnhandledMessage(command, param);
        int time = (Integer) param & 0xffff, strength = (Integer) param >> 16;
        Vibrator vibrator = (Vibrator) getSystemService(Context.VIBRATOR_SERVICE);
        if (vibrator == null || !vibrator.hasVibrator()) return true;
        if (Build.VERSION.SDK_INT < 26) {
            if (strength >= 60) vibrator.vibrate(time);
            return true;
        }
        // without levels, the faintest ones would be as strong as a crash
        boolean levels = vibrator.hasAmplitudeControl();
        if (!levels && strength < 60) return true;
        vibrator.vibrate(VibrationEffect.createOneShot(time, levels ? strength : VibrationEffect.DEFAULT_AMPLITUDE),
            new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME).build());
        return true;
    }

    // What the game prints ends up in the report of StartActivity.
    private void redirectOutput() {
        try (FileOutputStream out = new FileOutputStream(StartActivity.output(this))) {
            Os.dup2(out.getFD(), 1);
            Os.dup2(out.getFD(), 2);
        } catch (IOException | ErrnoException e) {
            Log.e("Armagetron3D", "Could not redirect the output", e);
        }
    }

    @Override
    protected void onStart() {
        super.onStart();
        try {
            StartActivity.runningMark(this).createNewFile();
        } catch (IOException e) {
            Log.e("Armagetron3D", "Could not mark the start", e);
        }
    }

    // from here on, the system may end the app without that being a crash
    @Override
    protected void onStop() {
        super.onStop();
        StartActivity.runningMark(this).delete();
    }

    // The game keeps state in global variables; the next start needs a new process.
    @Override
    protected void onDestroy() {
        super.onDestroy();
        android.os.Process.killProcess(android.os.Process.myPid());
    }

    // The game opens its data with fopen, which cannot read inside the APK, so
    // the assets are copied out, once per installed version. The player's own
    // settings are in another folder and stay as they are.
    private void unpackData() throws IOException {
        File stamp = new File(data, "installed-" + new File(getPackageCodePath()).lastModified());
        if (stamp.exists()) return;
        delete(data);
        copy(getAssets(), "data", data);
        if (!stamp.createNewFile()) throw new IOException("stamp");
    }

    // The game starts with a flat arena and no drift, and saves that as if the player had
    // chosen it. Change it once; what the player picks in the menu later stays.
    private void turnOn3D() throws IOException {
        File config = new File(getFilesDir(), "user/config");
        File done = new File(config, "3d-on");
        if (done.exists()) return;
        if (!config.isDirectory() && !config.mkdirs()) throw new IOException(config.getPath());

        Map<String, String> values = new LinkedHashMap<>();
        for (String mode : new String[] { "", "SP_" }) {
            values.put(mode + "ARENA_3D", "7"); // a new arena for every match, see gArena.cpp
            values.put(mode + "DRIFT", "1");
        }
        File settings = new File(config, "user_3_1_utf8.cfg");
        StringBuilder text = new StringBuilder();
        if (settings.exists()) {
            try (BufferedReader in = new BufferedReader(new InputStreamReader(new FileInputStream(settings), StandardCharsets.ISO_8859_1))) {
                for (String line; (line = in.readLine()) != null; ) {
                    String[] words = line.trim().split("\\s+");
                    if (words.length > 1 && values.containsKey(words[0])) {
                        if (words[1].equals("0")) continue;
                        values.remove(words[0]);
                    }
                    text.append(line).append('\n');
                }
            }
        }
        for (Map.Entry<String, String> value : values.entrySet())
            text.append(value.getKey()).append(' ').append(value.getValue()).append('\n');

        File changed = new File(config, "user_3_1_utf8.cfg.new");
        try (FileOutputStream out = new FileOutputStream(changed)) {
            out.write(text.toString().getBytes(StandardCharsets.ISO_8859_1));
        }
        if (!changed.renameTo(settings) || !done.createNewFile()) throw new IOException(settings.getPath());
    }

    private static void delete(File file) {
        File[] children = file.listFiles();
        if (children != null) for (File child : children) delete(child);
        file.delete();
    }

    private static void copy(AssetManager assets, String from, File to) throws IOException {
        String[] children = assets.list(from);
        if (children != null && children.length > 0) {
            if (!to.isDirectory() && !to.mkdirs()) throw new IOException(to.getPath());
            for (String child : children) copy(assets, from + "/" + child, new File(to, child));
            return;
        }
        try (InputStream in = assets.open(from); FileOutputStream out = new FileOutputStream(to)) {
            byte[] block = new byte[65536];
            for (int n; (n = in.read(block)) > 0; ) out.write(block, 0, n);
        }
    }

    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "main" };
    }

    @Override
    protected String[] getArguments() {
        // the defaults are in the home folder, which an app does not have
        String user = new File(getFilesDir(), "user").getPath();
        return new String[] {
            "--datadir", data.getPath(),
            "--userdatadir", user,
            "--userconfigdir", user + "/config",
            "--autoresourcedir", user + "/resource"
        };
    }
}
