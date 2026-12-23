#!/usr/bin/env node
import {readFileSync} from 'node:fs';
import {parseArgs} from 'node:util';
import {Worker} from 'node:worker_threads';
import {allowFolders, Refused} from './files.mjs';
import {createProtocol} from './protocol.mjs';
import {INSTRUCTIONS, prepare, present, refusal, TOOLS} from './tools.mjs';

const AT_ONCE = 2, WAITING = 16, MAX_MESSAGE = 64 * 1024 * 1024;
const USAGE = `Fits equations to data for AI agents, over the Model Context Protocol on standard input and output.

  node server.mjs [--allow FOLDER]... [--timeout SECONDS]

  --allow FOLDER     let the server read data files in this folder. May be repeated. Without it no file is read.
  --timeout SECONDS  stop a call after this long, 1 to 600. Default 60.
`;

async function options() {
  const {values} = parseArgs({options: {allow: {type: 'string', multiple: true, default: []}, timeout: {type: 'string', default: '60'}, help: {type: 'boolean'}}});
  if (values.help) {
    process.stderr.write(USAGE);
    process.exit(0);
  }
  const timeout = Number(values.timeout);
  if (!(Number.isInteger(timeout) && timeout >= 1 && timeout <= 600)) throw new Error('--timeout must be a whole number of seconds, 1 to 600.');
  return {timeout, folders: await allowFolders(values.allow)};
}

const {timeout, folders} = await options().catch(e => {
  process.stderr.write(`${e.message}\n\n${USAGE}`);
  process.exit(2);
});

/* ---- calls: each in a thread and an engine of its own ---------------------------- */

let active = 0;
const queue = [];

/** Wait for a free place; the returned function gives it back. */
async function place(signal) {
  if (active >= AT_ONCE) {
    if (queue.length >= WAITING) throw new Refused('The server is busy. Wait for earlier calls to finish, then try again.');
    await new Promise((ok, no) => {
      queue.push(ok);
      signal.addEventListener('abort', () => {
        const i = queue.indexOf(ok);
        if (i >= 0) {
          queue.splice(i, 1);
          no(new Error('cancelled'));
        }
      });
    });
  } else {
    active++;
  }
  return () => {
    const next = queue.shift(); // the place passes straight on
    if (next) next();
    else active--;
  };
}

function runInWorker(workerData, signal) {
  return new Promise((ok, no) => {
    signal.throwIfAborted();
    // Its standard output is kept away from ours, which carries messages only.
    const worker = new Worker(new URL('./worker.mjs', import.meta.url), {workerData, stdout: true, env: {}, resourceLimits: {maxOldGenerationSizeMb: 512}});
    worker.stdout.resume();
    let timer;
    const finish = (settle, value) => {
      clearTimeout(timer);
      settle(value);
      worker.terminate();
    };
    timer = setTimeout(() => finish(no, new Refused(`This took longer than ${timeout} s and was stopped. Use fewer starts, rows or parameters${
      timeout < 600 ? ', or start the server with a larger --timeout (at most 600)' : ''}.`)), timeout * 1000);
    signal.addEventListener('abort', () => finish(no, new Error('cancelled')));
    worker.on('message', m => (m.failure === undefined ? finish(ok, m.result) : finish(no, new Refused(`The calculation failed: ${m.failure}`))));
    worker.on('error', e => finish(no, new Refused(`The calculation stopped: ${e.message}`)));
    worker.on('exit', () => finish(no, new Refused('The calculation stopped without a result.')));
  });
}

async function call(tool, args, signal) {
  let leave;
  try {
    leave = await place(signal);
    const files = await prepare(tool, args, folders);
    return present(tool, await runInWorker({tool, args, files}, signal), args, files);
  } catch (e) {
    if (e instanceof Refused) return refusal(e.message);
    throw e;
  } finally {
    leave?.();
  }
}

/* ---- messages: one on each line --------------------------------------------------- */

const {version} = JSON.parse(readFileSync(new URL('./package.json', import.meta.url), 'utf8'));
const protocol = createProtocol({
  tools: TOOLS, call, instructions: INSTRUCTIONS, info: {name: 'parameter-estimation', title: 'Parameter estimation', version},
  send: message => process.stdout.write(`${JSON.stringify(message)}\n`),
});

let parts = [], size = 0;
process.stdin.on('data', chunk => {
  for (let from = 0; from < chunk.length;) {
    const end = chunk.indexOf(10, from), piece = chunk.subarray(from, end < 0 ? chunk.length : end);
    size += piece.length;
    if (size <= MAX_MESSAGE) parts.push(piece);
    else parts = []; // the rest of this line is counted but not kept
    if (end < 0) return;
    if (size <= MAX_MESSAGE) protocol.receive(Buffer.concat(parts).toString('utf8'));
    else protocol.tooLong(MAX_MESSAGE);
    parts = [];
    size = 0;
    from = end + 1;
  }
});
process.stdin.on('end', () => {
  protocol.close();
  process.stdout.write('', () => process.exit(0));
});
process.stdout.on('error', () => process.exit(0)); // nobody is listening any more
