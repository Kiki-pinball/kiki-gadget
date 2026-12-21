// The existing Gadget documents use a local request API. Here the documents
// are inline and the only outbound messages are actions for the owning pane.
(() => {
    const {view, profile, session, bundle, labels} = window.lite;
    const post = action => window.webkit.messageHandlers.kiki.postMessage(action);
    const params = new URLSearchParams({lite:'1', view, profile, fixed:view === 'lights' ? '0' : '1'});
    window.liteSearch = '?' + params;
    let snapshot = {};
    let capture = '';
    const bindings = new Map();
    let historyPanel;
    window.acceptFrame = value => {
        snapshot = value;
        const data = snapshot.switchControl;
        if (!data) return;
        for (const row of data.rows) row.binding = bindings.get(row.id) || '';
        if (capture) data.status = labels.capture;
        if (!historyPanel) return;
        historyPanel.hidden = !data.historyVisible;
        if (data.historyVisible) historyPanel.textContent = data.history.join('\n');
    };
    document.addEventListener('keydown', event => {
        if (view !== 'matrix' || event.repeat || !event.code || event.ctrlKey || event.metaKey || event.altKey) return;
        if (capture) {
            event.preventDefault();
            if (event.code !== 'Escape') {
                for (const [id, key] of bindings) if (key === event.code) bindings.delete(id);
                bindings.set(capture, event.code);
            }
            capture = '';
        } else if (!event.target.matches('input,textarea,select') && snapshot.switchControl) {
            for (const [id, key] of bindings) if (key === event.code) {
                event.preventDefault();
                post('switch:' + snapshot.switchControl.token + ':tap:' + id);
            }
        }
    });
    window.fetch = async path => {
        const url = new URL(path, 'https://localhost/');
        let value;
        switch (url.pathname) {
            case '/api/view-state': value = snapshot; break;
            case '/api/session': value = session; break;
            case '/api/bundle': value = bundle; break;
            case '/api/view-action':
                const action = url.searchParams.get('action');
                const parts = action.split(':');
                if (parts[0] === 'switch') {
                    if (parts[2] === 'bind') capture = parts[3];
                    if (parts[2] === 'unbind') bindings.delete(parts[3]);
                    if (parts[2] === 'release-all') capture = '';
                }
                post(action);
                value = {}; break;
            case '/snapshot': value = snapshot; break;
            default: return new Response('', {status:404});
        }
        return new Response(JSON.stringify(value));
    };
    document.addEventListener('DOMContentLoaded', () => {
        const pin = document.createElement('button');
        pin.textContent = labels.pin;
        pin.onclick = () => {
            post('pin');
            pin.textContent = pin.textContent === labels.pin ? labels.unpin : labels.pin;
        };
        const bar = document.createElement('div');
        bar.className = 'bar';
        bar.style.cssText = 'display:flex;gap:8px;align-items:center;padding:5px 12px;background:#301c3e;color:white';
        const title = document.createElement('strong');
        title.textContent = labels.title;
        title.style.marginRight = 'auto';
        bar.append(title);
        if (view === 'matrix') {
            historyPanel = document.createElement('pre');
            historyPanel.style.cssText = 'overflow:auto;max-height:10em;flex:none';
            historyPanel.hidden = true;
            document.body.append(historyPanel);
        }
        if (view === 'performance') {
            const fps = document.createElement('button');
            const label = () => {fps.textContent = window.lite.overlay ? labels.on : labels.off;};
            label();
            fps.onclick = () => { post('fps'); window.lite.overlay = !window.lite.overlay; label(); };
            bar.append(fps);
            for (const id of ['record','mark']) document.getElementById(id).hidden = true;
            const scope = document.getElementById('scope');
            scope.value = 'gadget';
            scope.closest('label').hidden = true;
        }
        bar.append(pin);
        document.body.prepend(bar);
        if (view === 'lights' && !bundle) {
            document.body.replaceChildren(bar,document.createTextNode(labels.unavailable));
        }
    });
})();
