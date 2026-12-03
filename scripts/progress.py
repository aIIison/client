#!/usr/bin/env python3
"""Regenerate the README progress section and docs/progress/*.svg from GitHub issues.

Python stdlib only. Auth: GITHUB_TOKEN (or GH_TOKEN), else `gh auth token`.
Repo: GITHUB_REPOSITORY, else `gh repo view`. Paths are relative to the repo root, so it runs
from any folder.
"""
import json
import os
import re
import subprocess
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "docs" / "progress"
README = ROOT / "README.md"
START, END = "<!-- progress:start -->", "<!-- progress:end -->"

WAVES = [  # names as in docs/plan.md section 7
    ("wave-0", "Foundation"),
    ("wave-1", "Platform"),
    ("wave-2", "Product shell"),
    ("wave-3", "Runner features"),
    ("wave-4", "Polish and release"),
]
NOT_COUNTED = {"duplicate", "invalid", "wontfix", "question", "code-health"}
RECENT = 5

THEMES = {  # text and bar colours keep at least 4.5:1 contrast on their own background
    "light": dict(bg="#ffffff", border="#d0d7de", text="#1f2328", sub="#59636e", track="#e6eaef",
                  done="#1a7f37", active="#c2540a", idle="#8c959f"),
    "dark": dict(bg="#0d1117", border="#30363d", text="#f0f6fc", sub="#9198a1", track="#262c36",
                 done="#3fb950", active="#ff8a1f", idle="#6e7681"),
}
FONT = "-apple-system,'Segoe UI',Helvetica,Arial,sans-serif"


def token():
    t = os.environ.get("GITHUB_TOKEN") or os.environ.get("GH_TOKEN")
    return t or subprocess.check_output(["gh", "auth", "token"], text=True).strip()


def repo():
    r = os.environ.get("GITHUB_REPOSITORY")
    return r or subprocess.check_output(
        ["gh", "repo", "view", "--json", "nameWithOwner", "-q", ".nameWithOwner"], text=True).strip()


def api(path, tok):
    """GET every page of a REST list endpoint."""
    url, items = f"https://api.github.com{path}", []
    while url:
        req = urllib.request.Request(url, headers={
            "Authorization": f"Bearer {tok}", "Accept": "application/vnd.github+json",
            "X-GitHub-Api-Version": "2022-11-28", "User-Agent": "p2sr-progress"})
        with urllib.request.urlopen(req) as resp:
            items += json.load(resp)
            m = re.search(r'<([^>]+)>;\s*rel="next"', resp.headers.get("Link", ""))
            url = m.group(1) if m else None
    return items


def counted(issue):
    names = {l["name"] for l in issue["labels"]}
    return "pull_request" not in issue and not names & NOT_COUNTED \
        and issue.get("state_reason") != "not_planned"


def collect(repo_name, tok):
    # every issue counts: one with a wave-N label in its wave, any other in the
    # last row, the work filed after the plan's waves.
    issues = [i for i in api(f"/repos/{repo_name}/issues?state=all&per_page=100", tok) if counted(i)]
    labels = [{l["name"] for l in i["labels"]} for i in issues]
    waves = []
    for label, name in WAVES:
        mine = [i for i, names in zip(issues, labels) if label in names]
        waves.append((f"Wave {len(waves)}", name, sum(i["state"] == "closed" for i in mine), len(mine)))
    wave_labels = {label for label, _ in WAVES}
    later = [i for i, names in zip(issues, labels) if not names & wave_labels]
    waves.append(("Ongoing", "Filed after the waves", sum(i["state"] == "closed" for i in later), len(later)))
    prs = [p for p in api(f"/repos/{repo_name}/pulls?state=closed&sort=updated&direction=desc&per_page=50", tok)
           if p["merged_at"]]
    prs.sort(key=lambda p: p["merged_at"], reverse=True)
    return waves, prs[:RECENT]


def pct(done, total):
    return 100 * done // total if total else 0


def state_color(c, done, total):
    return c["done"] if total and done == total else c["active"] if done else c["idle"]


def svg(width, height, title, body, c):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" '
            f'viewBox="0 0 {width} {height}" role="img" aria-label="{title}">\n'
            f'<rect x=".5" y=".5" width="{width - 1}" height="{height - 1}" rx="12" fill="{c["bg"]}" '
            f'stroke="{c["border"]}"/>\n<g font-family="{FONT}">\n{body}</g>\n</svg>\n')


def bar(x, y, w, h, done, total, c):
    out = f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{h / 2}" fill="{c["track"]}"/>\n'
    if done:
        fill = max(h, round(w * done / total))  # keep the rounded cap visible
        out += (f'<rect x="{x}" y="{y}" width="{fill}" height="{h}" rx="{h / 2}" '
                f'fill="{state_color(c, done, total)}"/>\n')
    return out


def overall_svg(done, total, c):
    p = pct(done, total)
    body = (f'<text x="32" y="64" font-size="44" font-weight="700" fill="{c["text"]}">{p}%</text>\n'
            f'<text x="768" y="44" font-size="14" font-weight="600" text-anchor="end" fill="{c["text"]}">'
            f'Overall progress</text>\n'
            f'<text x="768" y="64" font-size="13" text-anchor="end" fill="{c["sub"]}">'
            f'{done} of {total} tasks done</text>\n' + bar(32, 84, 736, 14, done, total, c))
    return svg(800, 126, f"Overall progress: {p}% ({done} of {total} tasks done)", body, c)


def waves_svg(waves, c):
    rows, step = "", 44
    for i, (tag, name, done, total) in enumerate(waves):
        y = 30 + i * step
        count = f"{done} / {total} · {pct(done, total)}%" if total else "not filed yet"
        rows += (f'<text x="32" y="{y}" font-size="13" font-weight="600" fill="{c["sub"]}">{tag}</text>\n'
                 f'<text x="92" y="{y}" font-size="14" font-weight="600" fill="{c["text"]}">{name}</text>\n'
                 f'<text x="768" y="{y}" font-size="13" text-anchor="end" fill="{c["sub"]}">'
                 f'{count}</text>\n' + bar(32, y + 9, 736, 8, done, total, c))
    label = "; ".join(f"{g} {n}: {d} of {t}" for g, n, d, t in waves)
    return svg(800, 30 + len(waves) * step, f"Progress per wave: {label}", rows, c)


def section(waves, recent, repo_name):
    done, total = sum(w[2] for w in waves), sum(w[3] for w in waves)

    def pic(name, alt):
        return (f'<picture>\n  <source media="(prefers-color-scheme: dark)" srcset="docs/progress/{name}-dark.svg">\n'
                f'  <img src="docs/progress/{name}-light.svg" alt="{alt}" width="100%">\n</picture>')

    alt_waves = "; ".join(f"{g} {n} {d}/{t}" for g, n, d, t in waves)
    lines = ["## Progress", "",
             pic("overall", f"Overall progress: {pct(done, total)}%, {done} of {total} tasks done"), "",
             pic("waves", f"Progress per wave: {alt_waves}"), ""]
    if recent:
        lines += ["**Recently landed**", ""]
        lines += [f"- [#{p['number']}]({p['html_url']}) {p['title']} ({p['merged_at'][:10]})" for p in recent]
        lines.append("")
    lines += ["<sub>Generated by [`scripts/progress.py`](scripts/progress.py) and refreshed automatically. "
              f"Progress is closed issues divided by all issues in [{repo_name}](https://github.com/{repo_name}/issues), each in its `wave-N` label's row and the rest under After the waves, "
              "leaving out issues labelled `duplicate`, `invalid`, `wontfix`, `question` or `code-health` "
              "and issues closed as not planned.</sub>"]
    return "\n".join(lines)


def write(path, text):
    if not path.exists() or path.read_text(encoding="utf-8") != text:
        path.write_text(text, encoding="utf-8", newline="\n")


def main():
    tok, repo_name = token(), repo()
    waves, recent = collect(repo_name, tok)
    done, total = sum(w[2] for w in waves), sum(w[3] for w in waves)
    OUT.mkdir(parents=True, exist_ok=True)
    for mode, c in THEMES.items():
        write(OUT / f"overall-{mode}.svg", overall_svg(done, total, c))
        write(OUT / f"waves-{mode}.svg", waves_svg(waves, c))
    text = README.read_text(encoding="utf-8")
    block = f"{START}\n{section(waves, recent, repo_name)}\n{END}"
    if START in text:
        text = re.sub(re.escape(START) + r".*?" + re.escape(END), lambda _: block, text, flags=re.S)
    else:  # first run: put it after the not-approved-for-submissions warning
        m = re.search(r"> \[!WARNING\]\n(?:>.*\n)+", text)
        text = text[:m.end()] + f"\n{block}\n" + text[m.end():]
    write(README, text)
    print(f"{done}/{total} ({pct(done, total)}%)")


if __name__ == "__main__":
    main()
