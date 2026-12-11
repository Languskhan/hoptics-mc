#!/usr/bin/env python3
"""Gzip m7/web/hoptics.html into a C header for the firmware (HX_PAGE_GZ, HX_PAGE_GZ_LEN).

The page's <script src="hx-shared.js"></script> line is replaced by the shared themes and charts
(hoptics/web/themes.js and charts.js, also used by the Hoptics-MC companion page), inlined, so the
node still serves one self-contained page.
  make_page.py SRC.html DST.h          -> the C header
  make_page.py SRC.html --html OUT     -> the page with the shared code inlined (for previews and tests)
"""
import gzip, pathlib, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
MARK = '<script src="hx-shared.js"></script>'


def page(src):
    html = pathlib.Path(src).read_text(encoding='utf-8')
    if html.count(MARK) != 1:
        sys.exit('make_page.py: expected exactly one %s in %s' % (MARK, src))
    js = '\n'.join((ROOT / 'hoptics' / 'web' / f).read_text(encoding='utf-8') for f in ('themes.js', 'charts.js'))
    js = js.replace('</script', '<\\/script')
    return html.replace(MARK, '<script>\n' + js + '\n</script>')


if __name__ == '__main__':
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
