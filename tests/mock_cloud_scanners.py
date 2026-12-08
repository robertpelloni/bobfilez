#!/usr/bin/env python3
# Mock cloud-provider pagination harness.
#
# Two modes:
#   python mock_cloud_scanners.py          -> small 2-page correctness runs
#   python mock_cloud_scanners.py --stress -> pagination stress: 5 pages x
#      250 objects = 1250 entries per provider, exercising every token/
#      marker/continuation hand-off path at volume (the long-standing
#      "pagination stress tests" open item).
# Stress mode is selected via MOCK_CLOUD_STRESS=1 so the in-process server
# thread sees the same flag as the child CLI processes.
import os
import re
import sys
import json
import time
import subprocess
import threading
from http.server import HTTPServer, BaseHTTPRequestHandler
from urllib.parse import urlparse, parse_qs

# Stress pagination geometry: pages x per_page must stay in sync with the
# runner's assertions below.
STRESS_PAGES = 5
STRESS_PER_PAGE = 250
STRESS_TOTAL = STRESS_PAGES * STRESS_PER_PAGE


def _stress():
    return os.environ.get("MOCK_CLOUD_STRESS") == "1"


def _page_index(query, key):
    """0-based page index from a token query param (empty/absent = page 0)."""
    tok = query.get(key, [""])[0]
    if not tok:
        return 0
    m = re.search(r"(\d+)$", tok)
    return int(m.group(1)) if m else 0

class MockCloudServer(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path.startswith("/drive/v3/files"):
            self.handle_gdrive()
        elif self.path.startswith("/mock-azure-container?restype=container&comp=list") or "comp=list" in self.path:
            self.handle_azure()
        elif self.path.startswith("/mock-s3-bucket"):
            self.handle_s3()
        elif self.path == "/":
            self.send_response(200)
            self.end_headers()
            self.wfile.write(b"OK")
        else:
            self.send_response(404)
            self.end_headers()
            self.wfile.write(b"Not Found")

    def handle_gdrive(self):
        self.send_response(200)
        self.send_header('Content-Type', 'application/json')
        self.end_headers()

        if _stress():
            # Tokened pages of STRESS_PER_PAGE files; the token is the next
            # page index, which keeps the hand-off deterministic.
            q = parse_qs(urlparse(self.path).query)
            page = _page_index(q, "pageToken")
            lo = page * STRESS_PER_PAGE
            files = [
                {"id": f"fid{lo + i}", "name": f"drive_file_{lo + i}.txt",
                 "size": "10", "modifiedTime": "2026-03-01T12:00:00.000Z",
                 "mimeType": "text/plain"}
                for i in range(STRESS_PER_PAGE)
            ]
            # Built by reassignment, not setitem: the response mixes a files
            # list with a str nextPageToken, and a mutated dict invites
            # over-narrow inference on the value type.
            body = {"files": files}
            if page + 1 < STRESS_PAGES:
                body = {"files": files, "nextPageToken": str(page + 1)}
            self.wfile.write(json.dumps(body).encode('utf-8'))
            return

        if "pageToken" not in self.path:
            # Page 1
            data = {
                "nextPageToken": "page2_token",
                "files": [
                    {"id": "file1_id", "name": "drive_file_1.txt", "size": "100", "modifiedTime": "2026-03-01T12:00:00.000Z", "mimeType": "text/plain"},
                    {"id": "dir1_id", "name": "drive_dir", "mimeType": "application/vnd.google-apps.folder"}
                ]
            }
        else:
            # Page 2
            data = {
                "files": [
                    {"id": "file2_id", "name": "drive_file_2.jpg", "size": "2048", "modifiedTime": "2026-03-02T12:00:00.000Z", "mimeType": "image/jpeg"}
                ]
            }
        self.wfile.write(json.dumps(data).encode('utf-8'))

    def handle_s3(self):
        self.send_response(200)
        self.send_header('Content-Type', 'application/xml')
        self.end_headers()

        if _stress():
            # Continuation-tokened pages; one folder marker on page 0 proves
            # volume does not break the native marker filter (count stays
            # STRESS_TOTAL files).
            q = parse_qs(urlparse(self.path).query)
            page = _page_index(q, "continuation-token")
            lo = page * STRESS_PER_PAGE
            entries = []
            if page == 0:
                entries.append("<Contents><Key>folder1/</Key><Size>0</Size></Contents>")
            for i in range(STRESS_PER_PAGE):
                entries.append(
                    f"<Contents><Key>s3_file_{lo + i}.txt</Key>"
                    f"<LastModified>2026-03-01T12:00:00.000Z</LastModified>"
                    f"<Size>10</Size></Contents>"
                )
            truncated = "true" if page + 1 < STRESS_PAGES else "false"
            token = (f"<NextContinuationToken>token{page + 1}</NextContinuationToken>"
                     if page + 1 < STRESS_PAGES else "")
            xml = (f"<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                   f"<ListBucketResult xmlns=\"http://s3.amazonaws.com/doc/2006-03-01/\">"
                   f"<Name>mock-s3-bucket</Name><IsTruncated>{truncated}</IsTruncated>"
                   f"{token}{''.join(entries)}</ListBucketResult>")
            self.wfile.write(xml.encode('utf-8'))
            return

        if "continuation-token" not in self.path:
            # Page 1
            xml = """<?xml version="1.0" encoding="UTF-8"?>
            <ListBucketResult xmlns="http://s3.amazonaws.com/doc/2006-03-01/">
                <Name>mock-s3-bucket</Name>
                <IsTruncated>true</IsTruncated>
                <NextContinuationToken>token2</NextContinuationToken>
                <Contents>
                    <Key>s3_file_1.txt</Key>
                    <LastModified>2026-03-01T12:00:00.000Z</LastModified>
                    <Size>500</Size>
                </Contents>
                <Contents>
                    <Key>folder1/</Key>
                    <Size>0</Size>
                </Contents>
            </ListBucketResult>
            """
        else:
            # Page 2
            xml = """<?xml version="1.0" encoding="UTF-8"?>
            <ListBucketResult xmlns="http://s3.amazonaws.com/doc/2006-03-01/">
                <Name>mock-s3-bucket</Name>
                <IsTruncated>false</IsTruncated>
                <Contents>
                    <Key>s3_file_2.png</Key>
                    <LastModified>2026-03-02T12:00:00.000Z</LastModified>
                    <Size>4096</Size>
                </Contents>
            </ListBucketResult>
            """
        self.wfile.write(xml.encode('utf-8'))

    def handle_azure(self):
        self.send_response(200)
        self.send_header('Content-Type', 'application/xml')
        self.end_headers()

        if _stress():
            # NextMarker-paged blob listing, same geometry as the others.
            q = parse_qs(urlparse(self.path).query)
            page = _page_index(q, "marker")
            lo = page * STRESS_PER_PAGE
            blobs = []
            for i in range(STRESS_PER_PAGE):
                blobs.append(
                    f"<Blob><Name>azure_file_{lo + i}.txt</Name><Properties>"
                    f"<Last-Modified>Sun, 01 Mar 2026 12:00:00 GMT</Last-Modified>"
                    f"<Content-Length>10</Content-Length></Properties></Blob>"
                )
            marker = (f"<NextMarker>token{page + 1}</NextMarker>"
                      if page + 1 < STRESS_PAGES else "<NextMarker />")
            xml = (f"<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                   f"<EnumerationResults ServiceEndpoint=\"http://localhost:8080/devstoreaccount1\" "
                   f"ContainerName=\"mock-azure-container\"><Blobs>{''.join(blobs)}</Blobs>"
                   f"{marker}</EnumerationResults>")
            self.wfile.write(xml.encode('utf-8'))
            return

        if "marker" not in self.path:
            xml = """<?xml version="1.0" encoding="utf-8"?>
            <EnumerationResults ServiceEndpoint="http://localhost:8080/devstoreaccount1" ContainerName="mock-azure-container">
                <Blobs>
                    <Blob>
                        <Name>azure_file_1.txt</Name>
                        <Properties>
                            <Last-Modified>Sun, 01 Mar 2026 12:00:00 GMT</Last-Modified>
                            <Content-Length>800</Content-Length>
                        </Properties>
                    </Blob>
                </Blobs>
                <NextMarker>token2</NextMarker>
            </EnumerationResults>"""
        else:
            xml = """<?xml version="1.0" encoding="utf-8"?>
            <EnumerationResults ServiceEndpoint="http://localhost:8080/devstoreaccount1" ContainerName="mock-azure-container">
                <Blobs>
                    <Blob>
                        <Name>azure_file_2.pdf</Name>
                        <Properties>
                            <Last-Modified>Mon, 02 Mar 2026 12:00:00 GMT</Last-Modified>
                            <Content-Length>1500</Content-Length>
                        </Properties>
                    </Blob>
                </Blobs>
                <NextMarker />
            </EnumerationResults>"""
        self.wfile.write(xml.encode('utf-8'))

def _count(res):
    """File count from a fo_cli scan payload.

    The CLI emits {"schema_version": 2, "items": [...]}, so len(data) on
    the parsed object counts DICT KEYS, not files — the original
    assertions here did exactly that and false-passed on "2 files" for
    years. Count the items list explicitly.
    """
    data = json.loads(res.stdout)
    if isinstance(data, dict) and "items" in data:
        return len(data["items"])
    return len(data)


def run_server(port):
    server = HTTPServer(('localhost', port), MockCloudServer)
    server.serve_forever()

if __name__ == "__main__":
    # Stress mode must be visible to both the in-process server thread and
    # the child CLI processes (they inherit os.environ), so set it before
    # anything is spawned.
    stress = "--stress" in sys.argv
    if stress:
        os.environ["MOCK_CLOUD_STRESS"] = "1"

    PORT = 18080
    server_thread = threading.Thread(target=run_server, args=(PORT,), daemon=True)
    server_thread.start()
    
    # Wait for server to bound
    time.sleep(1)
    
    # We assume fo_cli.exe is in build/cli/Debug/fo_cli.exe or build/cli/fo_cli.exe
    exe_path = None
    possible_paths = [
        "build-msvc/cli/fo_cli.exe",  # headless MSVC/Ninja build (build_headless.bat)
        "build/cli/Debug/fo_cli.exe",
        "build/cli/fo_cli.exe",
        "build/cli/Release/fo_cli.exe",
    ]
    for p in possible_paths:
        if os.path.exists(p):
            exe_path = p
            break
            
    if not exe_path:
        print("Could not find fo_cli.exe. Ensure project is built.")
        sys.exit(1)

    print(f"Testing with {exe_path}" + (" [STRESS: %d objects x 3 providers]" % STRESS_TOTAL if stress else ""))
    expected = STRESS_TOTAL if stress else 2

    # 1. Test GDrive
    env = os.environ.copy()
    env["GDRIVE_API_BASE"] = f"http://localhost:{PORT}"
    
    print("=== Testing Google Drive Scanner ===")
    cmd = [exe_path, "scan", "--scanner=gdrive", "--gdrive-token=mock_token", "--format=json", "gdrive://"]
    res = subprocess.run(cmd, env=env, capture_output=True, text=True)
    try:
        n = _count(res)
        assert n == expected, f"Expected {expected} GDrive files, got {n}"
        print("GDrive OK")
    except Exception as e:
        print(f"GDrive Failed: {e}\nStdout: {res.stdout}\nStderr: {res.stderr}")
        sys.exit(1)

    # 2. Test S3
    env["S3_ENDPOINT_URL"] = f"http://localhost:{PORT}"
    
    print("=== Testing S3 Scanner ===")
    cmd = [exe_path, "scan", "--scanner=s3", "--s3-bucket=mock-s3-bucket", "--format=json", "s3://mock-s3-bucket/"]
    res = subprocess.run(cmd, env=env, capture_output=True, text=True)
    try:
        n = _count(res)
        # S3 scanner skips folder markers natively; stress mode seeds one on
        # page 0 and the count must stay at the file total.
        assert n == expected, f"Expected {expected} S3 files, got {n}"
        print("S3 OK")
    except Exception as e:
        print(f"S3 Failed: {e}\nStdout: {res.stdout}\nStderr: {res.stderr}")
        sys.exit(1)

    # 3. Test Azure
    # The connection string needs a syntactically valid base64 account key
    # (64-byte decoded). The old truncated "Eby8" key made the SDK refuse
    # client construction ("Error 12005: The URL is invalid") and the
    # scanner silently returned 0 items — which the old dict-key-count
    # assertion false-passed as "Azure OK". This is the well-known Azurite
    # local-dev key; the mock serves the bytes either way.
    conn_str = (
        "DefaultEndpointsProtocol=http;AccountName=devstoreaccount1;"
        "AccountKey=Eby8vdM02xNOcqFlqUwJPLlmEtlCDXJ1OUzFT50uSRZ6IFsuFq2UVErCz4I6tq/"
        "K1SZFPTOtr/KBHBeksoGMGw==;"
        f"BlobEndpoint=http://127.0.0.1:{PORT}/devstoreaccount1;"
    )
    
    print("=== Testing Azure Scanner ===")
    cmd = [exe_path, "scan", "--scanner=azure", "--azure-connection=" + conn_str, "--azure-container=mock-azure-container", "--format=json", "azure://mock-azure-container/"]
    res = subprocess.run(cmd, env=env, capture_output=True, text=True)
    try:
        n = _count(res)
        assert n == expected, f"Expected {expected} Azure files, got {n}"
        print("Azure OK")
    except Exception as e:
        print(f"Azure Failed: {e}\nStdout: {res.stdout}\nStderr: {res.stderr}")
        sys.exit(1)

    print("\nAll integration tests passed successfully" + (" (stress mode)." if stress else "."))
    sys.exit(0)
