"""Fetch the upstream sources the Metamorph model overlays are built from.

    python tools/fetch_third_party.py

Clones each repository into third_party/ at the pinned commit (needs git).
They are MIT licensed; see THIRD_PARTY.md. Only the overlay packages and the
browser editor's overlay build need them; the firmware itself does not.
"""
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
DEST = ROOT / 'third_party'
REPOS = [
    # (directory, url, commit)
    ('eurorack', 'https://github.com/pichenettes/eurorack.git', 'f4cfa7697095a28d292bff758beb51deb49b5a86'),
    ('eurorack/stmlib', 'https://github.com/pichenettes/stmlib.git', 'd18def816c51d1da0c108236928b2bbd25c17481'),
    ('palette', 'https://github.com/lylepmills/eurorack.git', '0390557b34083790c5fbbdf8bc15ba76b9bc4b80'),
]


def git(*args, cwd):
    subprocess.run(['git', *args], cwd=cwd, check=True)


def main():
    for name, url, commit in REPOS:
        path = DEST / name
        head = subprocess.run(['git', 'rev-parse', 'HEAD'], cwd=path, capture_output=True, text=True).stdout.strip() \
            if (path / '.git').exists() else ''
        if head == commit:
            print(f'{name}: already at {commit[:12]}')
            continue
        path.mkdir(parents=True, exist_ok=True)
        if not (path / '.git').exists():
            git('init', '-q', cwd=path)
            git('remote', 'add', 'origin', url, cwd=path)
        git('fetch', '-q', '--depth', '1', 'origin', commit, cwd=path)
        git('checkout', '-q', '--force', commit, cwd=path)
        print(f'{name}: {commit[:12]}')


if __name__ == '__main__':
    main()
