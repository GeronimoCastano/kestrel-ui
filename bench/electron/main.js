const { app, BrowserWindow } = require('electron');
if (process.platform === 'darwin' && app.dock) app.dock.hide();

const fs = require('fs');
const path = require('path');

const args = process.argv.slice(2);
function arg(name, fallback) {
  const index = args.indexOf(name);
  return index >= 0 ? args[index + 1] : fallback;
}

const page = arg('--page', path.join(__dirname, '..', '..', 'tests', 'web-corpus', 'landing', 'index.html'));
const out = arg('--out', '/tmp/electron-result.json');
const ready = arg('--ready', '');
const hold = Number(arg('--hold', '5000'));
const width = Number(arg('--width', '1280'));
const height = Number(arg('--height', '800'));
const start = Date.now();

app.commandLine.appendSwitch('disable-http-cache');
app.commandLine.appendSwitch('force-device-scale-factor', '1');
// A window behind other apps counts as occluded. Keep it rendering, as the
// native window keeps presenting when covered.
app.commandLine.appendSwitch('disable-backgrounding-occluded-windows');

app.whenReady().then(async () => {
  const window = new BrowserWindow({
    width,
    height,
    // Created hidden and shown below without focus, so a run never takes the
    // keyboard from the person at the machine. The desktop type keeps the
    // window behind other apps' windows, as the native background window is.
    type: 'desktop',
    show: false,
    backgroundColor: '#0f1218',
    webPreferences: { backgroundThrottling: false, contextIsolation: true },
  });
  await window.loadFile(page);
  // Shown, like the native window, so both sides pay for a presented surface.
  // showInactive leaves focus where it is.
  window.showInactive();
  await window.webContents.executeJavaScript(`(async () => {
    await document.fonts.ready;
    await new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)));
  })()`);
  const coldStart = Date.now() - start;
  if (ready) fs.writeFileSync(ready, "ready\n");
  let rss = 0;
  try {
    const metrics = app.getAppMetrics();
    rss = metrics.reduce((sum, metric) => sum + (metric.memory?.workingSetSize || 0), 0);
  } catch (error) {
    rss = 0;
  }
  const result = {
    page,
    cold_start_ms: coldStart,
    rss_kb: rss,
    width,
    height,
    electron: process.versions.electron,
    chrome: process.versions.chrome,
  };
  fs.writeFileSync(out, JSON.stringify(result, null, 2));
  setTimeout(() => app.quit(), Math.max(0, hold));
});
