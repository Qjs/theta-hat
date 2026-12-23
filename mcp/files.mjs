import {constants} from 'node:fs';
import {open, realpath, stat} from 'node:fs/promises';
import path from 'node:path';

export const MAX_FILE = 8 * 1024 * 1024; // as in the engine

/** A request that is turned down. The message is meant for the agent and its user. */
export class Refused extends Error {}

/** The folders given with --allow: {given, real} for each. Throws when one is not a folder. */
export async function allowFolders(folders) {
  return Promise.all(folders.map(async folder => {
    const given = path.resolve(folder);
    const info = await stat(given).catch(() => null);
    if (!info?.isDirectory()) throw new Refused(`${folder} is not a folder.`);
    return {given, real: await realpath(given)};
  }));
}

function within(folder, file) {
  const rest = path.relative(folder, file);
  return rest !== '' && rest !== '..' && !rest.startsWith(`..${path.sep}`) && !path.isAbsolute(rest);
}

/**
 * Read a file inside the allowed folders. Relative paths start from the first folder. Files outside
 * and files that do not exist get the same answer, so that nothing outside can be found out.
 */
export async function readAllowed(file, folders) {
  if (!folders.length)
    throw new Refused('This server reads no files, because it was started without --allow FOLDER. Send the data as text in csv instead.');
  const missing = new Refused(`There is no file ${file} in the folders this server may read (${folders.map(f => f.given).join(', ')}).`);
  if (typeof file !== 'string' || !file || file.includes('\0')) throw missing;
  const asked = path.resolve(folders[0].given, file);
  if (!folders.some(f => within(f.given, asked) || within(f.real, asked))) throw missing; // without looking at it
  let handle;
  try {
    const real = await realpath(asked);
    if (!folders.some(f => within(f.real, real))) throw missing;
    // Neither follow a link put there since, nor wait for the other end of a pipe.
    handle = await open(real, constants.O_RDONLY | (constants.O_NOFOLLOW ?? 0) | (constants.O_NONBLOCK ?? 0));
    const info = await handle.stat();
    const [now, after] = [await realpath(real), await stat(real)]; // did a folder on the way become a link meanwhile?
    if (now !== real || after.dev !== info.dev || after.ino !== info.ino) throw missing;
    if (!info.isFile()) throw new Refused(`${file} is not an ordinary file.`);
    const bytes = Buffer.alloc(Math.min(info.size, MAX_FILE) + 1);
    let n = 0;
    for (let got = 1; got && n < bytes.length; n += got) got = (await handle.read(bytes, n, bytes.length - n, n)).bytesRead;
    if (info.size > MAX_FILE || n > MAX_FILE) throw new Refused(`${file} is larger than 8 MB.`);
    if (n > info.size) throw new Refused(`${file} changed while it was read. Try again.`);
    return {name: path.basename(asked), bytes: bytes.subarray(0, n)};
  } catch (e) {
    throw e instanceof Refused ? e : missing;
  } finally {
    await handle?.close();
  }
}
