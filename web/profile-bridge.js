// Data belongs to this browser origin or the desktop installation, never to the PSU.
function profileBridge() {
  const desktop=window.ridenDesktop;
  const empty=()=>({library:{schema_version:1,loads:[],profiles:[]},favorites:[]});
  let db, revision=0;
  async function storage(state,backup) {
    if(!db) db=await new Promise((resolve,reject)=>{
      const req=indexedDB.open('ridenlink-profiles',1);
      req.onupgradeneeded=()=>req.result.createObjectStore('library');
      req.onerror=()=>reject(req.error);
      req.onsuccess=()=>resolve(req.result);
    });
    return new Promise((resolve,reject)=>{
      const tx=db.transaction('library',state?'readwrite':'readonly');
      const store=tx.objectStore('library'), get=store.get('current');
      tx.onabort=()=>reject(tx.error||new Error('Knihovna se změnila v jiné kartě. Obnovte stránku.'));
      get.onsuccess=()=>{
        if(!state)return;
        if((get.result?.revision||0)!==revision){tx.abort();return;}
        if(backup&&get.result)store.put(get.result,'backup');
        store.put({state,revision:revision+1},'current');
      };
      tx.oncomplete=()=>{
        revision=(get.result?.revision||0)+(state?1:0);
        resolve(get.result?.state);
      };
    });
  }
  function state() {
    const s=currentStatus, c=capabilities();
    const online=!!s&&!paused&&validMeasurement(s)&&s.age_ms+Date.now()-receivedAt<=4000;
    const canApply=online&&!controlBusy&&!draft&&c?.setpoint===true&&c.profile_set===true&&!c.uncertain&&!s.measurement.output;
    return {online,canApply,demo:s?.local_demo===true,measurement:online?s.measurement:null};
  }
  async function apply(profile,load){
    const c=capabilities(), {canApply,measurement:m,demo}=state();
    if(!canApply)throw new Error('Zkontrolujte připojení, oprávnění, rozpracované změny a vypnutý výstup.');
    const limits=({max_voltage_mv,max_current_ma,max_power_mw})=>({max_voltage_mv,max_current_ma,max_power_mw});
    RidenProfiles.validate({schema_version:1,loads:[load],profiles:[profile]},limits(c));
    const {voltage_mv,current_ma}=profile;
    const command={action:'set',epoch:c.epoch,revision:c.revision,request_id:c.request_id,confirm:true,voltage_mv,current_ma,load:limits(load)};
    if(!window.confirm((demo?'Místní demo':'RD6006')+' · '+profile.name+'\n'+m.set_voltage_v+' V → '+voltage_mv/1000+' V\n'+m.set_current_a+' A → '+current_ma/1000+' A\nZátěž '+load.name+' · '+load.max_power_mw/1000+' W\nNastavit U a I? Výstup zůstane vypnutý.'))return false;
    if(!state().canApply||capabilities()!==c)throw new Error('Odečet již není aktuální. Zopakujte kontrolu.');
    controlBusy=true;
    const epoch=++connectionEpoch;
    updateControl();
    try {
      const result=desktop?await desktop.command(command):await apiMutation('/api/v1/setpoint','PUT',command);
      if(connectionEpoch!==epoch)throw new Error('Připojení se změnilo. Ověřte nastavení.');
      const r=result?.measurement;
      if(!result||!validMeasurement(result)||result.control?.verified!==true||r.output||
         Math.round(r.set_voltage_v*1000)!==voltage_mv||Math.round(r.set_current_a*1000)!==current_ma)
        throw new Error('Zdroj nepotvrdil požadované nastavení. Zkontrolujte panel.');
      applyStatus(result);
      return true;
    } catch(error) {
      if(connectionEpoch===epoch)offline('Nastavení nepotvrzeno. Čekám na nový odečet.');
      throw error;
    } finally {controlBusy=false;updateControl();}
  }
  async function memories(){
    const epoch=connectionEpoch;
    if(!state().online)throw new Error('Chybí aktuální odečet.');
    const data=await requestJson('/api/v1/memories');
    const fields=['voltage_mv','current_ma','ovp_mv','ocp_ma','opp_mw'];
    if(epoch!==connectionEpoch||!state().online||data.source!==currentStatus.source||data.valid!==true||
       !Array.isArray(data.memories)||data.memories.length!==10||data.memories.some((row,id)=>
       row?.id!==id||fields.some(k=>!Number.isSafeInteger(row[k])||row[k]<0||row[k]>4294967295)))
      throw new Error('Neplatná nebo zastaralá odpověď pamětí.');
    return data.memories;
  }
  async function importFile(){
    if(desktop)return desktop.profileImport();
    const input=document.createElement('input');
    input.type='file';input.accept='.json,application/json';
    const file=await new Promise(resolve=>{
      input.onchange=()=>resolve(input.files[0]);input.oncancel=()=>resolve(null);input.click();
    });
    if(!file)return null;
    if(file.size>1048576)throw new Error('Soubor je větší než 1 MiB.');
    return RidenProfiles.parse(new TextDecoder('utf-8',{fatal:true,ignoreBOM:true}).decode(await file.arrayBuffer()));
  }
  async function exportFile(library){
    if(desktop)return desktop.profileExport(library);
    const link=document.createElement('a');
    link.download='RidenLink.json';
    link.href=URL.createObjectURL(new Blob([RidenProfiles.stringify(library)],{type:'application/json'}));
    link.click();setTimeout(()=>URL.revokeObjectURL(link.href),30000);
    return true;
  }
  return {state,apply,memories,importFile,exportFile,
    async load(){return (desktop?await desktop.profileLoad():await storage())||empty();},
    async save(data,backup=false){return desktop?desktop.profileSave(data,backup):storage(data,backup);}
  };
}
