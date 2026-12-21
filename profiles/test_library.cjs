"use strict";
const test = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");
const {TextEncoder} = require("node:util");
const api = require("./library.js");
const example = fs.readFileSync(path.join(__dirname, "example.json"), "utf8").replace(/\r\n/g, "\n");

function document() { return api.parse(example); }
function reject(change) {
  const value = document();
  change(value);
  assert.throws(() => api.validate(value));
}

test("format 1 canonical library and browser global", () => {
  assert.equal(api.stringify(document()), example);
  assert.deepEqual(api.parse("\ufeff" + example), document());
  const context = {TextEncoder};
  vm.runInNewContext(fs.readFileSync(path.join(__dirname, "library.js"), "utf8"), context);
  assert.equal(context.RidenProfiles.stringify(context.RidenProfiles.parse(example)), example);
  assert.equal(globalThis.RidenProfiles, api);
});

test("universal load limits and optional assembly limits", () => {
  const value = document();
  Object.assign(value.loads[0], {max_voltage_mv: 60000, max_current_ma: 6000, max_power_mw: 360000});
  Object.assign(value.profiles[0], {voltage_mv: 60000, current_ma: 6000});
  assert.deepEqual(api.validate(value), value);
  for (const limits of [{max_voltage_mv: 28000}, {max_current_ma: 4000}, {max_power_mw: 359999}, {max_current_ma: 0}, {unknown: 1}]) {
    assert.throws(() => api.validate(value, limits));
    assert.throws(() => api.stringify(value, limits));
    assert.throws(() => api.parse(api.stringify(value), limits));
  }
  assert.deepEqual(api.validate(value, {max_voltage_mv: 60000, max_current_ma: 6000, max_power_mw: 360000}), value);
  Object.assign(value.loads[0], {max_power_mw: 1});
  Object.assign(value.profiles[0], {voltage_mv: 10, current_ma: 100});
  api.validate(value);
  Object.assign(value.profiles[0], {voltage_mv: 20, current_ma: 51});
  assert.throws(() => api.validate(value), /výkonu/);
  Object.assign(value.loads[0], {max_voltage_mv: 0xffffffff, max_current_ma: 0xffffffff, max_power_mw: 0xffffffff});
  Object.assign(value.profiles[0], {voltage_mv: 4294967290, current_ma: 4294967295});
  assert.throws(() => api.validate(value), /výkonu/);
});

test("strict numeric tokens, duplicate keys and schema fields", () => {
  for (const token of ["5000.0", "5e3", "NaN", "Infinity", "-1", "4294967296", "true", '"5000"', "5001"]) {
    assert.throws(() => api.parse(example.replace('"voltage_mv": 5000', '"voltage_mv": ' + token)));
  }
  assert.throws(() => api.parse(example.replace('"load_id": 1', '"load_id": 1, "load_\\u0069d": 1')), /Duplicitní/);
  assert.throws(() => api.parse(example.replace('"schema_version": 1', '"schema_version": 1, "__proto__": {}')));
  reject(value => value.profiles[0].auto_on = true);
  reject(value => value.profiles[0].current_ma = true);
  reject(value => value.loads[0].max_power_mw = 0);
  reject(value => value.profiles[0].load_id = 2);
  reject(value => value.loads.push({...value.loads[0], name: "Druhá"}));
});

test("name normalization, Unicode casefold and code point sort", () => {
  for (const names of [[" Žárovka ", "z\u030ca\u0301rovka"], ["Straße", "STRASSE"], ["ΟΣ", "ος"], ["Ꭰ", "ꭰ"]]) {
    reject(value => {
      value.profiles[0].name = names[0];
      value.profiles.push({...value.profiles[0], name: names[1]});
    });
  }
  for (const name of ["", " ", "\tprofil", "x\u202ey", "x\u200by", "x\u0085y", "\ud800", "x".repeat(81)]) {
    reject(value => value.profiles[0].name = name);
  }
  const value = document();
  value.profiles[0].name = "  😀  ";
  value.profiles.push({...value.profiles[0], name: "ﬀ"}, {...value.profiles[0], name: "豈"});
  assert.deepEqual(api.validate(value).profiles.map(profile => profile.name), ["ﬀ", "豈", "😀"]);
  assert.equal(value.profiles[0].name, "  😀  ");
  value.profiles[0].name = "😀".repeat(80);
  api.validate(value);
});

test("bounded imports and item counts", () => {
  assert.throws(() => api.parse(" ".repeat(1024 * 1024 + 1)), /1 MiB/);
  reject(value => value.loads = Array(1001).fill(value.loads[0]));
  reject(value => value.profiles = Array(1001).fill(value.profiles[0]));
});
