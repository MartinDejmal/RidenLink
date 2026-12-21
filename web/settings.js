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
}
function clearDeviceSettings(){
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
    await refreshDeviceSettings();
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
