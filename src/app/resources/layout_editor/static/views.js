/* The layout and live tools share a surface and an ordered host action queue. */
(function (app) {
  'use strict';
  var state = app.state, el = app.element, last = '', busy = false;
  var modes = ['editor', 'lights', 'switches', 'devices', 'matrix', 'mechanisms', 'replay'];
  var parameters = new URLSearchParams(window.location.search);
  var windowId = parameters.get('window') || '';
  var fixedView = parameters.get('fixed') === '1' ? parameters.get('view') : '';
  var popouts = parameters.get('popout') === '1';
  if (parameters.get('lite') === '1') {
    modes = fixedView ? [fixedView] : ['lights', 'switches', 'mechanisms'];
    el('game').closest('label').hidden = true;
  }
  function playfieldView(value) { return ['editor','lights','switches','mechanisms','replay'].includes(value); }
  function endpoint(path) { return path + (windowId ? (path.includes('?') ? '&' : '?') + 'window=' + encodeURIComponent(windowId) : ''); }
  el('view').hidden = !!fixedView;
  el('new-window').hidden = !popouts;
  var actionQueue = Promise.resolve(), scope = '', scopeRevision = 0;
  var failedScope = '', retryScopeAt = 0;
  var editing = ['undo', 'redo', 'revert', 'save', 'next-unplaced', 'place',
    'duplicate', 'copy', 'paste', 'clear'];
  function profileMatches(profile) {
    return state.payload && profile && profile.split('/')[0].toUpperCase() === state.payload.game_id.toUpperCase();
  }
  function values(section, runtime) {
    var frame = state.frame || {}, replay = frame.replay || {};
    if (state.view === 'replay')
      return profileMatches(replay.profile) && section === 'lamps'
        ? replay[runtime || (el('replay-runtime').value === 'b' ? 'b' : 'a')] || [] : [];
    return frame.connected && profileMatches(frame.profile)
      ? (frame.devices || {})[section === 'motors' ? 'drivers' : section] || [] : [];
  }
  function lookup(section, row, runtime) {
    var id = String(row.manual || row.id || '').toUpperCase();
    if (!id) return null;
    // Older recordings only have the printed number. A repeated number is
    // safe to use only when its wire address identifies a single device.
    // The runtime groups LP motors and servo drivers with servo telemetry.
    var servo = (section === 'lamps' && row.kind === 'MOTOR') ||
      (section === 'drivers' && row.kind === 'SERVO');
    var family = servo ? 'servos' : section;
    var address = String(row.address || '').toUpperCase();
    var match = null;
    for (var value of values(family, runtime)) {
      if (String(value.id).toUpperCase() !== id) continue;
      if (address && value.address && value.address.toUpperCase() !== address) continue;
      if (match) return null;
      match = value;
    }
    if (match && !match.address && state.payload &&
        (state.payload.inventory[section] || []).some(function (other) {
          return other !== row && other.address !== row.address &&
            String(other.manual || other.id).toUpperCase() === id;
        })) return null;
    return match;
  }
  function describe(section, row, runtime) {
    var kind = String(row.kind || '').toUpperCase();
    var trio = section === 'lamps' && app.combinedLamps() && state.triplets.byRep[row.id];
    var channel = /^RGB_([RGB])$/.exec(kind);
    var packed = section === 'lamps' && kind === 'RGB_PACKED';
    var type = packed ? 'RGB (packed color)' : trio ? 'RGB (three channels)' : channel ? 'RGB - ' + channel[1] + ' channel' :
      kind === 'DIGITAL' ? 'On/off (DIGITAL)' : 'Single channel; binary-only capability not specified';
    var values = trio ? ['R', 'G', 'B'].map(function (c) { return lookup('lamps', trio[c], runtime); }) : [lookup(section, row, runtime)];
    var known = state.view !== 'editor' && values.every(function (v) { return v && Number.isFinite(v.value); });
    var result = {type: type, known: known, level: 0, state: 'Unknown',
      source: packed ? 'Native RGB output' : trio || channel ? 'RGB channel output' : 'Visualization tint; physical color not specified'};
    if (!known) return result;
    if (packed && (!Number.isInteger(values[0].value) || values[0].value < 0 || values[0].value > 0xffffff)) {
      result.known = false; return result;
    }
    var raw = values.map(function (v) { return Math.max(0, Math.min(255, Math.round(v.value))); });
    var base = channel ? {R:[255,0,0], G:[0,255,0], B:[0,0,255]}[channel[1]] :
      (window.LayoutColour(section, kind).match(/[0-9a-f]{2}/gi) || ['ff','ff','ff']).map(function (v) { return parseInt(v, 16); });
    var rgb = packed ? [values[0].value >>> 16, (values[0].value >>> 8) & 255, values[0].value & 255] :
      trio ? raw : base.map(function (v) { return Math.round(v * raw[0] / 255); });
    result.level = Math.max.apply(null, rgb) / 255;
    result.state = raw.some(function (v) { return v > 0; }) ? 'On' : 'Off';
    result.raw = trio ? 'R ' + raw[0] + ', G ' + raw[1] + ', B ' + raw[2] : String(raw[0]) + ' / 255';
    result.rgb = rgb;
    result.hex = '#' + rgb.map(function (v) { return v.toString(16).padStart(2, '0'); }).join('').toUpperCase();
    if (packed) result.raw = result.hex;
    // Normalize the brush and apply brightness once over the selected backing.
    result.brush = 'rgb(' + rgb.map(function (v) { return result.level ? Math.round(v / result.level) : 0; }).join(',') + ')';
    return result;
  }
  function decorate(markers, runtime) {
    if (state.view === 'editor') return;
    markers.forEach(function (marker) {
      marker.live = true;
      var row = app.meta(marker.section, marker.id);
      if (marker.section === 'lamps') {
        var lamp = describe(marker.section, row, runtime);
        marker.known = lamp.known; marker.level = lamp.level; marker.liveColour = lamp.brush || null;
      } else {
        var value = lookup(marker.section, row, runtime);
        marker.known = !!value; marker.level = value && value.active ? 1 : 0;
      }
    });
  }
  function runtimeName(replay, side) {
    var path = replay['runtime' + side] || '';
    var hash = replay['hash' + side] || '';
    return path ? path.split(/[\\/]/).pop() + (hash ? ' [' + hash.slice(0, 12) + ']' : '') : 'Choose runtime';
  }
  function refresh() {
    if ((state.followRuntime || state.view === 'matrix' || state.view === 'devices') && app.loadRuntimeGame &&
        app.loadRuntimeGame((state.frame || {}).profile)) return;
    syncScope();
    var editor = state.view === 'editor';
    var diagnostic = window.LayoutDiagnostics && window.LayoutDiagnostics.active();
    var layoutControls = !diagnostic || window.LayoutDiagnostics.playfield();
    ['surface','show','kind','sort','labels','text-size','label-color','outline-color','outline-width','combine'].forEach(function (id) {
      var parent = el(id).closest('label'); if (parent) parent.hidden = !layoutControls;
    });
    el('panel-menu').hidden = !!diagnostic; el('help').hidden = !editor;
    editing.forEach(function (id) { el(id).hidden = !editor; });
    document.querySelector('.coords').hidden = !editor;
    el('paths').hidden = !editor;
    document.querySelector('.stage-tools .hint').hidden = !editor;
    el('replay-tools').hidden = state.view !== 'replay';
    el('view-status').hidden = editor;
    if (window.LayoutWorkspace) window.LayoutWorkspace.refresh();
    if (window.LayoutDiagnostics) window.LayoutDiagnostics.refresh();
    var frame = state.frame || {}, replay = frame.replay || {};
    if (!editor) {
      var profile = state.view === 'replay' ? replay.profile : frame.profile;
      var source = profile && app.gameName(profile.split('/')[0]);
      el('view-status').textContent = diagnostic ? (frame.connected ? 'Live · ' + (source || 'runtime') : frame.status || 'Waiting for Gadget…') : !state.frame ? 'Waiting for Gadget…' :
        state.view === 'replay' && !replay.path ? 'Open a recording to compare runtime lighting.' :
        !profileMatches(profile) ? (source ? 'Showing layout only. Active game is ' + source + '.' : 'Offline · Start this game to see live values.') :
        state.view === 'replay' ? (replay.status || replay.path) :
        frame.connected ? 'Live · ' + source + ' · ' + frame.status : frame.status;
      if (state.view === 'replay') {
        analysis(replay);
        el('replay-clock').textContent = ((replay.offset || 0) / 1000).toFixed(2) + ' / ' + ((replay.duration || 0) / 1000).toFixed(2) + ' s';
        el('replay-runtime').options[1].textContent = 'A · ' + runtimeName(replay, 'A');
        el('replay-runtime').options[2].textContent = 'B · ' + runtimeName(replay, 'B');
      }
    }
  }
  function mode(value) {
    if (fixedView) value = fixedView;
    if (modes.indexOf(value) < 0 || (windowId === 'tools' && !playfieldView(value))) value = 'editor';
    if (state.view !== value && window.LayoutDiagnostics) window.LayoutDiagnostics.releaseAll();
    state.view = value;
    el('view').value = value;
    app.SECTIONS.forEach(function (section) {
      state.visible[section] = value === 'editor' ||
        ((value === 'lights' || value === 'replay') && section === 'lamps') ||
        (value === 'switches' && section === 'switches') ||
        (value === 'mechanisms' && ['drivers', 'servos', 'motors'].indexOf(section) >= 0);
    });
    state.selected = null;
    app.renderAll();
    var url = new URL(window.location.href); url.searchParams.set('view', value);
    history.replaceState(null, '', url);
  }
  var commandsKey = '', cursorKey = '', replayGameKey = '';
  function action(value) {
    actionQueue = actionQueue.then(function () {
      return fetch(endpoint('/api/view-action?action=' + encodeURIComponent(value)), {method: 'POST', keepalive: true});
    }).then(function (r) {
      if (!r.ok) throw new Error(r.status === 429 ? 'Gadget is busy. The action was not sent; try again.' : 'Gadget could not accept that action.');
      return true;
    }).catch(function (e) { app.announce(e.message, 'error'); return false; });
    return actionQueue;
  }
  function syncScope() {
    var game = state.gameId == null ? state.payload && state.payload.game_id || '' : state.gameId;
    var next = 'view:' + state.view + ':' + game;
    if (next === scope) return;
    if (next === failedScope && Date.now() < retryScopeAt) return;
    scope = next; scopeRevision += 1; state.frame = null; last = '';
    action(next).then(function (accepted) {
      if (!accepted && scope === next) {
        scope = ''; failedScope = next; retryScopeAt = Date.now() + 1000;
      } else if (accepted && failedScope === next) failedScope = '';
    });
  }
  function analysis(replay) {
    var game = (replay.profile || '').split('/')[0].toUpperCase();
    var gameKey = (replay.path || '') + ':' + game;
    if (replay.path && !replay.loading && state.session && gameKey !== replayGameKey) {
      replayGameKey = gameKey;
      if (state.payload && game !== state.payload.game_id && state.session.bundles.some(function (bundle) { return bundle.game_id === game; })) {
        if (!app.dirty() || window.confirm('Switch to the recording’s game and discard unsaved layout changes?')) {
          el('game').value = game; app.loadBundle(game);
        }
      }
    }
    ['speed','display','filter','noop'].forEach(function (name) {
      if (document.activeElement !== el('replay-' + name)) el('replay-' + name).value = String(replay[name] || 0);
    });
    el('replay-report-mode').value = String(replay.reportMode || 0);
    el('replay-analyze').textContent = replay.loading ? 'Cancel load' : 'Analyze again';
    if (document.activeElement !== el('replay-seek'))
      el('replay-seek').value = replay.duration ? Math.round(replay.offset / replay.duration * 10000) : 0;
    el('replay-position').textContent = replay.position || '';
    if (el('replay-report').textContent !== (replay.report || '')) el('replay-report').textContent = replay.report || '';
    var rows = replay.commands || [];
    var key = JSON.stringify([rows.map(function (row) { return [row.index, row.text, row.noop]; }), replay.noop]);
    var list = el('replay-commands');
    if (key !== commandsKey) {
      commandsKey = key;
      list.textContent = '';
      (replay.commands || []).forEach(function (row) {
        var button = document.createElement('button');
        button.textContent = (row.noop ? '[' + row.noop + '] ' : '') + row.text;
        button.className = row.noop && !replay.noop ? 'noop' : '';
        button.setAttribute('aria-current', row.selected ? 'true' : 'false');
        button.addEventListener('click', function () { action('record:' + row.index); });
        list.appendChild(button);
      });
    }
      rows.forEach(function (row, index) { list.children[index].setAttribute('aria-current', row.selected ? 'true' : 'false'); });
      var selected = list.querySelector('[aria-current="true"]');
      var nextCursor = String(replay.pageStart) + ':' + (selected ? selected.textContent : '');
      if (selected && nextCursor !== cursorKey) list.scrollTop = Math.max(0, selected.offsetTop - list.offsetTop - list.clientHeight / 3);
      cursorKey = nextCursor;
    document.querySelectorAll('[data-setting]').forEach(function (control) { control.disabled = !!replay.loading; });
    el('replay-seek').disabled = !!replay.loading || !replay.duration;
    document.querySelectorAll('[data-replay]').forEach(function (button) {
      var name = button.dataset.replay;
      button.disabled = !!replay.loading && name !== 'analyze';
      if (name === 'previous-page') button.disabled = replay.loading || !replay.pageStart;
      if (name === 'next-page') button.disabled = replay.loading || (replay.pageStart || 0) + (replay.commands || []).length >= (replay.visibleRecords || 0);
      if (name === 'play') button.textContent = replay.playing ? 'Pause' : 'Play';
    });
  }
  document.querySelectorAll('[data-setting]').forEach(function (control) {
    control.addEventListener('change', function () { action(control.dataset.setting + ':' + control.value); });
  });
  el('replay-seek').addEventListener('change', function () { action('seek:' + this.value); });

  // Both panes consume one clock and the exact same working layout. Only
  // the selected runtime's values differ; zoom, pan and selection stay aligned.
  var second = new window.LayoutSurface(el('canvas-b'));
  var drawFirst = app.surface.draw;
  app.surface.draw = function () {
    var replay = (state.frame || {}).replay || {};
    var both = state.view === 'replay' && el('replay-runtime').value === 'both';
    el('pane-b').hidden = !both;
    el('pane-a-label').hidden = state.view !== 'replay';
    var names = replay.display ? ['Captured output', 'Current decoder'] : ['Current runtime · ' + runtimeName(replay, 'A'), 'Previous runtime · ' + runtimeName(replay, 'B')];
    el('pane-a-label').textContent = names[el('replay-runtime').value === 'b' ? 1 : 0];
    el('pane-b-label').textContent = names[1];
    drawFirst.call(app.surface);
    if (!both) return;
    ['image','aspect','view','selected','labels','labelSize','labelColor','outlineColor','outlineWidth','kindFilter','shapeSizes','lampBackground'].forEach(function (name) { second[name] = app.surface[name]; });
    second.markers = app.surface.markers.map(function (marker) { return Object.assign({}, marker); });
    decorate(second.markers, 'b'); second.draw();
  };
  if (window.ResizeObserver) new window.ResizeObserver(function () { app.surface.draw(); }).observe(el('playfield-panes'));
  var pan = null, canvasB = el('canvas-b');
  canvasB.addEventListener('pointerdown', function (event) {
    var box = canvasB.getBoundingClientRect();
    var marker = second.hit(event.clientX - box.left, event.clientY - box.top);
    if (marker) app.select(marker.section, marker.id, marker.index);
    pan = [event.clientX, event.clientY]; canvasB.setPointerCapture(event.pointerId);
  });
  canvasB.addEventListener('pointermove', function (event) {
    if (!pan) return;
    app.surface.pan(event.clientX - pan[0], event.clientY - pan[1]); pan = [event.clientX, event.clientY];
  });
  ['pointerup','pointercancel'].forEach(function (name) { canvasB.addEventListener(name, function () { pan = null; }); });
  canvasB.addEventListener('wheel', function (event) {
    event.preventDefault(); var box = canvasB.getBoundingClientRect();
    app.surface.zoom(Math.exp(-event.deltaY * 0.001), event.clientX - box.left, event.clientY - box.top);
  }, {passive: false});

  el('view').addEventListener('change', function () { mode(this.value); });
  el('new-window').addEventListener('click', function () {
    if (!popouts || !playfieldView(state.view)) return;
    action('window:' + state.view + ':' + (state.gameId || ''));
  });
  el('replay-runtime').addEventListener('change', app.renderAll);
  document.querySelectorAll('[data-replay]').forEach(function (button) {
    button.addEventListener('click', function () {
      action(button.dataset.replay);
    });
  });
  // Keep live tools visible through a missed device sample. Bound the
  // grace period even if the server keeps returning identical error JSON.
  var lastLiveAt = -Infinity;
  function transientDeviceGap(frame, now) {
    var prior = state.frame;
    var matrix = state.view === 'matrix';
    if (state.view === 'replay') return false;
    if (frame.connected) lastLiveAt = now;
    if (frame.connected || frame.status !== 'invalid state' || now - lastLiveAt >= 300 ||
        !prior || !prior.connected || prior.profile !== frame.profile) return false;
    var previous = matrix ? prior.switchControl : prior.inventory;
    var next = matrix ? frame.switchControl : frame.inventory;
    return previous && next && previous.token && previous.token === next.token &&
      previous.view === next.view && previous.gameId === next.gameId &&
      (!matrix || previous.connected);
  }
  function poll() {
    if (busy || document.hidden) return;
    syncScope();
    if (state.view === 'editor') return;
    busy = true;
    var revision = scopeRevision;
    fetch(endpoint('/api/view-state')).then(function (r) { if (!r.ok) throw new Error('No view connection'); return r.text(); })
      .then(function (text) {
        if (revision !== scopeRevision) return;
        var frame = JSON.parse(text);
        if (transientDeviceGap(frame, performance.now()) || text === last) return;
        last = text; state.frame = frame;
        if (window.LayoutDiagnostics && window.LayoutDiagnostics.active() && !window.LayoutDiagnostics.playfield()) refresh();
        else app.renderAll();
      }).catch(function () {
        if (revision !== scopeRevision) return;
        last = ''; state.frame = null; app.renderAll();
      }).finally(function () { busy = false; });
  }
  window.LayoutViews = { decorate: decorate, refresh: refresh, mode: mode, value: lookup, describe: describe, action: action, syncScope: syncScope };
  mode(new URLSearchParams(window.location.search).get('view') || 'editor');
  setInterval(poll, 100);
})(window.LayoutEditorApp);
