'use strict';

// Temporary profile and hidden window. Only an explicit --live-ip switch
// enables anonymous read-only testing on the specified device.
const { app, Menu, dialog, session } = require('electron');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { setTimeout: wait } = require('node:timers/promises');

const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'riden-smoke-'));
app.setPath('userData', dir);
app.commandLine.appendSwitch('riden-smoke');
app.commandLine.appendSwitch('disable-gpu');
const recording = path.join(dir,'recording.csv');
dialog.showSaveDialog = async () => ({ canceled:false,filePath:recording });
dialog.showErrorBox = (_title,message) => { throw new Error(message); };
const soak = Number(app.commandLine.getSwitchValue('soak-seconds') || 0);
assert(Number.isInteger(soak) && soak >= 0 && soak <= 86400);
const timeout = setTimeout(() => { console.error('Smoke timeout'); app.exit(1); }, 30000 + soak*1000);

app.once('browser-window-created', (_, win) => {
  const wc = win.webContents;
  wc.setBackgroundThrottling(false);
  wc.on('preload-error', (_, _file, error) => console.error(error.message));
  wc.on('console-message', details => {
    if (details.level === 'error') console.error(details.message);
  });
  wc.once('did-finish-load', async () => {
    const js = code => wc.executeJavaScript(code, true);
    async function until(code) {
      for (let i=0;i<100;i++) {
        if (await js(`Boolean(${code})`)) return;
        await wait(100);
      }
      throw new Error(`Nenastalo: ${code}`);
    }
    try {
      assert.equal(win.isVisible(),false);
      await until("document.querySelector('#connection').textContent.includes('Místní demo')");
      assert(await js("typeof require==='undefined' && typeof process==='undefined'"));
      assert.equal(await js("document.querySelector('#source').textContent"),'MÍSTNÍ DEMO');
      assert(await js(`(async () => {
        if (!currentStatus.local_demo || !document.querySelector('#controlOn').disabled) return false;
        const previous = window.confirm;
        try {
          window.confirm = () => true;
          document.querySelector('#keyV').click();
          document.querySelector('#keyDigit6').click();
          await submitCommand('set');
          if (document.querySelector('#lcdSetV').textContent !== '6.00V') return false;
          await submitCommand('on');
          if (document.querySelector('#lcdOutput').textContent !== 'ON') return false;
          await submitCommand('off');
          return document.querySelector('#lcdOutput').textContent === 'OFF';
        } finally { window.confirm = previous; }
      })()`));
      if (app.commandLine.hasSwitch('live-ip')) {
        const host = require('./network.cjs').normalizeHost(app.commandLine.getSwitchValue('live-ip'));
        const local = path.resolve(__dirname, '../local');
        const connection = {host,apiKey:'',demo:false};
        // Exercise the same reset of demo history as a real user switching to UART.
        await js(`((c) => {
          document.querySelector('#desktopHost').value = c.host;
          document.querySelector('#desktopApiKey').value = '';
          document.querySelector('#desktopForget').checked = true;
          document.querySelector('#desktopDemo').checked = c.demo;
          document.querySelector('#desktopForm').requestSubmit();
        })(${JSON.stringify(connection)})`);
        await until("document.querySelector('#lcdSource').textContent.includes('UART')");
        const loaded = app.commandLine.hasSwitch('expect-load');
        await until(loaded ? "document.querySelector('#lcdOutput').textContent==='ON'"
                           : "document.querySelector('#lcdOutput').textContent==='OFF'");
        assert.equal((await js('window.ridenDesktop.getSettings()')).hasKey,false);
        assert(await js("fetch('/api/v1/auth/session').then(r=>r.json()).then(s=>s.identity==='anonymous'&&!s.can_write)"));
        const menu=Menu.getApplicationMenu();
        menu.getMenuItemById('record-start').click();
        let stale=0, previous=0;
        for(let i=0;i<soak;i+=5) {
          await wait(5000);
          const seq=await js('currentStatus?.valid && currentStatus.sequence');
          if(!seq || seq<=previous) {
            stale++;
            console.log('stale',i,seq,previous);
          }
          previous=seq;
          if(i%60===0) console.log('desktop',i,seq,stale);
        }
        await wait(4800);
        menu.getMenuItemById('record-stop').click();
        const csv=fs.readFileSync(recording,'utf8');
        assert(csv.includes(';sample;uart;false;') );
        if(soak) {
          const rows=csv.split('\n').filter(line => line.includes(';sample;uart;false;'));
          const zero=rows.filter(line => line.split(';').slice(6,9).every(v=>Number(v)===0)).length;
          const gaps=csv.split(';gap;').length-1;
          console.log('CSV records',rows.length,'gaps',gaps,'zero samples',zero);
          assert.equal(gaps,0);
          if(!loaded) {
            assert.equal(zero,rows.length);
            assert.equal(await js("document.querySelector('#lcdOutput').textContent"), 'OFF');
          }
          assert(rows.length>=Math.floor(soak/2*0.95));
        }
        assert.equal(stale,0);
        if (loaded) {
          const samples = csv.split('\n').filter(line => line.includes(';sample;uart;false;'));
          assert(samples.length >= 2);
          for (const line of samples) {
            const [v, a, w] = line.split(';').slice(6, 9).map(Number);
            assert(v > 0 && a > 0 && w > 0);
          }
          assert.equal(await js("document.querySelector('#lcdOutput').textContent"), 'ON');
        }
        assert(await js("history.length > 0 && history.every(sample => sample.source === 'uart') && document.querySelector('#controlEditor').hidden"));
        const shot=await wc.capturePage();
        fs.mkdirSync(path.join(local,'web-preview'),{recursive:true});
        fs.writeFileSync(path.join(local,'web-preview',loaded ? 'electron-load.png' : 'electron-uart.png'),shot.toPNG());
        console.log('PASS hidden live desktop UART and disk CSV',csv.split(';sample;uart;false;').length-1);
        clearTimeout(timeout);
        app.exit(0);
        return;
      }
      const settings = await js('window.ridenDesktop.getSettings()');
      assert.deepEqual(settings,{host:'',demo:true,pinned:false,hasKey:false});
      await js("document.querySelector('#desktopOpen').click()");
      assert(await js("!document.querySelector('#desktopSettings').hidden"));
      assert(await js("window.ridenDesktop.saveConnection({host:'8.8.8.8',demo:false,apiKey:'fixture-only'}).then(()=>false,()=>true)"));
      assert(await js("window.ridenDesktop.saveConnection({host:'192.168.1.50',demo:true,apiKey:'fixture-only'}).then(s=>s.hasKey&&!Object.hasOwn(s,'apiKey'))"));
      assert(!(fs.readFileSync(path.join(dir,'riden-settings.json'),'utf8').includes('fixture-only')));
      assert.equal(await js('window.ridenDesktop.setPinned(true)'), true);
      assert.equal(win.isAlwaysOnTop(),true);
      assert(await js("fetch('/api/v1/status?x=y').then(r=>!r.ok,()=>true)"));
      assert(await js("fetch('/api/v1/status',{method:'POST'}).then(r=>!r.ok,()=>true)"));
      assert.equal(await js("window.open('https://example.invalid/')"),null);
      // Explicit native CSV menu uses a stubbed file picker, and a real fixture
      // file temporarily records simulator data before switching target.
      const menu = Menu.getApplicationMenu();
      menu.getMenuItemById('record-start').click();
      for (let i=0;i<100&&!fs.existsSync(recording);i++) await wait(100);
      assert(fs.existsSync(recording));
      await js("fetch('/api/v1/status').then(r=>r.json())");
      assert(fs.readFileSync(recording,'utf8').includes(';sample;simulator;true;'));
      const changed = await js("window.ridenDesktop.saveConnection({host:'192.168.1.51',demo:true})");
      assert.equal(changed.hasKey,false);
      assert(fs.readFileSync(recording,'utf8').includes(';end;simulator;true;;connection_changed;'));
      assert.equal(menu.getMenuItemById('record-stop').enabled,false);
      // The shared web's user-initiated CSV export remains available.
      await until("!document.querySelector('#export').disabled");
      const csv = new Promise((resolve,reject) => {
        session.defaultSession.once('will-download',(event,item) => {
          if (event.defaultPrevented) return reject(new Error('Export CSV zamítnut.'));
          const save = path.join(dir,'export.csv');
          item.setSavePath(save);
          item.once('done',(_,state)=>state==='completed' ? resolve(fs.readFileSync(save,'utf8')) : reject(new Error(state)));
        });
      });
      await js("document.querySelector('#export').click()");
      assert((await csv).includes('simulator'));
      assert.equal(win.isVisible(),false);
      console.log('Desktop hidden smoke OK: demo, CSP/IPC, settings, pin, disk CSV, export CSV');
      clearTimeout(timeout);
      app.exit(0);
    } catch (error) {
      if(app.commandLine.hasSwitch('live-ip')) {
        const location=error.stack?.split('\n').find(line=>line.includes('smoke.cjs:'))?.match(/smoke[.]cjs:\d+:\d+/)?.[0];
        console.error('Live check failed',error.name,location);
      } else console.error(error);
      app.exit(1);
    }
  });
});
app.on('quit', () => { try { fs.rmSync(dir,{recursive:true,force:true}); } catch {} });
require('./main.cjs');
