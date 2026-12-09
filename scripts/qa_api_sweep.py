#!/usr/bin/env python3
"""bobui_web functional API sweep (QA audit 2026-12-07).

Safety gate: non-destructive payloads only. Mutating endpoints are either
exercised in preview mode (organize/rename/delete-duplicates default to
preview and only act with --apply) or with self-cleaning test artifacts
(ignore add/remove on the QA dir). /api/quit is deliberately excluded and
/api/replace /api/scrub are exercised via error paths only (invalid input).
"""
import json
import os
import shutil
import urllib.request
import urllib.error

BASE = "http://127.0.0.1:3131"
QA = r"C:\Users\hyper\workspace\bobfilez\qa_audit_tmp"

# --- fixture: 3 tiny files, two of them byte-identical -----------------
shutil.rmtree(QA, ignore_errors=True)
os.makedirs(QA, exist_ok=True)
with open(os.path.join(QA, "a.txt"), "w") as f:
    f.write("qa-duplicate-content-20261207\n")
shutil.copy(os.path.join(QA, "a.txt"), os.path.join(QA, "b_copy.txt"))
with open(os.path.join(QA, "c_unique.txt"), "w") as f:
    f.write("qa-unique-content-20261207\n")

def call(method, path, body=None):
    req = urllib.request.Request(BASE + path, method=method)
    data = None
    if body is not None:
        data = json.dumps(body).encode()
        req.add_header("Content-Type", "application/json")
    try:
        with urllib.request.urlopen(req, data, timeout=120) as r:
            raw = r.read(2000).decode("utf-8", "replace")
            try:
                return r.status, json.loads(raw)
            except json.JSONDecodeError:
                return r.status, raw[:300]
    except urllib.error.HTTPError as e:
        raw = e.read(800).decode("utf-8", "replace")
        try:
            return e.code, json.loads(raw)
        except json.JSONDecodeError:
            return e.code, raw[:300]
    except Exception as e:  # noqa: BLE001 - audit wants the error text
        return 0, f"TRANSPORT: {e}"

results = []
def record(name, status, body, expect="2xx"):
    # expect="4xx" marks intentional negative tests (bad payloads, missing
    # params, known-missing capabilities): a 4xx with the error envelope is
    # the CORRECT contract behavior there, not a failure.
    ok = (200 <= status < 300) if expect == "2xx" else (400 <= status < 500)
    # sanity: bridge responses carry schema_version per the server contract
    schema = isinstance(body, dict) and "schema_version" in body
    results.append((name, status, ok, schema))
    print(f"{name:32s} {status}  {'OK' if ok else 'FAIL'}  schema={'y' if schema else 'n'}")
    return body

# --- read-only status surface ----------------------------------------
record("GET /api/health", *call("GET", "/api/health"))
record("GET /api/modules", *call("GET", "/api/modules"))
record("GET /api/providers", *call("GET", "/api/providers"))
record("GET /api/watch/status", *call("GET", "/api/watch/status"))
record("GET /api/flow/list", *call("GET", "/api/flow/list"))
record("GET /api/autodev/status", *call("GET", "/api/autodev/status"))
record("POST /api/vault/list (no vault)", *call("POST", "/api/vault/list", {}), expect="4xx")
record("GET /api/audit", *call("GET", "/api/audit"))

# --- path-driven read-only analyses ----------------------------------
paths = {"paths": [QA]}
record("POST /api/scan", *call("POST", "/api/scan", paths))
record("POST /api/stats", *call("POST", "/api/stats", paths))
record("POST /api/count", *call("POST", "/api/count", paths))
record("POST /api/duplicates", *call("POST", "/api/duplicates", paths))
record("POST /api/hash", *call("POST", "/api/hash", paths))
record("POST /api/lint", *call("POST", "/api/lint", paths))
record("POST /api/search", *call("POST", "/api/search", {**paths, "query": "qa-unique"}))
record("POST /api/metadata", *call("POST", "/api/metadata", paths))
record("GET /api/history", *call("GET", "/api/history"))
record("GET /api/ignore", *call("GET", "/api/ignore"))

# --- preview-mode mutating surfaces (no --apply by default) -----------
record("POST /api/organize(preview)", *call("POST", "/api/organize", {**paths, "dryRun": True, "rule": "/Sorted/{ext}"}))
record("POST /api/rename(preview)", *call("POST", "/api/rename", {**paths, "dryRun": True, "pattern": "x"}))
record("POST /api/delete-dup(preview)", *call("POST", "/api/delete-duplicates", {**paths, "dryRun": True}))

# --- ignore rule lifecycle (self-cleaning) ---------------------------
rec = call("POST", "/api/ignore/add", {"path": QA, "pattern": "qa-audit-test-pattern", "reason": "QA-AUDIT-TEST"})
record("POST /api/ignore/add", *rec)
rec = call("POST", "/api/ignore/remove", {"path": QA, "pattern": "qa-audit-test-pattern"})
record("POST /api/ignore/remove", *rec)

# --- destructive endpoints: error paths only -------------------------
record("POST /api/replace(bad)", *call("POST", "/api/replace", {"paths": [], "find": "x", "replace": "y"}), expect="4xx")
record("POST /api/scrub(bad)", *call("POST", "/api/scrub", {"paths": []}), expect="4xx")

# --- known-missing-capability endpoints: honest errors expected ------
record("POST /api/classify (no model)", *call("POST", "/api/classify", paths), expect="4xx")
record("POST /api/oracle", *call("POST", "/api/oracle", {"question": "QA-AUDIT-TEST: answer with the word ok"}))

# --- cleanup ---------------------------------------------------------
shutil.rmtree(QA, ignore_errors=True)

fails = [r for r in results if not r[2]]
print(f"\n{len(results)} endpoints exercised, {len(fails)} contract violations")
for f in fails:
    print("  FAIL:", f[0], f[1])
json.dump(results, open("qa_api_sweep.json", "w"), indent=1)
