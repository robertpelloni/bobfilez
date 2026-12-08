// cdp.mjs — minimal Chrome DevTools Protocol driver for the live Edge :9222.
// Zero dependencies (Node 24 global WebSocket). Used for the dual-agent
// site audit: attach to the running Edge session without disturbing tabs.
//
// Usage:
//   node scripts/cdp.mjs list
//   node scripts/cdp.mjs eval <urlSubstr> <js-expr>
//   node scripts/cdp.mjs navigate <urlSubstr> <targetUrl>
//   node scripts/cdp.mjs audit <urlSubstr> <routesFile> [settleMs]
//
// Telemetry captured during `audit`: console errors/warnings, uncaught
// exceptions, Log domain entries, and failed/4xx/5xx network requests.

const CDP = "http://127.0.0.1:9222";

async function targets() {
  const r = await fetch(`${CDP}/json/list`);
  return r.json();
}

function findTarget(list, urlSubstr) {
  const t = list.find((t) => t.type === "page" && t.url.includes(urlSubstr));
  if (!t) throw new Error(`no page target matching: ${urlSubstr}`);
  return t;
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

// Pull telemetry events of interest out of the collected buffer.
function summarize(events) {
  const out = { consoleProblems: [], exceptions: [], logEntries: [], networkFailures: [], httpErrors: [] };
  for (const e of events) {
    if (e.method === "Runtime.consoleAPICalled" && ["error", "warning", "assert"].includes(e.params.type)) {
      out.consoleProblems.push({
        type: e.params.type,
        text: (e.params.args || []).map((a) => a.value ?? a.description ?? "").join(" ").slice(0, 400),
      });
    } else if (e.method === "Runtime.exceptionThrown") {
      const d = e.params.exceptionDetails;
      out.exceptions.push({
        text: (d.exception?.description || d.text || "").slice(0, 500),
        url: d.url,
        line: d.lineNumber,
      });
    } else if (e.method === "Log.entryAdded") {
      const l = e.params.entry;
      if (["error", "warning"].includes(l.level)) {
        out.logEntries.push({ level: l.level, source: l.source, text: (l.text || "").slice(0, 300), url: l.url });
      }
    } else if (e.method === "Network.loadingFailed") {
      out.networkFailures.push({
        url: e.params.documentURL || "?",
        error: e.params.errorText,
        type: e.params.type,
      });
    } else if (e.method === "Network.responseReceived") {
      const r = e.params.response;
      if (r.status >= 400) {
        out.httpErrors.push({ url: r.url.slice(0, 200), status: r.status, method: e.params.type });
      }
    }
  }
  return out;
}

const [cmd, ...args] = process.argv.slice(2);

if (cmd === "list") {
  const list = await targets();
  for (const t of list) {
    if (t.type === "page") console.log(`${t.id}  ${t.title.slice(0, 50)}  |  ${t.url.slice(0, 80)}`);
  }
} else if (cmd === "eval") {
  const [pat, js] = args;
  const t = findTarget(await targets(), pat);
  const s = new Session(t.webSocketDebuggerUrl);
  await s.open();
  const r = await s.send("Runtime.evaluate", { expression: js, awaitPromise: true, returnByValue: true });
  console.log(JSON.stringify(r.result?.value ?? r, null, 2).slice(0, 8000));
  s.close();
} else if (cmd === "navigate") {
  const [pat, url] = args;
  const t = findTarget(await targets(), pat);
  const s = new Session(t.webSocketDebuggerUrl);
  await s.open();
  await s.attachTelemetry();
  s.events.length = 0;
  await s.send("Page.navigate", { url });
  await new Promise((r) => setTimeout(r, 4000));
  console.log(JSON.stringify(summarize(s.events), null, 2).slice(0, 8000));
  s.close();
} else if (cmd === "audit") {
  const [pat, routesFile, settleMs = "2500"] = args;
  const fs = await import("node:fs");
  const routes = fs.readFileSync(routesFile, "utf8").split("\n").map((l) => l.trim()).filter(Boolean);
  const t = findTarget(await targets(), pat);
  const s = new Session(t.webSocketDebuggerUrl);
  await s.open();
  await s.attachTelemetry();
  const report = [];
  for (const route of routes) {
    s.events.length = 0;
    await s.send("Page.navigate", { url: route });
    await new Promise((r) => setTimeout(r, Number(settleMs)));
    // Trigger lazy sections: scroll to bottom and back.
    await s.send("Runtime.evaluate", {
      expression: "window.scrollTo(0, document.body.scrollHeight); 'scrolled'",
    }).catch(() => {});
    await new Promise((r) => setTimeout(r, 700));
    const t0 = summarize(s.events);
    report.push({ route, ...t0 });
    const problems = t0.consoleProblems.length + t0.exceptions.length + t0.logEntries.length + t0.networkFailures.length + t0.httpErrors.length;
    console.log(`${problems === 0 ? "PASS" : "WARN"}  ${route}  (issues: ${problems})`);
  }
  fs.writeFileSync("audit_report.json", JSON.stringify(report, null, 2));
  console.log("full report: audit_report.json");
  s.close();
} else {
  console.log("commands: list | eval <urlSubstr> <js> | navigate <urlSubstr> <url> | audit <urlSubstr> <routesFile> [settleMs]");
}
