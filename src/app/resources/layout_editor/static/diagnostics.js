/* Live diagnostics use session-scoped rows, independently of layout bundles. */
(function (app) {
  'use strict';
  var state = app.state, el = app.element;
  var tableNodes = new Map(), matrixNodes = new Map(), headerMode = '', optionKey = '';
  var retiredToken = '';
  var sorts = {devices: {key: '', direction: 1}, matrix: {key: 'id', direction: 1}};
  var inventoryColumns = [['id','ID'], ['address','Address'], ['slot','Slot'], ['index','Index'],
    ['type','Type'], ['state','State'], ['name','Name'], ['count','Activations'],
    ['lastFiredMs','Last fired'], ['durationMs','Duration'], ['power','Power']];

  function active() { return state.view === 'devices' || state.view === 'matrix'; }
  function playfield() { return false; }
  function snapshot() {
    var row = (state.frame || {})[state.view === 'devices' ? 'inventory' : 'switchControl'];
    return row && row.view === state.view && row.gameId === (state.gameId || '') ? row : {};
  }
  function tokenValid(data) { return typeof data.token === 'string' && /^\d+$/.test(data.token); }
  function controlReady(data) {
    return state.view === 'matrix' && tokenValid(data) && data.token !== retiredToken && data.connected && data.controllable && !document.hidden;
  }
  function rowFor(id) {
    return (snapshot().rows || []).find(function (row) { return row.id.toUpperCase() === String(id).toUpperCase(); });
  }
  function selected() { return rowFor(el('switch-id').value.trim()); }
  function text(node, value) { value = String(value); if (node.textContent !== value) node.textContent = value; }
  function natural(a, b) { return String(a || '').localeCompare(String(b || ''), undefined, {numeric:true, sensitivity:'base'}); }
  function compare(a, b, key) {
    if (key === 'state') return Number(b.active) - Number(a.active) || Number(b.value) - Number(a.value);
    if (['slot','index','count','lastFiredMs','durationMs','power','requested','visible'].indexOf(key) >= 0) {
      var left = a[key], right = b[key];
      var missingA = left == null || ((key === 'slot' || key === 'index') && left < 0);
      var missingB = right == null || ((key === 'slot' || key === 'index') && right < 0);
      return Number(missingA) - Number(missingB) || (missingA ? 0 : Number(left) - Number(right));
    }
    return natural(a[key], b[key]);
  }
  function visibleRows(data) {
    var query = el('diagnostic-search').value.trim().toLowerCase(), filter = el('inventory-filter').value;
    var sort = sorts[state.view], tables = ['driver','switch','light','motor'];
    return (data.rows || []).filter(function (row) {
      return (state.view !== 'devices' || filter === 'all' || row.table === filter) &&
        (!query || [row.id,row.address,row.name,row.type,row.binding].join(' ').toLowerCase().includes(query));
    }).sort(function (a, b) {
      return (sort.key ? compare(a, b, sort.key) * sort.direction : 0) ||
        tables.indexOf(a.table) - tables.indexOf(b.table) || natural(a.id, b.id);
    });
  }
  function cells(row, data) {
    var observed = data.connected && row.activitySupported;
    return [row.id, row.address, row.slot >= 0 ? row.slot : '—', row.index >= 0 ? row.index : '—', row.type || 'DEVICE',
      !data.connected || !row.stateKnown ? 'Unavailable' : row.type === 'RGB_PACKED' ?
        '#' + Math.max(0, Math.min(0xffffff, Math.round(row.value))).toString(16).padStart(6, '0').toUpperCase() :
        (row.active ? 'ON' : 'Off') + (row.value || row.active ? ' · ' + row.value : ''), row.name,
      observed ? (data.incomplete ? '≥ ' : '') + (row.count || 0) : '—',
      observed && row.count ? row.recent ? 'Just fired' : Math.max(0, Math.floor((data.nowMs - row.lastFiredMs) / 1000)) + ' s ago' : '—',
      observed && row.durationMs != null ? row.durationMs + ' ms' : '—',
      observed && row.power != null ? row.power + ' / 255' : '—'];
  }
  function send(value) { return window.LayoutViews.action(value); }
  function retiringAction(data, action) {
    retiredToken = data.token;
    refresh();
    return send(action).then(function (accepted) {
      if (!accepted && retiredToken === data.token) { retiredToken = ''; refresh(); }
      return accepted;
    });
  }
  function switchAction(action, id) {
    var data = snapshot(), row = rowFor(id);
    if (!controlReady(data) || !row) return Promise.resolve(false);
    var value = 'switch:' + data.token + ':' + action + ':' + row.id;
    return action === 'bind' ? retiringAction(data, value) : send(value);
  }
  function releaseAll() {
    var data = snapshot();
    if (state.view === 'matrix' && tokenValid(data) && data.token !== retiredToken && data.connected)
      return retiringAction(data, 'switch:' + data.token + ':release-all');
    return Promise.resolve(false);
  }
  function choose(id) { el('switch-id').value = id; refresh(); }
  function tapOrToggle(id, event) {
    choose(id);
    var row = rowFor(id);
    switchAction(event.shiftKey && row ? row.requested ? 'release' : 'hold' : 'tap', id);
  }
  function makeRow(row, matrix) {
    var node = document.createElement(matrix ? 'button' : 'tr');
    node.dataset.id = row.id;
    if (matrix) {
      node.type = 'button';
      node.appendChild(document.createElement('strong'));
      node.appendChild(document.createElement('small'));
      node.addEventListener('click', function (event) { tapOrToggle(node.dataset.id, event); });
    } else {
      var columns = inventoryColumns;
      columns.forEach(function (column) {
        var cell = document.createElement('td');
        if (column[0] === 'name') cell.className = 'device-name';
        node.appendChild(cell);
      });
    }
    return node;
  }
  function fixedSlot(id) {
    if (/^C([1-9]|[12]\d|3[0-8])$/i.test(id)) return 111 + Number(id.slice(1));
    if (/^\d+$/.test(id) && Number(id) >= 1 && Number(id) <= 112) return Number(id) - 1;
    return -1;
  }
  // The fixed matrix's 150 slots (1-112, then C1-C38) always sit 30 to a row;
  // the buttons scale with the panel instead, shrinking to a floor (then the
  // panel scrolls) and growing to a cap. Tiny cells drop the state word,
  // which the colour already says. The Compact toggle collapses the page
  // chrome around the matrix and lets the buttons shrink further, their
  // numbers shrinking with them, with no padding or gaps so the panel is
  // all buttons; the Labels toggle drops the numbers. Both choices are
  // remembered in this browser.
  var fixedColumns = 30, fixedSlots = 150;
  var compactKey = 'kiki.switch-matrix.compact', labelsKey = 'kiki.switch-matrix.labels';
  var compactMatrix = false, matrixLabels = true;
  // Device Inventory has its own Compact: the same chrome collapse, minus
  // the filter row, with tighter rows.
  var inventoryKey = 'kiki.device-inventory.compact', compactInventory = false;
  try {
    compactMatrix = localStorage.getItem(compactKey) === '1';
    matrixLabels = localStorage.getItem(labelsKey) !== '0';
    compactInventory = localStorage.getItem(inventoryKey) === '1';
  } catch (e) {}
  function compactView() { return state.view === 'matrix' && compactMatrix; }
  function compactInventoryView() { return state.view === 'devices' && compactInventory; }
  function measureMatrix(host, compact, labels, slots) {
    // Measure the panel, not the grid: a grid wider than the panel (at the
    // floor) would otherwise report its own overflowing width.
    var panel = host.parentElement || host, width = panel.clientWidth, height = panel.clientHeight;
    if (!width) return;
    var padding = compact ? 0 : 20, maxCell = 120, rows = Math.ceil(slots / fixedColumns);
    var gap = compact ? 0 : Math.max(3, Math.min(10, Math.round((width - padding) / fixedColumns * .12)));
    var fits = Math.floor((width - padding - gap * (fixedColumns - 1)) / fixedColumns);
    var minCell = compact ? 16 : 24;
    var cellWidth = Math.max(minCell, fits);
    var fromHeight = height ? Math.floor((height - padding - gap * (rows - 1)) / rows) : 0;
    // Compact buttons may stand a little taller than wide to use spare height.
    var cell = Math.max(minCell, Math.min(Math.round(cellWidth * (compact ? 1.3 : 1.1)), maxCell, fromHeight > 0 ? fromHeight : maxCell));
    host.classList.toggle('compact', cellWidth < 36);
    host.classList.toggle('bare', !labels);
    host.style.setProperty('--matrix-width', fixedColumns * cellWidth + (fixedColumns - 1) * gap + padding + 'px');
    host.style.setProperty('--matrix-cell', cell + 'px');
    host.style.setProperty('--matrix-gap', gap + 'px');
    host.style.setProperty('--matrix-pad', padding / 2 + 'px');
    // Full buttons keep their numbers legible; compact ones let them shrink
    // with the button so a number shows whenever the button can hold one.
    host.style.setProperty('--matrix-font', Math.min(18, Math.max(compact ? 5 : 9, Math.round(cellWidth * .3))) + 'px');
  }
  function renderRows(rows, data, matrix) {
    var host = el(matrix ? 'switch-matrix' : 'diagnostic-rows'), nodes = matrix ? matrixNodes : tableNodes;
    // Optional hardware (for example D&D's T1-T3) extends the matrix rather
    // than changing every switch to the fallback style. Use the full snapshot
    // so filtering and live row order never move an existing switch.
    var allRows = data.rows || rows;
    var wanted = new Set(), fixed = matrix && allRows.some(function (row) { return /^C/i.test(row.id); });
    var extraIds = Array.from(new Set(allRows.map(function (row) { return row.id; }).filter(function (id) { return fixedSlot(id) < 0; })))
      .sort(function (a, b) { return a.localeCompare(b, 'en', {numeric: true}); });
    function slot(id) { var known = fixedSlot(id); return known < 0 ? fixedSlots + extraIds.indexOf(id) : known; }
    if (matrix) { host.classList.toggle('fixed', fixed); if (fixed) measureMatrix(host, compactView(), matrixLabels, fixedSlots + extraIds.length); else host.classList.remove('compact', 'bare'); }
    var columns = fixedColumns;
    rows.forEach(function (row, index) {
      var key = row.key || row.id, node = nodes.get(key);
      wanted.add(key);
      if (!node) { node = makeRow(row, matrix); nodes.set(key, node); }
      node.dataset.id = row.id;
      var isSwitch = state.view === 'matrix', live = data.connected && row.stateKnown;
      node.className = (matrix ? 'switch-cell' : isSwitch ? 'switch-row' : '') +
        (live && (isSwitch ? row.visible : row.active) ? ' active' : '') +
        (isSwitch && row.requested ? ' requested' : '') + (data.connected && row.recent ? ' recent' : '');
      node.setAttribute(matrix ? 'aria-current' : 'aria-selected', String(isSwitch && row.id === el('switch-id').value));
      if (matrix) {
        text(node.children[0], row.id);
        text(node.children[1], !live ? 'Unknown' : row.visible ? 'Closed' : row.requested ? 'Held' : 'Open');
        node.title = [row.id,row.name,row.address,row.binding].filter(Boolean).join(' · ') + '\nClick to tap; Shift+click to hold or release.';
        node.disabled = !controlReady(data);
        node.style.gridColumn = fixed ? String(slot(row.id) % columns + 1) : '';
        node.style.gridRow = fixed ? String(Math.floor(slot(row.id) / columns) + 1) : '';
      } else cells(row, data).forEach(function (value, column) { text(node.children[column], value == null ? '' : value); });
      // Retain row nodes and focus while live values change; only reorder when needed.
      if (host.children[index] !== node) host.insertBefore(node, host.children[index] || null);
    });
    nodes.forEach(function (node, key) { if (!wanted.has(key)) { node.remove(); nodes.delete(key); } });
  }
  function renderHeaders() {
    var columns = inventoryColumns;
    if (headerMode !== state.view) {
      headerMode = state.view; tableNodes.clear(); el('diagnostic-rows').textContent = '';
      el('diagnostic-head').textContent = '';
      var row = document.createElement('tr'); el('diagnostic-head').appendChild(row);
      columns.forEach(function (column) {
        var cell = document.createElement('th'), button = document.createElement('button');
        button.type = 'button'; button.textContent = column[1];
        button.addEventListener('click', function () {
          var sort = sorts[state.view]; sort.direction = sort.key === column[0] ? -sort.direction : 1;
          sort.key = column[0]; refresh();
        });
        cell.appendChild(button); row.appendChild(cell);
      });
    }
    columns.forEach(function (column, index) {
      var sort = sorts[state.view];
      el('diagnostic-head').children[0].children[index].setAttribute('aria-sort', sort.key !== column[0] ? 'none' : sort.direction === 1 ? 'ascending' : 'descending');
    });
  }
  function refresh() {
    var enabled = active(), switches = state.view === 'matrix';
    el('diagnostic-tools').hidden = !enabled;
    el('diagnostic-panel').hidden = !enabled || playfield();
    document.body.classList.toggle('diagnostics', enabled);
    document.body.classList.toggle('compact', compactView());
    document.body.classList.toggle('compact-inventory', compactInventoryView());
    if (!enabled) return;
    var data = snapshot(), rows = visibleRows(data), chosen = selected(), ready = controlReady(data);
    var matrix = switches;
    el('inventory-filter-field').hidden = switches;
    el('inventory-reset').hidden = switches;
    el('inventory-compact').hidden = switches;
    el('inventory-compact').setAttribute('aria-pressed', String(compactInventory));
    el('inventory-reset').disabled = !data.connected || !tokenValid(data);
    el('switch-controls').hidden = !switches; el('switch-quick').hidden = !switches;
    el('matrix-compact').setAttribute('aria-pressed', String(compactMatrix));
    el('matrix-labels').setAttribute('aria-pressed', String(matrixLabels));
    el('diagnostic-search').hidden = playfield();
    el('diagnostic-table-wrap').hidden = matrix;
    el('switch-matrix').hidden = !matrix;
    text(el('diagnostic-count'), rows.length + ' / ' + (data.rows || []).length + ' devices');
    var guidance = switches ? 'Click a switch to tap or Shift+click to hold/release. Key bindings last until the game changes or Gadget closes.' :
      data.incomplete ? 'Incomplete capture: counts are lower bounds. Reset activity to start a new observation.' :
      !data.healthKnown ? 'Observed activity only: capture loss is not reported by this runtime.' :
      'Activations count observed OFF-to-ON transitions since opening or Reset activity. Recent highlights last 600 ms; State stays live.';
    text(el('diagnostic-status'), (data.status || (data.connected ? guidance : 'Waiting for Gadget…')) + (switches && data.connected ? ' · ' + guidance : ''));
    el('diagnostic-empty').hidden = !!rows.length || playfield();
    text(el('diagnostic-empty'), !data.token ? 'Loading device data…' : !data.connected ? 'Attach to VPX or start a ROM test to see live devices.' : (data.rows || []).length ? 'No devices match this filter.' : 'No devices reported by this runtime.');
    if (!matrix) renderHeaders();
    renderRows(rows, data, matrix);
    if (!switches) return;
    document.querySelectorAll('[data-switch-action]').forEach(function (button) {
      button.disabled = !ready || !chosen || (button.dataset.switchAction === 'unbind' && !chosen.binding);
    });
    document.querySelectorAll('[data-switch-quick]').forEach(function (button) { button.disabled = !ready; });
    el('switch-history').setAttribute('aria-pressed', String(!!data.historyVisible));
    text(el('switch-history'), data.historyVisible ? 'History: On' : 'History');
    el('switch-ownership').hidden = !data.remote;
    el('switch-ownership').disabled = !data.connected || !tokenValid(data) || data.token === retiredToken;
    text(el('switch-ownership'), data.ownsInput ? 'Release control' : 'Control switches');
    el('switch-release-all').disabled = !data.connected || !tokenValid(data) || data.token === retiredToken;
    text(el('switch-selected-state'), chosen ? chosen.name + ' · ' + (chosen.requested ? 'Requested HELD' : 'Not held') + ' · ' +
      (!data.connected || !chosen.stateKnown ? 'Visible unknown' : chosen.visible ? 'Visible CLOSED' : 'Visible open') + ' · Key: ' + (chosen.binding || 'None') : 'Select a switch or enter its ID.');
    var nextOptions = JSON.stringify((data.rows || []).map(function (row) { return [row.id,row.name]; }));
    if (nextOptions !== optionKey) {
      optionKey = nextOptions; el('switch-options').textContent = '';
      (data.rows || []).forEach(function (row) { var option = document.createElement('option'); option.value = row.id; option.label = row.name; el('switch-options').appendChild(option); });
    }
  }
  ['diagnostic-search','inventory-filter','switch-id'].forEach(function (id) { el(id).addEventListener('input', refresh); });
  document.querySelectorAll('[data-switch-action]').forEach(function (button) {
    button.addEventListener('click', function () { switchAction(button.dataset.switchAction, el('switch-id').value.trim()); });
  });
  document.querySelectorAll('[data-switch-quick]').forEach(function (button) {
    button.addEventListener('click', function () { var data = snapshot(); if (controlReady(data)) send('switch:' + data.token + ':quick:' + button.dataset.switchQuick); });
  });
  el('switch-ownership').addEventListener('click', function () {
    var data = snapshot(); if (data.connected && data.remote && tokenValid(data) && data.token !== retiredToken) send('switch:' + data.token + ':ownership:' + (data.ownsInput ? '0' : '1'));
  });
  el('switch-history').addEventListener('click', function () {
    var data = snapshot();
    if (state.view === 'matrix' && tokenValid(data) && data.token !== retiredToken)
      send('switch:' + data.token + ':history');
  });
  el('switch-release-all').addEventListener('click', releaseAll);
  el('matrix-compact').addEventListener('click', function () {
    compactMatrix = !compactMatrix;
    try { localStorage.setItem(compactKey, compactMatrix ? '1' : '0'); } catch (e) {}
    refresh();
  });
  el('inventory-compact').addEventListener('click', function () {
    compactInventory = !compactInventory;
    try { localStorage.setItem(inventoryKey, compactInventory ? '1' : '0'); } catch (e) {}
    refresh();
  });
  el('matrix-labels').addEventListener('click', function () {
    matrixLabels = !matrixLabels;
    try { localStorage.setItem(labelsKey, matrixLabels ? '1' : '0'); } catch (e) {}
    refresh();
  });
  el('inventory-reset').addEventListener('click', function () {
    var data = snapshot(); if (state.view === 'devices' && data.connected && tokenValid(data)) send('inventory:' + data.token + ':reset');
  });
  // A resized or newly shown panel re-measures the matrix once per frame.
  if (window.ResizeObserver) {
    var measurePending = false;
    new window.ResizeObserver(function () {
      if (measurePending || state.view !== 'matrix' || !active()) return;
      measurePending = true;
      window.requestAnimationFrame(function () { measurePending = false; if (state.view === 'matrix') refresh(); });
    }).observe(el('diagnostic-panel'));
  }
  window.addEventListener('pagehide', releaseAll);
  document.addEventListener('visibilitychange', function () { if (document.hidden) releaseAll(); });
  window.LayoutDiagnostics = {active:active, playfield:playfield, refresh:refresh, releaseAll:releaseAll};
})(window.LayoutEditorApp);
