/* ios-ble.js : chargé AVANT les scripts de l'éditeur dans l'app iOS (stage_web.sh).
 * La WKWebView d'iOS n'a pas Web Bluetooth : on recrée le sous-ensemble de navigator.bluetooth dont se sert BleTransport
 * (transport.js) au-dessus du pont natif window.TBBRBle (BleBridge.swift) :
 *   requestDevice({filters:[{namePrefix}], optionalServices}) -> recherche 4 s, appareil au meilleur signal ;
 *   device.gatt.connect() -> getPrimaryService(uuid) -> getCharacteristic(uuid) -> startNotifications(),
 *   'characteristicvaluechanged', writeValueWithoutResponse() ; 'gattserverdisconnected'.
 * Une seule liaison à la fois (une pédale). Les écritures sont découpées par le pont natif (MTU - 3). */
(function () {
  'use strict';
  if (!window.TBBRBle || navigator.bluetooth) return;
  const B = window.TBBRBle;
  const b64 = a => { let s = ''; for (let i = 0; i < a.length; i++) s += String.fromCharCode(a[i] & 255); return btoa(s); };
  const unb64 = s => { const t = atob(s), u = new Uint8Array(t.length); for (let i = 0; i < t.length; i++) u[i] = t.charCodeAt(i); return u; };
  const full = u => { const s = String(u).toLowerCase(); return /^[0-9a-f]{4}$/.test(s) ? '0000' + s + '-0000-1000-8000-00805f9b34fb' : s; };
  const err = (name, msg) => { const e = new Error(msg); e.name = name; return e; };

  let permWait = null, scanFound = null, scanDone = null, stateWait = null, current = null;
  window.__tbbrBle = {
    perm(ok) { if (permWait) { const f = permWait; permWait = null; f(ok); } },
    found(d) { if (scanFound) scanFound(d); },
    scanEnd() { if (scanDone) { const f = scanDone; scanDone = null; f(); } },
    state(s, v) {
      if (stateWait) { const f = stateWait; stateWait = null; f(s, v); return; }
      if (s === 'closed' && current) current._closed();
    },
    data(s) { if (current && current._tx) current._tx._value(unb64(s)); },
  };

  class Characteristic extends EventTarget {
    constructor(dev, svc, uuid) { super(); this._dev = dev; this.service = svc; this.uuid = uuid; this.value = null; }
    _value(u8) {
      this.value = new DataView(u8.buffer, u8.byteOffset, u8.byteLength);
      this.dispatchEvent(Object.assign(new Event('characteristicvaluechanged'), {}));
    }
    async startNotifications() {
      const svc = this.service.uuid, rx = this._dev._rxUuid || this.uuid;
      this._dev._tx = this;
      const done = new Promise(res => { stateWait = (s, v) => res(s === 'notify' && v === 1); });
      if (!B.bind(svc, rx, this.uuid)) throw err('NotSupportedError', 'abonnement aux notifications impossible');
      if (!(await done)) throw err('NetworkError', 'abonnement refusé par la pédale');
      return this;
    }
    async writeValueWithoutResponse(data) {
      const u8 = data instanceof Uint8Array ? data : new Uint8Array(data.buffer || data);
      this._dev._rxUuid = this.uuid;
      B.write(b64(u8));
    }
    writeValue(data) { return this.writeValueWithoutResponse(data); }
  }
  class Service {
    constructor(dev, uuid) { this._dev = dev; this.uuid = uuid; }
    async getCharacteristic(uuid) {
      const c = new Characteristic(this._dev, this, full(uuid));
      /* BleTransport demande rx puis tx : le 1er demandé est l'écriture (mémorisé pour bind) */
      if (!this._dev._rxUuid) this._dev._rxUuid = c.uuid;
      return c;
    }
  }
  class Device extends EventTarget {
    constructor(d) {
      super(); this.id = d.id; this.name = d.name; this._rxUuid = null; this._tx = null;
      const dev = this;
      this.gatt = {
        connected: false, device: dev,
        async connect() {
          current = dev;
          const r = await new Promise(res => { stateWait = (s, v) => res([s, v]); B.connect(dev.id); });
          if (r[0] !== 'open') { current = null; throw err('NetworkError', 'connexion Bluetooth : ' + (r[1] || r[0])); }
          this.connected = true; dev.mtu = r[1];
          return this;
        },
        disconnect() { B.disconnect(); dev._closed(); },
        async getPrimaryService(uuid) { return new Service(dev, full(uuid)); },
      };
    }
    _closed() {
      if (!this.gatt.connected) return;
      this.gatt.connected = false;
      if (current === this) current = null;
      this.dispatchEvent(new Event('gattserverdisconnected'));
    }
  }

  navigator.bluetooth = {
    async getAvailability() { return B.status() === 'ok'; },
    async requestDevice(opts) {
      const st = B.status();
      if (st === 'none') throw err('NotFoundError', "ce téléphone n'a pas de Bluetooth LE");
      if (st === 'off') throw err('NotFoundError', 'Bluetooth éteint : active-le puis réessaie');
      const ok = await new Promise(res => { permWait = res; B.requestPermissions(); });
      if (!ok) throw err('NotAllowedError', 'autorisation Bluetooth refusée');
      const f = ((opts && opts.filters) || []).find(x => x.namePrefix) || {};
      const prefix = f.namePrefix || '';
      const seen = new Map();
      await new Promise(res => { scanFound = d => { const o = seen.get(d.id); if (!o || d.rssi > o.rssi) seen.set(d.id, d); }; scanDone = res; B.scan(prefix, 4000); });
      scanFound = null;
      const best = [...seen.values()].sort((a, b) => b.rssi - a.rssi)[0];
      if (!best) throw err('NotFoundError', 'aucune pédale « ' + prefix + ' » trouvée en Bluetooth (allumée, à portée ?)');
      return new Device(best);
    },
  };
  window.tbbrIosBle = true;
  window.tbbrAndroidBle = true; /* l'app teste ce drapeau pour le message d'erreur */
})();
