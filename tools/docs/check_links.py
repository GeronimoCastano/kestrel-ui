#!/usr/bin/env python3
"""Check local links, anchors and rendered code in the built MkDocs site."""
from __future__ import annotations
import re
import sys
from html.parser import HTMLParser
from pathlib import Path
from urllib.parse import unquote, urlparse


class Links(HTMLParser):
    def __init__(self) -> None:
        super().__init__()
        self.links: list[str] = []
        self.ids: set[str] = set()
        self.blocks: list[str] = []
        self.pre = self.code = False

    def handle_starttag(self, tag, attrs):
        if tag == "pre":
            self.pre = True
        if tag == "code" and self.pre:
            self.code = True
            self.blocks.append("")
        for key, value in attrs:
            if key == "id" and value:
                self.ids.add(value)
            if key in {"href", "src"} and value:
                self.links.append(value)

    def handle_data(self, data):
        if self.code:
            self.blocks[-1] += data

    def handle_endtag(self, tag):
        if tag == "code":
            self.code = False
        elif tag == "pre":
            self.pre = False


def main(root: Path) -> int:
    if not root.is_dir():
        print(f"missing site directory: {root}", file=sys.stderr)
        return 2
    site_root = root.resolve()
    prefix = "/kestrel-ui/"
    bad = []
    pages = {}
    for page in site_root.rglob("*.html"):
        parser = Links()
        parser.feed(page.read_text(errors="ignore"))
        pages[page] = parser
    includes = 0
    docs = Path(__file__).resolve().parents[2] / "docs/site"
    for page, parser in pages.items():
        relative = page.relative_to(site_root)
        blocks = {block.strip() for block in parser.blocks}
        if "" in blocks:
            bad.append((str(relative), "empty code block"))
        # An opening fence with words that Markdown does not know leaves its closing one to open a block.
        if any("```kestrel" in block for block in blocks):
            bad.append((str(relative), "a code fence that did not open"))
        # The Markdown include can disappear or be rendered as ordinary prose.
        if page.name == "index.html":
            source = docs / relative.with_suffix(".md")
            if not source.exists():
                source = source.parent.with_suffix(".md")
            if source.is_file():
                for path in re.findall(r'^\s*--8<-- "([^"]+\.kes)"', source.read_text(), re.M):
                    includes += 1
                    example = site_root / path
                    if not example.is_file() or example.read_text().strip() not in blocks:
                        bad.append((str(relative), f"missing or incorrect code for {path}"))
        for link in parser.links:
            if link.startswith(("mailto:", "tel:", "javascript:")):
                continue
            parsed = urlparse(link)
            if parsed.scheme in {"http", "https"} or parsed.netloc:
                continue
            path = unquote(parsed.path)
            if not path:
                target = page
            elif path.startswith(prefix):
                path = path[len(prefix):]
                target = site_root / path
            elif path.startswith("/"):
                target = site_root / path.lstrip("/")
            else:
                target = page.parent / path
            target = (target / "index.html") if target.is_dir() else target
            target = target.resolve()
            if not target.exists():
                bad.append((str(page.relative_to(site_root)), link))
            elif parsed.fragment and target in pages and unquote(parsed.fragment) not in pages[target].ids:
                bad.append((str(relative), link))
    for p, link in bad:
        print(f"{p}: {link}")
    print(f"checked {len(pages)} pages and {includes} code includes; errors: {len(bad)}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(Path(sys.argv[1] if len(sys.argv) > 1 else "site")))
