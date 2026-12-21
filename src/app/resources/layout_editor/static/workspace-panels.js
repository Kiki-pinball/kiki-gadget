/* Panel visibility changes presentation only: playback and the working layout survive. */
(function (app) {
  'use strict';
  var el = app.element, mode = '', prefs, drag = false;
  var names = ['devices', 'inspector', 'playfields', 'commands', 'report', 'appearance'];
  function defaults(view) {
    return {devices: view !== 'replay', inspector: view !== 'replay',
      appearance: false, playfields: true, commands: true, report: true, height: 35};
  }
  function height(value) {
    value = Number(value);
    return Number.isFinite(value) ? Math.max(20, Math.min(75, value)) : 35;
  }
  function key() { return 'kiki-panels-' + mode; }
  function save() {
    try { localStorage.setItem(key(), JSON.stringify(prefs)); } catch (e) {}
  }
  function load() {
    prefs = defaults(mode);
    try {
      var stored = JSON.parse(localStorage.getItem(key()));
      if (stored && typeof stored === 'object') {
        names.forEach(function (name) { if (typeof stored[name] === 'boolean') prefs[name] = stored[name]; });
        if (typeof stored.height === 'number') prefs.height = height(stored.height);
      }
    } catch (e) {}
  }
  function refresh() {
    if (mode !== app.state.view) { mode = app.state.view; load(); }
    if (window.LayoutDiagnostics && window.LayoutDiagnostics.active()) {
      var playfield = window.LayoutDiagnostics.playfield();
      el('workspace').hidden = !playfield;
      el('workspace').style.gridTemplateColumns = 'min(290px, 23vw) minmax(0, 1fr) min(260px, 23vw)';
      el('device-panel').hidden = false; el('inspector-panel').hidden = false;
      el('playfield-panel').hidden = false; el('appearance-panel').hidden = true;
      el('replay-analysis').hidden = true; el('panels-empty').hidden = true;
      return;
    }
    var replay = mode === 'replay';
    names.forEach(function (name) { el('panel-' + name).checked = prefs[name]; });
    ['commands', 'report', 'height'].forEach(function (name) { el('panel-' + name + '-option').hidden = !replay; });
    el('device-panel').hidden = !prefs.devices;
    el('inspector-panel').hidden = !prefs.inspector;
    el('playfield-panel').hidden = !prefs.playfields;
    el('appearance-panel').hidden = !prefs.appearance;
    var columns = [];
    if (prefs.devices) columns.push(prefs.playfields ? 'min(290px, 23vw)' : 'minmax(0, 1fr)');
    if (prefs.playfields) columns.push('minmax(0, 1fr)');
    if (prefs.appearance) columns.push(prefs.playfields ? 'min(240px, 20vw)' : 'minmax(0, 1fr)');
    if (prefs.inspector) columns.push(prefs.playfields ? 'min(260px, 23vw)' : 'minmax(0, 1fr)');
    el('workspace').hidden = !columns.length;
    el('workspace').style.gridTemplateColumns = columns.join(' ');
    var analysis = replay && (prefs.commands || prefs.report);
    el('replay-analysis').hidden = !analysis;
    el('commands-panel').hidden = !prefs.commands;
    el('report-panel').hidden = !prefs.report;
    el('replay-reports').style.gridTemplateColumns = prefs.commands && prefs.report ? 'repeat(2, minmax(0, 1fr))' : 'minmax(0, 1fr)';
    el('replay-analysis').style.flex = columns.length ? '0 0 ' + prefs.height + '%' : '1 1 0';
    el('analysis-resize').hidden = !columns.length;
    el('analysis-resize').setAttribute('aria-valuenow', String(Math.round(prefs.height)));
    el('panel-height').value = prefs.height;
    el('panels-empty').hidden = !!columns.length || analysis;
  }
  function set(name, visible) {
    prefs[name] = visible; save(); refresh(); app.surface.draw();
  }
  names.forEach(function (name) {
    el('panel-' + name).addEventListener('change', function () { set(name, this.checked); });
  });
  document.querySelectorAll('[data-hide-panel]').forEach(function (button) {
    button.addEventListener('click', function () { set(button.dataset.hidePanel, false); });
  });
  function resize(value) { prefs.height = height(value); refresh(); app.surface.draw(); }
  el('panel-height').addEventListener('input', function () { resize(this.value); });
  el('panel-height').addEventListener('change', save);
  el('panels-reset').addEventListener('click', function () { prefs = defaults(mode); save(); refresh(); app.surface.draw(); });
  var splitter = el('analysis-resize');
  splitter.addEventListener('pointerdown', function (event) {
    if (event.button !== 0) return;
    drag = true; splitter.setPointerCapture(event.pointerId); event.preventDefault();
  });
  splitter.addEventListener('pointermove', function (event) {
    if (!drag) return;
    var area = el('workspace-area').getBoundingClientRect();
    resize(100 * (area.bottom - event.clientY) / Math.max(1, area.height));
  });
  ['pointerup', 'pointercancel', 'lostpointercapture'].forEach(function (event) {
    splitter.addEventListener(event, function () { if (drag) save(); drag = false; });
  });
  splitter.addEventListener('keydown', function (event) {
    if (['ArrowUp', 'ArrowDown', 'Home', 'End'].indexOf(event.key) < 0) return;
    event.preventDefault();
    resize(event.key === 'Home' ? 20 : event.key === 'End' ? 75 : prefs.height + (event.key === 'ArrowUp' ? 5 : -5)); save();
  });
  var menu = el('panel-menu');
  document.addEventListener('pointerdown', function (event) {
    if (menu.open && !menu.contains(event.target)) menu.open = false;
  });
  document.addEventListener('keydown', function (event) {
    if (event.key === 'Escape' && menu.open) menu.open = false;
  });
  window.LayoutWorkspace = {refresh: refresh};
  refresh(); app.surface.draw();
})(window.LayoutEditorApp);
