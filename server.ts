import express from 'express';
import fs from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { collectTree, resolveConfinedWorkspaceFile } from './preview/server.mjs';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
const ROOT_DIR = __dirname;
const PORT = Number(process.env.DEFAULT_APP_PORT || 3000);
const HOST = '0.0.0.0';

async function startServer() {
  const app = express();
  app.use(express.json({ limit: '4mb' }));

  app.get('/api/health', (_req, res) => {
    res.json({ ok: true, app: 'HyperVM', port: PORT });
  });

  app.get('/api/files', async (_req, res) => {
    try {
      const files = await collectTree(ROOT_DIR);
      res.json({ files });
    } catch (err) {
      res.status(500).json({ error: String(err) });
    }
  });

  app.get('/api/file', async (req, res) => {
    const reqPath = typeof req.query.path === 'string' ? req.query.path : '';
    const resolved = await resolveConfinedWorkspaceFile(ROOT_DIR, reqPath);
    if (!resolved) {
      res.status(400).json({ error: 'Invalid path' });
      return;
    }
    try {
      const content = await fs.readFile(resolved, 'utf-8');
      res.json({ path: reqPath, content });
    } catch {
      res.status(404).json({ error: 'File not found' });
    }
  });

  const isProd = process.env.NODE_ENV === 'production';
  if (!isProd) {
    const { createServer: createViteServer } = await import('vite');
    const vite = await createViteServer({
      server: { middlewareMode: true, hmr: false },
      appType: 'spa',
    });
    app.use(vite.middlewares);
  } else {
    const distDir = path.join(ROOT_DIR, 'dist');
    app.use(express.static(distDir));
    app.get('*', async (_req, res) => {
      res.sendFile(path.join(distDir, 'index.html'));
    });
  }

  app.listen(PORT, HOST, () => {
    console.log(`HyperVM React server listening on http://${HOST}:${PORT}`);
  });
}

startServer().catch((err) => {
  console.error('Failed to start HyperVM server:', err);
  process.exit(1);
});
