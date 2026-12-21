/* Device list, section toggles and the selected-device inspector. */
(function (global) {
  'use strict';

  function naturalCompare(a, b) {
    return String(a).localeCompare(String(b), undefined,
                                   { numeric: true, sensitivity: 'base' });
  }

  /* One list row per selectable device in a section, honouring the
     combine-RGB toggle (the R row stands in for its trio). */
  function rowsFor(app, section) {
    var inventory = (app.state.payload.inventory[section] || []).slice();
    var combined = section === 'lamps' && app.combinedLamps();
    var rows = [];
    inventory.forEach(function (row) {
      if (combined && app.hiddenComponent(section, row.id)) return;
      var trio = combined && app.state.triplets.byRep[row.id];
      rows.push({
        section: section, id: row.id,
        name: trio ? app.state.triplets.byRep[row.id].base : (row.name || row.id),
        manual: row.manual || row.id, address: row.address || '',
        kind: trio ? 'RGB' : (row.kind || ''), slot: row.slot, index: row.index
      });
    });
    var placed = app.positions(section);
    Object.keys(placed).forEach(function (id) {
      if (combined && app.hiddenComponent(section, id)) return;
      if (!rows.some(function (r) { return r.id === id; }))
        rows.push({ section: section, id: id, name: '(not in inventory)',
                    manual: id, address: id, kind: '' });
    });
    return rows;
  }

  function sortKey(app, row) {
    var mode = app.element('sort').value;
    if (mode === 'id') return row.id;
    if (mode === 'address') return row.address || '~';
    return (row.name || row.id);
  }

  /* Every visible-section row in the order the list shows, before the search,
     show and kind filters. Used by the list and by "next unplaced". */
  function orderedRows(app) {
    var all = [];
    app.SECTIONS.forEach(function (section) {
      if (!app.state.visible[section]) return;
      var rows = rowsFor(app, section);
      rows.sort(function (a, b) {
        return naturalCompare(sortKey(app, a), sortKey(app, b));
      });
      all = all.concat(rows);
    });
    return all;
  }

  function renderSections(app) {
    var host = app.element('sections');
    host.textContent = '';
    app.SECTIONS.forEach(function (section) {
      var rows = rowsFor(app, section);
      var placed = 0;
      rows.forEach(function (r) { if (app.isPlaced(section, r.id)) placed += 1; });
      if (!rows.length) return;
      var button = document.createElement('button');
      button.type = 'button';
      button.textContent = section + ' (' + placed + '/' + rows.length + ')';
      button.setAttribute('aria-pressed', String(app.state.visible[section]));
      button.addEventListener('click', function () {
        app.state.visible[section] = !app.state.visible[section];
        app.renderAll();
      });
      host.appendChild(button);
    });
  }

  function populateKinds(app) {
    var select = app.element('kind');
    if (!select) return;
    var wanted = ['all'].concat(app.kinds());
    var current = [].map.call(select.options, function (o) { return o.value; });
    if (current.join('|') === wanted.join('|')) return;
    var chosen = select.value;
    select.textContent = '';
    wanted.forEach(function (kind) {
      var option = document.createElement('option');
      option.value = kind;
      option.textContent = kind === 'all' ? 'All kinds' : kind;
      select.appendChild(option);
    });
    select.value = wanted.indexOf(chosen) >= 0 ? chosen : 'all';
  }

  function renderDevices(app) {
    var host = app.element('devices');
    var needle = app.element('search').value.trim().toLowerCase();
    var show = app.element('show').value;    // all | placed | unplaced
    var kind = app.element('kind').value;    // all | <kind>
    host.textContent = '';
    var total = 0, shown = 0;
    orderedRows(app).forEach(function (row) {
      total += 1;
      var count = app.pointList(row.section, row.id).length;
      var placed = count > 0;
      if (show === 'placed' && !placed) return;
      if (show === 'unplaced' && placed) return;
      if (kind !== 'all' && row.kind !== kind) return;
      var haystack = (row.manual + ' ' + row.address + ' ' + row.name).toLowerCase();
      if (needle && haystack.indexOf(needle) < 0) return;
      shown += 1;
      host.appendChild(deviceRow(app, row, placed, count));
    });
    app.element('counts').textContent = shown + ' of ' + total + ' devices shown';
  }

  function deviceRow(app, row, placed, count) {
    var item = document.createElement('li');
    item.className = placed ? '' : 'unplaced';
    item.draggable = app.state.view === 'editor';
    item.dataset.section = row.section;
    item.dataset.id = row.id;
    var swatch = document.createElement('span');
    swatch.className = 'swatch ' + window.LayoutMarkerShape(row.section, row.kind);
    swatch.style.background = window.LayoutColour(row.section, row.kind);
    var who = document.createElement('span');
    who.className = 'who';
    who.innerHTML = '<span class="name"></span><span class="where"></span>';
    who.querySelector('.name').textContent = row.name || row.manual || row.id;
    who.querySelector('.where').textContent =
      row.section.slice(0, -1) + ' ' + (row.manual || row.id) +
      (row.address ? ' · ' + row.address : '');
    var status = document.createElement('span');
    status.className = 'state';
    status.textContent = placed ? (count > 1 ? count + ' placed' : 'placed') : 'unplaced';
    if (app.state.view !== 'editor' && window.LayoutViews) {
      var value = window.LayoutViews.value(row.section, row);
      status.textContent = value ? String(value.value) + (placed ? '' : ' · unplaced') : 'unknown';
      if (app.state.view === 'replay') {
        var a = window.LayoutViews.value(row.section, row, 'a');
        var b = window.LayoutViews.value(row.section, row, 'b');
        status.textContent = 'A: ' + (a ? a.value : '?') + ' · B: ' + (b ? b.value : '?');
      }
    }
    item.append(swatch, who, status);
    var chosen = app.state.selected;
    if (chosen && chosen.section === row.section && chosen.id === row.id) {
      item.setAttribute('aria-selected', 'true');
      if (app.state.scrollToSelected) {
        window.requestAnimationFrame(function () {
          item.scrollIntoView({ block: 'nearest' });
        });
      }
    }
    item.addEventListener('click', function () {
      app.select(row.section, row.id, 0);
    });
    return item;
  }

  function renderInspector(app) {
    var chosen = app.state.selected;
    var facts = app.element('selected-facts');
    facts.textContent = '';
    app.element('pos-x').value = '';
    app.element('pos-y').value = '';
    if (!chosen) {
      app.element('selected-name').textContent = 'No device selected';
      ['place', 'duplicate', 'clear'].forEach(function (id) {
        app.element(id).disabled = true;
      });
      return;
    }
    var row = app.meta(chosen.section, chosen.id);
    var trio = chosen.section === 'lamps' && app.combinedLamps() &&
      app.state.triplets.byRep[chosen.id];
    var points = app.pointList(chosen.section, chosen.id);
    var here = points[chosen.index];
    app.element('selected-name').textContent =
      (trio ? app.state.triplets.byRep[chosen.id].base : (row.name || chosen.id));
    [['Section', chosen.section],
     ['Manual ID', trio ? (app.state.triplets.byRep[chosen.id].R.manual + '/' +
        app.state.triplets.byRep[chosen.id].G.manual + '/' +
        app.state.triplets.byRep[chosen.id].B.manual) : (row.manual || chosen.id)],
     ['Address', row.address || chosen.id],
     ['Kind', trio ? 'RGB (combined)' : (row.kind || '—')],
     ['Placed', points.length ? (points.length + (points.length > 1
        ? ' spots · #' + (chosen.index + 1) : ' spot')) : 'not placed'],
     ['Position', here ? here[0] + ', ' + here[1] : 'not placed']]
      .forEach(function (pair) {
        var term = document.createElement('dt');
        term.textContent = pair[0];
        var value = document.createElement('dd');
        value.textContent = pair[1];
        facts.append(term, value);
      });
    if (chosen.section === 'lamps' && window.LayoutViews) {
      var add = function (label, text, color) {
        var term = document.createElement('dt'); term.textContent = label;
        var value = document.createElement('dd');
        if (color) {
          var swatch = document.createElement('span'); swatch.className = 'lamp-color-swatch';
          swatch.style.backgroundColor = color; swatch.setAttribute('aria-hidden', 'true'); value.appendChild(swatch);
        }
        value.appendChild(document.createTextNode(text)); facts.append(term, value);
      };
      var sides = app.state.view === 'replay' ? ['a', 'b'] : [undefined];
      var description = window.LayoutViews.describe(chosen.section, row, sides[0]);
      add('Control type', description.type);
      if (app.state.view === 'editor') add('State', 'No live values in Playfield Editor');
      else sides.forEach(function (side) {
        var lamp = window.LayoutViews.describe(chosen.section, row, side);
        var prefix = side ? side.toUpperCase() + ' ' : '';
        add(prefix + 'state', lamp.state);
        if (lamp.known) {
          add(prefix + 'value', lamp.raw);
          add(prefix + 'color', lamp.hex + ' · RGB(' + lamp.rgb.join(', ') + ')', lamp.hex);
        } else add(prefix + 'color', 'Unavailable');
      });
      add('Color meaning', description.source);
    }
    if (here) {
      app.element('pos-x').value = here[0];
      app.element('pos-y').value = here[1];
    }
    app.element('place').disabled = false;
    app.element('duplicate').disabled = !here;
    app.element('clear').disabled = !here;
  }

  global.LayoutPanels = {
    orderedRows: orderedRows,
    render: function (app) {
      populateKinds(app);
      renderSections(app);
      renderDevices(app);
      renderInspector(app);
      app.state.scrollToSelected = false;
    }
  };
})(window);
