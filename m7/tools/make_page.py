#!/usr/bin/env python3
"""Gzip m7/web/hoptics.html into a C header for the firmware (HX_PAGE_GZ, HX_PAGE_GZ_LEN).

The page's <script src="hx-shared.js"></script> line is replaced by the shared themes and charts
(hoptics/web/themes.js and charts.js, also used by the Hoptics-MC companion page), inlined, so the
node still serves one self-contained page.
  make_page.py SRC.html DST.h          -> the C header
  make_page.py SRC.html --html OUT     -> the page with the shared code inlined (for previews and tests)
  make_page.py SRC.html --demo OUT SHIM.js VENDOR/
                                       -> the website's demo: the shim (made-up node answering the page) loaded first,
                                          Leaflet from the site's own VENDOR folder, and a CSP that keeps the page to
                                          the site (no outside requests)
"""
import gzip, pathlib, re, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
MARK = '<script src="hx-shared.js"></script>'


def page(src):
    html = pathlib.Path(src).read_text(encoding='utf-8')
    if html.count(MARK) != 1:
        sys.exit('make_page.py: expected exactly one %s in %s' % (MARK, src))
    js = '\n'.join((ROOT / 'hoptics' / 'web' / f).read_text(encoding='utf-8') for f in ('themes.js', 'charts.js'))
    js = js.replace('</script', '<\\/script')
    return html.replace(MARK, '<script>\n' + js + '\n</script>')


LEAFLET = 'https://unpkg.com/leaflet@1.9.4/dist/'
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
        sys.exit('make_page.py: expected Leaflet\'s script and stylesheet from ' + LEAFLET)
    # same files, same SRI hashes: only where they come from changes
    return html.replace(LEAFLET, vendor)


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
    gz = gzip.compress(page(src).encode('utf-8'), compresslevel=9, mtime=0)
    rows = [', '.join('0x%02x' % b for b in gz[i:i + 20]) for i in range(0, len(gz), 20)]
    with open(dst, 'w') as f:
        f.write('#pragma once\n// Generated from m7/web/hoptics.html by m7/tools/make_page.py. Do not edit.\n#include <Arduino.h>\n')
        f.write('const uint32_t HX_PAGE_GZ_LEN = %d;\nconst uint8_t HX_PAGE_GZ[] PROGMEM = {\n  %s\n};\n' % (len(gz), ',\n  '.join(rows)))
    print('%s: %d bytes gzipped' % (dst, len(gz)))
