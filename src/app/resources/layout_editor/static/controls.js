/* Pointer, keyboard, drag-and-drop and toolbar wiring for the layout editor. */
(function (app) {
  'use strict';

  var element = app.element;
  var surface = app.surface;
  var state = app.state;
  var canvas = element('canvas');
  var drag = null;

  function local(event) {
    var box = canvas.getBoundingClientRect();
    return [event.clientX - box.left, event.clientY - box.top];
  }

  function showReadout(fraction) {
    element('readout').textContent = fraction
      ? fraction[0].toFixed(4) + ', ' + fraction[1].toFixed(4) : '—';
  }

  canvas.addEventListener('pointerdown', function (event) {
    if (!state.payload) return;
    var point = local(event);
    var marker = surface.hit(point[0], point[1]);
    canvas.setPointerCapture(event.pointerId);
    if (state.view !== 'editor') {
      if (marker) app.select(marker.section, marker.id, marker.index);
      drag = { kind: 'pan', x: event.clientX, y: event.clientY };
      return;
    }
    if (marker && event.button === 0) {
      app.select(marker.section, marker.id, marker.index);
      app.beginEdit(null);
      drag = { kind: 'marker', section: marker.section, id: marker.id,
               index: marker.index };
      return;
    }
    if (event.button === 0 && state.selected &&
        !app.isPlaced(state.selected.section, state.selected.id)) {
      var fraction = surface.toFraction(point[0], point[1]);
      app.beginEdit(null);
      var index = app.addInstance(state.selected.section, state.selected.id,
                                  fraction[0], fraction[1]);
      app.select(state.selected.section, state.selected.id, index);
      drag = { kind: 'marker', section: state.selected.section,
               id: state.selected.id, index: index };
      return;
    }
    drag = { kind: 'pan', x: event.clientX, y: event.clientY };
  });

  canvas.addEventListener('pointermove', function (event) {
    var point = local(event);
    if (!drag) {
      if (!state.payload) return;
      showReadout(surface.toFraction(point[0], point[1]));
      var under = surface.hit(point[0], point[1]);
      var next = under ? { section: under.section, id: under.id } : null;
      var same = (!next && !surface.hover) ||
        (next && surface.hover && next.section === surface.hover.section &&
         next.id === surface.hover.id);
      if (!same) {
        surface.hover = next;
        canvas.style.cursor = next ? 'grab' : 'default';
        surface.draw();
      }
      return;
    }
    if (drag.kind === 'pan') {
      surface.pan(event.clientX - drag.x, event.clientY - drag.y);
      drag.x = event.clientX;
      drag.y = event.clientY;
      return;
    }
    var fraction = surface.toFraction(point[0], point[1]);
    showReadout(fraction);
    app.move(drag.section, drag.id, drag.index, fraction[0], fraction[1]);
    app.renderAll();
  });

  function endDrag(event) {
    if (drag && canvas.hasPointerCapture(event.pointerId)) {
      canvas.releasePointerCapture(event.pointerId);
    }
    drag = null;
  }
  canvas.addEventListener('pointerleave', function () {
    showReadout(null);
    if (surface.hover) { surface.hover = null; surface.draw(); }
  });
  canvas.addEventListener('pointerup', endDrag);
  canvas.addEventListener('pointercancel', endDrag);

  element('devices').addEventListener('dragstart', function (event) {
    if (state.view !== 'editor') { event.preventDefault(); return; }
    var item = event.target.closest('li');
    if (!item) return;
    event.dataTransfer.setData('text/plain',
                               item.dataset.section + '|' + item.dataset.id);
    event.dataTransfer.effectAllowed = 'copy';
  });
  canvas.addEventListener('dragover', function (event) {
    event.preventDefault();
    event.dataTransfer.dropEffect = 'copy';
  });
  canvas.addEventListener('drop', function (event) {
    event.preventDefault();
    if (state.view !== 'editor') return;
    var data = event.dataTransfer.getData('text/plain');
    var bar = data.indexOf('|');
    if (bar < 0) return;
    var section = data.slice(0, bar);
    var id = data.slice(bar + 1);
    var point = local(event);
    var fraction = surface.toFraction(point[0], point[1]);
    app.beginEdit(null);
    var index = app.addInstance(section, id, fraction[0], fraction[1]);
    app.select(section, id, index);
  });

  canvas.addEventListener('wheel', function (event) {
    event.preventDefault();
    var point = local(event);
    surface.zoom(event.deltaY < 0 ? 1.12 : 1 / 1.12, point[0], point[1]);
  }, { passive: false });

  function toggleHelp(force) {
    var overlay = element('shortcuts');
    overlay.hidden = typeof force === 'boolean' ? !force : !overlay.hidden;
  }

  function removeSelected() {
    var sel = state.selected;
    if (!sel || !app.pointList(sel.section, sel.id)[sel.index]) return;
    app.beginEdit(null);
    app.removeInstance(sel.section, sel.id, sel.index);
    var left = app.pointList(sel.section, sel.id).length;
    state.selected = { section: sel.section, id: sel.id,
                       index: Math.min(sel.index, Math.max(0, left - 1)) };
    app.renderAll();
  }

  document.addEventListener('keydown', function (event) {
    if (document.getElementById('drawing-progress').open) return;
    if (state.view !== 'editor') return;
    if (/^(INPUT|SELECT|TEXTAREA)$/.test(event.target.tagName)) return;
    var mod = event.ctrlKey || event.metaKey;
    if (mod && (event.key === 'z' || event.key === 'Z')) {
      event.preventDefault();
      if (event.shiftKey) app.redo(); else app.undo();
      return;
    }
    if (mod && (event.key === 'y' || event.key === 'Y')) {
      event.preventDefault(); app.redo(); return;
    }
    if (mod && (event.key === 'c' || event.key === 'C')) {
      event.preventDefault(); app.copySelected(); return;
    }
    if (mod && (event.key === 'v' || event.key === 'V')) {
      event.preventDefault(); app.pasteToSelected(); return;
    }
    if (mod) return;
    if (event.key === '?') { event.preventDefault(); toggleHelp(); return; }
    if (event.key === 'Escape') {
      if (!element('shortcuts').hidden) { toggleHelp(false); return; }
      state.selected = null; app.renderAll(); return;
    }
    if (event.key === 'n' || event.key === 'N') {
      event.preventDefault(); app.nextUnplaced(); return;
    }
    if (!state.selected) return;
    if (event.key === 'Delete' || event.key === 'Backspace') {
      event.preventDefault(); removeSelected(); return;
    }
    if (event.key === 'd' || event.key === 'D') {
      event.preventDefault(); app.duplicateSelected(); return;
    }
    var base = parseFloat(element('nudge').value) || 0.001;
    var step = event.shiftKey ? base * 10 : base;
    var deltas = { ArrowLeft: [-step, 0], ArrowRight: [step, 0],
                   ArrowUp: [0, -step], ArrowDown: [0, step] };
    var delta = deltas[event.key];
    if (!delta) return;
    var placed = app.pointList(state.selected.section, state.selected.id)[state.selected.index];
    if (!placed) return;
    event.preventDefault();
    app.beginEdit('nudge');
    app.move(state.selected.section, state.selected.id, state.selected.index,
             placed[0] + delta[0], placed[1] + delta[1]);
    app.renderAll();
  });

  element('surface').addEventListener('change', function (event) {
    app.loadOverlay(Number(event.target.value));
  });
  element('game').addEventListener('change', function (event) {
    if (!event.target.value && state.view !== 'matrix' && state.view !== 'devices') return;
    if (state.payload && app.dirty() &&
        !window.confirm('Discard unsaved changes to ' + app.gameName(state.payload.game_id) + '?')) {
      event.target.value = state.payload.game_id;
      return;
    }
    if (window.LayoutDiagnostics) window.LayoutDiagnostics.releaseAll();
    state.followRuntime = false;
    app.loadBundle(event.target.value);
  });
  element('combine').addEventListener('change', function (event) {
    state.combine = event.target.checked;
    state.selected = null;
    app.renderAll();
  });
  ['search', 'show', 'sort', 'labels', 'kind', 'text-size', 'label-color', 'outline-color', 'outline-width', 'size-circle', 'size-square', 'size-pentagon', 'lamp-background', 'lamp-background-color']
    .forEach(function (id) {
      element(id).addEventListener('input', app.renderAll);
    });

  // Remember the visual preferences per viewer.
  function persist(id) {
    var el = element(id);
    try { var saved = localStorage.getItem('kiki-layout-' + id); } catch (e) { saved = null; }
    if (saved !== null) {
      if (el.type === 'checkbox') el.checked = saved === 'true'; else el.value = saved;
    }
    function savePreference() {
      if (el.validity && !el.validity.valid) return;
      if (el.type === 'number' && (!el.value || !Number.isFinite(Number(el.value)))) return;
      try { localStorage.setItem('kiki-layout-' + id, el.type === 'checkbox' ? String(el.checked) : el.value); }
      catch (e) { app.announce('The browser could not save appearance preferences. They still apply until this tab closes.', 'error'); }
    }
    el.addEventListener('input', savePreference);
    el.addEventListener('change', savePreference);
  }
  ['labels', 'text-size', 'label-color', 'outline-color', 'outline-width', 'size-circle', 'size-square', 'size-pentagon', 'lamp-background', 'lamp-background-color', 'combine'].forEach(persist);
  state.combine = element('combine').checked;
  element('help').addEventListener('click', function () { toggleHelp(); });
  element('shortcuts-close').addEventListener('click', function () { toggleHelp(false); });
  element('shortcuts').addEventListener('click', function (event) {
    if (event.target === element('shortcuts')) toggleHelp(false);
  });
  element('undo').addEventListener('click', app.undo);
  element('redo').addEventListener('click', app.redo);
  element('next-unplaced').addEventListener('click', app.nextUnplaced);
  element('copy').addEventListener('click', app.copySelected);
  element('paste').addEventListener('click', app.pasteToSelected);
  element('save').addEventListener('click', app.save);
  element('revert').addEventListener('click', function () {
    app.beginEdit(null);
    state.working = JSON.parse(state.baseline);
    state.selected = null;
    app.renderAll();
  });
  element('place').addEventListener('click', function () {
    if (!state.selected) return;
    app.beginEdit(null);
    var index = app.addInstance(state.selected.section, state.selected.id, 0.5, 0.5);
    app.select(state.selected.section, state.selected.id, index);
  });
  element('duplicate').addEventListener('click', app.duplicateSelected);
  element('clear').addEventListener('click', removeSelected);
  ['pos-x', 'pos-y'].forEach(function (id) {
    element(id).addEventListener('change', function () {
      if (!state.selected) return;
      var x = parseFloat(element('pos-x').value);
      var y = parseFloat(element('pos-y').value);
      if (isNaN(x) || isNaN(y)) return;
      if (!app.pointList(state.selected.section, state.selected.id)[state.selected.index]) return;
      app.beginEdit('pos');
      app.move(state.selected.section, state.selected.id, state.selected.index, x, y);
      app.renderAll();
    });
  });
  document.querySelectorAll('[data-zoom]').forEach(function (button) {
    button.addEventListener('click', function () {
      var mode = button.dataset.zoom;
      if (mode === 'fit') { surface.fit(); return; }
      var box = canvas.getBoundingClientRect();
      surface.zoom(mode === 'in' ? 1.25 : 1 / 1.25, box.width / 2, box.height / 2);
    });
  });
  window.addEventListener('resize', function () { surface.draw(); });
  window.addEventListener('beforeunload', function (event) {
    if (state.payload && app.dirty()) {
      event.preventDefault();
      event.returnValue = '';
    }
  });

  var baseSelect = app.select;
  app.select = function (section, id, index) {
    state.scrollToSelected = true;
    baseSelect(section, id, index);
  };
})(window.LayoutEditorApp);
