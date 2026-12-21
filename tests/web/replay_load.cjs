// Replay measured U/I/P through the panel with a canvas stub. Other fields
// come from the nearest system snapshot, not from individual history rows.
const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert/strict');
const html=require('../../web/bundle.cjs').renderWeb();
const els=new Map([...html.matchAll(/\bid="([^"]+)"/g)].map(([,id])=>[id,{clientWidth:0}]));
els.get('range').value='300'
let points=0
for(const key of ['voltage','current','power']){
 const canvas=els.get(key+'Chart')
 canvas.clientWidth=380;canvas.clientHeight=190
 canvas.getContext=()=>new Proxy({lineTo(x,y){assert(Number.isFinite(x)&&Number.isFinite(y));points++}}, {get:(obj,key)=>obj[key]||(()=>{})})
}
const ctx=vm.createContext({document:{getElementById:id=>els.get(id)},window:{devicePixelRatio:1},getComputedStyle:()=>({getPropertyValue:()=>''}),Date})
vm.runInContext(html.match(/<script>([\s\S]*?)<\/script>/)[1].replace(/\bstart\(\);\s*$/,''),ctx)
const data=process.argv[2]
  ? fs.readFileSync(process.argv[2],'utf8').trim().split(/\r?\n/).map(line=>JSON.parse(line))
  : JSON.parse(fs.readFileSync('local/load040-series.json','utf8'))
let last=0,n=0
for(const [s,t,h] of data){
 for(const r of h.slice(-(t.samples-last))){
  ctx.payload={...s,age_ms:0,sequence:++n,measurement:{...s.measurement,...r,output:r.voltage_v>0}}
  ctx.now=t.covered_ms-r.age_ms+h.at(-1).age_ms+1000000
  points=0
  vm.runInContext('applyStatus(payload,now)',ctx)
 }
 last=t.samples
}
console.log(n,points,['voltageRange','currentRange','powerRange','historyInfo'].map(id=>els.get(id).textContent))
// At 380px each chart draws four horizontal and four vertical grid lines.
assert.equal(points,3*(4+4+n-1))
assert.equal(vm.runInContext("csv(history).trim().split('\\n').length",ctx),n+1)
