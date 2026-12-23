import {load} from './bridge.mjs';
const get = selector => document.querySelector(selector);
const output = get('article'), data = get('#data'), model = get('#model');
try {
  const fit = await load(await (await fetch('./fit.wasm')).arrayBuffer());
  function render() {
    output.innerHTML = fit(data.value, Number(model.value));
  }
  get('button').onclick = render;
  get('button').disabled = false;
  model.onchange = render;
  data.oninput = () => { output.textContent = 'Data changed. Select Fit model to update.'; };
  get('#file').onchange = async event => {
    const file = event.target.files[0];
    if (!file) return;
    if (file.size > 131072) {
      output.textContent = 'File exceeds 128 KiB.';
      return;
    }
    data.value = await file.text();
    render();
  };
  render();
} catch (e) {
  output.textContent = 'Could not load the fitting app. Serve web/ over HTTP and check the console.';
  console.error(e);
}
