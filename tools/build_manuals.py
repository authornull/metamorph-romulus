"""Print the manuals to PDF: python tools/build_manuals.py

Writes, for each manual in docs/manual (manual.html, quickstart.html, romulus-manual.html):

  <name>.pdf                     screen / download: US Letter, one page per page
  print/<name>-letter-booklet.pdf         8.5 x 11 in pages, 2-up on 11 x 17 in (tabloid)
  print/<name>-half-letter-booklet.pdf    5.5 x 8.5 in pages, 2-up on US Letter
  print/<name>-quarter-letter-booklet.pdf 4.25 x 5.5 in pages, 4-up on US Letter (cut and stack)

Booklets are imposed for saddle stitching: print double-sided (flip on the
short edge for the 2-up sheets, the long edge for the 4-up ones), fold the
stack in the middle and staple on the fold. For quarter letter, cut the
printed stack across the middle first and put the lower-half pile on top of
the upper-half pile, then fold. Blank pages are added so the page count is a
multiple of 4 (8 for quarter letter).

Also writes docs/manual/print/index.html, which links every PDF.

Needs Chrome, Chromium or Edge (set BROWSER to its executable if it is not
found) and pypdf (pip install pypdf).
"""
from pathlib import Path
import base64, json, os, shutil, socket, struct, subprocess, sys, tempfile, time, urllib.request

ROOT = Path(__file__).resolve().parents[1]
MANUALS = ROOT / 'docs' / 'manual'
PT = 72  # points per inch
# manual file -> (title, has a full-bleed cover)
MANUALS_LIST = {'manual.html': ('Metamorph user manual', True), 'romulus-manual.html': ('Romulus user manual', True),
                'quickstart.html': ('Metamorph quick start', False)}
COVERS = {name: cover for name, (title, cover) in MANUALS_LIST.items()}

# name: (page width in, page height in, layout scale, margins top/side/bottom mm)
SIZES = {
    'letter': (8.5, 11.0, 1.0, (16, 15, 18)),
    'half-letter': (5.5, 8.5, 0.80, (11, 10, 13)),
    'quarter-letter': (4.25, 5.5, 0.70, (8, 7, 9)),
}


def find_browser():
    env = os.environ.get('BROWSER')
    candidates = [env] if env else []
    candidates += [
        r'C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe',
        r'C:\Program Files\Microsoft\Edge\Application\msedge.exe',
        r'C:\Program Files\Google\Chrome\Application\chrome.exe',
        '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome',
        '/Applications/Microsoft Edge.app/Contents/MacOS/Microsoft Edge',
    ]
    candidates += [shutil.which(n) for n in ('google-chrome', 'chromium', 'chromium-browser', 'microsoft-edge', 'msedge', 'chrome')]
    for c in candidates:
        if c and Path(c).exists():
            return c
    raise SystemExit('Chrome, Chromium or Edge not found: set BROWSER to its executable')


class DevTools:
    """Just enough of the DevTools protocol: navigate, evaluate, print."""

    def __init__(self, browser):
        with socket.socket() as s:
            s.bind(('127.0.0.1', 0))
            port = s.getsockname()[1]
        self.profile = tempfile.mkdtemp(prefix='manuals_')
        self.proc = subprocess.Popen([browser, '--headless=new', '--disable-gpu', '--no-first-run', f'--remote-debugging-port={port}',
                                      f'--user-data-dir={self.profile}', 'about:blank'],
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(150):
            try:
                pages = json.load(urllib.request.urlopen(f'http://127.0.0.1:{port}/json', timeout=2))
                url = next(p['webSocketDebuggerUrl'] for p in pages if p['type'] == 'page')
                break
            except Exception:
                time.sleep(0.2)
        else:
            raise SystemExit('the browser did not start')
        host, path = url[len('ws://'):].split('/', 1)
        self.sock = socket.create_connection(tuple([host.split(':')[0], int(host.split(':')[1])]), timeout=300)
        key = base64.b64encode(os.urandom(16)).decode()
        self.sock.sendall(f'GET /{path} HTTP/1.1\r\nHost: {host}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
                          f'Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n'.encode())
        buf = b''
        while b'\r\n\r\n' not in buf:
            buf += self.sock.recv(4096)
        self.buf, self.id = buf.split(b'\r\n\r\n', 1)[1], 0

    def _read(self, n):
        while len(self.buf) < n:
            chunk = self.sock.recv(1 << 20)
            if not chunk:
                raise EOFError
            self.buf += chunk
        out, self.buf = self.buf[:n], self.buf[n:]
        return out

    def call(self, method, **params):
        self.id += 1
        data = json.dumps({'id': self.id, 'method': method, 'params': params}).encode()
        n = len(data)
        head = bytes([0x81]) + (bytes([0x80 | n]) if n < 126 else bytes([0xfe]) + struct.pack('>H', n) if n < 65536
                                else bytes([0xff]) + struct.pack('>Q', n))
        mask = os.urandom(4)
        self.sock.sendall(head + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))
        while True:
            msg = b''
            while True:
                b0, b1 = self._read(2)
                n = b1 & 127
                if n == 126:
                    n = struct.unpack('>H', self._read(2))[0]
                elif n == 127:
                    n = struct.unpack('>Q', self._read(8))[0]
                msg += self._read(n)
                if b0 & 0x80:
                    break
            m = json.loads(msg)
            if m.get('id') == self.id:
                if 'error' in m:
                    raise RuntimeError(m['error'])
                return m.get('result', {})

    def close(self):
        try:
            self.call('Browser.close')
        except Exception:
            pass
        self.proc.wait(timeout=20)
        shutil.rmtree(self.profile, ignore_errors=True)


def print_pdf(dt, html, size, out):
    w, h, scale, (top, side, bottom) = SIZES[size]
    dt.call('Page.navigate', url=html.as_uri())
    for _ in range(100):
        if dt.call('Runtime.evaluate', expression='document.readyState', returnByValue=True)['result']['value'] == 'complete':
            break
        time.sleep(0.1)
    # The page size and margins of this edition; the layout keeps its own CSS.
    css = (f'@page {{ size: {w}in {h}in; margin: {top}mm {side}mm {bottom}mm {side}mm; }} '
           f'@page :first {{ margin: {"0" if COVERS.get(html.name) else f"{top}mm {side}mm {bottom}mm {side}mm"}; }}')
    dt.call('Runtime.evaluate', expression=f'(() => {{ const s = document.createElement("style"); s.textContent = {json.dumps(css)}; '
                                            'document.head.append(s); return document.fonts.ready.then(() => 1); })()',
            awaitPromise=True)
    time.sleep(0.5)
    r = dt.call('Page.printToPDF', printBackground=True, preferCSSPageSize=True, scale=scale,
                displayHeaderFooter=False, generateDocumentOutline=True, generateTaggedPDF=True)
    out.write_bytes(base64.b64decode(r['data']))


def impose(src, out, size, cut_and_stack=False):
    from pypdf import PdfReader, PdfWriter, Transformation, PageObject
    w, h = SIZES[size][0] * PT, SIZES[size][1] * PT
    reader = PdfReader(str(src))
    pages = list(reader.pages)
    per = 8 if cut_and_stack else 4
    pages += [None] * (-len(pages) % per)
    n = len(pages)
    spreads = []                                  # (left, right) per sheet side, in booklet order
    for i in range(n // 4):
        spreads.append((pages[n - 1 - 2 * i], pages[2 * i]))          # front
        spreads.append((pages[2 * i + 1], pages[n - 2 - 2 * i]))      # back
    writer = PdfWriter()

    def place(sheet, page, x, y):
        if page is not None:
            sheet.merge_transformed_page(page, Transformation().translate(x, y))

    if not cut_and_stack:
        for left, right in spreads:
            sheet = PageObject.create_blank_page(width=2 * w, height=h)
            place(sheet, left, 0, 0)
            place(sheet, right, w, 0)
            writer.add_page(sheet)
    else:
        sheets = len(spreads) // 2                    # booklet sheets (front + back each)
        half = sheets // 2
        for k in range(half):
            for side in (0, 1):                       # front, back
                sheet = PageObject.create_blank_page(width=2 * w, height=2 * h)
                top, bottom = spreads[2 * k + side], spreads[2 * (k + half) + side]
                place(sheet, top[0], 0, h); place(sheet, top[1], w, h)
                place(sheet, bottom[0], 0, 0); place(sheet, bottom[1], w, 0)
                writer.add_page(sheet)
    writer.add_metadata({'/Title': reader.metadata.get('/Title', '') if reader.metadata else ''})
    with open(out, 'wb') as f:
        writer.write(f)
    return n


def main():
    browser = find_browser()
    (MANUALS / 'print').mkdir(exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix='manual_pages_'))
    dt = DevTools(browser)
    try:
        pages = {}
        for file in MANUALS_LIST:
            name = file[:-5]
            html = MANUALS / file
            for size in SIZES:
                print_pdf(dt, html, size, work / f'{name}-{size}.pdf')
            clean_copy(work / f'{name}-letter.pdf', MANUALS / f'{name}.pdf')
            for size in SIZES:
                out = MANUALS / 'print' / f'{name}-{size}-booklet.pdf'
                pages[(name, size)] = impose(work / f'{name}-{size}.pdf', out, size, cut_and_stack=size == 'quarter-letter')
                print(f'{out.relative_to(ROOT)}: {pages[(name, size)]} pages')
            print(f'docs/manual/{name}.pdf')
        write_index(pages)
    finally:
        dt.close()
        shutil.rmtree(work, ignore_errors=True)


def clean_copy(src, dst):
    """Copy a PDF keeping its structure but only its title: the browser's user-agent
    string (operating system, browser version) and the creation dates are dropped."""
    from pypdf import PdfWriter
    w = PdfWriter(clone_from=str(src))
    title = (w.metadata or {}).get('/Title', '')
    info = w._info.get_object()
    for key in list(info.keys()):
        del info[key]
    root = w._root_object
    if '/Metadata' in root:
        del root['/Metadata']
    w.add_metadata({'/Title': title})
    with open(dst, 'wb') as f:
        w.write(f)


def write_index(pages):
    """docs/manual/print/index.html: every PDF, with how to print it."""
    rows = []
    for file, (title, cover) in MANUALS_LIST.items():
        name = file[:-5]
        cells = ''.join(f'<td><a href="{name}-{size}-booklet.pdf">{pages[(name, size)]} pages</a></td>' for size in SIZES)
        rows.append(f'<tr><th>{title}</th><td><a href="../{name}.pdf">PDF</a></td>{cells}</tr>')
    html = f"""<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Victor firmware manuals: PDFs and print-ready booklets</title>
<meta name="description" content="Metamorph and Romulus manuals for the Behringer Victor as screen PDFs and booklets in letter, half-letter and quarter-letter sizes.">
<meta name="theme-color" content="#0d0e0f">
<link rel="icon" href="data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 16 16'%3E%3Crect width='16' height='16' fill='%230d0e0f'/%3E%3Crect x='3' y='3' width='10' height='10' fill='%23ff4b3e'/%3E%3C/svg%3E">
<link rel="canonical" href="https://SITE_URL/manual/print/">
<meta property="og:type" content="website"><meta property="og:title" content="Victor firmware manuals: PDFs and print-ready booklets">
<meta property="og:url" content="https://SITE_URL/manual/print/">
<style>
:root {{ color-scheme: dark; }}
* {{ box-sizing: border-box; border-radius: 0; }}
body {{ margin: 0; background: #0d0e0f; color: #e8e6e1; font: 16px/1.6 "Helvetica Neue", Helvetica, Arial, system-ui, sans-serif; }}
main {{ max-width: 860px; margin: 0 auto; padding: 40px 24px 64px; }}
a {{ color: #e8e6e1; text-decoration-color: #ff4b3e; text-underline-offset: 3px; }}
h1 {{ font: 800 40px/1 "Helvetica Neue", Helvetica, Arial, sans-serif; text-transform: uppercase; letter-spacing: -.03em; margin: 0 0 12px; }}
h2 {{ font: 700 12px/1 ui-monospace, Consolas, monospace; letter-spacing: .18em; text-transform: uppercase; color: #ff4b3e; margin: 36px 0 10px; }}
table {{ border-collapse: collapse; width: 100%; font-size: 14px; }}
th, td {{ text-align: left; padding: 10px 8px 10px 0; border-bottom: 1px solid #2b2d2f; vertical-align: top; }}
thead th {{ font: 11px/1.4 ui-monospace, Consolas, monospace; letter-spacing: .12em; text-transform: uppercase; color: #8f8c86; font-weight: normal; }}
p, li {{ color: #cfccc6; max-width: 46em; }}
.dim {{ color: #8f8c86; }}
</style></head><body><main>
<p class="dim"><a href="../../index.html">Victor Metamorph</a></p>
<h1>Manuals</h1>
<p>Each manual comes as a normal PDF for the screen (US Letter, one page per page) and as three print-ready booklets, laid out for saddle stitching.</p>
<table>
<thead><tr><th>Manual</th><th>Screen</th><th>Letter pages, tabloid sheets</th><th>Half-letter pages, letter sheets</th><th>Quarter-letter pages, letter sheets</th></tr></thead>
<tbody>
{chr(10).join(rows)}
</tbody></table>
<h2>Printing a booklet</h2>
<ul>
<li><b>Letter booklet</b>: the pages are 8.5 &times; 11 in, two to a sheet on 11 &times; 17 in (tabloid) paper. Print at 100% (not &ldquo;fit to page&rdquo;), double-sided, flip on the <b>short edge</b>.</li>
<li><b>Half-letter booklet</b>: 5.5 &times; 8.5 in pages, two to a sheet on US Letter, landscape. Double-sided, flip on the <b>short edge</b>.</li>
<li><b>Quarter-letter booklet</b>: 4.25 &times; 5.5 in pages, four to a sheet on US Letter, portrait. Double-sided, flip on the <b>long edge</b>. Cut the printed stack across the middle, put the lower-half pile on top of the upper-half pile, then fold.</li>
<li>Always print at <b>actual size / 100%</b>. Then fold the stack in half and staple along the fold. Blank pages are added so the page count divides by 4.</li>
</ul>
</main></body></html>
"""
    (MANUALS / 'print' / 'index.html').write_text(html, encoding='utf-8', newline='\n')


if __name__ == '__main__':
    main()
