// Rendering changes presentation only. Source/copy remain owned by the native host.
(() => {
    const escape = value => value.replace(/[&<>"']/g, ch => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[ch]));
    const root = document.getElementById('content');
    const source = window.workshopSource;
    const highlight = (text, language) => {
        language = language === 'vbs' ? 'vbscript' : language;
        return language && hljs.getLanguage(language)
            ? hljs.highlight(text, {language, ignoreIllegals:true}).value : escape(text);
    };
    marked.use({renderer: {
        // Render authored HTML as text; never execute examples or load remote assets.
        html(token) { return escape(token.text); },
        image(token) { return `<span class="reference">${escape(token.text)}</span>`; },
        link(token) {
            const label = this.parser.parseInline(token.tokens);
            try {
                const url = new URL(token.href,window.workshopBase);
                if (['https:','http:'].includes(url.protocol) && !url.username && !url.password)
                    return `<a class="reference" href="${escape(url.href)}" target="_blank" rel="noopener noreferrer" title="Open in browser">${label}</a>`;
            } catch (_) { /* Keep an invalid destination readable as text. */ }
            return `<span class="reference">${label}</span>`;
        },
        code(token) { return `<pre><code>${highlight(token.text, (token.lang || '').split(/\s/)[0])}</code></pre>`; }
    }});
    if (window.workshopTopic) {
        const data=window.workshopTopic;
        const style=document.createElement('style');
        style.textContent=`
body{padding:24px 28px 36px;background:radial-gradient(ellipse at 95% 0%,color-mix(in srgb,var(--accent) 11%,transparent),transparent 520px)}
main{max-width:900px}.topic-hero{padding:4px 2px 25px}.topic-eyebrow{display:flex;align-items:center;flex-wrap:wrap;gap:10px;color:var(--accent);font-size:11px;letter-spacing:.12em;font-weight:700;text-transform:uppercase}
.topic-kind{color:var(--muted);font-weight:400;letter-spacing:.04em;border-left:1px solid var(--edge);padding-left:10px}.topic-hero h1{font-size:clamp(25px,3.6vw,38px);line-height:1.15;max-width:28ch;margin:14px 0 12px}.topic-summary{max-width:68ch;color:var(--muted);font-size:14px;margin:0 0 18px}
.reading-label{display:flex;justify-content:space-between;gap:12px;font-size:10px;letter-spacing:.1em;text-transform:uppercase;color:var(--muted);margin:0 2px 12px}.document-sections{counter-reset:section;display:grid;gap:18px}.document-section,.code-sheet,.empty-example{min-width:0;border:1px solid color-mix(in srgb,var(--edge) 65%,transparent);border-radius:16px;background:linear-gradient(145deg,color-mix(in srgb,var(--panel) 85%,var(--page)),color-mix(in srgb,var(--panel) 35%,var(--page)));overflow:hidden}
.document-section{padding:24px 28px;counter-increment:section}.document-section>h1,.document-section>h2{display:flex;align-items:baseline;gap:12px;font-size:19px;line-height:1.4;letter-spacing:-.015em;border:0;padding:0;margin:0 0 18px}.document-section>h1::before,.document-section>h2::before{content:counter(section,decimal-leading-zero);font-size:11px;letter-spacing:.05em;color:var(--accent);font-weight:700;flex-shrink:0}.document-section>h3{font-size:16px;color:var(--text)}.document-section>p{max-width:75ch}.document-section>:last-child{margin-bottom:0}.document-section>:first-child{margin-top:0}.document-section li::marker{color:var(--accent)}.document-section li{padding:4px 0 4px 3px}.document-section blockquote{border-radius:0 10px 10px 0;padding:10px 16px;background:color-mix(in srgb,var(--accent) 7%,var(--page))}.document-section pre{background:var(--page);font-size:13px;border-color:color-mix(in srgb,var(--edge) 50%,transparent)}
.code-heading{display:flex;align-items:center;justify-content:space-between;flex-wrap:wrap;gap:8px;padding:13px 20px;border-bottom:1px solid var(--edge);background:color-mix(in srgb,var(--panel) 90%,var(--page));font-size:11px;color:var(--muted)}.code-file{color:var(--text);font-family:var(--code);overflow-wrap:anywhere}.code-sheet pre{margin:0;padding:23px 24px 28px;border:0;border-radius:0;background:color-mix(in srgb,var(--page) 85%,var(--panel));font-size:13px;line-height:1.85}.code-sheet pre code{font-size:inherit}.example-note{display:flex;gap:12px;padding:14px 17px;border:1px solid color-mix(in srgb,var(--accent) 24%,var(--edge));border-radius:12px;background:color-mix(in srgb,var(--accent) 6%,var(--page));margin:0 0 18px;font-size:12px;color:var(--muted)}.example-note strong{color:var(--accent);white-space:nowrap}.empty-example{padding:28px}.empty-example h2{border:0;margin:0 0 8px;font-size:20px}.empty-example p{color:var(--muted);margin:0}.source-caption{margin:20px 3px 0;font-size:10px;color:var(--muted);overflow-wrap:anywhere}
@media(max-width:620px){body{padding:18px 16px 28px}.topic-hero{padding-bottom:21px}.document-section{padding:20px 18px}.document-section>h1,.document-section>h2{font-size:17px}.code-sheet pre{padding:18px 16px;font-size:12px}.example-note{display:block}.example-note strong{display:block;margin-bottom:4px}.reading-label{flex-wrap:wrap;gap:4px}}`;
        document.head.appendChild(style);
        const sections=[];
        if (source && !window.workshopCode) {
            let section='';
            // The workflow references include YAML metadata for authoring tools.
            // Keep it in View source, outside the reading view.
            const body=source.replace(/^---\n[\s\S]*?\n---(?:\n|$)/,'');
            const tokens=marked.lexer(body);
            if (tokens[0]?.type==='heading' && tokens[0].depth===1 &&
                (tokens[0].text===data.title || data.category==='Playing with Kiki')) tokens.shift();
            for (const token of tokens) {
                // Plain-text tool instructions also use standalone uppercase
                // headings. Change their treatment, never their words or source.
                const plainHeading=token.type==='paragraph' && token.text.length<=90 && /^[A-Z][A-Z0-9 /&(),:'’.-]+$/.test(token.text);
                const heading=(token.type==='heading' && token.depth<=2) || plainHeading;
                if (heading && section.trim()) { sections.push(section); section=''; }
                section+=plainHeading ? `<h2>${escape(token.text)}</h2>` : marked.parser([token]);
            }
            if (section.trim()) sections.push(section);
        }
        const filename=data.path.split('/').pop();
        const language=window.workshopLanguage==='json' ? 'JSON' : 'VBScript';
        const content=!source ? '<div class="empty-example"><h2>No code example yet.</h2><p>The guidance is available in the Guidance tab.</p></div>' : window.workshopCode
            ? `<div class="code-sheet"><div class="code-heading"><span class="code-file">${escape(filename)}</span><span>${language} · ${source.trimEnd().split('\n').length} lines</span></div><pre><code>${highlight(source,window.workshopLanguage || 'vbscript')}</code></pre></div>`
            : `<div class="document-sections">${sections.map(section=>`<section class="document-section">${section}</section>`).join('')}</div>`;
        const player=data.category==='Playing with Kiki';
        root.innerHTML=`<header class="topic-hero"><div class="topic-eyebrow">${escape(data.category)}<span class="topic-kind">${data.code ? 'The code' : 'The guidance'}</span></div><h1>${escape(data.title)}</h1><p class="topic-summary">${escape(data.summary)}</p></header>
${data.note ? `<aside class="example-note"><strong>Before using this</strong><span>${escape(data.note)}</span></aside>` : ''}
${player ? '' : `<div class="reading-label"><span>${data.code ? 'Example from the library' : 'Reference'}</span><span>Verbatim source</span></div>`}${content}${player ? '' : `<footer class="source-caption">Source &middot; ${escape(data.path)}</footer>`}`;
    } else if (!source) root.innerHTML = '<p class="empty">No code example yet.</p>';
    else if (window.workshopCode) root.innerHTML = `<pre><code>${highlight(source, window.workshopLanguage || 'vbscript')}</code></pre>`;
    else root.innerHTML = marked.parse(source, {gfm:true, breaks:false});
    window.workshopRendered = true;
})();
