'use strict';

// Run two complete Electron processes with the same temporary app data.
const { spawnSync } = require('node:child_process');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const electron = require('electron');
const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'riden-smoke-restart-'));
try {
  for (const phase of [[], ['--riden-smoke-profile-restart']]) {
    const result = spawnSync(electron, [path.join(__dirname,'smoke.cjs'),
      '--riden-smoke-profile-dir=' + dir, ...phase], { stdio:'inherit', timeout:45000 });
    if (result.error) throw result.error;
    if (result.status !== 0) {
      process.exitCode = result.status || 1;
      break;
    }
  }
} finally { fs.rmSync(dir, {recursive:true,force:true}); }
