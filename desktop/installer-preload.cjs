'use strict';
const { contextBridge, ipcRenderer } = require('electron');
const invoke = (name, ...args) => ipcRenderer.invoke('install:' + name, ...args);
contextBridge.exposeInMainWorld('installer', {
  versions: () => invoke('versions'),
  firmware: version => invoke('firmware', version),
  prepare: mac => invoke('prepare', mac),
  done: () => invoke('done'),
  backup: () => invoke('backup'),
  saved: () => invoke('saved'),
  recall: id => invoke('recall', id),
});
