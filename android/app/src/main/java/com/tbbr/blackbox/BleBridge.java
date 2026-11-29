package com.tbbr.blackbox;

import android.Manifest;
import android.annotation.SuppressLint;
import android.app.Activity;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothGatt;
import android.bluetooth.BluetoothGattCallback;
import android.bluetooth.BluetoothGattCharacteristic;
import android.bluetooth.BluetoothGattDescriptor;
import android.bluetooth.BluetoothGattService;
import android.bluetooth.BluetoothManager;
import android.bluetooth.BluetoothProfile;
import android.bluetooth.le.BluetoothLeScanner;
import android.bluetooth.le.ScanCallback;
import android.bluetooth.le.ScanResult;
import android.content.Context;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.util.Base64;
import android.webkit.JavascriptInterface;
import android.webkit.WebView;

import org.json.JSONObject;

import java.util.ArrayDeque;
import java.util.UUID;

/**
 * Pont Bluetooth LE pour la WebView (window.TBBRBle), utilisé par assets/app/js/android-ble.js qui recrée le sous-ensemble
 * de Web Bluetooth dont se sert BleTransport (transport.js) : la WebView d'Android n'a pas navigator.bluetooth.
 * Une seule liaison à la fois (une pédale). Rappels vers la page : window.__tbbrBle.{perm, found, scanEnd, state, data}.
 * Écritures sans réponse mises en file : Android n'en accepte qu'une à la fois (attente de onCharacteristicWrite).
 */
@SuppressLint("MissingPermission")
public class BleBridge {
    static final int REQ_PERM = 52;
    private static final UUID CCC = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb");

    private final Activity act;
    private final WebView web;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private BluetoothGatt gatt;
    private BluetoothGattCharacteristic rxChar;
    private final ArrayDeque<byte[]> wq = new ArrayDeque<>();
    private boolean writing;
    private int mtu = 23;
    private ScanCallback scanCb;

    BleBridge(Activity a, WebView w) { act = a; web = w; }

    private void js(String code) { ui.post(() -> web.evaluateJavascript(code, null)); }
    private static String q(String s) { return JSONObject.quote(s == null ? "" : s); }

    private BluetoothAdapter adapter() {
        BluetoothManager m = (BluetoothManager) act.getSystemService(Context.BLUETOOTH_SERVICE);
        return m == null ? null : m.getAdapter();
    }

    private String[] perms() {
        if (Build.VERSION.SDK_INT >= 31) return new String[]{Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT};
        return new String[]{Manifest.permission.ACCESS_FINE_LOCATION};
    }
    private boolean hasPerms() {
        for (String p : perms()) if (act.checkSelfPermission(p) != PackageManager.PERMISSION_GRANTED) return false;
        return true;
    }

    /** Disponibilité : "ok", "off" (Bluetooth éteint), "none" (pas de Bluetooth LE). */
    @JavascriptInterface
    public String status() {
        BluetoothAdapter a = adapter();
        if (a == null || !act.getPackageManager().hasSystemFeature(PackageManager.FEATURE_BLUETOOTH_LE)) return "none";
        return a.isEnabled() ? "ok" : "off";
    }

    /** Demande les autorisations ; réponse par window.__tbbrBle.perm(true|false). */
    @JavascriptInterface
    public void requestPermissions() {
        if (hasPerms()) { js("window.__tbbrBle && window.__tbbrBle.perm(true)"); return; }
        ui.post(() -> act.requestPermissions(perms(), REQ_PERM));
    }
    void onPermissionResult(int[] res) {
        boolean ok = res.length > 0;
        for (int r : res) ok &= r == PackageManager.PERMISSION_GRANTED;
        js("window.__tbbrBle && window.__tbbrBle.perm(" + ok + ")");
    }

    /** Recherche des appareils dont le nom commence par prefix pendant ms ; found(json) pour chacun, puis scanEnd(). */
    @JavascriptInterface
    public void scan(String prefix, int ms) {
        BluetoothAdapter a = adapter();
        if (a == null || !a.isEnabled() || !hasPerms()) { js("window.__tbbrBle && window.__tbbrBle.scanEnd()"); return; }
        BluetoothLeScanner sc = a.getBluetoothLeScanner();
        if (sc == null) { js("window.__tbbrBle && window.__tbbrBle.scanEnd()"); return; }
        final String pre = prefix == null ? "" : prefix.toLowerCase();
        stopScan();
        scanCb = new ScanCallback() {
            @Override public void onScanResult(int type, ScanResult r) {
                String n = r.getScanRecord() != null ? r.getScanRecord().getDeviceName() : null;
                if (n == null) n = r.getDevice().getName();
                if (n == null || !n.toLowerCase().startsWith(pre)) return;
                try {
                    JSONObject o = new JSONObject();
                    o.put("id", r.getDevice().getAddress()); o.put("name", n); o.put("rssi", r.getRssi());
                    js("window.__tbbrBle && window.__tbbrBle.found(" + o + ")");
                } catch (Exception ignored) { }
            }
        };
        try { sc.startScan(scanCb); } catch (Exception e) { scanCb = null; js("window.__tbbrBle && window.__tbbrBle.scanEnd()"); return; }
        ui.postDelayed(() -> { stopScan(); js("window.__tbbrBle && window.__tbbrBle.scanEnd()"); }, Math.max(500, ms));
    }
    private void stopScan() {
        BluetoothAdapter a = adapter();
        if (scanCb != null && a != null && a.getBluetoothLeScanner() != null) {
            try { a.getBluetoothLeScanner().stopScan(scanCb); } catch (Exception ignored) { }
        }
        scanCb = null;
    }

    /** Connexion + MTU 247 + découverte ; état par window.__tbbrBle.state("open"|"closed"|"error", mtu|message). */
    @JavascriptInterface
    public void connect(String address) {
        BluetoothAdapter a = adapter();
        if (a == null || !hasPerms()) { js("window.__tbbrBle && window.__tbbrBle.state('error', " + q("Bluetooth indisponible") + ")"); return; }
        disconnect();
        BluetoothDevice d = a.getRemoteDevice(address);
        ui.post(() -> {
            gatt = d.connectGatt(act, false, cb, BluetoothDevice.TRANSPORT_LE);
            if (gatt == null) js("window.__tbbrBle && window.__tbbrBle.state('error', " + q("connexion impossible") + ")");
        });
    }

    /** Abonnement aux notifications de txUuid et mémorisation de rxUuid (écriture) dans le service svcUuid. */
    @JavascriptInterface
    public boolean bind(String svcUuid, String rxUuid, String txUuid) {
        if (gatt == null) return false;
        BluetoothGattService s = gatt.getService(UUID.fromString(svcUuid));
        if (s == null) return false;
        BluetoothGattCharacteristic rx = s.getCharacteristic(UUID.fromString(rxUuid)), tx = s.getCharacteristic(UUID.fromString(txUuid));
        if (rx == null || tx == null) return false;
        rxChar = rx;
        rxChar.setWriteType(BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE);
        if (!gatt.setCharacteristicNotification(tx, true)) return false;
        BluetoothGattDescriptor dsc = tx.getDescriptor(CCC);
        if (dsc == null) return false;
        byte[] on = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE;
        synchronized (wq) { writing = true; }                                  // la file d'écriture attend la fin de l'abonnement
        if (Build.VERSION.SDK_INT >= 33) return gatt.writeDescriptor(dsc, on) == 0;
        dsc.setValue(on);
        return gatt.writeDescriptor(dsc);
    }

    /** Écrit des octets (base64) : découpés en morceaux de MTU - 3, envoyés l'un après l'autre. */
    @JavascriptInterface
    public void write(String b64) {
        byte[] d = Base64.decode(b64, Base64.DEFAULT);
        int n = Math.max(20, mtu - 3);
        synchronized (wq) {
            for (int i = 0; i < d.length; i += n) {
                byte[] c = new byte[Math.min(n, d.length - i)];
                System.arraycopy(d, i, c, 0, c.length);
                wq.add(c);
            }
        }
        pump();
    }
    private void pump() {
        byte[] c;
        synchronized (wq) {
            if (writing || gatt == null || rxChar == null || wq.isEmpty()) return;
            c = wq.poll();
            writing = true;
        }
        boolean ok;
        if (Build.VERSION.SDK_INT >= 33) ok = gatt.writeCharacteristic(rxChar, c, BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE) == 0;
        else { rxChar.setValue(c); ok = gatt.writeCharacteristic(rxChar); }
        if (!ok) { synchronized (wq) { writing = false; wq.addFirst(c); } ui.postDelayed(this::pump, 15); }
    }

    @JavascriptInterface
    public void disconnect() {
        stopScan();
        synchronized (wq) { wq.clear(); writing = false; }
        if (gatt != null) { try { gatt.disconnect(); gatt.close(); } catch (Exception ignored) { } }
        gatt = null; rxChar = null; mtu = 23;
    }

    private final BluetoothGattCallback cb = new BluetoothGattCallback() {
        @Override public void onConnectionStateChange(BluetoothGatt g, int status, int st) {
            if (st == BluetoothProfile.STATE_CONNECTED) {
                g.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_HIGH);   // créneaux courts : réglages sans délai
                if (!g.requestMtu(247)) g.discoverServices();
            }
            else if (st == BluetoothProfile.STATE_DISCONNECTED) {
                if (g == gatt) { gatt = null; rxChar = null; try { g.close(); } catch (Exception ignored) { } }
                js("window.__tbbrBle && window.__tbbrBle.state('closed', 0)");
            }
        }
        @Override public void onMtuChanged(BluetoothGatt g, int m, int status) { if (status == BluetoothGatt.GATT_SUCCESS) mtu = m; g.discoverServices(); }
        @Override public void onServicesDiscovered(BluetoothGatt g, int status) {
            if (status == BluetoothGatt.GATT_SUCCESS) js("window.__tbbrBle && window.__tbbrBle.state('open', " + mtu + ")");
            else js("window.__tbbrBle && window.__tbbrBle.state('error', " + q("services introuvables (" + status + ")") + ")");
        }
        @Override public void onDescriptorWrite(BluetoothGatt g, BluetoothGattDescriptor d, int status) {
            synchronized (wq) { writing = false; }
            js("window.__tbbrBle && window.__tbbrBle.state('notify', " + (status == BluetoothGatt.GATT_SUCCESS ? 1 : 0) + ")");
            pump();
        }
        @Override public void onCharacteristicWrite(BluetoothGatt g, BluetoothGattCharacteristic c, int status) {
            synchronized (wq) { writing = false; }
            pump();
        }
        @SuppressWarnings("deprecation")
        @Override public void onCharacteristicChanged(BluetoothGatt g, BluetoothGattCharacteristic c) { deliver(c.getValue()); }
        @Override public void onCharacteristicChanged(BluetoothGatt g, BluetoothGattCharacteristic c, byte[] v) { deliver(v); }
    };
    private void deliver(byte[] v) {
        if (v == null || v.length == 0) return;
        js("window.__tbbrBle && window.__tbbrBle.data('" + Base64.encodeToString(v, Base64.NO_WRAP) + "')");
    }
}
