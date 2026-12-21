import { connect } from './serial.mjs';
import QRCode from 'qrcode';

const api = window.installer;
const el = id => document.getElementById(id);
const progress = document.querySelector('progress');
let board, firmware;
function status(text, error = false) {
  el('status').textContent = text;
  el('status').classList.toggle('error', error);
  const percent = /(\d+) %$/.exec(text);
  if (percent) progress.value = Number(percent[1]) / 100;
  else progress.removeAttribute('value');
}
function busy(value) {
  for (const id of ['port', 'version', 'list', 'recall', 'mac']) el(id).disabled = value;
  el('install').disabled = value || !board?.blank || !firmware;
  progress.hidden = !value;
}
function failure(e) {
  status(e.name === 'NotFoundError' ? 'Nebyl vybrán port.' :
    e.message.replace(/^Error invoking remote method .*?: Error: /, ''), true);
}
async function disconnect() {
  const previous = board;
  board = firmware = undefined;
  el('chip').textContent = 'Odpojeno';
  await previous?.close();
}
async function run(action) {
  busy(true);
  try { await action(); }
  catch (e) { failure(e); }
  finally { busy(false); }
}
async function fetchImage() {
  firmware = undefined;
  el('install').textContent = 'Instalovat firmware';
  if (!board?.blank) return status('Vyberte port pro ověření modulu.');
  status('Ověřuji vydání a podpis firmwaru…');
  const image = await api.firmware(el('version').value);
  if (!image.factory?.length) throw Error('Prázdný obraz.');
  firmware = image;
  status('Podpis ověřen · ' + (image.cached ? 'z místní kopie' : 'staženo z GitHubu') +
    (image.version.includes('-') ? ' · testovací vydání' : '') + '. Zapíšu firmware a přístupové údaje.');
  el('install').textContent = 'Instalovat ' + image.version;
}
el('port').onclick = () => run(async () => {
  await disconnect();
  const port = await navigator.serial.requestPort();
  board = await connect(port, status);
  if (!board.blank) {
    await disconnect();
    throw Error('Flash není prázdná. Nic jsem nezapsala. Pro aktualizaci RidenLinku použijte webovou OTA.');
  }
  el('chip').textContent = 'ESP8266 · 4 MB · ' + board.mac;
  await fetchImage();
});
el('version').onchange = () => run(fetchImage);
el('list').onclick = () => run(async () => {
  const versions = await api.versions();
  const select = el('version');
  for (const v of versions) {
    if (![...select.options].some(o => o.value === v))
      select.add(new Option(v.includes('-') ? v + ' · testovací' : v, v));
  }
  el('list').textContent = 'Obnovit seznam';
  if (!firmware) await fetchImage();
  select.focus();
});
function showCredentials(data, title, installed) {
  el('title').textContent = title;
  el('steps').hidden = true;
  el('reset').hidden = !installed;
  el('ssid').textContent = data.ssid;
  for (const id of ['admin', 'setup', 'ota']) el(id).value = data[id];
  el('result').hidden = false;
  el('reveal').onclick = async () => {
    const visible = el('setup').type === 'text';
    for (const input of document.querySelectorAll('input')) input.type = visible ? 'password' : 'text';
    el('reveal').textContent = visible ? 'Zobrazit hesla a QR' : 'Skrýt hesla a QR';
    el('qr').hidden = visible;
    if (!visible) el('qr').src = await QRCode.toDataURL('WIFI:T:WPA;S:' + data.ssid + ';P:' + data.setup + ';;');
  };
}
el('install').onclick = () => run(async () => {
  if (!board?.blank || !firmware) return;
  const version = firmware.version;
  status('Ukládám individuální přístupové údaje…');
  const data = await api.prepare(board.mac);
  try {
    await board.write(new Uint8Array(firmware.factory), new Uint8Array(data.device), status);
    showCredentials(data, 'Zápis ' + version + ' ověřen', true);
  } finally {
    try { await disconnect(); }
    finally { await api.done(); await saved(); }
  }
});
el('backup').onclick = async () => {
  try {
    if (await api.backup()) el('note').textContent = 'Záloha uložena. Chraňte soubor před zveřejněním.';
  } catch { el('note').textContent = 'Uložení selhalo. Vyberte nový název souboru.'; }
};
async function saved() {
  const ids = await api.saved();
  el('mac').replaceChildren(...ids.map(id => new Option(id.match(/../g).join(':'), id)));
  el('history').hidden = !ids.length;
}
el('recall').onclick = () => run(async () => {
  await disconnect();
  showCredentials(await api.recall(el('mac').value), 'Uložené instalační údaje', false);
});
saved().catch(failure);
