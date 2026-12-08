import http from 'node:http';
import fs from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
export const ROOT_DIR = path.resolve(__dirname, '..');
export const PORT = Number(process.env.DEFAULT_APP_PORT || 3000);
export const HOST = '0.0.0.0';

const SKIP_ENTRIES = new Set([
  'node_modules',
  '.git',
  '.aistudio',
  'preview',
  '.gradle',
  '.cxx',
  'build',
  '.build-outputs',
  'dist',
  '__pycache__'
]);

export async function collectTree(dir, base = dir) {
  const entries = await fs.readdir(dir, { withFileTypes: true });
  const results = [];
  for (const entry of entries) {
    if (SKIP_ENTRIES.has(entry.name) || entry.isSymbolicLink()) continue;
    const full = path.join(dir, entry.name);
    const stat = await fs.lstat(full);
    if (stat.isSymbolicLink()) continue;
    const rel = path.relative(base, full);
    if (stat.isDirectory()) {
      results.push(...(await collectTree(full, base)));
    } else if (stat.isFile()) {
      results.push({ path: rel, size: stat.size });
    }
  }
  return results.sort((a, b) => a.path.localeCompare(b.path));
}

export async function resolveConfinedWorkspaceFile(rootDir, reqPath) {
  if (!reqPath || typeof reqPath !== 'string' || reqPath.includes('\0')) {
    return null;
  }
  const normalizedInput = reqPath.replaceAll('\\', '/');
  if (normalizedInput.startsWith('/') || normalizedInput.split('/').includes('..')) {
    return null;
  }
  const resolved = path.resolve(rootDir, normalizedInput);
  const rootPrefix = rootDir.endsWith(path.sep) ? rootDir : `${rootDir}${path.sep}`;
  if (!resolved.startsWith(rootPrefix)) {
    return null;
  }
  const lstat = await fs.lstat(resolved).catch(() => null);
  if (!lstat || lstat.isSymbolicLink() || !lstat.isFile()) {
    return null;
  }
  const realRoot = await fs.realpath(rootDir);
  const realTarget = await fs.realpath(resolved).catch(() => null);
  if (!realTarget) return null;
  const realPrefix = realRoot.endsWith(path.sep) ? realRoot : `${realRoot}${path.sep}`;
  if (!realTarget.startsWith(realPrefix)) {
    return null;
  }
  return resolved;
}

export function createPreviewServer() {
  return http.createServer(async (req, res) => {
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
      const resolved = await resolveConfinedWorkspaceFile(ROOT_DIR, reqPath);
      if (!resolved) {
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
}

if (process.argv[1] && path.resolve(process.argv[1]) === __filename) {
  const server = createPreviewServer();
  server.listen(PORT, HOST, () => {
    console.log(`HyperVM preview server listening on http://${HOST}:${PORT}`);
  });
}
