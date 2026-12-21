const fs=require('node:fs');const http=require('node:http');const cp=require('node:child_process');const path=require('node:path');const os=require('node:os');const assert=require('node:assert/strict');
const root=path.resolve(__dirname,'../..');const html=require('../../web/bundle.cjs').renderWeb();
const chrome=process.env.CHROME_PATH || ['C:/Program Files/Google/Chrome/Application/chrome.exe','C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe','/usr/bin/chromium','/usr/bin/google-chrome'].find(p=>fs.existsSync(p));
if(!chrome)throw new Error('Zadejte CHROME_PATH k instalaci Chrome nebo Chromium.');
const target=path.join(root,'local/web-preview');fs.mkdirSync(target,{recursive:true});
const profile=fs.mkdtempSync(path.join(os.tmpdir(),'ridenlink-preview-'));
let source='uart',output=true,valid=true,localDemo=false,admin=false,protection=0;
const auth=()=>({identity:admin?'admin':'anonymous',authenticated:admin,can_write:admin,can_manage:admin,default_password:true,storage_ready:true,csrf:admin?'fixture-csrf':undefined});
const measurement={voltage_v:12,current_a:1.234,power_w:14.81,set_voltage_v:12,set_current_a:2,input_v:26.3,temperature_c:24.6,external_temperature_c:null,mode:'CV',output:true,protection:0};
function status(){return {control:admin?{epoch:'fixture-web',revision:1,request_id:1,setpoint:true,output:true,enable:false,verified:true,max_voltage_mv:12000,max_current_ma:2000,max_power_mw:24000}:undefined,version:'0.5.0',uptime_s:1234,heap_free:35400,rssi_dbm:-55,ota_ready:true,source,valid,local_demo:localDemo,age_ms:10,sequence:42,failures:1,protocol_raw:8,model_raw:60062,firmware_raw:142,measurement:{...measurement,output,voltage_v:output?12:0,current_a:output?1.234:0,power_w:output?14.81:0,mode:output?'CV':'CC',protection}};}
const statistics={samples:42,covered_ms:42000,output_ms:30000,energy_wh:0.123,charge_ah:0.004,output_changes:5,mode_changes:2,gaps:1,voltage_v:{min:0,max:12.03,avg:11.82},current_a:{min:0,max:1.234,avg:.91},power_w:{min:0,max:15.23,avg:14.01}};
const system={installation_saved:true,boot_id:'fixture-boot',hostname:'ridenlink',ip:'192.0.2.10',mac:'02:00:00:00:00:01',reset_reason:'Power On',heap_fragmentation_pct:5,heap_max_block:25600,wifi_reconnects:1,uart_baud:115200,unit:1,cycle_min_ms:80,cycle_max_ms:120,cycle_last_ms:98,last_error:'timeout',last_error_age_ms:30000,crc_errors:0,timeouts:1,success_pct:98.1};
const server=http.createServer((req,res)=>{if(req.url.startsWith('/api/')){res.setHeader('content-type','application/json');if(req.url.endsWith('/auth/login')){admin=true;res.end(JSON.stringify(auth()));return;}if(req.url.endsWith('/auth/session')){res.end(JSON.stringify(auth()));return;}if(req.url.endsWith('/auth/keys')){res.end(JSON.stringify({keys:[{name:'Čtecí klient',id:'fixture',scope:'read'}]}));return;}if(req.url.endsWith('/network')){res.end(JSON.stringify({ssid:'Test Wifi',hostname:'ridenlink',ip:'192.0.2.10',mac:'02:00:00:00:00:01',mask:'255.255.255.0',gateway:'192.0.2.1',state:'configured'}));return;}if(req.url.endsWith('/auth/logout')){admin=false;res.end('{}');return;}res.end(JSON.stringify(req.url.endsWith('statistics')?{...statistics,source}:req.url.endsWith('system')?{...status(),...system}:status()));}else{res.setHeader('content-type','text/html; charset=utf-8');res.end(html);}});
const delay=ms=>new Promise(r=>setTimeout(r,ms));
server.listen(0,'127.0.0.1',async()=>{let child,ws;try{
 child=cp.spawn(chrome,['--headless','--disable-gpu','--no-first-run','--disable-extensions','--remote-debugging-port=0','--user-data-dir='+profile,'about:blank'],{stdio:'ignore'});
 const portFile=path.join(profile,'DevToolsActivePort');for(let i=0;i<100&&!fs.existsSync(portFile);i++)await delay(100);
 const port=fs.readFileSync(portFile,'utf8').split(/\r?\n/)[0];const [page]=await (await fetch('http://127.0.0.1:'+port+'/json/list')).json();ws=new WebSocket(page.webSocketDebuggerUrl);await new Promise(r=>ws.addEventListener('open',r,{once:true}));let id=0;const calls=new Map();const exceptions=[];
 ws.addEventListener('message',e=>{const m=JSON.parse(e.data);if(m.method==='Runtime.exceptionThrown')exceptions.push(m.params.exceptionDetails.text);if(calls.has(m.id)){const done=calls.get(m.id);calls.delete(m.id);m.error?done.reject(Error(m.error.message)):done.resolve(m.result);}});
 const send=(method,params={})=>new Promise((resolve,reject)=>{const n=++id;calls.set(n,{resolve,reject});ws.send(JSON.stringify({id:n,method,params}));});
 const evaluate=async expression=>(await send('Runtime.evaluate',{expression,returnByValue:true,awaitPromise:true})).result.value;
 const resize=async(width,height)=>send('Emulation.setDeviceMetricsOverride',{width,height,deviceScaleFactor:1,mobile:width<720});
 const click=async selector=>evaluate(`document.querySelector('${selector}').click()`);
 const capture=async (name,full=false)=>{const layout=await send('Page.getLayoutMetrics');const params={format:'png'};if(full){const {width,height}=layout.cssContentSize;Object.assign(params,{captureBeyondViewport:true,clip:{x:0,y:0,width,height,scale:1}});}const shot=await send('Page.captureScreenshot',params);fs.writeFileSync(path.join(target,name+'.png'),Buffer.from(shot.data,'base64'));};
 const screen=async()=>evaluate(`({width:innerWidth,scroll:document.documentElement.scrollWidth,active:document.querySelector('nav [aria-current=page]').id,voltage:document.querySelector('#lcdVoltage').textContent,output:document.querySelector('#lcdOutput').textContent,source:document.querySelector('#lcdSource').textContent,mode:document.querySelector('#lcdMode').textContent,protection:document.querySelector('#lcdProtection').textContent,stats:document.querySelector('#statEnergy').textContent,diag:document.querySelector('#diagSuccess').textContent})`);
 await send('Runtime.enable');await resize(1180,900);await send('Page.navigate',{url:'http://127.0.0.1:'+server.address().port+'/'});await delay(800);let data=await screen();assert.equal(data.active,'nav-instrument');assert.equal(data.output,'ON');assert.equal(data.voltage,'12.00');assert.equal(data.mode,'CV');assert.match(data.source,/UART/);assert.equal(await evaluate('document.querySelectorAll(".device button:not(#keyMem), .device input, .device a").length'),0);await evaluate(`{const now=Date.now();const m=currentStatus.measurement;history.splice(0,0,...Array.from({length:29},(_,i)=>({...m,source:'uart',time:now-(29-i)*2000,gap:i===0,voltage_v:12+Math.sin(i*1.7)*.035,current_a:1.234+Math.cos(i*.8)*.055,power_w:14.81+Math.sin(i*.8)*.6})));redraw(now);}`);await capture('desktop-live',true);
 await click('#authOpen');await delay(200);await capture('web-login',true);
 await evaluate("document.getElementById('loginPassword').value='fixture';document.getElementById('loginForm').requestSubmit()");
 await delay(250);assert.equal(await evaluate("document.getElementById('adminSettings').hidden"),false);await capture('web-admin',true);
 await evaluate("document.getElementById('authDialog').close()");await delay(2200);
 await click('#settingsOpen');await delay(250);
 assert.equal(await evaluate("document.getElementById('settingsVersion').textContent"),'0.5.0');
 assert.equal(await evaluate("document.getElementById('networkSsid').value"),'Test Wifi');
 await evaluate(`{const original=window.fetch;window.fetch=(url,options)=>url==='https://api.github.com/repos/MartinDejmal/RidenLink/releases/latest'?Promise.resolve({ok:true,json:async()=>({tag_name:'v0.8.0',draft:false,prerelease:false})}):original(url,options);}`);
 await click('#releaseCheck');await delay(100);
 assert.match(await evaluate("document.getElementById('releaseMessage').textContent"),/Novější stabilní vydání 0.8.0/);

 assert.equal(await evaluate("document.getElementById('networkFields').disabled"),true);
 output=false;await delay(2200);
 assert.equal(await evaluate("document.getElementById('networkFields').disabled"),false);
 assert.equal(await evaluate("document.getElementById('restartDevice').disabled"),false);
 await capture('web-settings-dark');await resize(375,780);
 assert.equal(await evaluate("document.querySelector('#settingsDialog').scrollWidth<=document.querySelector('#settingsDialog').clientWidth+1"),true);
 await evaluate("setTheme('light')");await capture('web-settings-mobile-light');
 await click('#settingsClose');await evaluate("setTheme('dark')");await resize(1180,900);output=true;await delay(2200);

 assert.equal(await evaluate("document.getElementById('controlOff').disabled"),false);
 assert.equal(await evaluate("document.getElementById('controlOn').disabled"),true);
 await capture('web-off-only',true);
 admin=false;await delay(2200);assert.equal(await evaluate("document.getElementById('controlEditor').hidden"),true);
 await resize(1366,768);await delay(100);assert.ok(await evaluate('document.querySelector(".device").getBoundingClientRect().bottom<=innerHeight'));assert.ok(await evaluate('document.querySelector(".lcd").getBoundingClientRect().height>document.querySelector(".lcd-bezel").getBoundingClientRect().height*.9'));await capture('desktop-1366x768');
 for(const width of [320,390,1440]){await resize(width,width<720?844:980);await delay(100);data=await screen();console.log(width,data);assert.ok(data.scroll<=data.width);await capture('instrument-'+width,true);}
 await resize(390,844);for(const view of ['panel','profiles','graphs','stats','diagnostics']){await click('#nav-'+view);await delay(170);data=await screen();assert.ok(data.scroll<=data.width);assert.equal(data.active,'nav-'+view);if(view==='stats')assert.equal(data.stats,'0,123 Wh');if(view==='diagnostics')assert.equal(data.diag,'98,1 %');await capture('mobile-'+view,true);}
 await click('#nav-instrument');await resize(1180,900);source='simulator';localDemo=true;await delay(2200);data=await screen();assert.equal(data.source,'MÍSTNÍ DEMO');await capture('desktop-demo',true);
 output=false;protection=2;await delay(2200);data=await screen();assert.equal(data.output,'OFF');assert.equal(data.mode,'CC');assert.equal(data.protection,'OCP');await capture('desktop-off-protection',true);
 await click('#theme');await capture('desktop-light',true);valid=false;await delay(2200);data=await screen();assert.equal(data.output,'—');assert.equal(data.voltage,'—');assert.equal(data.mode,'—');await capture('desktop-invalid',true);
 // Inject only a local demo bridge. The HTTP fixture remains read-only.
 await resize(1180,900);
 const controls=await evaluate(`(async()=>{
   const candidate={version:'0.6.0-dev',source:'simulator',local_demo:true,valid:true,age_ms:5,sequence:99,measurement:{voltage_v:0,current_a:0,power_w:0,set_voltage_v:5,set_current_a:.5,input_v:26.3,temperature_c:24.6,mode:'CV',output:false,protection:0},control:{epoch:'fixture',revision:1,request_id:1,setpoint:true,output:true,enable:true,max_voltage_mv:12000,max_current_ma:2000,max_power_mw:10000,verified:false}};
   window.confirm=()=>true;
   window.ridenDesktop={command:async command=>{Object.assign(candidate.control,{revision:candidate.control.revision+1,verified:command.action!=='off'});if(command.action==='set'){candidate.measurement.set_voltage_v=command.voltage_mv/1000;candidate.measurement.set_current_a=command.current_ma/1000;}else candidate.measurement.output=command.action==='on';return structuredClone(candidate);}};
   applyStatus(structuredClone(candidate));
   const onLocked=document.getElementById('controlOn').disabled;
   document.getElementById('keyV').click();document.getElementById('keyDigit6').click();
   await submitCommand('set');
   const setValue=document.getElementById('lcdSetV').textContent;
   await submitCommand('on');const onValue=document.getElementById('lcdOutput').textContent;
   await submitCommand('off');return {onLocked,setValue,onValue,offValue:document.getElementById('lcdOutput').textContent,editor:!document.getElementById('controlEditor').hidden};
 })()`);
 assert.deepEqual(controls,{onLocked:true,setValue:'6.00V',onValue:'ON',offValue:'OFF',editor:true});
 await capture('desktop-control-demo',true);
 const result=await evaluate(`(async()=>{
   const p={name:'Test',load_id:1,voltage_mv:3000,current_ma:100};
   const l={name:'R',load_id:1,max_voltage_mv:5000,max_current_ma:500,max_power_mw:500};
   const b=profileBridge(), writes=[];
   const s=structuredClone(currentStatus);
   s.control.profile_set=true;
   s.measurement.output=false;
   applyStatus(s);
   window.ridenDesktop.command=async cmd=>{
     writes.push(cmd);
     return {...s,control:{...s.control,verified:true},measurement:{...s.measurement,set_voltage_v:3,set_current_a:.1}};
   };
   const blocked=async(fn)=>{try{await fn();return false;}catch{return true;}};
   const over=await blocked(()=>b.apply({...p,current_ma:200},l));
   window.confirm=()=>false;
   const cancelled=await b.apply(p,l);
   window.confirm=()=>{receivedAt-=5000;return true;};
   const stale=await blocked(()=>b.apply(p,l));
   applyStatus(s);
   window.confirm=()=>true;
   const ok=await b.apply(p,l);
   const off=currentStatus.measurement.output===false;
   delete window.ridenDesktop;
   const store=profileBridge(), other=profileBridge();
   await store.load();await other.load();
   const data={library:{schema_version:1,profiles:[p],loads:[l]},favorites:['Test']};
   await store.save(data);
   const conflict=await blocked(()=>other.save(data));
   const saved=await profileBridge().load();
   return [over,cancelled,stale,ok,off,writes.length,writes[0].action,writes[0].load.max_power_mw,conflict,saved.favorites[0]];
 })()`);
 assert.deepEqual(result,[true,false,true,true,true,1,'set',500,true,'Test']);
 assert.deepEqual(exceptions,[]);console.log('Náhledy:',target);
 }catch(e){console.error(e);process.exitCode=1;}finally{ws?.close();child?.kill();server.close();}});
