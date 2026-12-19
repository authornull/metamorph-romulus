"""Point the site's link-preview tags at its real address: python tools/set_site_url.py https://USER.github.io/REPO

The pages carry https://SITE_URL as a placeholder in their canonical, Open Graph
and Twitter tags (those need absolute addresses, and crawlers do not run
scripts). This replaces it, and writes docs/robots.txt and docs/sitemap.xml.
Run it once after you know where the site will live; running it again with a
new address works too.
"""
from pathlib import Path
import re
import sys

DOCS = Path(__file__).resolve().parents[1] / 'docs'
PAGES = ['index.html', 'flash.html', 'editor.html', 'manual/manual.html', 'manual/romulus-manual.html',
         'manual/quickstart.html', 'manual/print/']


def main():
    if len(sys.argv) != 2 or not sys.argv[1].startswith('https://'):
        raise SystemExit(__doc__)
    url = sys.argv[1].rstrip('/')
    for path in DOCS.rglob('*.html'):
        s = path.read_text(encoding='utf-8')
        t = re.sub(r'https://(?:SITE_URL|[A-Za-z0-9.-]+\.github\.io(?:/[A-Za-z0-9._-]+)?)(?=/|")', url, s) if 'og:url' in s else s
        if t != s:
            path.write_text(t, encoding='utf-8', newline='\n')
            print('updated', path.relative_to(DOCS))
    urls = ''.join(f'  <url><loc>{url}/{p}</loc></url>\n' for p in ['' if p == 'index.html' else p for p in PAGES])
    (DOCS / 'sitemap.xml').write_text('<?xml version="1.0" encoding="UTF-8"?>\n<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">\n' + urls + '</urlset>\n',
                                      encoding='utf-8', newline='\n')
    (DOCS / 'robots.txt').write_text(f'User-agent: *\nAllow: /\n\nSitemap: {url}/sitemap.xml\n', encoding='utf-8', newline='\n')
    print('wrote docs/sitemap.xml and docs/robots.txt for', url)


if __name__ == '__main__':
    main()
