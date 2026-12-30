"""Publish repository documents and the app icon without maintaining copies."""
from pathlib import Path

from mkdocs.structure.files import File

ROOT = Path(__file__).resolve().parents[1]


def on_files(files, config):
    for name in ("NOTICE.md", "CHANGELOG.md"):
        text = (ROOT / name).read_text(encoding="utf-8")
        # These links point outside the documentation tree.
        for folder in ("licenses", "third_party"):
            text = text.replace(f"]({folder}/", f"]({config.repo_url}/blob/main/{folder}/")
        text = text.replace("](docs/", "](")
        files.append(File.generated(config, name, content=text))

    icon = ROOT / "settings-app/res/drawable-nodpi/icon.png"
    files.append(File.generated(config, "assets/icon.png", content=icon.read_bytes()))


def on_page_markdown(markdown, page, **kwargs):
    # The offline guides link to the ZIP root. The site has its own copies.
    if page.file.src_uri == "index.md":
        return markdown.replace("](../CHANGELOG.md)", "](CHANGELOG.md)").replace("](../NOTICE.md)", "](NOTICE.md)")


def on_post_page(output, **kwargs):
    # Keep the GitHub link without querying the API for stats or a stable
    # release. Fire TV AV publishes prereleases, which /releases/latest skips.
    return output.replace(' data-md-component="source"', '')
