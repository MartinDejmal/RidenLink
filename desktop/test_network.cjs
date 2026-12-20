'use strict';
const assert = require('node:assert/strict');
const test = require('node:test');
const http = require('node:http');
const { normalizeHost, normalizeApiKey, getJson, API_PATHS, putCommand, commandPath } = require('./network.cjs');
const { Demo } = require('./demo.cjs');

const connection = { host: '127.0.0.1', apiKey: 'fixture-only' };
const statusPath = '/api/v1/status';

async function fixture(t, responder) {
  const server = http.createServer(responder);
  await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
  t.after(() => new Promise(resolve => server.close(resolve)));
  return (input, callback) => {
    assert.equal(input.hostname, '127.0.0.1');
    assert.equal(input.port, 80);
    assert.equal(input.agent, false);
    return http.get({ ...input, port: server.address().port }, callback);
  };
}
function json(res, payload) {
  res.writeHead(200, { 'Content-Type': 'application/json' });
  res.end(JSON.stringify(payload));
}

test('IP and credentials have strict boundaries', () => {
  for (const host of ['10.0.0.1','172.16.0.1','172.31.0.9','192.168.1.2','127.0.0.1']) assert.equal(normalizeHost(host), host);
  for (const host of ['8.8.8.8','172.32.0.1','127.0.0.2','::1','localhost','http://192.168.1.2','192.168.1.2:80','192.168.001.2','192.168.1.2/path']) assert.throws(() => normalizeHost(host));
  assert.equal(normalizeApiKey('fixture-only'), 'fixture-only');
  assert.equal(normalizeApiKey(''), '');
  for (const input of ['a:b','a b','a\n','x'.repeat(257)]) assert.throws(() => normalizeApiKey(input));
});
test('GET uses Bearer authorization only at configured device; paths are fixed', async t => {
  let requests = 0;
  const get = await fixture(t, (req, res) => {
    requests++;
    assert.equal(req.method, 'GET');
    assert.equal(req.url, statusPath);
    assert.equal(req.headers.authorization, 'Bearer fixture-only');
    json(res, { source: 'simulator' });
  });
  assert.deepEqual(await getJson(connection, statusPath, get), { source: 'simulator' });
  for (const path of ['/write','http://10.0.0.1/','/api/v1/status?x=y']) assert.throws(() => getJson(connection,path,get));
  assert.equal(requests, 1);
  assert.equal(API_PATHS.size, 7);
});
test('redirect never followed and body never exposed', async t => {
  let count = 0;
  const get = await fixture(t, (req, res) => {
    count++;
    res.writeHead(302, { Location: 'http://127.0.0.1/elsewhere' });
    res.end('secret response');
  });
  await assert.rejects(getJson(connection,statusPath,get), error => error.status === 502 && !error.message.includes('secret'));
  assert.equal(count, 1);
});
test('authorization failure, invalid JSON, wrong MIME, and response size are rejected', async t => {
  let stage = 0;
  const get = await fixture(t, (_req, res) => {
    switch (stage++) {
      case 0: res.writeHead(401); res.end('denied'); break;
      case 1: res.writeHead(200, {'Content-Type':'application/json'}); res.end('not json'); break;
      case 2: res.writeHead(200, {'Content-Type':'text/html'}); res.end('<script>'); break;
      case 3: res.writeHead(200, {'Content-Type':'application/json'}); res.end('a'.repeat(131073)); break;
    }
  });
  await assert.rejects(getJson(connection,statusPath,get), error => error.status === 401);
  for (let i=0;i<3;i++) await assert.rejects(getJson(connection,statusPath,get), error => error.status === 502);
});
test('entire request has a bounded timeout', async t => {
  const get = await fixture(t, (_req, res) => { res.writeHead(200, {'Content-Type':'application/json'}); res.write('{'); });
  await assert.rejects(getJson(connection,statusPath,get,50), error => error.status === 503);
});
test('demo returns explicit simulator data and correct local history', () => {
  let clock = 0;
  const demo = new Demo(() => clock);
  const first = demo.get(statusPath);
  assert.equal(first.source,'simulator'); assert.equal(first.local_demo,true);
  assert.equal(first.measurement.mode,'CV');
  clock=2000;
  const second=demo.get(statusPath);
  assert.notEqual(first.sequence,second.sequence);
  const stats=demo.get('/api/v1/statistics');
  assert.equal(stats.covered_ms,2000); assert.equal(stats.samples,2);
  assert.equal(stats.energy_wh,0); assert.equal(stats.charge_ah,0);
  assert.equal(demo.get('/api/v1/history').samples.length,2);
  clock=8000;
  assert.equal(demo.get('/api/v1/statistics').gaps,1);
});

test('demo binds a confirmed command to one session and revision, with separate ON', () => {
  let clock = 0;
  const demo = new Demo(() => clock);
  const state = () => demo.get(statusPath);
  const command = (action, args = {}) => {
    const {epoch,revision,request_id} = state().control;
    return {epoch,revision,request_id,action,confirm:true,...(action === 'on' ? {voltage_mv:5000,current_ma:100} : {}),...args};
  };
  const set = command('set',{voltage_mv:5000,current_ma:100});
  assert.equal(state().measurement.output,false);
  assert.throws(() => demo.command(command('on')));
  for (const invalid of [{confirm:false},{voltage_mv:999},{current_ma:2001},{voltage_mv:'5000'},
      {current_ma:-1},{current_ma:1.5},{voltage_mv:12000,current_ma:1000},{raw:8},{epoch:'old'}])
    assert.throws(() => demo.command({...set,...invalid}));
  assert.throws(() => new Demo().command(set));
  assert.equal(demo.command(set).measurement.output,false);
  assert.throws(() => demo.command(set));
  const on = demo.command(command('on'));
  assert.equal(on.measurement.mode,'CC');
  assert.equal(on.measurement.current_a,.1);
  assert.equal(on.measurement.voltage_v,1.8);
  assert.throws(() => demo.command(command('set',{voltage_mv:0,current_ma:0})));
  const off = command('off');
  clock = 2000;
  assert.equal(demo.command(off).measurement.power_w,0);
  assert.throws(() => demo.command(command('on')));
  const stats = demo.get('/api/v1/statistics');
  assert.equal(stats.output_ms,2000);
  assert.equal(stats.output_changes,2);
  assert.equal(stats.energy_wh,.0001);
  demo.command(command('set',{voltage_mv:0,current_ma:500}));
  assert.throws(() => demo.command(command('on')));
});

test('anonymous request omits authorization and PUT accepts only confirmed control commands', async t => {
  const calls = [];
  const server = http.createServer((req, res) => {
    let chunks = '';
    req.on('data', chunk => { chunks += chunk; });
    req.on('end', () => {
      calls.push({method:req.method, path:req.url, auth:req.headers.authorization, body:chunks});
      json(res, {valid:true});
    });
  });
  await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
  t.after(() => new Promise(resolve => server.close(resolve)));
  const transport = method => (options, callback) => http[method]({...options, port:server.address().port}, callback);
  await getJson({host:connection.host}, statusPath, transport('get'));
  const input = {epoch:'fixture', revision:1, request_id:2, action:'off', confirm:true};
  assert.throws(() => putCommand({host:connection.host}, input, transport('request')));
  for (const invalid of [{...input, confirm:false}, {...input, action:'login'}, {...input, path:'/api/v1/auth/keys'}, {...input, request_id:undefined}])
    assert.throws(() => commandPath(invalid));
  await putCommand(connection, input, transport('request'));
  assert.deepEqual(calls, [
    {method:'GET', path:statusPath, auth:undefined, body:''},
    {method:'PUT', path:'/api/v1/output', auth:'Bearer fixture-only', body:JSON.stringify(input)}
  ]);
});

test('one interrupted GET retries and returns only fresh data', async t => {
  let count = 0;
  const get = await fixture(t, (req,res) => {
    if (++count === 1) req.socket.destroy();
    else json(res, {sequence: 17});
  });
  assert.deepEqual(await getJson(connection, statusPath, get), {sequence: 17});
  assert.equal(count, 2);
});

test('a disconnect never repeats a PUT and GET stops after two attempts', async t => {
  let reads = 0, writes = 0;
  const get = await fixture(t, (req,res) => {
    if (++reads <= 2) req.socket.destroy();
    else json(res, {sequence: 19});
  });
  await assert.rejects(getJson(connection,statusPath,get), e => e.status===503);
  assert.equal(reads, 2);
  const send = () => {
    writes++;
    const req = new (require('node:events').EventEmitter)();
    req.end = () => queueMicrotask(() => req.emit('error', Error('lost')));
    return req;
  };
  await assert.rejects(putCommand(connection,
    {action:'off',confirm:true,revision:1,request_id:1,epoch:'fixture'},send), e => e.status===503);
  assert.equal(writes, 1);
  assert.deepEqual(await getJson(connection, statusPath, get), {sequence: 19});
  assert.equal(writes, 1);
});
