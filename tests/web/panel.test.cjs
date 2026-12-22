const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const test = require('node:test');
const assert = require('node:assert/strict');
const html = require('../../web/bundle.cjs').renderWeb();
const script = html.match(/<script>([\s\S]*?)<\/script>/)[1];

function panel() {
  const elements = new Map([...html.matchAll(/\bid="([^"]+)"/g)].map(([,id])=>[id,{textContent:'',className:'',clientWidth:0,value:'',checked:false,hidden:false,listeners:{},addEventListener(name,fn){this.listeners[name]=fn;},setAttribute(){},removeAttribute(){},scrollIntoView(){},focus(){}}]));
  elements.get('range').value = '300';
  let scheduled;
  const requests = [];
  const context = vm.createContext({document:{getElementById:id=>elements.get(id)}, Date, AbortController,
    setTimeout: ()=>1, clearTimeout:()=>{}, fetch: async (url,options)=>{requests.push({url,options});return scheduled;}});
  vm.runInContext(script.replace(/\bstart\(\);\s*$/,''), context);
  return {elements,context,run:code=>vm.runInContext(code,context),requests,schedule:response=>{scheduled=response;}};
}
const sample = {version:'0.1.0',uptime_s:123,heap_free:26500,rssi_dbm:-55,ota_ready:false,
  source:'simulator',valid:true,age_ms:10,measurement:{voltage_v:12,current_a:1.234,power_w:14.81,set_voltage_v:12,set_current_a:2,input_v:26.3,temperature_c:24.6,mode:'CV',output:true,protection:0}};
const invoke = (p, status, now=1000000) => { p.context.payload=status; p.run(`applyStatus(payload,${now})`); };

test('valid simulation clearly marked and units are localized',()=>{
  const p=panel();invoke(p,sample);
  assert.equal(p.elements.get('source').textContent,'SIMULACE');
  assert.match(p.elements.get('connection').textContent,/simulovaná/);
  assert.equal(p.elements.get('current').textContent,'1,234');
  assert.equal(p.elements.get('setVoltage').textContent,'12,00 V');
  assert.equal(p.elements.get('output').textContent,'Zapnuto');
  assert.equal(p.run('history.length'),1);
});
test('disabled, invalid and offline eliminate live values, preserve history and mark a gap',()=>{
  const p=panel();invoke(p,sample);
  invoke(p,{...sample,source:'disabled',valid:false,measurement:null},1002000);
  assert.equal(p.elements.get('source').textContent,'UART neaktivní');
  assert.equal(p.elements.get('voltage').textContent,'—');
  invoke(p,{...sample,source:'uart',valid:false},1004000);
  assert.equal(p.elements.get('output').textContent,'—');
  assert.equal(p.run('history.length'),1);
  invoke(p,{...sample,source:'uart'},1006000);
  assert.equal(p.run('history[1].gap'),true);
  p.run('offline("Výpadek",1008000)');
  assert.equal(p.elements.get('connection').textContent,'ESP nedostupné');
  assert.equal(p.elements.get('power').textContent,'—');
  assert.equal(p.run('history.length'),2);
});
test('malformed or missing measurement is excluded',()=>{
  const p=panel();invoke(p,{...sample,measurement:{...sample.measurement,current_a:null}});
  assert.equal(p.elements.get('current').textContent,'—');
  assert.equal(p.run('history.length'),0);
});
test('CSV distinguishes sources and includes measured and configured values',()=>{
  const p=panel();invoke(p,sample);invoke(p,{...sample,source:'uart'},1002000);
  const output=p.run('csv(history)');
  assert.match(output,/time_utc,source,gap,voltage_v,current_a,power_w,set_voltage_v,set_current_a,input_v,temperature_c,protection,mode,output/);
  assert.match(output,/,simulator,1,12,1\.234,14\.81,12,2,26\.3,24\.6,0,CV,1/);
  assert.match(output,/,uart,1,/);
  p.run('trim(4605000)'); assert.equal(p.run('history.length'),0);
});
test('poll uses GET status on same origin and handles errors',async()=>{
  const p=panel();p.schedule({ok:true,json:async()=>sample});await p.run('poll()');
  assert.equal(p.requests[0].url,'/api/v1/status');
  assert.equal(p.requests[0].options.credentials,'same-origin');
  assert.equal(p.requests[0].options.method,undefined);
  assert.equal(p.requests[0].options.cache,'no-store');
  p.schedule({ok:false,status:401});await p.run('poll()');
  assert.equal(p.elements.get('connection').textContent,'ESP nedostupné');
  assert.match(p.elements.get('sample').textContent,/přihlášení/);
});

test('external temperature is optional; missing value does not invalidate measurement',()=>{
  const p=panel();invoke(p,{...sample,measurement:{...sample.measurement,external_temperature_c:null}});
  assert.equal(p.elements.get('externalTemperature').textContent,'Nedostupná');
  assert.equal(p.elements.get('voltage').textContent,'12,00');
  invoke(p,{...sample,measurement:{...sample.measurement,external_temperature_c:35},protocol_raw:8},1002000);
  assert.equal(p.elements.get('externalTemperature').textContent,'35,0 °C');
  assert.match(p.run('csv(history)'),/35\r\n$/);
});
test('protection names match documented protocol 8; unknown codes are preserved',()=>{
  const p=panel();invoke(p,{...sample,protocol_raw:8,measurement:{...sample.measurement,protection:2,mode:'CC'}});
  assert.equal(p.elements.get('protection').textContent,'OCP · kód 2');
  assert.match(p.elements.get('regulation').textContent,/stabilizace proudu/);
  invoke(p,{...sample,measurement:{...sample.measurement,protection:42}},1002000);
  assert.match(p.elements.get('protection').textContent,/42/);
});
test('statistics respects null and does not fabricate a zero',()=>{
  const p=panel();invoke(p,sample);
  p.context.stats={source:'simulator',samples:0,covered_ms:null,energy_wh:null,voltage_v:{min:null,max:null,avg:null}};
  p.run('renderStatistics(stats)');
  assert.equal(p.elements.get('statEnergy').textContent,'—');
  assert.equal(p.elements.get('statVmin').textContent,'—');
  assert.equal(p.elements.get('statSamples').textContent,'0');
  assert.match(p.elements.get('statsNotice').textContent,/SIMULACE/);
  p.context.stats={source:'simulator',samples:4,covered_ms:2000,energy_wh:0.034,voltage_v:{min:10,max:12,avg:11}};
  p.run('renderStatistics(stats)');
  assert.equal(p.elements.get('statEnergy').textContent,'0,034 Wh');
  assert.equal(p.elements.get('statVavg').textContent,'11,00');
  p.run('offline("Výpadek")');
  assert.equal(p.elements.get('statVavg').textContent,'—');
});
test('only the active supplemental view requests its endpoint and errors stay local',async()=>{
  const p=panel();invoke(p,sample);
  p.schedule({ok:true,json:async()=>({source:'simulator',samples:4,energy_wh:0.123})});
  await p.run('refreshSupplement(100000)');assert.equal(p.requests.length,0);
  p.run('activeView="stats"');await p.run('refreshSupplement(100000)');
  assert.equal(p.requests[0].url,'/api/v1/statistics');
  assert.equal(p.elements.get('statEnergy').textContent,'0,123 Wh');
  await p.run('refreshSupplement(104000)');assert.equal(p.requests.length,1);
  p.run('activeView="diagnostics";lastSupplement=0');
  p.schedule({ok:true,json:async()=>({...sample,success_pct:98.4,sequence:4,failures:1,cycle_last_ms:120,cycle_min_ms:80,cycle_max_ms:140,last_error:'timeout'})});
  await p.run('refreshSupplement(110000)');
  assert.equal(p.requests[1].url,'/api/v1/system');
  assert.equal(p.elements.get('diagSuccess').textContent,'98,4 %');
  assert.equal(p.elements.get('diagError').textContent,'timeout');
  p.schedule({ok:false,status:404});await p.run('refreshSupplement(120000)');
  assert.equal(p.elements.get('diagSuccess').textContent,'—');
  assert.equal(p.elements.get('voltage').textContent,'12,00');
  assert.match(p.elements.get('diagNotice').textContent,/404/);
});
test('sequence deduplication and additional UART failure leave a break in history',()=>{
  const p=panel();invoke(p,{...sample,sequence:5,failures:0});
  invoke(p,{...sample,sequence:5,failures:0},1002000);
  assert.equal(p.run('history.length'),1);
  invoke(p,{...sample,sequence:6,failures:1},1004000);
  assert.equal(p.run('history.length'),2);
  assert.equal(p.run('history[1].gap'),true);
});

test('instrument mirrors measured and configured values, live, demo, protection and outage',()=>{
  const p=panel();invoke(p,{...sample,source:'uart',protocol_raw:8});
  assert.equal(p.run('activeView'),'instrument');
  assert.equal(p.elements.get('lcdVoltage').textContent,'12.00');
  assert.equal(p.elements.get('lcdCurrent').textContent,'1.234');
  assert.equal(p.elements.get('lcdPower').textContent,'14.81');
  assert.equal(p.elements.get('lcdSetV').textContent,'12.00V');
  assert.equal(p.elements.get('lcdSetI').textContent,'2.000A');
  assert.equal(p.elements.get('lcdSource').textContent,'UART · LIVE');
  assert.equal(p.elements.get('lcdMode').textContent,'CV');
  assert.match(p.elements.get('deviceOutputKey').className,/\bon\b/);
  invoke(p,{...sample,local_demo:true,protocol_raw:8,measurement:{...sample.measurement,output:false,mode:'CC',protection:2}},1002000);
  assert.equal(p.elements.get('source').textContent,'MÍSTNÍ DEMO');
  assert.match(p.elements.get('connection').textContent,/^Místní demo/);
  assert.equal(p.elements.get('lcdProtection').textContent,'OCP');
  assert.equal(p.elements.get('lcdMode').textContent,'CC');
  assert.equal(p.elements.get('lcdOutput').textContent,'OFF');
  assert.equal(p.elements.get('deviceOutputText').textContent,'OFF');
  invoke(p,{...sample,source:'disabled',valid:false,measurement:null},1004000);
  assert.equal(p.elements.get('lcdSource').textContent,'UART NEAKTIVNÍ');
  assert.equal(p.elements.get('lcdVoltage').textContent,'—');
  assert.equal(p.elements.get('lcdOutput').textContent,'—');
  p.run('offline("Výpadek",1006000)');
  assert.equal(p.elements.get('lcdSource').textContent,'BEZ SPOJENÍ');
  assert.equal(p.elements.get('deviceOutputKey').className,'device-output-key');
});
test('desktop settings omit unchanged API key and reset telemetry history when connection changes',async()=>{
  const p=panel();invoke(p,sample);
  const calls=[];
  p.context.bridge={getSettings:async()=>({host:'example.local',demo:false,hasKey:true,pinned:false}),onSettings:fn=>{calls.push('menu')},setPinned:async desired=>desired,saveConnection:async data=>{calls.push(data);return {...data,hasKey:true,pinned:false};}};
  await p.run('setupDesktop(bridge)');
  assert.equal(p.elements.get('desktopOpen').hidden,false);
  assert.equal(p.elements.get('desktopApiKey').value,'');
  const form=p.elements.get('desktopForm');
  await form.listeners.submit({preventDefault(){}});
  assert.equal(Object.hasOwn(calls[1],'apiKey'),false);
  assert.equal(p.run('history.length'),0);
  assert.equal(p.elements.get('lcdVoltage').textContent,'—');
  assert.equal(p.elements.get('lcdOutput').textContent,'—');
  p.elements.get('desktopDemo').checked=true;
  await form.listeners.submit({preventDefault(){}});
  assert.equal(calls[2].demo,true);
  const pin=p.elements.get('desktopPin');pin.checked=true;await pin.listeners.change();assert.equal(pin.checked,true);
});
test('write capabilities require fresh local desktop demo, current revision and confirmed limits',async()=>{
  const p=panel();
  const calls=[];
  const now=Date.now();
  const control={epoch:'test-epoch',revision:1,request_id:1,setpoint:true,output:true,enable:true,max_voltage_mv:12000,max_current_ma:2000,max_power_mw:10000,verified:false};
  const demo={...sample,local_demo:true,control,measurement:{...sample.measurement,output:false,set_voltage_v:5,set_current_a:.5}};
  p.context.window={ridenDesktop:{command:async command=>{calls.push(command);return {...demo,control:{...control,revision:2,verified:true}};}},confirm:()=>true};
  p.elements.get('editVoltage').checkValidity=()=>true;
  p.elements.get('editCurrent').checkValidity=()=>true;
  invoke(p,{...demo,local_demo:false},now);
  assert.equal(p.elements.get('controlEditor').hidden,true);
  invoke(p,demo,now-5000);
  assert.equal(p.elements.get('controlEditor').hidden,true);
  invoke(p,demo,now);
  assert.equal(p.elements.get('controlEditor').hidden,false);
  assert.equal(p.elements.get('controlOn').disabled,true);
  assert.equal(p.elements.get('controlSet').disabled,false);
  p.elements.get('editVoltage').value='6';
  p.elements.get('editCurrent').value='.5';
  p.run('editDraft()');
  invoke(p,{...demo,control:{...control,revision:2}},now);
  assert.equal(p.elements.get('controlSet').disabled,true);
  await p.run('submitCommand("set")');
  assert.equal(calls.length,0);
  p.run('resetDraft();updateControl()');
  p.elements.get('editVoltage').value='6';
  p.elements.get('editCurrent').value='.5';
  p.run('editDraft()');
  await p.run('submitCommand("set")');
  assert.equal(calls.length,1);
  assert.equal(calls[0].action,'set');
  assert.equal(calls[0].voltage_mv,6000);
  assert.equal(calls[0].current_ma,500);
  assert.equal(calls[0].revision,2);
  assert.equal(calls[0].confirm,true);
  assert.equal(p.elements.get('controlOn').disabled,false);
  p.run('offline("Výpadek")');
  assert.equal(p.elements.get('controlEditor').hidden,true);
  assert.equal(p.elements.get('controlOn').disabled,true);
});

test('web write requires session; OFF-only build keeps OFF available and sends CSRF',async()=>{
  const p=panel(), now=Date.now();
  const control={epoch:'fixture',revision:4,request_id:7,setpoint:false,output:true,enable:false,verified:true,max_voltage_mv:12000,max_current_ma:2000,max_power_mw:24000};
  const real={...sample,source:'uart',control};
  p.context.window={confirm:()=>true};
  invoke(p,real,now);
  assert.equal(p.elements.get('controlEditor').hidden,true);
  p.run('renderSession({identity:"admin",can_write:true,can_manage:true,csrf:"fixture"})');
  invoke(p,real,now);
  assert.equal(p.elements.get('controlOn').disabled,true);
  assert.equal(p.elements.get('controlOff').disabled,false);
  p.schedule({ok:true,json:async()=>({...real,measurement:{...real.measurement,output:false}})});
  await p.run('submitCommand("off")');
  assert.equal(p.requests[0].url,'/api/v1/output');
  assert.equal(p.requests[0].options.method,'PUT');
  assert.equal(p.requests[0].options.headers['X-CSRF-Token'],'fixture');
  assert.deepEqual(JSON.parse(p.requests[0].options.body),{epoch:'fixture',revision:4,request_id:7,action:'off',confirm:true});
  p.run('renderSession(null);updateControl()');
  assert.equal(p.elements.get('controlEditor').hidden,true);
});

test('browser retries one failed panel GET with one deadline and excludes session from data',async()=>{
  const p=panel(), calls=[];
  p.context.window={};
  p.context.setTimeout=(fn,ms)=>{
    if(ms===120){assert.equal(p.run('recoveringRead'),true);fn();}
    return 1;
  };
  p.context.fetch=async (url,options)=>{
    calls.push({url,options});
    if(calls.length===1)throw new TypeError('network');
    return {ok:true,json:async()=>({...sample,session:{can_manage:true,identity:'admin'}})};
  };
  await p.run('poll()');
  assert.deepEqual(calls.map(c=>c.url),Array(2).fill('/api/v1/status?panel=1'));
  assert.equal(calls[0].options.signal,calls[1].options.signal);
  assert.equal(p.run('session.identity'),'admin');
  assert.equal(p.run('currentStatus.session'),undefined);
  assert.equal(p.run('recoveringRead'),false);
});

test('browser drops access after two transport failures and never retries HTTP or parse errors',async()=>{
  for(const kind of ['network','http','json','abort','changed']){
    const p=panel();p.context.window={};
    p.context.setTimeout=(fn,ms)=>{
      if(ms===120){if(kind==='changed')p.run('connectionEpoch++');fn();}
      return 1;
    };
    invoke(p,sample);p.run('renderSession({identity:"admin",can_manage:true})');
    let n=0;
    p.context.fetch=async()=>{
      n++;
      if(kind==='http')return {ok:false,status:403};
      if(kind==='json')return {ok:true,json:async()=>{throw new SyntaxError();}};
      if(kind==='abort')throw Object.assign(new Error(),{name:'AbortError'});
      throw new TypeError('network');
    };
    await p.run('poll()');
    assert.equal(n,kind==='network'?2:1,kind);
    if(kind!=='changed')assert.equal(p.run('session'),null);
    assert.equal(p.run('recoveringRead'),false);
  }
});

test('maintenance accepts only fresh zeros from physical UART and original release OTA filename',()=>{
  const p=panel(), now=Date.now();
  p.context.window={};
  const real={...sample,source:'uart',measurement:{...sample.measurement,output:false,voltage_v:0,current_a:0,power_w:0}};
  p.elements.get('settingsDialog').open=true;
  p.elements.get('otaFile').files=[{name:'ridenlink-0.8.0-rc2-esp8266-ota.bin',size:123}];
  p.run('settingsSystem={boot_id:"old",version:"0.8.0-rc1",ota_ready:true,installation_saved:true}');
  p.run('renderSession({identity:"admin",can_manage:true,csrf:"fixture"})');
  invoke(p,real,now);
  assert.equal(p.elements.get('otaUpload').disabled,false);
  assert.equal(p.run('firmwareTarget($("otaFile").files[0])'),'0.8.0-rc2');
  for(const payload of [{...real,local_demo:true},{...real,source:'simulator'},{...real,measurement:{...real.measurement,power_w:.01}},{...real,measurement:{...real.measurement,protection:2}},{...real,measurement:{...real.measurement,output:true}}]){
    invoke(p,payload,now);assert.equal(p.elements.get('otaUpload').disabled,true);
  }
  invoke(p,real,now-3100);assert.equal(p.elements.get('otaUpload').disabled,true);
  invoke(p,real,now);p.run('settingsSystem.installation_saved=false;updateControl()');assert.equal(p.elements.get('otaUpload').disabled,true);
  p.run('settingsSystem.installation_saved=true');
  invoke(p,real,now);p.run('settingsBusy=true;updateControl()');assert.equal(p.elements.get('otaUpload').disabled,true);
  p.run('settingsBusy=false;renderSession(null);updateControl()');assert.equal(p.elements.get('otaUpload').disabled,true);
  p.run('renderSession({identity:"admin",can_manage:true,csrf:"fixture"})');p.context.window={ridenDesktop:{}};p.run('updateControl()');assert.equal(p.elements.get('otaUpload').disabled,true);
  assert.equal(p.run('firmwareTarget({name:"ridenlink-0.8.0-esp8266-serial.bin"})'),null);
});


test('release check parses strict semver and contacts only fixed API on request without credentials',async()=>{
  const p=panel();p.context.window={};
  p.run('settingsSystem={version:"0.8.0-rc2"}');
  assert.equal(p.run('compareReleaseVersions("0.8.0-rc2","v0.8.0")'),-1);
  assert.equal(p.run('compareReleaseVersions("0.8.0-rc.2","v0.8.0-rc.10")'),-1);
  assert.equal(p.run('compareReleaseVersions("1.10.0","v1.2.0")'),1);
  assert.equal(p.run('compareReleaseVersions("1.0.0+build.2","v1.0.0+build.3")'),0);
  assert.equal(p.run('compareReleaseVersions("1.0.0-01","v1.0.0")'),null);
  assert.equal(p.run('compareReleaseVersions("1.0.0","1.00.0")'),null);
  assert.equal(p.requests.length,0);
  p.schedule({ok:true,json:async()=>({tag_name:'v0.8.0',draft:false,prerelease:false,html_url:'https://example.invalid/'})});
  await p.run('checkLatestRelease()');
  assert.equal(p.requests.length,1);
  assert.equal(p.requests[0].url,'https://api.github.com/repos/MartinDejmal/RidenLink/releases/latest');
  assert.equal(p.requests[0].options.credentials,'omit');
  assert.equal(p.requests[0].options.referrerPolicy,'no-referrer');
  assert.equal(p.requests[0].options.redirect,'error');
  assert.match(p.elements.get('releaseMessage').textContent,/Novější stabilní vydání 0.8.0/);
  p.schedule({ok:true,json:async()=>({tag_name:'v0.8.0-rc3',draft:false,prerelease:true})});
  await p.run('checkLatestRelease()');assert.match(p.elements.get('releaseMessage').textContent,/nepodařilo ověřit/);
  p.schedule({ok:false,status:403});await p.run('checkLatestRelease()');assert.match(p.elements.get('releaseMessage').textContent,/nepodařilo ověřit/);
  p.context.window={ridenDesktop:{}};await p.run('checkLatestRelease()');assert.equal(p.requests.length,3);
});

test('reboot confirmation waits for changed boot with current valid and safe UART measurement',async()=>{
  const p=panel();p.context.window={};
  const real={...sample,version:'0.8.0',source:'uart',measurement:{...sample.measurement,output:false,voltage_v:0,current_a:0,power_w:0}};
  const responses=[{...real,boot_id:'before'},{...real,boot_id:'after',valid:false},{...real,boot_id:'after',age_ms:3100},{...real,boot_id:'after'}];
  let calls=0;
  p.context.fetch=async()=>({ok:true,json:async()=>responses[calls++]});
  p.context.setTimeout=(fn,ms)=>{if(ms===2000)queueMicrotask(fn);return 1;};
  await p.run('verifyDeviceRestart("before","0.8.0")');
  assert.equal(calls,4);assert.match(p.elements.get('maintenanceResult').textContent,/Restart ověřen/);
});

test('clock edits require fresh OFF, browser admin and successful configuration read',async()=>{
  const p=panel(), now=Date.now();
  p.context.window={};
  p.elements.get('settingsDialog').open=true;
  const real={...sample,source:'uart',measurement:{...sample.measurement,output:false,voltage_v:0,current_a:0,power_w:0}};
  p.run('setupDeviceSettings();settingsSystem={boot_id:"a"};renderSession({identity:"admin",can_manage:true,csrf:"fixture"})');
  invoke(p,real,now);
  assert.equal(p.elements.get('clockFields').disabled,true);
  p.run('displayClock({ntpServer:"time.example",timeZone:"Europe/Prague",source:"uptime",ntpStatus:"waiting"},true);refreshSettingsControls()');
  assert.equal(p.elements.get('clockFields').disabled,false);
  p.elements.get('clockHost').value='changed.example';
  p.run('displayClock({ntpServer:"time.example",ntpStatus:"stale"},false)');
  assert.equal(p.elements.get('clockHost').value,'changed.example');
  assert.match(p.elements.get('clockStatus').textContent,/zastaralý/);
  const calls=[];
  p.context.capture=(path,method,body)=>{calls.push({path,method,...body});return {source:'pc',ntpStatus:'disabled'};};
  p.run('freshDeviceForMaintenance=async()=>({});apiMutation=capture');
  await p.elements.get('clockSync').listeners.click();
  assert.equal(calls.length,1);
  assert.equal(calls[0].path,'/api/v1/clock');
  assert.equal(calls[0].method,'POST');
  assert.ok(Math.abs(calls[0].utc-Date.now()/1000)<2);
  invoke(p,real,now-3100);
  assert.equal(p.elements.get('clockFields').disabled,true);
  await p.elements.get('clockSync').listeners.click();
  p.run('renderSession(null)');
  invoke(p,real,now);
  assert.equal(p.elements.get('clockFields').disabled,true);
  assert.equal(calls.length,1);
});

test('network change waits for a new state after either acknowledgement or lost response',async()=>{
  for(const outcome of ['accepted','lost','invalid']){
    const p=panel(), now=Date.now();
    p.context.window={confirm:()=>true};
    p.elements.get('settingsDialog').open=true;
    p.elements.get('otaFile').files=[{name:'ridenlink-0.8.2-rc2-esp8266-ota.bin',size:123}];
    const real={...sample,source:'uart',measurement:{...sample.measurement,output:false,voltage_v:0,current_a:0,power_w:0}};
    p.run('setupDeviceSettings();settingsSystem={boot_id:"a",installation_saved:true,ota_ready:true};renderSession({identity:"admin",can_manage:true,csrf:"fixture"})');
    invoke(p,real,now);
    p.run('displayNetworkState({ssid:"old",hostname:"device",state:"configured"})');
    p.elements.get('networkSsid').value='candidate';
    p.elements.get('networkPassword').value='fixture-password';
    p.run('freshDeviceForMaintenance=async()=>({})');
    p.context.fetch=async(path,options)=>{
      p.requests.push({path,options});
      if(outcome==='lost')throw new TypeError('network');
      return {ok:true,json:async()=>outcome==='accepted'?{ok:true}:({})};
    };
    const submit=()=>p.elements.get('networkForm').listeners.submit({preventDefault(){}});
    await submit();
    assert.equal(p.elements.get('networkPassword').value,'');
    assert.equal(p.run('networkAwaitingState'),true);
    assert.equal(p.elements.get('networkFields').disabled,true);
    assert.equal(p.elements.get('restartDevice').disabled,true);
    assert.equal(p.elements.get('otaUpload').disabled,true);
    assert.match(p.elements.get('networkMessage').textContent,outcome==='accepted'?/přijata/:/není potvrzen/);
    await submit();
    assert.equal(p.requests.length,1);
    assert.equal(p.requests[0].options.method,'POST');
    p.context.fetch=async(path,options)=>{p.requests.push({path,options});return {ok:true,json:async()=>({state:'testing'})};};
    await p.run('refreshNetworkState()');
    assert.equal(p.run('networkAwaitingState'),true);
    p.context.fetch=async(path,options)=>{p.requests.push({path,options});return {ok:true,json:async()=>({ssid:'old',hostname:'device',state:'reverted'})};};
    await p.run('refreshNetworkState()');
    assert.equal(p.run('networkAwaitingState'),false);
    assert.equal(p.elements.get('networkFields').disabled,false);
    assert.equal(p.elements.get('networkSsid').value,'old');
    assert.equal(p.requests.filter(r=>r.options.method==='POST').length,1);
  }
});

test('rapid graph polling is opt-in, supported at 5 Hz, and backs off after an error',async()=>{
  const p=panel(),real={...sample,source:'uart',poll_hz:5,sequence:1};
  p.context.window={};
  invoke(p,real,Date.now());
  p.run('activeView="graphs"');
  assert.equal(p.run('pollInterval()'),2000);
  p.run('fastGraphEnabled=true;refreshFastGraph()');
  assert.equal(p.run('pollInterval()'),200);
  assert.equal(p.elements.get('fastGraph').disabled,false);
  p.run('activeView="diagnostics"');assert.equal(p.run('pollInterval()'),2000);
  p.run('activeView="graphs";paused=true');assert.equal(p.run('pollInterval()'),2000);
  p.run('paused=false');
  let calls=0;
  p.context.fetch=async()=>{calls++;throw new TypeError('network');};
  await p.run('poll()');
  assert.equal(calls,1);
  assert.equal(p.run('pollInterval()'),2000);
  assert.match(p.elements.get('fastGraphState').textContent,/Zpomalení/);
  invoke(p,real,Date.now());
  assert.equal(p.run('pollInterval()'),2000);
  p.run('fastBackoffUntil=0');
  assert.equal(p.run('pollInterval()'),200);
  invoke(p,{...real,poll_hz:2},Date.now());
  assert.equal(p.run('pollInterval()'),2000);
});

test('rapid desktop polling serializes requests, throttles identity and deduplicates samples through gaps',async()=>{
  const p=panel(),real={...sample,source:'uart',poll_hz:5,sequence:10,failures:0};
  p.context.window={ridenDesktop:{}};
  invoke(p,real,Date.now());
  p.run('activeView="graphs";fastGraphEnabled=true;lastIdentityRead=Date.now();renderSession({identity:"write",can_write:true})');
  let complete;
  p.context.fetch=(url,options)=>{
    p.requests.push({url,options});
    return new Promise(resolve=>{complete=resolve;});
  };
  const pending=p.run('poll()');
  assert.equal(p.requests.length,1);
  await p.run('poll()');
  assert.equal(p.requests.length,1);
  complete({ok:true,json:async()=>real});
  await pending;
  assert.equal(p.run('session.identity'),'write');
  assert.equal(p.run('history.length'),1);
  p.run('gap=true');
  invoke(p,real,Date.now());
  assert.equal(p.run('history.length'),1);
  invoke(p,{...real,sequence:11},Date.now());
  assert.equal(p.run('history.length'),2);
  assert.equal(p.run('history[1].gap'),true);
  p.run('lastIdentityRead=0');
  p.context.fetch=async(url,options)=>{
    p.requests.push({url,options});
    return {ok:true,json:async()=>url.endsWith('session')?{identity:'anonymous'}:{...real,sequence:12}};
  };
  await p.run('poll()');
  assert.deepEqual(p.requests.slice(-2).map(r=>r.url),['/api/v1/status','/api/v1/auth/session']);
  assert.equal(p.run('session.identity'),'anonymous');
});

test('system diagnostics render group validity and transport counters with old API fallbacks',()=>{
  const p=panel();invoke(p,{...sample,source:'uart'});
  p.context.data={source:'uart',poll_hz:5,fast_age_ms:20,settings_age_ms:350,slow_age_ms:900,
    fast_valid:true,settings_valid:false,slow_valid:true,heap_largest:4096,heap_fragmentation:16,
    uart_timeouts:9,http_max_ms:45,http_requests:123,http_restarts:1,http_queued:0};
  p.run('renderSystem(data)');
  assert.equal(p.elements.get('diagPollHz').textContent,'5,0 Hz');
  assert.equal(p.elements.get('diagFast').textContent,'Platná · 20 ms');
  assert.equal(p.elements.get('diagSettings').textContent,'Neplatná · 350 ms');
  assert.equal(p.elements.get('diagSlow').textContent,'Platná · 900 ms');
  assert.equal(p.elements.get('diagBlock').textContent,'4,0 KiB');
  assert.equal(p.elements.get('diagFragmentation').textContent,'16 %');
  assert.equal(p.elements.get('diagTimeouts').textContent,'9');
  assert.equal(p.elements.get('diagHttpRequests').textContent,'123');
  assert.equal(p.elements.get('diagHttpMax').textContent,'45 ms');
  assert.equal(p.elements.get('diagHttpRestarts').textContent,'1');
  assert.equal(p.elements.get('diagHttpQueued').textContent,'0');
  p.context.data={source:'uart',timeouts:3,heap_max_block:2048,heap_fragmentation_pct:5};
  p.run('renderSystem(data)');
  assert.equal(p.elements.get('diagTimeouts').textContent,'3');
  assert.equal(p.elements.get('diagBlock').textContent,'2,0 KiB');
  assert.equal(p.elements.get('diagFast').textContent,'—');
});

test('laboratory services read while ON, mutate only after admin and OFF with confirmed previous values',async()=>{
  for(const outcome of ['confirmed','lost','mismatch']){
    const p=panel(), now=Date.now();
    p.context.window={confirm:()=>true};
    p.elements.get('settingsDialog').open=true;
    const real={...sample,source:'uart',measurement:{...sample.measurement,output:false,voltage_v:0,current_a:0,power_w:0}};
    const original={scpi:false,modbus_tcp:true,storage_ok:true,scpi_port:5025,modbus_tcp_port:502};
    p.run('setupDeviceSettings();settingsSystem={boot_id:"a"};renderSession({identity:"admin",can_manage:true,csrf:"fixture"})');
    invoke(p,{...real,measurement:{...real.measurement,output:true}},now);
    assert.equal(p.elements.get('protocolRead').disabled,false);
    assert.equal(p.elements.get('protocolFields').disabled,true);
    p.schedule({ok:true,json:async()=>({...original,scpi_busy_other:3,modbus_timeout:1})});
    await p.elements.get('protocolRead').listeners.click();
    assert.match(p.elements.get('protocolMessage').textContent,/obsazeno z jiné IP 3/);
    assert.match(p.elements.get('protocolMessage').textContent,/časový limit 1/);
    assert.equal(p.requests[0].url,'/api/v1/protocols');
    assert.equal(p.requests[0].options.method,undefined);
    assert.equal(p.elements.get('protocolModbus').checked,true);
    assert.equal(p.elements.get('protocolSave').disabled,true);
    invoke(p,real,now);
    assert.equal(p.elements.get('protocolFields').disabled,false);
    p.elements.get('protocolScpi').checked=true;
    p.elements.get('protocolScpi').listeners.change();
    assert.equal(p.elements.get('protocolSave').disabled,false);
    p.run('freshDeviceForMaintenance=async()=>({boot_id:"a"})');
    p.context.fetch=async (url,options)=>{
      p.requests.push({url,options});
      if(outcome==='lost')throw new TypeError('network');
      return {ok:true,json:async()=>outcome==='confirmed'?{...original,scpi:true}:original};
    };
    await p.elements.get('protocolSave').listeners.click();
    assert.equal(p.requests.length,2);
    assert.equal(p.requests[1].url,'/api/v1/protocols');
    assert.equal(p.requests[1].options.method,'PUT');
    assert.equal(p.requests[1].options.headers['X-CSRF-Token'],'fixture');
    assert.deepEqual(JSON.parse(p.requests[1].options.body),{scpi:true,modbus_tcp:true,previous_scpi:false,previous_modbus_tcp:true,confirm:true});
    assert.equal(p.elements.get('protocolSave').disabled,true);
    assert.equal(p.elements.get('protocolFields').disabled,outcome!=='confirmed');
    if(outcome!=='confirmed')assert.match(p.elements.get('protocolMessage').textContent,/Načtěte znovu/);
    await p.elements.get('protocolSave').listeners.click();
    assert.equal(p.requests.length,2);
  }
});

test('laboratory services reject unsupported responses, stale OFF, and old boot while allowing explicit storage recovery',async()=>{
  const p=panel(),now=Date.now();
  p.context.window={confirm:()=>true};
  p.elements.get('settingsDialog').open=true;
  const real={...sample,source:'uart',measurement:{...sample.measurement,output:false,voltage_v:0,current_a:0,power_w:0}};
  p.run('setupDeviceSettings();settingsSystem={boot_id:"a"};renderSession({identity:"admin",can_manage:true,csrf:"fixture"})');
  invoke(p,real,now);
  assert.throws(()=>p.run('displayProtocolSettings({scpi:true,modbus_tcp:false,storage_ok:false,scpi_port:5025,modbus_tcp_port:502},"a")'));
  p.run('displayProtocolSettings({scpi:false,modbus_tcp:false,storage_ok:false,scpi_port:5025,modbus_tcp_port:502},"a")');
  assert.match(p.elements.get('protocolMessage').textContent,/Obě služby jsou vypnuté/);
  assert.equal(p.elements.get('protocolSave').disabled,false);
  invoke(p,real,now-3100);assert.equal(p.elements.get('protocolSave').disabled,true);
  invoke(p,real,now);
  p.run('freshDeviceForMaintenance=async()=>({boot_id:"b"})');
  await p.elements.get('protocolSave').listeners.click();
  assert.equal(p.requests.length,0);
  assert.equal(p.elements.get('protocolSave').disabled,true);
  p.run('renderSession(null);refreshSettingsControls()');
  assert.equal(p.elements.get('protocolRead').disabled,true);
});

test('lab service diagnostics preserve zero counts',()=>{
  const p=panel();invoke(p,{...sample,source:'uart'});
  p.run('renderSystem({source:"uart",scpi_clients:0,scpi_queries:12,scpi_errors:4,modbus_clients:1,modbus_queries:5,modbus_errors:0})');
  assert.equal(p.elements.get('diagScpi').textContent,'0 / 12 / 4');
  assert.equal(p.elements.get('diagModbusTcp').textContent,'1 / 5 / 0');
});
