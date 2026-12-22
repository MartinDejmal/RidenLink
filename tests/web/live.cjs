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
 if(cookie)sessionCookie=cookie.value;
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
const host=process.argv[2],seconds=Number(process.argv[3]||0);
assert(require('node:net').isIPv4(host)&&/^(192\.168\.|10\.)/.test(host));
assert(Number.isInteger(seconds)&&seconds>=0&&seconds<=10800);
url='http://'+host;
await send('Network.enable');
const observeReads=require('./observe-reads.cjs')(url);
let errors=0,ok=0,forced=false,blocked=0,writes=0;
ws.addEventListener('message',e=>{
 const m=JSON.parse(e.data);
 if(m.method)observeReads(m);
 if(m.method==='Network.responseReceived'&&m.params.response.url.includes('/api/')){
  const {status,url}=m.params.response;
  if(status>=400){console.log(status,new URL(url).pathname);errors++;}else ok++;
 }
 if(m.method==='Network.requestWillBeSent' && m.params.request.method==='PUT') writes++;
 if(m.method==='Network.loadingFailed' && forced && m.params.errorText==='net::ERR_INTERNET_DISCONNECTED'){blocked++;return;}
 if(m.method==='Network.loadingFailed'){errors++;console.log(m.params.errorText)}
});
if(process.argv.includes('--legacy'))await send('Network.setExtraHTTPHeaders',{headers:{Authorization:'Basic '+Buffer.from('obsolete:ignored').toString('base64')}});
// Preview only the local document in a temporary Chrome profile. The API stays on the ESP.
const candidate=process.argv.includes('--candidate');
if(candidate){
 // Start from a real same-origin response to preserve Chrome's LAN address space.
 const statusURL=url+'/api/v1/status';
 await send('Page.navigate',{url:statusURL});
 await delay(1200);
 const html=require('../../web/bundle.cjs').renderWeb();
 assert(await evaluate("(()=>{if(location.href!=="+JSON.stringify(statusURL)+")return false; history.replaceState(null,'','/'); document.open(); document.write("+JSON.stringify(html)+");document.close();return true;})()"));
 console.log('Local candidate HTML');
}else await send('Page.navigate',{url});
await delay(3200);
assert(await evaluate("location.origin==="+JSON.stringify(url)+" && currentStatus?.model_raw===60062 && currentStatus.source==='uart'"));
if(process.argv.includes('--memories')){
 for(let i=0;i<50;i++){
   if(await evaluate("currentStatus?.valid && !document.querySelector('#profileMemoryRefresh').disabled"))break;
   await delay(100);
 }
 assert(await evaluate("!document.querySelector('#profileMemoryRefresh').disabled"));
 await click('#keyMem');
 for(let i=0;i<30;i++){
   if(await evaluate("document.querySelectorAll('#profileMemoryList .profile-memory-card:enabled').length===10"))break;
   await delay(100);
 }
 console.log('Memory view',await evaluate("({view:activeView,notice:document.querySelector('#profileMemoryNotice').textContent,online:profileBridge().state().online})"));
 assert(await evaluate("!document.querySelector('#view-profiles').hidden && document.querySelectorAll('#profileMemoryList .profile-memory-safeguards').length===10"));
 console.log('MEM opened all ten slots with protections');
 await click('#nav-instrument');
 assert.equal(writes,0);
}
const anonymous=process.argv.includes('--anonymous');
if(!anonymous){
await click('#authOpen');await delay(900);
const pw=fs.readFileSync(process.env.RIDEN_TEST_PASSWORD_FILE || path.join(root,'local/admin-password.txt'),'utf8').trim();
loginAttempted=true;
await evaluate("if(location.origin==="+JSON.stringify(url)+"){document.querySelector('#loginPassword').value="+JSON.stringify(pw)+";document.querySelector('#loginForm').requestSubmit()}");
// Authentication is sliced across main-loop iterations. Observe completion
// under load without ever submitting a second login.
const loginDeadline=Date.now()+8000;
do{
 await delay(200);
 await captureSession();
 if(sessionCookie && await evaluate("document.querySelector('#authOpen').textContent==='Správa'"))break;
}while(Date.now()<loginDeadline);
assert(sessionCookie,'Login cookie missing');
console.log('Web login checked');
assert(await evaluate("document.querySelector('#authOpen').textContent==='Správa'"));
if(process.argv.includes('--clock')){
 await evaluate("document.querySelector('#authDialog').close()");
 await click('#settingsOpen');
 for(let i=0;i<80;i++){
   if(await evaluate("clockLoaded && networkLoaded && !settingsReadBusy"))break;
   await delay(100);
 }
 const clock=await evaluate("({ready:clockLoaded && networkLoaded && !$('settingsAdmin').hidden,zone:$('clockZone').value,label:$('clockStatus').textContent})");
 assert(clock?.ready && ['UTC','Europe/Prague'].includes(clock.zone));
 assert.match(clock.label,/ · NTP (vypnuto|čeká na odpověď|synchronizováno|zastaralý údaj)$/);
 console.log('Clock and network loaded',clock.zone,clock.label);
 await click('#settingsClose');
}
if(process.argv.includes('--outage')){
 const before=await evaluate('currentStatus.sequence');
 const network=offline=>send('Network.emulateNetworkConditions',{offline,latency:0,downloadThroughput:-1,uploadThroughput:-1});
 forced=true;
 await network(true);
 await delay(6500);
 const locked=await evaluate("currentStatus===null && document.querySelector('#controlEditor').hidden");
 await network(false);
 forced=false;
 await delay(5500);
 const restored=await evaluate("currentStatus?.valid && currentStatus.sequence>"+before+" && session?.identity==='admin'");
 console.log({blocked,locked,restored,writes});
 assert(blocked>0 && locked && restored && writes===0);
}
}
let prev=0,stale=0;
for(let n=0;n<seconds;n+=5){
 await delay(5000);
 const s=await evaluate("({seq:currentStatus?.sequence,valid:currentStatus?.valid,admin:document.querySelector('#authOpen').textContent==='Správa'})");
 if(!s?.valid||s.admin===anonymous||s.seq<=prev){
   stale++;
   console.log('stale check',n,{valid:s?.valid,admin:s?.admin,seq:s?.seq,prev});
 }
 prev=s?.seq;
 if(n%60===0)console.log(n,ok,errors,stale,prev);
}
assert.equal(writes,0);
if(!anonymous){await click('#logout');await delay(1600);}
assert(await evaluate("document.querySelector('#authOpen').textContent==='Přihlásit'"));
console.log({ok,errors,stale});
assert.equal(errors+stale,0);
assert.deepEqual(exceptions,[]);

 }catch(e){console.error(e);process.exitCode=1;}finally{
 if(loginAttempted){
  try{
   // A check may fail while asynchronous login is still delivering its cookie.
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