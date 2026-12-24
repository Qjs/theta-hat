import createEngine from './pe-engine.mjs';
import {encodePng} from './png.mjs';

const SEPARATORS = {auto: 0, comma: 44, semicolon: 59, tab: 9};
const log = text => process.stderr.write(`${text}\n`); // standard output is for messages only

/**
 * Run one tool in an engine of its own. args must have the shape the tool's schema asks for; files
 * are {name, bytes}. Resolves to {text} for help, else {result} and for charts {png}.
 */
export async function runTool(tool, args, files) {
  const m = await createEngine({print: log, printErr: log});
  const put = bytes => {
    const at = m._malloc(bytes.length + 1);
    if (!at) throw new Error('There is not enough memory for this request.');
    m.HEAPU8.set(bytes, at);
    m.HEAPU8[at + bytes.length] = 0;
    return at;
  };
  /** Call an engine function. Texts are passed as pointers for the time of the call; undefined is NULL. */
  const call = (name, ...values) => {
    const texts = [];
    const plain = values.map(v => {
      if (v === undefined || v === null) return 0;
      if (typeof v !== 'string') return v;
      texts.push(put(new TextEncoder().encode(v)));
      return texts.at(-1);
    });
    const result = m[`_pe_engine_${name}`](...plain);
    texts.forEach(t => m._free(t));
    return result;
  };
  if (tool === 'describe_format') return {text: m.UTF8ToString(call('help', args.topic))};

  const e = call('new');
  if (!e) throw new Error('There is not enough memory for this request.');
  call('model', e, args.model);
  for (const f of files) {
    const at = put(f.bytes);
    call('file', e, f.name, at, f.bytes.length);
    m._free(at);
  }
  const o = args.data_options ?? {};
  if (files.length) call('load', e, SEPARATORS[o.separator ?? 'auto'], o.decimal_comma ?? false, o.first_row_is_data ?? false);
  for (const [name, p] of Object.entries(args.parameters ?? {})) call('param', e, name, p.start ?? NaN, p.lower ?? NaN, p.upper ?? NaN);
  for (const point of args.at ?? []) {
    call('point', e, point.run);
    for (const [name, value] of Object.entries(point.inputs)) call('point_value', e, name, value);
  }
  const answer = name => {
    const json = call(name, e);
    if (!json) throw new Error('There is not enough memory for this result.');
    return JSON.parse(m.UTF8ToString(json));
  };
  if (tool === 'check_model') return {result: answer('check_json')};
  call('fit', e, args.level ?? 0.95, args.starts ?? 1, args.seed ?? 1);
  if (args.bootstrap) call('bootstrap', e, args.bootstrap.draw ?? 'auto', args.bootstrap.refits ?? 2000, args.bootstrap.seed ?? 1);
  if (tool === 'fit_model') return {result: answer('fit_json')};
  if (tool === 'predict') return {result: answer('predict_json')};
  if (tool !== 'plot') throw new Error(`There is no tool ${tool}.`);
  const width = args.width ?? 800, height = args.height ?? 500;
  const at = call('chart_flat', e, args.kind ?? 'fit', args.equation, args.x_axis, args.curve ?? 1, args.bands ?? true,
    args.theme === 'dark', width, height);
  const png = at ? encodePng(m.HEAPU8.subarray(at, at + width * height * 4), width, height) : undefined;
  return {result: answer('chart_json'), png};
}
