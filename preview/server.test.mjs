import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import { createPreviewServer, resolveConfinedWorkspaceFile, collectTree } from './server.mjs';

test('resolveConfinedWorkspaceFile blocks traversal and symlinks', async () => {
  const tmp = await fs.mkdtemp(path.join(os.tmpdir(), 'hypervm-preview-test-'));
  try {
    const insideFile = path.join(tmp, 'hello.txt');
    const outsideFile = path.join(os.tmpdir(), `outside-${Date.now()}.txt`);
    await fs.writeFile(insideFile, 'ok');
    await fs.writeFile(outsideFile, 'secret');
    await fs.symlink(outsideFile, path.join(tmp, 'escape-link.txt'));

    assert.equal(await resolveConfinedWorkspaceFile(tmp, 'hello.txt'), insideFile);
    assert.equal(await resolveConfinedWorkspaceFile(tmp, '../etc/passwd'), null);
    assert.equal(await resolveConfinedWorkspaceFile(tmp, '/etc/passwd'), null);
    assert.equal(await resolveConfinedWorkspaceFile(tmp, 'escape-link.txt'), null);
    assert.equal(await resolveConfinedWorkspaceFile(tmp, 'foo\0bar'), null);

    const listed = await collectTree(tmp);
    assert.deepEqual(listed.map((f) => f.path), ['hello.txt']);
    await fs.rm(outsideFile, { force: true });
  } finally {
    await fs.rm(tmp, { recursive: true, force: true });
  }
});

test('preview HTTP server serves /api/health, /api/files and blocks /api/file traversal', async () => {
  const server = createPreviewServer();
  await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
  const address = server.address();
  const baseUrl = `http://127.0.0.1:${address.port}`;
  try {
    const healthRes = await fetch(`${baseUrl}/api/health`);
    assert.equal(healthRes.status, 200);
    const healthJson = await healthRes.json();
    assert.equal(healthJson.ok, true);
    assert.equal(healthJson.app, 'HyperVM');

    const filesRes = await fetch(`${baseUrl}/api/files`);
    assert.equal(filesRes.status, 200);
    const filesJson = await filesRes.json();
    assert.ok(Array.isArray(filesJson.files) && filesJson.files.length > 0);

    const badRes = await fetch(`${baseUrl}/api/file?path=../../etc/passwd`);
    assert.equal(badRes.status, 400);

    const goodRes = await fetch(`${baseUrl}/api/file?path=README.md`);
    assert.equal(goodRes.status, 200);
    const goodJson = await goodRes.json();
    assert.ok(typeof goodJson.content === 'string' && goodJson.content.length > 0);
  } finally {
    await new Promise((resolve) => server.close(resolve));
  }
});
