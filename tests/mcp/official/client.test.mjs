// The server as the official client sees it. Needs npm ci in this folder; nothing else here does.
import assert from 'node:assert/strict';
import path from 'node:path';
import {test} from 'node:test';
import {Client} from '@modelcontextprotocol/client';
import {StdioClientTransport} from '@modelcontextprotocol/client/stdio';
import {MCP} from '../built.mjs';
import {confine} from '../client.mjs';

const data = path.resolve(import.meta.dirname, '../../../examples/exponential-decay');

for (const [style, versionNegotiation, revision] of [['new', {mode: 'auto'}, '2026-07-28'], ['old', undefined, '2025-11-25']])
  test(`the official client in the ${style} style`, {timeout: 20000}, async () => {
    const client = new Client({name: 'test', version: '1'}, versionNegotiation && {versionNegotiation});
    await client.connect(new StdioClientTransport({command: process.execPath, args: [...confine([data]), path.join(MCP, 'server.mjs'), '--allow', data]}));
    try {
      assert.equal(client.getNegotiatedProtocolVersion(), revision);
      assert.equal(client.getServerVersion().name, 'parameter-estimation');
      assert.match(client.getInstructions(), /warnings/);
      assert.equal((await client.listTools()).tools.length, 5);
      const call = (name, args) => client.callTool({name, arguments: args}); // checks results against outputSchema
      const help = await call('describe_format', {topic: 'model-language'});
      assert.match(help.content[0].text, /^# /);
      const args = {model: 'y = A*exp(-k*x) + B', data: [{path: 'data.csv'}], parameters: {A: {start: 1}, k: {start: 1}, B: {start: 0}}};
      assert.equal((await call('check_model', args)).structuredContent.ready, true);
      const fit = (await call('fit_model', args)).structuredContent;
      assert.equal(fit.status, 'converged');
      assert.ok(Math.abs(fit.estimates[1].value - 0.5) < 0.1);
      assert.equal((await call('predict', {...args, at: [{inputs: {x: 4}}]})).structuredContent.predictions.length, 1);
      const plot = await call('plot', args);
      assert.equal(plot.content[1].mimeType, 'image/png');
      assert.equal(plot.structuredContent.status, 'converged');
      assert.match((await call('fit_model', {...args, data: [{path: '../../README.md'}]})).content[0].text, /There is no file/);
    } finally {
      await client.close();
    }
  });
