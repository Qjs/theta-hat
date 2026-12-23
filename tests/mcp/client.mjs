// The built server as a child process, and a client that speaks the new protocol to it.
import {spawn} from 'node:child_process';
import path from 'node:path';
import {MCP} from './built.mjs';

const META = {_meta: {'io.modelcontextprotocol/protocolVersion': '2026-07-28', 'io.modelcontextprotocol/clientCapabilities': {}}};

/** Node options that let the server read its own folder and these, start threads, and nothing else. */
export const confine = folders => ['--permission', '--allow-worker', ...[MCP, ...folders].map(f => `--allow-fs-read=${f}`)];

export function startServer(args = [], nodeArgs = []) {
  const child = spawn(process.execPath, [...nodeArgs, path.join(MCP, 'server.mjs'), ...args], {stdio: ['pipe', 'pipe', 'pipe']});
  const waits = new Map(), messages = [];
  let id = 0, text = '', log = '';
  child.stderr.on('data', d => { log += d; });
  child.stdout.setEncoding('utf8').on('data', d => {
    text += d;
    const lines = text.split('\n');
    text = lines.pop();
    for (const line of lines) {
      const m = JSON.parse(line); // throws on anything that is not a message
      messages.push(m);
      waits.get(m.id)?.(m);
      waits.delete(m.id);
    }
  });
  const exited = new Promise(ok => child.on('close', code => ok(code)));
  const s = {
    child, messages, exited,
    get log() { return log; },
    write: m => child.stdin.write(typeof m === 'string' ? m : `${JSON.stringify(m)}\n`),
    answer: n => new Promise(ok => waits.set(n, ok)),
    request(method, params = {}) {
      const n = ++id, reply = s.answer(n);
      s.write({jsonrpc: '2.0', id: n, method, params: {...META, ...params}});
      return Object.assign(reply, {id: n});
    },
    /** The result of a tool, with its text and picture at hand. */
    async tool(name, args) {
      const m = await s.request('tools/call', {name, arguments: args});
      if (m.error) throw new Error(m.error.message);
      return {...m.result, text: m.result.content[0].text, data: m.result.structuredContent};
    },
    async stop() { child.stdin.end(); return exited; },
  };
  return s;
}
