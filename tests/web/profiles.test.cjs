"use strict";
const test = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const http = require("node:http");
const os = require("node:os");
const cp = require("node:child_process");
const path = require("node:path");

const root = path.resolve(__dirname, "../..");
const chrome = process.env.CHROME_PATH || ["C:/Program Files/Google/Chrome/Application/chrome.exe", "C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe", "/usr/bin/chromium", "/usr/bin/google-chrome"].find(file => fs.existsSync(file));
const read = file => fs.readFileSync(path.join(root,file), "utf8");
const delay = ms => new Promise(resolve => setTimeout(resolve,ms));
const html = `<!doctype html><meta charset="utf-8"><style>[hidden]{display:none!important}*{box-sizing:border-box}body{margin:8px;font:15px system-ui}.card{padding:10px}.actions{display:flex;flex-wrap:wrap;gap:8px}.label-row{display:flex;flex-wrap:wrap;gap:8px;align-items:center;justify-content:space-between}</style><style>${read("web/profiles.css")}</style><div id="profileQuick"></div>${read("web/profiles.html").replace(" hidden>",">")}<script>${read("profiles/library.js")}</script><script>${read("web/profiles.js")}</script><script>
  const clone = value => structuredClone(value);
  let stored = {library:{schema_version:1,loads:[],profiles:[]},favorites:[]};
  let imports = null, exported, backups = [], applied = [], saved = 0, allow = true, state = {online:true,canApply:true,demo:true,measurement:{set_voltage_v:5,set_current_a:.5,output:false}};
  let memoryItems = Array.from({length:10},(_,id)=>({id,voltage_mv:5000,current_ma:500,ovp_mv:6000,ocp_ma:600,opp_mw:3000}));
  let deferMemory = null;
  window.confirm = () => allow;
  const ui = initProfiles({state:()=>state,load:async()=>clone(stored),save:async(data,backup)=>{if(backup)backups.push(clone(stored));stored=clone(data);saved++;},apply:async(profile,load)=>{applied.push({profile,load});return true;},memories:async()=>deferMemory?await deferMemory:clone(memoryItems),importFile:async()=>imports,exportFile:async library=>{exported=clone(library);}});
  setInterval(ui.refresh,100);
</script>`;

async function waitFor(check, attempts=100) {
  for(let i=0;i<attempts;i++) {
    if(await check()) return;
    await delay(50);
  }
  throw new Error("Časový limit při čekání na UI.");
}

test("profiles UI CRUD, favorites, imports, exact previews and memory use", {skip:!chrome, timeout:60000}, async () => {
  const profile = fs.mkdtempSync(path.join(os.tmpdir(),"ridenlink-profile-test-"));
  const server = http.createServer((req,res)=>{res.setHeader("content-type","text/html; charset=utf-8");res.end(html);});
  let child, ws;
  try {
    await new Promise(resolve=>server.listen(0,"127.0.0.1",resolve));
    child=cp.spawn(chrome,["--headless","--disable-gpu","--no-first-run","--disable-extensions","--remote-debugging-port=0","--user-data-dir="+profile,"about:blank"],{stdio:process.env.CI?["ignore","ignore","inherit"]:"ignore"});
    const portFile=path.join(profile,"DevToolsActivePort");
    await waitFor(()=>{
      if(child.exitCode!==null) throw Error('Chrome exited before DevTools startup: '+child.exitCode);
      return fs.existsSync(portFile)&&fs.statSync(portFile).size>0;
    },600); // A cold Chrome launch on CI can take longer than the 5 s UI deadline.
    const port=fs.readFileSync(portFile,"utf8").split(/\r?\n/)[0];
    const [page]=await (await fetch("http://127.0.0.1:"+port+"/json/list")).json();
    ws=new WebSocket(page.webSocketDebuggerUrl);
    await new Promise(resolve=>ws.addEventListener("open",resolve,{once:true}));
    let next=0; const calls=new Map(), failures=[];
    ws.addEventListener("message",event=>{
      const message=JSON.parse(event.data);
      if(message.method==="Runtime.exceptionThrown") failures.push(message.params.exceptionDetails.text);
      if(!calls.has(message.id))return;
      const {resolve,reject}=calls.get(message.id);calls.delete(message.id);
      message.error?reject(new Error(message.error.message)):resolve(message.result);
    });
    const send=(method,params={})=>new Promise((resolve,reject)=>{const id=++next;calls.set(id,{resolve,reject});ws.send(JSON.stringify({id,method,params}));});
    const evaluate=async expression=>{
      const result=await send("Runtime.evaluate",{expression,returnByValue:true,awaitPromise:true});
      if(result.exceptionDetails)throw new Error(result.exceptionDetails.exception?.description || result.exceptionDetails.text);
      return result.result.value;
    };
    const check=expr=>waitFor(()=>evaluate(expr));
    const click=selector=>evaluate(`document.querySelector(${JSON.stringify(selector)}).click()`);
    const input=(id,value)=>evaluate(`{const el=document.getElementById(${JSON.stringify(id)});el.value=${JSON.stringify(value)};el.dispatchEvent(new Event('input',{bubbles:true}));}`);
    const count=async(value)=>check(`saved===${value}`);
    await send("Runtime.enable");
    await send("Page.navigate",{url:"http://127.0.0.1:"+server.address().port+"/"});
    await check("document.getElementById('profileNewLoad')?.disabled===false && document.getElementById('profileNotice').textContent.includes('připravena')");
    await input("profileLoadName","Motorek");await input("profileLoadU","12,010");await input("profileLoadI","2.001");await input("profileLoadP","10,000");
    await click("#profileLoadSave");await count(1);
    assert.deepEqual(await evaluate("stored.library.loads[0]"),{load_id:1,name:"Motorek",max_voltage_mv:12010,max_current_ma:2001,max_power_mw:10000});
    await input("profileName","Pět V");await click("#profileCurrent");
    assert.equal(await evaluate("document.getElementById('profileAfterU').textContent"),"5,000 V");
    assert.equal(await evaluate("document.getElementById('profileAfterP').textContent"),"2,5 W");
    await input("profileVoltage","5,001");assert.equal(await evaluate("document.getElementById('profileSave').disabled"),true);
    await input("profileVoltage","11,000");await input("profileCurrentValue","1,000");assert.equal(await evaluate("document.getElementById('profileSave').disabled"),true);
    await input("profileVoltage","5,000");await input("profileCurrentValue","0,500");await click("#profileSave");await count(2);
    await click("#profileList .profile-star");await count(3);
    assert.deepEqual(await evaluate("stored.favorites"),["Pět V"]);
    assert.equal(await evaluate("document.querySelectorAll('#profileQuick button').length"),1);
    await click("#profileQuick button");await check("applied.length===1");
    assert.equal(await evaluate("applied[0].load.max_power_mw"),10000);
    await evaluate("state.canApply=false;state.measurement.output=true;ui.refresh()");
    assert.equal(await evaluate("document.querySelector('#profileQuick button').disabled"),true);
    assert.equal(await evaluate("document.getElementById('profileApply').disabled"),true);
    await evaluate("state.canApply=true;state.measurement.output=false;ui.refresh()");
    await click("#profileDuplicate");await count(4);
    assert.equal(await evaluate("stored.library.profiles.length"),2);
    await input("profileName","Přejmenováno");await click("#profileSave");await count(5);
    assert.equal(await evaluate("stored.library.profiles.some(x=>x.name==='Přejmenováno')"),true);
    await click("#profileLoadDelete");await check("document.getElementById('profileNotice').classList.contains('bad')");
    assert.equal(await evaluate("saved"),5);
    await click("#profileDelete");await count(6);
    assert.equal(await evaluate("stored.library.profiles.length"),1);
    await click("#profileList .profile-row-select");await input("profileName","Oblíbený");await click("#profileSave");await count(7);
    assert.deepEqual(await evaluate("stored.favorites"),["Oblíbený"]);
    await evaluate("state.measurement.set_voltage_v=6;ui.refresh()");
    assert.equal(await evaluate("document.getElementById('profileName').value"),"Oblíbený");
    assert.equal(await evaluate("document.getElementById('profileBeforeU').textContent"),"6,000 V");
    await evaluate("ui.openMemories(4)");
    await check("!document.getElementById('profileMemoryActions').hidden");
    assert.equal(await evaluate("document.querySelectorAll('#profileMemoryList .profile-memory-card').length"),10);
    assert.equal(await evaluate("document.querySelector('#profileMemoryList [aria-pressed=true] strong').textContent"),"M4");
    assert.match(await evaluate("document.querySelector('#profileMemoryList [aria-pressed=true]').textContent"),/OVP6,000 V/);
    await click("#profileMemoryDraft");
    assert.equal(await evaluate("document.getElementById('profileName').value"),"Paměť M4");
    assert.equal(await evaluate("applied.length"),1);
    await click("#profileMemoryApply");await check("applied.length===2");
    assert.deepEqual(await evaluate("Object.keys(applied[1].profile)"),["name","load_id","voltage_mv","current_ma"]);
    await evaluate("ui.reset()");assert.equal(await evaluate("document.getElementById('profileMemoryActions').hidden"),true);
    await evaluate("{let release;deferMemory=new Promise(resolve=>{release=resolve});ui.openMemories(3);ui.reset();release(memoryItems);deferMemory=null;}");
    await delay(150);
    assert.equal(await evaluate("document.getElementById('profileMemoryActions').hidden"),true);
    assert.equal(await evaluate("document.querySelectorAll('#profileMemoryList button:disabled').length"),10);
    await evaluate("memoryItems=[null];ui.openMemories(3)");
    assert.match(await evaluate("document.getElementById('profileMemoryNotice').textContent"),/neúplná nebo neplatná/);
    const imported = {schema_version:1,loads:[{load_id:9,name:"<img src=x>",max_voltage_mv:12000,max_current_ma:2000,max_power_mw:5000}],profiles:[{name:"<svg onload=alert(1)>",load_id:9,voltage_mv:5000,current_ma:500}]};
    await evaluate(`imports=${JSON.stringify(imported)};allow=false`);await click("#profileImport");await delay(200);assert.equal(await evaluate("saved"),7);
    await evaluate("allow=true");await click("#profileImport");await count(8);
    assert.equal(await evaluate("backups.length"),1);
    assert.equal(await evaluate("document.querySelectorAll('#profileList img,#profileList svg,#profileLoadList img').length"),0);
    assert.match(await evaluate("document.getElementById('profileList').textContent"),/<svg onload=alert\(1\)>/);
    await click("#profileExport");await check("!!exported");assert.deepEqual(await evaluate("exported"),imported);
    await evaluate("imports={...imports,profiles:[{...imports.profiles[0],auto_on:true}]}");await click("#profileImport");await check("document.getElementById('profileNotice').classList.contains('bad')");assert.equal(await evaluate("saved"),8);
    await send("Emulation.setDeviceMetricsOverride",{width:360,height:800,deviceScaleFactor:1,mobile:false});
    assert.equal(await evaluate("document.documentElement.scrollWidth<=innerWidth"),true);
    assert.deepEqual(failures,[]);
  } finally {
    ws?.close();
    child?.kill();
    await new Promise(resolve=>server.close(resolve));
    await delay(300);
    try{fs.rmSync(profile,{recursive:true,force:true});}catch{}
  }
});
