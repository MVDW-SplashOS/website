#!/usr/bin/env python3
"""page.py site.ini index.html: the page with the text of the site filled in.

The app draws its text on a canvas, where search engines and screen readers
cannot read it, so the same text is in the page as well."""
import configparser, html, sys

ini = configparser.ConfigParser(interpolation=None)
ini.read(sys.argv[1], encoding='utf-8')
e = html.escape
site, base = ini['site'], ini['site']['source']

def each(kind):
    return [(s[len(kind) + 1:], ini[s]) for s in ini.sections() if s.startswith(kind + ' ')]

def link(s, words):
    # the keyboard is for the app: no stops at links nobody sees
    return f'<a tabindex="-1" href="{e(base)}/{e(s["source"])}">{e(words)}</a>'

out = [f'<h1>{e(site["name"])}</h1>', f'<p>{e(site["description"])}</p>', f'<h2>{e(ini["home"]["features"])}</h2>']
for _, s in each('feature'):
    out += [f'<h3>{e(s["title"])}</h3>', f'<p>{e(s["text"])}</p>']
out += [f'<h2>{e(ini["apps"]["title"])}</h2>', f'<p>{e(ini["apps"]["text"])}</p>', '<ul>']
out += [f'<li>{link(s, name)}: {e(s["text"])}</li>' for name, s in each('app')]
out += ['</ul>', f'<h2>{e(ini["get"]["title"])}</h2>', f'<p>{e(ini["get"]["text"])}</p>', '<ul>']
out += [f'<li>{link(s, s["title"])}: {e(s["text"])}</li>' for _, s in each('link')]
out.append('</ul>')

with open(sys.argv[2], encoding='utf-8') as f:
    page = f.read()
for key in ('name', 'description'):
    page = page.replace(f'@{key}@', e(site[key]))
print(page.replace('@text@', '\n'.join(out)), end='')
