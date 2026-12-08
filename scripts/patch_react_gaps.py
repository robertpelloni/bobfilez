# One-shot patch: wire missing CLI options into the React dashboard bundle.
# (kept in scripts/ so the edit is reproducible/auditable — delete or archive later)
import io

p = 'bobui_web/public/react/app.js'
s = io.open(p, encoding='utf-8').read()
T = '\t'

def rep1(old, new):
    global s
    assert s.count(old) == 1, "anchor not unique: %r (%d)" % (old[:60], s.count(old))
    s = s.replace(old, new, 1)

# 1. State hooks 54-62 after the isHashing block
anchor = "var setIsHashing = _React$useState18[1];"
state_lines = [
    T + 'var _React$useState54 = useState(false);',
    T + 'var useAdsCache = _React$useState54[0];',
    T + 'var setUseAdsCache = _React$useState54[1];',
    T + 'var _React$useState55 = useState("oldest");',
    T + 'var keepStrategy = _React$useState55[0];',
    T + 'var setKeepStrategy = _React$useState55[1];',
    T + 'var _React$useState56 = useState(false);',
    T + 'var exportThumbnails = _React$useState56[0];',
    T + 'var setExportThumbnails = _React$useState56[1];',
    T + 'var _React$useState57 = useState("");',
    T + 'var similarPath = _React$useState57[0];',
    T + 'var setSimilarPath = _React$useState57[1];',
    T + 'var _React$useState58 = useState("10");',
    T + 'var similarThreshold = _React$useState58[0];',
    T + 'var setSimilarThreshold = _React$useState58[1];',
    T + 'var _React$useState59 = useState("dhash");',
    T + 'var similarPhash = _React$useState59[0];',
    T + 'var setSimilarPhash = _React$useState59[1];',
    T + 'var _React$useState60 = useState(null);',
    T + 'var similarResults = _React$useState60[0];',
    T + 'var setSimilarResults = _React$useState60[1];',
    T + 'var _React$useState61 = useState(false);',
    T + 'var isSimilaring = _React$useState61[0];',
    T + 'var setIsSimilaring = _React$useState61[1];',
    T + 'var _React$useState62 = useState(null);',
    T + 'var similarError = _React$useState62[0];',
    T + 'var setSimilarError = _React$useState62[1];',
]
rep1(anchor, anchor + "\n\n" + "\n".join(state_lines))

# 2. Hash: pass useAdsCache
rep1('fetchJson("/api/hash", { paths: [hashPath], threads: 4 })',
     'fetchJson("/api/hash", {\n' + T*4 + 'paths: [hashPath],\n' + T*4 +
     'threads: 4,\n' + T*4 + 'useAdsCache: useAdsCache,\n' + T*3 + '})')

# 3. Hash form: ADS-cache checkbox before the children-array close
a3 = 'isHashing ? "Hashing..." : "Calculate Hash",'
i = s.index(a3)
j = s.index("],\n", i)
checkbox = (
    T*5 + 'React.createElement(\n' + T*6 + '"label",\n' + T*6 + '{\n' +
    T*7 + 'key: "adscache",\n' + T*7 + 'style: {\n' +
    T*8 + 'display: "flex",\n' + T*8 + 'alignItems: "center",\n' + T*8 + 'gap: 6,\n' +
    T*8 + 'fontSize: 13,\n' + T*8 + 'color: "#94a3b8",\n' + T*8 + 'cursor: "pointer",\n' +
    T*8 + 'whiteSpace: "nowrap",\n' + T*7 + '},\n' + T*6 + '},\n' + T*6 + '[\n' +
    T*7 + 'React.createElement("input", {\n' + T*8 + 'key: "box",\n' + T*8 + 'type: "checkbox",\n' +
    T*8 + 'checked: useAdsCache,\n' + T*8 + 'onChange: (event) => {\n' +
    T*9 + 'setUseAdsCache(event.target.checked);\n' + T*8 + '},\n' + T*7 + '}),\n' +
    T*7 + 'React.createElement("span", { key: "txt" }, "Use ADS cache"),\n' +
    T*6 + '],\n' + T*5 + '),\n'
)
s = s[:j] + checkbox + s[j:]

# 4. Delete-dupes: keep strategy in body
rep1('body: JSON.stringify({ path: deleteDupesPath, dryRun: true }),',
     'body: JSON.stringify({\n' + T*8 + 'path: deleteDupesPath,\n' + T*8 +
     'dryRun: true,\n' + T*8 + 'keep: keepStrategy,\n' + T*7 + '}),')

# 5. Delete-dupes form: keep-strategy select after the path input
a5 = 'placeholder: "Directory to deduplicate...",'
i = s.index(a5)
j = s.index("}),\n", i) + len("}),\n")
sel = (
    T*5 + 'React.createElement(\n' + T*6 + '"select",\n' + T*6 + '{\n' +
    T*7 + 'key: "keep",\n' + T*7 + 'value: keepStrategy,\n' +
    T*7 + 'onChange: (e) => {\n' + T*8 + 'setKeepStrategy(e.target.value);\n' + T*7 + '},\n' +
    T*7 + 'style: Object.assign({}, textInputStyle(), { cursor: "pointer" }),\n' +
    T*6 + '},\n' + T*6 + '[\n' +
    T*7 + 'React.createElement("option", { key: "o", value: "oldest" }, "Keep oldest"),\n' +
    T*7 + 'React.createElement("option", { key: "n", value: "newest" }, "Keep newest"),\n' +
    T*7 + 'React.createElement("option", { key: "s", value: "shortest" }, "Keep shortest name"),\n' +
    T*7 + 'React.createElement("option", { key: "l", value: "longest" }, "Keep longest name"),\n' +
    T*6 + '],\n' + T*5 + '),\n'
)
s = s[:j] + sel + s[j:]

# 6. Export: fix path bug (exportResult was sent instead of exportPath) + pass thumbnails
rep1('paths: [exportResult.split("\\n")[0] || "."],',
     'paths: [exportPath || "."],\n' + T*8 + 'thumbnails: exportThumbnails,')

# 7. Export card: thumbnails checkbox between form and result
a7 = 'exportResult && exportResult !== "Exporting..."'
i = s.index(a7)
line_start = s.rfind("\n", 0, i) + 1
t7 = (
    T*3 + 'React.createElement(\n' + T*4 + '"label",\n' + T*4 + '{\n' +
    T*5 + 'key: "thumbs",\n' + T*5 + 'style: {\n' +
    T*6 + 'display: "flex",\n' + T*6 + 'alignItems: "center",\n' + T*6 + 'gap: 6,\n' +
    T*6 + 'marginBottom: 12,\n' + T*6 + 'fontSize: 13,\n' +
    T*6 + 'color: "#94a3b8",\n' + T*6 + 'cursor: "pointer",\n' +
    T*5 + '},\n' + T*4 + '},\n' + T*4 + '[\n' +
    T*5 + 'React.createElement("input", {\n' + T*6 + 'key: "box",\n' + T*6 + 'type: "checkbox",\n' +
    T*6 + 'checked: exportThumbnails,\n' + T*6 + 'disabled: exportFormat !== "html",\n' +
    T*6 + 'onChange: (e) => {\n' + T*7 + 'setExportThumbnails(e.target.checked);\n' +
    T*6 + '},\n' + T*5 + '}),\n' +
    T*5 + 'React.createElement(\n' + T*6 + '"span",\n' + T*6 + '{ key: "txt" },\n' +
    T*6 + '"Embed file thumbnails (HTML export only)",\n' + T*5 + '),\n' +
    T*4 + '],\n' + T*3 + '),\n'
)
s = s[:line_start] + t7 + s[line_start:]

# 8. renderSimilar() before renderExport()
sim_lines = [
    T + 'function renderSimilar() {',
    T*2 + 'return React.createElement(Card, { title: "Visual Similarity" }, [',
    T*3 + 'React.createElement(',
    T*4 + '"div",',
    T*4 + '{ key: "desc", style: { marginBottom: 16, color: "#94a3b8" } },',
    T*4 + '"Find visually similar images by perceptual hash (pairwise inside the given folder).",',
    T*3 + '),',
    T*3 + 'React.createElement(',
    T*4 + '"form",',
    T*4 + '{',
    T*5 + 'key: "form",',
    T*5 + 'onSubmit: (e) => {',
    T*6 + 'e.preventDefault();',
    T*6 + 'if (!similarPath) return;',
    T*6 + 'setIsSimilaring(true);',
    T*6 + 'setSimilarError(null);',
    T*6 + 'setSimilarResults(null);',
    T*6 + 'fetchJson("/api/similar", {',
    T*7 + 'paths: [similarPath],',
    T*7 + 'threshold: parseInt(similarThreshold, 10) || 10,',
    T*7 + 'phashAlgo: similarPhash,',
    T*6 + '})',
    T*7 + '.then((data) => {',
    T*8 + 'if (data.error) {',
    T*9 + 'setSimilarError(data.error);',
    T*9 + 'return;',
    T*8 + '}',
    T*8 + 'setSimilarResults(data);',
    T*7 + '})',
    T*7 + '.catch((error) => {',
    T*8 + 'setSimilarError(error.message);',
    T*7 + '})',
    T*7 + '.finally(() => {',
    T*8 + 'setIsSimilaring(false);',
    T*7 + '});',
    T*5 + '},',
    T*5 + 'style: {',
    T*6 + 'display: "flex",',
    T*6 + 'gap: 12,',
    T*6 + 'marginBottom: 20,',
    T*6 + 'flexWrap: "wrap",',
    T*5 + '},',
    T*4 + '},',
    T*4 + '[',
    T*5 + 'React.createElement("input", {',
    T*6 + 'key: "path",',
    T*6 + 'type: "text",',
    T*6 + 'value: similarPath,',
    T*6 + 'onChange: (e) => {',
    T*7 + 'setSimilarPath(e.target.value);',
    T*6 + '},',
    T*6 + 'placeholder: "Directory of images to compare...",',
    T*6 + 'style: Object.assign({}, textInputStyle(), { flex: "3 1 240px" }),',
    T*5 + '}),',
    T*5 + 'React.createElement("input", {',
    T*6 + 'key: "threshold",',
    T*6 + 'type: "number",',
    T*6 + 'min: 0,',
    T*6 + 'max: 64,',
    T*6 + 'value: similarThreshold,',
    T*6 + 'onChange: (e) => {',
    T*7 + 'setSimilarThreshold(e.target.value);',
    T*6 + '},',
    T*6 + 'placeholder: "Threshold 0-64",',
    T*6 + 'title: "Hamming distance cutoff: lower is stricter (0 = identical, 64 = anything)",',
    T*6 + 'style: Object.assign({}, textInputStyle(), { maxWidth: 120 }),',
    T*5 + '}),',
    T*5 + 'React.createElement(',
    T*6 + '"select",',
    T*6 + '{',
    T*7 + 'key: "phash",',
    T*7 + 'value: similarPhash,',
    T*7 + 'onChange: (e) => {',
    T*8 + 'setSimilarPhash(e.target.value);',
    T*7 + '},',
    T*7 + 'title: "Perceptual hash algorithm",',
    T*7 + 'style: Object.assign({}, textInputStyle(), {',
    T*8 + 'cursor: "pointer",',
    T*8 + 'maxWidth: 140,',
    T*7 + '}),',
    T*6 + '},',
    T*6 + '[',
    T*7 + 'React.createElement("option", { key: "d", value: "dhash" }, "dHash"),',
    T*7 + 'React.createElement("option", { key: "a", value: "ahash" }, "aHash"),',
    T*7 + 'React.createElement("option", { key: "p", value: "phash" }, "pHash"),',
    T*6 + '],',
    T*5 + '),',
    T*5 + 'React.createElement(',
    T*6 + '"button",',
    T*6 + '{',
    T*7 + 'key: "btn",',
    T*7 + 'type: "submit",',
    T*7 + 'disabled: isSimilaring,',
    T*7 + 'style: primaryButtonStyle("#a78bfa", isSimilaring),',
    T*6 + '},',
    T*6 + 'isSimilaring ? "Comparing..." : "Find Similar",',
    T*5 + '),',
    T*4 + '],',
    T*3 + '),',
    T*3 + 'similarError &&',
    T*4 + 'React.createElement(',
    T*5 + '"div",',
    T*5 + '{ key: "error", style: { color: "#f87171" } },',
    T*5 + 'similarError,',
    T*4 + '),',
    T*3 + 'similarResults &&',
    T*4 + 'React.createElement(',
    T*5 + '"p",',
    T*5 + '{ key: "count" },',
    T*5 + '`Compared ${similarResults.candidates} candidates` +',
    T*6 + '(similarResults.truncated ? " (capped at 60)" : "") +',
    T*6 + '` - ${similarResults.pairs.length} similar pair(s).`,',
    T*4 + '),',
    T*3 + 'similarResults && similarResults.pairs.length > 0',
    T*4 + '? tableShell(',
    T*5 + 'React.createElement(',
    T*6 + '"table",',
    T*6 + '{',
    T*7 + 'style: {',
    T*8 + 'width: "100%",',
    T*8 + 'textAlign: "left",',
    T*8 + 'borderCollapse: "collapse",',
    T*7 + '},',
    T*6 + '},',
    T*6 + '[',
    T*7 + 'React.createElement(',
    T*8 + '"thead",',
    T*8 + '{ key: "head" },',
    T*8 + 'React.createElement("tr", null, [',
    T*9 + 'React.createElement(',
    T*10 + '"th",',
    T*10 + '{',
    T*11 + 'key: "a",',
    T*11 + 'style: { padding: 12, borderBottom: "1px solid #1e293b" },',
    T*10 + '},',
    T*10 + '"File A",',
    T*9 + '),',
    T*9 + 'React.createElement(',
    T*10 + '"th",',
    T*10 + '{',
    T*11 + 'key: "b",',
    T*11 + 'style: { padding: 12, borderBottom: "1px solid #1e293b" },',
    T*10 + '},',
    T*10 + '"File B",',
    T*9 + '),',
    T*8 + ']),',
    T*7 + '),',
    T*7 + 'React.createElement(',
    T*8 + '"tbody",',
    T*8 + '{ key: "body" },',
    T*8 + 'similarResults.pairs',
    T*9 + '.slice(0, 100)',
    T*9 + '.map((pair, index) =>',
    T*10 + 'React.createElement("tr", { key: index }, [',
    T*11 + 'React.createElement(',
    T*12 + '"td",',
    T*12 + '{',
    T*13 + 'key: "a",',
    T*13 + 'style: { padding: 12, borderBottom: "1px solid #1e293b" },',
    T*12 + '},',
    T*12 + 'pair.a,',
    T*11 + '),',
    T*11 + 'React.createElement(',
    T*12 + '"td",',
    T*12 + '{',
    T*13 + 'key: "b",',
    T*13 + 'style: { padding: 12, borderBottom: "1px solid #1e293b" },',
    T*12 + '},',
    T*12 + 'pair.b,',
    T*11 + '),',
    T*10 + ']),',
    T*9 + '),',
    T*8 + '),',
    T*6 + '],',
    T*5 + '),',
    T*4 + ')',
    T*4 + ': similarResults',
    T*4 + '? React.createElement(',
    T*5 + '"div",',
    T*5 + '{ key: "empty", style: { color: "#64748b" } },',
    T*5 + '"No similar pairs found at this threshold.",',
    T*4 + ')',
    T*4 + ': null,',
    T*2 + ']);',
    T + '}',
    '',
]
sim = "\n".join(sim_lines) + "\n"
rep1(T + 'function renderExport() {', sim + T + 'function renderExport() {')

# 9. Dispatch case
rep1('content = renderSearch();\n' + T + '}',
     'content = renderSearch();\n' + T + '} else if (activeTab === "similar") {\n' +
     T*2 + 'content = renderSimilar();\n' + T + '}')

# 10. Tab button after Scrub
a10 = '"Scrub",\n' + T*6 + '),\n'
assert s.count(a10) == 1, "scrub anchor count %d" % s.count(a10)
btn = a10 + (
    T*6 + 'React.createElement(\n' + T*7 + '"button",\n' + T*7 + '{\n' +
    T*8 + 'key: "similar",\n' + T*8 + 'onClick: () => {\n' +
    T*9 + 'setActiveTab("similar");\n' + T*8 + '},\n' +
    T*8 + 'style: buttonStyle(activeTab === "similar"),\n' +
    T*7 + '},\n' + T*7 + '"Similar",\n' + T*6 + '),\n'
)
s = s.replace(a10, btn, 1)

io.open(p, 'w', encoding='utf-8', newline='\n').write(s)
print("all 10 edits applied; file lines:", s.count("\n"))
