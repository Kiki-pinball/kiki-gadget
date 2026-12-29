// Release text is data, including old updater receipts. Build a read-only
// document from Markdown tokens. No raw HTML, requests, or navigable URLs.
(() => {
  const root = document.getElementById('notes');
  const tags = {paragraph:'p', strong:'strong', em:'em', del:'del', codespan:'code',
    blockquote:'blockquote', br:'br', hr:'hr', list_item:'li'};
  function add(parent, tag) {
    const child = document.createElement(tag);
    parent.append(child);
    return child;
  }
  function render(parent, tokens) {
    for (const t of tokens) {
      if (t.type === 'space') continue;
      if (t.type === 'code') {
        add(add(parent, 'pre'), 'code').textContent = t.text;
      } else if (t.type === 'table') {
        const table = add(parent, 'table');
        const row = (section, cells, tag) => {
          const tr = add(section, 'tr');
          for (const cell of cells) render(add(tr, tag), cell.tokens);
        };
        row(add(table, 'thead'), t.header, 'th');
        const body = add(table, 'tbody');
        for (const cells of t.rows) row(body, cells, 'td');
      } else if (t.type === 'list') {
        const list = add(parent, t.ordered ? 'ol' : 'ul');
        if (t.ordered) list.start = t.start;
        render(list, t.items);
      } else {
        const tag = t.type === 'heading' ? 'h' + t.depth : tags[t.type];
        const target = tag ? add(parent, tag) : parent;
        if (t.type === 'list_item' && t.task) target.append(t.checked ? '☑ ' : '☐ ');
        if (t.tokens) render(target, t.tokens);
        else target.append(t.text ?? '');
      }
    }
  }
  // Retain the readable original if parsing fails or produces no content.
  const page = document.createDocumentFragment();
  render(page, marked.lexer(root.textContent, {gfm:true}));
  if (page.textContent.trim()) {
    root.replaceChildren(page);
    root.classList.add('ready');
  }
})();
