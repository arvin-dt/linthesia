// Linthesia
// See COPYING for license information

package com.github.linthesia;

import android.content.Context;
import android.media.midi.MidiDevice;
import android.media.midi.MidiDeviceInfo;
import android.media.midi.MidiManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.Map;

import org.libsdl.app.SDL;
import org.libsdl.app.SDLActivity;

// SDL's activity, which runs main() of libmain.so: the game. SDL_image and
// SDL_ttf are inside it, only SDL itself is a library of its own.
//
// It also finds MIDI devices, USB and others, for MidiCommAndroid.cpp: Java's
// MidiManager lists and opens them, AMidi in the game reads and writes their
// ports. The static methods are called from the game's thread; what MidiManager
// tells is passed on from Android's main thread.
public class LinthesiaActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "main" };
    }

    // The game runs once per process: its globals (main_loop_running, the
    // renderer, settings, MIDI) aren't made again. Android keeps the process
    // after the activity closes, so opened again main() would return at once.
    // SDL waited for main() to end, which saved everything.
    @Override
    protected void onDestroy() {
        super.onDestroy();
        android.os.Process.killProcess(android.os.Process.myPid());
    }

    // In libmain.so (MidiCommAndroid.cpp)
    private static native void midiChanged();
    private static native void midiOpened(int id, MidiDevice device);
    private static native void midiRemoved(int id);

    private static MidiManager midi;
    private static Handler handler;
    private static final Map<Integer, MidiDevice> opened = new HashMap<>();

    private static final MidiManager.DeviceCallback watcher = new MidiManager.DeviceCallback() {
        @Override
        public void onDeviceAdded(MidiDeviceInfo info) {
            midiChanged();
        }

        @Override
        public void onDeviceRemoved(MidiDeviceInfo info) {
            // The game lets go of it first, then it's closed
            final int id = info.getId();
            midiRemoved(id);
            close(id);
        }
    };

    // Whether there's MIDI at all; devices are then watched
    @SuppressWarnings("deprecation")
    public static boolean midiStart() {
        if (midi != null)
            return true;
        final Context context = SDL.getContext();
        midi = context == null ? null : (MidiManager) context.getSystemService(Context.MIDI_SERVICE);
        if (midi == null)
            return false;
        handler = new Handler(Looper.getMainLooper());
        // MIDI 1.0's bytes, which AMidi reads and writes
        midi.registerDeviceCallback(watcher, handler);
        return true;
    }

    public static void midiStop() {
        if (midi == null)
            return;
        midi.unregisterDeviceCallback(watcher);
        handler.post(() -> {
            for (MidiDevice device : opened.values())
                closeQuietly(device);
            opened.clear();
        });
    }

    private static String name(MidiDeviceInfo info) {
        final Bundle p = info.getProperties();
        String name = p.getString(MidiDeviceInfo.PROPERTY_NAME);
        if (name == null || name.isEmpty())
            name = p.getString(MidiDeviceInfo.PROPERTY_PRODUCT);
        if (name == null || name.isEmpty())
            name = "MIDI device " + info.getId();
        return name.trim();
    }

    // The ports notes come from (inputs, a device's output ports) or are sent
    // to (outputs, its input ports), each as "id<TAB>port<TAB>name"
    @SuppressWarnings("deprecation")
    public static String[] midiPorts(boolean inputs) {
        final ArrayList<String> ports = new ArrayList<>();
        if (midi == null)
            return new String[0];
        final int type = inputs ? MidiDeviceInfo.PortInfo.TYPE_OUTPUT : MidiDeviceInfo.PortInfo.TYPE_INPUT;
        for (MidiDeviceInfo info : midi.getDevices()) {
            final String device = name(info);
            final int count = inputs ? info.getOutputPortCount() : info.getInputPortCount();
            for (MidiDeviceInfo.PortInfo port : info.getPorts()) {
                if (port.getType() != type)
                    continue;
                String name = device;
                if (count > 1) {
                    final String own = port.getName();
                    name += " " + (own == null || own.trim().isEmpty() ? String.valueOf(port.getPortNumber() + 1) : own.trim());
                }
                ports.add(info.getId() + "\t" + port.getPortNumber() + "\t" + name.replace('\t', ' '));
            }
        }
        return ports.toArray(new String[0]);
    }

    // Opened in the background; the game is told with midiOpened
    @SuppressWarnings("deprecation")
    public static void midiOpen(final int id) {
        if (midi == null)
            return;
        handler.post(() -> {
            if (opened.containsKey(id))
                return;
            for (MidiDeviceInfo info : midi.getDevices()) {
                if (info.getId() != id)
                    continue;
                midi.openDevice(info, device -> {
                    if (device == null)
                        return;
                    opened.put(id, device);
                    midiOpened(id, device);
                }, handler);
                return;
            }
        });
    }

    // After the game let go of it
    public static void midiClose(final int id) {
        if (handler != null)
            handler.post(() -> close(id));
    }

    private static void close(int id) {
        final MidiDevice device = opened.remove(id);
        if (device != null)
            closeQuietly(device);
    }

    private static void closeQuietly(MidiDevice device) {
        try {
            device.close();
        } catch (java.io.IOException e) {
        }
    }
}
