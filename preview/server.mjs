import http from 'node:http';
import fs from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
const ROOT_DIR = path.resolve(__dirname, '..');
const PORT = 3000;
const HOST = '0.0.0.0';

async function collectTree(dir, base = dir) {
  const entries = await fs.readdir(dir, { withFileTypes: true });
  const results = [];
  for (const entry of entries) {
    if (
      entry.name === 'node_modules' ||
      entry.name === '.git' ||
      entry.name === 'preview' ||
      entry.name === '.gradle' ||
      entry.name === '.cxx' ||
      entry.name === 'build' ||
      entry.name === '.build-outputs' ||
      entry.name === '__pycache__'
    ) continue;
    const full = path.join(dir, entry.name);
    const rel = path.relative(base, full);
    if (entry.isDirectory()) {
      results.push(...(await collectTree(full, base)));
    } else {
      const stat = await fs.stat(full);
      results.push({ path: rel, size: stat.size });
    }
  }
  return results.sort((a, b) => a.path.localeCompare(b.path));
}

const server = http.createServer(async (req, res) => {
  const url = new URL(req.url || '/', `http://${req.headers.host || 'localhost'}`);

  if (url.pathname === '/api/health') {
    res.writeHead(200, { 'Content-Type': 'application/json; charset=utf-8' });
    res.end(JSON.stringify({ ok: true, app: 'HyperVM', port: PORT }));
    return;
  }

  if (url.pathname === '/api/files') {
    try {
      const files = await collectTree(ROOT_DIR);
      res.writeHead(200, { 'Content-Type': 'application/json; charset=utf-8' });
      res.end(JSON.stringify({ files }));
    } catch (err) {
      res.writeHead(500, { 'Content-Type': 'application/json; charset=utf-8' });
      res.end(JSON.stringify({ error: String(err) }));
    }
    return;
  }

  if (url.pathname === '/api/file') {
    const reqPath = url.searchParams.get('path') || '';
    const resolved = path.resolve(ROOT_DIR, reqPath);
    if (!resolved.startsWith(ROOT_DIR + path.sep) || reqPath.includes('..')) {
      res.writeHead(400, { 'Content-Type': 'application/json; charset=utf-8' });
      res.end(JSON.stringify({ error: 'Invalid path' }));
      return;
    }
    try {
      const content = await fs.readFile(resolved, 'utf-8');
      res.writeHead(200, { 'Content-Type': 'application/json; charset=utf-8' });
      res.end(JSON.stringify({ path: reqPath, content }));
    } catch {
      res.writeHead(404, { 'Content-Type': 'application/json; charset=utf-8' });
      res.end(JSON.stringify({ error: 'File not found' }));
    }
    return;
  }

  try {
    const html = await fs.readFile(path.join(__dirname, 'index.html'), 'utf-8');
    res.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8' });
    res.end(html);
  } catch (err) {
    res.writeHead(500, { 'Content-Type': 'text/plain; charset=utf-8' });
    res.end(`Failed to load preview UI: ${err}`);
  }
});

server.listen(PORT, HOST, () => {
  console.log(`HyperVM preview server listening on http://${HOST}:${PORT}`);
});
