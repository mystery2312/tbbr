import Foundation
import CoreBluetooth
import WebKit

/// Pont CoreBluetooth <-> window.TBBRBle (voir ios/web/ios-native.js + ios-ble.js).
/// L'app se connecte au service TBBR 0xAE30 ; un contrôleur BLE-MIDI peut rester
/// connecté à la pédale en parallèle, ils ne se disputent pas la même connexion.
final class BleBridge: NSObject, CBCentralManagerDelegate, CBPeripheralDelegate {
    private weak var webView: WKWebView?
    private var central: CBCentralManager?
    private var peripherals: [UUID: CBPeripheral] = [:]
    private var target: CBPeripheral?
    private var serviceUUID: CBUUID?
    private var rxUUID: CBUUID?
    private var txUUID: CBUUID?
    private var rxChar: CBCharacteristic?
    private var txChar: CBCharacteristic?
    private var scanTimer: Timer?
    private var scanPrefix = ""
    private var permPending = false
    private var writeQueue: [Data] = []
    private var writing = false

    func attach(_ webView: WKWebView) {
        self.webView = webView
        central = CBCentralManager(delegate: self, queue: .main,
                                   options: [CBCentralManagerOptionShowPowerAlertKey: true])
    }

    private func js(_ code: String) {
        DispatchQueue.main.async { [weak self] in
            self?.webView?.evaluateJavaScript(code, completionHandler: nil)
        }
    }

    private func call(_ fn: String, _ args: String = "") {
        js("window.__tbbrBle && window.__tbbrBle.\(fn)(\(args))")
    }

    private func iosStatus(_ s: String) {
        js("window.__tbbrIosSetStatus && window.__tbbrIosSetStatus('\(s)')")
    }

    private func state(_ s: String, _ v: String) {
        call("state", "'\(s)', \(v)")
    }

    func handle(_ body: Any) {
        guard let d = body as? [String: Any], let cmd = d["cmd"] as? String else { return }
        switch cmd {
        case "perm":
            permPending = true
            guard let c = central else { return }
            switch c.state {
            case .poweredOn:
                call("perm", "true"); permPending = false
            case .poweredOff, .unauthorized, .unsupported:
                call("perm", "false"); permPending = false
            default:
                break
            }
        case "scan":
            startScan(prefix: d["prefix"] as? String ?? "",
                      ms: d["ms"] as? Int ?? 4000)
        case "connect":
            guard let id = d["id"] as? String, let uuid = UUID(uuidString: id),
                  let p = peripherals[uuid] else {
                state("error", "'appareil introuvable'")
                return
            }
            target = p
            p.delegate = self
            central?.connect(p, options: nil)
        case "bind":
            if let s = d["svc"] as? String { serviceUUID = CBUUID(string: s) }
            if let s = d["rx"] as? String { rxUUID = CBUUID(string: s) }
            if let s = d["tx"] as? String { txUUID = CBUUID(string: s) }
            if let p = target, p.state == .connected, let s = serviceUUID {
                p.discoverServices([s])
            }
        case "write":
            guard let b64 = d["data"] as? String, let data = Data(base64Encoded: b64) else { return }
            enqueue(data)
            pump()
        case "disconnect":
            if let p = target { central?.cancelPeripheralConnection(p) }
            cleanup()
        default:
            break
        }
    }

    private func startScan(prefix: String, ms: Int) {
        guard let c = central, c.state == .poweredOn else {
            call("perm", "false")
            call("scanEnd")
            return
        }
        scanPrefix = prefix
        scanTimer?.invalidate()
        peripherals.removeAll()
        c.scanForPeripherals(withServices: nil,
                             options: [CBCentralManagerScanOptionAllowDuplicatesKey: false])
        scanTimer = Timer.scheduledTimer(withTimeInterval: Double(max(500, ms)) / 1000.0,
                                        repeats: false) { [weak self] _ in
            self?.central?.stopScan()
            self?.call("scanEnd")
        }
    }

    private func cleanup() {
        scanTimer?.invalidate()
        scanTimer = nil
        central?.stopScan()
        target = nil
        rxChar = nil
        txChar = nil
        writeQueue.removeAll()
        writing = false
    }

    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        switch central.state {
        case .poweredOn:
            iosStatus("ok")
            if permPending { call("perm", "true"); permPending = false }
        case .poweredOff:
            iosStatus("off")
            if permPending { call("perm", "false"); permPending = false }
        case .unauthorized, .unsupported:
            iosStatus("none")
            if permPending { call("perm", "false"); permPending = false }
        default:
            iosStatus("ok")
        }
    }

    func centralManager(_ central: CBCentralManager,
                        didDiscover peripheral: CBPeripheral,
                        advertisementData: [String: Any],
                        rssi RSSI: NSNumber) {
        let name = (advertisementData[CBAdvertisementDataLocalNameKey] as? String)
            ?? peripheral.name ?? ""
        if name.isEmpty { return }
        if !scanPrefix.isEmpty && !name.lowercased().hasPrefix(scanPrefix.lowercased()) { return }
        peripherals[peripheral.identifier] = peripheral
        let info: [String: Any] = [
            "id": peripheral.identifier.uuidString,
            "name": name,
            "rssi": RSSI.intValue,
        ]
        if let data = try? JSONSerialization.data(withJSONObject: info),
           let json = String(data: data, encoding: .utf8) {
            call("found", json)
        }
    }

    func centralManager(_ central: CBCentralManager, didConnect peripheral: CBPeripheral) {
        let mtu = max(23, peripheral.maximumWriteValueLength(for: .withoutResponse) + 3)
        state("open", "\(mtu)")
        if let s = serviceUUID {
            peripheral.discoverServices([s])
        }
    }

    func centralManager(_ central: CBCentralManager,
                        didFailToConnect peripheral: CBPeripheral,
                        error: Error?) {
        state("error", "'connexion impossible'")
        cleanup()
    }

    func centralManager(_ central: CBCentralManager,
                        didDisconnectPeripheral peripheral: CBPeripheral,
                        error: Error?) {
        state("closed", "0")
        cleanup()
    }

    func peripheral(_ peripheral: CBPeripheral, didDiscoverServices error: Error?) {
        guard error == nil, let s = serviceUUID,
              let service = peripheral.services?.first(where: { $0.uuid == s }) else {
            state("error", "'service TBBR introuvable'")
            return
        }
        var chars: [CBUUID] = []
        if let u = rxUUID { chars.append(u) }
        if let u = txUUID { chars.append(u) }
        peripheral.discoverCharacteristics(chars.isEmpty ? nil : chars, for: service)
    }

    func peripheral(_ peripheral: CBPeripheral,
                    didDiscoverCharacteristicsFor service: CBService,
                    error: Error?) {
        guard error == nil else {
            state("error", "'caractéristiques introuvables'")
            return
        }
        for c in service.characteristics ?? [] {
            if c.uuid == rxUUID { rxChar = c }
            if c.uuid == txUUID { txChar = c }
        }
        guard let tx = txChar else {
            state("error", "'caractéristique de notification introuvable'")
            return
        }
        peripheral.setNotifyValue(true, for: tx)
    }

    func peripheral(_ peripheral: CBPeripheral,
                    didUpdateNotificationStateFor characteristic: CBCharacteristic,
                    error: Error?) {
        if error == nil && characteristic.isNotifying {
            state("notify", "1")
        } else {
            state("error", "'abonnement aux notifications refusé'")
        }
    }

    func peripheral(_ peripheral: CBPeripheral,
                    didUpdateValueFor characteristic: CBCharacteristic,
                    error: Error?) {
        guard error == nil, let v = characteristic.value else { return }
        call("data", "'\(v.base64EncodedString())'")
    }

    func peripheralIsReady(toSendWriteWithoutResponse peripheral: CBPeripheral) {
        writing = false
        pump()
    }

    private func enqueue(_ data: Data) {
        let maxLen = max(20, target?.maximumWriteValueLength(for: .withoutResponse) ?? 20)
        var i = 0
        while i < data.count {
            let end = min(i + maxLen, data.count)
            writeQueue.append(data.subdata(in: i..<end))
            i = end
        }
    }

    private func pump() {
        guard let p = target, let ch = rxChar, !writing, !writeQueue.isEmpty else { return }
        guard p.canSendWriteWithoutResponse else { return }
        let data = writeQueue.removeFirst()
        writing = true
        p.writeValue(data, for: ch, type: .withoutResponse)
    }
}
