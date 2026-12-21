'use strict';
const assert = require('node:assert/strict');
const test = require('node:test');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { loadProfiles, saveProfiles, importProfiles, exportProfiles } = require('./profiles.cjs');

const item = {schema_version:1, loads:[{load_id:1,name:'LED',max_voltage_mv:5000,max_current_ma:1000,max_power_mw:5000}],
  profiles:[{name:'LED test',load_id:1,voltage_mv:5000,current_ma:250}]};
const state = {library:item,favorites:['LED test']};

function temporary(t) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'riden-profiles-test-'));
  t.after(() => fs.rmSync(dir, {recursive:true,force:true}));
  return dir;
}

test('local profile state is validated, saved, reloaded and backed up before replacement', t => {
  const dir = temporary(t);
  assert.equal(loadProfiles(dir), null);
  assert.deepEqual(saveProfiles(dir, state, false), state);
  assert.deepEqual(loadProfiles(dir), state);
  const invalid = {...state,favorites:['Neznámý']};
  assert.throws(() => saveProfiles(dir,invalid,true));
  assert.throws(() => saveProfiles(dir,{...state,apiKey:'fixture-secret'},false));
  assert.throws(() => saveProfiles(dir,{...state,favorites:['LED test','LED test']},false));
  assert.throws(() => saveProfiles(dir,state,'yes'));
  assert.deepEqual(loadProfiles(dir), state);
  assert.equal(fs.existsSync(path.join(dir,'riden-profiles.backup.json')),false);
  const replacement = {library:{schema_version:1,loads:[],profiles:[]},favorites:[]};
  saveProfiles(dir,replacement,true);
  assert.deepEqual(loadProfiles(dir),replacement);
  assert.deepEqual(JSON.parse(fs.readFileSync(path.join(dir,'riden-profiles.backup.json'),'utf8')),state);
});

test('import/export library only uses strict bounded UTF-8 JSON', t => {
  const dir = temporary(t);
  const file = path.join(dir,'library.json');
  assert.equal(exportProfiles(file,item),true);
  assert.deepEqual(importProfiles(file),item);
  assert.throws(() => exportProfiles(file,state));
  assert.deepEqual(importProfiles(file),item);
  for (const invalid of ['{"schema_version":1,"schema_version":1,"loads":[],"profiles":[]}',
    '{"schema_version":1.0,"loads":[],"profiles":[]}', '{', Buffer.from([255]), Buffer.alloc(1024*1024+1)]) {
    fs.writeFileSync(file,invalid);
    assert.throws(() => importProfiles(file));
  }
  assert.throws(() => importProfiles(dir));
});
