import assert from 'node:assert/strict';
import {test} from 'node:test';
import {MCP} from './built.mjs';

const {createProtocol} = await import(`${MCP}/protocol.mjs`);
const info = {name: 'pe', version: '1'}, tools = [{name: 'add', inputSchema: {type: 'object'}}];
const PRE = 'io.modelcontextprotocol/';
const meta = (version = '2026-07-28') => ({_meta: {[`${PRE}protocolVersion`]: version, [`${PRE}clientCapabilities`]: {}}});
const own = {_meta: {[`${PRE}serverInfo`]: info}};

function start(call = async () => ({content: [], isError: false})) {
  const sent = [];
  const p = createProtocol({tools, call, send: m => sent.push(m), info, instructions: 'Read me.'});
  return {
    p, sent,
    async say(m) {
      p.receive(typeof m === 'string' ? m : JSON.stringify(m));
      await new Promise(r => setImmediate(r));
      return sent.splice(0);
    },
    ask(method, params, id = 1) { return this.say({jsonrpc: '2.0', id, method, params}); },
  };
}
const error = (code, id = 1) => m => (assert.equal(m.length, 1), assert.equal(m[0].id, id), assert.equal(m[0].error.code, code), m[0].error);

test('new clients discover the server without a handshake', async () => {
  assert.deepEqual(await start().ask('server/discover', meta()), [{jsonrpc: '2.0', id: 1, result: {resultType: 'complete', ...own,
    supportedVersions: ['2026-07-28', '2025-11-25', '2025-06-18'], capabilities: {tools: {}}, instructions: 'Read me.', ttlMs: 3600000, cacheScope: 'public'}}]);
});

test('new clients may list or call tools at once', async () => {
  assert.deepEqual(await start().ask('tools/list', meta(), 'a'), [{jsonrpc: '2.0', id: 'a', result: {resultType: 'complete', ...own, tools, ttlMs: 3600000, cacheScope: 'public'}}]);
  const s = start(async (name, args) => ({content: [{type: 'text', text: name + args.n}], structuredContent: {n: 1}, isError: false}));
  assert.deepEqual(await s.ask('tools/call', {...meta(), name: 'add', arguments: {n: 5}}),
    [{jsonrpc: '2.0', id: 1, result: {resultType: 'complete', ...own, content: [{type: 'text', text: 'add5'}], structuredContent: {n: 1}, isError: false}}]);
});

test('new requests must say their version and capabilities', async () => {
  const s = start();
  for (const params of [undefined, {}, {_meta: {}}, {_meta: {[`${PRE}protocolVersion`]: '2026-07-28'}}, {_meta: {[`${PRE}clientCapabilities`]: {}}}, {_meta: 3}])
    error(-32602)(await s.ask('tools/list', params));
  assert.deepEqual(error(-32022)(await s.ask('tools/list', meta('1900-01-01'))).data, {supported: ['2026-07-28', '2025-11-25', '2025-06-18'], requested: '1900-01-01'});
  error(-32601)(await s.ask('ping', meta()));
});

test('older clients shake hands first', async () => {
  for (const [asked, given] of [['2025-11-25', '2025-11-25'], ['2025-06-18', '2025-06-18'], ['2024-11-05', '2025-11-25'], ['2099-01-01', '2025-11-25']]) {
    const s = start();
    assert.deepEqual(await s.ask('ping'), [{jsonrpc: '2.0', id: 1, result: {}}]);
    assert.deepEqual(await s.ask('initialize', {protocolVersion: asked, capabilities: {}, clientInfo: {name: 'c', version: '1'}}),
      [{jsonrpc: '2.0', id: 1, result: {protocolVersion: given, capabilities: {tools: {}}, serverInfo: info, instructions: 'Read me.'}}]);
    assert.deepEqual(await s.say({jsonrpc: '2.0', method: 'notifications/initialized'}), []);
    assert.deepEqual(await s.ask('tools/list'), [{jsonrpc: '2.0', id: 1, result: {tools}}]);
    assert.deepEqual(await s.ask('tools/call', {name: 'add'}), [{jsonrpc: '2.0', id: 1, result: {content: [], isError: false}}]);
    error(-32601)(await s.ask('resources/list'));
  }
  error(-32602)(await start().ask('initialize', {}));
});

test('malformed messages get the right errors', async () => {
  const s = start();
  error(-32700, null)(await s.say('{'));
  for (const m of [[], [{jsonrpc: '2.0', id: 1, method: 'ping'}], 3, null, {id: 1, method: 'ping'}]) error(-32600, m?.id ?? null)(await s.say(m));
  error(-32600, null)(await s.say({jsonrpc: '2.0', id: null, method: 'ping'}));
  error(-32600, null)(await s.say({jsonrpc: '2.0', id: {}, method: 'ping'}));
  error(-32600)(await s.say({jsonrpc: '2.0', id: 1}));
  error(-32602)(await s.say({jsonrpc: '2.0', id: 1, method: 'ping', params: 5}));
  error(-32601)(await s.ask('nothing', meta()));
  assert.match(error(-32602)(await s.ask('tools/call', {...meta(), name: 'sub'})).message, /Unknown tool: sub/);
  error(-32602)(await s.ask('tools/call', {...meta(), name: 'add', arguments: [1]}));
  error(-32602)(await s.ask('tools/call', {...meta(), name: 'toString'}));
  assert.deepEqual(await s.say('  '), []);
});

test('notifications and answers are never answered', async () => {
  const s = start();
  for (const m of [{jsonrpc: '2.0', method: 'nothing'}, {jsonrpc: '2.0', method: 'tools/list'}, {jsonrpc: '2.0', id: 4, result: {}},
    {jsonrpc: '2.0', method: 'notifications/cancelled', params: {requestId: 99}}, {jsonrpc: '2.0', method: 'notifications/cancelled'}])
    assert.deepEqual(await s.say(m), []);
});

test('a cancelled call is stopped and not answered', async () => {
  const signals = [];
  const s = start((name, args, signal) => new Promise((ok, no) => { signals.push(signal); signal.onabort = () => no(new Error('stopped')); args.quick && ok({content: []}); }));
  await s.ask('tools/call', {...meta(), name: 'add'}, 7);
  await s.ask('tools/call', {...meta(), name: 'add'}, '7');
  error(-32600, 7)(await s.ask('tools/call', {...meta(), name: 'add'}, 7)); // still in use
  assert.deepEqual(await s.say({jsonrpc: '2.0', method: 'notifications/cancelled', params: {requestId: 7}}), []);
  assert.deepEqual(signals.map(x => x.aborted), [true, false]);
  assert.equal((await s.ask('tools/call', {...meta(), name: 'add', arguments: {quick: true}}, 7)).length, 1);
  s.p.close();
  assert.ok(signals[1].aborted);
});

test('a fault in the server is an error without its details', async () => {
  const s = start(async () => { throw new Error('/home/someone/secret'); });
  assert.ok(!JSON.stringify(error(-32603)(await s.ask('tools/call', {...meta(), name: 'add'}))).includes('secret'));
});
