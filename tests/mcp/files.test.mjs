import assert from 'node:assert/strict';
import {execFileSync} from 'node:child_process';
import {mkdirSync, mkdtempSync, rmSync, symlinkSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import path from 'node:path';
import {after, before, test} from 'node:test';
import {MCP} from './built.mjs';

const {allowFolders, readAllowed, Refused} = await import(`${MCP}/files.mjs`);
let root, data, folders;
const inside = (...p) => path.join(data, ...p);

before(async () => {
  root = mkdtempSync(path.join(tmpdir(), 'pe-files-'));
  data = path.join(root, 'data');
  mkdirSync(inside('sub'), {recursive: true});
  mkdirSync(path.join(root, 'data-private'));
  writeFileSync(inside('a.csv'), 'x,y\n1,2\n');
  writeFileSync(inside('sub', 'b.csv'), 'b');
  writeFileSync(path.join(root, 'secret.csv'), 'secret');
  writeFileSync(path.join(root, 'data-private', 'c.csv'), 'secret');
  writeFileSync(inside('big.csv'), Buffer.alloc(8 * 1024 * 1024 + 1));
  writeFileSync(inside('full.csv'), Buffer.alloc(8 * 1024 * 1024));
  symlinkSync(path.join(root, 'secret.csv'), inside('out.csv'));
  symlinkSync(root, inside('up'));
  symlinkSync(inside('a.csv'), inside('link.csv'));
  if (process.platform !== 'win32') execFileSync('mkfifo', [inside('pipe')]);
  folders = await allowFolders([data]);
});
after(() => rmSync(root, {recursive: true, force: true}));

const refuse = async (p, pattern = /There is no file/, list = folders) =>
  assert.rejects(readAllowed(p, list), e => e instanceof Refused && (assert.match(e.message, pattern), true), p);

test('reads files in allowed folders', async () => {
  const f = await readAllowed(inside('a.csv'), folders);
  assert.equal(f.name, 'a.csv');
  assert.equal(Buffer.from(f.bytes).toString(), 'x,y\n1,2\n');
  for (const p of ['a.csv', 'sub/b.csv', 'link.csv', './sub/../a.csv', inside('sub', 'b.csv'), 'full.csv'])
    assert.ok((await readAllowed(p, folders)).bytes.length > 0, p);
});

test('refuses everything outside', async () => {
  for (const p of ['../secret.csv', path.join(root, 'secret.csv'), path.join(root, 'data-private', 'c.csv'), '../data-private/c.csv',
    'out.csv', 'up/secret.csv', '/etc/passwd', '/dev/zero', 'sub/../../secret.csv', 'a.csv\0.txt', '']) await refuse(p);
});

test('a refusal does not tell whether a file outside exists', async () => {
  const say = async p => readAllowed(p, folders).then(() => assert.fail(p), e => e.message.replace(p, 'FILE'));
  assert.equal(await say('../secret.csv'), await say('../nothing.csv'));
  assert.equal(await say('up/secret.csv'), await say('up/nothing.csv'));
  assert.equal(await say('missing.csv'), await say('../nothing.csv'));
});

test('refuses what is not an ordinary file, without waiting', {timeout: 1000}, async () => {
  await refuse('sub', /not an ordinary file/);
  if (process.platform !== 'win32') await refuse('pipe', /not an ordinary file/);
});

test('refuses files that are too large', async () => refuse('big.csv', /larger than 8 MB/));

test('reads nothing without --allow', async () => refuse(inside('a.csv'), /--allow/, []));

test('refuses to start with a folder that is not one', async () => {
  await assert.rejects(allowFolders([inside('a.csv')]), /not a folder/);
  await assert.rejects(allowFolders([inside('nowhere')]), /not a folder/);
});

test('a folder given through a link works', async () => {
  symlinkSync(data, path.join(root, 'alias'));
  const list = await allowFolders([path.join(root, 'alias')]);
  assert.ok(await readAllowed(path.join(root, 'alias', 'a.csv'), list));
  assert.ok(await readAllowed(inside('a.csv'), list));
});
