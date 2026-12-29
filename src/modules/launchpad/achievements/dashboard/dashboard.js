'use strict';

// Match ScoreModel's model classes. Premium and LE share an image, and
// historical reports may carry either token. Keep the original record intact.
function tableIdentity(model) {
  const edition = model.match(/_(PRO|LE|PRE|PREMIUM)$/)?.[1];
  const family = edition ? model.slice(0, -edition.length - 1) : model;
  const shared = edition && edition !== 'PRO';
  return {family, edition: shared ? 'LE / Premium' : edition ? 'Pro' : '',
    board: shared ? family+'_LE' : model, model};
}

function bestRows(players) {
  const boards = new Map();
  for (const person of players) {
    const best = new Map();
    for (const [game, type, value] of person.records || []) {
      if (type !== 'score' && type !== 'final') continue;
      if (!/^\d{1,20}$/.test(value)) continue;
      const score = BigInt(value);
      const {board} = tableIdentity(game);
      if (!best.has(board) || score > best.get(board)) best.set(board, score);
    }
    for (const [model, score] of best) {
      if (!boards.has(model)) boards.set(model, []);
      boards.get(model).push({person, score});
    }
  }
  for (const rows of boards.values()) {
    rows.sort((a, b) => a.score === b.score ? a.person.name.localeCompare(b.person.name) :
      a.score > b.score ? -1 : 1);
    rows.forEach((row, i) => row.rank = i && rows[i - 1].score === row.score ? rows[i - 1].rank : i + 1);
  }
  return boards;
}

function achievementGames(catalog, player, local) {
  const reported = new Map();
  for (const [model, type, key, stamp] of player?.records || []) {
    if (type !== 'award') continue;
    const {family} = tableIdentity(model);
    if (!reported.has(family)) reported.set(family, new Map());
    const dates=reported.get(family);
    const when=Number.isSafeInteger(stamp) && stamp>0 ? stamp : 0;
    if (!dates.has(key) || (when && (!dates.get(key) || when<dates.get(key)))) dates.set(key,when);
  }
  return catalog.map(game => {
    const keys = reported.get(game.id);
    const history = local?.id === player?.id && player && !player.web ? local.progress[game.id] : null;
    const goals = game.items.map(([key, name, description, category, xp, mapped, target], index) => {
      const saved = history && Object.hasOwn(history, key) ? history[key] : null;
      const earned = !!(saved?.[0] || keys?.has(key));
      const progress = !earned && mapped && saved?.[1] > 0 && target > 1 ? saved[1] : 0;
      return {key, name, description, category, xp, index, earned, date:earned ? (saved?.[2] || keys?.get(key) || 0) : 0,
        progress, target, pending:!earned && !mapped};
    });
    const earned = goals.filter(g => g.earned).sort((a, b) => (b.date || 0) - (a.date || 0));
    const available = goals.filter(g => !g.pending).length;
    const xp = earned.reduce((sum, goal) => sum + goal.xp, 0);
    return {...game, goals, earned, available, xp};
  });
}

function startDashboard(host) {
  const el = id => document.getElementById(id);
  const escape = s => String(s ?? '').replace(/[&<>"']/g, c => ({
    '&':'&amp;', '<':'&lt;', '>':'&gt;', '"':'&quot;', "'":'&#39;'
  }[c]));
  const glyph = (id, cls='') => `<svg class="glyph ${cls}" aria-hidden="true"><use href="#${id}"/></svg>`;
  const act = (cmd, body, cls='', label='', disabled=false) =>
    `<button type="button" data-action="${escape(cmd)}" class="${cls}"${label ? ` title="${escape(label)}" aria-label="${escape(label)}"` : ''}${disabled?' disabled':''}>${body}</button>`;
  const title = text => `<strong>${escape(text)}</strong>`;
  const iconButton = (cmd, icon, label) => act(cmd, glyph(icon), 'icon', label);
  const sheet = el('sheet');
  const state = {players:[], keys:[], ready:false, online:false, version:0, owner:null, pair:null};
  let catalog=[], data={players:[],progress:{},images:[]}, people=[], games=[], boards=new Map();
  let selected='', pane='scores', screen='home', current='', detail=null, fromGame=false;
  let modal='', slot=0, draft=null, filter='all', query='', approval=true, waiting=false;
  let started=false, lastPair=-1, expiry=0, toastTimer, returnFocus='';
  let overview={screen:'home'}, goalList={};
  const send = (action, extra={}) => host.postMessage(JSON.stringify({action, version:state.version, ...extra}));
  const person = () => people.find(p=>p.id===selected);
  const byId = id => people.find(p=>p.id===id);
  const gameFor = id => games.find(g=>g.id===id);
  const activePair = () => ['code','approval','starting'].includes(screen);
  const colors=['#ff9ed9','#7bead6','#ffce7d','#c7a3ff','#82cbff','#ff9b8f'];
  const color = s => colors[Array.from(String(s)).reduce((n,c)=>(n*31+c.charCodeAt(0))>>>0,0)%colors.length];
  const tones = {GODZILLA:'#ffb36f',JAWS:'#62dcff',FOO_FIGHTERS:'#f89eff',DUNGEONS_AND_DRAGONS:'#9fe496',
    IRON_MAIDEN:'#ffe276',JURASSIC_PARK:'#c9eb84',STAR_WARS:'#ffdf68'};
  const tone = family => tones[family] || color(family);
  const fmt = n => Number(n).toLocaleString();
  const formatDate = seconds => seconds ? new Date(seconds*1000).toLocaleDateString(undefined,{month:'short',day:'numeric',year:'numeric'}) : '';
  const relative = seconds => {
    const d=new Date(seconds*1000), today=new Date();
    const days=Math.round((today.setHours(0,0,0,0)-d.setHours(0,0,0,0))/86400000);
    return days===0 ? 'Today' : days===1 ? 'Yesterday' : days>1 && days<30 ? days+' days ago' : formatDate(seconds);
  };
  const emptyPhoto = glyph('user');
  function face(p, size='') {
    const name=p?.name || '';
    const initials=p?.initials || name.split(/\s+/).map(n=>Array.from(n)[0]).join('').slice(0,2).toUpperCase();
    const picture = p?.image && /^data:image\/png;base64,[A-Za-z0-9+/=]+$/.test(p.image);
    return `<span class="portrait ${size}" style="--tone:${color(name)}" aria-hidden="true">${picture?`<img src="${p.image}" alt="">`:escape(initials)||emptyPhoto}</span>`;
  }
  const scopeText = p => p?.web ? 'Website profile. Use this player on other connected cabinets.' :
    'This player stays on this PC. Their scores and achievements cannot be exported or synced.';
  const scope = p => `<span class="scope ${p.web?'web':''}" role="img" aria-label="${scopeText(p)}" title="${scopeText(p)}">${glyph(p.web?'global':'local')}</span>`;
  const who = p => p ? `${face(p,'large')}<span class="identityText"><b>${escape(p.name)}</b><small>${escape([p.web?'@'+p.handle:'',p.initials,p.web?state.reportStatus:''].filter(Boolean).join(' · '))}</small></span>` :
    `${face(null,'large')}<span class="identityText"><b>No player yet</b><small>This PC</small></span>`;

  function updateData() {
    people = state.players.map(p=>({...p,records:data.players.find(item=>item.id===p.id)?.records || []}));
    if(state.online && state.owner) people.unshift({...state.owner,web:true,records:state.records||[]});
    if(!byId(selected)) selected=(state.online && state.owner?.id) || byId(state.selected)?.id || people[0]?.id || '';
    boards=bestRows(people);
    games=achievementGames(catalog,person(),data);
    games.sort((a,b)=>Number(!!b.earned.length)-Number(!!a.earned.length)||a.name.localeCompare(b.name));
  }

  function header() {
    const locked=activePair() || screen==='connect' || !state.ready;
    const slots=Array.from({length:4},(_,i)=>{
      const key=state.keys[i] || {};
      const p=byId(key.id);
      const binding=[key.keyboard,key.controller].filter(Boolean).join(' / ');
      const tip=`Player key ${i+1} · ${key.missing?'Player unavailable':p?.name||'Choose player'}${binding?' · '+binding:''}`;
      return act('slot:'+i,`<b>${i+1}</b>`+(p&&binding?face(p)+`<span class="keyname">${escape(key.keyboard||key.controller)}</span>`:glyph('plus')),
        'key'+(p&&binding?' bound':''),tip,locked);
    }).join('');
    el('mast').innerHTML=`<div class="row">${act('home',glyph('brand','brand'),'brandBtn','Kiki IC',activePair())}
      ${iconButton('about','info','About Kiki IC')}</div>
      <div class="keybar" role="group" aria-label="In-game login keys">${act('keys',glyph('keys')+'<span>Player keys</span>','','About player keys')}${slots}</div>`;
    const p=person();
    const identity=p ? act('players',who(p)+glyph('caret'),'','Change player · '+p.name,locked)+
      act('scope',scope(p),'icon',scopeText(p),locked) :
      who(null)+act('new',glyph('plus')+'Create player','text','',locked);
    const tab=(key,label,symbol)=>`<button type="button" data-action="${key}" aria-pressed="${!locked && pane===key}" ${locked?'disabled':''}>${glyph(symbol)}${label}</button>`;
    el('identity').innerHTML=`<div class="person">${identity}</div><div class="switch" role="group" aria-label="Results">
      ${tab('scores','Scores','trophy')}${tab('achievements','Achievements','medal')}</div>`;
  }

  // Images are requested by catalogue/model key. The document has no file or network access.
  const images=new Map(), requested=new Set(), inventory=new Map();
  const observer=new IntersectionObserver(entries=>{
    for(const entry of entries) if(entry.isIntersecting) {
      const img=entry.target.querySelector('img[data-image]');
      observer.unobserve(entry.target);
      if(!img || !img.isConnected)continue;
      const id=img.dataset.image;
      if (images.has(id)) displayImage(img,images.get(id));
      else if(!requested.has(id)) { requested.add(id); send('image',{id}); }
    }
  },{rootMargin:'175px'});
  function displayImage(img,src) {
    if(!src || !/^data:image\/(png|jpeg|webp);base64,/.test(src))return;
    img.src=src;
    img.hidden=false;
    if(img.classList.contains('cover'))img.closest('.art').classList.add('illustrated');
    else img.previousElementSibling.hidden=true;
  }
  function watchImages() {
    observer.disconnect();
    for(const img of document.querySelectorAll('img[data-image]')) {
      const id=img.dataset.image;
      if(images.has(id))displayImage(img,images.get(id));
      // Hidden images have no layout box. Observe the illustrated header
      // or medal that occupies the eventual image's space.
      else observer.observe(img.parentElement);
    }
  }
  const image=(id,cls='')=>`<img hidden data-image="${escape(id)}" class="${cls}" alt="">`;
  function badge(game,goal) {
    return `<span class="badge ${!goal.earned?'pending':''}" aria-hidden="true"><span class="disc">${glyph('medal')}</span>${image('badge:'+game.id+':'+goal.index)}</span>`;
  }

  // Original offline illustrations. A selected library image supersedes them.
  function scene(family) {
    const themes=[
      ['GODZILLA','KING_KONG','TMNT','BATMAN_66','VENOM','JOHN_WICK'],
      ['JAWS'],
      ['FOO_FIGHTERS','STRANGER_THINGS'],
      ['STAR_WARS','STAR_WARS_ELG','MANDALORIAN','GUARDIANS','AVENGERS_INFINITY'],
      ['DUNGEONS_AND_DRAGONS','SWORD_OF_RAGE','ELVIRA3','MUNSTERS'],
      ['AEROSMITH','BEATLES_DIAMOND','LED_ZEPPELIN','RUSH','IRON_MAIDEN','METALLICA_REMASTERED'],
      ['JURASSIC_PARK','JURASSIC_PARK_THE_PIN']
    ];
    const type=themes.findIndex(group=>group.includes(family));
    const skies=[
      '<path fill="#18132e" d="M0 160v-12h142v-18h14V99h15V76h6v26h9v19h10V85h21v55h113V89h19v-9h6V49h5v32h13v25h8V69h18v91z"/><path d="M184 116l61-38-8 16 41-47-4 35 39-24-9 38 30-8-10 24-90 30z" fill="currentColor"/><path d="M171 147q64-64 214-10l16 26H139z" fill="#17122d"/><path d="M232 138q49-28 153 2" fill="none" stroke="currentColor" stroke-width="4"/>',
      '<path d="M256 140Q254 73 320 42q-22 32-1 98Z" fill="#121231"/><path d="M4 105q83-28 182 5t218-8v62H0Z" fill="#14152c"/><path d="M134 116q73 18 139 2t132-4M159 137q98 5 201-5" fill="none" stroke="currentColor" stroke-width="4"/>',
      '<g transform="translate(283,79) rotate(-18)" stroke="currentColor" stroke-width="4" fill="#170f29"><ellipse rx="93" ry="22"/><path d="M-56-16q54-80 112 0Q0 8-56-16Z"/><path d="M-66 0q53 27 132 0" stroke-dasharray="4 10"/></g><path d="M239 85L115 160h184l-22-69z" fill="currentColor" opacity=".48"/>',
      '<circle cx="303" cy="69" r="52" fill="#17132c"/><circle cx="325" cy="49" r="29" fill="currentColor" opacity=".55"/><ellipse cx="303" cy="69" rx="98" ry="18" transform="rotate(-27 303 69)" fill="none" stroke="currentColor" stroke-width="4"/><path d="m358 80 6 15 16 5-16 6-6 18-6-18-15-6 15-5Z" fill="white"/>'
      ,'<path d="M140 160 210 92l24 19 32-24 50 42 52-37 58 68Z" fill="currentColor" opacity=".5"/><path d="m255 87 16-33 16 33h-6v18h14V59h-7l22-51 22 51h-7v40h14V79h-5l15-34 16 34h-6v67h-94V87Z" fill="#18132e"/><path d="M307 67h6v15h-6zM267 92h5v11h-5zM345 85h6v10h-6zM307 35V13l26 7z" fill="currentColor"/><path d="M154 160q117-90 276-21v21z" fill="#120b25"/>'
      ,'<g transform="rotate(-32 287 84)"><path stroke="#1a0d2f" stroke-width="12" d="M210 78v12m18-27v42m18-57v72m18-96v120m18-98v78m18-60v42m18-75v97m18-74v58m18-42v24m18-33v43"/><path d="M279 89h28l-12 48 54-74h-29l16-40z" fill="currentColor"/></g>'
      ,'<path d="m316 160 31-108 70 108M140 160l109-93 50 93" fill="currentColor" opacity=".25"/><g transform="translate(295 84) rotate(18)" fill="#151028"><path d="M-32-1q-43-87-60-18-3 30 32 49 38 18 28-31M16-29q4-74-32-51-20 26-7 49T16-29M62 8q42-75-3-64-24 13-25 48T62 8M39 38Q-6-28-31 25q-27 26 15 42l42-1q34-4 13-28"/></g>'
      ,'<g transform="translate(302 76) rotate(-21)" stroke="#190e2d" stroke-width="9" fill="none"><circle r="69"/><circle r="48"/><circle r="26"/><path d="M0-94v52M0 94V42M-94 0h52M94 0H42"/></g>'
    ];
    return `<svg class="scene" viewBox="0 0 400 160" preserveAspectRatio="xMaxYMid slice" aria-hidden="true">
      <circle cx="307" cy="77" r="113" fill="none" stroke="currentColor" stroke-width="26" opacity=".14"/>
      <circle cx="307" cy="77" r="84" fill="currentColor" opacity=".2"/>
      <circle cx="307" cy="77" r="76" fill="none" stroke="currentColor" stroke-width="5" stroke-dasharray="1 8"/>
      <path d="M122 4h104L40 130h-74zM202 167L401 22v45L273 167z" fill="currentColor" opacity=".13"/>${skies.at(type)}</svg>`;
  }
  function art(model,action='',catalogue=false) {
    const {family,edition}=tableIdentity(model);
    const name=gameFor(family)?.name || family.replaceAll('_',' ');
    const key=data.images?.find(id=>id===model) ||
      data.images?.find(id=>tableIdentity(id).board===tableIdentity(model).board) ||
      data.images?.find(id=>tableIdentity(id).family===family && (catalogue || id===family));
    const text=`<div><h3 class="${name.length>26?'extra':name.length>16?'long':''}">${escape(name)}</h3>
      <span class="edition">${escape(catalogue?'All editions':edition || 'Personal bests')}</span></div>`;
    const content=scene(family)+(key?image('art:'+key,'cover'):'')+text;
    return action?act(action,content,'art',name+' '+edition):`<div class="art">${content}</div>`;
  }

  const eyebrow = value => `<span class="eyebrow">${escape(value)}</span>`;
  const back = label => act('back',glyph('back')+escape(label),'text');
  const flow = body => `<section class="flow"><div>${body}</div></section>`;
  const actions = body => `<div class="actions">${body}</div>`;
  const hero = name => `<span class="hero">${glyph(name)}</span>`;
  const bridge = name => `<div class="bridge">${name?'<i></i>'+hero(name)+'<i></i>':
    hero('local')+'<i></i>'+glyph('link')+'<i></i>'+hero('global')}</div>`;
  const connectButton = () => act('connect',glyph('link')+'Connect profile','primary','',!state.available);
  function blank() {
    const none=!person(), scores=pane==='scores';
    const heading=none?'Choose your first player':scores?'No scores yet':'No achievements yet';
    const copy=none?'Create a player on this PC or connect your profile from the Kiki IC website.':
      scores?'Your scores will appear after the game reports them.':'Earn your first badge in a game or browse the achievement catalog.';
    return flow(bridge(none?'user':scores?'trophy':'medal')+`<h1>${heading}</h1><p>${copy}</p>`+
      actions((none?act('new',glyph('plus')+'Create player','outline'):'')+
        (!scores&&games.length?act('catalog','Browse games','outline'):'')+
        (!state.owner?connectButton():!state.online?act('resume','Resume Kiki IC','primary'):'')));
  }

  function scores() {
    if(!boards.size || !person())return blank();
    const models=(screen==='board'?[current]:[...boards.keys()].sort((a,b)=>{
      const played=m=>boards.get(m).some(row=>row.person.id===selected);
      return Number(played(b))-Number(played(a)) || a.localeCompare(b);
    })).filter(m=>boards.has(m));
    const cards=models.map(model=>{
      const rows=boards.get(model), full=screen==='board', count=rows.length;
      const rowsShown=full?rows:rows.slice(0,5);
      const list=rowsShown.map(({person:p,score,rank})=>{
        const value=score.toLocaleString();
        return `<li class="${count===1?'solo ':''}${p.id===selected?'me':''}">
          <span class="row"><span class="place ${rank===1?'top':''}">${rank}</span>${face(p)}
          <b title="${escape(p.name)}">${escape(p.name)}</b>${scope(p)}</span>
          <strong class="${value.length>14?'wide':''}">${value}</strong></li>`;
      }).join('');
      return `<article class="card" style="--tone:${tone(tableIdentity(model).family)}">
        ${art(model,full?'':'board:'+model)}<ol class="scores">${list}</ol>${full?'':`<div class="line">
        <span>${count} player${count===1?'':'s'}</span>${act('board:'+model,'View all '+glyph('arrow'),'text')}</div>`}</article>`;
    }).join('');
    const heading=screen==='board'?back('Scores'):'<h2>'+glyph('trophy')+'Personal bests</h2>';
    return `<div class="topbar">${heading}${act('rankInfo',glyph('local')+'On this PC '+glyph('info'),'text')}</div>
      <div class="${screen==='board'?'leaderboard':'grid'}">${cards || '<p>No scores for this table.</p>'}</div>`;
  }

  function recentGames() {
    const rows=(person()?.records||[]).filter(r=>['reported','aborted','final'].includes(r[1]));
    return `<div class="topbar">${back('Overview')}<h2>Recent games</h2></div>`+
      (rows.map(([model,status,value,stamp,slot,ball])=>{
        const {family,edition}=tableIdentity(model);
        const result=status==='reported'?'Last report · Ball '+ball:status==='final'?'Final score':'Aborted';
        return `<article class="session line"><div>${title([gameFor(family)?.name||family.replaceAll('_',' '),edition].filter(Boolean).join(' · '))}
          <small>${escape([result,'Player '+slot,formatDate(stamp)].filter(Boolean).join(' · '))}</small></div>
          ${title(BigInt(value).toLocaleString())}</article>`;
      }).join('') || flow(bridge('history')+'<h2>No recent games</h2><p>Reports from this player will appear here.</p>'));
  }

  const totals = g => `<span><strong>${g.earned.length}</strong> / ${g.available} earned · <span class="xp">${fmt(g.xp)} XP</span></span>`;
  const goalCmd = (g,a) => 'badge:'+g.id+':'+a.index;
  function achievements() {
    if(screen!=='catalog' && !games.some(g=>g.earned.length))return blank();
    const latest=games.flatMap(g=>g.earned.filter(a=>a.date).map(a=>({g,a})))
      .sort((a,b)=>b.a.date-a.a.date).slice(0,3);
    const recent=latest.length?`<h2 class="section">${glyph('clock')}Recently earned</h2><div class="recentGrid">`+
      latest.map(({g,a})=>act(goalCmd(g,a),badge(g,a)+`<span><b>${escape(a.name)}</b><small>${escape(g.name)} · ${relative(a.date)}</small></span>`,
        'recent',a.name+' · '+formatDate(a.date))).join('')+'</div>':'';
    const cards=games.map(g=>{
      const thumbs=g.earned.slice(0,5).map(a=>act(goalCmd(g,a),badge(g,a),'',a.name)).join('');
      return `<article class="card" data-game="${escape(g.id)}" style="--tone:${tone(g.id)}">${art(g.id,'game:'+g.id,true)}
        <div class="badgeStrip">${thumbs||`<small>${g.available?'No badges earned yet':g.goals.length+' in catalog'}</small>`}
        ${g.earned.length>5?act('game:'+g.id,'+'+(g.earned.length-5),'count','More badges'):''}</div>
        <div class="line">${g.available?totals(g):'<span>All achievements</span>'}
        ${act('game:'+g.id,'View all '+glyph('arrow'),'text','View all · '+g.name)}</div></article>`;
    }).join('');
    return recent+`<div class="topbar"><h2>${glyph('medal')}By game</h2>${searchBox('Find a game')}</div>
      <div class="grid">${cards}</div><p id="noMatch" hidden>No matching games.</p>`;
  }
  const searchBox = label => `<input type="search" class="search" id="search" placeholder="${label}" aria-label="${label}" value="${escape(query)}" maxlength="100">`;
  function applySearch() {
    const search=query.toLocaleLowerCase().trim();
    const game=gameFor(current);
    let matches=0;
    for(const node of el('page').querySelectorAll('[data-game], [data-index]')) {
      const goal=node.hasAttribute('data-index') && game?.goals[Number(node.dataset.index)];
      const show=goal ? (filter==='all' || (filter==='earned'?goal.earned:!goal.earned && !goal.pending)) &&
        [goal.name,goal.description,goal.category].some(s=>s.toLocaleLowerCase().includes(search)) :
        gameFor(node.dataset.game)?.name.toLocaleLowerCase().includes(search);
      node.hidden=!show;
      if(show)matches++;
    }
    for(const group of el('page').querySelectorAll('.group'))group.hidden=!group.querySelector('.goal:not([hidden])');
    if(el('noMatch'))el('noMatch').hidden=matches>0;
  }
  const pending = () => `<button type="button" class="pendingTrigger" aria-label="Not supported yet" aria-expanded="false" data-action="pending">${glyph('hourglass')}</button>`;
  function status(goal,full=false) {
    if(goal.earned)return `<small class="status earned">✓ Earned${full&&goal.date?' '+formatDate(goal.date):''}</small>`;
    if(goal.pending)return '';
    if(goal.progress) {
      const width=Math.min(100,100*goal.progress/goal.target);
      return `<small class="status">${fmt(goal.progress)} of ${fmt(goal.target)}</small><span class="progress"><i style="width:${width}%"></i></span>`;
    }
    return '<small class="status">Not earned yet</small>';
  }
  function allGoals(g) {
    const groups=new Map();
    for(const goal of g.goals){
      if(!groups.has(goal.category)) groups.set(goal.category,[]);
      groups.get(goal.category).push(goal);
    }
    const rows=[...groups].map(([name,items])=>{
      const available=items.filter(a=>!a.pending).length;
      const count=items.filter(a=>a.earned).length;
      return `<section class="group"><h3 class="line">${escape(name)}${available?`<small>${count} / ${available}</small>`:''}</h3>
        ${items.map(a=>`<div class="goal" data-index="${a.index}">
          ${act(goalCmd(g,a),badge(g,a)+`<span><b>${escape(a.name)}</b><small>${escape(a.description)}</small>${status(a)}</span>`,'openGoal')}
          ${a.pending?pending():''}<span class="xp">${a.xp} XP</span></div>`).join('')}</section>`;
    }).join('');
    const stock=inventory.get(g.id);
    const filterOptions=[['all','All achievements'],['earned','Earned'],['left','Not earned yet']];
    return `<section class="game" style="--tone:${tone(g.id)}"><div class="topbar">${back('Achievements')}
      ${g.available?totals(g):`<span>${g.goals.length} in catalog</span>`}</div>${art(g.id,'',true)}
      <div class="topbar">${searchBox('Find an achievement')}<select aria-label="Filter achievements" id="filter">
      ${filterOptions.map(([key,name])=>`<option value="${key}" ${filter===key?'selected':''}>${name}</option>`).join('')}</select>
      ${act('artwork',state.downloading?'Working…':!stock?'Checking badges…':stock[0]?'Manage badges':'Download badges','outline','Badge images for '+g.name,state.downloading||!stock)}</div>
      ${stock?.[0]?`<p class="small">${stock[0]} of ${stock[1]} badges installed.</p>`:''}
      ${rows}<p id="noMatch" hidden>No matching achievements.</p></section>`;
  }
  function awardDetail(g,a) {
    const subtitle=a.category && a.category.toLocaleLowerCase()!==g.name.toLocaleLowerCase()
      ? g.name+' · '+a.category : g.name;
    return `<div class="topbar">${back(fromGame?g.name:'Achievements')}</div><article class="spot" style="--tone:${tone(g.id)}">
      ${art(g.id,'',true)}${badge(g,a)}${eyebrow(subtitle)}
      <h2>${escape(a.name)}</h2><p>${escape(a.description)}</p>
      ${actions((a.pending?pending():status(a,true))+`<strong class="xp">${a.xp} XP</strong>`)}
      ${actions((a.earned&&person()?.web?act('share','Share this '+glyph('link'),'primary'):'')+
      act('game:'+g.id,'View all '+glyph('arrow'),'outline'))}</article>`;
  }

  function pairing() {
    if(screen==='connect')return flow(bridge()+`<h1>Connect a profile</h1>
      <p>Get a code for this PC, then enter it at <strong>ic.kiki-pinball.com</strong> with the profile you want to use.</p>
      <label class="check"><input type="checkbox" id="approval" ${approval?'checked':''}>Ask for approval on this PC</label>`+
      (!state.online?'<small>Getting a code turns on Kiki IC for this cabinet.</small>':'')+
      actions(act('back','Back','plain')+act('begin','Get pairing code '+glyph('arrow'),'primary','',!state.available)));
    if(screen==='starting')return flow(bridge()+`<h1>Requesting a code…</h1>`);
    const pair=state.pair;
    const clock=`<span id="timeLeft" role="timer"></span>`;
    if(screen==='approval')return flow(face(pair.requester,'large')+eyebrow('Code matched')+
      `<h1>${escape(pair.requester.name)}</h1><div class="mint">${glyph('global')} @${escape(pair.requester.handle)} · ${escape(pair.requester.initials)}</div>
       <p>Allow this profile to connect to this PC?</p>`+
      actions(act('cancel',glyph('close')+'Decline','outline','',waiting)+act('accept',glyph('check')+'Accept','primary','',waiting))+clock);
    return flow(eyebrow('Pairing code')+
      `<div class="digits" aria-label="${escape(pair.code.split('').join(' '))}">${Array.from(pair.code,c=>'<b>'+escape(c)+'</b>').join('')}</div>
      <div class="row underCode">${clock}${act('limits','Pairing attempts '+glyph('info'),'text','How pairing attempts work')}</div>
      <p>At <strong>ic.kiki-pinball.com</strong>, choose <strong>Account → Connect cabinet</strong> and enter this code.</p>
      <div class="statusLine" role="status">${escape(pair.status || 'Waiting for a match')}</div>`+
      actions(act('cancel','Cancel','plain','',waiting)+act('web','Open website '+glyph('link'),'primary')));
  }
  function tick() {
    if(!el('timeLeft'))return;
    const seconds=Math.max(0,Math.ceil((expiry-Date.now())/1000));
    const value=Math.floor(seconds/60)+':'+String(seconds%60).padStart(2,'0');
    el('timeLeft').textContent=seconds?(seconds<=30?'Expiring soon · ':'')+value+(screen==='approval'?' to respond':' remaining'):'Checking expiry…';
    el('timeLeft').classList.toggle('urgent',seconds<=30);
    const accept=document.querySelector('[data-action="accept"]');
    if(accept)accept.disabled=waiting||!seconds;
    const digits=document.querySelector('.digits');
    if(digits)digits.hidden=!seconds;
  }
  const roster = assign => `<div class="roster">${people.map(p=>{
    const picked=assign ? state.keys[slot]?.id===p.id : p.id===selected;
    return act((assign?'pick:':'view:')+p.id,face(p)+`<b>${escape(p.name)}</b>`+scope(p)+(picked?glyph('check'):''),
      'menuItem'+(picked?' picked':''),(assign?'Assign ':'View ')+p.name+' · '+scopeText(p));
  }).join('')}</div>`;
  const item = (cmd,key,name,extra='')=>act(cmd,glyph(key)+name,'menuItem '+extra);
  const note = (icon,copy) => `<p class="pairHelp">${glyph(icon)}<span>${copy}</span></p>`;
  const done = () => actions(act('close','Done','primary'));
  function show(which) {
    if(!sheet.open) returnFocus=document.activeElement?.dataset?.action || '';
    if(modal==='bind' && which!=='bind')send('stopCapture');
    modal=which;
    let heading='',body='',sub='';
    const p=person();
    switch(which) {
      case 'players':
        heading='Players on this PC';
        body=roster(false)+'<hr>'+item('profile','user','View profile')+item('new','plus','Create player')+
          (!state.owner?item('connect','link','Connect profile','important'):!state.online?item('resume','global','Resume Kiki IC','important'):'');
        break;
      case 'profile':
        if(!p)return close();
        heading='Player profile';
        body='<div class="person">'+who(p)+'</div>'+note(p.web?'global':'local',scopeText(p))+'<hr>'+
          (p.web?item('web','link','View profile on website'):item('edit','user','Edit player')+
            (state.defaultId!==p.id?item('default','check','Set as default player'):'<p>Default player on this PC</p>'));
        break;
      case 'scope':
        heading=p?.web?'Kiki IC profile':'On this PC';
        body=note(p?.web?'global':'local',scopeText(p))+done();
        break;
      case 'keys':
        heading='Player keys';
        body='<p>Choose a numbered box, pick a player, then press the key or controller button you want to use during play.</p>'+
          note('keys','The numbers identify shortcuts. The game decides which player position you join.')+done();
        break;
      case 'slot': {
        sub=`Player key ${slot+1} · 1 of 2`;
        heading='Choose a player';
        const key=state.keys[slot];
        body=(people.length?roster(true)+'<p>Next, choose the key that logs this player in during a game.</p>':
          '<p>Create a player here or connect a website profile first.</p>')+
          actions((key?.keyboard||key?.controller||key?.id?act('clear','Clear assignment','plain'):'')+
          (!people.length?connectButton():'')+act('new',glyph('plus')+'Create player','outline'));
        break;
      }
      case 'bind': {
        sub=`Player key ${slot+1} · 2 of 2`;
        heading='Assign a key';
        const chosen=byId(draft.id);
        if(!chosen)return close();
        const previous=state.keys[slot], currentKeys=[previous?.keyboard,previous?.controller].filter(Boolean);
        const replacing=previous?.id!==chosen.id && currentKeys.length;
        body=`<div class="row">${face(chosen)}${title(chosen.name)}${scope(chosen)}</div>
          ${act('capture',glyph('keys')+escape(draft.label||'Press any key'),'capture'+(draft.listening?' capturing':''))}
          <p>${draft.listening?'Press a keyboard key or controller button.':draft.label?'Select the key box to record a different input.':'Select the key box to start recording.'}</p>
          ${note('info',draft.label?`Press <kbd>${escape(draft.label)}</kbd> during play to log in as ${title(chosen.name)}.`:'The game decides which player position you join.')}
          ${replacing?'<p class="warning">Saving replaces the existing assignment for '+escape(currentKeys.join(' and '))+'.</p>':''}
          ${draft.conflict?'<p class="warning">This key also triggers '+escape(draft.conflict)+'. Both actions will run.</p>':''}`+
          actions(act('previous',glyph('back')+'Players','plain')+act('saveKey','Save assignment','primary','',!draft.label||draft.listening));
        break;
      }
      case 'new':
        heading='Create player';
        body=`<form id="addPlayer"><label>Player name<input id="newName" required maxlength="64" autocomplete="off" placeholder="Enter a name"></label>
          <label>Initials (optional)<input id="initials" maxlength="3" pattern="[A-Za-z0-9]{0,3}" autocomplete="off" placeholder="ABC"></label>
          ${note('local','This player is local only. Players created in Gadget or VPX stay on this PC and cannot be exported or synced.')}
          ${note('global','<strong>Play on other cabinets</strong><br>Create your profile at <strong>ic.kiki-pinball.com</strong> and connect it on each PC. Share scores, compare achievements, or take your profile to another PC.')}
          ${actions(act('close','Cancel','plain')+'<button class="primary" type="submit">Create player</button>')}</form>`;
        break;
      case 'connection':
        heading='Kiki IC connection';
        body=(state.owner?'<div class="person">'+who(state.owner)+'</div>':'')+
          note('info', state.online?'Kiki IC is on. Switching to local play pauses communication and keeps the pairing saved.':
            'Local play is private. Resuming Kiki IC starts communication with the service again. Local records never sync.')+
          '<hr>'+(state.owner&&state.online?item('guests','user','Invite players')+item('connect','link','Re-pair this cabinet')+
          item('disconnect','close','Remove connection'):state.owner?item('resume','global','Resume Kiki IC'):item('connect','link','Connect profile'))+
          (state.online?item('pause','local','Switch to local play'):'');
        break;
      case 'disconnect':
        heading='Remove connection?';
        body='<p>Disconnect '+title(state.owner?.name)+' from this PC? The profile, scores, achievements and local saves will be kept.</p>'+
          actions(act('close','Cancel','plain')+act('remove','Remove connection','danger'));
        break;
      case 'rankInfo':
        heading='Personal bests';
        body=note('local','Scores from players on this PC stay here. Each table shows one best per player, with tied scores sharing a rank.')+
          note('global','A connected profile can appear alongside local players. This list includes only results available on this cabinet.')+done();
        break;
      case 'limits':
        heading='Pairing attempts';
        body='<p>The website shows how many attempts your signed-in account has left. Five unmatched four-character codes in five minutes trigger a cooldown. Additional account and network limits apply.</p>'+
          note('info','Typing, incomplete entries and successful matches do not use an attempt. A successful match consumes the code.')+done();
        break;
      case 'credits':
        heading='Artwork credits';
        body='<p>Table images come from your Gadget library. Kiki provides the original fallback illustrations, avatars and medals.</p>'+
          '<p>Optional achievement artwork and avatars belong to Stern Pinball or their respective rights holders. Kiki is independent. Rights holders can contact the Kiki project to request removal.</p>'+done();
        break;
      case 'share':
        heading='Share your profile';
        body='<p>This link opens your Kiki IC profile. Your visibility settings still apply. Only you can see achievement details.</p>'+
          actions(act('web','View profile','outline')+act('copy','Copy profile link','primary'));
        break;
    }
    sheet.innerHTML=`<div class="line"><div>${sub?eyebrow(sub):''}<h2 id="sheetTitle">${heading}</h2></div>${iconButton('close','close','Close')}</div>
      ${body}<p id="sheetError" class="error" role="alert" hidden></p>`;
    if(!sheet.open)sheet.showModal();
    sheet.scrollTop=0;
    (el('newName')||sheet.querySelector('.picked,.capture')||sheet.querySelector('button'))?.focus({preventScroll:true});
  }
  function close() {
    if(modal==='bind')send('stopCapture');
    modal='';
    if(sheet.open)sheet.close();
    focusOn(returnFocus);
  }
  function notify(message,error=false) {
    if(sheet.open) {
      el('sheetError').textContent=message;
      el('sheetError').hidden=!message;
      el('sheetError').classList.toggle('error',error);
      return;
    }
    clearTimeout(toastTimer);
    el('feedback').textContent=message;
    toastTimer=setTimeout(()=>el('feedback').textContent='',error?6500:3600);
  }

  function focusOn(action) {
    if(action)Array.from(document.querySelectorAll('[data-action]')).find(b=>b.dataset.action===action && !sheet.contains(b))?.focus({preventScroll:true});
  }
  function render() {
    const focus=document.activeElement, key=focus?.dataset?.action;
    const cursor=focus?.id==='search'?focus.selectionStart:null;
    header();
    const g=gameFor(current);
    if((screen==='game'||screen==='detail') && !g)screen='home';
    const content = !started ? flow(bridge('user')+'<h2>Loading players…</h2>') :
      screen==='connect'||activePair() ? pairing() :
      screen==='recent' ? recentGames() :
      screen==='game' ? allGoals(g) :
      screen==='detail' && g?.goals[detail] ? awardDetail(g,g.goals[detail]) :
      pane==='scores'?scores():achievements();
    el('page').innerHTML=content;
    el('foot').innerHTML=activePair()||screen==='connect'?'':
      `<div class="row">${act('connection',glyph(state.online?'global':'local')+(state.online?'Kiki IC connection':'On this PC'),'','Connection settings')}
      ${person()?act('recent',glyph('history')+'Recent games'):''}${iconButton('refresh','refresh','Refresh results')}</div>
      <div class="row">${state.online&&state.owner&&!person()?.web?escape(state.reportStatus):''}${act('credits','Artwork credits')}</div>`;
    if(state.issue&&!activePair()) {
      const warning=document.createElement('p');
      warning.className='warning';
      warning.textContent=state.issue;
      el('foot').append(warning);
    }
    applySearch();
    watchImages();
    if(screen==='game' && !inventory.has(current)) {
      inventory.set(current,null);
      send('stock',{game:current});
    }
    tick();
    if(!sheet.open) {
      if(cursor!==null && el('search')){
        el('search').focus({preventScroll:true});
        el('search').setSelectionRange(cursor,cursor);
      } else if(focus?.id==='filter')el('filter')?.focus({preventScroll:true});
      else focusOn(key);
    }
  }
  function navigate(next, restore={}) {
    if(sheet.open)close();
    // A game title search and a goal search have different scopes. Restore
    // each list only on Back, never when opening a new list with View all.
    if(screen==='home'||screen==='catalog')overview={screen,query,top:window.scrollY};
    if(screen==='game' && next==='detail')goalList={query,filter,top:window.scrollY};
    filter=restore.filter||'all';
    query=restore.query||'';
    screen=next;
    render();
    window.scrollTo(0,restore.top||0);
    el('page').focus({preventScroll:true});
  }
  function click(action) {
    const [cmd,arg,index]=action.split(':');
    switch(cmd) {
      case 'home': case 'scores': case 'achievements':
        if(activePair())return;
        if(cmd!=='home')pane=cmd;
        navigate('home');break;
      case 'back':
        if(screen==='detail' && fromGame)navigate('game',goalList);
        else if(screen==='catalog')navigate('home');
        else navigate(overview.screen,overview);
        break;
      case 'close':close();break;
      case 'about': case 'web': case 'refresh': case 'guests':
        close();send(cmd);break;
      case 'new': case 'players': case 'profile': case 'scope': case 'connection': case 'keys':
      case 'limits': case 'disconnect': case 'credits': case 'rankInfo': case 'share':show(cmd);break;
      case 'resume': case 'pause':case 'remove': case 'edit':case 'default':
        close();send(cmd,{id:selected});break;
      case 'copy':send('copy');break;
      case 'view':
        if(!byId(arg))break;
        selected=arg;
        if(!person().web)send('select',{id:selected});
        updateData();navigate('home');break;
      case 'artwork':send('badges',{game:current});break;
      case 'recent':case 'catalog':navigate(cmd);break;
      case 'board':case 'game':current=arg;navigate(cmd);break;
      case 'badge':
        fromGame=screen==='game';
        current=arg;detail=Number(index);navigate('detail');break;
      case 'connect':approval=true;navigate('connect');break;
      case 'begin':
        approval=el('approval').checked;navigate('starting');send('begin',{approval});break;
      case 'accept':case 'cancel':
        if(!waiting){waiting=true;render();send(cmd,{sequence:lastPair});}break;
      case 'slot':slot=Number(arg);show('slot');break;
      case 'previous':show('slot');break;
      case 'pick':
        draft={id:arg,label:'',listening:true};
        show('bind');send('capture',{slot});break;
      case 'capture':
        draft.listening=true;draft.label='';draft.conflict='';show('bind');send('capture',{slot});break;
      case 'saveKey':
        if(draft?.label&&!draft.listening)send('saveKey',{slot,id:draft.id});break;
      case 'clear':send('clear',{slot});break;
    }
  }
  document.addEventListener('click',event=>{
    const button=event.target.closest('button[data-action]');
    document.querySelectorAll('.pendingTrigger[aria-expanded=true]').forEach(b=>{
      if(b!==button)b.setAttribute('aria-expanded','false');
    });
    if(button?.dataset.action==='pending'){
      button.setAttribute('aria-expanded',String(button.getAttribute('aria-expanded')!=='true'));
      return;
    }
    if(button&&!button.disabled)click(button.dataset.action);
    else if(event.target===sheet){
      const box=sheet.getBoundingClientRect();
      if(event.clientX<box.left||event.clientX>box.right||event.clientY<box.top||event.clientY>box.bottom)close();
    }
  });
  document.addEventListener('input',event=>{
    if(event.target.id==='search'){query=event.target.value;applySearch();}
    if(event.target.id==='approval')approval=event.target.checked;
  });
  let typing=false;
  function setTyping(active) {
    if(typing===active)return;
    typing=active;
    send('editing',{active});
  }
  const editing = () => setTyping(document.activeElement?.matches('input:not([type=checkbox])') || false);
  document.addEventListener('focusin',editing);
  document.addEventListener('focusout',()=>queueMicrotask(editing));
  document.addEventListener('change',event=>{
    if(event.target.id==='filter'){filter=event.target.value;applySearch();}
  });
  document.addEventListener('submit',event=>{
    event.preventDefault();
    if(event.target.id!=='addPlayer')return;
    const name=el('newName').value.trim(), initials=el('initials').value.trim().toUpperCase();
    if(!name || new TextEncoder().encode(name).length>64 || /[\x00-\x1f\x7f]/.test(name))
      return notify('Enter a player name up to 64 bytes long.',true);
    if(!/^[A-Z0-9]{0,3}$/.test(initials))return notify('Use up to three letters or digits.',true);
    event.target.querySelector('button[type=submit]').disabled=true;
    send('create',{name,initials});
  });
  sheet.addEventListener('cancel',e=>{e.preventDefault();if(!draft?.listening||modal!=='bind')close();});
  document.addEventListener('keydown',event=>{
    if(modal==='bind' && draft?.listening){event.preventDefault();return;}
    if(event.key==='Escape'&&!sheet.open && !activePair() && screen!=='home')click('back');
  });
  window.addEventListener('blur',()=>{
    setTyping(false);
    if(modal==='bind'&&draft?.listening){draft.listening=false;send('stopCapture');show('bind');}
  });
  window.addEventListener('focus',editing);

  function receive({data:message}) {
    if(!message)return;
    switch(message.type){
      case 'theme':
        // Keep the active dialog, selection, scroll position and key capture intact.
        el('theme').textContent=message.css;
        return;
      case 'catalog':catalog=message.games;break;
      case 'data':
        if(message.version!==state.version)return;
        data=message;
        break;
      case 'resetImages':
        images.clear();requested.clear();inventory.clear();
        break;
      case 'stock':
        inventory.set(message.game,[message.installed,message.total]);
        if(screen!=='game'||current!==message.game)return;
        break;
      case 'image':{
        requested.delete(message.id);
        images.set(message.id,message.src);
        if(images.size>240)images.delete(images.keys().next().value);
        for(const img of document.querySelectorAll('img[data-image]'))
          if(img.dataset.image===message.id)displayImage(img,message.src);
        return;
      }
      case 'state': {
        const replaced=started && state.version!==message.version;
        if(replaced){
          data={players:[],progress:{},images:[]};
          if(sheet.open)close();
          selected='';
        }
        const onlineChanged=state.online!==message.online || state.owner?.handle!==message.owner?.handle;
        Object.assign(state,message);
        if(onlineChanged){selected='';if(started && !activePair())screen='home';}
        started=state.ready;
        break;
      }
      case 'pair': {
        const first=state.pair?.sequence!==message.sequence || state.pair?.stage!==message.stage;
        state.pair=message;
        if(message.stage==='closed'||message.stage==='linked'||message.stage==='error'){
          if(sheet.open)close();
          waiting=false;selected=message.stage==='linked'?'online':selected;
          screen='home';notify(message.text,message.stage==='error');
          break;
        }
        lastPair=message.sequence;
        expiry=Date.now()+message.seconds*1000;
        if(!first&&screen===message.stage){tick();return;}
        if(sheet.open)close();
        waiting=false;screen=message.stage;
        break;
      }
      case 'captured':
        if(modal==='bind' && draft && slot===message.slot){
          draft.label=message.label;draft.listening=false;draft.conflict=message.conflict;
          show('bind');
        }
        return;
      case 'saved':
        if(sheet.open)close();
        if(message.id){selected=message.id;updateData();navigate('home');}
        notify(message.text);return;
      case 'error':
        waiting=false;
        if(screen==='starting')screen='connect';
        if(modal==='bind' && draft){draft.listening=false;show('bind');}
        if(el('addPlayer'))el('addPlayer').querySelector('button[type=submit]').disabled=false;
        notify(message.text,true);render();return;
      case 'notice':notify(message.text);return;
      default:return;
    }
    updateData();
    render();
  }
  host.addEventListener('message',receive);
  setInterval(tick,500);
  render();
  send('ready');
}

if(typeof module!=='undefined' && module.exports)module.exports={tableIdentity,bestRows,achievementGames};
else startDashboard(window.chrome.webview);
