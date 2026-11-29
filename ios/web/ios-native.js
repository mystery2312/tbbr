/* ios-native.js : pont synchrone window.TBBRBle -> WKWebView (CoreBluetooth).
 * Les méthodes sont volontairement synchrones : ios-ble.js (le shim
 * navigator.bluetooth) les appelle comme le pont Android. Les réponses
 * arrivent par window.__tbbrBle.perm/found/scanEnd/state/data. */
(function () {
  'use strict';
  const H = window.webkit && window.webkit.messageHandlers;
  if (!H || !H.tbbrBle) return;
  let bleState = 'ok';
  const post = (cmd, extra) => H.tbbrBle.postMessage(Object.assign({ cmd }, extra || {}));
  window.TBBRBle = {
    status: () => bleState,
    requestPermissions: () => post('perm'),
    scan: (prefix, ms) => post('scan', { prefix: prefix || '', ms: ms || 4000 }),
    connect: id => post('connect', { id: id }),
    disconnect: () => post('disconnect'),
    bind: (svc, rx, tx) => { post('bind', { svc, rx, tx }); return true; },
    write: data => post('write', { data: data }),
  };
  window.__tbbrIosSetStatus = s => { bleState = s; };
})();
