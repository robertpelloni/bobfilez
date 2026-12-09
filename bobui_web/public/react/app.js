import React, { useEffect, useMemo, useState } from "https://esm.sh/react@18";
import { createRoot } from "https://esm.sh/react-dom@18/client";

function cardStyle() {
	return {
		background: "rgba(15, 23, 42, 0.9)",
		border: "1px solid rgba(148, 163, 184, 0.2)",
		borderRadius: 16,
		padding: 20,
		boxShadow: "0 20px 60px rgba(0,0,0,0.35)",
	};
}

function buttonStyle(active) {
	return {
		background: "none",
		border: "none",
		color: active ? "#38bdf8" : "#94a3b8",
		cursor: "pointer",
		fontSize: 16,
		fontWeight: active ? 700 : 400,
	};
}

function primaryButtonStyle(color, busy) {
	return {
		padding: "10px 24px",
		borderRadius: 8,
		background: color,
		color: "#fff",
		border: "none",
		cursor: busy ? "wait" : "pointer",
	};
}

function textInputStyle() {
	return {
		flex: 1,
		padding: "10px 14px",
		borderRadius: 8,
		border: "1px solid #334155",
		background: "#0f172a",
		color: "#fff",
	};
}

function tableShell(children) {
	return React.createElement(
		"div",
		{
			style: {
				maxHeight: 420,
				overflowY: "auto",
				background: "#0f172a",
				borderRadius: 8,
			},
		},
		children,
	);
}

function Card(props) {
	return React.createElement("div", { style: cardStyle() }, [
		React.createElement(
			"h3",
			{ key: "title", style: { marginTop: 0 } },
			props.title,
		),
		props.children,
	]);
}

function StatusBadge(props) {
	return React.createElement(
		"div",
		{
			style: {
				color: props.color,
				fontWeight: 600,
				background: "rgba(0,0,0,0.2)",
				padding: "6px 12px",
				borderRadius: 20,
			},
		},
		props.children,
	);
}

function normalizeScanResults(data) {
	if (!Array.isArray(data)) {
		return [];
	}

	return data.map((row) => ({
		path: row.path || row.filename || row.uri || "",
		size: row.size || 0,
	}));
}

function normalizeDuplicateResults(data) {
	if (!Array.isArray(data)) {
		return [];
	}

	return data.map((group) => {
		var files = Array.isArray(group.files)
			? group.files.map((file) => {
					if (typeof file === "string") {
						return file;
					}
					return file.path || file.filename || file.uri || "";
				})
			: [];

		return {
			hash: group.hash || group.fast64 || "",
			size: group.size || 0,
			files: files,
		};
	});
}

function normalizeHashResults(data) {
	if (!Array.isArray(data)) {
		return [];
	}

	return data.map((row) => ({
		path: row.path || row.filename || row.uri || "",
		hash: row.hash || row.fast64 || "",
	}));
}

function normalizeStats(data) {
	if (!data || typeof data !== "object") {
		return null;
	}

	return {
		totalFiles: data.total_files || 0,
		totalDirectories: data.total_directories || 0,
		totalSize: data.total_size || 0,
		totalSizeHuman: data.total_size_human || "0 B",
		extensions: Array.isArray(data.extensions) ? data.extensions : [],
		sizeDistribution: data.size_distribution || {},
	};
}

function normalizeMetadata(data) {
	if (!Array.isArray(data)) {
		return [];
	}

	return data.map((row) => ({
		path: row.path || "",
		taken: row.taken || "n/a",
		gps:
			row.gps_lat !== undefined && row.gps_lon !== undefined
				? `${row.gps_lat}, ${row.gps_lon}`
				: "n/a",
	}));
}

function normalizeLintResults(data) {
	if (!Array.isArray(data)) {
		return [];
	}

	return data.map((row) => ({
		path: row.path || row.uri || "",
		type: row.type || "Unknown",
		details: row.details || "",
	}));
}

function normalizeHistory(data) {
	if (!Array.isArray(data)) {
		return [];
	}

	return data.map((row) => ({
		id: row.id || 0,
		type: row.type || "unknown",
		source: row.source || "",
		dest: row.dest || "",
		timestamp: row.timestamp || "",
		undone: Boolean(row.undone),
	}));
}

function normalizeIgnoreRules(data) {
	if (!Array.isArray(data)) {
		return [];
	}

	return data.map((row) => ({
		id: row.id || 0,
		pattern: row.pattern || "",
		reason: row.reason || "",
	}));
}

function unwrapItems(data) {
	// Schema v2: array payloads arrive wrapped as
	// {schema_version: 2, items: [...]}; hand callers the bare
	// array they have always mapped over. Object payloads (and
	// error envelopes) pass through untouched.
	return data && !Array.isArray(data) && Array.isArray(data.items)
		? data.items
		: data;
}

function fetchJson(url, body) {
	return fetch(url, {
		method: "POST",
		headers: { "Content-Type": "application/json" },
		body: JSON.stringify(body),
	})
		.then((response) => response.json())
		.then(unwrapItems);
}

function fetchGetJson(url) {
	return fetch(url)
		.then((response) => response.json())
		.then(unwrapItems);
}

function App() {
	var _React$useState = useState("dashboard");
	var activeTab = _React$useState[0];
	var setActiveTab = _React$useState[1];

	var _React$useState2 = useState("checking");
	var apiStatus = _React$useState2[0];
	var setApiStatus = _React$useState2[1];

	var _React$useState3 = useState("");
	var scanPath = _React$useState3[0];
	var setScanPath = _React$useState3[1];
	var _React$useState4 = useState([]);
	var scanResults = _React$useState4[0];
	var setScanResults = _React$useState4[1];
	var _React$useState5 = useState(null);
	var scanError = _React$useState5[0];
	var setScanError = _React$useState5[1];
	var _React$useState6 = useState(false);
	var isScanning = _React$useState6[0];
	var setIsScanning = _React$useState6[1];

	var _React$useState7 = useState("");
	var dupePath = _React$useState7[0];
	var setDupePath = _React$useState7[1];
	var _React$useState8 = useState([]);
	var dupeResults = _React$useState8[0];
	var setDupeResults = _React$useState8[1];
	var _React$useState9 = useState(null);
	var dupeError = _React$useState9[0];
	var setDupeError = _React$useState9[1];
	var _React$useState10 = useState(false);
	var isFindingDupes = _React$useState10[0];
	var setIsFindingDupes = _React$useState10[1];

	var _React$useState11 = useState("");
	var statsPath = _React$useState11[0];
	var setStatsPath = _React$useState11[1];
	var _React$useState12 = useState(null);
	var statsResults = _React$useState12[0];
	var setStatsResults = _React$useState12[1];
	var _React$useState13 = useState(null);
	var statsError = _React$useState13[0];
	var setStatsError = _React$useState13[1];
	var _React$useState14 = useState(false);
	var isFindingStats = _React$useState14[0];
	var setIsFindingStats = _React$useState14[1];

	var _React$useState15 = useState("");
	var hashPath = _React$useState15[0];
	var setHashPath = _React$useState15[1];
	var _React$useState16 = useState([]);
	var hashResults = _React$useState16[0];
	var setHashResults = _React$useState16[1];
	var _React$useState17 = useState(null);
	var hashError = _React$useState17[0];
	var setHashError = _React$useState17[1];
	var _React$useState18 = useState(false);
	var isHashing = _React$useState18[0];
	var setIsHashing = _React$useState18[1];

	var _React$useState54 = useState(false);
	var useAdsCache = _React$useState54[0];
	var setUseAdsCache = _React$useState54[1];
	var _React$useState55 = useState("oldest");
	var keepStrategy = _React$useState55[0];
	var setKeepStrategy = _React$useState55[1];
	var _React$useState56 = useState(false);
	var exportThumbnails = _React$useState56[0];
	var setExportThumbnails = _React$useState56[1];
	var _React$useState57 = useState("");
	var similarPath = _React$useState57[0];
	var setSimilarPath = _React$useState57[1];
	var _React$useState58 = useState("10");
	var similarThreshold = _React$useState58[0];
	var setSimilarThreshold = _React$useState58[1];
	var _React$useState59 = useState("dhash");
	var similarPhash = _React$useState59[0];
	var setSimilarPhash = _React$useState59[1];
	var _React$useState60 = useState(null);
	var similarResults = _React$useState60[0];
	var setSimilarResults = _React$useState60[1];
	var _React$useState61 = useState(false);
	var isSimilaring = _React$useState61[0];
	var setIsSimilaring = _React$useState61[1];
	var _React$useState62 = useState(null);
	var similarError = _React$useState62[0];
	var setSimilarError = _React$useState62[1];

	var _React$useState19 = useState("");
	var metadataPath = _React$useState19[0];
	var setMetadataPath = _React$useState19[1];
	var _React$useState20 = useState([]);
	var metadataResults = _React$useState20[0];
	var setMetadataResults = _React$useState20[1];
	var _React$useState21 = useState(null);
	var metadataError = _React$useState21[0];
	var setMetadataError = _React$useState21[1];
	var _React$useState22 = useState(false);
	var isReadingMetadata = _React$useState22[0];
	var setIsReadingMetadata = _React$useState22[1];

	var _React$useState23 = useState("");
	var lintPath = _React$useState23[0];
	var setLintPath = _React$useState23[1];
	var _React$useState24 = useState([]);
	var lintResults = _React$useState24[0];
	var setLintResults = _React$useState24[1];
	var _React$useState25 = useState(null);
	var lintError = _React$useState25[0];
	var setLintError = _React$useState25[1];
	var _React$useState26 = useState(false);
	var isLinting = _React$useState26[0];
	var setIsLinting = _React$useState26[1];

	var _React$useState27 = useState([]);
	var historyResults = _React$useState27[0];
	var setHistoryResults = _React$useState27[1];
	var _React$useState28 = useState(null);
	var historyError = _React$useState28[0];
	var setHistoryError = _React$useState28[1];
	var _React$useState29 = useState(false);
	var isLoadingHistory = _React$useState29[0];
	var setIsLoadingHistory = _React$useState29[1];

	var _React$useState30 = useState([]);
	var ignoreRules = _React$useState30[0];
	var setIgnoreRules = _React$useState30[1];
	var _React$useState31 = useState(null);
	var ignoreError = _React$useState31[0];
	var setIgnoreError = _React$useState31[1];
	var _React$useState32 = useState(false);
	var isLoadingIgnore = _React$useState32[0];
	var setIsLoadingIgnore = _React$useState32[1];
	var _React$useState33 = useState("");
	var ignorePattern = _React$useState33[0];
	var setIgnorePattern = _React$useState33[1];
	var _React$useState34 = useState("");
	var ignoreReason = _React$useState34[0];
	var setIgnoreReason = _React$useState34[1];
	var _React$useState35 = useState(false);
	var isSavingIgnore = _React$useState35[0];
	var setIsSavingIgnore = _React$useState35[1];

	// Flow state
	var _React$useState36 = useState([]);
	var flowWorkflows = _React$useState36[0];
	var setFlowWorkflows = _React$useState36[1];
	var _React$useState37 = useState("");
	var flowPayload = _React$useState37[0];
	var setFlowPayload = _React$useState37[1];
	var _React$useState38 = useState("");
	var flowResult = _React$useState38[0];
	var setFlowResult = _React$useState38[1];

	// Scrub state
	var _React$useState39 = useState("");
	var scrubPath = _React$useState39[0];
	var setScrubPath = _React$useState39[1];
	var _React$useState40 = useState("");
	var scrubResult = _React$useState40[0];
	var setScrubResult = _React$useState40[1];

	// Search state
	var _React$useState41 = useState("");
	var searchQuery = _React$useState41[0];
	var setSearchQuery = _React$useState41[1];
	var _React$useState42 = useState("");
	var searchPath = _React$useState42[0];
	var setSearchPath = _React$useState42[1];
	var _React$useState43 = useState([]);
	var searchResults = _React$useState43[0];
	var setSearchResults = _React$useState43[1];
	var _React$useState44 = useState(false);
	var searchContent = _React$useState44[0];
	var setSearchContent = _React$useState44[1];

	// Export state
	// exportPath's hook was missing entirely (2026-12-07 QA audit: the
	// Export tab crashed with ReferenceError: exportPath is not defined).
	// Deliberately NOT renumbered into the _React$useStateNN sequence:
	// hook call order just needs to be unconditional and stable per render.
	var _React$useStateExportPath = useState("");
	var exportPath = _React$useStateExportPath[0];
	var setExportPath = _React$useStateExportPath[1];
	var _React$useState45 = useState("json");
	var exportFormat = _React$useState45[0];
	var setExportFormat = _React$useState45[1];
	var _React$useState46 = useState("");
	var exportResult = _React$useState46[0];
	var setExportResult = _React$useState46[1];

	// Organize state
	var _React$useState47 = useState("");
	var organizePath = _React$useState47[0];
	var setOrganizePath = _React$useState47[1];
	var _React$useState48 = useState("{extension}/{year}/{name}");
	var organizeRule = _React$useState48[0];
	var setOrganizeRule = _React$useState48[1];
	var _React$useState49 = useState("");
	var organizeResult = _React$useState49[0];
	var setOrganizeResult = _React$useState49[1];

	// Count state
	var _React$useState50 = useState("");
	var countPath = _React$useState50[0];
	var setCountPath = _React$useState50[1];
	var _React$useState51 = useState(null);
	var countResult = _React$useState51[0];
	var _React$useState52 = React.useState(""),
		deleteDupesPath = _React$useState52[0],
		setDeleteDupesPath = _React$useState52[1];
	var _React$useState53 = React.useState(null),
		deleteDupesResult = _React$useState53[0],
		setDeleteDupesResult = _React$useState53[1];
	var setCountResult = _React$useState51[1];

	useEffect(() => {
		fetch("/api/health")
			.then((response) => {
				setApiStatus(response.ok ? "online" : "degraded");
			})
			.catch(() => {
				setApiStatus("offline");
			});
	}, []);

	var statusColor = useMemo(() => {
		if (apiStatus === "online") {
			return "#34d399";
		}
		if (apiStatus === "degraded") {
			return "#fbbf24";
		}
		if (apiStatus === "checking") {
			return "#60a5fa";
		}
		return "#f87171";
	}, [apiStatus]);

	function handleScan(event) {
		event.preventDefault();
		if (!scanPath) {
			return;
		}

		setIsScanning(true);
		setScanError(null);
		setScanResults([]);

		fetchJson("/api/scan", { paths: [scanPath], recursive: true })
			.then((data) => {
				if (data.error) {
					setScanError(data.error);
					return;
				}
				setScanResults(normalizeScanResults(data));
			})
			.catch((error) => {
				setScanError(error.message);
			})
			.finally(() => {
				setIsScanning(false);
			});
	}

	function handleDuplicates(event) {
		event.preventDefault();
		if (!dupePath) {
			return;
		}

		setIsFindingDupes(true);
		setDupeError(null);
		setDupeResults([]);

		fetchJson("/api/duplicates", {
			paths: [dupePath],
			mode: "fast",
			recursive: true,
		})
			.then((data) => {
				if (data.error) {
					setDupeError(data.error);
					return;
				}
				setDupeResults(normalizeDuplicateResults(data));
			})
			.catch((error) => {
				setDupeError(error.message);
			})
			.finally(() => {
				setIsFindingDupes(false);
			});
	}

	function handleStats(event) {
		event.preventDefault();
		if (!statsPath) {
			return;
		}

		setIsFindingStats(true);
		setStatsError(null);
		setStatsResults(null);

		fetchJson("/api/stats", { paths: [statsPath] })
			.then((data) => {
				if (data.error) {
					setStatsError(data.error);
					return;
				}
				setStatsResults(normalizeStats(data));
			})
			.catch((error) => {
				setStatsError(error.message);
			})
			.finally(() => {
				setIsFindingStats(false);
			});
	}

	function handleHash(event) {
		event.preventDefault();
		if (!hashPath) {
			return;
		}

		setIsHashing(true);
		setHashError(null);
		setHashResults([]);

		fetchJson("/api/hash", {
				paths: [hashPath],
				threads: 4,
				useAdsCache: useAdsCache,
			})
			.then((data) => {
				if (data.error) {
					setHashError(data.error);
					return;
				}
				setHashResults(normalizeHashResults(data));
			})
			.catch((error) => {
				setHashError(error.message);
			})
			.finally(() => {
				setIsHashing(false);
			});
	}

	function handleMetadata(event) {
		event.preventDefault();
		if (!metadataPath) {
			return;
		}

		setIsReadingMetadata(true);
		setMetadataError(null);
		setMetadataResults([]);

		fetchJson("/api/metadata", { paths: [metadataPath] })
			.then((data) => {
				if (data.error) {
					setMetadataError(data.error);
					return;
				}
				setMetadataResults(normalizeMetadata(data));
			})
			.catch((error) => {
				setMetadataError(error.message);
			})
			.finally(() => {
				setIsReadingMetadata(false);
			});
	}

	function handleLint(event) {
		event.preventDefault();
		if (!lintPath) {
			return;
		}

		setIsLinting(true);
		setLintError(null);
		setLintResults([]);

		fetchJson("/api/lint", { paths: [lintPath] })
			.then((data) => {
				if (data.error) {
					setLintError(data.error);
					return;
				}
				setLintResults(normalizeLintResults(data));
			})
			.catch((error) => {
				setLintError(error.message);
			})
			.finally(() => {
				setIsLinting(false);
			});
	}

	function loadHistory() {
		setIsLoadingHistory(true);
		setHistoryError(null);

		fetchGetJson("/api/history")
			.then((data) => {
				if (data.error) {
					setHistoryError(data.error);
					return;
				}
				setHistoryResults(normalizeHistory(data));
			})
			.catch((error) => {
				setHistoryError(error.message);
			})
			.finally(() => {
				setIsLoadingHistory(false);
			});
	}

	function loadIgnoreRules() {
		setIsLoadingIgnore(true);
		setIgnoreError(null);

		fetchGetJson("/api/ignore")
			.then((data) => {
				if (data.error) {
					setIgnoreError(data.error);
					return;
				}
				setIgnoreRules(normalizeIgnoreRules(data));
			})
			.catch((error) => {
				setIgnoreError(error.message);
			})
			.finally(() => {
				setIsLoadingIgnore(false);
			});
	}

	function handleIgnoreAdd(event) {
		event.preventDefault();
		if (!ignorePattern) {
			return;
		}

		setIsSavingIgnore(true);
		setIgnoreError(null);

		fetchJson("/api/ignore/add", {
			pattern: ignorePattern,
			reason: ignoreReason,
		})
			.then((data) => {
				if (data.error) {
					setIgnoreError(data.error);
					return;
				}
				setIgnorePattern("");
				setIgnoreReason("");
				loadIgnoreRules();
			})
			.catch((error) => {
				setIgnoreError(error.message);
			})
			.finally(() => {
				setIsSavingIgnore(false);
			});
	}

	function handleIgnoreRemove(pattern) {
		setIsSavingIgnore(true);
		setIgnoreError(null);

		fetchJson("/api/ignore/remove", { pattern: pattern })
			.then((data) => {
				if (data.error) {
					setIgnoreError(data.error);
					return;
				}
				loadIgnoreRules();
			})
			.catch((error) => {
				setIgnoreError(error.message);
			})
			.finally(() => {
				setIsSavingIgnore(false);
			});
	}

	useEffect(() => {
		if (
			activeTab === "history" &&
			historyResults.length === 0 &&
			!isLoadingHistory &&
			!historyError
		) {
			loadHistory();
		}
	}, [activeTab, historyResults.length, isLoadingHistory, historyError]);

	useEffect(() => {
		if (
			activeTab === "ignore" &&
			ignoreRules.length === 0 &&
			!isLoadingIgnore &&
			!ignoreError
		) {
			loadIgnoreRules();
		}
	}, [activeTab, ignoreRules.length, isLoadingIgnore, ignoreError]);

	function renderDashboard() {
		return React.createElement(
			"div",
			{
				style: {
					display: "grid",
					gap: 24,
					gridTemplateColumns: "repeat(auto-fit, minmax(260px, 1fr))",
				},
			},
			[
				React.createElement(
					Card,
					{ key: "qt", title: "Qt / BobUI" },
					React.createElement(
						"p",
						null,
						"Modern native shell path using Qt6 with BobUI Omni wiring and dedicated demo frontends.",
					),
				),
				React.createElement(
					Card,
					{ key: "juce", title: "JUCE" },
					React.createElement(
						"p",
						null,
						"Native lane with scanner, duplicate, statistics, metadata, and lint workflows driven directly from fo_core.",
					),
				),
				React.createElement(
					Card,
					{ key: "btk", title: "BTK / CopperSpice" },
					React.createElement(
						"p",
						null,
						"Research-native lane with a simplified widget demo and safer queued cross-thread result handoff across scan, duplicates, stats, hash, metadata, and lint.",
					),
				),
				React.createElement(
					Card,
					{ key: "web", title: "React / Express" },
					React.createElement(
						"p",
						null,
						"No-build SPA wired to fo_cli-backed JSON endpoints for scanning, duplicates, stats, hashing, metadata, lint, history, and ignore-rule management.",
					),
				),
			],
		);
	}

	function renderScan() {
		return React.createElement(Card, { title: "File Scanner" }, [
			React.createElement(
				"form",
				{
					key: "form",
					onSubmit: handleScan,
					style: { display: "flex", gap: 12, marginBottom: 20 },
				},
				[
					React.createElement("input", {
						key: "input",
						type: "text",
						value: scanPath,
						onChange: (event) => {
							setScanPath(event.target.value);
						},
						placeholder: "Enter absolute directory path (e.g. C:/Users/Public)",
						style: textInputStyle(),
					}),
					React.createElement(
						"button",
						{
							key: "button",
							type: "submit",
							disabled: isScanning,
							style: primaryButtonStyle("#3b82f6", isScanning),
						},
						isScanning ? "Scanning..." : "Scan",
					),
				],
			),
			scanError &&
				React.createElement(
					"div",
					{ key: "error", style: { color: "#f87171" } },
					scanError,
				),
			React.createElement(
				"p",
				{ key: "count" },
				`Found ${scanResults.length} items.`,
			),
			scanResults.length > 0 &&
				tableShell(
					React.createElement(
						"table",
						{
							style: {
								width: "100%",
								textAlign: "left",
								borderCollapse: "collapse",
							},
						},
						[
							React.createElement(
								"thead",
								{ key: "head" },
								React.createElement("tr", null, [
									React.createElement(
										"th",
										{
											key: "path",
											style: { padding: 12, borderBottom: "1px solid #1e293b" },
										},
										"Path",
									),
									React.createElement(
										"th",
										{
											key: "size",
											style: { padding: 12, borderBottom: "1px solid #1e293b" },
										},
										"Size (bytes)",
									),
								]),
							),
							React.createElement(
								"tbody",
								{ key: "body" },
								scanResults
									.slice(0, 100)
									.map((row, index) =>
										React.createElement("tr", { key: index }, [
											React.createElement(
												"td",
												{
													key: "path",
													style: {
														padding: "8px 12px",
														borderBottom: "1px solid #1e293b",
														wordBreak: "break-all",
													},
												},
												row.path,
											),
											React.createElement(
												"td",
												{
													key: "size",
													style: {
														padding: "8px 12px",
														borderBottom: "1px solid #1e293b",
													},
												},
												row.size,
											),
										]),
									),
							),
						],
					),
				),
			scanResults.length > 100 &&
				React.createElement(
					"p",
					{
						key: "truncated",
						style: { color: "#94a3b8", fontSize: 13, marginTop: 8 },
					},
					"Showing first 100 items...",
				),
		]);
	}

	function renderDuplicates() {
		return React.createElement(Card, { title: "Duplicate Finder" }, [
			React.createElement(
				"form",
				{
					key: "form",
					onSubmit: handleDuplicates,
					style: { display: "flex", gap: 12, marginBottom: 20 },
				},
				[
					React.createElement("input", {
						key: "input",
						type: "text",
						value: dupePath,
						onChange: (event) => {
							setDupePath(event.target.value);
						},
						placeholder: "Enter absolute directory path (e.g. C:/Users/Public)",
						style: textInputStyle(),
					}),
					React.createElement(
						"button",
						{
							key: "button",
							type: "submit",
							disabled: isFindingDupes,
							style: primaryButtonStyle("#8b5cf6", isFindingDupes),
						},
						isFindingDupes ? "Searching..." : "Find Dupes",
					),
				],
			),
			dupeError &&
				React.createElement(
					"div",
					{ key: "error", style: { color: "#f87171" } },
					dupeError,
				),
			React.createElement(
				"p",
				{ key: "count" },
				`Found ${dupeResults.length} duplicate groups.`,
			),
			dupeResults.length > 0 &&
				React.createElement(
					"div",
					{
						key: "groups",
						style: { display: "flex", flexDirection: "column", gap: 16 },
					},
					dupeResults.slice(0, 50).map((group, index) =>
						React.createElement(
							"div",
							{
								key: index,
								style: {
									background: "#0f172a",
									border: "1px solid #1e293b",
									borderRadius: 8,
									padding: 16,
								},
							},
							[
								React.createElement(
									"div",
									{
										key: "header",
										style: {
											display: "flex",
											justifyContent: "space-between",
											color: "#94a3b8",
											fontSize: 13,
											marginBottom: 8,
										},
									},
									[
										React.createElement(
											"span",
											{ key: "hash" },
											`Hash: ${group.hash}`,
										),
										React.createElement(
											"span",
											{ key: "size" },
											`Size: ${group.size} bytes`,
										),
									],
								),
								React.createElement(
									"ul",
									{ key: "files", style: { margin: 0, paddingLeft: 20 } },
									group.files.map((file, fileIndex) =>
										React.createElement(
											"li",
											{
												key: fileIndex,
												style: { color: "#e2e8f0", wordBreak: "break-all" },
											},
											file,
										),
									),
								),
							],
						),
					),
				),
			dupeResults.length > 50 &&
				React.createElement(
					"p",
					{
						key: "truncated",
						style: { color: "#94a3b8", fontSize: 13, marginTop: 8 },
					},
					"Showing first 50 groups...",
				),
		]);
	}

	function renderStats() {
		var stats = statsResults;
		return React.createElement(Card, { title: "Directory Statistics" }, [
			React.createElement(
				"form",
				{
					key: "form",
					onSubmit: handleStats,
					style: { display: "flex", gap: 12, marginBottom: 20 },
				},
				[
					React.createElement("input", {
						key: "input",
						type: "text",
						value: statsPath,
						onChange: (event) => {
							setStatsPath(event.target.value);
						},
						placeholder: "Enter absolute directory path (e.g. C:/Users/Public)",
						style: textInputStyle(),
					}),
					React.createElement(
						"button",
						{
							key: "button",
							type: "submit",
							disabled: isFindingStats,
							style: primaryButtonStyle("#10b981", isFindingStats),
						},
						isFindingStats ? "Calculating..." : "Get Stats",
					),
				],
			),
			statsError &&
				React.createElement(
					"div",
					{ key: "error", style: { color: "#f87171" } },
					statsError,
				),
			stats &&
				React.createElement(
					"div",
					{
						key: "stats-grid",
						style: {
							display: "grid",
							gap: 16,
							gridTemplateColumns: "repeat(auto-fit, minmax(220px, 1fr))",
						},
					},
					[
						React.createElement(
							"div",
							{
								key: "files",
								style: { background: "#0f172a", padding: 16, borderRadius: 8 },
							},
							[
								React.createElement(
									"h4",
									{
										key: "title",
										style: { margin: "0 0 8px 0", color: "#94a3b8" },
									},
									"Total Files",
								),
								React.createElement(
									"div",
									{ key: "value", style: { fontSize: 24, fontWeight: "bold" } },
									stats.totalFiles,
								),
							],
						),
						React.createElement(
							"div",
							{
								key: "dirs",
								style: { background: "#0f172a", padding: 16, borderRadius: 8 },
							},
							[
								React.createElement(
									"h4",
									{
										key: "title",
										style: { margin: "0 0 8px 0", color: "#94a3b8" },
									},
									"Directories",
								),
								React.createElement(
									"div",
									{ key: "value", style: { fontSize: 24, fontWeight: "bold" } },
									stats.totalDirectories,
								),
							],
						),
						React.createElement(
							"div",
							{
								key: "size",
								style: { background: "#0f172a", padding: 16, borderRadius: 8 },
							},
							[
								React.createElement(
									"h4",
									{
										key: "title",
										style: { margin: "0 0 8px 0", color: "#94a3b8" },
									},
									"Total Size",
								),
								React.createElement(
									"div",
									{ key: "value", style: { fontSize: 24, fontWeight: "bold" } },
									stats.totalSizeHuman,
								),
							],
						),
						React.createElement(
							"div",
							{
								key: "extensions",
								style: {
									background: "#0f172a",
									padding: 16,
									borderRadius: 8,
									gridColumn: "1 / -1",
								},
							},
							[
								React.createElement(
									"h4",
									{
										key: "title",
										style: { margin: "0 0 12px 0", color: "#94a3b8" },
									},
									"Top Extensions",
								),
								React.createElement(
									"div",
									{
										key: "chips",
										style: { display: "flex", flexWrap: "wrap", gap: 8 },
									},
									stats.extensions.slice(0, 20).map((entry) =>
										React.createElement(
											"div",
											{
												key: entry.ext,
												style: {
													background: "#1e293b",
													padding: "4px 10px",
													borderRadius: 12,
													fontSize: 13,
												},
											},
											`${entry.ext || "(none)"}: ${entry.count}`,
										),
									),
								),
							],
						),
						React.createElement(
							"div",
							{
								key: "distribution",
								style: {
									background: "#0f172a",
									padding: 16,
									borderRadius: 8,
									gridColumn: "1 / -1",
								},
							},
							[
								React.createElement(
									"h4",
									{
										key: "title",
										style: { margin: "0 0 12px 0", color: "#94a3b8" },
									},
									"Size Distribution",
								),
								React.createElement(
									"div",
									{
										key: "rows",
										style: {
											display: "grid",
											gap: 8,
											gridTemplateColumns:
												"repeat(auto-fit, minmax(160px, 1fr))",
										},
									},
									Object.entries(stats.sizeDistribution).map((entry) =>
										React.createElement(
											"div",
											{
												key: entry[0],
												style: {
													background: "#111827",
													padding: 12,
													borderRadius: 8,
												},
											},
											[
												React.createElement(
													"div",
													{
														key: "bucket",
														style: { color: "#94a3b8", fontSize: 12 },
													},
													entry[0],
												),
												React.createElement(
													"div",
													{
														key: "count",
														style: { fontSize: 20, fontWeight: "bold" },
													},
													entry[1],
												),
											],
										),
									),
								),
							],
						),
					],
				),
		]);
	}

	function renderHash() {
		return React.createElement(Card, { title: "Fast File Hasher" }, [
			React.createElement(
				"form",
				{
					key: "form",
					onSubmit: handleHash,
					style: { display: "flex", gap: 12, marginBottom: 20 },
				},
				[
					React.createElement("input", {
						key: "input",
						type: "text",
						value: hashPath,
						onChange: (event) => {
							setHashPath(event.target.value);
						},
						placeholder: "Enter absolute directory path (e.g. C:/Users/Public)",
						style: textInputStyle(),
					}),
					React.createElement(
						"button",
						{
							key: "button",
							type: "submit",
							disabled: isHashing,
							style: primaryButtonStyle("#f59e0b", isHashing),
						},
						isHashing ? "Hashing..." : "Calculate Hash",
					),
									React.createElement(
						"label",
						{
							key: "adscache",
							style: {
								display: "flex",
								alignItems: "center",
								gap: 6,
								fontSize: 13,
								color: "#94a3b8",
								cursor: "pointer",
								whiteSpace: "nowrap",
							},
						},
						[
							React.createElement("input", {
								key: "box",
								type: "checkbox",
								checked: useAdsCache,
								onChange: (event) => {
									setUseAdsCache(event.target.checked);
								},
							}),
							React.createElement("span", { key: "txt" }, "Use ADS cache"),
						],
					),
],
			),
			hashError &&
				React.createElement(
					"div",
					{ key: "error", style: { color: "#f87171" } },
					hashError,
				),
			React.createElement(
				"p",
				{ key: "count" },
				`Hashed ${hashResults.length} files.`,
			),
			hashResults.length > 0 &&
				tableShell(
					React.createElement(
						"table",
						{
							style: {
								width: "100%",
								textAlign: "left",
								borderCollapse: "collapse",
							},
						},
						[
							React.createElement(
								"thead",
								{ key: "head" },
								React.createElement("tr", null, [
									React.createElement(
										"th",
										{
											key: "path",
											style: { padding: 12, borderBottom: "1px solid #1e293b" },
										},
										"Path",
									),
									React.createElement(
										"th",
										{
											key: "hash",
											style: { padding: 12, borderBottom: "1px solid #1e293b" },
										},
										"Hash",
									),
								]),
							),
							React.createElement(
								"tbody",
								{ key: "body" },
								hashResults
									.slice(0, 100)
									.map((row, index) =>
										React.createElement("tr", { key: index }, [
											React.createElement(
												"td",
												{
													key: "path",
													style: {
														padding: "8px 12px",
														borderBottom: "1px solid #1e293b",
														wordBreak: "break-all",
													},
												},
												row.path,
											),
											React.createElement(
												"td",
												{
													key: "hash",
													style: {
														padding: "8px 12px",
														borderBottom: "1px solid #1e293b",
														fontFamily: "monospace",
														color: "#fbbf24",
													},
												},
												row.hash,
											),
										]),
									),
							),
						],
					),
				),
			hashResults.length > 100 &&
				React.createElement(
					"p",
					{
						key: "truncated",
						style: { color: "#94a3b8", fontSize: 13, marginTop: 8 },
					},
					"Showing first 100 results...",
				),
		]);
	}

	function renderMetadata() {
		return React.createElement(Card, { title: "Image Metadata" }, [
			React.createElement(
				"form",
				{
					key: "form",
					onSubmit: handleMetadata,
					style: { display: "flex", gap: 12, marginBottom: 20 },
				},
				[
					React.createElement("input", {
						key: "input",
						type: "text",
						value: metadataPath,
						onChange: (event) => {
							setMetadataPath(event.target.value);
						},
						placeholder: "Enter directory path containing images",
						style: textInputStyle(),
					}),
					React.createElement(
						"button",
						{
							key: "button",
							type: "submit",
							disabled: isReadingMetadata,
							style: primaryButtonStyle("#ec4899", isReadingMetadata),
						},
						isReadingMetadata ? "Reading..." : "Load Metadata",
					),
				],
			),
			metadataError &&
				React.createElement(
					"div",
					{ key: "error", style: { color: "#f87171" } },
					metadataError,
				),
			React.createElement(
				"p",
				{ key: "count" },
				`Loaded ${metadataResults.length} metadata records.`,
			),
			metadataResults.length > 0 &&
				tableShell(
					React.createElement(
						"table",
						{
							style: {
								width: "100%",
								textAlign: "left",
								borderCollapse: "collapse",
							},
						},
						[
							React.createElement(
								"thead",
								{ key: "head" },
								React.createElement("tr", null, [
									React.createElement(
										"th",
										{
											key: "path",
											style: { padding: 12, borderBottom: "1px solid #1e293b" },
										},
										"Path",
									),
									React.createElement(
										"th",
										{
											key: "taken",
											style: { padding: 12, borderBottom: "1px solid #1e293b" },
										},
										"Taken",
									),
									React.createElement(
										"th",
										{
											key: "gps",
											style: { padding: 12, borderBottom: "1px solid #1e293b" },
										},
										"GPS",
									),
								]),
							),
							React.createElement(
								"tbody",
								{ key: "body" },
								metadataResults
									.slice(0, 100)
									.map((row, index) =>
										React.createElement("tr", { key: index }, [
											React.createElement(
												"td",
												{
													key: "path",
													style: {
														padding: "8px 12px",
														borderBottom: "1px solid #1e293b",
														wordBreak: "break-all",
													},
												},
												row.path,
											),
											React.createElement(
												"td",
												{
													key: "taken",
													style: {
														padding: "8px 12px",
														borderBottom: "1px solid #1e293b",
													},
												},
												row.taken,
											),
											React.createElement(
												"td",
												{
													key: "gps",
													style: {
														padding: "8px 12px",
														borderBottom: "1px solid #1e293b",
													},
												},
												row.gps,
											),
										]),
									),
							),
						],
					),
				),
		]);
	}

	function renderLint() {
		return React.createElement(Card, { title: "Filesystem Lint" }, [
			React.createElement(
				"form",
				{
					key: "form",
					onSubmit: handleLint,
					style: { display: "flex", gap: 12, marginBottom: 20 },
				},
				[
					React.createElement("input", {
						key: "input",
						type: "text",
						value: lintPath,
						onChange: (event) => {
							setLintPath(event.target.value);
						},
						placeholder: "Enter absolute directory path to lint",
						style: textInputStyle(),
					}),
					React.createElement(
						"button",
						{
							key: "button",
							type: "submit",
							disabled: isLinting,
							style: primaryButtonStyle("#ef4444", isLinting),
						},
						isLinting ? "Linting..." : "Run Lint",
					),
				],
			),
			lintError &&
				React.createElement(
					"div",
					{ key: "error", style: { color: "#f87171" } },
					lintError,
				),
			React.createElement(
				"p",
				{ key: "count" },
				`Found ${lintResults.length} lint issues.`,
			),
			lintResults.length > 0 &&
				tableShell(
					React.createElement(
						"table",
						{
							style: {
								width: "100%",
								textAlign: "left",
								borderCollapse: "collapse",
							},
						},
						[
							React.createElement(
								"thead",
								{ key: "head" },
								React.createElement("tr", null, [
									React.createElement(
										"th",
										{
											key: "path",
											style: { padding: 12, borderBottom: "1px solid #1e293b" },
										},
										"Path",
									),
									React.createElement(
										"th",
										{
											key: "type",
											style: { padding: 12, borderBottom: "1px solid #1e293b" },
										},
										"Type",
									),
									React.createElement(
										"th",
										{
											key: "details",
											style: { padding: 12, borderBottom: "1px solid #1e293b" },
										},
										"Details",
									),
								]),
							),
							React.createElement(
								"tbody",
								{ key: "body" },
								lintResults
									.slice(0, 100)
									.map((row, index) =>
										React.createElement("tr", { key: index }, [
											React.createElement(
												"td",
												{
													key: "path",
													style: {
														padding: "8px 12px",
														borderBottom: "1px solid #1e293b",
														wordBreak: "break-all",
													},
												},
												row.path,
											),
											React.createElement(
												"td",
												{
													key: "type",
													style: {
														padding: "8px 12px",
														borderBottom: "1px solid #1e293b",
														color: "#fca5a5",
														fontWeight: "bold",
													},
												},
												row.type,
											),
											React.createElement(
												"td",
												{
													key: "details",
													style: {
														padding: "8px 12px",
														borderBottom: "1px solid #1e293b",
													},
												},
												row.details,
											),
										]),
									),
							),
						],
					),
				),
			lintResults.length > 100 &&
				React.createElement(
					"p",
					{
						key: "truncated",
						style: { color: "#94a3b8", fontSize: 13, marginTop: 8 },
					},
					"Showing first 100 lint issues...",
				),
		]);
	}

	function renderHistory() {
		return React.createElement(Card, { title: "Operation History" }, [
			React.createElement(
				"div",
				{
					key: "actions",
					style: { display: "flex", gap: 12, marginBottom: 20 },
				},
				[
					React.createElement(
						"button",
						{
							key: "button",
							type: "button",
							disabled: isLoadingHistory,
							onClick: loadHistory,
							style: primaryButtonStyle("#6366f1", isLoadingHistory),
						},
						isLoadingHistory ? "Loading..." : "Refresh History",
					),
					// Undo actions share one handler shape and deliberately add
					// NO new state hooks: this file lost a hook to a merge before
					// (the exportPath crash, v6.5.150), so new UI here must not
					// touch the hook sequence. Results surface via historyError
					// and the refreshed table.
					React.createElement(
						"button",
						{
							key: "undo",
							type: "button",
							disabled: isLoadingHistory,
							onClick: function () {
								fetchJson("/api/undo", {})
									.then(loadHistory)
									.catch(function (error) {
										setHistoryError(error.message);
									});
							},
							style: primaryButtonStyle("#ef4444", isLoadingHistory),
						},
						"↩ Undo last",
					),
					React.createElement(
						"button",
						{
							key: "restore",
							type: "button",
							disabled: isLoadingHistory,
							onClick: function () {
								fetchJson("/api/undo", { restore: true })
									.then(loadHistory)
									.catch(function (error) {
										setHistoryError(error.message);
									});
							},
							style: primaryButtonStyle("#22c55e", isLoadingHistory),
						},
						"⟲ Restore deletion",
					),
					React.createElement(
						"button",
						{
							key: "dismiss",
							type: "button",
							disabled: isLoadingHistory,
							onClick: function () {
								fetchJson("/api/undo", { dismiss: true })
									.then(loadHistory)
									.catch(function (error) {
										setHistoryError(error.message);
									});
							},
							style: primaryButtonStyle("#f59e0b", isLoadingHistory),
						},
						"✕ Dismiss deletion",
					),
				],
			),
			historyError &&
				React.createElement(
					"div",
					{ key: "error", style: { color: "#f87171" } },
					historyError,
				),
			React.createElement(
				"p",
				{ key: "count" },
				`Loaded ${historyResults.length} operations.`,
			),
			historyResults.length > 0 &&
				tableShell(
					React.createElement(
						"table",
						{
							style: {
								width: "100%",
								textAlign: "left",
								borderCollapse: "collapse",
							},
						},
						[
							React.createElement(
								"thead",
								{ key: "head" },
								React.createElement("tr", null, [
									React.createElement(
										"th",
										{
											key: "time",
											style: { padding: 12, borderBottom: "1px solid #1e293b" },
										},
										"Timestamp",
									),
									React.createElement(
										"th",
										{
											key: "type",
											style: { padding: 12, borderBottom: "1px solid #1e293b" },
										},
										"Type",
									),
									React.createElement(
										"th",
										{
											key: "source",
											style: { padding: 12, borderBottom: "1px solid #1e293b" },
										},
										"Source",
									),
									React.createElement(
										"th",
										{
											key: "dest",
											style: { padding: 12, borderBottom: "1px solid #1e293b" },
										},
										"Destination",
									),
								]),
							),
							React.createElement(
								"tbody",
								{ key: "body" },
								historyResults
									.slice(0, 100)
									.map((row, index) =>
										React.createElement("tr", { key: row.id || index }, [
											React.createElement(
												"td",
												{
													key: "time",
													style: {
														padding: "8px 12px",
														borderBottom: "1px solid #1e293b",
													},
												},
												row.timestamp + (row.undone ? " (undone)" : ""),
											),
											React.createElement(
												"td",
												{
													key: "type",
													style: {
														padding: "8px 12px",
														borderBottom: "1px solid #1e293b",
														textTransform: "uppercase",
														color: "#a5b4fc",
													},
												},
												row.type,
											),
											React.createElement(
												"td",
												{
													key: "source",
													style: {
														padding: "8px 12px",
														borderBottom: "1px solid #1e293b",
														wordBreak: "break-all",
													},
												},
												row.source,
											),
											React.createElement(
												"td",
												{
													key: "dest",
													style: {
														padding: "8px 12px",
														borderBottom: "1px solid #1e293b",
														wordBreak: "break-all",
													},
												},
												row.dest || "—",
											),
										]),
									),
							),
						],
					),
				),
		]);
	}

	function renderIgnoreRules() {
		return React.createElement(Card, { title: "Ignore Rules" }, [
			React.createElement(
				"form",
				{
					key: "form",
					onSubmit: handleIgnoreAdd,
					style: {
						display: "grid",
						gap: 12,
						gridTemplateColumns: "2fr 2fr auto",
						marginBottom: 20,
					},
				},
				[
					React.createElement("input", {
						key: "pattern",
						type: "text",
						value: ignorePattern,
						onChange: (event) => {
							setIgnorePattern(event.target.value);
						},
						placeholder: "Pattern (e.g. thumbs.db)",
						style: textInputStyle(),
					}),
					React.createElement("input", {
						key: "reason",
						type: "text",
						value: ignoreReason,
						onChange: (event) => {
							setIgnoreReason(event.target.value);
						},
						placeholder: "Reason (optional)",
						style: textInputStyle(),
					}),
					React.createElement(
						"button",
						{
							key: "add",
							type: "submit",
							disabled: isSavingIgnore,
							style: primaryButtonStyle("#14b8a6", isSavingIgnore),
						},
						isSavingIgnore ? "Saving..." : "Add Rule",
					),
				],
			),
			React.createElement(
				"div",
				{
					key: "toolbar",
					style: { display: "flex", gap: 12, marginBottom: 20 },
				},
				[
					React.createElement(
						"button",
						{
							key: "refresh",
							type: "button",
							disabled: isLoadingIgnore,
							onClick: loadIgnoreRules,
							style: primaryButtonStyle("#0ea5e9", isLoadingIgnore),
						},
						isLoadingIgnore ? "Refreshing..." : "Refresh Rules",
					),
				],
			),
			ignoreError &&
				React.createElement(
					"div",
					{ key: "error", style: { color: "#f87171" } },
					ignoreError,
				),
			React.createElement(
				"p",
				{ key: "count" },
				`Loaded ${ignoreRules.length} ignore rules.`,
			),
			ignoreRules.length > 0 &&
				tableShell(
					React.createElement(
						"table",
						{
							style: {
								width: "100%",
								textAlign: "left",
								borderCollapse: "collapse",
							},
						},
						[
							React.createElement(
								"thead",
								{ key: "head" },
								React.createElement("tr", null, [
									React.createElement(
										"th",
										{
											key: "pattern",
											style: { padding: 12, borderBottom: "1px solid #1e293b" },
										},
										"Pattern",
									),
									React.createElement(
										"th",
										{
											key: "reason",
											style: { padding: 12, borderBottom: "1px solid #1e293b" },
										},
										"Reason",
									),
									React.createElement(
										"th",
										{
											key: "action",
											style: { padding: 12, borderBottom: "1px solid #1e293b" },
										},
										"Action",
									),
								]),
							),
							React.createElement(
								"tbody",
								{ key: "body" },
								ignoreRules.map((row, index) =>
									React.createElement("tr", { key: row.id || index }, [
										React.createElement(
											"td",
											{
												key: "pattern",
												style: {
													padding: "8px 12px",
													borderBottom: "1px solid #1e293b",
													fontFamily: "monospace",
												},
											},
											row.pattern,
										),
										React.createElement(
											"td",
											{
												key: "reason",
												style: {
													padding: "8px 12px",
													borderBottom: "1px solid #1e293b",
												},
											},
											row.reason || "—",
										),
										React.createElement(
											"td",
											{
												key: "action",
												style: {
													padding: "8px 12px",
													borderBottom: "1px solid #1e293b",
												},
											},
											React.createElement(
												"button",
												{
													type: "button",
													disabled: isSavingIgnore,
													onClick: () => {
														handleIgnoreRemove(row.pattern);
													},
													style: primaryButtonStyle("#f97316", isSavingIgnore),
												},
												isSavingIgnore ? "Working..." : "Remove",
											),
										),
									]),
								),
							),
						],
					),
				),
		]);
	}

	var content = renderDashboard();
	function renderFlow() {
		return React.createElement(Card, { title: "OmniFlow Automation" }, [
			React.createElement(
				"div",
				{ key: "desc", style: { marginBottom: 16, color: "#94a3b8" } },
				"Manage and execute visual automation workflows.",
			),
			React.createElement(
				"div",
				{
					key: "run",
					style: {
						display: "grid",
						gap: 12,
						gridTemplateColumns: "2fr auto",
						marginBottom: 16,
					},
				},
				[
					React.createElement("input", {
						key: "payload",
						type: "text",
						value: flowPayload,
						onChange: (e) => {
							setFlowPayload(e.target.value);
						},
						placeholder: "Payload file path...",
						style: textInputStyle(),
					}),
					React.createElement(
						"button",
						{
							onClick: () => {
								fetch("/api/flow/list")
									.then((r) => r.json())
									.then((data) => {
										setFlowWorkflows(data.workflows || []);
									});
							},
							style: buttonStyle(),
						},
						"Refresh Workflows",
					),
				],
			),
			React.createElement(
				"div",
				{ key: "wflist", style: { marginBottom: 16 } },
				flowWorkflows.length === 0
					? React.createElement(
							"div",
							{ style: { color: "#64748b" } },
							"Click Refresh to load workflows.",
						)
					: flowWorkflows.map((wf, i) =>
							React.createElement(
								"div",
								{
									key: i,
									style: {
										background: "#1e293b",
										borderRadius: 8,
										padding: 12,
										marginBottom: 8,
										display: "flex",
										justifyContent: "space-between",
										alignItems: "center",
									},
								},
								[
									React.createElement("div", { key: "info" }, [
										React.createElement(
											"span",
											{ style: { fontWeight: 600 } },
											wf.name || wf.id,
										),
										React.createElement(
											"span",
											{ style: { color: "#64748b", marginLeft: 12 } },
											`${wf.nodes} nodes, ${wf.connections} connections`,
										),
										wf.active
											? React.createElement(
													"span",
													{ style: { color: "#22c55e", marginLeft: 8 } },
													"\u25CF Active",
												)
											: null,
									]),
									React.createElement(
										"button",
										{
											key: "run",
											onClick: () => {
												fetch("/api/flow/run", {
													method: "POST",
													headers: { "Content-Type": "application/json" },
													body: JSON.stringify({
														workflow_id: wf.id,
														payload_path: flowPayload,
													}),
												})
													.then((r) => r.json())
													.then((data) => {
														setFlowResult(JSON.stringify(data, null, 2));
													});
											},
											style: Object.assign({}, buttonStyle(), {
												background: "#7c3aed",
											}),
											disabled: !flowPayload,
										},
										"Run",
									),
								],
							),
						),
			),
			flowResult
				? React.createElement(
						"pre",
						{
							key: "result",
							style: {
								background: "#0f172a",
								borderRadius: 8,
								padding: 16,
								color: "#e2e8f0",
								overflow: "auto",
								maxHeight: 300,
								fontSize: 13,
							},
						},
						flowResult,
					)
				: null,
		]);
	}

	function renderScrub() {
		return React.createElement(Card, { title: "Integrity Scrub" }, [
			React.createElement(
				"div",
				{ key: "desc", style: { marginBottom: 16, color: "#94a3b8" } },
				"Establish file integrity baselines and detect silent corruption.",
			),
			React.createElement(
				"form",
				{
					key: "form",
					onSubmit: (e) => {
						e.preventDefault();
						setScrubResult("Scanning...");
						fetch("/api/scrub", {
							method: "POST",
							headers: { "Content-Type": "application/json" },
							body: JSON.stringify({ paths: [scrubPath] }),
						})
							.then((r) => r.json())
							.then((data) => {
								setScrubResult(JSON.stringify(data, null, 2));
							})
							.catch((err) => {
								setScrubResult(`Error: ${err.message}`);
							});
					},
					style: {
						display: "grid",
						gap: 12,
						gridTemplateColumns: "3fr auto",
						marginBottom: 16,
					},
				},
				[
					React.createElement("input", {
						key: "path",
						type: "text",
						value: scrubPath,
						onChange: (e) => {
							setScrubPath(e.target.value);
						},
						placeholder: "Directory path to scrub...",
						style: textInputStyle(),
					}),
					React.createElement(
						"button",
						{ key: "btn", type: "submit", style: buttonStyle() },
						"Scrub",
					),
				],
			),
			scrubResult
				? React.createElement(
						"pre",
						{
							key: "result",
							style: {
								background: "#0f172a",
								borderRadius: 8,
								padding: 16,
								color: "#e2e8f0",
								overflow: "auto",
								maxHeight: 300,
								fontSize: 13,
							},
						},
						scrubResult,
					)
				: null,
		]);
	}

	function renderSearch() {
		return React.createElement(Card, { title: "Search" }, [
			React.createElement(
				"div",
				{ key: "desc", style: { marginBottom: 16, color: "#94a3b8" } },
				"Search files by name or content.",
			),
			React.createElement(
				"form",
				{
					key: "form",
					onSubmit: (e) => {
						e.preventDefault();
						fetch("/api/search", {
							method: "POST",
							headers: { "Content-Type": "application/json" },
							body: JSON.stringify({
								query: searchQuery,
								paths: searchPath ? [searchPath] : [],
								content: searchContent,
							}),
						})
							.then((r) => r.json())
							.then((data) => {
								setSearchResults(data.results || data.files || []);
							})
							.catch(() => {
								setSearchResults([]);
							});
					},
					style: {
						display: "grid",
						gap: 12,
						gridTemplateColumns: "2fr 2fr auto",
						marginBottom: 16,
					},
				},
				[
					React.createElement("input", {
						key: "query",
						type: "text",
						value: searchQuery,
						onChange: (e) => {
							setSearchQuery(e.target.value);
						},
						placeholder: "Search query...",
						style: textInputStyle(),
					}),
					React.createElement("input", {
						key: "path",
						type: "text",
						value: searchPath,
						onChange: (e) => {
							setSearchPath(e.target.value);
						},
						placeholder: "Search root (optional)",
						style: textInputStyle(),
					}),
					React.createElement(
						"button",
						{ key: "btn", type: "submit", style: buttonStyle() },
						"Search",
					),
				],
			),
			React.createElement(
				"label",
				{
					key: "content-toggle",
					style: {
						display: "flex",
						alignItems: "center",
						gap: 8,
						marginBottom: 16,
						color: "#94a3b8",
						cursor: "pointer",
					},
				},
				[
					React.createElement("input", {
						type: "checkbox",
						checked: searchContent,
						onChange: (e) => {
							setSearchContent(e.target.checked);
						},
					}),
					"Search file contents",
				],
			),
			searchResults.length > 0
				? React.createElement(
						"div",
						{ key: "results", style: { maxHeight: 300, overflow: "auto" } },
						searchResults.map((r, i) =>
							React.createElement(
								"div",
								{
									key: i,
									style: {
										background: "#1e293b",
										borderRadius: 6,
										padding: 10,
										marginBottom: 4,
										fontFamily: "monospace",
										fontSize: 13,
									},
								},
								typeof r === "string"
									? r
									: r.path || r.uri || JSON.stringify(r),
							),
						),
					)
				: React.createElement(
						"div",
						{ key: "empty", style: { color: "#64748b" } },
						"No results yet.",
					),
		]);
	}

	function renderSimilar() {
		return React.createElement(Card, { title: "Visual Similarity" }, [
			React.createElement(
				"div",
				{ key: "desc", style: { marginBottom: 16, color: "#94a3b8" } },
				"Find visually similar images by perceptual hash (pairwise inside the given folder).",
			),
			React.createElement(
				"form",
				{
					key: "form",
					onSubmit: (e) => {
						e.preventDefault();
						if (!similarPath) return;
						setIsSimilaring(true);
						setSimilarError(null);
						setSimilarResults(null);
						fetchJson("/api/similar", {
							paths: [similarPath],
							threshold: parseInt(similarThreshold, 10) || 10,
							phashAlgo: similarPhash,
						})
							.then((data) => {
								if (data.error) {
									setSimilarError(data.error);
									return;
								}
								setSimilarResults(data);
							})
							.catch((error) => {
								setSimilarError(error.message);
							})
							.finally(() => {
								setIsSimilaring(false);
							});
					},
					style: {
						display: "flex",
						gap: 12,
						marginBottom: 20,
						flexWrap: "wrap",
					},
				},
				[
					React.createElement("input", {
						key: "path",
						type: "text",
						value: similarPath,
						onChange: (e) => {
							setSimilarPath(e.target.value);
						},
						placeholder: "Directory of images to compare...",
						style: Object.assign({}, textInputStyle(), { flex: "3 1 240px" }),
					}),
					React.createElement("input", {
						key: "threshold",
						type: "number",
						min: 0,
						max: 64,
						value: similarThreshold,
						onChange: (e) => {
							setSimilarThreshold(e.target.value);
						},
						placeholder: "Threshold 0-64",
						title: "Hamming distance cutoff: lower is stricter (0 = identical, 64 = anything)",
						style: Object.assign({}, textInputStyle(), { maxWidth: 120 }),
					}),
					React.createElement(
						"select",
						{
							key: "phash",
							value: similarPhash,
							onChange: (e) => {
								setSimilarPhash(e.target.value);
							},
							title: "Perceptual hash algorithm",
							style: Object.assign({}, textInputStyle(), {
								cursor: "pointer",
								maxWidth: 140,
							}),
						},
						[
							React.createElement("option", { key: "d", value: "dhash" }, "dHash"),
							React.createElement("option", { key: "a", value: "ahash" }, "aHash"),
							React.createElement("option", { key: "p", value: "phash" }, "pHash"),
						],
					),
					React.createElement(
						"button",
						{
							key: "btn",
							type: "submit",
							disabled: isSimilaring,
							style: primaryButtonStyle("#a78bfa", isSimilaring),
						},
						isSimilaring ? "Comparing..." : "Find Similar",
					),
				],
			),
			similarError &&
				React.createElement(
					"div",
					{ key: "error", style: { color: "#f87171" } },
					similarError,
				),
			similarResults &&
				React.createElement(
					"p",
					{ key: "count" },
					`Compared ${similarResults.candidates} candidates` +
						(similarResults.truncated ? " (capped at 60)" : "") +
						` - ${similarResults.pairs.length} similar pair(s).`,
				),
			similarResults && similarResults.pairs.length > 0
				? tableShell(
					React.createElement(
						"table",
						{
							style: {
								width: "100%",
								textAlign: "left",
								borderCollapse: "collapse",
							},
						},
						[
							React.createElement(
								"thead",
								{ key: "head" },
								React.createElement("tr", null, [
									React.createElement(
										"th",
										{
											key: "a",
											style: { padding: 12, borderBottom: "1px solid #1e293b" },
										},
										"File A",
									),
									React.createElement(
										"th",
										{
											key: "b",
											style: { padding: 12, borderBottom: "1px solid #1e293b" },
										},
										"File B",
									),
								]),
							),
							React.createElement(
								"tbody",
								{ key: "body" },
								similarResults.pairs
									.slice(0, 100)
									.map((pair, index) =>
										React.createElement("tr", { key: index }, [
											React.createElement(
												"td",
												{
													key: "a",
													style: { padding: 12, borderBottom: "1px solid #1e293b" },
												},
												pair.a,
											),
											React.createElement(
												"td",
												{
													key: "b",
													style: { padding: 12, borderBottom: "1px solid #1e293b" },
												},
												pair.b,
											),
										]),
									),
								),
						],
					),
				)
				: similarResults
				? React.createElement(
					"div",
					{ key: "empty", style: { color: "#64748b" } },
					"No similar pairs found at this threshold.",
				)
				: null,
		]);
	}

	function renderExport() {
		return React.createElement(Card, { title: "Export" }, [
			React.createElement(
				"div",
				{ key: "desc", style: { marginBottom: 16, color: "#94a3b8" } },
				"Export scan results as JSON, CSV, or HTML.",
			),
			React.createElement(
				"form",
				{
					key: "form",
					onSubmit: (e) => {
						e.preventDefault();
						setExportResult("Exporting...");
						var format = exportFormat;
						fetch("/api/export", {
							method: "POST",
							headers: { "Content-Type": "application/json" },
							body: JSON.stringify({
								paths: [exportPath || "."],
								thumbnails: exportThumbnails,
								format: format,
							}),
						})
							.then((r) => r.text())
							.then((text) => {
								setExportResult(text);
							})
							.catch((err) => {
								setExportResult(`Error: ${err.message}`);
							});
					},
					style: {
						display: "grid",
						gap: 12,
						gridTemplateColumns: "2fr 1fr auto",
						marginBottom: 16,
					},
				},
				[
					React.createElement("input", {
						key: "path",
						type: "text",
						value: exportPath,
						onChange: (e) => {
							setExportPath(e.target.value);
						},
						placeholder: "Directory to scan and export...",
						style: textInputStyle(),
					}),
					React.createElement(
						"select",
						{
							key: "format",
							value: exportFormat,
							onChange: (e) => {
								setExportFormat(e.target.value);
							},
							style: Object.assign({}, textInputStyle(), { cursor: "pointer" }),
						},
						[
							React.createElement(
								"option",
								{ key: "json", value: "json" },
								"JSON",
							),
							React.createElement(
								"option",
								{ key: "csv", value: "csv" },
								"CSV",
							),
							React.createElement(
								"option",
								{ key: "html", value: "html" },
								"HTML",
							),
						],
					),
					React.createElement(
						"button",
						{ key: "btn", type: "submit", style: buttonStyle() },
						"Export",
					),
				],
			),
			React.createElement(
				"label",
				{
					key: "thumbs",
					style: {
						display: "flex",
						alignItems: "center",
						gap: 6,
						marginBottom: 12,
						fontSize: 13,
						color: "#94a3b8",
						cursor: "pointer",
					},
				},
				[
					React.createElement("input", {
						key: "box",
						type: "checkbox",
						checked: exportThumbnails,
						disabled: exportFormat !== "html",
						onChange: (e) => {
							setExportThumbnails(e.target.checked);
						},
					}),
					React.createElement(
						"span",
						{ key: "txt" },
						"Embed file thumbnails (HTML export only)",
					),
				],
			),
			exportResult && exportResult !== "Exporting..."
				? React.createElement(
						"pre",
						{
							key: "result",
							style: {
								background: "#0f172a",
								borderRadius: 8,
								padding: 16,
								color: "#e2e8f0",
								overflow: "auto",
								maxHeight: 400,
								fontSize: 12,
							},
						},
						exportResult,
					)
				: null,
		]);
	}

	function renderOrganize() {
		return React.createElement(Card, { title: "Organize (Dry Run)" }, [
			React.createElement(
				"div",
				{ key: "desc", style: { marginBottom: 16, color: "#94a3b8" } },
				"Preview file organization moves without executing them.",
			),
			React.createElement(
				"form",
				{
					key: "form",
					onSubmit: (e) => {
						e.preventDefault();
						setOrganizeResult("Analyzing...");
						fetch("/api/organize", {
							method: "POST",
							headers: { "Content-Type": "application/json" },
							body: JSON.stringify({
								paths: [organizePath],
								rule: organizeRule,
							}),
						})
							.then((r) => r.json())
							.then((data) => {
								setOrganizeResult(JSON.stringify(data, null, 2));
								// An organize apply journals moves; refresh the
								// History snapshot so the undo timeline isn't stale.
								loadHistory();
							})
							.catch((err) => {
								setOrganizeResult(`Error: ${err.message}`);
							});
					},
					style: {
						display: "grid",
						gap: 12,
						gridTemplateColumns: "2fr 2fr auto",
						marginBottom: 16,
					},
				},
				[
					React.createElement("input", {
						key: "path",
						type: "text",
						value: organizePath,
						onChange: (e) => {
							setOrganizePath(e.target.value);
						},
						placeholder: "Directory to organize...",
						style: textInputStyle(),
					}),
					React.createElement("input", {
						key: "rule",
						type: "text",
						value: organizeRule,
						onChange: (e) => {
							setOrganizeRule(e.target.value);
						},
						placeholder: "{extension}/{year}/{name}",
						style: textInputStyle(),
					}),
					React.createElement(
						"button",
						{ key: "btn", type: "submit", style: buttonStyle() },
						"Preview",
					),
				],
			),
			organizeResult
				? React.createElement(
						"pre",
						{
							key: "result",
							style: {
								background: "#0f172a",
								borderRadius: 8,
								padding: 16,
								color: "#e2e8f0",
								overflow: "auto",
								maxHeight: 300,
								fontSize: 13,
							},
						},
						organizeResult,
					)
				: null,
		]);
	}

	function renderDeleteDupes() {
		return React.createElement(Card, { title: "Delete Duplicates" }, [
			React.createElement(
				"div",
				{ key: "desc", style: { marginBottom: 16, color: "#94a3b8" } },
				"Find duplicate files and quarantine them into a to-delete/ folder (never hard-deleted), keeping one copy of each.",
			),
			React.createElement(
				"form",
				{
					key: "form",
					onSubmit: (e) => {
						e.preventDefault();
						fetch("/api/delete-duplicates", {
							method: "POST",
							headers: { "Content-Type": "application/json" },
							body: JSON.stringify({
								path: deleteDupesPath,
								dryRun: true,
								keep: keepStrategy,
							}),
						})
							.then((r) => r.json())
							.then((data) => {
								setDeleteDupesResult(data);
							})
							.catch(() => {
								setDeleteDupesResult(null);
							});
					},
					style: {
						display: "grid",
						gap: 12,
						gridTemplateColumns: "3fr auto",
						marginBottom: 16,
					},
				},
				[
					React.createElement("input", {
						key: "path",
						type: "text",
						value: deleteDupesPath,
						onChange: (e) => {
							setDeleteDupesPath(e.target.value);
						},
						placeholder: "Directory to deduplicate...",
						style: textInputStyle(),
					}),
					React.createElement(
						"select",
						{
							key: "keep",
							value: keepStrategy,
							onChange: (e) => {
								setKeepStrategy(e.target.value);
							},
							style: Object.assign({}, textInputStyle(), { cursor: "pointer" }),
						},
						[
							React.createElement("option", { key: "o", value: "oldest" }, "Keep oldest"),
							React.createElement("option", { key: "n", value: "newest" }, "Keep newest"),
							React.createElement("option", { key: "s", value: "shortest" }, "Keep shortest name"),
							React.createElement("option", { key: "l", value: "longest" }, "Keep longest name"),
						],
					),
					React.createElement(
						"button",
						{ key: "btn", type: "submit", style: buttonStyle() },
						"Preview Dupes",
					),
				],
			),
			deleteDupesResult !== null
				? React.createElement(
						"pre",
						{
							key: "result",
							style: {
								background: "#0f172a",
								borderRadius: 8,
								padding: 16,
								color: "#e2e8f0",
								overflow: "auto",
								maxHeight: 400,
								fontSize: 13,
							},
						},
						JSON.stringify(deleteDupesResult, null, 2),
					)
				: null,
		]);
	}

	function renderCount() {
		return React.createElement(Card, { title: "File Count" }, [
			React.createElement(
				"div",
				{ key: "desc", style: { marginBottom: 16, color: "#94a3b8" } },
				"Quick file, duplicate, and wasted-space count.",
			),
			React.createElement(
				"form",
				{
					key: "form",
					onSubmit: (e) => {
						e.preventDefault();
						fetch("/api/count", {
							method: "POST",
							headers: { "Content-Type": "application/json" },
							body: JSON.stringify({ paths: [countPath] }),
						})
							.then((r) => r.json())
							.then((data) => {
								setCountResult(data);
							})
							.catch(() => {
								setCountResult(null);
							});
					},
					style: {
						display: "grid",
						gap: 12,
						gridTemplateColumns: "3fr auto",
						marginBottom: 16,
					},
				},
				[
					React.createElement("input", {
						key: "path",
						type: "text",
						value: countPath,
						onChange: (e) => {
							setCountPath(e.target.value);
						},
						placeholder: "Directory to count...",
						style: textInputStyle(),
					}),
					React.createElement(
						"button",
						{ key: "btn", type: "submit", style: buttonStyle() },
						"Count",
					),
				],
			),
			countResult !== null
				? React.createElement(
						"div",
						{
							key: "stats",
							style: {
								display: "grid",
								gridTemplateColumns: "1fr 1fr 1fr",
								gap: 16,
							},
						},
						[
							React.createElement(
								"div",
								{
									key: "files",
									style: {
										background: "#1e293b",
										borderRadius: 12,
										padding: 20,
										textAlign: "center",
									},
								},
								[
									React.createElement(
										"div",
										{
											style: {
												fontSize: 32,
												fontWeight: 700,
												color: "#7dd3fc",
											},
										},
										countResult.count || "0",
									),
									React.createElement(
										"div",
										{ style: { color: "#94a3b8", marginTop: 4 } },
										"Files",
									),
								],
							),
							React.createElement(
								"div",
								{
									key: "dupes",
									style: {
										background: "#1e293b",
										borderRadius: 12,
										padding: 20,
										textAlign: "center",
									},
								},
								[
									React.createElement(
										"div",
										{
											style: {
												fontSize: 32,
												fontWeight: 700,
												color: "#f472b6",
											},
										},
										countResult.duplicates || "0",
									),
									React.createElement(
										"div",
										{ style: { color: "#94a3b8", marginTop: 4 } },
										"Duplicate Groups",
									),
								],
							),
							React.createElement(
								"div",
								{
									key: "waste",
									style: {
										background: "#1e293b",
										borderRadius: 12,
										padding: 20,
										textAlign: "center",
									},
								},
								[
									React.createElement(
										"div",
										{
											style: {
												fontSize: 32,
												fontWeight: 700,
												color: "#fbbf24",
											},
										},
										countResult.wasted_mb || "0",
									),
									React.createElement(
										"div",
										{ style: { color: "#94a3b8", marginTop: 4 } },
										"Wasted MB",
									),
								],
							),
						],
					)
				: React.createElement(
						"div",
						{ key: "empty", style: { color: "#64748b" } },
						"Enter a path and click Count.",
					),
		]);
	}

	if (activeTab === "scanner") {
		content = renderScan();
	} else if (activeTab === "duplicates") {
		content = renderDuplicates();
	} else if (activeTab === "stats") {
		content = renderStats();
	} else if (activeTab === "hash") {
		content = renderHash();
	} else if (activeTab === "metadata") {
		content = renderMetadata();
	} else if (activeTab === "lint") {
		content = renderLint();
	} else if (activeTab === "history") {
		content = renderHistory();
	} else if (activeTab === "ignore") {
		content = renderIgnoreRules();
	} else if (activeTab === "flow") {
		content = renderFlow();
	} else if (activeTab === "scrub") {
		content = renderScrub();
	} else if (activeTab === "export") {
		content = renderExport();
	} else if (activeTab === "organize") {
		content = renderOrganize();
	} else if (activeTab === "count") {
		content = renderCount();
	} else if (activeTab === "delete-dupes") {
		content = renderDeleteDupes();
	} else if (activeTab === "search") {
		content = renderSearch();
	} else if (activeTab === "similar") {
		content = renderSimilar();
	}

	return React.createElement(
		"div",
		{
			style: {
				minHeight: "100vh",
				padding: 32,
				background: "radial-gradient(circle at top, #16213a 0%, #0b1220 60%)",
				color: "#e2e8f0",
			},
		},
		React.createElement(
			"div",
			{
				style: { maxWidth: 1240, margin: "0 auto", display: "grid", gap: 24 },
			},
			[
				React.createElement(
					"div",
					{
						key: "header",
						style: {
							display: "flex",
							justifyContent: "space-between",
							alignItems: "center",
						},
					},
					[
						React.createElement(
							"h1",
							{
								key: "title",
								style: { margin: 0, fontSize: 28, color: "#f8fafc" },
							},
							"bobfilez React Web UI",
						),
						React.createElement(
							StatusBadge,
							{ key: "status", color: statusColor },
							`API: ${apiStatus}`,
						),
						// Plain anchor, deliberately no state hook (this file's hook
						// sequence is load-bearing — see the exportPath incident).
						React.createElement(
							"a",
							{
								key: "safety",
								href: "/safety.html",
								title:
									"The Safety Contract: preview-first, no hard deletes, full undo/restore, crash safety, tamper-evident history — every promise is a passing test.",
								style: {
									color: "#38bdf8",
									textDecoration: "none",
									border: "1px solid rgba(56, 189, 248, 0.4)",
									borderRadius: 8,
									padding: "6px 12px",
									fontSize: 13,
								},
							},
							"🛡 Safety Contract",
						),
					],
				),
				React.createElement(
					"div",
					{
						key: "nav",
						style: {
							display: "flex",
							gap: 16,
							borderBottom: "1px solid rgba(148, 163, 184, 0.2)",
							paddingBottom: 16,
							flexWrap: "wrap",
						},
					},
					[
						React.createElement(
							"button",
							{
								key: "dashboard",
								onClick: () => {
									setActiveTab("dashboard");
								},
								style: buttonStyle(activeTab === "dashboard"),
							},
							"Dashboard",
						),
						React.createElement(
							"button",
							{
								key: "scanner",
								onClick: () => {
									setActiveTab("scanner");
								},
								style: buttonStyle(activeTab === "scanner"),
							},
							"Scanner",
						),
						React.createElement(
							"button",
							{
								key: "duplicates",
								onClick: () => {
									setActiveTab("duplicates");
								},
								style: buttonStyle(activeTab === "duplicates"),
							},
							"Duplicates",
						),
						React.createElement(
							"button",
							{
								key: "stats",
								onClick: () => {
									setActiveTab("stats");
								},
								style: buttonStyle(activeTab === "stats"),
							},
							"Statistics",
						),
						React.createElement(
							"button",
							{
								key: "hash",
								onClick: () => {
									setActiveTab("hash");
								},
								style: buttonStyle(activeTab === "hash"),
							},
							"Hasher",
						),
						React.createElement(
							"button",
							{
								key: "metadata",
								onClick: () => {
									setActiveTab("metadata");
								},
								style: buttonStyle(activeTab === "metadata"),
							},
							"Metadata",
						),
						React.createElement(
							"button",
							{
								key: "lint",
								onClick: () => {
									setActiveTab("lint");
								},
								style: buttonStyle(activeTab === "lint"),
							},
							"Lint",
						),
						React.createElement(
							"button",
							{
								key: "history",
								onClick: () => {
									setActiveTab("history");
								},
								style: buttonStyle(activeTab === "history"),
							},
							"History",
						),
						React.createElement(
							"button",
							{
								key: "ignore",
								onClick: () => {
									setActiveTab("ignore");
								},
								style: buttonStyle(activeTab === "ignore"),
							},
							"Ignore Rules",
						),
						React.createElement(
							"button",
							{
								key: "search",
								onClick: () => {
									setActiveTab("search");
								},
								style: buttonStyle(activeTab === "search"),
							},
							"Search",
						),
						React.createElement(
							"button",
							{
								key: "flow",
								onClick: () => {
									setActiveTab("flow");
								},
								style: buttonStyle(activeTab === "flow"),
							},
							"Flow",
						),
						React.createElement(
							"button",
							{
								key: "scrub",
								onClick: () => {
									setActiveTab("scrub");
								},
								style: buttonStyle(activeTab === "scrub"),
							},
							"Scrub",
						),
						React.createElement(
							"button",
							{
								key: "similar",
								onClick: () => {
									setActiveTab("similar");
								},
								style: buttonStyle(activeTab === "similar"),
							},
							"Similar",
						),
						React.createElement(
							"button",
							{
								key: "export",
								onClick: () => {
									setActiveTab("export");
								},
								style: buttonStyle(activeTab === "export"),
							},
							"Export",
						),
						React.createElement(
							"button",
							{
								key: "organize",
								onClick: () => {
									setActiveTab("organize");
								},
								style: buttonStyle(activeTab === "organize"),
							},
							"Organize",
						),
						React.createElement(
							"button",
							{
								key: "count",
								onClick: () => {
									setActiveTab("count");
								},
								style: buttonStyle(activeTab === "count"),
							},
							"Count",
						),
						React.createElement(
							"button",
							{
								key: "delete-dupes",
								onClick: () => {
									setActiveTab("delete-dupes");
								},
								style: buttonStyle(activeTab === "delete-dupes"),
							},
							"Delete Dupes",
						),
					],
				),
				content,
			],
		),
	);
}

createRoot(document.getElementById("root")).render(React.createElement(App));
