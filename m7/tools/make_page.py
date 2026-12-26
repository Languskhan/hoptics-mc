#!/usr/bin/env python3
"""Gzip m7/web/hoptics.html into a C header for the firmware (HX_PAGE_GZ, HX_PAGE_GZ_LEN), with Leaflet beside it
(HX_LEAFLET_JS_GZ, HX_LEAFLET_CSS_GZ, from m7/web/vendor/leaflet), which the node serves at /hoptics/leaflet-1.9.4.js|css.

The page's <script src="hx-shared.js"></script> line is replaced by the shared themes, charts and
Reach page (hoptics/web/themes.js, charts.js and reach.js, also used by the Hoptics-MC companion page), inlined, so the
node still serves one self-contained page. The CSP's script-src 'unsafe-inline' is then replaced by the SHA-256 of
each inline script, so the browser runs only the page's own scripts: anything injected into the page won't run.
  make_page.py SRC.html DST.h          -> the C header
  make_page.py SRC.html --html OUT     -> the page with the shared code inlined (for previews and tests)
  make_page.py SRC.html --demo OUT SHIM.js VENDOR/
                                       -> the website's demo: the shim (made-up node answering the page) loaded first,
                                          Leaflet from the site's own VENDOR folder, and a CSP that keeps the page to
                                          the site (no outside requests)
"""
import base64, gzip, hashlib, pathlib, re, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
MARK = '<script src="hx-shared.js"></script>'


def page(src):
    html = pathlib.Path(src).read_text(encoding='utf-8')
    if html.count(MARK) != 1:
        sys.exit('make_page.py: expected exactly one %s in %s' % (MARK, src))
    js = '\n'.join((ROOT / 'hoptics' / 'web' / f).read_text(encoding='utf-8') for f in ('themes.js', 'charts.js', 'reach.js'))
    js = js.replace('</script', '<\\/script')
    html = html.replace(MARK, '<script>\n' + js + '\n</script>')
    return lock_scripts(html)


CSP_RE = r'<meta http-equiv="Content-Security-Policy" content="([^"]*)">'


def lock_scripts(html):
    """script-src 'unsafe-inline' -> the hash of each inline <script> (the page uses no inline event handlers)."""
    inline = re.findall(r'<script>(.*?)</script>', html, flags=re.S)
    if not inline:
        sys.exit('make_page.py: no inline scripts found')
    hashes = ' '.join("'sha256-%s'" % base64.b64encode(hashlib.sha256(js.encode('utf-8')).digest()).decode() for js in inline)
    csp = re.findall(CSP_RE, html)
    if len(csp) != 1 or "script-src 'self' 'unsafe-inline';" not in csp[0]:
        sys.exit("make_page.py: expected one CSP with script-src 'self' 'unsafe-inline';")
    return html.replace(csp[0], csp[0].replace("script-src 'self' 'unsafe-inline';", "script-src 'self' " + hashes + ';'), 1)


LEAFLET = '/hoptics/leaflet-1.9.4.'   # the node serves Leaflet itself (m7/web/vendor/leaflet); the version is in
# the URL so a browser's cached copy (kept a week) never meets a newer page's SRI hash
VENDOR = ROOT / 'm7' / 'web' / 'vendor' / 'leaflet'
DEMO_CSP = ("default-src 'none'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; img-src 'self' data: blob:; "
            "font-src 'self' data:; connect-src 'self'; form-action 'none'; base-uri 'none'; object-src 'none'")


def demo(src, shim, vendor):
    html = page(src)
    csp = re.findall(r'<meta http-equiv="Content-Security-Policy" content="[^"]*">', html)
    if len(csp) != 1:
        sys.exit('make_page.py: expected one CSP meta in the page')
    html = html.replace(csp[0], '<meta http-equiv="Content-Security-Policy" content="' + DEMO_CSP + '">\n'
                        '<meta name="robots" content="noindex">\n<script src="' + shim + '"></script>')
    if html.count(LEAFLET) != 2:
        sys.exit('make_page.py: expected Leaflet\'s script and stylesheet at ' + LEAFLET)
    # same files, same SRI hashes: only where they come from changes
    return html.replace(LEAFLET, vendor.rstrip('/') + '/leaflet.')


if __name__ == '__main__':
    if len(sys.argv) == 6 and sys.argv[2] == '--demo':
        pathlib.Path(sys.argv[3]).write_text(demo(sys.argv[1], sys.argv[4], sys.argv[5]), encoding='utf-8')
        print(sys.argv[3])
        sys.exit(0)
    if len(sys.argv) == 4 and sys.argv[2] == '--html':
        pathlib.Path(sys.argv[3]).write_text(page(sys.argv[1]), encoding='utf-8')
        print(sys.argv[3])
        sys.exit(0)
    src, dst = sys.argv[1], sys.argv[2]

    def blob(name, data):
        gz = gzip.compress(data, compresslevel=9, mtime=0)
        rows = [', '.join('0x%02x' % b for b in gz[i:i + 20]) for i in range(0, len(gz), 20)]
        print('%s: %d bytes gzipped' % (name, len(gz)))
        return 'const uint32_t %s_LEN = %d;\nconst uint8_t %s[] PROGMEM = {\n  %s\n};\n' % (name, len(gz), name, ',\n  '.join(rows))

    with open(dst, 'w') as f:
        f.write('#pragma once\n// Generated from m7/web/hoptics.html by m7/tools/make_page.py. Do not edit.\n#include <Arduino.h>\n')
        f.write(blob('HX_PAGE_GZ', page(src).encode('utf-8')))
        f.write(blob('HX_LEAFLET_JS_GZ', (VENDOR / 'leaflet.js').read_bytes()))
        f.write(blob('HX_LEAFLET_CSS_GZ', (VENDOR / 'leaflet.css').read_bytes()))
