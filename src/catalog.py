"""NukeFire daily catalogue worker. No game connection or script evaluation."""
import json
import os
import re
import sqlite3
import subprocess
import sys
import tempfile
import time
from pathlib import Path

URL = 'https://moylen.eu/nf/items.html'
LIMIT = 48 * 1024 * 1024
TOKEN = re.compile(r'"(?:[^"\\]|\\.)*"|([a-zA-Z_][a-zA-Z_0-9]*)(?=\s*:)')

def fetch(modified):
    with tempfile.TemporaryDirectory() as tmp:
        page = Path(tmp) / 'items'
        headers = Path(tmp) / 'headers'
        args = ['/usr/bin/curl', '-q', '-fsS', '--max-time', '75',
                '--max-filesize', str(LIMIT), '-D', str(headers),
                '-o', str(page), '-w', '%{http_code}']
        if modified:
            args.extend(['-H', 'If-Modified-Since: ' + modified])
        code = subprocess.check_output(args + [URL])
        if code == b'304' and modified:
            return None, modified
        if code != b'200' or page.stat().st_size > LIMIT:
            raise ValueError('unexpected response')
        stamp = re.findall(r'(?im)^last-modified: ([a-zA-Z0-9 :,]+)$',
                           headers.read_text('latin1'))
        return page.read_text('utf8'), stamp[-1] if stamp else ''

REQUIRED = set('abilities abilities_str ac_apply affects affects_str area classes classes_str '
               'container_size damage_average damage_dice damage_dice_num damage_dice_size '
               'dropped extra_flags extra_flags_str item_type knowledge loads_zone min_remorts '
               'retail_value score short short_description skills skills_str specproc trigger '
               'vnum weapon_type weight worn worn_str'.split())


def unique(pairs):
    obj = dict(pairs)
    if len(obj) != len(pairs):
        raise ValueError('duplicate field')
    return obj

def records(html):
    match = re.search(r'(?m)^var items = \[ *(.*) *\];\s*$', html)
    if not match:
        raise ValueError('missing data')
    data = TOKEN.sub(lambda m: '"' + m[1] + '"' if m[1] else m[0], match[1].strip())
    decoder = json.JSONDecoder(object_pairs_hook=unique)
    pos = 0
    while True:
        row, pos = decoder.raw_decode(data, pos)
        if (type(row['vnum']) is not int or not isinstance(row['short_description'], str)
                or not row['short_description'].strip() or not isinstance(row['dropped'], list)
                or not REQUIRED.issubset(row)
                or any(not isinstance(row[k], dict) for k in
                       ('affects', 'classes', 'extra_flags', 'skills', 'abilities', 'worn'))
                or type(row['affects'].get('FIGHTSPEED', 0)) is not int):
            raise ValueError('invalid item')
        yield row
        if pos == len(data):
            return
        pos = re.compile(r'\s*,\s*').match(data, pos).end()

def stage(db, html):
    db.execute('CREATE TEMP TABLE incoming(v INTEGER PRIMARY KEY,name,raw)')
    db.executemany('INSERT INTO incoming VALUES(?,?,?)',
                   ((r['vnum'], r['short_description'].strip(),
                     json.dumps(r, sort_keys=True, separators=(',', ':'), allow_nan=False))
                    for r in records(html)))
    count = db.execute('SELECT count(*) FROM incoming').fetchone()[0]
    old = db.execute('SELECT count(*) FROM catalog WHERE active').fetchone()[0]
    if count < max(13000, old * .95):
        raise ValueError('incomplete catalogue')
    db.execute("""CREATE TEMP TABLE delta AS SELECT i.* FROM incoming i
                  LEFT JOIN catalog c ON c.v=i.v WHERE c.raw IS NOT i.raw OR NOT c.active""")
    db.execute("""CREATE TEMP TABLE stats AS
        SELECT d.v, CASE WHEN j.path='$' THEN j.key WHEN j.path='$.dropped' THEN 'dropped'
                         ELSE substr(j.path,3)||'.'||j.key END AS field, j.atom AS value
        FROM delta d,json_tree(d.raw) j WHERE j.atom IS NOT NULL AND j.atom<>''""")
    return db.execute('SELECT count(*) FROM delta').fetchone()[0]

def sync(path, manual=False, download=fetch):
    db = sqlite3.connect(Path(path).resolve().as_uri()+'?mode=rw', uri=True, timeout=10)
    try:
        db.execute('PRAGMA temp_store=FILE')
        db.execute('BEGIN IMMEDIATE')
        success, attempt, modified = db.execute('SELECT success,attempt,modified FROM catalog_sync').fetchone()
        now = int(time.time())
        if 0 <= now-attempt < 300 and db.execute('SELECT state FROM catalog_sync').fetchone()[0]=='running':
            return 'busy'
        if not manual and (0 <= now-success < 86400 or 0 <= now-attempt < 3600):
            return 'recent'
        db.execute("UPDATE catalog_sync SET attempt=?,state='running'", (now,))
        db.commit()
        error = 'download failed'
        try:
            html, stamp = download(modified)
            changed = removed = 0
            if html is not None:
                error = 'invalid catalogue'
                changed = stage(db, html)
                db.commit()
            error = 'merge failed'
            db.execute('BEGIN IMMEDIATE')
            if db.execute('SELECT attempt FROM catalog_sync').fetchone()[0] != now:
                return 'superseded'
            if html is not None:
                removed = db.execute('UPDATE catalog SET active=0 WHERE active AND v NOT IN (SELECT v FROM incoming)').rowcount
                db.execute('DELETE FROM attributes WHERE v IN (SELECT v FROM delta)')
                db.execute('INSERT OR REPLACE INTO catalog SELECT v,name,raw,1 FROM delta')
                db.execute('INSERT INTO attributes SELECT * FROM stats')
            db.execute("""UPDATE catalog_sync SET success=?,modified=?,state='ready',changed=?,retired=?""",
                       (int(time.time()),stamp,changed,removed))
            db.commit()
            return 'ready'
        except Exception:
            db.rollback()
            db.execute('UPDATE catalog_sync SET state=? WHERE attempt=?',(error,now))
            db.commit()
            raise
    finally:
        db.close()

if __name__ == '__main__':
    os.umask(0o077)
    sync(sys.argv[1], sys.argv[2]=='manual')
