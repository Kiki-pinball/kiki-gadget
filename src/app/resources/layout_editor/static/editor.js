/* Layout editor: bundle and surface selection, device list, save.
   A device can be placed in more than one spot, so every position is held as
   a list of [x, y] points; the file keeps a single [x, y] for the common
   one-placement case and a list [[x, y], ...] only when there are several. */
(function () {
  'use strict';

  var SECTIONS = ['lamps', 'switches', 'drivers', 'servos', 'motors'];
  var element = function (id) { return document.getElementById(id); };
  var surface = new window.LayoutSurface(element('canvas'));
  var bundleRequest = 0;
  var state = {
    view: "editor", frame: null, saving: false,
    followRuntime: new URLSearchParams(window.location.search).get('follow') === '1',
    gameId: new URLSearchParams(window.location.search).get('game') ||
      (new URLSearchParams(window.location.search).get('profile') || '').split('/')[0],
    session: null, payload: null, overlay: 0, working: [], baseline: '',
    selected: null, combine: false, triplets: null,
    history: [], future: [], coalesce: null, clipboard: null,
    visible: { lamps: true, switches: true, drivers: true,
               servos: true, motors: true }
  };

  function announce(text, kind) {
    var banner = element('banner');
    banner.textContent = text || '';
    banner.className = 'banner' + (kind ? ' ' + kind : '');
    banner.hidden = !text;
  }

  function request(path, options) {
    return fetch(path, options).then(function (response) {
      return response.json().then(function (body) {
        if (!response.ok) throw new Error(body.error || response.statusText);
        return body;
      });
    });
  }

  function meta(section, id) {
    var rows = (state.payload.inventory[section] || []);
    for (var i = 0; i < rows.length; i += 1) if (rows[i].id === id) return rows[i];
    return { id: id, address: '', name: '', kind: '', slot: null, index: null };
  }

  /* Positions for one section on the current surface: { id: [[x, y], ...] }. */
  function positions(section, create) {
    var devices = state.working[state.overlay];
    if (create && !devices[section]) devices[section] = {};
    return devices[section] || {};
  }

  function pointList(section, id) {
    var placed = positions(section)[id];
    return placed ? placed : [];
  }

  function isPlaced(section, id) {
    return pointList(section, id).length > 0;
  }

  /* RGB lamps come as three rows named "<base>-R/-G/-B". The combine toggle
     groups each trio into one row anchored on the R id and mirrors edits to
     all three, so an RGB LED is placed once. */
  function buildTriplets(inventory) {
    var byBase = {};
    (inventory.lamps || []).forEach(function (row) {
      var match = /^(RGB)_([RGB])$/.exec(row.kind || '');
      if (!match) return;
      var base = (row.name || '').replace(/[\s-]*[RGB]$/, '') || row.id;
      var trio = byBase[base] || (byBase[base] = { base: base });
      trio[match[2]] = row;
    });
    var repOf = {}, componentOf = {}, byRep = {};
    Object.keys(byBase).forEach(function (base) {
      var trio = byBase[base];
      if (!trio.R || !trio.G || !trio.B) return;
      byRep[trio.R.id] = trio;
      [trio.R, trio.G, trio.B].forEach(function (row) {
        repOf[row.id] = trio.R.id;
        componentOf[row.id] = true;
      });
    });
    return { byRep: byRep, repOf: repOf, componentOf: componentOf };
  }

  function combinedLamps() {
    return state.combine && state.triplets;
  }

  /* The lamp ids one row's edits touch: the whole trio when combined. */
  function fanout(section, id) {
    if (section === 'lamps' && combinedLamps() && state.triplets.byRep[id]) {
      var trio = state.triplets.byRep[id];
      return [trio.R.id, trio.G.id, trio.B.id];
    }
    return [id];
  }

  /* True for the G/B members of a combined trio, which the R row represents. */
  function hiddenComponent(section, id) {
    return section === 'lamps' && combinedLamps() &&
      state.triplets.componentOf[id] && state.triplets.repOf[id] !== id;
  }

  function dirty() {
    return !!state.payload && JSON.stringify(state.working.map(denormalize)) !==
      JSON.stringify(JSON.parse(state.baseline || "[]").map(denormalize));
  }

  function refreshDirty() {
    var changed = dirty();
    var locked = !state.payload || (state.session && state.session.read_only);
    element('dirty').hidden = !state.payload || !changed || state.view !== 'editor';
    element('revert').disabled = !changed;
    element('save').disabled = !changed || locked || state.saving;
  }

  function markers() {
    var list = [];
    if (!state.payload) return list;
    SECTIONS.forEach(function (section) {
      if (!state.visible[section]) return;
      var placed = positions(section);
      Object.keys(placed).forEach(function (id) {
        if (hiddenComponent(section, id)) return;
        var row = meta(section, id);
        var combined = section === 'lamps' && combinedLamps() &&
          state.triplets.byRep[id];
        placed[id].forEach(function (point, index) {
          list.push({
            section: section, id: id, index: index,
            name: combined ? state.triplets.byRep[id].base : row.name,
            manual: row.manual || row.id, address: row.address,
            kind: combined ? 'RGB' : row.kind, x: point[0], y: point[1]
          });
        });
      });
    });
    return list;
  }

  function renderAll() {
    surface.markers = markers();
    if (window.LayoutViews) window.LayoutViews.decorate(surface.markers);
    surface.selected = state.selected;
    surface.labels = element('labels').value;
    surface.labelSize = element('text-size') ? Number(element('text-size').value) : 14;
    surface.labelColor = element('label-color') ? element('label-color').value : '#f4f8fb';
    surface.outlineColor = element('outline-color').value;
    surface.outlineWidth = Number(element('outline-width').value);
    surface.shapeSizes = {circle: Number(element('size-circle').value), square: Number(element('size-square').value), pentagon: Number(element('size-pentagon').value)};
    surface.lampBackground = element('lamp-background').value === 'none' ? null : element('lamp-background-color').value;
    surface.kindFilter = element('kind') ? element('kind').value : 'all';
    surface.draw();
    if (state.payload && (!window.LayoutDiagnostics || !window.LayoutDiagnostics.active() || window.LayoutDiagnostics.playfield()))
      window.LayoutPanels.render(window.LayoutEditorApp);
    if (!state.payload) {
      ['devices','sections','selected-facts','paths','counts'].forEach(function (id) { element(id).textContent = ''; });
      element('selected-name').textContent = 'No playfield loaded';
    }
    refreshDirty();
    if (window.LayoutViews) window.LayoutViews.refresh();
  }

  function select(section, id, index) {
    state.selected = { section: section, id: id,
                       index: typeof index === 'number' ? index : 0 };
    state.coalesce = null;  // a fresh selection starts a new undo step
    renderAll();
  }

  /* Undo history. beginEdit records the state just before a change; a
     coalesce key folds a run of the same kind of change (a nudge burst, a
     typed coordinate) into one step. */
  function beginEdit(coalesceKey) {
    if (coalesceKey && coalesceKey === state.coalesce) return;
    state.history.push(JSON.stringify(state.working));
    if (state.history.length > 200) state.history.shift();
    state.future.length = 0;
    state.coalesce = coalesceKey || null;
  }

  function restoreSelection() {
    var chosen = state.selected;
    if (!chosen) return;
    var count = pointList(chosen.section, chosen.id).length;
    if (!count) return;
    if (chosen.index >= count) chosen.index = count - 1;
  }

  function undo() {
    if (!state.history.length) return;
    state.future.push(JSON.stringify(state.working));
    state.working = JSON.parse(state.history.pop());
    state.coalesce = null;
    restoreSelection();
    renderAll();
  }

  function redo() {
    if (!state.future.length) return;
    state.history.push(JSON.stringify(state.working));
    state.working = JSON.parse(state.future.pop());
    state.coalesce = null;
    restoreSelection();
    renderAll();
  }

  function copySelected() {
    var chosen = state.selected;
    if (!chosen) return;
    var here = pointList(chosen.section, chosen.id)[chosen.index];
    if (!here) return;
    state.clipboard = [here[0], here[1]];
    announce('Copied position ' + here[0] + ', ' + here[1] +
             '. Select a device and paste to stamp it there.', 'ok');
  }

  function pasteToSelected() {
    var chosen = state.selected;
    if (!chosen || !state.clipboard) return;
    beginEdit(null);
    var index = addInstance(chosen.section, chosen.id,
                            state.clipboard[0], state.clipboard[1]);
    select(chosen.section, chosen.id, index);
  }

  /* The list order the panels show, flattened, so "next unplaced" walks it. */
  function orderedRows() {
    return window.LayoutPanels.orderedRows(window.LayoutEditorApp);
  }

  function nextUnplaced() {
    var rows = orderedRows().filter(function (row) {
      return !isPlaced(row.section, row.id);
    });
    if (!rows.length) { announce('Every shown device is placed.', 'ok'); return; }
    var current = state.selected;
    var start = 0;
    if (current) {
      for (var i = 0; i < rows.length; i += 1) {
        if (rows[i].section === current.section && rows[i].id === current.id) {
          start = i + 1;
          break;
        }
      }
    }
    var row = rows[start % rows.length];
    select(row.section, row.id, 0);
  }

  function kinds() {
    var seen = {};
    var list = [];
    SECTIONS.forEach(function (section) {
      (state.payload.inventory[section] || []).forEach(function (row) {
        var kind = section === 'lamps' && combinedLamps() &&
          state.triplets.componentOf[row.id] ? 'RGB' : (row.kind || '');
        if (kind && !seen[kind]) { seen[kind] = true; list.push(kind); }
      });
    });
    return list.sort();
  }

  function clamp(value) {
    return Math.round(Math.min(1, Math.max(0, value)) * 10000) / 10000;
  }

  function move(section, id, index, x, y) {
    var point = [clamp(x), clamp(y)];
    fanout(section, id).forEach(function (target) {
      var placed = positions(section, true);
      if (!placed[target]) placed[target] = [];
      placed[target][index] = point.slice();
    });
  }

  function addInstance(section, id, x, y) {
    var point = [clamp(x), clamp(y)];
    var index = pointList(section, id).length;
    fanout(section, id).forEach(function (target) {
      var placed = positions(section, true);
      if (!placed[target]) placed[target] = [];
      placed[target].push(point.slice());
    });
    return index;
  }

  function removeInstance(section, id, index) {
    fanout(section, id).forEach(function (target) {
      var placed = positions(section);
      if (!placed[target]) return;
      placed[target].splice(index, 1);
      if (!placed[target].length) delete placed[target];
    });
  }

  function duplicateSelected() {
    var chosen = state.selected;
    if (!chosen) return;
    var points = pointList(chosen.section, chosen.id);
    var from = points[chosen.index] || [0.5, 0.5];
    beginEdit(null);
    var index = addInstance(chosen.section, chosen.id,
                            from[0] + 0.02, from[1] + 0.02);
    select(chosen.section, chosen.id, index);
  }

  function normalize(value) {
    // A single [x, y] becomes [[x, y]]; a list [[x, y], ...] is kept.
    if (!Array.isArray(value) || !value.length) return [];
    return Array.isArray(value[0]) ? value.map(function (p) { return [p[0], p[1]]; })
                                   : [[value[0], value[1]]];
  }

  function denormalize(devices) {
    var out = {};
    Object.keys(devices).forEach(function (section) {
      var ids = devices[section];
      var kept = {};
      Object.keys(ids).forEach(function (id) {
        var points = ids[id];
        if (!points || !points.length) return;
        kept[id] = points.length === 1 ? [points[0][0], points[0][1]]
                                       : points.map(function (p) { return [p[0], p[1]]; });
      });
      if (Object.keys(kept).length) out[section] = kept;
    });
    return out;
  }

  var progress = element('drawing-progress');
  function closeProgress() {
    if (progress.open) progress.close();
  }
  function drawingError(payload, message) {
    closeProgress();
    var retry = element('retry-drawing');
    retry.title = message;
    retry.onclick = function () {
      if (state.payload !== payload) return;
      retry.hidden = true;
      announce('');
      var overlay = payload.overlays[state.overlay];
      if (overlay.manual_drawing && !overlay.artwork) prepareDrawing(payload);
      else showImage(payload, state.overlay);
    };
    retry.hidden = false;
    announce(message, 'error');
  }
  function showImage(payload, index) {
    var image = new Image();
    image.onload = function () {
      if (state.payload !== payload || state.overlay !== index) return;
      closeProgress();
      // The grid already has the exact aspect ratio. Keep pan, zoom and selection.
      surface.image = image;
      surface.aspect = image.width / image.height;
      renderAll();
    };
    image.onerror = function () {
      if (state.payload !== payload || state.overlay !== index) return;
      var overlay = payload.overlays[index];
      if (overlay.manual_drawing && !window.lite) overlay.artwork = false;
      drawingError(payload, 'The playfield image could not be displayed. Retry drawing to load it again.');
    };
    image.src = (window.lite && window.lite.images && window.lite.images[index]) || '/api/artwork?game=' +
      encodeURIComponent(payload.game_id) + '&overlay=' + index;
  }

  function prepareDrawing(payload) {
    // WebKit Lite consumes the local cache without a loopback server.
    if (window.lite || state.payload !== payload) return;
    element('drawing-game').textContent = payload.game_id.replace(/_/g, ' ');
    var stage = element('drawing-stage');
    stage.textContent = 'Getting the service manual and creating the schematic on this PC. The first visit may take a minute.';
    if (!progress.open) progress.showModal();
    if (payload.drawingPending) return;
    var retry = element('retry-drawing');
    retry.hidden = true;
    payload.drawingPending = true;
    var query = '?game=' + encodeURIComponent(payload.game_id);
    request('/api/diagram' + query, {method: 'POST', headers: {'X-Kiki-Diagram': '1'}})
      .then(function () {
        if (state.payload !== payload) return;
        stage.textContent = 'Checking the saved schematic…';
        return request('/api/bundle' + query);
      })
      .then(function (updated) {
        if (state.payload !== payload || !updated) return;
        // Update only image availability. Never reload edits or undo history.
        payload.overlays.forEach(function (overlay, i) {
          var next = updated.overlays[i];
          if (next && next.image === overlay.image && next.artwork) overlay.artwork = true;
        });
        if (!payload.overlays[state.overlay].manual_drawing) return;
        if (!payload.overlays[state.overlay].artwork)
          throw new Error('Drawing unavailable for this layout.');
        stage.textContent = 'Opening the schematic…';
        showImage(payload, state.overlay);
      })
      .catch(function (error) {
        if (state.payload !== payload || !payload.overlays[state.overlay].manual_drawing ||
            payload.overlays[state.overlay].artwork) return;
        drawingError(payload, error.message);
      })
      .finally(function () { payload.drawingPending = false; });
  }

  function loadOverlay(index) {
    closeProgress();
    element('retry-drawing').hidden = true;
    state.overlay = index;
    state.selected = null;
    var overlay = state.payload.overlays[index];
    surface.setImage(null, overlay.width && overlay.height
      ? overlay.width / overlay.height : 0.55);
    renderAll();
    if (!overlay.artwork) {
      if (overlay.manual_drawing) {
        announce('');
        prepareDrawing(state.payload);
        return;
      }
      announce('The artwork for "' + overlay.image + '" is not in the ' +
               state.payload.game_id + ' bundle yet, so this surface is drawn ' +
               'blank. Positions can still be placed.', '');
      return;
    }
    announce('');
    showImage(state.payload, index);
  }

  function describeSource(payload) {
    var host = element('paths');
    host.textContent = '';
    var saves = document.createElement('p');
    saves.textContent = 'Save writes ' + payload.layout_path;
    var origin = document.createElement('p');
    origin.textContent = 'Saved placements are used by every view for this game on this installation.';
    host.append(saves, origin);
  }

  function loadBundle(gameId, refreshSaved) {
    var requestId = ++bundleRequest;
    var before = JSON.stringify(state.working);
    if (!refreshSaved) {
      closeProgress();
      element('retry-drawing').hidden = true;
      state.gameId = gameId;
      state.payload = null; state.selected = null; state.working = []; state.baseline = '';
      state.history = []; state.future = [];
      surface.setImage(null);
      element('surface').textContent = '';
      if (window.LayoutViews) window.LayoutViews.syncScope();
      renderAll();
      if (requestId !== bundleRequest) return Promise.resolve();
    }
    var diagnostics = state.view === 'matrix' || state.view === 'devices';
    if (diagnostics) {
      // Runtime diagnostics do not depend on an artwork/layout bundle.
      announce('');
      var url = new URL(window.location.href); url.searchParams.set('game', gameId);
      window.history.replaceState(null, '', url.toString());
      return Promise.resolve();
    }
    if (state.followRuntime && state.session && gameId &&
        !state.session.bundles.some(function (item) { return item.game_id === gameId; })) {
      announce('No playfield is available for ' + gameId + ' yet.', '');
      return Promise.resolve();
    }
    return request('/api/bundle?game=' + encodeURIComponent(gameId))
      .then(function (payload) {
        if (requestId !== bundleRequest || state.gameId !== gameId) return;
        if (refreshSaved && (!state.payload || state.payload.game_id !== gameId || JSON.stringify(state.working) !== before)) {
          announce('A newer saved layout is available. Your current edits have been kept.'); return;
        }
        var overlayIndex = refreshSaved ? state.overlay : 0;
        var selection = refreshSaved ? state.selected : null;
        state.payload = payload;
        state.triplets = buildTriplets(payload.inventory);
        state.working = payload.overlays.map(function (overlay) {
          var devices = {};
          Object.keys(overlay.devices || {}).forEach(function (section) {
            devices[section] = {};
            Object.keys(overlay.devices[section]).forEach(function (id) {
              devices[section][id] = normalize(overlay.devices[section][id]);
            });
          });
          return devices;
        });
        state.baseline = JSON.stringify(state.working);
        var surfaces = element('surface');
        surfaces.textContent = '';
        payload.overlays.forEach(function (overlay, index) {
          var option = document.createElement('option');
          option.value = String(index);
          option.textContent = overlay.label + (overlay.artwork || overlay.manual_drawing ? '' : ' (no artwork)');
          surfaces.appendChild(option);
        });
        describeSource(payload);
        loadOverlay(Math.min(overlayIndex, payload.overlays.length - 1));
        if (selection) { state.selected = selection; renderAll(); }
        if (payload.inventory_error) announce(payload.inventory_error, 'error');
        var url = new URL(window.location.href);
        url.searchParams.set('game', payload.game_id);
        window.history.replaceState(null, '', url.toString());
      })
      .catch(function (failure) { if (requestId === bundleRequest) announce(String(failure.message), 'error'); });
  }

  function save() {
    if (!state.payload || state.saving || (state.session && state.session.read_only)) return;
    state.saving = true;
    var game = state.payload.game_id;
    var snapshot = JSON.stringify(state.working);
    element('save').disabled = true;
    return request('/api/save', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({
        game: game,
        overlays: JSON.parse(snapshot).map(function (devices, index) {
          return { index: index, devices: denormalize(devices) };
        })
      })
    }).then(function (result) {
      if (state.payload && state.payload.game_id === game) {
        state.baseline = snapshot;
        announce(result.unchanged ? 'Nothing changed on disk.' :
          'Saved placements for ' + game + '. All views use this layout.', 'ok');
        refreshDirty();
      }
      try { localStorage.setItem('kiki-layout-saved', JSON.stringify({game: game, revision: Date.now()})); } catch (e) {}
    }).catch(function (failure) {
      announce(String(failure.message), 'error');
    }).finally(function () { state.saving = false; refreshDirty(); });
  }

  function loadRuntimeGame(profile) {
    if (!state.session || !profile || state.saving || dirty() ||
        state.view === 'editor' || state.view === 'replay') return false;
    if (!state.followRuntime && (state.gameId || (state.view !== 'matrix' && state.view !== 'devices'))) return false;
    var game = profile.split('/')[0];
    if (game.toUpperCase() === (state.gameId || '').toUpperCase()) return false;
    if (!/^[A-Za-z0-9_.-]{1,96}$/.test(game)) return false;
    var chooser = element('game');
    if (!Array.from(chooser.options).some(function (option) { return option.value === game; })) {
      var option = document.createElement('option'); option.value = game; option.textContent = game + ' (no playfield)';
      chooser.appendChild(option);
    }
    if (window.LayoutDiagnostics) window.LayoutDiagnostics.releaseAll();
    chooser.value = game;
    loadBundle(game);
    return true;
  }

  window.addEventListener('storage', function (event) {
    if (event.key !== 'kiki-layout-saved' || !event.newValue || !state.payload) return;
    var saved;
    try { saved = JSON.parse(event.newValue); } catch (e) { return; }
    if (!saved || saved.game !== state.payload.game_id) return;
    if (dirty()) {
      announce('This layout was saved in another tab. Your unsaved placements have been kept; reopen the game after saving or discarding them to load the other tab’s changes.');
      return;
    }
    loadBundle(saved.game, true);
  });

  function fillGames(session, selected, diagnostics) {
    var chooser = element('game');
    chooser.textContent = '';
    if (diagnostics && !session.bundles.some(function (bundle) { return bundle.game_id === selected; })) {
      var runtime = document.createElement('option');
      runtime.value = selected || '';
      runtime.textContent = selected ? selected + ' (no playfield)' : 'Active runtime';
      chooser.appendChild(runtime);
    }
    session.bundles.forEach(function (found) {
      var option = document.createElement('option');
      option.value = found.game_id;
      option.textContent = found.game_id +
        (found.missing_artwork.length && !found.manual_drawing ? ' (artwork missing)' : '');
      chooser.appendChild(option);
    });
    if (!session.bundles.length && !diagnostics) {
      var empty = document.createElement('option');
      empty.value = '';
      empty.textContent = 'No playfield bundles';
      chooser.appendChild(empty);
    }
    chooser.value = diagnostics ? selected || '' : selected || (session.bundles[0] || { game_id: '' }).game_id;
  }

  window.LayoutEditorApp = {
    SECTIONS: SECTIONS, state: state, surface: surface, renderAll: renderAll,
    select: select, move: move, addInstance: addInstance,
    removeInstance: removeInstance, duplicateSelected: duplicateSelected,
    loadOverlay: loadOverlay, loadBundle: loadBundle, loadRuntimeGame: loadRuntimeGame, save: save,
    announce: announce, element: element, positions: positions,
    pointList: pointList, isPlaced: isPlaced, meta: meta, dirty: dirty,
    combinedLamps: combinedLamps, hiddenComponent: hiddenComponent,
    beginEdit: beginEdit, undo: undo, redo: redo, copySelected: copySelected,
    pasteToSelected: pasteToSelected, nextUnplaced: nextUnplaced, kinds: kinds
  };

  function startSession() { request('/api/session').then(function (session) {
    state.session = session;
    var query = new URLSearchParams(window.location.search);
    var wanted = query.get('game');
    var profile = query.get('profile');
    if (!wanted && profile) wanted = profile.split('/')[0];
    var known = session.bundles.some(function (found) {
      return found.game_id === wanted;
    });
    var diagnostics = state.view === 'matrix' || state.view === 'devices';
    var missing = wanted && !known;
    fillGames(session, wanted, diagnostics || missing);
    if (session.read_only) announce('Read-only session; nothing will be written.', '');
    refreshDirty();
    if (diagnostics) {
      loadBundle(wanted || '');
    } else if (known) {
      loadBundle(wanted);
    } else if (missing) {
      state.gameId = wanted;
      if (window.LayoutViews) window.LayoutViews.syncScope();
      announce('No playfield is available for ' + wanted + ' yet.', '');
    } else if (session.bundles.length) {
      loadBundle(element('game').value);
    } else {
      announce('No playfield bundles under ' + session.bundles_root +
               '; run tools/sync_playfield_bundles.py.', 'error');
    }
  }).catch(function (failure) { announce(String(failure), 'error'); }); }
  // The initial view must be established before deciding whether a bundle is
  // required; a fast loopback response can otherwise beat the following scripts.
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', startSession, {once:true});
  else startSession();
})();
