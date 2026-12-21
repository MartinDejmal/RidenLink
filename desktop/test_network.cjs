'use strict';
const assert = require('node:assert/strict');
const test = require('node:test');
const http = require('node:http');
const { normalizeHost, normalizeApiKey, getJson, API_PATHS, putCommand, commandPath, deviceBrowserUrl, bankPath, putBank } = require('./network.cjs');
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
test('external browser opens only configured device IPv4 and never the demo', () => {
  assert.equal(deviceBrowserUrl({ demo: false, host: '192.168.1.30', apiKey: 'ignored', url: 'https://example.com' }), 'http://192.168.1.30/');
  for (const settings of [null, {}, { demo: true, host: '192.168.1.30' }, { demo: false, host: '' },
    { demo: false, host: '192.168.1.30:81' }, { demo: false, host: 'https://evil.example' },
    { demo: false, host: '192.168.1.30/secret' }, { demo: false, host: '8.8.8.8' }]) {
    assert.throws(() => deviceBrowserUrl(settings));
  }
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
  assert.equal(API_PATHS.size, 19);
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

test('profile command validates exact load limits, and memory read paths are literal', () => {
  const input = {action:'set',epoch:'fixture',revision:1,request_id:1,confirm:true,voltage_mv:1001,current_ma:1,
    load:{max_voltage_mv:5000,max_current_ma:1000,max_power_mw:2}};
  assert.equal(commandPath(input),'/api/v1/setpoint');
  for (const load of [null, [], {...input.load,extra:1}, {...input.load,max_power_mw:0},
    {...input.load,max_power_mw:1}, {...input.load,max_power_mw:1.9}, {...input.load,max_current_ma:'1000'},
    {...input.load,max_current_ma:0x100000000}, {...input.load,max_voltage_mv:1000}])
    assert.throws(() => commandPath({...input,load}));
  assert.throws(() => commandPath({...input,action:'on'}));
  assert.throws(() => commandPath({...input,voltage_mv:0xffffffff,current_ma:0xffffffff,
    load:{max_voltage_mv:0xffffffff,max_current_ma:0xffffffff,max_power_mw:0xffffffff}}));
  assert.throws(() => commandPath({...input,load:{max_voltage_mv:5000,max_current_ma:1000}}));
  for (const suffix of ['', '/0','/1','/2','/3','/4','/5','/6','/7','/8','/9'])
    assert(API_PATHS.has('/api/v1/memories'+suffix));
  for (const suffix of ['/10','/-1','/01','/0?x=1','/%30','/0/'])
    assert(!API_PATHS.has('/api/v1/memories'+suffix));
  const demo = new Demo();
  const status = demo.get('/api/v1/status');
  assert.equal(status.control.profile_set,true);
  assert.equal(demo.get('/api/v1/capabilities').memory_read,true);
  const memory = demo.get('/api/v1/memories');
  assert.equal(memory.local_demo,true);
  assert.equal(memory.memories.length,10);
  assert.deepEqual(demo.get('/api/v1/memories/9').memory,memory.memories[9]);
  const cmd = {...input,epoch:status.control.epoch,revision:status.control.revision,request_id:status.control.request_id,
    voltage_mv:1000};
  assert.equal(demo.command(cmd).measurement.output,false);
});

test('bank mutation validates original values and never repeats a lost PUT', async () => {
  const values = {voltage_mv:5000,current_ma:500,ovp_mv:6000,ocp_ma:600,opp_mw:3000};
  const payload = {confirm:true,epoch:'fixture',revision:1,request_id:1,...values,
    ...Object.fromEntries(Object.entries(values).map(([k,v])=>['previous_'+k,v]))};
  assert.equal(bankPath(1,payload),'/api/v1/memories/1');
  assert.equal(bankPath(9,payload),'/api/v1/memories/9');
  assert.throws(()=>bankPath(10,payload));
  assert.throws(()=>bankPath(1,{...payload,previous_voltage_mv:null}));
  assert.throws(()=>bankPath(1,{...payload,confirm:false}));
  assert.throws(()=>bankPath(1,{...payload,output:true}));
  const {voltage_mv,current_ma,previous_voltage_mv,previous_current_ma,...protection}=payload;
  assert.equal(bankPath(0,protection),'/api/v1/protection');
  let writes=0;
  const {EventEmitter}=require('node:events');
  const send=(options)=>{
    writes++;assert.equal(options.method,'PUT');assert.equal(options.path,'/api/v1/memories/1');
    const req=new EventEmitter();req.end=()=>queueMicrotask(()=>req.emit('error',new Error('lost')));
    req.destroy=()=>{};return req;
  };
  await assert.rejects(putBank(connection,1,payload,send), e=>e.status===503);
  assert.equal(writes,1);
});
