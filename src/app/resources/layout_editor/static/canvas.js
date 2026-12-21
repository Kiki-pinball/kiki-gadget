/* Playfield surface: image, markers, pan/zoom and hit testing.
   Marker colours follow the Gadget Lights view so a layout reads the same in
   both places. */
(function (global) {
  'use strict';

  var KIND_COLOUR = {
    RGB_R: '#ff5b5b', RGB_G: '#5be07a', RGB_B: '#5b9dff', RGB: '#49d6ff',
    FEATURE: '#ffffff', MOTOR: '#ff9a3c', GI: '#ffd23c', FLASHER: '#fff35b',
    DIGITAL: '#9fb4c4', COIL: '#c9b6ff', SERVO: '#7fe9dd', MAGNET: '#ff9ecb'
  };
  var SECTION_COLOUR = {
    lamps: '#efe6f6', switches: '#8fd6ff', drivers: '#c9b6ff',
    servos: '#7fe9dd', motors: '#ff9a3c'
  };
  function markerShape(section, kind) {
    if (section !== 'lamps') return 'square';
    kind = String(kind || '').toUpperCase();
    if (kind === 'GI') return 'pentagon';
    if (kind === 'FLASHER' || kind === 'FLASH' || kind === 'FLASH_LAMP') return 'square';
    return 'circle';
  }

  function colour(section, kind) {
    return KIND_COLOUR[kind] || SECTION_COLOUR[section] || '#efe6f6';
  }

  function Surface(canvas) {
    this.canvas = canvas;
    this.context = canvas.getContext('2d');
    this.image = null;
    this.aspect = 0.55;
    this.view = { scale: 1, x: 0, y: 0 };
    this.markers = [];
    this.selected = null;
    this.hover = null;
    this.labels = 'name';
    this.labelSize = 13;
    this.labelColor = '#f4f8fb';
    this.kindFilter = null;
    this.outlineColor = '#a855f7';
    this.outlineWidth = 2;
    this.shapeSizes = {circle: 1, square: 1, pentagon: 1};
    this.lampBackground = "#000000";
  }

  Surface.prototype.setImage = function (image, aspect) {
    this.image = image;
    if (image) this.aspect = image.width / image.height;
    else if (aspect) this.aspect = aspect;
    this.fit();
  };

  Surface.prototype.base = function () {
    var width = this.canvas.clientWidth || 1;
    var height = this.canvas.clientHeight || 1;
    var w = width;
    var h = w / this.aspect;
    if (h > height) { h = height; w = h * this.aspect; }
    return { x: (width - w) / 2, y: (height - h) / 2, w: w, h: h };
  };

  Surface.prototype.rect = function () {
    var base = this.base();
    var view = this.view;
    return {
      x: base.x + view.x + (base.w - base.w * view.scale) / 2,
      y: base.y + view.y + (base.h - base.h * view.scale) / 2,
      w: base.w * view.scale,
      h: base.h * view.scale
    };
  };

  Surface.prototype.fit = function () {
    this.view = { scale: 1, x: 0, y: 0 };
    this.draw();
  };

  Surface.prototype.zoom = function (factor, originX, originY) {
    var before = this.rect();
    var next = Math.min(14, Math.max(0.4, this.view.scale * factor));
    if (next === this.view.scale) return;
    var fx = (originX - before.x) / before.w;
    var fy = (originY - before.y) / before.h;
    this.view.scale = next;
    var after = this.rect();
    this.view.x += originX - (after.x + fx * after.w);
    this.view.y += originY - (after.y + fy * after.h);
    this.draw();
  };

  Surface.prototype.pan = function (dx, dy) {
    this.view.x += dx;
    this.view.y += dy;
    this.draw();
  };

  Surface.prototype.toFraction = function (px, py) {
    var rect = this.rect();
    return [
      Math.min(1, Math.max(0, (px - rect.x) / rect.w)),
      Math.min(1, Math.max(0, (py - rect.y) / rect.h))
    ];
  };

  Surface.prototype.radius = function (marker) {
    var size = marker ? Number(this.shapeSizes[markerShape(marker.section, marker.kind)]) : 1;
    size = Number.isFinite(size) && size > 0 ? Math.max(0.25, Math.min(4, size)) : 1;
    return 5 * Math.sqrt(this.view.scale) * size;
  };

  Surface.prototype.hit = function (px, py) {
    var rect = this.rect();
    var best = null;
    var bestDistance = Infinity;
    for (var i = this.markers.length - 1; i >= 0; i -= 1) {
      var marker = this.markers[i];
      var dx = px - (rect.x + marker.x * rect.w);
      var dy = py - (rect.y + marker.y * rect.h);
      var distance = dx * dx + dy * dy;
      var reach = this.radius(marker) * (this.isSelected(marker) ? 1.55 : 1) * 1.42 + 6;
      if (distance <= reach * reach && distance <= bestDistance) { bestDistance = distance; best = marker; }
    }
    return best;
  };

  function shape(context, kind, x, y, radius) {
    context.beginPath();
    if (kind === 'square') {
      context.rect(x - radius, y - radius, radius * 2, radius * 2);
    } else if (kind === 'pentagon') {
      for (var vertex = 0; vertex < 5; vertex += 1) {
        var angle = -Math.PI / 2 + vertex * Math.PI * 2 / 5;
        var px = x + Math.cos(angle) * radius * 1.15;
        var py = y + Math.sin(angle) * radius * 1.15;
        if (vertex === 0) context.moveTo(px, py);
        else context.lineTo(px, py);
      }
      context.closePath();
    } else {
      context.arc(x, y, radius, 0, Math.PI * 2);
    }
  }

  function roundRect(context, x, y, w, h, r) {
    context.beginPath();
    context.moveTo(x + r, y);
    context.arcTo(x + w, y, x + w, y + h, r);
    context.arcTo(x + w, y + h, x, y + h, r);
    context.arcTo(x, y + h, x, y, r);
    context.arcTo(x, y, x + w, y, r);
    context.closePath();
  }

  Surface.prototype.label = function (marker) {
    if (this.labels === 'none') return '';
    if (this.labels === 'id') return marker.manual || marker.id;
    if (this.labels === 'address') return marker.address || marker.id;
    return marker.name || marker.manual || marker.id;
  };

  Surface.prototype.isSelected = function (marker) {
    return this.selected && this.selected.section === marker.section &&
      this.selected.id === marker.id;
  };

  Surface.prototype.isHovered = function (marker) {
    return this.hover && this.hover.section === marker.section &&
      this.hover.id === marker.id;
  };

  /* Labels sit on a rounded background pill so they read on any artwork. The
     selected and hovered rows always draw and are tinted; other labels drop
     out where they would overlap one already placed. */
  Surface.prototype.drawLabels = function (context, rect, radius) {
    if (this.labels === 'none') return;
    var self = this;
    var order = this.markers.slice().sort(function (a, b) {
      return priority(b) - priority(a);
    });
    function priority(marker) {
      if (self.isSelected(marker)) return 2;
      if (self.isHovered(marker)) return 1;
      return 0;
    }
    var taken = [];
    var size = Math.max(9, this.labelSize);
    context.font = '600 ' + size + 'px "Segoe UI", system-ui, sans-serif';
    context.textAlign = 'left';
    context.textBaseline = 'middle';
    var padX = Math.round(size * 0.45);
    var padY = Math.round(size * 0.32);
    for (var i = 0; i < order.length; i += 1) {
      var marker = order[i];
      var text = this.label(marker);
      if (!text) continue;
      var rank = priority(marker);
      var width = context.measureText(text).width;
      var boxW = width + padX * 2;
      var boxH = size + padY * 2;
      var cx = rect.x + marker.x * rect.w;
      var cy = rect.y + marker.y * rect.h;
      var left = cx + this.radius(marker) * (this.isSelected(marker) ? 1.55 : 1) + 4;
      var top = cy - boxH / 2;
      var box = { l: left, r: left + boxW, t: top, b: top + boxH };
      var clear = true;
      for (var j = 0; j < taken.length; j += 1) {
        var other = taken[j];
        if (box.l < other.r && box.r > other.l && box.t < other.b && box.b > other.t) {
          clear = false;
          break;
        }
      }
      if (!clear && rank === 0) continue;
      taken.push(box);
      roundRect(context, left, top, boxW, boxH, Math.min(6, boxH / 2));
      context.fillStyle = rank === 2 ? 'rgba(10,40,44,.92)'
        : rank === 1 ? 'rgba(14,20,26,.9)' : 'rgba(10,13,16,.82)';
      context.fill();
      if (rank > 0) {
        context.lineWidth = rank === 2 ? 2 : 1;
        context.strokeStyle = rank === 2 ? '#37e6ec' : 'rgba(120,200,205,.6)';
        context.stroke();
      }
      context.fillStyle = rank === 2 ? '#e9fffb' : this.labelColor;
      context.fillText(text, left + padX, cy + 1);
    }
  };

  Surface.prototype.draw = function () {
    var canvas = this.canvas;
    var ratio = global.devicePixelRatio || 1;
    var width = canvas.clientWidth || 1;
    var height = canvas.clientHeight || 1;
    if (canvas.width !== Math.round(width * ratio)) canvas.width = Math.round(width * ratio);
    if (canvas.height !== Math.round(height * ratio)) canvas.height = Math.round(height * ratio);
    var context = this.context;
    context.setTransform(ratio, 0, 0, ratio, 0, 0);
    context.clearRect(0, 0, width, height);
    var rect = this.rect();
    if (this.image) {
      context.imageSmoothingQuality = 'high';
      context.drawImage(this.image, rect.x, rect.y, rect.w, rect.h);
    } else {
      context.fillStyle = '#1a1f22';
      context.fillRect(rect.x, rect.y, rect.w, rect.h);
      context.strokeStyle = '#2c3238';
      context.strokeRect(rect.x, rect.y, rect.w, rect.h);
    }
    var radius = this.radius();
    var kindFilter = this.kindFilter && this.kindFilter !== 'all' ? this.kindFilter : null;
    for (var i = 0; i < this.markers.length; i += 1) {
      var marker = this.markers[i];
      var x = rect.x + marker.x * rect.w;
      var y = rect.y + marker.y * rect.h;
      var dimmed = kindFilter && marker.kind !== kindFilter;
      var selectedGroup = this.isSelected(marker);
      var exact = selectedGroup && this.selected.index === marker.index;
      var markerRadius = this.radius(marker) * (exact ? 1.55 : 1);
      var fillColour = marker.liveColour || colour(marker.section, marker.kind);
      // A soft glow makes the selected marker unmistakable on busy artwork.
      if (exact) {
        context.save();
        context.shadowColor = 'rgba(55,230,236,.95)';
        context.shadowBlur = radius * 2.2;
      }
      shape(context, markerShape(marker.section, marker.kind), x, y, markerRadius);
      if (marker.live && marker.section === 'lamps' && this.lampBackground !== null) {
        context.fillStyle = /^#[0-9a-f]{6}$/i.test(this.lampBackground) ? this.lampBackground : '#000000';
        context.globalAlpha = 1;
        context.fill();
      }
      context.fillStyle = fillColour;
      context.globalAlpha = (dimmed ? 0.18 : 1) *
        (marker.live ? (marker.known ? marker.level : 0) : 1);
      context.fill();
      if (exact) context.restore();
      context.globalAlpha = 1;
      var outlineWidth = Number(this.outlineWidth);
      context.lineWidth = Number.isFinite(outlineWidth) && outlineWidth > 0
        ? Math.max(0.5, Math.min(6, outlineWidth)) : 2;
      context.strokeStyle = /^#[0-9a-f]{6}$/i.test(this.outlineColor)
        ? this.outlineColor : '#a855f7';
      context.globalAlpha = dimmed ? 0.3 : 1;
      context.stroke();
      context.globalAlpha = 1;
      if (selectedGroup) {
        shape(context, markerShape(marker.section, marker.kind),
          x, y, markerRadius + (exact ? 4 : 3));
        context.lineWidth = exact ? 3 : 1.5;
        context.strokeStyle = exact ? '#37e6ec' : 'rgba(55,230,236,.5)';
        context.stroke();
      }
    }
    this.drawLabels(context, rect, radius);
  };

  global.LayoutSurface = Surface;
  global.LayoutColour = colour;
  global.LayoutMarkerShape = markerShape;
})(window);
