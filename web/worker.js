// Runs in a web worker, ahead of the module built from src/platform/worker.c. The page sends a job, then
// ranges of refits to do; each range is answered with its results. Nothing is loaded but the module.
var Module = {
  onAbort: function () { postMessage({ failed: true }); }
};
var last = new Promise(function (ready) { Module.onRuntimeInitialized = ready; });
var job = 0; // the number the page gave it

function handle(message) {
  if (message.job) {
    var at = Module._malloc(message.job.length);
    if (!at) throw new Error('no memory');
    Module.HEAPU8.set(message.job, at);
    var good = Module._pe_worker_job(at, message.job.length);
    Module._free(at);
    if (!good) throw new Error('the job cannot be read');
    job = message.id;
    return;
  }
  var results = Module._pe_worker_run(message.from, message.n);
  if (!results) throw new Error('no memory');
  var bytes = Module.HEAPU8.slice(results, results + 8 * message.n * Module._pe_worker_stride());
  postMessage({ id: job, from: message.from, n: message.n, results: bytes }, [bytes.buffer]);
}

self.onmessage = function (e) { // one after the other, and none before the module is there
  last = last.then(function () { handle(e.data); }).catch(function (error) {
    console.error(error);
    postMessage({ failed: true });
  });
};
