'use strict';
const { BrowserWindow, app, session, dialog, safeStorage } = require('electron');
const path = require('node:path');
const fs = require('node:fs/promises');
const { randomUUID } = require('node:crypto');
const { getFirmware, listVersions } = require('./releases.cjs');
const { prepareDevice } = require('./device.cjs');

const home = 'riden://installer/';
let current;
function openInstaller(parent, dir) {
  if (current) return current.focus();
  const ses = session.fromPartition('install-' + randomUUID());
  const win = current = new BrowserWindow({
    parent, width: 720, height: 800, minWidth: 470, minHeight: 540,
    title: 'Instalace firmwaru', icon: path.join(__dirname, 'icon.png'),
    show: false, webPreferences: {
      preload: path.join(__dirname, 'installer-preload.cjs'), session: ses,
      sandbox: true, contextIsolation: true, nodeIntegration: false, devTools: false,
    },
  });
  win.setMenu(null);
  const wc = win.webContents;
  let writing = false, verified = false, record, selectedMac;
  const trusted = sender => !win.isDestroyed() && sender === wc && wc.getURL() === home;
  wc.setWindowOpenHandler(() => ({ action: 'deny' }));
  for (const name of ['will-navigate', 'will-frame-navigate', 'will-redirect'])
    wc.on(name, e => e.preventDefault());
  ses.setPermissionCheckHandler((sender, permission) => permission === 'serial' && trusted(sender));
  ses.setPermissionRequestHandler((sender, permission, cb) => cb(permission === 'serial' && trusted(sender)));
  ses.on('select-serial-port', async (event, ports, sender, cb) => {
    event.preventDefault();
    if (!trusted(sender) || writing) return cb('');
    const buttons = ports.map(p => [p.portName, p.displayName, p.serialNumber].filter(Boolean).join(' · '));
    try {
      const { response } = await dialog.showMessageBox(win, {
        message: buttons.length ? 'Vyberte převodník USB–UART' : 'Nebyl nalezen sériový port.',
        detail: 'Použijte samostatný ESP modul. Nevybírejte USB samotného zdroje.',
        buttons: [...buttons, 'Zrušit'], cancelId: ports.length, defaultId: ports.length,
      });
      cb(trusted(sender) ? ports[response]?.portId || '' : '');
    } catch { cb(''); }
  });
  ses.protocol.handle('riden', async req => {
    const script = req.url === home + 'wizard.js';
    if (req.url !== home && !script) return new Response(null, { status: 404 });
    const data = script && !app.isPackaged ? await require('./bundle-installer.cjs')()
      : await fs.readFile(path.join(__dirname, script ? 'wizard.js' : 'installer.html'));
    return new Response(data, { headers: {
      'Content-Type': (script ? 'text/javascript' : 'text/html') + '; charset=utf-8',
      'Content-Security-Policy': "default-src 'none'; script-src 'self'; style-src 'unsafe-inline'; img-src data:; base-uri 'none'; form-action 'none'; frame-ancestors 'none'",
      'Cache-Control': 'no-store',
    } });
  });
  const saved = async () => (await fs.readdir(dir)).flatMap(name => {
    const match = /^riden-device-([a-f0-9]{12})\.bin$/i.exec(name);
    return match ? [match[1]] : [];
  });
  function load(mac) {
    record = prepareDevice(dir, mac, safeStorage);
    selectedMac = mac;
    return record;
  }
  const actions = {
    versions: listVersions,
    firmware: async version => {
      verified = false;
      const result = await getFirmware(path.join(dir, 'firmware'), version);
      verified = true;
      return result;
    },
    prepare: mac => {
      if (!verified) throw Error('Nejdříve ověřte firmware.');
      const result = load(mac);
      verified = false;
      writing = true;
      return result;
    },
    done: () => { writing = false; },
    saved,
    recall: async id => {
      if (!(await saved()).includes(id)) throw Error('Neznámé zařízení.');
      const { device, ...credentials } = load(id);
      return credentials;
    },
    backup: async () => {
      if (!record) throw Error('Chybí údaje.');
      const { admin, setup, ota, ssid } = record;
      const choice = await dialog.showSaveDialog(win, {
        title: 'Soukromá záloha hesel v čitelném formátu', defaultPath: ssid + '-hesla.txt',
      });
      if (choice.canceled) return false;
      const text = ['MAC ' + selectedMac, 'SSID ' + ssid, 'AP ' + setup, 'Admin ' + admin, 'OTA ' + ota];
      await fs.writeFile(choice.filePath, text.join('\n') + '\n', { mode: 0o600, flag: 'wx' });
      return true;
    },
  };
  for (const [name, action] of Object.entries(actions)) {
    wc.ipc.handle('install:' + name, (event, ...args) => {
      if (!trusted(event.sender) || event.senderFrame !== wc.mainFrame || (writing && name !== 'done'))
        throw Error('Nepovolená akce.');
      return action(...args);
    });
  }
  function guard(e) { if (writing && !wc.isCrashed()) e.preventDefault(); }
  win.on('close', guard);
  parent.on('close', guard);
  win.on('closed', () => {
    current = null;
    parent.removeListener('close', guard);
    ses.protocol.unhandle('riden');
    ses.removeAllListeners('select-serial-port');
    ses.setPermissionCheckHandler(null);
    ses.setPermissionRequestHandler(null);
  });
  if (!app.commandLine.hasSwitch('riden-smoke')) win.once('ready-to-show', () => win.show());
  win.loadURL(home);
}
module.exports = { openInstaller };
