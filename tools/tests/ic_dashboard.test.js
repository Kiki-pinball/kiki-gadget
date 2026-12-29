// Run with node --test tools/tests/ic_dashboard.test.js. No device or account.
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const source = path.join(__dirname,'../../src/modules/launchpad/achievements/dashboard');
const {tableIdentity,bestRows,achievementGames} = require(path.join(source,'dashboard.js'));

const catalog = [{id:'SAMPLE',name:'Example table',items:[
  ['first_shot','First shot','Shoot the ramp','Shots',5,true,1],
  ['collect_two','Collect two','Get both','Shots',10,true,2],
  ['unknown','Not mapped','No rule','Shots',20,false,10],
]}];
const player = {id:'l0',name:'Sam',initials:'SAM',records:[
  ['SAMPLE_LE','score','901'],['SAMPLE_PRO','final','500'],
  ['SAMPLE_LE','aborted','2000'],['SAMPLE_LE','reported','1200'],
  ['SAMPLE_LE','award','first_shot'],
]};
const profile = {id:'online',web:true,handle:'arcade',name:'Alex',initials:'ALX'};
const saved = {id:'l0',progress:{SAMPLE:{
  first_shot:[true,1,1798500000],collect_two:[false,2,0],unknown:[false,10,0]
}}};

test('separate editions by runtime key and preserve distinct families',()=>{
  assert.equal(tableIdentity('SAMPLE_LE').family,'SAMPLE');
  assert.equal(tableIdentity('SAMPLE_LE').edition,'LE / Premium');
  assert.equal(tableIdentity('SAMPLE_PRO').edition,'Pro');
  assert.equal(tableIdentity('SAMPLE_PRE').edition,'LE / Premium');
  const rows=bestRows([{id:'l1',records:[['SAMPLE_PRE','score','800'],['SAMPLE_LE','score','790']]}]);
  assert.equal(rows.size,1);
  assert.equal(rows.get('SAMPLE_LE')[0].score,800n);
  assert.equal(tableIdentity('SAMPLE_THE_PIN').family,'SAMPLE_THE_PIN');
  assert.equal(tableIdentity('SAMPLE_66').edition,'');
});

test('one exact best per player, mixed players, ties and incomplete games',()=>{
  const remote={...profile,records:[['SAMPLE_LE','score','901'],['SAMPLE_LE','final','1']]};
  const other={id:'l2',name:'Other',records:[['SAMPLE_LE','score','900'],['SAMPLE_LE','score','22']]};
  const large={id:'l3',name:'Jack',records:[['SAMPLE_PRO','score','18446744073709551615']]};
  const boards=bestRows([player,remote,other,large]);
  assert.equal(boards.size,2);
  assert.deepEqual(boards.get('SAMPLE_LE').map(r=>[r.rank,r.score,r.person.id]),
    [[1,901n,'online'],[1,901n,'l0'],[3,900n,'l2']]);
  assert.equal(boards.get('SAMPLE_PRO')[0].score,18446744073709551615n);
  assert.equal(bestRows([{records:[['SAMPLE','reported','10'],['SAMPLE','score','12x']]}]).size,0);
});

test('player history never crosses local or paired boundaries, even with matching names',()=>{
  const game=achievementGames(catalog,player,saved)[0];
  assert.equal(game.xp,5);
  assert.equal(game.earned[0].date,1798500000);
  assert.equal(game.available,2);
  assert.equal(game.goals[1].progress,2);
  assert.equal(game.goals[1].earned,false);
  assert.equal(game.goals[2].pending,true);
  assert.equal(game.goals[2].progress,0);
  for (const p of [{id:'l1',name:'Sam'},{id:'l0',web:true,name:'Sam'},undefined]) {
    const view=achievementGames(catalog,p,saved)[0];
    assert.equal(view.earned.length,0);
    assert.equal(view.goals[1].progress,0);
  }
  const synced=achievementGames(catalog,{...profile,records:[['SAMPLE_PRO','award','first_shot']]},saved)[0];
  assert.equal(synced.earned.length,1);
  assert.ok(!synced.earned[0].date);
});

test('every bundled catalog goal without a rule is pending unless actually earned',()=>{
  const games=JSON.parse(fs.readFileSync(path.join(__dirname,'../../src/app/resources/achievement_library/catalog.json'),'utf8')).games;
  let missing=0, mapped=0;
  for(const table of games){
    const items=table.achievements.map(a=>[a.key,a.title,a.description,a.category,a.points,
      a.enabled!==false && Boolean(a.objective||a.property),a.progress_max]);
    const [game]=achievementGames([{id:table.game_id,items}],profile,null);
    assert.equal(game.goals.length,table.achievements.length);
    for(const goal of game.goals) {
      assert.equal(goal.pending,!items[goal.index][5]);
      if(goal.pending)missing++;else mapped++;
    }
  }
  assert.ok(missing && mapped);
});

// Exercise the real WebView message handler with a minimal event surface.
// This test never opens a window, starts WebView2, or reads the player's data.
function panel() {
  const actions=[], listeners={}, elements={}, timers=[];
  const item = id => ({
    id, hidden:false, open:false, innerHTML:'', dataset:{}, checked:true, textContent:'',
    addEventListener(){},focus(){},append(){},contains(){return false;},
    querySelector(){return null;},querySelectorAll(){return [];},
    classList:{toggle(){}},showModal(){this.open=true;},close(){this.open=false;}
  });
  for(const id of ['page','mast','foot','identity','sheet','feedback','approval','sheetError','theme'])elements[id]=item(id);
  const document={
    activeElement:null,querySelectorAll:()=>[],querySelector:()=>null,
    addEventListener:(key,callback)=>{listeners[key]=callback;},
    getElementById:id=>elements[id] || null,createElement:item
  };
  let receive;
  const webview={
    postMessage:payload=>actions.push(JSON.parse(payload)),
    addEventListener:(_,callback)=>{receive=msg=>callback({data:msg});}
  };
  const sandbox={window:{chrome:{webview},addEventListener(){},scrollTo(){},scrollY:0},document,
    setTimeout(){},clearTimeout(){},setInterval:callback=>timers.push(callback),TextEncoder,
    IntersectionObserver:class {disconnect(){} observe(){}}};
  vm.runInNewContext(fs.readFileSync(path.join(source,'dashboard.js'),'utf8'),sandbox);
  function click(action) {
    listeners.click({target:{closest:()=>({dataset:{action}})}});
  }
  const state={type:'state',version:7,players:[player],keys:[{},{},{},{}],online:true,owner:profile,
    ready:true,available:true,defaultId:'l0',selected:'l0',records:[['SAMPLE_PRO','score','1800']]};
  receive(state);
  receive({type:'catalog',games:catalog});
  receive({type:'data',version:7,players:[player],images:[],...saved});
  return {click,receive,actions,elements,state,timers,listeners};
}

test('theme changes update the shell gradient without disturbing the current player or dialog',()=>{
  const {elements,actions,receive,click}=panel();
  const html=fs.readFileSync(path.join(source,'index.html'),'utf8');
  const css=fs.readFileSync(path.join(source,'dashboard.css'),'utf8');
  assert.match(html,/<style id="theme">\/\* KIKI_THEME \*\/<\/style>/);
  assert.match(css,/linear-gradient\(var\(--start\),var\(--end\)\) fixed/);
  assert.doesNotMatch(css,/body\s*\{[^}]*background:/);
  click('achievements');
  click('game:SAMPLE');
  elements.sheet.showModal();
  const page=elements.page.innerHTML, identity=elements.identity.innerHTML, sent=actions.length;
  for(const color of ['rgb(32,13,23)','rgb(33,19,42)']){
    const theme=':root{--paper:'+color+';}';
    receive({type:'theme',css:theme});
    assert.equal(elements.theme.textContent,theme);
    assert.equal(elements.page.innerHTML,page);
    assert.equal(elements.identity.innerHTML,identity);
    assert.equal(elements.sheet.open,true);
    assert.equal(actions.length,sent);
  }
});

test('trusted bundle starts offline, uses no credentials and renders player names as text',()=>{
  const {elements,actions,receive,state}=panel();
  assert.deepEqual(actions,[{action:'ready',version:0}]);
  assert.match(elements.page.innerHTML,/Personal bests/);
  assert.match(elements.page.innerHTML,/1,800/);
  receive({...state,owner:{...profile,name:'<script>bad()</script>'}});
  assert.doesNotMatch(elements.identity.innerHTML,/<script>/);
  assert.match(elements.identity.innerHTML,/&lt;script&gt;/);
  const page=fs.readFileSync(path.join(source,'index.html'),'utf8');
  assert.match(page,/default-src 'none'/);
  assert.doesNotMatch(page,/<script[^>]*src=|<iframe|<link/i);
  const js=fs.readFileSync(path.join(source,'dashboard.js'),'utf8');
  assert.doesNotMatch(js,/fetch\s*\(|new WebSocket|XMLHttpRequest|localStorage|sessionStorage/);
});

test('pair approval has a timer, a single response, and no history actions',()=>{
  const {elements:e,click,receive,actions,timers}=panel();
  click('connect');click('begin');
  assert.deepEqual(actions.at(-1),{action:'begin',version:7,approval:true});
  e.timeLeft={textContent:'',classList:{toggle(){}}};
  receive({type:'pair',stage:'code',sequence:4,code:'K7L2',seconds:80});
  assert.match(e.page.innerHTML,/<b>K<\/b><b>7<\/b><b>L<\/b><b>2<\/b>/);
  assert.match(e.page.innerHTML,/Pairing attempts/);
  assert.match(e.timeLeft.textContent,/remaining/);
  receive({type:'pair',stage:'approval',sequence:5,requester:profile,seconds:24});
  timers[0]();
  assert.match(e.timeLeft.textContent,/Expiring soon/);
  assert.match(e.page.innerHTML,/Accept/);
  assert.match(e.page.innerHTML,/Decline/);
  assert.equal(e.foot.innerHTML,'');
  click('accept');click('accept');
  assert.deepEqual(actions.filter(a=>a.action==='accept'),[{action:'accept',version:7,sequence:5}]);
  receive({type:'pair',stage:'linked',text:'Connected'});
  assert.match(e.page.innerHTML,/Personal bests/);
  assert.equal(e.feedback.textContent,'Connected');
});

test('a direct connection needs an explicit choice, and declining consumes only the current prompt',()=>{
  const {click,actions,receive,elements:e}=panel();
  click('connect');
  assert.match(e.page.innerHTML,/id="approval" checked/);
  e.approval.checked=false;
  click('begin');
  assert.deepEqual(actions.at(-1),{action:'begin',version:7,approval:false});
  receive({type:'pair',stage:'closed',text:'Cancelled'});
  click('connect');
  assert.match(e.page.innerHTML,/id="approval" checked/);
  const request={type:'pair',stage:'approval',sequence:6,requester:profile,seconds:22};
  receive(request);
  click('cancel');
  receive({...request,seconds:21});
  click('cancel');
  assert.deepEqual(actions.filter(a=>a.action==='cancel'),[{action:'cancel',version:7,sequence:6}]);
  assert.ok(!actions.some(a=>a.action==='accept'));
  receive({type:'pair',stage:'closed',text:'Declined'});
  assert.match(e.page.innerHTML,/Personal bests/);
  assert.equal(e.feedback.textContent,'Declined');
});

test('badge inventory never initiates a download and reflects the installed copy',()=>{
  const {click,actions,receive,elements:e}=panel();
  click('achievements');click('game:SAMPLE');
  assert.deepEqual(actions.at(-1),{action:'stock',game:'SAMPLE',version:7});
  assert.match(e.page.innerHTML,/Checking badges/);
  receive({type:'stock',game:'SAMPLE',installed:0,total:3});
  assert.match(e.page.innerHTML,/Download badges/);
  receive({type:'stock',game:'SAMPLE',installed:2,total:3});
  assert.match(e.page.innerHTML,/Manage badges/);
  assert.match(e.page.innerHTML,/2 of 3 badges installed/);
  assert.doesNotMatch(e.page.innerHTML,/Download badges/);
  assert.ok(!actions.some(a=>a.action==='badges'));
  click('artwork');
  assert.deepEqual(actions.at(-1),{action:'badges',game:'SAMPLE',version:7});
});

test('game searches and achievement filters are restored at the right depth',()=>{
  const {click,listeners,elements:e}=panel();
  const search=value=>listeners.input({target:{id:'search',value}});
  click('achievements');click('catalog');search('Example table');
  click('badge:SAMPLE:0');click('game:SAMPLE');
  assert.match(e.page.innerHTML,/placeholder="Find an achievement"[^>]+value=""/);
  search('First shot');listeners.change({target:{id:'filter',value:'earned'}});
  click('badge:SAMPLE:0');click('back');
  assert.match(e.page.innerHTML,/value="First shot"/);
  assert.match(e.page.innerHTML,/value="earned" selected/);
  click('back');
  assert.match(e.page.innerHTML,/placeholder="Find a game"[^>]+value="Example table"/);
  click('back');
  assert.match(e.page.innerHTML,/No achievements yet/);
});

test('binding waits for a matching host capture and never scans from the dashboard',()=>{
  const {click,receive,actions,elements:e}=panel();
  assert.equal((e.mast.innerHTML.match(/data-action="slot:/g)||[]).length,4);
  click('slot:3');click('pick:l0');
  assert.deepEqual(actions.at(-1),{action:'capture',slot:3,version:7});
  receive({type:'captured',slot:2,label:'F5'});click('saveKey');
  assert.ok(!actions.some(a=>a.action==='saveKey'));
  receive({type:'captured',slot:3,label:'Controller 2 / Button 8',conflict:'Player key 3'});
  assert.match(e.sheet.innerHTML,/Both actions will run/);
  click('saveKey');
  assert.deepEqual(actions.at(-1),{action:'saveKey',id:'l0',slot:3,version:7});
  click('close');
  assert.equal(actions.at(-1).action,'stopCapture');
  assert.ok(!actions.some(a=>/login|scan/i.test(a.action)));
});

test('account replacement invalidates previous local rows and rejects stale reports',()=>{
  const {click,receive,state,elements:e}=panel();
  click('players');click('view:l0');click('achievements');click('game:SAMPLE');
  assert.match(e.page.innerHTML,/Not supported yet/);
  assert.match(e.page.innerHTML,/2 of 2/);
  receive({...state,version:8,online:false,owner:null,players:[],records:[]});
  receive({type:'data',version:7,players:[player],...saved});
  click('scores');
  assert.match(e.page.innerHTML,/Choose your first player/);
  assert.doesNotMatch(e.page.innerHTML,/1,800|Sam/);
  click('achievements');click('catalog');click('game:SAMPLE');
  assert.match(e.page.innerHTML,/First shot/);
  assert.doesNotMatch(e.page.innerHTML,/2 of 2/);
  click('new');
  assert.match(e.sheet.innerHTML,/This player is local only/);
  assert.match(e.sheet.innerHTML,/Share scores, compare achievements, or take your profile to another PC/);
});

test('online reports refresh scores, recent games and badges in an open dashboard',()=>{
  const {elements:e,receive,state,click}=panel();
  const play=['SAMPLE_PRO','reported','50000',1798500000,2,1];
  const first=['SAMPLE_LE','award','first_shot',1798500010];
  const recent=['SAMPLE_PRO','award','collect_two',1798500020];
  receive({...state,records:[play],reportStatus:'Online · 1 pending'});
  assert.match(e.identity.innerHTML,/Online · 1 pending/);
  assert.doesNotMatch(e.page.innerHTML,/50,000/);
  click('recent');
  assert.match(e.page.innerHTML,/50,000/);
  assert.match(e.page.innerHTML,/Last report/);
  const final=['SAMPLE_PRO','final','90000',1798500040,2,3];
  receive({...state,records:[final,first],reportStatus:'Synced with Kiki IC'});
  assert.match(e.page.innerHTML,/90,000/);
  assert.doesNotMatch(e.page.innerHTML,/50,000/);
  assert.match(e.identity.innerHTML,/Synced with Kiki IC/);
  click('scores');
  assert.match(e.page.innerHTML,/90,000/);
  click('achievements');
  assert.match(e.page.innerHTML,/Recently earned/);
  assert.match(e.page.innerHTML,/1<\/strong> \/ 2 earned/);
  click('game:SAMPLE');
  click('badge:SAMPLE:1');
  assert.doesNotMatch(e.page.innerHTML,/✓ Earned/);
  receive({...state,records:[final,first,first,recent]});
  assert.match(e.page.innerHTML,/✓ Earned/);
  click('achievements');
  assert.match(e.page.innerHTML,/2<\/strong> \/ 2 earned/);
  assert.match(e.page.innerHTML,/15 XP/);
  assert.ok(e.page.innerHTML.indexOf('Collect two')<e.page.innerHTML.indexOf('First shot'));
  click('view:l0');
  receive({...state,records:[final,first,recent],reportStatus:'Online · 2 pending'});
  assert.doesNotMatch(e.identity.innerHTML,/pending/);
  assert.match(e.identity.innerHTML,/Sam/);
  assert.doesNotMatch(e.page.innerHTML,/15 XP/);
});

test('late profile arrival selects the linked identity, while undated awards stay undated',()=>{
  const {elements:e,receive,state,click}=panel();
  receive({...state,version:8,ready:false,owner:null,records:[]});
  receive({...state,version:8,ready:true,records:[['SAMPLE_PRO','award','first_shot']]});
  assert.match(e.identity.innerHTML,/Alex/);
  click('achievements');
  assert.match(e.page.innerHTML,/1<\/strong> \/ 2 earned/);
  assert.doesNotMatch(e.page.innerHTML,/Recently earned/);
  const badges=achievementGames(catalog,{...profile,records:[
    ['SAMPLE_PRO','award','first_shot'],['SAMPLE_LE','award','first_shot',1798500020],
    ['SAMPLE_LE','award','first_shot',1798500000]]});
  assert.equal(badges[0].earned.length,1);
  assert.equal(badges[0].earned[0].date,1798500000);
});
