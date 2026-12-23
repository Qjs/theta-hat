// One call, in a thread that can be ended at any time.
import {parentPort, workerData} from 'node:worker_threads';
import {runTool} from './run.mjs';

const {tool, args, files} = workerData;
try {
  parentPort.postMessage({result: await runTool(tool, args, files)});
} catch (e) {
  parentPort.postMessage({failure: String(e?.message ?? e)});
}
