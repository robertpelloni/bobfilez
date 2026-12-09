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
        body.innerHTML = '';

        if (!res.ok || (data && data.error)) {
            const msg = (data && (data.error || data.error_code)) || ('HTTP ' + res.status);
            body.innerHTML = `<tr><td colspan="3">Scan failed: ${msg}</td></tr>`;
            return;
        }
        // Unwrap: v2 envelope -> items[]; bare array -> itself; anything else -> empty.
        const files = Array.isArray(data) ? data : Array.isArray(data?.items) ? data.items : [];

        files.forEach(f => {
            const tr = document.createElement('tr');
            tr.innerHTML = `
                <td>${f.path.split('/').pop()}</td>
                <td>${(f.size / 1024).toFixed(1)} KB</td>
                <td>${new Date(f.mtime * 1000).toLocaleDateString()}</td>
            `;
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
