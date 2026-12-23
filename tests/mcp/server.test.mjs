import assert from 'node:assert/strict';
import {spawnSync} from 'node:child_process';
import path from 'node:path';
import {test} from 'node:test';
import {MCP} from './built.mjs';
import {startServer} from './client.mjs';

// A hundred fits, each of many parameters to many rows: far longer than any limit used here.
const runs = 20, rows = Array.from({length: 9000}, (_, i) => `r${i % runs},${i % 97},${Math.sin(i) + i % 13}`).join('\n');
const slow = {model: 'y = a*exp(-k*x) + b*sin(c*x) + d*cos(f*x) + g\nper_run a\nper_run b', data: [{csv: `run,x,y\n${rows}\n`}], starts: 100,
  parameters: Object.fromEntries([...'abcdfgk'].map(p => [p, {start: 0.5, lower: 0.01, upper: 5}]))};
const quick = {model: 'y = a*x', data: [{csv: 'x,y\n1,2\n2,4.1\n'}], parameters: {a: {start: 1}}};
const pause = ms => new Promise(r => setTimeout(r, ms));

test('a call over the time limit is stopped, and the next one works', {timeout: 20000}, async () => {
  const s = startServer(['--timeout', '1']);
  const begin = Date.now(), r = await s.tool('fit_model', slow);
  assert.ok(Date.now() - begin < 3000);
  assert.equal(r.isError, true);
  assert.match(r.text, /longer than 1 s.*--timeout/);
  assert.match((await s.tool('fit_model', quick)).text, /^Converged/);
  assert.equal(await s.stop(), 0);
});

test('a cancelled call stops and is not answered', {timeout: 20000}, async () => {
  const s = startServer();
  const {id} = s.request('tools/call', {name: 'fit_model', arguments: slow});
  await pause(500);
  s.write({jsonrpc: '2.0', method: 'notifications/cancelled', params: {requestId: id}});
  assert.match((await s.tool('fit_model', quick)).text, /^Converged/);
  await pause(200);
  assert.ok(!s.messages.some(m => m.id === id));
  assert.equal(await s.stop(), 0);
});

test('too many calls at once are refused, and waiting ones run', {timeout: 30000}, async () => {
  const s = startServer(['--timeout', '2']);
  const busy = [s.tool('fit_model', slow), s.tool('fit_model', slow)];
  const waiting = Array.from({length: 16}, () => s.tool('fit_model', quick));
  const refused = await s.tool('fit_model', quick);
  assert.equal(refused.isError, true);
  assert.match(refused.text, /busy/);
  for (const r of await Promise.all(busy)) assert.match(r.text, /longer than/);
  for (const r of await Promise.all(waiting)) assert.match(r.text, /^Converged/);
  assert.equal(await s.stop(), 0);
});

test('the end of input ends the server, also during a call', {timeout: 5000}, async () => {
  for (const during of [false, true]) {
    const s = startServer();
    await s.request('server/discover');
    if (during) { s.request('tools/call', {name: 'fit_model', arguments: slow}); await pause(500); }
    const begin = Date.now();
    assert.equal(await s.stop(), 0);
    assert.ok(Date.now() - begin < 1000);
  }
});

test('a message that is too long is refused and forgotten', {timeout: 20000}, async () => {
  const s = startServer(), part = 'x'.repeat(1 << 20), reply = s.answer(null);
  for (let i = 0; i < 70; i++) if (!s.write(part)) await new Promise(r => s.child.stdin.once('drain', r));
  s.write('\n');
  assert.equal((await reply).error.code, -32600);
  assert.match((await s.tool('fit_model', quick)).text, /^Converged/);
  await s.stop();
});

test('letters split between two pieces of input stay whole', async () => {
  const s = startServer(), reply = s.answer('é');
  const line = Buffer.from(`${JSON.stringify({jsonrpc: '2.0', id: 'é', method: 'ping'})}\r\n`), at = line.indexOf(0xc3) + 1;
  s.child.stdin.write(line.subarray(0, at));
  await pause(50);
  s.child.stdin.write(line.subarray(at));
  assert.deepEqual((await reply).result, {});
  await s.stop();
});

test('nothing but messages on standard output, and no data in the log', async () => {
  const s = startServer();
  await s.tool('fit_model', {...quick, data: [{csv: 'x,y\n1,SECRET\n'}]});
  await s.stop();
  assert.ok(!s.log.includes('SECRET'));
  assert.equal(s.messages.length, 1);
});

test('the command line', () => {
  const run = (...args) => spawnSync(process.execPath, [path.join(MCP, 'server.mjs'), ...args], {input: '', encoding: 'utf8'});
  for (const [args, pattern] of [[['--allow', '/no/such'], /not a folder/], [['--allow'], /--allow/], [['--timeout', '0'], /1 to 600/],
    [['--timeout', '601'], /1 to 600/], [['--other'], /--other/], [['stray'], /stray/]]) {
    const r = run(...args);
    assert.equal(r.status, 2, args.join(' '));
    assert.match(r.stderr, pattern);
    assert.equal(r.stdout, '');
  }
  const help = run('--help');
  assert.equal(help.status, 0);
  assert.match(help.stderr, /--allow FOLDER/);
});
