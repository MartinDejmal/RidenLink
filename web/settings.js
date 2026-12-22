let clockLoaded=false;
function displayClock(data,fill){
  const source={pc:'počítač',ntp:'NTP',uptime:'bez synchronizace'}[data.source]||'—';
  const state={disabled:'vypnuto',waiting:'čeká na odpověď',synchronized:'synchronizováno',stale:'zastaralý údaj'}[data.ntpStatus]||'—';
  setText('clockStatus',(data.local?.replace('T',' ')||'Čas není znám')+' · '+source+' · NTP '+state);
  if(fill){
    $('clockHost').value=data.ntpServer||'';
    $('clockZone').value=data.timeZone;
    clockLoaded=true;
  }
}
let settingsBusy=false, pollBusy=false, settingsReadBusy=false, networkLoaded=false;
let networkAwaitingState=false;
let settingsSystem=null, settingsLastRead=0, settingsScanBusy=false, releaseCheckBusy=false;
function browserAdmin(){return typeof window!=='undefined'&&!window.ridenDesktop&&session?.can_manage===true&&typeof session.csrf==='string'&&session.csrf.length>0;}
function parseReleaseVersion(value){
  if(typeof value!=='string'||value.length>100)return null;
  const match=/^v?(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)(?:-([0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?(?:\+([0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?$/.exec(value);
  if(!match||match[0]!==value)return null;
  const pre=match[4]?.split('.')||[];
  if(pre.some(id=>/^0[0-9]+$/.test(id)))return null;
  return {core:match.slice(1,4).map(BigInt),pre};
}
function compareReleaseVersions(left,right){
  const a=parseReleaseVersion(left),b=parseReleaseVersion(right);
  if(!a||!b)return null;
  for(let i=0;i<3;i++)if(a.core[i]!==b.core[i])return a.core[i]<b.core[i]?-1:1;
  if(!a.pre.length||!b.pre.length)return Math.sign(b.pre.length-a.pre.length);
  for(let i=0;i<Math.min(a.pre.length,b.pre.length);i++){
    const x=a.pre[i],y=b.pre[i];if(x===y)continue;
    const numX=/^\d+$/.test(x),numY=/^\d+$/.test(y);
    if(numX&&numY)return BigInt(x)<BigInt(y)?-1:1;
    if(numX!==numY)return numX?-1:1;
    return x<y?-1:1;
  }
  return Math.sign(a.pre.length-b.pre.length);
}
function firmwareTarget(file){
  const match=/^ridenlink-(.+)-esp8266-ota\.bin$/i.exec(file?.name||'');
  return match&&match[0]===file.name&&!match[1].startsWith('v')&&parseReleaseVersion(match[1])?match[1]:null;
}
async function checkLatestRelease(){
  if(typeof window==='undefined'||window.ridenDesktop||releaseCheckBusy||settingsBusy)return;
  const installed=settingsSystem?.version;
  if(!parseReleaseVersion(installed)){setText('releaseMessage','Verze zařízení není dostupná.');return;}
  releaseCheckBusy=true;refreshSettingsControls();setText('releaseMessage','Ověřuji nejnovější stabilní vydání…');
  const controller=new AbortController(),timeout=setTimeout(()=>controller.abort(),5000);
  try{
    const response=await fetch('https://api.github.com/repos/MartinDejmal/RidenLink/releases/latest',{
      credentials:'omit',referrerPolicy:'no-referrer',cache:'no-store',signal:controller.signal,redirect:'error'
    });
    if(!response.ok)throw new Error('HTTP '+response.status);
    const latest=await response.json(),version=parseReleaseVersion(latest.tag_name);
    if(latest.draft!==false||latest.prerelease!==false||!version||version.pre.length)throw new Error('Neplatné vydání');
    const compared=compareReleaseVersions(installed,latest.tag_name);
    if(settingsSystem?.version!==installed){setText('releaseMessage','Firmware se mezitím změnil. Zopakujte kontrolu.');return;}
    const label=latest.tag_name.replace(/^v/,'');
    setText('releaseMessage',compared<0?`Novější stabilní vydání ${label} je dostupné.`:compared===0?`Máte nejnovější stabilní vydání ${label}.`:`Nainstalovaný firmware ${installed} je novější než stabilní vydání ${label}.`);
  }catch(_){setText('releaseMessage','Vydání se nepodařilo ověřit. Zkuste to později nebo otevřete GitHub.');}
  finally{clearTimeout(timeout);releaseCheckBusy=false;refreshSettingsControls();}
}
function safeDeviceStatus(status=currentStatus, age=Date.now()-receivedAt){
  const m=status?.measurement;
  return !!status&&!status.local_demo&&status.source==='uart'&&validMeasurement(status)&&status.age_ms+age<=3000&&m.output===false&&m.protection===0&&m.voltage_v===0&&m.current_a===0&&m.power_w===0;
}
function refreshSettingsControls(){
  if(typeof window==='undefined'||!$('settingsDialog').open)return;
  const admin=browserAdmin(), desktop=!!window.ridenDesktop;
  $('settingsAdmin').hidden=!admin&&!settingsBusy; $('settingsAdminHint').hidden=desktop||admin||settingsBusy;
  $('settingsDesktop').hidden=!desktop;
  if(!admin&&!settingsBusy){clockLoaded=false;networkLoaded=false;$('networkPassword').value='';}
  const ready=admin&&!settingsBusy&&!networkAwaitingState&&!settingsScanBusy&&!authBusy&&!controlBusy&&!paused&&safeDeviceStatus()&&typeof settingsSystem?.boot_id==='string';
  $('clockFields').disabled=!ready||!clockLoaded;
  $('networkFields').disabled=!ready||!networkLoaded;
  setText('networkSafety',networkAwaitingState?'Čekám na ověření stavu sítě před dalšími změnami.':ready?'Výstup a měření jsou v bezpečném stavu.':'Změny a vyhledávání vyžadují čerstvé reálné měření OFF · 0 V / 0 A / 0 W a neaktivní ochrany.');
  $('otaFile').disabled=settingsBusy;
  $('otaUpload').disabled=!ready||settingsSystem?.installation_saved!==true||settingsSystem?.ota_ready!==true||!firmwareTarget($('otaFile').files?.[0]);
  $('restartDevice').disabled=!ready;
  $('releaseCheck').hidden=desktop; $('releaseCheck').disabled=releaseCheckBusy||settingsBusy||!parseReleaseVersion(settingsSystem?.version);
  setText('otaInstallation',settingsSystem?.installation_saved===true?'':'Webová aktualizace vyžaduje uloženou konfiguraci zařízení.');
  $('settingsClose').disabled=settingsBusy;
  refreshPanelSettings();refreshProtocolSettings();
}
function clearDeviceSettings(){
  clearPanelSettings();clearProtocolSettings();
  clockLoaded=false;
  setText('clockStatus','Čekám na údaje o čase.');
  setText('clockMessage','Změna se týká pouze ESP. Čas z počítače platí do restartu nebo další synchronizace.');
  settingsSystem=null;settingsLastRead=0;networkLoaded=false;
  for(const id of ['Version','Hostname','Ip','Mac','Ota'])setText('settings'+id,'—');
  $('networkPassword').value='';$('networkSsid').value='';$('networkHostname').value='';
  setText('networkMask','—');setText('networkGateway','—');
  refreshSettingsControls();
}
function displaySettingsSystem(system){
  if(settingsSystem?.boot_id&&settingsSystem.boot_id!==system.boot_id)clearProtocolSettings();
  if(settingsSystem?.version&&settingsSystem.version!==system.version)setText('releaseMessage','');
  settingsSystem=system;
  setText('settingsVersion',readText(system.version));setText('settingsHostname',readText(system.hostname));
  setText('settingsIp',readText(system.ip));setText('settingsMac',readText(system.mac));
  setText('settingsOta',system.ota_ready===true?'Připraveno':system.ota_ready===false?'Nepřipraveno':'—');
  setText('settingsStatus',`Informace o zařízení · ${new Date().toLocaleTimeString('cs-CZ')}`);
}
function displayNetworkState(data){
  $('networkSsid').value=data.ssid||'';$('networkHostname').value=data.hostname||'';
  setText('networkMask',readText(data.mask));setText('networkGateway',readText(data.gateway));
  networkLoaded=['configured','reverted','storage_error'].includes(data.state)&&typeof data.ssid==='string'&&typeof data.hostname==='string';
  networkAwaitingState=!networkLoaded;
  setText('networkMessage','Síť: '+readText(data.state));
  updateControl();
}
async function refreshNetworkState(epoch=connectionEpoch){
  try{
    const data=await requestJson('/api/v1/network');
    if(epoch!==connectionEpoch||settingsBusy||!browserAdmin())return;
    displayNetworkState(data);
  }catch(error){setText('networkMessage',networkAwaitingState?'Výsledek změny zatím nelze ověřit. Zkontrolujte připojení a adresu ESP.':'Konfigurace není dostupná · '+error.message);}
}
async function submitNetworkChange(data){
  await freshDeviceForMaintenance();
  networkAwaitingState=true;networkLoaded=false;
  try{
    const result=await apiMutation('/api/v1/network','POST',data);
    if(result?.ok!==true)throw new Error('Neplatná odpověď');
    setText('networkMessage','Změna přijata. Ověřte adresu a dostupnost ESP.');
  }catch(_){
    setText('networkMessage','Výsledek změny sítě není potvrzen. Ověřte stav a adresu ESP před opakováním.');
  }
}
async function refreshDeviceSettings(){
  if(settingsBusy||settingsReadBusy||settingsScanBusy||!$('settingsDialog').open||Date.now()-settingsLastRead<5000)return;
  settingsReadBusy=true;settingsLastRead=Date.now();const epoch=connectionEpoch;
  try{
    const system=await requestJson('/api/v1/system');
    if(epoch!==connectionEpoch||settingsBusy||!$('settingsDialog').open)return;
    if(system.local_demo||currentStatus?.local_demo){clearDeviceSettings();setText('settingsStatus','Místní demo bez připojení k ESP.');return;}
    displaySettingsSystem(system);
    if(browserAdmin()){
      try{
        const data=await requestJson('/api/v1/clock');
        if(epoch!==connectionEpoch||settingsBusy||!browserAdmin()||!$('settingsDialog').open)return;
        displayClock(data,!clockLoaded);
      }catch(_){clockLoaded=false;setText('clockStatus','Čas ESP není dostupný.');}
    }
    if(browserAdmin()&&!networkLoaded){
      await refreshNetworkState(epoch);
    }
  }catch(error){if(epoch===connectionEpoch){clearDeviceSettings();setText('settingsStatus','Zařízení není dostupné · '+error.message);}}
  finally{settingsReadBusy=false;refreshSettingsControls();}
}
const waitSettings=ms=>new Promise(resolve=>setTimeout(resolve,ms));
async function exclusiveSettings(action, messageId){
  if(!browserAdmin()||settingsBusy||networkAwaitingState||settingsScanBusy||authBusy||controlBusy)return;
  settingsBusy=true;connectionEpoch++;setText('maintenanceResult','');updateControl();
  try{
    while(pollBusy||supplementBusy||settingsReadBusy)await waitSettings(100);
    await action();
  }catch(error){setText(messageId,error.message||'Operace se nezdařila.');if(messageId==='otaMessage')setText('maintenanceResult',error.message||'Operace se nezdařila.');}
  finally{settingsBusy=false;settingsLastRead=0;updateControl();}
}
function uploadFirmware(file){
  return new Promise((resolve,reject)=>{
    const xhr=new XMLHttpRequest(), form=new FormData();
    form.append('firmware',file,file.name);
    xhr.open('POST','/api/v1/ota');xhr.setRequestHeader('X-CSRF-Token',session.csrf);xhr.timeout=120000;
    xhr.upload.onprogress=event=>{
      if(!event.lengthComputable)return;
      $('otaProgress').value=Math.floor(event.loaded/event.total*100);
      setText('otaMessage',event.loaded===event.total?'Přenos dokončen, ESP ověřuje podpis…':`Nahrávám: ${$('otaProgress').value} %`);
    };
    xhr.onload=()=>{
      let result;
      try{result=JSON.parse(xhr.responseText);}catch(_){}
      if(xhr.status===200&&result?.ok===true)resolve();
      else reject(new Error('Aktualizace odmítnuta · HTTP '+xhr.status+(result?.error?' · '+result.error:'')));
    };
    xhr.onerror=xhr.ontimeout=()=>reject(new Error('Odpověď na přenos nebyla přijata. Ověřte verzi v zařízení před opakováním.'));
    xhr.send(form);
  });
}
async function verifyDeviceRestart(previousBoot, expectedVersion){
  currentStatus=null;gap=true;renderInstrument(null);blankMeasurements();clearDeviceStatus();updateControl();
  setText('otaMessage','Čekám na restart a ověření verze…');
  const until=Date.now()+90000;
  while(Date.now()<until){
    await waitSettings(2000);
    let system;
    try{system=await requestJson('/api/v1/system');}catch(_){continue;}
    if(typeof system.boot_id!=='string'||!system.boot_id||system.boot_id===previousBoot||!safeDeviceStatus(system,0))continue;
    displaySettingsSystem(system);
    if(system.version!==expectedVersion)throw new Error(`ESP restartováno, ale hlásí ${readText(system.version)} místo ${expectedVersion}.`);
    renderSession(null);networkLoaded=false;
    setText('otaMessage',`Restart ověřen · firmware ${expectedVersion}.`);
    setText('maintenanceResult',`Restart ověřen · firmware ${expectedVersion}.`);
    setText('settingsStatus',`Restart ověřen · firmware ${expectedVersion}.`);
    return;
  }
  throw new Error('Restart a cílovou verzi se nepodařilo ověřit. Zkontrolujte připojení a verzi zařízení.');
}
async function freshDeviceForMaintenance(){
  const status=await requestJson('/api/v1/status?panel=1');
  if(!safeDeviceStatus(status,0))throw new Error('Je vyžadováno čerstvé reálné měření OFF · 0 V / 0 A / 0 W.');
  if(!browserAdmin())throw new Error('Přihlášení správce již není platné.');
  const system=await requestJson('/api/v1/system');
  if(typeof system.boot_id!=='string'||!system.boot_id||system.source!=='uart')throw new Error('Nelze ověřit aktuální start ESP.');
  return system;
}
function setupDeviceSettings(){
  setupPanelSettings();setupProtocolSettings();
  const desktop=window.ridenDesktop;
  $('settingsOpen').addEventListener('click',async()=>{
    clearDeviceSettings();$('settingsDialog').showModal();refreshSettingsControls();
    if(desktop){
      try{
        const data=await desktop.getSettings();
        setText('settingsBrowserAddress',data.demo||!data.host?'':'Adresa ESP: http://'+data.host);
        $('settingsBrowser').hidden=!!data.demo||!data.host||typeof desktop.openBrowser!=='function';
      }catch(_){$('settingsBrowser').hidden=true;}
      $('settingsRelease').removeAttribute('href');setText('settingsRelease','Vydání: github.com/MartinDejmal/RidenLink/releases');
    }
    setText('releaseMessage','');
    if(!pollBusy)await refreshDeviceSettings();
  });
  $('releaseCheck').addEventListener('click',checkLatestRelease);
  $('settingsBrowser').addEventListener('click',()=>desktop?.openBrowser?.());
  $('settingsClose').addEventListener('click',()=>{if(!settingsBusy)$('settingsDialog').close();});
  $('settingsDialog').addEventListener('cancel',event=>{if(settingsBusy)event.preventDefault();});
  $('settingsDialog').addEventListener('close',()=>{$('networkPassword').value='';$('otaFile').value='';$('otaProgress').hidden=true;setText('otaTarget','—');});
  $('settingsLogin').addEventListener('click',()=>{$('settingsDialog').close();$('authOpen').click();});
  for(const id of ['clockSave','clockSync'])$(id).addEventListener('click',async()=>{
    if(!clockLoaded||!browserAdmin()||!safeDeviceStatus()||paused)return;
    await exclusiveSettings(async()=>{
      await freshDeviceForMaintenance();
      const sync=id==='clockSync';
      const body=sync?{utc:Math.floor(Date.now()/1000)}:{ntpServer:$('clockHost').value.trim(),timeZone:$('clockZone').value};
      const data=await apiMutation('/api/v1/clock','POST',body);
      displayClock(data,!sync);
      setText('clockMessage',sync?'ESP převzalo čas z počítače.':'Nastavení hodin ESP uloženo.');
    },'clockMessage');
  });
  $('networkForm').addEventListener('submit',async event=>{
    event.preventDefault();
    const data={ssid:$('networkSsid').value,password:$('networkPassword').value,hostname:$('networkHostname').value};
    if(!networkLoaded||settingsScanBusy||!browserAdmin()||!safeDeviceStatus()||paused||!window.confirm(`Připojit ESP k síti ${data.ssid} pod názvem ${data.hostname}? Adresa zařízení se může změnit.`))return;
    await exclusiveSettings(async()=>{
      try{await submitNetworkChange(data);}
      finally{$('networkPassword').value='';}
    },'networkMessage');
  });
  $('networkScan').addEventListener('click',async()=>{
    if(!browserAdmin()||settingsBusy||networkAwaitingState||settingsScanBusy||!safeDeviceStatus()||paused)return;
    settingsScanBusy=true;refreshSettingsControls();setText('networkMessage','Vyhledávám Wi-Fi…');
    try{
      for(let attempt=0;attempt<15;attempt++){
        if(!browserAdmin()||!safeDeviceStatus()||paused)throw new Error('Vyhledávání ukončeno: výstup nebo měření nejsou bezpečné.');
        const data=await requestJson('/api/v1/networks');
        if(Array.isArray(data.networks)){
          const select=$('networkResults');select.textContent='';
          for(const [name,value] of [['Vyberte síť',''],...data.networks.filter(n=>typeof n.ssid==='string'&&n.ssid).map(n=>[`${n.ssid} (${n.rssi} dBm)`,n.ssid])]){
            const option=document.createElement('option');option.textContent=name;option.value=value;select.append(option);
          }
          select.hidden=false;setText('networkMessage','Vyberte nalezenou síť nebo vyplňte SSID.');return;
        }
        await waitSettings(1000);
      }
      throw new Error('Vyhledávání nebylo dokončeno.');
    }catch(error){setText('networkMessage',error.message);}
    finally{settingsScanBusy=false;refreshSettingsControls();}
  });
  $('networkResults').addEventListener('change',()=>{if($('networkResults').value){$('networkSsid').value=$('networkResults').value;$('networkPassword').value='';}});
  $('otaFile').addEventListener('change',()=>{
    const target=firmwareTarget($('otaFile').files[0]);setText('otaTarget',target||'—');
    setText('otaMessage',target?'': 'Použijte původní soubor ridenlink-VERZE-esp8266-ota.bin z vydání.');
    refreshSettingsControls();
  });
  $('otaForm').addEventListener('submit',async event=>{
    event.preventDefault();const file=$('otaFile').files[0],target=firmwareTarget(file);
    if($('otaUpload').disabled||!target||!file.size||!window.confirm(`Nahrát podepsaný firmware ${target} a restartovat ESP? Neodpojujte napájení.`))return;
    await exclusiveSettings(async()=>{
      const system=await freshDeviceForMaintenance();
      if(system.installation_saved!==true)throw new Error('Webová aktualizace vyžaduje uloženou konfiguraci zařízení.');
      if(system.ota_ready!==true)throw new Error('OTA rozhraní není připraveno.');
      $('otaProgress').hidden=false;$('otaProgress').value=0;setText('otaMessage','Nahrávám firmware…');
      await uploadFirmware(file);await verifyDeviceRestart(system.boot_id,target);
    },'otaMessage');
  });
  $('restartDevice').addEventListener('click',async()=>{
    if($('restartDevice').disabled||!window.confirm('Restartovat ESP? Výstup RD6006 musí zůstat vypnutý.'))return;
    await exclusiveSettings(async()=>{
      const system=await freshDeviceForMaintenance();
      await apiMutation('/api/v1/restart','POST',{confirm:true});await verifyDeviceRestart(system.boot_id,system.version);
    },'otaMessage');
  });
}
const bankKeys=['voltage_mv','current_ma','ovp_mv','ocp_ma','opp_mw'];
const bankLabels=['U (mV)','I (mA)','OVP (mV)','OCP (mA)','OPP (mW)'];
let bankInitialized=false,bankData=null, bankBackup=null, bankCaps=null, bankBusy=false;
function bankRows(data){
  if(!Array.isArray(data)||data.length!==10||data.some((row,id)=>row?.id!==id||bankKeys.some(k=>!Number.isSafeInteger(row[k])||row[k]<0||row[k]>0xffffffff)))
    throw new Error('Neplatné hodnoty pamětí.');
  return data.map(row=>({id:row.id,...Object.fromEntries(bankKeys.map(k=>[k,row[k]]))}));
}
function bankCompare(){
  if(!bankData||!bankBackup){setText('bankDiff','');return;}
  setText('bankDiff',bankData.flatMap((row,id)=>bankKeys.filter(k=>row[k]!==bankBackup[id][k]).map(k=>'M'+id+' '+bankLabels[bankKeys.indexOf(k)]+': '+row[k]+' → '+bankBackup[id][k])).join('\n')||'Záloha a přístroj se shodují.');
}
function bankFields(){return Number($('bankSlot').value)===0?bankKeys.slice(2):bankKeys;}
function bankFill(row){
  $('bankFields').replaceChildren(...bankFields().map(k=>{
    const label=document.createElement('label'),input=document.createElement('input');
    label.textContent=bankLabels[bankKeys.indexOf(k)];input.type='number';input.min=['ovp_mv','ocp_ma'].includes(k)?'1':'0';input.max=String([60000,6100,62000,6200,360000][bankKeys.indexOf(k)]);input.step=['voltage_mv','ovp_mv','opp_mw'].includes(k)?'10':'1';
    if(k==='ovp_mv')input.min='10';input.required=true;
    input.id='bank-'+k;input.value=row?.[k]??'';label.append(input);return label;
  }));refreshBankControls();
}
function resetBank(){
  bankData=null;bankCaps=null;
  if(bankInitialized){bankFill(null);bankCompare();}
}
function refreshBankControls(){
  if(!bankInitialized)return;
  const c=capabilities(),id=Number($('bankSlot').value);
  const ready=!!bankData&&!!c&&!c.uncertain&&!controlBusy&&!bankBusy&&!paused&&!draft&&safeDeviceStatus()&&bankCaps?.[id===0?'protection_write':'memory_write']===true;
  $('bankWrite').disabled=!ready;
  $('bankRead').disabled=bankBusy||controlBusy||paused||!currentStatus;
  $('bankExport').disabled=!bankData||bankBusy;
  $('bankCopy').disabled=!bankData||bankBusy;
  $('bankRestore').disabled=!bankBackup||!bankData||bankBusy;
  $('bankSlot').disabled=bankBusy;
  $('bankCopySource').disabled=bankBusy;
}
async function loadBank(){
  const data=await requestJson('/api/v1/memories');
  if(data.valid!==true||data.source!=='uart')throw new Error('Paměti nejsou ověřené na skutečném přístroji.');
  const rows=bankRows(data.memories);
  const protection=await requestJson('/api/v1/protection');
  if(protection.valid!==true||protection.source!=='uart'||!Number.isFinite(protection.age_ms)||protection.age_ms>3000)throw new Error('Ochrany nejsou aktuální.');
  for(const [key,field] of [['ovp_mv','ovp_v'],['ocp_ma','ocp_a'],['opp_mw','opp_w']]){
    const value=protection.limits?.[field];
    if(!Number.isFinite(value)||value<0)throw new Error('Ochrany nejsou dostupné.');
    rows[0][key]=Math.round(value*1000);
  }
  return rows;
}
async function withBank(action){
  if(bankBusy||controlBusy||settingsBusy)return;
  bankBusy=true;controlBusy=true;const epoch=++connectionEpoch;updateControl();
  try{
    while(pollBusy||supplementBusy||settingsReadBusy)await waitSettings(100);
    await action(epoch);
  }catch(error){resetBank();setText('bankMessage',error.message+' Načtěte znovu skutečné hodnoty.');}
  finally{bankBusy=false;controlBusy=false;updateControl();}
}
function acceptBankBackup(data){
  if(data.schema_version!==1)throw new Error('Neznámá verze zálohy.');
  bankBackup=bankRows(data.memories);bankCompare();refreshBankControls();
  setText('bankMessage','Záloha načtena. Vyberte jednotlivou položku a potvrďte její změnu.');
}
function setupBank(){
  if(!$('bankSlot'))return;
  bankInitialized=true;
  for(let id=0;id<10;id++){
    $('bankSlot').add(new Option(id===0?'Aktivní ochrany (M0)':'M'+id,String(id)));
    $('bankCopySource').add(new Option('M'+id,String(id)));
  }
  $('bankSlot').value='1';
  $('bankSlot').onchange=()=>bankFill(bankData?.[Number($('bankSlot').value)]);
  $('bankRead').onclick=()=>withBank(async epoch=>{
    const caps=await requestJson('/api/v1/capabilities'), rows=await loadBank();
    if(epoch!==connectionEpoch)throw new Error('Připojení se změnilo.');
    bankData=rows;bankCaps=caps;bankFill(rows[Number($('bankSlot').value)]);bankCompare();setText('bankMessage','Načteno M0–M9 a aktivní ochrany.');
  });
  $('bankCopy').onclick=()=>bankFill(bankData?.[Number($('bankCopySource').value)]);
  $('bankRestore').onclick=()=>bankFill(bankBackup?.[Number($('bankSlot').value)]);
  $('bankExport').onclick=async()=>{
    if(!bankData)return;
    if(window.ridenDesktop){
      try{await window.ridenDesktop.bankExport({schema_version:1,memories:bankData});}
      catch(error){setText('bankMessage',error.message);}
      return;
    }
    const link=document.createElement('a');link.download='RidenLink-memories.json';
    link.href=URL.createObjectURL(new Blob([JSON.stringify({schema_version:1,memories:bankData},null,2)],{type:'application/json'}));
    link.click();setTimeout(()=>URL.revokeObjectURL(link.href),30000);
  };
  $('bankImport').onclick=async()=>{
    if(!window.ridenDesktop){$('bankFile').click();return;}
    try{const data=await window.ridenDesktop.bankImport();if(data)acceptBankBackup(data);}
    catch(error){bankBackup=null;bankCompare();refreshBankControls();setText('bankMessage',error.message);}
  };
  $('bankFile').onchange=async()=>{
    try{
      const file=$('bankFile').files[0];if(!file)return;
      if(file.size>65536)throw new Error('Záloha je příliš velká.');
      acceptBankBackup(JSON.parse(await file.text()));
    }catch(error){bankBackup=null;bankCompare();refreshBankControls();setText('bankMessage',error.message);}
    finally{$('bankFile').value='';}
  };
  $('bankForm').onsubmit=event=>{
    event.preventDefault();
    if($('bankWrite').disabled)return;
    const id=Number($('bankSlot').value),keys=bankFields(),previous=bankData[id];
    const proposed=Object.fromEntries(keys.map(k=>[k,$('bank-'+k).valueAsNumber]));
    if(keys.some(k=>!$('bank-'+k).checkValidity()))return;
    const target={...previous,...proposed};
    if(target.voltage_mv>target.ovp_mv||target.current_ma>target.ocp_ma||
       (target.opp_mw&&target.voltage_mv*target.current_ma>target.opp_mw*1000)){setText('bankMessage','U/I překračují navržené ochrany.');return;}
    if(!keys.some(k=>proposed[k]!==previous[k]))return;
    if(!window.confirm((id?'M'+id:'Aktivní ochrany')+' · OFF\n'+keys.map(k=>bankLabels[bankKeys.indexOf(k)]+': '+previous[k]+' → '+proposed[k]).join('\n')))return;
    withBank(async epoch=>{
      const rows=await loadBank();
      if(keys.some(k=>rows[id][k]!==previous[k]))throw new Error('Původní hodnoty se změnily.');
      const status=await requestJson(window.ridenDesktop?'/api/v1/status':'/api/v1/status?panel=1');
      const c=status.control;
      if(epoch!==connectionEpoch||!safeDeviceStatus(status,0)||c?.uncertain||!c?.epoch||!Number.isSafeInteger(c.revision)||!Number.isSafeInteger(c.request_id))throw new Error('Chybí ověřený stav OFF.');
      const payload={confirm:true,epoch:c.epoch,revision:c.revision,request_id:c.request_id,...proposed,...Object.fromEntries(keys.map(k=>['previous_'+k,previous[k]]))};
      resetBank();
      const path=id?'/api/v1/memories/'+id:'/api/v1/protection';
      const result=window.ridenDesktop?await window.ridenDesktop.bankWrite(id,payload):await apiMutation(path,'PUT',payload);
      if(result?.result!=='applied')throw new Error('Zápis není potvrzen.');
      const refreshed=await requestJson(window.ridenDesktop?'/api/v1/status':'/api/v1/status?panel=1');
      if(!safeDeviceStatus(refreshed,0))throw new Error('Stav po zápisu není potvrzen.');
      delete refreshed.session;applyStatus(refreshed);
      const after=await loadBank();
      if(epoch!==connectionEpoch||keys.some(k=>after[id][k]!==proposed[k]))throw new Error('Zpětný odečet se neshoduje.');
      bankData=after;bankCaps=await requestJson('/api/v1/capabilities');bankFill(after[id]);bankCompare();setText('bankMessage','Zápis a zpětné čtení potvrzeny.');
    });
  };
  bankFill(null);
}
let panelOriginal=null,panelClockOriginal=null,panelSupported=false;
const panelKeys=['brightness','muted','language','logo'];
const rtcKeys=['year','month','day','hour','minute','second'];
function panelReady(){
  return browserAdmin()&&!settingsBusy&&!networkAwaitingState&&!settingsScanBusy&&!authBusy&&!controlBusy&&!paused&&safeDeviceStatus();
}
function refreshPanelSettings(){
  if(typeof window==='undefined'||!$('panelRead'))return;
  const ready=panelReady();
  $('panelRead').disabled=!ready;
  $('panelClockRead').disabled=!ready;
  $('panelFields').disabled=!ready||!panelOriginal||!panelSupported;
  $('panelClockFields').disabled=!ready||!panelClockOriginal||!panelSupported;
}
function clearPanelSettings(){
  if(typeof window==='undefined')return;
  panelOriginal=null;panelClockOriginal=null;panelSupported=false;
  setText('panelMessage','Načtěte hodnoty při OFF.');setText('panelClockMessage','');refreshPanelSettings();
}
function fillPanel(){
  const key=$('panelKey').value;
  $('panelValue').max=key==='brightness'?5:key==='language'?4:1;
  $('panelValue').value=panelOriginal?Number(panelOriginal[key]):'';
}
function rtcString(value){
  return rtcKeys.map((k,i)=>String(value[k]).padStart(i===0?4:2,'0')).map((v,i)=>v+(['-','-','T',':',':',''][i])).join('');
}
async function panelToken(){
  const status=await requestJson('/api/v1/status?panel=1'),c=status.control;
  if(!safeDeviceStatus(status,0)||!browserAdmin()||!c?.epoch||c.uncertain||!Number.isSafeInteger(c.revision)||!Number.isSafeInteger(c.request_id))throw new Error('Je nutný ověřený stav OFF.');
  return {confirm:true,epoch:c.epoch,revision:c.revision,request_id:c.request_id};
}
async function readPanel(){
  const value=await requestJson('/api/v1/panel');
  if(!Number.isInteger(value.brightness)||value.brightness<0||value.brightness>5||
     !Number.isInteger(value.language)||value.language<0||value.language>4||
     typeof value.muted!=='boolean'||typeof value.logo!=='boolean')throw new Error('Neplatné hodnoty panelu.');
  return Object.fromEntries(panelKeys.map(k=>[k,value[k]]));
}
function setupPanelSettings(){
  if(typeof window==='undefined'||!$('panelRead'))return;
  $('panelKey').onchange=fillPanel;
  $('panelRead').onclick=()=>exclusiveSettings(async()=>{
    panelOriginal=null;
    panelSupported=(await requestJson('/api/v1/capabilities')).panel_write===true;
    panelOriginal=await readPanel();fillPanel();setText('panelMessage','Jas '+panelOriginal.brightness+' · zvuk ztlumen '+Number(panelOriginal.muted)+' · jazyk '+panelOriginal.language+' · logo '+Number(panelOriginal.logo));
  },'panelMessage');
  $('panelWrite').onclick=()=>{
    if($('panelFields').disabled)return;
    const key=$('panelKey').value,n=$('panelValue').valueAsNumber,previous=panelOriginal;
    if(!Number.isInteger(n)||n<0||n>Number($('panelValue').max)||n===Number(previous[key]))return;
    if(!window.confirm(key+': '+Number(previous[key])+' → '+n+' · výstup OFF'))return;
    const next={...previous,[key]:typeof previous[key]==='boolean'?Boolean(n):n};
    exclusiveSettings(async()=>{
      panelOriginal=null;
      const actual=await readPanel();
      if(panelKeys.some(k=>actual[k]!==previous[k]))throw new Error('Panel se mezitím změnil. Načtěte hodnoty znovu.');
      const result=await apiMutation('/api/v1/panel','PUT',{...next,...Object.fromEntries(panelKeys.map(k=>['previous_'+k,previous[k]])),...await panelToken()});
      if(result?.ok!==true&&result?.result!=='applied')throw new Error('Výsledek nepotvrzen. Načtěte panel.');
      const after=await readPanel();
      if(panelKeys.some(k=>after[k]!==next[k]))throw new Error('Zpětný odečet se neshoduje.');
      panelOriginal=after;fillPanel();setText('panelMessage','Zpětné čtení potvrzeno.');
    },'panelMessage');
  };
  $('panelClockRead').onclick=()=>exclusiveSettings(async()=>{
    panelClockOriginal=null;panelSupported=(await requestJson('/api/v1/capabilities')).panel_write===true;
    const value=await apiMutation('/api/v1/clock/panel','POST',{});
    if(rtcKeys.some(k=>!Number.isInteger(value[k])))throw new Error('Neplatný čas panelu.');
    panelClockOriginal=value;$('panelClockValue').value=rtcString(value);setText('panelClockMessage','Panel: '+rtcString(value));
  },'panelClockMessage');
  $('panelClockPC').onclick=()=>{
    const now=new Date();
    $('panelClockValue').value=rtcString({year:now.getFullYear(),month:now.getMonth()+1,day:now.getDate(),hour:now.getHours(),minute:now.getMinutes(),second:now.getSeconds()});
  };
  $('panelClockWrite').onclick=()=>{
    if($('panelClockFields').disabled)return;
    const parts=$('panelClockValue').value.match(/^(\d{4})-(\d{2})-(\d{2})T(\d{2}):(\d{2})(?::(\d{2}))?$/);
    if(!parts)return;
    const next=Object.fromEntries(rtcKeys.map((k,i)=>[k,Number(parts[i+1]||0)]));
    if(!window.confirm('Hodiny panelu '+rtcString(panelClockOriginal)+' → '+rtcString(next)+'?'))return;
    exclusiveSettings(async()=>{
      panelClockOriginal=null;
      const result=await apiMutation('/api/v1/clock/panel','PUT',{...next,...await panelToken()});
      if(result?.ok!==true)throw new Error('Výsledek nepotvrzen. Načtěte hodiny.');
      const after=await apiMutation('/api/v1/clock/panel','POST',{});
      const delta=(Date.parse(rtcString(after)+'Z')-Date.parse(rtcString(next)+'Z'))/1000;
      if(!Number.isFinite(delta)||delta<0||delta>10)throw new Error('Zpětný odečet času se neshoduje.');
      panelClockOriginal=after;$('panelClockValue').value=rtcString(after);setText('panelClockMessage','Ověřeno: '+rtcString(after));
    },'panelClockMessage');
  };
}

let protocolOriginal=null,protocolBoot=null;
function clearProtocolSettings(){
  protocolOriginal=null;protocolBoot=null;
  $('protocolScpi').checked=false;$('protocolModbus').checked=false;
  setText('protocolMessage','Načtěte stav služeb. Změna vyžaduje reálné měření OFF.');
  refreshProtocolSettings();
}
function protocolReadReady(){
  return browserAdmin()&&!settingsBusy&&!networkAwaitingState&&!settingsScanBusy&&!authBusy&&!controlBusy&&
    typeof settingsSystem?.boot_id==='string'&&!!settingsSystem.boot_id;
}
function protocolEditReady(){
  return protocolReadReady()&&!paused&&safeDeviceStatus()&&!!protocolOriginal&&protocolBoot===settingsSystem.boot_id;
}
function protocolDraft(){
  return {scpi:$('protocolScpi').checked,modbus_tcp:$('protocolModbus').checked};
}
function refreshProtocolSettings(){
  if(!browserAdmin()&&!settingsBusy){protocolOriginal=null;protocolBoot=null;}
  const ready=protocolEditReady(),draft=protocolDraft();
  $('protocolRead').disabled=!protocolReadReady();
  $('protocolFields').disabled=!ready;
  $('protocolSave').disabled=!ready||(protocolOriginal.storage_ok&&draft.scpi===protocolOriginal.scpi&&draft.modbus_tcp===protocolOriginal.modbus_tcp);
}
function displayProtocolSettings(data,boot){
  if(typeof data?.scpi!=='boolean'||typeof data.modbus_tcp!=='boolean'||typeof data.storage_ok!=='boolean'||
    data.scpi_port!==5025||data.modbus_tcp_port!==502||(!data.storage_ok&&(data.scpi||data.modbus_tcp)))
    throw new Error('Neplatný stav laboratorních protokolů.');
  protocolOriginal={scpi:data.scpi,modbus_tcp:data.modbus_tcp,storage_ok:data.storage_ok};
  protocolBoot=boot;
  $('protocolScpi').checked=data.scpi;$('protocolModbus').checked=data.modbus_tcp;
  const listener=value=>typeof value==='boolean'?(value?' · soket naslouchá':' · soket nenaslouchá'):'';
  const detail=(prefix)=>{
    const fields={bind:'otevření portu',vanished:'zaniklé spojení',busy_same:'obsazeno ze stejné IP',
      busy_other:'obsazeno z jiné IP',incomplete:'nedokončený přenos',timeout:'časový limit',
      invalid:'odmítnutý požadavek',stale:'stará data',send:'odesílání'};
    const counts=Object.entries(fields).filter(([k])=>Number.isSafeInteger(data[prefix+'_'+k])&&data[prefix+'_'+k]>0)
      .map(([k,label])=>label+' '+data[prefix+'_'+k]);
    return counts.length?' ('+counts.join(', ')+')':'';
  };
  setText('protocolMessage',data.storage_ok?'SCPI '+(data.scpi?'povoleno':'zakázáno')+listener(data.scpi_listening)+detail('scpi')+' · Modbus TCP '+(data.modbus_tcp?'povoleno':'zakázáno')+listener(data.modbus_listening)+detail('modbus')+'.':
    'Konfiguraci nelze načíst nebo uložit. Obě služby jsou vypnuté. Ruční zápis je možný při OFF.');
  refreshProtocolSettings();
}
function setupProtocolSettings(){
  $('protocolRead').addEventListener('click',async()=>{
    if(!protocolReadReady())return;
    const boot=settingsSystem.boot_id;
    await exclusiveSettings(async()=>{
      protocolOriginal=null;protocolBoot=null;
      displayProtocolSettings(await requestJson('/api/v1/protocols'),boot);
    },'protocolMessage');
  });
  for(const id of ['protocolScpi','protocolModbus'])$(id).addEventListener('change',refreshProtocolSettings);
  $('protocolSave').addEventListener('click',async()=>{
    if(!protocolEditReady()||$('protocolSave').disabled)return;
    const original=protocolOriginal,desired=protocolDraft(),boot=protocolBoot;
    const enabled=v=>v?'zapnuto':'vypnuto';
    if(!window.confirm('SCPI 5025: '+enabled(original.scpi)+' → '+enabled(desired.scpi)+
      '\nModbus TCP 502: '+enabled(original.modbus_tcp)+' → '+enabled(desired.modbus_tcp)+
      '\nPotvrdit síťové služby pouze pro čtení? Výstup musí zůstat OFF.'))return;
    await exclusiveSettings(async()=>{
      // A lost response requires another explicit read before retrying.
      protocolOriginal=null;protocolBoot=null;
      try{
        const system=await freshDeviceForMaintenance();
        if(system.boot_id!==boot)throw new Error('ESP se mezitím restartovalo.');
        const result=await apiMutation('/api/v1/protocols','PUT',{...desired,
          previous_scpi:original.scpi,previous_modbus_tcp:original.modbus_tcp,confirm:true});
        if(result?.storage_ok!==true||result.scpi!==desired.scpi||result.modbus_tcp!==desired.modbus_tcp)
          throw new Error('Výsledek změny není potvrzen.');
        displayProtocolSettings(result,boot);
      }catch(error){throw new Error((error.message||'Požadavek selhal.')+' Načtěte znovu skutečný stav před dalším zápisem.');}
    },'protocolMessage');
  });
}
