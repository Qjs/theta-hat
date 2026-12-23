/* Model Context Protocol messages for a server that only offers tools, over standard input and
 * output. Checked on 2026-12-23 against the published schemas of the three revisions,
 * github.com/modelcontextprotocol/modelcontextprotocol, schema/<revision>/schema.ts:
 *
 * 2026-07-28  Requests stand alone: no handshake, and params._meta must hold the protocol version
 *             and the client's capabilities. Results carry resultType; server/discover and
 *             tools/list also ttlMs and cacheScope. There is no ping.
 * 2025-11-25  The client starts with initialize, then sends notifications/initialized. Results have
 * 2025-06-18  none of the fields above. ping gets an empty result, also before initialize.
 *
 * In all of them a tool that fails gives a result with isError, which the agent sees; errors are for
 * requests that make no sense. notifications/cancelled names a requestId, and that request then gets
 * no answer. */

const MODERN = '2026-07-28', LEGACY = ['2025-11-25', '2025-06-18'];
export const REVISIONS = [MODERN, ...LEGACY];
const VERSION = 'io.modelcontextprotocol/protocolVersion', CAPABILITIES = 'io.modelcontextprotocol/clientCapabilities';
const CACHE = {ttlMs: 3600000, cacheScope: 'public'};
const isObject = v => typeof v === 'object' && v !== null && !Array.isArray(v);
const isId = v => typeof v === 'string' || Number.isInteger(v);

class ProtocolError extends Error {
  constructor(code, message, data) {
    super(message);
    this.code = code;
    this.data = data;
  }
}
const invalid = message => new ProtocolError(-32602, message);
const unknown = method => new ProtocolError(-32601, `Unknown method: ${method}`);

/**
 * tools: the list to offer. call(name, args, signal) resolves to a tool result, and rejects after
 * signal is aborted. send(message) takes an object to write. info: {name, version, ...}.
 */
export function createProtocol({tools, call, send, info, instructions}) {
  const running = new Map(); // request id -> AbortController
  let initialized = false;

  async function callTool(id, params) {
    if (!tools.some(t => t.name === params.name)) throw invalid(`Unknown tool: ${params.name}`);
    const args = params.arguments ?? {};
    if (!isObject(args)) throw invalid('arguments must be an object.');
    const stop = new AbortController();
    running.set(id, stop);
    try {
      const result = await call(params.name, args, stop.signal);
      return stop.signal.aborted ? undefined : result;
    } catch (e) {
      if (stop.signal.aborted) return undefined;
      throw e;
    } finally {
      running.delete(id);
    }
  }

  async function modern(id, method, params) {
    const meta = params._meta;
    if (typeof meta[VERSION] !== 'string' || !isObject(meta[CAPABILITIES]))
      throw invalid(`Every request needs ${VERSION} and ${CAPABILITIES} in params._meta.`);
    if (meta[VERSION] !== MODERN)
      throw new ProtocolError(-32022, 'Unsupported protocol version', {supported: REVISIONS, requested: meta[VERSION]});
    const complete = result => result && {resultType: 'complete', _meta: {'io.modelcontextprotocol/serverInfo': info}, ...result};
    if (method === 'server/discover') return complete({supportedVersions: REVISIONS, capabilities: {tools: {}}, instructions, ...CACHE});
    if (method === 'tools/list') return complete({tools, ...CACHE});
    if (method === 'tools/call') return complete(await callTool(id, params));
    throw unknown(method);
  }

  async function legacy(id, method, params) {
    if (method === 'ping') return {};
    if (method === 'initialize') {
      if (typeof params.protocolVersion !== 'string') throw invalid('initialize needs a protocolVersion.');
      initialized = true;
      const protocolVersion = LEGACY.includes(params.protocolVersion) ? params.protocolVersion : LEGACY[0];
      return {protocolVersion, capabilities: {tools: {}}, serverInfo: info, instructions};
    }
    if (!initialized) throw invalid(`Send ${VERSION} and ${CAPABILITIES} in params._meta, or begin with initialize. Revisions: ${REVISIONS.join(', ')}.`);
    if (method === 'tools/list') return {tools};
    if (method === 'tools/call') return callTool(id, params);
    throw unknown(method);
  }

  function fail(id, e) {
    if (!(e instanceof ProtocolError)) {
      process.stderr.write(`Internal error: ${e?.stack ?? e}\n`);
      e = new ProtocolError(-32603, 'Internal error');
    }
    send({jsonrpc: '2.0', id, error: {code: e.code, message: e.message, ...(e.data && {data: e.data})}});
  }

  async function answer({id, method, params = {}}) {
    try {
      if (running.has(id)) throw new ProtocolError(-32600, 'This request id is still in use.');
      if (!isObject(params)) throw invalid('params must be an object.');
      const isModern = isObject(params._meta) && (VERSION in params._meta || CAPABILITIES in params._meta);
      const result = await (isModern ? modern : legacy)(id, method, params);
      if (result) send({jsonrpc: '2.0', id, result});
    } catch (e) {
      fail(id, e);
    }
  }

  return {
    /** Take one line. */
    receive(line) {
      if (!line.trim()) return;
      let m;
      try {
        m = JSON.parse(line);
      } catch {
        fail(null, new ProtocolError(-32700, 'Parse error'));
        return;
      }
      if (isObject(m) && m.jsonrpc === '2.0' && typeof m.method === 'string') {
        if (isId(m.id)) answer(m);
        else if ('id' in m) fail(null, new ProtocolError(-32600, 'A request id must be a string or a whole number.'));
        else if (m.method === 'notifications/cancelled') running.get(m.params?.requestId)?.abort();
        return;
      }
      if (isObject(m) && ('result' in m || 'error' in m)) return; // an answer: this server asks nothing
      fail(isObject(m) && isId(m.id) ? m.id : null, new ProtocolError(-32600, 'Invalid request'));
    },
    /** Report a line that was too long to keep. */
    tooLong(limit) {
      fail(null, new ProtocolError(-32600, `A message may have at most ${limit} bytes.`));
    },
    /** Stop every call without an answer. */
    close() {
      for (const stop of running.values()) stop.abort();
    },
  };
}
