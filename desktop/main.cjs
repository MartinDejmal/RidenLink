'use strict';

const { app, BrowserWindow, Menu, protocol, ipcMain, screen, session, dialog, safeStorage, shell } = require('electron');
const { readFile } = require('node:fs/promises');
const { createHash } = require('node:crypto');
const path = require('node:path');
const { loadSettings, saveSettings, connectionUpdate, publicSettings, visibleBounds, storedKey, withStoredKey } = require('./settings.cjs');
const { getJson, API_PATHS, ApiError, putCommand, commandPath, deviceBrowserUrl, bankPath, putBank } = require('./network.cjs');
const { Demo } = require('./demo.cjs');
const { Recording } = require('./recording.cjs');
const { loadProfiles, saveProfiles, importProfiles, exportProfiles, importBank, exportBank } = require('./profiles.cjs');
const { discoverDevices } = require('./discovery.cjs');

const scheme = 'riden';
const home = 'riden://panel/';
const web = path.join(__dirname, 'web/index.html');
const dir = app.getPath('userData');
let win, settings, html, policy;
let apiKey = '', generation = 0, lastStatus = null, commandPending = false;
let demo = new Demo();
let recording = null;
let discovery = null;
const inFlight = new Set();

protocol.registerSchemesAsPrivileged([
  { scheme, privileges: { standard: true, secure: true, supportFetchAPI: true } },
]);
app.setAppUserModelId('org.ridenlink.desktop');

// The embedded web uses inline CSS and a single script so it can also run on
// ESP. Only the exact checked-in script bytes are authorized by its CSP hash.
function htmlPolicy(text) {
  const scripts = [...text.matchAll(/<script\b[^>]*>([\s\S]*?)<\/script>/gi)];
  if (scripts.length !== 1 || /\bsrc\s*=/i.test(scripts[0][0].slice(0, scripts[0][0].indexOf('>'))))
    throw new Error('Webový panel musí obsahovat jediný vložený skript.');
  const hash = "'sha256-" + createHash('sha256').update(scripts[0][1], 'utf8').digest('base64') + "'";
  return `default-src 'none'; script-src ${hash}; style-src 'unsafe-inline'; img-src data:; connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'; object-src 'none'`;
}

function response(body, status = 200, mime = 'application/json') {
  return new Response(body, { status, headers: {
    'Content-Type': mime + '; charset=utf-8', 'Content-Security-Policy': policy,
    'Cache-Control': 'no-store', 'X-Content-Type-Options': 'nosniff',
  } });
}
function errorResponse(status, message) {
  return response(JSON.stringify({ error: message }), status);
}

function updateRecordingMenu() {
  const menu = Menu.getApplicationMenu();
  if (!menu) return;
  menu.getMenuItemById('record-start').enabled = !recording;
  menu.getMenuItemById('record-stop').enabled = Boolean(recording);
  if (win) {
    win.webContents.setBackgroundThrottling(!recording);
    win.setTitle(recording ? 'RidenLink Desktop · Záznam CSV' : 'RidenLink Desktop');
  }
}
function stopRecording(reason) {
  if (!recording) return;
  const previous = recording;
  recording = null;
  updateRecordingMenu();
  try { previous.close(reason); }
  catch { dialog.showErrorBox('Záznam CSV', 'Záznam se nepodařilo korektně ukončit.'); }
}
function recordStatus(data) {
  if (!recording) return;
  try {
    if (data) recording.observe(data);
    else recording.gap('unavailable');
  } catch {
    stopRecording();
    dialog.showErrorBox('Záznam CSV', 'Zápis na disk selhal. Záznam byl zastaven.');
  }
}
async function startRecording() {
  if (!win || recording) return;
  const currentGeneration = generation;
  const timestamp = new Date().toISOString().replace(/[:.]/g, '-');
  const choice = await dialog.showSaveDialog(win, {
    title: 'Uložit záznam CSV', defaultPath: `ridenlink-recording-${timestamp}.csv`,
    filters: [{ name: 'CSV', extensions: ['csv'] }],
  });
  if (choice.canceled || !choice.filePath || !win || recording || currentGeneration !== generation) return;
  try {
    recording = new Recording(choice.filePath, settings.demo);
    updateRecordingMenu();
  } catch { dialog.showErrorBox('Záznam CSV', 'Nelze vytvořit nový soubor. Vyberte jinou cestu nebo jméno.'); }
}

async function handle(request) {
  if (request.method !== 'GET' || !request.url.startsWith(home)) return errorResponse(403, 'Nepovolený požadavek.');
  if (request.url === home) return response(html, 200, 'text/html');
  const target = '/' + request.url.slice(home.length);
  if (!API_PATHS.has(target)) return errorResponse(404, 'Neznámá cesta.');
  if (settings.demo) {
    const result = demo.get(target);
    if (target === '/api/v1/status') { lastStatus = result; recordStatus(result); }
    return response(JSON.stringify(result));
  }
  if (!settings.host) {
    if (target === '/api/v1/status') { lastStatus = null; recordStatus(null); }
    return errorResponse(401, 'Nastavte IP adresu.');
  }
  if (commandPending || inFlight.size >= 2 || inFlight.has(target)) return errorResponse(503, 'Čeká se na předchozí požadavek.');
  const currentGeneration = generation;
  inFlight.add(target);
  try {
    const result = await getJson({ host: settings.host, apiKey }, target);
    if (generation !== currentGeneration) return errorResponse(409, 'Připojení se změnilo.');
    if (target === '/api/v1/status' && !commandPending) { lastStatus = result; recordStatus(result); }
    return response(JSON.stringify(result));
  } catch (error) {
    if (generation !== currentGeneration) return errorResponse(409, 'Připojení se změnilo.');
    if (target === '/api/v1/status') { lastStatus = null; recordStatus(null); }
    if (error instanceof ApiError) return errorResponse(error.status, error.message);
    return errorResponse(503, 'Připojení není dostupné.');
  } finally { inFlight.delete(target); }
}

function apply(patch) {
  settings = saveSettings(dir, { ...settings, ...patch });
}
async function openDeviceBrowser() {
  await shell.openExternal(deviceBrowserUrl(settings));
  return true;
}
function showOpenError(error) {
  dialog.showErrorBox('Otevření prohlížeče', error.message || 'Prohlížeč se nepodařilo otevřít.');
}
function register() {
  const handlers = {
    get: () => publicSettings(settings, apiKey),
    discover: (...args) => {
      if (args.length) throw new Error('Nepovolené argumenty.');
      if (!discovery) discovery = discoverDevices().finally(() => { discovery = null; });
      return discovery;
    },
    openBrowser: (...args) => {
      if (args.length) throw new Error('Nepovolené argumenty.');
      return openDeviceBrowser();
    },
    connection: input => {
      const next = connectionUpdate(settings, apiKey, input);
      settings = saveSettings(dir, withStoredKey(next.settings, next.apiKey, safeStorage));
      stopRecording('connection_changed');
      apiKey = next.apiKey;
      lastStatus = null;
      generation++;
      if (settings.demo) demo = new Demo();
      return publicSettings(settings, apiKey);
    },
    profileLoad: () => loadProfiles(dir),
    profileSave: (state, backup) => saveProfiles(dir, state, backup),
    profileImport: async () => {
      const choice = await dialog.showOpenDialog(win, {
        title: 'Importovat knihovnu profilů', properties: ['openFile'],
        filters: [{ name: 'JSON', extensions: ['json'] }],
      });
      if (choice.canceled || choice.filePaths.length !== 1) return null;
      return importProfiles(choice.filePaths[0]);
    },
    profileExport: async input => {
      const choice = await dialog.showSaveDialog(win, {
        title: 'Exportovat knihovnu profilů', defaultPath: 'ridenlink-profiles.json',
        filters: [{ name: 'JSON', extensions: ['json'] }],
      });
      if (choice.canceled || !choice.filePath) return false;
      return exportProfiles(choice.filePath, input);
    },
    bankImport: async () => {
      const choice = await dialog.showOpenDialog(win, {title:'Načíst zálohu pamětí',properties:['openFile'],filters:[{name:'JSON',extensions:['json']}]});
      if (choice.canceled || choice.filePaths.length !== 1) return null;
      return importBank(choice.filePaths[0]);
    },
    bankExport: async input => {
      const choice = await dialog.showSaveDialog(win, {title:'Uložit zálohu pamětí',defaultPath:'RidenLink-memories.json',filters:[{name:'JSON',extensions:['json']}]});
      if (choice.canceled || !choice.filePath) return false;
      return exportBank(choice.filePath,input);
    },
    bankWrite: async (id, input) => {
      bankPath(id, input);
      const status = lastStatus, c = status?.control, m = status?.measurement;
      if (settings.demo || !apiKey || commandPending || !c || c.uncertain ||
          c.epoch !== input.epoch || c.revision !== input.revision || c.request_id !== input.request_id ||
          status.source !== 'uart' || status.valid !== true || status.age_ms > 3000 ||
          m?.output !== false || m.protection !== 0 || m.voltage_v !== 0 || m.current_a !== 0 || m.power_w !== 0)
        throw new Error('Chybí ověřený stav OFF.');
      const currentGeneration = generation;
      commandPending = true;
      lastStatus = null;
      try {
        const result = await putBank({ host: settings.host, apiKey }, id, input);
        if (generation !== currentGeneration) throw new Error('Připojení se změnilo.');
        return result;
      } finally { commandPending = false; }
    },
    command: async input => {
      commandPath(input);
      if (settings.demo) return demo.command(input);
      const control = lastStatus?.control;
      if (!apiKey || commandPending || !control || control.epoch !== input.epoch ||
          control.revision !== input.revision || control.request_id !== input.request_id ||
          (input.action === 'set' && !control.setpoint) ||
          (input.action === 'on' && (!control.enable || !control.verified ||
            Math.round(lastStatus.measurement?.set_voltage_v * 1000) !== input.voltage_mv ||
            Math.round(lastStatus.measurement?.set_current_a * 1000) !== input.current_ma)) ||
          (input.action === 'off' && !control.output) ||
          (input.action === 'reconcile' && !control.uncertain))
        throw new Error('Ovládání není dostupné nebo se stav změnil. Obnovte náhled.');
      const currentGeneration = generation;
      const connection = { host: settings.host, apiKey };
      commandPending = true;
      lastStatus = null;
      try {
        const result = await putCommand(connection, input);
        if (generation !== currentGeneration) throw new Error('Připojení se změnilo.');
        lastStatus = result;
        recordStatus(result);
        return result;
      } finally { commandPending = false; }
    },
    pin: value => {
      if (typeof value !== 'boolean') throw new Error('Neplatná volba.');
      apply({ pinned: value });
      win.setAlwaysOnTop(value);
      return win.isAlwaysOnTop();
    },
  };
  for (const [name, fn] of Object.entries(handlers)) {
    ipcMain.handle('riden-settings:' + name, (event, ...args) => {
      if (!win || event.sender !== win.webContents || event.senderFrame !== win.webContents.mainFrame
          || event.senderFrame.url !== home) throw new Error('Nepovolené okno.');
      return fn(...args);
    });
  }
}
function create() {
  const bounds = visibleBounds(settings.bounds, screen.getAllDisplays().map(display => display.workArea));
  win = new BrowserWindow({
    ...(bounds || { width: 1160, height: 900 }), minWidth: 380, minHeight: 520,
    icon: path.join(__dirname, 'icon.png'), title: 'RIDEN Link', backgroundColor: '#11161e', autoHideMenuBar: false,
    show: false, alwaysOnTop: settings.pinned,
    webPreferences: {
      preload: path.join(__dirname, 'preload.cjs'), sandbox: true,
      contextIsolation: true, nodeIntegration: false, webviewTag: false,
    },
  });
  const wc = win.webContents;
  wc.setWindowOpenHandler(() => ({ action: 'deny' }));
  wc.on('will-navigate', event => event.preventDefault());
  wc.on('will-frame-navigate', event => event.preventDefault());
  wc.on('will-redirect', event => event.preventDefault());
  if (!app.commandLine.hasSwitch('riden-smoke')) win.once('ready-to-show', () => win?.show());
  win.on('close', () => {
    stopRecording('window_closed');
    try { apply({ bounds: win.getNormalBounds() }); }
    catch { console.warn('Polohu okna nelze uložit.'); }
  });
  win.on('closed', () => { win = null; });
  win.loadURL(home);
}

app.whenReady().then(async () => {
  // Chromium normalizes CRLF before applying a script hash, so serve the same
  // normalized source that was used to calculate the content-security policy.
  html = (app.isPackaged ? await readFile(web, 'utf8') : require('../web/bundle.cjs').renderWeb()).replace(/\r\n?/g, '\n');
  policy = htmlPolicy(html);
  settings = loadSettings(dir);
  apiKey = storedKey(settings, safeStorage);
  protocol.handle(scheme, handle);
  const webSession = session.defaultSession;
  webSession.setPermissionRequestHandler((_wc, _permission, callback) => callback(false));
  webSession.setPermissionCheckHandler(() => false);
  webSession.webRequest.onBeforeRequest((details, callback) => {
    const url = details.url;
    callback({ cancel: !(url === home || [...API_PATHS].some(path => url === home + path.slice(1))
      || url.startsWith('blob:' + home) || url.startsWith('data:')) });
  });
  webSession.on('will-download', (event, item, contents) => {
    if (!win || contents !== win.webContents || !item.getURL().startsWith('blob:' + home)
        || !/^ridenlink-[0-9TZ-]+\.csv$/.test(item.getFilename())) event.preventDefault();
  });
  register();
  Menu.setApplicationMenu(Menu.buildFromTemplate([
    ...(process.platform === 'darwin' ? [{ role: 'appMenu' }] : []),
    { label: 'RidenLink', submenu: [
      { id: 'installer', label: 'Instalace firmwaru…', click: () => require('./installer.cjs').openInstaller(win, dir) },
      { label: 'Připojení…', accelerator: 'CmdOrCtrl+,', click: () => win?.webContents.send('riden-settings:open') },
      { label: 'Otevřít web přístroje', click: () => void openDeviceBrowser().catch(showOpenError) },
      { role: 'close', label: 'Zavřít' },
    ] },
    { label: 'Záznam', submenu: [
      { id: 'record-start', label: 'Zahájit záznam CSV…', click: () => void startRecording() },
      { id: 'record-stop', label: 'Ukončit záznam CSV', enabled: false, click: () => stopRecording('user_stop') },
    ] },
    { label: 'Úpravy', submenu: [
      { role: 'undo', label: 'Zpět' }, { role: 'redo', label: 'Znovu' }, { role: 'cut', label: 'Vyjmout' },
      { role: 'copy', label: 'Kopírovat' }, { role: 'paste', label: 'Vložit' }, { role: 'selectAll', label: 'Vybrat vše' },
    ] },
    { label: 'Nápověda', submenu: [
      { label: 'Vydání a aktualizace Desktopu', click: () => void shell.openExternal('https://github.com/MartinDejmal/RidenLink/releases').catch(showOpenError) },
    ] },
    { label: 'Zobrazení', submenu: [
      { role: 'resetZoom', label: 'Původní velikost' }, { role: 'zoomIn', label: 'Zvětšit' },
      { role: 'zoomOut', label: 'Zmenšit' }, { role: 'togglefullscreen', label: 'Celá obrazovka' },
    ] },
  ]));
  create();
  app.on('activate', () => { if (!win) create(); });
}).catch(() => {
  console.error('RidenLink Desktop: aplikaci se nepodařilo spustit.');
  app.exit(1);
});
app.on('window-all-closed', () => { if (process.platform !== 'darwin') app.quit(); });
