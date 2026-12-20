'use strict';
const assert = require('node:assert/strict');
const test = require('node:test');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { loadSettings, saveSettings, connectionUpdate, publicSettings, visibleBounds, storedKey, withStoredKey } = require('./settings.cjs');
const { Recording } = require('./recording.cjs');

function temporary(t) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'riden-test-'));
  t.after(() => fs.rmSync(dir, { recursive:true, force:true }));
  return dir;
}

test('settings persist only allowlisted properties and leave Basic credentials behind', t => {
  const dir = temporary(t);
  const initial = loadSettings(dir);
  assert.deepEqual(initial, { host:'',demo:true,pinned:false });
  const saved = saveSettings(dir, { host:'192.168.1.2',user:'guest',demo:false,pinned:true,password:'fixture-secret',anything:'ignored' });
  assert.deepEqual(loadSettings(dir),saved);
  const raw=fs.readFileSync(path.join(dir,'riden-settings.json'),'utf8');
  assert(!raw.includes('fixture-secret')); assert(!raw.includes('anything')); assert(!raw.includes('guest'));
  const exposed=publicSettings(saved,'fixture-secret');
  assert.equal(exposed.hasKey,true); assert(!Object.hasOwn(exposed,'apiKey'));
  fs.writeFileSync(path.join(dir,'riden-settings.json'),'{bad');
  assert.deepEqual(loadSettings(dir),initial);
});
test('key survives same destination only and empty key clears it', () => {
  const current={host:'192.168.1.2',demo:false,pinned:false};
  const same=connectionUpdate(current,'old-secret',{host:current.host,demo:false});
  assert.equal(same.apiKey,'old-secret');
  assert.equal(connectionUpdate(current,'old-secret',{host:'192.168.1.3',demo:false}).apiKey,'');
  assert.equal(connectionUpdate(current,'old-secret',{host:current.host,demo:false,apiKey:''}).apiKey,'');
  const demo=connectionUpdate(current,'old-secret',{host:'',demo:true});
  assert.equal(demo.apiKey,''); assert.equal(demo.settings.demo,true);
  const fresh=connectionUpdate(current,'old-secret',{host:'192.168.1.3',demo:false,apiKey:'new-secret'});
  assert.equal(fresh.apiKey,'new-secret');
  assert.throws(() => connectionUpdate(current,'old-secret',{host:current.host,demo:false,pinned:true}));
});
test('OS encryption is host-bound, insecure backend falls back to memory', t => {
  const dir = temporary(t);
  const current={host:'192.168.1.2',demo:false,pinned:false};
  const storage = {
    isEncryptionAvailable:()=>true, getSelectedStorageBackend:()=> 'dpapi',
    encryptString:text=>Buffer.from(text.split('').reverse().join('')),
    decryptString:buffer=>buffer.toString().split('').reverse().join('')
  };
  const saved=saveSettings(dir,withStoredKey(current,'fixture-only',storage));
  assert.equal(storedKey(loadSettings(dir),storage),'fixture-only');
  assert.equal(storedKey({...saved,host:'192.168.1.3'},storage),'');
  assert(!Object.hasOwn(publicSettings(saved,'fixture-only'),'encryptedKey'));
  assert(!fs.readFileSync(path.join(dir,'riden-settings.json'),'utf8').includes('fixture-only'));
  for (const unavailable of [{...storage,isEncryptionAvailable:()=>false},{...storage,getSelectedStorageBackend:()=> 'basic_text'}]) {
    assert.equal(storedKey(saved,unavailable),'');
    assert(!Object.hasOwn(withStoredKey(saved,'fixture-only',unavailable),'encryptedKey'));
  }
  assert(!Object.hasOwn(withStoredKey(saved,'',storage),'encryptedKey'));
});
test('window position restored only to visible displays', () => {
  const areas=[{x:0,y:0,width:1920,height:1080}];
  const bounds={x:100,y:100,width:800,height:700};
  assert.deepEqual(visibleBounds(bounds,areas),bounds);
  assert.equal(visibleBounds({...bounds,x:2000},areas),undefined);
});
const sample=(sequence,patch={})=>({source:'simulator',valid:true,sequence,age_ms:10,uptime_s:sequence,failures:0,
  measurement:{voltage_v:12,current_a:.5,power_w:6,set_voltage_v:12,set_current_a:1},...patch});
test('CSV begins only at an explicit new file; deduplicates, marks gaps and records end', t => {
  const dir=temporary(t), file=path.join(dir,'recording.csv');
  let now=100000;
  const recording=new Recording(file,true,()=>now);
  recording.observe(sample(1)); now+=100;
  recording.observe(sample(1));
  recording.gap('unavailable'); recording.gap('unavailable');
  now+=2000; recording.observe(sample(2));
  now+=2000; recording.observe(sample(3,{valid:false}));
  now+=2000; recording.observe(sample(4));
  recording.close('connection_changed');
  const rows=fs.readFileSync(file,'utf8').trim().split('\n').map(line=>line.split(';'));
  assert.deepEqual(rows.slice(1).map(row=>row[1]),['sample','gap','sample','gap','sample','end']);
  assert(rows.slice(1).every(row=>row[3]==='true'));
  assert.equal(rows.at(-1)[5],'connection_changed');
  assert.throws(()=> new Recording(file,false));
});
test('CSV marks changed acquisition and rejects malformed/foreign demo data', t => {
  const dir=temporary(t), file=path.join(dir,'recording.csv');
  const recording=new Recording(file,true,()=>100000);
  recording.observe(sample(3));
  recording.observe(sample(3,{source:'uart'}));
  recording.observe(sample(4,{measurement:{voltage_v:'=CMD()'}}));
  recording.observe(sample(1));
  recording.close('user_stop');
  const content=fs.readFileSync(file,'utf8');
  assert.equal(content.match(/;sample;/g).length,2);
  assert.equal(content.match(/;gap;/g).length,1);
  assert(!content.includes('CMD'));
});
