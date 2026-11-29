/* ios-file.js : export iOS des fichiers de l'éditeur (preset .tbbr.json,
 * sauvegarde complète, IR .wav) via la feuille de partage native.
 * Les <a download> sont interceptés ; l'import passe par <input type=file>
 * (sélecteur Fichiers de WKWebView). */
(function () {
  'use strict';
  const H = window.webkit && window.webkit.messageHandlers;
  if (!H || !H.tbbrFile) return;
  const b64 = a => {
    let s = '';
    for (let i = 0; i < a.length; i++) s += String.fromCharCode(a[i] & 255);
    return btoa(s);
  };
  document.addEventListener('click', e => {
    const a = e.target && e.target.closest ? e.target.closest('a[download]') : null;
    if (!a) return;
    const href = a.getAttribute('href') || '';
    if (!/^(blob:|data:)/i.test(href)) return;
    e.preventDefault();
    fetch(href).then(r => r.blob()).then(async b => {
      const u = new Uint8Array(await b.arrayBuffer());
      H.tbbrFile.postMessage({
        name: a.getAttribute('download') || 'tbbr.json',
        data: b64(u),
      });
    }).catch(() => {});
  }, true);
  window.tbbrIos = true;
})();
