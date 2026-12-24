import assert from 'node:assert/strict';
import {existsSync, readFileSync} from 'node:fs';
import path from 'node:path';
import {after, test} from 'node:test';
import {MCP} from './built.mjs';
import {startServer} from './client.mjs';

const root = path.resolve(import.meta.dirname, '../..');
const s = startServer(['--allow', path.join(root, 'examples/exponential-decay')]);
after(() => s.stop());

test('the example in the guide gives what it says', async () => {
  const guide = readFileSync(path.join(root, 'docs/mcp.md'), 'utf8');
  const [, ask] = guide.match(/It calls `plot` with\n\n```json\n([^`]+)```/), [, answer] = guide.match(/```text\n([^`]+)```/);
  const r = await s.tool('plot', JSON.parse(ask));
  assert.equal(r.text.replace(/Engine version .*/, ''), answer);
  assert.equal(r.content.length, 2);
  for (const t of (await s.request('tools/list')).result.tools) assert.ok(guide.includes(`| \`${t.name}\` |`), t.name);
});

test('the folder has the licence of everything in it', () => {
  for (const name of ['Theta-hat', 'SymEngine', 'Boost', 'cimgui', 'Dear-ImGui', 'cimplot', 'ImPlot', 'fonts-OFL', 'Emscripten', 'musl', 'libcxx-and-Apache-2.0'])
    assert.ok(existsSync(path.join(MCP, 'licences', `${name}.txt`)), name);
});
