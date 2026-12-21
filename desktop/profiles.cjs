'use strict';

const fs = require('node:fs');
const path = require('node:path');
const { randomUUID } = require('node:crypto');
const library = require(fs.existsSync(path.join(__dirname, 'library.js')) ? './library.js' : '../profiles/library.js');

const filename = 'riden-profiles.json';
const backupName = 'riden-profiles.backup.json';
const maxLibraryBytes = 1024 * 1024;
const maxStateBytes = 2 * maxLibraryBytes;

function boundedRead(file, maxBytes) {
  const fd = fs.openSync(file, 'r');
  try {
    const stat = fs.fstatSync(fd);
    if (!stat.isFile() || stat.size > maxBytes) throw new Error('Soubor knihovny je příliš velký nebo neplatný.');
    const bytes = Buffer.alloc(maxBytes + 1);
    let total = 0;
    while (total < bytes.length) {
      const count = fs.readSync(fd, bytes, total, bytes.length - total, null);
      if (!count) break;
      total += count;
    }
    if (total > maxBytes) throw new Error('Soubor knihovny je příliš velký.');
    try { return new TextDecoder('utf-8', { fatal: true }).decode(bytes.subarray(0, total)); }
    catch { throw new Error('Soubor neobsahuje platný UTF-8 JSON.'); }
  } finally { fs.closeSync(fd); }
}

function checkedState(input) {
  if (!input || typeof input !== 'object' || Array.isArray(input) ||
      Object.keys(input).length !== 2 || !Object.hasOwn(input, 'library') ||
      !Object.hasOwn(input, 'favorites') || !Array.isArray(input.favorites))
    throw new Error('Neplatná uložená knihovna nebo oblíbené profily.');
  const normalized = library.validate(input.library);
  const names = new Set(normalized.profiles.map(profile => profile.name));
  if (input.favorites.length > names.size || input.favorites.some(name => !names.has(name)) ||
      new Set(input.favorites).size !== input.favorites.length)
    throw new Error('Neplatné oblíbené profily.');
  if (Buffer.byteLength(library.stringify(normalized)) > maxLibraryBytes)
    throw new Error('Soubor knihovny přesahuje 1 MiB.');
  return { library: normalized, favorites: [...input.favorites] };
}

function writeAtomic(target, text) {
  const temporary = path.join(path.dirname(target), `.riden-profile-${randomUUID()}.tmp`);
  const fd = fs.openSync(temporary, 'wx', 0o600);
  let renamed = false;
  try {
    try { fs.writeFileSync(fd, text, 'utf8'); fs.fsyncSync(fd); }
    finally { fs.closeSync(fd); }
    fs.renameSync(temporary, target);
    renamed = true;
  } finally { if (!renamed) fs.unlinkSync(temporary); }
}

function loadProfiles(dir) {
  let text;
  try { text = boundedRead(path.join(dir, filename), maxStateBytes); }
  catch (error) {
    if (error.code === 'ENOENT') return null;
    throw new Error('Uloženou knihovnu nelze přečíst.');
  }
  try { return checkedState(JSON.parse(text)); }
  catch { throw new Error('Uložená knihovna je poškozená.'); }
}

function saveProfiles(dir, input, backup) {
  if (typeof backup !== 'boolean') throw new Error('Neplatná volba zálohy.');
  const state = checkedState(input);
  const text = JSON.stringify(state, null, 2) + '\n';
  if (Buffer.byteLength(text) > maxStateBytes) throw new Error('Uložená knihovna je příliš velká.');
  try {
    fs.mkdirSync(dir, { recursive: true });
    if (backup) {
      const previous = loadProfiles(dir);
      if (previous) writeAtomic(path.join(dir, backupName), JSON.stringify(previous, null, 2) + '\n');
    }
    writeAtomic(path.join(dir, filename), text);
  } catch { throw new Error('Knihovnu nebo zálohu nelze uložit.'); }
  return state;
}

function importProfiles(file) {
  let text;
  try { text = boundedRead(file, maxLibraryBytes); }
  catch (error) { if (error.code) throw new Error('Soubor knihovny nelze přečíst.'); throw error; }
  return library.parse(text);
}

function exportProfiles(file, input) {
  const text = library.stringify(input);
  if (Buffer.byteLength(text) > maxLibraryBytes) throw new Error('Soubor knihovny přesahuje 1 MiB.');
  try { writeAtomic(file, text); }
  catch { throw new Error('Soubor knihovny nelze uložit.'); }
  return true;
}

function checkedBank(input) {
  const keys = ['voltage_mv','current_ma','ovp_mv','ocp_ma','opp_mw'];
  if (input?.schema_version !== 1 || !Array.isArray(input.memories) || input.memories.length !== 10 ||
      input.memories.some((row,id) => row?.id !== id || keys.some(k => !Number.isSafeInteger(row[k]) || row[k]<0 || row[k]>0xffffffff)))
    throw new Error('Neplatná záloha pamětí.');
  return {schema_version:1,memories:input.memories.map(row => ({id:row.id,...Object.fromEntries(keys.map(k => [k,row[k]]))}))};
}
function importBank(file) {
  return checkedBank(JSON.parse(boundedRead(file,65536)));
}
function exportBank(file,input) {
  writeAtomic(file,JSON.stringify(checkedBank(input),null,2)+'\n');
  return true;
}

module.exports = { importBank, exportBank, loadProfiles, saveProfiles, importProfiles, exportProfiles };
