import assert from 'node:assert/strict';
import {test} from 'node:test';
import {crc32, inflateSync} from 'node:zlib';
import {MCP} from './built.mjs';

const {encodePng} = await import(`${MCP}/png.mjs`);

test('a small picture comes back unchanged', () => {
  const rgba = Uint8Array.from({length: 24}, (_, i) => i * 10);
  const png = encodePng(rgba, 3, 2);
  assert.deepEqual([...png.subarray(0, 8)], [137, 80, 78, 71, 13, 10, 26, 10]);
  const chunks = {};
  for (let at = 8; at < png.length;) {
    const n = png.readUInt32BE(at), type = png.toString('latin1', at + 4, at + 8);
    assert.equal(png.readUInt32BE(at + 8 + n), crc32(png.subarray(at + 4, at + 8 + n)), type);
    chunks[type] = png.subarray(at + 8, at + 8 + n);
    at += 12 + n;
  }
  assert.deepEqual(Object.keys(chunks), ['IHDR', 'IDAT', 'IEND']);
  assert.deepEqual([...chunks.IHDR], [0, 0, 0, 3, 0, 0, 0, 2, 8, 6, 0, 0, 0]);
  const rows = inflateSync(chunks.IDAT);
  assert.equal(rows.length, 2 * 13);
  for (let y = 0; y < 2; y++) {
    assert.equal(rows[13 * y], 0);
    assert.deepEqual([...rows.subarray(13 * y + 1, 13 * y + 13)], [...rgba.subarray(12 * y, 12 * y + 12)]);
  }
});
