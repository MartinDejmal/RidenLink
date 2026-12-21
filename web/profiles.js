"use strict";

function initProfiles(api) {
  const el = id => document.getElementById(id);
  const get = suffix => el("profile" + suffix);
  const empty = {schema_version: 1, loads: [], profiles: []};
  let library = empty, favorites = [], selectedName = null, selectedLoad = null;
  let ready = false, busy = false, memoryBusy = false, memories = [];
  let memoryEpoch = 0, selectedMemory = null, memorySource = null;
  let profileDirty = false, loadDirty = false;

  function node(tag, className, value) {
    const result = document.createElement(tag);
    if (className) result.className = className;
    if (value !== undefined) result.textContent = value;
    return result;
  }
  function button(className, label, action) {
    const result = node("button", className, label);
    result.type = "button";
    result.addEventListener("click", action);
    return result;
  }
  function text(suffix, value) {
    const target = get(suffix);
    if (target.textContent !== value) target.textContent = value;
  }
  function notice(message, kind = "") {
    const target = get("Notice");
    target.className = "profile-notice" + (kind ? " " + kind : "");
    target.textContent = message;
  }
  function errorMessage(error) { return error?.message || "Operaci se nepodařilo dokončit."; }
  function milli(n) {
    const value = BigInt(n);
    return `${value / 1000n},${String(value % 1000n).padStart(3,"0")}`;
  }
  function power(u, i) {
    const product = BigInt(u) * BigInt(i);
    const fraction = String(product % 1000000n).padStart(6,"0").replace(/0+$/, "");
    return String(product / 1000000n) + (fraction ? "," + fraction : "") + " W";
  }
  function parseMilli(raw, label) {
    const match = /^(\d+)(?:[.,](\d{1,3}))?$/.exec(raw.trim());
    if (!match) throw new Error(`${label}: zadejte číslo s nejvýše třemi desetinnými místy.`);
    if (match[1].length > 10) throw new Error(`${label}: hodnota je mimo rozsah.`);
    const value = BigInt(match[1]) * 1000n + BigInt((match[2] || "").padEnd(3, "0"));
    if (value > 4294967295n) throw new Error(`${label}: hodnota je mimo rozsah.`);
    return Number(value);
  }
  function loadById(id) { return library.loads.find(load => load.load_id === id); }
  function validProfile(profile) {
    const load = loadById(profile.load_id);
    if (!load) throw new Error("Vyberte zátěž nebo vytvořte novou.");
    return RidenProfiles.validate({schema_version: 1, loads: [load], profiles: [profile]}).profiles[0];
  }
  function readProfile() {
    return validProfile({name: get("Name").value, load_id: Number(get("Load").value), voltage_mv: parseMilli(get("Voltage").value, "Napětí"), current_ma: parseMilli(get("CurrentValue").value, "Proud")});
  }
  function currentSetpoints() {
    const state = api.state();
    const m = state.measurement;
    if (!state.online || !m || !Number.isFinite(m.set_voltage_v) || !Number.isFinite(m.set_current_a)) return null;
    return {voltage_mv: Math.round(m.set_voltage_v*1000), current_ma: Math.round(m.set_current_a*1000), output: m.output};
  }
  function modeLabel() { return api.state().demo ? "Demo" : "Zdroj"; }
  function available() { return ready && !busy; }
  function checkDiscard(dirty) { return !dirty || window.confirm("Zahodit neuložené změny formuláře?"); }
  function updateOptions(target, prefer) {
    const value = prefer === undefined ? target.value : String(prefer ?? "");
    const choices = [node("option", "", library.loads.length ? "Vyberte zátěž" : "Nejprve vytvořte zátěž")];
    choices[0].value = "";
    for (const load of library.loads) {
      const option = node("option", "", load.name);
      option.value = String(load.load_id);
      choices.push(option);
    }
    target.replaceChildren(...choices);
    if (library.loads.some(load => String(load.load_id) === value)) target.value = value;
    else if (library.loads.length === 1) target.value = String(library.loads[0].load_id);
  }
  function valuesRow(voltage, current) {
    const row = node("span", "profile-row-values");
    row.append(node("span", "profile-voltage", milli(voltage) + " V"), node("span", "profile-current", milli(current) + " A"));
    return row;
  }
  function envelope(load) { return `${milli(load.max_voltage_mv)} V · ${milli(load.max_current_ma)} A · ${milli(load.max_power_mw)} W`; }
  function profileRow(profile) {
    const row = node("div", "profile-list-row");
    const select = button("profile-row-select", undefined, () => chooseProfile(profile));
    select.setAttribute("aria-pressed", String(profile.name === selectedName));
    select.append(node("strong", "", profile.name), valuesRow(profile.voltage_mv, profile.current_ma), node("span", "profile-row-subtitle", loadById(profile.load_id).name));
    const favored = favorites.includes(profile.name);
    const star = button("profile-star", favored ? "★" : "☆", () => toggleFavorite(profile.name));
    star.setAttribute("aria-pressed", String(favored));
    star.setAttribute("aria-label", `${favored ? "Odebrat z oblíbených" : "Přidat k oblíbeným"}: ${profile.name}`);
    row.append(select, star);
    return row;
  }
  function renderProfiles() {
    const ordered = [...library.profiles].sort((a,b) => Number(favorites.includes(b.name))-Number(favorites.includes(a.name)));
    get("List").replaceChildren(...(ordered.length ? ordered.map(profileRow) : [node("p", "muted", "Knihovna je prázdná. Přidejte zátěž a vytvořte první profil.")]));
    renderQuick();
  }
  function renderQuick() {
    const target = get("Quick");
    if (!target) return;
    const items = favorites.map(name => library.profiles.find(profile => profile.name === name)).filter(Boolean);
    if (!items.length) { target.replaceChildren(); return; }
    const title = node("strong", "", "Oblíbené profily");
    const buttons = items.map(profile => {
      const result = button("profile-quick-button", undefined, () => applyProfile(profile, true));
      result.append(node("strong", "", profile.name), node("small", "", `${milli(profile.voltage_mv)} V · ${milli(profile.current_ma)} A · ${loadById(profile.load_id).name}`));
      return result;
    });
    const status = node("small", "profile-quick-status", "");
    status.id = "profileQuickStatus";
    status.setAttribute("role", "status");
    target.replaceChildren(title, ...buttons, status);
  }
  function renderLoads() {
    const rows = library.loads.map(load => {
      const select = button("profile-row-select", undefined, () => chooseLoad(load));
      select.setAttribute("aria-pressed", String(load.load_id === selectedLoad));
      const count = library.profiles.filter(profile => profile.load_id === load.load_id).length;
      select.append(node("strong", "", load.name), node("span", "profile-row-subtitle", envelope(load)), node("span", "profile-row-subtitle", `Profilů: ${count}`));
      return select;
    });
    get("LoadList").replaceChildren(...(rows.length ? rows : [node("p", "muted", "Žádné zátěže.")]));
  }
  function fillProfile(profile, source = null, isDirty = false) {
    selectedName = profile && !isDirty ? profile.name : null;
    get("Name").value = profile?.name || "";
    updateOptions(get("Load"), profile?.load_id);
    get("Voltage").value = profile ? milli(profile.voltage_mv) : "";
    get("CurrentValue").value = profile ? milli(profile.current_ma) : "";
    memorySource = source;
    get("DraftSource").hidden = !source;
    if (source) text("DraftSource", source);
    profileDirty = isDirty;
    renderProfiles();
    refresh();
  }
  function fillLoad(load) {
    selectedLoad = load?.load_id ?? null;
    get("LoadName").value = load?.name || "";
    get("LoadU").value = load ? milli(load.max_voltage_mv) : "";
    get("LoadI").value = load ? milli(load.max_current_ma) : "";
    get("LoadP").value = load ? milli(load.max_power_mw) : "";
    loadDirty = false;
    renderLoads();
    refresh();
  }
  function chooseProfile(profile) {
    if (!available() || (profile?.name === selectedName && !profileDirty) || !checkDiscard(profileDirty)) return;
    fillProfile(profile);
  }
  function chooseLoad(load) {
    if (!available() || (load?.load_id === selectedLoad && !loadDirty) || !checkDiscard(loadDirty)) return;
    fillLoad(load);
  }
  async function save(nextLibrary, nextFavorites, backup = false) {
    const normalized = RidenProfiles.validate(nextLibrary);
    const names = new Set(normalized.profiles.map(profile => profile.name));
    const kept = [...new Set(nextFavorites)].filter(name => names.has(name));
    await api.save({library: normalized, favorites: kept}, backup);
    library = normalized;
    favorites = kept;
    updateOptions(get("Load"));
    updateOptions(get("MemoryLoad"));
    renderProfiles();
    renderLoads();
  }
  async function operation(action) {
    if (!available()) return;
    busy = true;
    refresh();
    try { await action(); }
    catch (error) { notice(errorMessage(error), "bad"); const status = get("QuickStatus"); if (status) {status.textContent = errorMessage(error); status.className = "profile-quick-status bad";} }
    finally { busy = false; refresh(); }
  }
  function toggleFavorite(name) {
    operation(async () => {
      const next = favorites.includes(name) ? favorites.filter(item => item !== name) : [...favorites, name];
      await save(library, next);
      notice("Oblíbené profily uloženy.", "good");
    });
  }
  function duplicateName(profile) {
    for (let i=1; i<=1000; i++) {
      const suffix = i === 1 ? " (kopie)" : ` (kopie ${i})`;
      const candidate = {...profile, name: Array.from(profile.name).slice(0, 80 - suffix.length).join("") + suffix};
      try { RidenProfiles.validate({...library, profiles:[...library.profiles, candidate]}); return candidate; }
      catch (error) { if (!errorMessage(error).includes("duplicitní název")) throw error; }
    }
    throw new Error("Nelze vytvořit jedinečný název kopie.");
  }
  function saveProfile() {
    operation(async () => {
      const profile = readProfile();
      const other = library.profiles.filter(item => item.name !== selectedName);
      await save({...library, profiles:[...other, profile]}, favorites.map(name => name === selectedName ? profile.name : name));
      fillProfile(profile);
      notice("Profil uložen.", "good");
    });
  }
  async function applyProfile(profile, quick = false) {
    return operation(async () => {
      const selected = validProfile(profile);
      if (!api.state().canApply) throw new Error("U/I nyní nelze bezpečně použít.");
      const applied = await api.apply(selected, loadById(selected.load_id));
      if (applied) {
        notice(`U/I profilu ${selected.name} potvrzeno.`, "good");
        if (quick && get("QuickStatus")) { get("QuickStatus").textContent = "U/I potvrzeno."; get("QuickStatus").className = "profile-quick-status good"; }
      }
    });
  }
  function memoryProfile() {
    const slot = memories.find(item => item.id === selectedMemory);
    if (!slot) throw new Error("Nejprve načtěte a vyberte paměť.");
    return validProfile({name: `Paměť M${slot.id}`, load_id:Number(get("MemoryLoad").value), voltage_mv:slot.voltage_mv, current_ma:slot.current_ma});
  }
  function renderMemories() {
    const cards = Array.from({length:10}, (_,id) => {
      const slot = memories.find(item => item.id === id);
      const card = button("profile-memory-card", undefined, () => { selectedMemory = id; renderMemories(); refresh(); });
      card.disabled = !slot;
      card.setAttribute("aria-pressed", String(id === selectedMemory));
      card.append(node("strong", "", `M${id}`));
      if (!slot) { card.append(node("small", "", "—")); return card; }
      card.append(valuesRow(slot.voltage_mv, slot.current_ma));
      const safeguards = node("span", "profile-memory-safeguards");
      for (const [label, value, unit] of [["OVP",slot.ovp_mv,"V"],["OCP",slot.ocp_ma,"A"],["OPP",slot.opp_mw,"W"]]) safeguards.append(node("span","",label),node("span","",milli(value)+" "+unit));
      card.append(safeguards);
      return card;
    });
    get("MemoryList").replaceChildren(...cards);
    get("MemoryActions").hidden = !memories.some(item => item.id === selectedMemory);
  }
  function validMemories(items) {
    if (!Array.isArray(items) || items.length !== 10 || new Set(items.map(item => item?.id)).size !== 10 || items.some(item => !item || !Number.isInteger(item.id) || item.id < 0 || item.id > 9 || ["voltage_mv","current_ma","ovp_mv","ocp_ma","opp_mw"].some(field => !Number.isInteger(item[field]) || item[field] < 0 || item[field] > 0xffffffff))) throw new Error("Odpověď pamětí je neúplná nebo neplatná.");
    return items;
  }
  async function openMemories(slot) {
    if (Number.isInteger(slot) && slot >= 0 && slot < 10) selectedMemory = slot;
    get("Memories").scrollIntoView?.({behavior:"smooth", block:"nearest"});
    if (memoryBusy || !api.state().online) { renderMemories(); refresh(); return; }
    const epoch = ++memoryEpoch;
    memoryBusy = true;
    memories = [];
    text("MemoryNotice", "Načítám paměti ze zdroje…");
    renderMemories(); refresh();
    try {
      const items = await api.memories();
      if (epoch !== memoryEpoch) return;
      memories = validMemories(items);
      text("MemoryNotice", `${modeLabel()} · načteno deset pamětí.`);
    } catch (error) {
      if (epoch !== memoryEpoch) return;
      text("MemoryNotice", errorMessage(error));
    } finally {
      if (epoch === memoryEpoch) { memoryBusy = false; renderMemories(); refresh(); }
    }
  }
  function reset() {
    memoryEpoch++;
    memoryBusy = false;
    memories = [];
    selectedMemory = null;
    if (memorySource) fillProfile(null);
    text("MemoryNotice", "Paměti zatím nebyly načteny.");
    renderMemories(); refresh();
  }
  function refresh() {
    const state = api.state();
    const current = currentSetpoints();
    const mutable = available();
    const canApply = mutable && state.canApply;
    for (const suffix of ["Import","Export","New","NewLoad","LoadSave","Name","Load","Voltage","CurrentValue","LoadName","LoadU","LoadI","LoadP","MemoryLoad"]) get(suffix).disabled = !mutable;
    get("Current").disabled = !mutable || !current;
    get("Duplicate").disabled = !mutable || !selectedName;
    get("Delete").disabled = !mutable || !selectedName;
    get("LoadDelete").disabled = !mutable || selectedLoad === null;
    get("MemoryRefresh").disabled = memoryBusy || !state.online;
    const load = loadById(Number(get("Load").value));
    text("Envelope", load ? `Meze zátěže: ${envelope(load)}` : "Vyberte zátěž s ověřenými mezemi U/I/P.");
    text("OutputState", current ? `${modeLabel()} · výstup ${current.output ? "ON" : "OFF"}` : "Bez aktuálního odečtu");
    text("BeforeU", current ? milli(current.voltage_mv)+" V" : "—");
    text("BeforeI", current ? milli(current.current_ma)+" A" : "—");
    text("BeforeP", current ? power(current.voltage_mv,current.current_ma) : "—");
    let profile = null, message = "";
    try { profile = readProfile(); message = "Návrh splňuje meze zátěže."; }
    catch (error) { message = profileDirty || selectedName ? errorMessage(error) : "Vyberte profil nebo zadejte jeho název, zátěž, napětí a proud."; }
    text("AfterU", profile ? milli(profile.voltage_mv)+" V" : "—");
    text("AfterI", profile ? milli(profile.current_ma)+" A" : "—");
    text("AfterP", profile ? power(profile.voltage_mv,profile.current_ma) : "—");
    text("Validation", message);
    get("Validation").className = "profile-validation" + (profile ? " good" : profileDirty || selectedName ? " bad" : "");
    get("Save").disabled = !mutable || !profile;
    get("Apply").disabled = !canApply || !profile;
    const quick = get("Quick");
    if (quick) for (const action of quick.querySelectorAll("button")) {
      action.disabled = !canApply;
      action.title = canApply ? "Použít profil s potvrzením" : "Použití vyžaduje ověřené připojení a výstup OFF.";
    }
    let memory = null, memoryMessage = "";
    try { memory = memoryProfile(); memoryMessage = "U/I vybrané paměti splňuje meze zátěže."; }
    catch (error) { memoryMessage = errorMessage(error); }
    text("MemoryValidation", memoryMessage);
    get("MemoryValidation").className = memory ? "good" : "bad";
    get("MemoryDraft").disabled = !mutable || !state.online || !memory;
    get("MemoryApply").disabled = !canApply || !memory;
  }
  get("New").addEventListener("click", () => chooseProfile(null));
  get("NewLoad").addEventListener("click", () => chooseLoad(null));
  get("Form").addEventListener("input", () => { profileDirty = true; refresh(); });
  get("Form").addEventListener("submit", event => { event.preventDefault(); saveProfile(); });
  get("LoadForm").addEventListener("input", () => { loadDirty = true; });
  get("LoadForm").addEventListener("submit", event => {
    event.preventDefault();
    operation(async () => {
      const ids = new Set(library.loads.map(load => load.load_id));
      let id = selectedLoad || 1;
      if (!selectedLoad) while (ids.has(id)) id++;
      const load = {load_id:id, name:get("LoadName").value, max_voltage_mv:parseMilli(get("LoadU").value,"Max. U"),max_current_ma:parseMilli(get("LoadI").value,"Max. I"),max_power_mw:parseMilli(get("LoadP").value,"Max. P")};
      await save({...library, loads:[...library.loads.filter(item => item.load_id !== id), load]}, favorites);
      fillLoad(loadById(id));
      notice("Zátěž uložena.", "good");
    });
  });
  get("LoadDelete").addEventListener("click", () => operation(async () => {
    if (library.profiles.some(profile => profile.load_id === selectedLoad)) throw new Error("Zátěž používají profily. Nejprve je smažte nebo změňte jejich zátěž.");
    if (!window.confirm(`Smazat zátěž ${loadById(selectedLoad)?.name}?`)) return;
    await save({...library, loads:library.loads.filter(item => item.load_id !== selectedLoad)}, favorites);
    fillLoad(null);
    notice("Zátěž smazána.", "good");
  }));
  get("Delete").addEventListener("click", () => operation(async () => {
    if (!window.confirm(`Smazat profil ${selectedName}?`)) return;
    await save({...library, profiles:library.profiles.filter(item => item.name !== selectedName)}, favorites.filter(name => name !== selectedName));
    fillProfile(null);
    notice("Profil smazán.", "good");
  }));
  get("Duplicate").addEventListener("click", () => operation(async () => {
    const profile = duplicateName(readProfile());
    await save({...library, profiles:[...library.profiles, profile]}, favorites);
    fillProfile(profile);
    notice("Kopie profilu uložena.", "good");
  }));
  get("Current").addEventListener("click", () => {
    const current = currentSetpoints();
    if (!available() || !current) return;
    get("Voltage").value = milli(current.voltage_mv);
    get("CurrentValue").value = milli(current.current_ma);
    profileDirty = true;
    memorySource = null;
    get("DraftSource").hidden = true;
    refresh();
  });
  get("Apply").addEventListener("click", () => { try { applyProfile(readProfile()); } catch (error) { notice(errorMessage(error), "bad"); } });
  get("Import").addEventListener("click", () => operation(async () => {
    const imported = await api.importFile();
    if (!imported) return;
    const normalized = RidenProfiles.validate(imported);
    if (!window.confirm(`Nahradit místní knihovnu? Import obsahuje ${normalized.loads.length} zátěží a ${normalized.profiles.length} profilů. Předchozí knihovna bude zálohována.`)) return;
    await save(normalized, [], true);
    fillProfile(null);
    fillLoad(null);
    notice("Knihovna importována.", "good");
  }));
  get("Export").addEventListener("click", () => operation(async () => { await api.exportFile(library); }));
  get("MemoryRefresh").addEventListener("click", () => openMemories());
  get("MemoryLoad").addEventListener("change", refresh);
  get("MemoryDraft").addEventListener("click", () => {
    try {
      const profile = memoryProfile();
      if (!checkDiscard(profileDirty)) return;
      fillProfile(profile, `U/I převzaté z M${selectedMemory} · ${modeLabel()}`, true);
      get("EditorHeading").scrollIntoView?.({behavior:"smooth",block:"nearest"});
      get("Name").focus();
    } catch (error) { notice(errorMessage(error),"bad"); }
  });
  get("MemoryApply").addEventListener("click", () => { try { applyProfile(memoryProfile()); } catch (error) { notice(errorMessage(error),"bad"); } });

  renderMemories();
  refresh();
  (async () => {
    try {
      const stored = await api.load();
      library = RidenProfiles.validate(stored.library);
      favorites = [...new Set(stored.favorites || [])].filter(name => library.profiles.some(item => item.name === name));
      notice("Knihovna připravena.", "good");
      ready = true;
      updateOptions(get("MemoryLoad"));
      fillProfile(null);
      fillLoad(null);
    } catch (error) { notice(errorMessage(error), "bad"); }
    finally { refresh(); }
  })();
  return {refresh, openMemories, reset};
}
