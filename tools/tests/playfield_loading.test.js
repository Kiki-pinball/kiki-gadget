// Run with node --test tools/tests/playfield_loading.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const vm = require('node:vm');
const fs = require('node:fs');
const path = require('node:path');
const tick = () => new Promise(resolve => setImmediate(resolve));

function viewer(query = '?view=lights&game=AEROSMITH_LE') {
  const elements = new Map(), images = [], requests = [];
  const storage = new Map();
  function el(id) {
    if (!elements.has(id)) elements.set(id, {
      value: '', open: false, hidden: false, closest() { return this; },
      options: [], set textContent(text) { this.text = text; this.options = []; },
      get textContent() { return this.text; },
      addEventListener() {}, append() {}, appendChild(option) { this.options.push(option); },
      showModal() { assert.equal(this.open, false); this.open = true; },
      close() { this.open = false; }
    });
    return elements.get(id);
  }
  const world = {
    URL, URLSearchParams, history: {replaceState() {}},
    location: new URL('http://localhost/' + query),
    localStorage: {getItem: key => storage.get(key), setItem: (key, value) => storage.set(key, value)},
    document: {readyState:'loading', addEventListener(name, fn) {
      if (name === 'DOMContentLoaded') world.start = fn;
    }, querySelectorAll:()=>[],
      querySelector:el, createElement:()=>({}), getElementById:el},
    performance: {now:()=>world.time}, time:0,
    LayoutPanels: {render() {}}, LayoutSurface: class { draw() {} setImage() {} },
    Image: class { constructor() { images.push(this); } },
    addEventListener() {}, setInterval(fn) { world.poll = fn; },
    fetch(url) {
      if (url.startsWith('/api/view-action')) return Promise.resolve({ok:true});
      if (url.startsWith('/api/view-state'))
        return Promise.resolve({ok:true, text:()=>JSON.stringify(world.frame)});
      return new Promise(resolve=>requests.push({url, reply(body, ok=true) {
        resolve({ok, json:()=>Promise.resolve(body)});
      }}));
    }
  };
  world.window = world;
  for (const file of ['editor.js','views.js']) {
    const source = fs.readFileSync(path.join(__dirname,'../../src/app/resources/layout_editor/static',file),'utf8');
    vm.runInNewContext(source, world, {filename:file});
  }
  return {world, storage, app:world.LayoutEditorApp, requests, images, el, dialog:el('drawing-progress')};
}
const bundle = (game_id, artwork=false) => ({game_id,inventory:{lamps:[]},
  overlays:[{label:'Main',image:'playfield.png',manual_drawing:true,artwork,devices:{}}]});

test('wait for verified drawing and image decode, keep edits, skip cached work', async () => {
  const {app,requests,dialog,images} = viewer();
  const load = app.loadBundle('AEROSMITH_LE');
  requests.shift().reply(bundle('AEROSMITH_LE'));
  await load;
  assert.equal(dialog.open,true);
  assert.match(requests[0].url,/^\/api\/diagram/);
  app.state.history.push('edit');
  requests.shift().reply({});
  await tick();
  requests.shift().reply(bundle('AEROSMITH_LE',true));
  await tick();
  assert.equal(dialog.open,true);
  images.shift().onload();
  assert.equal(dialog.open,false);
  assert.equal(app.state.history[0],'edit');
  app.loadOverlay(0);
  assert.equal(dialog.open,false);
  assert.equal(requests.length,0);
});

test('a cached Aerosmith main drawing can acquire only the missing upper view without losing edits', async () => {
  const v = viewer();
  function panels(ready) {
    const data = bundle('AEROSMITH_LE', true);
    data.overlays.push({label:'Upper playfield',image:'upper.png',manual_drawing:true,
      artwork:ready,devices:{switches:{'8-SW-7':[0.56,0.76]}}});
    return data;
  }
  const load = v.app.loadBundle('AEROSMITH_LE');
  v.requests.shift().reply(panels(false));
  await load;
  v.images.shift().onload();
  assert.equal(v.requests.length,0);
  v.app.state.working[0].switches = {'8-SW-27':[[0.03,0.95]]};
  v.app.loadOverlay(1);
  assert.equal(v.requests[0].url,'/api/diagram?game=AEROSMITH_LE');
  v.requests.shift().reply({});
  await tick();
  v.requests.shift().reply(panels(true));
  await tick();
  const upper = v.images.shift();
  assert.match(upper.src,/overlay=1/);
  upper.onload();
  assert.equal(v.app.state.overlay,1);
  assert.equal(v.app.state.working[0].switches['8-SW-27'][0][0],0.03);
  assert.equal(v.app.state.working[1].switches['8-SW-7'][0][0],0.56);
  v.app.loadOverlay(0);
  v.app.loadOverlay(1);
  assert.equal(v.requests.length,0);
});

test('surface errors and retry without trapping the player', async () => {
  const {app,requests,dialog,el,images} = viewer();
  const load = app.loadBundle('AEROSMITH_LE');
  requests.shift().reply(bundle('AEROSMITH_LE'));
  await load;
  requests.shift().reply({error:'Verification failed'}, false);
  await tick();
  assert.equal(dialog.open,false);
  assert.equal(el('banner').textContent,'Verification failed');
  el('retry-drawing').onclick();
  assert.equal(dialog.open,true);
  requests.shift().reply({});
  await tick();
  requests.shift().reply(bundle('AEROSMITH_LE',true));
  await tick();
  images.shift().onerror();
  assert.equal(dialog.open,false);
  assert.equal(el('retry-drawing').hidden,false);
});

test('late manual completion cannot close the next game dialog', async () => {
  const {app,requests,dialog} = viewer();
  let load = app.loadBundle('ONE');
  requests.shift().reply(bundle('ONE'));
  await load;
  dialog.close();
  const stale = requests.shift();
  load = app.loadBundle('TWO');
  requests.shift().reply(bundle('TWO'));
  await load;
  stale.reply({error:'Old failure'},false);
  await tick();
  assert.equal(dialog.open,true);
  assert.equal(app.state.gameId,'TWO');
});

test('brief invalid lamp sample recovers, sustained failures and new sessions show immediately at expiry or change', async () => {
  const {app, world} = viewer();
  async function sample(time, connected, token='A') {
    world.time = time;
    world.frame = {profile:'AEROSMITH_LE/1.16.0',connected, inventory:{token},
      status:connected?'Running':'invalid state'};
    world.poll();
    await tick();
    return app.state.frame.connected;
  }
  assert.equal(await sample(0,true),true);
  assert.equal(await sample(100,false),true);
  assert.equal(await sample(200,true),true);
  assert.equal(await sample(300,false),true);
  assert.equal(await sample(501,false),false);
  assert.equal(await sample(600,true),true);
  assert.equal(await sample(700,false,'B'),false);
});

test('matrix keeps 84 switches through brief invalid samples and renders recovery and expiry', async () => {
  const {app, world, el} = viewer();
  world.LayoutDiagnostics = {active:()=>true, playfield:()=>false, refresh() {}, releaseAll() {}};
  app.state.gameId = 'DUNGEONS_AND_DRAGONS_LE';
  world.LayoutViews.mode('matrix');
  async function sample(time, connected, token='1', status='invalid state', profile=app.state.gameId + '/1.11.0') {
    world.time = time;
    const rows = connected ? Array.from({length:84}, (_, i)=>({id:String(i+1), visible:time >= 200})) : [];
    world.frame = {profile, connected, status:connected?'Running':status,
      switchControl:{token, view:'matrix', gameId:app.state.gameId, connected, rows}};
    world.poll();
    await tick();
    return app.state.frame.switchControl.rows;
  }
  const first = await sample(0,true);
  assert.equal(first.length,84);
  assert.equal((await sample(100,false)).length,84);
  assert.equal(app.state.frame.switchControl.rows,first);
  assert.match(el('view-status').textContent,/^Live/);
  assert.equal((await sample(200,true))[0].visible,true);
  await sample(300,true); // Identical live frames still refresh the deadline.
  assert.equal((await sample(550,false)).length,84);
  assert.equal((await sample(600,false)).length,0);
  assert.equal(el('view-status').textContent,'invalid state');
  await sample(700,true);
  assert.equal((await sample(800,false,'2')).length,0);
  await sample(900,true);
  assert.equal((await sample(1000,false,'1','Disconnected')).length,0);
  await sample(1100,true);
  assert.equal((await sample(1200,false,'1','invalid state','OTHER/1.0')).length,0);
  await sample(1300,true);
  assert.equal((await sample(1400,false,'')).length,0);
});

for (const view of ['switches','mechanisms','devices']) {
  test(view + ' retains only short gaps in the same live session', async () => {
    const {app, world} = viewer();
    world.LayoutViews.mode(view);
    async function sample(time, connected, token='1') {
      world.time = time;
      world.frame = {profile:'GAME/1', connected, status:connected?'Running':'invalid state',
        inventory:{view, gameId:'GAME', token, connected, rows:connected?[{id:'1'}]:[]}};
      world.poll();
      await tick();
      return app.state.frame;
    }
    const live = await sample(0,true);
    assert.equal(await sample(100,false),live);
    assert.equal((await sample(300,false)).connected,false);
    await sample(400,true);
    assert.equal((await sample(500,false,'2')).connected,false);
  });
}

test('replay keeps advancing through live device errors', async () => {
  const {app, world, el} = viewer();
  el('replay-commands').querySelector = () => null;
  el('replay-runtime').options = [{},{},{}];
  world.LayoutViews.mode('replay');
  for (const time of [0,100]) {
    world.time = time;
    world.frame = {profile:'GAME/1', connected:time===0, status:time?'invalid state':'Running',
      inventory:{token:'1'}, replay:{offset:time}};
    world.poll();
    await tick();
    assert.equal(app.state.frame.replay.offset,time);
  }
});

test('dedicated live views follow a new game and release held controls', () => {
  const {world, app, el, requests} = viewer('?view=matrix&game=FIRST_LE&fixed=1&follow=1');
  app.state.session = {bundles:[]};
  el('game').options = [];
  let released = 0;
  world.LayoutDiagnostics = {active:()=>true, playfield:()=>false, refresh() {}, releaseAll() { released++; }};
  assert.equal(app.loadRuntimeGame('FIRST_LE/1.0'), false);
  assert.equal(app.loadRuntimeGame('SECOND_PRO/2.0'), true);
  assert.equal(app.state.gameId, 'SECOND_PRO');
  assert.equal(released, 1);
  assert.equal(requests.length, 0);
  assert.equal(app.loadRuntimeGame('SECOND_PRO/2.1'), false);
  for (const view of ['editor','replay']) {
    app.state.view = view;
    assert.equal(app.loadRuntimeGame('THIRD/1'), false);
  }
  app.state.view = 'lights';
  assert.equal(app.loadRuntimeGame('THIRD/1'), true);
  assert.match(el('banner').textContent, /No playfield.*Third/);
  assert.deepEqual(el('game').options.map(o => o.textContent), ['Third']);
  assert.equal(requests.length, 0);
  app.state.followRuntime = false;
  assert.equal(app.loadRuntimeGame('FIRST_LE/1'), false);
  assert.equal(app.state.gameId, 'THIRD');
});

test('an explicitly selected diagnostic model stays pinned', () => {
  const {app} = viewer('?view=devices&game=PLAYER_CHOICE&fixed=1');
  app.state.session = {bundles:[]};
  assert.equal(app.loadRuntimeGame('OTHER/1.0'), false);
  assert.equal(app.state.gameId, 'PLAYER_CHOICE');
});

const choices = [
  {game_id:'DEADPOOL_PRO', title:'Deadpool', edition:'Pro', main_artwork:true},
  {game_id:'STALE', main_artwork:false, manual_drawing:false},
  {game_id:'JAWS_LE', title:'JAWS', edition:'LE', main_artwork:true},
  {game_id:'DEADPOOL_LE', title:'Deadpool', edition:'LE', main_artwork:false, manual_drawing:true},
  {game_id:'DEADPOOL_LE', title:'Deadpool', edition:'LE', main_artwork:false, manual_drawing:true},
  {game_id:'AEROSMITH_LE', title:'Aerosmith', edition:'LE', main_artwork:true, missing_artwork:['upper.png']}
];

async function open(v, entries=choices) {
  v.world.start();
  const session = v.requests.shift();
  assert.equal(session.url,'/api/session');
  session.reply({bundles:entries.map(entry => ({...entry}))});
  await tick();
}

test('offline opening keeps exact model across releases, cleans and deduplicates both menus', async () => {
  for (const version of ['0.0.1','1.16.0','99.0.1']) {
    const v = viewer('?window=tools&view=lights&profile=DEADPOOL_LE/' + version);
    await open(v);
    assert.deepEqual(v.el('game').options.map(o => o.textContent), ['Aerosmith LE','Deadpool LE','Deadpool Pro','JAWS LE']);
    assert.equal(v.requests[0].url,'/api/bundle?game=DEADPOOL_LE');
    const item = bundle('DEADPOOL_LE',true);
    item.overlays[0].label = 'Main playfield';
    item.overlays.push({label:'Upper playfield',image:'upper.png',devices:{}});
    v.requests.shift().reply(item);
    await tick();
    assert.deepEqual(v.el('surface').options.map(o => o.textContent), ['Main playfield','Upper playfield']);
    assert.equal(v.requests.length,0);
    assert.equal(v.storage.size,0);
    v.images.shift().onload();
    assert.equal(v.storage.get('kiki-last-playfield'),'DEADPOOL_LE');
  }
});

test('corrupt firmware automatically tries the verified manual once, then offers retry on the grid', async () => {
  const v = viewer();
  const load = v.app.loadBundle('DEADPOOL_LE');
  v.requests.shift().reply(bundle('DEADPOOL_LE',true));
  await load;
  v.images.shift().onerror();
  assert.equal(v.requests[0].url,'/api/diagram?game=DEADPOOL_LE');
  v.requests.shift().reply({});
  await tick();
  v.requests.shift().reply(bundle('DEADPOOL_LE',true));
  await tick();
  const manual = v.images.shift();
  assert.match(manual.src,/manual=1/);
  manual.onerror();
  await tick();
  assert.equal(v.requests.length,0);
  assert.equal(v.el('retry-drawing').hidden,false);
  assert.equal(v.app.state.gameId,'DEADPOOL_LE');
  assert.equal(v.storage.size,0);
});

test('opening prefers the last decoded local game, then sorted ready games without second downloads', async () => {
  const v = viewer('?window=tools&view=lights&game=DEADPOOL_LE');
  v.storage.set('kiki-last-playfield','JAWS_LE');
  await open(v);
  v.requests.shift().reply(bundle('DEADPOOL_LE'));
  await tick();
  assert.equal(v.el('drawing-game').textContent,'Deadpool LE');
  v.requests.shift().reply({error:'Offline'},false);
  await tick();
  assert.equal(v.el('game').value,'JAWS_LE');
  v.requests.shift().reply(bundle('JAWS_LE',true));
  await tick();
  v.images.shift().onerror();
  assert.equal(v.requests[0].url,'/api/bundle?game=AEROSMITH_LE');
  assert.equal(v.el('game').value,'AEROSMITH_LE');
  assert.equal(v.storage.get('kiki-last-playfield'),'JAWS_LE');
});

test('choosing a game cancels automatic substitution and ignores stale decodes', async () => {
  const v = viewer('?window=tools&view=lights&game=UNKNOWN');
  await open(v);
  v.requests.shift().reply(bundle('AEROSMITH_LE',true));
  await tick();
  const previous = v.images.shift();
  v.app.loadBundle('DEADPOOL_PRO');
  v.requests.shift().reply(bundle('DEADPOOL_PRO'));
  await tick();
  previous.onload();
  assert.equal(v.dialog.open,true);
  v.requests.shift().reply({error:'Offline'},false);
  await tick();
  assert.equal(v.requests.length,0);
  assert.equal(v.storage.size,0);
  assert.equal(v.el('game').value,'DEADPOOL_PRO');
  assert.equal(v.el('retry-drawing').hidden,false);
});

test('only one preparable model opens on demand, empty menus give a next step', async () => {
  const v = viewer('?window=tools&view=lights');
  await open(v, choices.map(item=>({...item,main_artwork:false,manual_drawing:true})));
  assert.equal(v.requests.length,1);
  assert.equal(v.requests.shift().url,'/api/bundle?game=AEROSMITH_LE');
  const empty = viewer('?window=tools&view=lights');
  await open(empty,[]);
  assert.match(empty.el('banner').textContent,/Add a supported game/);
  assert.equal(empty.requests.length,0);
});

test('manual retry confirms the chosen game after decode and retains both surfaces and edits', async () => {
  const v = viewer('?window=tools&view=lights&game=DEADPOOL_LE');
  await open(v, [{...choices[3],missing_artwork:['playfield.png','upper.png']}]);
  const two = artwork => {
    const data = bundle('DEADPOOL_LE', artwork);
    data.overlays.push({image:'upper.png', label:'Upper playfield', artwork:true, devices:{}});
    return data;
  };
  v.requests.shift().reply(two(false));
  await tick();
  const option = v.app.state.session.bundles[0];
  v.requests.shift().reply({error:'Offline'},false);
  await tick();
  assert.equal(option.main_artwork,false);
  v.app.state.working[0].switches = {11:[[0.2,0.3]]};
  v.el('retry-drawing').onclick();
  v.requests.shift().reply({});
  await tick();
  v.requests.shift().reply(two(true));
  await tick();
  const image = v.images.shift();
  assert.equal(option.main_artwork,false);
  image.onload();
  assert.equal(option.main_artwork,true);
  assert.equal(option.missing_artwork.join(','),'upper.png');
  assert.equal(v.app.dirty(),true);
  v.app.loadOverlay(1);
  v.images.shift().onload();
  v.app.loadOverlay(0);
  assert.match(v.images.shift().src,/manual=1/);
  assert.equal(v.requests.length,0);
});

test('a late drawing cannot overwrite another surface or reopen its progress dialog', async () => {
  const v = viewer();
  const data = bundle('ONE');
  data.overlays.push({image:'upper.png',artwork:true,devices:{}});
  const loaded = v.app.loadBundle('ONE');
  v.requests.shift().reply(data);
  await loaded;
  v.dialog.close();
  v.app.loadOverlay(1);
  const upper = v.images.shift();
  upper.onload();
  v.requests.shift().reply({});
  await tick();
  v.requests.shift().reply(bundle('ONE',true));
  await tick();
  assert.equal(v.app.state.overlay,1);
  assert.equal(v.app.surface.image,upper);
  assert.equal(v.images.length,0);
  assert.equal(v.dialog.open,false);
  assert.equal(v.storage.size,0);
});

test('a bad local-only candidate can still fall back to one preparable game', async () => {
  const v = viewer('?window=tools&view=lights');
  await open(v, [choices[0],choices[3]]);
  const corrupt = bundle('DEADPOOL_PRO',true);
  corrupt.overlays[0].manual_drawing = false;
  v.requests.shift().reply(corrupt);
  await tick();
  v.images.shift().onerror();
  assert.equal(v.requests[0].url,'/api/bundle?game=DEADPOOL_LE');
  v.requests.shift().reply(bundle('DEADPOOL_LE'));
  await tick();
  assert.equal(v.requests.shift().url,'/api/diagram?game=DEADPOOL_LE');
});

test('combine the three channels on the same board only when each color is unique', async () => {
  const v = viewer();
  const data = bundle('ONE',true);
  const lights = slot => ['RED','GRN','BLU'].map(color=>({
    slot, name:'Orbit-' + color, id:slot + color, kind:'RGB_' + color[0]
  }));
  data.inventory.lamps = [...lights(8),...lights(9),...lights(10),{...lights(10)[0],id:'extra'}];
  const loaded = v.app.loadBundle('ONE');
  v.requests.shift().reply(data);
  await loaded;
  const groups = v.app.state.triplets;
  assert.equal(groups.repOf['8GRN'],'8RED');
  assert.equal(groups.repOf['9BLU'],'9RED');
  assert.equal(groups.repOf['10BLU'],undefined);
});

test('a servo placed in the driver map uses its own telemetry across revisions', () => {
  const {app,world} = viewer();
  const coil = {id:'8-DR-1',manual:'1',address:'8-DR-1',kind:'COIL'};
  const servo = {id:'9-STP-0',manual:'1',address:'9-STP-0',kind:'SERVO'};
  app.state.payload = {game_id:'JURASSIC_PARK_LE',inventory:{drivers:[coil,servo]}};
  const frame = app.state.frame = {profile:'JURASSIC_PARK_LE/1.0',connected:true,
    devices:{drivers:[{id:'1',address:coil.address,active:false}],
      servos:[{id:'1',address:servo.address,active:true}]}};
  const value = row => world.LayoutViews.value('drivers',row);
  assert.equal(value(servo).active,true);
  assert.equal(value(coil).active,false);
  frame.profile = 'JURASSIC_PARK_LE/99.99';
  assert.equal(value(servo).active,true);
  frame.profile = 'JURASSIC_PARK_PRO/99.99';
  assert.equal(value(servo),null);
});

test('same printed number needs an unambiguous address and the right device family', () => {
  const {app,world} = viewer();
  const coin = {id:'1-LP-0', manual:'1', address:'1-LP-0', kind:'DIGITAL'};
  const motor = {id:'9-LP-27', manual:'1', address:'9-LP-27', kind:'MOTOR'};
  app.state.payload = {game_id:'DEADPOOL_LE',inventory:{lamps:[coin,motor]}};
  const frame = app.state.frame = {profile:'DEADPOOL_LE/9.9.9',connected:true,
    devices:{lamps:[{id:'1',address:coin.address,value:0}],servos:[{id:'1',address:motor.address,value:200}]}};
  const lookup = row => world.LayoutViews.value('lamps',row);
  assert.equal(lookup(coin).value,0);
  assert.equal(lookup(motor).value,200);
  frame.devices.servos.push({id:'1',address:'wrong',value:12});
  frame.devices.servos.reverse();
  assert.equal(lookup(motor).value,200);
  frame.devices.servos = [{id:'1',value:11}];
  assert.equal(lookup(motor),null);
  frame.devices.lamps = [frame.devices.lamps[0], frame.devices.lamps[0]];
  assert.equal(lookup(coin),null);
  frame.profile = 'DEADPOOL_PRO/9.9.9';
  assert.equal(lookup(motor),null);
});
