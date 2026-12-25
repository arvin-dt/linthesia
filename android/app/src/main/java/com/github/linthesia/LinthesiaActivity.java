// Linthesia
// See COPYING for license information

package com.github.linthesia;

import android.Manifest;
import android.app.Activity;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothManager;
import android.bluetooth.le.BluetoothLeScanner;
import android.bluetooth.le.ScanCallback;
import android.bluetooth.le.ScanFilter;
import android.bluetooth.le.ScanResult;
import android.bluetooth.le.ScanSettings;
import android.content.Context;
import android.content.Intent;
import android.content.res.Configuration;
import android.net.Uri;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.location.LocationManager;
import android.media.midi.MidiDevice;
import android.media.midi.MidiDeviceInfo;
import android.media.midi.MidiManager;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelUuid;
import android.provider.Settings;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Map;
import java.util.Set;

import org.libsdl.app.SDL;
import org.libsdl.app.SDLActivity;

// SDL's activity, which runs main() of libmain.so: the game. SDL_image and
// SDL_ttf are inside it, only SDL itself is a library of its own.
//
// It also finds MIDI devices, USB and others, for MidiCommAndroid.cpp: Java's
// MidiManager lists and opens them, AMidi in the game reads and writes their
// ports. The static methods are called from the game's thread; what MidiManager
// tells is passed on from Android's main thread.
//
// A Bluetooth piano (BLE MIDI) is listed only once it's opened: midiBluetooth
// looks for one nearby, after asking for the permission, and opens the first
// it finds. Its address is kept: at the start, it's looked for quietly.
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

    // Whether the phone is in its dark theme (SystemTheme.cpp)
    public static boolean darkTheme() {
        int mode = SDL.getContext().getResources().getConfiguration().uiMode;
        return (mode & Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES;
    }

    // Held while the game looks for others on the network (Network.cpp):
    // without it, many devices drop broadcasts from the Wi-Fi
    private static WifiManager.MulticastLock netLock;

    // What its owner named the device, for the others to see (Network.cpp)
    public static String deviceName() {
        String name = Settings.Global.getString(SDL.getContext().getContentResolver(), "device_name");
        // Fire OS has only the model there, whatever it's named
        return name == null || name.equals(Build.MODEL) ? "" : name;
    }

    public static void netLock(boolean on) {
        if (on && netLock == null) {
            WifiManager wifi = (WifiManager) SDL.getContext().getApplicationContext()
                .getSystemService(Context.WIFI_SERVICE);
            if (wifi == null)
                return;
            netLock = wifi.createMulticastLock("linthesia");
            netLock.setReferenceCounted(false);
            netLock.acquire();
        } else if (!on && netLock != null) {
            netLock.release();
            netLock = null;
        }
    }

    // In libmain.so (MidiCommAndroid.cpp)
    private static native void midiChanged();
    private static native void midiOpened(int id, MidiDevice device);
    private static native void midiRemoved(int id);
    private static native void midiBluetoothState(int state, int id);
    private static native void fileChosen(String path);
    private static native void setBottomInset(int px);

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
        handler.post(() -> search(false));
        return true;
    }

    public static void midiStop() {
        if (midi == null)
            return;
        midi.unregisterDeviceCallback(watcher);
        handler.post(() -> {
            stopScan(Bluetooth.IDLE);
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

    // Bluetooth MIDI

    // As MidiCommAndroid.cpp has them
    private static final class Bluetooth {
        static final int IDLE = 0, ASKING = 1, SEARCHING = 2, CONNECTING = 3, NOT_FOUND = 4,
                         DENIED = 5, OFF = 6, NO_LOCATION = 7, UNAVAILABLE = 8;
    }

    // BLE MIDI's service, which pianos advertise
    private static final ParcelUuid MidiService = ParcelUuid.fromString("03B80E5A-EDE8-4B33-A751-6CE34EC4C700");
    private static final long SearchFor = 15000;
    private static final int PermissionRequest = 0x4c42;
    private static final String Known = "bluetooth-midi";

    private static BluetoothLeScanner scanner;
    private static boolean asked, connecting;
    private static final Runnable searchedLongEnough = () -> stopScan(Bluetooth.NOT_FOUND);

    // Android 12 asks for nearby devices; 10 and 11 for the location
    private static String[] permissions() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S)
            return new String[] { Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT };
        return new String[] { Manifest.permission.ACCESS_FINE_LOCATION };
    }

    private static boolean allowed() {
        final Context context = SDL.getContext();
        for (String p : permissions())
            if (context.checkSelfPermission(p) != PackageManager.PERMISSION_GRANTED)
                return false;
        return true;
    }

    private static BluetoothAdapter adapter() {
        final Context context = SDL.getContext();
        if (!context.getPackageManager().hasSystemFeature(PackageManager.FEATURE_BLUETOOTH_LE))
            return null;
        final BluetoothManager manager = (BluetoothManager) context.getSystemService(Context.BLUETOOTH_SERVICE);
        return manager == null ? null : manager.getAdapter();
    }

    private static SharedPreferences preferences() {
        return SDL.getContext().getSharedPreferences("linthesia", Context.MODE_PRIVATE);
    }

    // Looks for a piano, or stops looking; from the game's thread
    public static void midiBluetooth(final boolean search) {
        if (handler == null)
            return;
        handler.post(() -> {
            if (!search)
                stopScan(Bluetooth.IDLE);
            else if (!connecting)
                search(true);
        });
    }

    // Asked for (searched), it says what it does, and asks for what it
    // needs; else it quietly looks for the pianos of before
    private static void search(boolean searched) {
        final BluetoothAdapter adapter = adapter();
        final Set<String> known = preferences().getStringSet(Known, new HashSet<>());
        if (!searched && known.isEmpty())
            return;
        // Already looking: now for any piano
        if (scanner != null) {
            if (searched && !asked) {
                stopScan(Bluetooth.IDLE);
                search(true);
            }
            return;
        }
        if (adapter == null) {
            if (searched)
                midiBluetoothState(Bluetooth.UNAVAILABLE, -1);
            return;
        }
        if (!allowed()) {
            final Context context = SDL.getContext();
            if (!searched)
                return;
            if (!(context instanceof Activity)) {
                midiBluetoothState(Bluetooth.DENIED, -1);
                return;
            }
            midiBluetoothState(Bluetooth.ASKING, -1);
            ((Activity) context).requestPermissions(permissions(), PermissionRequest);
            return;
        }
        if (!adapter.isEnabled()) {
            if (searched)
                midiBluetoothState(Bluetooth.OFF, -1);
            return;
        }
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) {
            final LocationManager location = (LocationManager) SDL.getContext().getSystemService(Context.LOCATION_SERVICE);
            if (location != null && !location.isLocationEnabled()) {
                if (searched)
                    midiBluetoothState(Bluetooth.NO_LOCATION, -1);
                return;
            }
        }

        final BluetoothLeScanner s = adapter.getBluetoothLeScanner();
        if (s == null) {
            if (searched)
                midiBluetoothState(Bluetooth.OFF, -1);
            return;
        }
        final ArrayList<ScanFilter> filters = new ArrayList<>();
        if (searched)
            filters.add(new ScanFilter.Builder().setServiceUuid(MidiService).build());
        else
            for (String address : known)
                if (BluetoothAdapter.checkBluetoothAddress(address))
                    filters.add(new ScanFilter.Builder().setDeviceAddress(address).build());
        final ScanSettings settings = new ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build();
        try {
            s.startScan(filters, settings, found);
        } catch (SecurityException | IllegalArgumentException e) {
            if (searched)
                midiBluetoothState(Bluetooth.DENIED, -1);
            return;
        }
        scanner = s;
        asked = searched;
        if (searched)
            midiBluetoothState(Bluetooth.SEARCHING, -1);
        handler.postDelayed(searchedLongEnough, SearchFor);
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        if (requestCode != PermissionRequest) {
            super.onRequestPermissionsResult(requestCode, permissions, grantResults);
            return;
        }
        if (allowed())
            search(true);
        else
            midiBluetoothState(Bluetooth.DENIED, -1);
    }

    private static void stopScan(int state) {
        handler.removeCallbacks(searchedLongEnough);
        if (scanner == null)
            return;
        try {
            scanner.stopScan(found);
        } catch (SecurityException | IllegalStateException e) {
        }
        scanner = null;
        // Looking quietly, nothing was said
        if (asked)
            midiBluetoothState(state, -1);
    }

    private static final ScanCallback found = new ScanCallback() {
        @Override
        public void onScanResult(int callbackType, ScanResult result) {
            if (scanner == null || connecting)
                return;
            // The first piano that answers
            final boolean searched = asked;
            stopScan(Bluetooth.CONNECTING);
            open(result.getDevice(), searched);
        }

        @Override
        public void onScanFailed(int errorCode) {
            scanner = null;
            handler.removeCallbacks(searchedLongEnough);
            if (asked)
                midiBluetoothState(Bluetooth.NOT_FOUND, -1);
        }
    };

    // Opened, it's in MidiManager's list, which the game is told of; the
    // game is given it at once, as midiOpen would. Searched for, the game
    // is also told its id, to choose it.
    private static void open(final BluetoothDevice device, final boolean searched) {
        connecting = true;
        midi.openBluetoothDevice(device, opened -> {
            connecting = false;
            if (opened == null) {
                if (searched)
                    midiBluetoothState(Bluetooth.NOT_FOUND, -1);
                return;
            }
            final int id = opened.getInfo().getId();
            if (LinthesiaActivity.opened.containsKey(id)) {
                closeQuietly(opened);
            } else {
                LinthesiaActivity.opened.put(id, opened);
                midiOpened(id, opened);
            }
            remember(device.getAddress());
            midiChanged();
            midiBluetoothState(Bluetooth.IDLE, searched ? id : -1);
        }, handler);
    }

    // Report bottom window inset (gesture zone) to the game on start and config changes
    private void reportBottomInset() {
        android.view.View view = getWindow().getDecorView();
        if (android.os.Build.VERSION.SDK_INT >= 29) {
            android.view.WindowInsets insets = view.getRootWindowInsets();
            if (insets != null)
                setBottomInset(insets.getSystemWindowInsetBottom());
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        reportBottomInset();
    }

    // File picker: ACTION_OPEN_DOCUMENT, one or more files, copied to the cache
    private static final int REQUEST_FILE = 1001;
    private static boolean pickerPicture = false;

    static void openFilePicker(boolean picture) {
        pickerPicture = picture;
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        String[] mimeTypes = picture
            ? new String[]{"image/jpeg", "image/png", "image/webp", "image/bmp"}
            : new String[]{
                "audio/midi", "audio/x-midi",
                "application/octet-stream",
                "image/jpeg", "image/png",
                "audio/mpeg", "audio/wav", "audio/flac", "audio/ogg",
                "audio/x-flac", "audio/x-wav"};
        intent.putExtra(Intent.EXTRA_MIME_TYPES, mimeTypes);
        if (!picture)
            intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        LinthesiaActivity activity = (LinthesiaActivity) SDL.getContext();
        activity.startActivityForResult(Intent.createChooser(intent, picture ? "Choose a picture" : "Add music"), REQUEST_FILE);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST_FILE || resultCode != RESULT_OK || data == null)
            return;
        android.content.ClipData clip = data.getClipData();
        java.util.List<Uri> uris = new java.util.ArrayList<>();
        if (clip != null)
            for (int i = 0; i < clip.getItemCount(); i++)
                uris.add(clip.getItemAt(i).getUri());
        else if (data.getData() != null)
            uris.add(data.getData());

        final File cacheDir = new File(getCacheDir(), "picked");
        cacheDir.mkdirs();
        for (Uri uri : uris) {
            try {
                String name = "picked";
                android.database.Cursor cursor = getContentResolver().query(uri,
                    new String[]{android.provider.OpenableColumns.DISPLAY_NAME}, null, null, null);
                if (cursor != null) {
                    if (cursor.moveToFirst())
                        name = cursor.getString(0);
                    cursor.close();
                }
                File out = new File(cacheDir, name);
                try (InputStream in = getContentResolver().openInputStream(uri);
                     FileOutputStream fos = new FileOutputStream(out)) {
                    byte[] buf = new byte[65536];
                    int n;
                    while ((n = in.read(buf)) > 0)
                        fos.write(buf, 0, n);
                }
                fileChosen(out.getAbsolutePath());
            } catch (Exception e) {
                e.printStackTrace();
            }
        }
    }

    private static void remember(String address) {
        final Set<String> known = new HashSet<>(preferences().getStringSet(Known, new HashSet<>()));
        if (known.add(address))
            preferences().edit().putStringSet(Known, known).apply();
    }
}
