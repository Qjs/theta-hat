export async function load(bytes) {
  let api;
  const imports = {wasi_snapshot_preview1: {
    random_get(ptr, size) {
      crypto.getRandomValues(new Uint8Array(api.memory.buffer, ptr, size));
      return 0;
    }
  }};
  const {instance} = await WebAssembly.instantiate(bytes, imports);
  api = instance.exports;
  api._initialize();
  return (csv, model) => {
    const data = new TextEncoder().encode(csv);
    if (data.length > 131072) return "Maximum input size is 128 KiB.";
    new Uint8Array(api.memory.buffer, api.input_ptr(), data.length).set(data);
    const result = new Uint8Array(api.memory.buffer, api.run(data.length, model));
    return new TextDecoder().decode(result.subarray(0, result.indexOf(0)));
  };
}
