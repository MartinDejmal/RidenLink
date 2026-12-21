'use strict';

const crypto = require('node:crypto');
const fs = require('node:fs/promises');
const path = require('node:path');

const repository = 'MartinDejmal/RidenLink';
const api = `https://api.github.com/repos/${repository}`;
const downloads = `https://github.com/${repository}/releases/download`;
const target = '0,0,115200,1,0,1,1';
const maxImage = 0xfe000;
const maxManifest = 16 * 1024;
const maxCache = 3 * 1024 * 1024;
const publicKey = crypto.createPublicKey(`-----BEGIN PUBLIC KEY-----
MIIBIjANBgkqhkiG9w0BAQEFAAOCAQ8AMIIBCgKCAQEAqtUs7U1J2EQgZuPHk6mY
dV3/CpSs2fSuKgHQCs4UgZJEzTdP7FKvUeu4+1D4qFsyZQa49h2QHwVO9WTnBvIu
d0DDwktXpLfFrk1+E14OJBbfzLTESBKkAVUj23D52xQKMCwB8tcemUhaIB/dDpQ3
xZhRyPmZxK1ZwUtWpOgjHq2BsDYKbiTcCCkaOhTJU6rirgFZCv6cCn82B5pVFDI/
IvZHesZqSEPO2ZFZlrVCa7nLoH+T0FZst6B4Q90D+kSTauFq3VWfSxq+n+KYxj7n
LkHyWVuY5R3yidD4BZpsKIRauzo0HHUC71Ej8876Qpy6PTI9DERzlIGYxZXXaLYH
eQIDAQAB
-----END PUBLIC KEY-----`);
const sha256 = bytes => crypto.createHash('sha256').update(bytes).digest('hex');
const fingerprint = sha256(publicKey.export({ type: 'spki', format: 'der' }));

class DownloadError extends Error {}

// The signed 0.8.0 installation profile is retained in the 0.8 and 0.9 series.
function compatible(version) {
  return typeof version === 'string' && version.length <= 40 &&
    /^0\.[89]\.(0|[1-9][0-9]*)(?:-[0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*)?$/.test(version) &&
    version.split('-').slice(1).join('-').split('.').every(part => !/^0\d+$/.test(part));
}

function newest(a, b) {
  const [aBase, ...aPre] = a.split('-');
  const [bBase, ...bPre] = b.split('-');
  const [,aMinor,aPatchText] = aBase.split('.');
  const [,bMinor,bPatchText] = bBase.split('.');
  if (aMinor !== bMinor) return Number(bMinor) - Number(aMinor);
  const aPatch = BigInt(aPatchText);
  const bPatch = BigInt(bPatchText);
  if (aPatch !== bPatch) return aPatch > bPatch ? -1 : 1;
  if (!aPre.length || !bPre.length) return aPre.length - bPre.length;
  const x = aPre.join('-').split('.');
  const y = bPre.join('-').split('.');
  for (let i = 0; i < Math.min(x.length, y.length); i++) {
    if (x[i] === y[i]) continue;
    const xn = /^\d+$/.test(x[i]);
    const yn = /^\d+$/.test(y[i]);
    if (xn && yn) return BigInt(x[i]) > BigInt(y[i]) ? -1 : 1;
    if (xn !== yn) return xn ? 1 : -1;
    return x[i] > y[i] ? -1 : 1;
  }
  return y.length - x.length;
}

function artifactNames(version) {
  const prefix = `ridenlink-${version}-esp8266`;
  return { factory: `${prefix}-factory.bin`, ota: `${prefix}-ota.bin` };
}

async function download(url, limit) {
  let response;
  try {
    response = await fetch(url, { signal: AbortSignal.timeout(20000), headers: { 'User-Agent': 'RidenLink-Desktop' } });
  } catch (error) {
    throw new DownloadError('Připojení ke GitHubu se nezdařilo.', { cause: error });
  }
  if (!response.ok) {
    await response.body?.cancel();
    throw new DownloadError(`GitHub vrátil chybu HTTP ${response.status}.`);
  }
  const chunks = [];
  let size = 0;
  try {
    for await (const chunk of response.body) {
      size += chunk.length;
      if (size > limit) throw new Error('Stažený soubor překračuje povolenou velikost.');
      chunks.push(chunk);
    }
  } catch (error) {
    if (size > limit) throw error;
    throw new DownloadError('Stahování z GitHubu bylo přerušeno.', { cause: error });
  }
  return Buffer.concat(chunks, size);
}

function parseJson(bytes) {
  try { return JSON.parse(new TextDecoder('utf-8', { fatal: true }).decode(bytes)); }
  catch { throw new Error('Neplatný JSON vydání firmwaru.'); }
}

function verifyManifest(manifest, version) {
  const names = artifactNames(version);
  if (!compatible(version) || !manifest || manifest.schema_version !== 1 || manifest.version !== version ||
      manifest.platform !== 'esp8266' || manifest.target !== target || manifest.distributable !== true ||
      manifest.signature?.algorithm !== 'RSA-2048-PKCS1-v1_5-SHA256' ||
      manifest.signature?.public_key_sha256 !== fingerprint || !manifest.artifacts ||
      Object.keys(manifest.artifacts).length !== 2) throw new Error('Nekompatibilní manifest nebo nedůvěryhodný podpisový klíč.');
  for (const name of Object.values(names)) {
    const artifact = manifest.artifacts[name];
    if (!artifact || !Number.isInteger(artifact.size) || artifact.size <= 96 || artifact.size > maxImage ||
        typeof artifact.sha256 !== 'string' || !/^[0-9a-f]{64}$/.test(artifact.sha256))
      throw new Error('Neplatná velikost nebo kontrolní součet v manifestu.');
  }
  if (manifest.artifacts[names.ota].size !== manifest.artifacts[names.factory].size + 260)
    throw new Error('Neplatná délka podepsaného obrazu OTA.');
}

function verifyFirmware(version, manifest, factory, ota) {
  verifyManifest(manifest, version);
  const names = artifactNames(version);
  for (const [name, bytes] of [[names.factory, factory], [names.ota, ota]]) {
    const artifact = manifest.artifacts[name];
    if (bytes.length !== artifact.size || sha256(bytes) !== artifact.sha256)
      throw new Error('Velikost nebo kontrolní součet firmwaru nesouhlasí.');
  }
  if (ota.readUInt32LE(ota.length - 4) !== 256) throw new Error('Neplatná délka podpisu OTA.');
  const body = ota.subarray(0, -260);
  const signature = ota.subarray(-260, -4);
  if (!crypto.verify('sha256', body, { key: publicKey, padding: crypto.constants.RSA_PKCS1_PADDING }, signature))
    throw new Error('Podpis firmwaru OTA nelze ověřit.');
  if (!body.equals(factory)) throw new Error('Tovární obraz se liší od podepsaného obrazu OTA.');
  const trailer = Buffer.alloc(96);
  trailer.write(`RIDENLINK-OTA1\0${target}\0${version}\0`, 'ascii');
  if (body[0] !== 0xe9 || !body.subarray(-96).equals(trailer))
    throw new Error('Podepsaný firmware má jinou cílovou konfiguraci nebo verzi.');
}

async function manifestFor(version) {
  const manifest = parseJson(await download(`${downloads}/v${version}/manifest.json`, maxManifest));
  verifyManifest(manifest, version);
  return manifest;
}

async function releaseVersions(stableOnly) {
  const versions = [];
  for (let page = 1; ; page++) {
    const releases = parseJson(await download(`${api}/releases?per_page=100&page=${page}`, 8 * 1024 * 1024));
    if (!Array.isArray(releases)) throw new Error('Neplatný seznam vydání firmwaru.');
    for (const release of releases) {
      const version = /^v(.+)$/.exec(release?.tag_name)?.[1];
      if (!compatible(version) || release.draft || (stableOnly && (release.prerelease || version.includes('-')))) continue;
      const names = artifactNames(version);
      if (!Array.isArray(release.assets) || !['manifest.json', ...Object.values(names)].every(name =>
        release.assets.some(asset => asset.name === name))) continue;
      try { await manifestFor(version); }
      catch (error) { if (error instanceof DownloadError) throw error; continue; }
      versions.push(version);
    }
    if (releases.length < 100) break;
  }
  return [...new Set(versions)].sort(newest);
}

async function listVersions() {
  return releaseVersions(false);
}

function cacheFile(cacheDir, version) {
  return path.join(cacheDir, `firmware-${version}.json`);
}

async function readCache(cacheDir, version) {
  let file;
  try { file = await fs.open(cacheFile(cacheDir, version), 'r'); }
  catch (error) { if (error.code === 'ENOENT') return null; throw error; }
  try {
    const stat = await file.stat();
    if (!stat.isFile() || stat.size > maxCache) throw new Error('Neplatná velikost mezipaměti firmwaru.');
    const bytes = Buffer.alloc(maxCache + 1);
    let total = 0;
    while (total < bytes.length) {
      const { bytesRead } = await file.read(bytes, total, bytes.length - total, null);
      if (!bytesRead) break;
      total += bytesRead;
    }
    if (total > maxCache) throw new Error('Neplatná velikost mezipaměti firmwaru.');
    const data = parseJson(bytes.subarray(0, total));
    const factory = Buffer.from(data.factory, 'base64');
    const ota = Buffer.from(data.ota, 'base64');
    verifyFirmware(version, data.manifest, factory, ota);
    return { version, factory, cached: true };
  } finally { await file.close(); }
}

async function writeCache(cacheDir, version, manifest, factory, ota) {
  await fs.mkdir(cacheDir, { recursive: true });
  const temp = path.join(cacheDir, `.firmware-${crypto.randomUUID()}.tmp`);
  try {
    await fs.writeFile(temp, JSON.stringify({ manifest, factory: factory.toString('base64'), ota: ota.toString('base64') }), { flag: 'wx', mode: 0o600 });
    await fs.rename(temp, cacheFile(cacheDir, version));
  } finally { await fs.rm(temp, { force: true }); }
}

async function cachedStable(cacheDir) {
  let files;
  try { files = await fs.readdir(cacheDir); }
  catch (error) { if (error.code === 'ENOENT') return null; throw error; }
  const versions = files.map(file => /^firmware-(.+)\.json$/.exec(file)?.[1])
    .filter(version => compatible(version) && !version.includes('-')).sort(newest);
  for (const version of versions) {
    try { const result = await readCache(cacheDir, version); if (result) return result; }
    catch { /* Corrupt cached images are never usable offline. */ }
  }
  return null;
}

async function getFirmware(cacheDir, version = 'latest') {
  if (version === 'latest') {
    try { [version] = await releaseVersions(true); }
    catch (error) {
      if (!(error instanceof DownloadError)) throw error;
      const cached = await cachedStable(cacheDir);
      if (cached) return cached;
      throw error;
    }
    if (!version) throw new Error('Nebyla nalezena kompatibilní stabilní verze firmwaru.');
  }
  if (!compatible(version)) throw new Error('Nepodporovaná verze firmwaru pro instalační profil 0.8.0.');
  let cacheError;
  try {
    const cached = await readCache(cacheDir, version);
    if (cached) return cached;
  } catch (error) { cacheError = error; }
  try {
    const manifest = await manifestFor(version);
    const names = artifactNames(version);
    const [factory, ota] = await Promise.all(Object.values(names).map(name =>
      download(`${downloads}/v${version}/${name}`, manifest.artifacts[name].size)));
    verifyFirmware(version, manifest, factory, ota);
    await writeCache(cacheDir, version, manifest, factory, ota);
    return { version, factory, cached: false };
  } catch (error) {
    if (cacheError && error instanceof DownloadError)
      throw new Error('Mezipaměť firmwaru nelze ověřit a nové stažení se nezdařilo.', { cause: error });
    throw error;
  }
}

// The release preparation tool uses exactly the installed client's trust root
// and verifier. Neither is configurable by the release manifest or caller.
function releasePublicKey() {
  return publicKey.export({ type: 'spki', format: 'pem' });
}

module.exports = { getFirmware, listVersions, compatible, releasePublicKey, verifyFirmware };
