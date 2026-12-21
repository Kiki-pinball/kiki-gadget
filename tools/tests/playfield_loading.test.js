// Run with node --test tools/tests/playfield_loading.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const vm = require('node:vm');
const fs = require('node:fs');
const path = require('node:path');
const tick = () => new Promise(resolve => setImmediate(resolve));

function viewer(query = '?view=lights&game=AEROSMITH_LE') {
  const elements = new Map(), images = [], requests = [];
  function el(id) {
    if (!elements.has(id)) elements.set(id, {
      value: '', open: false, hidden: false, closest() { return this; },
      addEventListener() {}, append() {}, appendChild() {},
      showModal() { assert.equal(this.open, false); this.open = true; },
      close() { this.open = false; }
    });
    return elements.get(id);
  }
  const world = {
    URL, URLSearchParams, history: {replaceState() {}},
    location: new URL('http://localhost/' + query),
    document: {readyState:'loading', addEventListener() {}, querySelectorAll:()=>[],
      querySelector:el, createElement:el, getElementById:el},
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
  return {world, app:world.LayoutEditorApp, requests, images, el, dialog:el('drawing-progress')};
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
  assert.match(el('banner').textContent, /No playfield.*THIRD/);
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
