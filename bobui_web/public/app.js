async function loadFiles() {
    try {
        const res = await fetch('/api/scan', {
            method: 'POST',
            headers: { 'Content-Type': 'application/json' },
            body: JSON.stringify({ paths: ['.'] })
        });
        // API contract: /api/scan answers a schema_version:2 envelope ({items:[...]}) or an
        // error envelope ({error, error_code}). Older builds returned a bare array. Accept
        // all three shapes and surface errors in the table instead of dying in forEach.
        const data = await res.json();
        const body = document.getElementById('file-body');
        body.replaceChildren();

        if (!res.ok || (data && data.error)) {
            const msg = (data && (data.error || data.error_code)) || ('HTTP ' + res.status);
            const tr = document.createElement('tr');
            const td = document.createElement('td');
            td.colSpan = 3;
            td.textContent = 'Scan failed: ' + msg;
            tr.appendChild(td);
            body.appendChild(tr);
            return;
        }
        // Unwrap: v2 envelope -> items[]; bare array -> itself; anything else -> empty.
        const files = Array.isArray(data) ? data : Array.isArray(data?.items) ? data.items : [];

        files.forEach(f => {
            const tr = document.createElement('tr');
            const name = document.createElement('td');
            name.textContent = String(f.path).split('/').pop();
            const size = document.createElement('td');
            size.textContent = (Number(f.size) / 1024).toFixed(1) + ' KB';
            const mtime = document.createElement('td');
            mtime.textContent = new Date(Number(f.mtime) * 1000).toLocaleDateString();
            tr.append(name, size, mtime);
            body.appendChild(tr);
        });
    } catch (e) {
        console.error("Failed to load files", e);
    }
}

function updateTime() {
    const now = new Date();
    document.getElementById('tray-clock').innerText = now.toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' });
}

// Initial load
loadFiles();
setInterval(updateTime, 1000);
updateTime();
