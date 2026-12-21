const fs=require('node:fs');const cp=require('node:child_process');const path=require('node:path');const os=require('node:os');const assert=require('node:assert/strict');
const root=path.resolve(__dirname,'../..');
const chrome=process.env.CHROME_PATH || ['C:/Program Files/Google/Chrome/Application/chrome.exe','C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe','/usr/bin/chromium','/usr/bin/google-chrome'].find(p=>fs.existsSync(p));
if(!chrome)throw new Error('Zadejte CHROME_PATH k instalaci Chrome nebo Chromium.');
const profile=fs.mkdtempSync(path.join(os.tmpdir(),'ridenlink-preview-'));
const delay=ms=>new Promise(r=>setTimeout(r,ms));
(async()=>{let child,ws,send,url,sessionCookie,loginAttempted=false;
const captureSession=async()=>{
 if(!send||!url)return;
 const {cookies}=await send('Network.getCookies',{urls:[url+'/']});
 const cookie=cookies.find(c=>c.name==='riden_session');
 if(cookie&&!sessionCookie)sessionCookie=cookie.value;
};
try{
 child=cp.spawn(chrome,['--headless','--disable-gpu','--no-first-run','--disable-extensions','--remote-debugging-port=0','--user-data-dir='+profile,'about:blank'],{stdio:'ignore'});
 const portFile=path.join(profile,'DevToolsActivePort');for(let i=0;i<100&&!fs.existsSync(portFile);i++)await delay(100);
 const port=fs.readFileSync(portFile,'utf8').split(/\r?\n/)[0];const [page]=await (await fetch('http://127.0.0.1:'+port+'/json/list')).json();ws=new WebSocket(page.webSocketDebuggerUrl);await new Promise(r=>ws.addEventListener('open',r,{once:true}));let id=0;const calls=new Map();const exceptions=[];
 ws.addEventListener('message',e=>{const m=JSON.parse(e.data);if(m.method==='Runtime.exceptionThrown')exceptions.push(m.params.exceptionDetails.text);if(calls.has(m.id)){const done=calls.get(m.id);calls.delete(m.id);m.error?done.reject(Error(m.error.message)):done.resolve(m.result);}});
 send=(method,params={})=>new Promise((resolve,reject)=>{
 const n=++id;
 const timer=setTimeout(()=>{calls.delete(n);reject(Error('CDP timeout: '+method));},15000);
 calls.set(n,{resolve:value=>{clearTimeout(timer);resolve(value);},reject:error=>{clearTimeout(timer);reject(error);}});
 try{ws.send(JSON.stringify({id:n,method,params}));}catch(error){calls.delete(n);clearTimeout(timer);reject(error);}
});
 const evaluate=async expression=>(await send('Runtime.evaluate',{expression,returnByValue:true,awaitPromise:true})).result.value;
 const click=async selector=>evaluate(`document.querySelector('${selector}').click()`);
const [host,previous,target,bin,sha,flag]=process.argv.slice(2);
assert.equal(flag,'--confirmed-off-and-update');
assert(require('node:net').isIPv4(host)&&/^(192\.168\.|10\.)/.test(host));
assert.match(target,/^\d+\.\d+\.\d+(?:-[a-zA-Z0-9.]+)?$/);
assert.notEqual(previous,target);
assert.equal(path.basename(bin),'ridenlink-'+target+'-esp8266-ota.bin');
assert.equal(require('node:crypto').createHash('sha256').update(fs.readFileSync(bin)).digest('hex'),sha);
url='http://'+host;
async function read(path){
 const r=await fetch(url+path,{redirect:'error',signal:AbortSignal.timeout(6000)});
 assert.equal(r.status,200);return r;
}
const before=await (await read('/api/v1/system')).json();
assert(before.version===previous && before.model_raw===60062 && before.protocol_raw===8 &&
 before.source==='uart' && before.valid===true && before.age_ms<3000 && before.installation_saved===true &&
 before.measurement.output===false && before.measurement.protection===0 && before.measurement.voltage_v===0 &&
 before.measurement.current_a===0 && before.measurement.power_w===0);
assert((await (await read('/')).text())===require('../../web/bundle.cjs').renderWeb(),'Unexpected source web bundle');
const waitFor=async(condition,ms=12000)=>{
 const deadline=Date.now()+ms;while(Date.now()<deadline){
  if(await evaluate(condition))return;await delay(200);
 }
 throw Error('Timed out waiting for '+condition);
};
await send('Page.enable');await send('Runtime.enable');await send('Network.enable');
let accepted=0,uploaded=0;
ws.addEventListener('message',e=>{
 const m=JSON.parse(e.data);
 if(m.method==='Page.javascriptDialogOpening'){
  const accept=!accepted&&m.params.type==='confirm'&&m.params.message.includes('firmware '+target+' ');
  if(accept)accepted++;
  send('Page.handleJavaScriptDialog',{accept}).catch(error=>exceptions.push(error.message));
 }
 if(m.method==='Network.responseReceived'&&m.params.response.url===url+'/api/v1/ota'){
   uploaded++;console.log('OTA HTTP',m.params.response.status);
 }
});
await send('Page.navigate',{url:url+'/'});
await waitFor("document.readyState==='complete' && document.getElementById('authOpen') && !document.getElementById('authOpen').hidden");
assert.equal(await evaluate('location.href'),url+'/');
await click('#authOpen');
await waitFor("!authBusy && !$('loginForm').hidden");
const pass=fs.readFileSync(process.env.RIDEN_TEST_PASSWORD_FILE,'ascii').trim();
loginAttempted=true;
await evaluate("$('loginPassword').value="+JSON.stringify(pass)+";$('loginForm').requestSubmit()");
await waitFor('browserAdmin()&&!authBusy');
await captureSession();
assert(sessionCookie,'Login cookie missing');
await evaluate("$('authDialog').close()");
await click('#settingsOpen');
await waitFor('networkLoaded && !settingsReadBusy && settingsSystem?.installation_saved');
const doc=await send('DOM.getDocument');
const {nodeId}=await send('DOM.querySelector',{nodeId:doc.root.nodeId,selector:'#otaFile'});
await send('DOM.setFileInputFiles',{nodeId,files:[path.resolve(bin)]});
await waitFor("!$('otaUpload').disabled");
assert.equal(await evaluate('settingsSystem.version'),previous);
console.log('Confirmed web session, target and OFF');
await click('#otaUpload');
await waitFor("!settingsBusy && $('otaMessage').textContent.length",105000);
const message=await evaluate("$('otaMessage').textContent");
console.log('Result',message,'confirmed',accepted,'uploads',uploaded);
assert.equal(accepted,1);assert.equal(uploaded,1);
assert(message.includes('Restart ověřen')&&message.includes(target));
const after=await (await read('/api/v1/system')).json();
assert(after.boot_id!==before.boot_id&&after.version===target&&after.measurement.output===false);
assert.deepEqual(exceptions,[]);
 }catch(e){console.error(e);process.exitCode=1;}finally{
 if(loginAttempted){
  try{
   // Login may be in flight when an early assertion fails. Keep the cookie
   // saved before OTA even if the device has restarted in the meantime.
   const deadline=Date.now()+8000;
   while(ws?.readyState===1){
    await captureSession();
    if(sessionCookie||Date.now()>=deadline)break;
    await delay(250);
   }
  }catch(_){if(!sessionCookie){console.error('Could not recover browser session cookie');process.exitCode=1;}}
  try{
   if(!sessionCookie)throw new Error('No session cookie available to verify logout');
   await require('./close-session.cjs')(url,sessionCookie);
  }catch(e){console.error(e.message);process.exitCode=1;}
 }
 if(ws?.readyState===1) ws.send(JSON.stringify({id:999999,method:'Browser.close'}));
 await delay(1200);
 ws?.close();
 if(child?.exitCode===null) child.kill();
 if(path.dirname(profile)===os.tmpdir() && path.basename(profile).startsWith('ridenlink-preview-')){
   try{fs.rmSync(profile,{force:true,recursive:true,maxRetries:5});}catch{console.warn('Temporary browser profile still locked');}
 }}})();