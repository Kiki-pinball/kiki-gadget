'use strict';
(() => {
const $ = id => document.getElementById(id);
const state = {history: [], current: null, recording: false, after: 0, busy: false, stopped: false};
const token = location.pathname.split('/')[1];
const choices = ['scope', 'range', 'metric', 'sort', 'count'];
try {
    const saved = JSON.parse(localStorage.getItem('performance-preferences') || '{}');
    for (const id of choices) if ([...$(id).options].some(o => o.value === saved[id])) $(id).value = saved[id];
} catch {}
const known = value => typeof value === 'number' && Number.isFinite(value);
const percent = n => known(n) ? n.toFixed(1) + '%' : '—';
function bytes(n) {
    if (!known(n)) return '—';
    const units = ['B', 'KiB', 'MiB', 'GiB', 'TiB'];
    let i = 0; while (n >= 1024 && i < units.length - 1) {n /= 1024; ++i;}
    return n.toFixed(i > 1 ? 2 : 0) + ' ' + units[i];
}
function sum(rows, field) {
    if (!rows.length) return 0;
    if (rows.some(p => !known(p[field]))) return null;
    return rows.reduce((n, p) => n + p[field], 0);
}
function selected(sample) {
    const scope = $('scope').value;
    return sample.processes.filter(p => scope === 'system' ||
        (scope === 'session' ? ['gadget', 'vpx'].includes(p.group) :
        scope === 'kiki' ? p.kiki : p.group === scope));
}
function value(sample, field) {
    if ($('scope').value !== 'system') {
        if (field === 'gpu') return null; // Percentages across process engines are not additive.
        return sum(selected(sample), field);
    }
    if (field === 'dedicated') return sum(sample.gpus, field);
    if (field === 'gpu') {
        const values = sample.gpus.map(g => g.busy).filter(known);
        return values.length ? Math.max(...values) : null;
    }
    return sample[field];
}
function row(parent, values) {
    const tr = document.createElement('tr');
    for (const value of values) {const td = document.createElement('td'); td.textContent = value; tr.append(td);}
    parent.append(tr);
}
function processLabel(p) {
    return p.name + (p.kiki ? ' · includes Kiki' : '') + (p.group === 'monitor' ? ' · metrics worker' : '');
}
function render() {
    const s = state.current; if (!s) return;
    const system = $('scope').value === 'system', rows = selected(s);
    $('cpu').textContent = percent(value(s, 'cpu'));
    $('ramTitle').textContent = system ? 'Physical RAM used' : 'RAM · working set';
    $('ram').textContent = bytes(value(s, 'ram')) + (system ? ' / ' + bytes(s.totalRam) : '');
    $('commit').textContent = 'Private commit: ' + bytes(system ? s.commit : sum(rows, 'commit')) +
        (system ? ' / ' + bytes(s.commitLimit) : '');
    if (system) $('commit').textContent = 'System commit: ' + bytes(s.commit) + ' / ' + bytes(s.commitLimit);
    $('vram').textContent = bytes(value(s, 'dedicated')) + (system && s.gpus.length ? ' / ' + bytes(sum(s.gpus, 'capacity')) : '');
    $('shared').textContent = 'Shared GPU memory: ' + bytes(sum(system ? s.gpus : rows, 'shared'));
    const boundaries = {
        system: 'Whole machine. GPU memory capacity is shown per adapter below; shared GPU memory comes from system RAM.',
        vpx: 'All Visual Pinball instances. A loaded Kiki plugin/runtime is included in its VPX host; it is not added again.',
        kiki: 'Host totals for detected Kiki runtimes, not isolated runtime/plugin measurements. Module detection refreshes every five seconds.',
        gadget: 'This Gadget instance and its WebView2 descendants. A locally hosted Kiki runtime is included. Metrics worker is separate.',
        session: 'Visual Pinball + this Gadget and its browser helpers, counted once each. Metrics worker is excluded.',
        monitor: 'Collector overhead only. Browser presentation is accounted for under Gadget.'
    };
    $('boundary').textContent = boundaries[$('scope').value] +
        (!system && !rows.length ? ' No matching processes are running.' : '');
    const gpu = $('gpus'); gpu.replaceChildren();
    if (!s.gpus.length) gpu.textContent = 'No supported graphics adapters were found.';
    for (const g of s.gpus) {
        const box = document.createElement('div'); box.className = 'adapter';
        for (const text of [g.name, 'Dedicated: ' + bytes(g.dedicated) + ' / ' + bytes(g.capacity),
            'Shared: ' + bytes(g.shared) + ' · busiest engine: ' + percent(g.busy)]) {
            const p = document.createElement('p'); p.textContent = text; box.append(p);
        }
        gpu.append(box);
    }
    const cores = $('cores'); cores.replaceChildren();
    if (!s.cores.length) cores.textContent = 'Logical processor counters unavailable or warming up.';
    for (const c of [...s.cores].sort((a,b) => a.id.localeCompare(b.id, undefined, {numeric:true}))) {
        const box = document.createElement('div'); box.className = 'core';
        box.textContent = 'CPU ' + c.id + ' · ' + percent(c.cpu);
        const track = document.createElement('div'); track.className = 'track';
        const fill = document.createElement('div'); fill.className = 'fill';
        fill.style.width = (known(c.cpu) ? c.cpu : 0) + '%'; track.append(fill); box.append(track); cores.append(box);
    }
    $('components').replaceChildren();
    for (const p of s.processes.filter(p => p.group !== 'other' || p.kiki))
        row($('components'), [processLabel(p), p.pid, percent(p.cpu), bytes(p.ram), bytes(p.privateRam),
            bytes(p.commit), bytes(p.dedicated), p.threads, known(p.handles) ? p.handles : '—']);
    $('processes').replaceChildren();
    const sort = $('sort').value;
    for (const p of [...rows].sort((a,b) => (b[sort] ?? -1) - (a[sort] ?? -1) || a.pid - b.pid).slice(0, Number($('count').value)))
        row($('processes'), [processLabel(p), p.pid, percent(p.cpu), bytes(p.ram), percent(p.gpu),
            bytes(p.dedicated), bytes(p.readRate), bytes(p.writeRate)]);
    $('footer').textContent = 'Sample: ' + new Date(s.timestamp).toLocaleTimeString() +
        ' · collection took ' + s.collectionMs.toFixed(0) + ' ms · 1-second target · 5-minute history';
    draw();
}
function draw() {
    const canvas = $('chart'), width = canvas.clientWidth, height = 180, ratio = devicePixelRatio || 1;
    canvas.width = Math.round(width * ratio); canvas.height = height * ratio;
    const ctx = canvas.getContext('2d'); ctx.scale(ratio, ratio);
    const style = getComputedStyle(document.documentElement), field = $('metric').value;
    const format = ['cpu', 'gpu'].includes(field) ? percent : bytes;
    const end = state.current?.timestamp || Date.now(), start = end - Number($('range').value) * 1000;
    const samples = state.history.filter(s => s.timestamp >= start);
    const values = samples.map(s => ({x:s.timestamp, y:value(s, field)}));
    const valid = values.filter(p => known(p.y));
    const max = ['cpu', 'gpu'].includes(field) ? 100 : Math.max(1, ...valid.map(p => p.y)) * 1.1;
    const left = Math.min(88, width / 3), right = width - 10, top = 14, bottom = 150;
    ctx.font = '12px Segoe UI'; ctx.fillStyle = style.getPropertyValue('--muted');
    ctx.strokeStyle = style.getPropertyValue('--border'); ctx.lineWidth = 1;
    for (let i = 0; i < 3; ++i) {
        const y = top + (bottom - top) * i / 2;
        ctx.fillText(format(max * (1-i/2)), 0, y + 4);
        ctx.beginPath();ctx.moveTo(left,y);ctx.lineTo(right,y);ctx.stroke();
    }
    ctx.fillText('-' + $('range').value + ' s', left, 174);
    ctx.textAlign = 'right';ctx.fillText('Now', right, 174);ctx.textAlign = 'left';
    ctx.strokeStyle = style.getPropertyValue('--accent');ctx.lineWidth = 2;ctx.beginPath();
    let open = false, previous = 0;
    for (const p of values) {
        if (!known(p.y)) {open = false; continue;}
        const x = left + (p.x-start)/(end-start)*(right-left), y = bottom-p.y/max*(bottom-top);
        if (!open || p.x-previous > 3500) ctx.moveTo(x,y); else ctx.lineTo(x,y);
        open = true;previous = p.x;
    }
    ctx.stroke();
    const text = valid.length ? 'Current ' + format(valid.at(-1).y) + ' · peak ' + format(Math.max(...valid.map(p=>p.y))) :
        field === 'gpu' && $('scope').value !== 'system' ? 'See per-process GPU % below; engine percentages cannot be added.' : 'Waiting for measurements';
    $('chartSummary').textContent = text;canvas.setAttribute('aria-label', $('metric').selectedOptions[0].textContent + ' history. ' + text);
}
function accept(data) {
    state.current = data.current;state.recording = data.recording;
    const combined = new Map(state.history.map(s => [s.tick,s]));
    for (const s of data.history) combined.set(s.tick,s);
    state.history = [...combined.values()].sort((a,b)=>a.tick-b.tick).slice(-300);
    if (state.current) state.after = state.current.tick;
    $('record').textContent = state.recording ? 'Stop recording' : 'Start recording';
    $('mark').disabled = !state.recording;
    $('recording').textContent = data.recordingPath ?
        (state.recording ? 'Recording continues while this window is closed, until Gadget exits (100 MiB limit): ' : 'Recording saved: ') + data.recordingPath : '';
    $('error').textContent = data.error || '';
    $('status').textContent = 'Live · separate metrics worker';
    render();
}
async function poll() {
    if (state.busy || document.hidden || state.stopped) return;
    state.busy = true;
    try {
        const response = await fetch('snapshot?after=' + state.after, {signal:AbortSignal.timeout(6000)});
        if (!response.ok) throw new Error('HTTP ' + response.status);
        accept(await response.json());
    } catch {
        $('status').textContent = 'Disconnected · displayed values are stale';
    } finally {state.busy = false;}
}
for (const id of choices) $(id).addEventListener('change', () => {
    try {localStorage.setItem('performance-preferences',JSON.stringify(Object.fromEntries(choices.map(id=>[id,$(id).value]))));} catch {}
    render();
});
async function command(route) {
    $('record').disabled = $('mark').disabled = true;
    try {
        const response = await fetch(route,{method:'POST',headers:{'X-Kiki-Metrics':token},signal:AbortSignal.timeout(6000)});
        if (!response.ok) throw new Error(await response.text());
        accept(await response.json());
        if (route === 'mark') $('status').textContent = 'Event marker recorded · ' + new Date().toLocaleTimeString();
    } catch(e) {$('error').textContent = 'Action failed: ' + e.message;}
    finally {$('record').disabled=false;$('mark').disabled=!state.recording;}
}
$('record').addEventListener('click',()=>command(state.recording?'record/stop':'record/start'));
$('mark').addEventListener('click',()=>command('mark'));
new ResizeObserver(draw).observe($('chart'));
document.addEventListener('visibilitychange',()=>{if(!document.hidden)poll();});
window.addEventListener('pagehide',()=>{state.stopped=true;});
setInterval(poll,1000);poll();
})();
