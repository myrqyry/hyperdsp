#!/usr/bin/env python3
"""Validate a dependency-free static GitHub Pages directory."""

from __future__ import annotations

import argparse
import re
import sys
from html.parser import HTMLParser
from pathlib import Path
from urllib.parse import unquote, urlparse

CSS_IMPORT_RE = re.compile(r"@import\s+(?:url\()?['\"]([^'\"\)]+)")
CSS_URL_RE = re.compile(r"url\(\s*['\"]?([^'\"\)]+)")


class PageParser(HTMLParser):
    def __init__(self) -> None:
        super().__init__(convert_charrefs=True)
        self.ids: set[str] = set()
        self.references: list[tuple[str, str]] = []
        self.errors: list[str] = []
        self.has_h1 = False
        self.has_viewport = False
        self.has_description = False
        self.html_lang = ""

    def handle_starttag(self, tag: str, attrs: list[tuple[str, str | None]]) -> None:
        values = dict(attrs)
        if identifier := values.get("id"):
            self.ids.add(identifier)
        if tag == "html":
            self.html_lang = values.get("lang", "")
        elif tag == "h1":
            self.has_h1 = True
        elif tag == "meta":
            if values.get("name") == "viewport":
                self.has_viewport = True
            if values.get("name") == "description" and values.get("content", "").strip():
                self.has_description = True
        elif tag == "img":
            src = values.get("src")
            if src:
                self.references.append(("image", src))
            if not values.get("alt", "").strip():
                self.errors.append(f"image is missing useful alt text: {src or '<missing src>'}")
        elif tag == "script" and values.get("src"):
            self.references.append(("script", values["src"] or ""))
        elif tag == "link" and values.get("href"):
            self.references.append(("link", values["href"] or ""))
        elif tag == "a" and values.get("href"):
            self.references.append(("anchor", values["href"] or ""))


def is_external(reference: str) -> bool:
    parsed = urlparse(reference)
    return bool(parsed.scheme or parsed.netloc or reference.startswith("//"))


def resolve_local(base: Path, reference: str) -> tuple[Path, str]:
    parsed = urlparse(reference)
    relative = unquote(parsed.path)
    target = base if not relative else (base.parent / relative)
    return target.resolve(), parsed.fragment


def validate_css(path: Path, site_root: Path, visited: set[Path], errors: list[str]) -> None:
    path = path.resolve()
    if path in visited:
        return
    visited.add(path)
    try:
        content = path.read_text(encoding="utf-8")
    except OSError as exc:
        errors.append(f"cannot read stylesheet {path.relative_to(site_root)}: {exc}")
        return

    references = list(CSS_IMPORT_RE.findall(content)) + list(CSS_URL_RE.findall(content))
    for reference in references:
        if not reference or reference.startswith(("#", "data:")) or is_external(reference):
            continue
        target, _ = resolve_local(path, reference)
        if not target.is_file():
            errors.append(f"missing CSS asset from {path.relative_to(site_root)}: {reference}")
        elif target.suffix == ".css":
            validate_css(target, site_root, visited, errors)


def validate(site_root: Path) -> list[str]:
    errors: list[str] = []
    index = site_root / "index.html"
    if not index.is_file():
        return [f"missing entry point: {index}"]

    parser = PageParser()
    parser.feed(index.read_text(encoding="utf-8"))
    errors.extend(parser.errors)

    if not parser.html_lang:
        errors.append("html element is missing a lang attribute")
    if not parser.has_h1:
        errors.append("page is missing an h1")
    if not parser.has_viewport:
        errors.append("page is missing the viewport meta tag")
    if not parser.has_description:
        errors.append("page is missing a non-empty description meta tag")

    stylesheets: list[Path] = []
    for kind, reference in parser.references:
        if not reference or is_external(reference):
            continue
        target, fragment = resolve_local(index, reference)
        if not urlparse(reference).path and fragment:
            if fragment not in parser.ids:
                errors.append(f"anchor points to missing id: #{fragment}")
            continue
        if not target.is_file():
            errors.append(f"missing {kind} target: {reference}")
            continue
        if kind == "link" and target.suffix == ".css":
            stylesheets.append(target)

    visited: set[Path] = set()
    for stylesheet in stylesheets:
        validate_css(stylesheet, site_root.resolve(), visited, errors)

    return errors


def main() -> int:
    argument_parser = argparse.ArgumentParser()
    argument_parser.add_argument("site_root", type=Path)
    args = argument_parser.parse_args()
    site_root = args.site_root.resolve()
    errors = validate(site_root)
    if errors:
        for error in errors:
            print(f"ERROR: {error}", file=sys.stderr)
        return 1
    print(f"Validated static site: {site_root / 'index.html'}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
