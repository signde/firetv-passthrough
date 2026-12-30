"""Check the rendered Pages site and links into it from the repository."""
from html.parser import HTMLParser
from pathlib import Path
import re
from urllib.parse import unquote, urljoin, urlsplit

ROOT = Path(__file__).resolve().parents[1]
SITE = ROOT / "site"
BASE = "https://signde.github.io/firetv-passthrough/"


class Page(HTMLParser):
    def __init__(self, path):
        super().__init__()
        self.ids = set()
        self.links = []
        self.feed(path.read_text(encoding="utf-8"))
        self.close()

    def handle_starttag(self, tag, attrs):
        attrs = dict(attrs)
        if "id" in attrs:
            self.ids.add(attrs["id"])
        if tag in ("a", "link", "script", "img"):
            url = attrs.get("href") or attrs.get("src")
            if url:
                self.links.append(url)


pages = {path: Page(path) for path in SITE.rglob("*.html")}
assert SITE / "index.html" in pages, "Run mkdocs build --strict first"
assert (SITE / "search/search_index.json").is_file()
assert not (SITE / "update-notes.txt").exists()
assert not (SITE / "requirements.txt").exists()
errors = []


def check(source, url):
    parsed = urlsplit(url)
    if parsed.netloc != urlsplit(BASE).netloc:
        return
    if not url.startswith(BASE):
        errors.append(f"{source}: outside Pages project: {url}")
        return
    path = SITE / unquote(parsed.path.removeprefix(urlsplit(BASE).path))
    if path.is_dir():
        path /= "index.html"
    if not path.is_file() or (parsed.fragment and path in pages
                              and unquote(parsed.fragment) not in pages[path].ids):
        errors.append(f"{source}: missing target: {url}")


for path, page in pages.items():
    for link in page.links:
        check(path.relative_to(SITE), urljoin(BASE + path.relative_to(SITE).as_posix(), link))

readme = (ROOT / "README.md").read_text(encoding="utf-8")
for link in re.findall(r"\]\(([^)]+)\)", readme):
    if link.startswith(BASE):
        check("README.md", link)
    elif not urlsplit(link).scheme and not link.startswith("#"):
        if not (ROOT / urlsplit(link).path).exists():
            errors.append(f"README.md: missing file: {link}")
assert not errors, "\n".join(sorted(set(errors)))

# Keep the FEL column aligned with the exact builds accepted by the module.
firmware = (ROOT / "docs/start/firmware.md").read_text(encoding="utf-8")
guard = (ROOT / "modules/main/video/verify-device.sh").read_text(encoding="utf-8")
supported = set(re.findall(r"(PS\d{4}\.\d{4})N/", guard))
listed = {build for row in firmware.splitlines() if row.endswith("| Yes |")
          for build in re.findall(r"PS\d{4}\.\d{4}", row)}
assert supported and listed == supported, listed ^ supported
print(f"PASS: README and {len(pages)} HTML pages, search index, {len(listed)} FEL builds")
