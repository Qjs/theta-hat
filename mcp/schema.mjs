/* Checks a value against the part of JSON Schema that the tools use: type, enum, properties,
 * required, additionalProperties, items, minimum, maximum, minItems, maxItems and maxLength. */

const TYPES = {
  object: ['an object', v => typeof v === 'object' && v !== null && !Array.isArray(v)],
  array: ['a list', Array.isArray],
  string: ['a text', v => typeof v === 'string'],
  number: ['a number', v => typeof v === 'number' && Number.isFinite(v)],
  integer: ['a whole number', Number.isSafeInteger],
  boolean: ['true or false', v => typeof v === 'boolean'],
  null: ['null', v => v === null],
};

/** What is wrong with value, in words; an empty list when nothing is. */
export function check(schema, value, where = '') {
  const name = where || 'The request', types = [schema.type ?? []].flat();
  if (types.length && !types.some(t => TYPES[t][1](value))) return [`${name} must be ${types.map(t => TYPES[t][0]).join(' or ')}.`];
  if (schema.enum && !schema.enum.includes(value)) return [`${name} must be one of ${schema.enum.join(', ')}.`];
  if (typeof value === 'string' && value.includes('\0')) return [`${name} must not contain a NUL character.`]; // it would end the text in the engine
  if (value < schema.minimum) return [`${name} must be at least ${schema.minimum}.`];
  if (value > schema.maximum) return [`${name} must be at most ${schema.maximum}.`];
  if (typeof value === 'string' && value.length > schema.maxLength) return [`${name} may have at most ${schema.maxLength} characters.`];
  if (Array.isArray(value)) {
    if (value.length < schema.minItems) return [`${name} needs at least ${schema.minItems} item${schema.minItems === 1 ? '' : 's'}.`];
    if (value.length > schema.maxItems) return [`${name} may have at most ${schema.maxItems} items.`];
    return schema.items ? value.flatMap((v, i) => check(schema.items, v, `${where}[${i}]`)) : [];
  }
  if (!TYPES.object[1](value)) return [];
  const known = schema.properties ?? {}, below = key => (where ? `${where}.${key}` : key);
  const problems = (schema.required ?? []).filter(key => !Object.hasOwn(value, key)).map(key => `${below(key)} is missing.`);
  for (const [key, v] of Object.entries(value)) {
    if (key.includes('\0')) problems.push(`${name} has a name with a NUL character in it.`);
    if (Object.hasOwn(known, key)) problems.push(...check(known[key], v, below(key)));
    else if (typeof schema.additionalProperties === 'object') problems.push(...check(schema.additionalProperties, v, below(key)));
    else if (schema.additionalProperties === false) problems.push(`${name} has no field ${key}. Its fields: ${Object.keys(known).join(', ')}.`);
  }
  return problems;
}
