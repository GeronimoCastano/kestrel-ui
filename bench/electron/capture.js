const { app, BrowserWindow } = require('electron');
if (process.platform === 'darwin' && app.dock) app.dock.hide();

const fs = require('fs');
const path = require('path');
const args = process.argv.slice(2);
const get = (name, fallback) => { const i = args.indexOf(name); return i >= 0 ? args[i + 1] : fallback; };
const page = get('--page');
const out = get('--out', '/tmp/capture.png');
const width = Number(get('--width', '1280'));
const height = Number(get('--height', '900'));
const dpr = Number(get('--dpr', '1'));
const full = args.includes('--full');
app.commandLine.appendSwitch('force-device-scale-factor', String(dpr));
app.commandLine.appendSwitch('force-color-profile', 'srgb');
app.commandLine.appendSwitch('disable-lcd-text');
app.whenReady().then(async () => {
  const win = new BrowserWindow({ width, height, useContentSize: true, show: false, enableLargerThanScreen: true, backgroundColor: '#07080c', webPreferences: { backgroundThrottling: false, webSecurity: false } });
  win.setContentSize(width, height);
  await win.loadFile(path.resolve(page));
  await win.webContents.insertCSS('::-webkit-scrollbar{width:0!important;height:0!important}');
  await win.webContents.executeJavaScript(`(async () => {
    await document.fonts.ready;
    await new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)));
  })()`);
  const viewport = await win.webContents.executeJavaScript(`({width: innerWidth, height: innerHeight, devicePixelRatio})`);
  if (viewport.width !== width || viewport.height !== height) {
    throw new Error(`CSS viewport ${viewport.width}x${viewport.height} differs from ${width}x${height}`);
  }
  const probe = get('--probe');
  if (probe) {
    // --probe-all records every element under body, each addressed by a path
    // selector, for a hand-written page that has no converter map. Without it
    // the probe lists only the nodes of --map.
    const probeAll = args.includes('--probe-all') && !get('--map');
    const mapping = get('--map') ? JSON.parse(fs.readFileSync(get('--map'), 'utf8')) : [];
    const rects = await win.webContents.executeJavaScript(`(() => {
      const mapping = ${JSON.stringify(mapping)};
      const pathOf = (el) => {
        const parts = [];
        for (let node = el; node && node !== document.body; node = node.parentElement) {
          const index = Array.prototype.indexOf.call(node.parentElement.children, node) + 1;
          parts.unshift(node.tagName.toLowerCase() + ':nth-child(' + index + ')');
        }
        return 'body > ' + parts.join(' > ');
      };
      const items = ${probeAll} ? Array.from(document.querySelectorAll('body *')).map((el, i) => ({
        key: el.tagName.toLowerCase() + '-' + (i + 1), tag: el.tagName.toLowerCase(), selector: pathOf(el)})) : mapping;
      const canvas = document.createElement('canvas');
      const context = canvas.getContext('2d');
      const nodes = items.map(item => {
        const el = document.querySelector(item.selector);
        if (!el) return {...item, missing: true};
        const r = el.getBoundingClientRect();
        const style = getComputedStyle(el);
        context.font = style.fontStyle + ' ' + style.fontWeight + ' ' + style.fontSize + ' ' + style.fontFamily;
        return {...item, frame: [r.x, r.y, r.width, r.height],
          display: style.display, font: context.font, lineHeight: style.lineHeight,
          textWidth: context.measureText(el.textContent.trim()).width};
      });
      const textRects = [];
      const walker = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
      const range = document.createRange();
      while (walker.nextNode()) {
        const node = walker.currentNode;
        if (!node.textContent.trim()) continue;
        const parent = node.parentElement;
        if (!parent) continue;
        const style = getComputedStyle(parent);
        if (style.display === 'none' || style.visibility === 'hidden' || parent.closest('[hidden]')) continue;
        range.selectNodeContents(node);
        for (const rect of range.getClientRects()) {
          if (rect.width > 0 && rect.height > 0)
            textRects.push([rect.x, rect.y, rect.width, rect.height]);
        }
      }
      return {nodes, textRects, font: getComputedStyle(document.body).fontFamily,
        fontsLoaded: document.fonts.status === 'loaded'};
    })()`);
    rects.capture = viewport;
    fs.writeFileSync(probe, JSON.stringify(rects, null, 2));
  }
  const hoverSelector = get('--hover-selector');
  if (hoverSelector) {
    const frame = await win.webContents.executeJavaScript(`(() => {
      const el = document.querySelector(${JSON.stringify(hoverSelector)});
      if (!el) return null;
      const r = el.getBoundingClientRect();
      return [r.x + r.width / 2, r.y + r.height / 2];
    })()`);
    if (frame) {
      win.webContents.sendInputEvent({ type: 'mouseMove', x: Math.round(frame[0]), y: Math.round(frame[1]) });
      await new Promise(resolve => setTimeout(resolve, Number(get('--hover-wait', '400'))));
    }
  }
  const probeAfter = get('--probe-after');
  if (probeAfter) {
    const mapping = get('--map-after') ? JSON.parse(fs.readFileSync(get('--map-after'), 'utf8')) : [];
    const rects = await win.webContents.executeJavaScript(`(() => {
      const mapping = ${JSON.stringify(mapping)};
      const nodes = mapping.map(item => {
        const el = document.querySelector(item.selector);
        if (!el) return {...item, missing: true};
        const r = el.getBoundingClientRect();
        return {...item, frame: [r.x, r.y, r.width, r.height], hovered: el.matches(':hover'), focused: document.activeElement === el, focusVisible: el.matches(':focus'), card: document.querySelector('.card')?.matches(':hover')};
      });
      return {nodes};
    })()`);
    fs.writeFileSync(probeAfter, JSON.stringify(rects, null, 2));
  }
  const pressSelector = get('--press-selector');
  if (pressSelector) {
    const frame = await win.webContents.executeJavaScript(`(() => {
      const el = document.querySelector(${JSON.stringify(pressSelector)});
      if (!el) return null;
      const r = el.getBoundingClientRect();
      return [r.x + r.width / 2, r.y + r.height / 2];
    })()`);
    if (frame) {
      win.webContents.sendInputEvent({ type: 'mouseMove', x: Math.round(frame[0]), y: Math.round(frame[1]) });
      win.webContents.sendInputEvent({ type: 'mouseDown', x: Math.round(frame[0]), y: Math.round(frame[1]), button: 'left', clickCount: 1 });
      await new Promise(resolve => setTimeout(resolve, Number(get('--hover-wait', '400'))));
    }
  }
  const focusSelector = get('--focus-selector');
  if (focusSelector) {
    win.focus();
    win.webContents.focus();
    await win.webContents.executeJavaScript(`(() => { const el = document.querySelector(${JSON.stringify(focusSelector)}); if (el) el.focus(); })()`);
    const pressFocusSelector = get('--press-selector');
    if (pressFocusSelector) {
      const point = await win.webContents.executeJavaScript(`(() => { const el = document.querySelector(${JSON.stringify(pressFocusSelector)}); if (!el) return null; const r = el.getBoundingClientRect(); return [Math.round(r.x + r.width / 2), Math.round(r.y + r.height / 2)]; })()`);
      if (point) win.webContents.sendInputEvent({ type: 'mouseMove', x: point[0], y: point[1] });
    }
    await new Promise(resolve => setTimeout(resolve, 150));
  }
  const animationTime = get('--animation-time');
  if (animationTime !== null) {
    await win.webContents.executeJavaScript(`(() => { const ms = Number(${JSON.stringify(animationTime)}); document.getAnimations().forEach(a => { try { a.pause(); a.currentTime = ms; } catch (e) {} }); })()`);
    await new Promise(resolve => setTimeout(resolve, 80));
  }
  const domOut = get('--dom-out');
  if (domOut) {
    const html = await win.webContents.executeJavaScript(`(() => { document.querySelectorAll('svg.icons, .icon-library').forEach(el => { el.style.display = 'none'; }); return document.documentElement.outerHTML; })()`);
    fs.writeFileSync(domOut, html);
  }
  const rectsOut = get('--rects-out');
  if (rectsOut) {
    // Element frames in document order, starting at body, so entry i matches
    // the converter key tag-(i+1) in the native tree.
    const rects = await win.webContents.executeJavaScript(`Array.from(document.querySelectorAll('body, body *')).map(el => {
      const r = el.getBoundingClientRect();
      return {tag: el.tagName.toLowerCase(), cls: el.getAttribute('class') || '', frame: [r.x, r.y, r.width, r.height]};
    })`);
    fs.writeFileSync(rectsOut, JSON.stringify(rects));
  }
  const textBoxes = get('--text-boxes');
  if (textBoxes) {
    const boxes = await win.webContents.executeJavaScript(`(() => {
      const out = [];
      const walker = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
      while (walker.nextNode()) {
        const node = walker.currentNode;
        if (!node.nodeValue || !node.nodeValue.trim()) continue;
        const parent = node.parentElement;
        if (!parent) continue;
        const style = getComputedStyle(parent);
        if (style.display === 'none' || style.visibility === 'hidden' || Number(style.opacity) === 0) continue;
        const range = document.createRange();
        range.selectNodeContents(node);
        for (const r of range.getClientRects()) {
          if (r.width > 0 && r.height > 0) out.push([r.x, r.y, r.width, r.height]);
        }
      }
      return out;
    })()`);
    fs.writeFileSync(textBoxes, JSON.stringify(boxes));
  }
  const image = await win.webContents.capturePage();
  const size = image.getSize();
  if (Math.abs(size.width / width - size.height / height) > 0.001 ||
      Math.abs(size.width / width - viewport.devicePixelRatio) > 0.001) {
    throw new Error(`unexpected raw capture ${size.width}x${size.height} at DPR ${viewport.devicePixelRatio}`);
  }
  // Normalize a verified Retina representation to the requested 1x artifact.
  const normalized = full || size.width === width ? image : image.resize({width, height, quality: 'best'});
  fs.writeFileSync(out, normalized.toPNG());
  app.quit();
}).catch(error => { console.error(error); app.exit(1); });
