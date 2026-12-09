// cdp_tab_sweep.mjs — click every React dashboard tab in the live Edge :9222
// session and report per-tab telemetry (console errors/warnings, exceptions,
// Log entries, failed/4xx/5xx network). Companion to cdp.mjs's URL audit:
// SPA tabs are state, not routes, so they need real clicks.
//
// Usage: node scripts/cdp_tab_sweep.mjs <urlSubstr> [settleMs]

const CDP = "http://127.0.0.1:9222";

async function targets() {
  const r = await fetch(`${CDP}/json/list`);
  return r.json();
}

class Session {
  constructor(wsUrl) {
    this.ws = new WebSocket(wsUrl);
    this.id = 0;
    this.pending = new Map();
    this.events = [];
    this.ws.onmessage = (e) => {
      const msg = JSON.parse(e.data);
      if (msg.id && this.pending.has(msg.id)) {
        const { resolve, reject } = this.pending.get(msg.id);
        this.pending.delete(msg.id);
        msg.error ? reject(new Error(JSON.stringify(msg.error))) : resolve(msg.result);
      } else if (msg.method) {
        this.events.push(msg);
      }
    };
  }
  open() {
    return new Promise((res, rej) => {
      this.ws.onopen = res;
      this.ws.onerror = rej;
    });
  }
  send(method, params = {}) {
    const id = ++this.id;
    this.ws.send(JSON.stringify({ id, method, params }));
    return new Promise((resolve, reject) => this.pending.set(id, { resolve, reject }));
  }
  async attachTelemetry() {
    await this.send("Runtime.enable");
    await this.send("Log.enable");
    await this.send("Network.enable");
    await this.send("Page.enable");
  }
  close() {
    this.ws.close();
  }
}

function summarize(events) {
  const issues = [];
  for (const e of events) {
    if (e.method === "Runtime.consoleAPICalled" && ["error", "warning", "assert"].includes(e.params.type)) {
      issues.push(`console.${e.params.type}: ` + (e.params.args || []).map((a) => a.value ?? a.description ?? "").join(" ").slice(0, 300));
    } else if (e.method === "Runtime.exceptionThrown") {
      const d = e.params.exceptionDetails;
      issues.push(`exception: ${(d.exception?.description || d.text || "").slice(0, 400)}`);
    } else if (e.method === "Log.entryAdded") {
      const l = e.params.entry;
      if (["error", "warning"].includes(l.level)) issues.push(`log.${l.level}[${l.source}]: ${(l.text || "").slice(0, 250)}`);
    } else if (e.method === "Network.loadingFailed") {
      issues.push(`net.fail: ${e.params.documentURL || "?"} (${e.params.errorText})`);
    } else if (e.method === "Network.responseReceived" && e.params.response.status >= 400) {
      issues.push(`http.${e.params.response.status}: ${e.params.response.url.slice(0, 150)}`);
    }
  }
  return issues;
}

const [pat, settleMs = "1200"] = process.argv.slice(2);
const list = await targets();
const t = list.find((x) => x.type === "page" && x.url.includes(pat));
if (!t) throw new Error(`no page target matching: ${pat}`);
const s = new Session(t.webSocketDebuggerUrl);
await s.open();
await s.attachTelemetry();

// Known tab-bar labels (the bar's buttons are state, not routes). If a label
// is renamed in the bundle, the sweep reports it MISSING rather than silently
// skipping coverage.
const knownTabs = ["Dashboard", "Scanner", "Duplicates", "Statistics", "Hasher", "Metadata", "Lint", "History", "Ignore Rules", "Search", "Flow", "Scrub", "Similar", "Export", "Organize", "Count", "Delete Dupes"];
const report = [];
for (const label of knownTabs) {
  s.events.length = 0;
  const click = await s.send("Runtime.evaluate", {
    expression: `(() => {
      const btn = Array.from(document.querySelectorAll('button')).find(b => (b.textContent||'').trim() === ${JSON.stringify(label)});
      if (!btn) return 'MISSING';
      btn.click();
      return 'clicked';
    })()`,
    returnByValue: true,
  });
  await new Promise((r) => setTimeout(r, Number(settleMs)));
  // Also scroll to trigger lazy content.
  await s.send("Runtime.evaluate", { expression: "window.scrollTo(0, document.body.scrollHeight); 'ok'" }).catch(() => {});
  await new Promise((r) => setTimeout(r, 300));
  const issues = summarize(s.events);
  const status = click.result?.value === "MISSING" ? "MISSING" : issues.length === 0 ? "PASS" : "WARN";
  report.push({ tab: label, status, issues });
  console.log(`${status}  [${label}]  ${issues.length ? issues.length + " issue(s)" : ""}`);
  for (const i of issues.slice(0, 3)) console.log(`      - ${i}`);
}
const fs = await import("node:fs");
fs.writeFileSync("audit_tabs_report.json", JSON.stringify(report, null, 2));
console.log("full report: audit_tabs_report.json");
s.close();
