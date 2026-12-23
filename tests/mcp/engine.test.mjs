import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
import {MCP} from './built.mjs';

const {runTool} = await import(`${MCP}/run.mjs`);
const line = {name: 'line.csv', bytes: Buffer.from('x,y\n1,3\n2,5\n3,7\n4,9\n')};
const args = {model: 'y = a*x + b', parameters: {a: {start: 1}, b: {start: 0}}};

test('fits a line', async () => {
  const {result} = await runTool('fit_model', args, [line]);
  assert.equal(result.status, 'converged');
  assert.ok(Math.abs(result.estimates[0].value - 2) < 1e-8);
  assert.ok(Math.abs(result.estimates[1].value - 1) < 1e-8);
  assert.equal(result.data.rows, 4);
});

test('passes on bounds, points, options and pictures', async () => {
  let r = await runTool('fit_model', {...args, parameters: {a: {start: 1, lower: 0, upper: 1.5}, b: {start: 0}}, level: 0.9}, [line]);
  assert.equal(r.result.estimates[0].value, 1.5);
  assert.equal(r.result.level, 0.9);
  r = await runTool('predict', {...args, at: [{inputs: {x: 10}}]}, [line]);
  assert.ok(Math.abs(r.result.predictions[0].equations[0].value - 21) < 1e-8);
  r = await runTool('plot', {...args, width: 300, height: 200}, [line]);
  assert.equal(r.png.readUInt32BE(16), 300);
  assert.equal(r.png.readUInt32BE(20), 200);
  r = await runTool('check_model', {model: 'y = a*x', data_options: {separator: 'semicolon', decimal_comma: true}},
    [{name: 'c.csv', bytes: Buffer.from('x;y\n1,5;3\n')}]);
  assert.equal(r.result.data.columns[0].maximum, 1.5);
  r = await runTool('describe_format', {topic: 'data-format'}, []);
  assert.equal(r.text, readFileSync(new URL('../../help/data-format.md', import.meta.url), 'utf8'));
});

test('text of any kind reaches the engine whole', async () => {
  const {result} = await runTool('check_model', {model: '# µ and 🙂\ny = a*x'}, [line]);
  assert.equal(result.model, '# µ and 🙂\ny = a*x');
  assert.equal((await runTool('check_model', {model: '#'.repeat(3e6)}, [line])).result.ok, false);
});

test('the module can reach neither files nor the network', () => {
  const names = WebAssembly.Module.imports(new WebAssembly.Module(readFileSync(`${MCP}/pe-engine.wasm`))).map(i => i.name);
  const glue = readFileSync(`${MCP}/pe-engine.mjs`, 'utf8');
  for (const word of ['syscall', 'path_open', 'fd_read', 'sock', 'fetch', 'poll'])
    assert.deepEqual(names.filter(n => n.includes(word)), [], word);
  assert.ok(!glue.includes('XMLHttpRequest'));
});
