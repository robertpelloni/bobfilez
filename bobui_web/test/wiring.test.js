// Durable wiring checks for the unified dashboard (node:test, no new deps).
// Run: node --test test/  (from bobui_web/)
const { test, before, after } = require("node:test");
const assert = require("node:assert");
const fs = require("node:fs");
const path = require("node:path");
const { spawn } = require("node:child_process");

const root = path.join(__dirname, "..");
const read = (p) => fs.readFileSync(path.join(root, p), "utf8");

test("tray polls the real health/quit routes", () => {
	const tray = read("tray.py");
	assert.match(tray, /\/api\/health/);
	assert.match(tray, /\/api\/quit/);
	assert.doesNotMatch(tray, /api\("\/health"\)/);
	assert.doesNotMatch(tray, /api\("\/quit"/);
});

test("MSI packaging takes its version from VERSION.md", () => {
	const bat = fs.readFileSync(
		path.join(root, "..", "scripts", "package_msi.bat"),
		"utf8",
	);
	const wxs = fs.readFileSync(path.join(root, "..", "wix", "main.wxs"), "utf8");
	// Version truth is VERSION.md; the .wxs used to hardcode 2.2.1 and
	// the script named the output 2.2.0 from a legacy build/ tree.
	assert.match(bat, /VERSION\.md/);
	assert.match(bat, /ProductVersion=%VERSION%/);
	assert.match(bat, /filez-%VERSION%-win64\.msi/);
	assert.match(wxs, /Version="\$\(var\.ProductVersion\)"/);
	assert.doesNotMatch(wxs, /Version="2\./);
});

test("fuzzer script disables the default-on Omni shell", () => {
	const bat = fs.readFileSync(
		path.join(root, "..", "scripts", "build_fuzzer.bat"),
		"utf8",
	);
	// FO_BUILD_OMNI defaults ON and its BobUI/Qt probe fails any
	// configure on this host; the fuzz lane must opt out explicitly.
	assert.match(bat, /FO_BUILD_OMNI=OFF/);
	assert.match(bat, /FO_BUILD_FUZZERS=ON/);
});

test("no raw delete endpoint remains on the server", () => {
	const srv = read("server.js");
	// /api/delete unlinked arbitrary request paths with no journal or
	// audit, and no frontend called it. It must stay retired; the
	// scoped, journaled delete-duplicates route is the only deleter.
	assert.doesNotMatch(srv, /app\.post\(['"]\/api\/delete['"]/);
	assert.match(srv, /app\.post\(['"]\/api\/delete-duplicates['"]/);
});

test("dashboard launch scripts set the OCR tessdata env", () => {
	// A server started from start-server.bat (or a tray spawned by
	// tray.bat) must inherit TESSDATA_PREFIX or OCR silently fails.
	const bat = fs.readFileSync(path.join(root, "start-server.bat"), "utf8");
	assert.match(bat, /TESSDATA_PREFIX/);
	assert.match(bat, /build-lean-deps/);
});

test("tray cannot double-spawn or race the port on restart", () => {
	const tray = read("tray.py");
	// An externally started server must not get a duplicate spawn
	// (EADDRINUSE), stop must wait for the port to free before any
	// restart, and tray-spawned servers get the OCR tessdata env.
	assert.match(tray, /already running \(external\)/);
	assert.match(tray, /Wait for the port to actually free up/);
	assert.match(tray, /TESSDATA_PREFIX/);
});

test("safety contract page is served and linked from every lane", () => {
	const safety = read("public/safety.html");
	const html = read("public/unified.html");
	const react = read("public/react/app.js");
	const srv = read("server.js");
	// The page exists and states the tested contracts, not marketing.
	assert.match(safety, /Preview first, always/);
	assert.match(safety, /Nothing is ever hard-deleted/);
	assert.match(safety, /Everything is reversible/);
	assert.match(safety, /undo --restore/);
	assert.match(safety, /Crash-safe by construction/);
	assert.match(safety, /Tamper-evident history/);
	// Claims are pinned by named tests — the honesty mechanism.
	assert.match(safety, /Pinned by:/);
	// Reachable from the unified dashboard (nav + footer) and React lane.
	assert.match(html, /href="\/safety\.html"/);
	assert.match(react, /"\/safety\.html"/);
	// Served by the static middleware (same route that serves favicon).
	assert.match(srv, /express\.static/);
});

test("history primary button never undoes", () => {
	const html = read("public/unified.html");
	// The GET-branch must not fire the destructive undo endpoint.
	assert.doesNotMatch(
		html,
		/if \(sec\.extra === 'undo'\) \{ api\('\/api\/undo'/,
	);
	// Undo still exists, but only on its dedicated danger button.
	assert.match(html, /Undo last operation/);
});

test("ignore card can add and remove rules", () => {
	const html = read("public/unified.html");
	const srv = read("server.js");
	assert.match(html, /\/api\/ignore\/add/);
	// Remove existed server-side long before the card exposed it; the card
	// copy already promised "or remove it" with no button.
	assert.match(html, /\/api\/ignore\/remove/);
	assert.match(html, /Remove rule/);
	assert.match(srv, /app\.post\(['"]\/api\/ignore\/remove['"]/);
});

test("audit card states the truncation limit honestly", () => {
	const html = read("public/unified.html");
	// Hash chains detect edits to remaining entries, not deletion of
	// the newest ones; the card must not overpromise tamper evidence.
	assert.match(html, /Deleting the newest entries outright is not detectable/);
});

test("vault card warns that lock removes the original", () => {
	const html = read("public/unified.html");
	// VaultManager::lock_file deletes the plaintext source after a
	// successful encrypt; the UI must say so before the click.
	assert.match(html, /REMOVES the original plaintext/);
});

test("clerk/oracle bridges match the real CLI grammar", () => {
	const srv = read("server.js");
	assert.match(srv, /\[['"]clerk['"], ['"]status['"]\]/);
	assert.doesNotMatch(srv, /\['clerk', '--format=json'/);
	assert.match(srv, /\[['"]oracle['"], question\]/);
	assert.doesNotMatch(srv, /\['oracle', question, '--format=json'/);
});

test("server prefers the newest CLI build, not the first existing one", () => {
	const srv = read("server.js");
	assert.match(srv, /function pickCli/);
	assert.match(srv, /mtimeMs/);
});

test("media cards declare their provider and get badged when missing", () => {
	const html = read("public/unified.html");
	assert.match(html, /needs: ?['"]OCR['"]/);
	assert.match(html, /needs: ?['"]Classifiers['"]/);
	assert.match(html, /needs: ?['"]Perceptual Hash['"]/);
	assert.match(html, /needs: ?['"]Video Hash['"]/);
	assert.match(html, /needs: ?['"]Audio Fingerprint['"]/);
	assert.match(html, /data-needs/);
	assert.match(html, /\/api\/providers/);
	assert.match(html, /no ['"] \+ name \+ ['"] provider/);
});

test("dashboard surfaces HTTP errors instead of logging OK", () => {
	const html = read("public/unified.html");
	assert.match(html, /if \(!r\.ok\)/);
});

let child;
before(async () => {
	child = spawn(process.execPath, ["server.js"], {
		cwd: root,
		env: { ...process.env, PORT: "3199" },
		stdio: "ignore",
	});
	for (let i = 0; i < 40; i++) {
		try {
			const r = await fetch("http://localhost:3199/api/health");
			if (r.ok) return;
		} catch {}
		await new Promise((r) => setTimeout(r, 250));
	}
	throw new Error("server did not come up on :3199");
});
after(() => {
	if (child) child.kill();
});

test("organize card teaches the extension-preserving template", () => {
	const html = read("public/unified.html");
	// {name} drops the extension; the card must teach {filename} so
	// users following its example don't strip extensions off files.
	assert.match(html, /\{ext\}\/\{filename\}/);
	assert.match(html, /\{name\} \(drops extension!\)/);
});

test("dashboard JSON payloads carry schema_version 2", async () => {
	// Golden contract (round-5/6): object-shaped bridge payloads
	// are schema-versioned so CLI shape drift fails here instead
	// of silently changing under the dashboard.
	const stats = await fetch("http://localhost:3199/api/stats", {
		method: "POST",
		headers: { "Content-Type": "application/json" },
		body: JSON.stringify({ paths: [root] }),
	});
	assert.equal(stats.status, 200);
	const sj = await stats.json();
	assert.equal(sj.schema_version, 2);
	assert.equal(typeof sj.total_files, "number");

	const org = await fetch("http://localhost:3199/api/organize", {
		method: "POST",
		headers: { "Content-Type": "application/json" },
		body: JSON.stringify({ paths: [root], rule: "{ext}/{filename}" }),
	});
	assert.equal(org.status, 200);
	const oj = await org.json();
	assert.equal(oj.schema_version, 2);
	assert.ok(Array.isArray(oj.moves));
});

test("CLI failures surface as typed errors, not empty successes", async () => {
	// runCli used to resolve whenever stdout was non-empty, so a
	// failed run that printed a partial "[]" payload looked like an
	// empty success (e.g. vhash on a folder). Nonzero exits now
	// reject with a typed envelope: CLI exit 1 -> HTTP 422 FAILED,
	// error stays a human string for the legacy React lane.
	const r = await fetch("http://localhost:3199/api/vhash", {
		method: "POST",
		headers: { "Content-Type": "application/json" },
		body: JSON.stringify({ paths: [root] }),
	});
	assert.equal(r.status, 422);
	const j = await r.json();
	assert.equal(j.schema_version, 2);
	assert.equal(j.error_code, "FAILED");
	assert.equal(j.retryable, false);
	assert.match(j.error, /failed/i);

	// Bad input is a 400 BAD_REQUEST envelope, not a bare string.
	const bad = await fetch("http://localhost:3199/api/scan", {
		method: "POST",
		headers: { "Content-Type": "application/json" },
		body: JSON.stringify({}),
	});
	assert.equal(bad.status, 400);
	const bj = await bad.json();
	assert.equal(bj.error_code, "BAD_REQUEST");
});

test("health endpoint answers over HTTP", async () => {
	const r = await fetch("http://localhost:3199/api/health");
	assert.equal(r.status, 200);
	const j = await r.json();
	assert.equal(j.ok, true);
});

test("vault bridges call the real CLI (no blanket 501)", () => {
	const srv = read("server.js");
	assert.match(srv, /['"]vault-init['"]/);
	assert.match(srv, /['"]vault-lock['"]/);
	assert.match(srv, /['"]vault-unlock['"]/);
	assert.match(srv, /['"]vault-list['"]/);
	assert.doesNotMatch(srv, /Vault is not wired yet/);
});

test("manifest build supplements vcpkg with the verified lean provider prefix", () => {
	const build = fs.readFileSync(
		path.join(root, "..", "scripts", "build_headless.bat"),
		"utf8",
	);
	assert.match(build, /WindowsPowerShell/);
	assert.match(build, /Z_VCPKG_PWSH_PATH/);
	assert.match(
		build,
		/build-lean-deps\/x64-windows|build-lean-deps\\x64-windows/,
	);
	assert.match(build, /OpenCV_DIR/);
	assert.match(build, /build-lean-deps\\x64-windows\\bin\\\*\.dll/);
	assert.match(build, /build-lean-deps\\opencv\\x64\\vc16\\bin\\\*\.dll/);
});

test("GUI lane freeze is real: archived lanes archived, Qt6 frozen on paper", () => {
	// 2026-12-01 three-model consensus: web-first permanently.
	// The four non-Qt native lanes live in archive/gui-lanes-2026-12-01/
	// and are no longer wired into the build.
	const archive = path.join(root, "..", "archive", "gui-lanes-2026-12-01");
	for (const lane of ["bobui", "juce", "btk", "bobgui_app"]) {
		assert.ok(
			fs.existsSync(path.join(archive, lane)),
			`${lane} should be archived`,
		);
	}
	// The archived JUCE script kept its vcpkg wiring (provenance), but the
	// active scripts dir no longer serves the archived lanes.
	const juce = fs.readFileSync(
		path.join(archive, "build_juce_gui.bat"),
		"utf8",
	);
	assert.match(juce, /Z_VCPKG_PWSH_PATH/);
	assert.ok(
		!fs.existsSync(path.join(root, "..", "scripts", "build_juce_gui.bat")),
		"archived lane script must stay out of scripts/",
	);
	// Root CMake no longer wires the archived lanes.
	const cm = fs.readFileSync(path.join(root, "..", "CMakeLists.txt"), "utf8");
	assert.doesNotMatch(
		cm,
		/FO_BUILD_BOBUI_DEMO|FO_BUILD_JUCE_DEMO|FO_BUILD_BTK_DEMO/,
	);
	assert.match(cm, /FROZEN successor lane/);
});

test("providers and autonomous service status bridges are wired", () => {
	const srv = read("server.js");
	const html = read("public/unified.html");
	assert.match(srv, /\/api\/providers/);
	assert.match(srv, /--list-scanners/);
	assert.match(srv, /--list-vhash/);
	assert.match(srv, /--list-ahash/);
	assert.match(srv, /\/api\/autodev\/status/);
	assert.match(srv, /\[['"]autodev['"], ['"]status['"]\]/);
	assert.match(srv, /\/api\/sync\/status/);
	assert.match(srv, /\[['"]sync['"], ['"]status['"]\]/);
	assert.match(srv, /\/api\/sync\/history/);
	assert.match(srv, /\[['"]sync['"], ['"]history['"]/);
	assert.match(html, /Provider directory/);
	assert.match(html, /Autonomous services/);
	assert.match(html, /Forensic audit ledger/);
});

test("dev_all invokes the maintained wiring test file explicitly", () => {
	const devAll = fs.readFileSync(
		path.join(root, "..", "scripts", "dev_all.bat"),
		"utf8",
	);
	assert.match(devAll, /node --test test\/wiring\.test\.js/);
});

test("audit bridge never returns fabricated empty history", () => {
	const srv = read("server.js");
	assert.doesNotMatch(srv, /history: \[\] \}\); \/\/ Stubbed/);
	assert.doesNotMatch(srv, /Stubbed for now/);
});

test("media providers use explicit registration and link swresample", () => {
	const reg = fs.readFileSync(
		path.join(
			root,
			"..",
			"core",
			"src",
			"providers",
			"register_all_providers.cpp",
		),
		"utf8",
	);
	assert.match(reg, /register_video_hasher_ffmpeg\(\)/);
	assert.match(reg, /register_audio_fingerprinter_chromaprint\(\)/);
	const cmake = fs.readFileSync(
		path.join(root, "..", "core", "CMakeLists.txt"),
		"utf8",
	);
	assert.match(cmake, /FFmpeg::swresample/);
});

test("rename-batch bridge speaks the CLI find/replace grammar", () => {
	const srv = read("server.js");
	assert.match(srv, /--find=\$\{find\}/);
	assert.match(srv, /--replace=\$\{replace\}/);
	assert.doesNotMatch(srv, /--rules=' \+ rules/);
	const html = read("public/unified.html");
	assert.match(html, /Find text/);
});

test("hash accepts a single file path (scanner file roots)", async () => {
	const r = await fetch("http://localhost:3199/api/hash", {
		method: "POST",
		headers: { "Content-Type": "application/json" },
		body: JSON.stringify({
			paths: ["C:/Users/hyper/workspace/bobfilez/bobui_web/public/app.js"],
		}),
	});
	assert.equal(r.status, 200);
	const j = await r.json();
	// Schema v2: array payloads are wrapped, never bare roots.
	assert.equal(j.schema_version, 2);
	assert.ok(
		Array.isArray(j.items) && j.items.length >= 1,
		"expected at least one hash result for a file path",
	);
});

test("partial success keeps its per-file payload on failure", async () => {
	// Round 8: a run that finishes partway and exits 1 printed its
	// per-file JSON first. The bridge envelope must carry it as
	// `partial` so the dashboard can show what landed (and offer
	// undo) instead of only an error string.
	const os = require("node:os");
	const tmp = fs.mkdtempSync(path.join(os.tmpdir(), "bobfilez-partial-"));
	try {
		// The rename bridge (dryRun=false) has the same shape as a
		// real organize: one target pre-exists (failure), the other
		// renames fine, and the CLI prints JSON then exits 1.
		const fix = path.join(tmp, "fix");
		fs.mkdirSync(fix, { recursive: true });
		// {name} drops the extension, so a.txt and a.md both map to
		// "a": exactly one wins the rename, the other fails with
		// "destination exists" — partial success in any scan order.
		fs.writeFileSync(path.join(fix, "a.txt"), "aaa");
		fs.writeFileSync(path.join(fix, "a.md"), "amd");
		fs.writeFileSync(path.join(fix, "c.txt"), "ccc");
		const r = await fetch("http://localhost:3199/api/rename", {
			method: "POST",
			headers: { "Content-Type": "application/json" },
			body: JSON.stringify({ paths: [fix], pattern: "{name}", dryRun: false }),
		});
		assert.equal(r.status, 422);
		const j = await r.json();
		assert.equal(j.error_code, "FAILED");
		assert.ok(j.partial, "expected partial payload on the envelope");
		assert.ok(j.partial.failed >= 1, "expected at least one failed rename");
		assert.ok(
			j.partial.renamed >= 1,
			"expected at least one successful rename",
		);
	} finally {
		fs.rmSync(tmp, { recursive: true, force: true });
	}
});

test("every array bridge route returns the wrapped v2 shape", async () => {
	// Round 9: goldens previously pinned only /api/scan and
	// /api/hash, so other array routes could drift back to bare
	// arrays unnoticed. All of them must be {schema_version: 2,
	// items: [...]}.
	const posts = ["/api/duplicates", "/api/metadata", "/api/lint"];
	for (const route of posts) {
		const r = await fetch("http://localhost:3199" + route, {
			method: "POST",
			headers: { "Content-Type": "application/json" },
			body: JSON.stringify({ paths: [root] }),
		});
		assert.equal(r.status, 200, route);
		const j = await r.json();
		assert.ok(!Array.isArray(j), route + " returned a bare array");
		assert.equal(j.schema_version, 2, route);
		assert.ok(Array.isArray(j.items), route);
	}
	for (const route of ["/api/history", "/api/ignore"]) {
		const r = await fetch("http://localhost:3199" + route);
		assert.equal(r.status, 200, route);
		const j = await r.json();
		assert.ok(!Array.isArray(j), route + " returned a bare array");
		assert.equal(j.schema_version, 2, route);
		assert.ok(Array.isArray(j.items), route);
	}
});

test("no recursive_directory_iterator remains in shipped sources", () => {
	// Round 12 invariant: the recursive iterator family crashed
	// (AV), threw (exit 3), or silently truncated on deep trees
	// in scanner after scanner. All walkers use stack DFS now;
	// a grep is the enforcement, so reintroducing one fails CI.
	const roots = ["../core/src", "../cli", "../core/c_api", "../core/include"];
	const offenders = [];
	const walk = (d) => {
		for (const e of fs.readdirSync(d, { withFileTypes: true })) {
			const p = path.join(d, e.name);
			if (e.isDirectory()) walk(p);
			else if (/\.(cpp|hpp|h)$/.test(e.name)) {
				const text = fs.readFileSync(p, "utf8");
				// Strip comments crudely: only flag code lines.
				for (const line of text.split("\n")) {
					const t = line.trim();
					if (t.startsWith("//") || t.startsWith("*")) continue;
					if (t.includes("recursive_directory_iterator"))
						offenders.push(p + ": " + t.slice(0, 80));
				}
			}
		}
	};
	for (const r of roots) walk(path.join(root, r));
	assert.deepEqual(offenders, []);
});

test("bridge refuses cross-origin and non-loopback callers", async () => {
	// The bridge performs destructive filesystem operations
	// for any page that can reach localhost. A cross-origin
	// POST must be refused before it can delete anything;
	// same-host dashboard calls must keep working.
	const evil = await fetch("http://localhost:3199/api/scan", {
		method: "POST",
		headers: {
			"Content-Type": "application/json",
			Origin: "https://evil.example",
		},
		body: JSON.stringify({ paths: [root] }),
	});
	assert.equal(evil.status, 403);
	const ej = await evil.json();
	assert.equal(ej.error_code, "FORBIDDEN");
	const okRes = await fetch("http://localhost:3199/api/scan", {
		method: "POST",
		headers: {
			"Content-Type": "application/json",
			Origin: "http://localhost:3199",
		},
		body: JSON.stringify({ paths: [root] }),
	});
	assert.equal(okRes.status, 200);
	// And the listener itself must be loopback-bound, with
	// bounded subprocess fan-out — origin checks alone are
	// not a bind.
	const srv = read("server.js");
	assert.match(srv, /app\.listen\(PORT, ['"]127\.0\.0\.1['"]/);
	assert.match(srv, /CLI_MAX_IN_FLIGHT/);
});

test("bridge refuses cross-origin browser posts (Gemini rebinding class)", async () => {
	// A malicious page on another origin gets 403 before any
	// mutation, a rebinding Host is refused, and a simple
	// (text/plain) request body is never parsed into paths.
	const evil = await fetch("http://localhost:3199/api/scan", {
		method: "POST",
		headers: {
			"Content-Type": "application/json",
			Origin: "https://evil.example",
		},
		body: JSON.stringify({ paths: [root] }),
	});
	assert.equal(evil.status, 403);
	const opaque = await fetch("http://localhost:3199/api/scan", {
		method: "POST",
		headers: { "Content-Type": "application/json", Origin: "null" },
		body: JSON.stringify({ paths: [root] }),
	});
	assert.equal(opaque.status, 403);
	const simple = await fetch("http://localhost:3199/api/scan", {
		method: "POST",
		headers: { "Content-Type": "text/plain" },
		body: JSON.stringify({ paths: [root] }),
	});
	assert.notEqual(simple.status, 200);
});

test("bridge passes quote-bearing paths as one literal argv", async () => {
	// Gemini quoting class: execFile array-argv means a path
	// containing `"`, `&`, `%VAR%` reaches fo_cli as a single
	// literal path and fails cleanly as not-found — it cannot
	// break out into options or a shell.
	const weird = 'C:\\definitely-missing\\" --dry-run "&%PATH%';
	const r = await fetch("http://localhost:3199/api/scan", {
		method: "POST",
		headers: { "Content-Type": "application/json" },
		body: JSON.stringify({ paths: [weird] }),
	});
	const j = await r.json();
	assert.equal(j.schema_version, 2);
	assert.notEqual(r.status, 200);
	assert.ok(j.error_code, "expected a typed error, not success or a hang");
});

test("bridge rejects dash-prefixed path entries (argument injection)", async () => {
	// A "path" of --db=... would be consumed by fo_cli's
	// global option parser and reprogram the command. The
	// bridge must refuse it as a bad request, and normal
	// paths must keep working.
	const bad = await fetch("http://localhost:3199/api/scan", {
		method: "POST",
		headers: { "Content-Type": "application/json" },
		body: JSON.stringify({ paths: ["--db=C:/evil.db", root] }),
	});
	assert.equal(bad.status, 400);
	const bj = await bad.json();
	assert.equal(bj.error_code, "BAD_REQUEST");
	// No destructive GET endpoints exist: quit is POST-only.
	const srv = read("server.js");
	assert.match(srv, /app\.post\(['"]\/api\/quit['"]/);
	assert.doesNotMatch(srv, /app\.get\(['"]\/api\/quit['"]/);
});

test("scan bridge returns wrapped items, not a bare array", async () => {
	const r = await fetch("http://localhost:3199/api/scan", {
		method: "POST",
		headers: { "Content-Type": "application/json" },
		body: JSON.stringify({ paths: [root] }),
	});
	assert.equal(r.status, 200);
	const j = await r.json();
	assert.ok(!Array.isArray(j), "bare array root is a schema-v1 contract break");
	assert.equal(j.schema_version, 2);
	assert.ok(Array.isArray(j.items));
});

test("audit bridge queries the persistent ledger via fo_cli", async () => {
	const srv = read("server.js");
	assert.match(srv, /\[['"]audit['"], ['"]--format=json['"]/);
	assert.doesNotMatch(srv, /not exposed by fo_cli yet/);
	const html = read("public/unified.html");
	assert.match(html, /Load audit ledger/);
	const r = await fetch("http://localhost:3199/api/audit");
	assert.equal(r.status, 200);
	const j = await r.json();
	assert.ok(Array.isArray(j.entries));
	assert.equal(typeof j.verified, "boolean");
});

test("bridge-constructed envelopes carry schema_version 2", async () => {
	// CLI passthroughs inherit the CLI's v2 stamp; envelopes the
	// bridge builds itself (count, prune, providers, health)
	// must stamp it too - a bare {count:3} once slipped through.
	const health = await (await fetch("http://localhost:3199/api/health")).json();
	assert.equal(health.schema_version, 2);
	const count = await fetch("http://localhost:3199/api/count", {
		method: "POST",
		headers: { "Content-Type": "application/json" },
		body: JSON.stringify({ paths: [root] }),
	});
	assert.equal(count.status, 200);
	const cj = await count.json();
	assert.equal(cj.schema_version, 2);
	assert.equal(typeof cj.count, "number");
	const prune = await fetch("http://localhost:3199/api/prune", {
		method: "POST",
		headers: { "Content-Type": "application/json" },
		body: JSON.stringify({ paths: [root] }),
	});
	assert.equal(prune.status, 200);
	assert.equal((await prune.json()).schema_version, 2);
	const providers = await (
		await fetch("http://localhost:3199/api/providers")
	).json();
	assert.equal(providers.schema_version, 2);
});

test("organize apply moves files and undo restores them", async () => {
	// The Organize card was preview-only long after rename and
	// delete-duplicates gained apply modes. With dryRun:false
	// the bridge must really move (journaled), and /api/undo
	// must restore the exact prior layout. Runs last among the
	// live tests so the organize batch is the newest journal
	// entry when undo pops it.
	const os = require("node:os");
	const fix = fs.mkdtempSync(path.join(os.tmpdir(), "bobfilez-org-apply-"));
	try {
		fs.writeFileSync(path.join(fix, "a.txt"), "aaa");
		fs.writeFileSync(path.join(fix, "b.md"), "bmd");
		const dry = await fetch("http://localhost:3199/api/organize", {
			method: "POST",
			headers: { "Content-Type": "application/json" },
			body: JSON.stringify({ paths: [fix], rule: "{ext}/{filename}" }),
		});
		assert.equal(dry.status, 200);
		assert.ok(
			fs.existsSync(path.join(fix, "a.txt")),
			"preview must not move files",
		);
		const applied = await fetch("http://localhost:3199/api/organize", {
			method: "POST",
			headers: { "Content-Type": "application/json" },
			body: JSON.stringify({
				paths: [fix],
				rule: "{ext}/{filename}",
				dryRun: false,
			}),
		});
		assert.equal(applied.status, 200);
		const aj = await applied.json();
		assert.ok(
			Array.isArray(aj.moves) && aj.moves.length >= 2,
			"expected applied moves",
		);
		assert.ok(
			fs.existsSync(path.join(fix, "txt", "a.txt")),
			"a.txt should be organized into txt/",
		);
		assert.ok(
			fs.existsSync(path.join(fix, "md", "b.md")),
			"b.md should be organized into md/",
		);
		const undone = await fetch("http://localhost:3199/api/undo", {
			method: "POST",
			headers: { "Content-Type": "application/json" },
			body: "{}",
		});
		assert.equal(undone.status, 200);
		assert.ok(
			fs.existsSync(path.join(fix, "a.txt")),
			"undo should restore a.txt",
		);
		assert.ok(
			fs.existsSync(path.join(fix, "b.md")),
			"undo should restore b.md",
		);
		assert.equal(fs.readFileSync(path.join(fix, "a.txt"), "utf8"), "aaa");
	} finally {
		fs.rmSync(fix, { recursive: true, force: true });
	}
	// The card must offer the toggle the bridge now honors.
	const html = read("public/unified.html");
	assert.match(html, /api\/organize/);
});

test("delete blocks undo until dismissed through the bridge", async () => {
	// The dashboard trap this closes: one applied
	// delete-duplicates makes every later Undo return the
	// deletions-cannot-be-undone refusal, and until now the
	// UI offered no dismiss. Cycle: apply delete -> undo 422
	// -> dismiss 200 -> the deletion is acknowledged.
	const os = require("node:os");
	const fix = fs.mkdtempSync(path.join(os.tmpdir(), "bobfilez-dismiss-"));
	try {
		fs.writeFileSync(path.join(fix, "x.txt"), "dup-content");
		fs.writeFileSync(path.join(fix, "y.txt"), "dup-content");
		const del = await fetch("http://localhost:3199/api/delete-duplicates", {
			method: "POST",
			headers: { "Content-Type": "application/json" },
			body: JSON.stringify({ path: fix, dryRun: false }),
		});
		assert.equal(del.status, 200);
		const blocked = await fetch("http://localhost:3199/api/undo", {
			method: "POST",
			headers: { "Content-Type": "application/json" },
			body: "{}",
		});
		assert.equal(blocked.status, 422);
		const dismissed = await fetch("http://localhost:3199/api/undo", {
			method: "POST",
			headers: { "Content-Type": "application/json" },
			body: JSON.stringify({ dismiss: true }),
		});
		assert.equal(dismissed.status, 200);
		const dj = await dismissed.json();
		assert.equal(dj.success, true);
	} finally {
		fs.rmSync(fix, { recursive: true, force: true });
	}
	const html = read("public/unified.html");
	assert.match(html, /Dismiss last deletion/);
	assert.match(html, /dismiss: true/);
});

test("delete-duplicates accepts both path and paths request shapes", async () => {
	// API consistency catch from a live UI walkthrough: every other
	// bridge route takes `paths: [...]` but this one historically
	// took only `path: <dir>`, so an API consumer following the
	// common shape got a 400. The route now normalizes both — and
	// both must give the same preview (dry_run:true, nothing moved).
	const os = require("node:os");
	const fix = fs.mkdtempSync(path.join(os.tmpdir(), "bobfilez-shapes-"));
	try {
		fs.writeFileSync(path.join(fix, "a.txt"), "same-content");
		fs.writeFileSync(path.join(fix, "b.txt"), "same-content");
		const singular = await fetch(
			"http://localhost:3199/api/delete-duplicates",
			{
				method: "POST",
				headers: { "Content-Type": "application/json" },
				body: JSON.stringify({ path: fix, dryRun: true }),
			},
		);
		assert.equal(singular.status, 200);
		const sj = await singular.json();
		assert.equal(sj.dry_run, true);
		assert.equal(sj.groups, 1);
		const plural = await fetch(
			"http://localhost:3199/api/delete-duplicates",
			{
				method: "POST",
				headers: { "Content-Type": "application/json" },
				body: JSON.stringify({ paths: [fix], dryRun: true }),
			},
		);
		assert.equal(plural.status, 200);
		const pj = await plural.json();
		assert.equal(pj.dry_run, true);
		assert.equal(pj.groups, 1);
		assert.ok(Array.isArray(pj.results) && pj.results.length === 1);
		// Previews only: both files must still be in place.
		assert.ok(fs.existsSync(path.join(fix, "a.txt")));
		assert.ok(fs.existsSync(path.join(fix, "b.txt")));
		// Neither shape -> 400.
		const none = await fetch("http://localhost:3199/api/delete-duplicates", {
			method: "POST",
			headers: { "Content-Type": "application/json" },
			body: JSON.stringify({ dryRun: true }),
		});
		assert.equal(none.status, 400);
	} finally {
		fs.rmSync(fix, { recursive: true, force: true });
	}
});

test("replace card is wired: preview first, apply with .bak backup", async () => {
	// Section-5 parity: the grepWin/dnGrep-parity replace feature
	// shipped backend-only. The bridge must follow the family
	// contract — dryRun previews without writing, dryRun:false
	// rewrites and leaves the original in a .bak.
	const os = require("node:os");
	const fix = fs.mkdtempSync(path.join(os.tmpdir(), "bobfilez-replace-"));
	try {
		fs.writeFileSync(path.join(fix, "a.txt"), "host=localhost port=80");
		const prev = await fetch("http://localhost:3199/api/replace", {
			method: "POST",
			headers: { "Content-Type": "application/json" },
			body: JSON.stringify({
				paths: [fix],
				find: "localhost",
				replace: "127.0.0.1",
				dryRun: true,
			}),
		});
		assert.equal(prev.status, 200);
		const pj = await prev.json();
		assert.equal(pj.dry_run, true);
		assert.equal(pj.replacements, 1);
		assert.ok(
			fs.readFileSync(path.join(fix, "a.txt"), "utf8").includes("localhost"),
		);
		assert.ok(!fs.existsSync(path.join(fix, "a.txt.bak")));

		const app = await fetch("http://localhost:3199/api/replace", {
			method: "POST",
			headers: { "Content-Type": "application/json" },
			body: JSON.stringify({
				paths: [fix],
				find: "localhost",
				replace: "127.0.0.1",
				dryRun: false,
			}),
		});
		assert.equal(app.status, 200);
		const aj = await app.json();
		assert.equal(aj.dry_run, false);
		assert.equal(aj.replacements, 1);
		assert.ok(
			fs.readFileSync(path.join(fix, "a.txt"), "utf8").includes("127.0.0.1"),
		);
		assert.ok(
			fs.readFileSync(path.join(fix, "a.txt.bak"), "utf8").includes("localhost"),
		);
	} finally {
		fs.rmSync(fix, { recursive: true, force: true });
	}
});

test("similar composes pairwise matches inside a folder", async () => {
	// The card promises pairwise folder comparison, but the CLI
	// answers one query image against stored dhash records.
	// The bridge must hash (dhash) then merge pairs; a fresh
	// folder used to silently match nothing, and a folder arg
	// 422-ed. Byte-identical twins must pair up.
	const zlib = require("node:zlib");
	const crcTable = [];
	for (let n = 0; n < 256; n++) {
		let c = n;
		for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
		crcTable[n] = c >>> 0;
	}
	const crc32 = (buf) => {
		let c = 0xffffffff;
		for (const b of buf) c = crcTable[(c ^ b) & 0xff] ^ (c >>> 8);
		return (c ^ 0xffffffff) >>> 0;
	};
	const chunk = (type, data) => {
		const len = Buffer.alloc(4);
		len.writeUInt32BE(data.length);
		const td = Buffer.concat([Buffer.from(type), data]);
		const crc = Buffer.alloc(4);
		crc.writeUInt32BE(crc32(td));
		return Buffer.concat([len, td, crc]);
	};
	const solidPng = (r, g, b) => {
		const ihdr = Buffer.alloc(13);
		ihdr.writeUInt32BE(8, 0);
		ihdr.writeUInt32BE(8, 4);
		ihdr[8] = 8;
		ihdr[9] = 2;
		const row = Buffer.concat([
			Buffer.from([0]),
			Buffer.from(Array.from({ length: 24 }, (_, i) => [r, g, b][i % 3])),
		]);
		const raw = Buffer.concat(Array.from({ length: 8 }, () => row));
		return Buffer.concat([
			Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]),
			chunk("IHDR", ihdr),
			chunk("IDAT", zlib.deflateSync(raw)),
			chunk("IEND", Buffer.alloc(0)),
		]);
	};
	const os = require("node:os");
	const fix = fs.mkdtempSync(path.join(os.tmpdir(), "bobfilez-similar-"));
	try {
		const png = solidPng(200, 30, 30);
		fs.writeFileSync(path.join(fix, "twin1.png"), png);
		fs.writeFileSync(path.join(fix, "twin2.png"), png);
		fs.writeFileSync(path.join(fix, "notes.txt"), "not an image");
		const r = await fetch("http://localhost:3199/api/similar", {
			method: "POST",
			headers: { "Content-Type": "application/json" },
			body: JSON.stringify({ paths: [fix], threshold: 10 }),
		});
		assert.equal(r.status, 200);
		const j = await r.json();
		assert.equal(j.schema_version, 2);
		assert.ok(j.candidates >= 2, "expected both PNGs as candidates");
		const twinPair = j.pairs.find((p) =>
			[p.a, p.b].every((x) => /twin[12]\.png$/.test(x)),
		);
		assert.ok(
			twinPair,
			"byte-identical twins must pair: " + JSON.stringify(j.pairs),
		);
		for (const p of j.pairs) assert.notEqual(p.a, p.b);
	} finally {
		fs.rmSync(fix, { recursive: true, force: true });
	}
});

test("watch status is queryable (heartbeat bridge, not 501)", async () => {
	const srv = read("server.js");
	assert.match(srv, /['"]watch-status['"], ['"]--format=json['"]/);
	assert.doesNotMatch(srv, /Watch status is not queryable/);
	const w = await fetch("http://localhost:3199/api/watch/status");
	assert.equal(w.status, 200);
	const j = await w.json();
	assert.equal(typeof j.watching, "boolean");
});

// ── OmniFlow surface wiring (v6.5.160) ──────────────────────────────────
// The flow persistence surface (engine save/load, v6.5.158) is only
// useful if every layer can reach it. These pin the full chain:
// CLI subcommand -> bridge routes -> dashboard button.

test("bridge exposes the full flow surface", () => {
	const srv = read("server.js");
	assert.match(srv, /app\.get\("\/api\/flow\/list"/);
	assert.match(srv, /app\.post\("\/api\/flow\/run"/);
	assert.match(srv, /app\.post\("\/api\/flow\/save"/);
	// save must reach the CLI's persistence subcommand, not a stub.
	assert.match(srv, /"flow", "save"/);
});

test("dashboard flow card exposes run AND save", () => {
	const html = read("public/unified.html");
	assert.match(html, /\/api\/flow\/save/);
	assert.match(html, /Save workflows/);
	// Regression pin: the save button was created but never appended to
	// the form (only form.appendChild(b2) ran) — the button could not
	// render. Assert both buttons are actually attached.
	const flowBlock = html.split('sec.extra === "flow-run"')[1].split("sec.extra ===")[0];
	assert.match(flowBlock, /form\.appendChild\(b2\)/);
	assert.match(flowBlock, /form\.appendChild\(b3\)/);
});

test("CLI flow command documents list, run, and save", () => {
	const cli = fs.readFileSync(
		path.join(root, "..", "cli", "fo_cli.cpp"),
		"utf8",
	);
	assert.match(cli, /flow\s+Manage OmniFlow automation workflows \(list, run, save\)/);
	assert.match(cli, /pargs\[1\] == "save"/);
});

test("all three flow routes accept the db selector", () => {
	// One workflow store must be addressable end-to-end: save already
	// took `db`, but list (GET ?db=) and run (POST body.db) did not —
	// a UI could save to a named store it could not read back.
	const srv = read("server.js");
	const listBlock = srv.split('app.get("/api/flow/list"')[1].split("app.post")[0];
	const runBlock = srv.split('app.post("/api/flow/run"')[1].split("app.")[0];
	assert.match(listBlock, /req\.query\.db/);
	assert.match(listBlock, /--db=/);
	assert.match(runBlock, /req\.body\.db/);
	assert.match(runBlock, /--db=/);
});

test("dashboard flow card exposes the db selector", () => {
	const html = read("public/unified.html");
	assert.match(html, /k: "db"/);
	assert.match(html, /Workflow db/);
});
