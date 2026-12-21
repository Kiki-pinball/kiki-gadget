// Run with node --test tools/tests/playfield_loading.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const vm = require('node:vm');
const fs = require('node:fs');
const path = require('node:path');
const tick = () => new Promise(resolve => setImmediate(resolve));

function viewer() {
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
    location: new URL('http://localhost/?view=lights&game=AEROSMITH_LE'),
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
