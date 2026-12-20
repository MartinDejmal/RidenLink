'use strict';

const { contextBridge, ipcRenderer } = require('electron');
contextBridge.exposeInMainWorld('ridenDesktop', {
  command: input => ipcRenderer.invoke('riden-settings:command', input),
  getSettings: () => ipcRenderer.invoke('riden-settings:get'),
  saveConnection: input => ipcRenderer.invoke('riden-settings:connection', input),
  setPinned: value => ipcRenderer.invoke('riden-settings:pin', value),
  onSettings: fn => {
    if (typeof fn !== 'function') throw new TypeError('Očekávána funkce.');
    ipcRenderer.on('riden-settings:open', () => fn());
  },
});
