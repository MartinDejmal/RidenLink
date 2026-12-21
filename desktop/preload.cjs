'use strict';

const { contextBridge, ipcRenderer } = require('electron');
contextBridge.exposeInMainWorld('ridenDesktop', {
  profileLoad: () => ipcRenderer.invoke('riden-settings:profileLoad'),
  profileSave: (state, backup = false) => ipcRenderer.invoke('riden-settings:profileSave', state, backup),
  profileImport: () => ipcRenderer.invoke('riden-settings:profileImport'),
  profileExport: library => ipcRenderer.invoke('riden-settings:profileExport', library),
  bankImport: () => ipcRenderer.invoke('riden-settings:bankImport'),
  bankExport: input => ipcRenderer.invoke('riden-settings:bankExport', input),
  bankWrite: (id, input) => ipcRenderer.invoke('riden-settings:bankWrite', id, input),
  command: input => ipcRenderer.invoke('riden-settings:command', input),
  getSettings: () => ipcRenderer.invoke('riden-settings:get'),
  discoverDevices: () => ipcRenderer.invoke('riden-settings:discover'),
  openBrowser: () => ipcRenderer.invoke('riden-settings:openBrowser'),
  saveConnection: input => ipcRenderer.invoke('riden-settings:connection', input),
  setPinned: value => ipcRenderer.invoke('riden-settings:pin', value),
  onSettings: fn => {
    if (typeof fn !== 'function') throw new TypeError('Očekávána funkce.');
    ipcRenderer.on('riden-settings:open', () => fn());
  },
});
