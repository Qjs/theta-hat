// Runs a test program built for WASM and passes on its exit code.
import {spawnSync} from 'node:child_process';
const [program, ...args] = process.argv.slice(2);
if (!program) {
  console.error('usage: node run.mjs <program.js> [arguments]');
  process.exit(2);
}
const result = spawnSync(process.execPath, [program, ...args], {stdio: 'inherit'});
process.exit(result.status ?? 1);
