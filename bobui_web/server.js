const express = require("express");
const { execFile } = require("child_process");
const path = require("path");
const fs = require("fs");

// OCR needs TESSDATA_PREFIX pointing at the staged tessdata.
// Set it here so any launch method (tray, dev_all, manual) gets it,
// not just tray-spawned servers.
const tessdataDir = path.resolve(
	__dirname,
	"..",
	"build-lean-deps",
	"x64-windows",
	"share",
	"tessdata",
);
if (fs.existsSync(tessdataDir) && !process.env.TESSDATA_PREFIX) {
	process.env.TESSDATA_PREFIX = tessdataDir;
}

const app = express();
app.use(express.json());

// Access boundary: this bridge runs destructive filesystem
// operations on behalf of any local web page that can reach
// it. Browsers will happily POST here cross-origin (the
// response is unreadable to them, but the request — and its
// side effects — still land). Only same-host pages may use
// the API: the Host must be a loopback name and, when an
// Origin is present, it must be loopback too. Non-browser
// local clients (curl, tests) send no Origin and pass.
app.use((req, res, next) => {
	const loopback = new Set(["localhost", "127.0.0.1", "::1", "[::1]"]);
	const host = (req.headers.host || "").replace(/:\d+$/, "");
	if (host && !loopback.has(host)) {
		return res.status(403).json({
			schema_version: 2,
			error: "Forbidden host",
			error_code: "FORBIDDEN",
			retryable: false,
		});
	}
	const origin = req.headers.origin;
	if (origin) {
		let hostname = null;
		try {
			hostname = new URL(origin).hostname;
		} catch {
			/* malformed */
		}
		if (!hostname || !loopback.has(hostname.replace(/^\[|\]$/g, ""))) {
			return res.status(403).json({
				schema_version: 2,
				error: "Forbidden origin",
				error_code: "FORBIDDEN",
				retryable: false,
			});
		}
	}
	// Argument-injection guard: bridge "paths" become fo_cli
	// argv, whose global parser would consume a '-'-prefixed
	// entry as an option (e.g. a smuggled --db=). A real path
	// never legitimately starts with '-'; reject it as a
	// bad request rather than let it reprogram the command.
	const badPath = (v) => typeof v === "string" && v.startsWith("-");
	if (req.body && typeof req.body === "object") {
		const candidates = [];
		if (Array.isArray(req.body.paths)) candidates.push(...req.body.paths);
		if (typeof req.body.path === "string") candidates.push(req.body.path);
		if (candidates.some(badPath)) {
			return res.status(400).json({
				schema_version: 2,
				error: "Paths must not start with -",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		}
	}
	next();
});
app.use(express.static(path.join(__dirname, "public")));

const CLI_CANDIDATES = [
	path.resolve(__dirname, "..", "build-msvc", "cli", "fo_cli.exe"),
	path.resolve(__dirname, "..", "build", "cli", "fo_cli.exe"),
	path.resolve(__dirname, "..", "build-mingw", "cli", "fo_cli.exe"),
	path.resolve(__dirname, "..", "build-lean", "cli", "fo_cli.exe"),
];
// Prefer the most recently built binary: a stale build-msvc tree must not
// shadow a fresh build-mingw one (bit us when build-msvc was still v6.3.0
// while source was v6.5.1 and clerk/oracle dispatch was missing).
function pickCli(candidates) {
	let best = null,
		bestMtime = -1;
	for (const c of candidates) {
		try {
			const m = fs.statSync(c).mtimeMs;
			if (m > bestMtime) {
				bestMtime = m;
				best = c;
			}
		} catch {
			/* candidate not built */
		}
	}
	return best || candidates[0];
}
const CLI = pickCli(CLI_CANDIDATES);

// Typed error envelope (docs/JSON_SCHEMA.md): `error` stays a
// human-readable string (the legacy React lane renders it raw),
// joined by a stable machine-readable error_code, retryable, and
// schema_version. Status mapping: CLI usage errors (exit 2) ->
// 400, CLI failures (exit 1) -> 422, timeouts -> 504, anything
// else (spawn failure, missing CLI) -> 500.
function cliError(res, e) {
	if (
		e &&
		e.retryable &&
		!e.timedOut &&
		e.cliCode == null &&
		/Server busy/.test(e.message || "")
	) {
		return res.status(429).json({
			schema_version: 2,
			error: e.message,
			error_code: "OVERLOADED",
			retryable: true,
		});
	}
	// Map CLI exit semantics to HTTP: 2 = usage error, 1 = command
	// failed after valid usage; a timeout outranks both.
	let status = 500;
	let code = "INTERNAL";
	if (e.timedOut) {
		status = 504;
		code = "TIMEOUT";
	} else if (e.cliCode === 2) {
		status = 400;
		code = "USAGE";
	} else if (e.cliCode === 1) {
		status = 422;
		code = "FAILED";
	}
	const body = {
		schema_version: 2,
		error: e.message,
		error_code: code,
		retryable: e.timedOut === true,
	};
	// Partial success (roast round 8): a run that moved 4,990 of
	// 5,000 files and exited 1 printed its per-file JSON before
	// dying. Keep it: the dashboard shows what happened and can
	// offer undo for the part that succeeded, not just a string.
	if (e.partial) body.partial = e.partial;
	res.status(status).json(body);
}

// Bounded subprocess fan-out: a dashboard click storm (or a
// hostile local page that somehow passes the boundary) must
// not spawn unbounded fo_cli processes. Excess requests fail
// fast as retryable overload instead of queueing forever.
let cliInFlight = 0;
const CLI_MAX_IN_FLIGHT = 8;

// fo_cli instances share one SQLite database (fo.db). Concurrent
// invocations race on its lock and can fail spuriously (observed:
// a transient /api/history 500 under parallel bridge load), so every
// CLI invocation -- including the SSE scan stream -- passes through a
// single FIFO gate. The gate is fairness-only serialization; the
// in-flight cap above still fail-fasts overloaded callers instead of
// queueing forever. Each acquire() resolves to its own release(); the
// tail promise advances only when release() runs.
let cliGateTail = Promise.resolve();
function acquireCliGate() {
	const prev = cliGateTail;
	let release;
	cliGateTail = new Promise((r) => {
		release = r;
	});
	return prev.then(() => release);
}

function runCli(args, timeout = 120000) {
	if (!fs.existsSync(CLI)) {
		return Promise.reject(
			new Error(`CLI not found. Looked for: ${CLI_CANDIDATES.join(", ")}`),
		);
	}
	if (cliInFlight >= CLI_MAX_IN_FLIGHT) {
		const e = new Error("Server busy: too many concurrent operations");
		e.cliCode = null;
		e.retryable = true;
		return Promise.reject(e);
	}
	cliInFlight++;
	return acquireCliGate().then(
		(release) =>
			new Promise((resolve, reject) => {
				execFile(
					CLI,
					args,
					{ maxBuffer: 50 * 1024 * 1024, timeout },
					(err, stdout, stderr) => {
						release();
						cliInFlight--;
				if (err && err.killed) {
					const e = new Error("Command timed out");
					e.timedOut = true;
					return reject(e);
				}
						if (err) {
							// Nonzero exit: surface the CLI's own error text. The
							// old resolve-on-any-stdout made failed runs that
							// printed a partial "[]" payload look like empty
							// successes (e.g. vhash on a folder -> HTTP 200 []).
							const detail =
								(stderr || "").trim() || (stdout || "").trim() || err.message;
							const e = new Error(detail);
							e.cliCode = typeof err.code === "number" ? err.code : null;
							// Preserve a JSON payload printed before the
							// failure (partial success) for the envelope.
							try {
								const raw = extractJson(stdout || "");
								if (raw) e.partial = JSON.parse(raw);
							} catch {
								/* payload was not JSON; nothing to keep */
							}
							return reject(e);
						}
						resolve({ stdout: stdout.trim(), stderr: stderr.trim() });
					},
				);
			}),
	);
}

// fo_cli prints service chatter (e.g. "[SwarmHub] ...") to stdout ahead of and
// behind the JSON payload. Extract the payload: start at the first line that
// opens JSON, then cut at the matching close bracket. Log lines open with
// "[Name]"; payload lines open with { or [ (bare counts like "42" have no
// brackets, so fall back to the last non-empty line for those).
function extractJson(stdout) {
	const text = (stdout || "").trim();
	if (!text) return text;
	const lines = text.split(/\r?\n/);
	let start = -1;
	for (let i = 0; i < lines.length; i++) {
		const l = lines[i];
		if (/^\s*\{/.test(l) || /^\s*\[$/.test(l) || /^\s*\[[{"\d\s\]]/.test(l)) {
			if (/^\s*\[[A-Za-z][A-Za-z0-9 _-]{0,39}\](\s|$)/.test(l)) continue;
			start = i;
			break;
		}
	}
	if (start < 0) {
		for (let i = lines.length - 1; i >= 0; i--) {
			const l = lines[i].trim();
			if (!l) continue;
			if (/^\[[A-Za-z][A-Za-z0-9 _-]{0,39}\](\s|$)/.test(l)) continue;
			return l;
		}
		return "";
	}
	const candidate = lines.slice(start).join("\n").trim();
	let depth = 0,
		inStr = false,
		esc = false;
	for (let i = 0; i < candidate.length; i++) {
		const c = candidate[i];
		if (inStr) {
			if (esc) esc = false;
			else if (c === "\\") esc = true;
			else if (c === '"') inStr = false;
		} else if (c === '"') {
			inStr = true;
		} else if (c === "{" || c === "[") {
			depth++;
		} else if (c === "}" || c === "]") {
			depth--;
			if (depth === 0) return candidate.slice(0, i + 1);
		}
	}
	return candidate;
}
app.get("/api/health", async (_req, res) => {
	res.json({
		schema_version: 2,
		ok: true,
		cli: CLI,
		cliExists: fs.existsSync(CLI),
		frontendLanes: [
			"classic-web",
			"react-web",
			"qt",
			"bobui",
			"juce",
			"btk",
			"bobgui",
		],
	});
});

// ── Scan ──
app.post("/api/scan", async (req, res) => {
	try {
		const {
			paths = [],
			exts,
			minSize,
			maxSize,
			exclude,
			recursive = true,
			followSymlinks = false,
		} = req.body;
		if (!paths.length)
			return res.status(400).json({
				schema_version: 2,
				error: "No paths provided",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const args = ["scan", "--format=json", ...paths];
		if (exts) args.push(`--ext=${exts}`);
		if (minSize) args.push(`--min-size=${minSize}`);
		if (maxSize) args.push(`--max-size=${maxSize}`);
		if (exclude) {
			for (const p of exclude) args.push(`--exclude=${p}`);
		}
		if (!recursive) args.push("--no-recursive");
		if (followSymlinks) args.push("--follow-symlinks");
		const { stdout } = await runCli(args);
		res.json(
			JSON.parse(extractJson(stdout) || '{"schema_version":2,"items":[]}'),
		);
	} catch (e) {
		cliError(res, e);
	}
});

// ── Duplicates ──
app.post("/api/duplicates", async (req, res) => {
	try {
		const {
			paths = [],
			mode = "fast",
			threads = 1,
			exts,
			minSize,
			maxSize,
			exclude,
			recursive = true,
			followSymlinks = false,
		} = req.body;
		if (!paths.length)
			return res.status(400).json({
				schema_version: 2,
				error: "No paths provided",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const args = [
			"duplicates",
			"--format=json",
			`--mode=${mode}`,
			`--threads=${threads}`,
			...paths,
		];
		if (exts) args.push(`--ext=${exts}`);
		if (minSize) args.push(`--min-size=${minSize}`);
		if (maxSize) args.push(`--max-size=${maxSize}`);
		if (exclude) {
			for (const p of exclude) args.push(`--exclude=${p}`);
		}
		if (!recursive) args.push("--no-recursive");
		if (followSymlinks) args.push("--follow-symlinks");
		const { stdout } = await runCli(args);
		res.json(
			JSON.parse(extractJson(stdout) || '{"schema_version":2,"items":[]}'),
		);
	} catch (e) {
		cliError(res, e);
	}
});

// ── Stats ──
app.post("/api/stats", async (req, res) => {
	try {
		const { paths = [] } = req.body;
		if (!paths.length)
			return res.status(400).json({
				schema_version: 2,
				error: "No paths provided",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const args = ["stats", "--format=json", ...paths];
		const { stdout } = await runCli(args);
		res.json(JSON.parse(extractJson(stdout) || '{"schema_version":2}'));
	} catch (e) {
		cliError(res, e);
	}
});

// ── Hash ──
app.post("/api/hash", async (req, res) => {
	try {
		const {
			paths = [],
			threads = 1,
			useAdsCache = false,
			hashLimitMb = "",
		} = req.body;
		if (!paths.length)
			return res.status(400).json({
				schema_version: 2,
				error: "No paths provided",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const args = ["hash", "--format=json", `--threads=${threads}`, ...paths];
		if (useAdsCache) args.push("--use-ads-cache");
		if (hashLimitMb) args.push(`--hash-limit-mb=${hashLimitMb}`);
		const { stdout } = await runCli(args);
		res.json(
			JSON.parse(extractJson(stdout) || '{"schema_version":2,"items":[]}'),
		);
	} catch (e) {
		cliError(res, e);
	}
});

// ── Metadata ──
app.post("/api/metadata", async (req, res) => {
	try {
		const { paths = [], exts } = req.body;
		if (!paths.length)
			return res.status(400).json({
				schema_version: 2,
				error: "No paths provided",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const args = ["metadata", "--format=json", ...paths];
		if (exts) args.push(`--ext=${exts}`);
		const { stdout } = await runCli(args);
		res.json(
			JSON.parse(extractJson(stdout) || '{"schema_version":2,"items":[]}'),
		);
	} catch (e) {
		cliError(res, e);
	}
});

// NOTE: there is deliberately no raw /api/delete endpoint. It used to
// unlink arbitrary paths from the request body with no journal or
// audit record, and no frontend called it (the unified page deletes
// only via the dry-run-first /api/delete-duplicates). Retired in
// v6.5.47; do not re-add without journaling through fo_cli.

// ── History ──
app.get("/api/history", async (_req, res) => {
	try {
		const args = ["history", "--format=json"];
		const { stdout } = await runCli(args);
		res.json(
			JSON.parse(extractJson(stdout) || '{"schema_version":2,"items":[]}'),
		);
	} catch (e) {
		cliError(res, e);
	}
});

// ── Ignore rules ──
app.get("/api/ignore", async (_req, res) => {
	try {
		const { stdout } = await runCli(["ignore", "--format=json"]);
		res.json(
			JSON.parse(extractJson(stdout) || '{"schema_version":2,"items":[]}'),
		);
	} catch (e) {
		cliError(res, e);
	}
});

app.post("/api/ignore/add", async (req, res) => {
	try {
		const { pattern, reason = "" } = req.body;
		if (!pattern)
			return res.status(400).json({
				schema_version: 2,
				error: "No pattern",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const args = ["ignore", "add", pattern];
		if (reason) args.push(reason);
		await runCli(args);
		res.json({ schema_version: 2, success: true, pattern });
	} catch (e) {
		cliError(res, e);
	}
});

app.post("/api/ignore/remove", async (req, res) => {
	try {
		const { pattern } = req.body;
		if (!pattern)
			return res.status(400).json({
				schema_version: 2,
				error: "No pattern",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		await runCli(["ignore", "remove", pattern]);
		res.json({ schema_version: 2, success: true, pattern });
	} catch (e) {
		cliError(res, e);
	}
});

// ── Lint ──
app.post("/api/lint", async (req, res) => {
	try {
		const { paths = [] } = req.body;
		if (!paths.length)
			return res.status(400).json({
				schema_version: 2,
				error: "No paths provided",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const args = ["lint", "--format=json", ...paths];
		const { stdout } = await runCli(args);
		res.json(
			JSON.parse(extractJson(stdout) || '{"schema_version":2,"items":[]}'),
		);
	} catch (e) {
		cliError(res, e);
	}
});

// ── Count (quick) ──
app.post("/api/count", async (req, res) => {
	try {
		const { paths = [] } = req.body;
		if (!paths.length)
			return res.status(400).json({
				schema_version: 2,
				error: "No paths",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const { stdout } = await runCli(["scan", "--count", ...paths]);
		res.json({
			schema_version: 2,
			count: parseInt(extractJson(stdout), 10) || 0,
		});
	} catch (e) {
		cliError(res, e);
	}
});

// ── Prune (v3.0.0 feature) ──
app.post("/api/prune", async (req, res) => {
	try {
		const { paths = [] } = req.body;
		if (!paths.length)
			return res.status(400).json({
				schema_version: 2,
				error: "No paths",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const { stdout } = await runCli(["stats", "--prune", ...paths]);
		res.json({ schema_version: 2, success: true, details: stdout });
	} catch (e) {
		cliError(res, e);
	}
});

// ── Forensic audit ledger (persistent fo_cli audit query) ──
app.get("/api/audit", async (req, res) => {
	try {
		const limit = Math.min(
			Math.max(parseInt(req.query.limit, 10) || 50, 1),
			1000,
		);
		const { stdout } = await runCli(
			["audit", "--format=json", `--limit=${limit}`],
			30000,
		);
		res.json(
			JSON.parse(
				extractJson(stdout) ||
					'{"schema_version":2,"verified":false,"count":0,"entries":[]}',
			),
		);
	} catch (e) {
		cliError(res, e);
	}
});

// ── Flow (OmniFlow Automation) ──
app.get("/api/flow/list", async (req, res) => {
	// Optional ?db= targets a specific workflow database (same --db=
	// convention as save/run); omitted = the CLI default. All three flow
	// routes accept it so a UI can address one workflow store end-to-end.
	try {
		const args = ["flow", "list", "--format=json"];
		if (req.query && typeof req.query.db === "string" && req.query.db)
			args.push(`--db=${req.query.db}`);
		const { stdout } = await runCli(args);
		res.json(
			JSON.parse(extractJson(stdout) || '{"schema_version":2,"workflows":[]}'),
		);
	} catch (e) {
		cliError(res, e);
	}
});

app.post("/api/flow/save", async (req, res) => {
	// Persists the in-memory workflow set to the SQLite db (v6.5.158
	// engine seam). Optional `db` follows the CLI --db= convention; the
	// CLI's default is its own database path when omitted.
	try {
		const args = ["flow", "save", "--format=json"];
		if (req.body && typeof req.body.db === "string" && req.body.db)
			args.push(`--db=${req.body.db}`);
		const { stdout } = await runCli(args);
		res.json(
			JSON.parse(extractJson(stdout) || '{"schema_version":2,"success":false}'),
		);
	} catch (e) {
		cliError(res, e);
	}
});

app.post("/api/flow/run", async (req, res) => {
	try {
		const { workflow_id, payload_path } = req.body;
		if (!workflow_id || !payload_path)
			return res.status(400).json({
				schema_version: 2,
				error: "workflow_id and payload_path required",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const args = [
			"flow",
			"run",
			workflow_id,
			payload_path,
			"--format=json",
		];
		if (typeof req.body.db === "string" && req.body.db)
			args.push(`--db=${req.body.db}`);
		const { stdout } = await runCli(args);
		res.json(
			JSON.parse(extractJson(stdout) || '{"schema_version":2,"success":false}'),
		);
	} catch (e) {
		cliError(res, e);
	}
});

// ── Scrub (Integrity Verification) ──
app.post("/api/scrub", async (req, res) => {
	try {
		const { paths = [] } = req.body;
		if (!paths.length)
			return res.status(400).json({
				schema_version: 2,
				error: "No paths provided",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const { stdout } = await runCli(["scrub", "--format=json", ...paths]);
		res.json(
			JSON.parse(
				extractJson(stdout) || '{"schema_version":2,"scanned":0,"corrupted":0}',
			),
		);
	} catch (e) {
		cliError(res, e);
	}
});

// ── Search ──
app.post("/api/search", async (req, res) => {
	try {
		const {
			query,
			paths = [],
			content = false,
			regex = false,
			wildcard = false,
			caseSensitive = false,
			wholeWord = false,
			invert = false,
			maxResults,
			exts,
		} = req.body;
		if (!query)
			return res.status(400).json({
				schema_version: 2,
				error: "No query provided",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const args = ["search", query, "--format=json"];
		if (content) args.push("--content");
		if (regex) args.push("--regex");
		if (wildcard) args.push("--wildcard");
		if (caseSensitive) args.push("--case-sensitive");
		if (wholeWord) args.push("--whole-word");
		if (invert) args.push("--invert");
		// Extension-class filter (Everything-style chips fill this with a
		// whole class like "jpg,png,pdf"). fo_cli --ext= takes a
		// comma-separated list; forward it only when non-empty so an
		// unfiltered search keeps its all-types default.
		if (exts) {
			const list = Array.isArray(exts) ? exts.join(",") : String(exts);
			if (list.trim()) args.push(`--ext=${list.trim()}`);
		}
		if (maxResults) args.push(`--max-results=${parseInt(maxResults, 10) || 0}`);
		args.push(...paths);
		const { stdout } = await runCli(args);
		res.json(
			JSON.parse(extractJson(stdout) || '{"schema_version":2,"results":[]}'),
		);
	} catch (e) {
		cliError(res, e);
	}
});

// ── Export ──
app.post("/api/export", async (req, res) => {
	try {
		const { paths = [], format = "json", thumbnails = false } = req.body;
		if (!paths.length)
			return res.status(400).json({
				schema_version: 2,
				error: "No paths provided",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const args = ["export", `--format=${format}`, ...paths];
		if (thumbnails && format === "html") args.push("--thumbnails");
		const { stdout } = await runCli(args);
		if (format === "json") {
			res.json(JSON.parse(extractJson(stdout) || '{"schema_version":2}'));
		} else {
			res.type(format === "csv" ? "text/csv" : "text/html").send(stdout);
		}
	} catch (e) {
		cliError(res, e);
	}
});

// ── Organize (Dry Run) ──
app.post("/api/organize", async (req, res) => {
	try {
		const { paths = [], rule = "", dryRun = true } = req.body;
		if (!paths.length || !rule)
			return res.status(400).json({
				schema_version: 2,
				error: "paths and rule required",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		// Preview-first like rename/delete-duplicates: only an
		// explicit dryRun:false applies moves (journaled, so
		// /api/undo can reverse the batch). One call per folder
		// with --dest rooted at that folder: organize
		// destinations are CWD-relative by contract, and this
		// server's CWD is bobui_web/ - sorting "into the folder
		// being organized" is the only sane dashboard meaning.
		const combined = {
			schema_version: 2,
			dry_run: !!dryRun,
			moves: [],
			failed: 0,
		};
		let firstError = null;
		for (const p of paths) {
			const args = [
				"organize",
				`--rule=${rule}`,
				`--dest=${p}`,
				"--format=json",
				p,
			];
			if (dryRun) args.push("--dry-run");
			else args.push("--apply");
			try {
				const { stdout } = await runCli(args);
				const part = JSON.parse(extractJson(stdout) || '{"moves":[]}');
				if (Array.isArray(part.moves)) combined.moves.push(...part.moves);
				if (typeof part.failed === "number") combined.failed += part.failed;
			} catch (e) {
				// Salvage this path's partial JSON (per-file
				// payload printed before the failure), then keep
				// going: other folders are independent.
				if (e.partial) {
					if (Array.isArray(e.partial.moves))
						combined.moves.push(...e.partial.moves);
					combined.failed +=
						typeof e.partial.failed === "number" ? e.partial.failed : 1;
				} else {
					combined.failed += 1;
				}
				if (!firstError) firstError = e;
			}
		}
		if (firstError && combined.moves.length === 0) throw firstError;
		if (firstError) {
			// Some folders applied, some failed: the envelope
			// reports failure but keeps the applied payload.
			const e = new Error(firstError.message);
			e.cliCode = 1;
			e.partial = combined;
			return cliError(res, e);
		}
		res.json(combined);
	} catch (e) {
		cliError(res, e);
	}
});

// ── Vault ──
// Vault bridges call the real fo_cli vault-* commands (AES-256-GCM via
// VaultManager). Builds without OpenSSL fail honestly (CLI exit 1 → 500
// with the CLI message) instead of the old blanket 501.
async function vaultRun(res, cliArgs) {
	const { stdout } = await runCli(cliArgs, 60000);
	res.json({ schema_version: 2, success: true, raw: stdout });
}
app.post("/api/vault/init", async (req, res) => {
	try {
		const { vaultPath = "", password = "" } = req.body;
		if (!vaultPath || !password)
			return res.status(400).json({
				schema_version: 2,
				error: "vaultPath and password required",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		await vaultRun(res, ["vault-init", vaultPath, password]);
	} catch (e) {
		cliError(res, e);
	}
});

app.post("/api/vault/lock", async (req, res) => {
	try {
		const { vaultPath = "", password = "", file = "" } = req.body;
		if (!vaultPath || !password || !file)
			return res.status(400).json({
				schema_version: 2,
				error: "vaultPath, password, and file required",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		await vaultRun(res, ["vault-lock", vaultPath, password, file]);
	} catch (e) {
		cliError(res, e);
	}
});

app.post("/api/vault/unlock", async (req, res) => {
	try {
		const { vaultPath = "", password = "", vaultId = "", dest = "" } = req.body;
		if (!vaultPath || !password || !vaultId || !dest)
			return res.status(400).json({
				schema_version: 2,
				error: "vaultPath, password, vaultId, and dest required",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		await vaultRun(res, ["vault-unlock", vaultPath, password, vaultId, dest]);
	} catch (e) {
		cliError(res, e);
	}
});

app.post("/api/vault/list", async (req, res) => {
	try {
		const { vaultPath = "", password = "" } = req.body;
		if (!vaultPath || !password)
			return res.status(400).json({
				schema_version: 2,
				error: "vaultPath and password required",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		await vaultRun(res, ["vault-list", vaultPath, password]);
	} catch (e) {
		cliError(res, e);
	}
});

app.post("/api/delete-duplicates", async (req, res) => {
	try {
		// Accept both shapes: `paths: [...]` (what every other
		// bridge route takes) and `path: <dir>` (what this route
		// historically took and both UIs send). Normalize once;
		// the response shape is unchanged for single-folder calls.
		const { path: singlePath, paths: pathList, dryRun = true, keep = "oldest" } = req.body;
		const folders = [
			...(Array.isArray(pathList) ? pathList : []),
			...(typeof singlePath === "string" && singlePath ? [singlePath] : []),
		].filter((p) => typeof p === "string" && p.length > 0);
		if (!folders.length)
			return res.status(400).json({
				schema_version: 2,
				error: "path (or paths) required",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		// fo_cli delete-duplicates acts on duplicate groups stored
		// by the last `duplicates` run (scoped to the given roots).
		// The card takes only folders, so populate the groups for
		// each first - otherwise a fresh folder silently reports
		// deleted:0 and looks like a successful no-op cleanup.
		const combined = {
			schema_version: 2,
			dry_run: !!dryRun,
			strategy: keep,
			groups: 0,
			kept: 0,
			deleted: 0,
			failed: 0,
			skipped: 0,
			results: [],
		};
		for (const dirPath of folders) {
			await runCli(["duplicates", "--format=json", dirPath]);
			const args = [
				"delete-duplicates",
				"--format=json",
				`--keep=${keep}`,
				dirPath,
			];
			// CLI is preview-by-default (safety pass): only an
			// explicit --apply quarantines files into to-delete/.
			if (dryRun) args.push("--dry-run");
			else args.push("--apply");
			const { stdout } = await runCli(args);
			const part = JSON.parse(extractJson(stdout) || '{"schema_version":2}');
			if (typeof part.to_delete === "string" && !combined.to_delete)
				combined.to_delete = part.to_delete;
			for (const k of ["groups", "kept", "deleted", "failed", "skipped"]) {
				if (typeof part[k] === "number") combined[k] += part[k];
			}
			if (Array.isArray(part.results)) combined.results.push(...part.results);
		}
		res.json(combined);
	} catch (e) {
		cliError(res, e);
	}
});

// ── Consolidated-UI Phase 1: missing CLI bridges (added 2026-11-03) ──
app.get("/api/modules", async (_req, res) => {
	try {
		const { stdout } = await runCli(["--modules"]);
		res.json({ schema_version: 2, raw: stdout });
	} catch (e) {
		cliError(res, e);
	}
});
app.post("/api/ocr", async (req, res) => {
	try {
		const { paths = [] } = req.body;
		if (!paths.length)
			return res.status(400).json({
				schema_version: 2,
				error: "No paths provided",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const { stdout } = await runCli(["ocr", "--format=json", ...paths]);
		try {
			res.json(
				JSON.parse(extractJson(stdout) || '{"schema_version":2,"items":[]}'),
			);
		} catch {
			res.json({ schema_version: 2, raw: stdout });
		}
	} catch (e) {
		cliError(res, e);
	}
});
app.post("/api/similar", async (req, res) => {
	try {
		const { paths = [], threshold = 10, phashAlgo = "dhash" } = req.body;
		if (!paths.length)
			return res.status(400).json({
				schema_version: 2,
				error: "No paths provided",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		// The card promises pairwise comparison inside the given
		// folders, but fo_cli similar answers ONE query image
		// against stored dhash records (from hash --hasher=dhash).
		// Compose the two: dhash-hash every path, then query each
		// candidate and merge unique pairs inside the candidate
		// set. Without the hashing pass a fresh folder silently
		// matched nothing.
		const candidates = new Set();
		let firstError = null;
		for (const p of paths) {
			try {
				const { stdout } = await runCli([
					"hash",
					"--hasher=dhash",
					"--format=json",
					p,
				]);
				const part = JSON.parse(extractJson(stdout) || '{"items":[]}');
				for (const it of part.items || []) if (it.path) candidates.add(it.path);
			} catch (e) {
				// Mixed folders exit 1 when any file cannot be
				// dhash-ed (every non-image); the hashed items
				// ride along as the error's partial payload.
				if (e.partial && Array.isArray(e.partial.items)) {
					for (const it of e.partial.items)
						if (it.path) candidates.add(it.path);
				} else if (!firstError) {
					firstError = e;
				}
			}
		}
		if (firstError && candidates.size === 0) throw firstError;
		const MAX_CANDIDATES = 60;
		const list = [...candidates];
		const truncated = list.length > MAX_CANDIDATES;
		const inSet = new Set(list.slice(0, MAX_CANDIDATES));
		const pairKeys = new Set();
		const pairs = [];
		for (const file of inSet) {
			const { stdout } = await runCli([
				"similar",
				"--format=json",
				`--threshold=${parseInt(threshold, 10) || 10}`,
				`--phash=${phashAlgo}`,
				file,
			]);
			const part = JSON.parse(extractJson(stdout) || '{"matches":[]}');
			for (const m of part.matches || []) {
				if (!m.path || m.path === file || !inSet.has(m.path)) continue;
				const a = file < m.path ? file : m.path;
				const b = file < m.path ? m.path : file;
				const key = `${a}\n${b}`;
				if (!pairKeys.has(key)) {
					pairKeys.add(key);
					pairs.push({ a, b });
				}
			}
		}
		res.json({ schema_version: 2, candidates: inSet.size, truncated, pairs });
	} catch (e) {
		cliError(res, e);
	}
});
app.post("/api/vhash", async (req, res) => {
	try {
		const { paths = [] } = req.body;
		if (!paths.length)
			return res.status(400).json({
				schema_version: 2,
				error: "No paths provided",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const { stdout } = await runCli(["vhash", "--format=json", ...paths]);
		try {
			res.json(
				JSON.parse(extractJson(stdout) || '{"schema_version":2,"items":[]}'),
			);
		} catch {
			res.json({ schema_version: 2, raw: stdout });
		}
	} catch (e) {
		cliError(res, e);
	}
});
app.post("/api/afingerprint", async (req, res) => {
	try {
		const { paths = [] } = req.body;
		if (!paths.length)
			return res.status(400).json({
				schema_version: 2,
				error: "No paths provided",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const { stdout } = await runCli([
			"afingerprint",
			"--format=json",
			...paths,
		]);
		try {
			res.json(
				JSON.parse(extractJson(stdout) || '{"schema_version":2,"items":[]}'),
			);
		} catch {
			res.json({ schema_version: 2, raw: stdout });
		}
	} catch (e) {
		cliError(res, e);
	}
});
app.post("/api/classify", async (req, res) => {
	try {
		const { paths = [] } = req.body;
		if (!paths.length)
			return res.status(400).json({
				schema_version: 2,
				error: "No paths provided",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const { stdout } = await runCli(["classify", "--format=json", ...paths]);
		try {
			res.json(
				JSON.parse(extractJson(stdout) || '{"schema_version":2,"items":[]}'),
			);
		} catch {
			res.json({ schema_version: 2, raw: stdout });
		}
	} catch (e) {
		cliError(res, e);
	}
});
app.post("/api/rename", async (req, res) => {
	try {
		const { paths = [], pattern = "", dryRun = true } = req.body;
		if (!paths.length || !pattern)
			return res.status(400).json({
				schema_version: 2,
				error: "paths and pattern required",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const args = ["rename", `--pattern=${pattern}`, "--format=json", ...paths];
		if (dryRun) args.push("--dry-run");
		else args.push("--apply");
		const { stdout } = await runCli(args);
		try {
			res.json(
				JSON.parse(extractJson(stdout) || '{"schema_version":2,"moves":[]}'),
			);
		} catch {
			res.json({ schema_version: 2, raw: stdout });
		}
	} catch (e) {
		cliError(res, e);
	}
});
// ── Content find & replace (grepWin/dnGrep parity) ──
// Preview-first like the rest of the mutating family: dryRun:false
// applies, and the CLI always writes .bak backups first so applied
// changes stay reversible.
app.post("/api/replace", async (req, res) => {
	try {
		const {
			paths = [],
			find = "",
			replace = "",
			regex = false,
			caseSensitive = false,
			wholeWord = false,
			firstOnly = false,
			dryRun = true,
		} = req.body;
		if (!paths.length || !find)
			return res.status(400).json({
				schema_version: 2,
				error: "paths and find required",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const args = [
			"replace",
			`--find=${find}`,
			`--replace=${replace}`,
			"--format=json",
		];
		if (regex) args.push("--regex");
		if (caseSensitive) args.push("--case-sensitive");
		if (wholeWord) args.push("--whole-word");
		if (firstOnly) args.push("--first-only");
		if (dryRun) args.push("--dry-run");
		else args.push("--apply");
		args.push(...paths);
		const { stdout } = await runCli(args);
		try {
			res.json(
				JSON.parse(
					extractJson(stdout) || '{"schema_version":2,"results":[]}',
				),
			);
		} catch {
			res.json({ schema_version: 2, raw: stdout });
		}
	} catch (e) {
		cliError(res, e);
	}
});
app.post("/api/rename-batch", async (req, res) => {
	try {
		const {
			paths = [],
			find = "",
			replace = "",
			regex = false,
			dryRun = true,
		} = req.body;
		if (!paths.length)
			return res.status(400).json({
				schema_version: 2,
				error: "No paths provided",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		if (!find)
			return res.status(400).json({
				schema_version: 2,
				error: "find text required",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const args = [
			"rename-batch",
			"--format=json",
			`--find=${find}`,
			`--replace=${replace}`,
			...paths,
		];
		if (regex) args.push("--regex");
		if (dryRun) args.push("--dry-run");
		else args.push("--apply");
		const { stdout } = await runCli(args);
		try {
			res.json(
				JSON.parse(extractJson(stdout) || '{"schema_version":2,"moves":[]}'),
			);
		} catch {
			res.json({ schema_version: 2, raw: stdout });
		}
	} catch (e) {
		cliError(res, e);
	}
});
app.post("/api/convert", async (req, res) => {
	try {
		const { files = [], to = "", quality = "" } = req.body;
		if (!files.length || !to)
			return res.status(400).json({
				schema_version: 2,
				error: "files and target format required",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const args = ["convert", `--to=${to}`, "--format=json"];
		if (quality) args.push(`--quality=${quality}`);
		args.push(...files);
		const { stdout } = await runCli(args);
		try {
			res.json(
				JSON.parse(
					extractJson(stdout) || '{"schema_version":2,"success":false}',
				),
			);
		} catch {
			res.json({ schema_version: 2, raw: stdout });
		}
	} catch (e) {
		cliError(res, e);
	}
});
app.post("/api/undo", async (req, res) => {
	try {
		// Two explicit escapes behind a delete batch (which plain
		// undo refuses): `restore` reverses the quarantine —
		// delete-duplicates never hard-deletes, so the bytes sit in
		// to-delete/ and go back to their original paths — and
		// `dismiss` acknowledges the batch without restoring it.
		// Without a UI path for either, one applied delete-duplicates
		// would block every later undo behind the refusal forever.
		const dismiss = !!(req.body && req.body.dismiss);
		const restore = !!(req.body && req.body.restore);
		let undoArgs = ["undo", "--format=json"];
		if (dismiss) undoArgs = ["undo", "--dismiss", "--format=json"];
		else if (restore) undoArgs = ["undo", "--restore", "--format=json"];
		const { stdout } = await runCli(undoArgs);
		try {
			res.json(
				JSON.parse(
					extractJson(stdout) || '{"schema_version":2,"success":false}',
				),
			);
		} catch {
			res.json({ schema_version: 2, raw: stdout });
		}
	} catch (e) {
		cliError(res, e);
	}
});
app.post("/api/clerk", async (_req, res) => {
	try {
		// fo_cli clerk only supports `start <inbox> <archive>` (blocking
		// listener, never launched from HTTP) and `status` (plain text).
		// The old bridge sent `clerk --format=json <paths>` which always
		// usage-errored; map the dashboard card to the honest status probe.
		const { stdout } = await runCli(["clerk", "status"], 30000);
		res.json({
			schema_version: 2,
			raw: stdout,
			note: "Live filing: run `fo_cli clerk start <inbox> <archive>` in a terminal.",
		});
	} catch (e) {
		cliError(res, e);
	}
});
app.post("/api/oracle", async (req, res) => {
	try {
		const { question = "" } = req.body;
		if (!question)
			return res.status(400).json({
				schema_version: 2,
				error: "question required",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		// fo_cli oracle takes a bare query and prints plain text (no JSON
		// mode, no path args); forward only the question.
		const { stdout } = await runCli(["oracle", question], 300000);
		res.json({ schema_version: 2, answer: stdout, raw: stdout });
	} catch (e) {
		cliError(res, e);
	}
});
// ── Daemon management for Clerk/Watch (spawn as background processes) ──
const daemons = {}; // name -> child process

function daemonStatus(name) {
	const proc = daemons[name];
	return {
		schema_version: 2,
		name,
		running: proc ? proc.exitCode === null && !proc.killed : false,
		pid: proc ? proc.pid : null,
	};
}

app.post("/api/clerk/start", async (req, res) => {
	try {
		const { inbox = "", archive = "" } = req.body || {};
		if (!inbox || !archive) {
			return res
				.status(400)
				.json({
					schema_version: 2,
					error: "inbox and archive paths required",
					error_code: "BAD_REQUEST",
					retryable: false,
				});
		}
		if (daemons.clerk && daemons.clerk.exitCode === null) {
			return res.json({
				schema_version: 2,
				success: true,
				note: "Clerk already running",
				...daemonStatus("clerk"),
			});
		}
		daemons.clerk = require("child_process").spawn(
			CLI,
			["clerk", "start", inbox, archive],
			{
				stdio: ["ignore", "pipe", "pipe"],
				detached: false,
			},
		);
		daemons.clerk.stdout.on("data", (d) =>
			console.log("[clerk]", d.toString().trim()),
		);
		daemons.clerk.stderr.on("data", (d) =>
			console.log("[clerk]", d.toString().trim()),
		);
		res.json({
			schema_version: 2,
			success: true,
			note: "Clerk started in background",
			...daemonStatus("clerk"),
		});
	} catch (e) {
		cliError(res, e);
	}
});

app.post("/api/clerk/stop", async (_req, res) => {
	if (daemons.clerk && daemons.clerk.exitCode === null) {
		daemons.clerk.kill();
		res.json({ schema_version: 2, success: true, note: "Clerk stopped" });
	} else {
		res.json({
			schema_version: 2,
			success: true,
			note: "Clerk was not running",
		});
	}
});

app.post("/api/watch/start", async (req, res) => {
	try {
		const { paths = [], debounce = 500 } = req.body || {};
		if (!paths.length) {
			return res
				.status(400)
				.json({
					schema_version: 2,
					error: "paths required",
					error_code: "BAD_REQUEST",
					retryable: false,
				});
		}
		if (daemons.watch && daemons.watch.exitCode === null) {
			return res.json({
				schema_version: 2,
				success: true,
				note: "Watcher already running",
				...daemonStatus("watch"),
			});
		}
		const args = ["watch", ...paths, `--debounce=${debounce}`];
		daemons.watch = require("child_process").spawn(CLI, args, {
			stdio: ["ignore", "pipe", "pipe"],
			detached: false,
		});
		daemons.watch.stdout.on("data", (d) =>
			console.log("[watch]", d.toString().trim()),
		);
		daemons.watch.stderr.on("data", (d) =>
			console.log("[watch]", d.toString().trim()),
		);
		res.json({
			schema_version: 2,
			success: true,
			note: "Watcher started in background",
			...daemonStatus("watch"),
		});
	} catch (e) {
		cliError(res, e);
	}
});

app.post("/api/watch/stop", async (_req, res) => {
	if (daemons.watch && daemons.watch.exitCode === null) {
		daemons.watch.kill();
		res.json({ schema_version: 2, success: true, note: "Watcher stopped" });
	} else {
		res.json({
			schema_version: 2,
			success: true,
			note: "Watcher was not running",
		});
	}
});

app.get("/api/watch/status", async (_req, res) => {
	try {
		// fo_cli watch publishes a heartbeat; watch-status reads it
		// non-blockingly and reports watching:false when stale/absent.
		const { stdout } = await runCli(["watch-status", "--format=json"], 30000);
		try {
			res.json(
				JSON.parse(
					extractJson(stdout) || '{"schema_version":2,"watching":false}',
				),
			);
		} catch {
			res.json({ schema_version: 2, watching: false, raw: stdout });
		}
	} catch (e) {
		cliError(res, e);
	}
});
// ── Provider directory (every --list-* surface in one place) ──
app.get("/api/providers", async (_req, res) => {
	try {
		const lists = {
			scanners: "--list-scanners",
			hashers: "--list-hashers",
			metadata: "--list-metadata",
			ocr: "--list-ocr",
			classifiers: "--list-classifiers",
			perceptualHash: "--list-phash",
			videoHash: "--list-vhash",
			audioFingerprint: "--list-ahash",
			linters: "--list-linters",
		};
		// Sequential, not Promise.all: the CLI serialiser allows only
		// one heavy op at a time; parallel --list-* calls hit the
		// concurrency guard and report "Server busy".
		const entries = [];
		for (const [key, flag] of Object.entries(lists)) {
			try {
				const { stdout } = await runCli([flag], 30000);
				entries.push([key, stdout.replace(/^[^:]*:\s*/, "").trim()]);
			} catch (e) {
				entries.push([key, `unavailable: ${e.message}`]);
			}
		}
		const { stdout: modules } = await runCli(["--modules"], 30000);
		res.json({
			schema_version: 2,
			providers: Object.fromEntries(entries),
			modules,
		});
	} catch (e) {
		cliError(res, e);
	}
});
app.get("/api/download-models", async (_req, res) => {
	try {
		const { stdout } = await runCli(["--download-models"], 30000);
		res.json({
			schema_version: 2,
			instructions: stdout,
			note: "fo_cli prints setup instructions; it does not download models itself. See scripts/download_models.py for CLIP models.",
		});
	} catch (e) {
		cliError(res, e);
	}
});

// ── Model download: actually fetch classifier models ──
app.post("/api/model/download", async (req, res) => {
	try {
		const { model = "resnet50" } = req.body;
		const https = require("https");
		const fs2 = require("fs");
		const path2 = require("path");

		const models = {
			resnet50: {
				url: "https://github.com/onnx/models/raw/main/vision/classification/resnet/model/resnet50-v2-7.onnx",
				dest: "model.onnx",
				desc: "ResNet50 image classifier (ONNX)",
			},
		};

		const m = models[model];
		if (!m) {
			return res
				.status(400)
				.json({
					schema_version: 2,
					error: `Unknown model: ${model}`,
					error_code: "BAD_REQUEST",
					retryable: false,
				});
		}

		const destPath = path2.resolve(__dirname, "..", m.dest);
		if (fs2.existsSync(destPath)) {
			return res.json({
				schema_version: 2,
				success: true,
				note: `Model already exists at ${destPath}`,
				dest: destPath,
			});
		}

		res.json({
			schema_version: 2,
			success: true,
			note: `Downloading ${m.desc} to ${destPath}...`,
			dest: destPath,
			url: m.url,
		});

		// Download in background (don't block the response)
		const file = fs2.createWriteStream(destPath);
		https
			.get(m.url, (response) => {
				if (response.statusCode === 302 || response.statusCode === 301) {
					https.get(response.headers.location, (r2) => {
						r2.pipe(file);
						file.on("finish", () => file.close());
					});
				} else {
					response.pipe(file);
					file.on("finish", () => file.close());
				}
			})
			.on("error", (err) => {
				fs2.unlink(destPath, () => {});
				console.error("Model download failed:", err.message);
			});
	} catch (e) {
		cliError(res, e);
	}
});

// ── Autonomous service status (start/stop are blocking terminal loops) ──
app.get("/api/autodev/status", async (_req, res) => {
	try {
		const { stdout } = await runCli(["autodev", "status"], 30000);
		res.json({
			schema_version: 2,
			raw: stdout,
			note: "Start in a terminal: fo_cli autodev start <repo_root>. Status is process-local, so a separately started loop is not visible here.",
		});
	} catch (e) {
		cliError(res, e);
	}
});
app.get("/api/sync/status", async (_req, res) => {
	try {
		const { stdout } = await runCli(["sync", "status"], 30000);
		res.json({
			schema_version: 2,
			raw: stdout,
			note: "Start in a terminal: fo_cli sync start <path>.",
		});
	} catch (e) {
		cliError(res, e);
	}
});
app.post("/api/sync/history", async (req, res) => {
	try {
		const { path: syncPath = "" } = req.body;
		if (!syncPath)
			return res.status(400).json({
				schema_version: 2,
				error: "path required",
				error_code: "BAD_REQUEST",
				retryable: false,
			});
		const { stdout } = await runCli(["sync", "history", syncPath], 30000);
		res.json({ schema_version: 2, raw: stdout });
	} catch (e) {
		cliError(res, e);
	}
});

// ── SSE streaming for long-running operations ──
// Wraps CLI execution with progress events so the dashboard can
// show live progress instead of a single spinner.
app.get("/api/stream/scan", async (req, res) => {
	res.writeHead(200, {
		"Content-Type": "text/event-stream",
		"Cache-Control": "no-cache",
		Connection: "keep-alive",
	});

	const paths = (req.query.paths || "").split(",").filter(Boolean);
	const exts = req.query.exts || "";

	if (paths.length === 0) {
		res.write(`data: ${JSON.stringify({ error: "No paths provided" })}

`);
		res.end();
		return;
	}

	const args = ["scan", "--format=json", "--verbose", ...paths];
	if (exts) args.push(`--ext=${exts}`);

	res.write(`data: ${JSON.stringify({ status: "starting", paths })}

`);

	// Serialize against the rest of the bridge: this scan writes to
	// the same fo.db every runCli call uses, so it holds the FIFO gate
	// for the life of the child process (released in its callback,
	// including the killed-on-disconnect path).
	const release = await acquireCliGate();
	const { execFile } = require("child_process");
	const child = execFile(
		CLI,
		args,
		{ maxBuffer: 50 * 1024 * 1024 },
		(err, stdout, _stderr) => {
			release();
			if (err && !stdout) {
				res.write(`data: ${JSON.stringify({ error: err.message })}

`);
			} else {
				try {
					const j = JSON.parse(extractJson(stdout) || '{"items":[]}');
					res.write(`data: ${JSON.stringify({ status: "complete", result: j })}

`);
				} catch {
					res.write(`data: ${JSON.stringify({ status: "complete", raw: stdout })}

`);
				}
			}
			res.end();
		},
	);

	// Stream stderr as progress events
	if (child.stderr) {
		child.stderr.on("data", (chunk) => {
			const lines = chunk.toString().split("\n").filter(Boolean);
			for (const line of lines) {
				res.write(`data: ${JSON.stringify({ status: "progress", message: line })}

`);
			}
		});
	}

	req.on("close", () => {
		if (child && !child.killed) child.kill();
	});
});

app.post("/api/quit", async (_req, res) => {
	res.json({
		schema_version: 2,
		success: true,
		message: "Shutting down dashboard server",
	});
	setTimeout(() => process.exit(0), 500);
});

const PORT = process.env.PORT || 3131;
// Loopback only: this bridge executes destructive
// filesystem operations; binding all interfaces would hand
// them to the whole LAN. (The Host/Origin boundary above is
// the second layer, not a substitute for the bind.)
app.listen(PORT, "127.0.0.1", () => {
	console.log(`\n  ╔══════════════════════════════════════╗`);
	console.log(`  ║  BobUI — bobfilez GUI               ║`);
	console.log(`  ║  http://localhost:${PORT}              ║`);
	console.log(`  ╚══════════════════════════════════════╝\n`);
	console.log(`  CLI: ${CLI}`);
});
