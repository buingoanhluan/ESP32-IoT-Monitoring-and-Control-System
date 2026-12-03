# Web Dashboard — application layer

Firebase and the web dashboard were developed by teammates, not by Bùi Ngô Anh Luân. These supplied files implement the application layer of the full team system; obtain their permission before public distribution. The Vietnamese UI and original stylesheet are retained.

- `index.html` and `style.css`: supplied interface; corrected logo path.
- `dashboard.js`: original inline module extracted from the supplied HTML. The live credentials were removed, configuration is opt-in, and obstacle display threshold was aligned from 50 to 60 cm with firmware. The old `data.js` is preserved in `legacy/` for reference only (not imported); it uses different thresholds and writes to a firmware-owned warning field.
- `firebase-config.example.js`: copy to `firebase-config.js`, replace with your own web SDK config. Never use a device database secret as a browser API key.

Run from this directory: `python -m http.server 8000`, then visit `http://localhost:8000`. The UI is offline by default; configure only an authorized private test backend. The supplied dashboard does not implement user authentication; do not weaken database rules to make it work. An authenticated client and appropriately scoped RTDB rules are required for a secure live deployment. Cloud integration has not been rerun. Never connect the published demo to the team's old database. No GitHub Pages deployment is configured.
