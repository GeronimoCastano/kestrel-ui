const { app } = require('electron');
const fs = require('fs');

const out = process.argv.includes('--out') ? process.argv[process.argv.indexOf('--out') + 1] : '/tmp/electron-search.json';
app.whenReady().then(async () => {
  const result = await app.whenReady().then(() => {
    const items = Array.from({ length: 10000 }, (_, i) => `Night Drive ${i} by Artist ${i % 40}`);
    const lower = items.map((item) => item.toLowerCase());
    const samples = [];
    let hits = 0;
    for (let q = 0; q < 20; q++) {
      const start = performance.now();
      hits = lower.filter((item) => item.includes('night')).length;
      samples.push(performance.now() - start);
    }
    samples.sort((a, b) => a - b);
    return { tracks: 10000, queries: 20, hits, search_ms_p50: samples[10], search_ms_p95: samples[18] };
  });
  fs.writeFileSync(out, JSON.stringify(result, null, 2));
  app.quit();
});
