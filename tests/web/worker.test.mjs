// The built worker, run as it is in a browser: does it give the same numbers as the same code elsewhere?
import assert from 'node:assert/strict';
import {execFileSync} from 'node:child_process';
import {mkdtempSync, readFileSync, rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import path from 'node:path';
import {after, before, test} from 'node:test';
import {Worker} from 'node:worker_threads';

const dir = process.env.PE_WEB_DIR, maker = process.env.PE_MAKE_JOB;
let folder, job, want;
before(() => {
  folder = mkdtempSync(path.join(tmpdir(), 'theta-hat-'));
  execFileSync(process.execPath, [maker, path.join(folder, 'job')]);
  const all = readFileSync(path.join(folder, 'job')), n = all.readUInt32LE(0);
  job = new Uint8Array(all.subarray(4, 4 + n));
  want = all.subarray(4 + n);
});
after(() => rmSync(folder, {recursive: true}));

// What a browser's worker has and a thread of Node does not.
const browser = `
  const {parentPort, workerData} = require('node:worker_threads'), fs = require('node:fs'), {pathToFileURL, fileURLToPath} = require('node:url');
  globalThis.self = globalThis;
  globalThis.WorkerGlobalScope = function () {};
  globalThis.location = {href: pathToFileURL(workerData).href};
  globalThis.fetch = async url => {
    try { return new Response(fs.readFileSync(fileURLToPath(new URL(url, location.href))), {headers: {'Content-Type': 'application/wasm'}}); }
    catch { return new Response('', {status: 404}); }
  };
  globalThis.postMessage = (m, list) => parentPort.postMessage(m, list);
  parentPort.on('message', data => self.onmessage({data}));
  console.error = () => {};
  require('node:vm').runInThisContext(fs.readFileSync(workerData, 'utf8'), {filename: workerData});`;
function start(t, file = path.join(dir, 'theta-hat-worker.js')) {
  const w = new Worker(browser, {eval: true, workerData: file, stderr: true}), waiting = [];
  t.after(() => w.terminate());
  w.on('message', m => waiting.shift()(m));
  return {send: m => w.postMessage(m), answer: () => new Promise(ok => waiting.push(ok))};
}

test('ranges in any order give the same bytes', async t => {
  const w = [start(t), start(t)], got = Buffer.alloc(want.length);
  w.forEach(one => one.send({job, id: 3}));
  const ranges = [[30, 10], [0, 7], [12, 18], [7, 5]];
  const answers = ranges.map(([from, n], i) => {
    const a = w[i % 2].answer();
    w[i % 2].send({from, n});
    return a;
  });
  for (const m of await Promise.all(answers)) {
    assert.equal(m.id, 3);
    assert.equal(m.results.length, m.n * 24);
    got.set(m.results, m.from * 24);
  }
  assert.ok(got.equals(want));
});

test('says so when it cannot work', async t => {
  const w = start(t);
  let a = w.answer();
  w.send({job: job.subarray(1), id: 1});
  assert.deepEqual(await a, {failed: true});
  a = w.answer();
  w.send({from: 0, n: 1}); // no job
  assert.deepEqual(await a, {failed: true});
});
