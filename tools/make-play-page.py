# SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
"""Make the "play in the browser" page from a built updater or preview page.

    python3 tools/make-play-page.py JEKYLL-HYDE-1.0.1-Updater.html play/index.html

The page keeps the browser simulator, built from the same sources as the
firmware, but drops the firmware package and every control that talks to a
device. Nothing on it can connect to, write to or update an FM-1.
"""
import json
import sys

STYLE = """<style id="jh-play">
.navigation-row,#device-sync-status,.workspace>aside,.workspace-extras,
#sim-record-state,.language-picker,a[href="#manual-panel"]{display:none!important}
.workspace{display:block!important}
.jh-intro{margin:0 0 18px;padding:12px 16px;border-left:3px solid #ff2c3a;
  background:#1b2620a0;border-radius:0 6px 6px 0;font-size:13px;line-height:1.55;color:#cfe0d6}
.jh-intro b{color:#fff}.jh-intro .j{color:#2b9fd6}.jh-intro .h{color:#ff2c3a}
.jh-intro p{margin:0 0 6px}.jh-intro p:last-child{margin:0}
.jh-intro a{color:#9fd3ff}.jh-intro button{margin:6px 0 0;font-size:12px}
</style>
"""

SCRIPT = """<script id="jh-play-setup">
(() => {
  document.title = 'Jekyll/Hyde \\u00b7 play in your browser';
  const h1 = document.querySelector('.site-header h1');
  if (h1) h1.textContent = 'Jekyll/Hyde';
  const stage = document.querySelector('.performance-stage');
  if (!stage) return;
  const intro = document.createElement('div');
  intro.className = 'jh-intro';
  intro.innerHTML =
    '<p><b><span class="j">JEKYLL</span>/<span class="h">HYDE</span></b> by Skylark Sound Design, ' +
    'running in your browser: the same firmware code as on the FM-1, with its screen and sound. ' +
    'Nothing is installed and nothing touches your FM-1.</p>' +
    '<p>Click the keys and buttons, drag or scroll the knobs, or play your computer keyboard ' +
    '(Z S X D C \\u2026 and Q 2 W 3 E \\u2026). Esc stops all sound. Chrome or Edge recommended.</p>' +
    '<p><a href="https://skylarkmusic.net/produkt/jekyll-hyde-free-twin-mono-synth-firmware-for-m-vave-fm-1/">Get Jekyll/Hyde</a>' +
    ' \\u00b7 <a href="https://skylarksounddesign.github.io/jekyll-hyde/manual/JEKYLL-HYDE-Manual.pdf">Manual (PDF)</a>' +
    ' \\u00b7 <a href="https://github.com/SkylarkSoundDesign/jekyll-hyde">Source code</a></p>';
  const midi = document.getElementById('sim-midi');
  if (midi) intro.appendChild(midi);
  stage.parentElement.insertBefore(intro, stage);
})();
</script>
"""


def main(source, target):
    page = open(source, encoding="utf-8").read()
    key = "const FM1_PACKAGE = "
    start = page.index(key) + len(key)
    package, end = json.JSONDecoder().raw_decode(page, start)
    if page[end] != ";":
        raise SystemExit("Unexpected page layout")
    if package is not None:
        page = page[:start] + "null" + page[end:]
    if "const FM1_PACKAGE = null;" not in page:
        raise SystemExit("Firmware package still present")
    # The built page leaves out </head> and </body>: append at the end,
    # after the page's own scripts have run.
    page = page.rstrip() + "\n" + STYLE + SCRIPT
    open(target, "w", encoding="utf-8").write(page)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    main(sys.argv[1], sys.argv[2])
