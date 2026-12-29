// Run with node --test tools/tests/release_notes.test.js. No network or browser.
const {test} = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const root = path.resolve(__dirname,'../..');
const marked = require(path.join(root,'src/third_party/workshop/marked.js'));
const source = path.join(root,'src/modules/updates/release_notes');
const script = fs.readFileSync(path.join(source,'ReleaseNotes.js'),'utf8');

function render(text) {
  const tags = [];
  function element(tag) {
    tags.push(tag);
    const children = [];
    return {
      tag, children,
      append(child) { children.push(child); },
      replaceChildren(page) { children.splice(0,children.length,...page.children); },
      classList:{add(name){assert.equal(name,'ready');}},
      get textContent() {return children.map(c=>typeof c==='string'?c:c.textContent).join('');},
      set textContent(value) {children.splice(0,children.length,value);}
    };
  }
  const body=element('main');
  body.textContent=text;
  vm.runInNewContext(script,{marked,document:{
    getElementById(id) { assert.equal(id,'notes'); return body; },
    createDocumentFragment() {return element('fragment');},
    createElement:element
  }});
  return {body,tags};
}

test('renders Markdown headings, nested lists, emphasis, code, block quotes and tables',()=>{
  const {body,tags}=render('## Welcome\r\n\r\n- **First**\n  - *Second* with `code`\n\n3. Third\n\n> Tip\n\n|A|B|\n|-|-|\n|a|b|\n\n~~~\n<once>\n~~~');
  for(const tag of ['h2','ul','ol','li','strong','em','code','blockquote','table','th','td','pre']) assert.ok(tags.includes(tag),tag);
  assert.equal(body.children.find(c=>c.tag==='ol').start,3);
  assert.equal(body.children[0].textContent,'Welcome');
  assert.match(body.textContent,/Second with code/);
  assert.match(body.textContent,/<once>/);
  assert.doesNotMatch(body.textContent,/##|\*\*/);
});

test('retains Unicode and plain text and never turns receipt data into active markup',()=>{
  assert.equal(render('D&D — Renée ⚡').body.textContent,'D&D — Renée ⚡');
  const {body,tags}=render('## Local\n\n[link](https://example.invalid/) ![alt](file:///C:/ignored)\n\n</main><script>no()</script>\n<img src=x onerror=no()>');
  assert.equal(tags.some(t=>['img','a','script','iframe','style'].includes(t)),false);
  assert.match(body.textContent,/link alt/);
  assert.match(body.textContent,/<script>no\(\)<\/script>/);
  assert.doesNotMatch(body.textContent,/example\.invalid|ignored/);
});

test('current version has readable, structured release notes',()=>{
  const version=fs.readFileSync(path.join(root,'VERSION'),'utf8').trim();
  const file=path.join(root,'release-notes','v'+version+'.md');
  const {body,tags}=render(fs.readFileSync(file,'utf8'));
  assert.ok(tags.includes('h2') && tags.includes('li') && tags.includes('strong'));
  assert.ok(body.textContent.trim().length>100);
});
